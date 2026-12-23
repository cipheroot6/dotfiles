// Cloth translated-Move worker guest.
//
// This is the native Cloth Move model with its worker thread removed: the same fixed-step
// solver (`cloth_detail::MovementStepper`, shared with the native worker), the same snapshot
// hand-off, latency, interpolation, exact-flat fallback and opacity ramp as `ClothFlutter`
// (ClothFlutter.cpp: begin_movement / update_movement / advance / opacity; ClothPlayback.cpp:
// consume_movement / sample_vertices / frame). Where the native code asks the worker thread to
// solve toward a timestamped target, this guest solves inline to that target, which is what
// the native display sees when the worker keeps up. Each function below names its native
// counterpart; keep them in step.
//
// Scope: a fresh translated move (no inherited open/close pose); Move keeps fixed extents.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <numbers>
#include <optional>

#include "hyprimate_window_worker_v3.h"
#include "hyprimate_window_worker_v1.h"
#include "hyprimate_wasm_v1.h"
#include "window/cloth/ClothMovementStep.hpp"
#include "window/cloth/ClothHandoff.hpp"
#include "window/shared/SheetFrame.hpp"

namespace {
using namespace hyprimate;
using namespace hyprimate::cloth_detail;

constexpr std::size_t VERTICES = SHEET_TRIANGLES * 3;
constexpr std::size_t OUTPUT_BYTES = VERTICES * 3 * sizeof(float);
constexpr std::uint64_t BASE_SEED = 0xC1074F1A77E2ULL;      // ClothFlutter.cpp
constexpr double MOVEMENT_LATENCY = 4 * STEP_SECONDS;       // ClothFlutter.cpp
constexpr std::size_t OUTPUT_CAPACITY = 40;                 // ClothFlutter::Run::OUTPUT_CAPACITY
constexpr std::size_t GRID_VERTICES = SHEET_GRID_VERTICES;
constexpr float SHADE_STEPS = 1023.5F;                      // shade quantization, see project()
constexpr double MAX_STEPS_PER_JOB = 2;                     // fuel bound, see advance()

// ClothFlutter::Run::VertexSample / Snapshot: published values are single precision.
struct Sample {
    std::array<float, 3> position, velocity;
};
struct Snapshot {
    double time = 0;
    Vec3 rigid_velocity{};
    std::array<Sample, GRID_VERTICES> values{};
};

struct Model {
    // ClothFlutter state.
    bool moving = false;
    double t = 0, initial_opacity = 1, fallback_time = 0;
    bool fallback = false;
    SheetGrid fallback_positions{}, fallback_velocities{};
    double fallback_alpha = 1;
    // ClothFlutter::MovementPlayback.
    std::array<Snapshot, 2> pair{};
    unsigned newest = 1;
    double playback_time = 0;
    Box target{}, previous{};
    ClothMovementParams params{};
    Vec3 rigid_velocity{};
    double last_motion = 0;
    bool settling = false;
    // ClothFlutter::Run, solved inline.
    SheetGrid start{}, velocity{};
    std::array<Snapshot, OUTPUT_CAPACITY> ring{};
    unsigned head = 0, tail = 0;
    Vec3 snapshot_rigid_velocity{}, publish_velocity{};
    bool run_finished = false;
    std::optional<MovementStepper> stepper;
    // Job bookkeeping.
    std::uint64_t serial = 0;
    double width = 0, height = 0;
    NormalizedSheet normalized{};
    handoff::Buffer checkpoint{};
#ifdef HYPRIMATE_CLOTH_RESIZE
    std::array<MovementTarget, 32> debt{};
    unsigned debt_head = 0, debt_tail = 0;
    bool debt_failure = false;
#endif

    Snapshot &a() { return pair[1 - newest]; }
    Snapshot &b() { return pair[newest]; }
    const Snapshot &a() const { return pair[1 - newest]; }
    const Snapshot &b() const { return pair[newest]; }
};
alignas(Model) std::byte storage[sizeof(Model)];
Model *model = nullptr;

Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }

