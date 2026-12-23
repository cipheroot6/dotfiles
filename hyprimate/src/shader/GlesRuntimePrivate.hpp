#pragma once

#include "GlesWorkerAdvance.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
#include <cstdlib>
#include <ctime>
#endif

#include "../compute/Compute.hpp"
#include "GlesState.hpp"
#include "PresentationTracker.hpp"
#include "../wasm/WasmRuntime.hpp"
#ifdef HYPRIMATE_ENABLE_WASM
#include "../wasm/WindowWorker.hpp"
#endif


#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
#include "compute/tests/NestedCpuAdapter.hpp"
#endif

namespace hyprimate::shader::gles_detail {
    inline constexpr unsigned MAX_EXTENT = 8192;
    inline constexpr std::uint64_t MAX_PIXELS = 16'777'216;
    inline constexpr std::array<GLfloat, 4> TRANSPARENT{};
    inline constexpr Statistics EMPTY_STATS{};
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    inline bool smoke_live_timing_enabled() noexcept {
        static const bool enabled = [] {
            const auto *value = std::getenv("HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS");
            return value && std::string_view{value} == "timing";
        }();
        return enabled;
    }
    inline double smoke_thread_cpu_ms() noexcept {
        timespec value{};
        return clock_gettime(CLOCK_THREAD_CPUTIME_ID, &value) == 0 ?
            double(value.tv_sec) * 1000.0 + double(value.tv_nsec) / 1'000'000.0 : 0;
    }
    struct SmokeHostTimer {
        double *wall, *cpu;
        std::chrono::steady_clock::time_point start{};
        double cpu_start = 0;
        SmokeHostTimer(double *w, double *c) : wall(w), cpu(c) {
            if (wall) { start = std::chrono::steady_clock::now(); cpu_start = smoke_thread_cpu_ms(); }
        }
        ~SmokeHostTimer() {
            if (wall) {
                *wall += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
                *cpu += smoke_thread_cpu_ms() - cpu_start;
            }
        }
    };
#endif

    struct PixelFormat {
        GLenum internal, layout, type;
        unsigned bytes;
    };

