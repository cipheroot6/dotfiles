#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>

#include "hyprimate_window_v1.h"
#include "window/construction/ConstructionCloseSite.hpp"
#include "window/construction/ConstructionMotionSite.hpp"
#include "window/construction/ConstructionPublication.hpp"
#include "window/construction/ConstructionSite.hpp"

using namespace hyprimate;

namespace {
using construction::MotionSite;
using construction::TransportVariant;
using CloseMesh = construction::studies::RegionalClose::Frame;
enum Parameter : std::uint32_t { Count, Geometry, Identity, MeshCount, Transport, WorkerSize };
struct Instance {
    std::array<float, 4> origin, u, v, uv, tint;
};
struct Vertex {
    std::array<float, 3> position;
    std::array<float, 2> source;
};
static_assert(sizeof(Instance) == 80 && sizeof(Vertex) == 20);
struct Close {
    construction::CloseSite site;
    CloseMesh mesh;
    ConstructionBatch effects;
    std::array<Vertex, CloseMesh::MAX_TRIANGLES * 3> vertices;
    Close() noexcept {}
};
struct State {
    std::optional<ConstructionSite> open;
    std::optional<MotionSite> motion;
    std::optional<Close> close;
    std::array<Instance, 512> instances;
    animation::Frame frame{};
    Box body{}, capture{}, screen{}, work_area{};
    double scale = 0;
    float worker_size = 0;
    TransportVariant transport = TransportVariant::Native;
    bool driven = false;
    std::uint32_t event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    std::uint32_t previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    std::uint64_t acquisition_seed = 0, observed_tick = 0, projected_tick = 0;
};
alignas(State) std::byte storage[sizeof(State)];
State *state;
// Opt-in rejection diagnostics: with HYPRIMATE_CONSTRUCTION_DIAG the guest
// returns a distinct negative code per rejection guard (the host treats any
// nonzero status identically and logs the number); without it every code is
// -1, so behavior is unchanged. No guard logic depends on these values.
#ifdef HYPRIMATE_CONSTRUCTION_DIAG
constexpr int REJECT_OBSERVE = -101, REJECT_STALL = -102, REJECT_SEQUENCE = -103;
constexpr int REJECT_OPEN_ENABLED = -201, REJECT_OPEN_SIZE = -202, REJECT_OPEN_FIXED = -203,
    REJECT_OPEN_ENCLOSES = -204, REJECT_OPEN_INACTIVE = -205, REJECT_OPEN_BODY = -206,
    REJECT_OPEN_LIVE_FIXED = -207, REJECT_OPEN_LIVE_ENCLOSES = -208, REJECT_OPEN_OVERFLOW = -209;
constexpr int REJECT_MOTION_ENABLED = -301, REJECT_MOTION_VISIBLE = -302, REJECT_MOTION_FIXED = -303,
    REJECT_MOTION_SHIFTED = -304, REJECT_MOTION_MOVE_HELD = -305, REJECT_MOTION_RESIZE_HELD = -306,
    REJECT_MOTION_ENTRY = -307, REJECT_MOTION_RETAINED = -308, REJECT_MOTION_CREATE = -309,
    REJECT_MOTION_SAMPLE = -310, REJECT_MOTION_ADMITS = -311, REJECT_MOTION_FROM_FIXED = -312,
    REJECT_MOTION_RESIZE_SHAPE = -313, REJECT_MOTION_INSETS = -314, REJECT_MOTION_ADVANCE_INSETS = -315,
    REJECT_MOTION_LAYOUT = -316, REJECT_MOTION_INTERRUPTED = -317;
#else
constexpr int REJECT_OBSERVE = -1, REJECT_STALL = -1, REJECT_SEQUENCE = -1;
constexpr int REJECT_OPEN_ENABLED = -1, REJECT_OPEN_SIZE = -1, REJECT_OPEN_FIXED = -1,
    REJECT_OPEN_ENCLOSES = -1, REJECT_OPEN_INACTIVE = -1, REJECT_OPEN_BODY = -1,
    REJECT_OPEN_LIVE_FIXED = -1, REJECT_OPEN_LIVE_ENCLOSES = -1, REJECT_OPEN_OVERFLOW = -1;
constexpr int REJECT_MOTION_ENABLED = -1, REJECT_MOTION_VISIBLE = -1, REJECT_MOTION_FIXED = -1,
    REJECT_MOTION_SHIFTED = -1, REJECT_MOTION_MOVE_HELD = -1, REJECT_MOTION_RESIZE_HELD = -1,
    REJECT_MOTION_ENTRY = -1, REJECT_MOTION_RETAINED = -1, REJECT_MOTION_CREATE = -1,
    REJECT_MOTION_SAMPLE = -1, REJECT_MOTION_ADMITS = -1, REJECT_MOTION_FROM_FIXED = -1,
    REJECT_MOTION_RESIZE_SHAPE = -1, REJECT_MOTION_INSETS = -1, REJECT_MOTION_ADVANCE_INSETS = -1,
    REJECT_MOTION_LAYOUT = -1, REJECT_MOTION_INTERRUPTED = -1;
#endif
int reject_code = -1;

Box box(const double (&a)[4]) { return {a[0], a[1], a[2], a[3]}; }
bool same(Box a, Box b) {
    constexpr double epsilon = 1e-7;
    return std::abs(a.x-b.x) <= epsilon && std::abs(a.y-b.y) <= epsilon &&
        std::abs(a.w-b.w) <= epsilon && std::abs(a.h-b.h) <= epsilon;
}
bool presentable(const HyprimateWindowObservationV1 &o, Box capture) {
    return is_usable(capture) && std::isfinite(o.scale) && o.scale > 0;
}

Box visible_crop(Box capture, Box screen) {
    const double left = std::max(capture.x, screen.x), top = std::max(capture.y, screen.y);
    const double right = std::min(capture.x + capture.w, screen.x + screen.w);
    const double bottom = std::min(capture.y + capture.h, screen.y + screen.h);
    return {left - capture.x, top - capture.y, right - left, bottom - top};
}
bool mapped_motion(std::uint32_t event) { return event == HYPRIMATE_MOVE || event == HYPRIMATE_RESIZE; }
bool same_scope(const HyprimateWindowObservationV1 &o) {
    // Scale changes revoke the host's source; output and workspace identity
    // are checked by the host before the observation is delivered.
    return o.acquisition_seed == state->acquisition_seed && o.scale == state->scale;
}
std::optional<float> worker_size() {
    HyprimateParameterV1 worker{};
    if (hyprimate_parameter(WorkerSize, &worker) != 0 || worker.type != HYPRIMATE_FLOAT)
        return std::nullopt;
    const auto value = std::bit_cast<float>(worker.words[0]);
    if (!std::isfinite(value) || value < 0 || value > 2) return std::nullopt;
    return value;
}
std::optional<TransportVariant> transport() {
    HyprimateParameterV1 parameter{};
    if (hyprimate_parameter(Transport, &parameter) != 0 || parameter.type != HYPRIMATE_INT)
        return std::nullopt;
    switch (parameter.words[0]) {
        case 0: return TransportVariant::Native;
        case 1: return TransportVariant::CrewCarry;
        case 2: return TransportVariant::Crane;
        case 3: return TransportVariant::PieceByPiece;
        default: return std::nullopt;
    }
}
const ConstructionBatch &mapped_batch() {
    return state->open ? state->open->batch() : state->motion->batch();
}
animation::Step motion_step(const HyprimateWindowObservationV1 &o) {
    animation::Step step{};
    step.elapsed = o.delta_s;
    step.body = box(o.body); step.capture = box(o.capture);
    step.screen = box(o.screen); step.work_area = box(o.work_area);
    step.movement_enabled = o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
    step.workspace_visible = o.flags & HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
    step.held = o.flags & HYPRIMATE_WINDOW_MOVE_HELD;
    step.resize_held = o.flags & HYPRIMATE_WINDOW_RESIZE_HELD;
    step.stalled = o.flags & HYPRIMATE_WINDOW_STALLED;
    step.dying = o.flags & HYPRIMATE_WINDOW_DYING;
    step.workspace_moving = o.flags & HYPRIMATE_WINDOW_WORKSPACE_MOVING;
    step.scale = o.scale;
    if (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
        step.motion = animation::Motion{
            .from_body = box(o.motion_from_body), .from_capture = box(o.motion_from_capture),
            .body = box(o.motion_body), .capture = box(o.motion_capture),
            .translated = bool(o.motion_flags & HYPRIMATE_WINDOW_TRANSLATED),
            .resized = bool(o.motion_flags & HYPRIMATE_WINDOW_RESIZED),
            .capture_changed = bool(o.motion_flags & HYPRIMATE_WINDOW_CAPTURE_CHANGED),
            .layout_animated = bool(o.motion_flags & HYPRIMATE_WINDOW_LAYOUT_ANIMATED),
            .workspace_moving = step.workspace_moving,
            .workspace_shifted = bool(o.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED),
            .sample_seconds = o.sample_s};
    }
    return step;
}
bool advance_alternate(animation::Step &step, animation::Frame &frame) {
    HyprimateWindowOutputLayoutV1 layout;
    if (hyprimate_window_output_layout(&layout) != 0 || layout.reserved ||
        !layout.count || layout.count > HYPRIMATE_WINDOW_MAX_OUTPUTS) {
        reject_code = REJECT_MOTION_LAYOUT; return false;
    }
    const auto owner = box(layout.owner);
    if (!is_usable(owner)) { reject_code = REJECT_MOTION_LAYOUT; return false; }
    std::array<Box, HYPRIMATE_WINDOW_MAX_OUTPUTS> outputs;
    bool found_owner = false;
    for (std::size_t i = 0; i < layout.count; ++i) {
        outputs[i] = box(layout.boxes[i]);
        if (!is_usable(outputs[i])) { reject_code = REJECT_MOTION_LAYOUT; return false; }
        found_owner |= outputs[i].x == owner.x && outputs[i].y == owner.y &&
            outputs[i].w == owner.w && outputs[i].h == owner.h;
    }
    if (!found_owner) { reject_code = REJECT_MOTION_LAYOUT; return false; }
    step.visible_output_owner = owner;
    step.visible_outputs = std::span(outputs).first(layout.count);
    frame = state->motion->advance(step);
    if (frame.interrupted) { reject_code = REJECT_MOTION_INTERRUPTED; return false; }
    return true;
}

int set_int(std::uint32_t slot, std::uint32_t n) {
    const HyprimateParameterV1 value{HYPRIMATE_INT, 0, {n, 0, 0, 0}};
    return hyprimate_set_parameter(slot, &value);
}
int set_geometry(float x, float y, float focal) {
    const HyprimateParameterV1 value{HYPRIMATE_VEC4, 0,
        {std::bit_cast<std::uint32_t>(x), std::bit_cast<std::uint32_t>(y),
         std::bit_cast<std::uint32_t>(focal), 0}};
    return hyprimate_set_parameter(Geometry, &value);
}
int stage_quads(const ConstructionBatch &batch, unsigned slot) {
    if (batch.overflow || batch.count > state->instances.size()) return -1;
    for (std::size_t i = 0; i < batch.count; ++i) {
        const auto &q = batch.quads[i]; auto &v = state->instances[i];
        v.origin = {q.origin[0], q.origin[1], q.origin[2], static_cast<float>(q.surface)};
        v.u = {q.u[0], q.u[1], q.u[2], 0};
        v.v = {q.v[0], q.v[1], q.v[2], 0};
        v.uv = q.uv;
        for (unsigned c = 0; c < 4; ++c) v.tint[c] = q.tint[c] / 255.f;
    }
    return hyprimate_window_stage_output(slot, batch.count ? state->instances.data() : nullptr,
        static_cast<std::uint32_t>(batch.count * sizeof(Instance))) ||
        set_int(Count, static_cast<std::uint32_t>(batch.count));
}

bool start_close(const HyprimateWindowObservationV1 &o, Box body, Box capture, bool retained) {
    const auto size = worker_size();
    if (!size) return false;
    const Box crop{0, 0, capture.w, capture.h};
    const ConstructionBatch *batch = nullptr;
    construction::Publication publication;
    std::optional<std::span<const ConstructionQuad>> visible;
    if (retained) {
        if (!same(body, state->body) || !same(capture, state->capture) ||
            (state->motion && state->motion->kind() == MotionSite::Kind::Crane)) return false;
        // A native identity interval uses the newly authorized Close snapshot,
        // not an earlier projected image. No presentation receipt is inferred.
        if (!state->frame.native_presentation) {
            std::uint64_t promoted = 0;
            if (hyprimate_window_last_promoted_tick(&promoted) != 0 || !promoted ||
                promoted != state->observed_tick || promoted != state->projected_tick) return false;
            batch = &mapped_batch();
            publication.remember(*batch, body, capture, crop);
            if (!publication.known) return false;
            visible = std::span(publication.faces).first(publication.count);
        }
    }
    auto &close = state->close.emplace().site;
    if (!close.start(body, capture, visible, o.event_seed, o.requested_duration_s, *size) ||
        (batch && !close.depart(*batch)) || !close.can_capture(visible_crop(capture, box(o.screen)), o.scale)) return false;
    state->open.reset();
    state->motion.reset();
    return true;
}

bool observe_close(const HyprimateWindowObservationV1 &o, Box body, Box capture,
    bool entry, bool retained, animation::Frame &frame) {
    if (!(o.flags & HYPRIMATE_WINDOW_DYING) || !presentable(o, capture)) return false;
    if (entry ? !start_close(o, body, capture, retained) :
            (!same(body, state->body) || !same(capture, state->capture))) return false;
    frame = state->close->site.advance({.elapsed = o.delta_s, .body = body, .capture = capture,
        .screen = box(o.screen), .dying = true});
    return !frame.interrupted;
}

bool observe_motion(const HyprimateWindowObservationV1 &o, Box body, Box capture,
    bool entry, bool retained, animation::Frame &frame) {
    const bool resize = o.event == HYPRIMATE_RESIZE;
    auto step = motion_step(o);
    if (!step.movement_enabled) { reject_code = REJECT_MOTION_ENABLED; return false; }
    if (!step.workspace_visible) { reject_code = REJECT_MOTION_VISIBLE; return false; }
    if (!presentable(o, capture)) { reject_code = REJECT_MOTION_FIXED; return false; }
    if (entry) {
        const auto size = worker_size();
        const auto variant = transport();
        if (!size || !variant) { reject_code = REJECT_MOTION_ENTRY; return false; }
        if (state->motion && (!retained || *variant != state->transport || *size != state->worker_size)) {
            reject_code = REJECT_MOTION_RETAINED; return false;
        }
        state->open.reset();
        state->transport = *variant;
        if (*variant == TransportVariant::Native) return true;
        // A held grab can arrive before any geometry moves (button press
        // first, motion later): there is no sample to admit yet. Stay
        // pending (native presentation) only while the grab is held;
        // the first admitted sample creates the site below. Released
        // with no sample ever admitted, the motion simply completes.
        if (!state->motion && !step.motion) {
            if (resize ? step.resize_held : step.held)
                frame = {.running = true, .native_presentation = true};
            return true;
        }
    } else if (!state->motion) {
        if (state->transport == TransportVariant::Native) return true;
        if (!step.motion) {
            // Pending only while held; a grab released without movement
            // completes (default frame) instead of deferring forever.
            if (resize ? step.resize_held : step.held)
                frame = {.running = true, .native_presentation = true};
            return true;
        }
    }
    if (!state->motion) {
        const auto size = worker_size();
        const auto variant = transport();
        if (!size || !variant || *variant != state->transport) {
            reject_code = REJECT_MOTION_CREATE; return false;
        }
        if (!step.motion) { reject_code = REJECT_MOTION_SAMPLE; return false; }
        if (!MotionSite::admits(*step.motion)) {
            reject_code = REJECT_MOTION_ADMITS; return false;
        }
        if (!presentable(o, step.motion->from_capture)) {
            reject_code = REJECT_MOTION_FROM_FIXED; return false;
        }
        state->motion.emplace(o.acquisition_seed, *variant, *size);
        state->worker_size = *size;
    }
    if ((!resize || (step.held && !step.resize_held)) &&
            (state->transport == TransportVariant::Crane || state->transport == TransportVariant::PieceByPiece))
        return advance_alternate(step, frame);
    frame = state->motion->advance(step);
    if (frame.interrupted) { reject_code = REJECT_MOTION_INTERRUPTED; return false; }
    return true;
}

bool observe_open(const HyprimateWindowObservationV1 &o, bool entry, Box &body, Box &capture,
    animation::Frame &frame, HyprimateWindowStepResultV1 &result) {
    if (!(o.flags & HYPRIMATE_WINDOW_OPEN_ENABLED)) {
        reject_code = REJECT_OPEN_ENABLED;
        return false;
    }
    if (entry) {
        const auto size = worker_size();
        body = box(o.goal_body); capture = box(o.rest_capture);
        if (!size) {
            reject_code = REJECT_OPEN_SIZE;
            return false;
        }
        if (!presentable(o, capture)) {
            reject_code = REJECT_OPEN_FIXED;
            return false;
        }
        state->motion.reset();
        state->open.emplace().build(body, capture, box(o.work_area),
            o.event_seed, o.requested_duration_s, *size);
        if (!state->open->active()) {
            reject_code = REJECT_OPEN_INACTIVE;
            return false;
        }
    } else {
        // Live ticks anchor on the goal/rest geometry admitted at entry,
        // not the presented body/capture: the compositor's own opening
        // animation presents fractional intermediate geometry, which the
        // native timeline ignores (it steps on elapsed + rest capture).
        // A changed goal still rejects; the host restarts the timeline
        // if the goal moves mid-open. Anchor on the entry-admitted
        // geometry (state->capture), not this tick's rest_capture: the
        // host recomputes rest from presented fractional margins.
        body = box(o.goal_body); capture = state->capture;
        if (!same(body, state->body)) {
            reject_code = REJECT_OPEN_BODY;
            return false;
        }
        if (!presentable(o, capture)) {
            reject_code = REJECT_OPEN_LIVE_FIXED;
            return false;
        }
    }
    auto &site = *state->open;
    site.step({.elapsed = o.delta_s, .capture = capture});
    const auto &batch = site.batch();
    if (batch.overflow) {
        reject_code = REJECT_OPEN_OVERFLOW;
        return false;
    }
    frame = {.running = site.active(), .bounds = site.bounds(),
        .native_presentation = site.active() && construction::is_capture_identity(batch, capture)};
    if (entry && frame.running && !frame.native_presentation) {
        result.action = HYPRIMATE_WINDOW_DRIVE;
        std::copy(std::begin(o.goal_body), std::end(o.goal_body), std::begin(result.body));
        state->driven = true;
    }
    return true;
}

bool project_close(unsigned &identity, unsigned &count) {
    auto &close = *state->close;
    if (!close.site.emit(visible_crop(state->capture, state->screen), close.mesh, close.effects))
        return false;
    const auto faces = close.mesh.source_faces();
    const auto vertices = close.mesh.source_vertices();
    if (faces.size() * 3 > close.vertices.size()) return false;
    identity = 1;
    for (const auto &v : vertices)
        identity &= v.position.x == v.source.x && v.position.y == v.source.y && v.position.z == 0;
    for (const auto &face : faces) for (const auto index : face) {
        if (index >= vertices.size()) return false;
        const auto &v = vertices[index];
        close.vertices[count++] = {{float(v.position.x), float(v.position.y), float(v.position.z)},
            {float(v.source.x), float(v.source.y)}};
    }
    return hyprimate_window_stage_output(0, count ? close.vertices.data() : nullptr,
        static_cast<std::uint32_t>(count * sizeof(Vertex))) == 0;
}

int project_pose(bool mesh) {
    HyprimateWindowObservationV1 o{};
    if (!state || hyprimate_window_observation(&o) != 0) return -1;
    const bool closing = o.event == HYPRIMATE_CLOSE;
    // Open projects anchor on the entry-admitted goal/rest geometry;
    // the presented body/capture are fractional mid-open-animation.
    // Other events keep presented-geometry semantics.
    const bool opening = o.event == HYPRIMATE_OPEN;
    const Box expected_body = opening ? box(o.goal_body) : box(o.body);
    const Box expected_capture = opening ? state->capture : box(o.capture);
    if (o.tick != state->observed_tick ||
        o.event != state->event || !same_scope(o) || !same(box(o.screen), state->screen) ||
        !same(box(o.work_area), state->work_area) || !state->frame.running ||
        state->frame.native_presentation ||
        !presentable(o, expected_capture) ||
        !same(expected_body, state->body) || !same(expected_capture, state->capture)) return -1;
    if (closing && !mesh) return -1;
    if (mesh) {
        unsigned on_grid = 0, count = 0;
        if (closing ? !project_close(on_grid, count) :
                hyprimate_window_stage_output(0, nullptr, 0) != 0) return -1;
        if (set_int(Identity, on_grid) || set_int(MeshCount, count)) return -1;
    }
    const auto &batch = closing ? state->close->effects : mapped_batch();
    const auto bounds = state->frame.bounds;
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0] = bounds.x; pose.bounds[1] = bounds.y;
    pose.bounds[2] = bounds.w; pose.bounds[3] = bounds.h;
    const float px = static_cast<float>(state->body.x - state->capture.x + state->body.w * .5);
    const float py = static_cast<float>(state->body.y - state->capture.y + state->body.h * .5);
    const float focal = static_cast<float>(1.0 / (4 * std::max({state->body.w, state->body.h, 64.0})));
    if (stage_quads(batch, mesh ? 1 : 0) || set_geometry(px, py, focal) ||
        hyprimate_window_pose_result(&pose)) return -1;
    state->projected_tick = o.tick;
    return 0;
}
}

extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    state = new (storage) State{};
    return 0;
}

extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    reject_code = -1;
    if (!state || hyprimate_window_observation(&o) != 0) return REJECT_OBSERVE;
    if ((o.flags & (HYPRIMATE_WINDOW_STALLED | HYPRIMATE_WINDOW_WORKSPACE_MOVING |
            HYPRIMATE_WINDOW_WORKSPACE_BYPASS)) || o.delta_s > STALL_SECONDS) return REJECT_STALL;
    const bool entry = o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY;
    const bool retained = o.flags & HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
    const bool fresh = state->event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    if (fresh ? (!entry || retained || o.previous_event != HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT) :
            (!same_scope(o) || (entry ? (!retained || o.previous_event != state->event ||
                o.event == state->event || state->event == HYPRIMATE_CLOSE || o.event == HYPRIMATE_OPEN) :
                (retained || o.event != state->event || o.previous_event != state->previous_event))))
        return REJECT_SEQUENCE;
    Box body = box(o.body), capture = box(o.capture);
    animation::Frame frame{};
    HyprimateWindowStepResultV1 result{};
    if (o.event == HYPRIMATE_CLOSE) {
        if (!observe_close(o, body, capture, entry, retained, frame)) return -1;
    } else {
        if (o.flags & HYPRIMATE_WINDOW_DYING) return -1;
        if (mapped_motion(o.event)) {
            if (!observe_motion(o, body, capture, entry, retained, frame)) return reject_code;
        } else if (o.event != HYPRIMATE_OPEN) {
            return -1;
        } else if (!observe_open(o, entry, body, capture, frame, result)) {
            return reject_code;
        }
        if (state->driven && result.action != HYPRIMATE_WINDOW_DRIVE) {
            result.action = HYPRIMATE_WINDOW_RELEASE;
            state->driven = false;
        }
    }
    result.status = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
        frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
    if (hyprimate_window_step_result(&result)) return -1;
    if (fresh) {
        state->acquisition_seed = o.acquisition_seed;
        state->scale = o.scale;
    }
    state->work_area = box(o.work_area);
    state->screen = box(o.screen);
    state->event = o.event;
    state->previous_event = o.previous_event;
    state->observed_tick = o.tick;
    state->body = body;
    state->capture = capture;
    state->frame = frame;
    return 0;
}

extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() { return project_pose(true); }
extern "C" HYPRIMATE_ENTRY("project_mapped") std::int32_t project_mapped() { return project_pose(false); }
