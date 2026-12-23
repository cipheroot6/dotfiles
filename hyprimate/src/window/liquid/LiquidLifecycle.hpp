#pragma once

#include <cstdint>
#include <optional>

#include "window/liquid/LiquidPose.hpp"

namespace hyprimate {
    // Present only for an accepted raw translation, including during an open or a resize.
    struct LiquidTranslation {
        const Box &from_body;
        const Box &body;
    };

    constexpr bool liquid_starts_motion(bool translated, LiquidStrength strength) noexcept {
        return translated && strength.value > 0.0;
    }

    struct LiquidObservation {
        double elapsed = 0;  // Seconds, including zero for the first observation.
        const Box &body;
        const Box &capture;
        const Box &rest_capture;
        std::optional<LiquidTranslation> translation;
        bool movement_enabled = false;
        bool open_enabled = false;
    };

    enum class LiquidPlacement { None, Drive, Release };
    struct LiquidAdvance {
        LiquidPlacement placement = LiquidPlacement::None;
        Box body{};  // Used only for Drive, in the same logical coordinates as the observation.
        bool running = false;
    };

    enum class LiquidClose { Owned, Native, Declined };

    // One per acquisition. Motion handoffs keep this state; only the adapter changes the
    // observation and tuning. Edge resolution, application of placement, and drawing are external.
    struct LiquidLifecycle {
        explicit LiquidLifecycle(LiquidParams movement, std::uint64_t seed) noexcept;

        bool begin_open(const EdgeFrame &frame, const TransitionParams &params, double strength) noexcept;
        LiquidClose begin_close(const Box &body,
            const Box &goal_body,
            const std::optional<EdgeFrame> &frame,
            const TransitionParams &params,
            double strength,
            bool splash) noexcept;

        LiquidAdvance advance(const LiquidObservation &observation,
            const LiquidParams &movement,
            LiquidStrength strength,
            LiquidDrive emerge_drag);

        // Project without stepping: fit at the capture size to be drawn and borrow the pose.
        // Call after advance; the guest uses the actual post-placement capture for projection.
        LiquidPose fit_pose(Vec2 size);
        [[nodiscard]] LiquidPose pose() const noexcept;

        LiquidMesh mesh;
        EdgeTransition transition{};
        LiquidPoseGrid grid{};
        std::optional<Edge> origin;
        Vec2 compensation{.x = 1.0, .y = 1.0};
        double displacement_gain = 1.0;
        double close_strength = 0.0;
        bool box_driven = false;
        bool dying = false;
        bool owned = false;
    };
}  // namespace hyprimate
