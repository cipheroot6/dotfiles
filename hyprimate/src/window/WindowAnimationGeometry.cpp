#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "WindowAnimationGeometry.hpp"

namespace hyprimate::animation::detail {
    namespace {
        Box translated(Box box, Vec2 offset) {
            box.x += offset.x;
            box.y += offset.y;
            return box;
        }
    }  // namespace

    Box presented_body(const Observation &observation) {
        return translated(observation.body,
            {observation.workspace_offset.x + observation.floating_offset.x,
                observation.workspace_offset.y + observation.floating_offset.y});
    }

    Box source_device(const Observation &observation) {
        const Vec2 OFFSET{observation.workspace_offset.x + observation.floating_offset.x -
                observation.screen.x,
            observation.workspace_offset.y + observation.floating_offset.y -
                observation.screen.y};
        const auto SOURCE = translated(observation.capture, OFFSET);
        return {SOURCE.x * observation.scale,
            SOURCE.y * observation.scale,
            SOURCE.w * observation.scale,
            SOURCE.h * observation.scale};
    }

    Box rest_capture(const Observation &observation, const Box &goal) {
        // Derive the decoration margins before applying the goal. Adding the
        // goal first can leave a one-ULP error when an animated body has exact
        // pixel margins, causing integral window-source admission to fail.
        return {.x = goal.x + (observation.capture.x - observation.body.x),
            .y = goal.y + (observation.capture.y - observation.body.y),
            .w = goal.w + (observation.capture.w - observation.body.w),
            .h = goal.h + (observation.capture.h - observation.body.h)};
    }

    Place place(const Observation &observation, Neighbourhood near, std::uint64_t seed) {
        if (near.cursor) {
            near.cursor->x -= observation.workspace_offset.x + observation.floating_offset.x;
            near.cursor->y -= observation.workspace_offset.y + observation.floating_offset.y;
        }
        return {.body = observation.body,
            .capture = observation.capture,
            .goal_body = observation.goal_body,
            .rest_capture = rest_capture(observation, observation.goal_body),
            .screen = observation.screen,
            .work_area = observation.work_area,
            .near = near,
            .seed = seed,
            .opening_edge = std::nullopt,
            .monitor = observation.monitor,
            .workspace = observation.workspace,
            .pinned = observation.pinned,
            .scale = observation.scale,
            .fullscreen = observation.fullscreen,
            .output_transform = observation.output_transform};
    }

    Step dying_step(const Place &place, Box source_device, double captured_scale,
        bool public_owned, MonitorId monitor, double elapsed) {
        auto screen = place.screen;
        if (public_owned) {
            // The model uses unoffset geometry; the snapshot includes workspace/floating offsets.
            screen.x = place.capture.x - source_device.x / captured_scale;
            screen.y = place.capture.y - source_device.y / captured_scale;
        }
        return {.elapsed = elapsed,
            .stalled = elapsed > STALL_SECONDS,
            .body = place.body,
            .capture = place.capture,
            .goal_body = place.goal_body,
            .rest_capture = place.rest_capture,
            .screen = screen,
            .work_area = place.work_area,
            .motion = std::nullopt,
            .dying = true,
            .monitor = monitor,
            .workspace = place.workspace,
            .pinned = place.pinned,
            .scale = place.scale,
            .fullscreen = place.fullscreen,
            .presentation_offset = {place.screen.x - screen.x, place.screen.y - screen.y}};
    }

    Box dying_footprint(const Box &bounds, const Box &screen, double captured_scale) {
        return {screen.x + (bounds.x / captured_scale),
            screen.y + (bounds.y / captured_scale),
            bounds.w / captured_scale,
            bounds.h / captured_scale};
    }

    Box clip_output_bounds(const Box &box, Vec2 extent) noexcept {
        if (!is_usable(box) || !std::isfinite(box.x + box.w) || !std::isfinite(box.y + box.h)) {
            return {};
        }
        const double x = std::max(0.0, box.x), y = std::max(0.0, box.y);
        return {x, y, std::min(extent.x, box.x + box.w) - x, std::min(extent.y, box.y + box.h) - y};
    }

    Box stable_canvas(const Box &box, Vec2 extent) noexcept {
        if (!is_usable(clip_output_bounds(box, extent)) || !std::isfinite(extent.x) ||
            !std::isfinite(extent.y) || extent.x < 1 || extent.y < 1) {
            return {};
        }
        // The span covers the box plus one pixel for the fractional phase of its
        // origin, rounded up to a 64 px class so small growth keeps one extent.
        // The origin is clamped so the canvas stays inside the output while still
        // covering the visible part.
        constexpr double CLASS = 64.0;
        const auto axis = [](double low, double size, double limit) {
            const double whole = std::floor(limit);
            const double span = std::min(std::ceil((std::ceil(size) + 1.0) / CLASS) * CLASS, whole);
            return std::pair{std::clamp(std::floor(low), 0.0, whole - span), span};
        };
        const auto [x, w] = axis(box.x, box.w, extent.x);
        const auto [y, h] = axis(box.y, box.h, extent.y);
        return {x, y, w, h};
    }

    bool raster_safe(const Box &box, double scale) noexcept {
        // Leave room for compositor translation, integer rounding and padding.
        constexpr double limit = std::numeric_limits<int>::max() / 4.0;
        const auto fits = [scale](double value) {
            return std::isfinite(value) && std::abs(value) <= limit &&
                std::abs(value * scale) <= limit;
        };
        return std::isfinite(scale) && scale > 0 && box.w > 0 && box.h > 0 &&
            fits(box.x) && fits(box.y) && fits(box.w) && fits(box.h) &&
            fits(box.x + box.w) && fits(box.y + box.h);
    }
}  // namespace hyprimate::animation::detail
