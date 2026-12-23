#pragma once

#include <cmath>
#include <cstddef>
#include <span>

#include "window/paper/PaperSurface.hpp"

namespace paper_render_mesh_math {
    using hyprimate::Vec3;
    inline Vec3 subtract(Vec3 a, Vec3 b) {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }
    inline Vec3 cross(Vec3 a, Vec3 b) {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    inline Vec3 add(Vec3 lhs, Vec3 rhs) {
        return {lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
    }
    inline Vec3 scale(Vec3 point, double factor) {
        return {point.x * factor, point.y * factor, point.z * factor};
    }
    inline double dot(Vec3 lhs, Vec3 rhs) {
        return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
    }
    inline Vec3 normalized(Vec3 point) {
        const double LENGTH = std::sqrt(dot(point, point));
        return LENGTH > 1e-15 ? scale(point, 1 / LENGTH) : Vec3{0, 0, 1};
    }
    inline Vec3 face_normal(const hyprimate::PaperSurface &surface, std::size_t face) {
        const auto &vertices = surface.faces[face].vertex;
        return cross(subtract(surface.points[vertices[1]].position, surface.points[vertices[0]].position),
            subtract(surface.points[vertices[2]].position, surface.points[vertices[0]].position));
    }
    // Corners must be in the native adjacency traversal order, including repeats.
    inline Vec3 area_weighted_normal(std::span<const std::size_t> corners,
        std::span<const Vec3> face_normals) {
        Vec3 accumulated{};
        for (const auto corner : corners) accumulated = add(accumulated, face_normals[corner / 3]);
        return normalized(accumulated);
    }
}
