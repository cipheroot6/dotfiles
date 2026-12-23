#pragma once

#include <algorithm>
#include <array>
#include <span>

#include "window/burn/BurnDynamics.hpp"

namespace hyprimate {
    // Appends the same ordered, camera-facing quads used by the native material.
    // Vertex is the material's 14-float interleaved format.
    template <typename Vertex>
    std::size_t burn_particle_vertices(std::span<Vertex> output,
        std::span<const BurnParticle> particles, Box capture, Box source, Vec2 origin) noexcept {
        constexpr std::array<std::array<float, 2>, 6> corners{{
            {0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}}};
        const double sx = source.w / capture.w, sy = source.h / capture.h;
        std::size_t count = 0;
        for (const auto &particle : particles) {
            for (const auto &corner : corners) {
                output[count++] = {
                    static_cast<float>(source.x - origin.x +
                        (particle.position.x - capture.x + (corner[0] - .5) * particle.size) * sx),
                    static_cast<float>(source.y - origin.y +
                        (particle.position.y - capture.y + (corner[1] - .5) * particle.size) * sy),
                    0, 0, 0, corner[0], corner[1], 0, 0, 1,
                    particle.ember ? 3.F : 2.F, static_cast<float>(particle.heat),
                    static_cast<float>(particle.opacity),
                    static_cast<float>(std::clamp((particle.size - 2.0) * .25, 0.0, 1.0))};
            }
        }
        return count;
    }
} // namespace hyprimate
