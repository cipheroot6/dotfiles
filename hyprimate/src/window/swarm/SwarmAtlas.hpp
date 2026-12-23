#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <cairo/cairo.h>

#include "window/swarm/SwarmSprite.hpp"

namespace hyprimate {
    struct SwarmSpriteSheet {
        std::vector<SpriteFrame> frames;
        double forward = 0.0;
        double stride = 1.0;
        double core_share = 0.0;
    };

    // Returns native premultiplied ARGB32 bytes in Cairo's native byte order.
    cairo_status_t bake_swarm_atlas(const std::string &creature, std::string_view directory,
        bool allow_embedded, SwarmSpriteSheet &sheet, std::vector<std::uint8_t> &pixels);
}
