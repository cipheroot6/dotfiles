#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>
#include <numbers>
#include <span>

#include "window/swarm/SwarmAtlas.hpp"
#include "window/swarm/SwarmGeometry.hpp"
#include "window/swarm/SwarmSpriteLoader.hpp"

namespace hyprimate {
    constexpr int FRAME_PX = swarm_geometry::FRAME_PX;
    constexpr int GUTTER_PX = swarm_geometry::GUTTER_PX;
    constexpr int CELL_PX = swarm_geometry::CELL_PX;
    constexpr int SHAPE_CELLS = swarm_geometry::SHAPE_CELLS;
    cairo_status_t bake_swarm_atlas(const std::string &creature, std::string_view directory,
        bool allow_embedded, SwarmSpriteSheet &sheet,
        std::vector<std::uint8_t> &pixels) {
        using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
        const Surface source{hyprimate::load_swarm_sprite(
            creature, directory, allow_embedded), cairo_surface_destroy};
        auto *image = source.get();
        if (cairo_surface_status(image) != CAIRO_STATUS_SUCCESS) {
            return cairo_surface_status(image);
        }

        constexpr int COLUMNS = 4;
        constexpr int ROWS = 2;
        constexpr int FRAMES = COLUMNS * ROWS;
        const int WIDTH = (FRAMES + SHAPE_CELLS) * CELL_PX;
        const Surface backing{
            cairo_image_surface_create(CAIRO_FORMAT_ARGB32, WIDTH, CELL_PX), cairo_surface_destroy};
        auto *atlas = backing.get();
        cairo_t *context = cairo_create(atlas);
        const double FRAME_W = static_cast<double>(cairo_image_surface_get_width(image)) / COLUMNS;
        const double FRAME_H = static_cast<double>(cairo_image_surface_get_height(image)) / ROWS;
        for (int k = 0; k < FRAMES; ++k) {
            const double FRAME_X = (k * CELL_PX) + GUTTER_PX;
            cairo_save(context);
            cairo_rectangle(context, FRAME_X, GUTTER_PX, FRAME_PX, FRAME_PX);
            cairo_clip(context);
            cairo_translate(context, FRAME_X, GUTTER_PX);
            cairo_scale(context, FRAME_PX / FRAME_W, FRAME_PX / FRAME_H);
            const int FRAME_ROW = -(k / COLUMNS);
            cairo_set_source_surface(
                context, image, -(k % COLUMNS) * FRAME_W, static_cast<double>(FRAME_ROW) * FRAME_H);
            cairo_pattern_set_filter(cairo_get_source(context), CAIRO_FILTER_BEST);
            cairo_paint(context);
            cairo_restore(context);
        }
        const double SHAPES = FRAMES * CELL_PX;
        cairo_set_source_rgba(context, 0.0, 0.0, 0.0, 1.0);
        cairo_rectangle(context, SHAPES, 0.0, CELL_PX, CELL_PX);
        cairo_fill(context);
        cairo_arc(context,
            SHAPES + (CELL_PX * 1.5),
            CELL_PX * 0.5,
            0.5 * FRAME_PX,
            0.0,
            2.0 * std::numbers::pi);
        cairo_fill(context);
        const auto PAINT_STATUS = cairo_status(context);
        cairo_destroy(context);
        cairo_surface_flush(atlas);
        const auto STATUS =
            PAINT_STATUS == CAIRO_STATUS_SUCCESS ? cairo_surface_status(atlas) : PAINT_STATUS;

        if (STATUS == CAIRO_STATUS_SUCCESS) {
            // Premultiplied ARGB32 in native byte order: B, G, R, A in memory, as
            // DRM_FORMAT_ARGB8888 wants.
            const unsigned char *data = cairo_image_surface_get_data(atlas);
            const int STRIDE = cairo_image_surface_get_stride(atlas);
            pixels.resize(static_cast<std::size_t>(WIDTH) * CELL_PX * 4);
            auto source_rows = std::span{data, static_cast<std::size_t>(STRIDE) * CELL_PX};
            auto target_rows = std::span{pixels};
            for (int atlas_row = 0; atlas_row < CELL_PX; ++atlas_row) {
                std::memcpy(
                    target_rows.data(), source_rows.data(), static_cast<std::size_t>(WIDTH) * 4);
                source_rows = source_rows.subspan(STRIDE);
                target_rows = target_rows.subspan(static_cast<std::size_t>(WIDTH) * 4);
            }

            std::vector<std::uint8_t> alpha(static_cast<std::size_t>(FRAME_PX) * FRAME_PX);
            sheet.frames.clear();
            sheet.core_share = 1.0;
            for (int k = 0; k < FRAMES; ++k) {
                auto target = alpha.begin();
                auto atlas_rows =
                    std::span{pixels}.subspan(static_cast<std::size_t>(GUTTER_PX) * WIDTH * 4);
                for (int row_index = 0; row_index < FRAME_PX; ++row_index) {
                    const auto PIXEL_ROW = atlas_rows.subspan(
                        ((static_cast<std::size_t>(k) * CELL_PX) + GUTTER_PX) * 4,
                        static_cast<std::size_t>(FRAME_PX) * 4);
                    auto pixel = PIXEL_ROW.begin();
                    for (int col_index = 0; col_index < FRAME_PX; ++col_index) {
                        *target++ = *std::next(pixel, 3);
                        std::advance(pixel, 4);
                    }
                    atlas_rows = atlas_rows.subspan(static_cast<std::size_t>(WIDTH) * 4);
                }
                sheet.frames.push_back(hyprimate::measure_sprite(alpha, FRAME_PX));
                const auto &frame = sheet.frames.back();
                sheet.core_share =
                    std::min(sheet.core_share, frame.reach > 0.0 ? frame.core / frame.reach : 0.0);
            }
            sheet.forward = -0.5 * std::numbers::pi;
            sheet.stride = 1.0;
        }
        return STATUS;
    }
}
