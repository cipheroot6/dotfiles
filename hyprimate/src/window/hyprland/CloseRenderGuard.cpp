#include <ranges>

#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/render/scene/SceneSelection.hpp>

#include "AnimationCloseRendererPrivate.hpp"
#include "CloseRenderGuard.hpp"
#include "HyprAnimationCanvas.hpp"
#include "HyprWindowPort.hpp"
#include "StyleTypes.hpp"
#include "perf/WorkerReceiptMarker.hpp"
#include "window/WindowAnimations.hpp"
#include "perf/SmokeEvidence.hpp"

using namespace hyprimate::animation;
using namespace hyprimate::animation::close_detail;

bool CloseRenderGuard::bridge_current() const {
    if (!bridge || !handle || !renderer.valid() || !model.valid()) return false;
    const auto view = animations->dying_view_for(fadeout);
    return view && view->handle == *handle && view->bridge &&
        view->bridge->serial == bridge->serial && view->bridge->frame == bridge->frame;
}

void CloseRenderGuard::physical_failure(Render::CRenderContext &ctx) const {
    if (public_close_only && handle && renderer.valid() && model.valid() &&
        (!bridge || (bridge_physical_monitor(ctx, monitor) && bridge_current())) &&
        physical_monitor(ctx, monitor)) {
        animations->interrupt_public_close(*handle);
    }
}

void CloseRenderGuard::physical_presented(Render::CRenderContext &ctx, bool submitted) const {
    if (bridge) {
        if (submitted && bridge_current() && bridge_physical_monitor(ctx, monitor) && valid(ctx))
            animations->confirm_close_bridge_presented(*handle, fadeout, *bridge);
        else if (!submitted)
            physical_failure(ctx);
        return;
    }
    if (public_close_only && handle && renderer.valid() && model.valid() && physical_monitor(ctx, monitor)) {
        if (pose) {
            const bool confirmed = submitted && pose_is_owner && valid(ctx) &&
                animations->confirm_lifecycle_close_presented(*handle, fadeout, pose->revision, Clock::now());
#ifdef HYPRIMATE_DIAGNOSTICS
            if (confirmed && hyprimate::smoke_evidence::enabled() &&
                hyprimate::smoke_evidence::frame(port->monitor_identity(monitor), &ctx)) {
                const auto *scope = hyprimate::smoke_evidence::current;
                if (scope && scope->raster.valid) {
                    const auto &r = scope->raster;
                    std::fprintf(stderr, "[hyprimate] smoke-evidence close window=%llu handle=%u:%u renderer=%p context=%p monitor=%llu frame=%llu output=%llu event=%u tick=%llu acquisition=%llu fadeout=%llu revision=%llu source=%.17g,%.17g,%.17g,%.17g bounds=%.17g,%.17g,%.17g,%.17g\n",
                        static_cast<unsigned long long>(r.window), handle->index, handle->generation,
                        const_cast<void *>(r.renderer), static_cast<void *>(&ctx),
                        static_cast<unsigned long long>(r.monitor),
                        static_cast<unsigned long long>(r.model_frame),
                        static_cast<unsigned long long>(hyprimate::smoke_evidence::frame(r.monitor, &ctx)), r.event,
                        static_cast<unsigned long long>(r.tick), static_cast<unsigned long long>(r.acquisition),
                        static_cast<unsigned long long>(fadeout),
                        static_cast<unsigned long long>(pose->revision),
                        snapshot_source.x, snapshot_source.y, snapshot_source.w, snapshot_source.h,
                        pose->bounds_device.x, pose->bounds_device.y, pose->bounds_device.w, pose->bounds_device.h);
                }
            }
#endif
            if (!confirmed) {
                physical_failure(ctx);
            }
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
            else {
                hyprimate::perf::worker_receipt::accept(handle->index, handle->generation,
                    port->monitor_identity(monitor), pose->revision, true);
            }
#endif
        } else {
            animations->confirm_public_close_presented(*handle, Clock::now(), submitted);
        }
    }
}

