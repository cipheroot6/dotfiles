// Private nested-compositor probe. This is not an output authority or a production effect.
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <lua.hpp>

#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/state/LayerState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/output/MonitorFrameScheduler.hpp>
#include <hyprland/src/output/OutputCommitCoordinator.hpp>
#include <hyprland/src/output/MonitorResources.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/SceneResources.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/pass/RectPassElement.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>

#include "../../src/workspace/WorkspaceCaptureScope.hpp"

namespace {
    constexpr const char *PASS_NAME = "post-windows-target-probe";
    constexpr const char *SAMPLE_PASS_NAME = "post-windows-target-sample";
    constexpr const char *TARGET_TITLE = "PaperEvidence-post-windows-target-marker";
    constexpr double X = 120, Y = 80, WIDTH = 180, HEIGHT = 90;
    struct SamplePoint {
        GLint x;
        GLint y;
    };
    constexpr std::array<SamplePoint, 3> SAMPLE_POINTS{{{160, 100}, {250, 140}, {290, 100}}};
    // Outside the ordinary body and Top strip, strictly inside the rectangle.
    constexpr int PATCH_X = 288, PATCH_Y = 98, PATCH_SIZE = 5;
    constexpr int DAMAGE_X = 600, DAMAGE_Y = 400, DAMAGE_SIZE = 8;
    constexpr int FOOTPRINT_X = 120, FOOTPRINT_Y = 80, FOOTPRINT_WIDTH = 180, FOOTPRINT_HEIGHT = 90;
    using Footprint = std::array<GLubyte, FOOTPRINT_WIDTH * FOOTPRINT_HEIGHT * 4>;
    enum class EraseMode { none, baseline, no_repair, repair };


    enum class Phase { empty, collecting, issued, sealed, consumed, invalid };

    struct Witness {
        std::uint64_t serial = 0;
        Render::CRenderContext *context = nullptr; // identity only; owned by Hyprland
        Render::CRenderPass *pass = nullptr;
        PHLMONITORREF monitor;
        WP<Aquamarine::IOutput> output;
        WP<Aquamarine::CSwapchain> swapchain;
        Monitor::CMonitorResources *resources = nullptr; // monitor-owned unique object; identity only
        WP<Render::CSceneResources> scene;
        PHLWORKSPACEREF workspace;
        WP<Aquamarine::IBuffer> buffer;
        WP<Render::IRenderbuffer> renderbuffer;
        WP<Render::IFramebuffer> main, out;
        WP<Render::ITexture> color;
        Render::GL::CHyprOpenGLImpl *backend = nullptr; // renderer-owned unique object; identity only
        EGLDisplay display = EGL_NO_DISPLAY;
        EGLContext egl_context = EGL_NO_CONTEXT;
        GLuint main_name = 0, out_name = 0, color_name = 0;
        Vector2D position, size, scene_size, output_size;
        float scale = 0;
        wl_output_transform transform = WL_OUTPUT_TRANSFORM_NORMAL;
        Phase phase = Phase::empty;
        bool patch_damaged = false;
    };

    struct Probe {
        CHyprSignalListener stage;
        CHyprSignalListener output_commit;
        PHLWINDOWREF target;
        PHLMONITORREF target_monitor;
        Witness witness;
        WP<Aquamarine::IOutput> target_output;
        std::uint64_t next_serial = 0;
        bool armed = false;
        bool wrong_target = false;
        bool retained = false, seed_step = false, observed = false, seed_candidate = false;
        std::vector<Witness> seeds;
        Witness pending_witness;
        bool pending_seed = false, pending_observed = false, pending_baseline = false;
        EraseMode erase_mode = EraseMode::none;
        Footprint baseline{}, retained_pixels{};
        Witness baseline_witness;
        bool baseline_valid = false, pipeline_seen = false;
        std::uint64_t baseline_serial = 0;
    } state;

    constexpr int MIRROR_X = 234, MIRROR_Y = 240, MIRROR_WIDTH = 35, MIRROR_HEIGHT = 33;
    using MirrorGlyph = std::array<GLubyte, MIRROR_WIDTH * MIRROR_HEIGHT * 4>;
    using MirrorSentinel = std::array<GLubyte, DAMAGE_SIZE * DAMAGE_SIZE * 4>;
    enum class MirrorStep { idle, baseline, seed, clean, source, destination, done, failed };

    struct MirrorFrame {
        std::uint64_t serial = 0;
        PHLMONITORREF monitor;
        WP<Aquamarine::IOutput> output;
        WP<Aquamarine::IBuffer> buffer;
        WP<Render::IRenderbuffer> renderbuffer;
        WP<Render::IFramebuffer> main, out;
        Render::CRenderContext *context = nullptr;
        GLuint main_name = 0, out_name = 0;
    };

    struct MirrorProbe {
        MirrorStep step = MirrorStep::idle;
        CHyprSignalListener source_commit, destination_commit;
        PHLMONITORREF source, destination;
        WP<Aquamarine::IOutput> source_output, destination_output;
        WP<Aquamarine::CSwapchain> source_swapchain, destination_swapchain;
        PHLWORKSPACEREF workspace;
        Monitor::CMonitorResources *resources = nullptr, *destination_resources = nullptr;
        WP<Render::IFramebuffer> backing;
        WP<Render::ITexture> texture;
        GLuint backing_name = 0, texture_name = 0;
        Vector2D source_position, source_size, destination_size;
        MirrorFrame frame, source_frame, destination_frame;
        MirrorGlyph baseline{}, seed{}, source_glyph{}, destination_glyph{};
        MirrorSentinel before_sentinel{}, source_sentinel{}, destination_sentinel{};
        std::uint64_t next_serial = 0;
        bool baseline_valid = false, seed_valid = false, clean_valid = false;
        bool admitted = false, activated = false, repair = false, pass_seen = false;
        bool source_read = false, source_committed = false;
        bool destination_read = false, destination_committed = false;
        bool retry = false, retry_committed = false, snapshot_pending = false;
    } mirror;

    void receipt(const char *event, std::uint64_t serial, const char *reason) {
        // Flush to the private process stream so the harness can capture the
        // frame immediately; the compositor's debug file can buffer records.
        std::fprintf(stderr, "post-windows-target-probe event=%s serial=%llu reason=%s\n",
            event, static_cast<unsigned long long>(serial), reason);
        std::fflush(stderr);
    }

    bool finite(Vector2D v) { return std::isfinite(v.x) && std::isfinite(v.y); }
    bool positive(Vector2D v) { return finite(v) && v.x > 0 && v.y > 0; }
    bool pixels(Vector2D v) {
        constexpr double MAX = std::numeric_limits<int>::max();
        return positive(v) && v.x <= MAX && v.y <= MAX &&
            std::floor(v.x) == v.x && std::floor(v.y) == v.y;
    }

