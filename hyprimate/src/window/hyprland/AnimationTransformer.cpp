#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <format>
#include <utility>

#include <aquamarine/output/Output.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/protocols/core/Subcompositor.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/ClearPassElement.hpp>
#include <hyprland/src/render/transformer/TransformerList.hpp>

#include "AnimationTransformer.hpp"
#include "AnimationCloseRendererPrivate.hpp"
#include "HyprAnimationCanvas.hpp"
#include "HyprContinuationOutput.hpp"
#include "HyprWindowPort.hpp"
#include "StyleTypes.hpp"
#include "gl/NativeFramebuffer.hpp"
#include "window/WindowAnimations.hpp"
#include "perf/GpuTimer.hpp"
#include "perf/WorkerReceiptMarker.hpp"
#include "shader/PresentationTracker.hpp"
#include "perf/Diagnostics.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"

using namespace Render;
using namespace hyprimate::animation;


// Only the actual nested window pass executes this marker. Hyprland's second
// transformer invocation renders a blur rectangle into a different framebuffer.
// Framebuffer identity distinguishes the two without reading client pixels or
// depending on call order, and remains valid through preceding transformers.
class CAnimationTransformer::CContentSourcePass final : public IPassElement {
  public:
    CContentSourcePass(ContentSource &source, CRenderPass &pass, CBox blur_box = {},
        bool requires_blur = false, CContentSourcePass *parent = nullptr,
        const std::string *outer_name = nullptr, PHLWINDOWREF owner = {},
        std::optional<Observation> queued_source = std::nullopt,
        std::optional<BlurShape> shape = std::nullopt)
        : m_source(source), m_pass(pass), m_blur_box(blur_box), m_next(source.passes),
          m_peer(parent), m_outer_name(outer_name), m_owner(std::move(owner)),
          m_requires_blur(requires_blur), m_queued_source(std::move(queued_source)), m_shape(std::move(shape)) {
        if (parent) { parent->m_peer = this; }
        if (m_next) { m_next->m_previous = this; }
        source.passes = this;
    }
    ~CContentSourcePass() override {
        if (m_peer) { m_peer->m_peer = nullptr; }
        if (m_source.underlay_pass == this) { m_source.underlay_pass = nullptr; }
        if (m_source.receipt == this) {
            m_source.receipt = nullptr;
            m_source.context = nullptr;
            m_source.framebuffer.reset();
        }
        if (m_previous) { m_previous->m_next = m_next; }
        else { m_source.passes = m_next; }
        if (m_next) { m_next->m_previous = m_previous; }
    }
    CContentSourcePass(const CContentSourcePass &) = delete;
    CContentSourcePass &operator=(const CContentSourcePass &) = delete;
    CContentSourcePass(CContentSourcePass &&) = delete;
    CContentSourcePass &operator=(CContentSourcePass &&) = delete;
    std::vector<UP<IPassElement>> draw(CRenderContext &ctx) override {
        if (m_outer_name) {
            m_target = ctx.m_data.currentFB;
            m_armed_context = &ctx;
            m_source.underlay_pass = m_peer ? this : nullptr;
            return {};
        }
        m_source.includes_underlay = false;
        if (m_peer && m_peer->m_armed_context == &ctx && m_source.underlay_pass == m_peer) {
            m_source.underlay_pass = nullptr;
            if (const auto image = std::exchange(m_peer->m_underlay, {})) {
                // This is the first draw into the window source. Use the host's
                // source translation and clip, before any decorations or client pixels.
                GL::CHyprOpenGLImpl::STextureRenderData data{};
                data.allowDim = false;
                GL::g_pHyprOpenGL->renderTexture(ctx, image->getTexture(), m_peer->m_blur_box, data);
                m_source.includes_underlay = true;
            }
        }
        m_source.framebuffer = ctx.m_data.currentFB;
        m_source.context = &ctx;
        m_source.receipt = this;
        m_source.requires_blur = m_requires_blur;
        m_source.shape = m_shape;
        ++m_source.serial;
        return {};
    }
    bool needsLiveBlur(CRenderContext &) override { return false; }
    bool needsPrecomputeBlur(CRenderContext &) override { return false; }
    bool undiscardable(CRenderContext &) override { return true; }
    bool disableSimplification(CRenderContext &) override { return !m_outer_name; }
    ePassElementType type() override { return EK_CUSTOM; }
    const char *passName() override {
        return m_outer_name ? m_outer_name->c_str() : nested_name().c_str();
    }
    void remove() { m_pass.removeAllOfType(m_outer_name ? *m_outer_name : nested_name()); }
    bool matches_owner(const PHLWINDOW &window) const {
        return window && m_owner.lock() == window;
    }
    const Observation *queued_source() const {
        return m_queued_source ? &*m_queued_source : nullptr;
    }

