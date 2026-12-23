#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "shared/Core.hpp"

namespace hyprimate {

    // The cloth simulation projects its regular material grid into lit triangles.
    inline constexpr int SHEET_CELLS = 56;
    inline constexpr std::size_t SHEET_TRIANGLES =
        static_cast<std::size_t>(SHEET_CELLS) * SHEET_CELLS * 2;  // 6272
    inline constexpr std::size_t SHEET_GRID_VERTICES =
        static_cast<std::size_t>(SHEET_CELLS + 1) * (SHEET_CELLS + 1);

    // Sheet vertex positions, index j * (SHEET_CELLS + 1) + i for column i and row j (row 0 is the
    // window's top edge). Logical pixels relative to the rest capture centre: x right, y down, z
    // towards the viewer.
    using SheetGrid = std::array<Vec3, SHEET_GRID_VERTICES>;

    // The projected sheet, reused across frames. Triangle t has grid corners sheet_triangle(t), uv
    // sheet_uv(corner).
    struct SheetFrame {
        SheetFrame() noexcept;  // identity draw order, so the first projection starts from a valid
                                // permutation

        // Displayed grid vertex positions, relative to the rest capture centre, in units of the
        // rest size (x/W, y/H).
        std::array<Vec2, SHEET_GRID_VERTICES> position{};
        // Point extrema in the same units, accumulated during projection.
        Vec2 min_position{}, max_position{};
        // Per triangle, per corner, in [-1,1]: <0 darker, >0 lighter. All zero when unlit.
        std::array<std::array<float, 3>, SHEET_TRIANGLES> shade{};
        // Triangle ids sorted back to front.
        std::array<std::uint16_t, SHEET_TRIANGLES> order{};
        bool lit = false;
    };

    // Grid corners of triangle t, in the order matching shade[t] and the uv of each corner.
    const std::array<std::size_t, 3> &sheet_triangle(std::size_t triangle) noexcept;

    // Rest uv of a grid vertex in [0,1] over the rest capture.
    Vec2 sheet_uv(std::size_t vertex) noexcept;

    // The window at rest: every vertex in place, identity order, unlit.
    void flat_sheet(SheetFrame &out) noexcept;

    // Projects `world` onto the screen with a fixed perspective (eye 3 * sqrt(W * H) in front of
    // the sheet), orders the triangles back to front and lights them. `size` is the rest capture
    // size in logical pixels; `shading` in [0, 1] scales the lighting and 0 draws unlit.
    void project_sheet(const SheetGrid &world,
        Vec2 size,
        double shading,
        SheetFrame &out,
        double shine = 1.0) noexcept;

    // Extent-independent projection and signed area-weighted normals for current-capture
    // rasterization. The input is canonical world space, not a pixel-scaled SheetGrid.
    struct NormalizedSheet {
        std::array<std::array<float, 5>, 2 * SHEET_GRID_VERTICES> vertices;
        std::array<std::uint16_t, 3 * SHEET_TRIANGLES> indices;
        Vec2 min_position{}, max_position{};
    };
    void project_normalized_sheet(const SheetGrid &world, NormalizedSheet &out) noexcept;

}  // namespace hyprimate
