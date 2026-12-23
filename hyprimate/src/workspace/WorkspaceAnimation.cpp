#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <drm_fourcc.h>
#include <hyprland/protocols/wlr-layer-shell-unstable-v1.hpp>
#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/animation/WorkspaceAnimationController.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/config/shared/animation/AnimationTree.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/rule/layerRule/LayerRuleApplicator.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/state/LayerState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/desktop/view/Popup.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/managers/input/InputMethodRelay.hpp>
#include <hyprland/src/managers/input/UnifiedWorkspaceSwipeGesture.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/output/MonitorResources.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/SceneResources.hpp>
#include <hyprland/src/render/decorations/IHyprWindowDecoration.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/pass/ClearPassElement.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprland/src/render/pass/TexPassElement.hpp>
#include <hyprland/src/render/scene/SceneSelection.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/state/workspace/PlacementController.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Vector2D.hpp>
#include <hyprutils/memory/UniquePtr.hpp>

#include "gl/CompositorContext.hpp"
#include "gl/FramebufferAllocationState.hpp"
#include "gl/NativeResource.hpp"
#include "gl/RawGlBracket.hpp"
#include "perf/LiveProfiler.hpp"
#include "perf/MonitorIdentity.hpp"
#include "shader/SceneShader.hpp"
#include "workspace/WorkspaceAnimation.hpp"
#include "workspace/WorkspaceCallbackScope.hpp"
#include "workspace/WorkspaceCapture.hpp"
#include "workspace/WorkspaceCapturePlan.hpp"
#include "workspace/WorkspaceCaptureViews.hpp"
#include "workspace/WorkspaceFrame.hpp"
#include "workspace/WorkspaceIdentity.hpp"
#include "workspace/WorkspaceStyleList.hpp"
#include "workspace/WorkspaceProfiling.hpp"
#include "workspace/WorkspaceTurn.hpp"
#include "workspace/WorkspaceAnimationImpl.hpp"

namespace {

    constexpr const char *CHANGE_NAME = "changeWorkspace";
    constexpr const char *CHANGE_SIGNATURE =
        "Monitor::CMonitor::changeWorkspace(Hyprutils::Memory::CSharedPointer<Workspace::"
        "CHLWorkspace> const&, bool, bool, bool)";
    constexpr const char *SPECIAL_NAME = "setSpecialWorkspace";
    constexpr const char *SPECIAL_SIGNATURE =
        "Monitor::CMonitor::setSpecialWorkspace(Hyprutils::Memory::CSharedPointer<Workspace::"
        "CHLWorkspace> const&, bool)";
    constexpr const char *MOVE_NAME = "moveWorkspaceToMonitor";
    constexpr const char *MOVE_SIGNATURE =
        "State::Workspace::CPlacementController::moveWorkspaceToMonitor(Hyprutils::Memory::"
        "CSharedPointer<Workspace::CHLWorkspace>, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, bool, bool, bool) const";
    constexpr const char *SWAP_NAME = "swapActiveWorkspaces";
    constexpr const char *SWAP_SIGNATURE =
        "State::Workspace::CPlacementController::swapActiveWorkspaces(Hyprutils::Memory::"
        "CSharedPointer<Monitor::CMonitor>, Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>) "
        "const";
    constexpr const char *ANIMATE_NAME = "startAnimation";
    constexpr const char *ANIMATE_SIGNATURE =
        "Animation::Workspace::startAnimation(Hyprutils::Memory::CSharedPointer<Workspace::"
        "CHLWorkspace>, Animation::Workspace::eAnimationType, bool, bool, "
        "std::optional<std::__cxx11::basic_string<char, std::char_traits<char>, "
        "std::allocator<char> > >)";
    constexpr const char *RENDER_NAME = "renderAllClientsForWorkspace";
    constexpr const char *RENDER_SIGNATURE =
        "Render::IHyprRenderer::renderAllClientsForWorkspace(Render::CRenderContext&, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, "
        "Hyprutils::Memory::CSharedPointer<Workspace::CHLWorkspace>, "
        "std::chrono::time_point<std::chrono::_V2::steady_clock, std::chrono::duration<long, "
        "std::ratio<1l, 1000000000l> > > const&, Render::eSceneMode, Hyprutils::Math::Vector2D "
        "const&, float const&)";
    constexpr const char *DRAG_NAME = "renderDragIcon";
    constexpr const char *DRAG_SIGNATURE =
        "Render::IHyprRenderer::renderDragIcon(Render::CRenderContext&, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, "
        "std::chrono::time_point<std::chrono::_V2::steady_clock, std::chrono::duration<long, "
        "std::ratio<1l, 1000000000l> > > const&)";
    constexpr const char *BEGIN_RENDER_NAME = "beginRender";
    constexpr const char *BEGIN_RENDER_SIGNATURE =
        "Render::IHyprRenderer::beginRender(Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, "
        "Hyprutils::Math::CRegion&, Render::eRenderMode, "
        "Hyprutils::Memory::CSharedPointer<IHLBuffer>, "
        "Hyprutils::Memory::CSharedPointer<Render::IFramebuffer>, bool, Render::SRenderOptions "
        "const&, std::optional<Monitor::CDamageRing::CTransaction>*)";
    constexpr const char *GESTURE_BEGIN_NAME = "CUnifiedWorkspaceSwipeGesture5begin";
    constexpr const char *GESTURE_BEGIN_SIGNATURE =
        "CUnifiedWorkspaceSwipeGesture::begin(Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>"
        ")";
    // Public end() can be a relative-jump forwarding stub, which Hyprland's
    // current hook trampoline cannot relocate. Hook the native segment body.
    constexpr const char *GESTURE_END_NAME = "CUnifiedWorkspaceSwipeGesture10endSegment";
    constexpr const char *GESTURE_END_SIGNATURE = "CUnifiedWorkspaceSwipeGesture::endSegment()";
    constexpr const char *GESTURE_CANCEL_NAME = "CUnifiedWorkspaceSwipeGesture6cancel";
    constexpr const char *GESTURE_CANCEL_SIGNATURE = "CUnifiedWorkspaceSwipeGesture::cancel()";

    using ChangeFn = void (*)(Monitor::CMonitor *, const PHLWORKSPACE &, bool, bool, bool);
    using SpecialFn = void (*)(Monitor::CMonitor *, const PHLWORKSPACE &, bool);
    using MoveFn = void (*)(
        const State::Workspace::CPlacementController *, PHLWORKSPACE, PHLMONITOR, bool, bool, bool);
    using SwapFn = void (*)(const State::Workspace::CPlacementController *, PHLMONITOR, PHLMONITOR);
    using AnimateFn = void (*)(
        PHLWORKSPACE, Animation::Workspace::eAnimationType, bool, bool, std::optional<std::string>);
    using BlurFn = SP<Render::IFramebuffer> (*)(Render::IHyprRenderer *,
        Render::CRenderContext &,
        SP<Render::IFramebuffer>,
        float,
        const CRegion &,
        const Render::SBlurContext &);
    constexpr const char *BLUR_SIGNATURE =
        "Render::GL::CHyprGLRenderer::blurFramebuffer(Render::CRenderContext&, "
        "Hyprutils::Memory::CSharedPointer<Render::IFramebuffer>, float, "
        "Hyprutils::Math::CRegion const&, Render::SBlurContext const&)";
    using GestureBeginFn = bool (*)(CUnifiedWorkspaceSwipeGesture *, PHLMONITOR);
    using GestureEndFn = bool (*)(CUnifiedWorkspaceSwipeGesture *);
    using GestureVoidFn = void (*)(CUnifiedWorkspaceSwipeGesture *);
    using WindowFn = void (*)(Render::IHyprRenderer *,
        Render::CRenderContext &,
        PHLWINDOW,
        PHLMONITOR,
        const Render::SWindowRenderPresentation &,
        const Time::steady_tp &,
        bool,
        Render::eRenderPassMode,
        bool,
        bool);
    constexpr const char *WINDOW_SIGNATURE =
        "Render::IHyprRenderer::renderWindow(Render::CRenderContext&, "
        "Hyprutils::Memory::CSharedPointer<Desktop::View::CWindow>, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, "
        "Render::SWindowRenderPresentation const&, "
        "std::chrono::time_point<std::chrono::_V2::steady_clock, std::chrono::duration<long, "
        "std::ratio<1l, 1000000000l> > > const&, bool, Render::eRenderPassMode, bool, bool)";

    using LayerFn = void (*)(Render::IHyprRenderer *,
        Render::CRenderContext &,
        PHLLS,
        PHLMONITOR,
        const Time::steady_tp &,
        bool,
        bool,
        bool);
    constexpr const char *LAYER_SIGNATURE =
        "Render::IHyprRenderer::renderLayer(Render::CRenderContext&, "
        "Hyprutils::Memory::CSharedPointer<Desktop::View::CLayerSurface>, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, "
        "std::chrono::time_point<std::chrono::_V2::steady_clock, std::chrono::duration<long, "
        "std::ratio<1l, 1000000000l> > > const&, bool, bool, bool)";

    struct NativeHudFacts {
        bool retiring_shell = false;
    };

    NativeHudFacts native_hud_facts(const PHLMONITOR &monitor) {
        NativeHudFacts facts;
        for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
            facts.retiring_shell = facts.retiring_shell ||
                                   (fadeout != nullptr && fadeout->monitor().lock() == monitor &&
                                       !fadeout->done() && fadeout->alpha() > 0.F &&
                                       fadeout->source().type == Desktop::eFadeoutSource::LAYER &&
                                       fadeout->plane() != Desktop::FADEOUT_PLANE_LAYER_BACKGROUND);
        }
        return facts;
    }

    bool native_hud_safe(const PHLMONITOR &monitor) {
        return hyprimate::workspace::capture_hud_safe(native_hud_facts(monitor).retiring_shell);
    }

    hyprimate::workspace::CaptureSafetyFacts scene_facts() {
        hyprimate::workspace::CaptureSafetyFacts facts;
        facts.session_available = g_pSessionLockManager != nullptr;
        facts.locked = g_pSessionLockManager != nullptr && g_pSessionLockManager->isSessionLocked();
        facts.input_available = g_pInputManager != nullptr;
        facts.exclusive_input =
            g_pInputManager != nullptr && !g_pInputManager->m_exclusiveKeyboardLSes.empty();
        facts.input_method = g_pInputManager != nullptr &&
                             g_pInputManager->m_relay.m_inputMethod.lock() != nullptr &&
                             g_pInputManager->m_relay.getFocusedTextInput() != nullptr;
        const auto FOCUS = Desktop::focusState();
        facts.non_window_focus =
            FOCUS != nullptr && FOCUS->surface() != nullptr && FOCUS->window() == nullptr;
        // Include inactive, unmapped and fading views: retained pixels can outlive
        // native screenshare masks at their original output coordinates.
        for (const auto &window : Desktop::windowState()->windows()) {
            facts.protected_content = facts.protected_content ||
                                      window->m_ruleApplicator->noScreenShare().valueOrDefault();
        }
        for (const auto &layer : Desktop::layerState()->layers()) {
            facts.protected_content = facts.protected_content ||
                                      layer->m_ruleApplicator->noScreenShare().valueOrDefault();
        }
        for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
            if (fadeout == nullptr || fadeout->monitor().lock() == nullptr) {
                facts.invalid_fadeout = true;
                continue;
            }
            const auto SOURCE = fadeout->source();
            facts.protected_content = facts.protected_content || SOURCE.noScreenShare;
            const auto FRAMEBUFFER = fadeout->framebuffer();
            facts.invalid_fadeout = facts.invalid_fadeout ||
                                    (SOURCE.type != Desktop::eFadeoutSource::WINDOW &&
                                        SOURCE.type != Desktop::eFadeoutSource::LAYER) ||
                                    FRAMEBUFFER == nullptr || !FRAMEBUFFER->isAllocated() ||
                                    FRAMEBUFFER->getTexture() == nullptr ||
                                    !std::isfinite(fadeout->alpha());
        }
        return facts;
    }


    void *exact_symbol(const std::vector<SFunctionMatch> &matches, const char *signature) {
        void *result = nullptr;
        int count = 0;
        for (const auto &match : matches) {
            if (match.demangled == signature) {
                result = match.address;
                ++count;
            }
        }
        return count == 1 ? result : nullptr;
    }



}  // namespace

std::optional<std::uint32_t> workspace_animation_detail::numbered(const PHLWORKSPACE &workspace) {
    if (!workspace) {
        return std::nullopt;
    }
    return workspace->numberedID();
}

bool workspace_animation_detail::safe_scene() {
    return hyprimate::workspace::capture_scene_safe(scene_facts());
}


namespace {
    CWorkspaceAnimation::Impl *active() {
        return CWorkspaceAnimation::Impl::s_active;
    }



