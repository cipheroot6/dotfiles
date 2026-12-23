#pragma once

#include <array>
#include <cstdint>

#include "../../examples/shaders/hyprimate_window_v1.h"

namespace hyprimate::shader {
    enum class WindowProjectStatus { Staged, Awaiting, Committed, Complete, Error };
    enum class WindowPoseSelection { Staged, Committed };
    enum class WindowDrawMode { Owner, Replay };
    // A moving edge may change either side, but each axis must retain one edge.
    bool motion_pose_current(std::uint64_t now,
        std::uint64_t tick,
        const std::array<double, 4> &capture,
        const double (&current)[4],
        bool resize) noexcept;
}  // namespace hyprimate::shader
