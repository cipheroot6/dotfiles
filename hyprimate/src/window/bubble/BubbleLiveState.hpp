#pragma once

#include <cstdint>

#include "Bubble.hpp"
#include "BubbleVestige.hpp"
#include "window/WindowAnimationFacts.hpp"

// A transition's hold on its impact clock. However the transition stops, the clock is marked:
// cancel() when its droplets vanish (an aborted opening), otherwise ended, so pending beads never
// wait on a clock that no longer advances.
class CBubbleImpactLease {
  public:
    CBubbleImpactLease() = default;
    CBubbleImpactLease(const CBubbleImpactLease &) = delete;
    CBubbleImpactLease &operator=(const CBubbleImpactLease &) = delete;
    CBubbleImpactLease(CBubbleImpactLease &&) noexcept = default;
    CBubbleImpactLease &operator=(CBubbleImpactLease &&other) noexcept;
    ~CBubbleImpactLease();

    void start();
    void advance(double elapsed);
    void cancel();
    void release();
    [[nodiscard]] bool running() const;
    [[nodiscard]] const SP<SBubbleImpactClock> &clock() const;

  private:
    SP<SBubbleImpactClock> m_clock;
};

struct SBubbleStyle {
    hyprimate::Bubble bubble;
    // Backdrops are owned by the module's per-entry visual cache.
    bool shell_impacts_deposited = false;
    bool window_impacts_deposited = false;
    CBubbleImpactLease impacts;
    std::uint64_t wake = 0;  // the Vestige wake this window's movement is laying down
};
