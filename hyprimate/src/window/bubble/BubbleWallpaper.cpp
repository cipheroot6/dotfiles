#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include <GLES3/gl32.h>
#include <hyprland/src/desktop/rule/layerRule/LayerRuleApplicator.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/LayerState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprland/src/render/types.hpp>
#include <hyprutils/math/Box.hpp>
#include <hyprutils/memory/UniquePtr.hpp>

#include "BubbleWallpaper.hpp"
#include "gl/NativeFramebuffer.hpp"
#include "gl/NativeResource.hpp"
#include "gl/RawGlBracket.hpp"
#include "perf/GpuTimer.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"

namespace {
    bool trace_stock_scene() {
        static const bool enabled = std::getenv("HYPRIMATE_STOCK_BACKDROP_TRACE") != nullptr;
        return enabled;
    }
    bool stock_scene_allowed(const Render::CRenderContext &ctx, bool producer) {
        const auto monitor = ctx.m_data.pMonitor.lock();
        if (!ctx.active() || ctx.m_mode != Render::RENDER_MODE_NORMAL || ctx.readOnlyEffects() ||
            ctx.m_renderingCapture || ctx.m_renderingSnapshot ||
            WorkspaceCaptureScope::current_session(ctx) || !monitor || !monitor->m_mirrorOf.expired() ||
            !monitor->m_mirrors.empty() || monitor->m_transform != WL_OUTPUT_TRANSFORM_NORMAL ||
            !ctx.m_data.mainFB || (producer && (ctx.m_data.currentFB != ctx.m_data.mainFB ||
            ctx.m_data.renderingTransformedSource ||
            (ctx.m_data.renderModif.enabled && !ctx.m_data.renderModif.modifs.empty()))) ||
            !g_pSessionLockManager || g_pSessionLockManager->isSessionLocked() ||
            !Desktop::windowState() || !Desktop::layerState() || !Desktop::fadingOutState()) return false;
        for (const auto &window : Desktop::windowState()->windows())
            if (!window || !window->m_ruleApplicator ||
                window->m_ruleApplicator->noScreenShare().valueOrDefault()) return false;
        for (const auto &layer : Desktop::layerState()->layers())
            if (!layer || !layer->m_ruleApplicator ||
                layer->m_ruleApplicator->noScreenShare().valueOrDefault()) return false;
        for (const auto &fadeout : Desktop::fadingOutState()->fadeouts()) {
            if (!fadeout || !fadeout->monitor().lock() || fadeout->source().noScreenShare ||
                (fadeout->source().type != Desktop::eFadeoutSource::WINDOW &&
                 fadeout->source().type != Desktop::eFadeoutSource::LAYER) ||
                !fadeout->framebuffer() || !fadeout->framebuffer()->isAllocated() ||
                !fadeout->framebuffer()->getTexture() || !std::isfinite(fadeout->alpha())) return false;
        }
        return true;
    }

    class CBubbleWallpaperPass final : public IPassElement {
      public:
        CBubbleWallpaperPass(SP<SBubbleWallpaper> wallpaper,
            CBox source,
            CBox bounds,
            bool live,
            bool workspace_source, bool stock)
            : m_wallpaper(std::move(wallpaper)),
              m_source(source),
              m_bounds(bounds),
              m_live(live),
              m_workspace_source(workspace_source), m_stock(stock),
              m_target(stock ? m_wallpaper->stock_target : WP<Render::IFramebuffer>{}),
              m_monitor(stock ? m_wallpaper->stock_monitor : PHLMONITORREF{}),
              m_generation(m_wallpaper->stock_generation) {
        }

        CBubbleWallpaperPass(const CBubbleWallpaperPass &) = delete;
        CBubbleWallpaperPass &operator=(const CBubbleWallpaperPass &) = delete;
        CBubbleWallpaperPass(CBubbleWallpaperPass &&) = delete;
        CBubbleWallpaperPass &operator=(CBubbleWallpaperPass &&) = delete;

