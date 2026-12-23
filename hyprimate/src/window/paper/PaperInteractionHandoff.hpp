#pragma once

#include <algorithm>
#include <array>
#include <bit>
 
#include <cmath>
 
#include <optional>
 
#include "window/paper/PaperInteraction.hpp"
 
#include <cstddef>
 
#include <cstdint>
 
#include <cstring>
 
#include <span>
 
#include <utility>
 
#include "window/paper/PaperSurface.hpp"
 
namespace hyprimate::paper_interaction_handoff {
    inline constexpr std::size_t Side = 25, Cells = Side - 1, Points = Side * Side;
    // Logical dimensions are independent of mesh capacity and device scale. Bound
    // them to a 16K canvas; the interaction grid and handoff remain fixed-size.
    inline constexpr double MaxLogicalExtent = 16384;
    inline constexpr std::size_t Bytes = 80 + Points * 3 * sizeof(double);
    inline constexpr std::size_t SnapshotBytes = 4 + 4 + (12 * 2 + 3) * sizeof(double);
    inline constexpr std::size_t V3Bytes = Bytes + SnapshotBytes;
    static_assert(Bytes == 15080 && V3Bytes == 15304);
    inline constexpr std::uint32_t Magic = 0x31484950;
    using Buffer = std::array<std::byte, Bytes>;
    using V3Buffer = std::array<std::byte, V3Bytes>;
    static_assert(std::endian::native == std::endian::little);
 
    [[nodiscard]] inline bool decode_v2(std::span<const std::byte>, std::uint64_t, PaperSurface&);
    namespace detail {
        template<class T> void put(std::span<std::byte> out, std::size_t &at, T value) noexcept {
            std::memcpy(out.data() + at, &value, sizeof value);
            at += sizeof value;
        }
        template<class T> T get(std::span<const std::byte> in, std::size_t &at) noexcept {
            T value{};
            std::memcpy(&value, in.data() + at, sizeof value);
            at += sizeof value;
            return value;
        }
        inline std::uint64_t checksum(std::span<const std::byte> bytes) noexcept {
            std::uint64_t value = 14695981039346656037ULL;
            for (auto b : bytes) value = (value ^ std::to_integer<unsigned char>(b)) * 1099511628211ULL;
            return value;
        }
        inline bool position(double value) noexcept {
            return std::isfinite(value) && std::abs(value) <= 100;
        }
        inline bool unit(double value) noexcept {
            return std::isfinite(value) && value >= 0 && value <= 1;
        }
        inline bool size(double value) noexcept {
            return std::isfinite(value) && value >= 1 && value <= MaxLogicalExtent;
        }
    }

