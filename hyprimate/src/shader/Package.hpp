#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <memory>
#include <string>
#include <string_view>
#include <span>
#include <vector>

#include "../compute/Types.hpp"
#include "../window/ContinuationFacts.hpp"

namespace hyprimate::shader {
    inline constexpr unsigned SPEC_VERSION = 1;
    inline constexpr unsigned MAX_PASSES = 32, MAX_ITERATIONS = 32, MAX_TEXTURES = 16,
                              MAX_BUFFERS = 16, MAX_MESHES = 16, MAX_PARAMETERS = 64;
    inline constexpr std::size_t MAX_INSTANCE_BYTES = 128ULL * 1024 * 1024;
    enum class Event { Open, Close, Move, Resize, Workspace, Wallpaper };
    enum class Phase { Initialize, Update, Render };
    enum class Lifetime { Persistent, Transient };
    enum class Format { R8, RG8, RGBA8, R16F, RG16F, RGBA16F, R32F, RG32F, RGBA32F };
    enum class ValueType { Float, Int, Bool, Vec2, Vec3, Vec4 };
    enum class Primitive { Points, Lines, Triangles, TriangleStrip };
    enum class DepthTest { Disabled, Less, LessEqual };
    enum class BlendMode { None, Premultiplied, Additive, Maximum, DestinationIn, SourceIn, DestinationOver };
    enum class Side { Single, Read, Write };
    enum class WorkspaceCaptureProfile { Legacy, Composite, WindowCoverage, SceneStack };
    enum class WorkspaceCaptureTiming { Configured, Native };
    enum class WorkspaceScene { None, PlanetHop };
    enum class WorkspaceItems { None, Previews, Foreground };
    struct WorkspaceCaptureOptions {
        WorkspaceCaptureProfile profile = WorkspaceCaptureProfile::Legacy;
        WorkspaceCaptureTiming timing = WorkspaceCaptureTiming::Configured;
        double live_boundary = 1.0;
        bool live_layers = false;
        WorkspaceScene scene = WorkspaceScene::None;
        bool operator==(const WorkspaceCaptureOptions &) const = default;
    };
    enum class WorkspaceView { Composite, BeforeWindows, AfterWindows, AfterShell, Wallpaper, Count };
    enum class WindowMotionTrigger { Selected, Translation };
    enum class WindowClosePlacement { Fixed, Recenter };
    enum class WindowBlurSource { Shape, WindowAlpha };
    enum class WindowCloseBlur { Posed, NativeUnwarped };
    enum class WindowEdge { Top, Bottom, Left, Right };
    enum class WindowEdgeBounds { Screen, WorkArea };
    enum class WindowCloseSide { Auto, Nearest, Origin, Top, Bottom, Left, Right };
    struct WindowEdgeFrame {
        WindowEdgeBounds bounds = WindowEdgeBounds::Screen;
        std::optional<WindowEdge> fallback = WindowEdge::Bottom;
        WindowCloseSide side = WindowCloseSide::Auto;
        std::optional<unsigned> preferred_parameter;
        bool operator==(const WindowEdgeFrame &) const = default;
    };
    struct WindowGpuUpdate {
        std::optional<std::array<unsigned, 2>> extent_parameters;
        std::optional<unsigned> run_parameter;
        bool operator==(const WindowGpuUpdate &) const = default;
    };
    struct WindowCaptureProjection {
        std::string project;
        std::vector<unsigned> model_parameters;
        std::vector<unsigned> history_parameters;
        bool operator==(const WindowCaptureProjection &) const = default;
    };
    // Shared ceiling for lifecycle and worker fuel quanta.
    inline constexpr std::uint64_t MAX_FUEL_PER_QUANTUM = 128'000'000;
    inline constexpr std::uint64_t MAX_WORKER_FUEL_PER_QUANTUM = MAX_FUEL_PER_QUANTUM;
    struct WindowLifecycle {
        unsigned version = 1;
        bool drive_body = false;
        bool settle_open_fade = false;
        WindowMotionTrigger motion_trigger = WindowMotionTrigger::Selected;
        WindowClosePlacement close_placement = WindowClosePlacement::Fixed;
        std::optional<WindowBlurSource> blur_source;
        std::optional<WindowCloseBlur> close_blur;
        // Unset means mapped events are paired with blur coverage whenever the source is the native shape.
        std::optional<bool> mapped_blur;
        std::optional<WindowEdgeFrame> open_edge, close_edge;
        bool edge_sides = false;
        bool output_layout = false;
        bool partial_close_source = false;
        std::optional<WindowGpuUpdate> gpu_update;
        std::optional<WindowCaptureProjection> capture_projection;
        std::optional<unsigned> worker_version;
        std::optional<std::uint64_t> fuel_per_quantum;
        std::optional<std::uint64_t> worker_fuel_per_quantum;
        std::optional<unsigned> handoff_bytes;
        std::optional<unsigned> presentation_checkpoints;
        bool continue_open_to_close = false;
        // Version 2 always uses normalized geometry; version 3 opts in per worker.
        bool worker_normalized = false;
        bool worker_obstacles = false;
        constexpr bool normalized_worker() const noexcept {
            return worker_version == 2 || (worker_version == 3 && worker_normalized);
        }
        constexpr bool maps_blur() const noexcept {
            return mapped_blur.value_or(true) &&
                blur_source.value_or(WindowBlurSource::Shape) == WindowBlurSource::Shape;
        }
        constexpr unsigned project_pass() const noexcept { return worker_version ? 0 : 2; }
        constexpr unsigned raster_begin() const noexcept { return project_pass() + 1; }
        bool operator==(const WindowLifecycle &) const = default;
    };
    inline constexpr std::size_t WORKSPACE_VIEW_PLANES = static_cast<std::size_t>(WorkspaceView::Count);
    inline constexpr std::size_t WORKSPACE_CURRENT_VIEW_COUNT = 2 * WORKSPACE_VIEW_PLANES;
    inline constexpr std::size_t WORKSPACE_VIEW_COUNT = 2 * WORKSPACE_CURRENT_VIEW_COUNT;
    static_assert(WORKSPACE_VIEW_COUNT <= 32); // Prepared program and live lease masks.