        ~CBubbleWallpaperPass() override {
            // A live capture must be refreshed; a discarded capture is not completed.
            if (m_stock && !m_completed && trace_stock_scene())
                std::fprintf(stderr, "[hyprimate] stock lower scene pass not captured\n");
            if ((!m_stock || m_generation == m_wallpaper->stock_generation) &&
                (m_live || !m_wallpaper->framebuffer)) {
                m_wallpaper->queued = false;
            }
        }

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            constexpr hyprimate::perf::Key KEY{
                hyprimate::perf::Domain::Window, "bubble", "shared"};
            const hyprimate::perf::CpuScope CPU_PROFILE{KEY, hyprimate::perf::Phase::Draw};
            if (!g_pHyprRenderer || !Render::GL::g_pHyprOpenGL || ctx.m_renderingCapture ||
                ctx.m_renderingSnapshot ||
                g_pHyprRenderer->type() != Render::IHyprRenderer::RT_GL) {
                return {};
            }
            if (!m_wallpaper->owner.ensure_current()) return {};
            if (m_stock && (m_generation != m_wallpaper->stock_generation || !stock_scene_allowed(ctx, true) ||
                    m_target.lock() != ctx.m_data.currentFB || m_monitor.lock() != ctx.m_data.pMonitor.lock())) return {};
            const auto SOURCE = ctx.m_data.currentFB;
            if (!SOURCE || !SOURCE->getTexture() || (SOURCE->getTexture()->m_texID == 0U) ||
                m_source.empty()) {
                return {};
            }

            // Stock is admitted only for an untransformed normal target. Its
            // framebuffer rows and damage are both top-first output pixels.
            const auto projection = [&](CBox box) {
                if (!m_stock) ctx.m_data.renderModif.applyToBox(box);
                return [&, box, matrix = m_stock ? std::nullopt :
                    std::optional{g_pHyprRenderer->projectBoxToTarget(ctx, box).getMatrix()}](double x, double y) {
                    if (!matrix) return Vector2D{box.x + x * box.w, box.y + y * box.h};
                    return Vector2D{
                        (0.5 + 0.5 * (std::get<0>(*matrix) * x + std::get<1>(*matrix) * y + std::get<2>(*matrix))) * SOURCE->m_size.x,
                        (0.5 + 0.5 * (std::get<3>(*matrix) * x + std::get<4>(*matrix) * y + std::get<5>(*matrix))) * SOURCE->m_size.y};
                };
            };
            const auto project_source = projection(m_source), project_bounds = projection(m_bounds);
            const auto ORIGIN = project_source(0, 0);
            const auto AXIS_X = project_source(1, 0);
            const auto AXIS_Y = project_source(0, 1);
            const auto BOUNDS_ORIGIN = project_bounds(0, 0);
            const auto BOUNDS_X = project_bounds(1, 0);
            const auto BOUNDS_Y = project_bounds(0, 1);
            const auto BXY = project_bounds(1, 1);
            const double LEFT = std::max(
                0.0, std::floor(std::min({BOUNDS_ORIGIN.x, BOUNDS_X.x, BOUNDS_Y.x, BXY.x})) - 1.0);
            const double CLIP_TOP = std::max(
                0.0, std::floor(std::min({BOUNDS_ORIGIN.y, BOUNDS_X.y, BOUNDS_Y.y, BXY.y})) - 1.0);
            const double RIGHT = std::min(SOURCE->m_size.x,
                std::ceil(std::max({BOUNDS_ORIGIN.x, BOUNDS_X.x, BOUNDS_Y.x, BXY.x})) + 1.0);
            const double TOP = std::min(SOURCE->m_size.y,
                std::ceil(std::max({BOUNDS_ORIGIN.y, BOUNDS_X.y, BOUNDS_Y.y, BXY.y})) + 1.0);
            const Vector2D EXTENT{RIGHT - LEFT, TOP - CLIP_TOP};
            if (!(EXTENT.x > 0) || !(EXTENT.y > 0) || !std::isfinite(EXTENT.x) ||
                !std::isfinite(EXTENT.y)) {
                return {};
            }
            if (m_stock) {
                if (EXTENT.x * EXTENT.y > 32.0 * 1024 * 1024 / 8) return {};
                CRegion missing{LEFT, CLIP_TOP, EXTENT.x, EXTENT.y};
                missing.subtract(ctx.m_data.damage);
                if (!missing.empty()) {
                    if (trace_stock_scene()) std::fprintf(stderr, "[hyprimate] stock lower scene damage incomplete\n");
                    return {};
                }
            }

