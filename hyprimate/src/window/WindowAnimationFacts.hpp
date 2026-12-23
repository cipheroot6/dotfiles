#pragma once

#include <chrono>
#include <concepts>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "shared/Core.hpp"
namespace hyprimate::config {
    enum class Style : std::uint8_t;
}

namespace hyprimate::animation {
    using Clock = std::chrono::steady_clock;
    using WindowId = std::uint64_t;
    using MonitorId = std::uint64_t;
    using WorkspaceId = std::uint64_t;
    using FrameId = std::uint64_t;
    struct ContinuationAdvance;

    struct Policy {
        config::Style style{};
        std::optional<config::Style> open_style{}, close_style{};
        std::optional<config::Style> move_style{}, resize_style{};
        bool enabled = false, inert = false;
        bool opening = false, movement = false, closing = false, workspace_movement = false;
        bool during_workspace_switch = false;
        bool close_available = false;
    };
    enum class MotionKind : std::uint8_t { Move, Resize };
    struct Neighbourhood {
        std::span<const Box> tiled_goals, obstacles;
        bool alone = false;
        std::optional<Vec2> cursor{};
    };
    struct Place {
        Box body, capture, goal_body, rest_capture, screen, work_area;
        Neighbourhood near;
        std::uint64_t seed = 0;
        std::optional<Edge> opening_edge;
        MonitorId monitor = 0;
        WorkspaceId workspace = 0;
        bool pinned = false;
        double scale = 1;
        bool fullscreen = false;
        std::uint32_t output_transform = 0;
    };
    struct Motion {
        Box from_body, from_capture, body, capture;
        bool translated = false, resized = false, capture_changed = false;
        bool layout_animated = false, workspace_moving = false;
        bool workspace_shifted = false;  // presentation moved relative to the wallpaper
        double sample_seconds =
            0;  // Observation interval, including the frame that acquired the style.
    };
    struct MotionGeometry {
        Box current, previous;
        double sample_seconds = 0;
        bool active = false;
    };
    struct Step {
        double elapsed = 0;
        bool stalled = false;
        Box body, capture, goal_body, rest_capture, screen, work_area;
        std::optional<Motion> motion;
        bool movement_enabled = false, open_enabled = false;
        bool held = false, dying = false;
        bool workspace_visible = true, workspace_moving = false;
        MonitorId monitor = 0;
        WorkspaceId workspace = 0;
        bool pinned = false;
        WindowId window =
            0;  // Stable through movement-only style acquisitions; no window reference.
        bool resize_held = false;  // A stationary pointer can still be holding a resize edge.
        // Mapped advance only, borrowed in unoffset body coordinates.
        std::span<const Box> visible_outputs{};
        std::optional<Box> visible_output_owner{};  // Owner screen in the same coordinates.
        double scale = 1;
        bool fullscreen = false;
        std::optional<MotionGeometry> motion_geometry{};
        bool workspace_bypass = false;  // Advance an existing timeline without a drawable pose.
        FrameId model_frame = 0;
        std::uint64_t event_seed = 0;
        Vec2 presentation_offset{};
        const ContinuationAdvance *continuation = nullptr; // Borrowed only for this style call.
    };
    struct Effects {
        std::optional<Box> drive_body;
        std::optional<Edge> opening_edge;
        bool snap_to_goal = false, settle_native_open_alpha = false, release_body = false;
    };
    struct Frame {
        bool running = false;
        Box bounds{};
        bool backdrop = false, tail = false;
        bool interrupted =
            false;  // terminal failure: an owned native fade must be released, not tombstoned
        // Mapped identity interval: keep the timeline running, but present native surfaces directly.
        bool native_presentation = false;
        // An authorized physical owner replaces the source with transparent pixels.
        bool owner_pending = false;
        // Post-apply validation must succeed before an asynchronous style can
        // hand the projected observation to its CPU worker.
        bool publish_projected_work = false;
        // An explicit request, independent of native presentation or worker publication.
        // The host may approve it only after its final ownership/privacy rechecks.
        bool publish_continuation_observation = false;
        bool publish_continuation_owner = false; // Private Project data; still needs a final body receipt.
        // Host-only retired predecessor, valid only while an async Close is pending.
        std::uint64_t close_bridge_serial = 0;
    };
    enum class CloseStart : std::uint8_t { Owned, Native, Declined };
    enum class PassKind : std::uint8_t { Live, WorkspaceSource, Inert };
    enum class End : std::uint8_t { Completed, Interrupted };