    [[nodiscard]] inline bool encode(const PaperSurface &surface, std::uint64_t serial, Buffer &out) noexcept {
        if (!serial || !surface.interaction_mesh || surface.points.size() != Points ||
            surface.faces.size() != Cells * Cells * 2 || !detail::size(surface.size.x) ||
            !detail::size(surface.size.y) || !std::isfinite(surface.thickness) ||
            surface.thickness <= 0 || surface.thickness > 1 || !detail::unit(surface.opacity) ||
            !detail::unit(surface.shading) || !detail::unit(surface.shadow_strength)) return false;
        const float crease = surface.faces.front().crease[0];
        if (!detail::unit(crease)) return false;
        for (std::size_t y = 0; y < Side; ++y) for (std::size_t x = 0; x < Side; ++x) {
            const auto &p = surface.points[y * Side + x];
            if (p.uv.x != static_cast<double>(x) / Cells || p.uv.y != static_cast<double>(y) / Cells ||
                !detail::position(p.position.x) || !detail::position(p.position.y) ||
                !detail::position(p.position.z)) return false;
        }
        for (std::size_t y = 0; y < Cells; ++y) for (std::size_t x = 0; x < Cells; ++x) {
            const auto a = static_cast<std::uint32_t>(y * Side + x);
            const std::uint32_t b = a + 1, c = a + static_cast<std::uint32_t>(Side), d = c + 1;
            const auto face = (y * Cells + x) * 2;
            if (surface.faces[face].vertex != std::array<std::uint32_t, 3>{a, b, d} ||
                surface.faces[face + 1].vertex != std::array<std::uint32_t, 3>{a, d, c} ||
                surface.faces[face].crease != std::array<float, 3>{crease, crease, crease} ||
                surface.faces[face + 1].crease != std::array<float, 3>{crease, crease, crease}) return false;
        }
        std::size_t at = 0;
        detail::put(std::span(out), at, Magic);
        detail::put(std::span(out), at, std::uint32_t{2});
        detail::put(std::span(out), at, std::uint32_t{Bytes});
        detail::put(std::span(out), at, crease);
        detail::put(std::span(out), at, serial);
        for (double value : {surface.size.x, surface.size.y, static_cast<double>(surface.thickness),
                static_cast<double>(surface.opacity), static_cast<double>(surface.shading), surface.shadow_strength})
            detail::put(std::span(out), at, value);
        for (const auto &p : surface.points) {
            detail::put(std::span(out), at, p.position.x);
            detail::put(std::span(out), at, p.position.y);
            detail::put(std::span(out), at, p.position.z);
        }
        detail::put(std::span(out), at, detail::checksum(std::span(out).first(at)));
        return at == Bytes;
    }
    [[nodiscard]] inline bool encode(const PaperSurface &surface, std::uint64_t serial,
        const PaperInteraction::Snapshot &state, V3Buffer &out) noexcept {
        PaperInteraction validator;
        if (!validator.restore(state)) return false;
        Buffer geometry{};
        if (!encode(surface, serial, geometry)) return false;
        std::copy(geometry.begin(), geometry.end() - 8, out.begin());
        std::size_t at = Bytes - 8;
        detail::put(std::span(out), at, std::uint32_t{1});
        const auto responses = [&](const auto &values) {
            for (const auto &value : values) {
                detail::put(std::span(out), at, value.drive);
                detail::put(std::span(out), at, value.value);
            }
        };
        responses(state.grow); responses(state.shrink);
        responses(state.velocity); responses(state.acceleration);
        detail::put(std::span(out), at, state.previous_velocity.x);
        detail::put(std::span(out), at, state.previous_velocity.y);
        detail::put(std::span(out), at, state.phase);
        detail::put(std::span(out), at, std::uint32_t{state.initialized ? 1U : 0U});
        detail::put(std::span(out), at, detail::checksum(std::span(out).first(at)));
        if (at != V3Bytes) return false;
        std::uint32_t version = 3, length = V3Bytes;
        std::memcpy(out.data() + 4, &version, sizeof version);
        std::memcpy(out.data() + 8, &length, sizeof length);
        const auto hash = detail::checksum(std::span(out).first(V3Bytes - 8));
        std::memcpy(out.data() + V3Bytes - 8, &hash, sizeof hash);
        return true;
    }
    [[nodiscard]] inline bool decode(std::span<const std::byte> bytes, std::uint64_t expected_serial,
        PaperSurface &out, std::optional<PaperInteraction::Snapshot> &state) {
        if (!expected_serial || bytes.size() < 12) return false;
        std::size_t header = 0;
        if (detail::get<std::uint32_t>(bytes, header) != Magic) return false;
        const auto version = detail::get<std::uint32_t>(bytes, header);
        const auto expected_size = version == 2 ? Bytes : version == 3 ? V3Bytes : 0;
        if (!expected_size || bytes.size() != expected_size ||
            detail::get<std::uint32_t>(bytes, header) != expected_size) return false;
        PaperSurface surface;
        if (version == 2) {
            // Decode through the geometry-compatible legacy overload below.
            if (!decode_v2(bytes, expected_serial, surface)) return false;
            out = std::move(surface);
            state.reset();
            return true;
        }
        // Header already validated above.

        Buffer geometry{};
        std::copy(bytes.begin(), bytes.begin() + Bytes - 8, geometry.begin());
        std::uint32_t v2 = 2, v2len = Bytes;
        std::memcpy(geometry.data() + 4, &v2, sizeof v2);
        std::memcpy(geometry.data() + 8, &v2len, sizeof v2len);
        const auto geometry_hash = detail::checksum(std::span(geometry).first(Bytes - 8));
        std::memcpy(geometry.data() + Bytes - 8, &geometry_hash, sizeof geometry_hash);
        if (!decode_v2(geometry, expected_serial, surface)) return false;
        std::size_t at = Bytes - 8;
        PaperInteraction::Snapshot snapshot;
        snapshot.version = detail::get<std::uint32_t>(bytes, at);
        const auto responses = [&](auto &values) {
            for (auto &value : values) {
                value.drive = detail::get<double>(bytes, at);
                value.value = detail::get<double>(bytes, at);
            }
        };
        responses(snapshot.grow); responses(snapshot.shrink);
        responses(snapshot.velocity); responses(snapshot.acceleration);
        snapshot.previous_velocity = {detail::get<double>(bytes, at), detail::get<double>(bytes, at)};
        snapshot.phase = detail::get<double>(bytes, at);
        const auto initialized = detail::get<std::uint32_t>(bytes, at);
        if (initialized > 1) return false;
        snapshot.initialized = initialized != 0;
        PaperInteraction validator;
        if (!validator.restore(snapshot) ||
            detail::get<std::uint64_t>(bytes, at) != detail::checksum(bytes.first(V3Bytes - 8)) ||
            at != V3Bytes) return false;
        out = std::move(surface);
        state = snapshot;
        return true;
    }

