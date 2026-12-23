#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <vector>

#include "window/swarm/Swarm.hpp"
#include "window/swarm/SwarmMeshData.hpp"
#include "window/swarm/SwarmSprite.hpp"

namespace hyprimate {
    namespace swarm_geometry {
        struct Box {
            double x, y, w, h;
            bool empty() const noexcept { return w == 0.0 || h == 0.0; }
        };

        inline constexpr int FRAME_PX = 192;
        inline constexpr int GUTTER_PX = 2;
        inline constexpr int CELL_PX = FRAME_PX + (2 * GUTTER_PX);
        inline constexpr int SHAPE_CELLS = 2;
        inline constexpr double FRAME_MARGIN = 0.5 * GUTTER_PX / FRAME_PX;
        inline constexpr double LAYER_GAP = 2.0;

        inline Box layer_box(const Box &source) {
            const double LEFT_EDGE = std::floor(source.x);
            const double TOP_EDGE = std::floor(source.y);
            return Box{LEFT_EDGE,
                TOP_EDGE,
                std::ceil(source.x + source.w) - LEFT_EDGE,
                std::ceil(source.y + source.h) - TOP_EDGE};
        }

        inline Vec2 layer_size(const Box &source) {
            const Box BOX = layer_box(source);
            return Vec2{(2.0 * BOX.w) + LAYER_GAP, BOX.h};
        }

        template <typename Vertex>
        void push_quad(std::vector<Vertex> &out,
            const Vertex &top_left,
            const Vertex &bottom_left,
            const Vertex &top_right,
            const Vertex &bottom_right) {
            out.push_back(top_left);
            out.push_back(bottom_left);
            out.push_back(top_right);
            out.push_back(top_right);
            out.push_back(bottom_left);
            out.push_back(bottom_right);
        }

        template <typename Vertex>
        void push_rect(std::vector<Vertex> &out,
            double left,
            double top,
            double right,
            double bottom,
            double left_u,
            double top_v,
            double right_u,
            double bottom_v) {
            const auto VERTEX = [](double pos_x, double pos_y, double tex_u, double tex_v) {
                return Vertex{
                    .x = static_cast<float>(pos_x),
                    .y = static_cast<float>(pos_y),
                    .u = static_cast<float>(tex_u),
                    .v = static_cast<float>(tex_v),
                };
            };
            push_quad(out,
                VERTEX(left, top, left_u, top_v),
                VERTEX(left, bottom, left_u, bottom_v),
                VERTEX(right, top, right_u, top_v),
                VERTEX(right, bottom, right_u, bottom_v));
        }

        struct SMaskPoint {
            double x = 0.0, y = 0.0, u = 0.0, v = 0.0;
        };

        struct PolygonPointCount {
            std::size_t value;
        };

        // Clips a convex polygon of `count` points to an axis-aligned box, in place, carrying its
        // texture coordinates along. Returns the new count; a quad clipped to a box has at most eight
        // points.
        inline std::size_t clip_to_box(std::array<SMaskPoint, 8> &polygon,
            PolygonPointCount initial_count,
            double left,
            double top,
            double right,
            double bottom) {
            std::size_t count = initial_count.value;
            const auto PASS = [&](bool along_x, double limit, bool keep_below) {
                std::array<SMaskPoint, 8> kept;
                std::size_t kept_count = 0;
                auto kept_it = std::span{kept}.begin();
                const auto VALUE = [&](const SMaskPoint &point) { return along_x ? point.x : point.y; };
                const auto INSIDE = [&](const SMaskPoint &point) {
                    return keep_below ? VALUE(point) <= limit : VALUE(point) >= limit;
                };
                const auto POINTS = std::span(polygon).first(count);
                for (auto point = POINTS.begin(); point != POINTS.end(); ++point) {
                    const SMaskPoint &start_point = *point;
                    const auto NEXT_POINT = std::next(point);
                    const SMaskPoint &end_point =
                        NEXT_POINT == POINTS.end() ? POINTS.front() : *NEXT_POINT;
                    if (INSIDE(start_point) && kept_count < kept.size()) {
                        *kept_it++ = start_point;
                        ++kept_count;
                    }
                    if (INSIDE(start_point) != INSIDE(end_point) && kept_count < kept.size()) {
                        const double FRACTION =
                            (limit - VALUE(start_point)) / (VALUE(end_point) - VALUE(start_point));
                        *kept_it++ = {
                            .x = start_point.x + ((end_point.x - start_point.x) * FRACTION),
                            .y = start_point.y + ((end_point.y - start_point.y) * FRACTION),
                            .u = start_point.u + ((end_point.u - start_point.u) * FRACTION),
                            .v = start_point.v + ((end_point.v - start_point.v) * FRACTION),
                        };
                        ++kept_count;
                    }
                }
                polygon = kept;
                count = kept_count;
            };
            PASS(true, left, false);
            PASS(true, right, true);
            PASS(false, top, false);
            PASS(false, bottom, true);
            return count;
        }
        inline bool standing(const SwarmAgent &agent) {
            return agent.docked && agent.turn <= 0.0;
        }

