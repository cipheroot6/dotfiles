#include <cstdint>

#include "window/liquid/LiquidStyle.hpp"
#include "window/shared/EdgeStyleConfig.hpp"

using namespace hyprimate;
using namespace hyprimate::animation;

namespace {
    EdgeInput edge_input(const Place &place, bool opening, std::optional<Edge> origin) {
        return {.body = opening ? place.goal_body : place.body,
            .capture = opening ? place.rest_capture : place.capture,
            .screen = place.screen,
            .work_area = place.work_area,
            .neighbours = place.near.tiled_goals,
            .origin = origin,
            .last_window = place.near.alone};
    }

}  // namespace

SLiquidModule::Prepared SLiquidModule::prepare_settings(const Settings &settings) {
    const auto COLOR = [](std::uint32_t argb) {
        const auto CHANNEL = [argb](unsigned int shift) {
            return static_cast<float>((argb >> shift) & 0xFFU) / 255.F;
        };
        return Rgba{.r = CHANNEL(16), .g = CHANNEL(8), .b = CHANNEL(0), .a = CHANNEL(24)};
    };
    return {.movement = {.viscosity = settings.movement.viscosity,
                .elasticity = settings.movement.elasticity,
                .momentum = settings.movement.momentum,
                .variation = settings.movement.variation},
        .open = {.elasticity = settings.open.elasticity,
            .momentum = settings.open.momentum,
            .duration_ms = settings.open.duration},
        .close = {.elasticity = settings.close.elasticity,
            .momentum = settings.close.momentum,
            .duration_ms = settings.close.duration},
        .movement_strength = settings.movement.strength,
        .open_strength = settings.open.strength,
        .close_strength = settings.close.strength,
        .emerge_drag = settings.open.emergeDrag,
        .close_splash = settings.close.splash,
        .open_color = COLOR(settings.open.color),
        .close_color = COLOR(settings.close.color)};
}

SLiquidModule::State SLiquidModule::start(const Resources &resources, std::uint64_t seed) {
    return State{resources.prepared.movement, seed};
}

bool SLiquidModule::open(State &state, const Place &place, Resources &resources, Effects &effects) {
    const auto &prepared = resources.prepared;
    if (!resources.last || prepared.open.duration_ms == 0.0 || !(prepared.open_strength > 0.0)) {
        return false;
    }
    const auto FRAME =
        resolve_style_open_edge(edge_input(place, true, std::nullopt), resources.last->open);
    if (!FRAME) {
        return false;
    }
    if (!state.begin_open(*FRAME, prepared.open, prepared.open_strength)) {
        return false;
    }
    effects.opening_edge = FRAME->edge;
    return true;
}

LiquidPose SLiquidModule::pose_for(const State &state) {
    return state.pose();
}

Frame SLiquidModule::advance(
    State &state, const Step &step, Resources &resources, Effects &effects) {
    const auto &prepared = resources.prepared;
    const std::optional<LiquidTranslation> translation =
        step.motion && step.motion->translated
            ? std::optional<LiquidTranslation>{{step.motion->from_body, step.motion->body}}
            : std::nullopt;
    const auto RESULT = state.advance({.elapsed = step.elapsed,
                                          .body = step.body,
                                          .capture = step.capture,
                                          .rest_capture = step.rest_capture,
                                          .translation = translation,
                                          .movement_enabled = step.movement_enabled,
                                          .open_enabled = step.open_enabled},
        prepared.movement,
        LiquidStrength{prepared.movement_strength},
        LiquidDrive{prepared.emerge_drag});
    Box capture = step.capture;
    if (RESULT.placement == LiquidPlacement::Drive) {
        effects.drive_body = RESULT.body;
        capture.w += RESULT.body.w - step.body.w;
        capture.h += RESULT.body.h - step.body.h;
    } else {
        if (RESULT.placement == LiquidPlacement::Release) {
            effects.release_body = true;
        }
        if (effects.release_body) {
            capture = step.rest_capture;
        }
    }
    const auto pose = state.fit_pose({.x = capture.w, .y = capture.h});
    Box bounds = liquid_render_extents(
        pose, {.x = 0.0, .y = 0.0, .w = capture.w, .h = capture.h}, state.grid);
    expand_box(bounds, state.dying ? 16.0 : 4.0);
    if (const auto VISIBLE =
            liquid_visible_box(pose, {.x = 0.0, .y = 0.0, .w = capture.w, .h = capture.h})) {
        bounds = intersect_boxes(bounds, *VISIBLE);
    }
    return {.running = RESULT.running, .bounds = bounds};
}

CloseStart SLiquidModule::close(State &state, const Place &place, Resources &resources) {
    if (resources.prepared.close.duration_ms == 0.0) {
        return CloseStart::Declined;
    }
    std::optional<EdgeFrame> frame;
    if (!state.transition.active() && resources.last) {
        frame = resolve_style_close_edge(
            edge_input(place, false, state.origin ? state.origin : place.opening_edge),
            resources.last->close);
    }
    const auto RESULT = state.begin_close(place.body,
        place.goal_body,
        frame,
        resources.prepared.close,
        resources.prepared.close_strength,
        resources.prepared.close_splash);
    switch (RESULT) {
        case LiquidClose::Owned: return CloseStart::Owned;
        case LiquidClose::Native: return CloseStart::Native;
        case LiquidClose::Declined: return CloseStart::Declined;
    }
    return CloseStart::Declined;
}

void SLiquidModule::end([[maybe_unused]] State &state,
    [[maybe_unused]] Resources &resources,
    [[maybe_unused]] End why) noexcept {
}

bool SLiquidModule::moves(const Motion &motion, const Resources &resources) noexcept {
    return liquid_starts_motion(
        motion.translated, LiquidStrength{resources.prepared.movement_strength});
}
