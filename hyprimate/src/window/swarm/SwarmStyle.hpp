#pragma once

#include <array>
#include <optional>
#include <string>
#include <utility>

#include "config_settings_generated.hpp"
#include "window/shared/PackageWindowStyle.hpp"

struct SSharedStyleResources;

struct SSwarmState : SPackageWindowState {
    SSwarmState() = default;
    explicit SSwarmState(SPackageWindowState &&base) : SPackageWindowState(std::move(base)) {}
};

struct SSwarmResources : SPackageWindowBackend::ResourceData {
    using AnimationPool = hyprimate::CSlotPool<hyprimate::animation::Slot<SSwarmState>>;
    explicit SSwarmResources(SSharedStyleResources &) {}
    AnimationPool animations;
    std::optional<hyprimate::config::SSwarmSettings> swarm_settings;
};

struct SSwarmModule : SPackageWindowBackend {
    using State = SSwarmState;
    using Resources = SSwarmResources;
    using Settings = SPackageWindowBackend::Settings;
    using Prepared = SPackageWindowBackend::Prepared;
    static constexpr auto KIND = hyprimate::config::Style::Swarm;
    static constexpr bool DEFAULT_MAPPED_MOVE = true;
    static constexpr bool SUPPORTS_OUTPUT_GEOMETRY_CHANGES = true;
    static constexpr bool MAP_TRANSLATED_RESIZE_TO_MOVE = true;

    static State start(const Resources &resources, std::uint64_t seed) {
        return State{SPackageWindowBackend::start(resources, seed)};
    }
    static bool begin_motion(State &state, const hyprimate::animation::Place &place,
        Resources &resources, hyprimate::animation::MotionKind kind);
    static hyprimate::animation::CloseStart close(State &state, const hyprimate::animation::Place &place,
        Resources &resources);
    static hyprimate::animation::Frame initial_close_frame(State &state,
        const hyprimate::animation::Step &step, Resources &resources) noexcept;
    static hyprimate::animation::Frame advance(State &state, const hyprimate::animation::Step &step,
        Resources &resources, hyprimate::animation::Effects &effects);
    static bool refresh_selection_values(hyprimate::shader::Values &target,
        const hyprimate::shader::Values &source) noexcept;
    // Called by the controller only after it authorizes the current owner/source.
    static bool rebind_window_lifecycle(State &state, const hyprimate::animation::Step &step) noexcept;

    static const hyprimate::config::SSwarmSettings &requests(const auto &config) {
        return config.swarm;
    }
    static std::array<std::string, EVENT_COUNT> refresh(Resources &resources,
        const hyprimate::config::SSwarmSettings &settings, bool force);
    static std::array<bool, EVENT_COUNT> event_overrides(const Resources &) noexcept {
        return {};
    }
};
