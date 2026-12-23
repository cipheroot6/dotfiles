#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/desktop/state/WindowFadeout.hpp>
#include <hyprland/src/helpers/signal/Signal.hpp>
#include <hyprland/src/render/transformer/Transformer.hpp>

#include "HyprAnimationCanvas.hpp"
#include "HyprWindowAnimations.hpp"
#include "gl/CompositorContext.hpp"
#include "gl/NativeResource.hpp"
#include "window/WindowAnimationPort.hpp"

class IHyprContinuationBinding;
namespace Render { class IWindowTransformer; class CRenderContext; }

class CHyprWindowPort {
  public:
    using WindowRef = PHLWINDOWREF;
    using Canvas = CHyprAnimationCanvas;
    using Backdrop = Canvas::Backdrop;
    using RetainedImage = Canvas::Image;
    Canvas::Resources &canvas_resources() {
        return m_canvas_resources;
    }
    void update_workspace_switch(const PHLMONITOR &monitor, bool plugin_turn);
    [[nodiscard]] bool workspace_switch(hyprimate::animation::MonitorId monitor) const;
    [[nodiscard]] static constexpr bool supports_drawn_worker_close() noexcept {
        return true;
    }
    void forget_workspace_switch(const PHLMONITOR &monitor);
    struct VisualCache {
        ~VisualCache() {
            hyprimate::gl::release_native(image, image_owner);
            hyprimate::gl::release_native(fadeout_image, fadeout_owner);
        }
        hyprimate::animation::MeshBuffers<Canvas::Vertex> buffers, scratch_buffers;
        Backdrop backdrop, scratch_backdrop;
        RetainedImage image, fadeout_image;
        // Drop borrowed native leases without extending host pool lifetime; exposure
        // still verifies the creating backend so replacement cannot use stale names.
        mutable hyprimate::gl::CompositorContextOwner image_owner, fadeout_owner;
        hyprimate::Vec2 image_origin{};
        hyprimate::Box capture{};
        hyprimate::animation::FrameId frame = 0;
    };
    void bind(HyprWindowAnimations &module);
    void interrupt_continuation(hyprimate::animation::Handle) noexcept;
    void revoke_continuation(hyprimate::animation::Handle) noexcept;
    void bind_continuation(IHyprContinuationBinding *output) noexcept;
    [[nodiscard]] hyprimate::shader::ContinuationHost *continuation_host() const noexcept;
    [[nodiscard]] IHyprContinuationBinding *continuation_binding() const noexcept;
    [[nodiscard]] std::optional<hyprimate::animation::FrameStamp> continuation_stamp(
        hyprimate::animation::MonitorId) const noexcept;
    void approve_continuation_observation(hyprimate::animation::Handle,
        const hyprimate::animation::Observation &, const hyprimate::animation::FrameStamp &,
        const hyprimate::animation::ContinuationObservationGeometry &);
    void approve_continuation_close_observation(hyprimate::animation::Handle,
        const hyprimate::animation::FadeoutFacts &, const hyprimate::animation::FrameStamp &,
        const hyprimate::animation::ContinuationObservationGeometry &);
    void stage_continuation_owner(hyprimate::animation::Handle, const WindowRef &, Render::CRenderContext &);
    void continuation_owner_drew(hyprimate::animation::Handle, const WindowRef &, Render::CRenderContext &);
    [[nodiscard]] hyprimate::animation::WindowId identity(const WindowRef &ref) const;
    [[nodiscard]] static bool window_alive(const WindowRef &window) {
        return !window.expired();
    }
    [[nodiscard]] hyprimate::animation::MonitorId monitor_identity(const PHLMONITOR &monitor) const;
    [[nodiscard]] hyprimate::animation::WorkspaceId workspace_identity(
        const PHLWORKSPACE &workspace) const;
    [[nodiscard]] std::uint64_t register_fadeout(const SP<Desktop::CWindowFadeout> &fadeout);
    [[nodiscard]] std::uint64_t fadeout_identity(const SP<Desktop::IFadeout> &fadeout) const;
    [[nodiscard]] std::optional<hyprimate::animation::ContinuationCloseIdentity> associate_continuation_fadeout(
        std::uint64_t fadeout, hyprimate::animation::Handle, hyprimate::animation::WindowId,
        const hyprimate::animation::Place &, const RetainedImage &);
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
    [[nodiscard]] std::optional<hyprimate::animation::CloseSnapshotPaint> certify_snapshot_paint(
        std::uint64_t fadeout, const RetainedImage &, const hyprimate::animation::CloseSnapshotPaint &,
        const hyprimate::Box &native_paint, const hyprimate::animation::FadeoutFacts &);
#endif
    [[nodiscard]] std::optional<hyprimate::animation::Observation> observe(
        const WindowRef &ref) const;
    [[nodiscard]] std::optional<hyprimate::animation::Observation> observe_id(
        hyprimate::animation::WindowId id) const;
    [[nodiscard]] hyprimate::animation::OwnerPrivacy owner_privacy(hyprimate::animation::WindowId) const noexcept;
    [[nodiscard]] std::optional<hyprimate::animation::FadeoutFacts> continuation_close_facts(std::uint64_t fadeout) const;
    [[nodiscard]] static bool mapped_blur_required(const WindowRef &ref);
    [[nodiscard]] static bool session_unlocked();
    [[nodiscard]] bool tail_source_allowed(
        const WindowRef &window, hyprimate::animation::WindowId expected, bool capture) const;
    hyprimate::animation::Neighbourhood neighbourhood(const WindowRef &ref);
    static void warp_body(const WindowRef &ref, const hyprimate::Box &box,
        hyprimate::animation::BodyWarpGuard continuing);
    static void settle_open_alpha(const WindowRef &ref);
    void ensure_transformer(const WindowRef &ref, hyprimate::animation::Handle handle);
    static void detach_transformer(const WindowRef &ref, hyprimate::animation::Handle handle);
    static void damage(const hyprimate::Box &box);
    static void damage_profile(const hyprimate::Box &box);
    static void damage_window(const WindowRef &ref);
    void schedule(hyprimate::animation::MonitorId monitor_id);
    void recheck_scanout(hyprimate::animation::MonitorId monitor_id);
    VisualCache &acquire_visuals(hyprimate::animation::Handle handle);
    VisualCache &visual_cache(hyprimate::animation::Handle handle);
    [[nodiscard]] const VisualCache *find_visuals(hyprimate::animation::Handle handle) const;
    void release_visuals(hyprimate::animation::Handle handle);
    [[nodiscard]] const Backdrop *backdrop(
        hyprimate::animation::Handle handle, hyprimate::animation::PassKind pass) const;
    void capture_backdrop(
        hyprimate::animation::Handle handle, const WindowRef &window, Canvas &canvas,
        bool stock_lower_scene = false, hyprimate::animation::FrameId stock_frame = 0);
    void retain_mapped_image(hyprimate::animation::Handle handle,
        const Canvas::Image &image,
        hyprimate::Vec2 origin,
        hyprimate::Box capture,
        hyprimate::animation::FrameId frame);
    void release_mapped_image(hyprimate::animation::Handle handle);
    void queue_tail(hyprimate::animation::Handle handle,
        Canvas &canvas,
        const Canvas::Image &image,
        const hyprimate::animation::TailDraw &draw);
    [[nodiscard]] std::optional<hyprimate::animation::RetainedFrame<Canvas>> retained_mapped_image(
        hyprimate::animation::Handle handle) const;
    [[nodiscard]] bool bind_fadeout(
        hyprimate::animation::Handle handle, std::uint64_t fadeout, RetainedImage image);
    [[nodiscard]] RetainedImage fadeout_image(hyprimate::animation::Handle handle) const;
    [[nodiscard]] std::optional<hyprimate::animation::FadeoutFacts> fadeout_facts(
        std::uint64_t fadeout_id) const;
    void report_required_close_blur_denied() const;
    void suppress_native(std::uint64_t fadeout_id, bool suppress);
    void forget_window_reference(hyprimate::animation::WindowId window);
    [[nodiscard]] std::optional<hyprimate::animation::ScreenFacts> monitor_facts(
        hyprimate::animation::MonitorId monitor_id) const;
    std::span<const hyprimate::animation::MonitorId> monitors_overlapping(
        const hyprimate::Box &box);
    [[nodiscard]] std::span<const hyprimate::Box> visible_outputs(
        hyprimate::Vec2 presentation_offset);