        inline bool visible_standing(const SwarmAgent &agent) {
            return agent.visible && standing(agent);
        }

        inline double silhouette_angle(const SwarmAgent &agent, double forward) {
            return hyprimate::sprite_rotation(agent.heading, forward, 1.0) -
                hyprimate::sprite_rotation(agent.heading, agent.rest, agent.turn);
        }

        inline double piece_angle(const SwarmAgent &agent) {
            return hyprimate::sprite_rotation(agent.heading, agent.rest, agent.turn);
        }

        enum class RotationKind { Silhouette, Piece };
        struct Rotation { double cosine, sine; };
        struct NativeRotation {
            Rotation operator()(const SwarmAgent &agent, RotationKind kind, double forward) const {
                const double angle = kind == RotationKind::Silhouette
                    ? silhouette_angle(agent, forward) : piece_angle(agent);
                const double cosine = std::cos(angle);
                const double sine = std::sin(angle);
                return {cosine, sine};
            }
        };

        // NOLINTNEXTLINE(readability-function-cognitive-complexity): Preserve hot geometry traversal,
        // clipping and FP order.
        template <typename Vertex, typename RotationProvider = NativeRotation>
        void fill(const Swarm &swarm,
            std::span<const SpriteFrame> frames,
            double forward,
            double stride,
            double core_share,
            const Box &source,
            const Box &output,
            Vec2 texture_origin,
            Vec2 texture_size,
            SwarmMeshes<Vertex> &meshes, RotationProvider &&rotations = RotationProvider{}) {
            meshes.mask.clear();
    meshes.creatures.clear();
    meshes.walking_cut.clear();
    meshes.content.clear();
    meshes.pieces.clear();
    meshes.bodies.clear();
    meshes.standing_at = 0.0;
    meshes.smoothing_radius = 0.0;
    meshes.corner_radius = 0.0;

    const auto AGENTS = swarm.agents();
    const Vec2 SIZE = swarm.size();
    const int FRAMES = static_cast<int>(frames.size());
    if (AGENTS.empty() || FRAMES == 0 || !(SIZE.x > 0.0) || !(SIZE.y > 0.0) || source.empty() ||
        output.empty()) {
        return;
    }

    const Box BOX = layer_box(source);
    const double SCALE_X = source.w / SIZE.x;
    const double SCALE_Y = source.h / SIZE.y;
    const double UNIT = std::min(SCALE_X, SCALE_Y);
    // The layer: walking creatures in its left half, everything standing in the window in its
    // right.
    const double WIDTH = (2.0 * BOX.w) + LAYER_GAP;
    const double STANDING_AT = BOX.w + LAYER_GAP;
    const double ATLAS_W = (FRAMES + SHAPE_CELLS) * CELL_PX;
    const double SOLID_U = (FRAMES + 0.5) * CELL_PX / ATLAS_W;
    meshes.standing_at = STANDING_AT;

    // Layer and output coordinates of a device-px point.
    const auto LAYER_X = [&](double pos_x, bool standing) {
        return (pos_x - BOX.x + (standing ? STANDING_AT : 0.0)) / WIDTH;
    };
    const auto LAYER_Y = [&](double pos_y) { return (pos_y - BOX.y) / BOX.h; };
    const auto OUTPUT_X = [&](double pos_x) { return (pos_x - output.x) / output.w; };
    const auto OUTPUT_Y = [&](double pos_y) { return (pos_y - output.y) / output.h; };

    // The window, once under each half.
    const double LEFT_U = (BOX.x - texture_origin.x) / texture_size.x;
    const double RIGHT_U = (BOX.x + BOX.w - texture_origin.x) / texture_size.x;
    const double TOP_V = (BOX.y - texture_origin.y) / texture_size.y;
    const double BOTTOM_V = (BOX.y + BOX.h - texture_origin.y) / texture_size.y;
    push_rect(meshes.content, 0.0, 0.0, BOX.w / WIDTH, 1.0, LEFT_U, TOP_V, RIGHT_U, BOTTOM_V);
    push_rect(meshes.content, STANDING_AT / WIDTH, 0.0, 1.0, 1.0, LEFT_U, TOP_V, RIGHT_U, BOTTOM_V);

    // An agent stands in the window once it is home and has swung round; until then it is a walking
    // piece.
    const bool HAS_STANDING = std::ranges::any_of(AGENTS, visible_standing);
    if (HAS_STANDING && swarm.rounding() > 0.0) {
        const auto SMALLEST = std::ranges::min_element(AGENTS, {}, &hyprimate::SwarmAgent::fit);
        // Keep joins smooth from the first detachment. Only the outer rounding relaxes;
        // shrinking the union length would briefly cut square holes around departing agents.
        meshes.smoothing_radius = std::min(20.0, 0.4 * SMALLEST->fit * UNIT);
        meshes.corner_radius =
            hyprimate::K_SWARM_SURFACE_CORNER_SCALE * meshes.smoothing_radius * swarm.rounding();
        meshes.bodies.reserve(AGENTS.size());
    }
    // What stands in the window is drawn first and in one piece, so it has no seams; the walkers go
    // over it.
    if (HAS_STANDING) {
        push_rect(meshes.pieces,
            OUTPUT_X(BOX.x),
            OUTPUT_Y(BOX.y),
            OUTPUT_X(BOX.x + BOX.w),
            OUTPUT_Y(BOX.y + BOX.h),
            STANDING_AT / WIDTH,
            0.0,
            1.0,
            1.0);
    }

    for (const hyprimate::SwarmAgent &creature_agent : AGENTS) {
        const double TILE_LEFT = source.x + (creature_agent.tile.x * SCALE_X);
        const double TILE_RIGHT =
            source.x + ((creature_agent.tile.x + creature_agent.tile.w) * SCALE_X);
        const double TILE_TOP = source.y + (creature_agent.tile.y * SCALE_Y);
        const double TILE_BOTTOM =
            source.y + ((creature_agent.tile.y + creature_agent.tile.h) * SCALE_Y);
        const double HOME_X = source.x + (creature_agent.home.x * SCALE_X);
        const double HOME_Y = source.y + (creature_agent.home.y * SCALE_Y);
        const bool STANDS = standing(creature_agent);

        if (!creature_agent.visible) {
            continue;
        }

        // The silhouette keeps its travel heading while the carried tile straightens beneath it.
        // Counter-rotate the mask by the piece transform, including throughout docking.
        const auto SILHOUETTE = [&](std::vector<Vertex> &out, double lock) {
            const int FRAME_INDEX = hyprimate::walk_frame(
                creature_agent.walk, stride * 2.0 * creature_agent.fit, FRAMES);
            const auto &frame = frames[static_cast<std::size_t>(FRAME_INDEX)];
            const double SIDE = sprite_size(frame,
                hyprimate::SpriteFit{creature_agent.fit * UNIT},
                hyprimate::SpriteCover{creature_agent.reach * std::max(SCALE_X, SCALE_Y)},
                hyprimate::SpriteLock{lock});
            const auto [FACING_COS, FACING_SIN] =
                rotations(creature_agent, RotationKind::Silhouette, forward);
            // Where a point of the frame lands: the creature's body on the tile's home, turned
            // about it.
            const auto FRAME_POINT = [&](double frame_x, double frame_y) {
                const double OFFSET_X = (frame_x - frame.centre.x) * SIDE;
                const double OFFSET_Y = (frame_y - frame.centre.y) * SIDE;
                return SMaskPoint{
                    .x = HOME_X + (OFFSET_X * FACING_COS) - (OFFSET_Y * FACING_SIN),
                    .y = HOME_Y + (OFFSET_X * FACING_SIN) + (OFFSET_Y * FACING_COS),
                    .u = ((FRAME_INDEX * CELL_PX) + GUTTER_PX + (frame_x * FRAME_PX)) / ATLAS_W,
                    .v = (GUTTER_PX + (frame_y * FRAME_PX)) / CELL_PX,
                };
            };
            const double LOW = -FRAME_MARGIN;
            const double HIGH = 1.0 + FRAME_MARGIN;
            std::array<SMaskPoint, 8> polygon{
                FRAME_POINT(LOW, LOW),
                FRAME_POINT(HIGH, LOW),
                FRAME_POINT(HIGH, HIGH),
                FRAME_POINT(LOW, HIGH),
            };
            const std::size_t POINTS = SIDE > 0.0 ? clip_to_box(polygon,
                                                        PolygonPointCount{4},
                                                        TILE_LEFT,
                                                        TILE_TOP,
                                                        TILE_RIGHT,
                                                        TILE_BOTTOM)
                                                  : 0;
            const auto VERTEX = [&](const SMaskPoint &point) {
                return Vertex{
                    .x = static_cast<float>(LAYER_X(point.x, STANDS)),
                    .y = static_cast<float>(LAYER_Y(point.y)),
                    .u = static_cast<float>(point.u),
                    .v = static_cast<float>(point.v),
                };
            };
            auto point = std::span{polygon}.begin();
            for (std::size_t i = 1; i + 1 < POINTS; ++i) {
                ++point;
                out.push_back(VERTEX(polygon.front()));
                out.push_back(VERTEX(*point));
                out.push_back(VERTEX(*std::next(point)));
            }
        };
        if (creature_agent.lock >= 1.0) {
            push_rect(meshes.mask,
                LAYER_X(TILE_LEFT, STANDS),
                LAYER_Y(TILE_TOP),
                LAYER_X(TILE_RIGHT, STANDS),
                LAYER_Y(TILE_BOTTOM),
                SOLID_U,
                0.5,
                SOLID_U,
                0.5);
        } else if (STANDS) {
            SILHOUETTE(meshes.creatures, 0.0);
        } else {
            SILHOUETTE(meshes.mask, creature_agent.lock);
        }

        if (STANDS) {
            if (creature_agent.lock > 0.0 && meshes.smoothing_radius > 0.0) {
                // Grow a stable body, not the sprite's raster outline. Gait frames stay on top
                // until engulfed, without changing the mass's contour as their limbs move.
                const double LOCK_BLEND =
                    creature_agent.lock * creature_agent.lock * (3.0 - (2.0 * creature_agent.lock));
                const double CORE = core_share * creature_agent.fit * UNIT;
                const double HALF_W = (TILE_RIGHT - TILE_LEFT) * 0.5;
                const double HALF_H = (TILE_BOTTOM - TILE_TOP) * 0.5;
                const double CORNER = std::min({HALF_W, HALF_H, meshes.corner_radius});
                meshes.bodies.push_back({
                    .centre_x = static_cast<float>(
                        std::lerp(HOME_X, (TILE_LEFT + TILE_RIGHT) * 0.5, LOCK_BLEND) - BOX.x),
                    .centre_y = static_cast<float>(
                        std::lerp(HOME_Y, (TILE_TOP + TILE_BOTTOM) * 0.5, LOCK_BLEND) - BOX.y),
                    .half_width = static_cast<float>(std::lerp(CORE, HALF_W, LOCK_BLEND)),
                    .half_height = static_cast<float>(std::lerp(CORE, HALF_H, LOCK_BLEND)),
                    .corner_radius = static_cast<float>(std::lerp(CORE, CORNER, LOCK_BLEND)),
                });
            }
            continue;
        }

        // Detached pieces are rounded on their own; only the standing mass uses union smoothing.
        // This keeps a closing tile from briefly becoming a sharp rectangle before its sprite
        // shrinks away from the tile's boundaries.
        if (creature_agent.lock > 0.0) {
            const double RADIUS = creature_agent.fit * UNIT;
            const double DISC_U = (FRAMES + 1.5) * CELL_PX / ATLAS_W;
            const double RADIUS_U = 0.5 * FRAME_PX / ATLAS_W;
            const double RADIUS_V = 0.5 * FRAME_PX / CELL_PX;
            for (unsigned corner = 0; corner < 4; ++corner) {
                const bool RIGHT = (corner & 1U) != 0U;
                const bool BOTTOM = (corner & 2U) != 0U;
                const double OUTER_X = RIGHT ? TILE_RIGHT : TILE_LEFT;
                const double INNER_X = RIGHT ? TILE_RIGHT - RADIUS : TILE_LEFT + RADIUS;
                const double OUTER_Y = BOTTOM ? TILE_BOTTOM : TILE_TOP;
                const double INNER_Y = BOTTOM ? TILE_BOTTOM - RADIUS : TILE_TOP + RADIUS;
                const double OUTER_U = DISC_U + (RIGHT ? RADIUS_U : -RADIUS_U);
                const double OUTER_V = 0.5 + (BOTTOM ? RADIUS_V : -RADIUS_V);
                push_rect(meshes.walking_cut,
                    LAYER_X(std::min(OUTER_X, INNER_X), false),
                    LAYER_Y(std::min(OUTER_Y, INNER_Y)),
                    LAYER_X(std::max(OUTER_X, INNER_X), false),
                    LAYER_Y(std::max(OUTER_Y, INNER_Y)),
                    RIGHT ? DISC_U : OUTER_U,
                    BOTTOM ? 0.5 : OUTER_V,
                    RIGHT ? OUTER_U : DISC_U,
                    BOTTOM ? OUTER_V : 0.5);
            }
        }

        // Piece: the tile, carried to where its agent is and turned about its home.
        const double SHIFT_X = (creature_agent.position.x - creature_agent.home.x) * SCALE_X;
        const double SHIFT_Y = (creature_agent.position.y - creature_agent.home.y) * SCALE_Y;
        const auto [ANGLE_COS, ANGLE_SIN] =
            rotations(creature_agent, RotationKind::Piece, forward);
        const auto PIECE = [&](double pos_x, double pos_y) {
            return Vertex{
                .x = static_cast<float>(OUTPUT_X(HOME_X + SHIFT_X + ((pos_x - HOME_X) * ANGLE_COS) -
                                                 ((pos_y - HOME_Y) * ANGLE_SIN))),
                .y = static_cast<float>(OUTPUT_Y(HOME_Y + SHIFT_Y + ((pos_x - HOME_X) * ANGLE_SIN) +
                                                 ((pos_y - HOME_Y) * ANGLE_COS))),
                .u = static_cast<float>(LAYER_X(pos_x, false)),
                .v = static_cast<float>(LAYER_Y(pos_y)),
            };
        };
        push_quad(meshes.pieces,
            PIECE(TILE_LEFT, TILE_TOP),
            PIECE(TILE_LEFT, TILE_BOTTOM),
            PIECE(TILE_RIGHT, TILE_TOP),
            PIECE(TILE_RIGHT, TILE_BOTTOM));
    }
}
    }  // namespace swarm_geometry
}  // namespace hyprimate
