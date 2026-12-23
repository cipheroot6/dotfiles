#include "shader/hyprland/WindowRenderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <utility>

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/output/MonitorResources.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/SceneResources.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/transformer/Transformer.hpp>

#include "gl/CompositorContext.hpp"
#include "gl/GlProgram.hpp"
#include "gl/NativeFramebuffer.hpp"
#include "gl/RawGlBracket.hpp"
#include "perf/LiveProfiler.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"
#include "shader/hyprland/HyprShaderTarget.hpp"

#include "shader/GlesRuntime.hpp"
#include "shader/hyprland/HyprEnvironment.hpp"
#include "window/hyprland/HyprContinuationOutput.hpp"
#include "window/bubble/BubbleWallpaper.hpp"
#include "shader/hyprland/WindowReceiptViewport.hpp"
#include "perf/SmokeEvidence.hpp"
#include "window/construction/ConstructionOwnershipDiagnostics.hpp"
#include "window/construction/ConstructionGpuDiagnostics.hpp"

    namespace ownership_diagnostics = hyprimate::construction::ownership_diagnostics;
    namespace gpu_diagnostics = hyprimate::construction::gpu_diagnostics;
namespace hyprimate::shader {
    namespace {
        using hyprland::ClipList;
        using hyprland::Extent;
        using hyprland::Image;
        using hyprland::alpha_format;
        using hyprland::direct_target;
        using hyprland::extent;
        using hyprland::private_target;
        using hyprland::same_encoding;
        using hyprland::MAX_EDGE;
        using hyprland::encloses;


        bool same_box(const Box &a, const Box &b) noexcept {
            return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
        }

        std::array<float, 4> relative(const Box &area, const Box &reference) noexcept {
            return {static_cast<float>((area.x - reference.x) / reference.w),
                static_cast<float>((area.y - reference.y) / reference.h),
                static_cast<float>(area.w / reference.w), static_cast<float>(area.h / reference.h)};
        }

        bool fail(std::string &error, const char *message) {
            error = message;
            return false;
        }

        void profile_worker_overload(const Statistics &before, const Statistics &after, Event event) noexcept {
            perf::worker_overload({perf::Domain::Window, "shader", event == Event::Close ? "close" : "open"},
                after.worker_dropped_seconds - before.worker_dropped_seconds,
                after.worker_overload_events - before.worker_overload_events,
                after.worker_stretch_timeouts - before.worker_stretch_timeouts,
                after.worker_clipped_poses - before.worker_clipped_poses);
        }

        std::uint64_t image_bytes(unsigned width, unsigned height, unsigned bytes_per_pixel) {
            return std::uint64_t{width} * height * bytes_per_pixel;
        }


        Render::GL::CGLFramebuffer *gl_framebuffer(const Image &image) {
            return image ? dynamic_cast<Render::GL::CGLFramebuffer *>(image.get()) : nullptr;
        }

        using Clock = std::chrono::steady_clock;
        auto micros(Clock::time_point start, Clock::time_point end = Clock::now()) {
            return std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
        }