    constexpr PixelFormat pixel_format(Format format) {
        switch (format) {
            case Format::R8:
                return {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1};
            case Format::RG8:
                return {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2};
            case Format::RGBA8:
                return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4};
            case Format::R16F:
                return {GL_R16F, GL_RED, GL_HALF_FLOAT, 2};
            case Format::RG16F:
                return {GL_RG16F, GL_RG, GL_HALF_FLOAT, 4};
            case Format::RGBA16F:
                return {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8};
            case Format::R32F:
                return {GL_R32F, GL_RED, GL_FLOAT, 4};
            case Format::RG32F:
                return {GL_RG32F, GL_RG, GL_FLOAT, 8};
            case Format::RGBA32F:
                return {GL_RGBA32F, GL_RGBA, GL_FLOAT, 16};
        }
        return {};
    }

    struct Extent {
        unsigned width = 0, height = 0;
        bool operator==(const Extent &) const = default;

        bool bounded() const {
            return width != 0 && height != 0 && width <= MAX_EXTENT && height <= MAX_EXTENT &&
                   std::uint64_t{width} * height <= MAX_PIXELS;
        }
    };

    inline Extent texture_extent(const Size &size, Extent capture) {
        if (size.width != 0) {
            return {size.width, size.height};
        }
        return {
            std::max(1U, static_cast<unsigned>(
                            std::ceil(capture.width * double{size.scale[0]}))) +
                size.padding[0],
            std::max(1U, static_cast<unsigned>(
                            std::ceil(capture.height * double{size.scale[1]}))) +
                size.padding[1]};
    }

    inline void texture_storage(GLuint &name, const Texture &texture, Extent extent) {
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexStorage2D(
            GL_TEXTURE_2D, 1, pixel_format(texture.format).internal, extent.width, extent.height);
        const GLint filter = texture.linear ? GL_LINEAR : GL_NEAREST;
        const GLint wrap = texture.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    }

    inline constexpr GLenum draw_primitive(Primitive primitive) {
        switch (primitive) {
            case Primitive::Points:
                return GL_POINTS;
            case Primitive::Lines:
                return GL_LINES;
            case Primitive::Triangles:
                return GL_TRIANGLES;
            case Primitive::TriangleStrip:
                return GL_TRIANGLE_STRIP;
        }
        return GL_TRIANGLES;
    }

    inline bool linear_host_image(ResourceKind kind) noexcept {
        return kind == ResourceKind::Source || kind == ResourceKind::Destination ||
               kind == ResourceKind::Original || kind == ResourceKind::Processed ||
               kind == ResourceKind::WorkspaceView || kind == ResourceKind::WorkspaceItem ||
               kind == ResourceKind::LowerScene;
    }

    inline GLuint environmental_texture(
        ResourceKind kind, const EnvironmentInputs &inputs) noexcept {
        switch (kind) {
            case ResourceKind::Original:
                return inputs.original;
            case ResourceKind::Processed:
                return inputs.processed;
            case ResourceKind::EnvironmentState:
                return inputs.state;
            case ResourceKind::Disturbances:
                return inputs.disturbances;
            default:
                return 0;
        }
    }

    inline const Mesh *pass_mesh(const Package &package, const Pass &pass) {
        return pass.mesh < 0 ? nullptr : &package.meshes[static_cast<unsigned>(pass.mesh)];
    }

    enum Uniform : std::size_t {
        Progress,
        Elapsed,
        Delta,
        Duration,
        Scale,
        SizeXY,
        TargetSize,
        Pointer,
        Seed,
        SourceUV,
        Domain,
        PhysicalOrigin,
        PhysicalSource,
        EventID,
        PointerValid,
        Fullscreen,
        Iteration,
        Iterations,
        DestinationUV,
        Geometry,
        PreviousGeometry,
        Velocity,
        Direction,
        Held,
        Settling,
        BlurMask,
        OutputSize,
        OutputOrigin,
        OutputRect,
        OriginalUV,
        OriginalAvailable,
        ProcessedAvailable,
        StateAvailable,
        DisturbancesAvailable,
        InteractionCount,
        WorkspaceLiveMix,
        WorkspaceSameWallpaper,
        SnapshotBacking,
        SnapshotCropOrigin,
        SnapshotRect,
        WindowBody, WindowGoalBody, WindowCursor, WindowCursorValid, DragVelocity, DragVelocityValid,
        LowerSceneAvailable, LowerSceneUV, WindowRounding, WindowRoundingPower,
        SceneProjection, SceneInverse, SceneFrom, SceneTo, SceneCamera, SceneOrigin, SceneOptions,
        ItemTransform, ItemGeometry, ItemMaterial, ItemTint,
        UniformCount
    };

    // Reflected lifecycle input bits are ordered with their uniform locations.
    constexpr unsigned window_input_bit(Uniform uniform) noexcept {
        return 1U << (uniform - WindowBody);
    }

    struct Block {
        Ref buffer;
        GLsizeiptr bytes;
    };

    inline void set_value(GLint location, const Value &value) {
        switch (value.type) {
            case ValueType::Float: glUniform1f(location, value.numbers[0]); break;
            case ValueType::Int:
            case ValueType::Bool: glUniform1i(location, value.integer); break;
            case ValueType::Vec2: glUniform2fv(location, 1, value.numbers.data()); break;
            case ValueType::Vec3: glUniform3fv(location, 1, value.numbers.data()); break;
            case ValueType::Vec4: glUniform4fv(location, 1, value.numbers.data()); break;
        }
    }

    struct CompiledKernel {
        compute::Kernel kernel;
        std::size_t batch_offset;
    };

    struct CompiledPass {
        GLuint program = 0;
        std::array<GLint, UniformCount> uniforms;
        std::array<Ref, MAX_SHADER_SAMPLERS> samplers{};
        std::unique_ptr<std::array<GLint, MAX_SHADER_SAMPLERS>> field_sizes;
        std::unique_ptr<CompiledKernel> kernel;
#ifdef HYPRIMATE_ENABLE_WASM
        std::vector<std::pair<GLint, unsigned>> cpu_parameters;
        unsigned cpu_function = 0;
#endif
        GLint interactions = -1;
        GLint interaction_vectors = 0;
        bool uses_environment = false;
        std::array<Block, MAX_BLOCK_BINDINGS> blocks{};
        unsigned sampler_count = 0, block_count = 0;
        std::uint32_t active_attributes = 0;
        std::uint32_t volume_units = 0;

        CompiledPass() {
            uniforms.fill(-1);
        }
    };

    struct TexturePair {
        Extent size;
        std::array<GLuint, 2> names{};
        unsigned read = 0;

        GLuint name(Side side) const {
            return names[read ^ static_cast<unsigned>(side == Side::Write)];
        }
    };

    struct BufferPair {
        std::array<GLuint, 2> names{};
        unsigned read = 0;
    };

    struct DepthAttachment {
        GLuint name = 0;
        Extent size;
        std::string_view group;
        bool named = false;
    };

    struct DrawFramebuffer {
        GLuint name = 0;
        Extent size;
        std::array<GLuint, MAX_TEXTURES> attached{};
        unsigned depth_index = MAX_PASSES;
    };

    struct VertexArray {
        GLuint name = 0;
        std::array<GLuint, 16> attached{};
        GLuint index_stream = 0;
        unsigned index_count = 0;
    };

    inline std::array<float, 4> seed_values(std::uint64_t seed) {
        std::array<float, 4> values{};
        for (auto &value : values) {
            // SplitMix64. A high 24-bit integer converts to float without rounding to 1.
            auto x = (seed += 0x9e3779b97f4a7c15ULL);
            x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
            x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
            x ^= x >> 31;
            value = static_cast<float>(x >> 40) * (1.F / 16777216.F);
        }
        return values;
    }

    struct Timing {
        Frame frame;
        std::array<float, 4> seed = seed_values(0);
#ifdef HYPRIMATE_ENABLE_WASM
        const Values *raster_values = nullptr;
        const std::array<unsigned, MAX_MESHES> *staged_index_counts = nullptr;
#endif
    };
    struct FieldPairStorage {
        compute::FieldDesc descriptor;
        std::array<compute::Field, 2> sides;
        unsigned read = 0;
    };
}  // namespace hyprimate::shader::gles_detail

