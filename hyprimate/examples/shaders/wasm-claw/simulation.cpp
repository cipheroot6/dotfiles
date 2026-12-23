#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include "ClawModel.hpp"
#include "hyprimate_window_v1.h"

namespace {
// Read indices are in ascending name order; Project writes its own slot 0.
enum Parameter : std::uint32_t { Air, BackColor, Curl, Fling, Fray, GashWidth, Gravity, Hang, ShredCount, Spin, Swipes, Talons };
constexpr std::uint32_t SHRED_BYTES = 20 * sizeof(float);
struct State {
    claw::ClawModel model;
    claw::Emission emission;
    HyprimateWindowObservationV1 projection{};
    bool begun = false;
};
static_assert(sizeof(claw::Emission::cuts) == 880 && sizeof(claw::Emission::shreds) == 10240 && SHRED_BYTES == 80);
alignas(State) std::byte storage[sizeof(State)];
State *state;

claw::Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }
bool same(const double (&a)[4], const double (&b)[4]) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}
bool admissible(const HyprimateWindowObservationV1 &o) {
    return o.event == HYPRIMATE_CLOSE && o.previous_event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT &&
        (o.flags & HYPRIMATE_WINDOW_DYING) &&
        !(o.flags & (HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY | HYPRIMATE_WINDOW_WORKSPACE_MOVING |
            HYPRIMATE_WINDOW_WORKSPACE_BYPASS)) && std::isfinite(o.scale) && o.scale > 0;
}
bool read_float(Parameter index, double &result) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(index, &value) != 0 || value.type != HYPRIMATE_FLOAT) return false;
    result = std::bit_cast<float>(value.words[0]);
    return std::isfinite(result);
}
bool read_int(Parameter index, int &result) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(index, &value) != 0 || value.type != HYPRIMATE_INT) return false;
    result = std::bit_cast<std::int32_t>(value.words[0]);
    return true;
}
int set_int(std::uint32_t slot, std::uint32_t count) {
    const HyprimateParameterV1 value{HYPRIMATE_INT, 0, {count, 0, 0, 0}};
    return hyprimate_set_parameter(slot, &value);
}
}

extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    state = new (storage) State{};
    return 0;
}

extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    if (!state || hyprimate_window_observation(&o) != 0 || o.phase != HYPRIMATE_WINDOW_OBSERVE || !admissible(o)) return -1;
    const bool entry = o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY;
    if (!state->begun) {
        claw::ClawParams p;
        if (!entry || !read_float(Air, p.air) || !read_float(Curl, p.curl) || !read_float(Fling, p.fling) ||
            !read_float(GashWidth, p.gash_width) || !read_float(Gravity, p.gravity) || !read_float(Hang, p.hang) ||
            !read_float(Spin, p.spin) || !read_int(Swipes, p.swipes) || !read_int(Talons, p.talons) ||
            !state->model.start(box(o.capture), box(o.screen), o.requested_duration_s, p, o.event_seed)) return -1;
        state->begun = true;
    } else if (entry || !same(o.capture, state->projection.capture) || !same(o.screen, state->projection.screen)) {
        return -1;
    }
    state->model.advance(o.delta_s);
    state->projection = o;
    state->projection.phase = HYPRIMATE_WINDOW_PROJECT;
    state->projection.delta_s = 0;
    HyprimateWindowStepResultV1 result{};
    result.status = state->model.complete() ? HYPRIMATE_WINDOW_COMPLETE : HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() {
    HyprimateWindowObservationV1 o{};
    // The wire record has no padding; only phase and delta change for a fixed Close.
    if (!state || !state->begun || state->model.complete() || hyprimate_window_observation(&o) != 0 ||
        std::memcmp(&o, &state->projection, sizeof(o)) != 0) return -1;
    auto &out = state->emission;
    state->model.emit(out);
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0] = out.bounds.x;
    pose.bounds[1] = out.bounds.y;
    pose.bounds[2] = out.bounds.w;
    pose.bounds[3] = out.bounds.h;
    pose.progress = state->model.progress();
    return hyprimate_window_stage_output(0, out.cuts.data(), sizeof(out.cuts)) ||
        hyprimate_window_stage_output(1, out.count ? out.shreds.data() : nullptr, out.count * SHRED_BYTES) ||
        set_int(0, out.count) || hyprimate_window_pose_result(&pose);
}
