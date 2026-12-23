#include <algorithm>
#include <cmath>
#include <new>
#include <ranges>
#include <drm_fourcc.h>

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/scene/SceneSelection.hpp>
#include <hyprland/src/render/Texture.hpp>
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
#include <hyprland/src/plugins/PluginSystem.hpp>
#endif

#include "AnimationCloseRenderer.hpp"
#include "AnimationCloseRendererPrivate.hpp"
#include "HyprWindowPort.hpp"
#include "StyleTypes.hpp"
#include "window/WindowAnimations.hpp"
#include "perf/SmokeEvidence.hpp"
#include "perf/LiveProfiler.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"

using namespace hyprimate::animation::close_detail;

namespace {
bool supports_snapshot(Render::IFramebuffer &snapshot) {
    const auto image = snapshot.getTexture();
    if (!image || !snapshot.isAllocated() || snapshot.getMirrorTexture() ||
        (snapshot.m_drmFormat != DRM_FORMAT_ABGR8888 && snapshot.m_drmFormat != DRM_FORMAT_ABGR16161616F) ||
        !image->m_texID || image->m_transform != HYPRUTILS_TRANSFORM_NORMAL ||
        image->m_type != Render::TEXTURE_RGBA || image->m_imageDescription.expired()) return false;
    const auto &value = image->m_imageDescription->value();
    using namespace NColorManagement;
    const bool srgb = value.primariesNameSet ? value.primariesNamed == CM_PRIMARIES_SRGB :
        value.primaries == getPrimaries(CM_PRIMARIES_SRGB);
    return srgb && !value.icc.present &&
        (value.transferFunction == CM_TRANSFER_FUNCTION_SRGB || value.transferFunction == CM_TRANSFER_FUNCTION_GAMMA22);
}
}

void CAnimationCloseRenderer::note_monitor_snapshot(
    const PHLWINDOW &window, const PHLMONITOR &monitor, Render::CRenderContext &ctx) {
    using namespace hyprimate::animation;
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
    // The capable host renders monitor snapshots with isolated scene resources,
    // which are read-only for effects. Recording their provenance does not mutate
    // those resources; the geometry pointer is checked again at fadeout creation.
    const bool blocked_read_only = ctx.readOnlyEffects() && !ctx.m_snapshotGeometry;
#else
    const bool blocked_read_only = ctx.readOnlyEffects();
#endif
    if (!ctx.active() || ctx.m_mode != Render::RENDER_MODE_FULL_FAKE || !ctx.m_renderingSnapshot ||
        ctx.m_renderingCapture || blocked_read_only || WorkspaceCaptureScope::for_context(ctx) ||
        WorkspaceCaptureScope::is_destination_live(ctx) || !monitor ||
        ctx.m_data.pMonitor.lock() != monitor || !ctx.m_data.outFB || !m_port.session_unlocked()) {
        return;
    }
    const auto PENDING = pending_for(window);
    if (!PENDING) { return; }
    const auto EXPECTED = m_animations.pending_public_close(*PENDING);
    if (!EXPECTED) { return; }
    std::erase_if(m_snapshots, [&](const Snapshot &receipt) {
        return receipt.pending == *PENDING || receipt.producer.expired() ||
            !m_animations.pending_public_close(receipt.pending);
    });
    if (EXPECTED->drawn_worker_close && m_port.mapped_blur_required(PHLWINDOWREF{window})) return;
    if (m_snapshots.size() >= 16) { return; }

    // Stock makeSnapshotFB renders the monitor presentation (not workspace-neutral
    // coordinates) to outFB. As with its close-event observation, keep facts only.
    const auto OBSERVED = m_port.observe(PHLWINDOWREF{window});
    const auto &place = EXPECTED->place;
    if (!OBSERVED || !OBSERVED->mapped || OBSERVED->no_screen_share || OBSERVED->fullscreen ||
        OBSERVED->monitor != m_port.monitor_identity(monitor) || OBSERVED->monitor != place.monitor ||
        OBSERVED->workspace != place.workspace || OBSERVED->pinned != place.pinned ||
        OBSERVED->scale != EXPECTED->scale || !same_box(OBSERVED->screen, place.screen) ||
        !same_box(OBSERVED->body, place.body) || !same_box(OBSERVED->capture, place.capture) ||
        OBSERVED->body.w < 5. || OBSERVED->body.h < 5.) { // renderWindow clamps the surface to 5x5.
        return;
    }
    const auto SOURCE = detail::source_device(*OBSERVED);
    const hyprimate::Vec2 EXTENT{monitor->m_transformedSize.x, monitor->m_transformedSize.y};
    if (!same_box(SOURCE, EXPECTED->source_device) ||
        !hyprimate::is_usable(detail::clip_output_bounds(SOURCE, EXTENT)) ||
        !same_extent(ctx.m_data.outFB->m_size, EXTENT)) {
        return;
    }
    m_snapshots.push_back({.pending = *PENDING, .producer = WP<Render::IFramebuffer>{ctx.m_data.outFB},
        .monitor = monitor, .screen = OBSERVED->screen, .extent = EXTENT,
        .transform = static_cast<std::uint32_t>(monitor->m_transform)
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        , .geometry = ctx.m_snapshotGeometry,
        .isolated = g_pPluginSystem && g_pPluginSystem->pluginCount() == 1 &&
            g_pPluginSystem->getPluginByHandle(m_handle) && ctx.m_snapshotGeometry
#endif
    });
}