    constexpr std::size_t workspace_view_index(bool destination, WorkspaceView view,
        bool previous = false) noexcept {
        return (previous ? WORKSPACE_CURRENT_VIEW_COUNT : 0) +
               (destination ? WORKSPACE_VIEW_PLANES : 0) + static_cast<std::size_t>(view);
    }

    constexpr bool workspace_view_allowed(WorkspaceCaptureProfile profile, std::size_t index) noexcept {
        if (index >= WORKSPACE_VIEW_COUNT) return false;
        const auto plane = static_cast<WorkspaceView>(index % WORKSPACE_VIEW_PLANES);
        if (profile == WorkspaceCaptureProfile::SceneStack) return plane != WorkspaceView::Composite;
        if (index >= WORKSPACE_CURRENT_VIEW_COUNT) return false;
        if (profile == WorkspaceCaptureProfile::Composite) return plane == WorkspaceView::Composite;
        return profile == WorkspaceCaptureProfile::WindowCoverage &&
            plane >= WorkspaceView::BeforeWindows && plane <= WorkspaceView::AfterShell;
    }
    enum class ResourceKind { Source, Output, Texture, Buffer, Field, Destination, Original, Processed, EnvironmentState, Disturbances, WorkspaceView, MeshIndices, WorkspaceItem, LowerScene };
    struct Ref {
        ResourceKind kind = ResourceKind::Source;
        std::uint16_t index = 0;
        Side side = Side::Single;
        bool operator==(const Ref &) const = default;
    };
    struct Value {
        ValueType type = ValueType::Float;
        std::array<float, 4> numbers{};
        int integer = 0;
        bool operator==(const Value &) const = default;
    };
    struct Parameter {
        std::string name;
        Value initial;
        double minimum = -3.402823466e+38F, maximum = 3.402823466e+38F;
        bool operator==(const Parameter &) const = default;
    };
    struct Size {
        unsigned width = 0, height = 0;
        std::array<float, 2> scale{1, 1};
        std::array<unsigned, 2> padding{};
        bool operator==(const Size &) const = default;
    };
    struct Texture {
        std::string name;
        Size size;
        Format format = Format::RGBA8;
        Lifetime lifetime = Lifetime::Persistent;
        bool ping_pong = false, linear = false, repeat = false;
        bool first_owner_extent = false;
        unsigned image_width = 0, image_height = 0, image_depth = 0;
        std::vector<std::uint8_t> image;
        bool operator==(const Texture &) const = default;
    };
    struct Field {
        std::string name;
        compute::Type type;
        std::optional<compute::Domain> domain;
        std::optional<float> scale;
        Lifetime lifetime = Lifetime::Persistent;
        bool ping_pong = false;
        bool operator==(const Field &) const = default;
    };
    struct Buffer {
        std::string name;
        std::size_t bytes = 0;
        Lifetime lifetime = Lifetime::Persistent;
        bool ping_pong = false;
        // Float32 data or raw file bytes; runtime zero-fills the remaining tail.
        std::vector<std::uint8_t> initial;
        bool operator==(const Buffer &) const = default;
    };
    struct Attribute {
        unsigned location = 0, components = 0, stride = 0, offset = 0, divisor = 0;
        Ref buffer;
        bool operator==(const Attribute &) const = default;
    };
    enum class IndexFormat : unsigned { U16 = 2, U32 = 4 };
    struct IndexStream {
        IndexFormat format = IndexFormat::U16;
        unsigned capacity = 0;
        constexpr unsigned element_bytes() const noexcept { return static_cast<unsigned>(format); }
        constexpr std::size_t bytes() const noexcept { return std::size_t{capacity} * element_bytes(); }
        bool operator==(const IndexStream &) const = default;
    };
    struct Mesh {
        std::string name;
        Primitive primitive = Primitive::Triangles;
        unsigned count = 3, instances = 1;
        int drawCountParameter = -1, drawInstancesParameter = -1;
        std::vector<Attribute> attributes;
        std::vector<std::uint32_t> indices;
        std::optional<IndexStream> index_stream;
        bool operator==(const Mesh &) const = default;
    };
    struct Binding {
        std::string name;
        Ref resource;
        bool operator==(const Binding &) const = default;
    };
    struct DepthAttachmentOptions {
        std::string name;
        bool clear = true, write = true;
        bool operator==(const DepthAttachmentOptions &) const = default;
    };
    struct Pass {
        std::string name;
        Phase phase = Phase::Render;
        std::string vertex, fragment, kernel;
        std::string cpu;
        std::vector<unsigned> cpu_parameters;
        bool compute = false;
        std::vector<Binding> inputs, blocks;
        std::vector<Ref> outputs;
        WorkspaceItems workspace_items = WorkspaceItems::None;
        std::vector<std::string> varyings;
        Ref feedback;
        int mesh = -1;
        unsigned iterations = 1;
        DepthTest depth_test = DepthTest::Disabled;
        std::optional<DepthAttachmentOptions> depth_attachment;
        bool transform_feedback = false, clear = true;
        BlendMode blend = BlendMode::None;
        bool operator==(const Pass &) const = default;
    };
    inline constexpr unsigned MAX_INTERACTIONS = 24;
    struct Environment {
        bool original = false, processed = false, interactions = false, publish = false;
        bool sample_state = false;
        unsigned settle_ms = 0;
        std::string channel;
        std::optional<Ref> state, emit;
        bool operator==(const Environment &) const = default;
        bool used() const noexcept {
            return original || processed || interactions || publish || sample_state || state || emit;
        }
    };
    enum class ContinuationPlacement : std::uint8_t { PostWallpaper, UnderOwner, PostWindows };
    enum class ContinuationObservationScope : std::uint8_t { CurrentOutput };
    enum class ContinuationWallpaper : std::uint8_t { Original };
    struct ContinuationSlice {
        ContinuationPlacement placement{};
        unsigned begin = 0, end = 0; // Half-open indices in Package::passes.
        bool operator==(const ContinuationSlice &) const = default;
    };
    struct ContinuationDeclaration {
        unsigned version = 1;
        std::string id;
        bool diagnostic_only = false;
        animation::PublicationKind ingress = animation::PublicationKind::AcceptedOwnerDraw;
        std::optional<ContinuationObservationScope> observation_scope;
        animation::ContinuationLimits limits;
        std::vector<animation::RecordLane> lanes;
        unsigned begin = 0, end = 0; // Half-open, isolated Initialize/Update/Render group.
        unsigned max_draws = 0;
        std::vector<ContinuationSlice> slices;
        std::optional<ContinuationWallpaper> wallpaper;
        bool operator==(const ContinuationDeclaration &) const = default;
    };
    enum class EventCapability { RetainedCloseRecenter, LiveLowerScene, PosedCloseBlur };
    struct EventCapabilityDeclaration {
        Event event;
        std::vector<EventCapability> required, optional;
        bool operator==(const EventCapabilityDeclaration &) const = default;
    };
    struct EventCapabilities {
        unsigned version = 1;
        std::vector<EventCapabilityDeclaration> events;
        bool operator==(const EventCapabilities &) const = default;
    };
    struct Package {
        unsigned version = SPEC_VERSION;
        std::string wasm;
        std::string path;
        std::vector<Event> events{Event::Open, Event::Close};
        // Fractions of the capture size, added left/top/right/bottom.
        std::array<float, 4> bounds{};
        bool blur_mask = false;
        Environment environment;
        std::vector<Parameter> parameters;
        std::vector<Texture> textures;
        std::vector<Field> fields;
        std::vector<Buffer> buffers;
        std::vector<Mesh> meshes;
        std::vector<Pass> passes;
        WorkspaceCaptureOptions workspace_capture;
        std::optional<WindowLifecycle> window_lifecycle;
        std::optional<EventCapabilities> event_capabilities;
        std::vector<ContinuationDeclaration> continuations;
        bool operator==(const Package &) const = default;
        bool supports(Event event) const noexcept;
        bool requests_retained_close_recenter() const noexcept;
        bool requires_retained_close_recenter() const noexcept;
        bool requires_posed_close_blur() const noexcept;
        bool requests_live_lower_scene(Event event) const noexcept;
    };
    using Values = std::vector<Value>;
    std::expected<Package, std::string> load_package(const std::string &path);
    // Overrides are strictly typed; missing entries retain manifest defaults.
    std::expected<Values, std::string> parameter_values(const Package &package,
        std::string_view overrides = "{}");
    std::expected<void, std::string> validate_values(const Package &package, const Values &values);
    // Also validates programmatically constructed packages used by developer tooling.
    std::expected<void, std::string> validate_package(const Package &package);
    // The declaration must have passed validate_package. No guest memory is retained.
    bool valid_continuation_records(const ContinuationDeclaration &, std::uint32_t count,
        std::span<const std::byte> bytes) noexcept;
    // Bodies omit #version and injected uniforms. Fragment hypr_uv is injected;
    // custom vertices supply it. Includes zero-based hypr_iteration and hypr_iterations.
    std::string shader_source(const Package &package, std::string_view body, bool vertex,
        std::string_view field_helpers = {});
    // The package and pass must already have passed validate_package.
    compute::KernelDesc kernel_descriptor(const Package &package, const Pass &pass);
    std::string_view default_vertex() noexcept;
}  // namespace hyprimate::shader
