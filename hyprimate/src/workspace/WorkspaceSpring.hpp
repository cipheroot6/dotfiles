#pragma once

#include <hyprutils/animation/Spring.hpp>

#include "workspace/WorkspaceTransition.hpp"

namespace hyprimate::workspace {
    // Native springs have no speed field. Stop a bounded journey at the first
    // turning point, or when the physical response has settled, whichever is earlier.
    double spring_travel_seconds(const Hyprutils::Animation::SSpringCurve &spring);

    // A journey has two physical endpoints, not an unbounded scalar target. Fit
    // the rising response into that interval instead of clipping overshoot,
    // sitting on the desktop, and then taking off again when the spring crosses one.
    Transition::Curve spring_curve(Hyprutils::Animation::SSpringCurve spring, double seconds);
}  // namespace hyprimate::workspace
