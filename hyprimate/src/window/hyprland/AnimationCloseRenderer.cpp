#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowFadeout.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#ifdef HYPRIMATE_DIAGNOSTICS
#include <hyprland/src/event/EventBus.hpp>
#endif
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/WindowRenderPresentation.hpp>
#include <hyprland/src/render/scene/SceneSelection.hpp>
#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Vector2D.hpp>

#include "AnimationCloseRenderer.hpp"
#include "AnimationCloseRendererPrivate.hpp"
#include "CloseRenderGuard.hpp"

#include "HyprAnimationCanvas.hpp"
#include "HyprWindowPort.hpp"
#include "NativeFadeoutPass.hpp"
#include "StyleTypes.hpp"
#include "WindowAnimationPass.hpp"
#include "window/WindowAnimations.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"
#include "perf/SmokeEvidence.hpp"



namespace hyprimate::animation::close_detail {
    bool capture_or_replay(const Render::CRenderContext &ctx) {
        return ctx.readOnlyEffects() || ctx.m_renderingCapture || ctx.m_renderingSnapshot ||
            WorkspaceCaptureScope::for_context(ctx) != nullptr ||
            WorkspaceCaptureScope::is_destination_live(ctx);
    }

    bool physical_monitor(const Render::CRenderContext &ctx, const PHLMONITOR &monitor) {
        return monitor && ctx.active() && ctx.m_mode == Render::RENDER_MODE_NORMAL &&
            ctx.m_data.pMonitor.lock() == monitor && !capture_or_replay(ctx);
    }

    bool bridge_physical_monitor(const Render::CRenderContext &ctx, const PHLMONITOR &monitor) {
        return physical_monitor(ctx, monitor) && !monitor->isMirror() && ctx.m_swapchainAcquired &&
            !ctx.m_gl.fakeFrame && !ctx.m_gl.applyFinalShader &&
            !ctx.m_data.renderingTransformedSource && ctx.m_data.mouseZoomFactor == 1.F;
    }

    bool supported_close_effects(const Desktop::SFadeoutRenderEffects &effects) {
        // Pre-blur has a separate route and policy check. The other effects
        // do not have a compatible package Close contract.
        return effects.dimAroundAlpha == 0.F && !effects.textureBlur.enabled;
    }

    bool same_box(const hyprimate::Box &a, const hyprimate::Box &b) {
        return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
    }

    hyprimate::Box monitor_box(const PHLMONITOR &monitor) {
        const auto box = monitor->logicalBox();
        return {box.x, box.y, box.w, box.h};
    }

    bool same_extent(const Vector2D &extent, const hyprimate::Vec2 &expected) {
        return extent.x == expected.x && extent.y == expected.y;
    }

    bool usable_monitor_image(const SP<Render::IFramebuffer> &image, const hyprimate::Vec2 &extent) {
        if (!image || !same_extent(image->m_size, extent)) { return false; }
        const auto texture = image->getTexture();
        return texture && texture->m_texID != 0 && same_extent(texture->m_size, extent);
    }

#ifdef HYPRIMATE_DIAGNOSTICS
    inline bool liquid_timing_trace_enabled() {
        static const bool enabled = std::getenv("HYPRIMATE_LIQUID_TIMING_TRACE") != nullptr;
        return enabled;
    }
#endif
}  // namespace hyprimate::animation::close_detail

using namespace hyprimate::animation::close_detail;

CAnimationCloseRenderer::CAnimationCloseRenderer(
    HANDLE handle, HyprWindowAnimations &animations, CHyprWindowPort &port)
    : m_handle(handle), m_animations(animations), m_port(port) {
#ifdef HYPRIMATE_DIAGNOSTICS
    if (hyprimate::smoke_evidence::lifecycle_enabled()) {
        m_fadeout_tick = Event::bus()->m_events.tick.listen([this] { drain_expired_fadeouts(); });
    }
#endif
}