    // Conservative: do not paint if any mapped window or retained fadeout on this
    // output is protected, even if it is outside the probe's rectangle.
    bool protected_content(const PHLMONITOR &monitor) {
        if (!Desktop::windowState() || !Desktop::layerState() || !Desktop::fadingOutState()) return true;
        for (const auto &window : Desktop::windowState()->windows()) {
            if (window && window->mapped() && window->m_monitor.lock() == monitor &&
                (!window->m_ruleApplicator || window->m_ruleApplicator->noScreenShare().valueOrDefault())) {
                return true;
            }
        }
        for (const auto &layer : Desktop::layerState()->layers()) {
            if (layer && layer->mapped() && layer->m_monitor.lock() == monitor &&
                (!layer->m_ruleApplicator || layer->m_ruleApplicator->noScreenShare().valueOrDefault())) {
                return true;
            }
        }
        for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
            if (fadeout && !fadeout->done() && fadeout->monitor().lock() == monitor &&
                fadeout->source().noScreenShare) return true;
        }
        return false;
    }

    const char *policy(Render::CRenderContext &ctx, const PHLMONITOR &monitor) {
        if (!monitor || !monitor->m_enabled || !monitor->m_dpmsStatus || monitor->m_isUnsafeFallback ||
            !monitor->m_renderingActive || !monitor->m_output || monitor->isMirror()) return "output";
        if (!State::monitorState()) return "monitor-state";
        const auto &monitors = State::monitorState()->monitors();
        if (std::find(monitors.begin(), monitors.end(), monitor) == monitors.end()) return "monitor-unregistered";
        const auto *resources = monitor->resources().get();
        if (!resources || !monitor->m_output->swapchain) return "resources";
        if (!g_pSessionLockManager || g_pSessionLockManager->isSessionLocked()) return "locked";
        if (resources->shouldKeepMirrorFB() || monitor->needsACopyFB() ||
            (ctx.m_data.mainFB && ctx.m_data.mainFB->getMirrorTexture())) return "export-or-mirror";
        if (protected_content(monitor)) return "protected";
        if (!g_pHyprRenderer || !Render::GL::g_pHyprOpenGL ||
            &g_pHyprRenderer->context() != &ctx || !ctx.active() ||
            ctx.m_mode != Render::RENDER_MODE_NORMAL || !ctx.m_swapchainAcquired ||
            ctx.m_gl.fakeFrame || !ctx.m_gl.offloadedFramebuffer ||
            ctx.m_renderingCapture || ctx.m_renderingSnapshot || ctx.readOnlyEffects() ||
            WorkspaceCaptureScope::current_session(ctx)) return "capture-or-context";
        if (ctx.m_data.pMonitor.lock() != monitor ||
            &Render::IHyprRenderer::currentPass(ctx) != &ctx.m_pass ||
            ctx.m_data.projectionType != Render::RPT_MONITOR ||
            !ctx.m_data.renderModif.modifs.empty() || !ctx.m_data.clipBox.empty() ||
            ctx.m_data.renderingTransformedSource || !ctx.m_backdropCaptures.empty()) return "draw-state";
        return nullptr;
    }

    bool observed_egl(const Witness &w) {
        return w.backend && w.backend == Render::GL::g_pHyprOpenGL.get() &&
            w.display != EGL_NO_DISPLAY && w.egl_context != EGL_NO_CONTEXT &&
            w.backend->m_eglDisplay == w.display && w.backend->m_eglContext == w.egl_context &&
            eglGetCurrentDisplay() == w.display && eglGetCurrentContext() == w.egl_context;
    }

    const char *identity(Render::CRenderContext &ctx, const Witness &w) {
        const auto monitor = w.monitor.lock();
        if (const auto reason = policy(ctx, monitor)) return reason;
        const auto *resources = monitor ? monitor->resources().get() : nullptr;
        const auto workspace = w.workspace.lock();
        const auto main = w.main.lock();
        const auto out = w.out.lock();
        const auto color = w.color.lock();
        const auto buffer = w.buffer.lock();
        const auto renderbuffer = w.renderbuffer.lock();
        const auto scene = w.scene.lock();
        const auto output = w.output.lock();
        const auto swapchain = w.swapchain.lock();
        if (&ctx != w.context || &ctx.m_pass != w.pass || !output ||
            monitor->m_output != output || !swapchain ||
            monitor->m_output->swapchain != swapchain ||
            !resources || resources != w.resources ||
            !scene || ctx.sceneResources() != scene ||
            resources->sceneResources() != scene || !workspace ||
            monitor->m_activeWorkspace != workspace || workspace->m_monitor.lock() != monitor ||
            !buffer || ctx.m_currentBuffer != buffer || !renderbuffer ||
            ctx.m_currentRenderbuffer != renderbuffer || renderbuffer->m_hlBuffer.lock() != buffer ||
            !main || !out || main == out || ctx.m_data.mainFB != main ||
            ctx.m_data.currentFB != main || ctx.m_data.outFB != out || renderbuffer->getFB() != out ||
            !color || main->getTexture() != color) return "identity";
        if (monitor->m_position != w.position || monitor->m_size != w.size ||
            monitor->m_transformedSize != w.scene_size || monitor->m_pixelSize != w.output_size ||
            monitor->m_scale != w.scale || monitor->m_transform != w.transform ||
            main->m_size != w.scene_size || out->m_size != w.output_size) return "geometry";
        if (out->m_size != buffer->size) return "output-buffer-extent";
        auto *main_gl = dynamic_cast<Render::GL::CGLFramebuffer *>(main.get());
        auto *out_gl = dynamic_cast<Render::GL::CGLFramebuffer *>(out.get());
        if (!main_gl || !out_gl) return "framebuffer-not-gles";
        if (!main->isAllocated()) return "scene-framebuffer-unallocated";
        if (!renderbuffer->good()) return "output-renderbuffer-invalid";
        if (!out_gl->getFBID()) return "output-framebuffer-unallocated";
        if (!w.main_name || !w.out_name || !w.color_name ||
            main_gl->getFBID() != w.main_name || out_gl->getFBID() != w.out_name ||
            color->m_texID != w.color_name) return "framebuffer-identity";
        if (!observed_egl(w)) return "egl";
        return nullptr;
    }

    void anchor(Render::CRenderContext &ctx, const PHLMONITOR &monitor) {
        state.witness = {};
        if (!state.armed) return;
        const auto expected_monitor = state.target_monitor.lock();
        if (!expected_monitor || monitor != expected_monitor) return;
        const auto serial = ++state.next_serial;
        const auto expected_output = state.target_output.lock();
        if (!expected_output || monitor->m_output != expected_output) {
            receipt("anchor-denied", serial, "output-replaced");
            return;
        }
        const auto deny = [serial](const char *reason) {
            receipt("anchor-denied", serial, reason);
        };
        if (const auto reason = policy(ctx, monitor)) {
            deny(reason);
            return;
        }
        auto *resources = monitor->resources().get();
        const auto main = ctx.m_data.mainFB;
        const auto out = ctx.m_data.outFB;
        const auto renderbuffer = ctx.m_currentRenderbuffer;
        const auto color = main ? main->getTexture() : nullptr;
        if (!finite(monitor->m_position)) {
            deny("position-not-finite");
            return;
        }
        if (!positive(monitor->m_size)) {
            deny("logical-size-invalid");
            return;
        }
        if (!pixels(monitor->m_transformedSize)) {
            deny("scene-size-invalid");
            return;
        }
        if (!pixels(monitor->m_pixelSize)) {
            deny("output-size-invalid");
            return;
        }
        if (!std::isfinite(monitor->m_scale) || monitor->m_scale <= 0) {
            deny("scale-invalid");
            return;
        }
        if (monitor->m_size.x < X + WIDTH || monitor->m_size.y < Y + HEIGHT) {
            deny("probe-outside-logical-output");
            return;
        }
        if (!resources) {
            deny("monitor-resources-missing");
            return;
        }
        if (!monitor->m_activeWorkspace ||
            monitor->m_activeWorkspace->m_monitor.lock() != monitor) {
            deny("active-workspace-mismatch");
            return;
        }
        const auto scene = ctx.sceneResources();
        if (!scene) {
            deny("context-scene-missing");
            return;
        }
        if (scene != resources->sceneResources()) {
            deny("monitor-scene-mismatch");
            return;
        }
        if (!ctx.m_currentBuffer) {
            deny("acquired-buffer-missing");
            return;
        }
        if (!renderbuffer) {
            deny("renderbuffer-missing");
            return;
        }
        if (renderbuffer->m_hlBuffer.lock() != ctx.m_currentBuffer) {
            deny("renderbuffer-buffer-mismatch");
            return;
        }
        if (!main) {
            deny("main-framebuffer-missing");
            return;
        }
        if (!out) {
            deny("output-framebuffer-missing");
            return;
        }
        if (main == out) {
            deny("scene-output-framebuffers-alias");
            return;
        }
        if (ctx.m_data.currentFB != main) {
            deny("current-scene-framebuffer-mismatch");
            return;
        }
        if (renderbuffer->getFB() != out) {
            deny("renderbuffer-output-framebuffer-mismatch");
            return;
        }
        auto *main_gl = dynamic_cast<Render::GL::CGLFramebuffer *>(main.get());
        auto *out_gl = dynamic_cast<Render::GL::CGLFramebuffer *>(out.get());
        if (!main_gl || !out_gl) {
            deny("framebuffer-not-gles");
            return;
        }
        if (!main->isAllocated()) {
            deny("scene-framebuffer-unallocated");
            return;
        }
        if (!renderbuffer->good()) {
            deny("output-renderbuffer-invalid");
            return;
        }
        if (!out_gl->getFBID()) {
            deny("output-framebuffer-unallocated");
            return;
        }
        if (main->m_size != monitor->m_transformedSize) {
            deny("scene-framebuffer-size-mismatch");
            return;
        }
        if (out->m_size != monitor->m_pixelSize) {
            deny("output-framebuffer-size-mismatch");
            return;
        }
        if (out->m_size != ctx.m_currentBuffer->size) {
            deny("output-buffer-extent-mismatch");
            return;
        }
        if (!color) {
            deny("scene-color-missing");
            return;
        }
        Witness w;
        w.serial = serial;
        w.context = &ctx;
        w.pass = &ctx.m_pass;
        w.monitor = monitor;
        w.output = monitor->m_output;
        w.swapchain = monitor->m_output->swapchain;
        w.resources = resources;
        w.scene = scene;
        w.workspace = monitor->m_activeWorkspace;
        w.buffer = ctx.m_currentBuffer;
        w.renderbuffer = renderbuffer;
        w.main = main;
        w.out = out;
        w.color = color;
        w.backend = Render::GL::g_pHyprOpenGL.get();
        w.display = w.backend->m_eglDisplay;
        w.egl_context = w.backend->m_eglContext;
        w.main_name = main_gl->getFBID();
        w.out_name = out_gl->getFBID();
        w.color_name = color->m_texID;
        w.position = monitor->m_position;
        w.size = monitor->m_size;
        w.scene_size = monitor->m_transformedSize;
        w.output_size = monitor->m_pixelSize;
        w.scale = monitor->m_scale;
        w.transform = monitor->m_transform;
        w.phase = Phase::collecting;
        if (state.retained && w.scale == 1.F && w.transform == WL_OUTPUT_TRANSFORM_NORMAL) {
            CRegion remaining{PATCH_X, PATCH_Y, PATCH_SIZE, PATCH_SIZE};
            remaining.subtract(ctx.m_data.damage);
            w.patch_damaged = remaining.empty();
        }
        if (const auto reason = identity(ctx, w)) {
            deny(reason);
            return;
        }
        state.witness = std::move(w);
        receipt("anchor", state.witness.serial, "normal-scene");
    }

    // Read only. Restore all read/pack state even when the target is unsupported.
    bool read_footprint(const Witness &w, Footprint &pixels) {
        if (!observed_egl(w) || glGetError() != GL_NO_ERROR) return false;
        GLint read = 0, draw = 0, actual = 0, pack_buffer = 0, read_buffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, w.out_name);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &actual);
        glGetIntegerv(GL_READ_BUFFER, &read_buffer);
        const bool complete = actual > 0 && static_cast<GLuint>(actual) == w.out_name &&
            glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        constexpr std::array<GLenum, 4> PACK_STATES{
            GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
        std::array<GLint, PACK_STATES.size()> pack{};
        if (complete) {
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i) {
                glGetIntegerv(PACK_STATES[i], &pack[i]);
                glPixelStorei(PACK_STATES[i], i == 0 ? 1 : 0);
            }
            glReadPixels(FOOTPRINT_X, FOOTPRINT_Y, FOOTPRINT_WIDTH, FOOTPRINT_HEIGHT,
                         GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i)
                glPixelStorei(PACK_STATES[i], pack[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(pack_buffer));
            glReadBuffer(static_cast<GLenum>(read_buffer));
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
        GLint restored_read = 0, restored_draw = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &restored_read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &restored_draw);
        return complete && restored_read == read && restored_draw == draw && glGetError() == GL_NO_ERROR;
    }

    // Called only at RENDER_BEGIN, before any pass can repaint the acquired output.
    void observe_retained(Render::CRenderContext &ctx) {
        auto &w = state.witness;
        if (w.phase != Phase::collecting || w.scale != 1.F ||
            w.transform != WL_OUTPUT_TRANSFORM_NORMAL || w.scene_size != w.output_size)
            return;
        const auto buffer = w.buffer.lock();
        const auto seed = std::find_if(state.seeds.begin(), state.seeds.end(),
            [&buffer, &w](const Witness &entry) {
                return entry.buffer.lock() == buffer && entry.swapchain.lock() == w.swapchain.lock() &&
                    entry.renderbuffer.lock() == w.renderbuffer.lock() &&
                    entry.out.lock() == w.out.lock() && entry.out_name == w.out_name;
            });
        if (!buffer || seed == state.seeds.end()) return;

        CRegion patch{PATCH_X, PATCH_Y, PATCH_SIZE, PATCH_SIZE};
        auto damaged_patch = patch.copy().intersect(ctx.m_data.damage);
        auto final_patch = patch.copy().intersect(ctx.m_data.finalDamage);
        CRegion requested{DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE};
        requested.subtract(ctx.m_data.damage);
        const auto extent = ctx.m_data.damage.copy().getExtents();
        if (!damaged_patch.empty() || !final_patch.empty() || !requested.empty() ||
            ctx.m_data.damage.empty() || extent.w > 128 || extent.h > 128) return;
        if (state.erase_mode != EraseMode::none) {
            CRegion footprint{FOOTPRINT_X, FOOTPRINT_Y, FOOTPRINT_WIDTH, FOOTPRINT_HEIGHT};
            if (!footprint.copy().intersect(ctx.m_data.damage).empty() ||
                !footprint.copy().intersect(ctx.m_data.finalDamage).empty()) return;
            const auto &baseline = state.baseline_witness;
            if (!state.baseline_valid || baseline.monitor.lock() != w.monitor.lock() ||
                baseline.output.lock() != w.output.lock() || baseline.swapchain.lock() != w.swapchain.lock() ||
                baseline.workspace.lock() != w.workspace.lock() || baseline.resources != w.resources ||
                baseline.scene.lock() != w.scene.lock() || baseline.position != w.position ||
                baseline.size != w.size || baseline.scene_size != w.scene_size ||
                baseline.output_size != w.output_size || baseline.scale != w.scale ||
                baseline.transform != w.transform || baseline.display != w.display ||
                baseline.egl_context != w.egl_context || !read_footprint(w, state.retained_pixels)) {
                receipt("erase-denied", w.serial, "baseline-or-output-read-unsupported");
                return;
            }
        }

        GLint read = 0, pack_buffer = 0, read_buffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, w.out_name);
        glGetIntegerv(GL_READ_BUFFER, &read_buffer);
        const bool complete = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        constexpr std::array<GLenum, 4> PACK_STATES{
            GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
        std::array<GLint, PACK_STATES.size()> pack{};
        std::array<GLubyte, PATCH_SIZE * PATCH_SIZE * 4> pixels{};
        if (complete) {
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i) {
                glGetIntegerv(PACK_STATES[i], &pack[i]);
                glPixelStorei(PACK_STATES[i], i == 0 ? 1 : 0);
            }
            glReadPixels(PATCH_X, PATCH_Y, PATCH_SIZE, PATCH_SIZE,
                         GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i)
                glPixelStorei(PACK_STATES[i], pack[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(pack_buffer));
            glReadBuffer(static_cast<GLenum>(read_buffer));
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
        if (!complete) {
            receipt("retained-denied", w.serial, "output-read-framebuffer-incomplete");
            return;
        }
        int matching = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4)
            if (pixels[i] >= 210 && pixels[i + 1] <= 75 && pixels[i + 2] >= 150) ++matching;
        if (!matching) return;

        std::fprintf(stderr, "post-windows-target-probe retained serial=%llu seed=%llu buffer=%p "
            "out=%u main=%u patch=%d,%d,%d,%d matching=%d\n",
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(seed->serial),
            static_cast<void *>(buffer.get()), w.out_name, w.main_name,
            PATCH_X, PATCH_Y, PATCH_SIZE, PATCH_SIZE, matching);
        for (const auto &box : ctx.m_data.damage.getRects())
            std::fprintf(stderr, "post-windows-target-probe retained-damage serial=%llu rect=%d,%d,%d,%d\n",
                static_cast<unsigned long long>(w.serial), box.x1, box.y1, box.x2, box.y2);
        for (const auto &box : ctx.m_data.finalDamage.getRects())
            std::fprintf(stderr, "post-windows-target-probe retained-final-damage serial=%llu rect=%d,%d,%d,%d\n",
                static_cast<unsigned long long>(w.serial), box.x1, box.y1, box.x2, box.y2);
        std::fflush(stderr);
        state.observed = true;
        receipt("retained-observed", w.serial, "acquired-output-before-paint");
    }

    class CTargetPass final : public IPassElement {
      public:
        CTargetPass(std::uint64_t serial, bool wrong_target) : m_serial(serial), m_wrong_target(wrong_target) {}

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            auto &w = state.witness;
            if (w.serial != m_serial || w.phase != Phase::sealed) {
                receipt("physical-denied", m_serial, "unsealed-or-stale");
                return {};
            }
            w.phase = Phase::consumed;
            if (const auto reason = identity(ctx, w)) {
                receipt("physical-denied", m_serial, reason);
                return {};
            }
            GLint original = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &original);
            // The negative fixture changes only the draw binding during this check,
            // restores it immediately, and never draws into that target.
            if (m_wrong_target) glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            GLint actual = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &actual);
            const bool bound = actual > 0 && static_cast<GLuint>(actual) == w.main_name;
            if (m_wrong_target) glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(original));
            if (!bound) {
                receipt("physical-denied", m_serial, m_wrong_target ? "fixture-wrong-draw-binding" : "draw-binding");
                return {};
            }
            CRegion damage = ctx.m_data.damage.copy();
            damage.intersect(X * w.scale, Y * w.scale, WIDTH * w.scale, HEIGHT * w.scale);
            damage.intersect(0, 0, w.scene_size.x, w.scene_size.y);
            if (damage.empty()) {
                receipt("physical-denied", m_serial, "empty-damage");
                return {};
            }
            CRectPassElement::SRectData rectangle;
            rectangle.box = {X * w.scale, Y * w.scale, WIDTH * w.scale, HEIGHT * w.scale};
            rectangle.color = CHyprColor(0.95, 0.12, 0.75, 1.0);
            std::vector<UP<IPassElement>> result;
            result.emplace_back(makeUnique<CRectPassElement>(rectangle));
            // This records dispatch of the native child, not presentation or commit.
            receipt("draw", m_serial, "native-rect-dispatched");
            return result;
        }
        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        bool disableSimplification(Render::CRenderContext &) override { return true; }
        std::optional<CBox> boundingBox(Render::CRenderContext &) override { return CBox{X, Y, WIDTH, HEIGHT}; }
        const char *passName() override { return PASS_NAME; }
        ePassElementType type() override { return EK_CUSTOM; }
      private:
        std::uint64_t m_serial;
        bool m_wrong_target;
    };
    class CTargetSamplePass final : public IPassElement {
      public:
        CTargetSamplePass(std::uint64_t serial, bool wrong_target)
            : m_serial(serial), m_wrong_target(wrong_target) {}

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            auto &w = state.witness;
            if (w.serial != m_serial || w.phase != Phase::consumed) {
                receipt("sample-denied", m_serial, "post-windows-pass-not-run");
                return {};
            }
            if (const auto reason = identity(ctx, w)) {
                receipt("sample-denied", m_serial, reason);
                return {};
            }
            if (w.scale != 1.F || w.transform != WL_OUTPUT_TRANSFORM_NORMAL ||
                w.scene_size != w.output_size) {
                receipt("sample-denied", m_serial, "requires-scale-one-normal-transform");
                return {};
            }
            if (std::any_of(SAMPLE_POINTS.begin(), SAMPLE_POINTS.end(), [&w](const SamplePoint &point) {
                    return point.x < 0 || point.y < 0 || point.x >= w.scene_size.x ||
                        point.y >= w.scene_size.y;
                })) {
                receipt("sample-denied", m_serial, "sample-outside-scene");
                return {};
            }

            GLint draw_framebuffer = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_framebuffer);
            if (draw_framebuffer <= 0 || static_cast<GLuint>(draw_framebuffer) != w.main_name) {
                receipt("sample-denied", m_serial, "scene-draw-binding-not-restored");
                return {};
            }

            GLint previous_read = 0, previous_pack_buffer = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous_pack_buffer);
            constexpr std::array<GLenum, 4> PACK_STATES{
                GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
            std::array<GLint, PACK_STATES.size()> previous_pack{};
            std::array<std::array<GLubyte, 4>, SAMPLE_POINTS.size()> pixels{};
            glBindFramebuffer(GL_READ_FRAMEBUFFER, w.main_name);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i) {
                glGetIntegerv(PACK_STATES[i], &previous_pack[i]);
                glPixelStorei(PACK_STATES[i], i == 0 ? 1 : 0);
            }
            // Normal monitor projection maps scene y=0 to the GL framebuffer's row zero.
            for (std::size_t i = 0; i < SAMPLE_POINTS.size(); ++i) {
                const auto &point = SAMPLE_POINTS[i];
                glReadPixels(point.x, point.y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels[i].data());
            }
            for (std::size_t i = 0; i < PACK_STATES.size(); ++i)
                glPixelStorei(PACK_STATES[i], previous_pack[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(previous_pack_buffer));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previous_read));

            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_framebuffer);
            if (draw_framebuffer <= 0 || static_cast<GLuint>(draw_framebuffer) != w.main_name) {
                receipt("sample-denied", m_serial, "scene-draw-binding-changed-during-read");
                return {};
            }

            std::fprintf(stderr,
                "post-windows-target-probe samples serial=%llu pixels=%u,%u,%u;%u,%u,%u;%u,%u,%u\n",
                static_cast<unsigned long long>(m_serial),
                static_cast<unsigned>(pixels[0][0]), static_cast<unsigned>(pixels[0][1]),
                static_cast<unsigned>(pixels[0][2]), static_cast<unsigned>(pixels[1][0]),
                static_cast<unsigned>(pixels[1][1]), static_cast<unsigned>(pixels[1][2]),
                static_cast<unsigned>(pixels[2][0]), static_cast<unsigned>(pixels[2][1]),
                static_cast<unsigned>(pixels[2][2]));
            std::fflush(stderr);

            const auto expected = g_pHyprRenderer->getConvertedColor(ctx, CHyprColor(0.95F, 0.12F, 0.75F, 1.F));
            const auto expected_byte = [](double component) {
                return static_cast<int>(std::lround(std::clamp(component, 0.0, 1.0) * 255.0));
            };
            const bool body_visible =
                std::abs(static_cast<int>(pixels[0][0]) - expected_byte(expected.r)) <= 8 &&
                std::abs(static_cast<int>(pixels[0][1]) - expected_byte(expected.g)) <= 8 &&
                std::abs(static_cast<int>(pixels[0][2]) - expected_byte(expected.b)) <= 8;
            if (state.retained && !m_wrong_target && w.patch_damaged) {
                CRegion missing{PATCH_X, PATCH_Y, PATCH_SIZE, PATCH_SIZE};
                missing.subtract(ctx.m_data.finalDamage);
                const bool right_visible =
                    std::abs(static_cast<int>(pixels[2][0]) - expected_byte(expected.r)) <= 8 &&
                    std::abs(static_cast<int>(pixels[2][1]) - expected_byte(expected.g)) <= 8 &&
                    std::abs(static_cast<int>(pixels[2][2]) - expected_byte(expected.b)) <= 8;
                state.seed_candidate = missing.empty() && right_visible;
            }
            const char *sample_result = m_wrong_target
                ? (body_visible ? "wrong-target-body-color-collision" : "wrong-target-scene-sampled")
                : (body_visible ? "rect-body-sentinel-visible" : "rect-child-not-visible-at-body");
            receipt("sampled", m_serial, sample_result);
            return {};
        }

        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        bool undiscardable(Render::CRenderContext &) override { return true; }
        bool disableSimplification(Render::CRenderContext &) override { return true; }
        const char *passName() override { return SAMPLE_PASS_NAME; }
        ePassElementType type() override { return EK_CUSTOM; }

      private:
        std::uint64_t m_serial;
        bool m_wrong_target;
    };

    // Added only after the positive RENDER_BEGIN observation. The native pass
    // planner, not a draw-time write or next-frame damage, performs repair.
    class CEraseReceiptPass final : public IPassElement {
      public:
        explicit CEraseReceiptPass(std::uint64_t serial) : m_serial(serial) {}
        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        bool undiscardable(Render::CRenderContext &) override { return true; }
        bool disableSimplification(Render::CRenderContext &) override { return true; }
        bool requiresFullDamage(Render::CRenderContext &ctx) override {
            return state.erase_mode == EraseMode::repair && state.observed &&
                state.witness.serial == m_serial && !identity(ctx, state.witness);
        }
        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            const auto &w = state.witness;
            GLint binding = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
            if (w.serial != m_serial || identity(ctx, w) ||
                binding <= 0 || static_cast<GLuint>(binding) != w.main_name) {
                receipt("erase-pipeline-denied", m_serial, "scene-identity-or-binding");
                return {};
            }
            for (const auto &box : ctx.m_data.damage.getRects())
                std::fprintf(stderr, "post-windows-target-probe erase-damage serial=%llu rect=%d,%d,%d,%d\n",
                    static_cast<unsigned long long>(m_serial), box.x1, box.y1, box.x2, box.y2);
            for (const auto &box : ctx.m_data.finalDamage.getRects())
                std::fprintf(stderr, "post-windows-target-probe erase-final-damage serial=%llu rect=%d,%d,%d,%d\n",
                    static_cast<unsigned long long>(m_serial), box.x1, box.y1, box.x2, box.y2);
            std::fflush(stderr);
            state.pipeline_seen = true;
            receipt("erase-pipeline", m_serial, "actual-pass-damage");
            return {};
        }
        const char *passName() override { return "post-windows-erase-receipt"; }
        ePassElementType type() override { return EK_CUSTOM; }
      private:
        std::uint64_t m_serial;
    };

    // RENDER_POST has no active render context on this Hyprland API. Validate
    // the output's pending buffer, retained renderbuffer/FBO and EGL identity
    // instead of treating the reset context or its draw binding as evidence.
    bool post_output_identity(const Witness &w, const PHLMONITOR &monitor) {
        const auto output = w.output.lock();
        const auto buffer = w.buffer.lock();
        const auto rb = w.renderbuffer.lock();
        const auto out = w.out.lock();
        const auto workspace = w.workspace.lock();
        if (!monitor || monitor != w.monitor.lock() || !monitor->m_enabled || !monitor->m_dpmsStatus ||
            monitor->m_isUnsafeFallback || !monitor->m_renderingActive || !State::monitorState() ||
            std::find(State::monitorState()->monitors().begin(), State::monitorState()->monitors().end(), monitor) ==
                State::monitorState()->monitors().end() ||
            !output || monitor->m_output != output || !w.swapchain.lock() ||
            output->swapchain != w.swapchain.lock() || monitor->resources().get() != w.resources ||
            !w.scene.lock() || monitor->resources()->sceneResources() != w.scene.lock() || !workspace ||
            monitor->m_activeWorkspace != workspace || workspace->m_monitor.lock() != monitor ||
            monitor->m_position != w.position || monitor->m_size != w.size ||
            monitor->m_transformedSize != w.scene_size || monitor->m_pixelSize != w.output_size ||
            monitor->m_scale != w.scale || monitor->m_transform != w.transform ||
            !buffer || !rb || rb->m_hlBuffer.lock() != buffer || !out ||
            rb->getFB() != out || !rb->good() || out->m_size != buffer->size ||
            !observed_egl(w) || !g_pHyprRenderer || &g_pHyprRenderer->context() != w.context ||
            w.context->active() || protected_content(monitor) ||
            !g_pSessionLockManager || g_pSessionLockManager->isSessionLocked() ||
            monitor->isMirror() || monitor->needsACopyFB() ||
            !monitor->resources() || monitor->resources()->shouldKeepMirrorFB()) return false;
        auto *out_gl = dynamic_cast<Render::GL::CGLFramebuffer *>(out.get());
        const auto &pending = output->state->state();
        return out_gl && out_gl->getFBID() == w.out_name &&
            (pending.committed & Aquamarine::COutputState::AQ_OUTPUT_STATE_BUFFER) &&
            pending.buffer == buffer;
    }

    void read_post_output(const Witness &w, const PHLMONITOR &monitor) {
        if (!state.pipeline_seen || !post_output_identity(w, monitor)) {
            receipt("erase-post-denied", w.serial, "pipeline-or-post-output-identity");
            return;
        }
        Footprint pixels{};
        if (!read_footprint(w, pixels)) {
            receipt("erase-post-denied", w.serial, "output-read-unsupported");
            return;
        }
        if (state.erase_mode == EraseMode::baseline) {
            state.baseline = pixels;
            state.baseline_witness = w;
            state.baseline_serial = w.serial;
            receipt("erase-baseline", w.serial, "post-copy-output");
            return;
        }
        int retained_equal = 0, baseline_equal = 0, marker = 0;
        int before_marker = 0, baseline_marker = 0, client_marker = 0, backdrop_marker = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            bool same_retained = true, same_baseline = true;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                same_retained &= std::abs(int(pixels[i + channel]) - int(state.retained_pixels[i + channel])) <= 2;
                same_baseline &= std::abs(int(pixels[i + channel]) - int(state.baseline[i + channel])) <= 2;
            }
            retained_equal += same_retained;
            baseline_equal += same_baseline;
            marker += pixels[i] >= 210 && pixels[i + 1] <= 75 && pixels[i + 2] >= 150;
            const bool old_marker = state.retained_pixels[i] >= 210 &&
                state.retained_pixels[i + 1] <= 75 && state.retained_pixels[i + 2] >= 150;
            before_marker += old_marker;
            baseline_marker += state.baseline[i] >= 210 && state.baseline[i + 1] <= 75 &&
                state.baseline[i + 2] >= 150;
            const int x = FOOTPRINT_X + static_cast<int>((i / 4) % FOOTPRINT_WIDTH);
            const int y = FOOTPRINT_Y + static_cast<int>((i / 4) / FOOTPRINT_WIDTH);
            if (old_marker && x >= 155 && x < 165 && y >= 95 && y < 105) ++client_marker;
            if (old_marker && x >= PATCH_X && x < PATCH_X + PATCH_SIZE &&
                y >= PATCH_Y && y < PATCH_Y + PATCH_SIZE) ++backdrop_marker;
        }
        std::fprintf(stderr, "post-windows-target-probe erase-result serial=%llu baseline=%llu buffer=%p "
            "out=%u mode=%s pixels=%d retained_equal=%d baseline_equal=%d marker=%d "
            "before_marker=%d baseline_marker=%d client_marker=%d backdrop_marker=%d\n",
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(state.baseline_serial),
            static_cast<void *>(w.buffer.lock().get()), w.out_name,
            state.erase_mode == EraseMode::repair ? "repair" : "no-repair",
            FOOTPRINT_WIDTH * FOOTPRINT_HEIGHT, retained_equal, baseline_equal, marker,
            before_marker, baseline_marker, client_marker, backdrop_marker);
        std::fflush(stderr);
        receipt("erase-post", w.serial, "post-copy-output");
    }


    const char *mirror_phase(MirrorStep step) {
        switch (step) {
            case MirrorStep::baseline: return "baseline";
            case MirrorStep::seed: return "seed";
            case MirrorStep::clean: return "clean";
            case MirrorStep::source: return "source";
            case MirrorStep::destination: return "destination";
            default: return "invalid";
        }
    }

    void mirror_denied(std::uint64_t serial, const char *reason) {
        std::fprintf(stderr, "post-windows-target-probe mirror-denied serial=%llu reason=%s\n",
            static_cast<unsigned long long>(serial), reason);
        std::fflush(stderr);
        mirror.step = MirrorStep::failed;
    }

    bool mirror_monitors_valid() {
        const auto source = mirror.source.lock(), destination = mirror.destination.lock();
        if (!source || !destination || source == destination || !State::monitorState() ||
            !source->m_enabled || !destination->m_enabled || !source->m_dpmsStatus ||
            !destination->m_dpmsStatus || source->m_isUnsafeFallback || destination->m_isUnsafeFallback ||
            !source->m_output || source->m_output != mirror.source_output.lock() ||
            !destination->m_output || destination->m_output != mirror.destination_output.lock() ||
            source->m_output->swapchain != mirror.source_swapchain.lock() ||
            destination->m_output->swapchain != mirror.destination_swapchain.lock() ||
            source->resources().get() != mirror.resources ||
            destination->resources().get() != mirror.destination_resources || !mirror.workspace.lock() ||
            source->m_activeWorkspace != mirror.workspace.lock() ||
            mirror.workspace.lock()->m_monitor.lock() != source ||
            source->m_position != mirror.source_position || source->m_transformedSize != mirror.source_size ||
            source->m_pixelSize != mirror.source_size || destination->m_transformedSize != mirror.destination_size ||
            destination->m_pixelSize != mirror.destination_size || mirror.source_size != mirror.destination_size ||
            source->m_scale != 1.F || destination->m_scale != 1.F ||
            source->m_transform != WL_OUTPUT_TRANSFORM_NORMAL ||
            destination->m_transform != WL_OUTPUT_TRANSFORM_NORMAL ||
            !g_pSessionLockManager || g_pSessionLockManager->isSessionLocked() ||
            protected_content(source) || protected_content(destination)) return false;
        const auto &all = State::monitorState()->allMonitors();
        return std::find(all.begin(), all.end(), source) != all.end() &&
            std::find(all.begin(), all.end(), destination) != all.end();
    }

    bool mirror_backing_valid() {
        const auto source = mirror.source.lock();
        if (!source || !source->resources() || source->resources().get() != mirror.resources ||
            !source->resources()->hasMirrorFB() || !source->resources()->shouldKeepMirrorFB()) return false;
        const auto fb = source->resources()->mirrorFB();
        const auto texture = source->resources()->getMirrorTexture();
        const auto gl = fb ? dynamic_cast<Render::GL::CGLFramebuffer *>(fb.get()) : nullptr;
        return fb && fb == mirror.backing.lock() && texture && texture == mirror.texture.lock() &&
            gl && gl->getFBID() == mirror.backing_name && mirror.backing_name &&
            texture->m_texID == mirror.texture_name && mirror.texture_name && fb->m_size == mirror.source_size;
    }

    bool mirror_frame(Render::CRenderContext &ctx, const PHLMONITOR &monitor, MirrorFrame &frame) {
        const auto main = ctx.m_data.mainFB, out = ctx.m_data.outFB;
        const auto rb = ctx.m_currentRenderbuffer;
        const auto main_gl = main ? dynamic_cast<Render::GL::CGLFramebuffer *>(main.get()) : nullptr;
        const auto out_gl = out ? dynamic_cast<Render::GL::CGLFramebuffer *>(out.get()) : nullptr;
        if (!g_pHyprRenderer || !Render::GL::g_pHyprOpenGL || &g_pHyprRenderer->context() != &ctx ||
            !ctx.active() || ctx.m_mode != Render::RENDER_MODE_NORMAL || !ctx.m_swapchainAcquired ||
            ctx.m_gl.fakeFrame || !ctx.m_gl.offloadedFramebuffer || ctx.m_renderingCapture ||
            ctx.m_renderingSnapshot || ctx.readOnlyEffects() || WorkspaceCaptureScope::current_session(ctx) ||
            ctx.m_data.pMonitor.lock() != monitor || ctx.m_data.currentFB != main ||
            !monitor->resources() || !ctx.sceneResources() ||
            ctx.sceneResources() != monitor->resources()->sceneResources() ||
            &Render::IHyprRenderer::currentPass(ctx) != &ctx.m_pass ||
            ctx.m_data.projectionType != Render::RPT_MONITOR ||
            !ctx.m_data.renderModif.modifs.empty() || !ctx.m_data.clipBox.empty() ||
            ctx.m_data.renderingTransformedSource || !ctx.m_backdropCaptures.empty() ||
            !ctx.m_currentBuffer || !rb || rb->m_hlBuffer.lock() != ctx.m_currentBuffer ||
            !rb->good() || !main || !out || main == out || rb->getFB() != out ||
            !main_gl || !out_gl || !main->isAllocated() || !main_gl->getFBID() || !out_gl->getFBID() ||
            main->m_size != monitor->m_transformedSize || out->m_size != monitor->m_pixelSize ||
            out->m_size != ctx.m_currentBuffer->size || eglGetCurrentDisplay() != Render::GL::g_pHyprOpenGL->m_eglDisplay ||
            eglGetCurrentContext() != Render::GL::g_pHyprOpenGL->m_eglContext ||
            eglGetCurrentContext() == EGL_NO_CONTEXT) return false;
        frame = {};
        frame.serial = ++mirror.next_serial;
        frame.monitor = monitor;
        frame.output = monitor->m_output;
        frame.buffer = ctx.m_currentBuffer;
        frame.renderbuffer = rb;
        frame.main = main;
        frame.out = out;
        frame.context = &ctx;
        frame.main_name = main_gl->getFBID();
        frame.out_name = out_gl->getFBID();
        return true;
    }
    bool mirror_frame_identity(Render::CRenderContext &ctx, const MirrorFrame &frame) {
        const auto monitor = frame.monitor.lock();
        const auto main = frame.main.lock(), out = frame.out.lock();
        const auto rb = frame.renderbuffer.lock();
        const auto main_gl = main ? dynamic_cast<Render::GL::CGLFramebuffer *>(main.get()) : nullptr;
        const auto out_gl = out ? dynamic_cast<Render::GL::CGLFramebuffer *>(out.get()) : nullptr;
        return frame.serial && frame.context == &ctx && ctx.active() && monitor &&
            monitor->m_output == frame.output.lock() && ctx.m_data.pMonitor.lock() == monitor &&
            ctx.m_currentBuffer == frame.buffer.lock() && frame.buffer.lock() &&
            rb && ctx.m_currentRenderbuffer == rb && rb->m_hlBuffer.lock() == frame.buffer.lock() &&
            rb->getFB() == out && rb->good() && ctx.m_data.mainFB == main &&
            ctx.m_data.currentFB == main && ctx.m_data.outFB == out && main_gl && out_gl &&
            main_gl->getFBID() == frame.main_name && out_gl->getFBID() == frame.out_name &&
            g_pHyprRenderer && &g_pHyprRenderer->context() == &ctx &&
            Render::GL::g_pHyprOpenGL &&
            eglGetCurrentDisplay() == Render::GL::g_pHyprOpenGL->m_eglDisplay &&
            eglGetCurrentContext() == Render::GL::g_pHyprOpenGL->m_eglContext &&
            eglGetCurrentContext() != EGL_NO_CONTEXT;
    }


    bool mirror_post_frame(const MirrorFrame &frame, const PHLMONITOR &monitor) {
        const auto output = frame.output.lock();
        const auto buffer = frame.buffer.lock();
        const auto rb = frame.renderbuffer.lock();
        const auto out = frame.out.lock();
        const auto out_gl = out ? dynamic_cast<Render::GL::CGLFramebuffer *>(out.get()) : nullptr;
        if (!mirror_monitors_valid() || !monitor || monitor != frame.monitor.lock() ||
            !output || monitor->m_output != output || !buffer || !rb ||
            rb->m_hlBuffer.lock() != buffer || !rb->good() || rb->getFB() != out ||
            !out_gl || out_gl->getFBID() != frame.out_name || out->m_size != buffer->size ||
            !g_pHyprRenderer || &g_pHyprRenderer->context() != frame.context || frame.context->active() ||
            !Render::GL::g_pHyprOpenGL || eglGetCurrentDisplay() != Render::GL::g_pHyprOpenGL->m_eglDisplay ||
            eglGetCurrentContext() != Render::GL::g_pHyprOpenGL->m_eglContext ||
            eglGetCurrentContext() == EGL_NO_CONTEXT) return false;
        const auto &pending = output->state->state();
        return (pending.committed & Aquamarine::COutputState::AQ_OUTPUT_STATE_BUFFER) && pending.buffer == buffer;
    }

    template <std::size_t N>
    bool mirror_read(GLuint fbo, int x, int y, int width, int height, std::array<GLubyte, N> &pixels) {
        if (!fbo || glGetError() != GL_NO_ERROR) return false;
        GLint read = 0, draw = 0, pack_buffer = 0, read_buffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glGetIntegerv(GL_READ_BUFFER, &read_buffer);
        const bool complete = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        constexpr std::array<GLenum, 4> states{GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
        std::array<GLint, states.size()> saved{};
        if (complete) {
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            for (std::size_t i = 0; i < states.size(); ++i) {
                glGetIntegerv(states[i], &saved[i]);
                glPixelStorei(states[i], i == 0 ? 1 : 0);
            }
            glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            for (std::size_t i = 0; i < states.size(); ++i) glPixelStorei(states[i], saved[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(pack_buffer));
            glReadBuffer(static_cast<GLenum>(read_buffer));
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
        GLint restored_read = 0, restored_draw = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &restored_read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &restored_draw);
        return complete && restored_read == read && restored_draw == draw && glGetError() == GL_NO_ERROR;
    }

    template <std::size_t N>
    bool mirror_equal(const std::array<GLubyte, N> &a, const std::array<GLubyte, N> &b) {
        for (std::size_t i = 0; i < N; i += 4)
            for (std::size_t channel = 0; channel < 3; ++channel)
                if (std::abs(int(a[i + channel]) - int(b[i + channel])) > 3) return false;
        return true;
    }
    int mirror_changed_pixels(const MirrorSentinel &a, const MirrorSentinel &b) {
        int changed = 0;
        for (std::size_t i = 0; i < a.size(); i += 4) {
            bool different = false;
            for (std::size_t channel = 0; channel < 3; ++channel)
                different |= std::abs(int(a[i + channel]) - int(b[i + channel])) > 3;
            changed += different;
        }
        return changed;
    }


    int mirror_marker(const MirrorGlyph &pixels, bool seed) {
        int count = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4)
            if (seed ? pixels[i] >= 190 && pixels[i + 1] <= 85 && pixels[i + 2] >= 140
                     : pixels[i] <= 85 && pixels[i + 1] >= 190 && pixels[i + 2] >= 120)
                ++count;
        return count;
    }

    bool mirror_covers(const CRegion &damage, int x, int y, int w, int h) {
        CRegion missing{static_cast<double>(x), static_cast<double>(y),
                        static_cast<double>(w), static_cast<double>(h)};
        missing.subtract(damage);
        return missing.empty();
    }

    void mirror_damage(const char *kind, std::uint64_t serial, CRegion damage) {
        for (const auto &box : damage.getRects())
            std::fprintf(stderr, "post-windows-target-probe mirror-%s serial=%llu rect=%d,%d,%d,%d\n",
                kind, static_cast<unsigned long long>(serial), box.x1, box.y1, box.x2, box.y2);
        std::fflush(stderr);
    }

    class CMirrorPass final : public IPassElement {
      public:
        explicit CMirrorPass(bool destination) : m_destination(destination) {}
        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        bool undiscardable(Render::CRenderContext &) override { return true; }
        bool disableSimplification(Render::CRenderContext &) override { return true; }
        bool requiresFullDamage(Render::CRenderContext &ctx) override {
            return !m_destination && mirror.step == MirrorStep::source && mirror.activated &&
                mirror.repair && mirror.frame.context == &ctx && mirror_monitors_valid() && mirror_backing_valid();
        }
        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            const auto &frame = mirror.frame;
            GLint draw = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
            if (!mirror_frame_identity(ctx, frame) || !mirror_monitors_valid() || !mirror_backing_valid() ||
                draw <= 0 || static_cast<GLuint>(draw) != frame.main_name) {
                mirror_denied(frame.serial, "pass-identity");
                return {};
            }
            mirror_damage(m_destination ? "destination-damage" : "source-damage", frame.serial, ctx.m_data.damage.copy());
            mirror_damage(m_destination ? "destination-final-damage" : "source-final-damage", frame.serial, ctx.m_data.finalDamage.copy());
            if (m_destination) {
                if (mirror.step != MirrorStep::destination ||
                    !mirror_covers(ctx.m_data.damage, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT) ||
                    !mirror_covers(ctx.m_data.damage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE) ||
                    !mirror_covers(ctx.m_data.finalDamage, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT) ||
                    !mirror_covers(ctx.m_data.finalDamage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE) ||
                    !mirror_read(frame.main_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, mirror.destination_glyph) ||
                    !mirror_read(frame.main_name, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE, mirror.destination_sentinel) ||
                    !mirror_equal(mirror.destination_glyph, mirror.source_glyph) ||
                    !mirror_equal(mirror.destination_sentinel, mirror.source_sentinel)) {
                    mirror_denied(frame.serial, "destination-draw-damage-or-pixels");
                    return {};
                }
            } else if (mirror.step != MirrorStep::source || !mirror.activated ||
                       !mirror_covers(ctx.m_data.damage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE) ||
                       !mirror_covers(ctx.m_data.finalDamage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE) ||
                       (mirror.repair ?
                        (!mirror_covers(ctx.m_data.finalDamage, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT) ||
                         !mirror_covers(ctx.m_data.damage, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT)) :
                        (!CRegion{MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT}.intersect(ctx.m_data.damage).empty() ||
                         !CRegion{MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT}.intersect(ctx.m_data.finalDamage).empty()))) {
                mirror_denied(frame.serial, "source-pass-damage");
                return {};
            }
            mirror.pass_seen = true;
            return {};
        }
        const char *passName() override { return "post-windows-mirror-receipt"; }
        ePassElementType type() override { return EK_CUSTOM; }
      private:
        bool m_destination;
    };

    void mirror_commit(bool destination) {
        const auto monitor = destination ? mirror.destination.lock() : mirror.source.lock();
        const auto &frame = destination ? mirror.destination_frame : mirror.source_frame;
        const auto output = frame.output.lock();
        const auto buffer = frame.buffer.lock();
        if (!frame.serial || !monitor || !output || !buffer || !monitor->m_commitCoordinator ||
            monitor->m_commitCoordinator->hasPendingCommit()) return;
        const auto &pending = output->state->state();
        if (!(pending.committed & Aquamarine::COutputState::AQ_OUTPUT_STATE_BUFFER) ||
            pending.buffer != buffer) return;
        const auto phase = destination ? MirrorStep::destination : mirror.step;
        if (destination ? (mirror.step != MirrorStep::destination || !mirror.destination_read) :
            !(mirror.snapshot_pending || (mirror.step == MirrorStep::source && (mirror.source_read || mirror.retry)))) return;
        std::fprintf(stderr, "post-windows-target-probe mirror-commit phase=%s serial=%llu output=%p buffer=%p\n",
            mirror_phase(phase), static_cast<unsigned long long>(frame.serial),
            static_cast<void *>(output.get()), static_cast<void *>(buffer.get()));
        std::fflush(stderr);
        if (destination) {
            mirror.destination_committed = true;
        } else if (mirror.snapshot_pending) {
            if (mirror.step == MirrorStep::baseline) mirror.baseline_valid = true;
            if (mirror.step == MirrorStep::seed) mirror.seed_valid = true;
            if (mirror.step == MirrorStep::clean) mirror.clean_valid = true;
            mirror.snapshot_pending = false;
            mirror.step = MirrorStep::idle;
        } else if (mirror.retry) {
            mirror.retry_committed = true;
        } else {
            mirror.source_committed = true;
        }
    }

    void mirror_snapshot_post(const PHLMONITOR &monitor) {
        const auto &frame = mirror.frame;
        if (!mirror_post_frame(frame, monitor) || !monitor->resources()->hasMirrorFB() ||
            !monitor->resources()->shouldKeepMirrorFB()) {
            mirror_denied(frame.serial, "snapshot-post-identity");
            return;
        }
        const auto fb = monitor->resources()->mirrorFB();
        const auto tex = monitor->resources()->getMirrorTexture();
        const auto gl = fb ? dynamic_cast<Render::GL::CGLFramebuffer *>(fb.get()) : nullptr;
        if (!fb || !tex || !gl || !gl->getFBID() || !tex->m_texID || fb->m_size != mirror.source_size) {
            mirror_denied(frame.serial, "snapshot-backing");
            return;
        }
        if (mirror.step == MirrorStep::baseline) {
            mirror.backing = fb;
            mirror.texture = tex;
            mirror.backing_name = gl->getFBID();
            mirror.texture_name = tex->m_texID;
        } else if (!mirror_backing_valid()) {
            mirror_denied(frame.serial, "snapshot-backing-replaced");
            return;
        }
        MirrorGlyph backing{}, output{};
        if (!mirror_read(mirror.backing_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, backing) ||
            !mirror_read(frame.out_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, output)) {
            mirror_denied(frame.serial, "snapshot-read");
            return;
        }
        if (mirror.step == MirrorStep::baseline) {
            if (mirror_marker(backing, false) < 100 || !mirror_equal(backing, output)) {
                mirror_denied(frame.serial, "baseline-not-native-copy");
                return;
            }
            mirror.baseline = backing;
        } else if (mirror.step == MirrorStep::seed) {
            if (mirror_marker(backing, true) < 100 || mirror_equal(backing, mirror.baseline) ||
                !mirror_equal(backing, output)) {
                mirror_denied(frame.serial, "seed-not-native-copy");
                return;
            }
            mirror.seed = backing;
        } else if (!mirror_equal(backing, mirror.seed) || !mirror_equal(output, mirror.baseline)) {
            mirror_denied(frame.serial, "clean-output-or-retained-backing");
            return;
        }
        mirror.source_frame = frame;
        mirror.snapshot_pending = true;
        constexpr std::size_t marker_pixel = ((245 - MIRROR_Y) * MIRROR_WIDTH + (240 - MIRROR_X)) * 4;
        std::fprintf(stderr, "post-windows-target-probe mirror-snapshot phase=%s serial=%llu backing=%p texture=%u output=%p buffer=%p fbo=%u seed_marker=%d baseline_marker=%d marker_rgb=%u,%u,%u\n",
            mirror_phase(mirror.step), static_cast<unsigned long long>(frame.serial),
            static_cast<void *>(fb.get()), mirror.texture_name, static_cast<void *>(frame.output.lock().get()),
            static_cast<void *>(frame.buffer.lock().get()), mirror.backing_name,
            mirror_marker(backing, true), mirror_marker(backing, false),
            unsigned(backing[marker_pixel]), unsigned(backing[marker_pixel + 1]), unsigned(backing[marker_pixel + 2]));
        std::fflush(stderr);
    }

    void mirror_source_post(const PHLMONITOR &monitor) {
        const auto &frame = mirror.frame;
        if (!mirror.pass_seen || !mirror_post_frame(frame, monitor) || !mirror_backing_valid() ||
            !mirror_read(mirror.backing_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, mirror.source_glyph) ||
            !mirror_read(mirror.backing_name, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE, mirror.source_sentinel)) {
            mirror_denied(frame.serial, "source-post-identity-or-read");
            return;
        }
        const bool baseline = mirror_equal(mirror.source_glyph, mirror.baseline);
        const bool seed = mirror_equal(mirror.source_glyph, mirror.seed);
        const int changed_pixels = mirror_changed_pixels(mirror.source_sentinel, mirror.before_sentinel);
        const bool changed = changed_pixels >= 16;
        std::fprintf(stderr, "post-windows-target-probe mirror-source serial=%llu backing=%p texture=%u output=%p buffer=%p glyph=%s sentinel_changed=%d changed_pixels=%d sentinel_rgb=%u,%u,%u\n",
            static_cast<unsigned long long>(frame.serial), static_cast<void *>(mirror.backing.lock().get()),
            mirror.texture_name, static_cast<void *>(frame.output.lock().get()),
            static_cast<void *>(frame.buffer.lock().get()), seed ? "seed" : baseline ? "baseline" : "other", changed, changed_pixels,
            unsigned(mirror.source_sentinel[0]), unsigned(mirror.source_sentinel[1]), unsigned(mirror.source_sentinel[2]));
        std::fflush(stderr);
        if (!changed || (mirror.repair ? !baseline : !seed)) {
            mirror_denied(frame.serial, "source-copy-pixels");
            return;
        }
        mirror.source_frame = frame;
        mirror.source_read = true;
    }

    void mirror_destination_post(const PHLMONITOR &monitor) {
        const auto &frame = mirror.frame;
        MirrorGlyph output_glyph{};
        MirrorSentinel output_sentinel{};
        if (!mirror.pass_seen || !mirror_post_frame(frame, monitor) || !mirror_backing_valid() ||
            !mirror_read(frame.out_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, output_glyph) ||
            !mirror_read(frame.out_name, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE, output_sentinel) ||
            !mirror_equal(output_glyph, mirror.destination_glyph) ||
            !mirror_equal(output_sentinel, mirror.destination_sentinel)) {
            mirror_denied(frame.serial, "destination-post-output");
            return;
        }
        const bool baseline = mirror_equal(output_glyph, mirror.baseline);
        const bool seed = mirror_equal(output_glyph, mirror.seed);
        const bool sentinel = mirror_equal(output_sentinel, mirror.source_sentinel);
        std::fprintf(stderr, "post-windows-target-probe mirror-destination source=%llu serial=%llu backing=%p texture=%u output=%p buffer=%p glyph=%s sentinel_match=%d sentinel_rgb=%u,%u,%u\n",
            static_cast<unsigned long long>(mirror.source_frame.serial), static_cast<unsigned long long>(frame.serial),
            static_cast<void *>(mirror.backing.lock().get()), mirror.texture_name,
            static_cast<void *>(frame.output.lock().get()), static_cast<void *>(frame.buffer.lock().get()),
            seed ? "seed" : baseline ? "baseline" : "other", sentinel,
            unsigned(output_sentinel[0]), unsigned(output_sentinel[1]), unsigned(output_sentinel[2]));
        std::fflush(stderr);
        if (!sentinel || (mirror.repair ? !baseline : !seed)) {
            mirror_denied(frame.serial, "destination-copy-pixels");
            return;
        }
        mirror.destination_frame = frame;
        mirror.destination_read = true;
    }

    void mirror_stage(const Event::SRenderStageEvent &event) {
        const auto source = mirror.source.lock(), destination = mirror.destination.lock();
        const bool snapshot = mirror.step == MirrorStep::baseline || mirror.step == MirrorStep::seed ||
            mirror.step == MirrorStep::clean;
        if (event.stage == RENDER_BEGIN && event.context) {
            if (event.monitor == source && (snapshot || mirror.step == MirrorStep::source)) {
                auto &ctx = event.context->get();
                mirror.frame = {};
                mirror.admitted = false;
                if (mirror.snapshot_pending) {
                    mirror_denied(mirror.source_frame.serial, "snapshot-commit-missing");
                    return;
                }
                if (!mirror_monitors_valid() || source->isMirror() || destination->isMirror()) {
                    mirror_denied(0, "source-begin-identity");
                    return;
                }
                if (snapshot) {
                    const bool copying = source->needsACopyFB();
                    if ((mirror.step == MirrorStep::clean ? copying : !copying) ||
                        !mirror_covers(ctx.m_data.finalDamage, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT))
                        return;
                    if (!mirror_frame(ctx, source, mirror.frame)) {
                        mirror_denied(0, "snapshot-frame");
                        return;
                    }
                    mirror.admitted = true;
                    return;
                }
                if (!mirror_frame(ctx, source, mirror.frame) || !mirror_backing_valid() ||
                    source->needsACopyFB()) {
                    mirror_denied(mirror.frame.serial, "source-frame-or-backing");
                    return;
                }
                MirrorGlyph before{};
                if (!mirror_read(mirror.backing_name, MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT, before) ||
                    !mirror_read(mirror.backing_name, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE, mirror.before_sentinel) ||
                    !mirror_equal(before, mirror.seed) ||
                    !mirror_covers(source->resources()->pendingMirrorFBDamage(), MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT)) {
                    mirror_denied(mirror.frame.serial, "source-stale-backing");
                    return;
                }
                CRegion glyph{MIRROR_X, MIRROR_Y, MIRROR_WIDTH, MIRROR_HEIGHT};
                const bool disjoint = glyph.copy().intersect(ctx.m_data.damage).empty() &&
                    glyph.copy().intersect(ctx.m_data.finalDamage).empty();
                if (ctx.m_data.damage.empty() || ctx.m_data.finalDamage.empty() || !disjoint ||
                    !mirror_covers(ctx.m_data.damage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE) ||
                    !mirror_covers(ctx.m_data.finalDamage, DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE)) {
                    mirror.retry = true;
                    mirror_damage("candidate-damage", mirror.frame.serial, ctx.m_data.damage.copy());
                    mirror_damage("candidate-final-damage", mirror.frame.serial, ctx.m_data.finalDamage.copy());
                    return;
                }
                mirror_damage("candidate-damage", mirror.frame.serial, ctx.m_data.damage.copy());
                mirror_damage("candidate-final-damage", mirror.frame.serial, ctx.m_data.finalDamage.copy());
                mirror_damage("stale-damage", mirror.frame.serial, source->resources()->pendingMirrorFBDamage());
                std::fprintf(stderr, "post-windows-target-probe mirror-before serial=%llu backing=%p texture=%u output=%p buffer=%p glyph=seed sentinel_rgb=%u,%u,%u\n",
                    static_cast<unsigned long long>(mirror.frame.serial), static_cast<void *>(mirror.backing.lock().get()),
                    mirror.texture_name, static_cast<void *>(mirror.frame.output.lock().get()),
                    static_cast<void *>(mirror.frame.buffer.lock().get()), unsigned(mirror.before_sentinel[0]),
                    unsigned(mirror.before_sentinel[1]), unsigned(mirror.before_sentinel[2]));
                std::fflush(stderr);
                mirror.admitted = true;
                return;
            }
            if (event.monitor == destination && mirror.step == MirrorStep::destination) {
                if (mirror.frame.serial || !mirror_monitors_valid() || !mirror_backing_valid() ||
                    destination->m_mirrorOf.lock() != source ||
                    !mirror_frame(event.context->get(), destination, mirror.frame)) {
                    mirror_denied(mirror.frame.serial, "destination-first-frame");
                    return;
                }
                return;
            }
            if (event.monitor == source && mirror.step == MirrorStep::destination)
                mirror_denied(mirror.source_frame.serial, "intervening-source-frame");
            return;
        }
        if (event.stage == RENDER_LAST_MOMENT && event.context && event.monitor == source &&
            mirror.step == MirrorStep::source && mirror.admitted) {
            auto &ctx = event.context->get();
            if (!mirror_frame_identity(ctx, mirror.frame) ||
                !mirror_monitors_valid() || !mirror_backing_valid() || source->needsACopyFB() ||
                source->isMirror() || destination->isMirror()) {
                mirror_denied(mirror.frame.serial, "activation-identity");
                return;
            }
            destination->setMirror(source->m_name);
            if (!mirror_monitors_valid() || !mirror_backing_valid() ||
                destination->m_mirrorOf.lock() != source || !source->needsACopyFB()) {
                mirror_denied(mirror.frame.serial, "activation-failed");
                return;
            }
            mirror.activated = true;
            std::fprintf(stderr, "post-windows-target-probe mirror-activate serial=%llu mode=%s backing=%p texture=%u\n",
                static_cast<unsigned long long>(mirror.frame.serial), mirror.repair ? "repair" : "control",
                static_cast<void *>(mirror.backing.lock().get()), mirror.texture_name);
            std::fflush(stderr);
            Render::IHyprRenderer::addPassElement(ctx, makeUnique<CMirrorPass>(false));
            return;
        }
        if (event.stage == RENDER_POST_MIRROR && event.context && event.monitor == destination &&
            mirror.step == MirrorStep::destination) {
            auto &ctx = event.context->get();
            if (!mirror_frame_identity(ctx, mirror.frame) || mirror.pass_seen ||
                destination->m_mirrorOf.lock() != source || !mirror_monitors_valid() || !mirror_backing_valid()) {
                mirror_denied(mirror.frame.serial, "destination-mirror-stage");
                return;
            }
            Render::IHyprRenderer::addPassElement(ctx, makeUnique<CMirrorPass>(true));
            return;
        }
        if (event.stage != RENDER_POST || !mirror.frame.serial || event.monitor != mirror.frame.monitor.lock()) return;
        if (snapshot && mirror.admitted) mirror_snapshot_post(event.monitor);
        else if (mirror.step == MirrorStep::source && mirror.retry) {
            if (!mirror_post_frame(mirror.frame, event.monitor) || !mirror_backing_valid() ||
                event.monitor->needsACopyFB()) {
                mirror_denied(mirror.frame.serial, "retry-post-identity");
                return;
            }
            mirror.source_frame = mirror.frame;
        }
        else if (mirror.step == MirrorStep::source && mirror.admitted && mirror.activated) mirror_source_post(event.monitor);
        else if (mirror.step == MirrorStep::destination) mirror_destination_post(event.monitor);
    }

    int mirror_arm(lua_State *L) {
        if (lua_gettop(L) != 3 || lua_type(L, 1) != LUA_TSTRING ||
            lua_type(L, 2) != LUA_TSTRING || lua_type(L, 3) != LUA_TSTRING)
            return luaL_error(L, "mirror_arm expects source, destination and phase strings");
        if (state.armed || state.pending_witness.serial || mirror.step != MirrorStep::idle || mirror.snapshot_pending)
            return luaL_error(L, "probe busy or mirror session already consumed");
        const std::string phase = lua_tostring(L, 3);
        const MirrorStep step = phase == "baseline" ? MirrorStep::baseline :
            phase == "seed" ? MirrorStep::seed : phase == "clean" ? MirrorStep::clean : MirrorStep::failed;
        if (step == MirrorStep::failed || (step == MirrorStep::seed && !mirror.baseline_valid) ||
            (step == MirrorStep::clean && !mirror.seed_valid) ||
            (step == MirrorStep::baseline && mirror.baseline_valid))
            return luaL_error(L, "mirror phases must be baseline, seed, clean in order");
        if (!State::monitorState()) return luaL_error(L, "monitor state unavailable");
        PHLMONITOR source, destination;
        const std::string source_name = lua_tostring(L, 1), destination_name = lua_tostring(L, 2);
        for (const auto &monitor : State::monitorState()->allMonitors()) {
            if (!monitor) continue;
            if (monitor->m_name == source_name) {
                if (source) return luaL_error(L, "ambiguous source output");
                source = monitor;
            }
            if (monitor->m_name == destination_name) {
                if (destination) return luaL_error(L, "ambiguous destination output");
                destination = monitor;
            }
        }
        if (!source || !destination || source == destination || !source->m_output || !destination->m_output ||
            !source->m_output->swapchain || !destination->m_output->swapchain || !source->resources() || !destination->resources() ||
            !source->m_activeWorkspace || source->isMirror() || destination->isMirror() || !source->m_mirrors.empty() ||
            !source->m_commitCoordinator || !destination->m_commitCoordinator ||
            source->m_commitCoordinator->asyncEnabled() || destination->m_commitCoordinator->asyncEnabled() ||
            source->m_commitCoordinator->hasPendingCommit() || destination->m_commitCoordinator->hasPendingCommit())
            return luaL_error(L, "mirror outputs or synchronous commit preconditions unavailable");
        if (step == MirrorStep::baseline) {
            mirror.source = source;
            mirror.destination = destination;
            mirror.source_output = source->m_output;
            mirror.destination_output = destination->m_output;
            mirror.source_swapchain = source->m_output->swapchain;
            mirror.destination_swapchain = destination->m_output->swapchain;
            mirror.workspace = source->m_activeWorkspace;
            mirror.resources = source->resources().get();
            mirror.destination_resources = destination->resources().get();
            mirror.source_position = source->m_position;
            mirror.source_size = source->m_transformedSize;
            mirror.destination_size = destination->m_transformedSize;
            mirror.source_commit = source->m_output->events.commit.listen([] { mirror_commit(false); });
            mirror.destination_commit = destination->m_output->events.commit.listen([] { mirror_commit(true); });
        } else if (source != mirror.source.lock() || destination != mirror.destination.lock()) {
            return luaL_error(L, "mirror output changed");
        }
        if (!mirror_monitors_valid() || source->m_transformedSize.x < DAMAGE_X + DAMAGE_SIZE ||
            source->m_transformedSize.y < DAMAGE_Y + DAMAGE_SIZE)
            return luaL_error(L, "mirror geometry, workspace or content policy invalid");
        mirror.frame = {};
        mirror.source_frame = {};
        mirror.step = step;
        lua_pushboolean(L, true);
        return 1;
    }

    int mirror_run(lua_State *L) {
        if (lua_gettop(L) != 1 || !lua_isboolean(L, 1))
            return luaL_error(L, "mirror_run expects a repair boolean");
        const auto source = mirror.source.lock(), destination = mirror.destination.lock();
        static CConfigValue<Config::INTEGER> staged{"render:new_render_scheduling"};
        if (mirror.step != MirrorStep::idle || !mirror.baseline_valid || !mirror.seed_valid ||
            !mirror.clean_valid || !source || !destination || !source->m_frameScheduler ||
            !destination->m_frameScheduler || !source->m_commitCoordinator || !destination->m_commitCoordinator ||
            !staged.good() || *staged || source->m_commitCoordinator->asyncEnabled() ||
            destination->m_commitCoordinator->asyncEnabled() || source->m_commitCoordinator->hasPendingCommit() ||
            destination->m_commitCoordinator->hasPendingCommit() || !mirror_monitors_valid() ||
            !mirror_backing_valid() || source->isMirror() || destination->isMirror()) {
            mirror_denied(0, "run-precondition");
            lua_pushstring(L, "failed");
            return 1;
        }
        mirror.repair = lua_toboolean(L, 1);
        mirror.retry = mirror.retry_committed = mirror.activated = mirror.admitted = mirror.pass_seen = false;
        mirror.source_read = mirror.source_committed = mirror.destination_read = mirror.destination_committed = false;
        mirror.frame = {};
        mirror.source_frame = {};
        mirror.destination_frame = {};
        mirror.step = MirrorStep::source;
        source->m_frameScheduler->onFrame();
        if (mirror.retry && mirror.retry_committed && !mirror.activated && mirror.step == MirrorStep::source) {
            std::fprintf(stderr, "post-windows-target-probe mirror-retry serial=%llu reason=candidate-damage\n",
                static_cast<unsigned long long>(mirror.frame.serial));
            std::fflush(stderr);
            mirror.step = MirrorStep::idle;
            lua_pushstring(L, "retry");
            return 1;
        }
        if (mirror.step != MirrorStep::source || !mirror.activated || !mirror.source_read || !mirror.source_committed) {
            if (mirror.step != MirrorStep::failed) mirror_denied(mirror.frame.serial, "source-frame-or-commit-missing");
            lua_pushstring(L, "failed");
            return 1;
        }
        mirror.step = MirrorStep::destination;
        mirror.frame = {};
        mirror.pass_seen = false;
        destination->m_frameScheduler->onFrame();
        if (mirror.step != MirrorStep::destination || !mirror.destination_read || !mirror.destination_committed) {
            if (mirror.step != MirrorStep::failed) mirror_denied(mirror.frame.serial, "destination-frame-or-commit-missing");
            lua_pushstring(L, "failed");
            return 1;
        }
        mirror.step = MirrorStep::done;
        lua_pushstring(L, "complete");
        return 1;
    }

    int arm(lua_State *L) {
        const int argc = lua_gettop(L);
        if ((argc != 1 && argc != 3 && argc != 4) || !lua_isboolean(L, 1) ||
            (argc >= 3 && (!lua_isboolean(L, 2) || !lua_isboolean(L, 3))) ||
            (argc == 4 && lua_type(L, 4) != LUA_TSTRING))
            return luaL_error(L, "arm expects wrong target, optional retained/seed booleans and erase mode");
        if (state.armed || state.pending_witness.serial ||
            state.witness.phase == Phase::issued || state.witness.phase == Phase::sealed)
            return luaL_error(L, "probe already armed, queued or awaiting output commit");
        if (!Desktop::windowState()) return luaL_error(L, "window state unavailable");
        PHLWINDOW target;
        for (const auto &window : Desktop::windowState()->windows()) {
            if (!window || !window->mapped() || window->metadata().title() != TARGET_TITLE) continue;
            if (target) return luaL_error(L, "multiple target marker windows");
            target = window;
        }
        if (!target) return luaL_error(L, "mapped target marker window not found");
        const auto monitor = target->m_monitor.lock();
        if (!monitor || !monitor->m_enabled || !monitor->m_output)
            return luaL_error(L, "marker has no enabled output");
        const bool retained = argc >= 3 && lua_toboolean(L, 2);
        const bool seed_step = retained && lua_toboolean(L, 3);
        EraseMode mode = EraseMode::none;
        if (argc == 4) {
            const std::string value = lua_tostring(L, 4);
            if (value == "baseline") mode = EraseMode::baseline;
            else if (value == "no-repair") mode = EraseMode::no_repair;
            else if (value == "repair") mode = EraseMode::repair;
            else return luaL_error(L, "unknown erase mode");
            if (!retained || (mode == EraseMode::baseline && !seed_step))
                return luaL_error(L, "erase mode requires retained; baseline requires seed_step");
            if (mode != EraseMode::baseline &&
                (!state.baseline_valid || state.target_monitor.lock() != monitor ||
                 state.target_output.lock() != monitor->m_output))
                return luaL_error(L, "committed baseline on the same output required");
        }
        if (retained && lua_toboolean(L, 1))
            return luaL_error(L, "retained mode does not use the wrong-target fixture");
        if (retained && !seed_step &&
            (state.target_monitor.lock() != monitor || state.target_output.lock() != monitor->m_output))
            return luaL_error(L, "retained output changed or seed step missing");
        if (seed_step) {
            state.seeds.clear();
            state.output_commit.reset();
            state.output_commit = monitor->m_output->events.commit.listen([] {
                const auto output = state.target_output.lock();
                const auto monitor = state.target_monitor.lock();
                // Async commit events announce queueing, not successful submission.
                // Their result IDs cannot be tied to this buffer by this fixture.
                if (!monitor || !monitor->m_commitCoordinator ||
                    monitor->m_commitCoordinator->hasPendingCommit()) return;
                const auto buffer = state.pending_witness.buffer.lock();
                if (!state.pending_witness.serial || !output || !buffer) return;
                const auto &pending = output->state->state();
                if (!(pending.committed & Aquamarine::COutputState::AQ_OUTPUT_STATE_BUFFER) ||
                    pending.buffer != buffer) return;
                const auto serial = state.pending_witness.serial;
                if (state.pending_seed) {
                    auto entry = std::find_if(state.seeds.begin(), state.seeds.end(),
                        [&buffer](const Witness &item) { return item.buffer.lock() == buffer; });
                    if (entry == state.seeds.end()) state.seeds.push_back(state.pending_witness);
                    else *entry = state.pending_witness;
                }
                if (state.pending_baseline && state.baseline_serial == serial)
                    state.baseline_valid = true;
                std::fprintf(stderr, "post-windows-target-probe retained-commit serial=%llu buffer=%p out=%u kind=%s\n",
                    static_cast<unsigned long long>(serial), static_cast<void *>(buffer.get()),
                    state.pending_witness.out_name,
                    state.pending_baseline ? "baseline" :
                    state.pending_observed ? "observed" : state.pending_seed ? "seed" : "step");
                std::fflush(stderr);
                receipt("retained-commit", serial,
                    state.pending_baseline ? "baseline" :
                    state.pending_observed ? "observed" : state.pending_seed ? "seed" : "step");
                state.pending_witness = {};
            });
        }
        state.target = target;
        state.target_monitor = monitor;
        state.target_output = monitor->m_output;
        state.wrong_target = lua_toboolean(L, 1);
        state.retained = retained;
        state.seed_step = seed_step;
        state.erase_mode = mode;
        state.pipeline_seen = false;
        if (mode == EraseMode::baseline) {
            state.baseline_valid = false;
            state.baseline_serial = 0;
        }
        state.observed = false;
        state.seed_candidate = false;
        state.armed = true;
        receipt("armed", 0, retained ? (seed_step ? "retained-seed" : "retained-step") :
            state.wrong_target ? "wrong-draw-target" : "normal");
        if (!retained || seed_step)
            monitor->addDamage(CBox{0, 0, monitor->m_transformedSize.x, monitor->m_transformedSize.y});
        else
            monitor->addDamage(CBox{DAMAGE_X, DAMAGE_Y, DAMAGE_SIZE, DAMAGE_SIZE});
        monitor->scheduleFrame();
        lua_pushboolean(L, true);
        return 1;
    }

    void on_stage(const Event::SRenderStageEvent &event) {
        mirror_stage(event);
        if (event.stage == RENDER_BEGIN && event.context &&
            event.context->get().m_mode == Render::RENDER_MODE_NORMAL) {
            if (!state.armed) {
                state.witness = {};
            } else if (event.monitor == state.target_monitor.lock()) {
                anchor(event.context->get(), event.monitor);
                if (state.retained && !state.seed_step) observe_retained(event.context->get());
            }
            return;
        }
        auto &w = state.witness;
        if (event.stage == RENDER_POST_WINDOWS && event.context &&
            (event.monitor == w.monitor.lock() ||
                (state.armed && event.monitor == state.target_monitor.lock()))) {
            auto &ctx = event.context->get();
            if (w.phase == Phase::issued) {
                w.phase = Phase::invalid;
                receipt("collection-denied", w.serial, "duplicate-traversal");
                return;
            }
            if (!state.armed || event.monitor != state.target_monitor.lock()) return;
            if (state.retained && (state.observed || state.erase_mode == EraseMode::baseline)) {
                state.armed = false;
                return;
            }
            const auto target = state.target.lock();
            if (!target || !target->mapped() || target->m_monitor.lock() != event.monitor) {
                state.armed = false;
                receipt("collection-denied", state.next_serial, "marker-retired");
                return;
            }
            if (w.phase != Phase::collecting) {
                receipt("collection-denied", state.next_serial, "no-anchor");
                return;
            }
            if (const auto reason = identity(ctx, w)) {
                receipt("collection-denied", w.serial, reason);
                return;
            }
            w.phase = Phase::issued;
            state.armed = false;
            Render::IHyprRenderer::addPassElement(ctx, makeUnique<CTargetPass>(w.serial, state.wrong_target));
            receipt("collection", w.serial, "primary-post-windows");
            return;
        }
        if (event.stage == RENDER_LAST_MOMENT && event.context && event.monitor == w.monitor.lock() &&
            &event.context->get() == w.context && w.phase == Phase::collecting &&
            (state.erase_mode == EraseMode::baseline || (state.erase_mode != EraseMode::none && state.observed))) {
            auto &ctx = event.context->get();
            if (const auto reason = identity(ctx, w)) {
                receipt("erase-queue-denied", w.serial, reason);
                return;
            }
            Render::IHyprRenderer::addPassElement(ctx, makeUnique<CEraseReceiptPass>(w.serial));
            receipt("erase-queued", w.serial, state.erase_mode == EraseMode::baseline ?
                "baseline" : state.erase_mode == EraseMode::repair ? "late-disable-repair" : "late-disable-no-repair");
            return;
        }
        if (event.stage == RENDER_LAST_MOMENT && event.context && event.monitor == w.monitor.lock() &&
            &event.context->get() == w.context && w.phase == Phase::issued) {
            auto &ctx = event.context->get();
            if (const auto reason = identity(ctx, w)) {
                w.phase = Phase::invalid;
                receipt("sample-queue-denied", w.serial, reason);
                return;
            }
            w.phase = Phase::sealed;
            Render::IHyprRenderer::addPassElement(
                ctx, makeUnique<CTargetSamplePass>(w.serial, state.wrong_target));
            receipt("sealed", w.serial, "last-moment-after-top-shell");
            return;
        }
        if (event.stage == RENDER_POST && event.monitor == w.monitor.lock()) {
            if (state.erase_mode == EraseMode::baseline ||
                (state.erase_mode != EraseMode::none && state.observed))
                read_post_output(w, event.monitor);
            if (state.retained && w.serial && w.buffer.lock()) {
                state.pending_witness = w;
                state.pending_seed = state.seed_candidate;
                state.pending_observed = state.observed;
                state.pending_baseline = state.erase_mode == EraseMode::baseline &&
                    state.baseline_serial == w.serial;
            }
            w = {};
        }
    }
} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() { return HYPRLAND_API_VERSION; }

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    if (std::string(__hyprland_api_get_hash()) != std::string(__hyprland_api_get_client_hash()))
        throw std::runtime_error("Hyprland/header version mismatch; rebuild against the running compositor");
    if (!HyprlandAPI::addLuaFunction(handle, "post_windows_target_test", "arm", &arm))
        throw std::runtime_error("Failed to register post-windows target probe Lua function");
    if (!HyprlandAPI::addLuaFunction(handle, "post_windows_target_test", "mirror_arm", &mirror_arm) ||
        !HyprlandAPI::addLuaFunction(handle, "post_windows_target_test", "mirror_run", &mirror_run))
        throw std::runtime_error("Failed to register private mirror probe Lua functions");
    state.stage = Event::bus()->m_events.render.stage.listen(on_stage);
    return {PASS_NAME, "private post-windows physical target evidence", "Hyprimate test", "1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    state.stage.reset();
    state.output_commit.reset();
    mirror.source_commit.reset();
    mirror.destination_commit.reset();
    state.armed = false;
    state.witness.phase = Phase::invalid;
    if (g_pHyprRenderer) {
        auto &ctx = g_pHyprRenderer->context();
        auto &current = Render::IHyprRenderer::currentPass(ctx);
        current.removeAllOfType(PASS_NAME);
        current.removeAllOfType(SAMPLE_PASS_NAME);
        current.removeAllOfType("post-windows-erase-receipt");
        current.removeAllOfType("post-windows-mirror-receipt");
        if (&current != &ctx.m_pass) {
            ctx.m_pass.removeAllOfType(PASS_NAME);
            ctx.m_pass.removeAllOfType(SAMPLE_PASS_NAME);
            ctx.m_pass.removeAllOfType("post-windows-erase-receipt");
            ctx.m_pass.removeAllOfType("post-windows-mirror-receipt");
        }
    }
    state.witness = {};
}
