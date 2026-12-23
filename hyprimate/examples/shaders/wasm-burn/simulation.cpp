#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>

#include "hyprimate_window_v1.h"
#include "hyprimate_continuation_v1.h"
#include "ground_record.hpp"
#include "window/burn/BurnDynamics.hpp"
#include "window/burn/BurnParticleGeometry.hpp"

using namespace hyprimate;
namespace {
// Input and Project parameter slots are sorted independently by name.
enum Input : std::uint32_t { BodyCapture, Closing, Consume, Curl, DebrisDirection, EmberDensity, FlatCount,
    FragmentDensity, GravityStrength, GridCount, HealingDuration, MaterialCurl, OpeningRim, ParticleCount, ScorchLifetime,
    ScorchOpacity, SeedPhase, SmokeDensity, Threshold, Variation, VisualCount, VisualLogicalScreen,
    WindDirection, WindStrength };
enum Project : std::uint32_t { OutBodyCapture, OutClosing, OutFlat, OutGrid, OutCurl, OutCount, OutSeed, OutThreshold };
struct Vertex { float x, y, z, u, v, local_u, local_v, nx, ny, nz, kind, heat, opacity, age; };
// The flat quad and the 96x96 sheet grid are immutable GPU data (sheet-vertices.f32le); only
// the detached debris is staged each frame.
constexpr std::size_t GRID = 96;
constexpr std::size_t SHEET_INDICES = GRID * GRID * 6;
constexpr std::size_t MAX_DEBRIS = BurnSimulation::MAX_FRAGMENTS * 24 + BurnSimulation::MAX_PARTICLES * 6;
constexpr std::size_t MAX_VERTICES = MAX_DEBRIS;
static_assert(MAX_DEBRIS == 9216 && sizeof(Vertex) * MAX_VERTICES == 516096);
constexpr std::array<std::array<float, 2>, 6> corners{{
    {0,0}, {1,0}, {1,1}, {0,0}, {1,1}, {0,1}}};
BurnSimulation simulation;
BurnParams params;
std::array<Vertex, MAX_VERTICES> vertices;
Box original, screen;
Box movement_capture;
std::uint64_t movement_seed = 0;
std::uint32_t movement_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
bool movement_frame = false, moved_capture_valid = false;
std::uint64_t last_open_tick = 0;
std::uint32_t event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
bool begun = false, positive_open = false;

Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }
bool same(Box a, Box b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
bool fixed(const HyprimateWindowObservationV1 &o, Box b) {
    return o.scale == 1 && is_usable(b) && std::isfinite(o.screen[0]) && std::isfinite(o.screen[1]) &&
        std::floor(b.x - o.screen[0]) == b.x - o.screen[0] &&
        std::floor(b.y - o.screen[1]) == b.y - o.screen[1] &&
        std::floor(b.w) == b.w && std::floor(b.h) == b.h;
}
bool number(std::uint32_t slot, double &out) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(slot, &value) != 0 || value.type != HYPRIMATE_FLOAT) return false;
    out = std::bit_cast<float>(value.words[0]);
    return std::isfinite(out);
}
bool integer(std::uint32_t slot, std::uint32_t &out) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(slot, &value) != 0 || value.type != HYPRIMATE_INT) return false;
    out = value.words[0];
    return true;
}
int set_float(std::uint32_t slot, float value) {
    const HyprimateParameterV1 wire{HYPRIMATE_FLOAT, 0, {std::bit_cast<std::uint32_t>(value), 0, 0, 0}};
    return hyprimate_set_parameter(slot, &wire);
}
int set_int(std::uint32_t slot, std::uint32_t value) {
    const HyprimateParameterV1 wire{HYPRIMATE_INT, 0, {value, 0, 0, 0}};
    return hyprimate_set_parameter(slot, &wire);
}
int set_vec4(std::uint32_t slot, const std::array<float, 4> &value) {
    const HyprimateParameterV1 wire{HYPRIMATE_VEC4, 0, {
        std::bit_cast<std::uint32_t>(value[0]), std::bit_cast<std::uint32_t>(value[1]),
        std::bit_cast<std::uint32_t>(value[2]), std::bit_cast<std::uint32_t>(value[3])}};
    return hyprimate_set_parameter(slot, &wire);
}
Vec3 rotate(Vec3 point, Vec3 sine, Vec3 cosine) {
    const Vec3 x{point.x, point.y * cosine.x - point.z * sine.x, point.y * sine.x + point.z * cosine.x};
    const Vec3 y{x.x * cosine.y + x.z * sine.y, x.y, -x.x * sine.y + x.z * cosine.y};
    return {y.x * cosine.z - y.y * sine.z, y.x * sine.z + y.y * cosine.z, y.z};
}
bool read_params(double duration) {
    std::uint32_t consume, direction;
    if (!(duration > 0) || !std::isfinite(duration) ||
        !integer(Consume, consume) || consume > 1 ||
        !integer(DebrisDirection, direction) || direction > 3 ||
        !number(Curl, params.curl) || !number(EmberDensity, params.ember_density) ||
        !number(FragmentDensity, params.fragment_density) || !number(GravityStrength, params.gravity_strength) ||
        !number(HealingDuration, params.healing_duration) || !number(ScorchLifetime, params.scorch_lifetime) ||
        !number(SmokeDensity, params.smoke_density) || !number(Variation, params.variation) ||
        !number(WindDirection, params.wind_direction) || !number(WindStrength, params.wind_strength)) return false;
    params.duration = duration;
    params.consume = consume != 0;
    params.direction = static_cast<BurnDirection>(direction);
    return true;
}
bool stage_ground(const HyprimateWindowObservationV1 &o, const BurnFront &front) {
    const bool oracle = hyprimate_continuation_can_stage(0);
    const bool visual = o.event != HYPRIMATE_OPEN && hyprimate_continuation_can_stage(1);
    if (!oracle && !visual) return true;
    if ((o.flags & (HYPRIMATE_WINDOW_STALLED | HYPRIMATE_WINDOW_WORKSPACE_BYPASS |
            HYPRIMATE_WINDOW_WORKSPACE_MOVING)) || !(o.flags & HYPRIMATE_WINDOW_WORKSPACE_VISIBLE))
        return true; // Continue the window timeline, but stage no observation.
    HyprimateContinuationObserveGeometryV1 geometry{};
    if (hyprimate_continuation_observe_geometry(&geometry)) return false;
    BurnGroundRecord r{};
    r.event = o.event; r.flags = o.flags; r.motion_flags = o.motion_flags;
    r.seed_lo = static_cast<std::uint32_t>(front.seed);
    r.seed_hi = static_cast<std::uint32_t>(front.seed >> 32);
    const auto copy = [&](float *to, const double *from) {
        for (unsigned i = 0; i < 4; ++i)
            to[i] = static_cast<float>(from[i] + (i < 2 ? geometry.presentation_offset[i] : 0));
    };
    const double capture[] = {front.capture.x, front.capture.y, front.capture.w, front.capture.h};
    copy(r.capture, capture);
    if (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
        copy(r.from_capture, o.motion_from_capture);
        copy(r.to_capture, o.motion_capture);
    }
    r.progress = static_cast<float>(front.progress);
    r.sample_s = static_cast<float>(o.sample_s); r.elapsed_s = static_cast<float>(o.delta_s);
    r.variation = static_cast<float>(params.variation); r.front_width = static_cast<float>(params.front_width);
    r.fragment_density = static_cast<float>(params.fragment_density);
    r.smoke_density = static_cast<float>(params.smoke_density);
    r.ember_density = static_cast<float>(params.ember_density);
    r.wind_direction = static_cast<float>(params.wind_direction);
    r.wind_strength = static_cast<float>(params.wind_strength);
    r.gravity_strength = static_cast<float>(params.gravity_strength);
    r.scorch_lifetime = static_cast<float>(params.scorch_lifetime);
    r.healing_duration = static_cast<float>(params.healing_duration);
    return (!oracle || hyprimate_continuation_stage_records(0, &r, 1) == 0) &&
        (!visual || hyprimate_continuation_stage_records(1, &r, 1) == 0);
}
}

extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    simulation.reset(); begun = false; positive_open = false; last_open_tick = 0;
    movement_frame = false; moved_capture_valid = false;
    event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT; return 0;
}
extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) != 0 || o.event > HYPRIMATE_RESIZE) return -1;
    movement_frame = false;
    if (o.event == HYPRIMATE_MOVE || o.event == HYPRIMATE_RESIZE) {
        if (!(o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) ||
            (o.flags & (HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_STALLED |
                HYPRIMATE_WINDOW_WORKSPACE_BYPASS | HYPRIMATE_WINDOW_WORKSPACE_MOVING)) ||
            !(o.flags & HYPRIMATE_WINDOW_WORKSPACE_VISIBLE) ||
            (o.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED) || !is_usable(box(o.capture))) {
            HyprimateWindowStepResultV1 result{}; result.status = HYPRIMATE_WINDOW_DECLINE;
            return hyprimate_window_step_result(&result);
        }
        movement_capture = box(o.capture);
        movement_frame = true; moved_capture_valid = true;
        movement_event = o.event;
        if (!begun) event = o.event;
        if (simulation.initialized()) {
            simulation.advance(o.delta_s, movement_capture);
            movement_seed = simulation.front().seed;
            if (!stage_ground(o, simulation.front())) return -1;
        } else {
            if (!read_params(o.requested_duration_s)) return -1;
            movement_seed = o.acquisition_seed;
            const BurnFront front{movement_capture, 1, false, movement_seed};
            if (!stage_ground(o, front)) return -1;
        }
        HyprimateWindowStepResultV1 result{}; result.status = HYPRIMATE_WINDOW_DRAW;
        return hyprimate_window_step_result(&result);
    }
    if (o.event == HYPRIMATE_OPEN && !(o.flags & HYPRIMATE_WINDOW_OPEN_ENABLED)) {
        HyprimateWindowStepResultV1 result{}; result.status = HYPRIMATE_WINDOW_DECLINE;
        return hyprimate_window_step_result(&result);
    }
    const bool entry = o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY;
    const bool retained = o.flags & HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
    if (!begun || o.event != event) {
        if (!entry || !read_params(o.requested_duration_s)) return -1;
        if (!begun) {
            if (retained && (o.event != HYPRIMATE_CLOSE ||
                    (event != HYPRIMATE_MOVE && event != HYPRIMATE_RESIZE) ||
                    o.previous_event != event)) return -1;
            original = o.event == HYPRIMATE_OPEN ? box(o.rest_capture) : box(o.capture);
            screen = box(o.screen);
            if (!fixed(o, original)) return -1;
            if (o.event == HYPRIMATE_OPEN) {
                // Native Open never uses the close-only style or debris direction.
                params.consume = false;
                params.direction = BurnDirection::Natural;
                simulation.open(original, params, o.event_seed);
            }
            else {
                if (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) return -1;
                simulation.close(original, params, o.event_seed);
            }
            begun = simulation.initialized();
            if (!begun) return -1;
        } else {
            std::uint64_t promoted = 0;
            if (!retained || event != HYPRIMATE_OPEN || o.event != HYPRIMATE_CLOSE ||
                o.previous_event != HYPRIMATE_OPEN || !positive_open ||
                hyprimate_window_last_promoted_tick(&promoted) != 0 || promoted != last_open_tick ||
                !same(original, box(o.capture)) || !same(screen, box(o.screen)) ||
                !fixed(o, box(o.capture)) || (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)) return -1;
            simulation.close(original, params, o.event_seed);
        }
        event = o.event;
    } else if (entry || retained ||
        (!same(original, box(o.capture)) && !(event == HYPRIMATE_OPEN && moved_capture_valid &&
            same(movement_capture, box(o.capture)))) ||
        !same(screen, box(o.screen)) || !fixed(o, box(o.capture)) ||
        (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)) return -1;
    simulation.advance(o.delta_s, box(o.capture));
    if (event == HYPRIMATE_OPEN) {
        last_open_tick = o.tick;
        positive_open |= o.delta_s > 0;
    }
    HyprimateWindowStepResultV1 result{};
    result.status = simulation.active() ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
    if (event == HYPRIMATE_OPEN && result.status == HYPRIMATE_WINDOW_DRAW && entry) {
        result.action = HYPRIMATE_WINDOW_DRIVE;
        std::copy(std::begin(o.goal_body), std::end(o.goal_body), result.body);
    }
    if (!stage_ground(o, simulation.front())) return -1;
    return hyprimate_window_step_result(&result);
}
extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) != 0) return -1;
    if (movement_frame) {
        if (o.event != movement_event || !same(movement_capture, box(o.capture))) return -1;
    } else if (!begun || o.event != event ||
        (!same(original, box(o.capture)) && !(event == HYPRIMATE_OPEN && moved_capture_valid &&
            same(movement_capture, box(o.capture)))) || !same(screen, box(o.screen)) ||
        !fixed(o, box(o.capture))) return -1;
    const Box capture = box(o.capture), body = box(o.body);
    if (!is_usable(capture) || !is_usable(body)) return -1;
    const std::array<float, 4> body_capture{
        static_cast<float>((body.x - capture.x) / capture.w),
        static_cast<float>((body.y - capture.y) / capture.h),
        static_cast<float>(body.w / capture.w), static_cast<float>(body.h / capture.h)};
    const Box pose_origin = movement_frame || (event == HYPRIMATE_OPEN && moved_capture_valid &&
        same(movement_capture, box(o.capture))) ? movement_capture : original;
    if (movement_frame && !simulation.initialized()) {
        HyprimateWindowPoseResultV1 pose{};
        pose.bounds[2] = movement_capture.w; pose.bounds[3] = movement_capture.h;
        return hyprimate_window_stage_output(0, nullptr, 0) ||
            set_vec4(OutBodyCapture, body_capture) || set_int(OutClosing, 0) || set_float(OutCurl, 0) || set_int(OutFlat, 6) || set_int(OutGrid, 0) ||
            set_int(OutCount, 0) || set_float(OutSeed, burn_phase(movement_seed)) || set_float(OutThreshold, 1) ||
            hyprimate_window_pose_result(&pose);
    }
    std::size_t count = 0;
    std::size_t flat_count = 0, grid_count = 0;
    if (simulation.front().progress > 0) {
        const bool grid = simulation.front().closing && !params.consume && params.curl > 0 &&
            simulation.front().progress < 1;
        if (grid) grid_count = SHEET_INDICES;
        else flat_count = 6;
    }
    for (const auto &flake : simulation.fragments()) {
        const double bend = std::min(flake.size.x, flake.size.y) *
            (.18 + simulation.params().curl * (.6 + .8 * flake.age / flake.lifetime));
        const Vec3 sine{std::sin(flake.rotation.x), std::sin(flake.rotation.y), std::sin(flake.rotation.z)};
        const Vec3 cosine{std::cos(flake.rotation.x), std::cos(flake.rotation.y), std::cos(flake.rotation.z)};
        for (unsigned row = 0; row < 2; ++row)
            for (unsigned column = 0; column < 2; ++column)
                for (const auto &c : corners) {
                    const double u = (column + c[0]) * .5, v = (row + c[1]) * .5;
                    const double x = u - .5, y = v - .5;
                    const Vec3 point = rotate({x * flake.size.x, y * flake.size.y,
                        (x * x + y * y) * bend}, sine, cosine);
                    const Vec3 normal = rotate({-2 * x * bend / flake.size.x,
                        -2 * y * bend / flake.size.y, 1}, sine, cosine);
                    vertices[count++] = {static_cast<float>(flake.position.x - pose_origin.x + point.x),
                        static_cast<float>(flake.position.y - pose_origin.y + point.y),
                        static_cast<float>(point.z + flake.depth),
                        static_cast<float>(flake.uv.x + u * flake.uv.w),
                        static_cast<float>(flake.uv.y + v * flake.uv.h),
                        static_cast<float>(u), static_cast<float>(v),
                        static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z),
                        1, static_cast<float>(flake.heat), static_cast<float>(flake.opacity),
                        static_cast<float>(std::clamp(flake.age / flake.lifetime, 0.0, 1.0))};
                }
    }
    count += burn_particle_vertices<Vertex>(std::span{vertices}.subspan(count),
        simulation.particles(), pose_origin, {0, 0, pose_origin.w, pose_origin.h}, {0, 0});
    auto bounds = simulation.bounds();
    if ((o.flags & HYPRIMATE_WINDOW_DYING) && is_usable(screen)) {
        const double right = std::min(bounds.x + bounds.w, screen.x + screen.w);
        const double bottom = std::min(bounds.y + bounds.h, screen.y + screen.h);
        bounds.x = std::max(bounds.x, screen.x);
        bounds.y = std::max(bounds.y, screen.y);
        bounds.w = std::max(0.0, right - bounds.x);
        bounds.h = std::max(0.0, bottom - bounds.y);
        // A zero-area offscreen pose is not representable in the lifecycle ABI.
        // Clear one screen pixel, without projecting offscreen geometry through
        // the tiny placeholder canvas, until native dynamics actually finish.
        if (bounds.w == 0 || bounds.h == 0) {
            bounds = {screen.x, screen.y, 1, 1};
            count = 0;
            flat_count = grid_count = 0;
        }
    }
    bounds.x -= pose_origin.x; bounds.y -= pose_origin.y;
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0] = bounds.x; pose.bounds[1] = bounds.y;
    pose.bounds[2] = bounds.w; pose.bounds[3] = bounds.h;
    return hyprimate_window_stage_output(0, count ? vertices.data() : nullptr,
        static_cast<std::uint32_t>(count * sizeof(Vertex))) ||
        set_vec4(OutBodyCapture, body_capture) || set_int(OutClosing, simulation.front().closing ? 1 : 0) ||
        set_float(OutCurl, params.consume ? 0.F : static_cast<float>(params.curl)) ||
        set_int(OutFlat, static_cast<std::uint32_t>(flat_count)) ||
        set_int(OutGrid, static_cast<std::uint32_t>(grid_count)) ||
        set_int(OutCount, static_cast<std::uint32_t>(count)) ||
        set_float(OutSeed, burn_phase(simulation.front().seed)) ||
        set_float(OutThreshold, static_cast<float>(simulation.front().progress)) ||
        hyprimate_window_pose_result(&pose);
}
