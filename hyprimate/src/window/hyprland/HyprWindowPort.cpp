#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include <aquamarine/output/Output.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/types/Geometric.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/layout/LayoutManager.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/managers/input/UnifiedWorkspaceSwipeGesture.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/render/WindowRenderPresentation.hpp>
#include <hyprland/src/render/scene/SceneSelection.hpp>
#include <hyprland/src/render/transformer/TransformerList.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>

#include "AnimationTransformer.hpp"
#include "AnimationCloseRendererPrivate.hpp"
#include "HyprContinuationBinding.hpp"
#include "HyprWindowPort.hpp"
#include "StyleTypes.hpp"
#include "WindowAnimationPass.hpp"
#include "gl/NativeResource.hpp"
#include "window/WindowAnimations.hpp"
#include "window/bubble/BubbleWallpaper.hpp"
#include "workspace/WorkspaceCapturePolicy.hpp"
#include "HyprWindowPortGeometry.hpp"

using namespace hyprimate::animation;
using namespace hyprimate::window_port_detail;
namespace {
    hyprimate::Box box_of(const CBox &box) {
        return {.x = box.x, .y = box.y, .w = box.w, .h = box.h};
    }
}  // namespace

void CHyprWindowPort::bind(HyprWindowAnimations &module) {
    m_module = &module;
    m_privacy_rules = Event::bus()->m_events.window.updateRules.listen([this](PHLWINDOW window) {
        if (!window) return;
        for (const auto &owner : m_privacy_owners) {
            if (owner->window.lock() != window || owner->revoked || !window->m_ruleApplicator ||
                !window->m_ruleApplicator->noScreenShare().valueOrDefault()) continue;
            owner->revoked = true;
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] owner privacy revoked owner=%llu reason=rule\n",
                static_cast<unsigned long long>(owner->id));
#endif
            revoke_continuation(owner->handle);
            if (m_module) m_module->interrupt_public_close(owner->handle);
        }
    });
}
void CHyprWindowPort::bind_continuation(IHyprContinuationBinding *output) noexcept {
    m_continuation = output;
}
hyprimate::shader::ContinuationHost *CHyprWindowPort::continuation_host() const noexcept {
    return m_continuation && m_continuation->installed() ? m_continuation : nullptr;
}
IHyprContinuationBinding *CHyprWindowPort::continuation_binding() const noexcept {
    return m_continuation && m_continuation->installed() ? m_continuation : nullptr;
}
std::optional<FrameStamp> CHyprWindowPort::continuation_stamp(MonitorId monitor) const noexcept {
    return m_continuation ? m_continuation->last_stamp(monitor) : std::nullopt;
}
void CHyprWindowPort::interrupt_continuation(Handle handle) noexcept {
    if (m_continuation) m_continuation->interrupt_handle(handle);
}
void CHyprWindowPort::revoke_continuation(Handle handle) noexcept {
    if (m_continuation) m_continuation->revoke_handle(handle);
}
void CHyprWindowPort::approve_continuation_observation(Handle handle, const Observation &observation,
    const FrameStamp &stamp, const ContinuationObservationGeometry &geometry) {
    if (m_continuation) m_continuation->approve_observation(handle, observation, stamp, geometry);
}
void CHyprWindowPort::approve_continuation_close_observation(Handle handle, const FadeoutFacts &facts,
    const FrameStamp &stamp, const ContinuationObservationGeometry &geometry) {
    if (m_continuation) m_continuation->approve_close_observation(handle, facts, stamp, geometry);
}
void CHyprWindowPort::stage_continuation_owner(Handle handle, const WindowRef &window, Render::CRenderContext &ctx) {
    if (m_continuation) m_continuation->stage_owner(handle, window, ctx);
}
void CHyprWindowPort::continuation_owner_drew(Handle handle, const WindowRef &window, Render::CRenderContext &ctx) {
    if (m_continuation) m_continuation->owner_live_draw(handle, window, ctx);
}
bool CHyprWindowPort::track_owner_privacy(WindowId id, Handle handle) {
    for (const auto &owner : m_privacy_owners)
        if (owner->id == id && owner->handle == handle) return !owner->revoked;
    for (const auto &item : m_windows) {
        if (item.id != id) continue;
        const auto window = item.object.lock();
        if (!window || !window->m_ruleApplicator || !session_unlocked() ||
            window->m_ruleApplicator->noScreenShare().valueOrDefault()) return false;
        auto owner = std::make_unique<PrivacyOwner>();
        owner->id = id;
        owner->handle = handle;
        owner->window = item.object;
        auto *state = owner.get();
        auto *raw = window.get();
        owner->destroy = window->m_events.destroy.listen([this, state, raw] {
            state->destroy_serial = ++m_next_destroy_serial;
            state->final_unprotected = session_unlocked() && raw->m_ruleApplicator &&
                !raw->m_ruleApplicator->noScreenShare().valueOrDefault() && !state->revoked;
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] owner privacy final owner=%llu protected=%u\n",
                static_cast<unsigned long long>(state->id), unsigned(!state->final_unprotected));
#endif
            if (!state->final_unprotected) {
                state->revoked = true;
#ifdef HYPRIMATE_DIAGNOSTICS
                std::fprintf(stderr, "[hyprimate] owner privacy revoked owner=%llu reason=destroy_protected\n",
                    static_cast<unsigned long long>(state->id));
#endif
                revoke_continuation(state->handle);
                if (m_module) m_module->interrupt_public_close(state->handle);
            }
        });
        m_privacy_owners.push_back(std::move(owner));
        return true;
    }
    return false;
}
OwnerPrivacy CHyprWindowPort::owner_privacy(WindowId id) const noexcept {
    for (auto it = m_privacy_owners.rbegin(); it != m_privacy_owners.rend(); ++it) {
        const auto &owner = *it;
        if (owner->id != id) continue;
        if (owner->destroy_serial)
            return {OwnerPrivacyState::Destroyed, !owner->final_unprotected || owner->revoked, owner->destroy_serial};
        if (const auto window = owner->window.lock())
            return {OwnerPrivacyState::Live, owner->revoked || !window->m_ruleApplicator ||
                window->m_ruleApplicator->noScreenShare().valueOrDefault(), 0};
        return {};
    }
    return {};
}
std::optional<FadeoutFacts> CHyprWindowPort::continuation_close_facts(std::uint64_t fadeout) const {
    if (!m_module || !session_unlocked()) return std::nullopt;
    auto owned = m_module->continuation_close_facts(fadeout);
    if (!owned) return std::nullopt;
    if (!owned->continuation_owner || !owned->alive || !owned->image_available) return owned;
    const auto privacy = owner_privacy(owned->continuation_owner->window);
    if (privacy.state == OwnerPrivacyState::Unknown || privacy.protected_owner) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] owner privacy revoked owner=%llu reason=%s\n",
            static_cast<unsigned long long>(owned->continuation_owner->window),
            privacy.state == OwnerPrivacyState::Unknown ? "unknown" :
            privacy.state == OwnerPrivacyState::Destroyed ? "destroy_protected" : "rule");
