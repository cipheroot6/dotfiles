#include <algorithm>
#include <cmath>
#include <numbers>

#include "shared/NumericDomain.hpp"
#include "window/swarm/SwarmSprite.hpp"

namespace hyprimate {
    namespace {
        constexpr double COVER_MARGIN =
            1.06;  // core overshoots its tile slightly, so coverage is complete before lock 1
        // Geometry beyond logical desktop scale is not a meaningful sprite size.
        constexpr double MAX_SPRITE_SIZE = 1e9;
    }

    int walk_frame(double travel, double stride, int frames) noexcept {
        if (frames <= 1 || !(stride > 0.0) || !std::isfinite(travel)) {
            return 0;
        }
        double cycles = travel / stride;
        // Beyond 2^52 a double cannot retain a fractional cycle. Reduce the distance
        // before division in this rare case, including when the quotient overflowed.
        if (std::abs(cycles) >= 0x1p52) {
            cycles = std::fmod(travel, stride) / stride;
        }
        return std::clamp(static_cast<int>((cycles - std::floor(cycles)) * frames), 0, frames - 1);
    }

    double sprite_rotation(double heading, double from, double turn) noexcept {
        return std::clamp(turn, 0.0, 1.0) * std::remainder(heading - from, 2.0 * std::numbers::pi);
    }

    double sprite_size(
        const SpriteFrame &frame, SpriteFit fit, SpriteCover cover, SpriteLock lock) noexcept {
        const double REACH = finite_or(frame.reach, 0.0);
        const double CORE = finite_or(frame.core, 0.0);
        const double FIT = finite_or(fit.value, 0.0);
        if (!(REACH > 0.0) || !(CORE > 0.0) || !(FIT > 0.0)) {
            return 0.0;
        }

        const double LOG_LOOSE = std::log(FIT) - std::log(REACH);
        const double COVER_VALUE = std::max(0.0, finite_or(cover.value, 0.0));
        const double LOG_WHOLE = COVER_VALUE > 0.0
                                     ? std::max(LOG_LOOSE,
                                           std::log(COVER_MARGIN) + std::log(COVER_VALUE) -
                                               std::log(CORE))
                                     : LOG_LOOSE;
        const double LOCK = std::clamp(finite_or(lock.value, 0.0), 0.0, 1.0);
        const double LOG_SIZE = std::lerp(LOG_LOOSE, LOG_WHOLE, LOCK);
        if (LOG_SIZE >= std::log(MAX_SPRITE_SIZE)) {
            return MAX_SPRITE_SIZE;
        }
        return std::exp(LOG_SIZE);
    }

}  // namespace hyprimate
