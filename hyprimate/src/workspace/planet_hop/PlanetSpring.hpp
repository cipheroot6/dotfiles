#pragma once

#include <hyprutils/animation/Spring.hpp>

#include "workspace/WorkspaceTransition.hpp"

namespace hyprimate::workspace::planet_hop {
    // A globe journey has two physical endpoints, not an unbounded scalar target. Fit the
    // native spring's rising response into that interval instead of clipping overshoot,
    // sitting on the desktop, and then taking off again when the spring crosses one.
    Transition::Curve spring_curve(Hyprutils::Animation::SSpringCurve spring, double seconds);
}  // namespace hyprimate::workspace::planet_hop
