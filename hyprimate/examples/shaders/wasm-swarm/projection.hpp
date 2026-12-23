#pragma once

#include "window/swarm/SwarmGeometry.hpp"

namespace swarm_projection {
using namespace hyprimate;
using namespace hyprimate::swarm_geometry;

struct Vertex { float x, y, u, v; };
// Tile rectangle, home-relative tile, fit/cover/frame radii, angle/lock/centre, atlas mapping.
struct Sprite { float rect[4], relative[4], sizing[4], orientation[4], atlas[4]; };
struct Rect { float rect[4], uv[4]; };
// Home-relative tile, normalized destination pivot and angle, layer UV rectangle.
struct Piece { float relative[4], pivot[4], uv[4]; };
static_assert(sizeof(Vertex) == 16 && sizeof(Sprite) == 80 && sizeof(Rect) == 32 && sizeof(Piece) == 48);

struct Projection {
    std::vector<Sprite> mask, creatures;
    std::vector<Rect> walking_cut;
    std::vector<Vertex> content;
    std::vector<Piece> pieces;
    std::vector<SwarmSurfaceBody> bodies;
    double standing_at = 0.0, smoothing_radius = 0.0, corner_radius = 0.0;
};

void fill(const Swarm &swarm, std::span<const SpriteFrame> frames, double forward, double stride,
    double core_share, const swarm_geometry::Box &source, const swarm_geometry::Box &output, Vec2 texture_origin,
    Vec2 texture_size, Projection &p) {
    p.mask.clear(); p.creatures.clear(); p.walking_cut.clear(); p.content.clear();
    p.pieces.clear(); p.bodies.clear();
    p.standing_at = p.smoothing_radius = p.corner_radius = 0.0;
    const auto agents = swarm.agents();
    const Vec2 size = swarm.size();
    const int frame_count = static_cast<int>(frames.size());
    if (agents.empty() || frame_count == 0 || !(size.x > 0.0) || !(size.y > 0.0) ||
        source.empty() || output.empty()) return;
    const swarm_geometry::Box box = layer_box(source);
    const double sx = source.w / size.x, sy = source.h / size.y;
    const double unit = std::min(sx, sy), width = 2.0 * box.w + LAYER_GAP;
    const double standing_at = box.w + LAYER_GAP;
    const double atlas_w = (frame_count + SHAPE_CELLS) * CELL_PX;
    const double solid_u = (frame_count + 0.5) * CELL_PX / atlas_w;
    p.standing_at = standing_at;
    const auto lx = [&](double x, bool stands) { return (x - box.x + (stands ? standing_at : 0.0)) / width; };
    const auto ly = [&](double y) { return (y - box.y) / box.h; };
    const auto ox = [&](double x) { return (x - output.x) / output.w; };
    const auto oy = [&](double y) { return (y - output.y) / output.h; };
    const double left_u = (box.x - texture_origin.x) / texture_size.x;
    const double right_u = (box.x + box.w - texture_origin.x) / texture_size.x;
    const double top_v = (box.y - texture_origin.y) / texture_size.y;
    const double bottom_v = (box.y + box.h - texture_origin.y) / texture_size.y;
    push_rect(p.content, 0.0, 0.0, box.w / width, 1.0, left_u, top_v, right_u, bottom_v);
    push_rect(p.content, standing_at / width, 0.0, 1.0, 1.0, left_u, top_v, right_u, bottom_v);
    const bool has_standing = std::ranges::any_of(agents, visible_standing);
    if (has_standing && swarm.rounding() > 0.0) {
        const auto smallest = std::ranges::min_element(agents, {}, &SwarmAgent::fit);
        p.smoothing_radius = std::min(20.0, 0.4 * smallest->fit * unit);
        p.corner_radius = K_SWARM_SURFACE_CORNER_SCALE * p.smoothing_radius * swarm.rounding();
        p.bodies.reserve(agents.size());
    }
    if (has_standing) {
        p.pieces.push_back({{0.0f, 0.0f, static_cast<float>(box.w), static_cast<float>(box.h)},
            {static_cast<float>(ox(box.x)), static_cast<float>(oy(box.y)), 0.0f, 0.0f},
            {static_cast<float>(standing_at / width), 0.0f, 1.0f, 1.0f}});
    }
    for (const SwarmAgent &a : agents) {
        const double left = source.x + a.tile.x * sx, right = source.x + (a.tile.x + a.tile.w) * sx;
        const double top = source.y + a.tile.y * sy, bottom = source.y + (a.tile.y + a.tile.h) * sy;
        const double home_x = source.x + a.home.x * sx, home_y = source.y + a.home.y * sy;
        const bool stands = standing(a);
        if (!a.visible) continue;
        Sprite sprite{};
        sprite.rect[0] = lx(left, stands); sprite.rect[1] = ly(top);
        sprite.rect[2] = lx(right, stands); sprite.rect[3] = ly(bottom);
        if (a.lock >= 1.0) {
            sprite.orientation[1] = 1.0f;
            sprite.atlas[0] = solid_u;
            p.mask.push_back(sprite);
        } else {
            const int index = walk_frame(a.walk, stride * 2.0 * a.fit, frame_count);
            const auto &frame = frames[static_cast<std::size_t>(index)];
            const double fit = a.fit * unit;
            if (std::isfinite(fit) && fit > 0.0 && std::isfinite(frame.reach) &&
                frame.reach > 0.0 && std::isfinite(frame.core) && frame.core > 0.0) {
                sprite.relative[0] = left - home_x; sprite.relative[1] = top - home_y;
                sprite.relative[2] = right - left; sprite.relative[3] = bottom - top;
                sprite.sizing[0] = fit; sprite.sizing[1] = a.reach * std::max(sx, sy);
                sprite.sizing[2] = frame.reach; sprite.sizing[3] = frame.core;
                sprite.orientation[0] = silhouette_angle(a, forward);
                sprite.orientation[1] = stands ? 0.0 : a.lock;
                sprite.orientation[2] = frame.centre.x; sprite.orientation[3] = frame.centre.y;
                sprite.atlas[0] = (index * CELL_PX + GUTTER_PX) / atlas_w;
                sprite.atlas[1] = FRAME_PX / atlas_w;
                sprite.atlas[2] = static_cast<double>(GUTTER_PX) / CELL_PX;
                sprite.atlas[3] = static_cast<double>(FRAME_PX) / CELL_PX;
                (stands ? p.creatures : p.mask).push_back(sprite);
            }
        }
        if (stands) {
            if (a.lock > 0.0 && p.smoothing_radius > 0.0) {
                const double blend = a.lock * a.lock * (3.0 - 2.0 * a.lock);
                const double core = core_share * a.fit * unit;
                const double hw = (right - left) * 0.5, hh = (bottom - top) * 0.5;
                const double corner = std::min({hw, hh, p.corner_radius});
                p.bodies.push_back({static_cast<float>(std::lerp(home_x, (left + right) * 0.5, blend) - box.x),
                    static_cast<float>(std::lerp(home_y, (top + bottom) * 0.5, blend) - box.y),
                    static_cast<float>(std::lerp(core, hw, blend)), static_cast<float>(std::lerp(core, hh, blend)),
                    static_cast<float>(std::lerp(core, corner, blend))});
            }
            continue;
        }
        if (a.lock > 0.0) {
            const double radius = a.fit * unit, disc_u = (frame_count + 1.5) * CELL_PX / atlas_w;
            const double ru = 0.5 * FRAME_PX / atlas_w, rv = 0.5 * FRAME_PX / CELL_PX;
            for (unsigned corner = 0; corner < 4; ++corner) {
                const bool r = (corner & 1U) != 0, b = (corner & 2U) != 0;
                const double out_x = r ? right : left, in_x = r ? right - radius : left + radius;
                const double out_y = b ? bottom : top, in_y = b ? bottom - radius : top + radius;
                const double out_u = disc_u + (r ? ru : -ru), out_v = 0.5 + (b ? rv : -rv);
                p.walking_cut.push_back({{static_cast<float>(lx(std::min(out_x, in_x), false)), static_cast<float>(ly(std::min(out_y, in_y))),
                    static_cast<float>(lx(std::max(out_x, in_x), false)), static_cast<float>(ly(std::max(out_y, in_y)))},
                    {static_cast<float>(r ? disc_u : out_u), static_cast<float>(b ? 0.5 : out_v),
                     static_cast<float>(r ? out_u : disc_u), static_cast<float>(b ? out_v : 0.5)}});
            }
        }
        const double shift_x = (a.position.x - a.home.x) * sx, shift_y = (a.position.y - a.home.y) * sy;
        p.pieces.push_back({{static_cast<float>(left - home_x), static_cast<float>(top - home_y),
                                static_cast<float>(right - home_x), static_cast<float>(bottom - home_y)},
            {static_cast<float>(ox(home_x + shift_x)), static_cast<float>(oy(home_y + shift_y)),
                static_cast<float>(piece_angle(a)), 0.0f},
            {static_cast<float>(lx(left, false)), static_cast<float>(ly(top)),
                static_cast<float>(lx(right, false)), static_cast<float>(ly(bottom))}});
    }
}
}
