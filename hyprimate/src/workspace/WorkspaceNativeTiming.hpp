#pragma once

#include <string>
#include <string_view>

#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/config/shared/animation/AnimationTree.hpp>

#include "workspace/WorkspaceSpring.hpp"

namespace hyprimate::workspace {
    // Refresh at request admission or configuration, not in the output-frame loop.
    struct WorkspaceNativeTiming {
        double duration = 0;
        std::string curve;
        SP<Hyprutils::Animation::SSpringCurve> spring;
        SP<Hyprutils::Animation::CBezierCurve> bezier;
        double spring_duration = 0;
        Transition::Curve response;

        [[nodiscard]] const Transition::Curve &resolve(
            const std::string & /*name*/, double /*seconds*/) const {
            return response;
        }

        bool update() {
            static const auto ENABLED = CConfigValue<Config::INTEGER>("animations:enabled");
            const auto &tree = Config::animationTree();
            const auto NODE = tree ? tree->getAnimationPropertyConfig("workspacesIn") : nullptr;
            // Capture curve identity too: hl.curve can replace a curve under the same name.
            const auto VALUES = NODE ? NODE->pValues.lock() : nullptr;
            const std::string &name = VALUES ? VALUES->internalBezier : curve;
            constexpr std::string_view PREFIX = "spring:";
            const bool IS_SPRING = name.starts_with(PREFIX);
            const auto SPRING = IS_SPRING && Animation::mgr()
                                    ? Animation::mgr()->getSpring(name.substr(PREFIX.size()))
                                    : nullptr;
            const auto BEZIER =
                !IS_SPRING && Animation::mgr() ? Animation::mgr()->getBezier(name) : nullptr;
            const bool REPLACED = spring != SPRING || bezier != BEZIER;
            if (spring != SPRING) {
                spring_duration = SPRING ? spring_travel_seconds(*SPRING) : 0;
                response = SPRING ? spring_curve(*SPRING, spring_duration) : Transition::Curve{};
            }
            spring = SPRING;
            bezier = BEZIER;
            double seconds = 0;
            if (*ENABLED != 0 && VALUES && VALUES->internalEnabled > 0) {
                seconds = SPRING ? spring_duration : VALUES->internalSpeed * .1;
            }
            const bool CHANGED = duration != seconds || curve != name || REPLACED;
            duration = seconds;
            curve = name;
            return CHANGED;
        }
    };
}  // namespace hyprimate::workspace