    std::optional<UnderlayTarget> underlay_target(CRenderContext &ctx, const SP<IFramebuffer> &target) {
        if (!m_peer || m_armed_context != &ctx || !target ||
            m_target.lock() != target || ctx.m_data.currentFB != target) {
            return std::nullopt;
        }
        if (!m_underlay) {
            m_underlay = hyprimate::gl::get_work_buffer(ctx, m_blur_box.size());
            if (!m_underlay) { return std::nullopt; }
            const GL::CFramebufferBindingGuard bindings{g_pHyprRenderer->glBackend()};
            const auto state = ctx.saveDrawState();
            g_pHyprRenderer->bindFB(ctx, m_underlay);
            ctx.m_data.fbSize = m_blur_box.size();
            ctx.m_data.damage = CRegion{0, 0, m_blur_box.w, m_blur_box.h};
            g_pHyprRenderer->setProjectionType(ctx, RPT_EXPORT);
            g_pHyprRenderer->draw(ctx, CClearPassElement::SClearData{CHyprColor(0, 0, 0, 0)});
        }
        return UnderlayTarget{m_underlay, m_blur_box};
    }

  private:
    static const std::string &nested_name() {
        static const std::string name = "hyprimate-window-source";
        return name;
    }
    ContentSource &m_source;
    CRenderPass &m_pass;
    const CBox m_blur_box;
    CContentSourcePass *m_next = nullptr, *m_previous = nullptr;
    CContentSourcePass *m_peer;
    const std::string *m_outer_name;
    PHLWINDOWREF m_owner;
    CRenderContext *m_armed_context = nullptr;
    WP<IFramebuffer> m_target;
    SP<IFramebuffer> m_underlay;
    const bool m_requires_blur;
    const std::optional<Observation> m_queued_source;
    const std::optional<BlurShape> m_shape;
};

CAnimationTransformer::CAnimationTransformer(
    PHLWINDOWREF window, HyprWindowAnimations &animations, CHyprWindowPort &port, Handle handle)
    : m_window(std::move(window)), m_animations(animations), m_port(port), m_handle(handle) {
#if defined(HYPRIMATE_WORKER_RECEIPT_MARKER) && !defined(HYPRLAND_TRANSFORM_SCENE_RECEIPT_ABI)
    if (hyprimate::perf::worker_receipt::enabled()) {
        static bool reported = false;
        if (!std::exchange(reported, true))
            std::fprintf(stderr, "[hyprimate] window worker scene receipt unavailable: stock transformer ABI\n");
    }
#endif
}

CAnimationTransformer::~CAnimationTransformer() {
    // Nested passes are host-owned and may outlive detachment. Remove their
    // plugin vtables before the transformer (or the plugin library) is destroyed.
    while (m_content_source.passes) { m_content_source.passes->remove(); }
}

#ifndef HYPRLAND_TRANSFORM_SCENE_RECEIPT_ABI
void CAnimationTransformer::stock_best_effort_draw(
    const PHLMONITOR &monitor, std::uint64_t serial, std::uint64_t frame) {
    if (!monitor || !monitor->m_output || !serial || !frame) return;
    if (m_present_monitor.lock() != monitor) {
        m_present_listener.reset();
        m_pending_present = {};
        m_present_monitor = monitor;
        const PHLMONITORREF weak{monitor};
        m_present_listener = monitor->m_output->events.present.listen(
            [this, weak](const Aquamarine::IOutput::SPresentEvent &event) {
                const auto output = weak.lock();
                const auto pending = std::exchange(m_pending_present, {});
                const auto monitor_id = output ? m_port.monitor_identity(output) : 0;
                for (const auto &draw : pending) {
                    if (!draw.serial) continue;
                    try {
                        const bool confirmed = output && event.presented && !m_detached &&
                            draw.monitor == monitor_id && m_animations.confirm_mapped_worker_best_effort(
                                m_handle, draw.serial, draw.monitor, draw.frame);
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
                        if (confirmed && hyprimate::perf::worker_receipt::enabled()) {
                            std::fprintf(stderr, "[hyprimate] window worker best-effort-present serial=%llu monitor=%llu frame=%llu\n",
                                static_cast<unsigned long long>(draw.serial),
                                static_cast<unsigned long long>(draw.monitor),
                                static_cast<unsigned long long>(draw.frame));
                            if (draw.marker.valid) {
                                hyprimate::perf::worker_receipt::staged = draw.marker;
                                hyprimate::perf::worker_receipt::accept(
                                    m_handle.index, m_handle.generation, draw.monitor, 0, false);
                            }
                        }
#else
                        (void)confirmed;
#endif
                        m_animations.discard_mapped_worker_presentation(
                            m_handle, draw.serial, draw.monitor, draw.frame);
                    } catch (...) {}
                }
            });
    }
    for (auto &pending : m_pending_present) {
        if (!pending.serial) {
            pending = {.serial = serial, .monitor = m_port.monitor_identity(monitor), .frame = frame};
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
            pending.marker = hyprimate::perf::worker_receipt::staged;
#endif
            return;
        }
    }
}
#endif