    template <typename Fn>
    Fn original(CFunctionHook *hook) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland exposes original
        // hook functions as void pointers.
        return reinterpret_cast<Fn>(hook != nullptr ? hook->m_original : nullptr);
    }

    // Capture boundaries reset only alpha to record foreground coverage for
    // built-in styles. RGB already contains the complete scene, including each
    // endpoint's own wallpaper. Expose that RGB as opaque to both raw and helper
    // shader samplers without copying pixels or discarding fallback coverage.
    class OpaqueEndpointSamples {
      public:
        explicit OpaqueEndpointSamples(std::array<GLuint, 2> textures) : m_textures(textures) {
            with_bound_textures([&](std::size_t index) {
                glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, &m_alpha[index]);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
            });
        }
        ~OpaqueEndpointSamples() {
            with_bound_textures([&](std::size_t index) {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, m_alpha[index]);
            });
        }
        OpaqueEndpointSamples(const OpaqueEndpointSamples &) = delete;
        OpaqueEndpointSamples &operator=(const OpaqueEndpointSamples &) = delete;

      private:
        void with_bound_textures(const auto &operation) const {
            GLint previous = 0;
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
            for (std::size_t index = 0; index < m_textures.size(); ++index) {
                glBindTexture(GL_TEXTURE_2D, m_textures[index]);
                operation(index);
            }
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
        }

        std::array<GLuint, 2> m_textures;
        std::array<GLint, 2> m_alpha{};
    };

    bool workspace_on_output(const PHLWORKSPACE &workspace, const PHLMONITOR &monitor) {
        return workspace && workspace->m_monitor.lock() == monitor;
    }

    bool workspace_output_context(const Render::CRenderContext &ctx, const PHLMONITOR &monitor) {
        if (!monitor || !ctx.active() || ctx.m_mode != Render::RENDER_MODE_NORMAL ||
            ctx.m_data.pMonitor.lock() != monitor || !ctx.m_data.currentFB || !ctx.m_data.outFB ||
            ctx.m_data.currentFB->m_size != monitor->m_transformedSize) return false;
        const auto scene = ctx.m_data.currentFB->imageDescription();
        const auto expected = monitor->workBufferImageDescription();
        return scene && expected && scene->value() == expected->value();
    }

    bool debug_pass_enabled() {
        static const auto DEBUG_PASS = CConfigValue<Config::INTEGER>("debug:pass");
        return *DEBUG_PASS != 0;
    }
    template <class Context>
    bool live_layer_context(const Context &ctx) {
        // Newer compositors can route pass elements into a collecting window
        // group even when currentPass() points at our local pass.
        if constexpr (requires { ctx.m_compositionGroup; }) {
            if (ctx.m_compositionGroup != 0) return false;
        }
        return ctx.m_backdropCaptures.empty() && !ctx.m_data.renderingTransformedSource &&
            ctx.m_data.renderModif.modifs.empty() && ctx.m_data.clipBox.empty();
    }

    // The renderer reuses its context and work buffers. A serial, reset at each
    // normal RENDER_BEGIN, distinguishes their use in this output submission.
    struct OutputSubmission {
        std::uint64_t serial = 0;
        std::uint64_t replacement = 0;
        Render::CRenderContext *context = nullptr;
        PHLMONITORREF monitor;
        WP<Aquamarine::IOutput> output;
        WP<Aquamarine::IBuffer> buffer;
        WP<Render::IRenderbuffer> renderbuffer;
        WP<Render::IFramebuffer> work;
        WP<Render::IFramebuffer> out;
        bool native_queued = false;
    };
    OutputSubmission output_submission;
    std::uint64_t output_serial = 0;

    bool same_output_submission(Render::CRenderContext &ctx, const PHLMONITOR &monitor,
        std::uint64_t serial, const Render::CRenderPass *expected_pass = nullptr) {
        const auto &s = output_submission;
        return serial && s.serial == serial && s.context == &ctx && s.monitor.lock() == monitor &&
            monitor && monitor->m_enabled && monitor->m_output == s.output.lock() &&
            ctx.m_currentBuffer && ctx.m_currentBuffer == s.buffer.lock() &&
            ctx.m_currentRenderbuffer && ctx.m_currentRenderbuffer == s.renderbuffer.lock() &&
            ctx.m_data.mainFB && ctx.m_data.mainFB == s.work.lock() &&
            ctx.m_data.currentFB == s.work.lock() && ctx.m_data.outFB == s.out.lock() &&
            &Render::IHyprRenderer::currentPass(ctx) == (expected_pass ? expected_pass : &ctx.m_pass) &&
            workspace_output_context(ctx, monitor);
    }
    bool background_fadeout(const PHLMONITOR &monitor) {
        return std::ranges::any_of(Desktop::fadingOutState()->fadeouts(), [&](const auto &fadeout) {
            return fadeout && fadeout->monitor().lock() == monitor && !fadeout->done() &&
                fadeout->alpha() > 0.F && fadeout->plane() == Desktop::FADEOUT_PLANE_LAYER_BACKGROUND;
        });
    }



    hyprimate::workspace::WorkspaceViewGeneration view_generation(
        const hyprimate::workspace::WorkspaceCapture &capture) {
        return {.receipt = capture.shader_receipt, .identity = capture.identity,
            .endpoint = capture.endpoint};
    }

    hyprimate::workspace::WorkspaceCapture stack_view_capture(
        const hyprimate::workspace::WorkspaceCapture &current,
        const CWorkspaceAnimation::Impl::MonitorState::CaptureBlend &blend, float mix) {
        auto result = current;
        result.previous = blend.stale;
        result.live_mix = mix;
        return result;
    }




    // Hook trampolines below must match Hyprland's original signatures exactly (ABI), so their
    // smart-pointer and optional parameters stay by value.
    // NOLINTBEGIN(performance-unnecessary-value-param)
    SP<Render::IFramebuffer> hook_blur(Render::IHyprRenderer *renderer,
        Render::CRenderContext &ctx,
        SP<Render::IFramebuffer> source,
        float strength,
        const CRegion &damage,
        const Render::SBlurContext &context) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<BlurFn>(manager != nullptr ? manager->m_blur_hook : nullptr);
        if (function == nullptr) {
            return nullptr;
        }
        if (manager != nullptr && manager->m_capturing != nullptr &&
            manager->m_capturing->wallpaper_captured && source &&
            source->m_size == manager->m_capturing->source->m_size) {
            const auto BACKDROP = manager->m_capturing->opaque_backdrop;
            if (!copy_capture(source,
                    BACKDROP,
                    Coverage::OpaqueTarget,
                    false,
                    std::nullopt,
                    CopySource::BorrowedNative)) {
                manager->m_capturing->wallpaper_captured = false;
                manager->m_capturing->capture_failed = true;
                return nullptr;
            }
            const auto RESULT = function(renderer, ctx, BACKDROP, strength, damage, context);
            if (!RESULT) {
                manager->m_capturing->capture_failed = true;
            }
            return RESULT;
        }
        return function(renderer, ctx, source, strength, damage, context);
    }

    void hook_layer(Render::IHyprRenderer *renderer,
        Render::CRenderContext &ctx,
        PHLLS layer,
        PHLMONITOR monitor,
        const Time::steady_tp &now,
        bool popups,
        bool lockscreen,
        bool workspace_scene) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        const auto ORIGINAL =
            original<LayerFn>(manager != nullptr ? manager->m_layer_hook : nullptr);
        if (ORIGINAL == nullptr) {
            return;
        }
        // Capture only the world. Native layer drawing bakes blur RGB into the
        // target before coverage alpha is recorded; subtracting wallpaper later
        // cannot make that old blur sample the animated planetary scene.
        if (manager != nullptr && manager->m_capture_depth > 0 && layer != nullptr &&
            !hyprimate::workspace::CaptureSession{manager->capture_features()}.include_layer(
                {.background = layer->m_layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
                    .popup = popups})) {
            return;
        }
        // Copy ABI owners: optimized native callers may lend their argument slots.
        ORIGINAL(renderer, ctx, layer, monitor, now, popups, lockscreen, workspace_scene);
    }

    void hook_change(Monitor::CMonitor *self,
        const PHLWORKSPACE &workspace,
        bool internal,
        bool no_mouse_move,
        bool no_focus) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<ChangeFn>(manager != nullptr ? manager->m_change_hook : nullptr);
        if (function == nullptr) {
            return;
        }
        const auto MONITOR = self->m_self.lock();
        const auto PREVIOUS = workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL
                                  ? workspace->m_monitor.lock()
                                  : PHLMONITOR{};
        const bool SPECIAL_TARGET =
            workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL;
        if (manager != nullptr && manager->m_window_planes &&
            (!manager->burn_window_planes_allowed(MONITOR, SPECIAL_TARGET) ||
                (PREVIOUS && !manager->burn_window_planes_allowed(PREVIOUS, SPECIAL_TARGET)))) {
            if (SPECIAL_TARGET || manager->special_workspace_in_native_scene()) {
                manager->decline_all_burn_transitions();
            } else {
                manager->decline_burn_transition({MONITOR, PREVIOUS});
            }
            function(self, workspace, internal, no_mouse_move, no_focus);
            return;
        }
        if (manager != nullptr && workspace) {
            const auto &NORMAL =
                SPECIAL_TARGET ? self->m_activeWorkspace : workspace;
            const auto &SPECIAL =
                SPECIAL_TARGET ? workspace : self->m_activeSpecialWorkspace;
            if (!manager->transition_destination_allowed(MONITOR, NORMAL, SPECIAL)) {
                manager->cancel_transition(MONITOR);
                function(self, workspace, internal, no_mouse_move, no_focus);
                return;
            }
        }
        if (manager == nullptr || !manager->request_enabled() || !workspace ||
            workspace == self->m_activeWorkspace || workspace == self->m_activeSpecialWorkspace) {
            function(self, workspace, internal, no_mouse_move, no_focus);
            return;
        }
        manager->mutate({MONITOR, PREVIOUS},
            [&] { function(self, workspace, internal, no_mouse_move, no_focus); });
    }

    void hook_special(Monitor::CMonitor *self, const PHLWORKSPACE &workspace, bool no_focus) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<SpecialFn>(manager != nullptr ? manager->m_special_hook : nullptr);
        if (function == nullptr) {
            return;
        }
        const auto MONITOR = self->m_self.lock();
        const auto PREVIOUS = workspace ? workspace->m_monitor.lock() : PHLMONITOR{};
        if (manager != nullptr && manager->m_window_planes &&
            (!manager->burn_window_planes_allowed(MONITOR, workspace != nullptr) ||
                (PREVIOUS && !manager->burn_window_planes_allowed(PREVIOUS, workspace != nullptr)))) {
            if (workspace || manager->special_workspace_in_native_scene()) {
                manager->decline_all_burn_transitions();
            } else {
                manager->decline_burn_transition({MONITOR, PREVIOUS});
            }
            function(self, workspace, no_focus);
            return;
        }
        if (manager != nullptr &&
            !manager->transition_destination_allowed(MONITOR, self->m_activeWorkspace, workspace)) {
            manager->cancel_transition(MONITOR);
            function(self, workspace, no_focus);
            return;
        }
        if (manager == nullptr || !manager->request_enabled() ||
            workspace == self->m_activeSpecialWorkspace) {
            function(self, workspace, no_focus);
            return;
        }
        manager->mutate({MONITOR, PREVIOUS}, [&] { function(self, workspace, no_focus); });
    }

    void hook_move(const State::Workspace::CPlacementController *self,
        PHLWORKSPACE workspace,
        PHLMONITOR monitor,
        bool no_warp,
        bool carry_focus,
        bool replace) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<MoveFn>(manager != nullptr ? manager->m_move_hook : nullptr);
        if (function == nullptr) {
            return;
        }
        const auto OLD_MONITOR = workspace ? workspace->m_monitor.lock() : PHLMONITOR{};
        const bool SPECIAL_TARGET =
            workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL;
        if (manager != nullptr && manager->m_window_planes &&
            (!manager->burn_window_planes_allowed(OLD_MONITOR, SPECIAL_TARGET) ||
                !manager->burn_window_planes_allowed(monitor, SPECIAL_TARGET))) {
            if (SPECIAL_TARGET || manager->special_workspace_in_native_scene()) {
                manager->decline_all_burn_transitions();
            } else {
                manager->decline_burn_transition({OLD_MONITOR, monitor});
            }
            function(self, workspace, monitor, no_warp, carry_focus, replace);
            return;
        }
        if (manager != nullptr && !manager->m_admit_turns) {
            const auto *OLD_TURN = manager->turn(OLD_MONITOR);
            const auto *NEW_TURN = manager->turn(monitor);
            if ((OLD_TURN && OLD_TURN->active()) || (NEW_TURN && NEW_TURN->active())) {
                manager->decline_burn_transition({OLD_MONITOR, monitor});
                function(self, workspace, monitor, no_warp, carry_focus, replace);
                return;
            }
        }
        if (manager == nullptr || !manager->request_enabled()) {
            function(self, workspace, monitor, no_warp, carry_focus, replace);
            return;
        }
        manager->mutate({OLD_MONITOR, monitor},
            [&] { function(self, workspace, monitor, no_warp, carry_focus, replace); });
    }

    void hook_swap(
        const State::Workspace::CPlacementController *self, PHLMONITOR first, PHLMONITOR second) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<SwapFn>(manager != nullptr ? manager->m_swap_hook : nullptr);
        if (function == nullptr) {
            return;
        }
        if (manager != nullptr && manager->m_window_planes &&
            (!manager->burn_window_planes_allowed(first) ||
                !manager->burn_window_planes_allowed(second))) {
            if (manager->special_workspace_in_native_scene()) {
                manager->decline_all_burn_transitions();
            } else {
                manager->decline_burn_transition({first, second});
            }
            function(self, first, second);
            return;
        }
        if (manager != nullptr && !manager->m_admit_turns) {
            const auto *FIRST_TURN = manager->turn(first);
            const auto *SECOND_TURN = manager->turn(second);
            if ((FIRST_TURN && FIRST_TURN->active()) || (SECOND_TURN && SECOND_TURN->active())) {
                manager->decline_burn_transition({first, second});
                function(self, first, second);
                return;
            }
        }
        if (manager == nullptr || !manager->request_enabled()) {
            function(self, first, second);
            return;
        }
        manager->mutate({first, second}, [&] { function(self, first, second); });
    }

    void hook_animate(PHLWORKSPACE workspace,
        Animation::Workspace::eAnimationType type,
        bool left,
        bool instant,
        std::optional<std::string> style) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = original<AnimateFn>(manager != nullptr ? manager->m_animate_hook : nullptr);
        if (function == nullptr) {
            return;
        }
        // Still let Hyprland establish its incoming/outgoing workspace state and callbacks.
        // Suppressing the call entirely leaves previously hidden workspaces transparent or
        // offset; instant completion avoids a competing native animation.
        const auto MONITOR = workspace ? workspace->m_monitor.lock() : PHLMONITOR{};
        auto *staged = manager != nullptr && workspace
                           ? manager->staged_mutation(MONITOR)
                           : nullptr;
        if (manager != nullptr && manager->m_window_planes &&
            !manager->burn_window_planes_allowed(
                MONITOR, workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL)) {
            if ((workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL) ||
                manager->special_workspace_in_native_scene()) {
                manager->decline_all_burn_transitions();
            } else {
                manager->decline_burn_transition({MONITOR});
            }
            staged = nullptr;
        }
        const bool INCOMING = type == Animation::Workspace::ANIMATION_TYPE_IN;
        if (staged != nullptr && !instant && manager->m_native_direction &&
            (INCOMING || !staged->native_direction)) {
            std::string_view effective_style;
            if (style) {
                effective_style = *style;
            } else if (const auto &TREE = Config::animationTree()) {
                const bool SPECIAL = workspace->type() == Workspace::eWorkspaceType::SPECIAL;
                const char *leaf = INCOMING ? "workspacesIn" : "workspacesOut";
                if (SPECIAL) {
                    leaf = INCOMING ? "specialWorkspaceIn" : "specialWorkspaceOut";
                }
                const auto NODE = TREE->getAnimationPropertyConfig(leaf);
                const auto VALUES = NODE ? NODE->pValues.lock() : nullptr;
                if (VALUES) {
                    effective_style = VALUES->internalStyle;
                }
            }
            staged->native_direction =
                hyprimate::workspace::animation_direction(left, effective_style);
        }
        if (staged != nullptr) {
            staged = manager->staged_mutation(MONITOR);
        }
        if (manager != nullptr && MONITOR &&
            !manager->transition_destination_allowed(MONITOR, manager->composition_id(MONITOR))) {
            manager->cancel_transition(MONITOR);
            staged = nullptr;
        }
        const bool SUPPRESSED = staged != nullptr;
        if (manager != nullptr && manager->m_turns.enabled() && !SUPPRESSED && !instant &&
            manager->m_mutation_depth == 0 && manager->m_capture_depth == 0 && workspace) {
            LOG(Log::DEBUG,
                "[hyprimate] workspace native-animation-unintercepted workspace={} type={}",
                workspace->addressableName(),
                static_cast<int>(type));
        }
        function(workspace, type, left, instant || SUPPRESSED, std::move(style));
    }

    void hook_render(Render::IHyprRenderer *renderer,
        Render::CRenderContext &ctx,
        PHLMONITOR monitor,
        PHLWORKSPACE workspace,
        const Time::steady_tp &now,
        Render::eSceneMode mode,
        const Vector2D &translate,
        const float &scale) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = manager != nullptr ? manager->render_original() : nullptr;
        if (function == nullptr) {
            return;
        }
        if (manager != nullptr && mode == Render::eSceneMode::MONITOR &&
            manager->m_capture_depth == 0 && !ctx.m_renderingCapture &&
            !ctx.m_renderingSnapshot && !ctx.readOnlyEffects() &&
            same_output_submission(ctx, monitor, output_submission.serial)) {
            const auto serial = output_submission.serial;
            const auto ticket = manager->queue(ctx, monitor, now, serial);
            if (ticket && same_output_submission(ctx, monitor, serial) &&
                !output_submission.native_queued && !output_submission.replacement) {
                output_submission.replacement = ticket;
                if (auto drag = manager->drag_original(); drag != nullptr) {
                    drag(renderer, ctx, monitor, now);
                }
                return;
            }
            if (same_output_submission(ctx, monitor, serial)) {
                output_submission.native_queued = true;
                output_submission.replacement = 0;
            }
        }
        function(renderer, ctx, monitor, workspace, now, mode, translate, scale);
    }

    void hook_drag(Render::IHyprRenderer *renderer,
        Render::CRenderContext &ctx,
        PHLMONITOR monitor,
        const Time::steady_tp &now) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function = manager != nullptr ? manager->drag_original() : nullptr;
        if (function == nullptr || (manager != nullptr && manager->m_capture_depth > 0)) {
            return;
        }
        function(renderer, ctx, monitor, now);
    }

    bool hook_gesture_begin(CUnifiedWorkspaceSwipeGesture *gesture, PHLMONITOR monitor) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function =
            original<GestureBeginFn>(manager != nullptr ? manager->m_gesture_begin_hook : nullptr);
        if (function == nullptr) {
            return false;
        }
        if (manager != nullptr && manager->request_enabled()) {
            manager->capture_gesture(monitor);
        }
        const auto gesture_revision = manager ? manager->m_gesture_revision : 0;
        const bool BEGUN = function(gesture, monitor);
        if (!BEGUN && manager != nullptr && manager->m_gesture_revision == gesture_revision) {
            manager->clear_gesture();
        }
        return BEGUN;
    }
    // NOLINTEND(performance-unnecessary-value-param)

    bool hook_gesture_end(CUnifiedWorkspaceSwipeGesture *gesture) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function =
            original<GestureEndFn>(manager != nullptr ? manager->m_gesture_end_hook : nullptr);
        // Detach the outgoing gesture before native code can begin another one.
        if (manager != nullptr) {
            manager->clear_gesture();
        }
        return function != nullptr ? function(gesture) : false;
    }

    void hook_gesture_cancel(CUnifiedWorkspaceSwipeGesture *gesture) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        auto function =
            original<GestureVoidFn>(manager != nullptr ? manager->m_gesture_cancel_hook : nullptr);
        if (manager != nullptr) {
            manager->clear_gesture();
        }
        if (function != nullptr) {
            function(gesture);
        }
    }

    // Preserve native backdrop RGB for blur and glass effects, while recording foreground
    // coverage in alpha. The final shader can remove the wallpaper contribution exactly.
    class CWorkspaceWallpaperPass final : public IPassElement {
      public:
        CWorkspaceWallpaperPass(SP<Render::IFramebuffer> target,
            bool &captured,
            bool *failed = nullptr,
            bool reset = true,
            std::optional<CBox> crop = std::nullopt,
            const WorkspaceCaptureScope *capture = nullptr,
            hyprimate::workspace::CaptureSession *policy = nullptr,
            std::optional<hyprimate::workspace::CaptureBoundary> boundary = std::nullopt,
            bool *wallpaper_comparable = nullptr)
            : m_target(std::move(target)),
              m_captured(&captured),
              m_failed(failed),
              m_reset(reset),
              m_crop(crop),
              m_capture(capture), m_policy(policy), m_boundary(boundary),
              m_wallpaper_comparable(wallpaper_comparable) {
        }

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            if (m_capture && m_capture != WorkspaceCaptureScope::current_session(ctx)) {
                if (m_policy && m_boundary) m_policy->copied(*m_boundary, false);
                if (m_failed) *m_failed = true;
                return {};
            }
            *m_captured = copy_capture(ctx.m_data.currentFB,
                m_target,
                m_reset ? Coverage::ResetSource : Coverage::Preserve,
                false,
                m_crop,
                m_capture ? CopySource::VerifiedBorrowedNative : CopySource::BorrowedNative);
            if (m_policy && m_boundary) m_policy->copied(*m_boundary, *m_captured);
            if (m_wallpaper_comparable) {
                *m_wallpaper_comparable = *m_captured && m_capture &&
                    !m_capture->wallpaper_replayed() &&
                    !background_fadeout(ctx.m_data.pMonitor.lock());
            }
            if (!*m_captured && m_failed != nullptr) {
                *m_failed = true;
            }
            return {};
        }
        bool needsLiveBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool needsPrecomputeBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool undiscardable(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        bool disableSimplification(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        bool requiresFullDamage(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        const char *passName() override {
            return "hyprimate-workspace-wallpaper";
        }
        ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        SP<Render::IFramebuffer> m_target;
        bool *m_captured;
        bool *m_failed;
        bool m_reset;
        std::optional<CBox> m_crop;
        const WorkspaceCaptureScope *m_capture;
        hyprimate::workspace::CaptureSession *m_policy;
        std::optional<hyprimate::workspace::CaptureBoundary> m_boundary;
        bool *m_wallpaper_comparable;
    };

    void read_window_capture_details(hyprimate::workspace::CaptureWindowFacts &facts,
        const PHLWINDOW &window,
        const PHLMONITOR &monitor,
        bool decorate) {
        if (facts.popup_pass) {
            if (const auto HEAD = window->popupHead(); HEAD != nullptr) {
                HEAD->breadthfirst(
                    [&](const WP<Desktop::View::CPopup> &weak, void * /*unused*/) {
                        const auto POPUP = weak.lock();
                        facts.visible_popup =
                            facts.visible_popup || (POPUP != nullptr && POPUP->mapped());
                    },
                    nullptr);
            }
            if (decorate) {
                for (const auto &decoration : window->presentation().decorations()) {
                    facts.overlay = facts.overlay ||
                                    decoration->getDecorationLayer() == DECORATION_LAYER_OVERLAY;
                }
            }
        }
        const auto BOX = window->effects().transformedExtents(window->getFullWindowBoundingBox());
        facts.bounds = {.left = (BOX.x - monitor->m_position.x) * monitor->m_scale,
            .top = (BOX.y - monitor->m_position.y) * monitor->m_scale,
            .right = (BOX.x + BOX.width - monitor->m_position.x) * monitor->m_scale,
            .bottom = (BOX.y + BOX.height - monitor->m_position.y) * monitor->m_scale};
        facts.output_width = monitor->m_transformedSize.x;
        facts.output_height = monitor->m_transformedSize.y;
    }

    void prepare_window_capture_target(CWorkspaceAnimation::Impl &manager,
        CWorkspaceAnimation::Impl::MonitorState &entry,
        const PHLMONITOR &monitor,
        SP<Render::IFramebuffer> &target,
        const Vector2D &extent) {
        const auto PLAN = hyprimate::workspace::capture_target_plan({.present = target != nullptr,
            .matching_extent = target != nullptr && target->m_size == extent});
        if (PLAN.release) {
            entry.allocated_bytes -= framebuffer_bytes(target);
            target.reset();
        }
        if (PLAN.allocate) {
            target = manager.allocate_capture(entry, monitor, extent);
        }
    }

    // Hook trampoline: must match Hyprland's original signature exactly (ABI).
    // NOLINTBEGIN(performance-unnecessary-value-param)
    void hook_window(Render::IHyprRenderer *renderer,
        Render::CRenderContext &ctx,
        PHLWINDOW window,
        PHLMONITOR monitor,
        const Render::SWindowRenderPresentation &presentation,
        const Time::steady_tp &now,
        bool decorate,
        Render::eRenderPassMode pass,
        bool ignore_position,
        bool standalone) {
        auto *manager = active();
        const hyprimate::workspace::WorkspaceHookLifetime::Scope scope{manager};
        const auto ORIGINAL =
            original<WindowFn>(manager != nullptr ? manager->m_window_hook : nullptr);
        if (ORIGINAL == nullptr) {
            return;
        }
        auto *entry = manager != nullptr ? manager->m_capturing : nullptr;
        auto *frame = entry != nullptr ? entry->capturing_frame : nullptr;
        hyprimate::workspace::CaptureWindowFacts facts;
        facts.present = window != nullptr;
        facts.mapped = window != nullptr && window->mapped();
        facts.hidden = window != nullptr && window->isHidden();
        facts.visible = presentation.alphaVisible;
        facts.popup_pass = pass == Render::RENDER_PASS_POPUP;
        if (frame == nullptr || entry->capture_failed ||
            !entry->capture_policy.needs_window_details(facts)) {
            ORIGINAL(renderer,
                ctx,
                window,
                monitor,
                presentation,
                now,
                decorate,
                pass,
                ignore_position,
                standalone);
            return;
        }
        read_window_capture_details(facts, window, monitor, decorate);
        SP<Render::IFramebuffer> accumulated;
        std::optional<CBox> crop;
        const auto BOUNDARY = [&](const SP<Render::IFramebuffer> &target,
                                  std::optional<CBox> region = std::nullopt) {
            const auto *capture = manager->m_package_item_scene ?
                WorkspaceCaptureScope::current_session(ctx) : nullptr;
            if (manager->m_package_item_scene && !capture) {
                entry->capture_failed = true;
                return;
            }
            Render::IHyprRenderer::addPassElement(ctx,
                makeUnique<CWorkspaceWallpaperPass>(
                    target, entry->wallpaper_captured, &entry->capture_failed, true, region, capture));
        };
        const auto PLAN = entry->capture_policy.window(facts);
        if (PLAN.crop.has_value()) {
            crop = CBox{PLAN.crop->x, PLAN.crop->y, PLAN.crop->width, PLAN.crop->height};
            const auto SIZE = monitor->m_transformedSize;
            if (frame->floating == nullptr) {
                frame->floating =
                    std::make_shared<std::vector<hyprimate::workspace::WorkspaceFloating>>();
            }
            if (frame->floating->size() <= entry->floating_used) {
                frame->floating->emplace_back();
            }
            auto &item = (*frame->floating)[entry->floating_used++];
            const Vector2D EXTENT{crop->width, crop->height};
            prepare_window_capture_target(*manager, *entry, monitor, item.layer.backdrop, EXTENT);
            prepare_window_capture_target(
                *manager, *entry, monitor, item.layer.accumulated, EXTENT);
            if (item.layer.accumulated == nullptr || item.layer.backdrop == nullptr) {
                entry->capture_failed = true;
            } else {
                accumulated = item.layer.accumulated;
                // Retain the framebuffer, not a vector element across native callbacks.
                item.identity = (manager->m_window_identities.get(window, PHLWINDOW{}) * 4) +
                                static_cast<std::int64_t>(pass);
                item.rect = {crop->x / SIZE.x,
                    crop->y / SIZE.y,
                    crop->width / SIZE.x,
                    crop->height / SIZE.y};
                item.order = static_cast<double>(entry->floating_used - 1);
                BOUNDARY(item.layer.backdrop, crop);
            }
        }
        ORIGINAL(renderer,
            ctx,
            window,
            monitor,
            presentation,
            now,
            decorate,
            pass,
            ignore_position,
            standalone);
        if (accumulated != nullptr) {
            BOUNDARY(accumulated, crop);
        }
    }
    // NOLINTEND(performance-unnecessary-value-param)

    // Pass analysis has already determined native optimized-blur demand when
    // draw runs. Refresh its real compositor cache here, never before the scene
    // texture and never from the preceding frame's wallpaper/HUD.
    class CWorkspaceHudBlurPass final : public IPassElement {
      public:
        using Turn = hyprimate::workspace::WorkspaceTurn<CWorkspaceAnimation::Impl::TurnPort>;
        CWorkspaceHudBlurPass(const std::shared_ptr<Turn> &turn, PHLMONITOR monitor,
            bool invalidate, bool *local_preblur = nullptr)
            : m_turn(turn),
              m_monitor(std::move(monitor)),
              m_revision(turn->revision()),
              m_invalidate(invalidate),
              m_local_preblur(local_preblur) {
        }
        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            // Metadata restoration may still run after cancellation, but never after shutdown.
            if (!active() || ctx.m_data.pMonitor.lock() != m_monitor) {
                return {};
            }
            const auto RESOURCES = ctx.sceneResources();
            if (m_invalidate) {
                // completePreBlur clears dirty/queued. Invalidate after every
                // HUD reader, so the first ordinary scene regenerates wallpaper
                // blur rather than reusing planetary pixels.
                if (RESOURCES) {
                    RESOURCES->setBlurDirty(true);
                    RESOURCES->setBlurQueued(true);
                } else {
                    ctx.m_data.pMonitor->m_blurFBDirty = true;
                    ctx.m_data.pMonitor->m_blurFBShouldRender = true;
                }
                return {};
            }
            const auto turn = m_turn.lock();
            auto *owner = active();
            if (!owner || !turn || owner->turn(m_monitor) != turn.get() ||
                turn->revision() != m_revision || !turn->active() || !safe_scene() ||
                !native_hud_safe(m_monitor) || ctx.m_data.pMonitor.lock() != m_monitor ||
                !Turn::queue_context({.monitor = true,
                    .capture_depth = owner->m_capture_depth,
                    .capture = ctx.m_renderingCapture,
                    .snapshot = ctx.m_renderingSnapshot,
                    .read_only = ctx.readOnlyEffects()})) {
                return {};
            }
            const bool QUEUED =
                RESOURCES ? RESOURCES->blurQueued() : ctx.m_data.pMonitor->m_blurFBShouldRender;
            if (QUEUED) {
                const CRegion DAMAGE{CBox{{}, ctx.m_data.pMonitor->m_transformedSize}};
                g_pHyprRenderer->preBlurForCurrentMonitor(ctx, DAMAGE);
                if (m_local_preblur &&
                    !(RESOURCES ? RESOURCES->blurQueued() : m_monitor->m_blurFBShouldRender)) {
                    *m_local_preblur = true;
                }
            }
            return {};
        }
        bool needsLiveBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool needsPrecomputeBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool undiscardable(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        bool disableSimplification(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        bool requiresFullDamage(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        const char *passName() override {
            return "hyprimate-workspace-native-hud-blur";
        }
        ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        std::weak_ptr<Turn> m_turn;
        PHLMONITOR m_monitor;
        std::uint64_t m_revision;
        bool m_invalidate;
        bool *m_local_preblur;
    };

    class CWorkspacePresentationPass final : public IPassElement {
      public:
        CWorkspacePresentationPass(std::uint64_t ticket,
            std::uint64_t output_serial,
            Render::CRenderContext &ctx,
            PHLMONITOR monitor,
            const std::shared_ptr<hyprimate::workspace::WorkspaceTurn<CWorkspaceAnimation::Impl::TurnPort>> &turn,
            const std::shared_ptr<CWorkspaceAnimation::Impl::MonitorState> &entry,
            const Time::steady_tp &now,
            bool live_layers,
            hyprimate::workspace::WorkspaceFrame frame,
            bool matching_wallpaper,
            CWorkspaceAnimation::Impl::FrameFeedback feedback,
            hyprimate::perf::Key key)
            : m_ticket(ticket),
              m_output_serial(output_serial),
              m_monitor(std::move(monitor)),
              m_output(m_monitor->m_output),
              m_context(&ctx),
              m_current_fb(ctx.m_data.currentFB),
              m_out_fb(ctx.m_data.outFB),
              m_turn(turn),
              m_entry(entry),
              m_effect_required(entry->effect_required),
              m_revision(turn->revision()),
              m_lifecycle(entry->port.owner->m_lifecycle),
              m_composition(entry->port.owner->composition_id(m_monitor)),
              m_now(now),
              m_live_layers(live_layers),
              m_frame(std::move(frame)),
              m_matching_wallpaper(matching_wallpaper),
              m_feedback(std::move(feedback)),
              m_key(key) {
        }

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            const auto owner_pin = active() ? active()->shared_from_this() : nullptr;
            bool authored_drawn = false;
            using Turn = hyprimate::workspace::WorkspaceTurn<CWorkspaceAnimation::Impl::TurnPort>;
            const auto CURRENT = [&]() -> Turn * {
                auto *owner = active();
                if (!owner || owner->m_style_draw_depth != 0 ||
                    !same_output_submission(ctx, m_monitor, m_output_serial) ||
                    output_submission.native_queued || output_submission.replacement != m_ticket ||
                    !Turn::queue_context({.monitor = ctx.m_data.pMonitor.lock() == m_monitor,
                        .capture_depth = owner->m_capture_depth,
                        .capture = ctx.m_renderingCapture,
                        .snapshot = ctx.m_renderingSnapshot,
                        .read_only = ctx.readOnlyEffects()})) {
                    return nullptr;
                }
                return owner->turn(m_monitor);
            };
            std::string_view style_name;
            const auto RENDER = [&](double progress, Direction direction) {
                if (m_effect_required) return false;
                if (owner_pin && owner_pin->m_capture_profile !=
                    hyprimate::shader::WorkspaceCaptureProfile::Legacy) {
                    return false;  // A different native style cannot use the authored capture layout.
                }
                // A preview owner can move or disappear after prepare_inventory(), even
                // if the two endpoints of this turn and the global sharing rules still match.
                const bool has_previews = m_frame.neighbors && !m_frame.neighbors->empty();
                const auto previews_current = [&] {
                    if (!has_previews) {
                        return true;
                    }
                    const auto *current = CURRENT();
                    return current && current->previews_current(active()->m_inventory_revision,
                                          CWorkspaceAnimation::Impl::InventoryPort::owns);
                };
                if (!previews_current()) {
                    return false;
                }
                auto *owner = active();
                if (!owner || owner != owner_pin.get()) {
                    return false;
                }
                ++owner->m_style_draw_depth;
                bool drawn = false;
                {
                    const hyprimate::workspace::CallbackExit unwind{
                        [&]() noexcept { --owner->m_style_draw_depth; }};
                    try {
                        owner->m_styles.for_each([&]<class Style>(auto &resources) {
                            if (Style::KIND == owner->m_style_kind && owner->style_ready(resources)) {
                                style_name = Style::NAME;
                                const hyprimate::perf::Key KEY{
                                    hyprimate::perf::Domain::Workspace, Style::NAME, "transition"};
                                const hyprimate::workspace::ProfileCpuScope CPU{
                                    KEY, hyprimate::perf::Phase::Draw};
                                const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
                                const hyprimate::perf::GpuScope GPU{KEY};
                                drawn = Style::draw(resources,
                                    ctx,
                                    m_frame,
                                    progress,
                                    direction,
                                    m_matching_wallpaper);
                            }
                        });
                    } catch (const std::exception &error) {
                        LOG(Log::ERR,
                            "[hyprimate] workspace style draw failed monitor={} style={}: {}",
                            m_monitor->m_name,
                            style_name,
                            error.what());
                    } catch (...) {
                        LOG(Log::ERR,
                            "[hyprimate] workspace style draw failed monitor={} style={}: unknown "
                            "exception",
                            m_monitor->m_name,
                            style_name);
                    }
                }
                if (owner->m_style_draw_depth == 0) {
                    if (std::exchange(owner->m_release_pending, false)) {
                        owner->release_styles();
                    }
                    if (auto pending = std::exchange(owner->m_deferred_settings, std::nullopt)) {
                        if (active() == owner) {
                            owner->configure(pending->first, pending->second);
                        }
                    }
                }
                return drawn && previews_current();
            };
            const auto DISPLAY = [&] {
                if (!hyprimate::gl::native_current(m_frame.presentation)) {
                    return false;
                }
                const hyprimate::workspace::ProfileCpuScope CPU{
                    m_key, hyprimate::perf::Phase::Draw};
                const hyprimate::perf::GpuScope GPU{m_key};
                CTexPassElement::SRenderData data;
                data.tex = m_frame.presentation->getTexture();
                data.box = {0, 0, m_monitor->m_transformedSize.x, m_monitor->m_transformedSize.y};
                g_pHyprRenderer->draw(ctx, data, ctx.m_data.damage);
                return true;
            };
            const auto *slot = owner_pin ? owner_pin->state_slot(m_monitor) : nullptr;
            const auto entry = slot && (*slot)->effect_program && !(*slot)->effect_declined
                                   ? *slot : nullptr;
            const auto EFFECT = [&](const Turn::PresentationSample &sample) {
                using hyprimate::shader::WorkspaceCaptureProfile;
                using hyprimate::shader::WorkspaceView;
                using hyprimate::shader::workspace_view_index;
                const auto profile = hyprimate::shader::scene_workspace_capture(*entry->effect_program).profile;
                const bool AUTHORED = profile != WorkspaceCaptureProfile::Legacy;
                const hyprimate::workspace::ScopedRestore lease_scope{owner_pin->m_leasing_workspace_views};
                if (AUTHORED) {
                    if (owner_pin->m_leasing_workspace_views) return false;
                    owner_pin->m_leasing_workspace_views = true;
                }
                const auto *turn = CURRENT();
                if (!turn || owner_pin->state(m_monitor) != entry.get() ||
                    owner_pin->m_capture_profile != profile) return false;
                const auto revision = turn->revision();
                const auto exact = [&](const auto &capture, const auto &stamp, const auto &role) {
                    return workspace_on_output(role.workspace.lock(), m_monitor) &&
                        capture.shader_receipt != 0 && capture.shader_receipt == stamp.shader_receipt &&
                        capture.identity == role.identity && stamp.identity == role.identity &&
                        capture.endpoint == stamp.endpoint && capture.endpoint.owner == role.owner;
                };
                const auto matches = [&](const auto &current, const auto &blend, const auto &stamp) {
                    const auto old = blend.stale ? view_generation(*blend.stale)
                                                 : hyprimate::workspace::WorkspaceViewGeneration{};
                    return view_generation(current) == stamp.current && old == stamp.previous &&
                        std::isfinite(stamp.mix) && stamp.mix >= 0.F && stamp.mix <= 1.F &&
                        (blend.stale || stamp.mix == 1.F);
                };
                const auto authorized = [&] {
                    return CURRENT() == turn && turn->revision() == revision &&
                        owner_pin->state(m_monitor) == entry.get() && safe_scene() &&
                        m_monitor->m_output == m_output && &ctx == m_context &&
                        workspace_output_context(ctx, m_monitor) && ctx.m_data.currentFB == m_current_fb &&
                        ctx.m_data.outFB == m_out_fb &&
                        owner_pin->capture_signature_matches(*entry, m_monitor) &&
                        owner_pin->burn_window_planes_allowed(m_monitor) &&
                        workspace_on_output(turn->source().workspace.lock(), m_monitor) &&
                        workspace_on_output(turn->destination().workspace.lock(), m_monitor) &&
                        (!owner_pin->m_package_item_scene || !owner_pin->m_uses_previews ||
                            (m_frame.neighbors && turn->previews_current(owner_pin->m_inventory_revision,
                                CWorkspaceAnimation::Impl::InventoryPort::owns))) &&
                        (!AUTHORED || (entry->presentation == m_frame.presentation &&
                            entry->source_frame.composite == entry->source &&
                            entry->destination_frame.composite == entry->destination &&
                            exact(entry->source_frame, m_frame.source, turn->source()) &&
                            exact(entry->destination_frame, m_frame.destination, turn->destination()) &&
                            (profile != WorkspaceCaptureProfile::SceneStack ||
                                (matches(entry->source_frame, entry->source_blend, m_frame.source_view) &&
                                 matches(entry->destination_frame, entry->destination_blend, m_frame.destination_view)))));
                };
                entry->effect_declined = true;
                GLuint source_texture = 0, destination_texture = 0;
                std::optional<hyprimate::workspace::WorkspaceViewNames> views;
                auto source_view = entry->source_frame;
                auto destination_view = entry->destination_frame;
                if (AUTHORED) {
                    if (!authorized()) return false;
                    if (profile == WorkspaceCaptureProfile::SceneStack) {
                        source_view = stack_view_capture(entry->source_frame, entry->source_blend,
                            m_frame.source_view.mix);
                        destination_view = stack_view_capture(entry->destination_frame, entry->destination_blend,
                            m_frame.destination_view.mix);
                    if (owner_pin->m_package_item_scene &&
                        (!owner_pin->prepare_frame(*entry, TurnKind::SourceIsolated, source_view,
                            m_frame.source_view.mix) ||
                         !owner_pin->prepare_frame(*entry, TurnKind::DestinationLive, destination_view,
                            m_frame.destination_view.mix))) return false;
                    }
                    views = hyprimate::workspace::lease_workspace_views(source_view,
                        destination_view, entry->presentation, m_monitor->m_transformedSize, profile,
                        ctx.m_data.outFB, ctx.m_data.currentFB, owner_pin->m_package_item_scene);
                    if (!views) return false;
                    if (profile == WorkspaceCaptureProfile::Composite) {
                        source_texture = (*views)[workspace_view_index(false, WorkspaceView::Composite)];
                        destination_texture = (*views)[workspace_view_index(true, WorkspaceView::Composite)];
                    }
                } else {
                    const auto &source = m_frame.source.composite;
                    const auto &destination = m_frame.destination.composite;
                    if (m_frame.source.identity != m_frame.source.endpoint.identity ||
                        m_frame.destination.identity != m_frame.destination.endpoint.identity ||
                        !source || !destination || source != entry->source ||
                        destination != entry->destination || source == destination ||
                        !m_frame.source.shader_readable || !m_frame.destination.shader_readable ||
                        !hyprimate::gl::native_current(source) ||
                        !hyprimate::gl::native_current(destination)) return false;
                    const auto src = source->getTexture(), dst = destination->getTexture();
                    if (!src || !dst || src->m_type != Render::TEXTURE_RGBA ||
                        dst->m_type != Render::TEXTURE_RGBA || !src->m_texID ||
                        !dst->m_texID || src->m_texID == dst->m_texID) return false;
                    source_texture = src->m_texID;
                    destination_texture = dst->m_texID;
                }
                if (entry->effect_generation != sample.generation) {
                    entry->effect_generation = sample.generation;
                    entry->effect_seed = m_ticket;
                    entry->effect =
                        std::make_unique<hyprimate::shader::SceneShader>(entry->effect_program);
                }
                if (!entry->effect) {
                    return false;
                }
                const hyprimate::workspace::ProfileCpuScope CPU{
                    EFFECT_PROFILE, hyprimate::perf::Phase::Draw};
                const hyprimate::workspace::ProfileAttribution ATTRIBUTION{EFFECT_PROFILE};
                const hyprimate::perf::GpuScope GPU{EFFECT_PROFILE};
                auto frame = hyprimate::shader::Frame{
                    .tick = sample.tick,
                    .seed = entry->effect_seed,
                    .event = hyprimate::shader::Event::Workspace,
                    .progress = static_cast<float>(sample.progress),
                    .elapsed = static_cast<float>(sample.elapsed),
                    .delta = static_cast<float>(sample.delta),
                    .duration = static_cast<float>(sample.duration),
                    .width = static_cast<float>(m_monitor->m_size.x),
                    .height = static_cast<float>(m_monitor->m_size.y),
                    .scale = static_cast<float>(m_monitor->m_scale)};
                frame.direction = sample.direction == Direction::Forward ? 1.F : -1.F;
                entry->effect->advance(frame);
                std::string error;
                // Only retained, policy-authorized full-workspace captures are
                // inputs. The active context is the output, never a sampler.
                bool drawn = false;
                if (AUTHORED) {
                    if (profile == WorkspaceCaptureProfile::Composite) {
                        const OpaqueEndpointSamples endpoints{{source_texture, destination_texture}};
                        drawn = entry->effect->render_workspace(ctx, *views, entry->presentation, error);
                    } else if (profile == WorkspaceCaptureProfile::SceneStack) {
                        const hyprimate::shader::WorkspaceSceneInputs *scene = nullptr;
                        if (owner_pin->m_package_item_scene) {
                            const auto native_texture = [](const SP<Render::IFramebuffer> &fb) {
                                const auto tex = fb ? fb->getTexture() : nullptr;
                                return tex ? tex->m_texID : 0U;
                            };
                            hyprimate::workspace::WorkspaceFrame scene_frame{
                                .source = source_view, .destination = destination_view,
                                .presentation = entry->presentation, .neighbors = m_frame.neighbors,
                                .native_hud = m_live_layers, .source_view = {}, .destination_view = {}};
                            const GLuint live_output = native_texture(ctx.m_data.outFB);
                            const GLuint live_current = native_texture(ctx.m_data.currentFB);
                            bool prepared = false;
                            owner_pin->m_styles.for_each([&]<class Style>(const auto &resources) {
                                if (Style::KIND != owner_pin->m_style_kind) return;
                                if constexpr (requires {
                                    Style::prepare_package_scene(resources, entry->package_scene,
                                        scene_frame, sample.progress, live_output, live_current);
                                }) {
                                    prepared = Style::prepare_package_scene(resources, entry->package_scene,
                                        scene_frame, sample.progress, live_output, live_current);
                                }
                            });
                            if (!prepared || !authorized()) return false;
                            scene = &entry->package_scene.inputs;
                        }
                        drawn = entry->effect->render_workspace(ctx, *views, entry->presentation, error,
                            {m_frame.source_view.mix, m_frame.destination_view.mix}, m_matching_wallpaper, scene);
                    } else {
                        drawn = entry->effect->render_workspace(ctx, *views, entry->presentation, error);
                    }
                    if (drawn) {
                        const auto rechecked = hyprimate::workspace::lease_workspace_views(source_view,
                            destination_view, entry->presentation, m_monitor->m_transformedSize, profile,
                            ctx.m_data.outFB, ctx.m_data.currentFB, owner_pin->m_package_item_scene);
                        drawn = authorized() && rechecked == views &&
                            (!m_live_layers || (live_layer_context(ctx) && g_pHyprRenderer &&
                                g_pHyprRenderer->glBackend())) && DISPLAY();
                    }
                    authored_drawn = drawn;
                    if (drawn && profile == WorkspaceCaptureProfile::SceneStack && authorized()) {
                        if (entry->source_blend.stale) entry->source_blend.published = true;
                        if (entry->destination_blend.stale) entry->destination_blend.published = true;
                        if (hyprimate::perf::enabled()) {
                            LOG(Log::DEBUG, "[hyprimate] workspace scene_stack presented monitor={} generation={} "
                                "progress={} direction={} source={} destination={} source_receipt={} "
                                "destination_receipt={} source_previous={} destination_previous={} "
                                "source_mix={} destination_mix={}",
                                m_monitor->m_name, sample.generation, sample.progress,
                                sample.direction == Direction::Forward ? 1 : -1, m_frame.source.identity,
                                m_frame.destination.identity, m_frame.source_view.current.receipt,
                                m_frame.destination_view.current.receipt, m_frame.source_view.previous.receipt,
                                m_frame.destination_view.previous.receipt, m_frame.source_view.mix,
                                m_frame.destination_view.mix);
                        }
                    }
                    if (drawn && authorized()) {
                        const auto now = Time::steadyNow();
                        const auto send = [&](const PHLWORKSPACE &workspace,
                                              const PHLWORKSPACEREF &captured) {
                            if (workspace && workspace != captured.lock() &&
                                workspace_on_output(workspace, m_monitor) && authorized())
                                g_pHyprRenderer->sendFrameEventsToWorkspace(m_monitor, workspace, now);
                        };
                        // This also paces a queued third workspace. A successful
                        // capture already delivered feedback to its own clients.
                        send(m_monitor->m_activeWorkspace, m_feedback.normal);
                        send(m_monitor->m_activeSpecialWorkspace, m_feedback.special);
                    }
                } else {
                    const OpaqueEndpointSamples endpoints{{source_texture, destination_texture}};
                    drawn = entry->effect->draw(ctx, m_frame.source.composite, m_frame.destination.composite, error);
                }
                if (!drawn) {
                    entry->effect.reset();
                    LOG(Log::DEBUG,
                        "[hyprimate] workspace shader declined monitor={}: {}",
                        m_monitor->m_name,
                        error);
                    return false;
                }
                entry->effect_declined = false;
                style_name = "shader";
                return true;
            };
            const auto result = entry
                                    ? Turn::draw_queued(m_ticket, CURRENT, RENDER, DISPLAY, EFFECT)
                                    : Turn::draw_queued(m_ticket, CURRENT, RENDER, DISPLAY);
            if (result == Turn::Presentation::Displayed ||
                result == Turn::Presentation::FirstDisplay) {
                if (authored_drawn && m_live_layers) {
                    replay_live_layers(ctx);
                }
                if (hyprimate::perf::enabled()) {
                    const auto MONITOR = hyprimate::perf::monitor_identity(m_monitor);
                    if (MONITOR != 0) {
                        hyprimate::perf::touch(
                            style_name == "shader" ? EFFECT_PROFILE : m_key, MONITOR);
                    }
                }
            }
            if (result == Turn::Presentation::FirstDisplay) {
                LOG(Log::DEBUG,
                    "[hyprimate] workspace presented monitor={} source={} destination={} style={}",
                    m_monitor->m_name,
                    m_frame.source.identity,
                    m_frame.destination.identity,
                    style_name);
                if (auto *owner = active(); owner && owner->state(m_monitor)) {
                    owner->state(m_monitor)->last = Clock::now();
                }
            } else if (result == Turn::Presentation::Cancelled ||
                       result == Turn::Presentation::Skipped) {
                // Clear only the still-owned native replacement. A later native
                // scene or replacement is responsible for its own output.
                if (same_output_submission(ctx, m_monitor, m_output_serial) &&
                    !output_submission.native_queued && output_submission.replacement == m_ticket)
                    g_pHyprRenderer->draw(ctx,
                        CClearPassElement::SClearData{CHyprColor(0, 0, 0, 1)}, ctx.m_data.damage);
                if (auto *owner = active(); result == Turn::Presentation::Cancelled &&
                    owner && owner->turn(m_monitor) && !owner->turn(m_monitor)->active()) {
                    owner->erase_state(m_monitor);
                }
            }
            return {};
        }
        bool needsLiveBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool needsPrecomputeBlur(Render::CRenderContext & /*ctx*/) override {
            return false;
        }
        bool undiscardable(Render::CRenderContext & /*ctx*/) override {
            return true;
        }
        bool disableSimplification(Render::CRenderContext &ctx) override {
            return m_live_layers && same_output_submission(ctx, m_monitor, m_output_serial) &&
                !output_submission.native_queued && output_submission.replacement == m_ticket;
        }
        bool requiresFullDamage(Render::CRenderContext &ctx) override {
            return same_output_submission(ctx, m_monitor, m_output_serial) &&
                !output_submission.native_queued && output_submission.replacement == m_ticket;
        }
        const char *passName() override {
            return "hyprimate-workspace-presentation";
        }
        ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        using Turn = hyprimate::workspace::WorkspaceTurn<CWorkspaceAnimation::Impl::TurnPort>;

        void replay_live_layers(Render::CRenderContext &ctx) {
            const auto turn = m_turn.lock();
            const auto entry = m_entry.lock();
            auto *owner = active();
            if (!owner || !turn || !entry || !g_pHyprRenderer || !g_pHyprRenderer->glBackend() ||
                !live_layer_context(ctx)) {
                return;
            }
            Render::CRenderPass layers;
            const auto authorized = [&](const Render::CRenderPass *pass) {
                return active() == owner && owner->m_lifecycle == m_lifecycle &&
                    owner->m_package_live_layers && owner->state(m_monitor) == entry.get() &&
                    owner->turn(m_monitor) == turn.get() && turn->revision() == m_revision &&
                    turn->active() && owner->composition_id(m_monitor) == m_composition &&
                    !debug_pass_enabled() &&
                    same_output_submission(ctx, m_monitor, m_output_serial, pass) &&
                    !output_submission.native_queued && output_submission.replacement == m_ticket &&
                    &ctx == m_context && m_monitor->m_output == m_output &&
                    owner->capture_signature_matches(*entry, m_monitor) &&
                    owner->burn_window_planes_allowed(m_monitor) && safe_scene() &&
                    native_hud_safe(m_monitor) &&
                    live_layer_context(ctx) &&
                    workspace_on_output(turn->source().workspace.lock(), m_monitor) &&
                    workspace_on_output(turn->destination().workspace.lock(), m_monitor) &&
                    entry->source_frame.shader_receipt == m_frame.source.shader_receipt &&
                    entry->destination_frame.shader_receipt == m_frame.destination.shader_receipt &&
                    Turn::queue_context({.monitor = ctx.m_data.pMonitor.lock() == m_monitor,
                        .capture_depth = owner->m_capture_depth,
                        .capture = ctx.m_renderingCapture,
                        .snapshot = ctx.m_renderingSnapshot,
                        .read_only = ctx.readOnlyEffects()});
            };
            if (!authorized(nullptr)) return;
            bool local_preblur = false;
            const auto resources = ctx.sceneResources();
            const bool outer_blur_queued =
                resources ? resources->blurQueued() : m_monitor->m_blurFBShouldRender;
            const auto invalidate = hyprimate::workspace::CallbackExit{[&]() noexcept {
                if (local_preblur) {
                    // A local preblur replaced the shared cache with animated pixels.
                    if (resources) {
                        resources->setBlurDirty(true);
                    } else {
                        m_monitor->m_blurFBDirty = true;
                    }
                }
                // The nested pass analyzes only its layer subset; retain the outer pass's queue.
                if (resources) {
                    resources->setBlurQueued(outer_blur_queued);
                } else {
                    m_monitor->m_blurFBShouldRender = outer_blur_queued;
                }
            }};
            {
                const Render::GL::CFramebufferBindingGuard bindings{g_pHyprRenderer->glBackend()};
                const auto state = ctx.saveDrawState();
                const auto backend = g_pHyprRenderer->glBackend();
                const bool blend = backend->blendEnabled();
                const auto restore_blend = hyprimate::workspace::CallbackExit{
                    [&]() noexcept { backend->blend(blend); }};
                const auto redirect = Render::IHyprRenderer::redirectPass(ctx, &layers);
                const auto replay = [&](const PHLLSREF &weak, bool popup) {
                    if (!authorized(&layers)) return;
                    if (const auto surface = weak.lock()) {
                        ((*g_pHyprRenderer).*PreviewDrawAccess::LAYER)(
                            ctx, surface, m_monitor, m_now, popup, false, false);
                    }
                };
                turn->replay_hud([&](hyprimate::workspace::HudReplay step) {
                    using hyprimate::workspace::HudReplay;
                    if (!authorized(&layers)) return;
                    if (step == HudReplay::Blur) {
                        Render::IHyprRenderer::addPassElement(ctx,
                            makeUnique<CWorkspaceHudBlurPass>(turn, m_monitor, false, &local_preblur));
                    } else if (step == HudReplay::RestoreBlur) {
                        return;
                    } else if (step == HudReplay::Popups) {
                        const auto snapshot = m_monitor->m_layerSurfaceLayers;
                        for (const auto &list : snapshot)
                            for (const auto &layer : list) replay(layer, true);
                    } else {
                        const auto layer = step == HudReplay::Bottom ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM
                            : step == HudReplay::Top ? ZWLR_LAYER_SHELL_V1_LAYER_TOP
                                                    : ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
                        const auto snapshot = m_monitor->m_layerSurfaceLayers[layer];
                        for (const auto &surface : snapshot) replay(surface, false);
                    }
                });
                if (authorized(&layers)) {
                    const CRegion damage{CBox{{}, m_monitor->m_transformedSize}};
                    layers.render(ctx, damage);
                }
            }
        }
        static constexpr hyprimate::perf::Key EFFECT_PROFILE{
            hyprimate::perf::Domain::Workspace, "shader", "transition"};
        std::uint64_t m_ticket;
        std::uint64_t m_output_serial;
        PHLMONITOR m_monitor;
        SP<Aquamarine::IOutput> m_output;
        Render::CRenderContext *m_context;
        SP<Render::IFramebuffer> m_current_fb;
        SP<Render::IFramebuffer> m_out_fb;
        std::weak_ptr<Turn> m_turn;
        std::weak_ptr<CWorkspaceAnimation::Impl::MonitorState> m_entry;
        const bool m_effect_required;
        std::uint64_t m_revision;
        std::uint64_t m_lifecycle;
        std::int64_t m_composition;
        Time::steady_tp m_now;
        bool m_live_layers;
        hyprimate::workspace::WorkspaceFrame m_frame;
        bool m_matching_wallpaper;
        CWorkspaceAnimation::Impl::FrameFeedback m_feedback;
        hyprimate::perf::Key m_key;
    };
}  // namespace

CWorkspaceAnimation::Impl *CWorkspaceAnimation::Impl::s_active = nullptr;

bool CWorkspaceAnimation::Impl::install(std::string &error) {
    if (m_hook_lifetime.busy()) {
        error = "cannot install workspace hooks during a hook callback";
        return false;
    }
    shutdown();
    m_hook_lifetime.reset();
    struct Spec {
        const char *name = nullptr;
        const char *signature = nullptr;
        const void *replacement = nullptr;
        CFunctionHook **slot = nullptr;
        bool optional = false;
    };
    const std::array SPECS{
        Spec{.name = CHANGE_NAME,
            .signature = CHANGE_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_change),
            .slot = &m_change_hook},
        Spec{.name = SPECIAL_NAME,
            .signature = SPECIAL_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_special),
            .slot = &m_special_hook},
        Spec{.name = MOVE_NAME,
            .signature = MOVE_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_move),
            .slot = &m_move_hook},
        Spec{.name = SWAP_NAME,
            .signature = SWAP_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_swap),
            .slot = &m_swap_hook},
        Spec{.name = ANIMATE_NAME,
            .signature = ANIMATE_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_animate),
            .slot = &m_animate_hook},
        Spec{.name = RENDER_NAME,
            .signature = RENDER_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_render),
            .slot = &m_render_hook},
        Spec{.name = DRAG_NAME,
            .signature = DRAG_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_drag),
            .slot = &m_drag_hook},
        Spec{.name = "blurFramebuffer",
            .signature = BLUR_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_blur),
            .slot = &m_blur_hook},
        Spec{.name = "renderWindow",
            .signature = WINDOW_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): native hook trampoline.
            .replacement = reinterpret_cast<const void *>(&hook_window),
            .slot = &m_window_hook,
            .optional = true},
        Spec{.name = "renderLayer",
            .signature = LAYER_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): native hook trampoline.
            .replacement = reinterpret_cast<const void *>(&hook_layer),
            .slot = &m_layer_hook,
            .optional = true},
        Spec{.name = GESTURE_BEGIN_NAME,
            .signature = GESTURE_BEGIN_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_gesture_begin),
            .slot = &m_gesture_begin_hook},
        Spec{.name = GESTURE_END_NAME,
            .signature = GESTURE_END_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_gesture_end),
            .slot = &m_gesture_end_hook},
        Spec{.name = GESTURE_CANCEL_NAME,
            .signature = GESTURE_CANCEL_SIGNATURE,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland's hook API
            // accepts trampoline addresses as void pointers.
            .replacement = reinterpret_cast<const void *>(&hook_gesture_cancel),
            .slot = &m_gesture_cancel_hook},
    };
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): Hyprland exposes symbol
    // addresses as void pointers.
    m_begin_render = reinterpret_cast<hyprimate::workspace::BeginRender>(exact_symbol(
        HyprlandAPI::findFunctionsByName(m_handle, BEGIN_RENDER_NAME), BEGIN_RENDER_SIGNATURE));
    if (m_begin_render == nullptr) {
        error = "workspace beginRender symbol not found by exact signature";
        return false;
    }
    s_active = this;
    for (const auto &spec : SPECS) {
        const auto *const ADDRESS =
            exact_symbol(HyprlandAPI::findFunctionsByName(m_handle, spec.name), spec.signature);
        if (ADDRESS != nullptr) {
            *spec.slot = HyprlandAPI::createFunctionHook(m_handle, ADDRESS, spec.replacement);
            if (*spec.slot != nullptr && (*spec.slot)->hook()) {
                continue;
            }
            if (*spec.slot != nullptr) {
                HyprlandAPI::removeFunctionHook(m_handle, *spec.slot);
                *spec.slot = nullptr;
            }
        }
        if (spec.optional) {
            LOG(Log::WARN, "[hyprimate] workspace capture capability unavailable: {}", spec.name);
            continue;
        }
        error = std::string("workspace hook unavailable: ") + spec.name;
        shutdown();
        return false;
    }
    m_wallpaper_listener = Event::bus()->m_events.render.stage.listen(
        [this](const Event::SRenderStageEvent &event) { on_render_stage(event); });
    if (g_pSessionLockManager) {
        m_lock_listener = g_pSessionLockManager->m_events.lock.listen([this] { clear(); });
    }
    const auto CHANGED = [this](const PHLWORKSPACEREF &) { ++m_inventory_revision; };
    auto &workspaces = Event::bus()->m_events.workspace;
    m_inventory_listeners = {workspaces.createdLate.listen(CHANGED),
        workspaces.removed.listen(CHANGED),
        workspaces.renamed.listen(CHANGED),
        workspaces.moveToMonitor.listen(
            [this](const PHLWORKSPACE &, const PHLMONITOR &) { ++m_inventory_revision; })};
    prime_outputs();
    return true;
}