CAnimationCloseRenderer::~CAnimationCloseRenderer() {
#ifdef HYPRIMATE_DIAGNOSTICS
    m_fadeout_tick.reset();
    drain_expired_fadeouts();
    m_fadeout_receipts.clear();
#endif
    unhook();
}
#ifdef HYPRIMATE_DIAGNOSTICS
void CAnimationCloseRenderer::drain_expired_fadeouts() {
    std::erase_if(m_fadeout_receipts, [](FadeoutReceipt &receipt) {
        if (!receipt.fadeout_expired && receipt.native.expired()) {
            std::fprintf(stderr, "[hyprimate] native fadeout expired owner=%llu fadeout=%llu address=%p\n",
                static_cast<unsigned long long>(receipt.owner),
                static_cast<unsigned long long>(receipt.fadeout), receipt.address);
            receipt.fadeout_expired = true;
        }
        if (!receipt.owner_expired && receipt.window.expired()) {
            std::fprintf(stderr, "[hyprimate] native close owner expired owner=%llu fadeout=%llu address=%p\n",
                static_cast<unsigned long long>(receipt.owner),
                static_cast<unsigned long long>(receipt.fadeout), receipt.owner_address);
            receipt.owner_expired = true;
        }
        return receipt.fadeout_expired && receipt.owner_expired;
    });
}
#endif



void CAnimationCloseRenderer::prune_records() {
    const auto CALLBACK = callback_ticket();
    const auto MODEL = m_animations.callback_ticket();
    // Copy before native_finished: it can end an animation and synchronously reenter us.
    // Newly appended records belong to a later prune, not this invocation.
    std::optional<std::uint64_t> before;
    for (;;) {
        std::optional<Record> selected;
        for (const auto &record : m_records) {
            if ((!before || record.fadeout < *before) &&
                (!selected || record.fadeout > selected->fadeout)) {
                selected = record;
            }
        }
        if (!selected) {
            return;
        }
        const auto RECORD = *selected;
        before = RECORD.fadeout;  // Port IDs are monotonic; growth cannot enter this prune.
        const auto NATIVE = RECORD.native.lock();
        if (RECORD.binding_renderer.valid() && RECORD.binding_model.valid()) {
            continue;
        }
        if (!NATIVE || NATIVE->done()) {
            m_animations.native_finished(RECORD.fadeout);
            if (!CALLBACK.valid() || !MODEL.valid()) {
                return;
            }
        }
        if (!m_animations.dying_view_for(RECORD.fadeout) &&
            !m_animations.suppresses(RECORD.fadeout)) {
            std::erase_if(
                m_records, [&](const Record &value) { return value.fadeout == RECORD.fadeout; });
        }
    }
}

std::optional<hyprimate::animation::Handle> CAnimationCloseRenderer::pending_for(
    const PHLWINDOW &window) const {
    return window ? m_animations.pending_for(m_port.identity(PHLWINDOWREF{window})) : std::nullopt;
}

void CAnimationCloseRenderer::begin_monitor_frame(const PHLMONITOR &monitor, Render::CRenderContext &ctx) {
    if (!physical_monitor(ctx, monitor)) { return; }
    for (auto &record : m_records) {
        if (record.monitor.lock() != monitor) { continue; }
        const auto VIEW = m_animations.dying_view_for(record.fadeout);
        record.awaiting_physical_queue = VIEW && VIEW->public_close_only &&
            (!VIEW->owner_pending || (VIEW->bridge && bridge_physical_monitor(ctx, monitor)));
    }
}

void CAnimationCloseRenderer::finish_monitor_frame(const PHLMONITOR &monitor, Render::CRenderContext &ctx) {
    if (!physical_monitor(ctx, monitor)) { return; }
    const auto CALLBACK = callback_ticket();
    const auto MODEL = m_animations.callback_ticket();
    while (CALLBACK.valid() && MODEL.valid()) {
        const auto FOUND = std::ranges::find_if(m_records, [&](const Record &record) {
            return record.awaiting_physical_queue && record.monitor.lock() == monitor;
        });
        if (FOUND == m_records.end()) { return; }
        FOUND->awaiting_physical_queue = false;
        const auto VIEW = m_animations.dying_view_for(FOUND->fadeout);
        // A deliberate workspace fallback is not a failed physical submission.
        if (hyprimate::animation::missing_public_close_plane_failed(VIEW && VIEW->public_close_only,
                !ctx.m_data.finalDamage.empty(),
                m_animations.allows_draw(CHyprAnimationCanvas{ctx, m_port.canvas_resources()}))) {
            m_animations.interrupt_public_close(VIEW->handle);
        }
    }
}

