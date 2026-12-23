#pragma once

#include <cstddef>
#include <cstdint>

#include "window/cloth/ClothSolver.hpp"
#include "window/shared/SheetFrame.hpp"

// Thread-free definitions shared by the native recorder/worker and the guest-side movement step.
namespace hyprimate::cloth_detail {
    inline constexpr int GRID = SHEET_CELLS + 1;
    inline constexpr double STEP_SECONDS = 1.0 / 120.0;
    inline constexpr double OPEN_LENGTH = 1.4;
    inline constexpr double GRAVITY = 9.81;
    inline constexpr double FALLBACK_LENGTH = 0.18;
    inline constexpr float CLOTH_INV_MASS = 4.0F;

    enum class TerminalReason : std::uint8_t {
        Running,
        Completed,
        Cancelled,
        QueueOverflow,
        SolverFailure,
        RecordingFailure,
        RecordingAllocationFailure,
    };

    inline Vec3 add(Vec3 left, Vec3 right) noexcept {
        return {.x = left.x + right.x, .y = left.y + right.y, .z = left.z + right.z};
    }
    inline Vec3 mul(Vec3 vector, double factor) noexcept {
        return {.x = vector.x * factor, .y = vector.y * factor, .z = vector.z * factor};
    }
    inline Vec3 sub(Vec3 left, Vec3 right) noexcept {
        return add(left, mul(right, -1));
    }
    inline Vec3 lerp(Vec3 start, Vec3 end, double fraction) noexcept {
        return add(mul(start, 1 - fraction), mul(end, fraction));
    }
    inline SheetGrid rest_grid() noexcept {
        SheetGrid out{};
        auto *vertex = out.data();
        for (int j = 0; j < GRID; ++j) {
            for (int i = 0; i < GRID; ++i) {
                *vertex = {
                    .x = (static_cast<double>(i) / SHEET_CELLS) - 0.5,
                    .y = -static_cast<double>(j) / SHEET_CELLS,
                    .z = 0,
                };
                ++vertex;
            }
        }
        return out;
    }

    inline cloth::Point to_point(Vec3 point) noexcept {
        return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
    }
    inline std::size_t index(int column, int row) noexcept {
        return (static_cast<std::size_t>(row) * GRID) + column;
    }
    inline bool pinned_row(int row) noexcept {
        return row == 0;
    }
    inline float cloth_inverse_mass(int row) noexcept {
        // A sewn hem carries extra inertia without turning the whole panel into a heavy rubber
        // membrane.
        return CLOTH_INV_MASS /
               static_cast<float>(1 + (2 * smoothstep(.92, 1, static_cast<double>(row) / SHEET_CELLS)));
    }
}  // namespace hyprimate::cloth_detail