// ClothFlutter.cpp valid_box: reject geometry that cannot pass through float collision and
// pixel-space projection.
bool finite_box(const Box &b) {
    return std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.w) && std::isfinite(b.h) &&
           std::abs(b.x) <= 1e9 && std::abs(b.y) <= 1e9 && b.w >= 1 && b.h >= 1 && b.w <= 1e7 &&
           b.h <= 1e7;
}

// ClothFlutter.cpp: sanitize(ClothMovementParams&) and valid_movement.
bool sanitize(ClothMovementParams &p) {
    if (!std::isfinite(p.strength) || !std::isfinite(p.flutter) || !std::isfinite(p.shading) ||
        !std::isfinite(p.variation) || !std::isfinite(p.shine) || !std::isfinite(p.springiness) ||
        !std::isfinite(p.gravity)) return false;
    p.strength = std::clamp(p.strength, 0.0, 1.5);
    p.flutter = std::clamp(p.flutter, 0.0, 1.0);
    p.shading = std::clamp(p.shading, 0.0, 1.0);
    p.variation = std::clamp(p.variation, 0.0, 1.0);
    p.shine = std::clamp(p.shine, 0.0, 1.0);
    p.springiness = std::clamp(p.springiness, 0.0, 1.0);
    p.gravity = std::clamp(p.gravity, 0.0, 3.0);
    return true;
}
bool valid_movement(ClothMovementParams &p, const Box &capture) {
    return finite_box(capture) && sanitize(p) && p.strength > 0;
}

bool parameter(std::uint32_t index, double &out) {
    HyprimateParameterV1 p{};
    if (hyprimate_parameter(index, &p) != 0 || p.type != HYPRIMATE_FLOAT) return false;
    out = std::bit_cast<float>(p.words[0]);
    return true;
}
// Parameter order is the manifest's sorted key order.
bool read_params(ClothMovementParams &p) {
    return parameter(0, p.flutter) && parameter(1, p.gravity) && parameter(2, p.shading) &&
           parameter(3, p.shine) && parameter(4, p.springiness) && parameter(5, p.strength) &&
           parameter(6, p.variation);
}
bool same(const ClothMovementParams &l, const ClothMovementParams &r) {
    return l.strength == r.strength && l.flutter == r.flutter && l.shading == r.shading &&
           l.variation == r.variation && l.shine == r.shine && l.springiness == r.springiness &&
           l.gravity == r.gravity;
}

bool active() { return model && model->moving; }
void reset() { model->moving = false; }