void CAnimationTransformer::prepare_window_underlay(const PHLWINDOW &window, CRenderContext &ctx) {
    if (ctx.m_mode != RENDER_MODE_NORMAL || &IHyprRenderer::currentPass(ctx) != &ctx.m_pass ||
        ctx.m_renderingSnapshot || ctx.m_renderingCapture || ctx.readOnlyEffects() ||
        WorkspaceCaptureScope::for_context(ctx) || WorkspaceCaptureScope::is_destination_live(ctx)) {
        return;
    }
    // Effect packages may sample client pixels, not paint derived from the desktop.
    if (auto *transformer = window->effects().transformers()->get<CAnimationTransformer>();
        transformer && !hyprimate::window::is_shader_backed_style(transformer->m_handle.style)) {
        transformer->m_underlay_context = &ctx;
    }
}

std::optional<CAnimationTransformer::UnderlayTarget> CAnimationTransformer::window_underlay_target(
    CRenderContext &ctx, const SP<IFramebuffer> &target) {
    auto *pass = m_content_source.underlay_pass;
    const CHyprAnimationCanvas canvas{ctx, m_port.canvas_resources()};
    if (!pass || !active() || !m_port.session_unlocked() ||
        !m_animations.allows_draw(canvas) || canvas.captures_pixels() ||
        CHyprAnimationCanvas::exports_output(ctx) ||
        (ctx.m_data.renderModif.enabled && !ctx.m_data.renderModif.modifs.empty())) {
        return std::nullopt;
    }
    return pass->underlay_target(ctx, target);
}

void CAnimationTransformer::preWindowRender(CRenderContext &ctx, CSurfacePassElement::SRenderData *data) {
    const bool underlay = std::exchange(m_underlay_context, nullptr) == &ctx;
    if (!m_animations.allows_draw(CHyprAnimationCanvas{ctx, m_port.canvas_resources()})) {
        return;
    }
    const bool needs_receipt = hyprimate::window::is_shader_backed_style(m_handle.style);
    auto &pass = IHyprRenderer::currentPass(ctx);
    UP<CContentSourcePass> parent;
    // The outer marker arms one presentation, not the window for the whole frame.
    // The nested marker consumes only its own peer, even if a draw was culled.
    if (underlay && ctx.m_mode == RENDER_MODE_NORMAL &&
        !CHyprAnimationCanvas{ctx, m_port.canvas_resources()}.captures_pixels() &&
        &pass != &ctx.m_pass && data && data->decorate && data->pWindow && data->pMonitor) {
        const auto &monitor = data->pMonitor;
        const auto &presentation = data->workspacePresentation;
        auto box = data->pWindow->getFullWindowBoundingBox();
        box.translate(presentation.workspaceOffset + presentation.floatingOffset - monitor->m_position);
        const double scale = monitor->m_scale;
        const auto raster = std::isfinite(scale) && scale > 0 ? pixelBoxForLogical(box, scale) : CBox{};
        if (!raster.empty()) {
            if (m_underlay_pass_name.empty()) {
                m_underlay_pass_name = std::format("hyprimate-window-underlay-{}", static_cast<const void *>(this));
            }
            parent = makeUnique<CContentSourcePass>(
                m_content_source, ctx.m_pass, raster, false, nullptr, &m_underlay_pass_name);
        }
    }
    if (!needs_receipt && !parent) { return; }
    const bool requires_blur = hyprimate::window::is_shader_backed_style(m_handle.style) && data &&
        data->pWindow && data->pWindow->shouldBlur(data->workspacePresentation);
    const PHLWINDOWREF owner = data && data->pWindow == m_window.lock()
        ? PHLWINDOWREF{data->pWindow} : PHLWINDOWREF{};
    std::optional<BlurShape> shape;
    if (requires_blur && data->pWindow == m_window.lock()) {
        const auto monitor = data->pMonitor.lock();
        if (monitor && std::isfinite(monitor->m_scale) && monitor->m_scale > 0 &&
            std::isfinite(data->roundingPower) && data->roundingPower >= 1) {
            CBox box{data->pos.x - monitor->m_position.x, data->pos.y - monitor->m_position.y,
                data->w, data->h};
            box.scale(monitor->m_scale).round();
            shape = BlurShape{.box = box, .rounding = data->dontRound ? 0 : std::max(data->rounding - 1, 0),
                .rounding_power = data->roundingPower, .scale = monitor->m_scale,
                .owner = owner, .monitor = monitor};
        }
    }
    const auto queued_source = data && data->pWindow && data->pWindow == m_window.lock() &&
            hyprimate::window::is_shader_backed_style(m_handle.style)
        ? m_port.observe(m_window) : std::nullopt;
    IHyprRenderer::addPassElement(ctx, makeUnique<CContentSourcePass>(m_content_source, pass,
        CBox{}, requires_blur, parent.get(), nullptr, owner, queued_source, std::move(shape)));
    if (parent) {
        // The capable compositor routes ordinary additions into the current
        // composition group; this marker must remain on the outer pass.
        []<class Pass>(Pass &outer, auto marker) {
            if constexpr (requires { outer.addUnowned(std::move(marker)); })
                outer.addUnowned(std::move(marker));
            else
                outer.add(std::move(marker));
        }(ctx.m_pass, std::move(parent));
    }
}