#endif
        return std::nullopt;
    }
    // An owned close draws Hyprimate's retained snapshot at the recorded geometry; the native
    // fadeout's animated render box is not the observation reference. Its privacy snapshot still is.
    if (const auto native = fadeout_facts(fadeout); native && native->no_screen_share) owned->no_screen_share = true;
    return owned;
}
std::optional<ContinuationCloseIdentity> CHyprWindowPort::associate_continuation_fadeout(
    std::uint64_t fadeout, Handle handle, WindowId window, const Place &place, const RetainedImage &image) {
    if (!m_continuation || !session_unlocked() || !fadeout || !window || !image) return std::nullopt;
    auto found = std::ranges::find_if(m_fadeouts, [fadeout](const auto &item) { return item.id == fadeout; });
    if (found == m_fadeouts.end()) return std::nullopt;
    const auto native = found->object.lock();
    const auto output = monitor_facts(place.monitor);
    if (!native || native->done() || native->source().noScreenShare || !output ||
        monitor_identity(native->monitor().lock()) != place.monitor ||
        native->framebuffer(Render::eSceneMode::MONITOR) != image ||
        native->source().pinned != place.pinned ||
        (native->workspace() && workspace_identity(native->workspace().lock()) != place.workspace)) return std::nullopt;
    ScopeKey scope{};
    if (place.pinned) scope = {ScopeKind::Pinned, 0};
    else if (place.workspace && place.workspace == output->special_workspace) scope = {ScopeKind::Special, place.workspace};
    else if (place.workspace && place.workspace == output->workspace) scope = {ScopeKind::Regular, place.workspace};
    else return std::nullopt;
    const auto owner = m_continuation->close_identity(handle, window, scope);
    if (!owner || (found->continuation_owner && *found->continuation_owner != *owner) ||
        !track_owner_privacy(window, handle)) return std::nullopt;
    found->continuation_image = WP<Render::IFramebuffer>{image};
    found->continuation_owner = *owner;
    return owner;
}
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
std::optional<CloseSnapshotPaint> CHyprWindowPort::certify_snapshot_paint(std::uint64_t fadeout,
    const RetainedImage &image, const CloseSnapshotPaint &proof, const hyprimate::Box &native_paint,
    const FadeoutFacts &facts) {
    const auto found = std::ranges::find(m_fadeouts, fadeout, &FadeoutIdentity::id);
    if (found == m_fadeouts.end()) return std::nullopt;
    const auto native = found->object.lock();
    const auto monitor = native ? native->monitor().lock() : nullptr;
    const auto texture = image ? image->getTexture() : nullptr;
    if (!monitor || !texture || !texture->m_texID || !facts.alive || facts.no_screen_share ||
        native->framebuffer(Render::eSceneMode::MONITOR) != image) return std::nullopt;

    found->snapshot_paint = SnapshotPaint{.proof = proof, .image = image, .texture = texture,
        .native_paint = native_paint, .screen = box_of(monitor->logicalBox()),
        .extent = facts.image_size, .monitor = facts.monitor, .workspace = facts.workspace,
        .scale = facts.scale, .texture_name = texture->m_texID,
        .transform = static_cast<std::uint32_t>(monitor->m_transform), .pinned = native->source().pinned};
    return proof;
}
#endif