// ClothPlayback.cpp: ClothFlutter::sample_vertices (movement and fallback branches; an
// inactive model samples the rest grid).
void sample_vertices(SheetGrid &positions, SheetGrid &velocities) {
    if (!active()) {
        positions = rest_grid();
        velocities = {};
        return;
    }
    Model &m = *model;
    if (m.fallback) {
        const double progress = std::clamp(m.fallback_time / FALLBACK_LENGTH, 0.0, 1.0);
        const double progress_squared = progress * progress;
        const double progress_cubed = progress_squared * progress;
        const SheetGrid rest = rest_grid();
        std::size_t vertex_index = 0;
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const Vec3 start_pos = m.fallback_positions[i];
            const Vec3 speed = m.fallback_velocities[i];
            const Vec3 &rest_position = rest[i];
            Vec3 &current_velocity = velocities[i];
            if (vertex_index < static_cast<std::size_t>(GRID)) {
                positions[i] = lerp(start_pos, rest_position, progress_squared * (3 - (2 * progress)));
                current_velocity = mul(sub(rest_position, start_pos),
                    6 * progress * (1 - progress) / FALLBACK_LENGTH);
            } else {
                positions[i] = add(
                    add(mul(start_pos, (2 * progress_cubed) - (3 * progress_squared) + 1),
                        mul(speed, (progress_cubed - (2 * progress_squared) + progress) *
                                       FALLBACK_LENGTH)),
                    mul(rest_position, (-2 * progress_cubed) + (3 * progress_squared)));
                current_velocity = add(
                    add(mul(start_pos, ((6 * progress_squared) - (6 * progress)) / FALLBACK_LENGTH),
                        mul(speed, (3 * progress_squared) - (4 * progress) + 1)),
                    mul(rest_position, ((-6 * progress_squared) + (6 * progress)) / FALLBACK_LENGTH));
            }
            current_velocity = add(current_velocity, m.rigid_velocity);
            ++vertex_index;
        }
        return;
    }
    const Snapshot &previous = m.a();
    const Snapshot &next = m.b();
    const double interval = std::max(STEP_SECONDS, next.time - previous.time);
    const double blend = std::clamp((m.playback_time - previous.time) / interval, 0.0, 1.0);
    const Vec3 snapshot_rigid = lerp(previous.rigid_velocity, next.rigid_velocity, blend);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const Sample &ps = previous.values[i];
        const Sample &ns = next.values[i];
        const Vec3 previous_pos{ps.position[0], ps.position[1], ps.position[2]};
        const Vec3 next_pos{ns.position[0], ns.position[1], ns.position[2]};
        const Vec3 previous_vel{ps.velocity[0], ps.velocity[1], ps.velocity[2]};
        const Vec3 next_vel{ns.velocity[0], ns.velocity[1], ns.velocity[2]};
        velocities[i] = add(sub(lerp(previous_vel, next_vel, blend), snapshot_rigid), m.rigid_velocity);
        positions[i] = lerp(previous_pos, next_pos, blend);
    }
}

// ClothFlutter::opacity (Movement phase and fallback).
double opacity() {
    const Model &m = *model;
    if (m.fallback) {
        return m.fallback_alpha + ((1 - m.fallback_alpha) * smoothstep(0, FALLBACK_LENGTH, m.fallback_time));
    }
    return m.initial_opacity + ((1 - m.initial_opacity) * smoothstep(0, 0.08, m.t));
}

// ClothSimulation.cpp publish_movement.
bool publish(double time, std::span<const cloth::Point> positions,
    std::span<const cloth::Point> velocities) {
    Model &m = *model;
    if (m.head - m.tail == OUTPUT_CAPACITY) return false;
    Snapshot &snapshot = m.ring[m.head % OUTPUT_CAPACITY];
    snapshot.time = time;
    snapshot.rigid_velocity = m.snapshot_rigid_velocity;
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const auto position = positions[i];
        const auto velocity = velocities[i];
        const Vec3 &frame_velocity = i < static_cast<std::size_t>(GRID) ? m.snapshot_rigid_velocity : m.publish_velocity;
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
            !std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(velocity.z)) return false;
        snapshot.values[i] = {{position.x, position.y, position.z},
            {static_cast<float>(velocity.x + frame_velocity.x),
                static_cast<float>(velocity.y + frame_velocity.y),
                static_cast<float>(velocity.z + frame_velocity.z)}};
    }
    ++m.head;
    return true;
}

// ClothPlayback.cpp: cloth_detail::consume_movement.
void consume_movement(double wanted) {
    Model &m = *model;
    const unsigned start = m.tail;
    unsigned tail = start;
    const unsigned head = m.head;
    double newest_time = m.b().time;
    for (; tail != head && newest_time < wanted; ++tail) newest_time = m.ring[tail % OUTPUT_CAPACITY].time;
    const unsigned consumed = tail - start;
    if (consumed == 1) {
        m.newest = 1 - m.newest;
        m.b() = m.ring[start % OUTPUT_CAPACITY];
    } else if (consumed > 1) {
        m.a() = m.ring[(tail - 2) % OUTPUT_CAPACITY];
        m.b() = m.ring[(tail - 1) % OUTPUT_CAPACITY];
    }
    m.tail = tail;
    m.playback_time = std::min(wanted, m.b().time);
}