namespace hyprimate::shader {
    struct Program::Impl {
        const Package package;
        Values values;
        gles_detail::Limits limits;
        gles_detail::IndexedColor color;
        Statistics stats;
        std::array<gles_detail::CompiledPass, MAX_PASSES> passes;
        std::array<GLuint, MAX_TEXTURES> assets{};
        std::uint64_t immutable_asset_bytes = 0;
        std::array<GLuint, MAX_MESHES> elements{};
        std::array<std::uint32_t, MAX_MESHES> max_indices{};
        std::array<std::vector<std::uint32_t>, MAX_MESHES> prefix_max_indices;
        std::unique_ptr<compute::Device> compute_device;
        std::shared_ptr<void> compute_owner;
        std::vector<std::reference_wrapper<const compute::Kernel>> compute_kernels;
        bool compute_only_simulation = false;
#ifdef HYPRIMATE_ENABLE_WASM
        std::shared_ptr<wasm::Module> cpu_module;
        std::optional<unsigned> capture_export_index;
#endif
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        std::optional<compute::fixture::Workload> benchmark_workload;
#endif
        GLuint source_sampler = 0, workspace_mip_sampler = 0;
        unsigned sampler_count = 0, block_count = 0, max_outputs = 1;
        std::uint32_t volume_units = 0;
        unsigned workspace_view_mask = 0;
        std::uint8_t window_input_demand = 0;
        bool has_feedback = false, samples_borrowed_target = false, blends_final = false,
             has_custom_blend = false, armed = true;
        bool requires_physical_placement = false;
        unsigned final_draws = 0;
        bool final_is_last = false, uses_frag_coord = false, uses_destination = false;
        bool final_source_over = true, requires_final_alpha = false;
        bool final_depth = false;
        bool source_free = false;

