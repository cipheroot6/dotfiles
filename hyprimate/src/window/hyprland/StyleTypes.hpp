#pragma once

#include "HyprWindowAnimations.hpp"
#include "window/bubble/BubbleStyle.hpp"
#include "window/burn/BurnStyle.hpp"
#include "window/cloth/ClothStyle.hpp"
#include "window/liquid/LiquidStyle.hpp"
#include "window/paper/PaperStyle.hpp"
#include "window/shader/ShaderStyle.hpp"
#include "window/smoke/SmokeStyle.hpp"
#include "window/swarm/SwarmStyle.hpp"

namespace hyprimate::window {
    inline constexpr bool is_shader_backed_style(hyprimate::config::Style style) noexcept {
        return style == SShaderModule::KIND || style == SSwarmModule::KIND;
    }
}  // namespace hyprimate::window
