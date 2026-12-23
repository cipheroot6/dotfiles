#pragma once

#include <algorithm>

namespace hyprimate::shader::gles_detail {
    // Bound unsent integration separately from the worker queue. Excess wall
    // time stretches the effect and is reported by the owner, never hidden.
    struct WorkerAdvanceBacklog {
        static constexpr double Slice = 1.0 / 240.0;
        static constexpr double MaxUnsent = 0.05;
        static constexpr double PreparationSlice = 0.05;
        static constexpr double MaxStretch = 4.0;

        double seconds{};

        [[nodiscard]] double observe(double delta) noexcept {
            const double total = seconds + delta;
            seconds = std::min(total, MaxUnsent);
            return total - seconds;
        }
        void accepted(double advance) noexcept { seconds = std::max(0.0, seconds - advance); }
        [[nodiscard]] static bool timed_out(double elapsed, double duration) noexcept {
            return duration > 0 && elapsed > MaxStretch * duration;
        }
    };
}