        bool direct() const noexcept;
        explicit Impl(Package spec, const Values &resolved_values, std::shared_ptr<void> owner);
        ~Impl();
        bool prepare(const Values &values, GlResolver resolver,
            compute::GlResolver compute_resolver, compute::Backend backend, std::string &error);
        bool preflight_formats(std::string &error);
        bool upload(std::string &error);
    };

#ifdef HYPRIMATE_ENABLE_WASM
    HyprimateParameterV1 encode_window_parameter(const Value &value);
    bool decode_window_parameter(const HyprimateParameterV1 &wire, const Parameter &parameter, Value &value);
    struct WorkerWindowState {
        struct Receipt {
            std::uint64_t serial = 0;
            Frame frame{};
        };
        struct OpenPreparation {
            HyprimateWindowObservationV1 observation;
            Frame frame;
            double advance_s;
        };
        struct MotionAdvance {
            HyprimateWindowObservationV1 observation;
            Frame frame;
            double advance_s;
            bool held_edge;
        };
        struct MotionBacklog {
            std::array<MotionAdvance, 3> records;
            std::size_t head = 0, count = 0;
            std::uint32_t held = 0; // Last source-authorized observation, not last offer.

            MotionAdvance &at(std::size_t offset) noexcept {
                return records[(head + offset) % records.size()];
            }
            void pop() noexcept {
                head = (head + 1) % records.size();
                --count;
            }
            void clear() noexcept { head = count = held = 0; }
        };
        // 32 queued jobs, four outputs, a running job and a held consumer pin.
        std::array<Receipt, 64> receipts{};
        wasm::WindowWorkerPool::Lease lease;
        wasm::WindowWorkerPool::Pin pin;
        HyprimateWindowObservationV1 pending{};
        Frame frame{};
        std::uint64_t serial = 0, committed_serial = 0, accepted_serial = 0, seen_serial = 0, authorized_tick = 0;
        std::optional<OpenPreparation> open_preparation;
        MotionBacklog motion_backlog;
        gles_detail::WorkerAdvanceBacklog open_backlog;
        std::chrono::steady_clock::time_point progress{};
        bool overload_reported = false;
        bool pending_authorization = false, completed = false, open_ready = false, closing_requested = false;
        PresentationTracker presentation;
    };
    static_assert(sizeof(WorkerWindowState) <= wasm::WindowWorkerAdapterBytes,
        "worker adapter exceeds its reserved staging envelope");
    namespace gles_detail {
        inline constexpr std::size_t window_worker_staging_bytes() noexcept {
            return wasm::WindowWorkerStagingBytes;
        }
    }
    struct WindowState {
        struct Range {
            std::uint32_t offset = 0, bytes = 0;
        };
        Values bank, staged_values, committed_values;
        std::array<Range, MAX_BUFFERS> ranges{};
        std::array<unsigned, MAX_MESHES> staged_index_counts{};
        WindowPose staged, committed;
        std::array<double, 2> staged_capture_pixels{};
        HyprimateWindowObservationV1 observation{};
        std::optional<HyprimateWindowObservationV1> capture_model_observation;
        Values capture_model_values;
        HyprimateWindowWorkerObstaclesV3 obstacles{};
        struct HandoffReceipt {
            WindowHandoff handoff;
        };
        std::array<HandoffReceipt, 3> handoff_receipts{};
        std::size_t next_handoff_receipt = 0;
        WindowHandoff staged_handoff, committed_handoff, scene_handoff, incoming_handoff;
        HyprimateWindowStepResultV1 step{};
        const HyprimateWindowOutputLayoutV1 *output_layout = nullptr;
        bool output_layout_valid = false;
        ContinuationIngress *continuation_ingress = nullptr;
        std::array<std::shared_ptr<animation::PublicationReceipt>, 8>
            publication_receipts{};
        animation::PublicationKind continuation_kind = animation::PublicationKind::AcceptedOwnerDraw;
        std::uint64_t accepted_tick = 0;
        std::unique_ptr<WorkerWindowState> worker;
        std::uint32_t edge_sides = 0;
        bool initialized = false, projected = false, has_stage = false, has_commit = false;
        bool have_bank = false;
    };
    struct CpuState {
        wasm::Instance instance;
        Values values;
        std::unique_ptr<WindowState> window;
    };
#endif