    struct MeshVertex {
        float x = 0, y = 0, u = 0, v = 0;
    };
    struct Rgba {
        float r = 0, g = 0, b = 0, a = 0;
    };
    template <class V>
    concept Vertex = requires(V &vertex) {
        requires std::same_as<decltype(vertex.x), float>;
        requires std::same_as<decltype(vertex.y), float>;
        requires std::same_as<decltype(vertex.u), float>;
        requires std::same_as<decltype(vertex.v), float>;
    };
    template <Vertex V>
    struct MeshBuffers {
        std::vector<V> window{}, under{}, shade{};
        // Triangle-list indices into `window` when a target asks for an indexed window mesh.
        std::vector<std::uint16_t> window_indices{};
    };
    template <Vertex V>
    struct MeshTarget {
        Box source, output;
        Vec2 image_origin, image_size;
        double scale = 1;
        // Non-null, borrowed for the synchronous mesh call; storage stays owned by the port.
        MeshBuffers<V> *buffers;
        // Emit `window` as unique vertices plus `window_indices` instead of an expanded
        // triangle list. Set only when the canvas can draw indexed meshes.
        bool indexed = false;
    };
    template <Vertex V>
    struct Mesh {
        const std::vector<V> *window = nullptr, *under = nullptr;
        // Non-null: `window` holds unique vertices addressed by these triangle-list indices.
        const std::vector<std::uint16_t> *window_indices = nullptr;
        Box under_output{};
        Rgba under_color{};
        const std::vector<V> *shade = nullptr;
        float opacity = 1;
        std::optional<Box> clip;
    };
    // Identity of the successful private raster, not an output-commit receipt.
    struct MappedWorkerRaster {
        std::uint64_t serial = 0;
        FrameId frame = 0;
        WindowId window = 0;
        MonitorId monitor = 0;
        Box source{};
        double scale = 0;
        std::uint32_t output_transform = 0;
    };
    struct Observation;
    template <class Canvas>
    struct Draw {
        // Non-null borrows; the canvas and image handle outlive this synchronous draw.
        Canvas *canvas;
        const Canvas::Image *image;
        const Canvas::Backdrop *backdrop = nullptr;
        Box source, output, canvas_box;
        Vec2 image_origin, image_size;
        double scale = 1;
        float window_rounding = 0, window_rounding_power = 2;
        float alpha = 1;
        bool real_pass = false;
        MonitorId monitor = 0;
        WindowId window = 0;
        FrameId frame = 0;
        // A compositor backdrop effect may contribute pixels that cannot be replayed in captures.
        bool includes_desktop_pixels = false;
        std::uint64_t close_bridge_serial = 0;
        MappedWorkerRaster *worker_raster = nullptr;
        std::uint64_t worker_raster_serial = 0;
        std::uint32_t output_transform = 0;
        // Observation captured when the native window source pass was queued.
        // Borrowed only for the synchronous draw; absent for unverified passes.
        const Observation *queued_source = nullptr;
    };
    struct ScreenFacts {
        MonitorId monitor = 0;
        FrameId frame = 0;
        Clock::time_point now;
        Box screen, work_area;
        double scale = 1;
        bool enabled = false;
        WorkspaceId workspace = 0, special_workspace = 0;
    };
    template <class Canvas>
    struct ScreenDraw {
        // Non-null borrow; the canvas outlives this synchronous screen draw.
        Canvas *canvas;
        ScreenFacts screen;
        WindowId window = 0;
        bool real_pass = false;
    };
}  // namespace hyprimate::animation