void CWorkspaceAnimation::Impl::on_render_stage(const Event::SRenderStageEvent &event) {
    if (m_capture_depth == 0 && event.stage == RENDER_BEGIN && event.context &&
        event.context->get().m_mode == Render::RENDER_MODE_NORMAL) {
        output_submission = {};
        auto &ctx = event.context->get();
        if (event.monitor && workspace_output_context(ctx, event.monitor)) {
            output_submission = {.serial = ++output_serial, .context = &ctx,
                .monitor = event.monitor, .output = event.monitor->m_output,
                .buffer = ctx.m_currentBuffer, .renderbuffer = ctx.m_currentRenderbuffer,
                .work = ctx.m_data.mainFB, .out = ctx.m_data.outFB};
        }
    }
    if (m_capture_depth == 0 && event.stage == RENDER_POST &&
        output_submission.monitor.lock() == event.monitor) {
        output_submission = {};
    }
    if (m_capture_depth == 0 && event.stage == RENDER_POST && event.monitor && event.monitor->m_enabled &&
        event.monitor->m_output && event.monitor->m_drmFormat != DRM_FORMAT_INVALID &&
        event.monitor->m_transformedSize.x > 0 && event.monitor->m_transformedSize.y > 0) {
        std::erase_if(m_ready_monitors, [](const auto &item) {
            return item.monitor.expired() || item.output.expired();
        });
        if (!ready(event.monitor)) {
            std::erase_if(m_ready_monitors, [&](const auto &item) {
                return item.monitor.lock() == event.monitor;
            });
            m_ready_monitors.push_back({event.monitor, event.monitor->m_output});
        }
        if (m_capture_depth == 0 && m_style_warm_pending && m_turns.enabled()) {
            m_style_warm_pending = false;
            if (!initialize_selected_style()) {
                LOG(Log::DEBUG,
                    "[hyprimate] workspace selected-style-prewarm failed style={}",
                    static_cast<std::uint64_t>(m_style_kind));
            }
        }
        if (const auto *active_turn = turn(event.monitor);
            active_turn == nullptr || !active_turn->active()) {
            restore_scanout(event.monitor);
        }
    }
    if (!event.context || m_capturing == nullptr || !m_capture_wallpaper || m_capture_depth == 0) {
        return;
    }
    const auto *capture = WorkspaceCaptureScope::current_session(event.context->get());
    if (!capture) {
        return;
    }
    auto &entry = *m_capturing;
    const auto *frame = entry.capturing_frame;
    const auto BOUNDARY = [&](const SP<Render::IFramebuffer> &target,
                              hyprimate::workspace::CaptureBoundary boundary) {
        const bool stack = m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::SceneStack;
        const bool strict = stack ||
            m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::WindowCoverage;
        Render::IHyprRenderer::addPassElement(event.context->get(),
            makeUnique<CWorkspaceWallpaperPass>(
                target, entry.wallpaper_captured, &entry.capture_failed, true, std::nullopt,
                strict ? capture : nullptr, stack ? &entry.capture_policy : nullptr,
                stack ? std::optional{boundary} : std::nullopt,
                stack && boundary == hyprimate::workspace::CaptureBoundary::Wallpaper
                    ? &entry.capturing_frame->wallpaper_comparable : nullptr));
    };
    std::optional<hyprimate::workspace::CaptureBoundary> boundary;
    if (event.stage == RENDER_POST_WALLPAPER) {
        boundary = hyprimate::workspace::CaptureBoundary::Wallpaper;
    } else if (event.stage == RENDER_PRE_WINDOWS) {
        boundary = hyprimate::workspace::CaptureBoundary::BeforeWindows;
    } else if (event.stage == RENDER_POST_WINDOWS) {
        boundary = hyprimate::workspace::CaptureBoundary::AfterWindows;
    }
    if (!boundary.has_value()) {
        return;
    }
    const auto PLAN = entry.capture_policy.boundary(*boundary);
    for (std::size_t index = 0; index < PLAN.count; ++index) {
        switch (PLAN.planes[index]) {
            case hyprimate::workspace::CapturePlane::Wallpaper:
                BOUNDARY(m_capture_wallpaper, *boundary);
                break;
            case hyprimate::workspace::CapturePlane::Bottom:
                BOUNDARY(frame->bottom.accumulated, *boundary);
                break;
            case hyprimate::workspace::CapturePlane::Windows:
                BOUNDARY(frame->windows.accumulated, *boundary);
                break;
            case hyprimate::workspace::CapturePlane::TopBackdrop:
                BOUNDARY(frame->top.backdrop, *boundary);
                break;
        }
    }
}

