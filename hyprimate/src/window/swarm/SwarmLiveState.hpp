#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hyprland/src/helpers/DeformableMesh.hpp>

#include "window/swarm/SwarmMeshData.hpp"
#include "window/swarm/Swarm.hpp"
#include "window/swarm/SwarmSprite.hpp"
#include "window/swarm/SwarmSurfaceBody.hpp"

using SSwarmMeshes = hyprimate::SwarmMeshes<SMeshRenderVertex>;

struct SSwarmStyle {
    hyprimate::Swarm swarm{};
    std::string creature;  // what the running animation is drawn as
    SSwarmMeshes meshes{};
    SSwarmMeshes scratch_meshes{};
    std::uint64_t seed = 0;
};