  private:
    Canvas::Resources m_canvas_resources;
    template <class Weak>
    struct Identity {
        std::uint64_t id;
        Weak object;
    };
    [[nodiscard]] PHLMONITOR monitor_for(hyprimate::animation::MonitorId monitor_id) const;
    struct Visual {
        hyprimate::animation::Handle handle;
        std::unique_ptr<VisualCache> cache;
    };
    struct PrivacyOwner {
        hyprimate::animation::WindowId id = 0;
        hyprimate::animation::Handle handle{};
        PHLWINDOWREF window;
        CHyprSignalListener destroy;
        std::uint64_t destroy_serial = 0;
        bool final_unprotected = false, revoked = false;
    };
    std::vector<std::unique_ptr<PrivacyOwner>> m_privacy_owners;
    CHyprSignalListener m_privacy_rules;
    std::uint64_t m_next_destroy_serial = 0;
    bool track_owner_privacy(hyprimate::animation::WindowId, hyprimate::animation::Handle);
    mutable std::vector<Identity<PHLWINDOWREF>> m_windows;
    mutable std::vector<Identity<PHLMONITORREF>> m_monitors;
    mutable std::vector<Identity<PHLWORKSPACEREF>> m_workspaces;
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
    struct SnapshotPaint {
        hyprimate::animation::CloseSnapshotPaint proof;
        WP<Render::IFramebuffer> image;
        WP<Render::ITexture> texture;
        hyprimate::Box native_paint, screen;
        hyprimate::Vec2 extent;
        hyprimate::animation::MonitorId monitor;
        hyprimate::animation::WorkspaceId workspace;
        double scale;
        std::uint32_t texture_name, transform;
        bool pinned;
    };
#endif
    struct FadeoutIdentity {
        std::uint64_t id;
        WP<Desktop::IFadeout> object;
        WP<Render::IFramebuffer> continuation_image;
        std::optional<hyprimate::animation::ContinuationCloseIdentity> continuation_owner;
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        std::optional<SnapshotPaint> snapshot_paint;
#endif
    };
    std::vector<FadeoutIdentity> m_fadeouts;
    mutable std::uint64_t m_next_window = 1, m_next_monitor = 1, m_next_workspace = 1;
    std::uint64_t m_next_fadeout = 1;
    std::vector<Visual> m_visuals;
    std::vector<hyprimate::Box> m_neighbours, m_obstacles;
    std::vector<hyprimate::Box> m_visible_outputs;
    std::vector<hyprimate::animation::MonitorId> m_overlapping;
    std::vector<std::uint64_t> m_suppressed;
    HyprWindowAnimations *m_module = nullptr;
    IHyprContinuationBinding *m_continuation = nullptr;
};