bool CAnimationCloseRenderer::has_record_for(
    const PHLMONITOR &monitor, Desktop::eFadeoutPlane plane, const PHLWORKSPACE &workspace) const {
    // Lookup returns a value without touching shared view scratch or allocating.
    return std::ranges::any_of(m_records, [&](const Record &record) {
        const auto VIEW = m_animations.dying_view_for(record.fadeout);
        if (!VIEW && !m_animations.suppresses(record.fadeout)) {
            return false;
        }
        // Native weak workspaces that expire are global in the host's current scene scope.
        const auto NATIVE = record.native.lock();
        if (NATIVE && !NATIVE->done()) {
            const auto WORKSPACE = NATIVE->workspace().lock();
            return NATIVE->monitor().lock() == monitor &&
                   Render::sceneFadeoutPlane(Render::eSceneMode::MONITOR,
                       NATIVE->plane(),
                       NATIVE->source().pinned) == plane &&
                   (!WORKSPACE || WORKSPACE == workspace);
        }
        // Retained pixels keep their original workspace authorization; expiration is not global.
        const auto WORKSPACE = record.workspace.lock();
        return VIEW && VIEW->ownership == hyprimate::animation::CloseStart::Owned &&
               record.monitor.lock() == monitor && record.plane == plane &&
               (!record.workspace_bound || (WORKSPACE && WORKSPACE == workspace));
    });
}

void CAnimationCloseRenderer::render_batch(Render::CRenderContext &ctx,
    const PHLMONITOR &monitor,
    Desktop::eFadeoutPlane plane,
    const PHLWORKSPACE &workspace) {
    using namespace hyprimate::animation;
    if (!monitor) {
        return;
    }
    if (WorkspaceCaptureScope::for_context(ctx) == nullptr) {
        const auto CALLBACK = callback_ticket();
        try {
            prune_records();
        } catch (const std::bad_alloc &) {
            // Housekeeping is optional: collection and submission recheck live ownership.
        }
        if (!CALLBACK.valid()) {
            return;
        }
    }
    const auto CALLBACK = callback_ticket();
    const auto MODEL = m_animations.callback_ticket();
    draw_close_batch<BatchItem>(
        [&](auto &&emit) {
            if (CALLBACK.valid() && MODEL.valid()) {
                collect_batch(ctx, monitor, plane, workspace, emit);
            }
        },
        [&](const BatchItem &item) {
            if (!CALLBACK.valid() || !MODEL.valid()) {
                return;
            }
            try {
                draw_item(ctx, monitor, item);
            } catch (const std::bad_alloc &) {
                // Persistent allocation failure or an ambiguous host handoff is local to
                // this item. Never replay it or abandon the remaining guarded siblings.
            }
        });
}