// ClothFlutter::begin_movement for a model that was inactive or is restarting from its
// displayed fallback pose. `seed` is the acquisition seed, or BASE_SEED for a restart.
bool begin_movement(const ClothMovementParams &requested, std::uint64_t seed, const Box &capture) {
    auto movement = requested;
    if (!valid_movement(movement, capture)) return false;
    const double alpha = model->moving ? opacity() : 1.0;
    SheetGrid start{}, velocity{};
    sample_vertices(start, velocity);
    Model &m = *model;
    m.start = start;
    m.velocity = velocity;
    m.params = movement;
    m.target = m.previous = capture;
    m.pair = {};
    m.newest = 1;
    for (std::size_t i = 0; i < GRID_VERTICES; ++i) {
        const Sample value{{static_cast<float>(start[i].x), static_cast<float>(start[i].y), static_cast<float>(start[i].z)},
            {static_cast<float>(velocity[i].x), static_cast<float>(velocity[i].y), static_cast<float>(velocity[i].z)}};
        m.a().values[i] = value;
        m.b().values[i] = value;
    }
    m.a().time = -STEP_SECONDS;
    m.b().time = 0;
    m.playback_time = 0;
    m.rigid_velocity = {};
    m.last_motion = 0;
    m.settling = false;
    std::uint64_t fixed = BASE_SEED;
    std::uint64_t random = seed;
    const double phase = 2 * std::numbers::pi *
        ((unit_draw(fixed) * (1 - m.params.variation)) + (unit_draw(random) * m.params.variation));
    m.head = m.tail = 0;
#ifdef HYPRIMATE_CLOTH_RESIZE
    m.debt_head = m.debt_tail = 0;
    m.debt_failure = false;
#endif
    m.snapshot_rigid_velocity = m.publish_velocity = {};
    m.run_finished = false;
    m.stepper.emplace(m.start, m.velocity, capture, m.params, phase);
    if (!publish(-STEP_SECONDS, m.stepper->positions(), m.stepper->velocities()) ||
        !publish(0, m.stepper->positions(), m.stepper->velocities())) return false;
    m.initial_opacity = alpha;
    m.t = 0;
    m.fallback = false;
    m.fallback_time = 0;
    m.moving = true;
    return true;
}

// ClothFlutter::update_movement.
void update_movement(const Box &capture, double elapsed) {
    Model &m = *model;
    if (!m.moving) return;
    if (!finite_box(capture) || !std::isfinite(elapsed) || elapsed < 0 || elapsed > STALL_SECONDS) {
        reset();
        return;
    }
    const Box old = m.target;
    if (capture.x != old.x || capture.y != old.y || capture.w != old.w || capture.h != old.h) {
        if (m.fallback && m.settling) {
            // Motion during the exact-flat transition starts from its displayed pose.
            if (!begin_movement(m.params, BASE_SEED, old)) {
                reset();
                return;
            }
        }
        m.last_motion = m.t;
        m.target = capture;
    }
}

// ClothFlutter::start_fallback (movement phase).
void start_fallback() {
    Model &m = *model;
    SheetGrid positions{}, velocities{};
    sample_vertices(positions, velocities);
    for (auto &velocity : velocities) velocity = sub(velocity, m.rigid_velocity);
    m.fallback_positions = positions;
    m.fallback_velocities = velocities;
    m.fallback_alpha = opacity();
    m.fallback = true;
    m.fallback_time = 0;
}