    struct Instance::Impl {
        std::unique_ptr<Impl> capture_lane;
        Impl *capture_parent = nullptr;
        bool capture_lane_role = false;
        bool capture_storage_allocated = false;
        bool pair_replay_active = false;
        bool pair_replay_staged = false;
        bool defer_pair_promotion = false;
        bool pair_stateful_update = false;
        void promote_window_owner();
        bool budget_fits(std::uint64_t owned, std::uint64_t assets, std::uint64_t ancillary) const noexcept;
        std::shared_ptr<Program::Impl> owner;
        std::optional<unsigned> continuation;
        struct ContinuationState {
            HyprimateContinuationScreenV1 screen{};
            HyprimateContinuationOutputV1 output{};
            HyprimateContinuationFrameResultV1 result{};
            std::array<HyprimateContinuationDrawV1, 256> draws{};
            std::array<bool, 256> accounted{};
            std::span<const ContinuationInput> inputs{};
            std::span<const HyprimateContinuationNoticeV1> notices{};
            std::array<bool, 1024> record_read{};
            std::array<bool, 512> notice_read{};
            std::size_t unread_records = 0, unread_notices = 0;
            std::uint32_t records = 0, selected = 0;
            std::uint64_t prefix_vertices = 0;
            bool prefix_uploaded = false;
            std::array<std::optional<std::size_t>, MAX_BUFFERS> instance_prefixes{};
            bool updating = false, result_written = false, candidate = false, selected_has_mesh_output = false;
        };
        std::unique_ptr<ContinuationState> continuation_state;
        gles_detail::Extent capture;
        Statistics stats;
        std::size_t ancillary_bytes = 0;
        std::uint64_t asset_budget_bytes = 0;
        std::uint64_t retired_raster_bytes = 0;
        struct FirstOwnerStorage {
            std::uint64_t reserved_bytes = 0;
            std::uint32_t textures = 0, framebuffers = 0;
            unsigned pixel_bytes = 0;
        } first_owner;
        compute::Statistics compute_stats;
        std::vector<gles_detail::FieldPairStorage> fields;
        wasm::ExecutionStatistics wasm_stats;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        DiagnosticTiming diagnostic_result, diagnostic_replay_result;
        double diagnostic_phase_cpu_ms = 0;
        const gles_detail::CompiledPass *diagnostic_alternative = nullptr;
        bool diagnostic_enabled = false, diagnostic_active = false;
        bool solver_scratch = false, solver_ready = false, solver_running = false;
        bool solver_measure = false;
        DiagnosticSolverSample solver_sample;
        std::weak_ptr<Impl> solver_canonical;
        struct SmokeLiveTiming {
            unsigned frames = 0;
            bool active = false;
            std::uint64_t tick = 0;
            double observe_wall = 0, observe_cpu = 0, project_wall = 0, project_cpu = 0;
            gles_detail::Extent first_owner_extent{};
            std::uint32_t first_owner_textures = 0;
        } smoke_live;
#endif
        bool wasm_profile = false;
#ifdef HYPRIMATE_ENABLE_WASM
        std::unique_ptr<CpuState> cpu;
        struct RetiredWindowRaster {
            std::uint64_t serial;
            WindowPose pose;
            Values values;
        };
        std::optional<RetiredWindowRaster> retired_window;
        bool initialize_cpu(std::string &error);
        bool run_cpu(std::size_t index, unsigned iteration,
            const gles_detail::Timing &time, std::string &error);
        bool cpu_phase_pass(std::size_t index, Phase phase,
            const gles_detail::Timing &time, std::string &error);
        bool run_window_cpu(std::size_t index, const HyprimateWindowObservationV1 &observation,
            HyprimateWindowStepResultV1 *step, HyprimateWindowPoseResultV1 *pose,
            std::string &error, std::uint64_t required_parameters = 0);
        bool upload_window(std::string &error);
        bool stage_window_pose(const HyprimateWindowObservationV1 &input, const Frame &frame,
            const HyprimateWindowPoseResultV1 &pose, std::string &error);
        bool window_worker_owner_authorized(std::uint64_t expected_tick) const noexcept;
        void commit_window_worker() noexcept;
        void cancel_window_worker() noexcept;
#endif
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        std::unique_ptr<compute::fixture::NestedCpuAdapter> benchmark_cpu;
#endif
        std::array<gles_detail::TexturePair, MAX_TEXTURES> textures;
        std::array<gles_detail::BufferPair, MAX_BUFFERS> buffers;
        std::array<gles_detail::DrawFramebuffer, MAX_PASSES> framebuffers;
        std::array<gles_detail::DepthAttachment, MAX_PASSES> depth_attachments;
        unsigned depth_count = 0;
        struct WindowOutputDepth {
            gles_detail::Extent size{};
            GLuint framebuffer = 0, renderbuffer = 0;
            std::uint64_t allocated = 0;
            static std::uint64_t bytes(gles_detail::Extent size) noexcept {
                return std::uint64_t{size.width} * size.height * 4;
            }
        } window_depth;
        std::array<gles_detail::VertexArray, MAX_MESHES> vaos;
        std::vector<GLenum> saved_draw_buffers;
        GLuint empty_vao = 0, feedback = 0;
        gles_detail::Timing pending_frame, committed_frame;
        bool have_tick = false, pending = false, primed = false, faulted = false, armed = true;
        bool index_stream_needs_tick = false;

