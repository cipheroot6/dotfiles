#pragma once

#include <vector>

#include "shader/GlesRuntime.hpp"

namespace hyprimate::workspace {
    // Per-output storage for the synchronous, non-owning scene input leases.
    // The capture banks and preview inventory remain pinned by the caller.
    struct WorkspacePackageScene {
        shader::WorkspaceSceneInputs inputs;
        std::vector<shader::WorkspaceSceneItem> previews;
        std::vector<shader::WorkspaceSceneItem> foreground;
    };
}  // namespace hyprimate::workspace