template <class Emit>
void CAnimationCloseRenderer::collect_batch(Render::CRenderContext &ctx,
    const PHLMONITOR &monitor,
    Desktop::eFadeoutPlane plane,
    const PHLWORKSPACE &workspace,
    Emit &&emit) {
    using namespace hyprimate::animation;
    const auto MATCHES = [&](const Record &record) {
        const auto WORKSPACE = record.workspace.lock();
        return record.monitor.lock() == monitor && record.plane == plane &&
               (!record.workspace_bound || (WORKSPACE && WORKSPACE == workspace));
    };
    for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
        if (!fadeout || fadeout->monitor().lock() != monitor) {
            continue;
        }
        const auto SOURCE = fadeout->source();
        if (!ctx.shouldRenderContent(SOURCE.noScreenShare) ||
            Render::sceneFadeoutPlane(
                Render::eSceneMode::MONITOR, fadeout->plane(), SOURCE.pinned) != plane) {
            continue;
        }
        const auto NATIVE_WORKSPACE = fadeout->workspace().lock();
        if (NATIVE_WORKSPACE && NATIVE_WORKSPACE != workspace) {
            continue;
        }
        const auto FADEOUT_ID = m_port.fadeout_identity(fadeout);
        const auto FOUND = std::ranges::find(m_records, FADEOUT_ID, &Record::fadeout);
        const bool ASSOCIATED = FADEOUT_ID != 0 && FOUND != m_records.end() && MATCHES(*FOUND);
        const bool SUPPRESSED = FADEOUT_ID != 0 && m_animations.suppresses(FADEOUT_ID);
        if (fadeout->done()) {
            continue;
        }
        emit(BatchItem{.fadeout = fadeout,
            .fadeout_id = ASSOCIATED ? FADEOUT_ID : 0,
            .view = ASSOCIATED ? m_animations.dying_view_for(FADEOUT_ID) : std::nullopt,
            .suppressed = SUPPRESSED,
            .workspace = workspace,
            .plane = plane,
            .key = {.z_index = fadeout->zIndex(),
                .retained = false,
                .identity = reinterpret_cast<std::uintptr_t>(fadeout.get())}});
    }
    for (const auto &record : m_records) {
        const auto VIEW = m_animations.dying_view_for(record.fadeout);
        if (!VIEW || VIEW->ownership != CloseStart::Owned || !MATCHES(record) ||
            !ctx.shouldRenderContent(record.no_screen_share)) {
            continue;
        }
        const auto NATIVE = record.native.lock();
        if (NATIVE && !NATIVE->done()) {
            continue;
        }
        emit(BatchItem{.fadeout = nullptr,
            .fadeout_id = record.fadeout,
            .view = VIEW,
            .suppressed = m_animations.suppresses(record.fadeout),
            .workspace = workspace,
            .plane = plane,
            .key = {.z_index = record.z_index, .retained = true, .identity = record.fadeout}});
    }
}