            const Render::GL::CFramebufferBindingGuard BINDINGS{g_pHyprRenderer->glBackend()};
            const auto STATE = ctx.saveDrawState();
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast): RT_GL selects the GL
            // framebuffer backend.
            const auto SOURCE_ID =
                static_cast<Render::GL::CGLFramebuffer *>(SOURCE.get())->getFBID();
            const hyprimate::gl::CRawGlBracket<1> BRACKET{
                {.viewport_width = static_cast<GLsizei>(SOURCE->m_size.x),
                    .viewport_height = static_cast<GLsizei>(SOURCE->m_size.y),
                    .framebuffer = SOURCE_ID}};
            SP<Render::IFramebuffer> destination;
            const auto &existing = m_wallpaper->framebuffer;
            const bool reuse = m_stock && existing && existing->isAllocated() &&
                existing->m_size == EXTENT && existing->m_drmFormat == SOURCE->m_drmFormat;
            if (reuse) {
                destination = existing;
                destination->setImageDescription(SOURCE->imageDescription());
            } else if (m_workspace_source || m_stock) {
                destination = g_pHyprRenderer->createFB(m_stock ? "hyprimate mapped backdrop" : "hyprimate workspace bubble underlay");
                if (destination && !hyprimate::gl::allocate_framebuffer(*destination,
                                       static_cast<int>(EXTENT.x),
                                       static_cast<int>(EXTENT.y),
                                       SOURCE->m_drmFormat)) {
                    destination.reset();
                }
                if (destination) {
                    destination->setImageDescription(SOURCE->imageDescription());
                }
            } else {
                destination = hyprimate::gl::get_work_buffer(ctx, EXTENT);
            }
            const auto DESTINATION = destination;
            if (!DESTINATION || !DESTINATION->getTexture() ||
                DESTINATION->getTexture()->m_texID == SOURCE->getTexture()->m_texID) {
                return {};
            }
            // Finish anchoring a plugin-created capture before replacing any old capture
            // or publishing coordinates. Borrowed live workbuffers must not be pinned.
            if ((m_workspace_source || m_stock) && !reuse) {
                destination = hyprimate::gl::retain_native(std::move(destination));
                if (!destination) return {};
            }

            const hyprimate::perf::GpuScope GPU_PROFILE{KEY};
            glBindFramebuffer(GL_READ_FRAMEBUFFER, SOURCE_ID);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast): RT_GL selects
                // the GL framebuffer backend.
                static_cast<Render::GL::CGLFramebuffer *>(DESTINATION.get())->getFBID());
            glBlitFramebuffer(static_cast<GLint>(LEFT),
                static_cast<GLint>(CLIP_TOP),
                static_cast<GLint>(RIGHT),
                static_cast<GLint>(TOP),
                0,
                0,
                static_cast<GLint>(EXTENT.x),
                static_cast<GLint>(EXTENT.y),
                GL_COLOR_BUFFER_BIT,
                GL_NEAREST);
            if (m_stock && glGetError() != GL_NO_ERROR) return {};
            m_wallpaper->origin = (ORIGIN - Vector2D{LEFT, CLIP_TOP}) / EXTENT;
            m_wallpaper->axis_x = (AXIS_X - ORIGIN) / EXTENT;
            m_wallpaper->axis_y = (AXIS_Y - ORIGIN) / EXTENT;
            if (!reuse) {
                hyprimate::gl::release_native(m_wallpaper->framebuffer, m_wallpaper->owner);
                m_wallpaper->framebuffer = std::move(destination);
            }
            if (m_stock) {
                m_wallpaper->stock_crop = {LEFT, CLIP_TOP, EXTENT.x, EXTENT.y};
                m_wallpaper->stock_ready = true;
            }
            m_completed = true;
            if (m_stock && trace_stock_scene()) std::fprintf(stderr, "[hyprimate] stock lower scene captured\n");
            return {};
        }

        bool needsLiveBlur([[maybe_unused]] Render::CRenderContext &ctx) override {
            return m_stock;
        }
        bool needsPrecomputeBlur([[maybe_unused]] Render::CRenderContext &ctx) override {
            return false;
        }
        const char *passName() override {
            return "hyprimate-bubble-wallpaper";
        }
        ePassElementType type() override {
            return EK_CUSTOM;
        }
        // Reconstruct the entire lower scene, including pixels hidden by opaque windows.
        bool disableSimplification([[maybe_unused]] Render::CRenderContext &ctx) override {
            return !m_stock;
        }
        bool requiresFullDamage([[maybe_unused]] Render::CRenderContext &ctx) override {
            return !m_stock;
        }
        std::optional<CBox> boundingBox(Render::CRenderContext &ctx) override {
            if (!m_stock || !ctx.m_data.pMonitor) return std::nullopt;
            auto bounds = m_bounds;
            bounds.x -= 2;
            bounds.y -= 2;
            bounds.w += 4;
            bounds.h += 4;
            return bounds.scale(1.0 / ctx.m_data.pMonitor->m_scale).round();
        }

      private:
        SP<SBubbleWallpaper> m_wallpaper;
        CBox m_source;
        CBox m_bounds;
        bool m_live;
        bool m_workspace_source;
        bool m_stock;
        WP<Render::IFramebuffer> m_target;
        PHLMONITORREF m_monitor;
        std::uint64_t m_generation;
        bool m_completed = false;
    };
}  // namespace