void CAnimationCloseRenderer::on_fadeout_created(
    const PHLWINDOW &window, const SP<Desktop::CWindowFadeout> &created,
    hyprimate::animation::Handle pending
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
    , const Desktop::SWindowSnapshotGeometry &geometry
#endif
) {
    using namespace hyprimate::animation;
    if (!window || pending_for(window) != pending) {
        return;
    }
    const auto CALLBACK = callback_ticket();
    const auto MODEL = m_animations.callback_ticket();
    const auto WINDOW_ID = m_port.identity(PHLWINDOWREF{window});
    prune_records();
    if (!CALLBACK.valid() || !MODEL.valid() || pending_for(window) != pending) {
        return;
    }
    const auto FADEOUT = created ? m_port.register_fadeout(created) : 0;
#ifdef HYPRIMATE_DIAGNOSTICS
    if (FADEOUT && hyprimate::smoke_evidence::lifecycle_enabled() &&
        std::ranges::none_of(m_fadeout_receipts,
            [&](const FadeoutReceipt &receipt) { return receipt.fadeout == FADEOUT; })) {
        try {
            m_fadeout_receipts.push_back({.owner = WINDOW_ID, .fadeout = FADEOUT,
                .address = created.get(), .owner_address = window.get(),
                .native = WP<Desktop::IFadeout>{created}, .window = PHLWINDOWREF{window}});
            std::fprintf(stderr, "[hyprimate] native fadeout tracked owner=%llu fadeout=%llu address=%p owner_address=%p\n",
                static_cast<unsigned long long>(WINDOW_ID),
                static_cast<unsigned long long>(FADEOUT),
                static_cast<void *>(created.get()), static_cast<void *>(window.get()));
        } catch (const std::bad_alloc &) {
            // Diagnostic bookkeeping must not prevent the native association.
        }
    }
#endif
    auto facts =
        FADEOUT != 0 ? m_port.fadeout_facts(FADEOUT).value_or(FadeoutFacts{}) : FadeoutFacts{};
    facts.now = Clock::now();
    const auto FADEOUT_MONITOR = created ? created->monitor().lock() : PHLMONITOR{};
    facts.window_rounding = window->presentation().rounding() *
        (FADEOUT_MONITOR ? FADEOUT_MONITOR->m_scale : 1.0);
    facts.window_rounding_power = window->presentation().roundingPower();
    const auto IMAGE = created ? created->framebuffer(Render::eSceneMode::MONITOR) : nullptr;
    WP<Render::IFramebuffer> verified_producer;
    std::uint32_t verified_transform = 0;
    if (const auto EXPECTED = m_animations.pending_public_close(pending)) {
        const auto FOUND = std::ranges::find(m_snapshots, pending, &Snapshot::pending);
        const auto SNAPSHOT = FOUND == m_snapshots.end() ? std::optional<Snapshot>{} : std::optional{*FOUND};
        if (FOUND != m_snapshots.end()) { m_snapshots.erase(FOUND); }
        const auto MONITOR = created ? created->monitor().lock() : PHLMONITOR{};
        if (!SNAPSHOT || !MONITOR || SNAPSHOT->monitor.lock() != MONITOR ||
            !same_box(SNAPSHOT->screen, monitor_box(MONITOR)) ||
            SNAPSHOT->transform != static_cast<std::uint32_t>(MONITOR->m_transform) ||
            SNAPSHOT->transform != EXPECTED->place.output_transform ||
            !same_extent(MONITOR->m_transformedSize, SNAPSHOT->extent) ||
            SNAPSHOT->producer.lock() != IMAGE || !usable_monitor_image(IMAGE, SNAPSHOT->extent) ||
            !supports_snapshot(*IMAGE) ||
            !m_port.session_unlocked() || facts.no_screen_share || facts.workspace != EXPECTED->place.workspace ||
            created->source().type != Desktop::eFadeoutSource::WINDOW ||
            !supported_close_effects(created->effects())) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (hyprimate::smoke_evidence::enabled())
                std::fprintf(stderr, "[hyprimate] close association rejected snapshot=%d monitor=%d image=%d\n",
                    SNAPSHOT.has_value(), static_cast<bool>(MONITOR), static_cast<bool>(IMAGE));
#endif
            LOG(Log::WARN, "[hyprimate] shader close snapshot association denied");
            m_animations.interrupt_public_close(pending);
            return;
        }
        verified_producer = SNAPSHOT->producer;
        verified_transform = SNAPSHOT->transform;
        facts.continuation_owner = m_port.associate_continuation_fadeout(
            FADEOUT, pending, WINDOW_ID, EXPECTED->place, IMAGE);
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        // The capable host clears a monitor-sized target and reports its final
        // composition paint extent. Its snapshot may otherwise contain sampled
        // desktop backdrop from another plugin; until the host certifies that
        // provenance, grant exterior transparency only with no other plugin.
        const auto &place = EXPECTED->place;
        const hyprimate::Box anchor{place.body.x - place.screen.x, place.body.y - place.screen.y,
            place.body.w, place.body.h};
        const hyprimate::Box observed_anchor{geometry.anchor.x, geometry.anchor.y, geometry.anchor.w, geometry.anchor.h};
        const hyprimate::Box paint{geometry.paint.x, geometry.paint.y, geometry.paint.w, geometry.paint.h};
        const auto native_paint = created->paintBox();
        const hyprimate::Box native_bounds{native_paint.x, native_paint.y, native_paint.w, native_paint.h};
        if (SNAPSHOT->isolated && SNAPSHOT->geometry == &geometry &&
            g_pPluginSystem && g_pPluginSystem->pluginCount() == 1 &&
            g_pPluginSystem->getPluginByHandle(m_handle) && same_box(anchor, observed_anchor) &&
            same_box(paint, native_bounds) && hyprimate::is_usable(paint)) {
            facts.snapshot_paint = m_port.certify_snapshot_paint(FADEOUT, IMAGE,
                CloseSnapshotPaint{EXPECTED->source_device,
                    {paint.x * EXPECTED->scale, paint.y * EXPECTED->scale,
                        paint.w * EXPECTED->scale, paint.h * EXPECTED->scale}},
                native_bounds, facts);
        }
#endif
        if (EXPECTED->window_lifecycle && EXPECTED->recenter_close && !facts.snapshot_paint) {
            auto presentation = EXPECTED->source_device;
            presentation.x = facts.native_box.x + (facts.native_box.w - presentation.w) / 2;
            presentation.y = facts.native_box.y + (facts.native_box.h - presentation.h) / 2;
            if (!close_sampling_interior(EXPECTED->source_device, presentation)) {
                LOG(Log::WARN, "[hyprimate] shader close declined: recentered snapshot exterior is not certified; "
                    "leaving normal compositor presentation");
            }
        }
    }
    // Publish before binding can suppress native drawing or call back into this renderer.
    // No vector reference or iterator survives bind_fadeout; nested creation may grow it.
    const bool INSERTED = created && FADEOUT != 0 &&
                          std::ranges::none_of(m_records,
                              [&](const Record &record) { return record.fadeout == FADEOUT; });
    if (INSERTED) {
        const SP<Desktop::IFadeout> BASE = created;
        const auto WORKSPACE = created->workspace();
        m_records.push_back(Record{.fadeout = FADEOUT,
            .monitor = created->monitor(),
            .native = WP<Desktop::IFadeout>{BASE},
            .workspace = WORKSPACE,
            .workspace_bound = static_cast<bool>(WORKSPACE.lock()),
            .plane = Render::sceneFadeoutPlane(
                Render::eSceneMode::MONITOR, created->plane(), created->source().pinned),
            .z_index = created->zIndex(),
            .no_screen_share = created->source().noScreenShare,
            .producer = verified_producer,
            .transform = verified_transform,
            .binding_renderer = CALLBACK,
            .binding_model = MODEL});
    }
    const auto FINISH_BINDING = [&] {
        if (!INSERTED || !CALLBACK.valid() || !MODEL.valid()) {
            return;
        }
        const auto FOUND = std::ranges::find(m_records, FADEOUT, &Record::fadeout);
        if (FOUND == m_records.end()) {
            return;
        }
        FOUND->binding_renderer = {};
        FOUND->binding_model = {};
        // A failed association must not make this plane eligible or leak its provisional record.
        if (!m_animations.dying_view_for(FADEOUT) && !m_animations.suppresses(FADEOUT)) {
            m_records.erase(FOUND);
        }
    };
    try {
        const hyprimate::perf::OutsideOutputScope acquisition{facts.monitor, "close-bind"};
        m_animations.bind_fadeout(WINDOW_ID, facts, IMAGE);
    } catch (...) {
        FINISH_BINDING();
        throw;
    }
    FINISH_BINDING();
}