void CHyprWindowPort::update_workspace_switch(const PHLMONITOR &monitor, bool plugin_turn) {
    if (!monitor) {
        return;
    }
    const bool GESTURE = g_pUnifiedWorkspaceSwipe && g_pUnifiedWorkspaceSwipe->isGestureInProgress();
    bool active = plugin_turn;
    for (const auto &workspace : State::Workspace::state()->workspaces()) {
        if (workspace->m_monitor.lock() != monitor) {
            continue;
        }
        const auto &offset = workspace->m_renderOffset;
        const auto &alpha = workspace->m_alpha;
        const bool PARTICIPATING = GESTURE && (workspace->visible() || workspace->m_forceRendering);
        const bool DISPLACED = PARTICIPATING &&
            ((offset && offset->value() != Vector2D{}) || (alpha && alpha->value() != 1.F));
        if (hyprimate::workspace::native_workspace_switch(offset && offset->isBeingAnimated(),
                alpha && alpha->isBeingAnimated(), GESTURE, PARTICIPATING, DISPLACED)) {
            active = true;
            break;
        }
    }
    auto &states = m_canvas_resources.workspace_switches;
    for (auto &state : states) {
        if (state.monitor.lock() == monitor) {
            state.active = active;
            return;
        }
    }
    states.push_back({.monitor = monitor, .active = active});
}

bool CHyprWindowPort::workspace_switch(MonitorId monitor) const {
    const auto output = monitor_for(monitor);
    for (const auto &state : m_canvas_resources.workspace_switches) {
        if (output && state.monitor.lock() == output) {
            return state.active;
        }
    }
    return false;
}

void CHyprWindowPort::forget_workspace_switch(const PHLMONITOR &monitor) {
    std::erase_if(m_canvas_resources.workspace_switches,
        [&](const auto &state) { return state.monitor.expired() || state.monitor.lock() == monitor; });
}

