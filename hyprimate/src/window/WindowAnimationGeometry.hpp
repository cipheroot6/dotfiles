#pragma once

#include <cstdint>

#include "WindowAnimationPort.hpp"

namespace hyprimate::animation::detail {
    Place place(const Observation &observation, Neighbourhood near, std::uint64_t seed);
    Box presented_body(const Observation &observation);
    Box source_device(const Observation &observation);
    Box rest_capture(const Observation &observation, const Box &goal);
    Step dying_step(const Place &place, Box source_device, double captured_scale,
        bool public_owned, MonitorId monitor, double elapsed);
    Box dying_footprint(const Box &bounds, const Box &screen, double captured_scale);
    Box clip_output_bounds(const Box &bounds, Vec2 extent) noexcept;
    // Output-contained canvas that covers the visible part of `bounds`. Its size
    // depends only on bounds.w/h rounded up to a 64 px class, never on how the
    // box is clipped, so a box sliding across an output edge or growing slightly
    // keeps one pool-reusable work-buffer extent. Empty when the bounds or
    // extent are unusable.
    Box stable_canvas(const Box &bounds, Vec2 extent) noexcept;
    // Before compositor Pixman/GL conversions, require safe coordinates,
    // extents and endpoints in both logical and physical pixels.
    bool raster_safe(const Box &box, double scale) noexcept;

    template <class Port>
    void damage_box(Port &port, const Box &box, bool profile) {
        if constexpr (requires { port.damage_profile(box); }) {
            if (profile) {
                port.damage_profile(box);
                return;
            }
        }
        port.damage(box);
    }
}  // namespace hyprimate::animation::detail