void CWorkspaceAnimation::Impl::shutdown() {
    m_hook_lifetime.request<&Impl::finish_shutdown>(*this);
}

void CWorkspaceAnimation::Impl::finish_shutdown() {
    if (s_active == this) {
        s_active = nullptr;
    }
    ++m_lifecycle;
    m_turns.clear();
    m_effect_program.reset();
    m_deferred_settings.reset();
    m_wallpaper_listener.reset();
    m_lock_listener.reset();
    m_inventory_listeners = {};
    m_observed.clear();
    m_ready_monitors.clear();
    const std::array HOOKS{m_gesture_cancel_hook,
        m_gesture_end_hook,
        m_gesture_begin_hook,
        m_drag_hook,
        m_blur_hook,
        m_window_hook,
        m_layer_hook,
        m_render_hook,
        m_animate_hook,
        m_swap_hook,
        m_move_hook,
        m_special_hook,
        m_change_hook};
    for (auto *hook : HOOKS) {
        if (hook != nullptr) {
            HyprlandAPI::removeFunctionHook(m_handle, hook);
        }
    }
    m_change_hook = m_special_hook = m_move_hook = m_swap_hook = m_animate_hook = nullptr;
    m_render_hook = m_drag_hook = m_gesture_begin_hook = m_gesture_end_hook =
        m_gesture_cancel_hook = nullptr;
    m_blur_hook = m_window_hook = m_layer_hook = nullptr;
    clear();
    m_style_warm_pending = false;
    if (m_style_draw_depth) {
        m_release_pending = true;
    } else {
        release_styles();
    }
    m_begin_render = nullptr;
}


