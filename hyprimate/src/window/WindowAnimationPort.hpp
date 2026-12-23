#pragma once

#include <concepts>
#include <limits>
#include <optional>
#include <span>
#include <utility>

#include "ContinuationFacts.hpp"
#include "WindowAnimationEntry.hpp"

namespace hyprimate::shader { class ContinuationHost; }

namespace hyprimate::animation {
    // Borrowed only for the synchronous position/size write. No allocation or ownership transfer.
    struct BodyWarpGuard {
        const void *state;
        bool (*check)(const void *);
        bool operator()() const { return check(state); }
    };
    struct Observation {
        WindowId window = 0;
        MonitorId monitor = 0;
        WorkspaceId workspace = 0;
        Box body, capture, goal_body, screen, work_area;
        Vec2 workspace_offset{}, floating_offset{};
        double scale = 1;
        float window_rounding = 0, window_rounding_power = 2;
        bool mapped = false, fullscreen = false, hidden = false, floating = false;
        bool animating_in = false, layout_animated = false, held = false;
        bool workspace_visible = true, workspace_moving = false, pinned = false;
        bool no_screen_share = false;
        bool resize_held = false;
        std::uint32_t output_transform = 0;
    };
    template <class Canvas>
    struct RetainedFrame {
        const Canvas::Image *image = nullptr;
        Vec2 image_origin{};
        Vec2 image_size{};
        Box capture{};
        FrameId frame = 0;
    };
    struct TailDraw {
        Box source, output, canvas_box;
        Vec2 image_origin, image_size;
        double scale = 1;
        float window_rounding = 0, window_rounding_power = 2;
        float alpha = 1;
        MonitorId monitor = 0;
        FrameId frame = 0;
        bool no_screen_share = false;
    };
    struct FrameStamp {
        MonitorId monitor = 0;
        FrameId frame = 0;
        Clock::time_point now;
    };
    struct ContinuationAdvance {
        shader::ContinuationHost *host = nullptr;
        Handle handle{};
        FrameStamp stamp{};
        std::uint64_t fadeout = 0;
        bool first_close = false;
    };
    // Certified for the associated framebuffer by a capable snapshot adapter.
    // Both boxes use the original backing's device pixels, with top-left origin.
    struct CloseSnapshotPaint {
        Box source_device;
        Box bounds_device;
    };
    // True only when every bilinear tap in the declared presentation rectangle
    // addresses the copied crop; no assertion about pixels outside it is needed.
    inline bool close_sampling_interior(const Box &source, const Box &presentation) noexcept {
        if (!is_usable(source) || !is_usable(presentation) ||
            !std::isfinite(source.x + source.w) || !std::isfinite(source.y + source.h) ||
            !std::isfinite(presentation.x + presentation.w) ||
            !std::isfinite(presentation.y + presentation.h)) {
            return false;
        }
        const double LEFT = std::floor(source.x), TOP = std::floor(source.y);
        const double RIGHT = std::ceil(source.x + source.w), BOTTOM = std::ceil(source.y + source.h);
        const auto down = [](float value) {
            return std::nextafter(value, -std::numeric_limits<float>::infinity());
        };
        const auto up = [](float value) {
            return std::nextafter(value, std::numeric_limits<float>::infinity());
        };
        const float X = static_cast<float>(presentation.x), Y = static_cast<float>(presentation.y);
        const float W = static_cast<float>(presentation.w), H = static_cast<float>(presentation.h);
        if (!std::isfinite(X) || !std::isfinite(Y) || !std::isfinite(W) || !std::isfinite(H)) {
            return false;
        }
        // The shader receives floats and computes x + uv*w - 0.5. Outward
        // rounding at each operation also covers the endpoints and fused math.
        const float MIN_X = down(down(X) - 0.5F), MIN_Y = down(down(Y) - 0.5F);
        const float MAX_X = up(up(up(X) + up(W)) - 0.5F);
        const float MAX_Y = up(up(up(Y) + up(H)) - 0.5F);
        return std::floor(MIN_X) >= LEFT && std::floor(MIN_Y) >= TOP &&
            std::floor(MAX_X) + 1 < RIGHT && std::floor(MAX_Y) + 1 < BOTTOM;
    }
    struct ClosePreBlur {
        Box box;
        int round = 0;
        float rounding_power = 2;
        bool xray = false;
        float alpha = 1;
        bool operator==(const ClosePreBlur &other) const noexcept {
            return box.x == other.box.x && box.y == other.box.y && box.w == other.box.w &&
                box.h == other.box.h && round == other.round && rounding_power == other.rounding_power &&
                xray == other.xray && alpha == other.alpha;
        }
    };
    // Host-certified, value-only retained association. Missing or ambiguous
    // identities grant no detached publication authority.
    struct ContinuationCloseIdentity {
        ScopeKey scope;
        ProducerKey producer;
        WindowId window = 0;
        bool unambiguous = false;
        bool operator==(const ContinuationCloseIdentity &) const = default;
    };
    enum class OwnerPrivacyState : std::uint8_t { Unknown, Live, Destroyed };
    struct OwnerPrivacy {
        OwnerPrivacyState state = OwnerPrivacyState::Unknown;
        bool protected_owner = true;
        std::uint64_t destroy_serial = 0;
    };
    struct FadeoutFacts {
        Clock::time_point now;
        std::uint64_t fadeout = 0;
        MonitorId monitor = 0;
        WorkspaceId workspace = 0;
        bool workspace_bound = false;
        Box native_box;
        Vec2 image_size;
        double scale = 1;
        float window_rounding = 0, window_rounding_power = 2;
        float alpha = 1;
        bool alive = false, blurred = false, image_available = false;
        bool no_screen_share = false;
        bool pre_blur = false;
        std::optional<CloseSnapshotPaint> snapshot_paint;
        std::optional<ClosePreBlur> pre_blur_info;
        std::optional<ContinuationCloseIdentity> continuation_owner;
    };
    // Derived by the model from validated host observations, never guest data.
    // footprint is world-logical; presentation_offset maps STEP capture coordinates
    // into that space for a consumer that receives those original coordinates.
    struct ContinuationObservationGeometry {
        Box footprint;
        Vec2 presentation_offset;
        Box body, capture, from_capture;
        std::uint64_t event_seed = 0;
        bool has_motion = false;
        bool observation_requested = false, owner_requested = false;
        bool completed = false;
    };
    enum class RetainedCloseRecenter { None, Optional, Required };
    struct PendingPublicClose {
        Place place;
        Box source_device;
        double scale = 1;
        bool window_lifecycle = false;
        bool recenter_close = false;
        bool drawn_worker_close = false;
    };
    struct ClosePoseReceipt {
        std::uint64_t revision = 0;
        Box presentation;
        Box bounds_device;
        std::optional<ClosePreBlur> pre_blur;
    };
    struct CloseBridgeReceipt {
        std::uint64_t serial = 0;
        FrameId frame = 0;
        Box presentation, bounds_device;
    };
    struct DyingView {
        Handle handle;
        MonitorId monitor = 0;
        WorkspaceId workspace = 0;
        std::uint64_t fadeout = 0;
        CloseStart ownership = CloseStart::Declined;
        Box source_device, render_box, bounds_device;
        Vec2 image_size;
        double scale = 1;
        float window_rounding = 0, window_rounding_power = 2;
        float alpha = 1;
        bool workspace_bound = false, no_screen_share = false;
        bool public_close_only = false;
        std::optional<ClosePoseReceipt> staged;
        std::optional<ClosePoseReceipt> committed;
        bool interior_only = false;
        bool owner_pending = false;
        bool native_close_blur = false;
        std::optional<CloseBridgeReceipt> bridge;
        bool retained_close_recenter = false;
        bool retained_close_presented = false;
    };
    // Optional Port callbacks, deliberately not part of the mandatory concept:
    // approve_continuation_observation(Handle, Observation, FrameStamp, geometry) and
    // approve_continuation_close_observation(Handle, FadeoutFacts, FrameStamp, geometry).
    // These signal model-side prepaint validation only. The Port must still
    // independently validate/stamp broker routes and the compositor fence.
    // An absent callback grants no continuation authority.
    template <class P>
    concept WindowPort = requires(P &port,
        const P &constant,
        P::WindowRef window,
        WindowId window_id,
        MonitorId monitor,
        Handle handle,
        const Box &box,
        const P::Canvas::Image &image,
        P::RetainedImage retained,
        FrameId frame,
        std::uint64_t fadeout,
        P::Canvas &canvas,
        const Mesh<typename P::Canvas::Vertex> &mesh,
        const Draw<typename P::Canvas> &draw,
        const TailDraw &tail) {
        typename P::Canvas;
        typename P::RetainedImage;
        typename P::Backdrop;
        typename P::VisualCache;
        { std::as_const(canvas).pass() } -> std::same_as<PassKind>;
        { std::as_const(canvas).captures_pixels() } -> std::same_as<bool>;
        { std::as_const(canvas).workspace_switch() } -> std::same_as<bool>;
        { std::as_const(canvas).image_size(image) } -> std::same_as<Vec2>;
        { P::Canvas::same_image(image, image) } -> std::same_as<bool>;
        { canvas.submit_mesh(mesh, draw) } -> std::same_as<bool>;
        requires std::same_as<decltype(port.visual_cache(handle).buffers),
            MeshBuffers<typename P::Canvas::Vertex>>;
        requires std::same_as<decltype(port.visual_cache(handle).scratch_buffers),
            MeshBuffers<typename P::Canvas::Vertex>>;
        { constant.identity(window) } -> std::same_as<WindowId>;
        { constant.window_alive(window) } -> std::same_as<bool>;
        { constant.observe(window) } -> std::same_as<std::optional<Observation>>;
        { constant.mapped_blur_required(window) } -> std::same_as<bool>;
        { constant.session_unlocked() } -> std::same_as<bool>;
        { constant.workspace_switch(monitor) } -> std::same_as<bool>;
        { constant.tail_source_allowed(window, window_id, true) } -> std::same_as<bool>;
        { port.neighbourhood(window) } -> std::same_as<Neighbourhood>;
        { port.warp_body(window, box, BodyWarpGuard{}) } -> std::same_as<void>;
        { port.settle_open_alpha(window) } -> std::same_as<void>;
        { port.ensure_transformer(window, handle) } -> std::same_as<void>;
        { port.detach_transformer(window, handle) } -> std::same_as<void>;
        { port.damage(box) } -> std::same_as<void>;
        { port.damage_window(window) } -> std::same_as<void>;
        { port.schedule(monitor) } -> std::same_as<void>;
        { port.recheck_scanout(monitor) } -> std::same_as<void>;
        { port.release_visuals(handle) } -> std::same_as<void>;
        { port.acquire_visuals(handle) } -> std::same_as<typename P::VisualCache &>;
        { port.visual_cache(handle) } -> std::same_as<typename P::VisualCache &>;
        { port.capture_backdrop(handle, window, canvas) } -> std::same_as<void>;
        {
            constant.backdrop(handle, PassKind::Live)
        } -> std::same_as<const typename P::Canvas::Backdrop *>;
        {
            constant.retained_mapped_image(handle)
        } -> std::same_as<std::optional<RetainedFrame<typename P::Canvas>>>;
        { constant.find_visuals(handle) } -> std::same_as<const typename P::VisualCache *>;
        { port.retain_mapped_image(handle, image, Vec2{}, box, frame) } -> std::same_as<void>;
        { port.release_mapped_image(handle) } -> std::same_as<void>;
        { port.queue_tail(handle, canvas, image, tail) } -> std::same_as<void>;
        { port.bind_fadeout(handle, fadeout, std::move(retained)) } -> std::same_as<bool>;
        { constant.fadeout_facts(fadeout) } -> std::same_as<std::optional<FadeoutFacts>>;
        { port.suppress_native(fadeout, true) } -> std::same_as<void>;
        { port.forget_window_reference(window_id) } -> std::same_as<void>;
        { constant.monitor_facts(monitor) } -> std::same_as<std::optional<ScreenFacts>>;
        { port.monitors_overlapping(box) } -> std::same_as<std::span<const MonitorId>>;
    };
}  // namespace hyprimate::animation
