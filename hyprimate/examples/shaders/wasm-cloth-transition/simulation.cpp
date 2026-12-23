// The ordinary Open/Close worker uses the same fixed transition step and playback as native
// Cloth. A v3 owner-draw receipt, not the newest speculative solve, selects a continuation.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <utility>

#include "hyprimate_window_worker_v3.h"
#include "hyprimate_wasm_v1.h"
#include "window/cloth/ClothHandoff.hpp"

namespace {
using namespace hyprimate;
using namespace hyprimate::cloth_detail;

struct State {
    SheetGrid start{}, velocity{};
    std::optional<TransitionStepper> stepper;
    std::array<TransitionFrame, 2> frames{};
    unsigned first = 0;
    int last_frame = 0, outside_frame = TRANSITION_FRAMES;
    unsigned relax = 0;
    double time = 0, wanted = 0, rate = 1, initial_opacity = 1, springiness = 0;
    ClothParams params{};
    std::array<std::uint32_t, 4> words{};
    Box capture{}, screen{};
    Edge edge = Edge::Bottom;
    Transition kind = Transition::Open;
    std::uint64_t serial = 0, candidate_serial = 0, drawn_serial = 0;
    handoff::Buffer candidate{}, incoming{};
    std::array<handoff::Buffer, 8> drawn{};
    std::array<std::uint64_t, 8> drawn_serials{};
    NormalizedSheet sheet{};
    bool ready = false;
};
alignas(State) std::byte storage[sizeof(State)];
State *state = nullptr;

Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }
bool same_box(Box a, Box b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
bool edge(std::uint32_t value, Edge &out) {
    switch (value) {
        case HYPRIMATE_WINDOW_EDGE_TOP: out = Edge::Top; return true;
        case HYPRIMATE_WINDOW_EDGE_BOTTOM: out = Edge::Bottom; return true;
        case HYPRIMATE_WINDOW_EDGE_LEFT: out = Edge::Left; return true;
        case HYPRIMATE_WINDOW_EDGE_RIGHT: out = Edge::Right; return true;
        default: return false;
    }
}
bool parameters(const HyprimateWindowObservationV1 &o, ClothParams &params,
    std::array<std::uint32_t, 4> &words) {
    if (!std::isfinite(o.requested_duration_s) || o.requested_duration_s <= 0 ||
        !std::isfinite(TRANSITION_LENGTH / o.requested_duration_s)) return false;
    params.duration = o.requested_duration_s;
    for (std::uint32_t i = 0; i < words.size(); ++i) {
        HyprimateParameterV1 value{};
        if (hyprimate_parameter(i, &value) != 0 || value.type != HYPRIMATE_FLOAT) return false;
        words[i] = value.words[0];
        const float f = std::bit_cast<float>(words[i]);
        if (!std::isfinite(f) || f < 0 || f > 1) return false;
    }
    params.flutter = std::bit_cast<float>(words[0]);
    params.shading = std::bit_cast<float>(words[1]);
    params.shine = std::bit_cast<float>(words[2]);
    params.variation = std::bit_cast<float>(words[3]);
    return true;
}

bool begin(const HyprimateWindowObservationV1 &o, const ClothParams &params,
    const std::array<std::uint32_t, 4> &words, bool inherited, std::uint64_t inherited_serial) {
    State &s = *state;
    if (!valid_box(box(o.capture)) || !valid_box(box(o.screen)) || !edge(o.edge, s.edge)) return false;
    s.capture = box(o.capture);
    s.screen = box(o.screen);
    s.kind = o.event == HYPRIMATE_OPEN ? Transition::Open : Transition::Close;
    s.params = params;
    s.words = words;
    s.time = s.wanted = 0;
    s.rate = TRANSITION_LENGTH / params.duration;
    s.initial_opacity = 1;
    s.springiness = 0;
    s.first = 0;
    s.last_frame = 0;
    s.outside_frame = TRANSITION_FRAMES;
    s.relax = 0;
    s.ready = false;
    if (inherited) {
        if (!handoff::decode(s.incoming, inherited_serial, s.start, s.velocity,
                s.initial_opacity, s.springiness)) return false;
    } else {
        s.start = s.kind == Transition::Open ? curtain_grid() : rest_grid();
        s.velocity = {};
    }
    const double maximum = scale_inherited_velocity(s.velocity, s.rate);
    HyprimateWindowWorkerObstaclesV3 obstacle_wire{};
    if (hyprimate_worker_obstacles(&obstacle_wire) != 0 || obstacle_wire.reserved ||
        obstacle_wire.count > HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES) return false;
    std::array<Box, HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES> boxes{};
    for (std::size_t i = 0; i < obstacle_wire.count; ++i) {
        const auto &v = obstacle_wire.boxes[i];
        boxes[i] = {v[0], v[1], v[2], v[3]};
        if (!valid_box(boxes[i])) return false;
    }
    for (std::size_t i = obstacle_wire.count; i < boxes.size(); ++i)
        for (double lane : obstacle_wire.boxes[i]) if (lane != 0) return false;
    std::vector<Box> obstacles;
    collect_obstacles(obstacles, std::span(boxes).first(obstacle_wire.count), s.capture, s.kind, s.edge);
    const Vec3 travel = s.kind == Transition::Close ? close_travel(s.capture, s.screen, s.edge) : Vec3{};
    s.stepper.reset();
    s.stepper.emplace(s.kind, s.start, s.velocity, TRANSITION_LENGTH, travel, maximum,
        s.springiness, transition_drive(params, o.event_seed), obstacles);
    if (s.kind == Transition::Close) {
        if (!s.stepper->record(s.frames[0])) return false;
        if (s.stepper->outside(s.capture, s.screen, s.edge)) s.outside_frame = 0;
        s.ready = true;
    }
    return true;
}

bool solve_next() {
    State &s = *state;
    const int next = s.last_frame + 1;
    if (next >= TRANSITION_FRAMES || !s.stepper->step(next)) return false;
    const unsigned destination = s.last_frame == 0 ? 1 : s.first;
    if (!s.stepper->record(s.frames[destination])) return false;
    if (s.kind == Transition::Close && s.outside_frame == TRANSITION_FRAMES &&
        s.stepper->outside(s.capture, s.screen, s.edge)) s.outside_frame = next;
    if (s.last_frame > 0) s.first = 1 - s.first;
    s.last_frame = next;
    return true;
}

bool sample(SheetGrid &positions, SheetGrid &velocities) {
    State &s = *state;
    if (s.last_frame == 0) {
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const auto &v = s.frames[0][i];
            positions[i] = {v.position.x, v.position.y, v.position.z};
            velocities[i] = {v.velocity.x, v.velocity.y, v.velocity.z};
        }
    } else {
        sample_transition(s.frames[s.first], s.frames[1 - s.first],
            s.time - (s.last_frame - 1) * STEP_SECONDS, positions, velocities);
    }
    if (s.kind == Transition::Open) settle_open(positions, velocities, s.time, TRANSITION_LENGTH);
    for (auto &v : velocities) v = mul(v, s.rate);
    return true;
}

