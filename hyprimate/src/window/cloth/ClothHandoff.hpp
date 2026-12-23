#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "window/cloth/ClothTransitionStep.hpp"

namespace hyprimate::cloth_detail::handoff {
    // Versioned, bounded geometry only. All positions/velocities are binary32 and are also
    // the values used for the emitted pose; no pixels or pointers cross the worker boundary.
    struct Header {
        std::uint32_t magic = 0x31485443, version = 1, vertices = SHEET_GRID_VERTICES, reserved = 0;
        std::uint64_t serial = 0;
        float opacity = 1, springiness = 0;
    };
    static_assert(sizeof(Header) == 32);
    inline constexpr std::size_t Bytes = sizeof(Header) + sizeof(TransitionFrame);
    static_assert(Bytes == 78008);
    using Buffer = std::array<std::byte, Bytes>;

    inline bool encode(SheetGrid &positions, SheetGrid &velocities, float opacity,
        float springiness, std::uint64_t serial, Buffer &out) noexcept {
        if (!serial || !std::isfinite(opacity) || opacity < 0 || opacity > 1 ||
            !std::isfinite(springiness) || springiness < 0 || springiness > 1) return false;
        Header header;
        header.serial = serial;
        header.opacity = opacity;
        header.springiness = springiness;
        std::memcpy(out.data(), &header, sizeof(header));
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const auto p = to_point(positions[i]), v = to_point(velocities[i]);
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
                !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) ||
                std::abs(p.x) > 1e12F || std::abs(p.y) > 1e12F || std::abs(p.z) > 1e12F) return false;
            positions[i] = {p.x, p.y, p.z};
            velocities[i] = {v.x, v.y, v.z};
            const TransitionSample sample{p, v};
            std::memcpy(out.data() + sizeof(Header) + i * sizeof(sample), &sample, sizeof(sample));
        }
        return true;
    }

    inline bool decode(const Buffer &in, std::uint64_t serial, SheetGrid &positions,
        SheetGrid &velocities, double &opacity, double &springiness) noexcept {
        Header header;
        std::memcpy(&header, in.data(), sizeof(header));
        if (header.magic != 0x31485443 || header.version != 1 || header.vertices != SHEET_GRID_VERTICES ||
            header.reserved || !serial || header.serial != serial || !std::isfinite(header.opacity) ||
            header.opacity < 0 || header.opacity > 1 || !std::isfinite(header.springiness) ||
            header.springiness < 0 || header.springiness > 1) return false;
        for (std::size_t i = 0; i < positions.size(); ++i) {
            TransitionSample sample;
            std::memcpy(&sample, in.data() + sizeof(Header) + i * sizeof(sample), sizeof(sample));
            const auto p = sample.position, v = sample.velocity;
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
                !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) ||
                std::abs(p.x) > 1e12F || std::abs(p.y) > 1e12F || std::abs(p.z) > 1e12F) return false;
            positions[i] = {p.x, p.y, p.z};
            velocities[i] = {v.x, v.y, v.z};
        }
        opacity = header.opacity;
        springiness = header.springiness;
        return true;
    }
}  // namespace hyprimate::cloth_detail::handoff