        // Blits ignore blend/color masks. Preserve only the bindings and scissor
        // that this copy changes; an ordinary drawing bracket would overwrite
        // indexed host blend/mask state unnecessarily.
        struct CopyBindings {
            GLint texture = 0, read = 0, draw = 0;
            bool scissor = false;
            CopyBindings() {
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
                scissor = glIsEnabled(GL_SCISSOR_TEST);
                glDisable(GL_SCISSOR_TEST);
            }
            ~CopyBindings() {
                glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
                glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw));
                if (scissor) glEnable(GL_SCISSOR_TEST);
                else glDisable(GL_SCISSOR_TEST);
            }
        };
        // CopyBindings restores the compositor's original GL state itself, so
        // the nested clear must not update Hyprland's shadow to the temporary FBO.
        struct CopyShadow {
            void forget_framebuffer(GLuint) const {}
            void sync(const gl::SRawGlShadowState &) const {}
        };
    }


    struct WindowRenderer::Impl {
        explicit Impl(std::shared_ptr<WindowProgram> prepared, std::uint64_t seed)
            : program(std::move(prepared)), receipt_id(next_compute_instance_id()),
              diagnostic_seed(seed), diagnostic_tracked(ownership_diagnostics::enabled()) {
            if (diagnostic_tracked) {
                diagnostic_owner = ownership_diagnostics::new_owner();
                ownership_diagnostics::acquired("package", "animation", diagnostic_seed, diagnostic_owner);
                gpu_diagnostics::coverage_gap("package", "window-renderer",
                    "shared-program-and-instance-GL-allocations-not-intercepted", diagnostic_seed, diagnostic_owner);
            }
        }
        std::shared_ptr<WindowProgram> program;
        Instance instance;
        const std::uint64_t receipt_id;
        std::uint64_t diagnostic_seed = 0, diagnostic_owner = 0;
        bool diagnostic_tracked = false;
        std::optional<Extent> size;
        double initial_scale = 0;
        std::uint64_t minimum_pose_tick = 0;
        Box worker_source{};
        std::uint64_t worker_source_tick = 0;
        double worker_capture_width = 0, worker_capture_height = 0;
        double worker_capture_x = 0, worker_capture_y = 0;
        Event worker_event = Event::Open;
        const Render::IFramebuffer *close_image = nullptr;
        GLuint close_image_name = 0, close_copy = 0;
        std::optional<Extent> close_backing_size;
        Box close_box{};
        Source close_source{};
        bool close_interior_only = false;
        std::uint64_t close_copy_bytes = 0;
        std::uint64_t close_copy_allocation = 0;
        WindowHandoff pending_handoff;
        bool direct_reported = false;
        // Coverage for packages that declare no blur mask: the color raster's alpha.
        GLuint alpha_program = 0;
        GLint alpha_source = -1;
        bool alpha_program_failed = false;

        // Requires the owning compositor context current. Writes alpha to every channel of
        // the matte so the host, which reads red, blurs exactly where the package painted.
        bool draw_alpha_matte(GLuint source, GLuint framebuffer, const Extent &extent, std::string &error) {
            if (!alpha_program && !alpha_program_failed) {
                alpha_program = gl::build_program(R"(#version 300 es
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)", R"(#version 300 es
precision highp float;
uniform highp sampler2D hypr_color;
layout(location = 0) out vec4 matte;
void main() { matte = vec4(texelFetch(hypr_color, ivec2(gl_FragCoord.xy), 0).a); }
)", "hyprimate alpha matte");
                alpha_program_failed = alpha_program == 0;
                if (alpha_program) alpha_source = glGetUniformLocation(alpha_program, "hypr_color");
            }
            if (!alpha_program || alpha_source < 0) return fail(error, "alpha blur coverage program unavailable");
            const gl::CRawGlBracket<1> bracket{{.viewport_width = static_cast<GLsizei>(extent.width),
                .viewport_height = static_cast<GLsizei>(extent.height), .framebuffer = framebuffer}};
            glUseProgram(alpha_program);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, source);
            glUniform1i(alpha_source, 0);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            return true;
        }
    };

    WindowRenderer::WindowRenderer(std::shared_ptr<WindowProgram> program, std::uint64_t diagnostic_seed)
        : m_impl(std::make_unique<Impl>(std::move(program), diagnostic_seed)) {}

    WindowRenderer::~WindowRenderer() {
        if (m_impl->program->has_compute && m_impl->size)
            m_impl->program->log_compute_instance_retirement(
                m_impl->receipt_id, m_impl->instance.compute_statistics(), "window");
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        if (m_impl->program->has_compute && m_impl->size)
            if (const auto iterations = m_impl->instance.benchmark_cpu_dispatches(); iterations > 0)
            LOG(Log::DEBUG, "[hyprimate] compute benchmark cpu instance_id={} iterations={}",
                m_impl->receipt_id, iterations);
#endif
        const auto &owner = *m_impl->program->owner;
        const gl::ScopedCompositorContext context{owner};
        if (context) {
            m_impl->instance.release();
            if (m_impl->alpha_program) glDeleteProgram(m_impl->alpha_program);
            if (m_impl->close_copy) {
                glDeleteTextures(1, &m_impl->close_copy);
                gpu_diagnostics::deleted("package", "window-owned-close-snapshot", "texture", m_impl->close_copy,
                    m_impl->close_copy_allocation, m_impl->diagnostic_seed, m_impl->diagnostic_owner,
                    m_impl->close_copy_bytes, true);
            }
        } else {
            m_impl->instance.abandon();
            gpu_diagnostics::unavailable("package", "window-owned-close-snapshot", "texture",
                m_impl->close_copy, m_impl->close_copy_allocation, m_impl->diagnostic_seed,
                m_impl->diagnostic_owner, m_impl->close_copy_bytes, true);
        }
        if (m_impl->diagnostic_tracked) {
            ownership_diagnostics::released("package", "animation", m_impl->diagnostic_seed,
                m_impl->diagnostic_owner);
            m_impl->diagnostic_tracked = false;
            gpu_diagnostics::snapshot("package", "window-owned-close-snapshot", m_impl->diagnostic_seed,
                m_impl->diagnostic_owner, context ? "borrowed" : "context-unavailable");
        }
    }


    Box WindowRenderer::bounds(const Box &capture) const noexcept {
        const auto &pad = m_impl->program->program.package().bounds;
        return {capture.x - pad[0] * capture.w, capture.y - pad[1] * capture.h,
            capture.w * (1 + pad[0] + pad[2]), capture.h * (1 + pad[1] + pad[3])};
    }

    bool WindowRenderer::requests_retained_close_recenter() const noexcept {
        return m_impl->program->program.package().requests_retained_close_recenter();
    }

    bool WindowRenderer::requires_retained_close_recenter() const noexcept {
        return m_impl->program->program.package().requires_retained_close_recenter();
    }

    bool WindowRenderer::uses_window_lifecycle() const noexcept {
        return m_impl->program->program.package().window_lifecycle.has_value();
    }

    bool WindowRenderer::accepts_partial_close_source() const noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        return profile && profile->partial_close_source;
    }

    bool WindowRenderer::uses_window_worker() const noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        return profile && profile->worker_version;
    }

    bool WindowRenderer::uses_normalized_worker() const noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        return profile && profile->normalized_worker();
    }

    bool WindowRenderer::settles_open_alpha() const noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        return profile && profile->settle_open_fade;
    }

    bool WindowRenderer::uses_capture_projection() const noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        return profile && profile->capture_projection && !profile->worker_version;
    }

    bool WindowRenderer::accepts_mapped_capture(const Box &capture, double scale) noexcept {
        return is_usable(capture) && std::isfinite(scale) && scale > 0 &&
            extent(std::ceil(capture.w * scale), std::ceil(capture.h * scale)).has_value();
    }

    bool WindowRenderer::validate_window_capture(const Box &capture, double scale, std::string &error) const {
        if (!m_impl->size || !accepts_mapped_capture(capture, scale) || scale != m_impl->initial_scale)
            return fail(error, "window lifecycle capture or scale changed outside its limits");
        const gl::ScopedCompositorContext context{*m_impl->program->owner};
        if (!context) return fail(error, "compositor GLES context changed");
        return true;
    }

    bool WindowRenderer::rebind_window_lifecycle(const Box &capture, double scale,
        std::uint64_t first_valid_tick, std::string &error) {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        if (!profile || profile->version != 1 || profile->worker_version ||
            m_impl->program->origin != WindowProgramOrigin::TrustedSwarm || !m_impl->size ||
            !first_valid_tick || !accepts_mapped_capture(capture, scale))
            return fail(error, "invalid trusted package lifecycle rebind");
        const gl::ScopedCompositorContext context{*m_impl->program->owner};
        if (!context) return fail(error, "compositor GLES context changed");

        if (m_impl->close_copy) {
            glDeleteTextures(1, &m_impl->close_copy);
            gpu_diagnostics::deleted("package", "window-owned-close-snapshot", "texture", m_impl->close_copy,
                m_impl->close_copy_allocation, m_impl->diagnostic_seed, m_impl->diagnostic_owner,
                m_impl->close_copy_bytes, true);
        }
        m_impl->close_copy = 0;
        m_impl->close_copy_allocation = 0;
        m_impl->close_copy_bytes = 0;
        m_impl->close_image = nullptr;
        m_impl->close_image_name = 0;
        m_impl->close_backing_size.reset();
        m_impl->close_box = {};
        m_impl->close_source = {};
        m_impl->close_interior_only = false;
        m_impl->initial_scale = scale;
        m_impl->minimum_pose_tick = first_valid_tick;
        return true;
    }

    bool WindowRenderer::set_window_obstacles(const HyprimateWindowWorkerObstaclesV3 &obstacles) {
        return m_impl->size && m_impl->instance.set_window_obstacles(obstacles);
    }

    bool WindowRenderer::observe_window(const HyprimateWindowObservationV1 &observation,
        const Values &values, HyprimateWindowStepResultV1 &result, std::string &error,
        std::uint32_t edge_sides, const HyprimateWindowOutputLayoutV1 *layout) {
        return m_impl->size && (layout ?
            m_impl->instance.observe_window_with_output_layout(observation, values, result, error, *layout, edge_sides) :
            m_impl->instance.observe_window(observation, values, result, error, edge_sides));
    }
    bool WindowRenderer::observe_window_with_continuations(const HyprimateWindowObservationV1 &observation,
        const Values &values, HyprimateWindowStepResultV1 &result, ContinuationIngress &ingress,
        std::string &error, std::uint32_t edge_sides, const HyprimateWindowOutputLayoutV1 *layout) {
        return m_impl->size && m_impl->instance.observe_window_with_continuations(
            observation, values, result, ingress, error, edge_sides, layout);
    }

    bool WindowRenderer::project_window(const HyprimateWindowObservationV1 &observation,
        const Frame &frame, std::string &error) {
        return m_impl->size && m_impl->instance.project_window(observation, frame, error);
    }
    bool WindowRenderer::project_window_with_continuations(const HyprimateWindowObservationV1 &observation,
        const Frame &frame, ContinuationIngress &ingress, std::string &error) {
        return m_impl->size && m_impl->instance.project_window_with_continuations(observation, frame, ingress, error);
    }

    WindowProjectStatus WindowRenderer::project_worker_window(const HyprimateWindowObservationV1 &observation,
        const Frame &frame, std::string &error) {
        const auto before = m_impl->instance.statistics();
        const auto status = m_impl->instance.project_worker_window(observation, frame, error);
        m_impl->worker_event = frame.event;
        m_impl->worker_capture_x = observation.capture[0];
        m_impl->worker_capture_y = observation.capture[1];
        profile_worker_overload(before, m_impl->instance.statistics(), frame.event);
        if (uses_normalized_worker() && status != WindowProjectStatus::Error) {
            m_impl->worker_capture_width = observation.capture[2];
            m_impl->worker_capture_height = observation.capture[3];
        }
        return status;
    }
    bool WindowRenderer::stage_worker_continuations(ContinuationIngress &ingress, std::string &error) {
        return m_impl->size && m_impl->instance.stage_worker_continuations(ingress, error);
    }


    bool WindowRenderer::authorize_worker_window(std::uint64_t tick, wasm::WindowWorkerPool &pool,
        const Box &source_device, std::string &error, std::uint64_t source_token, std::uint8_t source_declarations,
        bool *source_queued) {
        if (uses_normalized_worker()) {
            if (!is_usable(source_device) ||
                !std::isfinite(source_device.x) || !std::isfinite(source_device.y) ||
                std::abs(source_device.w - m_impl->worker_capture_width * m_impl->initial_scale) > 1e-6 ||
                std::abs(source_device.h - m_impl->worker_capture_height * m_impl->initial_scale) > 1e-6) {
                error = "normalized worker requires a fixed-scale current source: source=" +
                    std::to_string(source_device.x) + "," + std::to_string(source_device.y) + "," +
                    std::to_string(source_device.w) + "," + std::to_string(source_device.h) +
                    " project=" + std::to_string(m_impl->worker_capture_width) + "," +
                    std::to_string(m_impl->worker_capture_height);
                return false;
            }
        }
        const auto before = m_impl->instance.statistics();
        const bool authorized = m_impl->instance.authorize_worker_window(tick, pool, error, source_token,
            source_declarations, source_queued);
        profile_worker_overload(before, m_impl->instance.statistics(), m_impl->worker_event);
        if (!authorized) return false;
        m_impl->worker_source = source_device;
        m_impl->worker_source_tick = tick;
        return true;
    }

    void WindowRenderer::revoke_window_worker() noexcept {
        m_impl->instance.revoke_window_worker();
    }
    bool WindowRenderer::suspend_window_worker_for_close() noexcept {
        return m_impl->instance.suspend_window_worker_for_close();
    }
    bool WindowRenderer::suspend_window_worker_for_drawn_close(std::uint64_t serial) noexcept {
        return m_impl->instance.suspend_window_worker_for_drawn_close(serial);
    }
    bool WindowRenderer::accept_window_worker_raster(std::uint64_t serial) noexcept {
        return m_impl->instance.accept_window_worker_raster(serial);
    }
    bool WindowRenderer::note_owner_draw(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept {
        return m_impl->instance.note_owner_draw(serial, monitor, frame);
    }
    bool WindowRenderer::confirm_presented(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
        PresentationProvenance provenance) noexcept {
        return m_impl->instance.confirm_presented(serial, monitor, frame, provenance);
    }
    void WindowRenderer::discard_pending_presentation(std::uint64_t serial, std::uint64_t monitor,
        std::uint64_t frame) noexcept {
        m_impl->instance.discard_pending_presentation(serial, monitor, frame);
    }
    std::uint64_t WindowRenderer::select_continuation() const noexcept {
        return m_impl->instance.select_continuation();
    }
    std::uint64_t WindowRenderer::pending_drawn_serial() const noexcept {
        return m_impl->instance.pending_drawn_serial();
    }
    std::uint64_t WindowRenderer::committed_worker_serial() const noexcept {
        return m_impl->instance.window_worker_serial(false);
    }

    WindowHandoff WindowRenderer::retire_window_worker_for_close(std::uint64_t serial) noexcept {
        return m_impl->instance.retire_window_worker_for_close(serial);
    }

    const WindowPose *WindowRenderer::retired_window_pose(std::uint64_t serial) const noexcept {
        return m_impl->instance.retired_window_pose(serial);
    }

    bool WindowRenderer::bridge_eligible() const noexcept {
        return !m_impl->program->program.package().environment.used();
    }

    Box WindowRenderer::retired_window_bounds(std::uint64_t serial, const Box &capture) const noexcept {
        const auto *pose = retired_window_pose(serial);
        if (!pose) return {};
        const auto &v = pose->pose.bounds;
        if (!uses_normalized_worker()) return {v[0], v[1], v[2], v[3]};
        return {capture.w * (0.5 + v[0]) - 4, capture.h * (0.5 + v[1]) - 4,
            std::max(1.0, capture.w * v[2]) + 8, std::max(1.0, capture.h * v[3]) + 8};
    }

    bool WindowRenderer::draw_close_bridge(const animation::Draw<CHyprAnimationCanvas> &draw,
        WindowRenderer &predecessor, std::string &error) {
        return this->draw(draw, true, error, &predecessor);
    }

#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
    std::uint64_t WindowRenderer::drawn_worker_serial() const noexcept {
        return m_impl->instance.window_worker_serial(false);
    }
#endif

    WindowHandoff WindowRenderer::take_window_handoff() noexcept {
        return m_impl->instance.take_window_handoff();
    }

    bool WindowRenderer::set_window_handoff(WindowHandoff handoff) noexcept {
        const auto &profile = m_impl->program->program.package().window_lifecycle;
        if (!profile || !profile->handoff_bytes || handoff.bytes.size() != *profile->handoff_bytes || !handoff.serial)
            return false;
        m_impl->pending_handoff = std::move(handoff);
        return true;
    }

    const WindowPose *WindowRenderer::window_pose(WindowPoseSelection selection) const noexcept {
        const auto *pose = m_impl->instance.window_pose(selection);
        return pose && pose->tick >= m_impl->minimum_pose_tick ? pose : nullptr;
    }

    Box WindowRenderer::window_bounds(const Box &capture) const noexcept {
        const auto *staged = window_pose(WindowPoseSelection::Staged);
        const auto *committed = window_pose(WindowPoseSelection::Committed);
        const auto box = [&](const WindowPose &pose) {
            const auto &v = pose.pose.bounds;
            if (!uses_normalized_worker()) {
                const bool resized_worker = uses_window_worker() && pose.frame.event == Event::Resize;
                return Box{v[0] + (resized_worker ? pose.frame.window_capture[0] - capture.x : 0),
                    v[1] + (resized_worker ? pose.frame.window_capture[1] - capture.y : 0), v[2], v[3]};
            }
            return Box{capture.w * (0.5 + v[0]) - 4, capture.h * (0.5 + v[1]) - 4,
                std::max(1.0, capture.w * v[2]) + 8, std::max(1.0, capture.h * v[3]) + 8};
        };
        if (!staged) return committed ? box(*committed) : Box{};
        auto result = box(*staged);
        if (committed) {
            const auto old = box(*committed);
            const auto left = std::min(result.x, old.x), top = std::min(result.y, old.y);
            const auto right = std::max(result.x + result.w, old.x + old.w);
            const auto bottom = std::max(result.y + result.h, old.y + old.h);
            result = {left, top, right - left, bottom - top};
        }
        return result;
    }

    bool WindowRenderer::resize(const Box &capture, double scale, std::string &error) {
        const auto size = extent(std::ceil(capture.w * scale), std::ceil(capture.h * scale));
        if (!size || !is_usable(capture) || !(scale > 0) || !std::isfinite(scale)) {
            return fail(error, "capture dimensions exceed native shader limits");
        }
        if (uses_window_lifecycle() && m_impl->size) {
            if (scale != m_impl->initial_scale) return fail(error, "window lifecycle scale changed");
            return true;
        }
        if (size == m_impl->size) return true;
        const gl::ScopedCompositorContext context{*m_impl->program->owner};
        if (!context) return fail(error, "compositor GLES context changed");
        const auto start = Clock::now();
        const bool first = !m_impl->size;
        if (!m_impl->instance.initialize(m_impl->program->program, size->width, size->height,
                error, m_impl->close_copy_bytes)) {
            return false;
        }
        if (!m_impl->pending_handoff.bytes.empty()) {
            if (!m_impl->instance.set_window_handoff(m_impl->pending_handoff.bytes, m_impl->pending_handoff.serial))
                return fail(error, "invalid close handoff");
            m_impl->pending_handoff = {};
        }
        if (first) {
            const auto &stats = m_impl->instance.statistics();
            LOG(Log::DEBUG, "[hyprimate] shader instance allocate_us={} allocations={} bytes={}",
                micros(start), stats.allocations, stats.allocated_bytes);
        }
        m_impl->size = size;
        m_impl->initial_scale = scale;
        return true;
    }

    bool WindowRenderer::bind_close_source(const Box &source, const Image &image, std::string &error) {
        const gl::ScopedCompositorContext context{*m_impl->program->owner};
        if (!context) return fail(error, "compositor GLES context changed");
        auto *framebuffer = gl_framebuffer(image);
        if (!framebuffer || !image->isAllocated() || image->getMirrorTexture() ||
            (image->m_drmFormat != DRM_FORMAT_ABGR8888 && image->m_drmFormat != DRM_FORMAT_ABGR16161616F)) {
            return fail(error, "unsupported native close snapshot framebuffer");
        }
        const auto texture = image->getTexture();
        if (!texture || !texture->m_texID || texture->m_type != Render::TEXTURE_RGBA ||
            texture->m_transform != HYPRUTILS_TRANSFORM_NORMAL || !is_usable(source)) {
            return fail(error, "unsupported native close snapshot texture");
        }
        const Box backing{0, 0, texture->m_size.x, texture->m_size.y};
        const auto size = extent(backing.w, backing.h, MAX_EDGE * MAX_EDGE);
        if (!size || image->m_size != texture->m_size) return fail(error, "invalid snapshot dimensions");
        if (m_impl->close_image) return fail(error, "native close snapshot already bound");
        const auto output = bounds(source);
        const double visible_width = std::min(backing.w, std::ceil(output.x + output.w)) -
                                     std::max(0.0, std::floor(output.x));
        const double visible_height = std::min(backing.h, std::ceil(output.y + output.h)) -
                                      std::max(0.0, std::floor(output.y));
        if (!extent(visible_width, visible_height)) return fail(error, "close output exceeds native shader limits");

        Source isolated{texture->m_texID, size->width, size->height};
        std::size_t copy_bytes = 0;
        if (!same_box(source, backing)) {
            // Isolate the authorized window rectangle even when raw GLSL ignores UVs.
            const auto x = std::floor(source.x), y = std::floor(source.y);
            const Box crop{x, y, std::ceil(source.x + source.w) - x, std::ceil(source.y + source.h) - y};
            const auto cropped = extent(crop.w, crop.h);
            if (!encloses(backing, crop) && !accepts_partial_close_source()) {
                return fail(error, "native close snapshot does not contain the complete window");
            }
            const auto left = std::max(crop.x, backing.x), top = std::max(crop.y, backing.y);
            const auto right = std::min(crop.x + crop.w, backing.w);
            const auto bottom = std::min(crop.y + crop.h, backing.h);
            const bool fp16 = image->m_drmFormat == DRM_FORMAT_ABGR16161616F;
            if (!cropped || !(right > left && bottom > top))
                return fail(error, "close crop exceeds native shader limits");
            const auto copy_storage_bytes = image_bytes(cropped->width, cropped->height, fp16 ? 8U : 4U);
            if (!m_impl->instance.fits_ancillary(m_impl->close_copy_bytes, copy_storage_bytes))
                return fail(error, "close crop exceeds native shader storage budget");

            GLboolean feedback_active = GL_FALSE, feedback_paused = GL_FALSE;
            glGetBooleanv(GL_TRANSFORM_FEEDBACK_ACTIVE, &feedback_active);
            glGetBooleanv(GL_TRANSFORM_FEEDBACK_PAUSED, &feedback_paused);
            if (feedback_active && !feedback_paused) {
                return fail(error, "native close snapshot cannot be isolated during active transform feedback");
            }
            // CPU submission for the package's snapshot crop and blit, including
            // its GL state preservation; excludes host capture and GPU completion.
            const perf::CpuScope capture_profile{
                {perf::Domain::Window, "shader", "close-isolation"}, perf::Phase::Capture};
            const CopyBindings bindings;
            const auto source_fbo = framebuffer->getFBID();
            if (!source_fbo || glGetError() != GL_NO_ERROR) {
                return fail(error, "snapshot framebuffer unavailable for isolation");
            }
            GLuint copy = 0, copy_fbo = 0;
            glGenTextures(1, &copy);
            glGenFramebuffers(1, &copy_fbo);
            const auto copy_allocation = gpu_diagnostics::allocated("package", "window-owned-close-snapshot",
                "texture", copy, m_impl->diagnostic_seed, m_impl->diagnostic_owner);
            const auto copy_fbo_allocation = gpu_diagnostics::allocated("package", "window-owned-close-snapshot",
                "framebuffer", copy_fbo, m_impl->diagnostic_seed, m_impl->diagnostic_owner);
            glBindTexture(GL_TEXTURE_2D, copy);
            glTexStorage2D(GL_TEXTURE_2D, 1, fp16 ? GL_RGBA16F : GL_RGBA8,
                static_cast<GLsizei>(cropped->width), static_cast<GLsizei>(cropped->height));
            gpu_diagnostics::storage("package", "window-owned-close-snapshot", "texture", copy,
                copy_allocation, m_impl->diagnostic_seed, m_impl->diagnostic_owner, copy_storage_bytes, true);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy_fbo);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy, 0);
            bool success = copy && copy_fbo &&
                glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            if (success) {
                if (!encloses(backing, crop)) {
                    CopyShadow shadow;
                    const gl::CRawGlState<1, CopyShadow> clear_guard{{.viewport_width = static_cast<int>(cropped->width),
                        .viewport_height = static_cast<int>(cropped->height), .framebuffer = copy_fbo}, shadow};
                    constexpr GLfloat transparent[4]{};
                    glClearBufferfv(GL_COLOR, 0, transparent);
                }
                glBindFramebuffer(GL_READ_FRAMEBUFFER, source_fbo);
                GLint read = 0;
                glGetIntegerv(GL_READ_BUFFER, &read);
                glReadBuffer(GL_COLOR_ATTACHMENT0);
                glBlitFramebuffer(static_cast<GLint>(left), static_cast<GLint>(top),
                    static_cast<GLint>(right), static_cast<GLint>(bottom),
                    static_cast<GLint>(left - x), static_cast<GLint>(top - y),
                    static_cast<GLint>(right - x), static_cast<GLint>(bottom - y),
                    GL_COLOR_BUFFER_BIT, GL_NEAREST);
                glReadBuffer(static_cast<GLenum>(read));
            }
            success = glGetError() == GL_NO_ERROR && success;
            glDeleteFramebuffers(1, &copy_fbo);
            gpu_diagnostics::deleted("package", "window-owned-close-snapshot", "framebuffer", copy_fbo,
                copy_fbo_allocation, m_impl->diagnostic_seed, m_impl->diagnostic_owner, 0, false);
            if (!success) {
                glDeleteTextures(1, &copy);
                gpu_diagnostics::deleted("package", "window-owned-close-snapshot", "texture", copy,
                    copy_allocation, m_impl->diagnostic_seed, m_impl->diagnostic_owner,
                    copy_storage_bytes, true);
                return fail(error, "could not isolate the native close snapshot");
            }
            m_impl->close_copy = copy;
            m_impl->close_copy_bytes = copy_storage_bytes;
            m_impl->close_copy_allocation = copy_allocation;
            copy_bytes = static_cast<std::size_t>(right - left) * static_cast<std::size_t>(bottom - top) *
                (fp16 ? 8U : 4U);
            isolated = {copy, cropped->width, cropped->height, relative(source, crop)};
        }
        try {
            LOG(Log::DEBUG, "[hyprimate] shader close source copies={} copy_bytes={}",
                m_impl->close_copy ? 1 : 0, copy_bytes);
        } catch (const std::bad_alloc &) {}
        m_impl->close_image = image.get();
        m_impl->close_image_name = texture->m_texID;
        m_impl->close_backing_size = size;
        m_impl->close_box = source;
        m_impl->close_source = isolated;
        return true;
    }

    bool WindowRenderer::bind_recentered_close_source(const Box &source, const Box &paint,
        Vec2 backing_size, const Image &image, std::string &error) {
        if (!uses_window_lifecycle() || !is_usable(source) || !is_usable(paint) ||
            !std::isfinite(backing_size.x) || !std::isfinite(backing_size.y) ||
            backing_size.x <= 0 || backing_size.y <= 0 ||
            std::floor(backing_size.x) != backing_size.x || std::floor(backing_size.y) != backing_size.y ||
            backing_size.x > MAX_EDGE || backing_size.y > MAX_EDGE)
            return fail(error, "invalid isolated snapshot proof");
        const Box backing{0, 0, backing_size.x, backing_size.y};
        const double x = std::floor(source.x), y = std::floor(source.y);
        const Box crop{x, y, std::ceil(source.x + source.w) - x, std::ceil(source.y + source.h) - y};
        if (!encloses(backing, crop) || !encloses(crop, paint) || !image ||
            image->m_size.x != backing_size.x || image->m_size.y != backing_size.y)
            return fail(error, "snapshot paint is not proven inside isolated crop");
        if (!bind_close_source(source, image, error)) return false;
        m_impl->close_source.snapshot_sampling = IsolatedSnapshotSampling{
            .backing_size = {static_cast<GLint>(backing_size.x), static_cast<GLint>(backing_size.y)},
            .crop_origin = {static_cast<GLint>(x), static_cast<GLint>(y)},
            .presentation = {static_cast<float>(source.x), static_cast<float>(source.y),
                static_cast<float>(source.w), static_cast<float>(source.h)}};
        return true;
    }

    bool WindowRenderer::bind_interior_close_source(const Box &source, Vec2 backing_size,
        const Image &image, std::string &error) {
        if (!uses_window_lifecycle() || !is_usable(source) ||
            !std::isfinite(backing_size.x) || !std::isfinite(backing_size.y) ||
            backing_size.x <= 0 || backing_size.y <= 0 ||
            std::floor(backing_size.x) != backing_size.x || std::floor(backing_size.y) != backing_size.y ||
            backing_size.x > MAX_EDGE || backing_size.y > MAX_EDGE || !image ||
            image->m_size.x != backing_size.x || image->m_size.y != backing_size.y)
            return fail(error, "invalid interior snapshot source");
        const Box backing{0, 0, backing_size.x, backing_size.y};
        const double x = std::floor(source.x), y = std::floor(source.y);
        const Box crop{x, y, std::ceil(source.x + source.w) - x, std::ceil(source.y + source.h) - y};
        if (!encloses(backing, crop)) return fail(error, "snapshot crop is outside backing");
        if (!bind_close_source(source, image, error)) return false;
        m_impl->close_source.snapshot_sampling = IsolatedSnapshotSampling{
            .backing_size = {static_cast<GLint>(backing_size.x), static_cast<GLint>(backing_size.y)},
            .crop_origin = {static_cast<GLint>(x), static_cast<GLint>(y)},
            .presentation = {static_cast<float>(source.x), static_cast<float>(source.y),
                static_cast<float>(source.w), static_cast<float>(source.h)}};
        m_impl->close_interior_only = true;
        return true;
    }

    void WindowRenderer::advance(const Frame &frame) noexcept {
        m_impl->instance.advance(frame);
    }

    const HyprimateWindowObservationV1 *WindowRenderer::capture_model_observation() const noexcept {
        const auto *observation = m_impl->instance.capture_model_observation();
        return observation && observation->tick >= m_impl->minimum_pose_tick ? observation : nullptr;
    }

    bool WindowRenderer::draw(const animation::Draw<CHyprAnimationCanvas> &draw, bool closing,
        std::string &error, WindowRenderer *predecessor, const HyprimateWindowObservationV1 *capture_input,
        const Frame *capture_frame) {
        if (!draw.canvas || !draw.image || !*draw.image || !g_pHyprRenderer ||
            !m_impl->program->owner->ensure_current() || !is_usable(draw.source) ||
            !is_usable(draw.canvas_box)) {
            return fail(error, "unavailable native shader draw source or context");
        }
        auto &ctx = draw.canvas->context();
        const auto monitor = ctx.m_data.pMonitor.lock();
        if (!monitor || !monitor->resources()) return fail(error, "no compositor work buffer owner");
        const auto &input = *draw.image;
        const auto image = input->getTexture();
        if (!image || !image->m_texID || image->m_transform != HYPRUTILS_TRANSFORM_NORMAL ||
            (image->m_type != Render::TEXTURE_RGBA && image->m_type != Render::TEXTURE_RGBX) ||
            !ctx.shouldRenderContent(false)) {
            return fail(error, "unsupported framebuffer source for native shader");
        }
        const auto &mapped_shape = draw.canvas->mapped_blur_shape();
        const bool mapped_pair = draw.canvas->mapped_blur_requested();
        if (draw.canvas->blur_mask()) return fail(error, "native adapter cannot accept a posed pair");
        const auto &lifecycle = m_impl->program->program.package().window_lifecycle;
        const auto worker_version = lifecycle ? lifecycle->worker_version.value_or(0) : 0;
        const bool profile = uses_window_lifecycle();
        const bool live = draw.real_pass && !draw.canvas->captures_pixels();
        const bool physical_owner = live && draw.canvas->pass() == animation::PassKind::Live;
        const bool bridge = predecessor != nullptr;
        const bool capture = capture_input && capture_frame && !bridge && lifecycle &&
            lifecycle->capture_projection && !lifecycle->worker_version &&
            draw.canvas->pass() == animation::PassKind::WorkspaceSource;
        if ((capture_input || capture_frame) && !capture)
            return fail(error, "invalid isolated capture projection");
        // A package that declares no blur mask has the alpha of its color raster as coverage.
        const bool alpha_coverage = mapped_pair && !m_impl->program->program.package().blur_mask;
        // A plain package pairs only mapped presentation; its Close has no retained posed shape.
        if (mapped_pair && (!physical_owner || bridge || capture ||
                (lifecycle ? (closing ? lifecycle->close_blur.value_or(WindowCloseBlur::Posed) != WindowCloseBlur::Posed :
                    !lifecycle->maps_blur() ||
                    lifecycle->blur_source.value_or(WindowBlurSource::Shape) != WindowBlurSource::Shape) :
                    closing)))
            return fail(error, "window blur requires a physical shape owner");
        if (mapped_pair && closing && m_impl->close_source.snapshot_sampling)
            return fail(error, "posed Close requires an isolated fixed source");
        struct CaptureGuard {
            Instance &instance;
            bool staged = false;
            ~CaptureGuard() { if (staged) instance.discard_capture(); }
        } capture_guard{m_impl->instance};
        if (bridge && (!closing || !draw.close_bridge_serial || !physical_owner ||
                draw.includes_desktop_pixels || draw.scale != 1 || m_impl->close_source.snapshot_sampling ||
                !same_box(draw.source, m_impl->close_box) || !predecessor->bridge_eligible() ||
                std::floor(draw.source.w) != draw.source.w || std::floor(draw.source.h) != draw.source.h))
            return fail(error, "invalid retired window bridge presentation");
        const WindowPose *pose = nullptr;
        bool staged = false;
        WindowDrawMode mode = WindowDrawMode::Replay;
        const bool normalized = bridge ? predecessor->uses_normalized_worker() : uses_normalized_worker();
        if (normalized && !physical_owner)
            return fail(error, "normalized worker permits only the physical owner");
        if (normalized && !bridge && (m_impl->worker_source_tick == 0 ||
                !same_box(draw.source, m_impl->worker_source)))
            return fail(error, "normalized worker source differs from authorized placement");
        if (profile) {
            if (draw.includes_desktop_pixels)
                return fail(error, "window lifecycle source is not isolated");
            if (physical_owner && (!std::isfinite(draw.scale) || draw.scale != m_impl->initial_scale))
                return fail(error, "window lifecycle owner scale changed");
            if (physical_owner) {
                pose = bridge ? predecessor->retired_window_pose(draw.close_bridge_serial) :
                    window_pose(WindowPoseSelection::Staged);
                staged = !bridge && pose != nullptr;
                if (staged || !uses_window_worker() || normalized) mode = WindowDrawMode::Owner;
            }
            if (!pose && !bridge && !capture) pose = window_pose(WindowPoseSelection::Committed);
            if (!pose && !capture) return fail(error, "no authorized window lifecycle pose");
        }
        const Render::GL::CFramebufferBindingGuard bindings{g_pHyprRenderer->glBackend()};
        const auto state = ctx.saveDrawState();

        Source source;
        if (closing) {
            if (input.get() != m_impl->close_image || image->m_texID != m_impl->close_image_name ||
                (profile && (!m_impl->close_backing_size ||
                    image->m_size.x != m_impl->close_backing_size->width ||
                    image->m_size.y != m_impl->close_backing_size->height || input->m_size != image->m_size)) ||
                (!m_impl->close_source.snapshot_sampling && !same_box(draw.source, m_impl->close_box) &&
                    !(requests_retained_close_recenter() && draw.source.w == m_impl->close_box.w &&
                        draw.source.h == m_impl->close_box.h))) {
                return fail(error, "native close snapshot identity or placement changed");
            }
            source = m_impl->close_source;
            if (profile && source.snapshot_sampling) {
                auto &sampling = *source.snapshot_sampling;
                sampling.presentation = {static_cast<float>(draw.source.x), static_cast<float>(draw.source.y),
                    static_cast<float>(draw.source.w), static_cast<float>(draw.source.h)};
                if (m_impl->close_interior_only) {
                    const auto inside = [&](unsigned axis, unsigned size) {
                        const double first = sampling.presentation[axis];
                        const double last = first + sampling.presentation[axis + 2];
                        const double backing_end = sampling.backing_size[axis] - 1;
                        const double low = std::floor(std::clamp(first - 0.5, 0.0, backing_end));
                        const double high = std::min(backing_end,
                            std::floor(std::clamp(last - 0.5, 0.0, backing_end)) + 1);
                        return low >= sampling.crop_origin[axis] &&
                            high < double(sampling.crop_origin[axis]) + size;
                    };
                    if (!inside(0, source.width) || !inside(1, source.height))
                        return fail(error, "recentered snapshot would sample unproven exterior pixels");
                }
            }
        } else {
            // The mapped window transformer supplies Hyprland's clear + window-only
            // raster lease. Its rounded padding is transparent, not adjacent content.
            const Box backing{draw.image_origin.x, draw.image_origin.y, image->m_size.x, image->m_size.y};
            const auto size = extent(backing.w, backing.h);
            if (!size || !encloses(backing, draw.source) || !gl_framebuffer(input) ||
                input->m_size != image->m_size || draw.image_size.x != backing.w || draw.image_size.y != backing.h) {
                return fail(error, "incompatible mapped window raster extent");
            }
            source = {image->m_texID, size->width, size->height, relative(draw.source, backing)};
            if (mapped_worker_isolated_sampling(profile, worker_version, false)) {
                source.snapshot_sampling = IsolatedSnapshotSampling{
                    .backing_size = {static_cast<GLint>(size->width), static_cast<GLint>(size->height)},
                    .crop_origin = {0, 0},
                    .presentation = {static_cast<float>(draw.source.x - backing.x),
                        static_cast<float>(draw.source.y - backing.y),
                        static_cast<float>(draw.source.w), static_cast<float>(draw.source.h)}};
            }
        }
        const auto &package = m_impl->program->program.package();
        const bool continuation_original = std::any_of(package.continuations.begin(), package.continuations.end(),
            [](const auto &declaration) { return declaration.wallpaper == ContinuationWallpaper::Original; });
        const auto &request = package.environment;
        if (!bridge && !continuation_original && request.used() && draw.canvas->captures_pixels())
            return fail(error, "environment-aware window presentation is not available in a workspace capture");
        if (capture) {
            capture_guard.staged = true;
            if (!m_impl->instance.project_capture(*capture_input, *capture_frame, error)) return false;
            pose = m_impl->instance.capture_pose();
            if (!pose) return fail(error, "no isolated capture pose");
        }
        Box pose_source = draw.source;
        const bool worker_motion = profile && !closing && !normalized && uses_window_worker() &&
            (pose->frame.event == Event::Move || pose->frame.event == Event::Resize);
        if (worker_motion) {
            // The pose and its vertices use the receipt's capture extent; the
            // current isolated image is sampled over its complete normalized UV.
            if (pose->frame.event == Event::Resize) {
                pose_source.x += (pose->frame.window_capture[0] - m_impl->worker_capture_x) * draw.scale;
                pose_source.y += (pose->frame.window_capture[1] - m_impl->worker_capture_y) * draw.scale;
            }
            pose_source.w = pose->frame.width * draw.scale;
            pose_source.h = pose->frame.height * draw.scale;
        } else if (profile && !closing && !staged && !normalized && !capture) {
            pose_source.w = pose->frame.width * draw.scale;
            pose_source.h = pose->frame.height * draw.scale;
            const Box backing{draw.image_origin.x, draw.image_origin.y, image->m_size.x, image->m_size.y};
            if (!encloses(backing, pose_source))
                return fail(error, "replay source does not contain committed capture");
            source.uv = relative(pose_source, backing);
        } else if (profile && !closing && !normalized && !capture &&
            (std::abs(draw.source.w - pose->frame.width * draw.scale) > 1.0 ||
             std::abs(draw.source.h - pose->frame.height * draw.scale) > 1.0)) {
            return fail(error, "window lifecycle capture changed after projection");
        }
        const auto &canvas = draw.canvas_box;
        const auto output_size = extent(canvas.w, canvas.h);
        if (!output_size) return fail(error, "shader output dimensions exceed limits");
        auto domain = relative(canvas, pose_source);
        std::optional<Clip> viewport;
        if (bridge || canonical_receipt_viewport(profile, closing, worker_version)) {
            // A selected pose keeps the same raster domain across mapped and
            // v3 worker Close even when their backing canvases differ.
            const auto &bounds = pose->pose.bounds;
            const auto selected_bounds = normalized ?
                Box{pose_source.w * (0.5 + bounds[0]) - 4, pose_source.h * (0.5 + bounds[1]) - 4,
                    std::max(1.0, pose_source.w * bounds[2]) + 8,
                    std::max(1.0, pose_source.h * bounds[3]) + 8} :
                Box{bounds[0] * draw.scale, bounds[1] * draw.scale,
                    bounds[2] * draw.scale, bounds[3] * draw.scale};
            CBox box{pose_source.x + selected_bounds.x, pose_source.y + selected_bounds.y,
                selected_bounds.w, selected_bounds.h};
            const auto snapped = Render::pixelBoxForLogical(box.expand(1.0), 1.0);
            const Box receipt{snapped.x, snapped.y, snapped.w, snapped.h};
            const auto raster = extent(receipt.w, receipt.h);
            // The composited work texture is top-first (GL row zero is displayed at the top).
            const double x = receipt.x - canvas.x, y = receipt.y - canvas.y;
            const auto coord = [](double value) {
                return value >= std::numeric_limits<GLint>::min() && value <= std::numeric_limits<GLint>::max();
            };
            if (!raster || !coord(x) || !coord(y))
                return fail(error, "window receipt viewport exceeds limits");
            domain = relative(receipt, pose_source);
            viewport = Clip{static_cast<GLint>(x), static_cast<GLint>(y),
                static_cast<GLsizei>(raster->width), static_cast<GLsizei>(raster->height)};
        }
        WindowEnvironment environment;
        if (!bridge && !continuation_original && request.used()) {
            environment = window_environment(ctx, request,
                {float(draw.source.x), float(draw.source.y), float(draw.source.w), float(draw.source.h)});
            source.environment = environment.inputs;
        }
        const auto emit = [&] {
            if (!bridge && !continuation_original && live && request.emit) {
                emit_environment(ctx, request, draw.window, m_impl->instance.exported_texture(*request.emit));
            }
        };
        if (!profile && closing && live && draw.alpha == 1.F && draw.canvas->direct_allowed() &&
            m_impl->program->program.can_composite_direct()) {
            ClipList clips;
            bool submitted = false;
            if (auto target = direct_target(ctx, input, draw.canvas_box, *output_size,
                    domain, clips, submitted)) {
                target->physical_placement = PhysicalPlacement{
                    {float(canvas.x - target->origin_x), float(canvas.y - target->origin_y)},
                    {float(pose_source.x), float(pose_source.y), float(pose_source.w), float(pose_source.h)}};
                target->window_rounding = draw.window_rounding;
                target->window_rounding_power = draw.window_rounding_power;
                const bool drawn = m_impl->instance.render(source, *target, true, error);
                if (!drawn && !submitted) return false;
                if (!drawn) LOG(Log::WARN, "[hyprimate] direct close submission failed: {}", error);
                draw.canvas->direct_presented();
                if (drawn) emit();
                if (!m_impl->direct_reported && live && !target->clips.empty()) {
                    m_impl->direct_reported = true;
                    LOG(Log::DEBUG, "[hyprimate] shader close final=direct width={} height={}",
                        target->width, target->height);
                }
                return true;
            }
        }
        const auto format = input->m_drmFormat;
        const bool wide_input = format == DRM_FORMAT_ABGR16161616F || format == DRM_FORMAT_XBGR16161616F ||
            format == DRM_FORMAT_ARGB16161616F || format == DRM_FORMAT_XRGB16161616F ||
            format == DRM_FORMAT_ABGR16161616 || format == DRM_FORMAT_XBGR16161616 ||
            format == DRM_FORMAT_ARGB16161616 || format == DRM_FORMAT_XRGB16161616;
        const unsigned bytes_per_pixel = wide_input ? 8U : 4U;
        const auto target_bytes = image_bytes(output_size->width, output_size->height, bytes_per_pixel);
        Image matte_layer;
        std::optional<Target> matte_target;
        std::optional<Source> shape_source;
        if (mapped_pair && !extent(source.width, source.height))
            return fail(error, "mapped blur source dimensions exceed limits");
        const auto matte_estimate = mapped_pair ? target_bytes +
            image_bytes(source.width, source.height, bytes_per_pixel) : 0;
        const auto ancillary = m_impl->close_copy_bytes + target_bytes + matte_estimate;
        if (profile ? !m_impl->instance.fits_window_output(
                          output_size->width, output_size->height, ancillary) :
                      !m_impl->instance.fits_ancillary(ancillary))
            return fail(error, "window output and simulation exceed the shader storage budget");
        if (mapped_pair) {
            const auto close_crop = closing ? std::optional{CBox{
                std::floor(m_impl->close_box.x), std::floor(m_impl->close_box.y),
                double(source.width), double(source.height)}} : std::nullopt;
            if (!draw.canvas->prepare_mapped_blur(close_crop))
                return fail(error, "native window blur shape allocation failed");
            const Vector2D size{static_cast<double>(output_size->width), static_cast<double>(output_size->height)};
            matte_layer = gl::get_work_buffer(ctx, size);
            matte_target = private_target(matte_layer, *output_size, domain, true);
            const auto shape_texture = mapped_shape->getTexture();
            if (!matte_target || !shape_texture || !shape_texture->m_texID ||
                    mapped_shape == input || mapped_shape == ctx.m_data.currentFB ||
                    shape_texture->m_size.x != source.width || shape_texture->m_size.y != source.height ||
                    matte_layer == input || matte_layer == ctx.m_data.currentFB ||
                    matte_target->texture == source.texture || matte_target->texture == shape_texture->m_texID)
                return fail(error, "invalid mapped blur matte or shape backing");
            shape_source = Source{.texture = shape_texture->m_texID,
                .width = source.width, .height = source.height, .uv = source.uv,
                .snapshot_sampling = source.snapshot_sampling};
        }
        const Vector2D size{static_cast<double>(output_size->width), static_cast<double>(output_size->height)};
        Image layer;
        if (closing) {
            const auto resources = monitor->resources();
            if (resources) {
                const gl::FramebufferAllocationState allocation;
                layer = resources->getUnusedWorkBuffer(input->m_drmFormat, image->m_imageDescription, size);
                if (ctx.sceneResources()) layer = ctx.sceneResources()->prepareWorkBuffer(std::move(layer));
            }
        } else {
            layer = gl::get_work_buffer(ctx, size);
        }
        auto target = private_target(layer, *output_size, domain);
        if (!target || layer == input || layer == ctx.m_data.currentFB) {
            return fail(error, "no independent compositor work framebuffer for shader output");
        }
        const auto current = ctx.m_data.currentFB ? ctx.m_data.currentFB->getTexture() : nullptr;
        if (current && current->m_texID == target->texture) {
            return fail(error, "shader work buffer aliases the scene attachment");
        }
        target->final_viewport = viewport;
        target->physical_placement = PhysicalPlacement{{float(canvas.x), float(canvas.y)},
            {float(pose_source.x), float(pose_source.y), float(pose_source.w), float(pose_source.h)}};
        target->window_rounding = draw.window_rounding;
        target->window_rounding_power = draw.window_rounding_power;
        if (mapped_pair) {
            if (mapped_shape == layer || matte_layer == layer || matte_target->texture == target->texture ||
                    matte_target->framebuffer == target->framebuffer)
                return fail(error, "mapped blur matte aliases the color output");
            matte_target->final_viewport = viewport;
            matte_target->physical_placement = target->physical_placement;
        }
        if (profile) {
            std::uint64_t scene_bytes = 0;
            const SBubbleWallpaper *stock_scene = nullptr;
            if (!bridge && !closing && physical_owner && draw.scale == 1 && draw.output_transform == 0) {
                if (auto *provider = draw.canvas->lower_scene_provider()) {
                    if (const auto crop = provider->lower_scene(ctx, draw.canvas->lower_scene_owner(), pose_source, layer)) {
                        source.lower_scene = crop->texture;
                        source.lower_scene_uv = relative(pose_source, crop->physical);
                        scene_bytes = crop->bytes;
                    }
                }
                if (!source.lower_scene && package.requests_live_lower_scene(pose->frame.event) && draw.backdrop &&
                    *draw.backdrop && !CHyprAnimationCanvas::exports_output(ctx) &&
                    stock_bubble_wallpaper_valid(**draw.backdrop, ctx, draw.frame)) {
                    const auto &crop = **draw.backdrop;
                    const auto texture = crop.framebuffer->getTexture();
                    if (texture && texture->m_texID && texture->m_texID != source.texture &&
                        texture->m_texID != target->texture && same_encoding(crop.framebuffer, layer) &&
                        encloses(crop.stock_crop, pose_source)) {
                        source.lower_scene = texture->m_texID;
                        source.lower_scene_uv = relative(pose_source, crop.stock_crop);
                        stock_scene = &crop;
                    }
                }
            }
            // The mapped work buffer can have a different encoding from the
            // captured source. Charge its actual retained color allocation.
            const auto allocation_bytes = [](const Image &image) {
                const auto texture = image->getTexture();
                const auto format = image->m_drmFormat;
                const bool allocation_wide = format == DRM_FORMAT_ABGR16161616F || format == DRM_FORMAT_XBGR16161616F ||
                    format == DRM_FORMAT_ARGB16161616F || format == DRM_FORMAT_XRGB16161616F ||
                    format == DRM_FORMAT_ABGR16161616 || format == DRM_FORMAT_XBGR16161616 ||
                    format == DRM_FORMAT_ARGB16161616 || format == DRM_FORMAT_XRGB16161616;
                return image_bytes(texture->m_size.x, texture->m_size.y, allocation_wide ? 8U : 4U);
            };
            if (stock_scene) scene_bytes = allocation_bytes(stock_scene->framebuffer);
            const auto matte_bytes = mapped_pair ? allocation_bytes(matte_layer) + allocation_bytes(mapped_shape) : 0;
            const auto actual_ancillary = m_impl->close_copy_bytes + scene_bytes +
                allocation_bytes(layer) + matte_bytes;
            if (!m_impl->instance.fits_window_output(output_size->width, output_size->height, actual_ancillary))
                return fail(error, "window work buffer and depth exceed the shader storage budget");
            if (bridge && !predecessor->m_impl->instance.fits_window_output(
                    output_size->width, output_size->height, actual_ancillary))
                return fail(error, "retired window output exceeds shader storage budget");
            target->window_scratch = WindowScratch{output_size->width, output_size->height, actual_ancillary};
            if (pose->pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT) {
                const auto &clip = pose->pose.clip;
                const auto left = std::clamp(std::floor(pose_source.x + clip[0] * draw.scale - canvas.x),
                    0.0, double(target->width));
                const auto top = std::clamp(std::floor(pose_source.y + clip[1] * draw.scale - canvas.y),
                    0.0, double(target->height));
                const auto right = std::clamp(std::ceil(pose_source.x + (clip[0] + clip[2]) * draw.scale - canvas.x),
                    left, double(target->width));
                const auto bottom = std::clamp(std::ceil(pose_source.y + (clip[1] + clip[3]) * draw.scale - canvas.y),
                    top, double(target->height));
                if (!viewport && !(right > left && bottom > top))
                    return fail(error, "window pose clip misses target");
                // Target row zero is the top for mapped and closing output alike.
                target->private_clip = Clip{static_cast<GLint>(left), static_cast<GLint>(top),
                    static_cast<GLsizei>(right - left), static_cast<GLsizei>(bottom - top)};
            }
            const auto receipt_tick = normalized ? m_impl->worker_source_tick : pose->tick;
            if (!bridge && !closing && physical_owner && uses_window_worker())
                m_impl->instance.note_owner_frame(draw.monitor, draw.frame);
            WindowMatteTarget matte_request{};
            if (mapped_pair && !alpha_coverage)
                matte_request = {matte_target->framebuffer, matte_target->texture, &*shape_source};
            if (bridge) {
                if (!predecessor->m_impl->instance.render_retired_window(source, *target,
                        draw.close_bridge_serial, static_cast<unsigned>(draw.source.w),
                        static_cast<unsigned>(draw.source.h), error)) return false;
            } else if (capture) {
                if (!m_impl->instance.render_capture(source, *target, error)) return false;
                capture_guard.staged = false;
            } else {
                if (!m_impl->instance.render_window_pair(source, *target, mode, receipt_tick,
                        mapped_pair && !alpha_coverage ? &matte_request : nullptr, error)) return false;
                if (alpha_coverage && !m_impl->draw_alpha_matte(
                        target->texture, matte_target->framebuffer, *output_size, error)) return false;
                if (mapped_pair) {
                    draw.canvas->matte_layer() = std::move(matte_layer);
                    draw.canvas->paired_event() = static_cast<unsigned>(pose->frame.event);
                    draw.canvas->paired_tick() = receipt_tick;
                }
            }
#ifdef HYPRIMATE_DIAGNOSTICS
            if (!bridge && smoke_evidence::enabled() && smoke_evidence::current && physical_owner &&
                !uses_window_worker()) {
                smoke_evidence::raster({.renderer = this, .window = draw.window,
                    .monitor = draw.monitor, .model_frame = draw.frame, .tick = receipt_tick,
                    .acquisition = pose->frame.seed,
                    .event = static_cast<unsigned>(pose->frame.event), .source = draw.source,
                    .bounds = draw.output, .valid = true});
            }
#endif
            if (!bridge && !closing && physical_owner && staged && pose->frame.event == Event::Open &&
                uses_window_worker())
                LOG(Log::DEBUG, "[hyprimate] shader worker open pose serial={} tick={} capture={}x{}",
                    m_impl->instance.window_worker_serial(false), receipt_tick,
                    static_cast<int>(pose->frame.width), static_cast<int>(pose->frame.height));
            if (!bridge && normalized && std::getenv("HYPRIMATE_CLOTH_RESIZE_TRACE"))
                LOG(Log::INFO, "[hyprimate] cloth resize raster tick={} serial={} receipt={}x{} source={},{},{},{}",
                    receipt_tick, m_impl->instance.window_worker_serial(false), pose->frame.width, pose->frame.height,
                    draw.source.x, draw.source.y, draw.source.w, draw.source.h);
        } else {
            if (!m_impl->instance.render(source, *target, live, error)) return false;
            if (alpha_coverage) {
                if (!m_impl->draw_alpha_matte(target->texture, matte_target->framebuffer, *output_size, error))
                    return false;
                draw.canvas->matte_layer() = std::move(matte_layer);
                draw.canvas->paired_event() = static_cast<unsigned>(closing ? Event::Close : Event::Open);
                draw.canvas->paired_tick() = draw.frame;
            } else if (mapped_pair) {
                // Replay the same pass over the host's rounded shape with hypr_blur_mask set.
                // It reads the state just committed and never advances the simulation again.
                auto mask_source = source;
                mask_source.lower_scene = 0;
                mask_source.texture = shape_source->texture;
                mask_source.snapshot_sampling = shape_source->snapshot_sampling;
                auto mask = *target;
                mask.framebuffer = matte_target->framebuffer;
                mask.texture = matte_target->texture;
                mask.blur_mask = true;
                mask.submitted = nullptr;
                if (!m_impl->instance.render(mask_source, mask, false, error)) return false;
                draw.canvas->matte_layer() = std::move(matte_layer);
                draw.canvas->paired_event() = static_cast<unsigned>(closing ? Event::Close : Event::Open);
                draw.canvas->paired_tick() = draw.frame;
            }
        }
        emit();
        draw.canvas->layer() = std::move(layer);
        return true;
    }

}  // namespace hyprimate::shader