bool CAnimationTransformer::active() const {
    if (m_blur_pair) return true;
    if (m_detached) {
        return false;
    }
    const auto WINDOW = m_window.lock();
    const auto frame = m_animations.mapped_view(m_handle);
    return WINDOW && frame && frame->running && !frame->native_presentation &&
        (hyprimate::window::is_shader_backed_style(m_handle.style) ||
            !m_port.mapped_blur_required(m_window) || m_animations.mapped_blur_safe(m_handle));
}

int CAnimationTransformer::priority() const {
    return 10;
}
bool CAnimationTransformer::blocksDirectScanout() const {
    return active();
}

CBox CAnimationTransformer::transformedExtents(const CBox &current_box) const {
    if (!active()) return current_box;
    auto output = to_cbox(m_animations.planned_extents(m_handle, to_box(current_box)));
    if (m_animations.mapped_blur_safe(m_handle)) {
        // Preserve the native raster domain for failure-only restoration.
        const auto left = std::min(output.x, current_box.x);
        const auto top = std::min(output.y, current_box.y);
        const auto right = std::max(output.x + output.w, current_box.x + current_box.w);
        const auto bottom = std::max(output.y + output.h, current_box.y + current_box.h);
        output = CBox{left, top, right - left, bottom - top};
    }
    return output;
}

CBox CAnimationTransformer::sourceBoxForOutput(
    const CBox &output_box, const CBox &input_box) const {
    return active() ? input_box : output_box.intersection(input_box);
}
void CAnimationTransformer::onSceneComposite(CRenderContext &ctx, const SWindowTransformBuffer &result) noexcept {
    const auto candidate = std::exchange(m_scene_candidate, std::nullopt);
    const auto monitor = ctx.m_data.pMonitor.lock();
    if (!candidate || !monitor || candidate->context != &ctx || !result.success ||
        !result.framebuffer || !result.framebuffer->getTexture() ||
        candidate->output.lock() != result.framebuffer ||
        result.framebuffer->getTexture()->m_texID != candidate->output_texture ||
        to_cbox(candidate->canvas_box) != result.box ||
        !hyprimate::animation::close_detail::bridge_physical_monitor(ctx, monitor) ||
        m_port.monitor_identity(monitor) != candidate->monitor ||
        static_cast<std::uint32_t>(monitor->m_transform) != candidate->transform ||
        monitor->m_scale != candidate->scale ||
        monitor->m_transformedSize.x != candidate->output_extent.x ||
        monitor->m_transformedSize.y != candidate->output_extent.y ||
        !m_port.session_unlocked()) return;
    const auto input = candidate->input.lock();
    if (!input || !input->getTexture() || input->getTexture()->m_texID != candidate->input_texture)
        return;
    CHyprAnimationCanvas canvas{ctx, m_port.canvas_resources()};
    const Draw<CHyprAnimationCanvas> draw{.canvas = &canvas, .image = &input,
        .source = candidate->source, .output = candidate->output_box, .canvas_box = candidate->canvas_box,
        .image_origin = candidate->image_origin, .image_size = candidate->image_size,
        .scale = candidate->scale, .real_pass = true, .monitor = candidate->monitor,
        .window = candidate->raster.window, .frame = candidate->raster.frame,
        .worker_raster_serial = candidate->raster.serial, .output_transform = candidate->transform};
    try {
        const bool promoted = m_animations.confirm_mapped_worker_presented(m_handle, draw);
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        if (promoted && candidate->marker.valid) {
            hyprimate::perf::worker_receipt::staged = candidate->marker;
            hyprimate::perf::worker_receipt::accept(m_handle.index, m_handle.generation, draw.monitor, 0, false);
        }
#endif
#ifndef HYPRIMATE_WORKER_RECEIPT_MARKER
        (void)promoted;
#endif
    } catch (...) {
        // A receipt is optional; never propagate through the native render pass.
    }
}


