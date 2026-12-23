#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "shader/hyprland/WindowRenderer.hpp"
#include "window/WindowStyle.hpp"
#include "window/shared/EdgeFrame.hpp"

struct SPackageWindowRequest {
    std::string path, parameters;
    double duration = 0;
    bool fixed_close_only = false;
    bool allow_native_fallback = false;
    bool operator==(const SPackageWindowRequest &) const = default;
};

struct SPackageWindowSelection {
    std::shared_ptr<hyprimate::shader::WindowProgram> program;
    hyprimate::shader::Values values;
    float duration = 0;
    bool selected = false;
    bool request_valid = true;
    bool allow_native_fallback = false;
    std::uint64_t request_generation = 0;
    bool operator==(const SPackageWindowSelection &) const = default;
};

struct SPackageWindowState {
    std::unique_ptr<hyprimate::shader::WindowRenderer> renderer;
    std::unique_ptr<hyprimate::shader::WindowRenderer> close_bridge;
    std::uint64_t accepted_worker_serial = 0;
    std::uint64_t candidate_worker_serial = 0;
    hyprimate::animation::MappedWorkerRaster candidate_worker_raster{};
    std::array<hyprimate::animation::MappedWorkerRaster, 8> presentation_rasters{};
    std::size_t next_presentation_raster = 0;
    std::uint64_t drawn_worker_serial = 0;
    hyprimate::Box accepted_worker_source{};
    hyprimate::animation::MonitorId accepted_worker_monitor = 0;
    hyprimate::animation::WorkspaceId accepted_worker_workspace = 0;
    double accepted_worker_scale = 0;
    std::uint32_t accepted_worker_transform = 0;
    bool bridge_source_bound = false, worker_retired_for_close = false;
    std::uint64_t tick = 0, seed = 0;
    float elapsed = 0, duration = 0, settle_elapsed = 0;
    float pointer_x = 0.5F, pointer_y = 0.5F;
    bool pointer_valid = false;
    hyprimate::shader::Event event = hyprimate::shader::Event::Open;
    bool failed = false;
    std::array<SPackageWindowSelection, 4> banks{};
    HyprimateWindowObservationV1 observation{};
    std::optional<hyprimate::animation::Step> capture_close_step{};
    HyprimateWindowWorkerObstaclesV3 worker_obstacles{};
    std::optional<hyprimate::EdgeFrame> edge_frame{};
    std::optional<hyprimate::Edge> opening_edge{};
    hyprimate::animation::MonitorId monitor = 0;
    double scale = 1;
    hyprimate::animation::WorkspaceId workspace = 0;
    double window_elapsed = 0;
    std::uint64_t event_seed = 0, continuation_epoch = 0;
    std::uint32_t previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    std::uint32_t edge_sides = 0;
    bool event_entry = false, retained_entry = false;
    bool rebind_pending = false;
    bool worker_open_pending = false;
    double worker_capture_width = 0, worker_capture_height = 0;
    hyprimate::shader::WindowHandoff close_handoff{};
    bool worker_close_continuation = false, blank_close = false;
};

struct SPackageWindowBackend {
    using State = SPackageWindowState;
    using Selection = SPackageWindowSelection;
    using Request = SPackageWindowRequest;
    static constexpr std::size_t EVENT_COUNT = 4;
    using Settings = std::array<Selection, EVENT_COUNT>;
    using Prepared = Settings;
    // Returns whether values changed; updates in place and does not allocate.
    using ValuesUpdater = bool (*)(hyprimate::shader::Values &, const hyprimate::shader::Values &) noexcept;

    struct ResourceData : hyprimate::animation::ResourcesData<Settings, Prepared> {
        std::shared_ptr<hyprimate::wasm::WindowWorkerPool> workers;
        std::array<std::optional<Request>, EVENT_COUNT> requested{};
        std::array<std::uint64_t, EVENT_COUNT> request_generation{};
        // Automatic backend requests may fall back until refreshed after a fault.
        std::array<bool, EVENT_COUNT> backend_faulted{};
        std::array<bool, EVENT_COUNT> backend_warned{};
    };

    static constexpr bool FIXED_CLOSE_PLACEMENT = true;
    static constexpr bool DRAWS_UNDER_BLUR = false;
    static constexpr bool DRAWS_MAPPED_UNDER_BLUR = false;
    static constexpr bool EXCLUSIVE_OPEN = true;
    static constexpr bool PUBLIC_CLOSE_ONLY = true;
    static constexpr bool PUBLIC_MAPPED_ONLY = true;
    static constexpr bool PRESERVE_ON_RELOAD = true;