bool CWorkspaceAnimation::Impl::latched_shader_turn(
    const std::shared_ptr<MonitorState> &entry) {
    if (!entry) {
        return false;
    }
    const auto MONITOR = entry->monitor.lock();
    const auto *ACTIVE_TURN = turn(MONITOR);
    return hyprimate::workspace::preserve_latched_shader_pair({.active =
            ACTIVE_TURN && ACTIVE_TURN->active(),
        .has_program = entry->effect_program != nullptr,
        .usable = !entry->effect_declined});
}

bool CWorkspaceAnimation::Impl::has_latched_shader_turn() {
    return std::ranges::any_of(
        m_states, [&](const auto &entry) { return latched_shader_turn(entry); });
}

void CWorkspaceAnimation::Impl::expire_unlatched_turns() {
    for (std::size_t index = 0; index < m_states.size();) {
        const auto ENTRY = m_states[index];
        if (latched_shader_turn(ENTRY)) {
            ++index;
            continue;
        }
        const auto MONITOR = ENTRY->monitor.lock();
        if (MONITOR) {
            erase_state(MONITOR);
            damage(MONITOR);
        } else {
            m_states.erase(m_states.begin() + static_cast<std::ptrdiff_t>(index));
        }
    }
}


const std::shared_ptr<CWorkspaceAnimation::Impl::MonitorState> *
CWorkspaceAnimation::Impl::state_slot(const PHLMONITOR &monitor) const {
    const auto FOUND = std::ranges::find_if(
        m_states, [&](const auto &entry) { return entry->monitor.lock() == monitor; });
    return FOUND == m_states.end() ? nullptr : &*FOUND;
}

