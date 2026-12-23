#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <span>
#include <optional>
#include <vector>

#include <GLES3/gl3.h>

#include "../compute/Compute.hpp"
#include "../wasm/WasmRuntime.hpp"
#include "Package.hpp"
#include "ContinuationHost.hpp"
#include "WindowLifecycle.hpp"
#include "PresentationTracker.hpp"
#include "../../examples/shaders/hyprimate_continuation_v1.h"

namespace hyprimate::wasm { class WindowWorkerPool; }

namespace hyprimate::shader {
    struct Frame {
        std::uint64_t tick = 0, seed = 0;
        Event event = Event::Open;
        float progress = 0, elapsed = 0, delta = 0, duration = 0;
        float width = 1, height = 1, scale = 1;
        float pointer_x = 0.5F, pointer_y = 0.5F;
        bool pointer_valid = false, fullscreen = false;
        std::array<float, 4> geometry{}, previous_geometry{}, velocity{};
        float direction = 0;
        bool held = false, settling = false;
        // Only Project populates these; selected worker frames carry their own input.
        std::array<float, 4> window_body{}, window_goal_body{};
        std::array<double, 4> window_capture{};
        std::array<float, 2> window_cursor{}, drag_velocity{};
        bool window_cursor_valid = false, drag_velocity_valid = false;
    };
    struct WindowPose {
        std::uint64_t tick = 0;
        HyprimateWindowPoseResultV1 pose{};
        Frame frame;
    };
    struct WindowHandoff {
        std::vector<std::byte> bytes;
        std::uint64_t serial{};
    };
    struct ContinuationIngress {
        ContinuationHost &host;
        animation::Handle handle;
        animation::ProducerKey producer;
        animation::OwnerRevision revision;
        animation::ProducerSample sample;
        animation::WindowId window = 0;
        float progress = 0;
        std::span<animation::StagedContinuation> staged;
        std::size_t count = 0;
        std::uint64_t event_seed = 0; // Trusted model observation, never guest-derived.
        bool event_seed_certified = false; // Zero is a valid certified seed.
        std::uint8_t reserved_declarations = 0;
        std::optional<HyprimateContinuationObserveGeometryV1> observe_geometry;
        std::uint64_t source_token = 0;
    };
    struct ContinuationInput {
        std::uint64_t producer_token = 0;
        float progress = 0;
        std::uint32_t scope_tag = 0;
        std::span<const std::byte> records;
    };
    using Interaction = std::array<std::array<float, 4>, 4>;
    struct EnvironmentInputs {
        GLuint original = 0, processed = 0, state = 0, disturbances = 0;
        std::array<float, 2> output_size{}, output_origin{};
        std::array<float, 4> output_rect{0, 0, 1, 1}, original_uv{0, 0, 1, 1};
        std::span<const Interaction> interactions{};
    };
    struct IsolatedSnapshotSampling {
        std::array<GLint, 2> backing_size{}, crop_origin{};
        std::array<float, 4> presentation{};
        bool operator==(const IsolatedSnapshotSampling &) const = default;
    };
    struct WorkspaceSceneItem {
        // Current image/backdrop, previous image/backdrop. Zero denotes an absent image.
        std::array<GLuint, 4> textures{};
        std::array<float, 16> transform{};
        std::array<float, 4> geometry{}, material{}, tint{};
        bool mipmapped = false;
    };
    struct WorkspaceSceneInputs {
        std::array<float, 16> projection{}, inverse{};
        std::array<float, 4> from{}, to{}, camera{}, origin{}, options{};
        std::span<const WorkspaceSceneItem> previews{}, foreground{};
    };
    struct Source {
        GLuint texture = 0;
        unsigned width = 0, height = 0;
        // Physical dimensions of the backing texture, not of the captured rectangle.
        // Normalized source rectangle in the borrowed texture; top-first.
        std::array<float, 4> uv{0, 0, 1, 1};
        GLuint destination_texture = 0;
        std::array<float, 4> destination_uv{0, 0, 1, 1};
        EnvironmentInputs environment{};
        // Borrowed only for the duration of render; never retained by the runtime.
        std::span<const GLuint> workspace_views{};
        std::array<float, 2> workspace_view_mix{1.F, 1.F};
        bool workspace_same_wallpaper = false;
        const WorkspaceSceneInputs *workspace_scene = nullptr;
        std::optional<IsolatedSnapshotSampling> snapshot_sampling{};
        // Host-authorized isolated lower-scene crop; borrowed for this color draw only.
        // Zero means unavailable. UV maps window coordinates into the entire crop.
        GLuint lower_scene = 0;
        std::array<float, 4> lower_scene_uv{0, 0, 1, 1};
    };
    struct Clip {
        GLint x, y;
        GLsizei width, height;
    };
    struct WindowScratch {
        // Actual level-zero color texture allocation from an isolated work lease,
        // not the viewport or rendered subregion. Supplied only by the trusted host.
        unsigned width, height;
        // Live host storage charged to the instance, including this color lease.
        std::uint64_t ancillary_bytes;
    };
    struct PhysicalPlacement {
        std::array<float, 2> origin{};
        std::array<float, 4> source{};
    };
    struct Target {
        GLuint framebuffer = 0, texture = 0;
        unsigned width = 0, height = 0;
        // Window-normalized coordinates covered by this target.
        std::array<float, 4> domain{0, 0, 1, 1};
        // Pixel origin in color attachment zero. The caller guarantees this
        // region is inside the backing framebuffer. Clears are clipped to it.
        GLint origin_x = 0, origin_y = 0;
        // Private pooled targets must not retain another draw's pixels. Clear
        // once before the first final pass unless that pass already clears.
        bool clear_before_render = false;
        // In-place presentation of a single final pass over host pixels. Clips
        // are disjoint physical framebuffer rectangles within the viewport.
        std::span<const Clip> clips{};
        bool composite = false;
        bool blur_mask = false;
        // Absolute framebuffer pixels, applied to submissions after the full clear.
        // A mapped receipt with a visible viewport can have an empty clipped region.
        std::optional<Clip> private_clip{};
        // Mapped window receipts may project a larger or offset viewport into this
        // region; so may a source-free continuation layer, which is a footprint-sized
        // image that sees the output through an offset viewport. Clearing and all
        // writes remain clipped to the physical target.
        std::optional<Clip> final_viewport{};
        // Set before any host-visible submission. A false return afterward
        // must not cause replay over potentially modified compositor pixels.
        bool *submitted = nullptr;
        // Required for window lifecycle output depth. No host attachment is changed.
        std::optional<WindowScratch> window_scratch{};
        // Trusted-host placement for final physical-coordinate shader helpers.
        std::optional<PhysicalPlacement> physical_placement{};
        // Native presentation rounding, in device pixels, retained-material coverage only.
        float window_rounding = 0;
        float window_rounding_power = 2;
    };
    struct WindowMatteTarget {
        GLuint framebuffer = 0, texture = 0;
        // Borrowed host shape for Shape or posed Close, never the backdrop.
        // Mapped WindowAlpha reuses the isolated color source instead.
        const Source *shape = nullptr;
    };
    struct Statistics {
        std::uint64_t allocations = 0, allocated_bytes = 0;
        std::uint64_t update_passes = 0, render_passes = 0, draws = 0;
        std::uint64_t initialize_passes = 0;
        std::uint64_t upload_bytes = 0, copy_bytes = 0;
        double worker_dropped_seconds = 0;
        std::uint64_t worker_overload_events = 0, worker_stretch_timeouts = 0, worker_clipped_poses = 0;
    };
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    struct DiagnosticTiming {
        double bookkeeping_cpu_ms = 0, solver_wall_ms = 0, clear_wall_ms = 0, composite_wall_ms = 0;
        double pressure_wall_ms = 0, pressure_cpu_ms = 0, other_solver_wall_ms = 0, other_solver_cpu_ms = 0;
        std::uint64_t solver_draws = 0, composite_draws = 0;
        std::uint64_t pressure_draws = 0, other_solver_draws = 0;
    };
    struct DiagnosticSolverSample {
        std::uint64_t tick = 0;
        unsigned grid_width = 0, grid_height = 0;
        std::uint64_t update_draws = 0, composite_draws = 0;
        bool timing_measured = false;
        double update_finish_wall_ms = 0, update_submit_cpu_ms = 0;
        double composite_finish_wall_ms = 0, composite_submit_cpu_ms = 0;
    };
    struct DiagnosticTextureImage {
        std::string name;
        unsigned width = 0, height = 0, components = 0, read_side = 0;
        std::vector<float> pixels, other_pixels;
    };
#endif
    using GlProc = void (GL_APIENTRYP)();
    using GlResolver = GlProc (*)(const char *);

