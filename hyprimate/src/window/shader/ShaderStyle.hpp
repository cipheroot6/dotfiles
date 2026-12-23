#pragma once

#include <array>
#include <string>

#include "config_settings_generated.hpp"
#include "window/shared/PackageWindowStyle.hpp"

struct SSharedStyleResources;

struct SShaderModule : SPackageWindowBackend {
    using ResourceData = SPackageWindowBackend::ResourceData;
    using Request = SPackageWindowRequest;
    struct Resources : ResourceData {
        using AnimationPool = hyprimate::CSlotPool<hyprimate::animation::Slot<State>>;
        Resources() = default;
        explicit Resources(SSharedStyleResources &) {}
        AnimationPool animations;
    };

    static constexpr auto KIND = hyprimate::config::Style::Shader;

    static bool retry_native_open(const State &state, hyprimate::config::Style native) noexcept {
        using hyprimate::config::Style;
        // Other styles have not opted into restarting a faulted Open.
        // Construction is absent: its package backend has no native
        // substitution, so a faulted Open never restarts built-in Construction.
        return state.failed && state.event == hyprimate::shader::Event::Open &&
            state.banks[static_cast<std::size_t>(state.event)].allow_native_fallback &&
            (native == Style::Liquid || native == Style::Bubble);
    }
    static bool strict_open_request(const State &state) noexcept {
        return !state.banks[static_cast<std::size_t>(hyprimate::shader::Event::Open)].allow_native_fallback;
    }


    static std::array<Request, EVENT_COUNT> requests(const auto &config) {
        return {Request{config.open.effect, config.open.effectParameters, config.open.effectDuration},
            Request{config.close.effect, config.close.effectParameters, config.close.effectDuration},
            Request{config.move.shared.effect, config.move.shared.effectParameters, config.move.shared.effectDuration},
            Request{config.resize.shared.effect, config.resize.shared.effectParameters, config.resize.shared.effectDuration}};
    }
    // Explicit requests claim the event even when preparation or execution fails.
    // Automatic migration requests retain the native compatibility fallback.
    static std::array<bool, EVENT_COUNT> event_overrides(const ResourceData &resources) noexcept {
        std::array<bool, EVENT_COUNT> overrides{};
        for (std::size_t i = 0; i < overrides.size(); ++i)
            overrides[i] = resources.prepared[i].selected &&
                (resources.prepared[i].allow_native_fallback
                    ? resources.prepared[i].program != nullptr && !resources.backend_faulted[i]
                    : resources.prepared[i].program != nullptr || !resources.prepared[i].request_valid);
        return overrides;
    }
    static std::array<std::string, EVENT_COUNT> refresh(ResourceData &resources,
        std::array<Request, EVENT_COUNT> requests, bool force);
};
