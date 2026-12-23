#pragma once

// Private numerical witness protocol, not a window-worker ABI.
#include <cstdint>
#include "hyprimate_window_v1.h"
#include "window/paper/PaperSurface.hpp"

namespace paper_wasi_fixture {
    constexpr unsigned PrepStepsPerCall = 1; // bounds tick count, not tick cost
    constexpr std::uint32_t MaxPoints = 8192, MaxFaces = 8192;
    enum Slot : std::uint32_t { Metadata, Points, Faces };
    enum State : std::uint32_t { Pending, Pose, Complete };
    struct Header {
        std::uint32_t state, remaining, points, faces;
        double size[2], shadow_strength;
        float thickness, opacity, shading;
        std::uint32_t interaction_mesh;
    };
    struct Point { double x, y, z, u, v; std::uint32_t contact, reserved; };
    struct Face { std::uint32_t vertex[3]; float crease[3]; };
    static_assert(sizeof(Header) == 56 && sizeof(Point) == 48 && sizeof(Face) == 24);

    // Fixture scenarios use the same effective settings on both sides. The edge
    // field selects a low-quality sparse or medium-quality more folded sheet.
    inline hyprimate::PaperParams params(const HyprimateWindowObservationV1 &o) {
        hyprimate::PaperParams p;
        p.duration = o.requested_duration_s;
        p.crumple_origin = hyprimate::PaperOrigin::Cursor;
        p.simulation_quality = o.edge ? hyprimate::PaperQuality::Medium : hyprimate::PaperQuality::Low;
        p.fold_density = o.edge ? 0.8 : 0.2;
        return p;
    }
    inline hyprimate::Vec2 cursor(const HyprimateWindowObservationV1 &o) {
        return {(o.pointer[0] - o.capture[0]) / o.capture[2],
                (o.pointer[1] - o.capture[1]) / o.capture[3]};
    }
}