void CAnimationCloseRenderer::draw_item(
    Render::CRenderContext &ctx, const PHLMONITOR &monitor, const BatchItem &item) {
    using namespace hyprimate::animation;
    CNativeFadeoutPass native{ctx, monitor};
    // Re-query by identity: a preceding sibling may have removed this association.
    const auto FOUND = m_animations.dying_view_for(item.fadeout_id);
    CloseRenderGuard guard{.renderer = callback_ticket(),
        .model = m_animations.callback_ticket(),
        .animations = &m_animations,
        .port = &m_port,
        .native = item.fadeout,
        .monitor = monitor,
        .workspace = item.workspace,
        .plane = item.plane,
        .fadeout = item.fadeout_id,
        .handle = FOUND ? std::optional{FOUND->handle} : std::nullopt,
        .no_screen_share = FOUND && FOUND->no_screen_share,
        .public_close_only = FOUND && FOUND->public_close_only};
    // Do not turn a stale owned item into native content after association removal.
    if (item.view && (!FOUND || FOUND->handle != item.view->handle)) {
        return;
    }
    const auto SUBMIT = [&](UP<IPassElement> content) {
        Render::IHyprRenderer::addPassElement(ctx, std::move(content));
    };
    const CHyprAnimationCanvas canvas{ctx, m_port.canvas_resources()};
    const auto queue_centered_native = [&] {
        if (!FOUND || !FOUND->retained_close_recenter || !item.fadeout ||
            (FOUND->retained_close_presented && !physical_monitor(ctx, monitor))) return;
        const auto framebuffer = item.fadeout->framebuffer(Render::eSceneMode::MONITOR);
        if (!framebuffer || !framebuffer->getTexture()) return;
        auto native_guard = guard;
        native_guard.handle.reset();
        native_guard.public_close_only = false;
        native_guard.pose.reset();
        native_guard.bridge.reset();
        native_guard.snapshot.reset();
        native_guard.centered_close = false;
        const auto effects = item.fadeout->effects();
        if (effects.preBlur || effects.dimAroundAlpha > 0.F) native.draw_backdrop(effects, native_guard);
        SUBMIT(native.prepare_texture(*item.fadeout, framebuffer->getTexture(), effects, native_guard));
    };
    if (FOUND && FOUND->owner_pending) {
        if (!FOUND->bridge) {
            // Keep the certified flat snapshot visible until a fresh worker Close publishes.
            if (!FOUND->public_close_only || !item.fadeout || !bridge_physical_monitor(ctx, monitor) ||
                !m_animations.allows_draw(canvas)) return;
            const auto RECORD = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
            const auto IMAGE = m_port.fadeout_image(FOUND->handle);
            if (RECORD == m_records.end() || RECORD->producer.lock() != IMAGE ||
                RECORD->transform != static_cast<std::uint32_t>(monitor->m_transform) ||
                !usable_monitor_image(IMAGE, FOUND->image_size) || !IMAGE->getTexture()) {
                guard.physical_failure(ctx);
                return;
            }
            guard.snapshot = IMAGE;
            guard.snapshot_texture = IMAGE->getTexture()->m_texID;
            guard.snapshot_source = FOUND->source_device;
            guard.monitor_transform = RECORD->transform;
            bool queued = false;
            try {
                queued = submit_close([&] { return guard.valid(ctx); }, [&] {
                    return native.prepare_snapshot_hold(*item.fadeout, IMAGE->getTexture(), guard);
                }, [] {}, SUBMIT);
            } catch (const std::bad_alloc &) {
                guard.physical_failure(ctx);
                return;
            }
            if (!queued) guard.physical_failure(ctx);
            return;
        }
        // The bridge is a physical-only predecessor, never a replay or native fallback.
        if (!bridge_physical_monitor(ctx, monitor) || !m_animations.allows_draw(canvas)) return;
        const auto RECORD = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
        const auto IMAGE = m_port.fadeout_image(FOUND->handle);
        guard.bridge = FOUND->bridge;
        if (RECORD == m_records.end() || RECORD->producer.lock() != IMAGE ||
            RECORD->transform != static_cast<std::uint32_t>(monitor->m_transform) ||
            !item.fadeout || !usable_monitor_image(IMAGE, FOUND->image_size)) {
            guard.physical_failure(ctx);
            return;
        }
        guard.snapshot = IMAGE;
        guard.snapshot_texture = IMAGE->getTexture()->m_texID;
        guard.snapshot_source = FOUND->source_device;
        guard.monitor_transform = RECORD->transform;
        const auto bounds = detail::clip_output_bounds(guard.bridge->bounds_device, FOUND->image_size);
        const auto stable = detail::stable_canvas(guard.bridge->bounds_device, FOUND->image_size);
        if (!hyprimate::is_usable(bounds) || !hyprimate::is_usable(stable)) {
            // Same committed-terminal excuse as the staged pose: present
            // empty only through the receipt-gated bridge confirmation.
            // A finite, raster-safe pose wholly beyond the capture is
            // allowed; the committed gate is the physical presentation.
            if (!FOUND->committed || !detail::raster_safe(guard.bridge->bounds_device, 1) ||
                !guard.valid(ctx) ||
                !m_animations.confirm_close_bridge_presented(FOUND->handle, item.fadeout_id, *guard.bridge)) {
                guard.physical_failure(ctx);
                return;
            }
            const auto record = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
            if (record != m_records.end()) record->awaiting_physical_queue = false;
            return;
        }
        bool queued = false;
        try {
            queued = submit_close([&] { return guard.valid(ctx); }, [&] {
                return makeUnique<CWindowAnimationPass>(CWindowAnimationPass::SData{
                    .resources = &m_port.canvas_resources(), .animations = &m_animations,
                    .handle = FOUND->handle, .image = IMAGE,
                    .image_owner = m_port.visual_cache(FOUND->handle).fadeout_owner,
                    .source = guard.bridge->presentation, .output = bounds, .canvas_box = stable,
                    .image_origin = {}, .image_size = FOUND->image_size, .scale = FOUND->scale,
                    .window_rounding = FOUND->window_rounding,
                    .window_rounding_power = FOUND->window_rounding_power,
                    .alpha = 1.F, .frame = guard.bridge->frame, .monitor = FOUND->monitor,
                    .damage = native.damage(), .close_guard = guard});
            }, [] {}, SUBMIT);
        } catch (const std::bad_alloc &) {
            guard.physical_failure(ctx);
            return;
        }
        if (!queued) guard.physical_failure(ctx);
        if (queued && guard.renderer.valid() && guard.model.valid()) {
            const auto record = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
            if (record != m_records.end()) record->awaiting_physical_queue = false;
        }
        return;
    }
    if (!m_animations.allows_draw(canvas) && !item.fadeout) {
        return;  // A retained-only plugin close has no native fadeout to show.
    }
    if (!m_animations.allows_draw(canvas) && (item.view || item.suppressed)) {
        // The native fadeout remains owned by the compositor. Bypass plugin
        // suppression only during the switch, without changing the live close.
        guard.fadeout = m_port.fadeout_identity(item.fadeout);
        guard.public_close_only = false;
        guard.native_workspace_fallback = true;
        const auto FRAMEBUFFER = item.fadeout->framebuffer(Render::eSceneMode::MONITOR);
        if (FRAMEBUFFER && FRAMEBUFFER->getTexture()) {
            const auto EFFECTS = item.fadeout->effects();
            const bool QUEUED = submit_close([&] { return guard.valid(ctx, true); },
                [&] { return native.prepare_texture(*item.fadeout, FRAMEBUFFER->getTexture(), EFFECTS, guard); },
                [&] { native.draw_backdrop(EFFECTS, guard); },
                SUBMIT);
#ifdef HYPRIMATE_DIAGNOSTICS
            if (QUEUED && hyprimate::smoke_evidence::enabled() && physical_monitor(ctx, monitor))
                std::fprintf(stderr, "[hyprimate] smoke-evidence fallback fadeout=%llu handle=%u:%u reason=workspace\n",
                    static_cast<unsigned long long>(item.fadeout_id), guard.handle ? guard.handle->index : 0,
                    guard.handle ? guard.handle->generation : 0);
#endif
            if (QUEUED && guard.renderer.valid() && guard.model.valid() && physical_monitor(ctx, monitor)) {
                const auto record = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
                if (record != m_records.end()) { record->awaiting_physical_queue = false; }
            }
        }
        return;
    }
    if (FOUND) {
        const auto IMAGE = m_port.fadeout_image(FOUND->handle);
        const auto RECORD = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
        if ((FOUND->staged || FOUND->retained_close_recenter) &&
            (RECORD == m_records.end() || RECORD->producer.lock() != IMAGE ||
                RECORD->transform != static_cast<std::uint32_t>(monitor->m_transform))) {
            guard.physical_failure(ctx);
            queue_centered_native();
            return;
        }
        if (FOUND->staged) {
            guard.pose_is_owner = physical_monitor(ctx, monitor);
            guard.pose = guard.pose_is_owner ? FOUND->staged : FOUND->committed;
            if (!guard.pose) {
                queue_centered_native();
                return; // No committed pixels exist for read-only replay yet.
            }
            guard.snapshot = IMAGE;
            guard.snapshot_texture = IMAGE && IMAGE->getTexture() ? IMAGE->getTexture()->m_texID : 0;
            guard.snapshot_source = FOUND->source_device;
            guard.monitor_transform = RECORD->transform;
        }
        if (FOUND->retained_close_recenter && !FOUND->staged) {
            guard.snapshot = IMAGE;
            guard.snapshot_texture = IMAGE && IMAGE->getTexture() ? IMAGE->getTexture()->m_texID : 0;
            guard.snapshot_source = FOUND->source_device;
            guard.monitor_transform = RECORD->transform;
        }
        guard.centered_close = FOUND->retained_close_recenter;
        if (FOUND->retained_close_recenter && !physical_monitor(ctx, monitor) &&
            !FOUND->retained_close_presented) {
            queue_centered_native();
            return;
        }
        const auto draw_bounds = guard.pose ? guard.pose->bounds_device : FOUND->bounds_device;
        const auto bounds = FOUND->public_close_only ?
            detail::clip_output_bounds(draw_bounds, FOUND->image_size) : draw_bounds;
        if (FOUND->public_close_only && !usable_monitor_image(IMAGE, FOUND->image_size)) {
            guard.physical_failure(ctx);
            queue_centered_native();
            return;
        }
        if (FOUND->public_close_only && !hyprimate::is_usable(bounds)) {
            // A fully disappeared pose after a physical commit is presented
            // empty: the receipt still gates it (physical_presented fails
            // closed), no pass is queued for pixels outside the capture,
            // and capture/replay of the committed empty pose stays blank.
            // A finite, raster-safe pose wholly beyond the capture is
            // allowed; the committed gate is the physical presentation.
            if (!FOUND->committed || !detail::raster_safe(draw_bounds, 1)) {
                guard.physical_failure(ctx);
                queue_centered_native();
                return;
            }
            if (!guard.pose_is_owner) {
                return;
            }
            guard.physical_presented(ctx, true);
            const auto record = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
            if (record != m_records.end()) record->awaiting_physical_queue = false;
            return;
        }
        if (IMAGE && IMAGE->getTexture()) {
            const bool NATIVE_BLUR = FOUND->public_close_only && FOUND->native_close_blur;
            Desktop::SFadeoutRenderEffects EFFECTS;
            if (item.fadeout && !FOUND->public_close_only) {
                EFFECTS = item.fadeout->effects();
            } else if (item.fadeout && NATIVE_BLUR && !guard.pose) {
                // A plain package has no posed receipt; Hyprland keeps blurring the native rectangle.
                EFFECTS.preBlur = item.fadeout->effects().preBlur;
            } else if (item.fadeout && NATIVE_BLUR && guard.pose && guard.pose->pre_blur) {
                // Replay the blur parameters belonging to this exact candidate or
                // committed pose, not a newer native fadeout observation.
                const auto &blur = *guard.pose->pre_blur;
                EFFECTS.preBlur = Desktop::SFadeoutPreBlur{
                    .box = {blur.box.x, blur.box.y, blur.box.w, blur.box.h},
                    .round = blur.round, .roundingPower = blur.rounding_power,
                    .xray = blur.xray, .alpha = blur.alpha};
            }
            // A posed Close prepares color and coverage together in its guarded
            // pass. Only the explicit unwarped policy queues a native rectangle.
            const hyprimate::Box SNAPPED{.x = std::floor(bounds.x), .y = std::floor(bounds.y),
                .w = std::ceil(bounds.x + bounds.w) - std::floor(bounds.x),
                .h = std::ceil(bounds.y + bounds.h) - std::floor(bounds.y)};
            const hyprimate::Box STABLE = FOUND->public_close_only ?
                detail::stable_canvas(draw_bounds, FOUND->image_size) : hyprimate::Box{};
            const hyprimate::Box CANVAS = hyprimate::is_usable(STABLE) ? STABLE : SNAPPED;
            const bool QUEUED = submit_close([&] { return guard.valid(ctx); }, [&] {
                return makeUnique<CWindowAnimationPass>(CWindowAnimationPass::SData{
                    .resources = &m_port.canvas_resources(),
                    .animations = &m_animations,
                    .handle = FOUND->handle,
                    .image = IMAGE,
                    .image_owner = m_port.visual_cache(FOUND->handle).fadeout_owner,
                    .source = guard.pose ? guard.pose->presentation : FOUND->render_box,
                    .output = bounds,
                    .canvas_box = CANVAS,
                    .image_origin = {},
                    .image_size = FOUND->image_size,
                    .scale = FOUND->scale,
                    .window_rounding = FOUND->window_rounding,
                    .window_rounding_power = FOUND->window_rounding_power,
                    // Stock MONITOR capture already premultiplied these host alpha channels.
                    .alpha = FOUND->public_close_only ? 1.F : FOUND->alpha,
                    .monitor = FOUND->monitor,
                    .damage = native.damage(),
                    .posed_blur = FOUND->public_close_only && !NATIVE_BLUR &&
                        guard.pose && guard.pose->pre_blur.has_value(),
                    .close_guard = guard});
            }, [&] {
                if (!FOUND->public_close_only || NATIVE_BLUR) { native.draw_backdrop(EFFECTS, guard); }
            }, SUBMIT);
            if (FOUND->retained_close_recenter) {
                if (!QUEUED) guard.physical_failure(ctx);
                queue_centered_native();
            }
#ifdef HYPRIMATE_DIAGNOSTICS
            if (QUEUED && guard.renderer.valid() && guard.model.valid() &&
                physical_monitor(ctx, monitor) && liquid_timing_trace_enabled()) {
                const auto RECORD = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
                if (RECORD != m_records.end() && !RECORD->liquid_bench_close_reported) {
                    RECORD->liquid_bench_close_reported = true;
                    const auto PRESENTATION = guard.pose ? guard.pose->presentation : FOUND->render_box;
                    auto native_box = FOUND->render_box;
                    if (item.fadeout) {
                        const auto box = item.fadeout->renderBox();
                        native_box = {box.x, box.y, box.w, box.h};
                    }
                    std::fprintf(stderr,
                        "liquid-bench-close route=%s monitor=%llu fadeout=%llu revision=%llu scale=%.17g "
                        "source=%.17g,%.17g,%.17g,%.17g presentation=%.17g,%.17g,%.17g,%.17g "
                        "native_box=%.17g,%.17g,%.17g,%.17g\n",
                        FOUND->public_close_only ? "package" : "native",
                        static_cast<unsigned long long>(FOUND->monitor),
                        static_cast<unsigned long long>(item.fadeout_id),
                        static_cast<unsigned long long>(guard.pose ? guard.pose->revision : 0), FOUND->scale,
                        FOUND->source_device.x, FOUND->source_device.y, FOUND->source_device.w,
                        FOUND->source_device.h, PRESENTATION.x, PRESENTATION.y, PRESENTATION.w,
                        PRESENTATION.h, native_box.x, native_box.y, native_box.w, native_box.h);
                }
            }
#endif
            if (FOUND->public_close_only && QUEUED && guard.renderer.valid() && guard.model.valid() &&
                physical_monitor(ctx, monitor)) {
                const auto RECORD = std::ranges::find(m_records, item.fadeout_id, &Record::fadeout);
                if (RECORD != m_records.end()) {
                    RECORD->awaiting_physical_queue = false;
                    if (!RECORD->close_blur_reported && EFFECTS.preBlur.has_value()) {
                        RECORD->close_blur_reported = true;
                        LOG(Log::DEBUG, "[hyprimate] shader close blur queued: native_unwarped");
                    }
                }
            }
            return;
        }
    }
    if (item.suppressed || m_animations.suppresses(item.fadeout_id) || !item.fadeout) {
        return;
    }
    const auto FRAMEBUFFER = item.fadeout->framebuffer(Render::eSceneMode::MONITOR);
    if (!FRAMEBUFFER || !FRAMEBUFFER->getTexture()) {
        return;
    }
    const auto EFFECTS = item.fadeout->effects();
    guard.handle.reset();
#ifdef HYPRIMATE_DIAGNOSTICS
    const bool QUEUED =
#endif
    submit_close([&] { return guard.valid(ctx); },
        [&] {
            return native.prepare_texture(*item.fadeout, FRAMEBUFFER->getTexture(), EFFECTS, guard);
        },
        [&] { native.draw_backdrop(EFFECTS, guard); },
        SUBMIT);
#ifdef HYPRIMATE_DIAGNOSTICS
    if (QUEUED && hyprimate::smoke_evidence::enabled() && physical_monitor(ctx, monitor))
        std::fprintf(stderr, "[hyprimate] smoke-evidence fallback fadeout=%llu handle=0:0 reason=native\n",
            static_cast<unsigned long long>(m_port.fadeout_identity(item.fadeout)));
#endif
}