std::optional<Observation> CHyprWindowPort::observe(const WindowRef &ref) const {
    // Hyprutils weak locking retains the control block; the analyzer cannot model its counters.
    const auto WINDOW = ref.lock();  // NOLINT(clang-analyzer-cplusplus.NewDelete)
    if (!WINDOW || !WINDOW->m_ruleApplicator) {
        return std::nullopt;
    }
    const auto MONITOR = WINDOW->m_monitor.lock();
    if (!MONITOR) {
        return std::nullopt;
    }
    const auto WORKSPACE = WINDOW->m_workspace;
    const auto PRESENTATION = Render::resolveWindowSnapshotPresentation(
        WINDOW->presentation().renderPresentation(Render::eSceneMode::MONITOR));
    const auto &drag = g_layoutManager->dragController();
    const auto TARGET = drag->target();
    Observation result;
    result.window = identity(ref);
    result.monitor = monitor_identity(MONITOR);
    result.workspace = workspace_identity(WORKSPACE);
    result.body = box_of(WINDOW->geometricBox(Desktop::View::IGeometric::GEOMETRIC_CURRENT));
    result.capture = box_of(WINDOW->getFullWindowBoundingBox());
    result.goal_body = box_of(WINDOW->geometricBox(Desktop::View::IGeometric::GEOMETRIC_GOAL));
    result.screen = box_of(MONITOR->logicalBox());
    result.work_area = box_of(MONITOR->logicalBoxMinusReserved());
    result.workspace_offset = vec_of(PRESENTATION.workspaceOffset);
    result.floating_offset = vec_of(PRESENTATION.floatingOffset);
    result.scale = MONITOR->m_scale;
    result.window_rounding = WINDOW->presentation().rounding() * MONITOR->m_scale;
    result.window_rounding_power = WINDOW->presentation().roundingPower();
    result.output_transform = static_cast<std::uint32_t>(MONITOR->m_transform);
    result.mapped = WINDOW->mapped();
    result.fullscreen = Fullscreen::controller()->isFullscreen(WINDOW);
    result.hidden = WINDOW->isHidden();
    result.floating = WINDOW->isFloating();
    result.animating_in = WINDOW->presentation().animatingIn();
    result.layout_animated = WINDOW->positionAnimation()->isBeingAnimated() ||
                             WINDOW->sizeAnimation()->isBeingAnimated();
    if (TARGET && TARGET->window() == WINDOW) {
        const auto mode = drag->mode();
        result.held = mode == MBIND_MOVE;
        result.resize_held = mode == MBIND_RESIZE || mode == MBIND_RESIZE_FORCE_RATIO ||
                             mode == MBIND_RESIZE_BLOCK_RATIO;
    }
    result.workspace_visible = !WORKSPACE || WORKSPACE->visible();
    result.workspace_moving = PRESENTATION.workspaceOffsetAnimating;
    result.pinned = static_cast<bool>(WINDOW->m_state & Desktop::View::WINDOW_STATE_PINNED);
    result.no_screen_share = WINDOW->m_ruleApplicator->noScreenShare().valueOrDefault();
    return result;
}
bool CHyprWindowPort::mapped_blur_required(const WindowRef &ref) {
    const auto WINDOW = ref.lock();
    return !WINDOW || !WINDOW->mapped() || !WINDOW->m_ruleApplicator || !WINDOW->wlSurface() ||
           WINDOW->shouldBlur(WINDOW->presentation().renderPresentation(Render::eSceneMode::MONITOR));
}
bool CHyprWindowPort::session_unlocked() {
    return g_pSessionLockManager && !g_pSessionLockManager->isSessionLocked();
}
bool CHyprWindowPort::tail_source_allowed(
    const WindowRef &ref, WindowId expected, bool capture) const {
    const auto WINDOW = ref.lock();
    if (!session_unlocked() || !WINDOW || !WINDOW->mapped() || !WINDOW->m_ruleApplicator ||
        (capture && WINDOW->m_ruleApplicator->noScreenShare().valueOrDefault())) {
        return false;
    }
    return std::any_of(m_windows.begin(), m_windows.end(), [&](const auto &item) {
        return item.id == expected && item.object.lock() == WINDOW;
    });
}
Neighbourhood CHyprWindowPort::neighbourhood(const WindowRef &ref) {
    m_neighbours.clear();
    m_obstacles.clear();
    const auto WINDOW = ref.lock();
    if (!WINDOW) {
        return {};
    }
    bool alone = true;
    for (const auto &other : Desktop::windowState()->windows()) {
        if (!other || other == WINDOW || other->m_workspace != WINDOW->m_workspace ||
            !other->mapped() || other->isHidden()) {
            continue;
        }
        alone = false;
        m_obstacles.push_back(box_of(other->getFullWindowBoundingBox()));
        if (!WINDOW->isFloating() && !other->isFloating()) {
            m_neighbours.push_back(
                box_of(other->geometricBox(Desktop::View::IGeometric::GEOMETRIC_GOAL)));
        }
    }
    return {.tiled_goals = m_neighbours,
        .obstacles = m_obstacles,
        .alone = alone,
        .cursor = vec_of(g_pInputManager->getMouseCoordsInternal())};
}
void CHyprWindowPort::warp_body(
    const WindowRef &ref, const hyprimate::Box &box, BodyWarpGuard continuing) {
    if (const auto WINDOW = ref.lock(); WINDOW && continuing()) {
        WINDOW->positionAnimation()->setValueAndWarp(Vector2D{box.x, box.y});
        if (!continuing()) return;
        WINDOW->sizeAnimation()->setValueAndWarp(Vector2D{box.w, box.h});
    }
}
void CHyprWindowPort::settle_open_alpha(const WindowRef &ref) {
    if (const auto WINDOW = ref.lock()) {
        auto &alpha = WINDOW->presentation().alpha(Desktop::View::WINDOW_ALPHA_FADE);
        alpha->setValueAndWarp(alpha->goal());
    }
}
void CHyprWindowPort::ensure_transformer(const WindowRef &ref, Handle handle) {
    const auto WINDOW = ref.lock();
    if (!WINDOW || m_module == nullptr) {
        return;
    }
    const auto &list = WINDOW->effects().transformers();
    if (auto *existing = list->get<CAnimationTransformer>()) {
        if (existing->handle() == handle && existing->active()) {
            return;
        }
        existing->mark_detached();
        list->removeInactive();
    }
    auto *transformer = list->emplace<CAnimationTransformer>(ref, *m_module, *this, handle);
    if (m_continuation && !m_continuation->tag_transformer(ref, transformer)) {
        m_continuation->revoke_handle(handle);
        transformer->mark_detached();
        list->removeInactive();
    }
}
void CHyprWindowPort::detach_transformer(const WindowRef &ref, Handle handle) {
    if (const auto WINDOW = ref.lock()) {
        const auto &list = WINDOW->effects().transformers();
        if (auto *transformer = list->get<CAnimationTransformer>();
            transformer != nullptr && transformer->handle() == handle) {
            transformer->mark_detached();
            list->removeInactive();
        }
    }
}
void CHyprWindowPort::damage(const hyprimate::Box &box) {
    if (g_pHyprRenderer) {
        g_pHyprRenderer->damageBox(host_box(box));
    }
}