// ClothFlutter::advance (movement phase). Returns whether the model is still active.
bool advance(double elapsed) {
    Model &m = *model;
    if (!m.moving) return false;
    if (!std::isfinite(elapsed) || elapsed < 0 || elapsed > 0.25) {
        reset();
        return false;
    }
    if (elapsed > 0) {
        const Box old = m.previous;
        const Box now = m.target;
        m.rigid_velocity = {(now.x - old.x) / elapsed / now.w, -(now.y - old.y) / elapsed / now.h, 0};
        m.previous = now;
    }
    if (m.fallback) {
        m.fallback_time += elapsed;
        if (m.fallback_time >= FALLBACK_LENGTH) reset();
        return m.moving;
    }
    if (elapsed > 0) {
        m.t += elapsed;
#ifdef HYPRIMATE_CLOTH_RESIZE
        if (m.debt_head - m.debt_tail == m.debt.size()) {
            m.debt_failure = true;
            reset();
            return false;
        }
        m.debt[m.debt_head++ % m.debt.size()] = {.time = m.t, .box = m.target, .movement = m.params};
        unsigned budget = static_cast<unsigned>(MAX_STEPS_PER_JOB);
        while (m.debt_tail != m.debt_head) {
            const auto &target = m.debt[m.debt_tail % m.debt.size()];
            const double before = m.stepper->time();
            const auto result = m.stepper->advance_to(target,
                [&](double time, std::span<const cloth::Point> positions,
                    std::span<const cloth::Point> velocities, Vec3 rigid, Vec3 publish_velocity) {
                    m.snapshot_rigid_velocity = rigid;
                    m.publish_velocity = publish_velocity;
                    return publish(time, positions, velocities) ? TerminalReason::Running
                                                                : TerminalReason::QueueOverflow;
                }, [] { return false; }, budget);
            const auto used = static_cast<unsigned>(std::llround((m.stepper->time() - before) / STEP_SECONDS));
            budget -= used;
            if (result != TerminalReason::Running) { m.run_finished = true; break; }
            if (m.stepper->previous().time != target.time) break;
            ++m.debt_tail;
        }
        if (m.t - m.stepper->time() > 0.25) { m.debt_failure = true; reset(); return false; }
#else
        // The native worker thread solves toward each posted target as fast as it can and the
        // display tolerates it running behind (MOVEMENT_LATENCY, then holding the newest pose).
        // A job has a fixed fuel budget, so it solves at most MAX_STEPS_PER_JOB steps; at 60 Hz
        // that is exactly the two steps a frame owes. A longer frame leaves the remainder to
        // the next job, solved toward a target on the same straight path.
        MovementTarget target{.time = m.t, .box = m.target, .movement = m.params};
        const MovementTarget &previous = m.stepper->previous();
        const double horizon = m.stepper->time() + (MAX_STEPS_PER_JOB * STEP_SECONDS);
        if (horizon < target.time - 1e-10 && target.time > previous.time) {
            const double fraction = (horizon - previous.time) / (target.time - previous.time);
            target.box = {previous.box.x + (fraction * (target.box.x - previous.box.x)),
                previous.box.y + (fraction * (target.box.y - previous.box.y)),
                previous.box.w + (fraction * (target.box.w - previous.box.w)),
                previous.box.h + (fraction * (target.box.h - previous.box.h))};
            target.time = horizon;
        }
        const auto result = m.stepper->advance_to(target,
            [&](double time, std::span<const cloth::Point> positions,
                std::span<const cloth::Point> velocities, Vec3 rigid, Vec3 publish_velocity) {
                m.snapshot_rigid_velocity = rigid;
                m.publish_velocity = publish_velocity;
                return publish(time, positions, velocities) ? TerminalReason::Running
                                                            : TerminalReason::QueueOverflow;
            },
            [] { return false; });
        if (result != TerminalReason::Running) m.run_finished = true;
#endif
    }
    const double wanted = std::max(0.0, m.t - MOVEMENT_LATENCY);
    consume_movement(wanted);
    m.settling = m.t - m.last_motion >= 0.5
#ifdef HYPRIMATE_CLOTH_RESIZE
        && m.debt_head == m.debt_tail
#endif
        ;
    if (m.run_finished || m.settling) start_fallback();
    return m.moving;
}

