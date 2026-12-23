#pragma once

#include "window/bubble/BubbleSheets.hpp"

namespace hyprimate::bubble_package {
    using Lane = std::array<float, 4>;
    using Micro = std::array<Lane, 4>;
    using Particle = std::array<Lane, 2>;
    inline constexpr std::size_t SURFACE_LANES = 12 + 4 * K_BUBBLE_HOLES;
    inline constexpr std::size_t CURL_RUNS = 2 * (K_BUBBLE_HOLES + K_BUBBLE_MAX_SHEETS);
    inline constexpr unsigned CURL_SLICES = 96, CURL_SLICE_VERTICES = 72;
    inline constexpr unsigned MAX_CURL_VERTICES = CURL_RUNS * CURL_SLICES * CURL_SLICE_VERTICES;

    // std140 lanes. The shader adapters declare the same flat layout so no C++ bool, double,
    // array stride or implicit member padding crosses the package ABI.
    struct Surfaces {
        std::array<Lane, 2 * SURFACE_LANES> lanes;
    };
    struct Curls {
        Lane meta; // run count, mask counts (window/shell)
        std::array<Lane, 2 * K_BUBBLE_MAX_SHEETS * 3> masks;
        std::array<Lane, CURL_RUNS * 5> runs;
    };
    static_assert(sizeof(Surfaces) == 896 && sizeof(Curls) == 2448);

    struct Packet {
        Surfaces surfaces;
        Curls curls;
        std::array<Micro, kBubbleFormationCapacity> formation;
        std::array<Micro, K_BUBBLE_MICRO_CAPACITY> micro;
        std::array<Particle, 2 * K_BUBBLE_MAX_PARTICLES> particles;
        unsigned formation_count = 0, micro_count = 0, particle_count = 0, curl_vertices = 0;
        Box bounds;
    };

    [[nodiscard]] Micro pack_micro(const BubbleMicro &b);
    [[nodiscard]] Particle pack_particle(const BubbleParticle &p);
    // Capture-local, independent of target clipping. pixel_scale includes fractional output scale.
    void project(const Bubble &bubble, Vec2 size, double pixel_scale, Packet &out);
}