SWindowTransformBuffer CAnimationTransformer::transform(CRenderContext &ctx,
    const SWindowTransformBuffer &input,
    const SWindowTransformContext &context) {
    const bool SHADER = hyprimate::window::is_shader_backed_style(m_handle.style);
    const bool shader_matte = SHADER && (m_content_source.context != &ctx ||
        m_content_source.framebuffer.lock() != ctx.m_data.currentFB);
    // Stock consumes color only after this second callback. Keep the already
    // returned attachment mutable until then so rejection restores BOTH rasters.
    if (shader_matte && m_blur_pair && m_blur_pair->context == &ctx) {
        auto pair = std::move(*m_blur_pair);
        m_blur_pair.reset();
        const auto window = m_window.lock();
        const auto monitor = context.monitor.lock();
        bool matched = input.success && input.framebuffer == ctx.m_data.currentFB &&
            input.framebuffer && input.framebuffer->getTexture() && input.box == pair.input_box &&
            input.framebuffer->getTexture()->m_size == pair.native_color->getTexture()->m_size &&
            m_content_source.receipt == pair.receipt && m_content_source.serial == pair.serial &&
            m_content_source.framebuffer.lock() == pair.native_color &&
            context.currentBox == pair.placement.currentBox && context.inputBox == pair.placement.inputBox &&
            context.outputBox == pair.placement.outputBox && monitor == pair.placement.monitor.lock() &&
            monitor && monitor->m_scale == pair.scale &&
            static_cast<std::uint32_t>(monitor->m_transform) == pair.transform &&
            !context.standalone && !context.renderingSnapshot &&
            m_port.session_unlocked() && window && window->mapped() && window->m_ruleApplicator &&
            !window->m_ruleApplicator->noScreenShare().valueOrDefault();
#ifdef HYPRIMATE_DIAGNOSTICS
        if (std::getenv("HYPRIMATE_MAPPED_BLUR_REJECT_MATTE")) matched = false;
#endif
        if (!matched) {
            CHyprAnimationCanvas fallback{ctx, m_port.canvas_resources()};
            fallback.copy_native_layer(pair.color, pair.native_color, pair.input_box, pair.output_box);
            fallback.copy_native_layer(pair.matte, pair.native_shape, pair.input_box, pair.output_box);
            m_animations.fail_mapped_lifecycle(m_handle, m_port.monitor_identity(pair.placement.monitor.lock()));
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        if (std::getenv("HYPRIMATE_MAPPED_BLUR_TRACE"))
            LOG(Log::INFO, "[hyprimate] mapped-blur phase={} handle={}:{} receipt={} event={} tick={}",
                matched ? "matte" : "fallback", m_handle.index, m_handle.generation,
                pair.serial, pair.event, pair.tick);
#endif
        return {.framebuffer = pair.matte, .box = pair.output_box};
    }
    if (shader_matte)
        return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
    m_blur_pair.reset();
    if (!active() || context.standalone || context.renderingSnapshot || !context.monitor) {
        return input;
    }
    const CHyprAnimationCanvas eligibility{ctx, m_port.canvas_resources()};
    if (!m_animations.allows_draw(eligibility)) {
        return input;
    }
    const auto fail_owned_source = [&] {
        // A missing or replaced physical color source retires only the
        // owning instance, never a mirror, capture, or matte attempt.
        if (SHADER && eligibility.pass() == PassKind::Live && !eligibility.captures_pixels() &&
            ctx.m_data.currentFB && m_content_source.context == &ctx &&
            m_content_source.framebuffer.lock() == ctx.m_data.currentFB) {
            m_animations.fail_mapped_lifecycle(m_handle, m_port.monitor_identity(context.monitor.lock()));
        }
    };
    if (!input.framebuffer || !input.framebuffer->getTexture()) {
        fail_owned_source();
        return input;
    }
    if (SHADER) {
        const auto window = m_window.lock();
        if (!m_port.session_unlocked() || !window || !window->mapped() ||
            !window->m_ruleApplicator ||
            window->m_ruleApplicator->noScreenShare().valueOrDefault()) {
            fail_owned_source();
            return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
        }
    }
    if (SHADER && input.framebuffer != ctx.m_data.currentFB) {
        // Only expose the host's isolated window raster, never an unverified
        // output supplied by a preceding transformer.
        fail_owned_source();
        return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
    }
    const double SCALE = context.monitor->m_scale;
    if (!std::isfinite(SCALE) || SCALE <= 0.0 || context.currentBox.empty()) {
        fail_owned_source();
        return input;
    }
    const CBox CANVAS = pixelBoxForLogical(context.outputBox.copy().expand(1.0 / SCALE), SCALE);
    const CBox SOURCE = context.currentBox.copy().scale(SCALE);
    const CBox OUTPUT = to_cbox(m_animations.extents(m_handle, to_box(context.currentBox))).scale(SCALE);
    const auto SIZE = input.framebuffer->getTexture()->m_size;
    if (CANVAS.empty() || SOURCE.empty() || SIZE.x <= 0 || SIZE.y <= 0) {
        fail_owned_source();
        return input;
    }
    const bool CONTENT_RECEIPT = hyprimate::window::is_shader_backed_style(m_handle.style);
    const bool BLUR_MASK = CONTENT_RECEIPT &&
        (m_content_source.context != &ctx ||
            m_content_source.framebuffer.lock() != ctx.m_data.currentFB);
    const bool PAIRED_BLUR = SHADER && m_content_source.requires_blur;
    if (PAIRED_BLUR) {
        const auto &shape = m_content_source.shape;
        const auto window = m_window.lock();
        const auto plan = window->effects().transformers()->plan(context.currentBox, context.outputBox);
        const bool contains_native = CANVAS.x <= input.box.x && CANVAS.y <= input.box.y &&
            CANVAS.x + CANVAS.w >= input.box.x + input.box.w &&
            CANVAS.y + CANVAS.h >= input.box.y + input.box.h;
        // Native open/resize animation yields fractional boxes that can differ by a float ulp.
        const auto same_stage_box = [](const CBox &a, const CBox &b) {
            constexpr double EPSILON = 1e-4;
            return std::abs(a.x - b.x) < EPSILON && std::abs(a.y - b.y) < EPSILON &&
                std::abs(a.w - b.w) < EPSILON && std::abs(a.h - b.h) < EPSILON;
        };
        if (!input.success || !m_animations.mapped_blur_safe(m_handle) || eligibility.captures_pixels() ||
            eligibility.pass() != PassKind::Live || eligibility.workspace_switch() ||
            !same_stage_box(context.inputBox, context.currentBox) || plan.stages.size() != 1 ||
            !contains_native || input.box.size() != SIZE || !shape ||
            shape->owner.lock() != window || shape->monitor.lock() != context.monitor.lock() ||
            shape->scale != SCALE || m_content_source.includes_underlay) {
            return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
        }
    }
    m_scene_candidate.reset();
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
    if (SHADER) hyprimate::perf::worker_receipt::staged = {};
#endif
    CHyprAnimationCanvas canvas{ctx, m_port.canvas_resources(), BLUR_MASK};
    if (PAIRED_BLUR) {
        const auto &shape = *m_content_source.shape;
        canvas.request_mapped_blur(input.box, shape.box, SIZE, shape.rounding, shape.rounding_power);
    }
    if (!BLUR_MASK)
        canvas.set_lower_scene_provider(m_port.continuation_binding(), m_window);
    const bool PROFILE_LIVE = hyprimate::perf::enabled() && !BLUR_MASK &&
        ctx.m_mode == Render::RENDER_MODE_NORMAL &&
        !ctx.m_renderingSnapshot && !ctx.m_renderingCapture && !ctx.readOnlyEffects() &&
        !WorkspaceCaptureScope::for_context(ctx) && !WorkspaceCaptureScope::is_destination_live(ctx);
    const hyprimate::perf::FrameScope FRAME_PROFILE{profile_key(m_handle.style),
        PROFILE_LIVE ? m_port.monitor_identity(context.monitor.lock()) : 0};
    std::optional<hyprimate::perf::GpuScope> GPU_PROFILE;
    if (PROFILE_LIVE)
        GPU_PROFILE.emplace(profile_key(m_handle.style), FRAME_PROFILE.token(), FRAME_PROFILE.session());
    HYPRIMATE_GPU_STOPWATCH("style.outer");
    MappedWorkerRaster worker_raster;
    const auto rounding_window = m_window.lock();
    const float window_rounding = rounding_window ?
        rounding_window->presentation().rounding() * context.monitor->m_scale : 0.F;
    const float window_rounding_power = rounding_window ?
        rounding_window->presentation().roundingPower() : 2.F;
    const Draw<CHyprAnimationCanvas> DRAW{.canvas = &canvas,
        .image = &input.framebuffer,
        .source = to_box(SOURCE),
        .output = to_box(OUTPUT),
        .canvas_box = to_box(CANVAS),
        .image_origin = {.x = input.box.x, .y = input.box.y},
        .image_size = {.x = SIZE.x, .y = SIZE.y},
        .scale = SCALE,
        .window_rounding = window_rounding, .window_rounding_power = window_rounding_power,
        .real_pass = !BLUR_MASK,
        .monitor = m_port.monitor_identity(context.monitor.lock()),
        .includes_desktop_pixels = m_content_source.includes_underlay &&
            m_content_source.context == &ctx && m_content_source.framebuffer.lock() == ctx.m_data.currentFB,
        .worker_raster = &worker_raster,
        .output_transform = static_cast<std::uint32_t>(context.monitor->m_transform),
        .queued_source = !BLUR_MASK && m_content_source.receipt &&
                m_content_source.receipt->matches_owner(m_window.lock()) &&
                m_content_source.context == &ctx &&
                m_content_source.framebuffer.lock() == input.framebuffer
            ? m_content_source.receipt->queued_source() : nullptr};
    // Reserve before attempting the private worker raster. A newly admitted
    // worker may not have a raster yet, while Hyprland still composites the
    // owner's native body in this submission. Only OWNER_ACCEPTED, after the
    // native body-scope and coverage checks, can turn this into proof.
    if (SHADER && input.success && !BLUR_MASK && !canvas.captures_pixels() &&
        !DRAW.includes_desktop_pixels)
        m_port.stage_continuation_owner(m_handle, m_window, ctx);
#ifdef HYPRIMATE_DIAGNOSTICS
    std::optional<hyprimate::smoke_evidence::Scope> evidence_scope;
    if (SHADER && hyprimate::smoke_evidence::enabled() &&
        ctx.m_mode == Render::RENDER_MODE_NORMAL && !ctx.m_renderingSnapshot &&
        !ctx.m_renderingCapture && !ctx.readOnlyEffects() &&
        !WorkspaceCaptureScope::for_context(ctx) && !WorkspaceCaptureScope::is_destination_live(ctx) &&
        hyprimate::smoke_evidence::frame(DRAW.monitor, &ctx))
        evidence_scope.emplace();
#endif
    if (!m_animations.draw(m_handle, DRAW)) {
        return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
    }
    // Stock continuation owner proof: the live real draw just succeeded.
    if (SHADER && input.success && !BLUR_MASK && !canvas.captures_pixels() && !DRAW.includes_desktop_pixels)
        m_port.continuation_owner_drew(m_handle, m_window, ctx);
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
    const auto worker_marker = hyprimate::perf::worker_receipt::staged;
#endif
    const bool TRANSFORMED = canvas.layer() != nullptr;
    if (!canvas.layer()) {
        canvas.layer() = hyprimate::gl::get_work_buffer(ctx, CANVAS.size());
        if (!canvas.layer()) {
            return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
        }
        const Render::GL::CFramebufferBindingGuard BINDINGS{g_pHyprRenderer->glBackend()};
        const auto STATE = ctx.saveDrawState();
        HYPRIMATE_GPU_STOPWATCH("transform.work-buffer-clear");
        g_pHyprRenderer->bindFB(ctx, canvas.layer());
        ctx.m_data.damage = CRegion{0.0, 0.0, CANVAS.w, CANVAS.h};
        ctx.m_data.fbSize = CANVAS.size();
        g_pHyprRenderer->setProjectionType(ctx, Render::RPT_EXPORT);
        g_pHyprRenderer->draw(ctx, CClearPassElement::SClearData{CHyprColor(0, 0, 0, 0)});
    }
    // Stock invokes this inside the nested source pass: renderingTransformedSource
    // is intentionally true here. The private draw neither proves the later scene
    // composite/output commit nor pixel parity with the eventual close snapshot.
    const auto monitor = context.monitor.lock();
    if (SHADER && TRANSFORMED && input.success && !BLUR_MASK && !DRAW.includes_desktop_pixels &&
        worker_raster.serial && m_content_source.receipt && m_content_source.context == &ctx &&
        m_content_source.receipt->matches_owner(m_window.lock()) &&
        m_content_source.framebuffer.lock() == ctx.m_data.currentFB &&
        input.framebuffer == ctx.m_data.currentFB && context.inputBox == context.currentBox &&
        input.box.size() == SIZE &&
        hyprimate::animation::close_detail::physical_monitor(ctx, monitor) &&
        !monitor->isMirror() && ctx.m_swapchainAcquired && !ctx.m_gl.fakeFrame &&
        !ctx.m_gl.applyFinalShader && ctx.m_data.mouseZoomFactor == 1.F &&
        !(ctx.m_data.renderModif.enabled && !ctx.m_data.renderModif.modifs.empty()) &&
        hyprimate::shader::PresentationTracker::monitor_draw_eligible(
            canvas.captures_pixels(), CHyprAnimationCanvas::exports_output(ctx)) &&
        !canvas.workspace_switch() && m_port.session_unlocked()) {
        auto drawn = DRAW;
        drawn.window = worker_raster.window;
        drawn.frame = worker_raster.frame;
        drawn.worker_raster_serial = worker_raster.serial;
        try {
            if (m_animations.confirm_mapped_worker_drawn(m_handle, drawn)) {
#ifndef HYPRLAND_TRANSFORM_SCENE_RECEIPT_ABI
                stock_best_effort_draw(monitor, drawn.worker_raster_serial, drawn.frame);
#endif
            }
        } catch (...) {}
    }
    // This is only a candidate. Native Hyprland must report the final color
    // composite; a successful transformed work buffer is not scene acceptance.
    if (SHADER && TRANSFORMED && !BLUR_MASK && !DRAW.includes_desktop_pixels && worker_raster.serial &&
        hyprimate::animation::close_detail::physical_monitor(ctx, context.monitor.lock()) &&
        m_port.session_unlocked()) {
        m_scene_candidate = MappedSceneCandidate{.input = input.framebuffer, .output = canvas.layer(),
            .context = &ctx, .source = DRAW.source, .output_box = DRAW.output,
            .canvas_box = DRAW.canvas_box, .image_origin = DRAW.image_origin,
            .image_size = DRAW.image_size, .monitor = DRAW.monitor, .scale = DRAW.scale, .raster = worker_raster,
            .transform = DRAW.output_transform,
            .output_extent = {.x = context.monitor->m_transformedSize.x, .y = context.monitor->m_transformedSize.y},
            .input_texture = input.framebuffer->getTexture()->m_texID,
            .output_texture = canvas.layer()->getTexture()->m_texID
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
            , .marker = worker_marker
#endif
        };
    }
    if (TRANSFORMED && !BLUR_MASK && !canvas.captures_pixels()) {
        m_animations.profile_transformed(m_handle, DRAW.monitor);
#ifdef HYPRIMATE_DIAGNOSTICS
        if (evidence_scope && evidence_scope->raster.valid) {
            const auto &r = evidence_scope->raster;
            const auto window = m_window.lock();
            std::fprintf(stderr, "[hyprimate] smoke-evidence mapped window=%llu address=%p handle=%u:%u renderer=%p context=%p monitor=%llu frame=%llu output=%llu event=%u tick=%llu acquisition=%llu source=%.17g,%.17g,%.17g,%.17g bounds=%.17g,%.17g,%.17g,%.17g\n",
                static_cast<unsigned long long>(r.window), window ? static_cast<void *>(window.get()) : nullptr,
                m_handle.index, m_handle.generation, const_cast<void *>(r.renderer), static_cast<void *>(&ctx),
                static_cast<unsigned long long>(r.monitor),
                static_cast<unsigned long long>(r.model_frame),
                static_cast<unsigned long long>(hyprimate::smoke_evidence::frame(r.monitor, &ctx)), r.event,
                static_cast<unsigned long long>(r.tick), static_cast<unsigned long long>(r.acquisition),
                r.source.x, r.source.y, r.source.w, r.source.h,
                r.bounds.x, r.bounds.y, r.bounds.w, r.bounds.h);
        }
#endif
    }
    if (SHADER && TRANSFORMED && !BLUR_MASK && !canvas.captures_pixels() &&
        std::getenv("HYPRIMATE_CLOTH_RESIZE_TRACE"))
        LOG(Log::INFO, "[hyprimate] cloth resize outer handle={}:{} source={},{},{},{}",
            m_handle.index, m_handle.generation, SOURCE.x, SOURCE.y, SOURCE.w, SOURCE.h);
    if (PAIRED_BLUR) {
        if (!TRANSFORMED || !canvas.matte_layer())
            return {.framebuffer = input.framebuffer, .box = input.box, .success = false};
        m_blur_pair = MappedBlurPair{.context = &ctx, .receipt = m_content_source.receipt,
            .serial = m_content_source.serial, .tick = canvas.paired_tick(), .event = canvas.paired_event(),
            .placement = context, .input_box = input.box, .output_box = CANVAS,
            .native_color = input.framebuffer, .native_shape = canvas.mapped_blur_shape(),
            .color = canvas.layer(), .matte = canvas.matte_layer(), .scale = SCALE,
            .transform = static_cast<std::uint32_t>(context.monitor->m_transform)};
#ifdef HYPRIMATE_DIAGNOSTICS
        if (std::getenv("HYPRIMATE_MAPPED_BLUR_TRACE"))
            LOG(Log::INFO, "[hyprimate] mapped-blur phase=prepared handle={}:{} receipt={} event={} tick={}",
                m_handle.index, m_handle.generation, m_content_source.serial,
                canvas.paired_event(), canvas.paired_tick());
#endif
    }
    return {.framebuffer = canvas.layer(), .box = CANVAS};
}