// Project the binary32 checkpoint pose using the shared normalized sheet layout.
bool project(const HyprimateWindowObservationV1 &observation) {
    Model &m = *model;
    const Box capture = box(observation.capture);
    if (!finite_box(capture)) return false;
    SheetGrid world{}, velocity{};
    sample_vertices(world, velocity);
    const float alpha = static_cast<float>(opacity());
    if (!handoff::encode(world, velocity, alpha,
            static_cast<float>(m.params.springiness), m.serial, m.checkpoint)) return false;
    for (auto &position : world) position = {position.x, -position.y - 0.5, position.z};
    project_normalized_sheet(world, m.normalized);
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0] = m.normalized.min_position.x;
    pose.bounds[1] = m.normalized.min_position.y;
    pose.bounds[2] = m.normalized.max_position.x - pose.bounds[0];
    pose.bounds[3] = m.normalized.max_position.y - pose.bounds[1];
    if (hyprimate_window_pose_result(&pose) != 0) return false;
    const std::array<float, 4> material{alpha,
        static_cast<float>(m.params.shading), static_cast<float>(m.params.shine), 0.F};
    return hyprimate_window_stage_output(0, m.normalized.vertices.data(), sizeof(m.normalized.vertices)) == 0 &&
           hyprimate_window_stage_output(1, m.normalized.indices.data(), sizeof(m.normalized.indices)) == 0 &&
           hyprimate_window_stage_output(2, material.data(), sizeof(material)) == 0 &&
           hyprimate_worker_stage_handoff(m.checkpoint.data(), m.checkpoint.size()) == 0;
}

constexpr std::uint32_t TRANSLATED = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
}  // namespace

extern "C" HYPRIMATE_ENTRY("simulate") std::int32_t simulate() {
    HyprimateWindowWorkerJobV1 job{};
    if (hyprimate_worker_job(&job) != 0 || job.reserved != 0 || !std::isfinite(job.advance_s) ||
        job.advance_s < 0 || job.advance_s > 0.05 || job.observation.delta_s != 0) return -1;
    const auto &observation = job.observation;
    HyprimateWindowWorkerPublicationV3 publication{};
    if (hyprimate_worker_publication(&publication) != 0 || publication.reserved ||
        publication.open_to_close || publication.rollback_serial || publication.publish_eligible > 1) return -1;
    const Box capture = box(observation.capture);
    ClothMovementParams params{};
    if (!read_params(params) || !sanitize(params)) return -1;
    if (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN) {
        if (model || job.advance_s != 0 || (observation.motion_flags & TRANSLATED) != TRANSLATED ||
#ifndef HYPRIMATE_CLOTH_RESIZE
            (observation.motion_flags & HYPRIMATE_WINDOW_RESIZED) ||
#endif
            !finite_box(capture)) return -1;
        model = new (storage) Model{};
        model->serial = job.serial;
        model->width = capture.w;
        model->height = capture.h;
        if (!begin_movement(params, observation.acquisition_seed, box(observation.motion_from_capture))) {
            model = nullptr;
            return -1;
        }
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE) {
        if (!model || job.serial <= model->serial ||
#ifndef HYPRIMATE_CLOTH_RESIZE
            capture.w != model->width || capture.h != model->height ||
            (observation.motion_flags & HYPRIMATE_WINDOW_RESIZED) ||
#endif
            !finite_box(capture)) return -1;
        model->serial = job.serial;
        // ClothLiveStyle.cpp advance().
        if (!same(params, model->params)) {
            model->params = params;
        }
        if (observation.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
            update_movement(box(observation.motion_capture), job.advance_s);
        }
        if (active()) advance(job.advance_s);
#ifdef HYPRIMATE_CLOTH_RESIZE
        if (model->debt_failure) return -1;
#endif
        if (!active()) {
            model->~Model();
            model = nullptr;
            const HyprimateWindowWorkerResultV1 done{HYPRIMATE_WINDOW_WORKER_COMPLETE, 0};
            return hyprimate_worker_result(&done);
        }
    } else {
        return -1;
    }
    if (!project(observation)) return -1;
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE, 0};
    return hyprimate_worker_result(&result);
}