std::shared_ptr<CWorkspaceAnimation::Impl::MonitorState> CWorkspaceAnimation::Impl::ensure_state(
    const PHLMONITOR &monitor) {
    if (const auto *existing = state_slot(monitor)) {
        return *existing;
    }
    auto created = std::make_shared<MonitorState>(this);
    created->monitor = monitor;
    return m_states.emplace_back(std::move(created));
}


bool CWorkspaceAnimation::Impl::ready(const PHLMONITOR &monitor) const {
    return monitor && monitor->m_enabled && monitor->m_output &&
           monitor->m_drmFormat != DRM_FORMAT_INVALID && monitor->m_transformedSize.x > 0 &&
           monitor->m_transformedSize.y > 0 &&
           std::ranges::any_of(
               m_ready_monitors, [&](const auto &item) {
                   return item.monitor.lock() == monitor && item.output.lock() == monitor->m_output;
               });
}



void CWorkspaceAnimation::Impl::scan_wallpaper_surface(
    const SP<CWLSurfaceResource> &child, const Vector2D &offset, void *opaque) {
    const auto &args = *static_cast<IdentityScan *>(opaque);
    if (!child->m_current.texture) {
        return;
    }
    auto found = std::ranges::find_if(args.state->wallpaper_resources,
        [&](const auto &item) { return item->surface.lock() == child; });
    if (found == args.state->wallpaper_resources.end()) {
        auto resource = std::make_unique<WallpaperResource>();
        resource->surface = child;
        resource->identity = ++args.state->next_wallpaper_identity;
        auto *tracked = resource.get();
        resource->commit = child->m_events.commit.listen([tracked] {
            const auto SURFACE = tracked->surface.lock();
            if (!SURFACE) {
                return;
            }
            const auto &bits = SURFACE->m_current.updated.bits;
            // SHM surfaces reuse their texture object; identity must include content
            // commits, but not frame callbacks or input-only state changes.
            if (bits.buffer || bits.damage || bits.viewport || bits.transform || bits.scale ||
                bits.offset || bits.alphaModifier) {
                ++tracked->generation;
            }
        });
        args.state->wallpaper_resources.push_back(std::move(resource));
        found = std::prev(args.state->wallpaper_resources.end());
    }
    auto &tracked = **found;
    const CBox GEOMETRY{args.position + offset, child->m_current.size};
    if (tracked.geometry &&
        (tracked.geometry->x != GEOMETRY.x || tracked.geometry->y != GEOMETRY.y ||
            tracked.geometry->width != GEOMETRY.width ||
            tracked.geometry->height != GEOMETRY.height || tracked.alpha != args.alpha ||
            tracked.plane != args.plane)) {
        ++tracked.generation;
    }
    tracked.geometry = GEOMETRY;
    tracked.alpha = args.alpha;
    tracked.plane = args.plane;
    args.identity->push_back(
        {.texture = child->m_current.texture, .generation = tracked.generation});
    if (args.distinguish_resources) {
        args.identity->push_back({.texture = {}, .generation = tracked.identity});
    }
}

void CWorkspaceAnimation::Impl::capture_wallpaper_identity(MonitorState &entry,
    const PHLMONITOR &monitor,
    std::vector<WallpaperIdentity> &identity,
    bool shell) const {
    identity.clear();
    std::erase_if(
        entry.wallpaper_resources, [](const auto &item) { return item->surface.expired(); });
    IdentityScan scan{.state = &entry, .identity = &identity, .position = {},
        .distinguish_resources = !shell &&
            m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::SceneStack};
    if (!m_uses_wallpaper) {
        return;
    }
    if (!shell && m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::SceneStack) {
        // Hyprland's stock background is also part of the captured plane.
        static const auto COLOR = CConfigValue<Config::INTEGER>("misc:background_color");
        static const auto LOGO = CConfigValue<Config::INTEGER>("misc:disable_hyprland_logo");
        static const auto SPLASH = CConfigValue<Config::INTEGER>("misc:disable_splash_rendering");
        const auto opacity = monitor->m_backgroundOpacity ? monitor->m_backgroundOpacity->value() : 0.F;
        identity.push_back({.texture = monitor->m_background,
            .generation = std::bit_cast<std::uint32_t>(opacity)});
        identity.push_back({.texture = monitor->m_splash, .generation = static_cast<std::uint64_t>(*COLOR)});
        identity.push_back({.texture = {}, .generation = static_cast<std::uint64_t>(*LOGO)});
        identity.push_back({.texture = {}, .generation = static_cast<std::uint64_t>(*SPLASH)});
    }
    for (std::size_t layer = 0; layer < monitor->m_layerSurfaceLayers.size(); ++layer) {
        if (layer != ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND && (!shell || replays_layers())) {
            continue;
        }
        for (const auto &weak : monitor->m_layerSurfaceLayers[layer]) {
            const auto LAYER = weak.lock();
            const auto SURFACE = LAYER && LAYER->mapped() ? LAYER->resource() : nullptr;
            if (!SURFACE) {
                continue;
            }
            scan.position = LAYER->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
            scan.alpha = LAYER->alpha()[Desktop::View::LS_ALPHA_FADE]->value();
            scan.plane = layer;
            SURFACE->breadthfirst(scan_wallpaper_surface, &scan);
        }
    }
}


bool CWorkspaceAnimation::Impl::capture(MonitorState &entry,
    const PHLMONITOR &monitor,
    const PHLWORKSPACE &workspace,
    hyprimate::workspace::CaptureKind kind,
    const SP<Render::IFramebuffer> &target,
    bool inactive) {
    const auto KEY = profile_key();
    const hyprimate::workspace::ProfileCpuScope CPU{KEY, hyprimate::perf::Phase::Setup};
    const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
    using hyprimate::shader::WorkspaceCaptureProfile;
    const bool AUTHORED = m_capture_profile != WorkspaceCaptureProfile::Legacy;
    if (AUTHORED && m_leasing_workspace_views) return false;
    if (AUTHORED && !workspace_on_output(workspace, monitor)) return false;
    // Full-monitor special-workspace effects are baked into native pixels, not this
    // window-only plane. Fall back until both the special workspace and its fade settle.
    if (m_window_planes &&
        !burn_window_planes_allowed(monitor,
            workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL)) {
        return false;
    }
    if (!safe_scene() || !workspace || !ensure_buffers(entry, monitor)) {
        return false;
    }
    entry.capture_policy = hyprimate::workspace::CaptureSession{capture_features()};
    for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
        if (fadeout->monitor().lock() != monitor || fadeout->done() || fadeout->alpha() <= 0.F) {
            continue;
        }
        const auto SOURCE = fadeout->source();
        if (SOURCE.type != Desktop::eFadeoutSource::WINDOW) {
            continue;
        }
        const bool SELECTED =
            inactive ? Render::sceneSelectsFadeout(Render::eSceneMode::WORKSPACE_WITH_SHELL,
                           SOURCE.type,
                           SOURCE.workspace.lock() == workspace,
                           SOURCE.pinned)
                     : (!fadeout->workspace().lock() || fadeout->workspace().lock() == workspace);
        // Native window fadeouts already contain output-global dim/blur and may
        // span several per-window planes. Only this affected individual scene
        // abstains; composite and aggregate layered scenes keep native ordering.
        if (!entry.capture_policy.accepts_fadeout(SELECTED)) {
            entry.port.diagnostic("individual-fadeout");
            return false;
        }
    }
    // A shader must never see the monitor's potentially stale preblur cache.
    auto capture_kind = hyprimate::workspace::turn_capture_kind(kind, entry.port.reuse_captures());
    if (AUTHORED) {
        if (!inactive && std::exchange(entry.allow_feedback_capture, false)) {
            capture_kind = TurnKind::AuthoritativeRefreshIsolated;
        } else if (kind == TurnKind::DestinationLive) {
            capture_kind = TurnKind::DestinationTurnIsolated;
        }
    }
    const auto RESOURCES = hyprimate::workspace::uses_isolated_scene(capture_kind)
                               ? entry.source_resources
                               : monitor->resources()->sceneResources();
    struct DrawData {
        Impl *owner;
        MonitorState *entry;
        PHLMONITOR monitor;
        PHLWORKSPACE workspace;
        bool inactive;
        std::uint64_t lifecycle;
        std::uint64_t gesture_revision;
        hyprimate::workspace::WorkspaceTurn<TurnPort> *turn;
        std::uint64_t revision;
        std::int64_t composition;
        [[nodiscard]] bool allowed() const {
            auto *current = owner->turn(monitor);
            return active() == owner && owner->m_lifecycle == lifecycle && current == turn &&
                   owner->m_gesture_revision == gesture_revision && current &&
                   owner->state(monitor) == entry &&
                   owner->capture_signature_matches(*entry, monitor) &&
                   current->revision() == revision && safe_scene() &&
                   (owner->m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::Legacy ||
                       workspace_on_output(workspace, monitor)) &&
                   (!owner->replays_layers() || native_hud_safe(monitor)) &&
                   owner->composition_id(monitor) == composition;
        }
    } data{.owner = this,
        .entry = &entry,
        .monitor = monitor,
        .workspace = workspace,
        .inactive = inactive,
        .lifecycle = m_lifecycle,
        .gesture_revision = m_gesture_revision,
        .turn = turn(monitor),
        .revision = turn(monitor) ? turn(monitor)->revision() : 0,
        .composition = composition_id(monitor)};
    const auto DRAW = [](void *opaque, Render::CRenderContext &ctx) {
        const auto &args = *static_cast<DrawData *>(opaque);
        const auto ORIGINAL = args.owner->render_original();
        if (!args.allowed() || ORIGINAL == nullptr || !g_pHyprRenderer) {
            return;
        }
        ORIGINAL(g_pHyprRenderer.get(),
            ctx,
            args.monitor,
            args.workspace,
            Time::steadyNow(),
            args.inactive ? Render::eSceneMode::WORKSPACE_WITH_SHELL : Render::eSceneMode::MONITOR,
            {},
            1.F);
    };
    auto &identity = target == entry.source ? entry.source_wallpaper_identity
                                            : entry.destination_wallpaper_identity;
    capture_wallpaper_identity(entry, monitor, identity);
    const bool wallpaper_stable = !background_fadeout(monitor);
    auto &frame = target == entry.source ? entry.source_frame : entry.destination_frame;
    frame.shader_readable = false;
    frame.shader_receipt = 0;
    frame.wallpaper_comparable = false;
    auto &shell_identity =
        target == entry.source ? entry.source_shell_identity : entry.destination_shell_identity;
    capture_wallpaper_identity(entry, monitor, shell_identity, true);
    const hyprimate::workspace::ScopedRestore capturing_scope{m_capturing};
    const hyprimate::workspace::ScopedRestore wallpaper_scope{m_capture_wallpaper};
    const hyprimate::workspace::ScopedRestore frame_scope{entry.capturing_frame};
    entry.capture_failed = false;
    entry.floating_used = 0;
    entry.capturing_frame = &frame;
    entry.wallpaper_captured = false;
    m_capturing = m_uses_wallpaper ? &entry : nullptr;
    m_capture_wallpaper.reset();
    if (m_uses_wallpaper) {
        m_capture_wallpaper =
            target == entry.source ? entry.source_wallpaper : entry.destination_wallpaper;
    }
    const ScopedCapture CAPTURE_SCOPE{m_capture_depth};
    const bool READY = !prepare_capture || prepare_capture(monitor);
    const bool CAPTURED = READY && hyprimate::workspace::capture_workspace(*g_pHyprRenderer,
        m_begin_render,
        monitor,
        target,
        RESOURCES,
        capture_kind,
        DRAW,
        &data,
        [](void *opaque) { return static_cast<DrawData *>(opaque)->allowed(); });
    // Capture markers are restored by scope guards, also on exceptions.
    release_floating_tail(entry, frame);
    const bool COMPLETE =
        entry.capture_policy.complete({.native_captured = CAPTURED && !entry.capture_failed,
            .wallpaper_captured = entry.wallpaper_captured}) &&
        (!AUTHORED || (data.allowed() && burn_window_planes_allowed(monitor)));
    if (m_capture_profile == WorkspaceCaptureProfile::SceneStack && frame.wallpaper_comparable) {
        auto &probe = entry.shell_probe_identity;
        capture_wallpaper_identity(entry, monitor, probe);
        frame.wallpaper_comparable = COMPLETE && wallpaper_stable && !background_fadeout(monitor) &&
            hyprimate::workspace::wallpaper_matches<SP<Render::ITexture>>(identity, probe);
    }
    frame.shader_readable = COMPLETE && RESOURCES->isolated();
    if (AUTHORED && frame.shader_readable) frame.shader_receipt = ++entry.capture_serial;
    if (COMPLETE && !hyprimate::workspace::blocks_surface_feedback(capture_kind) &&
        data.allowed()) {
        entry.frame_feedback.normal = monitor->m_activeWorkspace;
        entry.frame_feedback.special = monitor->m_activeSpecialWorkspace &&
                monitor->m_activeSpecialWorkspace->m_alpha->value() > 0.F
            ? monitor->m_activeSpecialWorkspace : PHLWORKSPACE{};
    }
    if (!COMPLETE) {
        LOG(Log::DEBUG,
            "[hyprimate] workspace fallback reason=capture-incomplete monitor={} kind={} native={} "
            "pass_failed={} wallpaper={}",
            monitor->m_name,
            static_cast<int>(kind),
            CAPTURED,
            entry.capture_failed,
            entry.wallpaper_captured);
    }
    return COMPLETE;
}


bool CWorkspaceAnimation::Impl::prepare_frame(
    MonitorState &entry, TurnKind kind, hyprimate::workspace::WorkspaceCapture &frame, double mix) {
    auto &blend = kind == TurnKind::SourceIsolated ? entry.source_blend : entry.destination_blend;
    if (!blend.stale) {
        return true;
    }
    frame.previous = blend.stale;  // One bounded immutable generation.
    frame.live_mix = mix;
    struct PresentationPort {
        using Floating = hyprimate::workspace::WorkspaceFloating;
        using Facts = hyprimate::workspace::FloatingFacts;
        MonitorState::CaptureBlend *blend;
        hyprimate::workspace::WorkspaceCapture *frame;
        const std::vector<Floating> *live;
        [[nodiscard]] std::size_t old_count() const {
            return blend->stale->floating ? blend->stale->floating->size() : 0;
        }
        [[nodiscard]] std::size_t live_count() const {
            return live != nullptr ? live->size() : 0;
        }
        [[nodiscard]] static Facts facts(const Floating &window) {
            return {.identity = window.identity,
                .rect = {window.rect.x, window.rect.y, window.rect.width, window.rect.height},
                .opacity = window.opacity,
                .order = window.order};
        }
        [[nodiscard]] Facts old_window(std::size_t index) const {
            return facts((*blend->stale->floating)[index]);
        }
        [[nodiscard]] Facts live_window(std::size_t index) const {
            return facts((*live)[index]);
        }
        void begin(std::size_t count) const {
            if (count == 0) {
                return;
            }
            if (!blend->presentation) {
                blend->presentation = std::make_shared<std::vector<Floating>>();
            }
            blend->presentation->clear();
            blend->presentation->reserve(count);
            frame->floating = blend->presentation;
        }
        void emit(const hyprimate::workspace::FloatingPresentation &command) const {
            blend->presentation->push_back(
                command.stale ? (*blend->stale->floating)[command.index] : (*live)[command.index]);
            auto &item = blend->presentation->back();
            item.opacity = command.facts.opacity;
            const auto &rect = command.facts.rect;
            item.rect = {rect[0], rect[1], rect[2], rect[3]};
            item.order = command.facts.order;
            if (command.previous.has_value()) {
                item.previous_layer = (*blend->stale->floating)[*command.previous].layer;
                item.live_mix = command.live_mix;
            }
        }
    } port{.blend = &blend, .frame = &frame, .live = frame.floating.get()};
    auto *active_turn = turn(entry.monitor.lock());
    return active_turn != nullptr && active_turn->present_floating(kind, port, mix);
}