bool CloseRenderGuard::valid(Render::CRenderContext &ctx, bool require_native) const {
    if (!renderer.valid() || !model.valid()) { return false; }
    // An obsolete queued bridge must not revoke a newer real Close.
    if (bridge && (!bridge_physical_monitor(ctx, monitor) || !bridge_current())) return false;
    const auto deny = [&] {
        if (!require_native) { physical_failure(ctx); }
        return false;
    };
    if (public_close_only && (!port->session_unlocked() || !monitor || ctx.m_data.pMonitor.lock() != monitor)) {
        return deny();
    }
    const bool CAPTURE = capture_or_replay(ctx);
    const auto ALLOWED = [&](bool private_content) {
        return ctx.shouldRenderContent(private_content) && (!(public_close_only || CAPTURE) || !private_content);
    };
    if (!ALLOWED(no_screen_share)) { return deny(); }
    const auto ID = native ? port->fadeout_identity(native) : fadeout;
    if (native) {
        const auto SOURCE = native->source();
        const auto WORKSPACE = native->workspace().lock();
        if (!ALLOWED(SOURCE.noScreenShare) || native->monitor().lock() != monitor ||
            (WORKSPACE && WORKSPACE != workspace) ||
            Render::sceneFadeoutPlane(Render::eSceneMode::MONITOR, native->plane(), SOURCE.pinned) != plane) {
            return deny();
        }
        if (public_close_only && (WORKSPACE != workspace || !supported_close_effects(native->effects()))) {
            return deny();
        }
        if ((pose || bridge || centered_close) && native->framebuffer(Render::eSceneMode::MONITOR) != snapshot) {
            return deny();
        }
    }
    const bool NATIVE_LIVE = native && !native->done() &&
        std::ranges::any_of(Desktop::fadingOutState()->fadeouts(),
            [&](const auto &value) { return value.get() == native.get(); });
    if (require_native && !NATIVE_LIVE) { return false; }
    if (centered_close) {
        const auto facts = port->fadeout_facts(fadeout);
        if ((facts && facts->no_screen_share) || (NATIVE_LIVE &&
            (!facts || !facts->alive || !facts->image_available || facts->blurred || facts->pre_blur ||
                facts->monitor != port->monitor_identity(monitor) || facts->scale != monitor->m_scale ||
                !same_extent(monitor->m_transformedSize, facts->image_size)))) return deny();
    }
    if (native_workspace_fallback) {
        const CHyprAnimationCanvas canvas{ctx, port->canvas_resources()};
        return workspace_native_fallback_valid(
            *animations, handle, fadeout, ID, NATIVE_LIVE, animations->allows_draw(canvas));
    }
    const bool ALLOWED_ASSOCIATION = close_association_valid(
        *animations, *port, handle, fadeout, ID, NATIVE_LIVE,
        [&](const auto &view) {
            if ((view.ownership != CloseStart::Owned && !NATIVE_LIVE) ||
                view.monitor != port->monitor_identity(monitor) || !ALLOWED(view.no_screen_share) ||
                (public_close_only && (!view.public_close_only || monitor->m_scale != view.scale ||
                    !same_extent(monitor->m_transformedSize, view.image_size) ||
                    view.workspace != port->workspace_identity(workspace)))) {
                return false;
            }
            if (bridge) {
                return NATIVE_LIVE && native && native->source().type == Desktop::eFadeoutSource::WINDOW &&
                    !native->effects().preBlur && !native->effects().textureBlur.enabled &&
                    snapshot && snapshot_texture != 0 && snapshot->getTexture() &&
                    snapshot->getTexture()->m_texID == snapshot_texture &&
                    usable_monitor_image(snapshot, view.image_size) &&
                    port->fadeout_image(*handle) == snapshot &&
                    static_cast<std::uint32_t>(monitor->m_transform) == monitor_transform &&
                    same_box(view.source_device, snapshot_source) &&
                    animations->close_bridge_receipt_valid(*handle, fadeout, *bridge);
            }
            if (pose) {
                const auto &expected = pose_is_owner ? view.staged : view.committed;
                return snapshot && snapshot_texture != 0 && snapshot->getTexture() &&
                    snapshot->getTexture()->m_texID == snapshot_texture &&
                    physical_monitor(ctx, monitor) == pose_is_owner &&
                    port->fadeout_image(*handle) == snapshot &&
                    static_cast<std::uint32_t>(monitor->m_transform) == monitor_transform &&
                    same_box(view.source_device, snapshot_source) && expected &&
                    expected->revision == pose->revision &&
                    same_box(expected->presentation, pose->presentation) &&
                    same_box(expected->bounds_device, pose->bounds_device) &&
                    expected->pre_blur == pose->pre_blur &&
                    (!view.interior_only || close_sampling_interior(view.source_device, pose->presentation)) &&
                    animations->lifecycle_close_receipt_valid(*handle, fadeout, *pose, pose_is_owner);
            }
            return !view.staged && (!snapshot ||
                (snapshot_texture != 0 && snapshot->getTexture() &&
                    snapshot->getTexture()->m_texID == snapshot_texture &&
                    port->fadeout_image(*handle) == snapshot &&
                    static_cast<std::uint32_t>(monitor->m_transform) == monitor_transform &&
                    same_box(view.source_device, snapshot_source) &&
                    usable_monitor_image(snapshot, view.image_size)));
        });
    return ALLOWED_ASSOCIATION || deny();
}