        bool is_retired_window() const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
            return retired_window.has_value();
#else
            return false;
#endif
        }

        ~Impl();
        bool size_storage(std::string &error);
        GLuint texture(Ref ref, const Source &source) const;
        compute::Field &field(Ref ref);
        GLuint buffer(Ref ref) const;
        void configure_mesh(unsigned index, bool create);
        static void attach_outputs(gles_detail::DrawFramebuffer &fbo, const Pass &pass,
            const std::array<gles_detail::TexturePair, MAX_TEXTURES> &storage);
        bool prepare_framebuffer(gles_detail::DrawFramebuffer &fbo, const Pass &pass,
            const std::array<gles_detail::TexturePair, MAX_TEXTURES> &storage, GLuint depth, std::string &error);
        bool clear_texture(gles_detail::PrepareState &saved, GLuint name,
            gles_detail::PixelFormat format, gles_detail::Extent size, std::string &error);
        bool allocate(std::string &error);
        bool allocate_first_owner(gles_detail::Extent extent, std::string &error);
        bool resize_window_raster(gles_detail::Extent extent, std::string &error,
            std::uint64_t scratch_bytes = 0, gles_detail::Extent depth_size = {});
        bool prepare_window_depth(gles_detail::Extent size, std::string &error);
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        bool diagnostic_copy_textures(const Impl &source, std::string &error);
        bool diagnostic_read_texture(unsigned index, DiagnosticTextureImage &image, std::string &error) const;
#endif
        std::uint64_t owned_budget_bytes() const noexcept {
            return stats.allocated_bytes - retired_raster_bytes - window_depth.allocated +
                WindowOutputDepth::bytes(window_depth.size) + first_owner.reserved_bytes;
        }
        bool owns_texture(GLuint name) const;
        bool validate_target(const Source &source, const Target &target, std::string &error) const;
        static void submit_mesh(const Mesh *mesh, unsigned count, unsigned instances, bool instanced,
            unsigned first = 0);
        bool draw(std::size_t index,
            unsigned iteration,
            const gles_detail::Timing &time,
            const Source &source,
            const Target &target,
            unsigned &active_blocks,
            bool &clear_final,
            std::string &error);
        bool dispatch_compute(std::size_t pass_index, unsigned iteration,
            const gles_detail::Timing &time, compute::Batch &batch, std::string &error);
        bool phase(Phase phase,
            const gles_detail::Timing &frame,
            const Source &source,
            const Target &target,
            unsigned &active_blocks,
            bool &clear_final,
            std::string &error,
            std::size_t start_index = 0);
    };
} // namespace hyprimate::shader