bool project(const HyprimateWindowObservationV1 &o, bool candidate) {
    State &s = *state;
    SheetGrid world{}, velocity{};
    if (!sample(world, velocity)) return false;
    const float alpha = static_cast<float>(transition_opacity(s.kind, s.time, TRANSITION_LENGTH,
        s.initial_opacity, s.outside_frame));
    // The rendered pose and a possible continuation use identical binary32 samples.
    handoff::Buffer &checkpoint = candidate ? s.candidate : s.incoming;
    if (!handoff::encode(world, velocity, alpha, static_cast<float>(s.springiness), s.serial, checkpoint)) return false;
    for (auto &p : world) p = {p.x, -p.y - .5, p.z};
    project_normalized_sheet(world, s.sheet);
    const Box capture = box(o.capture);
    HyprimateWindowPoseResultV1 pose{};
    pose.progress = 1;
    pose.bounds[0] = capture.w * (.5 + s.sheet.min_position.x) - 4;
    pose.bounds[1] = capture.h * (.5 + s.sheet.min_position.y) - 4;
    pose.bounds[2] = std::max(1.0, capture.w * (s.sheet.max_position.x - s.sheet.min_position.x)) + 8;
    pose.bounds[3] = std::max(1.0, capture.h * (s.sheet.max_position.y - s.sheet.min_position.y)) + 8;
    const std::array<float, 4> material{alpha,
        static_cast<float>(s.params.shading), static_cast<float>(s.params.shine), 0};
    if (hyprimate_window_stage_output(0, s.sheet.vertices.data(), sizeof(s.sheet.vertices)) != 0 ||
        hyprimate_window_stage_output(1, s.sheet.indices.data(), sizeof(s.sheet.indices)) != 0 ||
        hyprimate_window_stage_output(2, material.data(), sizeof(material)) != 0 ||
        hyprimate_window_pose_result(&pose) != 0) return false;
    if (candidate) s.candidate_serial = s.serial;
    return true;
}

bool empty_pose(const HyprimateWindowObservationV1 &o) {
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[2] = o.capture[2];
    pose.bounds[3] = o.capture[3];
    return hyprimate_window_stage_output(0, nullptr, 0) == 0 &&
        hyprimate_window_stage_output(1, nullptr, 0) == 0 &&
        hyprimate_window_stage_output(2, nullptr, 0) == 0 && hyprimate_window_pose_result(&pose) == 0;
}
}

