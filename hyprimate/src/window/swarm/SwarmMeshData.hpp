#pragma once

#include <vector>

#include "window/swarm/SwarmSurfaceBody.hpp"

namespace hyprimate {
    template <typename Vertex>
    struct SwarmMeshes {
        std::vector<Vertex> mask;  // silhouettes and merged tiles
        std::vector<Vertex> creatures;  // standing sprites over the smooth mass
        std::vector<Vertex> walking_cut;
        std::vector<Vertex> content;  // window contents under each half of the layer
        std::vector<Vertex> pieces;  // standing mass and walking tiles
        std::vector<SwarmSurfaceBody> bodies;
        double standing_at = 0.0;  // start of standing half, in layer pixels
        double smoothing_radius = 0.0;
        double corner_radius = 0.0;
    };
}  // namespace hyprimate