bool CWorkspaceAnimation::Impl::TurnPort::scene_safe() {
    return hyprimate::workspace::capture_scene_safe(scene_facts());
}
bool CWorkspaceAnimation::Impl::TurnPort::hud_safe() const {
    return native_hud_safe(entry->monitor.lock());
}
bool CWorkspaceAnimation::Impl::TurnPort::buffers(bool /*active*/) const {
    return !owner->m_leasing_workspace_views && owner->ensure_buffers(*entry, entry->monitor.lock());
}
bool CWorkspaceAnimation::Impl::TurnPort::capture(
    TurnKind kind, const hyprimate::workspace::TurnComposition<Workspace> &composition) const {
    const auto MONITOR = entry->monitor.lock();
    const auto TARGET = kind == TurnKind::SourceIsolated ? entry->source : entry->destination;
    auto &frame = kind == TurnKind::SourceIsolated ? entry->source_frame : entry->destination_frame;
    frame.identity = composition.identity;
    frame.endpoint = composition.endpoint();
    if (!owner->capture(*entry, MONITOR, composition.workspace.lock(), kind, TARGET)) {
        return false;
    }
    if (reuse_captures()) {
        LOG(Log::DEBUG, "[hyprimate] workspace shader endpoint capture width={} height={}",
            TARGET->m_size.x, TARGET->m_size.y);
    }
    return true;
}

bool CWorkspaceAnimation::Impl::TurnPort::reuse_captures() const {
    return owner->m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::Legacy &&
        entry->effect_program && !entry->effect_declined;
}

hyprimate::workspace::InactiveSourceFacts
CWorkspaceAnimation::Impl::TurnPort::inactive_source_facts(
    const hyprimate::workspace::TurnComposition<Workspace> &composition) const {
    const auto MONITOR = entry->monitor.lock();
    hyprimate::workspace::InactiveSourceFacts facts{.monitor = MONITOR != nullptr,
        .source = !composition.workspace.expired(),
        .active_special = MONITOR && MONITOR->m_activeSpecialWorkspace != nullptr};
    for (const auto &layer : Desktop::layerState()->layers()) {
        if (layer->m_monitor.lock() != MONITOR) {
            continue;
        }
        if (const auto HEAD = layer->popupHead(); HEAD) {
            HEAD->breadthfirst(
                [&](const WP<Desktop::View::CPopup> &weak, void *) {
                    const auto ITEM = weak.lock();
                    facts.popup = facts.popup || (ITEM && ITEM->mapped());
                },
                nullptr);
        }
    }
    if (MONITOR) {
        auto &shell = entry->shell_probe_identity;
        owner->capture_wallpaper_identity(*entry, MONITOR, shell, true);
        facts.shell_matches = hyprimate::workspace::wallpaper_matches<SP<Render::ITexture>>(
            shell, entry->source_shell_identity);
    }
    return facts;
}

bool CWorkspaceAnimation::Impl::TurnPort::capture_inactive_source(
    const hyprimate::workspace::TurnComposition<Workspace> &composition) const {
    return owner->capture(*entry,
        entry->monitor.lock(),
        composition.workspace.lock(),
        TurnKind::SourceIsolated,
        entry->source,
        true);
}

bool CWorkspaceAnimation::Impl::TurnPort::clone_capture(TurnKind kind) const {
    return owner->begin_refresh(*entry, entry->monitor.lock(), kind);
}

void CWorkspaceAnimation::Impl::TurnPort::release_blend(TurnKind kind) const {
    Impl::release_blend(
        *entry, kind == TurnKind::SourceIsolated ? entry->source_blend : entry->destination_blend);
}

void CWorkspaceAnimation::Impl::TurnPort::damage() const {
    Impl::damage(entry->monitor.lock());
}

void CWorkspaceAnimation::Impl::TurnPort::landed() const {
    const auto MONITOR = entry->monitor.lock();
    LOG(Log::DEBUG,
        "[hyprimate] workspace landed monitor={}",
        MONITOR ? MONITOR->m_name : "<removed>");
}

void CWorkspaceAnimation::Impl::TurnPort::diagnostic(std::string_view reason) const {
    const auto MONITOR = entry->monitor.lock();
    LOG(Log::DEBUG,
        "[hyprimate] workspace fallback reason={} monitor={} style={}",
        reason,
        MONITOR ? MONITOR->m_name : "<removed>",
        static_cast<std::uint64_t>(owner->m_style_kind));
    if (reason.contains("scene") || reason == "stage-buffers") {
        const auto FACTS = scene_facts();
        LOG(Log::DEBUG,
            "[hyprimate] workspace safety session={} locked={} input={} exclusive={} ime={} "
            "non_window_focus={} protected={} invalid_fadeout={}",
            FACTS.session_available,
            FACTS.locked,
            FACTS.input_available,
            FACTS.exclusive_input,
            FACTS.input_method,
            FACTS.non_window_focus,
            FACTS.protected_content,
            FACTS.invalid_fadeout);
    }
}

std::vector<CWorkspaceAnimation::Impl::Snapshot> CWorkspaceAnimation::Impl::snapshot(
    std::initializer_list<PHLMONITOR> monitors) {
    const auto keep_alive = shared_from_this();
    const auto KEY = profile_key();
    const hyprimate::workspace::ProfileCpuScope CPU{KEY, hyprimate::perf::Phase::Setup};
    const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
    const auto lifecycle = m_lifecycle;
    std::vector<Snapshot> result;
    result.reserve(monitors.size());
    for (const auto &monitor : monitors) {
        if (std::ranges::any_of(
                result, [&](const auto &item) { return item.monitor == monitor; })) {
            continue;
        }
        if (!ready(monitor) || !monitor->m_activeWorkspace) {
            if (monitor) {
                LOG(Log::DEBUG,
                    "[hyprimate] workspace fallback reason=output-not-ready monitor={}",
                    monitor->m_name);
            }
            continue;
        }
        const bool acquire = turn(monitor) == nullptr;
        if (acquire && !m_admit_turns) {
            continue;
        }
        const auto entry = ensure_state(monitor);
        if (acquire) {
            entry->latch_effect();
        }
        const auto staged = m_turns.get(monitor_key(monitor), entry->port);
        Snapshot item{.monitor = monitor,
            .composition = composition(monitor, true),
            .ready = false,
            .state = entry,
            .turn = staged,
            .revision = staged->revision() + 1,
            .lifecycle = lifecycle};
        item.ready = staged->stage(item.composition);
        if (m_lifecycle != lifecycle || turn(monitor) != staged.get() ||
            staged->revision() != item.revision) {
            continue;
        }
        item.ready = item.ready && composition_id(monitor) == item.composition.identity;
        if (!item.ready) {
            erase_state(monitor);
        } else if (m_uses_previews && !staged->active() && safe_scene()) {
            remember_wallpaper(monitor,
                monitor->m_activeSpecialWorkspace ? monitor->m_activeSpecialWorkspace
                                                  : monitor->m_activeWorkspace,
                entry->source_wallpaper);
        }
        result.push_back(std::move(item));
    }
    return result;
}

void CWorkspaceAnimation::Impl::finish(std::vector<Snapshot> &snapshots) {
    const auto keep_alive = shared_from_this();
    const auto KEY = profile_key();
    const hyprimate::workspace::ProfileCpuScope CPU{KEY, hyprimate::perf::Phase::Setup};
    const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
    for (const auto &item : snapshots) {
        if (!item.ready || !item.monitor) {
            continue;
        }
        const auto entry = item.state;
        const auto active_turn = item.turn;
        const auto current = [&] {
            return item.lifecycle == m_lifecycle && turn(item.monitor) == active_turn.get() &&
                   active_turn && active_turn->revision() == item.revision;
        };
        if (!entry || !current()) {
            continue;
        }
        const auto AFTER = composition(item.monitor, true);
        if (!m_admit_turns &&
            !transition_destination_allowed(item.monitor, AFTER.identity)) {
            cancel_transition(item.monitor);
            continue;
        }
        if (item.composition.identity != AFTER.identity) {
            // Internal switches and placement swaps bypass startAnimation entirely.
            // A previously hidden incoming workspace can still have zero alpha or
            // a native slide offset. Establish its native endpoint before capture.
            if (auto animate = ::original<AnimateFn>(m_animate_hook)) {
                const auto NORMALIZE = [&](const PHLWORKSPACE &workspace) {
                    if (!workspace ||
                        (workspace->m_alpha->value() == 1.F && workspace->m_alpha->goal() == 1.F &&
                            workspace->m_renderOffset->value() == Vector2D{} &&
                            workspace->m_renderOffset->goal() == Vector2D{})) {
                        return;
                    }
                    animate(workspace,
                        Animation::Workspace::ANIMATION_TYPE_IN,
                        true,
                        true,
                        std::nullopt);
                };
                NORMALIZE(item.monitor->m_activeWorkspace);
                if (!current() || composition_id(item.monitor) != AFTER.identity) {
                    continue;
                }
                NORMALIZE(item.monitor->m_activeSpecialWorkspace);
                if (!current() || composition_id(item.monitor) != AFTER.identity) {
                    continue;
                }
            }
        }
        active_turn->begin(
            item.composition, AFTER, entry->base_duration, entry->curve, item.native_direction);
        if (turn(item.monitor) != active_turn.get() || item.lifecycle != m_lifecycle ||
            active_turn->revision() != item.revision + 1) {
            continue;
        }
        if (item.composition.identity != AFTER.identity) {
            LOG(Log::DEBUG,
                "[hyprimate] workspace request monitor={} before={} after={} accepted={} "
                "presented={}",
                item.monitor->m_name,
                item.composition.identity,
                AFTER.identity,
                active_turn->active(),
                active_turn->presented_once());
        }
        if (!active_turn->active()) {
            erase_state(item.monitor);
        }
    }
}

void CWorkspaceAnimation::Impl::mutate(
    const std::vector<PHLMONITOR> &monitors, const std::function<void()> &original) {
    const auto keep_alive = shared_from_this();
    if (!hyprimate::workspace::WorkspaceTurn<TurnPort>::intercept_mutation(
            {.enabled = m_turns.enabled(),
                .capture_depth = m_capture_depth,
                .mutation_depth = m_mutation_depth})) {
        original();
        return;
    }
    std::vector<Snapshot> before;
    before.reserve(monitors.size());
    for (const auto &monitor : monitors) {
        if (std::ranges::any_of(
                before, [&](const auto &item) { return item.monitor == monitor; })) {
            continue;
        }
        auto one = snapshot({monitor});
        if (!one.empty()) {
            before.push_back(std::move(one.front()));
        }
    }
    struct MutationDepth {
        Impl *owner;
        explicit MutationDepth(Impl &value) : owner(&value) {
            ++owner->m_mutation_depth;
        }
        MutationDepth(const MutationDepth &) = delete;
        MutationDepth &operator=(const MutationDepth &) = delete;
        MutationDepth(MutationDepth &&) = delete;
        MutationDepth &operator=(MutationDepth &&) = delete;
        ~MutationDepth() {
            --owner->m_mutation_depth;
            owner->m_mutation_snapshots = {};
        }
    };
    const MutationDepth DEPTH{*this};
    m_mutation_snapshots = std::span<Snapshot>{before};
    original();
    m_mutation_snapshots = {};
    finish(before);
}

CWorkspaceAnimation::Impl::Snapshot *CWorkspaceAnimation::Impl::staged_mutation(
    const PHLMONITOR &monitor) {
    const auto FOUND = std::ranges::find_if(
        m_mutation_snapshots, [&](const Snapshot &item) { return item.monitor == monitor; });
    if (FOUND == m_mutation_snapshots.end()) {
        return nullptr;
    }
    const auto *current = turn(monitor);
    if (!hyprimate::workspace::staged_mutation_current({.ready = FOUND->ready,
            .same_lifecycle = FOUND->lifecycle == m_lifecycle,
            .same_turn = FOUND->turn && current == FOUND->turn.get(),
            .same_revision = current != nullptr && current->revision() == FOUND->revision})) {
        return nullptr;
    }
    return &*FOUND;
}

bool CWorkspaceAnimation::Impl::transition_destination_allowed(
    const PHLMONITOR &monitor, std::int64_t identity) {
    const auto *ACTIVE_TURN = turn(monitor);
    return hyprimate::workspace::transition_destination_allowed({.new_pair_admitted =
            m_admit_turns,
        .active_pair = ACTIVE_TURN && ACTIVE_TURN->active(),
        .requested = identity,
        .source = ACTIVE_TURN ? ACTIVE_TURN->source().identity : 0,
        .destination = ACTIVE_TURN ? ACTIVE_TURN->destination().identity : 0});
}

bool CWorkspaceAnimation::Impl::transition_destination_allowed(const PHLMONITOR &monitor,
    const PHLWORKSPACE &normal,
    const PHLWORKSPACE &special) {
    return transition_destination_allowed(monitor, m_compositions.get(normal, special));
}

void CWorkspaceAnimation::Impl::cancel_transition(const PHLMONITOR &monitor) {
    if (monitor && (turn(monitor) != nullptr || state(monitor) != nullptr)) {
        erase_state(monitor);
        damage(monitor);
    }
}

bool CWorkspaceAnimation::Impl::special_workspace_in_native_scene() const {
    return std::ranges::any_of(
        State::Workspace::state()->workspaces(), [](const auto &weak) {
            const auto workspace = weak.lock();
            return workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL &&
                   hyprimate::workspace::special_workspace_in_native_scene(
                       workspace->m_alpha->value(), workspace->m_alpha->isBeingAnimated());
        });
}

bool CWorkspaceAnimation::Impl::burn_window_planes_allowed(
    const PHLMONITOR &monitor, bool special_request) const {
    if (!m_window_planes) {
        return true;
    }
    const bool ACTIVE_SPECIAL = monitor && monitor->m_activeSpecialWorkspace;
    const float DIM_VALUE =
        monitor && monitor->m_specialDim ? monitor->m_specialDim->value() : 0.F;
    const float DIM_GOAL =
        monitor && monitor->m_specialDim ? monitor->m_specialDim->goal() : 0.F;
    const float BLUR_VALUE =
        monitor && monitor->m_specialBlur ? monitor->m_specialBlur->value() : 0.F;
    const float BLUR_GOAL =
        monitor && monitor->m_specialBlur ? monitor->m_specialBlur->goal() : 0.F;
    const bool SPECIAL_RENDERING = !special_request && !ACTIVE_SPECIAL && DIM_VALUE == 0.F &&
                                   DIM_GOAL == 0.F && BLUR_VALUE == 0.F && BLUR_GOAL == 0.F &&
                                   special_workspace_in_native_scene();
    return hyprimate::workspace::window_plane_capture_allowed({.required = true,
        .active_special = ACTIVE_SPECIAL,
        .special_rendering = SPECIAL_RENDERING,
        .dim_value = DIM_VALUE,
        .dim_goal = DIM_GOAL,
        .blur_value = BLUR_VALUE,
        .blur_goal = BLUR_GOAL,
        .special_request = special_request});
}
void CWorkspaceAnimation::Impl::decline_burn_transition(
    std::initializer_list<PHLMONITOR> monitors) {
    for (const auto &monitor : monitors) {
        cancel_transition(monitor);
    }
}

void CWorkspaceAnimation::Impl::decline_all_burn_transitions() {
    for (const auto &monitor : State::monitorState()->monitors()) {
        cancel_transition(monitor);
    }
}

void CWorkspaceAnimation::Impl::capture_gesture(const PHLMONITOR &monitor) {
    const auto keep_alive = shared_from_this();
    const auto gesture_revision = ++m_gesture_revision;
    if (m_capture_depth != 0 || !m_turns.enabled() || !monitor) {
        return;
    }
    if (m_window_planes && !burn_window_planes_allowed(monitor)) {
        decline_burn_transition({monitor});
        return;
    }
    auto captured = snapshot({monitor});
    if (gesture_revision == m_gesture_revision && !captured.empty() && captured.front().ready) {
        m_gesture_monitor = monitor;
    }
}

