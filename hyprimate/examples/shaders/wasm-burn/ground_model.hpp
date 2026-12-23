#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "ground_record.hpp"
#include "hyprimate_window_v1.h"
#include "window/burn/BurnGround.hpp"

// One instance per host-authorized output partition. Records are delivered only
// after host approval, in broker order. This object never authorizes a record.
class BurnGroundModel {
  public:
    using Screen = hyprimate::animation::ScreenFacts;
    CBurnGround ground;
    void tick(const Screen &screen) { ground.tick(screen); }
    bool apply(const BurnGroundRecord &r, std::uint64_t owner, std::uint32_t scope, const Screen &screen) {
        using namespace hyprimate;
        using namespace hyprimate::animation;
        const auto box = [](const float *p) { return Box{p[0], p[1], p[2], p[3]}; };
        const auto front_box = box(r.capture), from = box(r.from_capture), to = box(r.to_capture);
        constexpr auto forbidden = HYPRIMATE_WINDOW_STALLED | HYPRIMATE_WINDOW_WORKSPACE_BYPASS |
            HYPRIMATE_WINDOW_WORKSPACE_MOVING;
        if (!owner || r.event > HYPRIMATE_RESIZE || (r.flags & ~0x1FFFU) ||
            (r.motion_flags & ~0xFFU) || (r.flags & forbidden) ||
            !(r.flags & HYPRIMATE_WINDOW_WORKSPACE_VISIBLE) || !is_usable(front_box) ||
            !std::isfinite(r.progress) || r.progress < 0 || r.progress > 1 ||
            !std::isfinite(r.sample_s) || r.sample_s < 0 || !std::isfinite(r.elapsed_s) || r.elapsed_s < 0 ||
            !std::isfinite(r.variation) || r.variation < 0 || r.variation > 1 ||
            !std::isfinite(r.front_width) || r.front_width <= 0 || r.front_width > .2 ||
            !std::isfinite(r.fragment_density) || r.fragment_density < 0 || r.fragment_density > 2 ||
            !std::isfinite(r.smoke_density) || r.smoke_density < 0 || r.smoke_density > 2 ||
            !std::isfinite(r.ember_density) || r.ember_density < 0 || r.ember_density > 2 ||
            !std::isfinite(r.wind_direction) || r.wind_direction < 0 || r.wind_direction > 360 ||
            !std::isfinite(r.wind_strength) || r.wind_strength < 0 || r.wind_strength > 1000 ||
            !std::isfinite(r.gravity_strength) || r.gravity_strength < 0 || r.gravity_strength > 1800 ||
            !std::isfinite(r.scorch_lifetime) || r.scorch_lifetime < 0 || r.scorch_lifetime > 60 ||
            !std::isfinite(r.healing_duration) || r.healing_duration < .001 || r.healing_duration > 60 ||
            (r.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED)) return false;
        const bool moving = r.event == HYPRIMATE_MOVE || r.event == HYPRIMATE_RESIZE;
        const bool sample = r.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE;
        if (moving && (!(r.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) || (r.flags & HYPRIMATE_WINDOW_DYING))) return false;
        if (!sample && (r.motion_flags & (HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED |
                HYPRIMATE_WINDOW_CAPTURE_CHANGED))) return false;
        if (sample && (!is_usable(from) || !is_usable(to))) return false;
        const std::uint64_t seed = std::uint64_t(r.seed_lo) | (std::uint64_t(r.seed_hi) << 32);
        BurnParams p;
        p.variation = r.variation; p.front_width = r.front_width;
        p.fragment_density = r.fragment_density; p.smoke_density = r.smoke_density;
        p.ember_density = r.ember_density; p.wind_direction = r.wind_direction;
        p.wind_strength = r.wind_strength; p.gravity_strength = r.gravity_strength;
        p.scorch_lifetime = r.scorch_lifetime; p.healing_duration = r.healing_duration;
        Step step{};
        step.elapsed = r.elapsed_s; step.capture = front_box; step.screen = screen.screen;
        step.monitor = screen.monitor; step.workspace = scope; step.pinned = scope == 0;
        step.window = owner; step.workspace_visible = true;
        step.movement_enabled = r.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
        step.dying = r.flags & HYPRIMATE_WINDOW_DYING;
        if (sample) {
            Motion motion{}; motion.from_capture = from; motion.capture = to;
            motion.translated = r.motion_flags & HYPRIMATE_WINDOW_TRANSLATED;
            motion.resized = r.motion_flags & HYPRIMATE_WINDOW_RESIZED;
            motion.sample_seconds = r.sample_s; step.motion = motion;
        }
        ground.stamp_routed({front_box, r.progress, r.event == HYPRIMATE_CLOSE, seed}, p, step, !moving);
        return true;
    }
};