void CHyprWindowPort::damage_profile(const hyprimate::Box &box) {
    if (!g_pHyprRenderer || !detail::raster_safe(box, 1)) return;
    for (const auto &monitor : State::monitorState()->monitors()) {
        const double scale = monitor->m_scale;
        if (monitor->isMirror() || !std::isfinite(scale) || scale <= 0) continue;
        // Intersect before translating/scaling: damageBox converts to Pixman
        // integers for every output, not only the profile's owning monitor.
        const auto clipped = host_box(box).intersection(monitor->logicalBox().expand(1 / scale))
            .translate(-monitor->m_position);
        if (detail::raster_safe(box_of(clipped), scale)) {
            monitor->addDamage(clipped.copy().scale(scale).round());
        }
    }
}
void CHyprWindowPort::damage_window(const WindowRef &ref) {
    if (const auto WINDOW = ref.lock(); WINDOW && g_pHyprRenderer) {
        g_pHyprRenderer->damageWindow(WINDOW);
    }
}
void CHyprWindowPort::schedule(MonitorId monitor_id) {
    if (const auto MONITOR = monitor_for(monitor_id)) {
        MONITOR->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
    }
}
void CHyprWindowPort::recheck_scanout(MonitorId monitor_id) {
    if (const auto MONITOR = monitor_for(monitor_id)) {
        MONITOR->recheckSolitary();
    }
}
void CHyprWindowPort::capture_backdrop(Handle handle, const WindowRef &window, Canvas &canvas,
    bool stock_lower_scene, FrameId stock_frame) {
    if (canvas.pass() == PassKind::Inert) {
        return;
    }
    if (m_module == nullptr) {
        return;
    }
    const auto OBSERVATION = observe(window);
    if (!OBSERVATION) {
        return;
    }
    if (stock_lower_scene && (canvas.pass() != PassKind::Live || canvas.captures_pixels() ||
            CHyprAnimationCanvas::exports_output(canvas.context()))) return;
    auto &cache = visual_cache(handle);
    auto &slot =
        canvas.pass() == PassKind::WorkspaceSource ? cache.scratch_backdrop : cache.backdrop;
    if (!slot) {
        slot = makeShared<SBubbleWallpaper>();
    }
    auto source = host_box(OBSERVATION->capture);
    source
        .translate(Vector2D{OBSERVATION->workspace_offset.x + OBSERVATION->floating_offset.x -
                                OBSERVATION->screen.x,
            OBSERVATION->workspace_offset.y + OBSERVATION->floating_offset.y -
                OBSERVATION->screen.y})
        .scale(OBSERVATION->scale);
    auto bounds = host_box(m_module->extents(handle, OBSERVATION->capture));
    bounds.x -= 8.0;
    bounds.y -= 8.0;
    bounds.w += 16.0;
    bounds.h += 16.0;
    bounds
        .translate(Vector2D{OBSERVATION->workspace_offset.x + OBSERVATION->floating_offset.x -
                                OBSERVATION->screen.x,
            OBSERVATION->workspace_offset.y + OBSERVATION->floating_offset.y -
                OBSERVATION->screen.y})
        .scale(OBSERVATION->scale);
    if (stock_lower_scene) {
        if (OBSERVATION->scale != 1) return;
        const double left = std::min(bounds.x, source.x), top = std::min(bounds.y, source.y);
        const double right = std::max(bounds.x + bounds.w, source.x + source.w);
        const double bottom = std::max(bounds.y + bounds.h, source.y + source.h);
        bounds = {left, top, right - left, bottom - top};
    }
    queue_bubble_wallpaper(canvas.context(), slot, source, true, bounds, canvas.pass(), stock_lower_scene, stock_frame);
}
bool CHyprWindowPort::bind_fadeout(
    Handle handle, std::uint64_t fadeout, RetainedImage image) {
    auto &cache = visual_cache(handle);
    // Fadeout creation can finish outside a render frame. Its framebuffer is a
    // Hyprland snapshot, so verify that compositor context before retaining it.
    const hyprimate::gl::ScopedCompositorContext CONTEXT{};
    if (!CONTEXT || !image || !image->getTexture() || !cache.fadeout_owner.ensure_current()) {
        return false;
    }
    if (hyprimate::window::is_shader_backed_style(handle.style)) {
        const auto found = std::ranges::find_if(m_fadeouts, [fadeout](const auto &item) {
            return item.id == fadeout;
        });
        const auto native = found == m_fadeouts.end() ? nullptr : found->object.lock();
        if (!session_unlocked() || !native || native->done() || native->source().noScreenShare ||
            native->framebuffer(Render::eSceneMode::MONITOR) != image) {
            return false;
        }
    }
    hyprimate::gl::release_native(cache.fadeout_image, cache.fadeout_owner);
    cache.fadeout_image = std::move(image);
    return true;
}
std::optional<FadeoutFacts> CHyprWindowPort::fadeout_facts(std::uint64_t fadeout_id) const {
    for (const auto &item : m_fadeouts) {
        if (item.id != fadeout_id) {
            continue;
        }
        const auto FADEOUT = item.object.lock();
        if (!FADEOUT) {
            return std::nullopt;
        }
        const auto MONITOR = FADEOUT->monitor().lock();
        const auto IMAGE = FADEOUT->framebuffer(Render::eSceneMode::MONITOR);
        const auto TEXTURE = IMAGE ? IMAGE->getTexture() : nullptr;
        // Lock owns a strong reference before the temporary weak reference is destroyed.
        const auto WORKSPACE =
            FADEOUT->workspace().lock();  // NOLINT(clang-analyzer-cplusplus.NewDelete)
        FadeoutFacts facts;
        facts.now = Clock::now();
        facts.fadeout = fadeout_id;
        facts.monitor = monitor_identity(MONITOR);
        facts.workspace = workspace_identity(WORKSPACE);
        facts.workspace_bound = static_cast<bool>(WORKSPACE);
        facts.native_box = box_of(FADEOUT->renderBox());
        if (TEXTURE) {
            facts.image_size = vec_of(TEXTURE->m_size);
        }
        facts.scale = MONITOR ? MONITOR->m_scale : 1;
        facts.alpha = FADEOUT->alpha();
        facts.alive = !FADEOUT->done();
        const auto EFFECTS = FADEOUT->effects();
        facts.blurred = EFFECTS.textureBlur.enabled;
        facts.image_available = static_cast<bool>(TEXTURE);
        facts.no_screen_share = FADEOUT->source().noScreenShare;
        facts.pre_blur = EFFECTS.preBlur.has_value();
        if (EFFECTS.preBlur) {
            const auto &blur = *EFFECTS.preBlur;
            facts.pre_blur_info = ClosePreBlur{.box = box_of(blur.box), .round = blur.round,
                .rounding_power = blur.roundingPower, .xray = blur.xray, .alpha = blur.alpha};
        }
        if (item.continuation_owner && item.continuation_image.lock() == IMAGE && IMAGE &&
            (item.continuation_owner->scope.kind == ScopeKind::Pinned) == FADEOUT->source().pinned &&
            !facts.no_screen_share && facts.alive && facts.image_available)
            facts.continuation_owner = item.continuation_owner;
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        if (const auto &paint = item.snapshot_paint; paint && MONITOR && TEXTURE &&
            facts.alive && !facts.no_screen_share && session_unlocked() &&
            facts.monitor == paint->monitor && facts.workspace == paint->workspace &&
            facts.scale == paint->scale && FADEOUT->source().pinned == paint->pinned &&
            static_cast<std::uint32_t>(MONITOR->m_transform) == paint->transform &&
            close_detail::same_box(box_of(MONITOR->logicalBox()), paint->screen) &&
            close_detail::same_extent(MONITOR->m_transformedSize, paint->extent) &&
            paint->image.lock() == IMAGE && paint->texture.lock() == TEXTURE &&
            TEXTURE->m_texID == paint->texture_name &&
            close_detail::usable_monitor_image(IMAGE, paint->extent)) {
            const auto native = dynamicPointerCast<Desktop::CWindowFadeout>(FADEOUT);
            if (native && close_detail::same_box(box_of(native->paintBox()), paint->native_paint))
                facts.snapshot_paint = paint->proof;
        }
#endif
        return facts;
    }
    return std::nullopt;
}
void CHyprWindowPort::report_required_close_blur_denied() const {
    LOG(Log::DEBUG, "[hyprimate] shader close declined: required posed_close_blur is unavailable");
}
void CHyprWindowPort::suppress_native(std::uint64_t fadeout_id, bool suppress) {
    if (suppress) {
        if (std::ranges::find(m_suppressed, fadeout_id) == m_suppressed.end()) {
            m_suppressed.push_back(fadeout_id);
        }
    } else {
        std::erase(m_suppressed, fadeout_id);
    }
}
std::optional<ScreenFacts> CHyprWindowPort::monitor_facts(MonitorId monitor_id) const {
    const auto MONITOR = monitor_for(monitor_id);
    if (!MONITOR) {
        return std::nullopt;
    }
    ScreenFacts facts{};
    facts.monitor = monitor_id;
    facts.now = Clock::now();
    facts.screen = box_of(MONITOR->logicalBox());
    facts.work_area = box_of(MONITOR->logicalBoxMinusReserved());
    facts.scale = MONITOR->m_scale;
    facts.workspace = workspace_identity(MONITOR->m_activeWorkspace);
    facts.special_workspace = workspace_identity(MONITOR->m_activeSpecialWorkspace);
    return facts;
}
std::span<const MonitorId> CHyprWindowPort::monitors_overlapping(const hyprimate::Box &box) {
    m_overlapping.clear();
    const auto HOST = host_box(box);
    for (const auto &monitor : State::monitorState()->monitors()) {
        if (monitor && monitor->logicalBox().overlaps(HOST)) {
            m_overlapping.push_back(monitor_identity(monitor));
        }
    }
    return m_overlapping;
}

std::span<const hyprimate::Box> CHyprWindowPort::visible_outputs(hyprimate::Vec2 presentation_offset) {
    m_visible_outputs.clear();
    for (const auto &monitor : State::monitorState()->monitors()) {
        if (!monitor || !monitor->m_dpmsStatus) { continue; }
        auto box = box_of(monitor->logicalBox());
        box.x -= presentation_offset.x;
        box.y -= presentation_offset.y;
        // Preserve unusable entries so a consumer requiring a complete certified
        // inventory can decline it rather than treating a partial list as complete.
        m_visible_outputs.push_back(box);
    }
    return m_visible_outputs;
}