void queue_bubble_wallpaper(Render::CRenderContext &ctx,
    const SP<SBubbleWallpaper> &wallpaper,
    const CBox &source,
    bool live,
    const CBox &bounds,
    hyprimate::animation::PassKind pass, bool stock_lower_scene, hyprimate::animation::FrameId stock_frame) {
    const bool WORKSPACE_CAPTURE = pass == hyprimate::animation::PassKind::WorkspaceSource;
    if (!wallpaper || !g_pHyprRenderer || pass == hyprimate::animation::PassKind::Inert ||
        ctx.m_renderingCapture || ctx.m_renderingSnapshot) {
        return;
    }
    if (!wallpaper->owner.ensure_current()) return;
    if (stock_lower_scene) {
        // A popup can emit another pre-window event after the body has drawn.
        // Only the first eligible owner checkpoint may capture this frame.
        if (wallpaper->stock && stock_frame != 0 && wallpaper->stock_frame == stock_frame) return;
        ++wallpaper->stock_generation;
        wallpaper->stock_ready = false;
        wallpaper->queued = false;
        wallpaper->stock = true;
        wallpaper->stock_frame = stock_frame;
        if (!stock_frame || pass != hyprimate::animation::PassKind::Live || !stock_scene_allowed(ctx, true)) {
            hyprimate::gl::release_native(wallpaper->framebuffer, wallpaper->owner);
            if (trace_stock_scene()) std::fprintf(stderr,
                "[hyprimate] stock lower scene denied initial admission (frame=%llu, main=%d, active=%d)\n",
                static_cast<unsigned long long>(stock_frame),
                ctx.m_data.mainFB && ctx.m_data.currentFB == ctx.m_data.mainFB, ctx.active());
            return;
        }
        const auto monitor = ctx.m_data.pMonitor.lock();
        wallpaper->stock_monitor = monitor;
        wallpaper->stock_target = ctx.m_data.currentFB;
        wallpaper->stock_extent = monitor->m_transformedSize;
        wallpaper->stock_screen = monitor->logicalBox();
        wallpaper->stock_scale = monitor->m_scale;
    } else {
        wallpaper->stock = false;
    }
    // A completed opening snapshot keeps queued set; a live request replaces it. A live pass
    // waiting in this frame has no framebuffer yet and must not be queued a second time.
    if (live && wallpaper->queued && wallpaper->framebuffer) {
        wallpaper->queued = false;
    }
    if (wallpaper->queued) {
        return;
    }
    if (live && !stock_lower_scene) {
        hyprimate::gl::release_native(wallpaper->framebuffer, wallpaper->owner);
    }
    if (!ctx.m_data.pMonitor ||
        bounds.copy().intersection(CBox{{}, ctx.m_data.pMonitor->m_transformedSize}).empty()) {
        return;
    }
    wallpaper->queued = true;
    Render::IHyprRenderer::addPassElement(
        ctx, makeUnique<CBubbleWallpaperPass>(wallpaper, source, bounds, live, WORKSPACE_CAPTURE, stock_lower_scene));
}

bool stock_bubble_wallpaper_valid(const SBubbleWallpaper &wallpaper, const Render::CRenderContext &ctx,
    hyprimate::animation::FrameId frame) {
    const auto monitor = ctx.m_data.pMonitor.lock();
    return frame && wallpaper.stock_frame == frame && wallpaper.stock && wallpaper.stock_ready && wallpaper.framebuffer &&
        wallpaper.owner.ensure_current() && stock_scene_allowed(ctx, false) && monitor &&
        wallpaper.stock_monitor.lock() == monitor && wallpaper.stock_target.lock() == ctx.m_data.mainFB &&
        wallpaper.stock_extent == monitor->m_transformedSize && wallpaper.stock_scale == monitor->m_scale &&
        wallpaper.stock_screen == monitor->logicalBox();
}