    [[nodiscard]] inline bool decode_v2(std::span<const std::byte> bytes, std::uint64_t expected_serial,
        PaperSurface &out) {
        if (bytes.size() != Bytes || !expected_serial) return false;
        std::size_t at = 0;
        if (detail::get<std::uint32_t>(bytes, at) != Magic ||
            detail::get<std::uint32_t>(bytes, at) != 2 ||
            detail::get<std::uint32_t>(bytes, at) != Bytes) return false;
        const float crease = detail::get<float>(bytes, at);
        if (!detail::unit(crease) || detail::get<std::uint64_t>(bytes, at) != expected_serial) return false;
        const double width = detail::get<double>(bytes, at), height = detail::get<double>(bytes, at);
        const double thickness = detail::get<double>(bytes, at), opacity = detail::get<double>(bytes, at);
        const double shading = detail::get<double>(bytes, at), shadow = detail::get<double>(bytes, at);
        if (!detail::size(width) || !detail::size(height) || !std::isfinite(thickness) ||
            thickness <= 0 || thickness > 1 || !detail::unit(opacity) || !detail::unit(shading) ||
            !detail::unit(shadow) || static_cast<double>(static_cast<float>(thickness)) != thickness ||
            static_cast<double>(static_cast<float>(opacity)) != opacity ||
            static_cast<double>(static_cast<float>(shading)) != shading) return false;
        const auto position_offset = at;
        for (std::size_t i = 0; i < Points * 3; ++i)
            if (!detail::position(detail::get<double>(bytes, at))) return false;
        if (detail::get<std::uint64_t>(bytes, at) != detail::checksum(bytes.first(Bytes - 8)) || at != Bytes)
            return false;
        PaperSurface surface;
        surface.size = {width, height}; surface.thickness = static_cast<float>(thickness);
        surface.opacity = static_cast<float>(opacity); surface.shading = static_cast<float>(shading);
        surface.shadow_strength = shadow; surface.interaction_mesh = true;
        surface.points.resize(Points); surface.faces.resize(Cells * Cells * 2);
        at = position_offset;
        for (std::size_t y = 0; y < Side; ++y) for (std::size_t x = 0; x < Side; ++x) {
            auto &p = surface.points[y * Side + x];
            p.position = {detail::get<double>(bytes, at), detail::get<double>(bytes, at), detail::get<double>(bytes, at)};
            p.uv = {static_cast<double>(x) / Cells, static_cast<double>(y) / Cells};
        }
        for (std::size_t y = 0; y < Cells; ++y) for (std::size_t x = 0; x < Cells; ++x) {
            const auto a = static_cast<std::uint32_t>(y * Side + x);
            const std::uint32_t b = a + 1, c = a + static_cast<std::uint32_t>(Side), d = c + 1;
            const auto face = (y * Cells + x) * 2;
            surface.faces[face] = {{a, b, d}, {crease, crease, crease}};
            surface.faces[face + 1] = {{a, d, c}, {crease, crease, crease}};
        }
        out = std::move(surface);
        return true;
    }
    [[nodiscard]] inline bool decode(std::span<const std::byte> bytes, std::uint64_t expected_serial,
        PaperSurface &out) {
        if (bytes.size() == V3Bytes) {
            std::optional<PaperInteraction::Snapshot> state;
            return decode(bytes, expected_serial, out, state);
        }
        return decode_v2(bytes, expected_serial, out);
    }
} // namespace hyprimate::paper_interaction_handoff