void CWorkspaceAnimation::Impl::clear_gesture() {
    ++m_gesture_revision;
    const auto MONITOR = m_gesture_monitor.lock();
    m_gesture_monitor.reset();
    if (!MONITOR) {
        return;
    }
    if (auto *active_turn = turn(MONITOR); active_turn != nullptr) {
        active_turn->release_gesture();
        if (!active_turn->active()) {
            erase_state(MONITOR);
        }
    }
}

bool CWorkspaceAnimation::Impl::needs_native_prime(const PHLMONITOR &monitor, bool enabled) const {
    return hyprimate::workspace::WorkspaceTurn<TurnPort>::prime_native({.enabled = enabled,
        .output_configured = monitor && monitor->m_enabled && monitor->m_output &&
                             monitor->m_drmFormat != DRM_FORMAT_INVALID &&
                             monitor->m_transformedSize.x > 0 && monitor->m_transformedSize.y > 0,
        .presented = ready(monitor)});
}

void CWorkspaceAnimation::Impl::prime_outputs() const {
    bool warm = m_style_warm_pending;
    for (const auto &monitor : State::monitorState()->monitors()) {
        // Shader preparation needs a native POST even on an already primed
        // output. One output suffices for the selected renderer.
        if (needs_native_prime(monitor, true) || (warm && ready(monitor))) {
            damage(monitor);
            warm = false;
        }
    }
}

void CWorkspaceAnimation::Impl::inhibit_scanout(const PHLMONITOR &monitor) {
    if (!monitor || monitor->m_solitaryClient.expired()) {
        return;
    }
    if (std::ranges::none_of(
            m_scanout_inhibited, [&](const auto &weak) { return weak.lock() == monitor; })) {
        m_scanout_inhibited.emplace_back(monitor);
    }
    monitor->m_solitaryClient.reset();
}

void CWorkspaceAnimation::Impl::restore_scanout(const PHLMONITOR &monitor) {
    auto inhibited = std::exchange(m_scanout_inhibited, {});
    for (const auto &weak : inhibited) {
        const auto candidate = weak.lock();
        if (!candidate) {
            continue;
        }
        if (monitor && candidate != monitor) {
            m_scanout_inhibited.push_back(weak);
        } else {
            candidate->recheckSolitary();
        }
    }
}

void CWorkspaceAnimation::Impl::pre_checks(const PHLMONITOR &monitor) {
    if (needs_native_prime(monitor, m_admit_turns && m_turns.enabled()) ||
        (m_style_warm_pending && m_turns.enabled() && ready(monitor))) {
        // A scanout frame returns before RENDER_POST. Force one ordinary native
        // frame, not a capture, to establish safe render-resource readiness.
        inhibit_scanout(monitor);
    }
    if (const auto *active_turn = turn(monitor); active_turn != nullptr && active_turn->active()) {
        inhibit_scanout(monitor);
    }
}

void CWorkspaceAnimation::Impl::pre_render(const PHLMONITOR &monitor) {
    const auto keep_alive = shared_from_this();
    if (!monitor || m_capture_depth != 0) {
        return;
    }
    if (m_window_planes && !burn_window_planes_allowed(monitor)) {
        decline_burn_transition({monitor});
        return;
    }
    const auto *slot = state_slot(monitor);
    if (!slot) {
        return;
    }
    // Native capture can synchronously remove the monitor or replace its turn. Keep
    // their storage alive, but do not grant the old frame authority over a replacement.
    const auto entry = *slot;
    const auto active_turn = m_turns.pin(monitor_key(monitor));
    if (!active_turn || !active_turn->active()) {
        return;
    }
    if (m_capture_profile != hyprimate::shader::WorkspaceCaptureProfile::Legacy &&
        (!capture_signature_matches(*entry, monitor) ||
            !workspace_on_output(active_turn->source().workspace.lock(), monitor) ||
            !workspace_on_output(active_turn->destination().workspace.lock(), monitor))) {
        cancel_transition(monitor);
        return;
    }
    const auto KEY = profile_key();
    const hyprimate::workspace::ProfileCpuScope CPU{KEY, hyprimate::perf::Phase::Update};
    const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
    const auto NOW = Clock::now();
    const auto ELAPSED = std::chrono::duration<double>(NOW - entry->last).count();
    entry->last = NOW;
    const auto current = composition(monitor);
    entry->frame_feedback = {};
    const hyprimate::workspace::ScopedRestore feedback{entry->allow_feedback_capture};
    entry->allow_feedback_capture = true;
    const auto OUTCOME = active_turn->frame(current, ELAPSED);
    if (turn(monitor) != active_turn.get() ||
        OUTCOME == hyprimate::workspace::WorkspaceTurn<TurnPort>::FrameOutcome::Superseded) {
        return;
    }
    if (OUTCOME == hyprimate::workspace::WorkspaceTurn<TurnPort>::FrameOutcome::Finished) {
        erase_state(monitor);
        return;
    }
    if (m_uses_previews && active_turn->drawable()) {
        InventoryPort port{.owner = this,
            .entry = entry.get(),
            .monitor = monitor,
            .turn_identity = active_turn.get(),
            .turn_revision = active_turn->revision(),
            .inventory_revision = m_inventory_revision,
            .composition_identity = current.identity};
        active_turn->prepare_inventory(port);
        if (turn(monitor) != active_turn.get() || active_turn->revision() != port.turn_revision) {
            return;
        }
        if (composition_id(monitor) != current.identity) {
            active_turn->cancel("preview-composition-changed");
        }
    }
    if (!active_turn->active()) {
        erase_state(monitor);
    }
}

std::uint64_t CWorkspaceAnimation::Impl::queue(
    Render::CRenderContext &ctx, const PHLMONITOR &monitor, const Time::steady_tp &now,
    std::uint64_t output_serial) {
    if (!same_output_submission(ctx, monitor, output_serial) || output_submission.native_queued ||
        output_submission.replacement)
        return 0;
    if (m_style_draw_depth != 0 || !hyprimate::workspace::WorkspaceTurn<TurnPort>::queue_context(
                                       {.monitor = monitor != nullptr,
                                           .capture_depth = m_capture_depth,
                                           .capture = ctx.m_renderingCapture,
                                           .snapshot = ctx.m_renderingSnapshot,
                                           .read_only = ctx.readOnlyEffects()})) {
        return false;
    }
    const auto keep_alive = shared_from_this();
    if (m_window_planes && !burn_window_planes_allowed(monitor)) {
        decline_burn_transition({monitor});
        return false;
    }
    const auto *slot = state_slot(monitor);
    const auto entry = slot ? *slot : nullptr;
    const auto active_turn = m_turns.pin(monitor_key(monitor));
    if (entry == nullptr || active_turn == nullptr) {
        return false;
    }
    const bool AUTHORED = m_capture_profile != hyprimate::shader::WorkspaceCaptureProfile::Legacy;
    if (AUTHORED && m_package_live_layers && debug_pass_enabled()) {
        cancel_transition(monitor);
        return false;
    }
    if (AUTHORED && (!entry->effect_program || entry->effect_declined ||
            m_leasing_workspace_views || !workspace_output_context(ctx, monitor) ||
            !capture_signature_matches(*entry, monitor) ||
            !workspace_on_output(active_turn->source().workspace.lock(), monitor) ||
            !workspace_on_output(active_turn->destination().workspace.lock(), monitor) ||
            !entry->source_frame.shader_receipt || !entry->destination_frame.shader_receipt ||
            entry->source_frame.identity != active_turn->source().identity ||
            entry->destination_frame.identity != active_turn->destination().identity)) {
        cancel_transition(monitor);
        return false;
    }
    const auto KEY = profile_key();
    const hyprimate::workspace::ProfileCpuScope CPU{KEY, hyprimate::perf::Phase::Update};
    const hyprimate::workspace::ProfileAttribution ATTRIBUTION{KEY};
    if (!AUTHORED) {
        entry->source_frame.endpoint = active_turn->source().endpoint();
        entry->destination_frame.endpoint = active_turn->destination().endpoint();
    }
    const auto capture_stamp = [&](const hyprimate::workspace::WorkspaceCapture &capture) {
        if (!AUTHORED) return capture;
        hyprimate::workspace::WorkspaceCapture stamp{};
        stamp.identity = capture.identity;
        stamp.endpoint = capture.endpoint;
        stamp.shader_receipt = capture.shader_receipt;
        return stamp;
    };
    hyprimate::workspace::WorkspaceFrame frame{.source = capture_stamp(entry->source_frame),
        .destination = capture_stamp(entry->destination_frame),
        .presentation = entry->presentation,
        .neighbors = entry->neighbors,
        .native_hud = m_native_hud,
        .source_view = {},
        .destination_view = {}};
    const bool RESOURCES_READY = entry->source && entry->destination && entry->presentation;
    const auto revision = active_turn->revision() + 1;
    const auto ticket = active_turn->queue(RESOURCES_READY, [&] {
        if (AUTHORED) {
            auto source = entry->source_frame;
            auto destination = entry->destination_frame;
            if (m_capture_profile == hyprimate::shader::WorkspaceCaptureProfile::SceneStack) {
                const auto stamp = [&](TurnKind kind, const auto &current, auto &blend,
                                       auto &view_stamp) {
                    const float mix = blend.stale && !blend.published ? 0.F
                        : static_cast<float>(active_turn->blend_mix(kind));
                    view_stamp.current = view_generation(current);
                    view_stamp.previous = blend.stale ? view_generation(*blend.stale)
                        : hyprimate::workspace::WorkspaceViewGeneration{};
                    view_stamp.mix = mix;
                    return stack_view_capture(current, blend, mix);
                };
                source = stamp(TurnKind::SourceIsolated, entry->source_frame,
                    entry->source_blend, frame.source_view);
                destination = stamp(TurnKind::DestinationLive, entry->destination_frame,
                    entry->destination_blend, frame.destination_view);
            }
            return hyprimate::workspace::lease_workspace_views(source, destination,
                entry->presentation, monitor->m_transformedSize, m_capture_profile,
                ctx.m_data.outFB, ctx.m_data.currentFB, m_package_item_scene).has_value();
        }
        return prepare_frame(*entry,
                   TurnKind::SourceIsolated,
                   frame.source,
                   active_turn->blend_mix(TurnKind::SourceIsolated)) &&
               prepare_frame(*entry,
                   TurnKind::DestinationLive,
                   frame.destination,
                   active_turn->blend_mix(TurnKind::DestinationLive));
    });
    if (turn(monitor) != active_turn.get() || active_turn->revision() != revision) {
        return false;
    }
    if (!ticket) {
        if (!active_turn->active()) {
            erase_state(monitor);
        }
        return false;
    }
    sample_resources(KEY, *entry);
    Render::IHyprRenderer::addPassElement(ctx,
        makeUnique<CWorkspacePresentationPass>(ticket,
            output_serial,
            ctx,
            monitor,
            active_turn,
            entry,
            now,
            AUTHORED && m_package_live_layers,
            std::move(frame),
            (m_capture_profile != hyprimate::shader::WorkspaceCaptureProfile::SceneStack ||
                (entry->source_frame.wallpaper_comparable &&
                 entry->destination_frame.wallpaper_comparable)) &&
                hyprimate::workspace::wallpaper_matches<SP<Render::ITexture>>(
                    entry->source_wallpaper_identity, entry->destination_wallpaper_identity),
            entry->frame_feedback,
            KEY));
    if (!AUTHORED) active_turn->replay_hud([&](hyprimate::workspace::HudReplay step) {
        using hyprimate::workspace::HudReplay;
        const auto revision = active_turn->revision();
        const auto REPLAY = [&](const PHLLSREF &weak, bool popup) {
            if (turn(monitor) != active_turn.get() || active_turn->revision() != revision ||
                !safe_scene() || (replays_layers() && !native_hud_safe(monitor))) {
                return;
            }
            if (const auto SURFACE = weak.lock()) {
                ((*g_pHyprRenderer).*PreviewDrawAccess::LAYER)(
                    ctx, SURFACE, monitor, now, popup, false, false);
            }
        };
        if (step == HudReplay::Blur || step == HudReplay::RestoreBlur) {
            Render::IHyprRenderer::addPassElement(ctx,
                makeUnique<CWorkspaceHudBlurPass>(
                    active_turn, monitor, step == HudReplay::RestoreBlur));
        } else if (step == HudReplay::Popups) {
            const auto layers_snapshot = monitor->m_layerSurfaceLayers;
            for (const auto &layers : layers_snapshot) {
                for (const auto &weak : layers) {
                    REPLAY(weak, true);
                }
            }
        } else {
            auto layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            if (step == HudReplay::Bottom) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
            } else if (step == HudReplay::Top) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
            }
            const auto layers_snapshot = monitor->m_layerSurfaceLayers[layer];
            for (const auto &weak : layers_snapshot) {
                REPLAY(weak, false);
            }
        }
    });
    return turn(monitor) == active_turn.get() && active_turn->revision() == revision &&
           active_turn->active() && safe_scene() && (!replays_layers() || native_hud_safe(monitor)) &&
           (!AUTHORED || !m_package_live_layers || !debug_pass_enabled()) &&
           same_output_submission(ctx, monitor, output_serial) &&
           !output_submission.native_queued && !output_submission.replacement
               ? ticket : 0;
}

void CWorkspaceAnimation::Impl::damage(const PHLMONITOR &monitor) {
    if (!monitor) {
        return;
    }
    monitor->addDamage(CBox{0, 0, monitor->m_transformedSize.x, monitor->m_transformedSize.y});
    monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
}

void CWorkspaceAnimation::Impl::erase_state(const PHLMONITOR &monitor) {
    const auto *slot = state_slot(monitor);
    const auto entry = slot ? *slot : nullptr;
    std::erase_if(m_states, [&](const auto &candidate) { return candidate == entry; });
    if (monitor) {
        m_turns.remove(monitor_key(monitor));
    }
    restore_scanout(monitor);
}


void CWorkspaceAnimation::Impl::remove_monitor(const PHLMONITOR &monitor) {
    if (!monitor) {
        return;
    }
    ++m_inventory_revision;  // Other monitors can hold previews from this output.
    std::erase_if(m_ready_monitors, [&](const auto &item) {
        return item.monitor.expired() || item.monitor.lock() == monitor;
    });
    m_observed.remove_monitor(PHLMONITORREF{monitor});
    erase_state(monitor);
}

void CWorkspaceAnimation::Impl::clear() {
    m_turns.reload();
    ++m_lifecycle;
    ++m_gesture_revision;
    const auto states = std::exchange(m_states, {});
    m_mutation_snapshots = {};
    m_gesture_monitor.reset();
    m_turns.clear();
    for (const auto &entry : states) {
        if (const auto MONITOR = entry->monitor.lock()) {
            damage(MONITOR);
        }
    }
    restore_scanout();
}

CWorkspaceAnimation::CWorkspaceAnimation(HANDLE handle) : m_impl(std::make_shared<Impl>(handle)) {
}
CWorkspaceAnimation::~CWorkspaceAnimation() {
    m_impl->shutdown();
}
bool CWorkspaceAnimation::install(std::string &error) {
    const auto impl = m_impl;
    return impl->install(error);
}
void CWorkspaceAnimation::shutdown() {
    const auto impl = m_impl;
    impl->shutdown();
}
void CWorkspaceAnimation::configure(
    const hyprimate::config::SWorkspaceSettings &settings, bool force) {
    const auto impl = m_impl;
    impl->configure(settings, force);
}
void CWorkspaceAnimation::on_render_pre_checks(const PHLMONITOR &monitor) {
    const auto impl = m_impl;
    const auto output = monitor;
    impl->pre_checks(output);
}
void CWorkspaceAnimation::on_render_pre(const PHLMONITOR &monitor) {
    const auto impl = m_impl;
    const auto output = monitor;
    impl->pre_render(output);
}
bool CWorkspaceAnimation::turn_active(const PHLMONITOR &monitor) const {
    const auto *turn = m_impl->turn(monitor);
    return turn && turn->active();
}
void CWorkspaceAnimation::set_prepare_capture(std::function<bool(const PHLMONITOR &)> callback) {
    m_impl->prepare_capture = std::move(callback);
}
void CWorkspaceAnimation::remove_monitor(const PHLMONITOR &monitor) {
    const auto impl = m_impl;
    const auto output = monitor;
    impl->remove_monitor(output);
}
void CWorkspaceAnimation::clear() {
    const auto impl = m_impl;
    impl->clear();
}