extern "C" HYPRIMATE_ENTRY("simulate") std::int32_t simulate() {
    HyprimateWindowWorkerJobV1 job{};
    HyprimateWindowWorkerPublicationV3 publication{};
    if (hyprimate_worker_job(&job) != 0 || hyprimate_worker_publication(&publication) != 0 ||
        job.reserved || publication.reserved || publication.publish_eligible > 1 || publication.open_to_close > 1 ||
        !std::isfinite(job.advance_s) || job.advance_s < 0 || job.advance_s > .05 || job.observation.delta_s != 0)
        return -1;
    const auto &o = job.observation;
    if (o.event != HYPRIMATE_OPEN && o.event != HYPRIMATE_CLOSE) return -1;
    ClothParams params;
    std::array<std::uint32_t, 4> words{};
    if (!parameters(o, params, words)) return -1;
    if (state && state->kind == Transition::Open && publication.last_drawn_serial &&
        publication.last_drawn_serial != state->drawn_serial) {
        if (publication.last_drawn_serial != state->candidate_serial) return -1;
        std::size_t slot = state->drawn_serials.size();
        for (std::size_t i = 0; i < state->drawn_serials.size(); ++i) {
            if (!state->drawn_serials[i]) { slot = i; break; }
            if (publication.retain_from_serial &&
                state->drawn_serials[i] < publication.retain_from_serial &&
                (slot == state->drawn_serials.size() ||
                 state->drawn_serials[i] < state->drawn_serials[slot])) slot = i;
        }
        if (slot == state->drawn_serials.size()) {
            slot = 0;
            for (std::size_t i = 1; i < state->drawn_serials.size(); ++i)
                if (state->drawn_serials[i] < state->drawn_serials[slot]) slot = i;
        }
        state->drawn[slot].swap(state->candidate);
        state->drawn_serials[slot] = state->candidate_serial;
        state->drawn_serial = std::exchange(state->candidate_serial, 0);
    }
    if (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN) {
        if (state || publication.open_to_close || job.advance_s != 0) return -1;
        state = new (storage) State{};
        state->serial = job.serial;
        bool inherited = false;
        if (o.event == HYPRIMATE_CLOSE) {
            const int received = hyprimate_worker_read_handoff(state->incoming.data(), state->incoming.size());
            if (received < 0 || received > 1 || (received == 1 && publication.last_drawn_serial)) return -1;
            inherited = received == 0;
        }
        if (!begin(o, params, words, inherited, publication.last_drawn_serial)) return -1;
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE && publication.open_to_close) {
        const auto serial = publication.rollback_serial;
        if (!state || state->kind != Transition::Open || o.event != HYPRIMATE_CLOSE ||
            job.serial <= state->serial || job.advance_s != 0 || !serial) return -1;
        std::size_t slot = state->drawn_serials.size();
        for (std::size_t i = 0; i < state->drawn_serials.size(); ++i)
            if (state->drawn_serials[i] == serial) { slot = i; break; }
        if (slot == state->drawn_serials.size()) return -1;
        state->incoming.swap(state->drawn[slot]);
        state->candidate_serial = state->drawn_serial = 0;
        state->serial = job.serial;
        if (!begin(o, params, words, true, serial)) return -1;
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE) {
        if (!state || job.serial <= state->serial || words != state->words ||
            o.event != (state->kind == Transition::Open ? HYPRIMATE_OPEN : HYPRIMATE_CLOSE) ||
            !same_box(box(o.capture), state->capture) || !same_box(box(o.screen), state->screen))
            return -1;
        state->serial = job.serial;
        if (!state->ready) {
            if (state->relax < OPEN_RELAX_STEPS) {
                state->stepper->relax_open();
                ++state->relax;
                if (state->relax == OPEN_RELAX_STEPS) {
                    state->stepper->finish_open_relaxation();
                    if (!state->stepper->record(state->frames[0])) return -1;
                    state->ready = true;
                }
            }
        } else {
            state->wanted = std::min(TRANSITION_LENGTH, state->wanted + job.advance_s * state->rate);
            if (state->wanted > state->last_frame * STEP_SECONDS + 1e-10 &&
                state->last_frame + 1 < TRANSITION_FRAMES && !solve_next()) return -1;
            state->time = std::min(state->wanted, state->last_frame * STEP_SECONDS);
            if (state->wanted - state->time > .25) return -1;
            if (state->time >= TRANSITION_LENGTH - 1e-10) {
                const HyprimateWindowWorkerResultV1 done{HYPRIMATE_WINDOW_WORKER_COMPLETE, 0};
                return hyprimate_worker_result(&done);
            }
        }
    } else return -1;
    const bool candidate = state->kind == Transition::Open && publication.publish_eligible && state->ready;
    if (candidate && state->candidate_serial) return -1;
    if (!(state->ready ? project(o, candidate) : empty_pose(o))) return -1;
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE, 0};
    return hyprimate_worker_result(&result);
}
