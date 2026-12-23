// Standalone staging tool: reproduce SwarmRenderer.cpp's Cairo atlas and measurements.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <vector>

#include <cairo/cairo.h>
#include <png.h>

#include "window/swarm/SwarmSprite.hpp"

namespace {
constexpr int frame_px = 192, gutter = 2, cell = frame_px + 2 * gutter;
constexpr int frames = 8, width = (frames + 2) * cell;
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

bool write_png(const char *path, cairo_surface_t *surface) {
    // Cairo's native ARGB32 is premultiplied. Store those bytes as PNG RGBA
    // without unpremultiplying: the package decoder returns them unchanged,
    // preserving native linear filtering of the premultiplied atlas.
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * cell * 4);
    const auto *data = cairo_image_surface_get_data(surface);
    const int stride = cairo_image_surface_get_stride(surface);
    for (int y = 0; y < cell; ++y) {
        const auto *row = reinterpret_cast<const std::uint32_t *>(data + y * stride);
        for (int x = 0; x < width; ++x) {
            const std::uint32_t argb = row[x];
            auto *p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
            p[0] = static_cast<std::uint8_t>(argb >> 16);
            p[1] = static_cast<std::uint8_t>(argb >> 8);
            p[2] = static_cast<std::uint8_t>(argb);
            p[3] = static_cast<std::uint8_t>(argb >> 24);
        }
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = width;
    image.height = cell;
    image.format = PNG_FORMAT_RGBA;
    if (!png_image_write_to_file(&image, path, 0, pixels.data(), 0, nullptr)) {
        std::fprintf(stderr, "cannot write %s: %s\n", path, image.message);
        return false;
    }
    return true;
}
}

int main(int argc, char **argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: %s input.png atlas.png frame-metadata.json\n", argv[0]);
        return 2;
    }
    Surface image{cairo_image_surface_create_from_png(argv[1]), cairo_surface_destroy};
    if (cairo_surface_status(image.get()) != CAIRO_STATUS_SUCCESS) {
        std::fprintf(stderr, "cannot read %s: %s\n", argv[1],
            cairo_status_to_string(cairo_surface_status(image.get())));
        return 1;
    }
    Surface atlas{cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, cell), cairo_surface_destroy};
    Context context{cairo_create(atlas.get()), cairo_destroy};
    const double frame_w = static_cast<double>(cairo_image_surface_get_width(image.get())) / 4;
    const double frame_h = static_cast<double>(cairo_image_surface_get_height(image.get())) / 2;
    if (!(frame_w > 0 && frame_h > 0)) return 1;
    for (int k = 0; k < frames; ++k) {
        const double x = k * cell + gutter;
        cairo_save(context.get());
        cairo_rectangle(context.get(), x, gutter, frame_px, frame_px);
        cairo_clip(context.get());
        cairo_translate(context.get(), x, gutter);
        cairo_scale(context.get(), frame_px / frame_w, frame_px / frame_h);
        cairo_set_source_surface(context.get(), image.get(), -(k % 4) * frame_w, -(k / 4) * frame_h);
        cairo_pattern_set_filter(cairo_get_source(context.get()), CAIRO_FILTER_BEST);
        cairo_paint(context.get());
        cairo_restore(context.get());
    }
    const double shapes = frames * cell;
    cairo_set_source_rgba(context.get(), 0, 0, 0, 1);
    cairo_rectangle(context.get(), shapes, 0, cell, cell);
    cairo_fill(context.get());
    cairo_arc(context.get(), shapes + cell * 1.5, cell * .5, .5 * frame_px,
        0, 2 * std::numbers::pi);
    cairo_fill(context.get());
    const auto status = cairo_status(context.get());
    cairo_surface_flush(atlas.get());
    if (status != CAIRO_STATUS_SUCCESS || cairo_surface_status(atlas.get()) != CAIRO_STATUS_SUCCESS) {
        std::fprintf(stderr, "cannot bake atlas: %s\n", cairo_status_to_string(
            status != CAIRO_STATUS_SUCCESS ? status : cairo_surface_status(atlas.get())));
        return 1;
    }
    std::array<hyprimate::SpriteFrame, frames> measured{};
    std::vector<std::uint8_t> alpha(static_cast<std::size_t>(frame_px) * frame_px);
    const auto *data = cairo_image_surface_get_data(atlas.get());
    const int stride = cairo_image_surface_get_stride(atlas.get());
    double core_share = 1;
    for (int k = 0; k < frames; ++k) {
        for (int y = 0; y < frame_px; ++y) {
            const auto *row = reinterpret_cast<const std::uint32_t *>(data + (y + gutter) * stride);
            for (int x = 0; x < frame_px; ++x)
                alpha[static_cast<std::size_t>(y) * frame_px + x] =
                    static_cast<std::uint8_t>(row[k * cell + gutter + x] >> 24);
        }
        measured[k] = hyprimate::measure_sprite(alpha, frame_px);
        const auto &f = measured[k];
        core_share = std::min(core_share, f.reach > 0 ? f.core / f.reach : 0.0);
    }
    if (!write_png(argv[2], atlas.get())) return 1;
    FILE *metadata = std::fopen(argv[3], "w");
    if (!metadata) {
        std::perror(argv[3]);
        return 1;
    }
    bool ok = std::fprintf(metadata, "{\"core_share\":%.17g,\"frames\":[", core_share) >= 0;
    for (int i = 0; i < frames; ++i) {
        const auto &f = measured[i];
        ok = (std::fprintf(metadata, "%s{\"centre\":[%.17g,%.17g],\"core\":%.17g,\"reach\":%.17g}",
            i ? "," : "", f.centre.x, f.centre.y, f.core, f.reach) >= 0) && ok;
    }
    ok = (std::fprintf(metadata, "]}\n") >= 0) && ok;
    ok = (std::fclose(metadata) == 0) && ok;
    if (!ok) std::fprintf(stderr, "cannot write %s\n", argv[3]);
    return ok ? 0 : 1;
}
