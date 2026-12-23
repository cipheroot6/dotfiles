#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <GLES3/gl3.h>

#include "window/swarm/SwarmMeshData.hpp"

namespace swarm_replay_test {
    struct Vertex {
        float x, y, u, v;
    };
    static_assert(sizeof(Vertex) == 4 * sizeof(float));

    using Meshes = hyprimate::SwarmMeshes<Vertex>;

    // Test-only offscreen reference for SwarmRenderer's Cairo atlas, layer blends, surface filter,
    // and final piece projection. The native compositor entry point itself requires compositor state.
    class NativeRaster {
      public:
        NativeRaster();
        explicit NativeRaster(std::string_view sprite);
        ~NativeRaster();
        NativeRaster(const NativeRaster &) = delete;
        NativeRaster &operator=(const NativeRaster &) = delete;
        NativeRaster(NativeRaster &&) = delete;
        NativeRaster &operator=(NativeRaster &&) = delete;

        [[nodiscard]] std::span<const std::uint8_t> atlas_pixels() const noexcept;
        [[nodiscard]] unsigned atlas_width() const noexcept;
        [[nodiscard]] unsigned atlas_height() const noexcept;

        [[nodiscard]] std::vector<std::uint8_t> render(GLuint source,
            unsigned source_width,
            unsigned source_height,
            unsigned capture_width,
            unsigned capture_height,
            const Meshes &meshes);

      private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

}