    // The compositor owns one pool and creates it only for selected worker packages.
    std::shared_ptr<wasm::WindowWorkerPool> make_window_worker_pool();

    // All GPU operations, including destruction/release, require the caller's
    // owning GLES context current and a clean GL error flag. Abandon instead on
    // context loss. An initialized Instance pins its prepared Program generation.
    class Program {
      public:
        Program();
        ~Program();
        Program(const Program &) = delete;
        Program &operator=(const Program &) = delete;
        // Transfer a package into the immutable prepared generation. The resolver
        // is required when the host exposes indexed draw-buffer state.
        bool initialize(Package package, const Values &values, std::string &error,
            GlResolver resolver = nullptr, compute::GlResolver compute_resolver = {},
            compute::Backend backend = compute::Backend::Auto,
            std::shared_ptr<void> compute_owner = {});
        bool initialize_window(Package package, const Values &values, std::string &error,
            GlResolver resolver = nullptr, compute::GlResolver compute_resolver = {},
            compute::Backend backend = compute::Backend::Auto,
            std::shared_ptr<void> compute_owner = {});
        void release() noexcept;
        void abandon() noexcept;
        const Package &package() const;
        bool can_composite_direct() const noexcept;
        // Counters describe preparation of the current generation. Allocations
        // include short-lived one-texel format probes; upload_bytes counts data
        // transferred from the CPU, not probe storage.
        const Statistics &statistics() const noexcept;
        compute::Statistics compute_statistics() const noexcept;
        const compute::Capabilities *compute_capabilities() const noexcept;
      private:
        friend class Instance;
        struct Impl;
        std::shared_ptr<Impl> m_impl;
        bool initialize_profile(Package package, const Values &values, std::string &error,
            GlResolver resolver, compute::GlResolver compute_resolver, compute::Backend backend,
            std::shared_ptr<void> compute_owner, bool window);
    };
    class Instance {
      public:
        Instance();
        ~Instance();
        Instance(const Instance &) = delete;
        Instance &operator=(const Instance &) = delete;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        void diagnostic_timing(bool enabled) noexcept;
        DiagnosticTiming diagnostic_timing() const noexcept;
        DiagnosticTiming diagnostic_replay_timing() const noexcept;
        bool diagnostic_committed_values(Values &out) const;
        bool diagnostic_replay(const Program &alternative, const Source &source,
            const Target &target, std::uint64_t tick, bool measure_timings, std::string &error);
        // HYPRIMATE_RASTER_PASS_PROFILE must be unset from process start.
        bool diagnostic_solver_reset(const Instance &canonical, std::uint64_t staged_tick,
            std::string &error);
        bool diagnostic_solver_sample(const Source &source, const Target &target,
            DiagnosticSolverSample &sample, std::string &error, bool measure_timings);
        bool diagnostic_solver_read_texture(std::string_view name, DiagnosticTextureImage &image,
            std::string &error) const;
#endif
        // Matching resolved attachment dimensions preserve simulation. Otherwise
        // allocate transactionally and replay initialization. ancillary_bytes
        // reserves the shared instance budget for retained host-owned targets.
        bool initialize(Program &program, unsigned width, unsigned height, std::string &error,
            std::size_t ancillary_bytes = 0);
        // Declaration-scoped consumer: allocates fresh mutable resources and a fresh Store.
        bool initialize_continuation(Program &program, unsigned declaration,
            unsigned width, unsigned height, std::string &error, std::size_t ancillary_bytes = 0);
        // Update once into a private candidate; input spans are borrowed only
        // during this call. The host supplies a private scratch target.
        bool update_continuation(const HyprimateContinuationScreenV1 &screen,
            const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs, const Target &scratch,
            HyprimateContinuationFrameResultV1 &result, std::span<HyprimateContinuationDrawV1> draws,
            std::string &error, std::span<const HyprimateContinuationNoticeV1> notices = {});
        // The caller must hold the exact owning GLES context current, as for all
        // instance operations. Eligibility does not inspect or change GL state.
        bool can_update_continuation_buffers() const noexcept;
        bool update_continuation_buffers(const HyprimateContinuationScreenV1 &screen,
            const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs,
            HyprimateContinuationFrameResultV1 &result, std::span<HyprimateContinuationDrawV1> draws,
            std::string &error, std::span<const HyprimateContinuationNoticeV1> notices = {});
        bool render_continuation(unsigned draw, const Target &target,
            const EnvironmentInputs *borrowed_environment, std::string &error);
        bool render_continuation(unsigned draw, const Target &target, std::string &error) {
            return render_continuation(draw, target, nullptr, error);
        }
        bool skip_continuation_draw(unsigned draw) noexcept;
        bool accept_continuation(std::uint64_t tick) noexcept;
        void reject_continuation() noexcept;
        // Admission for host targets, including private instance storage
        // and any reserved CPU or shared asset capacity.
        bool fits_ancillary(std::uint64_t retained, std::uint64_t additional = 0) const noexcept;
        // Checks a proposed window color lease against the live instance budget,
        // including the attachment needed for any opted-in output depth pass.
        bool fits_window_output(unsigned backing_width, unsigned backing_height,
            std::uint64_t ancillary_bytes) const noexcept;
        // CPU timing only. Older/repeated tick IDs are ignored; pending delta accumulates.
        void advance(const Frame &frame) noexcept;
        // Initializes/updates only on an authorized live execution. Read-only
        // capture rendering never consumes a pending tick or mutates persistent state.
        // Capture uses the last committed frame's uniforms and simulation state.
        bool render(const Source &source, const Target &target, bool advance_simulation,
            std::string &error);
        // Explicit private rendering without any borrowed source images. Only
        // eligible prepared packages can use this route.
        bool render_source_free(const Target &target, bool advance_simulation, std::string &error);
        bool set_window_obstacles(const HyprimateWindowWorkerObstaclesV3 &obstacles);
        bool observe_window(const HyprimateWindowObservationV1 &input, const Values &event_values,
            HyprimateWindowStepResultV1 &result, std::string &error, std::uint32_t edge_sides = 0);
        // Borrows the exact event snapshot only for this synchronous Observe.
        bool observe_window_with_output_layout(const HyprimateWindowObservationV1 &input, const Values &event_values,
            HyprimateWindowStepResultV1 &result, std::string &error, const HyprimateWindowOutputLayoutV1 &layout,
            std::uint32_t edge_sides = 0);
        bool observe_window_with_continuations(const HyprimateWindowObservationV1 &input,
            const Values &event_values, HyprimateWindowStepResultV1 &result,
            ContinuationIngress &ingress, std::string &error, std::uint32_t edge_sides = 0,
            const HyprimateWindowOutputLayoutV1 *layout = nullptr);
        bool project_window(const HyprimateWindowObservationV1 &input, const Frame &frame,
            std::string &error);
        bool project_capture(const HyprimateWindowObservationV1 &input, const Frame &frame,
            std::string &error);
        const HyprimateWindowObservationV1 *capture_model_observation() const noexcept;
        const WindowPose *capture_pose() const noexcept;
        bool render_capture(const Source &source, const Target &target, std::string &error);
        void discard_capture() noexcept;
        bool project_window_with_continuations(const HyprimateWindowObservationV1 &input,
            const Frame &frame, ContinuationIngress &ingress, std::string &error);
        WindowProjectStatus project_worker_window(const HyprimateWindowObservationV1 &input,
            const Frame &frame, std::string &error);
        bool authorize_worker_window(std::uint64_t expected_tick, wasm::WindowWorkerPool &pool,
            std::string &error, std::uint64_t source_token = 0, std::uint8_t source_declarations = 0,
            bool *source_queued = nullptr);
        // Transfers worker-owned sidebands only from a live authorized selected
        // packet; records remain private until compositor approval.
        bool stage_worker_continuations(ContinuationIngress &ingress, std::string &error);
        void revoke_window_worker() noexcept;
        // Scene acceptance is separate from the successful private raster.
        // Opt-in presentation checkpoints distinguish exact compositor receipts
        // from stock-host best-effort output presentation.
        void note_owner_frame(std::uint64_t monitor, std::uint64_t frame) noexcept;
        bool note_owner_draw(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept;
        bool confirm_presented(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
            PresentationProvenance provenance) noexcept;
        void discard_pending_presentation(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept;
        std::uint64_t select_continuation() const noexcept;
        std::uint64_t pending_drawn_serial() const noexcept;
        bool accept_window_worker_raster(std::uint64_t serial) noexcept;
        bool suspend_window_worker_for_close() noexcept;
        // The host independently validated this private Open draw for a best-effort Close.
        // This neither grants scene acceptance nor consumes a newer worker packet.
        bool suspend_window_worker_for_drawn_close(std::uint64_t serial) noexcept;
        // A matching compositor-accepted motion serial transfers its checkpoint
        // and irreversibly retires this instance to raster-only use until release.
        // Failure leaves the ordinary take/revoke path intact.
        WindowHandoff retire_window_worker_for_close(std::uint64_t accepted_serial) noexcept;
        const WindowPose *retired_window_pose(std::uint64_t serial) const noexcept;
        // The host lends its proven isolated Close source for this call only.
        // Supply the physical presentation extent (not texture backing size)
        // and a private color target with its actual window_scratch budget.
        bool render_retired_window(const Source &source, const Target &target, std::uint64_t serial,
            unsigned presentation_width, unsigned presentation_height, std::string &error);
        bool set_window_handoff(std::span<const std::byte> bytes, std::uint64_t producer_serial);
        WindowHandoff take_window_handoff() noexcept;
        const WindowPose *window_pose(WindowPoseSelection selection) const noexcept;
        // Worker packet serial associated with the selected staged or committed pose.
        std::uint64_t window_worker_serial(bool staged) const noexcept;
        bool render_window(const Source &source, const Target &target, WindowDrawMode mode,
            std::uint64_t expected_tick, std::string &error);
        // Render one private candidate, using the same pose and target geometry
        // for both outputs. A null matte means the host did not request blur.
        // A worker pair pins one current-owner pose; its matte never steps or
        // uploads the guest again. Normalized held poses retain current authority.
        // Failure invalidates the entire candidate, even if color was rasterized.
        // Success does not authorize source pixels or grant scene acceptance.
        bool render_window_pair(const Source &source, const Target &color, WindowDrawMode mode,
            std::uint64_t expected_tick, const WindowMatteTarget *matte, std::string &error);
        // Borrowed until this instance is advanced, resized, or destroyed.
        GLuint exported_texture(Ref resource) const noexcept;
        void release() noexcept;
        void abandon() noexcept;
        const Statistics &statistics() const noexcept;
        compute::Statistics compute_statistics() const noexcept;
        // Applies only to the current initialized WASM instance. Toggling does
        // not reset counters; replacement, release or abandon resets both.
        // Calls before initialization or on GLSL-only instances have no effect.
        void profile_wasm(bool enabled) noexcept;
        wasm::ExecutionStatistics wasm_statistics() const noexcept;
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        std::uint64_t benchmark_cpu_dispatches() const noexcept;
#endif
      private:
        struct Impl;
        std::shared_ptr<Impl> m_impl;
        bool initialize_profile(Program &program, unsigned width, unsigned height, std::string &error,
            std::size_t ancillary_bytes, std::optional<unsigned> continuation);
        bool update_continuation_impl(const HyprimateContinuationScreenV1 &screen,
            const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs,
            const Target *scratch, HyprimateContinuationFrameResultV1 &result,
            std::span<HyprimateContinuationDrawV1> draws, std::string &error,
            std::span<const HyprimateContinuationNoticeV1> notices);
        bool render_impl(const Source &source, const Target &target, bool advance_simulation,
            std::string &error, bool window, WindowDrawMode mode, std::uint64_t expected_tick,
            bool source_free = false, bool update_only = false,
            unsigned retired_width = 0, unsigned retired_height = 0);
    };
}  // namespace hyprimate::shader
