#include "window/bubble/BubbleFoam.hpp"

#include <stdexcept>

namespace hyprimate {
    std::size_t BubbleFoam::checked_slot(int slot) const {
        const auto index = static_cast<std::size_t>(slot);
        if (index >= budget) {
            throw std::out_of_range("BubbleFoam::film slot");
        }
        return index;
    }
}  // namespace hyprimate
