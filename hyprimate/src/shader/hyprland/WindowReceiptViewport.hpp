#pragma once

#include <cstdint>

namespace hyprimate::shader {
    // Mapped window lifecycle poses have always used a selected-pose viewport.
    // worker Close must use it too, so its inherited checkpoint is rasterized
    // through exactly the same domain. Other Close routes retain their layout.
    [[nodiscard]] constexpr bool canonical_receipt_viewport(
        bool lifecycle, bool closing, std::uint32_t worker_version) noexcept {
        return lifecycle && (!closing || worker_version == 3);
    }
    // The host may use affine isolated sampling only for the ordinary v3
    // worker's proven clear+window-only color lease, never a blur replay.
    [[nodiscard]] constexpr bool mapped_worker_isolated_sampling(
        bool lifecycle, std::uint32_t worker_version, bool matte) noexcept {
        return lifecycle && worker_version == 3 && !matte;
    }
}  // namespace hyprimate::shader