    static bool prepare_package_selection(ResourceData &resources, hyprimate::shader::Event event,
        hyprimate::shader::Package package, hyprimate::shader::Values values, float duration_ms,
        hyprimate::shader::WindowProgramOrigin origin, std::string &error);
    static bool rebind_trusted_window_lifecycle(State &state, const hyprimate::animation::Step &step) noexcept;
    static bool can_begin_motion(const ResourceData &resources, hyprimate::animation::MotionKind kind,
        bool blurred) noexcept;
    static bool requests_large_sweep(const ResourceData &, hyprimate::animation::MotionKind) noexcept;
    static bool supports_mapped_capture(const State &state, ResourceData &resources) noexcept;
    static bool needs_visible_outputs(const ResourceData &resources) noexcept;
    static bool uses_window_lifecycle(const State &state) noexcept;
    static bool accepts_partial_close_source(const State &state) noexcept;
    static bool settles_open_alpha(const State &state, const ResourceData &resources) noexcept;
    static bool accepts_mapped_capture(const hyprimate::Box &capture, double scale) noexcept;
    static bool accepts_motion_sample(const ResourceData &resources, hyprimate::animation::MotionKind kind,
        const std::optional<hyprimate::animation::Motion> &motion) noexcept;
    static bool is_window_lifecycle_selection(const ResourceData &resources,
        hyprimate::animation::MotionKind kind) noexcept;
    static bool can_handoff_motion(const State &state, hyprimate::animation::MotionKind kind,
        const std::optional<hyprimate::animation::Motion> &motion, const ResourceData &resources,
        bool require_sample) noexcept;
    static bool retain_move_during_resize(const State &state, const ResourceData &resources) noexcept;
    static bool retain_open_during_motion(const State &state, const ResourceData &resources) noexcept;
    static bool can_retain_close(const State &state, const ResourceData &resources) noexcept;
    static bool recenter_close(const State &state) noexcept;
    static hyprimate::animation::RetainedCloseRecenter retained_close_recenter(const State &state) noexcept;
    static bool retained_close_recenter_available(const State &state) noexcept;
    static bool supports_open_blur(const ResourceData &resources) noexcept;
    static bool mapped_blur_safe(const State &state) noexcept;
    static bool close_blur_safe(const State &state) noexcept;
    static bool requires_posed_close_blur(const State &state) noexcept;
    static bool close_uses_native_blur(const State &state) noexcept;
    static Prepared prepare_settings(const Settings &settings);
    static State start(const ResourceData &resources, std::uint64_t seed);
    static bool open(State &state, const hyprimate::animation::Place &place, ResourceData &resources,
        hyprimate::animation::Effects &effects);
    static bool begin_motion(State &state, const hyprimate::animation::Place &place,
        ResourceData &resources, hyprimate::animation::MotionKind kind, ValuesUpdater update_values = nullptr);
    static hyprimate::animation::CloseStart close(State &state, const hyprimate::animation::Place &place,
        ResourceData &resources, ValuesUpdater update_values = nullptr);
    static void note_backend_fault(ResourceData &resources, hyprimate::shader::Event event,
        const Selection &selection) noexcept;
    static bool bind_close_source(State &state, const hyprimate::Box &source,
        const CHyprAnimationCanvas::Image &image) noexcept;
    static bool bind_recentered_close_source(State &state, const hyprimate::Box &snapshot_device,
        const hyprimate::Box &paint_device, hyprimate::Vec2 backing_size,
        const CHyprAnimationCanvas::Image &image) noexcept;
    static bool bind_interior_close_source(State &state, const hyprimate::Box &snapshot_device,
        hyprimate::Vec2 backing_size, const CHyprAnimationCanvas::Image &image) noexcept;
    static hyprimate::animation::Frame initial_close_frame(State &state,
        const hyprimate::animation::Step &step, ResourceData &resources,
        ValuesUpdater update_values = nullptr) noexcept;
    static hyprimate::animation::Frame advance(State &state, const hyprimate::animation::Step &step,
        ResourceData &resources, hyprimate::animation::Effects &effects, ValuesUpdater update_values = nullptr);
    static hyprimate::animation::Frame project_mapped(State &state,
        const hyprimate::animation::Step &actual, ResourceData &resources);
    static void revoke_mapped_worker(State &state, ResourceData &resources) noexcept;
    static void prepare_mapped_close(State &state, ResourceData &resources) noexcept;
    static bool uses_drawn_open_close(const State &state) noexcept;
    static bool requests_drawn_open_close(const ResourceData &resources) noexcept;
    static bool confirm_mapped_worker_drawn(State &state,
        const hyprimate::animation::Draw<CHyprAnimationCanvas> &draw) noexcept;
    static bool confirm_mapped_worker_best_effort(State &state, std::uint64_t serial,
        hyprimate::animation::MonitorId monitor, hyprimate::animation::FrameId frame) noexcept;
    static void discard_mapped_worker_presentation(State &state, std::uint64_t serial,
        hyprimate::animation::MonitorId monitor, hyprimate::animation::FrameId frame) noexcept;
    static std::uint64_t select_mapped_worker_continuation(const State &state) noexcept;
    static bool prepare_drawn_mapped_close(State &state, ResourceData &resources, std::uint64_t serial) noexcept;
    static bool confirm_mapped_worker_presented(State &state,
        const hyprimate::animation::Draw<CHyprAnimationCanvas> &draw) noexcept;
    static void release_close_bridge(State &state) noexcept;
    static bool authorize_projected_mapped(State &state, ResourceData &resources, const hyprimate::Box &source_device,
        const hyprimate::animation::Step &step);
    static bool stage_approved_mapped(State &state, const hyprimate::animation::Step &step);
    static bool draw(State &state, const hyprimate::animation::Draw<CHyprAnimationCanvas> &draw,
        ResourceData &resources);
    static void end(State &state, ResourceData &resources, hyprimate::animation::End why) noexcept;
};
