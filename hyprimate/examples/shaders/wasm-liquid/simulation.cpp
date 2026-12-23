#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <new>
#include <optional>
#include <span>

#include "hyprimate_window_v1.h"
#include "window/liquid/LiquidLifecycle.hpp"

using namespace hyprimate;

namespace {
enum Parameter : std::uint32_t {
    CloseColor, CloseElasticity, CloseMomentum, CloseSplash, CloseStrength, EmergeDrag,
    MeniscusColor, MeniscusCount, MovementElasticity, MovementMomentum, MovementStrength,
    MovementVariation, MovementViscosity, NaturalTiming, OpenColor, OpenElasticity,
    OpenMomentum, OpenStrength, SurfaceCount
};
static_assert(LIQUID_LATTICE_VERTEX_COUNT == 1089);
static_assert(LIQUID_RENDER_VERTEX_COUNT == 6144);
static_assert(LIQUID_MENISCUS_VERTEX_COUNT == 576);
static_assert(sizeof(LiquidVertex) == 16);
static_assert(sizeof(std::array<LiquidVertex, LIQUID_LATTICE_VERTEX_COUNT>) == 17424);
static_assert(sizeof(std::array<LiquidVertex, LIQUID_MENISCUS_VERTEX_COUNT>) == 9216);

struct Tunings {
    LiquidParams movement{};
    TransitionParams open{}, close{};
    double movement_strength = 0.65, open_strength = 0.65, close_strength = 0.65;
    double emerge_drag = 0.5;
    bool splash = true;
    HyprimateParameterV1 open_color{}, close_color{};
};
alignas(LiquidLifecycle) std::byte lifecycle_storage[sizeof(LiquidLifecycle)];
LiquidLifecycle *lifecycle = nullptr;
Tunings tuning;
std::array<LiquidVertex, LIQUID_LATTICE_VERTEX_COUNT> surface;
std::array<LiquidVertex, LIQUID_MENISCUS_VERTEX_COUNT> meniscus;

Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }
void store_box(double (&out)[4], const Box &b) {
    out[0] = b.x; out[1] = b.y; out[2] = b.w; out[3] = b.h;
}
std::optional<EdgeFrame> frame(const HyprimateWindowObservationV1 &o) {
    Edge edge;
    switch (o.edge) {
        case HYPRIMATE_WINDOW_EDGE_TOP: edge = Edge::Top; break;
        case HYPRIMATE_WINDOW_EDGE_BOTTOM: edge = Edge::Bottom; break;
        case HYPRIMATE_WINDOW_EDGE_LEFT: edge = Edge::Left; break;
        case HYPRIMATE_WINDOW_EDGE_RIGHT: edge = Edge::Right; break;
        default: return std::nullopt;
    }
    return EdgeFrame{edge, o.edge_frame[0], o.edge_frame[1], o.edge_frame[2],
        o.edge_frame[3], o.edge_frame[4], o.edge_frame[5]};
}
bool get(std::uint32_t index, std::uint32_t type, HyprimateParameterV1 &value) {
    return hyprimate_parameter(index, &value) == 0 && value.type == type;
}
bool number(std::uint32_t index, double &value) {
    HyprimateParameterV1 wire{};
    if (!get(index, HYPRIMATE_FLOAT, wire)) return false;
    value = std::bit_cast<float>(wire.words[0]);
    return true;
}
bool boolean(std::uint32_t index, bool &value) {
    HyprimateParameterV1 wire{};
    if (!get(index, HYPRIMATE_BOOL, wire)) return false;
    value = wire.words[0] != 0;
    return true;
}
bool read_tunings(double duration_s) {
    bool natural;
    if (!get(CloseColor, HYPRIMATE_VEC4, tuning.close_color) ||
        !number(CloseElasticity, tuning.close.elasticity) ||
        !number(CloseMomentum, tuning.close.momentum) || !boolean(CloseSplash, tuning.splash) ||
        !number(CloseStrength, tuning.close_strength) || !number(EmergeDrag, tuning.emerge_drag) ||
        !number(MovementElasticity, tuning.movement.elasticity) ||
        !number(MovementMomentum, tuning.movement.momentum) ||
        !number(MovementStrength, tuning.movement_strength) ||
        !number(MovementVariation, tuning.movement.variation) ||
        !number(MovementViscosity, tuning.movement.viscosity) || !boolean(NaturalTiming, natural) ||
        !get(OpenColor, HYPRIMATE_VEC4, tuning.open_color) ||
        !number(OpenElasticity, tuning.open.elasticity) ||
        !number(OpenMomentum, tuning.open.momentum) || !number(OpenStrength, tuning.open_strength))
        return false;
    tuning.open.duration_ms = tuning.close.duration_ms = natural ? -1.0 : duration_s * 1000.0;
    return true;
}
int set_int(std::uint32_t slot, std::uint32_t count) {
    const HyprimateParameterV1 value{HYPRIMATE_INT, 0, {count, 0, 0, 0}};
    return hyprimate_set_parameter(slot, &value);
}
} // namespace

extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) || !read_tunings(o.requested_duration_s)) return -1;
    lifecycle = new (lifecycle_storage) LiquidLifecycle(tuning.movement, o.acquisition_seed);
    return 0;
}

extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    if (!lifecycle || hyprimate_window_observation(&o)) return -1;
    HyprimateWindowStepResultV1 result{};
    if (o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) {
        if (!read_tunings(o.requested_duration_s)) return -1;
        if (o.event == HYPRIMATE_OPEN) {
            const auto edge = frame(o);
            if (!edge || !lifecycle->begin_open(*edge, tuning.open, tuning.open_strength))
                return hyprimate_window_step_result(&result);
        } else if (o.event == HYPRIMATE_CLOSE) {
            const auto close = lifecycle->begin_close(box(o.body), box(o.goal_body), frame(o),
                tuning.close, tuning.close_strength, tuning.splash);
            if (close != LiquidClose::Owned) {
                result.status = close == LiquidClose::Native ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DECLINE;
                return hyprimate_window_step_result(&result);
            }
        } else if (tuning.movement_strength <= 0.0) {
            return hyprimate_window_step_result(&result);
        }
    }
    const Box body = box(o.body), capture = box(o.capture), rest = box(o.rest_capture);
    const Box from_body = box(o.motion_from_body), motion_body = box(o.motion_body);
    std::optional<LiquidTranslation> translation;
    if ((o.motion_flags & (HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED)) ==
        (HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED))
        translation.emplace(from_body, motion_body);
    const auto step = lifecycle->advance({o.delta_s, body, capture, rest, translation,
            bool(o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED), bool(o.flags & HYPRIMATE_WINDOW_OPEN_ENABLED)},
        tuning.movement, {tuning.movement_strength}, {tuning.emerge_drag});
    result.status = step.running ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
    if (step.placement == LiquidPlacement::Drive) {
        result.action = HYPRIMATE_WINDOW_DRIVE;
        store_box(result.body, step.body);
    } else if (step.placement == LiquidPlacement::Release) {
        result.action = HYPRIMATE_WINDOW_RELEASE;
    }
    return hyprimate_window_step_result(&result);
}

extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() {
    HyprimateWindowObservationV1 o{};
    if (!lifecycle || hyprimate_window_observation(&o)) return -1;
    const Box local{0, 0, o.capture[2], o.capture[3]};
    if (!is_usable(local)) return -1;
    const auto pose = lifecycle->fit_pose({local.w, local.h});
    const auto geometry = liquid_mesh_geometry(pose, local);
    const auto &visible = geometry.visible;
    const auto &under = geometry.meniscus;
    Box surface_extents;
    Box bounds = liquid_render_extents(pose, local, lifecycle->grid, geometry, &surface_extents);
    const bool draw_surface = !visible || !empty_box(intersect_boxes(surface_extents, *visible));
    const bool draw_meniscus = under && (!visible || !empty_box(intersect_boxes(*under, *visible)));
    expand_box(bounds, lifecycle->dying ? 16.0 : 4.0);
    if (visible) bounds = intersect_boxes(bounds, *visible);
    if (!is_usable(bounds)) return -1;
    HyprimateWindowPoseResultV1 result{};
    store_box(result.bounds, bounds);
    if (visible) {
        store_box(result.clip, bounds);
        result.flags = HYPRIMATE_WINDOW_CLIP_PRESENT;
    }
    if (draw_surface)
        write_liquid_render_lattice(pose, local, 1.0, local, {0, 0}, {local.w, local.h},
            lifecycle->grid, std::span<LiquidVertex, LIQUID_LATTICE_VERTEX_COUNT>{surface});
    if (draw_meniscus)
        write_liquid_meniscus_mesh(pose, local, 1.0, local,
            std::span<LiquidVertex, LIQUID_MENISCUS_VERTEX_COUNT>{meniscus});
    HyprimateParameterV1 color = lifecycle->dying ? tuning.close_color : tuning.open_color;
    color.type = HYPRIMATE_VEC4;
    return hyprimate_window_stage_output(0, draw_surface ? surface.data() : nullptr,
               draw_surface ? sizeof(surface) : 0) ||
        hyprimate_window_stage_output(1, draw_meniscus ? meniscus.data() : nullptr,
               draw_meniscus ? sizeof(meniscus) : 0) ||
        set_int(0, draw_surface ? LIQUID_RENDER_VERTEX_COUNT : 0) ||
        set_int(1, draw_meniscus ? LIQUID_MENISCUS_VERTEX_COUNT : 0) ||
        hyprimate_set_parameter(2, &color) || hyprimate_window_pose_result(&result);
}
