#pragma once

#include <string>

#include "shader/Package.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"

namespace hyprimate::shader::test {
    bool verify_swarm_host_selection_cache(const Package &package, const Values &values,
        std::string &error);
}
