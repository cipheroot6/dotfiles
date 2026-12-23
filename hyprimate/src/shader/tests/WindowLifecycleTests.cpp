// Raw GLES transaction proof for the opt-in window-lifecycle WASM profile.
#include "shader/GlesRuntime.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "wasm/WindowWorker.hpp"
#include "shader/hyprland/WindowReceiptViewport.hpp"

#include <EGL/egl.h>
#include <GLES2/gl2ext.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
#include <cstdlib>
#include <unistd.h>
#endif

#include "../../../examples/shaders/hyprimate_window_v1.h"
#include "Check.hpp"
#include "GlHarness.hpp"
namespace {
    // The lifecycle executable links the same test-only lane hook as the pool
    // tests, so queue saturation never depends on guest speed.
    std::atomic<int> worker_lane_gate{};
}

void hyprimate_worker_after_status_load() {
    int armed = 1;
    if (!worker_lane_gate.compare_exchange_strong(armed, 2, std::memory_order_acq_rel)) return;
    worker_lane_gate.notify_all();
    worker_lane_gate.wait(2, std::memory_order_acquire);
}


namespace upload_probe {
    unsigned calls = 0;
    unsigned armed_calls = 0;
    std::uint64_t bytes = 0;
    bool fail_second = false;
}

extern "C" void GL_APIENTRY __real_glBufferSubData(GLenum target, GLintptr offset,
    GLsizeiptr size, const void *data);
extern "C" void GL_APIENTRY __wrap_glBufferSubData(GLenum target, GLintptr offset,
    GLsizeiptr size, const void *data) {
    ++upload_probe::calls;
    if (upload_probe::fail_second && ++upload_probe::armed_calls == 2) {
        upload_probe::fail_second = false;
        // Let the real driver set GL_INVALID_VALUE without changing the second buffer.
        __real_glBufferSubData(target, offset, GLsizeiptr{-1}, data);
        return;
    }
    if (size > 0) upload_probe::bytes += static_cast<std::uint64_t>(size);
    __real_glBufferSubData(target, offset, size, data);
}
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
namespace finish_probe {
    bool active = false;
    unsigned calls = 0;
}
extern "C" void GL_APIENTRY __real_glFinish();
extern "C" void GL_APIENTRY __wrap_glFinish() {
    if (finish_probe::active) ++finish_probe::calls;
    __real_glFinish();
}
#else
extern "C" void GL_APIENTRY __real_glFinish();
extern "C" void GL_APIENTRY __wrap_glFinish() { __real_glFinish(); }
#endif

namespace draw_probe {
    bool fail_next = false;
    bool fail_next_elements = false;
    unsigned indexed_calls = 0;
    GLint fail_on_framebuffer = 0;
    bool capture_framebuffer = false;
    GLint framebuffer = 0;
}

extern "C" void GL_APIENTRY __real_glDrawArrays(GLenum mode, GLint first, GLsizei count);
extern "C" void GL_APIENTRY __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    if (std::exchange(draw_probe::capture_framebuffer, false))
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_probe::framebuffer);
    bool fail = std::exchange(draw_probe::fail_next, false);
    if (draw_probe::fail_on_framebuffer) {
        GLint current = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &current);
        if (current == draw_probe::fail_on_framebuffer) {
            draw_probe::fail_on_framebuffer = 0;
            fail = true;
        }
    }
    if (fail) {
        // Ask the real driver to reject the selected private raster submission.
        __real_glDrawArrays(mode, first, -1);
        return;
    }
    __real_glDrawArrays(mode, first, count);
}
extern "C" void GL_APIENTRY __real_glDrawElements(GLenum mode, GLsizei count, GLenum type,
    const void *indices);
extern "C" void GL_APIENTRY __wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type,
    const void *indices) {
    ++draw_probe::indexed_calls;
    if (std::exchange(draw_probe::fail_next_elements, false)) {
        // Reject the first indexed raster submission through the real GLES driver.
        __real_glDrawElements(mode, -1, type, indices);
        return;
    }
    __real_glDrawElements(mode, count, type, indices);
}

namespace texture_probe {
    bool fail_next = false;
    GLint rejected_name = 0;
    bool record = false;
    GLuint first_name = 0;
    unsigned calls = 0;
}

extern "C" void GL_APIENTRY __real_glTexStorage2D(GLenum target, GLsizei levels,
    GLenum format, GLsizei width, GLsizei height);
extern "C" void GL_APIENTRY __wrap_glTexStorage2D(GLenum target, GLsizei levels,
    GLenum format, GLsizei width, GLsizei height) {
    ++texture_probe::calls;
    if (texture_probe::record && !texture_probe::first_name) {
        GLint name = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &name);
        texture_probe::first_name = static_cast<GLuint>(name);
    }
    if (std::exchange(texture_probe::fail_next, false)) {
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture_probe::rejected_name);
        __real_glTexStorage2D(target, levels, format, -1, height);
        return;
    }
    __real_glTexStorage2D(target, levels, format, width, height);
}

namespace renderbuffer_probe {
    bool fail_next = false;
    unsigned calls = 0;
    bool fail_restore = false, restore_pending = false;
}
extern "C" void GL_APIENTRY __real_glRenderbufferStorage(
    GLenum target, GLenum format, GLsizei width, GLsizei height);
extern "C" void GL_APIENTRY __wrap_glRenderbufferStorage(
    GLenum target, GLenum format, GLsizei width, GLsizei height) {
    ++renderbuffer_probe::calls;
    if (std::exchange(renderbuffer_probe::fail_restore, false))
        renderbuffer_probe::restore_pending = true;
    if (std::exchange(renderbuffer_probe::fail_next, false)) {
        __real_glRenderbufferStorage(target, format, -1, height);
        return;
    }
    __real_glRenderbufferStorage(target, format, width, height);
}

namespace framebuffer_probe {
    unsigned fail_on_call = 0;
}
extern "C" GLenum GL_APIENTRY __real_glCheckFramebufferStatus(GLenum target);
extern "C" GLenum GL_APIENTRY __wrap_glCheckFramebufferStatus(GLenum target) {
    if (framebuffer_probe::fail_on_call && --framebuffer_probe::fail_on_call == 0)
        return GL_FRAMEBUFFER_UNSUPPORTED;
    return __real_glCheckFramebufferStatus(target);
}
extern "C" void GL_APIENTRY __real_glBindRenderbuffer(GLenum target, GLuint name);
extern "C" void GL_APIENTRY __wrap_glBindRenderbuffer(GLenum target, GLuint name) {
    __real_glBindRenderbuffer(target, name);
    if (std::exchange(renderbuffer_probe::restore_pending, false))
        __real_glBindRenderbuffer(GL_TEXTURE_2D, name);
}
namespace compute_probe {
    using Dispatch = void (GL_APIENTRYP)(GLuint, GLuint, GLuint);
    bool fail_next_dispatch = false;
    unsigned dispatches = 0;

    void GL_APIENTRY dispatch_compute(GLuint x, GLuint y, GLuint z) {
        static const auto real = reinterpret_cast<Dispatch>(eglGetProcAddress("glDispatchCompute"));
        ++dispatches;
        if (std::exchange(fail_next_dispatch, false))
            real(std::numeric_limits<GLuint>::max(), y, z);
        else
            real(x, y, z);
    }

    hyprimate::compute::GlResolver::Proc resolve(const char *name, void *) noexcept {
        if (std::string_view{name} == "glDispatchCompute")
            return reinterpret_cast<hyprimate::compute::GlResolver::Proc>(&dispatch_compute);
        return reinterpret_cast<hyprimate::compute::GlResolver::Proc>(eglGetProcAddress(name));
    }

    bool current(void *owner) noexcept {
        return owner && eglGetCurrentContext() == *static_cast<EGLContext *>(owner);
    }
}


namespace {
    using namespace hyprimate::shader;
    using Pixel = std::array<std::uint8_t, 4>;
    constexpr Pixel OLD_PIXEL{31, 63, 95, 255};
    constexpr std::uint64_t ACQUISITION_SEED = 0x123456789abcdef0ULL;
    constexpr std::uint64_t EVENT_SEED = 0x0fedcba987654321ULL;
    constexpr std::uint64_t INDEXED_U16_SEED = 0x6a09e667f3bcc909ULL;
    constexpr std::uint64_t INDEXED_U32_SEED = 0xbb67ae8584caa73bULL;

    bool pixel_is(Pixel actual, Pixel expected, const char *what) {
        for (std::size_t i = 0; i < actual.size(); ++i) {
            if (std::abs(static_cast<int>(actual[i]) - static_cast<int>(expected[i])) > 3) {
                std::fprintf(stderr,
                    "%s pixel was (%u,%u,%u,%u), expected (%u,%u,%u,%u)\n", what,
                    unsigned(actual[0]), unsigned(actual[1]), unsigned(actual[2]), unsigned(actual[3]),
                    unsigned(expected[0]), unsigned(expected[1]), unsigned(expected[2]), unsigned(expected[3]));
                return false;
            }
        }
        return true;
    }

    struct TargetImage {
        Target target{};
        bool valid = false;

        TargetImage(unsigned width, unsigned height, GLenum format = GL_RGBA8) {
            glGenTextures(1, &target.texture);
            glBindTexture(GL_TEXTURE_2D, target.texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, format, static_cast<GLsizei>(width),
                static_cast<GLsizei>(height));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glGenFramebuffers(1, &target.framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                target.texture, 0);
            target.width = width;
            target.height = height;
            target.clear_before_render = true;
            valid = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        ~TargetImage() {
            glDeleteFramebuffers(1, &target.framebuffer);
            glDeleteTextures(1, &target.texture);
        }
        void fill(Pixel value) const {
            GLint previous = 0;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
            glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
            glClearColor(value[0] / 255.F, value[1] / 255.F, value[2] / 255.F,
                value[3] / 255.F);
            glClear(GL_COLOR_BUFFER_BIT);
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous));
        }
        Pixel pixel(int x, int y) const {
            GLint previous = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, target.framebuffer);
            Pixel result{};
            glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previous));
            return result;
        }
    };

    struct SourceImage {
        Source source{};
        SourceImage() {
            glGenTextures(1, &source.texture);
            glBindTexture(GL_TEXTURE_2D, source.texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
            constexpr Pixel WHITE{255, 255, 255, 255};
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                WHITE.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            source.width = source.height = 1;
        }
        void set(Pixel value) const {
            glBindTexture(GL_TEXTURE_2D, source.texture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                value.data());
        }
        ~SourceImage() { glDeleteTextures(1, &source.texture); }
    };

    Value scalar(float number) {
        Value value;
        value.type = ValueType::Float;
        value.numbers[0] = number;
        return value;
    }
    Value tint(float red, float green, float blue) {
        Value value;
        value.type = ValueType::Vec4;
        value.numbers = {red, green, blue, 1.F};
        return value;
    }
    Values bank(float red, float green, float blue) {
        return {tint(red, green, blue), scalar(1.F)};
    }

    Package make_package(std::string wasm) {
        Package package;
        package.version = 2;
        package.wasm = std::move(wasm);
        package.events = {Event::Open, Event::Move, Event::Close};
        package.window_lifecycle.emplace();
        Parameter tint_parameter;
        tint_parameter.name = "tint";
        tint_parameter.initial = tint(1.F, 0.F, 0.F);
        tint_parameter.minimum = 0.0;
        tint_parameter.maximum = 1.0;
        Parameter phase_parameter;
        phase_parameter.name = "phase";
        phase_parameter.initial = scalar(1.F);
        phase_parameter.minimum = 0.0;
        phase_parameter.maximum = 1.0;
        package.parameters = {tint_parameter, phase_parameter};
        package.buffers = {
            Buffer{.name = "positions", .bytes = 12 * sizeof(float), .initial = {}},
            Buffer{.name = "colors", .bytes = 24 * sizeof(float), .initial = {}},
        };
        Mesh mesh;
        mesh.name = "quad";
        mesh.count = 6;
        mesh.attributes = {
            Attribute{.location = 0, .components = 2, .stride = 2 * sizeof(float),
                .offset = 0, .divisor = 0, .buffer = {ResourceKind::Buffer, 0, Side::Single}},
            Attribute{.location = 1, .components = 4, .stride = 4 * sizeof(float),
                .offset = 0, .divisor = 0, .buffer = {ResourceKind::Buffer, 1, Side::Single}},
        };
        package.meshes.push_back(std::move(mesh));

        Pass initialize;
        initialize.name = "begin";
        initialize.phase = Phase::Initialize;
        initialize.cpu = "begin";
        initialize.clear = false;
        Pass observe;
        observe.name = "observe";
        observe.phase = Phase::Update;
        observe.cpu = "observe";
        observe.clear = false;
        Pass project;
        project.name = "project";
        project.phase = Phase::Update;
        project.cpu = "project";
        project.clear = false;
        project.cpu_parameters = {1};
        project.outputs = {
            Ref{ResourceKind::Buffer, 0, Side::Single},
            Ref{ResourceKind::Buffer, 1, Side::Single},
        };
        Pass render;
        render.name = "render";
        render.vertex = R"(
            layout(location = 0) in highp vec2 position;
            layout(location = 1) in highp vec4 vertex_color;
            out highp vec2 hypr_uv;
            out highp vec4 vertex_tint;
            void main() {
                gl_Position = vec4(position, 0.0, 1.0);
                hypr_uv = position * 0.5 + 0.5;
                vertex_tint = vertex_color;
            }
        )";
        render.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() { color = vertex_tint * tint * phase; }
        )";
        render.mesh = 0;
        render.outputs = {Ref{ResourceKind::Output, 0, Side::Single}};
        render.clear = true;
        package.passes = {initialize, observe, project, render};
        return package;

    }

    HyprimateWindowObservationV1 observation(std::uint64_t tick, Event event,
        std::uint64_t acquisition_seed = ACQUISITION_SEED, std::uint64_t event_seed = EVENT_SEED,
        unsigned width = 32, unsigned height = 32) {
        HyprimateWindowObservationV1 value{};
        value.tick = tick;
        value.acquisition_seed = acquisition_seed;
        value.event_seed = event_seed;
        value.event = event == Event::Open ? HYPRIMATE_OPEN :
            event == Event::Close ? HYPRIMATE_CLOSE :
            event == Event::Resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE;
        value.previous_event = tick == 1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT :
            static_cast<std::uint32_t>(tick == 2 ? HYPRIMATE_OPEN :
                tick == 6 ? HYPRIMATE_CLOSE : HYPRIMATE_MOVE);
        value.phase = HYPRIMATE_WINDOW_OBSERVE;
        value.flags = HYPRIMATE_WINDOW_POINTER_VALID |
            (tick <= 2 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
        value.delta_s = 1.0 / 60.0;
        value.event_elapsed_s = static_cast<double>(tick) / 60.0;
        value.sample_s = value.event_elapsed_s;
        value.requested_duration_s = 0.25;
        value.scale = 1.0;
        const double box[4]{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
        const auto set_box = [&](double *to) {
            for (unsigned i = 0; i < 4; ++i) to[i] = box[i];
        };
        set_box(value.body);
        set_box(value.capture);
        set_box(value.goal_body);
        set_box(value.rest_capture);
        set_box(value.screen);
        set_box(value.work_area);
        if (tick > 1) {
            value.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE;
            set_box(value.motion_from_body);
            set_box(value.motion_from_capture);
            set_box(value.motion_body);
            set_box(value.motion_capture);
        }
        value.pointer[0] = value.pointer[1] = 0.5;
        return value;
    }
    Package make_worker_package(std::string wasm) {
        auto package = make_package(std::move(wasm));
        package.events = {Event::Move};
        package.window_lifecycle->worker_version = 1;
        auto project = std::move(package.passes[2]);
        auto render = std::move(package.passes.back());
        project.cpu = "worker";
        project.cpu_parameters.clear();
        project.outputs = {
            Ref{ResourceKind::Buffer, 0, Side::Single},
            Ref{ResourceKind::Buffer, 1, Side::Single},
        };
        package.passes = {std::move(project), std::move(render)};
        return package;
    }
    Package make_indexed_worker_package(std::string wasm) {
        auto package = make_worker_package(std::move(wasm));
        package.parameters[0].initial = tint(1.F, 1.F, 1.F);
        package.meshes[0].index_stream = IndexStream{IndexFormat::U16, 6};
        package.passes.back().blend = BlendMode::None;
        package.passes[0].outputs.push_back(
            Ref{ResourceKind::MeshIndices, 0, Side::Single});
        return package;
    }

    Package make_u32_worker_package(std::string wasm) {
        auto package = make_worker_package(std::move(wasm));
        package.buffers.clear();
        package.parameters[0].initial = tint(1.F, 1.F, 1.F);
        auto &mesh = package.meshes[0];
        mesh.count = 65539;
        mesh.attributes.clear();
        mesh.index_stream = IndexStream{IndexFormat::U32, 3};
        package.passes[0].outputs = {
            Ref{ResourceKind::MeshIndices, 0, Side::Single},
        };
        package.passes.back().vertex = R"(
            out highp vec2 hypr_uv;
            void main() {
                vec2 position;
                if (gl_VertexID == 65536) position = vec2(-0.75, -0.75);
                else if (gl_VertexID == 65537) position = vec2(0.75, -0.75);
                else position = vec2(0.0, 0.75);
                gl_Position = vec4(position, 0.0, 1.0);
                hypr_uv = position * 0.5 + 0.5;
            }
        )";
        package.passes.back().fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { color = tint * phase; }
        )";
        return package;
    }

    HyprimateWindowObservationV1 worker_observation(std::uint64_t tick,
        std::uint64_t acquisition_seed = ACQUISITION_SEED) {
        auto value = observation(tick, Event::Move, acquisition_seed);
        value.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
        value.delta_s = 1.0 / 60.0;
        value.sample_s = 1.0 / 60.0;
        return value;
    }

    Frame worker_frame(const HyprimateWindowObservationV1 &input) {
        Frame frame{};
        frame.tick = input.tick;
        frame.seed = input.acquisition_seed;
        frame.event = Event::Move;
        frame.elapsed = static_cast<float>(input.event_elapsed_s);
        frame.delta = static_cast<float>(input.delta_s);
        frame.duration = static_cast<float>(input.requested_duration_s);
        frame.width = static_cast<float>(input.capture[2]);
        frame.height = static_cast<float>(input.capture[3]);
        frame.scale = static_cast<float>(input.scale);
        frame.geometry = {
            static_cast<float>(input.body[0]), static_cast<float>(input.body[1]),
            static_cast<float>(input.body[2]), static_cast<float>(input.body[3])};
        frame.previous_geometry = frame.geometry;
        frame.pointer_x = static_cast<float>(input.pointer[0]);
        frame.pointer_y = static_cast<float>(input.pointer[1]);
        frame.pointer_valid = (input.flags & HYPRIMATE_WINDOW_POINTER_VALID) != 0;
        return frame;
    }

    WindowProjectStatus project_worker(Instance &instance, HyprimateWindowObservationV1 input,
        const Values &values, std::string &error) {
        HyprimateWindowStepResultV1 result{};
        const bool observed = instance.observe_window(input, values, result, error);
        if (!observed) std::fprintf(stderr, "worker observe tick %llu: %s\n",
            static_cast<unsigned long long>(input.tick), error.c_str());
        CHECK(observed);
        if (!observed) return WindowProjectStatus::Error;
        CHECK(result.status == HYPRIMATE_WINDOW_DRAW);
        const auto frame = worker_frame(input);
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        input.delta_s = 0.0;
        const auto status = instance.project_worker_window(input, frame, error);
        if (status == WindowProjectStatus::Error)
            std::fprintf(stderr, "worker project tick %llu: %s\n",
                static_cast<unsigned long long>(input.tick), error.c_str());
        return status;
    }
    bool wait_for_worker_frame(Instance &instance, const Values &values, std::string &error,
        std::uint64_t seed, std::uint64_t &tick, std::uint64_t expected_frame_tick) {
        // Advance real observations until the worker cutoff exposes this exact
        // receipt frame; readiness is observed from the staged frame, not inferred
        // from a sleep duration or the compositor tick that selected it.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{200};
        std::this_thread::sleep_for(std::chrono::milliseconds{16});
        do {
            ++tick;
            const auto status = project_worker(instance, worker_observation(tick, seed), values, error);
            if (status == WindowProjectStatus::Error || status == WindowProjectStatus::Complete) {
                CHECK(false);
                return false;
            }
            if (status == WindowProjectStatus::Staged) {
                const auto staged = instance.window_pose(WindowPoseSelection::Staged);
                CHECK(staged && staged->tick == tick);
                if (staged && staged->frame.tick == expected_frame_tick) return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{16});
        } while (std::chrono::steady_clock::now() < deadline);
        std::fprintf(stderr, "worker did not expose receipt frame %llu\n",
            static_cast<unsigned long long>(expected_frame_tick));
        CHECK(false);
        return false;
    }

    bool observe_project(Instance &instance, HyprimateWindowObservationV1 input,
        const Values &values, std::string &error) {
        HyprimateWindowStepResultV1 result{};
        const bool observed = instance.observe_window(input, values, result, error);
        if (!observed) std::fprintf(stderr, "observe tick %llu: %s\n",
            static_cast<unsigned long long>(input.tick), error.c_str());
        CHECK(observed);
        if (!observed) return false;
        CHECK(result.status == HYPRIMATE_WINDOW_DRAW);
        CHECK(result.action == HYPRIMATE_WINDOW_ACTION_NONE);
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        input.delta_s = 0.0;
        Frame frame{};
        frame.tick = input.tick;
        frame.seed = input.acquisition_seed;
        frame.event = input.event == HYPRIMATE_OPEN ? Event::Open :
            input.event == HYPRIMATE_CLOSE ? Event::Close :
            input.event == HYPRIMATE_RESIZE ? Event::Resize : Event::Move;
        frame.elapsed = static_cast<float>(input.event_elapsed_s);
        frame.duration = static_cast<float>(input.requested_duration_s);
        frame.width = static_cast<float>(input.capture[2]);
        frame.height = static_cast<float>(input.capture[3]);
        frame.scale = static_cast<float>(input.scale);
        frame.geometry = {
            static_cast<float>(input.body[0]), static_cast<float>(input.body[1]),
            static_cast<float>(input.body[2]), static_cast<float>(input.body[3])};
        frame.previous_geometry = frame.geometry;
        frame.pointer_x = static_cast<float>(input.pointer[0]);
        frame.pointer_y = static_cast<float>(input.pointer[1]);
        frame.pointer_valid = (input.flags & HYPRIMATE_WINDOW_POINTER_VALID) != 0;
        const bool projected = instance.project_window(input, frame, error);
        if (!projected) std::fprintf(stderr, "project tick %llu: %s\n",
            static_cast<unsigned long long>(input.tick), error.c_str());
        CHECK(projected);
        return projected;
    }
    bool observe_only(Instance &instance, HyprimateWindowObservationV1 input,
        const Values &values, std::string &error) {
        HyprimateWindowStepResultV1 result{};
        const bool observed = instance.observe_window(input, values, result, error);
        if (!observed) std::fprintf(stderr, "observe tick %llu: %s\n",
            static_cast<unsigned long long>(input.tick), error.c_str());
        CHECK(observed);
        return observed;
    }


    bool render(Instance &instance, const SourceImage &source, TargetImage &target,
        WindowDrawMode mode, std::uint64_t tick, std::string &error) {
        const bool result = instance.render_window(source.source, target.target, mode, tick, error);
        if (!result) std::fprintf(stderr, "render tick %llu (%s): %s\n",
            static_cast<unsigned long long>(tick), mode == WindowDrawMode::Owner ? "owner" : "replay",
            error.c_str());
        return result;
    }
    bool start_indexed_worker(Instance &instance, Program &program, const Values &values,
        hyprimate::wasm::WindowWorkerPool &pool, SourceImage &source, TargetImage &target,
        std::uint64_t seed, std::uint64_t &tick, std::string &error) {
        CHECK(instance.initialize(program, 32, 32, error));
        if (g_failures) return false;
        tick = 1;
        CHECK(project_worker(instance, worker_observation(tick, seed), values, error) ==
            WindowProjectStatus::Awaiting);
        CHECK(instance.authorize_worker_window(tick, pool, error));
        if (!wait_for_worker_frame(instance, values, error, seed, tick, 1)) return false;
        CHECK(instance.authorize_worker_window(tick, pool, error));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
        const auto committed = instance.window_pose(WindowPoseSelection::Committed);
        CHECK(committed && committed->tick == tick && committed->frame.tick == 1);
        return committed != nullptr;
    }


    void static_indexed_prefix(const std::string &wasm) {
        auto package = make_package(wasm);
        Parameter count;
        count.name = "draw_count";
        count.initial.type = ValueType::Int;
        count.initial.integer = 9;
        count.minimum = 0;
        count.maximum = 9;
        package.parameters.push_back(count);
        auto &mesh = package.meshes[0];
        // Index 5 is not the last element of the six-index prefix.
        mesh.indices = {0, 1, 2, 5, 0, 1, 2, 0, 1};
        mesh.drawCountParameter = 2;
        package.passes[2].cpu = "indexed_prefix_project";
        package.passes[2].cpu_parameters = {2};
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        std::string error;
        Program program;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare static indexed prefix: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        SourceImage source;
        TargetImage target(32, 32);
        CHECK(target.valid);
        if (!target.valid) return;

        // Populate the entire GPU buffer first, so a later under-covered draw
        // would otherwise be able to fetch stale vertex 5.
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 0, 0}, "zero static index prefix"));
        CHECK(observe_project(instance, observation(3, Event::Move), *values, error));
        const auto before_uploads = upload_probe::calls;
        const auto before_bytes = upload_probe::bytes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 3, error));
        CHECK(upload_probe::calls == before_uploads + 2);
        CHECK(upload_probe::bytes == before_bytes + 3 * 6 * sizeof(float));
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
            "static triangle prefix uses only staged vertices"));

        auto input = observation(4, Event::Move);
        CHECK(observe_only(instance, input, *values, error));
        auto frame = worker_frame(input);
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        input.delta_s = 0;
        const auto rejected_uploads = upload_probe::calls;
        const auto rejected_draws = draw_probe::indexed_calls;
        CHECK(!instance.project_window(input, frame, error));
        CHECK(error == "staged output does not match active mesh and block coverage");
        CHECK(upload_probe::calls == rejected_uploads);
        CHECK(draw_probe::indexed_calls == rejected_draws);
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
            "under-covered static prefix cannot read stale vertices"));

        // A partial static triangle prefix cannot split a primitive.
        Instance split;
        CHECK(split.initialize(program, 32, 32, error));
        auto split_input = observation(1, Event::Open, 0x243f6a8885a308d3ULL);
        CHECK(observe_only(split, split_input, *values, error));
        auto split_frame = worker_frame(split_input);
        split_frame.event = Event::Open;
        split_input.phase = HYPRIMATE_WINDOW_PROJECT;
        split_input.delta_s = 0;
        CHECK(!split.project_window(split_input, split_frame, error));
        CHECK(error == "invalid window mesh draw count");
    }

    void lifecycle_block_destination_over(const std::string &wasm) {
        auto package = make_package(wasm);
        package.passes[2].cpu = "project_material";
        package.buffers[1].bytes = 4 * sizeof(float);
        package.meshes[0].attributes.resize(1);
        auto &first = package.passes.back();
        first.vertex = R"(
            in highp vec2 position;
            out highp vec2 hypr_uv;
            void main() {
                gl_Position = vec4(position, 0.0, 1.0);
                hypr_uv = position * 0.5 + 0.5;
            }
        )";
        first.fragment = R"(
            layout(std140) uniform Material { highp vec4 data; };
            layout(location = 0) out highp vec4 color;
            void main() { color = data * vec4(0.5, 0.0, 0.0, 0.5); }
        )";
        first.blocks = {{"Material", Ref{ResourceKind::Buffer, 1, Side::Single}}};
        first.blend = BlendMode::Premultiplied;

        Pass finish = first;
        finish.name = "destination_over";
        finish.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { color = vec4(0.0, 0.5, 0.0, 0.5); }
        )";
        finish.blocks.clear();
        finish.blend = BlendMode::DestinationOver;
        finish.clear = false;
        package.passes.push_back(std::move(finish));

        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        std::string error;
        {
            auto packed = package;
            packed.passes[3].fragment = R"(
                layout(packed) uniform Material { highp vec4 skipped[16]; highp vec4 data; };
                layout(location = 0) out highp vec4 color;
                void main() { color = data; }
            )";
            Program rejected;
            CHECK(!rejected.initialize_window(std::move(packed), *values, error, eglGetProcAddress));
            CHECK(error.find("layout(std140)") != std::string::npos);
        }
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare lifecycle block package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        SourceImage source;
        TargetImage target(32, 32);
        TargetImage rgb(32, 32, GL_RGB8);
        CHECK(target.valid && rgb.valid);
        if (!target.valid || !rgb.valid) return;

        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        const unsigned before_invalid_target = upload_probe::calls;
        rgb.fill(OLD_PIXEL);
        CHECK(!render(instance, source, rgb, WindowDrawMode::Owner, 1, error));
        CHECK(upload_probe::calls == before_invalid_target);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) &&
            instance.window_pose(WindowPoseSelection::Staged)->tick == 1);
        CHECK(pixel_is(rgb.pixel(16, 16), OLD_PIXEL, "RGB target rejected before owner commit"));

        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(instance.window_pose(WindowPoseSelection::Committed) &&
            instance.window_pose(WindowPoseSelection::Committed)->tick == 1);
        CHECK(pixel_is(target.pixel(8, 16), {128, 64, 0, 191},
            "std140 material and destination-over produce distinct premultiplied result"));
        CHECK(pixel_is(target.pixel(24, 16), {0, 0, 0, 0},
            "destination-over stays inside the private mesh"));

        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(20, 16), {0, 0, 0, 0},
            "replay ignores alternate staged mesh packet"));
        CHECK(pixel_is(target.pixel(12, 16), {128, 64, 0, 191},
            "replay uses committed std140 material"));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(instance.window_pose(WindowPoseSelection::Committed) &&
            instance.window_pose(WindowPoseSelection::Committed)->tick == 2);
        CHECK(pixel_is(target.pixel(12, 16), {64, 64, 0, 191},
            "valid alternate Project packet becomes owner render"));
    }

    void lifecycle_private_intermediates(const std::string &wasm) {
        auto package = make_package(wasm);
        Texture scene;
        scene.name = "paper_scene";
        scene.lifetime = Lifetime::Transient;
        Texture mask;
        mask.name = "swarm_mask";
        mask.lifetime = Lifetime::Transient;
        package.textures = {scene, mask};

        Pass depth;
        depth.name = "paper_depth";
        depth.phase = Phase::Render;
        depth.vertex = package.passes.back().vertex;
        depth.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                gl_FragDepth = 0.25;
                color = vertex_tint * tint * phase;
            }
        )";
        depth.mesh = 0;
        depth.outputs = {{ResourceKind::Texture, 0, Side::Single}};
        depth.depth_test = DepthTest::LessEqual;
        depth.depth_attachment = DepthAttachmentOptions{"paper_private_depth", true, true};
        depth.clear = true;

        Pass depth_load = depth;
        depth_load.name = "paper_depth_load";
        depth_load.depth_attachment = DepthAttachmentOptions{"paper_private_depth", false, false};
        depth_load.clear = false;
        depth_load.depth_test = DepthTest::Less;
        depth_load.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                gl_FragDepth = 0.75;
                color = vec4(0.0, 1.0, 1.0, 1.0);
            }
        )";

        Pass mask_pass;
        mask_pass.name = "swarm_mask";
        mask_pass.phase = Phase::Render;
        mask_pass.vertex = default_vertex();
        mask_pass.fragment = R"(
            uniform highp sampler2D paper;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(paper, hypr_uv); }
        )";
        mask_pass.inputs = {{"paper", {ResourceKind::Texture, 0, Side::Single}}};
        mask_pass.outputs = {{ResourceKind::Texture, 1, Side::Single}};
        mask_pass.clear = true;

        auto &present = package.passes.back();
        present.vertex = default_vertex();
        present.mesh = -1;
        present.fragment = R"(
            uniform highp sampler2D mask;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(mask, hypr_uv); }
        )";
        present.inputs = {{"mask", {ResourceKind::Texture, 1, Side::Single}}};
        package.passes.insert(package.passes.end() - 1, {depth, depth_load, mask_pass});
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        Instance instance;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        CHECK(prepared);
        if (!prepared) return;
        CHECK(instance.initialize(program, 32, 32, error));
        SourceImage source;
        TargetImage target(32, 32);
        CHECK(target.valid);
        if (!target.valid) return;

        const auto red = bank(1.F, 0.F, 0.F);
        const auto green = bank(0.F, 1.F, 0.F);
        CHECK(observe_project(instance, observation(1, Event::Open), red, error));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {128, 0, 0, 128},
            "owner commits private depth and mask passes with staged Project geometry and tint"));

        CHECK(observe_project(instance, observation(2, Event::Move), green, error));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 191, 0, 191},
            "shifted owner recomputes private passes with staged Project geometry and tint"));
        CHECK(pixel_is(target.pixel(8, 16), {0, 0, 0, 0},
            "fullscreen consumer sees reused scratch cleared beyond shifted geometry"));

        CHECK(observe_project(instance, observation(3, Event::Move), bank(0.F, 0.F, 1.F), error));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 2, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 191, 0, 191},
            "stale-stage replay recomputes scratch from committed geometry and uniforms"));
        CHECK(pixel_is(target.pixel(24, 16), {0, 0, 0, 0},
            "replay first-clears reused scratch and ignores shifted pending coverage"));

        Instance failing;
        CHECK(failing.initialize(program, 32, 32, error));
        CHECK(observe_project(failing, observation(1, Event::Open), red, error));
        target.fill(OLD_PIXEL);
        draw_probe::fail_next = true;
        CHECK(!render(failing, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(!std::exchange(draw_probe::fail_next, false));
        CHECK(failing.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL,
            "failed earlier private intermediate leaves borrowed output untouched"));
    }

    void lifecycle_output_depth(const std::string &wasm, SourceImage &source) {
        {
            auto package = make_package(wasm);
            const auto values = parameter_values(package);
            Program program;
            Instance instance;
            TargetImage target(32, 32);
            std::string error;
            CHECK(values && target.valid &&
                program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
            if (values && target.valid && instance.initialize(program, 32, 32, error)) {
                const auto allocations = instance.statistics().allocations;
                CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
                CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
                CHECK(instance.statistics().allocations == allocations);
            } else CHECK(false);
        }
        for (const auto test : {DepthTest::Less, DepthTest::LessEqual}) {
            auto package = make_package(wasm);
            auto &pass = package.passes.back();
            pass.depth_test = test;
            pass.vertex = R"(
                layout(location = 0) in highp vec2 position;
                layout(location = 1) in highp vec4 vertex_color;
                out highp vec2 hypr_uv;
                flat out highp int layer;
                void main() {
                    const vec2 points[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
                    vec2 p = points[gl_VertexID % 3] + 0.0001 * (position + vertex_color.xy);
                    gl_Position = vec4(p, 0.0, 1.0);
                    hypr_uv = position * 0.5 + 0.5;
                    layer = gl_VertexID / 3;
                }
            )";
            pass.fragment = R"(
                flat in highp int layer;
                layout(location = 0) out highp vec4 color;
                void main() {
                    gl_FragDepth = 0.25;
                    color = layer == 0 ? vec4(1, 0, 0, 1) : vec4(0, 1, 0, 1);
                }
            )";
            const auto values = parameter_values(package);
            Program program;
            Instance instance;
            std::string error;
            const bool prepared = values &&
                program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            if (!prepared) std::fprintf(stderr, "prepare lifecycle output depth: %s\n", error.c_str());
            CHECK(prepared);
            if (!prepared) continue;
            const bool initialized = instance.initialize(program, 32, 32, error);
            if (!initialized) std::fprintf(stderr, "initialize lifecycle output depth: %s\n", error.c_str());
            CHECK(initialized);
            if (!initialized) continue;
            TargetImage target(32, 32), other(48, 48);
            if (!target.valid || !other.valid) { CHECK(false); continue; }
            const Pixel expected = test == DepthTest::Less ? Pixel{255, 0, 0, 255} : Pixel{0, 255, 0, 255};
            if (!observe_project(instance, observation(1, Event::Open), *values, error)) continue;

            const auto initial_allocations = instance.statistics().allocations;
            CHECK(!instance.render_window(source.source, target.target, WindowDrawMode::Owner, 1, error));
            CHECK(instance.statistics().allocations == initial_allocations);
            CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
            target.target.window_scratch = WindowScratch{32, 32, 32 * 32 * 4};
            auto mismatch = target.target;
            mismatch.texture = other.target.texture;
            CHECK(!instance.render_window(source.source, mismatch, WindowDrawMode::Owner, 1, error));
            mismatch = target.target;
            mismatch.window_scratch = WindowScratch{16, 16, 32 * 32 * 4};
            CHECK(!instance.render_window(source.source, mismatch, WindowDrawMode::Owner, 1, error));
            mismatch = target.target;
            mismatch.window_scratch->ancillary_bytes = MAX_INSTANCE_BYTES;
            CHECK(!instance.render_window(source.source, mismatch, WindowDrawMode::Owner, 1, error));
            GLuint mip_texture = 0;
            glGenTextures(1, &mip_texture);
            glBindTexture(GL_TEXTURE_2D, mip_texture);
            glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 32, 32);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.target.framebuffer);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mip_texture, 1);
            mismatch = target.target;
            mismatch.texture = mip_texture;
            mismatch.width = mismatch.height = 16;
            mismatch.window_scratch = WindowScratch{16, 16, 16 * 16 * 4};
            CHECK(!instance.render_window(source.source, mismatch, WindowDrawMode::Owner, 1, error));
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                target.target.texture, 0);
            glDeleteTextures(1, &mip_texture);
            CHECK(instance.statistics().allocations == initial_allocations);

            GLuint caller_depth = 0;
            glGenRenderbuffers(1, &caller_depth);
            glBindRenderbuffer(GL_RENDERBUFFER, caller_depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 32, 32);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.target.framebuffer);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, caller_depth);
            glDepthFunc(GL_GREATER);
            glDepthMask(GL_FALSE);
            glEnable(GL_DEPTH_TEST);
            target.fill(OLD_PIXEL);
            draw_probe::capture_framebuffer = true;
            const bool owner_drawn = render(instance, source, target, WindowDrawMode::Owner, 1, error);
            CHECK(owner_drawn);
            CHECK(!std::exchange(draw_probe::capture_framebuffer, false));
            const auto private_framebuffer = draw_probe::framebuffer;
            CHECK(private_framebuffer != 0 &&
                private_framebuffer != static_cast<GLint>(target.target.framebuffer));
            CHECK(pixel_is(target.pixel(8, 16), expected, "equal-depth primitive ordering"));
            GLint binding = 0, depth_attachment = 0, function = 0, renderbuffer = 0;
            GLboolean mask = GL_TRUE;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
            glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
            glGetIntegerv(GL_DEPTH_FUNC, &function);
            glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
            CHECK(binding == static_cast<GLint>(target.target.framebuffer));
            CHECK(renderbuffer == static_cast<GLint>(caller_depth));
            CHECK(function == GL_GREATER && mask == GL_FALSE && glIsEnabled(GL_DEPTH_TEST));
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &depth_attachment);
            CHECK(depth_attachment == static_cast<GLint>(caller_depth));
            const auto allocated = instance.statistics().allocations;
            CHECK(allocated == initial_allocations + 1);
            if (owner_drawn) {
                draw_probe::fail_next = true;
                CHECK(!instance.render_window(source.source, target.target, WindowDrawMode::Replay, 1, error));
                CHECK(!std::exchange(draw_probe::fail_next, false));
            }
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
            glGetIntegerv(GL_DEPTH_FUNC, &function);
            glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
            CHECK(binding == static_cast<GLint>(target.target.framebuffer));
            CHECK(function == GL_GREATER && mask == GL_FALSE && glIsEnabled(GL_DEPTH_TEST));
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &depth_attachment);
            CHECK(depth_attachment == static_cast<GLint>(caller_depth));

            target.target.origin_x = 4;
            target.target.origin_y = 7;
            target.target.width = target.target.height = 16;
            target.target.final_viewport = Clip{-4, -1, 32, 32};
            target.fill(OLD_PIXEL);
            const auto uploads = instance.statistics().upload_bytes;
            const auto calls = instance.wasm_statistics().host_calls;
            CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(target.pixel(8, 15), expected, "depth replay uses actual backing in cropped viewport"));
            CHECK(pixel_is(target.pixel(3, 15), OLD_PIXEL, "depth replay preserves pixels outside subdomain"));
            CHECK(instance.statistics().allocations == allocated);
            CHECK(instance.statistics().upload_bytes == uploads && instance.wasm_statistics().host_calls == calls);

            other.target.window_scratch = WindowScratch{48, 48, 48 * 48 * 4};
            if (owner_drawn && private_framebuffer != 0) {
                const auto committed = instance.window_pose(WindowPoseSelection::Committed);
                const auto before_uploads = instance.statistics().upload_bytes;
                const auto before_calls = instance.wasm_statistics().host_calls;
                renderbuffer_probe::fail_next = true;
                CHECK(!instance.render_window(source.source, other.target, WindowDrawMode::Replay, 1, error));
                CHECK(!std::exchange(renderbuffer_probe::fail_next, false));
                CHECK(instance.window_pose(WindowPoseSelection::Committed) == committed);
                CHECK(committed && committed->tick == 1);
                CHECK(instance.statistics().upload_bytes == before_uploads &&
                    instance.wasm_statistics().host_calls == before_calls);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
                glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
                glGetIntegerv(GL_DEPTH_FUNC, &function);
                glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
                CHECK(binding == static_cast<GLint>(target.target.framebuffer));
                CHECK(renderbuffer == static_cast<GLint>(caller_depth));
                CHECK(function == GL_GREATER && mask == GL_FALSE && glIsEnabled(GL_DEPTH_TEST));
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(private_framebuffer));
                GLint depth_type = 0, color_type = 0;
                glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                    GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &depth_type);
                glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                    GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &color_type);
                CHECK(depth_type == GL_NONE && color_type == GL_NONE);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(binding));
            }
            other.fill(OLD_PIXEL);
            CHECK(render(instance, source, other, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(other.pixel(12, 24), expected, "separate target gets initialized depth"));
            CHECK(instance.statistics().allocations == allocated + 1);
            target.fill(OLD_PIXEL);
            CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(target.pixel(8, 15), expected, "resized scratch does not retain another target depth"));

            target.target.origin_x = target.target.origin_y = 0;
            target.target.width = target.target.height = 32;
            target.target.final_viewport.reset();
            CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
            CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
            CHECK(observe_project(instance, observation(3, Event::Move), *values, error));
            target.target.private_clip = Clip{14, 0, 4, 32};
            target.fill(OLD_PIXEL);
            CHECK(render(instance, source, target, WindowDrawMode::Owner, 3, error));
            CHECK(pixel_is(target.pixel(15, 16), expected, "depth draw honors lifecycle clip interior"));
            CHECK(pixel_is(target.pixel(13, 16), {0, 0, 0, 0}, "depth draw cannot escape lifecycle clip"));
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.target.framebuffer);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            glDeleteRenderbuffers(1, &caller_depth);
            glDepthMask(GL_TRUE);
            glDepthFunc(GL_LESS);
            glDisable(GL_DEPTH_TEST);
        }
    }

    // Final passes after the first (clear=false) depth-test against the earlier ones.
    void lifecycle_final_depth_shared(const std::string &wasm, SourceImage &source) {
        auto package = make_package(wasm);
        auto &first = package.passes.back();
        first.depth_test = DepthTest::Less;
        first.clear = true;
        first.vertex = R"(
            layout(location = 0) in highp vec2 position;
            layout(location = 1) in highp vec4 vertex_color;
            out highp vec2 hypr_uv;
            void main() {
                const vec2 points[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
                vec2 p = points[gl_VertexID % 3] + 0.0001 * (position + vertex_color.xy);
                gl_Position = vec4(p, 0.0, 1.0);
                hypr_uv = position * 0.5 + 0.5;
            }
        )";
        first.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { gl_FragDepth = 0.25; color = vec4(1, 0, 0, 1); }
        )";
        auto second = first;
        second.name = "shared_depth_second";
        second.clear = false;
        second.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { gl_FragDepth = 0.25; color = vec4(0, 1, 0, 1); }
        )";
        package.passes.push_back(second);
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        TargetImage target(32, 32);
        std::string error;
        const bool ready = values && target.valid &&
            program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error) &&
            observe_project(instance, observation(1, Event::Open), *values, error);
        if (!ready) std::fprintf(stderr, "shared final depth setup: %s\n", error.c_str());
        CHECK(ready);
        if (!ready) return;
        target.target.window_scratch = WindowScratch{32, 32, 32 * 32 * 4};
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255}, "later final pass depth-tests against the first"));
        glDisable(GL_DEPTH_TEST);
    }

    std::uint32_t initial_rng(std::uint64_t acquisition_seed, std::uint64_t event_seed) {
        std::uint32_t state = static_cast<std::uint32_t>(acquisition_seed ^ event_seed ^ 0x9e3779b9u);
        return state == 0 ? 1u : state;
    }
    float expected_progress(std::uint32_t state, unsigned steps) {
        for (unsigned i = 0; i < steps; ++i) state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 24) / 255.F;
    }

    std::uint64_t ancillary_capacity(const Instance &instance) {
        std::uint64_t low = 0;
        std::uint64_t high = MAX_INSTANCE_BYTES;
        while (low < high) {
            const auto middle = low + (high - low + 1) / 2;
            if (instance.fits_ancillary(middle)) low = middle;
            else high = middle - 1;
        }
        return low;
    }

    Package make_first_owner_extent_package(std::string wasm) {
        Package package;
        package.version = 2;
        package.wasm = std::move(wasm);
        package.events = {Event::Open, Event::Move};
        package.window_lifecycle.emplace();
        WindowGpuUpdate gpu_update;
        gpu_update.extent_parameters = std::array<unsigned, 2>{0, 1};
        gpu_update.run_parameter = 2;
        package.window_lifecycle->gpu_update = gpu_update;

        Parameter width;
        width.name = "extent_width";
        width.initial.type = ValueType::Int;
        width.initial.integer = 1;
        width.minimum = 1;
        width.maximum = 255;
        Parameter height = width;
        height.name = "extent_height";
        Parameter run;
        run.name = "run_update";
        run.initial.type = ValueType::Bool;
        run.initial.integer = 0;
        Parameter feedback_delta;
        feedback_delta.name = "feedback_delta";
        feedback_delta.initial.type = ValueType::Int;
        feedback_delta.initial.integer = 1;
        feedback_delta.minimum = 0;
        feedback_delta.maximum = 16;
        package.parameters = {width, height, run, feedback_delta};

        Texture history;
        history.name = "history";
        history.ping_pong = true;
        history.first_owner_extent = true;
        package.textures.push_back(history);

        Pass initialize;
        initialize.name = "extent_begin";
        initialize.phase = Phase::Initialize;
        initialize.cpu = "extent_begin";
        initialize.clear = false;
        Pass observe;
        observe.name = "extent_observe";
        observe.phase = Phase::Update;
        observe.cpu = "extent_observe";
        observe.clear = false;
        Pass project;
        project.name = "extent_project";
        project.phase = Phase::Update;
        project.cpu = "extent_project";
        project.cpu_parameters = {0, 1, 2, 3};
        project.clear = false;

        Pass update;
        update.name = "extent_feedback";
        update.phase = Phase::Update;
        update.vertex = default_vertex();
        update.fragment = R"(
            uniform highp sampler2D previous;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = texture(previous, hypr_uv) + vec4(0.0, 0.0, 0.25, 0.5);
            }
        )";
        update.inputs = {
            Binding{"previous", Ref{ResourceKind::Texture, 0, Side::Read}},
        };
        update.outputs = {Ref{ResourceKind::Texture, 0, Side::Write}};
        // Blending observes the untouched write side without illegally binding
        // it as a resource input. On the first step it must start at zero.
        update.blend = BlendMode::Additive;
        update.clear = false;

        Pass render;
        render.name = "extent_present";
        render.vertex = default_vertex();
        render.fragment = R"(
            uniform highp sampler2D history_read;
            layout(location = 0) out highp vec4 color;
            void main() {
                ivec2 extent = textureSize(history_read, 0);
                color = vec4(vec2(extent) / 255.0, texelFetch(history_read, ivec2(0), 0).ba);
            }
        )";
        render.inputs = {
            Binding{"history_read", Ref{ResourceKind::Texture, 0, Side::Read}},
        };
        render.outputs = {Ref{ResourceKind::Output, 0, Side::Single}};
        render.clear = true;
        package.passes = {initialize, observe, project, update, render};
        return package;
    }

    Package make_field_feedback_package(std::string wasm) {
        auto package = make_first_owner_extent_package(std::move(wasm));
        package.textures.clear();
        package.window_lifecycle->gpu_update->extent_parameters.reset();
        package.fields.push_back(Field{
            .name = "feedback",
            .type = {hyprimate::compute::Element::Uint, 2},
            .domain = hyprimate::compute::Domain{1, 1, 1},
            .scale = std::nullopt,
            .lifetime = Lifetime::Persistent,
            .ping_pong = true,
        });

        package.passes.erase(package.passes.begin() + 3);
        package.passes[2].cpu = "feedback_project";
        Pass update;
        update.name = "feedback";
        update.phase = Phase::Update;
        update.compute = true;
        update.iterations = 3;
        update.kernel = R"(
            void kernel(ivec3 id, inout uvec2 output0) {
                output0 = hc_read_previous(id) + uvec2(uint(feedback_delta));
            }
        )";
        update.inputs = {Binding{"previous", Ref{ResourceKind::Field, 0, Side::Read}}};
        update.outputs = {Ref{ResourceKind::Field, 0, Side::Write}};
        update.clear = false;
        package.passes.insert(package.passes.begin() + 3, std::move(update));

        auto &render = package.passes.back();
        render.vertex = std::string(default_vertex());
        render.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() {
                color = vec4(vec2(hc_read_state(0)) / 255.0, 0.0, 1.0);
            }
        )";
        render.inputs = {Binding{"state", Ref{ResourceKind::Field, 0, Side::Read}}};
        render.outputs = {Ref{ResourceKind::Output, 0, Side::Single}};
        render.clear = true;
        return package;
    }

    void first_owner_extent(const std::string &wasm) {
        auto package = make_first_owner_extent_package(wasm);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare first-owner extent package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;

        Instance instance;
        const bool ready = instance.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        SourceImage source;
        TargetImage target(32, 32);
        TargetImage resized(48, 24);
        CHECK(target.valid && resized.valid);
        if (!target.valid || !resized.valid) return;

        const auto before_any_owner = instance.statistics();
        CHECK(before_any_owner.allocations == 0);
        CHECK(before_any_owner.allocated_bytes == 0);
        const auto reserved_capacity = ancillary_capacity(instance);
        CHECK(instance.fits_ancillary(reserved_capacity));
        CHECK(!instance.fits_ancillary(reserved_capacity + 1));

        // This first Project is deliberately discarded; it must never size storage.
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        const auto first_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(first_stage && first_stage->tick == 1);
        CHECK(instance.statistics().allocations == before_any_owner.allocations);
        CHECK(instance.statistics().allocated_bytes == before_any_owner.allocated_bytes);
        CHECK(ancillary_capacity(instance) == reserved_capacity);

        // A later Project replaces the discarded size. Alias rejection must happen
        // before reserving or installing any first-owner texture storage.
        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
        const auto second_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(second_stage && second_stage->tick == 2);
        target.fill(OLD_PIXEL);
        const auto valid_source_texture = source.source.texture;
        source.source.texture = target.target.texture;
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(error == "invalid or aliased borrowed shader texture/framebuffer");
        CHECK(instance.statistics().allocations == before_any_owner.allocations);
        CHECK(instance.statistics().allocated_bytes == before_any_owner.allocated_bytes);
        CHECK(ancillary_capacity(instance) == reserved_capacity);
        CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL, "aliased source does not reserve or render"));
        source.source.texture = valid_source_texture;

        const auto *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
        if (extensions && std::string_view{extensions}.contains("GL_EXT_window_rectangles")) {
            const auto rectangles = reinterpret_cast<PFNGLWINDOWRECTANGLESEXTPROC>(
                eglGetProcAddress("glWindowRectanglesEXT"));
            CHECK(rectangles != nullptr);
            if (rectangles) {
                constexpr GLint rectangle[]{0, 0, 2, 2};
                rectangles(GL_INCLUSIVE_EXT, 1, rectangle);
                CHECK(!render(instance, source, target, WindowDrawMode::Owner, 2, error));
                CHECK(error == "window lifecycle cannot run with active EXT_window_rectangles state");
                rectangles(GL_EXCLUSIVE_EXT, 0, nullptr);
                CHECK(instance.statistics().allocations == before_any_owner.allocations);
                CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL, "window rectangles do not consume Prime"));
            }
        }

        // Prime from Project two (9x7), whose run flag is explicitly false.
        const auto before_prime = instance.statistics();
        const auto before_prime_update = before_prime.update_passes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        const auto after_prime = instance.statistics();
        constexpr std::uint64_t PRIME_STORAGE_BYTES = 2U * 9U * 7U * 4U;
        CHECK(after_prime.allocations == before_any_owner.allocations + 2);
        CHECK(after_prime.allocated_bytes == before_any_owner.allocated_bytes + PRIME_STORAGE_BYTES);
        CHECK(after_prime.update_passes == before_prime_update);
        const auto installed_capacity = ancillary_capacity(instance);
        CHECK(installed_capacity > reserved_capacity);
        CHECK(instance.fits_ancillary(installed_capacity));
        CHECK(!instance.fits_ancillary(installed_capacity + 1));
        CHECK(pixel_is(target.pixel(8, 16), {9, 7, 0, 0},
            "Prime begins with zeroed readable feedback"));

        // Project three changes the requested extent and enables one feedback step.
        // Both the window capture and presentation target are now resized.
        CHECK(observe_project(instance,
            observation(3, Event::Move, ACQUISITION_SEED, EVENT_SEED, 48, 24), *values, error));
        const auto before_positive_step = instance.statistics();
        resized.fill(OLD_PIXEL);
        CHECK(render(instance, source, resized, WindowDrawMode::Owner, 3, error));
        const auto after_positive_step = instance.statistics();
        CHECK(after_positive_step.update_passes == before_positive_step.update_passes + 1);
        CHECK(after_positive_step.allocations == after_prime.allocations);
        CHECK(after_positive_step.allocated_bytes == after_prime.allocated_bytes);
        CHECK(ancillary_capacity(instance) == installed_capacity);
        CHECK(pixel_is(resized.pixel(8, 12), {9, 7, 64, 128},
            "resized owner advances readable feedback once"));

        // Replay and duplicate ownership are reads of the same committed state.
        const auto after_step_update_count = after_positive_step.update_passes;
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 3, error));
        CHECK(instance.statistics().update_passes == after_step_update_count);
        CHECK(instance.statistics().allocations == after_prime.allocations);
        CHECK(instance.statistics().allocated_bytes == after_prime.allocated_bytes);
        CHECK(pixel_is(target.pixel(8, 16), {9, 7, 64, 128},
            "replay preserves feedback and extent"));
        resized.fill(OLD_PIXEL);
        CHECK(render(instance, source, resized, WindowDrawMode::Owner, 3, error));
        CHECK(instance.statistics().update_passes == after_step_update_count);
        CHECK(instance.statistics().allocations == after_prime.allocations);
        CHECK(instance.statistics().allocated_bytes == after_prime.allocated_bytes);
        CHECK(pixel_is(resized.pixel(8, 12), {9, 7, 64, 128},
            "duplicate owner preserves feedback and extent"));

        // A late stage that misses its owner, followed by a bypass observation,
        // cannot resize the installed group or consume its committed feedback.
        CHECK(observe_project(instance, observation(4, Event::Move), *values, error));
        const auto late_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(late_stage && late_stage->tick == 4);
        const auto after_late_project = instance.statistics();
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 3, error));
        CHECK(instance.statistics().update_passes == after_late_project.update_passes);
        CHECK(instance.statistics().allocations == after_prime.allocations);
        CHECK(instance.statistics().allocated_bytes == after_prime.allocated_bytes);
        CHECK(pixel_is(target.pixel(8, 16), {9, 7, 64, 128}, "late missed stage cannot alter storage"));

        auto bypass = observation(5, Event::Move);
        bypass.flags |= HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
        CHECK(observe_only(instance, bypass, *values, error));
        CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        const auto after_bypass = instance.statistics();
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 5, error));
        CHECK(instance.statistics().update_passes == after_bypass.update_passes);
        CHECK(instance.statistics().allocations == after_prime.allocations);
        CHECK(instance.statistics().allocated_bytes == after_prime.allocated_bytes);
        target.fill(OLD_PIXEL);
        CHECK(!render(instance, source, target, WindowDrawMode::Replay, 3, error));
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL, "bypass revokes replay without mutating storage"));
        CHECK(observe_project(instance,
            observation(6, Event::Move, ACQUISITION_SEED, EVENT_SEED, 48, 24), *values, error));
        const auto before_second_step = instance.statistics();
        resized.fill(OLD_PIXEL);
        CHECK(render(instance, source, resized, WindowDrawMode::Owner, 6, error));
        const auto after_second_step = instance.statistics();
        CHECK(after_second_step.update_passes == before_second_step.update_passes + 1);
        CHECK(after_second_step.allocations == after_prime.allocations);
        CHECK(after_second_step.allocated_bytes == after_prime.allocated_bytes);
        CHECK(pixel_is(resized.pixel(8, 12), {9, 7, 128, 255},
            "new owner advances feedback from the prior committed value"));
        resized.fill(OLD_PIXEL);
        CHECK(render(instance, source, resized, WindowDrawMode::Replay, 6, error));
        CHECK(instance.statistics().update_passes == after_second_step.update_passes);
        CHECK(pixel_is(resized.pixel(8, 12), {9, 7, 128, 255},
            "replay does not advance the second feedback step"));
        CHECK(render(instance, source, resized, WindowDrawMode::Owner, 6, error));
        CHECK(instance.statistics().update_passes == after_second_step.update_passes);
        CHECK(pixel_is(resized.pixel(8, 12), {9, 7, 128, 255},
            "duplicate owner does not advance the second feedback step"));

        Instance failed;
        CHECK(failed.initialize(program, 32, 32, error));
        CHECK(observe_project(failed, observation(1, Event::Open), *values, error));
        target.fill(OLD_PIXEL);
        texture_probe::fail_next = true;
        CHECK(!render(failed, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(!std::exchange(texture_probe::fail_next, false));
        CHECK(error.starts_with("allocating first-owner texture"));
        CHECK(texture_probe::rejected_name > 0 &&
            !glIsTexture(static_cast<GLuint>(texture_probe::rejected_name)));
        CHECK(failed.statistics().allocated_bytes == 0);
        CHECK(failed.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL, "failed first storage leaves publication target untouched"));
    }

    void canonical_receipt_policy() {
        using hyprimate::shader::canonical_receipt_viewport;
        CHECK(canonical_receipt_viewport(true, false, 0));
        CHECK(canonical_receipt_viewport(true, false, 1));
        CHECK(canonical_receipt_viewport(true, false, 2));
        CHECK(canonical_receipt_viewport(true, false, 3));
        CHECK(!canonical_receipt_viewport(false, true, 3));
        CHECK(!canonical_receipt_viewport(true, true, 0));
        CHECK(!canonical_receipt_viewport(true, true, 1));
        CHECK(!canonical_receipt_viewport(true, true, 2));
        CHECK(canonical_receipt_viewport(true, true, 3));
        using hyprimate::shader::mapped_worker_isolated_sampling;
        CHECK(!mapped_worker_isolated_sampling(false, 3, false));
        CHECK(!mapped_worker_isolated_sampling(true, 0, false));
        CHECK(!mapped_worker_isolated_sampling(true, 1, false));
        CHECK(!mapped_worker_isolated_sampling(true, 2, false));
        CHECK(!mapped_worker_isolated_sampling(true, 3, true));
        CHECK(mapped_worker_isolated_sampling(true, 3, false));
    }

    void cropped_receipt_viewport(const std::string &wasm, SourceImage &source) {
        auto package = make_package(wasm);
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = vec4(hypr_window_uv(), hypr_target_size.x / 64.0, 1.0) * vertex_tint.a;
            }
        )";
        const auto values = parameter_values(package);
        std::string error;
        Program program;
        CHECK(values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        Instance instance;
        TargetImage full(32, 32), cropped(32, 32);
        if (!values || !full.valid || !cropped.valid || !instance.initialize(program, 32, 32, error)) {
            CHECK(false);
            return;
        }
        full.target.domain = cropped.target.domain = {0.F, 0.F, 0.8F, 0.9F};
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(render(instance, source, full, WindowDrawMode::Owner, 1, error));
        const auto committed = full.pixel(12, 16);
        CHECK(pixel_is(committed, {80, 118, 128, 255}, "full pose reads expected receipt uniforms"));
        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));

        cropped.target.origin_x = 4;
        cropped.target.origin_y = 7;
        cropped.target.width = cropped.target.height = 16;
        cropped.target.final_viewport = Clip{-4, -1, 32, 32};
        cropped.fill(OLD_PIXEL);
        CHECK(render(instance, source, cropped, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(cropped.pixel(8, 15), committed, "cropped replay retains selected viewport math"));
        CHECK(pixel_is(cropped.pixel(3, 15), OLD_PIXEL, "viewport cannot write left of physical target"));
        CHECK(pixel_is(cropped.pixel(8, 6), OLD_PIXEL, "viewport cannot clear below physical target"));
        CHECK(pixel_is(cropped.pixel(20, 15), OLD_PIXEL, "viewport cannot write right of physical target"));
    }

    void physical_viewport_replay(const std::string &wasm, SourceImage &source) {
        auto package = make_package(wasm);
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                vec2 uv = hypr_physical_window_uv();
                color = vec4(uv.x >= 0.0 && uv.x <= 1.0 ? 1.0 : 0.0,
                             uv.y >= 0.0 && uv.y <= 1.0 ? 1.0 : 0.0, 0.0, 1.0) * vertex_tint.a;
            }
        )";
        const auto values = parameter_values(package);
        std::string error;
        Program program;
        CHECK(values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        Instance instance;
        TargetImage full(32, 32), cropped(32, 32);
        if (!values || !full.valid || !cropped.valid || !instance.initialize(program, 32, 32, error)) {
            CHECK(false);
            return;
        }
        const PhysicalPlacement placement{{100.F, 120.F},
            {108.5000152587890625F, 135.5000152587890625F, 10.000001F, 5.000001F}};
        full.target.physical_placement = cropped.target.physical_placement = placement;
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(render(instance, source, full, WindowDrawMode::Owner, 1, error));
        const auto upper_left = full.pixel(8, 15);
        const auto upper_right = full.pixel(9, 15);
        const auto lower_left = full.pixel(8, 16);
        const auto lower_right = full.pixel(9, 16);
        CHECK(pixel_is(upper_left, {0, 0, 0, 255}, "physical coordinates outside both fractional edges"));
        CHECK(pixel_is(upper_right, {255, 0, 0, 255}, "physical coordinates inside fractional x edge"));
        CHECK(pixel_is(lower_left, {0, 255, 0, 255}, "physical coordinates inside fractional y edge"));
        CHECK(pixel_is(lower_right, {255, 255, 0, 255}, "physical coordinates inside both fractional edges"));
        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
        cropped.target.origin_x = 4;
        cropped.target.origin_y = 7;
        cropped.target.width = cropped.target.height = 16;
        cropped.target.final_viewport = Clip{-4, -1, 32, 32};
        cropped.fill(OLD_PIXEL);
        CHECK(render(instance, source, cropped, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(cropped.pixel(8, 15), upper_left, "clipped replay outside both edges"));
        CHECK(pixel_is(cropped.pixel(9, 15), upper_right, "clipped replay inside x edge"));
        CHECK(pixel_is(cropped.pixel(8, 16), lower_left, "clipped replay inside y edge"));
        CHECK(pixel_is(cropped.pixel(9, 16), lower_right, "clipped replay inside both edges"));
        CHECK(pixel_is(cropped.pixel(3, 16), OLD_PIXEL, "clipped replay stays within target"));
        cropped.target.final_viewport = Clip{2, 3, 28, 28};
        cropped.fill(OLD_PIXEL);
        CHECK(render(instance, source, cropped, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(cropped.pixel(8, 15), upper_left, "offset replay outside both edges"));
        CHECK(pixel_is(cropped.pixel(9, 15), upper_right, "offset replay inside x edge"));
        CHECK(pixel_is(cropped.pixel(8, 16), lower_left, "offset replay inside y edge"));
        CHECK(pixel_is(cropped.pixel(9, 16), lower_right, "offset replay inside both edges"));
    }

    void lifecycle_input_projection(const std::string &wasm, SourceImage &source) {
        auto package = make_package(wasm);
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = vec4(hypr_window_body.x / 16.0, hypr_window_goal_body.x / 32.0,
                    hypr_window_cursor_valid && hypr_drag_velocity_valid ?
                        (hypr_window_cursor.x + hypr_drag_velocity.x) / 32.0 : 0.0, 1.0)
                    * vertex_tint.a;
            }
        )";
        const auto values = parameter_values(package);
        std::string error;
        Program program;
        CHECK(values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        Instance instance;
        TargetImage target(32, 32);
        if (!values || !target.valid || !instance.initialize(program, 32, 32, error)) {
            CHECK(false);
            return;
        }
        auto first = observation(1, Event::Open);
        first.body[0] = 4;
        first.goal_body[0] = 16;
        first.pointer[0] = 12;
        first.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE;
        std::copy(std::begin(first.body), std::end(first.body), std::begin(first.motion_from_body));
        std::copy(std::begin(first.body), std::end(first.body), std::begin(first.motion_body));
        std::copy(std::begin(first.capture), std::end(first.capture), std::begin(first.motion_from_capture));
        std::copy(std::begin(first.capture), std::end(first.capture), std::begin(first.motion_capture));
        first.motion_body[0] += 4;
        first.sample_s = .5;
        double xy[2]{};
        CHECK(hyprimate_window_local_cursor(&first, xy) && xy[0] == 8);
        CHECK(hyprimate_window_drag_velocity(&first, xy) && xy[0] == 8);
        CHECK(observe_project(instance, first, *values, error));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {64, 128, 128, 255}, "Project inputs reach raster"));
        auto second = observation(2, Event::Move);
        second.flags &= ~HYPRIMATE_WINDOW_POINTER_VALID;
        second.pointer[0] = second.pointer[1] = 0;
        second.sample_s = .5;
        CHECK(!hyprimate_window_local_cursor(&second, xy) && xy[0] == 0 && xy[1] == 0);
        CHECK(hyprimate_window_drag_velocity(&second, xy) && xy[0] == 0 && xy[1] == 0);
        second.sample_s = 0;
        CHECK(!hyprimate_window_drag_velocity(&second, xy) && xy[0] == 0 && xy[1] == 0);
        CHECK(observe_project(instance, second, *values, error));
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {64, 128, 128, 255}, "replay retains Project inputs"));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 0, 255}, "missing inputs stay invalid and zero"));
        auto validity_package = make_package(wasm);
        validity_package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = vec4(hypr_window_cursor_valid ? 1.0 : 0.0,
                    hypr_drag_velocity_valid ? 1.0 : 0.0, 0.0, 1.0) * vertex_tint.a;
            }
        )";
        Program validity_program;
        CHECK(validity_program.initialize_window(std::move(validity_package), *values, error, eglGetProcAddress));
        Instance validity;
        CHECK(validity.initialize(validity_program, 32, 32, error));
        CHECK(observe_project(validity, first, *values, error));
        CHECK(render(validity, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {255, 255, 0, 255}, "validity-only uniforms request inputs"));
        auto unused_package = make_package(wasm);
        Program unused_program;
        CHECK(unused_program.initialize_window(std::move(unused_package), *values, error, eglGetProcAddress));
        Instance unused;
        CHECK(unused.initialize(unused_program, 32, 32, error));
        CHECK(observe_project(unused, first, *values, error));
        const auto *unused_pose = unused.window_pose(WindowPoseSelection::Staged);
        CHECK(unused_pose && unused_pose->frame.window_body[0] == 0 &&
            !unused_pose->frame.window_cursor_valid && !unused_pose->frame.drag_velocity_valid);
    }

    void clipped_receipt_point_raster(const std::string &wasm, SourceImage &source) {
        auto package = make_package(wasm);
        package.meshes[0].primitive = Primitive::Points;
        package.passes.back().vertex = R"(
            in highp vec2 position;
            in highp vec4 vertex_color;
            out highp vec2 hypr_uv;
            out highp vec4 vertex_tint;
            void main() {
                gl_Position = vec4(vec2(0.95, 0.0) + position * 0.01, 0.0, 1.0);
                gl_PointSize = 8.0;
                hypr_uv = position * 0.5 + 0.5;
                vertex_tint = vertex_color;
            }
        )";
        const auto values = parameter_values(package);
        std::string error;
        Program program;
        CHECK(values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        Instance instance;
        TargetImage target(32, 32);
        if (!values || !target.valid || !instance.initialize(program, 32, 32, error)) {
            CHECK(false);
            return;
        }
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        target.target.final_viewport = Clip{6, 8, 8, 16};
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(13, 16), {128, 0, 0, 128}, "point reaches the viewport edge"));
        CHECK(pixel_is(target.pixel(14, 16), {0, 0, 0, 0}, "point cannot cross the selected receipt"));
    }

#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    void smoke_live_timing(const std::string &wasm, SourceImage &source, bool enabled) {
        const auto *setting = std::getenv("HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS");
        CHECK(enabled ? setting && std::string_view{setting} == "timing" : setting == nullptr);
        auto package = make_first_owner_extent_package(wasm);
        package.events.push_back(Event::Close);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        Instance instance;
        TargetImage target(32, 32);
        std::string error;
        if (!program.initialize_window(std::move(package), *values, error, eglGetProcAddress) ||
            !instance.initialize(program, 32, 32, error) || !target.valid) {
            std::fprintf(stderr, "live timing fixture setup: %s\n", error.c_str());
            CHECK(false);
            return;
        }
        FILE *log = std::tmpfile();
        const int saved = dup(STDERR_FILENO);
        if (!log || saved < 0 || dup2(fileno(log), STDERR_FILENO) < 0) {
            if (saved >= 0) close(saved);
            if (log) std::fclose(log);
            CHECK(false);
            return;
        }
        auto draw_owner = [&](std::uint64_t tick) {
            finish_probe::calls = 0;
            finish_probe::active = true;
            const bool ok = render(instance, source, target, WindowDrawMode::Owner, tick, error);
            finish_probe::active = false;
            CHECK(ok);
            return finish_probe::calls;
        };
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(draw_owner(1) == 0);
        for (std::uint64_t tick = 2; tick <= 7; ++tick) {
            auto input = observation(tick, Event::Close);
            input.previous_event = tick == 2 ? HYPRIMATE_OPEN : HYPRIMATE_CLOSE;
            CHECK(observe_project(instance, input, *values, error));
            const auto finishes = draw_owner(tick);
            CHECK(finishes == (enabled && tick <= 5 ? (tick == 2 ? 2U : 4U) : 0U));
            if (tick == 2) {
                const auto pixel = target.pixel(8, 16);
                const auto before = instance.statistics();
                finish_probe::calls = 0;
                finish_probe::active = true;
                CHECK(render(instance, source, target, WindowDrawMode::Replay, tick, error));
                finish_probe::active = false;
                CHECK(finish_probe::calls == 0);
                CHECK(target.pixel(8, 16) == pixel);
                CHECK(instance.statistics().update_passes == before.update_passes);
            }
        }
        std::fflush(stderr);
        dup2(saved, STDERR_FILENO);
        close(saved);
        std::rewind(log);
        std::string output;
        char buffer[1024];
        while (const auto n = std::fread(buffer, 1, sizeof(buffer), log)) output.append(buffer, n);
        std::fclose(log);
        auto count = [&](std::string_view needle) {
            unsigned found = 0;
            for (std::size_t pos = 0; (pos = output.find(needle, pos)) != std::string::npos;
                 pos += needle.size()) ++found;
            return found;
        };
        CHECK(count("smoke-live-frame number=") == (enabled ? 4U : 0U));
        CHECK(count("smoke-live-composite ") == (enabled ? 4U : 0U));
        CHECK(count("smoke-live-update ran=0") == (enabled ? 1U : 0U));
        CHECK(count("smoke-live-update ran=1") == (enabled ? 3U : 0U));
        CHECK(count("smoke-live-first-owner ") == (enabled ? 4U : 0U));
    }

    void diagnostic_committed_replay(const std::string &wasm, SourceImage &source) {
        auto package = make_first_owner_extent_package(wasm);
        package.window_lifecycle->gpu_update.reset();
        package.textures[0].first_owner_extent = false;
        Pass update;
        update.name = "pressure";
        update.phase = Phase::Update;
        update.vertex = default_vertex();
        update.fragment = R"(
            uniform highp sampler2D previous;
            layout(location = 0) out highp vec4 color;
            void main() { color = 0.5 * texture(previous, hypr_uv) + vec4(0.125, 0.0, 0.0, 0.5); }
        )";
        update.inputs = {Binding{"previous", Ref{ResourceKind::Texture, 0, Side::Read}}};
        update.outputs = {Ref{ResourceKind::Texture, 0, Side::Write}};
        update.iterations = 22;
        update.clear = false;
        auto other_update = update;
        other_update.name = "other_solver";
        other_update.iterations = 5;
        package.passes[3] = std::move(update);
        package.passes.insert(package.passes.begin() + 4, std::move(other_update));
        auto &final = package.passes.back();
        final.mesh = -1;
        final.vertex = default_vertex();
        final.fragment = R"(
            uniform highp sampler2D history;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(history, hypr_uv); }
        )";
        final.inputs = {Binding{"history", Ref{ResourceKind::Texture, 0, Side::Read}}};
        auto alternate = package;
        alternate.path = "different/package/path";
        alternate.passes.back().fragment = R"(
            uniform highp sampler2D history;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(history, hypr_uv).grba; }
        )";
        auto incompatible = alternate;
        incompatible.parameters[0].maximum = 256.0;
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        std::string error;
        Program original, other, rejected;
        const bool prepared = original.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            other.initialize_window(std::move(alternate), *values, error, eglGetProcAddress) &&
            rejected.initialize_window(std::move(incompatible), *values, error, eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare diagnostic replay: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;
        Instance instance;
        TargetImage target(32, 32);
        CHECK(target.valid);
        if (!target.valid || !instance.initialize(original, 32, 32, error)) {
            CHECK(false);
            return;
        }
        if (!observe_project(instance, observation(1, Event::Open), *values, error)) return;
        instance.diagnostic_timing(true);
        if (!render(instance, source, target, WindowDrawMode::Owner, 1, error)) {
            CHECK(false);
            return;
        }
        const auto timing = instance.diagnostic_timing();
        CHECK(timing.pressure_draws == 22);
        CHECK(timing.other_solver_draws == 5);
        CHECK(timing.solver_draws == 27);
        CHECK(timing.composite_draws == 1);
        const auto original_pixel = target.pixel(16, 16);
        CHECK(pixel_is(original_pixel, {64, 0, 0, 255}, "diagnostic committed owner"));
        Values committed;
        CHECK(instance.diagnostic_committed_values(committed));
        const auto stats = instance.statistics();
        const auto wasm_stats = instance.wasm_statistics();
        if (!observe_project(instance, observation(2, Event::Move), *values, error)) return;
        const auto staged_stats = instance.statistics();
        const auto staged_wasm_stats = instance.wasm_statistics();
        GLint framebuffer = 0, program = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        CHECK(instance.diagnostic_replay(other, source.source, target.target, 1, true, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 64, 0, 255}, "alternate samples committed history"));
        CHECK(instance.diagnostic_replay_timing().composite_draws == 1);
        CHECK(instance.diagnostic_replay(original, source.source, target.target, 1, true, error));
        CHECK(target.pixel(16, 16) == original_pixel);
        CHECK(instance.diagnostic_replay(other, source.source, target.target, 1, false, error));
        CHECK(pixel_is(target.pixel(16, 16), {0, 64, 0, 255}, "visual-only alternate samples committed history"));
        CHECK(instance.diagnostic_replay_timing().solver_draws == 0);
        CHECK(instance.diagnostic_replay_timing().composite_draws == 0);
        CHECK(instance.diagnostic_replay(original, source.source, target.target, 1, false, error));
        CHECK(target.pixel(16, 16) == original_pixel);
        CHECK(instance.diagnostic_replay_timing().composite_draws == 0);
        Values after;
        CHECK(instance.diagnostic_committed_values(after));
        CHECK(after == committed);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) &&
            instance.window_pose(WindowPoseSelection::Committed)->tick == 1);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) &&
            instance.window_pose(WindowPoseSelection::Staged)->tick == 2);
        CHECK(instance.statistics().draws == staged_stats.draws);
        CHECK(instance.statistics().update_passes == staged_stats.update_passes);
        CHECK(instance.statistics().render_passes == staged_stats.render_passes);
        CHECK(instance.statistics().upload_bytes == staged_stats.upload_bytes);
        CHECK(instance.wasm_statistics().host_calls == staged_wasm_stats.host_calls);
        CHECK(instance.diagnostic_timing().solver_draws == timing.solver_draws);
        CHECK(instance.diagnostic_timing().clear_wall_ms == timing.clear_wall_ms);
        CHECK(instance.diagnostic_timing().composite_wall_ms == timing.composite_wall_ms);
        GLint restored_framebuffer = 0, restored_program = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &restored_framebuffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &restored_program);
        CHECK(restored_framebuffer == framebuffer);
        CHECK(restored_program == program);
        target.fill(OLD_PIXEL);
        CHECK(!instance.diagnostic_replay(rejected, source.source, target.target, 1, true, error));
        CHECK(target.pixel(16, 16) == OLD_PIXEL);
        CHECK(instance.statistics().draws == staged_stats.draws);
        CHECK(instance.wasm_statistics().host_calls == staged_wasm_stats.host_calls);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(instance.diagnostic_timing().solver_draws == 27);
        CHECK(instance.statistics().draws == stats.draws + 28);
        CHECK(instance.wasm_statistics().host_calls >= wasm_stats.host_calls);
    }
    void diagnostic_solver_trials(const std::string &wasm, SourceImage &source) {
        auto package = make_first_owner_extent_package(wasm);
        auto different_defaults = package;
        auto incompatible = package;
        incompatible.parameters[0].maximum = 254;
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        auto alternate_values = *values;
        alternate_values[3].integer = 4;
        Program program, alternate_program, rejected_program;
        std::string error;
        if (!program.initialize_window(std::move(package), *values, error, eglGetProcAddress) ||
            !alternate_program.initialize_window(std::move(different_defaults), alternate_values, error, eglGetProcAddress) ||
            !rejected_program.initialize_window(std::move(incompatible), *values, error, eglGetProcAddress)) {
            CHECK(false); return;
        }
        Instance canonical, control, first, second, rejected;
        TargetImage owner_target(32, 32), control_target(32, 32), a_target(32, 32), b_target(32, 32);
        if (!owner_target.valid || !control_target.valid || !a_target.valid || !b_target.valid ||
            !canonical.initialize(program, 32, 32, error) ||
            !control.initialize(program, 32, 32, error) ||
            !first.initialize(program, 32, 32, error) ||
            !second.initialize(alternate_program, 32, 32, error) ||
            !rejected.initialize(rejected_program, 32, 32, error)) {
            CHECK(false); return;
        }
        for (auto *instance : {&canonical, &control}) {
            auto &target = instance == &canonical ? owner_target : control_target;
            CHECK(observe_project(*instance, observation(1, Event::Open), *values, error));
            CHECK(observe_project(*instance, observation(2, Event::Move), *values, error));
            CHECK(render(*instance, source, target, WindowDrawMode::Owner, 2, error));
            CHECK(observe_project(*instance, observation(3, Event::Move), *values, error));
        }
        DiagnosticSolverSample rejected_sample;
        CHECK(!rejected.diagnostic_solver_reset(canonical, 3, error));
        CHECK(!rejected.diagnostic_solver_sample(source.source, a_target.target, rejected_sample, error, false));
        const auto before = canonical.statistics();
        DiagnosticTextureImage original, copied, updated, opposite, after;
        CHECK(canonical.diagnostic_solver_read_texture("history", original, error));
        {
            constexpr std::array<GLenum, 4> pack_names{GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH,
                GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
            std::array<GLint, 4> prior_pack{}, restored_pack{};
            GLint prior_read = 0, prior_draw = 0, prior_pbo = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prior_read);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prior_draw);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &prior_pbo);
            for (std::size_t i = 0; i < pack_names.size(); ++i)
                glGetIntegerv(pack_names[i], &prior_pack[i]);
            GLuint pbo = 0;
            glGenBuffers(1, &pbo);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
            glBufferData(GL_PIXEL_PACK_BUFFER, 4096, nullptr, GL_STREAM_READ);
            glPixelStorei(GL_PACK_ALIGNMENT, 8);
            glPixelStorei(GL_PACK_ROW_LENGTH, 16);
            glPixelStorei(GL_PACK_SKIP_ROWS, 2);
            glPixelStorei(GL_PACK_SKIP_PIXELS, 3);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, owner_target.target.framebuffer);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b_target.target.framebuffer);
            CHECK(canonical.diagnostic_solver_read_texture("history", copied, error));
            CHECK(first.diagnostic_solver_reset(canonical, 3, error));
            CHECK(!first.diagnostic_solver_read_texture("missing", copied, error));
            GLint read = 0, draw = 0, bound_pbo = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &bound_pbo);
            for (std::size_t i = 0; i < pack_names.size(); ++i)
                glGetIntegerv(pack_names[i], &restored_pack[i]);
            CHECK(read == static_cast<GLint>(owner_target.target.framebuffer));
            CHECK(draw == static_cast<GLint>(b_target.target.framebuffer));
            CHECK(bound_pbo == static_cast<GLint>(pbo));
            CHECK((restored_pack == std::array<GLint, 4>{8, 16, 2, 3}));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, prior_read);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prior_draw);
            for (std::size_t i = 0; i < pack_names.size(); ++i)
                glPixelStorei(pack_names[i], prior_pack[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, prior_pbo);
            glDeleteBuffers(1, &pbo);
        }
        CHECK(first.diagnostic_solver_reset(canonical, 3, error));
        CHECK(first.diagnostic_solver_read_texture("history", copied, error));
        CHECK(copied.pixels == original.pixels && copied.other_pixels == original.other_pixels &&
            copied.read_side == original.read_side);
        CHECK(second.diagnostic_solver_reset(canonical, 3, error));
        GLint framebuffer = 0, program_binding = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_binding);
        DiagnosticSolverSample a, b;
        finish_probe::calls = 0;
        finish_probe::active = true;
        CHECK(first.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
        finish_probe::active = false;
        CHECK(finish_probe::calls == 0);
        CHECK(!a.timing_measured && a.tick == 3 && a.update_draws == 1 && a.composite_draws == 1);
        CHECK(first.diagnostic_solver_read_texture("history", updated, error));
        CHECK(updated.read_side != original.read_side && updated.pixels != original.pixels);
        CHECK(second.diagnostic_solver_sample(source.source, b_target.target, b, error, false));
        CHECK(second.diagnostic_solver_read_texture("history", opposite, error));
        CHECK(updated.pixels == opposite.pixels && updated.other_pixels == opposite.other_pixels &&
            updated.read_side == opposite.read_side);
        CHECK(a_target.pixel(16, 16) == b_target.pixel(16, 16));
        CHECK(second.diagnostic_solver_reset(canonical, 3, error));
        CHECK(first.diagnostic_solver_reset(canonical, 3, error));
        CHECK(second.diagnostic_solver_sample(source.source, b_target.target, b, error, false));
        CHECK(first.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
        CHECK(first.diagnostic_solver_read_texture("history", copied, error));
        CHECK(copied.pixels == updated.pixels && copied.other_pixels == updated.other_pixels &&
            copied.read_side == updated.read_side);
        CHECK(first.diagnostic_solver_reset(canonical, 3, error));
        finish_probe::calls = 0;
        finish_probe::active = true;
        CHECK(first.diagnostic_solver_sample(source.source, a_target.target, a, error, true));
        finish_probe::active = false;
        CHECK(finish_probe::calls == 4);
        CHECK(a.timing_measured && a.update_draws == 1 && a.composite_draws == 1);
        CHECK(!first.diagnostic_solver_reset(canonical, 99, error));
        CHECK(!first.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
        CHECK(!first.diagnostic_solver_read_texture("history", copied, error));
        CHECK(first.diagnostic_solver_reset(canonical, 3, error));
        Source aliased = source.source;
        aliased.texture = a_target.target.texture;
        CHECK(!first.diagnostic_solver_sample(aliased, a_target.target, a, error, false));
        CHECK(!first.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
        CHECK(canonical.diagnostic_solver_read_texture("history", after, error));
        CHECK(after.pixels == original.pixels && after.other_pixels == original.other_pixels &&
            after.read_side == original.read_side);
        CHECK(canonical.statistics().draws == before.draws);
        CHECK(canonical.window_pose(WindowPoseSelection::Committed)->tick == 2);
        CHECK(canonical.window_pose(WindowPoseSelection::Staged)->tick == 3);
        GLint restored_framebuffer = 0, restored_program = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &restored_framebuffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &restored_program);
        CHECK(restored_framebuffer == framebuffer && restored_program == program_binding);
        CHECK(render(canonical, source, owner_target, WindowDrawMode::Owner, 3, error));
        CHECK(render(control, source, control_target, WindowDrawMode::Owner, 3, error));
        CHECK(owner_target.pixel(16, 16) == control_target.pixel(16, 16));
        CHECK(canonical.diagnostic_solver_read_texture("history", after, error));
        CHECK(control.diagnostic_solver_read_texture("history", opposite, error));
        CHECK(after.pixels == opposite.pixels && after.other_pixels == opposite.other_pixels &&
            after.read_side == opposite.read_side);
        CHECK(observe_project(canonical, observation(4, Event::Move), *values, error));
        CHECK(observe_project(control, observation(4, Event::Move), *values, error));
        CHECK(first.diagnostic_solver_reset(canonical, 4, error));
        CHECK(first.diagnostic_solver_read_texture("history", copied, error));
        CHECK(copied.pixels == after.pixels && copied.other_pixels == after.other_pixels &&
            copied.read_side == after.read_side);
        CHECK(first.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
        CHECK(first.diagnostic_solver_read_texture("history", updated, error));
        CHECK(render(control, source, control_target, WindowDrawMode::Owner, 4, error));
        CHECK(control.diagnostic_solver_read_texture("history", opposite, error));
        CHECK(updated.pixels == opposite.pixels && updated.other_pixels == opposite.other_pixels &&
            updated.read_side == opposite.read_side);
        CHECK(a_target.pixel(16, 16) == control_target.pixel(16, 16));
        {
            auto buffered = make_package(wasm);
            const auto buffered_values = parameter_values(buffered);
            Program buffered_program;
            Instance buffered_owner, buffered_scratch;
            CHECK(buffered_values.has_value());
            if (buffered_values &&
                buffered_program.initialize_window(std::move(buffered), *buffered_values, error, eglGetProcAddress) &&
                buffered_owner.initialize(buffered_program, 32, 32, error) &&
                buffered_scratch.initialize(buffered_program, 32, 32, error)) {
                CHECK(observe_project(buffered_owner, observation(1, Event::Open), *buffered_values, error));
                CHECK(render(buffered_owner, source, owner_target, WindowDrawMode::Owner, 1, error));
                CHECK(observe_project(buffered_owner, observation(2, Event::Move), *buffered_values, error));
                CHECK(!buffered_scratch.diagnostic_solver_reset(buffered_owner, 2, error));
                CHECK(!buffered_scratch.diagnostic_solver_sample(source.source, a_target.target, a, error, false));
            } else {
                CHECK(false);
            }
        }
    }
#endif

    void owned_update_tail(const std::string &wasm, SourceImage &source, TargetImage &target) {
        auto package = make_package(wasm);
        package.textures = {Texture{.name = "history", .ping_pong = true}};
        Pass update;
        update.name = "history";
        update.phase = Phase::Update;
        update.vertex = default_vertex();
        update.fragment = R"(
            uniform highp sampler2D previous;
            uniform highp sampler2D borrowed_source;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = 0.5 * (texture(previous, hypr_uv) + texture(borrowed_source, hypr_uv));
            }
        )";
        update.inputs = {
            Binding{"previous", Ref{ResourceKind::Texture, 0, Side::Read}},
            Binding{"borrowed_source", Ref{ResourceKind::Source, 0, Side::Single}},
        };
        update.outputs = {Ref{ResourceKind::Texture, 0, Side::Write}};
        update.clear = false;
        package.passes.insert(package.passes.begin() + 3, std::move(update));
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            uniform highp sampler2D history;
            layout(location = 0) out highp vec4 color;
            void main() { color = vertex_tint * texture(history, hypr_uv); }
        )";
        package.passes.back().inputs = {
            Binding{"history", Ref{ResourceKind::Texture, 0, Side::Read}},
        };
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare owned update package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        if (!observe_project(instance, observation(1, Event::Open), *values, error)) return;
        const auto after_project = instance.statistics().update_passes;
        source.set({200, 40, 20, 255});
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(instance.statistics().update_passes == after_project + 1);
        CHECK(pixel_is(target.pixel(12, 16), {100, 20, 10, 128}, "owner runs source-fed update before render"));

        auto tick2 = observation(2, Event::Move);
        CHECK(observe_project(instance, tick2, *values, error));
        const auto after_second_project = instance.statistics().update_passes;
        source.set({20, 200, 60, 255});
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
        CHECK(instance.statistics().update_passes == after_second_project);
        CHECK(pixel_is(target.pixel(12, 16), {100, 20, 10, 128}, "replay does not consume staged update"));

        target.fill(OLD_PIXEL);
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(instance.statistics().update_passes == after_second_project);
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL, "stale owner leaves final target untouched"));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(instance.statistics().update_passes == after_second_project + 1);
        CHECK(pixel_is(target.pixel(12, 16), {60, 110, 35, 192}, "new owner commits next ping-pong color"));

        auto tick3 = observation(3, Event::Move);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(instance.statistics().update_passes == after_second_project + 1);
        CHECK(pixel_is(target.pixel(12, 16), {60, 110, 35, 192}, "duplicate owner redraws without advancing feedback"));
        CHECK(observe_project(instance, tick3, *values, error));
        const auto after_third_project = instance.statistics().update_passes;
        const auto valid_source_texture = source.source.texture;
        source.source.texture = target.target.texture;
        target.target.private_clip = Clip{0, 0, 16, 32};
        target.fill(OLD_PIXEL);
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 3, error));
        CHECK(error == "invalid or aliased borrowed shader texture/framebuffer");
        CHECK(instance.statistics().update_passes == after_third_project);
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL, "invalid borrowed source leaves target untouched"));
        source.source.texture = valid_source_texture;

        draw_probe::fail_next = true;
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 3, error));
        CHECK(!std::exchange(draw_probe::fail_next, false));
        CHECK(error.starts_with("executing native shader pass"));
        CHECK(instance.statistics().update_passes == after_third_project);
        CHECK(pixel_is(target.pixel(12, 16), OLD_PIXEL, "failed feedback leaves final target untouched"));
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        target.target.private_clip.reset();
        CHECK(!render(instance, source, target, WindowDrawMode::Replay, 2, error));
    }
    void owned_field_feedback(const std::string &wasm, SourceImage &source, TargetImage &target,
        hyprimate::compute::Backend backend) {
        auto package = make_field_feedback_package(wasm);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;

        EGLContext context = eglGetCurrentContext();
        const hyprimate::compute::GlResolver compute_resolver{
            .resolve = compute_probe::resolve,
            .is_current = compute_probe::current,
            .owner = static_cast<void *>(&context),
        };
        Program program;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress, compute_resolver, backend);
        if (!prepared) std::fprintf(stderr, "prepare lifecycle field package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return;

        Instance instance, sibling;
        const int failures_before_instances = g_failures;
        CHECK(instance.initialize(program, 32, 32, error));
        CHECK(sibling.initialize(program, 32, 32, error));
        if (g_failures != failures_before_instances) return;
        TargetImage sibling_target(32, 32);
        CHECK(sibling_target.valid);
        if (!sibling_target.valid) return;

        const auto same_compute_transfers = [](const hyprimate::compute::Statistics &a,
            const hyprimate::compute::Statistics &b) {
            return a.upload_bytes == b.upload_bytes && a.copy_bytes == b.copy_bytes &&
                   a.readback_bytes == b.readback_bytes;
        };
        const auto route_dispatches = [backend](const hyprimate::compute::Statistics &stats) {
            return backend == hyprimate::compute::Backend::Native
                ? stats.native_dispatches : stats.slibs_dispatches;
        };
        const auto other_dispatches = [backend](const hyprimate::compute::Statistics &stats) {
            return backend == hyprimate::compute::Backend::Native
                ? stats.slibs_dispatches : stats.native_dispatches;
        };
        const auto project_only = instance.compute_statistics();
        const auto buffer_uploads = upload_probe::calls;
        CHECK(project_only.upload_bytes == 0 && project_only.copy_bytes == 0 &&
            project_only.readback_bytes == 0);

        // The guest's second Project disables stepping; its authorized owner
        // primes the field, which must render its zeroed value.
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(observe_project(instance, observation(2, Event::Move), *values, error));
        CHECK(same_compute_transfers(project_only, instance.compute_statistics()));
        CHECK(upload_probe::calls == buffer_uploads);
        const auto before_prime = instance.compute_statistics();
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
        const auto primed = instance.compute_statistics();
        CHECK(route_dispatches(primed) == 0 && other_dispatches(primed) == 0);
        CHECK(same_compute_transfers(before_prime, primed));
        CHECK(upload_probe::calls == buffer_uploads);
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 0, 255},
            "a skipped owner presents the initially zeroed field"));

        // A live transform-feedback query is rejected before the staged kernel
        // can mutate its field or consume its exact owner receipt.
        CHECK(observe_project(instance, observation(3, Event::Move), *values, error));
        const auto before_query = instance.compute_statistics();
        const auto before_query_updates = instance.statistics().update_passes;
        target.fill(OLD_PIXEL);
        GLuint feedback_query = 0;
        glGenQueries(1, &feedback_query);
        glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, feedback_query);
        CHECK(glGetError() == GL_NO_ERROR);
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 3, error));
        glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
        CHECK(glGetError() == GL_NO_ERROR);
        glDeleteQueries(1, &feedback_query);
        CHECK(same_compute_transfers(before_query, instance.compute_statistics()));
        CHECK(route_dispatches(instance.compute_statistics()) == route_dispatches(before_query));
        CHECK(instance.statistics().update_passes == before_query_updates);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) &&
            instance.window_pose(WindowPoseSelection::Committed)->tick == 2);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) &&
            instance.window_pose(WindowPoseSelection::Staged)->tick == 3);
        CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL,
            "active feedback query rejects the owner before target mutation"));

        const auto before_first_step = instance.compute_statistics();
        const auto callbacks_before_first_step = compute_probe::dispatches;
        GLint prior_framebuffer = 0, prior_active_texture = 0, prior_texture = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prior_framebuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prior_active_texture);
        glActiveTexture(GL_TEXTURE3);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prior_texture);
        GLuint sentinel_texture = 0;
        glGenTextures(1, &sentinel_texture);
        glBindTexture(GL_TEXTURE_2D, sentinel_texture);
        glBindFramebuffer(GL_FRAMEBUFFER, sibling_target.target.framebuffer);
        CHECK(glGetError() == GL_NO_ERROR);
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 3, error));
        GLint restored_framebuffer = 0, restored_active_texture = 0, restored_texture = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &restored_framebuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &restored_active_texture);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &restored_texture);
        CHECK(restored_framebuffer == static_cast<GLint>(sibling_target.target.framebuffer));
        CHECK(restored_active_texture == GL_TEXTURE3);
        CHECK(restored_texture == static_cast<GLint>(sentinel_texture));
        const auto first_step = instance.compute_statistics();
        CHECK(route_dispatches(first_step) ==
            route_dispatches(before_first_step) + std::uint64_t{3});
        CHECK(other_dispatches(first_step) == 0);
        CHECK(compute_probe::dispatches == callbacks_before_first_step +
            (backend == hyprimate::compute::Backend::Native ? 3u : 0u));
        CHECK(same_compute_transfers(before_first_step, first_step));
        CHECK(upload_probe::calls == buffer_uploads);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prior_framebuffer));
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prior_texture));
        glDeleteTextures(1, &sentinel_texture);
        glActiveTexture(static_cast<GLenum>(prior_active_texture));
        CHECK(glGetError() == GL_NO_ERROR);
        CHECK(pixel_is(target.pixel(16, 16), {3, 3, 0, 255},
            "three feedback iterations apply the guest-written integer"));

        // A pending newer Project cannot change replay's committed field image;
        // neither its wrong receipt nor a duplicate receipt advances feedback.
        CHECK(observe_project(instance, observation(4, Event::Move), *values, error));
        const auto after_new_project = instance.compute_statistics();
        target.fill(OLD_PIXEL);
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, 3, error));
        CHECK(route_dispatches(instance.compute_statistics()) == route_dispatches(after_new_project));
        CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL, "wrong owner receipt leaves target untouched"));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 3, error));
        CHECK(route_dispatches(instance.compute_statistics()) == route_dispatches(after_new_project));
        CHECK(pixel_is(target.pixel(16, 16), {3, 3, 0, 255},
            "replay pins the old committed field while a newer Project is pending"));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 4, error));
        const auto skipped_again = instance.compute_statistics();
        CHECK(route_dispatches(skipped_again) == route_dispatches(after_new_project));
        CHECK(pixel_is(target.pixel(16, 16), {3, 3, 0, 255},
            "run_parameter false preserves the prior feedback value"));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 4, error));
        CHECK(route_dispatches(instance.compute_statistics()) == route_dispatches(skipped_again));
        CHECK(pixel_is(target.pixel(16, 16), {3, 3, 0, 255},
            "duplicate owner receipt does not advance feedback"));

        CHECK(observe_project(instance, observation(5, Event::Move), *values, error));
        const auto callbacks_before_second_step = compute_probe::dispatches;
        const auto before_second_step = instance.compute_statistics();
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 5, error));
        const auto second_step = instance.compute_statistics();
        CHECK(route_dispatches(second_step) == route_dispatches(before_second_step) + 3);
        CHECK(other_dispatches(second_step) == 0);
        CHECK(same_compute_transfers(project_only, second_step));
        CHECK(compute_probe::dispatches == callbacks_before_second_step +
            (backend == hyprimate::compute::Backend::Native ? 3u : 0u));
        CHECK(upload_probe::calls == buffer_uploads);
        CHECK(pixel_is(target.pixel(16, 16), {12, 12, 0, 255},
            "an odd three-iteration update continues the prior integer feedback"));
        CHECK(render(instance, source, target, WindowDrawMode::Owner, 5, error));
        CHECK(route_dispatches(instance.compute_statistics()) == route_dispatches(second_step));
        CHECK(pixel_is(target.pixel(16, 16), {12, 12, 0, 255},
            "duplicate live owner does not advance feedback"));

        // The sibling starts from its own zeroed field and cannot mutate this
        // instance's committed value.
        CHECK(observe_project(sibling, observation(1, Event::Open), *values, error));
        CHECK(observe_project(sibling, observation(2, Event::Move), *values, error));
        const auto sibling_before = sibling.compute_statistics();
        sibling_target.fill(OLD_PIXEL);
        CHECK(render(sibling, source, sibling_target, WindowDrawMode::Owner, 2, error));
        CHECK(route_dispatches(sibling.compute_statistics()) == route_dispatches(sibling_before));
        CHECK(pixel_is(sibling_target.pixel(16, 16), {0, 0, 0, 255},
            "sibling field is independently zeroed"));
        CHECK(observe_project(sibling, observation(3, Event::Move), *values, error));
        CHECK(render(sibling, source, sibling_target, WindowDrawMode::Owner, 3, error));
        CHECK(pixel_is(sibling_target.pixel(16, 16), {3, 3, 0, 255},
            "sibling advances its own feedback"));
        target.fill(OLD_PIXEL);
        CHECK(render(instance, source, target, WindowDrawMode::Replay, 5, error));
        CHECK(pixel_is(target.pixel(16, 16), {12, 12, 0, 255},
            "sibling dispatch leaves the primary field unchanged"));
        CHECK(same_compute_transfers(project_only, instance.compute_statistics()));
        CHECK(same_compute_transfers(sibling_before, sibling.compute_statistics()));
        CHECK(upload_probe::calls == buffer_uploads);

        // Inject a genuine GL_INVALID_VALUE through the private resolver path.
        // Native dispatch must fail before publishing a receipt or drawing.
        if (backend == hyprimate::compute::Backend::Native) {
            Instance failed;
            TargetImage failed_target(32, 32);
            CHECK(failed.initialize(program, 32, 32, error));
            CHECK(failed_target.valid);
            CHECK(observe_project(failed, observation(1, Event::Open), *values, error));
            CHECK(observe_project(failed, observation(2, Event::Move), *values, error));
            CHECK(render(failed, source, failed_target, WindowDrawMode::Owner, 2, error));
            const auto *committed_before_fault = failed.window_pose(WindowPoseSelection::Committed);
            CHECK(committed_before_fault && committed_before_fault->tick == 2);
            CHECK(observe_project(failed, observation(3, Event::Move), *values, error));
            const auto before_failed_step = failed.compute_statistics();
            const auto old_dispatch_calls = compute_probe::dispatches;
            failed_target.fill(OLD_PIXEL);
            compute_probe::fail_next_dispatch = true;
            CHECK(!render(failed, source, failed_target, WindowDrawMode::Owner, 3, error));
            CHECK(!compute_probe::fail_next_dispatch);
            CHECK(compute_probe::dispatches == old_dispatch_calls + 1);
            CHECK(error.find("GLES error") != std::string::npos);
            CHECK(same_compute_transfers(before_failed_step, failed.compute_statistics()));
            CHECK(glGetError() == GL_NO_ERROR);
            CHECK(route_dispatches(failed.compute_statistics()) == route_dispatches(before_failed_step));
            CHECK(failed.window_pose(WindowPoseSelection::Committed) == nullptr);
            CHECK(pixel_is(failed_target.pixel(16, 16), OLD_PIXEL,
                "failed native Update leaves its publication target untouched"));
            CHECK(!render(failed, source, failed_target, WindowDrawMode::Replay, 2, error));
            CHECK(pixel_is(failed_target.pixel(16, 16), OLD_PIXEL,
                "failed Update publishes no replayable receipt"));
        }
    }


    void lower_scene_input(const std::string &wasm, SourceImage &image, TargetImage &target) {
        auto package = make_package(wasm);
        package.blur_mask = true;
        package.window_lifecycle->blur_source = WindowBlurSource::Shape;
        package.window_lifecycle->close_blur = WindowCloseBlur::Posed;
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = vertex_tint * (hypr_lower_scene_available
                    ? texture(hypr_lower_scene, hypr_lower_scene_uv.xy + hypr_uv * hypr_lower_scene_uv.zw)
                    : vec4(0.0, 0.0, 1.0, 1.0));
            }
        )";
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
        CHECK(prepared);
        if (!prepared) return;
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        // The guest's first pose spans NDC x=[-0.9,-0.1], so sample inside it.
        if (!observe_project(instance, observation(1, Event::Open), *values, error)) return;
        CHECK(render(instance, image, target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {0, 0, 255, 255}, "absent lower scene remains unavailable"));
        TargetImage crop(2, 1);
        const std::array<Pixel, 2> pixels{{{255, 0, 0, 255}, {0, 255, 0, 255}}};
        glBindTexture(GL_TEXTURE_2D, crop.target.texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        image.source.lower_scene = crop.target.texture;
        image.source.lower_scene_uv = {0, 0, 0.1F, 1};
        CHECK(render(instance, image, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {255, 0, 0, 255}, "authorized crop reaches color draw"));
        image.source.lower_scene_uv = {0.9F, 0, 0.1F, 1};
        CHECK(render(instance, image, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {0, 255, 0, 255}, "crop UV maps window to selected pixels"));
        SourceImage shape;
        TargetImage matte(32, 32);
        const WindowMatteTarget pair{matte.target.framebuffer, matte.target.texture, &shape.source};
        CHECK(instance.render_window_pair(image.source, target.target, WindowDrawMode::Replay, 1, &pair, error));
        CHECK(pixel_is(target.pixel(8, 16), {0, 255, 0, 255}, "color retains lower scene in paired draw"));
        CHECK(pixel_is(matte.pixel(8, 16), {0, 0, 255, 255}, "matte cannot sample lower scene"));
        image.source.lower_scene_uv = {-0.1F, 0, 1, 1};
        CHECK(!render(instance, image, target, WindowDrawMode::Replay, 1, error));
        image.source.lower_scene_uv = {0, 0, 1, 1};
        image.source.lower_scene = image.source.texture;
        CHECK(!render(instance, image, target, WindowDrawMode::Replay, 1, error));
        image.source.lower_scene = target.target.texture;
        CHECK(!render(instance, image, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {0, 255, 0, 255}, "aliased crop cannot alter target"));
        image.source.lower_scene = 0;
        image.source.lower_scene_uv = {0, 0, 1, 1};
        CHECK(render(instance, image, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {0, 0, 255, 255}, "revoked crop is not retained"));
    }

    void snapshot_affine(const std::string &wasm, SourceImage &image, TargetImage &target) {
        const Pixel original{255, 255, 255, 255};
        const auto run_variant = [&](bool named_source) {
            auto package = make_package(wasm);
            if (named_source) {
                package.passes.back().inputs.push_back(
                    {"u_window", {ResourceKind::Source, 0, Side::Single}});
                package.passes.back().fragment = R"(
                    uniform lowp sampler2D u_window;
                    in highp vec4 vertex_tint;
                    layout(location = 0) out highp vec4 color;
                    void main() {
                        color = vertex_tint * hypr_sample_source(u_window, vec2(hypr_uv.x, 0.5));
                    }
                )";
            } else {
                package.passes.back().fragment = R"(
                    in highp vec4 vertex_tint;
                    layout(location = 0) out highp vec4 color;
                    void main() {
                        color = vertex_tint * hypr_sample_source(vec2(hypr_uv.x, 0.5));
                    }
                )";
            }
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) return;
            Program program;
            std::string error;
            const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            CHECK(prepared);
            if (!prepared) { std::fprintf(stderr, "%s\n", error.c_str()); return; }
            Instance instance;
            const bool ready = instance.initialize(program, 32, 32, error);
            CHECK(ready);
            if (!ready || !observe_project(instance, observation(1, Event::Open), *values, error)) return;
            image.set(original);
            image.source.snapshot_sampling = IsolatedSnapshotSampling{
                .backing_size = {8, 8}, .crop_origin = {0, 3}, .presentation = {-2, 3, 8, 1}};
            CHECK(render(instance, image, target, WindowDrawMode::Owner, 1, error));
            CHECK(pixel_is(target.pixel(5, 16), original, "clamp to backing edge first"));
            CHECK(pixel_is(target.pixel(10, 16), {223, 223, 223, 223}, "bilinear tap outside isolated crop is transparent"));
            CHECK(pixel_is(target.pixel(14, 16), {0, 0, 0, 0}, "outside isolated crop is not its edge color"));
            image.source.snapshot_sampling->crop_origin[0] = 8;
            CHECK(!render(instance, image, target, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(target.pixel(10, 16), {223, 223, 223, 223}, "invalid crop leaves target intact"));
            image.set({0, 255, 0, 255});
            image.source.snapshot_sampling = IsolatedSnapshotSampling{
                .backing_size = {8, 8}, .crop_origin = {0, 4}, .presentation = {-2, 4, 8, 1}};
            CHECK(render(instance, image, target, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(target.pixel(5, 16), {0, 255, 0, 255},
                "updated snapshot crop and source UV sample the newly authorized color"));
            CHECK(pixel_is(target.pixel(10, 16), {0, 223, 0, 223},
                "updated crop keeps outside bilinear taps transparent"));
            image.source.snapshot_sampling = IsolatedSnapshotSampling{
                .backing_size = {static_cast<GLint>(image.source.width), static_cast<GLint>(image.source.height)},
                .crop_origin = {0, 0},
                .presentation = {0, 0, static_cast<float>(image.source.width), static_cast<float>(image.source.height)}};
            CHECK(render(instance, image, target, WindowDrawMode::Replay, 1, error));
            image.source.snapshot_sampling->backing_size[0]--;
            CHECK(!render(instance, image, target, WindowDrawMode::Replay, 1, error));
            image.source.snapshot_sampling.reset();
            image.set(original);
        };
        run_variant(false);
        run_variant(true);
    }

    bool open_worker_host_drive(const std::string &wasm) {
        auto package = make_worker_package(wasm);
        package.events = {Event::Open};
        package.window_lifecycle->motion_trigger = WindowMotionTrigger::Selected;
        package.window_lifecycle->drive_body = true;
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return false;
        std::string error;
        Program program;
        const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
        CHECK(prepared);
        if (!prepared) return false;
        auto pool = make_window_worker_pool();
        CHECK(pool != nullptr);
        if (!pool) return false;

        auto entry = observation(1, Event::Open);
        entry.flags |= HYPRIMATE_WINDOW_OPEN_ENABLED;
        entry.delta_s = 0.04; // Nine full publication slices and one remainder.
        entry.body[0] = entry.capture[0] = -8;
        auto project = entry;
        project.phase = HYPRIMATE_WINDOW_PROJECT;
        project.delta_s = 0;
        std::copy(std::begin(entry.goal_body), std::end(entry.goal_body), std::begin(project.body));
        std::copy(std::begin(entry.rest_capture), std::end(entry.rest_capture), std::begin(project.capture));
        auto frame = worker_frame(project);
        frame.event = Event::Open;

        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        HyprimateWindowStepResultV1 step{};
        CHECK(instance.observe_window(entry, *values, step, error));
        CHECK(step.status == HYPRIMATE_WINDOW_DRAW && step.action == HYPRIMATE_WINDOW_DRIVE);
        CHECK(std::equal(std::begin(step.body), std::end(step.body), std::begin(entry.goal_body)));
        CHECK(instance.project_worker_window(project, frame, error) == WindowProjectStatus::Awaiting);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(instance.authorize_worker_window(1, *pool, error));
        CHECK(!instance.authorize_worker_window(1, *pool, error));
        std::this_thread::sleep_for(std::chrono::milliseconds{100});
        auto next = project;
        next.tick = 2;
        next.phase = HYPRIMATE_WINDOW_OBSERVE;
        next.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
        next.delta_s = 0.04;
        CHECK(instance.observe_window(next, *values, step, error));
        auto next_frame = worker_frame(next);
        next_frame.event = Event::Open;
        next.phase = HYPRIMATE_WINDOW_PROJECT;
        next.delta_s = 0;
        CHECK(instance.project_worker_window(next, next_frame, error) == WindowProjectStatus::Staged);
        CHECK(instance.window_worker_serial(true) == 2);
        CHECK(instance.authorize_worker_window(2, *pool, error));
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
        next.tick = 3;
        next.phase = HYPRIMATE_WINDOW_OBSERVE;
        CHECK(instance.observe_window(next, *values, step, error));
        next_frame.tick = 3;
        next.phase = HYPRIMATE_WINDOW_PROJECT;
        CHECK(instance.project_worker_window(next, next_frame, error) == WindowProjectStatus::Staged);
        CHECK(instance.window_worker_serial(true) == 12);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) &&
            instance.window_pose(WindowPoseSelection::Staged)->pose.progress == 1);
        CHECK(instance.authorize_worker_window(3, *pool, error));

        // Fill the bounded lane faster than it can consume 1/240s slices. The
        // compositor must retain unsent slices and cap newly observed time,
        // not fault or publish a native duplicate when the queue is full.
        for (std::uint64_t tick = 4; tick <= 12; ++tick) {
            next.tick = tick;
            next.phase = HYPRIMATE_WINDOW_OBSERVE;
            next.delta_s = 0.05;
            CHECK(instance.observe_window(next, *values, step, error));
            next_frame.tick = tick;
            next.phase = HYPRIMATE_WINDOW_PROJECT;
            next.delta_s = 0;
            CHECK(instance.project_worker_window(next, next_frame, error) != WindowProjectStatus::Error);
            CHECK(instance.authorize_worker_window(tick, *pool, error));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{100});
        next.tick = 13;
        next.phase = HYPRIMATE_WINDOW_OBSERVE;
        next.delta_s = 0;
        CHECK(instance.observe_window(next, *values, step, error));
        next_frame.tick = 13;
        next.phase = HYPRIMATE_WINDOW_PROJECT;
        CHECK(instance.project_worker_window(next, next_frame, error) == WindowProjectStatus::Staged);
        CHECK(instance.window_worker_serial(true) > 12);
        CHECK(instance.authorize_worker_window(13, *pool, error));

        Instance denied;
        CHECK(denied.initialize(program, 32, 32, error));
        CHECK(denied.observe_window(entry, *values, step, error));
        auto wrong_project = project;
        wrong_project.body[0] -= 1;
        CHECK(denied.project_worker_window(wrong_project, frame, error) == WindowProjectStatus::Error);
        CHECK(!denied.authorize_worker_window(1, *pool, error));
        CHECK(denied.window_pose(WindowPoseSelection::Committed) == nullptr);
        Instance timed_out;
        CHECK(timed_out.initialize(program, 32, 32, error));
        auto overdue = entry;
        overdue.event_elapsed_s = overdue.requested_duration_s * 4 + 0.001;
        CHECK(timed_out.observe_window(overdue, *values, step, error));
        auto overdue_project = overdue;
        overdue_project.phase = HYPRIMATE_WINDOW_PROJECT;
        overdue_project.delta_s = 0;
        std::copy(std::begin(overdue.goal_body), std::end(overdue.goal_body), std::begin(overdue_project.body));
        std::copy(std::begin(overdue.rest_capture), std::end(overdue.rest_capture), std::begin(overdue_project.capture));
        auto overdue_frame = worker_frame(overdue_project);
        overdue_frame.event = Event::Open;
        CHECK(timed_out.project_worker_window(overdue_project, overdue_frame, error) == WindowProjectStatus::Complete);
        CHECK(timed_out.statistics().worker_stretch_timeouts == 1);
        CHECK(timed_out.window_pose(WindowPoseSelection::Committed) == nullptr);


        Instance at_goal;
        CHECK(at_goal.initialize(program, 32, 32, error));
        auto settled = entry;
        std::copy(std::begin(settled.goal_body), std::end(settled.goal_body), std::begin(settled.body));
        CHECK(at_goal.observe_window(settled, *values, step, error));
        CHECK(step.status == HYPRIMATE_WINDOW_DRAW && step.action == HYPRIMATE_WINDOW_ACTION_NONE);

        Instance not_entry;
        CHECK(not_entry.initialize(program, 32, 32, error));
        entry.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
        CHECK(not_entry.observe_window(entry, *values, step, error));
        CHECK(step.status == HYPRIMATE_WINDOW_DRAW && step.action == HYPRIMATE_WINDOW_ACTION_NONE);
        return g_failures == 0;
    }

    void open_worker_preparation_backpressure(const std::string &wasm) {
        auto package = make_worker_package(wasm);
        package.events = {Event::Open};
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        std::string error;
        Program program;
        CHECK(program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        for (const bool full_ring : {false, true}) {
            auto pool = std::make_shared<hyprimate::wasm::WindowWorkerPool>(1);
            Instance instance;
            CHECK(instance.initialize(program, 32, 32, error));
            auto input = observation(1, Event::Open, full_ring ? 0x12340002ULL : 0x12340001ULL);
            input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            input.flags |= HYPRIMATE_WINDOW_OPEN_ENABLED;
            auto frame = worker_frame(input);
            frame.event = Event::Open;
            const auto submit = [&](std::uint64_t tick, double delta) {
                input.tick = tick;
                input.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
                if (tick == 1) input.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
                input.phase = HYPRIMATE_WINDOW_OBSERVE;
                input.delta_s = delta;
                HyprimateWindowStepResultV1 step{};
                if (!instance.observe_window(input, *values, step, error)) {
                    CHECK(false);
                    return WindowProjectStatus::Error;
                }
                frame.tick = tick;
                input.phase = HYPRIMATE_WINDOW_PROJECT;
                input.delta_s = 0;
                const auto status = instance.project_worker_window(input, frame, error);
                CHECK(status != WindowProjectStatus::Error);
                if (status != WindowProjectStatus::Error)
                    CHECK(instance.authorize_worker_window(tick, *pool, error));
                return status;
            };
            const auto last = full_ring ? 40u : 5u;
            for (std::uint64_t tick = 1; tick <= last; ++tick)
                submit(tick, full_ring ? 0 : tick == 1 ? 0.02 : 0.04);
            bool ready = false;
            for (std::uint64_t tick = last + 1; tick < last + 150 && !ready; ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
                const auto status = submit(tick, 0);
                if (status == WindowProjectStatus::Error) break;
                if (status == WindowProjectStatus::Staged) {
                    const auto *pose = instance.window_pose(WindowPoseSelection::Staged);
                    CHECK(pose && pose->frame.tick == (full_ring ? 32u : 2u));
                    ready = true;
                }
            }
            CHECK(ready);
        }
    }

    bool worker_lifecycle(const std::string &wasm, hyprimate::compute::Backend backend) {
        (void)backend;
        auto package = make_worker_package(wasm);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return false;
        std::string error;
        Program program;
        const bool prepared = program.initialize_window(std::move(package), *values, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare worker lifecycle package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return false;

        SourceImage source;
        TargetImage target(32, 32);
        TargetImage fault_target(32, 32);
        CHECK(target.valid && fault_target.valid);
        if (!target.valid || !fault_target.valid) return false;
        auto pool = make_window_worker_pool();
        CHECK(pool != nullptr);
        if (!pool) return false;

        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        if (g_failures) return false;
        target.fill(OLD_PIXEL);
        const auto uploads_before = upload_probe::calls;
        const auto first_status = project_worker(instance, worker_observation(1), *values, error);
        CHECK(first_status == WindowProjectStatus::Awaiting);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(upload_probe::calls == uploads_before);
        HyprimateWindowStepResultV1 duplicate_step{};
        auto duplicate_observation = worker_observation(1);
        CHECK(!instance.observe_window(duplicate_observation, *values, duplicate_step, error));
        CHECK(!instance.observe_window(worker_observation(0), *values, duplicate_step, error));
        auto duplicate_projection = duplicate_observation;
        duplicate_projection.phase = HYPRIMATE_WINDOW_PROJECT;
        duplicate_projection.delta_s = 0;
        CHECK(instance.project_worker_window(duplicate_projection,
            worker_frame(duplicate_observation), error) == WindowProjectStatus::Error);
        CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
        CHECK(instance.authorize_worker_window(1, *pool, error));
        CHECK(!instance.authorize_worker_window(1, *pool, error));
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL, "Awaiting keeps native fallback target intact"));
        std::this_thread::sleep_for(std::chrono::milliseconds{3});

        // Wrong authorization is a separate instance: it must fail closed without
        // making the correctly staged tick drawable.
        Instance stale;
        CHECK(stale.initialize(program, 32, 32, error));
        if (!g_failures) {
            CHECK(project_worker(stale, worker_observation(1), *values, error) ==
                WindowProjectStatus::Awaiting);
            CHECK(!stale.authorize_worker_window(2, *pool, error));
            CHECK(error == "stale worker authorization");
            CHECK(stale.window_pose(WindowPoseSelection::Committed) == nullptr);
        }

        // Resize, workspace shift and bypass are not worker-compatible inputs.
        for (unsigned invalid = 0; invalid < 3; ++invalid) {
            Instance rejected;
            CHECK(rejected.initialize(program, 32, 32, error));
            auto input = worker_observation(1);
            if (invalid == 0) input.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
            if (invalid == 1) input.motion_flags |= HYPRIMATE_WINDOW_WORKSPACE_SHIFTED;
            if (invalid == 2) input.flags |= HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
            HyprimateWindowStepResultV1 result{};
            CHECK(!rejected.observe_window(input, *values, result, error));
            CHECK(rejected.window_pose(WindowPoseSelection::Staged) == nullptr);
            CHECK(rejected.window_pose(WindowPoseSelection::Committed) == nullptr);
        }

        bool missed_owner = false;
        float missed_progress = -1.F;
        bool missed_hold_checked = false;
        bool saw_committed = false;
        bool completed = false;
        std::uint64_t authorized_tick = 1;
        // Each wait is one worker quantum (2.08 ms spacing) plus scheduling slack;
        // the fixed project limit bounds total wait time.
        for (std::uint64_t tick = 2; tick <= 24 && !completed; ++tick) {
            std::this_thread::sleep_for(std::chrono::milliseconds{3});
            const auto status = project_worker(instance, worker_observation(tick), *values, error);
            CHECK(status != WindowProjectStatus::Error);
            if (missed_owner && !missed_hold_checked)
                CHECK(status == WindowProjectStatus::Staged);
            if (status == WindowProjectStatus::Complete) {
                CHECK(tick > authorized_tick);
                CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
                const auto before_complete_replay = upload_probe::calls;
                const auto committed_pixel = target.pixel(12, 16);
                CHECK(!render(instance, source, target, WindowDrawMode::Replay, authorized_tick, error));
                CHECK(upload_probe::calls == before_complete_replay);
                CHECK(pixel_is(target.pixel(12, 16), committed_pixel,
                    "consumed COMPLETE rejects raw replay without changing output"));
                completed = true;
                break;
            }
            if (status == WindowProjectStatus::Staged) {
                const auto staged = instance.window_pose(WindowPoseSelection::Staged);
                CHECK(staged && staged->tick == tick);
                CHECK(staged && staged->frame.tick < tick);
                CHECK(staged && std::abs(staged->frame.elapsed -
                    static_cast<float>(staged->frame.tick) / 60.F) < 0.0001F);
                CHECK(staged && staged->frame.delta == 1.F / 60.F);
                CHECK(staged && staged->frame.duration == 0.25F);
                CHECK(staged && staged->frame.event == Event::Move);
                CHECK(staged && staged->pose.progress == 0.375F);
                CHECK(staged && staged->pose.progress > 0.F && staged->pose.progress <= 1.F);

                target.fill(OLD_PIXEL);
                const auto before_unauthorized = upload_probe::calls;
                CHECK(!render(instance, source, target, WindowDrawMode::Owner, tick, error));
                CHECK(upload_probe::calls == before_unauthorized);
                CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL,
                    "staged worker result cannot draw before exact authorization"));
                HyprimateWindowStepResultV1 repeated_step{};
                auto repeated_observation = worker_observation(tick);
                CHECK(!instance.observe_window(repeated_observation, *values, repeated_step, error));
                repeated_observation.phase = HYPRIMATE_WINDOW_PROJECT;
                repeated_observation.delta_s = 0;
                CHECK(instance.project_worker_window(repeated_observation,
                    worker_frame(worker_observation(tick)), error) == WindowProjectStatus::Error);
                const auto retained_stage = instance.window_pose(WindowPoseSelection::Staged);
                CHECK(retained_stage && staged && retained_stage->tick == staged->tick &&
                    retained_stage->pose.progress == staged->pose.progress);
                CHECK(upload_probe::calls == before_unauthorized);
                CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL,
                    "duplicate raw requests preserve staged output and target"));

                if (!missed_owner) {
                    missed_owner = true;
                    missed_progress = staged ? staged->pose.progress : -1.F;
                    continue;
                }
                missed_hold_checked = true;
                CHECK(staged && staged->pose.progress == missed_progress);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                authorized_tick = tick;
                const auto before_owner = upload_probe::calls;
                CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                CHECK(upload_probe::calls == before_owner + 2);
                const auto committed = instance.window_pose(WindowPoseSelection::Committed);
                CHECK(committed && committed->tick == tick);
                CHECK(committed && committed->frame.tick < tick);
                CHECK(pixel_is(target.pixel(12, 16), {255, 0, 0, 255},
                    "authorized worker pose and graphics buffers commit together"));
                const auto before_replay = upload_probe::calls;
                CHECK(render(instance, source, target, WindowDrawMode::Replay, tick, error));
                CHECK(upload_probe::calls == before_replay);
                CHECK(pixel_is(target.pixel(12, 16), {255, 0, 0, 255},
                    "worker replay preserves committed pixels without reupload"));
                saw_committed = true;
            } else {
                CHECK(status == WindowProjectStatus::Awaiting ||
                    status == WindowProjectStatus::Committed);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                authorized_tick = tick;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{3});
        }
        CHECK(missed_owner);
        CHECK(saw_committed);
        CHECK(completed);
        CHECK(missed_hold_checked);

        // A staged upload failure must not publish a partial worker commit.
        Instance fault;
        CHECK(fault.initialize(program, 32, 32, error));
        if (g_failures) return false;
        fault_target.fill(OLD_PIXEL);
        auto status = project_worker(fault, worker_observation(1), *values, error);
        CHECK(status == WindowProjectStatus::Awaiting);
        CHECK(fault.authorize_worker_window(1, *pool, error));
        bool found_fault_stage = false;
        for (std::uint64_t tick = 2; tick <= 24 && !found_fault_stage; ++tick) {
            std::this_thread::sleep_for(std::chrono::milliseconds{3});
            status = project_worker(fault, worker_observation(tick), *values, error);
            if (status == WindowProjectStatus::Complete || status == WindowProjectStatus::Error) break;
            if (status == WindowProjectStatus::Staged) {
                CHECK(fault.authorize_worker_window(tick, *pool, error));
                upload_probe::armed_calls = 0;
                upload_probe::fail_second = true;
                CHECK(!render(fault, source, fault_target, WindowDrawMode::Owner, tick, error));
                CHECK(!upload_probe::fail_second);
                CHECK(upload_probe::armed_calls == 2);
                CHECK(fault.window_pose(WindowPoseSelection::Committed) == nullptr);
                CHECK(!render(fault, source, fault_target, WindowDrawMode::Replay, tick, error));
                CHECK(pixel_is(fault_target.pixel(16, 16), OLD_PIXEL,
                    "failed worker upload leaves no committed graphics publication"));
                found_fault_stage = true;
            } else {
                CHECK(status == WindowProjectStatus::Awaiting ||
                    status == WindowProjectStatus::Committed);
                CHECK(fault.authorize_worker_window(tick, *pool, error));
            }
        }
        CHECK(found_fault_stage);
        Instance revoked;
        CHECK(revoked.initialize(program, 32, 32, error));
        auto revoke_pool = make_window_worker_pool();
        CHECK(revoke_pool != nullptr);
        if (revoke_pool && !g_failures) {
            fault_target.fill(OLD_PIXEL);
            CHECK(project_worker(revoked, worker_observation(1), *values, error) ==
                WindowProjectStatus::Awaiting);
            CHECK(revoked.authorize_worker_window(1, *revoke_pool, error));
            std::uint64_t committed_tick = 0;
            bool revoked_owner_checked = false;
            for (std::uint64_t tick = 2; tick <= 24 && !revoked_owner_checked; ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds{3});
                status = project_worker(revoked, worker_observation(tick), *values, error);
                if (status == WindowProjectStatus::Complete || status == WindowProjectStatus::Error)
                    break;
                if (status == WindowProjectStatus::Staged) {
                    CHECK(revoked.authorize_worker_window(tick, *revoke_pool, error));
                    if (!committed_tick) {
                        CHECK(render(revoked, source, fault_target, WindowDrawMode::Owner, tick, error));
                        committed_tick = tick;
                        continue;
                    }
                    revoke_pool->stop();
                    CHECK(revoked.window_pose(WindowPoseSelection::Staged) == nullptr);
                    CHECK(revoked.window_pose(WindowPoseSelection::Committed) == nullptr);
                    fault_target.fill(OLD_PIXEL);
                    const auto before_revoked_owner = upload_probe::calls;
                    CHECK(!render(revoked, source, fault_target, WindowDrawMode::Owner, tick, error));
                    CHECK(upload_probe::calls == before_revoked_owner);
                    CHECK(pixel_is(fault_target.pixel(16, 16), OLD_PIXEL,
                        "revoked lease rejects owning stage without changing output"));
                    const auto before_revoked_replay = upload_probe::calls;
                    CHECK(!render(revoked, source, fault_target, WindowDrawMode::Replay,
                        committed_tick, error));
                    CHECK(upload_probe::calls == before_revoked_replay);
                    CHECK(pixel_is(fault_target.pixel(16, 16), OLD_PIXEL,
                        "revoked lease rejects committed replay without changing output"));
                    revoked_owner_checked = true;
                } else {
                    CHECK(status == WindowProjectStatus::Awaiting ||
                        status == WindowProjectStatus::Committed);
                    CHECK(revoked.authorize_worker_window(tick, *revoke_pool, error));
                }
            }
            CHECK(committed_tick != 0);
            CHECK(revoked_owner_checked);
        }
        return g_failures == 0;
    }

    bool worker_indexed_streams(const std::string &wasm) {
        auto package = make_indexed_worker_package(wasm);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return false;
        std::string error;
        Program program;
        const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "U16 worker preparation: %s\n", error.c_str());
        CHECK(prepared);
        if (g_failures) return false;

        SourceImage source;
        TargetImage target(32, 32);
        CHECK(target.valid);
        if (!target.valid) return false;
        auto pool = make_window_worker_pool();
        CHECK(pool != nullptr);
        if (!pool) return false;

        // Two coincident triangles: the first packet ends opaque, while the next
        // packet ends with a transparent green fragment. With replacement
        // semantics the second packet must replace both RGB and alpha.
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        if (g_failures) return false;
        std::uint64_t tick = 1;
        CHECK(project_worker(instance, worker_observation(tick, INDEXED_U16_SEED),
            *values, error) == WindowProjectStatus::Awaiting);
        CHECK(instance.authorize_worker_window(tick, *pool, error));
        CHECK(wait_for_worker_frame(instance, *values, error, INDEXED_U16_SEED, tick, 1));
        const auto first_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(first_stage && first_stage->tick == tick && first_stage->frame.tick == 1);
        const auto before_denied_owner = upload_probe::calls;
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_denied_owner);
        CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(instance.authorize_worker_window(tick, *pool, error));
        const auto before_first_commit = upload_probe::calls;
        const auto before_first_bytes = upload_probe::bytes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_first_commit + 3);
        CHECK(upload_probe::bytes == before_first_bytes + 156);
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
            "U16 reversed triangles leave the opaque triangle last"));
        auto committed = instance.window_pose(WindowPoseSelection::Committed);
        CHECK(committed && committed->frame.tick == 1);
        const auto committed_tick = tick;

        // The next authorized packet is distinct and pending while replay still
        // uses the previous count, vertices, and pixels without any upload.
        CHECK(wait_for_worker_frame(instance, *values, error, INDEXED_U16_SEED, tick,
            committed_tick));
        const auto pending = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(pending && pending->tick == tick && pending->frame.tick == committed_tick);
        const auto before_pending_owner = upload_probe::calls;
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_pending_owner);
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
            "denied newer owner preserves the committed frame"));
        const auto before_pending_replay = upload_probe::calls;
        CHECK(render(instance, source, target, WindowDrawMode::Replay, committed_tick, error));
        CHECK(upload_probe::calls == before_pending_replay);
        CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
            "replay during a newer pending U16 packet is unchanged"));
        CHECK(instance.authorize_worker_window(tick, *pool, error));
        const auto before_transparent_commit = upload_probe::calls;
        const auto before_transparent_bytes = upload_probe::bytes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_transparent_commit + 3);
        CHECK(upload_probe::bytes == before_transparent_bytes + 156);
        CHECK(pixel_is(target.pixel(16, 16), {0, 255, 0, 0},
            "transparent last triangle replaces RGB and alpha"));
        committed = instance.window_pose(WindowPoseSelection::Committed);
        CHECK(committed && committed->frame.tick == committed_tick);
        const auto transparent_tick = tick;

        // Only vertices 0..2 are now referenced. The F32 upload prefixes and the
        // active index count shrink together; stale tail indices would draw the
        // old transparent triangle over this blue result.
        CHECK(wait_for_worker_frame(instance, *values, error, INDEXED_U16_SEED, tick,
            transparent_tick));
        const auto short_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(short_stage && short_stage->frame.tick == transparent_tick);
        CHECK(instance.authorize_worker_window(tick, *pool, error));
        const auto before_short_commit = upload_probe::calls;
        const auto before_short_bytes = upload_probe::bytes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_short_commit + 3);
        CHECK(upload_probe::bytes == before_short_bytes + 78);
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 255, 255},
            "short U16 prefix fetches only three F32 vertices and three indices"));
        const auto short_tick = tick;

        // An empty staged EBO and empty F32 prefixes must publish a zero draw
        // count, not replay any old index or vertex tail.
        CHECK(wait_for_worker_frame(instance, *values, error, INDEXED_U16_SEED, tick,
            short_tick));
        const auto empty_stage = instance.window_pose(WindowPoseSelection::Staged);
        CHECK(empty_stage && empty_stage->frame.tick == short_tick);
        CHECK(instance.authorize_worker_window(tick, *pool, error));
        const auto before_empty_commit = upload_probe::calls;
        const auto before_empty_bytes = upload_probe::bytes;
        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
        CHECK(upload_probe::calls == before_empty_commit);
        CHECK(upload_probe::bytes == before_empty_bytes);
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 0, 0},
            "empty U16 worker output commits a zero-count draw"));

        // A genuine U32 draw reaches gl_VertexID 65536 with only a 12-byte EBO:
        // no oversized vertex buffer is needed because the shader uses no attrs.
        auto wide_package = make_u32_worker_package(wasm);
        const auto wide_values = parameter_values(wide_package);
        CHECK(wide_values.has_value());
        if (!wide_values) return false;
        Program wide_program;
        const bool wide_prepared = wide_program.initialize_window(std::move(wide_package), *wide_values,
            error, eglGetProcAddress);
        if (!wide_prepared) std::fprintf(stderr, "U32 worker preparation: %s\n", error.c_str());
        CHECK(wide_prepared);
        if (g_failures) return false;
        TargetImage wide_target(32, 32);
        CHECK(wide_target.valid);
        Instance wide;
        std::uint64_t wide_tick = 0;
        const auto before_wide_uploads = upload_probe::calls;
        const auto before_wide_bytes = upload_probe::bytes;
        const auto before_wide_draws = draw_probe::indexed_calls;
        CHECK(start_indexed_worker(wide, wide_program, *wide_values, *pool, source,
            wide_target, INDEXED_U32_SEED, wide_tick, error));
        CHECK(upload_probe::calls == before_wide_uploads + 1);
        CHECK(upload_probe::bytes == before_wide_bytes + 12);
        CHECK(draw_probe::indexed_calls == before_wide_draws + 1);
        CHECK(pixel_is(wide_target.pixel(16, 16), {255, 255, 255, 255},
            "U32 vertex_id 65536 renders without a large vertex buffer"));

        // After one valid indexed commit, a second-upload failure must retire the
        // owner and make its old receipt unavailable for replay.
        const auto fault_proof = [&](bool fail_draw) {
            TargetImage fault_target(32, 32);
            CHECK(fault_target.valid);
            Instance fault;
            std::uint64_t fault_tick = 0;
            CHECK(start_indexed_worker(fault, program, *values, *pool, source,
                fault_target, INDEXED_U16_SEED, fault_tick, error));
            const auto old_commit_tick = fault_tick;
            CHECK(wait_for_worker_frame(fault, *values, error, INDEXED_U16_SEED,
                fault_tick, old_commit_tick));
            CHECK(fault.authorize_worker_window(fault_tick, *pool, error));
            fault_target.fill(OLD_PIXEL);
            const auto before_uploads = upload_probe::calls;
            const auto before_bytes = upload_probe::bytes;
            const auto before_draws = draw_probe::indexed_calls;
            if (fail_draw) {
                draw_probe::fail_next_elements = true;
            } else {
                upload_probe::armed_calls = 0;
                upload_probe::fail_second = true;
            }
            CHECK(!render(fault, source, fault_target, WindowDrawMode::Owner, fault_tick, error));
            CHECK(fault.window_pose(WindowPoseSelection::Committed) == nullptr);
            if (fail_draw) {
                CHECK(!draw_probe::fail_next_elements);
                CHECK(draw_probe::indexed_calls == before_draws + 1);
                CHECK(upload_probe::calls == before_uploads + 3);
                CHECK(upload_probe::bytes == before_bytes + 156);
            } else {
                CHECK(!upload_probe::fail_second);
                CHECK(upload_probe::armed_calls == 2);
                CHECK(upload_probe::calls == before_uploads + 2);
                CHECK(upload_probe::bytes == before_bytes + 48);
                CHECK(draw_probe::indexed_calls == before_draws);
            }
            const auto failed_pixel = fault_target.pixel(16, 16);
            const auto before_failed_replay = upload_probe::calls;
            CHECK(!render(fault, source, fault_target, WindowDrawMode::Replay,
                old_commit_tick, error));
            CHECK(upload_probe::calls == before_failed_replay);
            CHECK(pixel_is(fault_target.pixel(16, 16), failed_pixel,
                fail_draw ? "failed indexed draw cannot replay stale output" :
                    "failed second upload cannot replay stale output"));
        };
        fault_proof(false);
        fault_proof(true);
        return g_failures == 0;
    }

    void window_handoff_host_transfer(const std::string &handoff_wasm,
        const std::string &worker_wasm) {
        constexpr std::size_t HANDOFF_BYTES = 15080;
        auto package = make_package(handoff_wasm);
        package.events = {Event::Resize};
        package.blur_mask = true;
        package.window_lifecycle->handoff_bytes = HANDOFF_BYTES;
        package.passes[2].cpu = "project_handoff";
        package.passes.back().fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() {
                color = hypr_blur_mask ? vec4(hypr_sample_source(hypr_uv).r)
                    : vertex_tint * tint * phase;
            }
        )";
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        std::string error;
        Program producer_program;
        const bool producer_prepared = producer_program.initialize_window(
            std::move(package), *values, error, eglGetProcAddress);
        CHECK(producer_prepared);
        if (!producer_prepared) return;
        Instance producer;
        SourceImage source, shape_source;
        shape_source.set({197, 9, 23, 0});
        TargetImage target(32, 32), matte(32, 32);
        CHECK(target.valid && matte.valid && producer.initialize(producer_program, 32, 32, error));
        if (!target.valid || !matte.valid || g_failures) return;
        const WindowMatteTarget matte_request{
            matte.target.framebuffer, matte.target.texture, &shape_source.source};

        const auto resize_observation = [](std::uint64_t tick) {
            const unsigned width = tick == 1 ? 32 : 40;
            auto input = observation(tick, Event::Resize, ACQUISITION_SEED, EVENT_SEED, width, 32);
            input.previous_event = tick == 1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT : HYPRIMATE_RESIZE;
            input.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
            if (tick > 1) {
                input.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
                input.motion_from_body[2] = input.motion_from_capture[2] = 32;
            }
            return input;
        };

        CHECK(observe_project(producer, resize_observation(1), *values, error));
        CHECK(producer.take_window_handoff().bytes.empty());
        CHECK(observe_project(producer, resize_observation(2), *values, error));
        CHECK(producer.take_window_handoff().bytes.empty());
        CHECK(producer.render_window_pair(source.source, target.target,
            WindowDrawMode::Owner, 2, &matte_request, error));
        const auto transferred = producer.take_window_handoff();
        CHECK(transferred.serial == 2 && transferred.bytes.size() == HANDOFF_BYTES);
        if (transferred.serial != 2 || transferred.bytes.size() != HANDOFF_BYTES) return;
        CHECK(transferred.bytes[0] == std::byte{'P'} && transferred.bytes[1] == std::byte{'I'} &&
            transferred.bytes[2] == std::byte{'H'} && transferred.bytes[3] == std::byte{'1'});
        for (std::size_t i = 4; i < transferred.bytes.size(); ++i)
            CHECK(transferred.bytes[i] == static_cast<std::byte>((i * 37u + 11u) & 0xffu));

        Instance failed;
        TargetImage failed_color(32, 32), failed_matte(32, 32);
        CHECK(failed_color.valid && failed_matte.valid &&
            failed.initialize(producer_program, 32, 32, error));
        if (!failed_color.valid || !failed_matte.valid || g_failures) return;
        CHECK(observe_project(failed, resize_observation(1), *values, error));
        WindowMatteTarget failed_request{
            failed_matte.target.framebuffer, failed_matte.target.texture, &shape_source.source};
        CHECK(failed.render_window_pair(source.source, failed_color.target,
            WindowDrawMode::Owner, 1, &failed_request, error));
        const auto old_commit = failed.window_pose(WindowPoseSelection::Committed);
        CHECK(old_commit && old_commit->tick == 1);
        if (!old_commit) return;
        const auto old_commit_tick = old_commit->tick;
        const auto previous_handoff = failed.take_window_handoff();
        CHECK(previous_handoff.serial == old_commit_tick &&
            previous_handoff.bytes.size() == HANDOFF_BYTES);
        CHECK(observe_project(failed, resize_observation(2), *values, error));
        const auto pending_resize = failed.window_pose(WindowPoseSelection::Staged);
        CHECK(pending_resize && pending_resize->tick == 2);
        draw_probe::fail_on_framebuffer = static_cast<GLint>(failed_matte.target.framebuffer);
        CHECK(!failed.render_window_pair(source.source, failed_color.target,
            WindowDrawMode::Owner, 2, &failed_request, error));
        CHECK(draw_probe::fail_on_framebuffer == 0);
        draw_probe::fail_on_framebuffer = 0;
        const auto after_failed_pair = failed.window_pose(WindowPoseSelection::Committed);
        CHECK(!after_failed_pair || after_failed_pair->tick == old_commit_tick);
        CHECK(failed.take_window_handoff().bytes.empty());
        failed_color.fill(OLD_PIXEL);
        failed_matte.fill(OLD_PIXEL);
        const auto before_hidden_replay = upload_probe::calls;
        CHECK(!failed.render_window_pair(source.source, failed_color.target,
            WindowDrawMode::Replay, old_commit_tick, &failed_request, error));
        CHECK(upload_probe::calls == before_hidden_replay);
        CHECK(pixel_is(failed_color.pixel(16, 16), OLD_PIXEL,
            "failed paired resize cannot replay hidden new color buffers"));
        CHECK(pixel_is(failed_matte.pixel(16, 16), OLD_PIXEL,
            "failed paired resize cannot replay hidden new matte buffers"));

        auto close_package = make_worker_package(worker_wasm);
        close_package.events = {Event::Close};
        close_package.window_lifecycle->worker_version = 3;
        close_package.window_lifecycle->handoff_bytes = HANDOFF_BYTES;
        const auto close_values = parameter_values(close_package);
        CHECK(close_values.has_value());
        if (!close_values) return;
        Program close_program;
        const bool close_prepared = close_program.initialize_window(
            std::move(close_package), *close_values, error, eglGetProcAddress);
        CHECK(close_prepared);
        if (!close_prepared) return;
        Instance close_instance;
        CHECK(close_instance.initialize(close_program, 32, 32, error));
        if (g_failures) return;
        CHECK(!close_instance.set_window_handoff(
            std::span<const std::byte>(transferred.bytes).first(HANDOFF_BYTES - 1), transferred.serial));
        CHECK(!close_instance.set_window_handoff(transferred.bytes, 0));
        CHECK(close_instance.set_window_handoff(transferred.bytes, transferred.serial));
        CHECK(!close_instance.set_window_handoff(transferred.bytes, transferred.serial));
    }

    void v3_worker_move_resize_admission(const std::string &worker_wasm) {
        const std::array<double, 4> old_capture{100, 100, 32, 32};
        const double fixed_near[4]{100, 100, 40, 40};
        const double fixed_far[4]{92, 92, 40, 40};
        const double shifted[4]{101, 101, 40, 40};
        CHECK(motion_pose_current(10, 7, old_capture, fixed_near, true));
        CHECK(motion_pose_current(10, 7, old_capture, fixed_far, true));
        CHECK(!motion_pose_current(10, 6, old_capture, fixed_near, true));
        CHECK(!motion_pose_current(10, 9, old_capture, shifted, true));
        for (const auto [event, handoff] : {std::pair{Event::Move, false}, std::pair{Event::Resize, false},
                                           std::pair{Event::Move, true}}) {
            auto package = make_worker_package(worker_wasm);
            package.events = {event};
            package.window_lifecycle->worker_version = 3;
            if (handoff) package.window_lifecycle->handoff_bytes = hyprimate::paper_interaction_handoff::Bytes;
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) continue;
            Program program;
            std::string error;
            const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            CHECK(prepared);
            if (!prepared) continue;
            Instance instance;
            SourceImage source;
            TargetImage target(32, 32);
            auto pool = make_window_worker_pool();
            CHECK(target.valid && pool && instance.initialize(program, 32, 32, error));
            if (!target.valid || !pool) continue;
            bool drawn = false;
            std::uint64_t drawn_tick = 0;
            for (std::uint64_t tick = 1; tick <= 30 && !drawn; ++tick) {
                const auto width = event == Event::Resize && tick > 1 ? 40u : 32u;
                auto input = observation(tick, event, handoff ? 0xface1234u : ACQUISITION_SEED,
                    EVENT_SEED, width, 32);
                input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                input.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
                input.screen[2] = input.work_area[2] = 32;
                if (event == Event::Resize && tick > 1) {
                    input.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
                    input.motion_from_body[2] = input.motion_from_capture[2] = 32;
                }
                HyprimateWindowStepResultV1 step{};
                CHECK(instance.observe_window(input, *values, step, error));
                input.phase = HYPRIMATE_WINDOW_PROJECT;
                input.delta_s = 0;
                auto frame = worker_frame(input);
                frame.event = event;
                const auto status = instance.project_worker_window(input, frame, error);
                CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                if (status == WindowProjectStatus::Staged) {
                    const auto *pose = instance.window_pose(WindowPoseSelection::Staged);
                    CHECK(pose && tick >= pose->frame.tick && tick - pose->frame.tick <= 3);
                    CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                    if (handoff) {
                        instance.revoke_window_worker();
                        CHECK(instance.take_window_handoff().bytes.empty());
                    }
                    drawn_tick = tick;
                    drawn = true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            CHECK(drawn);
            if (drawn && event == Event::Resize && !handoff) {
                const auto *committed = instance.window_pose(WindowPoseSelection::Committed);
                const auto retained_pixel = target.pixel(16, 16);
                const auto retained_uploads = upload_probe::calls;
                std::this_thread::sleep_for(std::chrono::milliseconds{16});
                CHECK(committed && committed->tick == drawn_tick);
                auto input = observation(drawn_tick + 4, event, ACQUISITION_SEED, EVENT_SEED, 40, 32);
                input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                input.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
                input.screen[2] = input.work_area[2] = 32;
                input.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
                input.motion_from_body[2] = input.motion_from_capture[2] = 32;
                HyprimateWindowStepResultV1 step{};
                CHECK(instance.observe_window(input, *values, step, error));
                input.phase = HYPRIMATE_WINDOW_PROJECT;
                input.delta_s = 0;
                auto frame = worker_frame(input);
                frame.event = event;
                const auto status = instance.project_worker_window(input, frame, error);
                CHECK(status == WindowProjectStatus::Committed);
                CHECK(instance.authorize_worker_window(input.tick, *pool, error));
                CHECK(instance.window_pose(WindowPoseSelection::Staged) == nullptr);
                CHECK(render(instance, source, target, WindowDrawMode::Replay, drawn_tick, error));
                CHECK(upload_probe::calls == retained_uploads);
                CHECK(target.pixel(16, 16) == retained_pixel);
            }
        }
    }

    void v3_normalized_indexed_motion(const std::string &wasm) {
        for (const auto event : {Event::Move, Event::Resize}) {
            auto package = make_indexed_worker_package(wasm);
            package.events = {event};
            package.window_lifecycle->worker_version = 3;
            package.window_lifecycle->worker_normalized = true;
            package.window_lifecycle->motion_trigger = WindowMotionTrigger::Translation;
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) continue;
            Program program;
            std::string error;
            const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            CHECK(prepared);
            if (!prepared) continue;
            Instance instance;
            SourceImage source;
            TargetImage target(32, 32);
            auto pool = make_window_worker_pool();
            CHECK(target.valid && pool && instance.initialize(program, 32, 32, error));
            if (!target.valid || !pool) continue;
            bool drawn = false;
            for (std::uint64_t tick = 1; tick <= 30 && !drawn; ++tick) {
                auto input = observation(tick, event, INDEXED_U16_SEED, EVENT_SEED);
                input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                input.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
                HyprimateWindowStepResultV1 step{};
                CHECK(instance.observe_window(input, *values, step, error));
                input.phase = HYPRIMATE_WINDOW_PROJECT;
                input.delta_s = 0;
                auto frame = worker_frame(input);
                frame.event = event;
                const auto status = instance.project_worker_window(input, frame, error);
                CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                if (status == WindowProjectStatus::Staged) {
                    const auto calls = draw_probe::indexed_calls;
                    CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                    CHECK(draw_probe::indexed_calls == calls + 1);
                    CHECK(!render(instance, source, target, WindowDrawMode::Replay, tick, error));
                    drawn = true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            CHECK(drawn);
        }
    }

    void v3_motion_backpressure(const std::string &wasm) {
        for (const auto event : {Event::Move, Event::Resize}) {
            for (const bool full : {false, true}) for (unsigned outcome = 0; outcome < 4; ++outcome) {
                auto package = make_indexed_worker_package(wasm);
                package.events = {event};
                package.window_lifecycle->worker_version = 3;
                package.window_lifecycle->worker_normalized = outcome != 3;
                package.window_lifecycle->motion_trigger = WindowMotionTrigger::Translation;
                package.passes.back().fragment = R"(
                    in highp vec4 vertex_tint;
                    layout(location = 0) out highp vec4 color;
                    void main() { color = vec4(vertex_tint.r, hypr_size.x / 64.0, 0.0, 1.0); }
                )";
                const auto values = parameter_values(package);
                CHECK(values.has_value());
                if (!values) continue;
                Program program;
                Instance instance;
                SourceImage source;
                TargetImage target(32, 32);
                auto pool = std::make_shared<hyprimate::wasm::WindowWorkerPool>(1);
                std::string error;
                CHECK(program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
                CHECK(target.valid && instance.initialize(program, 32, 32, error));
                if (g_failures) continue;
                struct ReleaseGate {
                    ~ReleaseGate() {
                        worker_lane_gate.store(3, std::memory_order_release);
                        worker_lane_gate.notify_all();
                    }
                } release_gate;
                const auto held_flag = event == Event::Move ? HYPRIMATE_WINDOW_MOVE_HELD :
                    HYPRIMATE_WINDOW_RESIZE_HELD;
                const std::uint64_t seed = UINT64_C(0x725192c0) |
                    (event == Event::Resize ? 1u : 0u) | (full ? 2u : 0u);
                auto submit = [&](std::uint64_t tick, double delta, bool held, bool sample, unsigned width) {
                    auto input = observation(tick, event, seed, EVENT_SEED, width, 32);
                    input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                    input.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED | (held ? held_flag : 0);
                    input.delta_s = delta;
                    input.screen[2] = input.work_area[2] = 32;
                    if (!sample) {
                        input.motion_flags = 0;
                        std::fill(std::begin(input.motion_from_body), std::end(input.motion_from_body), 0);
                        std::fill(std::begin(input.motion_from_capture), std::end(input.motion_from_capture), 0);
                        std::fill(std::begin(input.motion_body), std::end(input.motion_body), 0);
                        std::fill(std::begin(input.motion_capture), std::end(input.motion_capture), 0);
                    } else {
                        input.motion_body[0] = input.motion_capture[0] = tick == 101 ? 10 : 2;
                    }
                    HyprimateWindowStepResultV1 step{};
                    if (!instance.observe_window(input, *values, step, error)) {
                        CHECK(false);
                        return WindowProjectStatus::Error;
                    }
                    auto frame = worker_frame(input);
                    frame.event = event;
                    input.phase = HYPRIMATE_WINDOW_PROJECT;
                    input.delta_s = 0;
                    const auto status = instance.project_worker_window(input, frame, error);
                    CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
                    return status;
                };
                auto status = submit(1, 0, true, false, 32);
                CHECK(status == WindowProjectStatus::Awaiting);
                CHECK(instance.authorize_worker_window(1, *pool, error));
                std::uint64_t tick = 1;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
                do {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    status = submit(++tick, 0, true, false, 32);
                    if (status == WindowProjectStatus::Staged) break;
                    CHECK(instance.authorize_worker_window(tick, *pool, error));
                } while (tick < 40 && std::chrono::steady_clock::now() < deadline);
                CHECK(status == WindowProjectStatus::Staged);
                if (status != WindowProjectStatus::Staged) continue;
                worker_lane_gate.store(1, std::memory_order_release);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                const auto gate_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
                while (worker_lane_gate.load(std::memory_order_acquire) != 2 &&
                    std::chrono::steady_clock::now() < gate_deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                CHECK(worker_lane_gate.load(std::memory_order_acquire) == 2);
                if (worker_lane_gate.load(std::memory_order_acquire) != 2) continue;
                CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                bool rejected = false;
                for (unsigned filler = 0; filler < (full ? 40u : 4u); ++filler) {
                    ++tick;
                    status = submit(tick, full ? 0 : 0.04, true, false, 32);
                    const bool authorized = instance.authorize_worker_window(tick, *pool, error);
                    if (outcome == 3 && !authorized) {
                        rejected = true;
                        break;
                    }
                    CHECK(authorized);
                    if (status == WindowProjectStatus::Staged ||
                        (outcome != 3 && status == WindowProjectStatus::Committed))
                        CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                    if (!full && filler == 3) break;
                }
                if (outcome == 3) {
                    CHECK(rejected);
                    continue;
                }
                const auto serial = instance.window_worker_serial(false);
                CHECK(serial != 0);
                const auto uploads = upload_probe::calls;
                const unsigned width = event == Event::Resize ? 40 : 32;
                for (std::uint64_t current = 100; current <= 104; ++current) {
                    status = submit(current, 0.04, current != 103, current <= 101, width);
                    CHECK(status == WindowProjectStatus::Committed);
                    CHECK(instance.authorize_worker_window(current, *pool, error));
                    CHECK(render(instance, source, target, WindowDrawMode::Owner, current, error));
                    CHECK(instance.window_worker_serial(false) == serial);
                    CHECK(upload_probe::calls == uploads);
                }
                CHECK(pixel_is(target.pixel(16, 16),
                    {51, static_cast<std::uint8_t>(width == 40 ? 159 : 128), 0, 255},
                    "pressure redraw uses current normalized extent"));
                if (outcome == 1) {
                    status = submit(105, 0.04, false, false, width);
                    CHECK(status == WindowProjectStatus::Committed);
                    CHECK(!instance.authorize_worker_window(105, *pool, error));
                    CHECK(!render(instance, source, target, WindowDrawMode::Owner, 105, error));
                    continue;
                }
                if (outcome == 2) {
                    instance.revoke_window_worker();
                    CHECK(!render(instance, source, target, WindowDrawMode::Owner, 104, error));
                    CHECK(!instance.authorize_worker_window(105, *pool, error));
                    continue;
                }
                worker_lane_gate.store(3, std::memory_order_release);
                worker_lane_gate.notify_all();
                bool received = false;
                const auto recovery_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
                for (std::uint64_t current = 105; current < 200 &&
                    std::chrono::steady_clock::now() < recovery_deadline; ++current) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    status = submit(current, 0, true, false, width);
                    if (status == WindowProjectStatus::Error) break;
                    CHECK(instance.authorize_worker_window(current, *pool, error));
                    if (status == WindowProjectStatus::Staged) {
                        const auto *pose = instance.window_pose(WindowPoseSelection::Staged);
                        const auto receipt = pose ? pose->frame.tick : 0;
                        CHECK(render(instance, source, target, WindowDrawMode::Owner, current, error));
                        if (receipt == 104) {
                            CHECK(pixel_is(target.pixel(16, 16),
                                {204, static_cast<std::uint8_t>(width == 40 ? 159 : 128), 0, 255},
                                "deferred endpoint and ordered edges reached the guest"));
                            received = true;
                            break;
                        }
                    }
                }
                CHECK(received);
                instance.revoke_window_worker();
                CHECK(!instance.authorize_worker_window(200, *pool, error));
            }
        }
    }

    void v3_worker_edge_admission(const std::string &wasm) {
        auto package = make_worker_package(wasm);
        package.events = {Event::Close};
        package.window_lifecycle->worker_version = 3;
        package.window_lifecycle->close_edge.emplace();
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        std::string error;
        CHECK(program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        for (std::uint32_t edge = HYPRIMATE_WINDOW_EDGE_TOP; edge <= HYPRIMATE_WINDOW_EDGE_RIGHT; ++edge) {
            Instance instance;
            CHECK(instance.initialize(program, 32, 32, error));
            auto input = observation(1, Event::Close);
            input.flags |= HYPRIMATE_WINDOW_DYING;
            input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            input.edge = edge;
            input.edge_frame[0] = 1;
            HyprimateWindowStepResultV1 step{};
            CHECK(instance.observe_window(input, *values, step, error));
            input.tick = 2;
            input.edge = edge == HYPRIMATE_WINDOW_EDGE_TOP ? HYPRIMATE_WINDOW_EDGE_BOTTOM : HYPRIMATE_WINDOW_EDGE_TOP;
            CHECK(!instance.observe_window(input, *values, step, error));
        }
        Instance missing;
        CHECK(missing.initialize(program, 32, 32, error));
        auto input = observation(1, Event::Close);
        input.flags |= HYPRIMATE_WINDOW_DYING;
        input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
        HyprimateWindowStepResultV1 step{};
        CHECK(!missing.observe_window(input, *values, step, error));
    }

    void v3_worker_obstacle_admission(const std::string &wasm) {
        std::string error;
        HyprimateWindowWorkerObstaclesV3 obstacles{};
        auto undeclared = make_worker_package(wasm);
        undeclared.window_lifecycle->worker_version = 3;
        const auto values = parameter_values(undeclared);
        CHECK(values.has_value());
        if (!values) return;
        Program legacy_program;
        CHECK(legacy_program.initialize_window(std::move(undeclared), *values, error, eglGetProcAddress));
        Instance legacy;
        CHECK(legacy.initialize(legacy_program, 32, 32, error));
        CHECK(!legacy.set_window_obstacles(obstacles));

        auto declared = make_worker_package(wasm);
        declared.window_lifecycle->worker_version = 3;
        declared.window_lifecycle->worker_obstacles = true;
        Program program;
        CHECK(program.initialize_window(std::move(declared), *values, error, eglGetProcAddress));
        Instance instance;
        CHECK(instance.initialize(program, 32, 32, error));
        CHECK(instance.set_window_obstacles(obstacles));
        obstacles.count = 1;
        obstacles.boxes[0][2] = obstacles.boxes[0][3] = 1;
        CHECK(instance.set_window_obstacles(obstacles));
        obstacles.count = HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES;
        for (auto &box : obstacles.boxes) box[2] = box[3] = 1;
        CHECK(instance.set_window_obstacles(obstacles));
        ++obstacles.count;
        CHECK(!instance.set_window_obstacles(obstacles));
        --obstacles.count;
        obstacles.boxes[0][0] = std::numeric_limits<double>::quiet_NaN();
        CHECK(!instance.set_window_obstacles(obstacles));
        obstacles = {};
        obstacles.boxes[31][1] = 1;
        CHECK(!instance.set_window_obstacles(obstacles));
    }

    void v3_open_close_host_adapter(const std::string &close_wasm,
        hyprimate::compute::Backend backend) {
        (void)backend;
        auto package = make_worker_package(close_wasm);
        package.events = {Event::Open, Event::Close};
        package.window_lifecycle->worker_version = 3;
        package.window_lifecycle->continue_open_to_close = true;
        auto open_values = parameter_values(package);
        CHECK(open_values.has_value());
        if (!open_values) return;
        const auto close_values = bank(0.F, 0.F, 1.F);
        std::string error;
        Program program;
        CHECK(program.initialize_window(std::move(package), *open_values, error, eglGetProcAddress));
        if (g_failures) return;
        Instance instance;
        SourceImage source;
        TargetImage target(32, 32);
        auto pool = make_window_worker_pool();
        CHECK(target.valid && pool && instance.initialize(program, 32, 32, error));
        if (!target.valid || !pool || g_failures) return;

        std::uint64_t open_draw_tick = 0;
        for (std::uint64_t tick = 1; tick <= 20 && !open_draw_tick; ++tick) {
            auto input = observation(tick, Event::Open);
            input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            input.flags |= HYPRIMATE_WINDOW_OPEN_ENABLED;
            HyprimateWindowStepResultV1 step{};
            CHECK(instance.observe_window(input, *open_values, step, error));
            input.phase = HYPRIMATE_WINDOW_PROJECT;
            input.delta_s = 0;
            auto frame = worker_frame(input);
            frame.event = Event::Open;
            const auto status = instance.project_worker_window(input, frame, error);
            CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
            CHECK(instance.authorize_worker_window(tick, *pool, error));
            if (status == WindowProjectStatus::Staged) {
                const auto staged = instance.window_pose(WindowPoseSelection::Staged);
                CHECK(staged && staged->frame.event == Event::Open);
                CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                open_draw_tick = tick;
                CHECK(instance.window_worker_serial(false) == 1);
                CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
                    "v3 Open pose reaches the owner before Close"));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{2});
        }
        CHECK(open_draw_tick != 0);
        if (!open_draw_tick) return;
        CHECK(instance.accept_window_worker_raster(instance.window_worker_serial(false)));
        CHECK(instance.suspend_window_worker_for_close());

        const auto make_close_observation = [](std::uint64_t tick) {
            auto input = observation(tick, Event::Close);
            input.previous_event = HYPRIMATE_OPEN;
            input.flags |= HYPRIMATE_WINDOW_DYING;
            return input;
        };
        const auto close_tick = open_draw_tick + 1;
        auto close_input = make_close_observation(close_tick);
        HyprimateWindowStepResultV1 close_step{};
        CHECK(instance.observe_window(close_input, close_values, close_step, error));
        close_input.phase = HYPRIMATE_WINDOW_PROJECT;
        close_input.delta_s = 0;
        auto close_frame = worker_frame(close_input);
        close_frame.event = Event::Close;
        const auto close_status = instance.project_worker_window(close_input, close_frame, error);
        CHECK(close_status == WindowProjectStatus::Awaiting || close_status == WindowProjectStatus::Committed);
        CHECK(!render(instance, source, target, WindowDrawMode::Owner, close_tick, error));
        CHECK(instance.window_worker_serial(false) == 1);
        CHECK(instance.authorize_worker_window(close_tick, *pool, error));

        bool close_drawn = false;
        auto latest_close_tick = close_tick;
        for (std::uint64_t tick = close_tick + 1; tick <= close_tick + 20 && !close_drawn; ++tick) {
            auto input = make_close_observation(tick);
            HyprimateWindowStepResultV1 step{};
            CHECK(instance.observe_window(input, close_values, step, error));
            input.phase = HYPRIMATE_WINDOW_PROJECT;
            input.delta_s = 0;
            auto frame = worker_frame(input);
            frame.event = Event::Close;
            const auto status = instance.project_worker_window(input, frame, error);
            CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
            if (status == WindowProjectStatus::Staged) {
                const auto staged = instance.window_pose(WindowPoseSelection::Staged);
                CHECK(staged && staged->frame.event == Event::Close);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                target.fill(OLD_PIXEL);
                CHECK(render(instance, source, target, WindowDrawMode::Replay, open_draw_tick, error));
                CHECK(pixel_is(target.pixel(16, 16), {255, 0, 0, 255},
                    "pending Close replays only its last committed Open pose"));
                CHECK(render(instance, source, target, WindowDrawMode::Owner, tick, error));
                CHECK(instance.window_worker_serial(false) > 1);
                CHECK(pixel_is(target.pixel(16, 16), {0, 0, 255, 255},
                    "same-Store Close observes the new parameter bank"));
                close_drawn = true;
                latest_close_tick = tick;
            } else {
                CHECK(instance.authorize_worker_window(tick, *pool, error));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{2});
        }
        CHECK(close_drawn);
        if (close_drawn) {
            const auto committed = instance.window_pose(WindowPoseSelection::Committed);
            CHECK(committed && committed->tick == latest_close_tick &&
                committed->frame.event == Event::Close);
        }
    }
    void lifecycle_blur_replay(const std::string &wasm) {
        SourceImage shape_source;
        shape_source.set({197, 9, 23, 0});
        for (const auto &[close_blur, source_kind] : std::array{
                 std::pair{WindowCloseBlur::Posed, WindowBlurSource::Shape},
                 std::pair{WindowCloseBlur::Posed, WindowBlurSource::WindowAlpha},
                 std::pair{WindowCloseBlur::NativeUnwarped, WindowBlurSource::Shape},
                 std::pair{WindowCloseBlur::NativeUnwarped, WindowBlurSource::WindowAlpha}}) {
            auto package = make_package(wasm);
            package.blur_mask = true;
            package.window_lifecycle->blur_source = source_kind;
            package.window_lifecycle->close_blur = close_blur;
            package.passes.back().fragment = source_kind == WindowBlurSource::Shape ? R"(
                in highp vec4 vertex_tint;
                layout(location=0) out vec4 color;
                void main() {
                    vec4 s = hypr_sample_source(hypr_uv);
                    color = (hypr_blur_mask ? vec4(s.r) : s) * vertex_tint;
                }
            )" : R"(
                in highp vec4 vertex_tint;
                layout(location=0) out vec4 color;
                void main() {
                    vec4 s = hypr_sample_source(hypr_uv);
                    color = (hypr_blur_mask ? vec4(hypr_event == 1 ? s.r : s.a) : s) * vertex_tint;
                }
            )";
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) continue;
            std::string error;
            Program program;
            const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            if (!prepared) std::fprintf(stderr, "prepare lifecycle blur: %s\n", error.c_str());
            CHECK(prepared);
            if (!prepared) continue;
            Instance instance;
            CHECK(instance.initialize(program, 32, 32, error));
            SourceImage source;
            source.set({40, 20, 10, 128});
            TargetImage target(32, 32);
            CHECK(target.valid);
            CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
            auto matte = target.target;
            matte.blur_mask = true;
            CHECK(!instance.render_window(source.source, matte, WindowDrawMode::Owner, 1, error));
            CHECK(instance.window_pose(WindowPoseSelection::Committed) == nullptr);
            CHECK(render(instance, source, target, WindowDrawMode::Owner, 1, error));
            CHECK(pixel_is(target.pixel(8, 16), {40, 20, 10, 128}, "lifecycle color source unchanged"));
            const auto stats = instance.statistics();
            const auto guest = instance.wasm_statistics();
            CHECK(instance.render_window(source.source, matte, WindowDrawMode::Replay, 1, error));
            const auto value = source_kind == WindowBlurSource::Shape ? 40 : 128;
            CHECK(pixel_is(target.pixel(8, 16),
                {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value),
                    static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value)},
                "lifecycle matte uses declared source channel"));
            CHECK(instance.statistics().upload_bytes == stats.upload_bytes);
            CHECK(instance.wasm_statistics().host_calls == guest.host_calls);
            CHECK(!instance.render_window(source.source, matte, WindowDrawMode::Replay, 2, error));
            auto invalid_source = source.source;
            invalid_source.snapshot_sampling = IsolatedSnapshotSampling{
                .backing_size = {1, 1}, .crop_origin = {0, 0}, .presentation = {0, 0, 1, 1}};
            CHECK(!instance.render_window(invalid_source, matte, WindowDrawMode::Replay, 1, error));
            auto public_matte = matte;
            public_matte.framebuffer = 0;
            public_matte.texture = 0;
            CHECK(!instance.render_window(source.source, public_matte, WindowDrawMode::Replay, 1, error));
            CHECK(render(instance, source, target, WindowDrawMode::Replay, 1, error));
            CHECK(pixel_is(target.pixel(8, 16), {40, 20, 10, 128}, "color survives matte replay"));
            auto close = observation(2, Event::Close);
            close.previous_event = HYPRIMATE_OPEN;
            close.flags |= HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_EVENT_ENTRY;
            if (observe_project(instance, close, *values, error)) {
                CHECK(render(instance, source, target, WindowDrawMode::Owner, 2, error));
                CHECK(pixel_is(target.pixel(16, 16), {40, 20, 10, 128}, "close color is independent of blur policy"));
                if (close_blur == WindowCloseBlur::Posed) {
                    CHECK(instance.render_window(source.source, matte, WindowDrawMode::Replay, 2, error));
                    CHECK(pixel_is(target.pixel(16, 16),
                        {40, 40, 40, 40},
                        "posed close replays its mask"));
                } else {
                    CHECK(!instance.render_window(source.source, matte, WindowDrawMode::Replay, 2, error));
                    TargetImage denied_matte(32, 32);
                    const WindowMatteTarget request{denied_matte.target.framebuffer,
                        denied_matte.target.texture,
                        source_kind == WindowBlurSource::Shape ? &shape_source.source : nullptr};
                    const auto before = instance.statistics().render_passes;
                    target.fill(OLD_PIXEL);
                    denied_matte.fill(OLD_PIXEL);
                    CHECK(!instance.render_window_pair(source.source, target.target,
                        WindowDrawMode::Replay, 2, &request, error));
                    CHECK(instance.statistics().render_passes == before);
                    CHECK(pixel_is(target.pixel(16, 16), OLD_PIXEL,
                        "native-unwarped pair denial leaves color untouched"));
                    CHECK(pixel_is(denied_matte.pixel(16, 16), OLD_PIXEL,
                        "native-unwarped pair denial leaves matte untouched"));
                }
            }
        }
    }
    void lifecycle_blur_pair_pose(const std::string &wasm) {
        for (const float scale : {1.F, 1.25F}) {
            const unsigned extent = static_cast<unsigned>(32.F * scale);
            const bool stateful_pair = scale > 1.F;
            auto package = make_package(wasm);
            package.blur_mask = true;
            if (stateful_pair) {
                Texture pair_history;
                pair_history.name = "pair_history";
                pair_history.ping_pong = true;
                package.textures.push_back(pair_history);
                Pass pair_update;
                pair_update.name = "pair_history_update";
                pair_update.phase = Phase::Update;
                pair_update.vertex = default_vertex();
                pair_update.fragment = R"(
                    layout(location = 0) out highp vec4 color;
                    void main() { color = vec4(0.25); }
                )";
                pair_update.outputs = {Ref{ResourceKind::Texture, 0, Side::Write}};
                pair_update.clear = false;
                package.passes.insert(package.passes.end() - 1, std::move(pair_update));
            }
            package.passes.back().vertex = R"(
                in highp vec2 position;
                in highp vec4 vertex_color;
                out highp vec2 hypr_uv;
                out highp vec4 vertex_tint;
                void main() {
                    vec2 warped = position;
                    warped.x += 0.24 * position.y;
                    gl_Position = vec4(warped, 0.0, 1.0);
                    hypr_uv = position * 0.5 + 0.5;
                    vertex_tint = vertex_color;
                }
            )";
            package.passes.back().fragment = R"(
                in highp vec4 vertex_tint;
                layout(location = 0) out highp vec4 color;
                void main() {
                    if (hypr_event == 1 && hypr_elapsed >= hypr_duration) {
                        color = vec4(0.0);
                        return;
                    }
                    vec4 sampled = hypr_sample_source(hypr_uv);
                    color = hypr_blur_mask ? vec4(sampled.r)
                        : (abs(hypr_uv.y - 0.5) < 0.06 ? vec4(0.0) : sampled * vertex_tint);
                }
            )";
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) continue;
            std::string error;
            Program program;
            const bool prepared = program.initialize_window(std::move(package), *values,
                error, eglGetProcAddress);
            if (!prepared) std::fprintf(stderr, "prepare paired lifecycle blur: %s\n", error.c_str());
            CHECK(prepared);
            if (!prepared) continue;
            Instance instance;
            CHECK(instance.initialize(program, extent, extent, error));
            instance.profile_wasm(true);
            SourceImage color_source;
            color_source.set({88, 36, 20, 96});
            SourceImage shape_source;
            shape_source.set({197, 9, 23, 0});
            TargetImage color(extent, extent), matte(extent, extent);
            CHECK(color.valid && matte.valid);
            if (!color.valid || !matte.valid) continue;
            const WindowMatteTarget pair_matte{
                matte.target.framebuffer, matte.target.texture, &shape_source.source};
            auto input_for = [&](std::uint64_t tick, Event event,
                                 std::array<double, 4> body) {
                auto input = observation(tick, event, ACQUISITION_SEED, EVENT_SEED,
                    32, 32);
                input.scale = scale;
                const auto assign = [&](double *to) {
                    std::copy(body.begin(), body.end(), to);
                };
                assign(input.body);
                assign(input.goal_body);
                if (tick > 1) {
                    assign(input.motion_from_body);
                    assign(input.motion_body);
                }
                input.flags |= HYPRIMATE_WINDOW_POINTER_VALID;
                if (event == Event::Close)
                    input.flags |= HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_EVENT_ENTRY;
                return input;
            };
            auto raster_pair = [&](WindowDrawMode mode, std::uint64_t tick) {
                return instance.render_window_pair(color_source.source, color.target,
                    mode, tick, &pair_matte, error);
            };

            // The high-contrast backdrop below belongs only to this CPU oracle;
            // neither it nor a native compositor receipt is supplied to GLES.
            std::fprintf(stderr,
                "paired blur oracle scale %.2f: synthetic alternating backdrop only; "
                "no physical native receipt is read\n", scale);
            const auto red = bank(1.F, 0.F, 0.F);
            CHECK(observe_project(instance, input_for(1, Event::Open,
                {4.0, 4.0, 24.0, 24.0}), red, error));
            // An opted-in package incurs only a color raster without a host request.
            matte.fill(OLD_PIXEL);
            const auto render_count = instance.statistics().render_passes;
            CHECK(instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Owner, 1, nullptr, error));
            CHECK(instance.statistics().render_passes == render_count + 1);
            CHECK(pixel_is(matte.pixel(8, 8), OLD_PIXEL, "unrequested matte is untouched"));
            const auto color_uploads = instance.statistics().upload_bytes;
            const auto color_calls = instance.wasm_statistics().host_calls;
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            CHECK(raster_pair(WindowDrawMode::Replay, 1));
            CHECK(instance.statistics().render_passes == render_count + 3);
            CHECK(instance.statistics().upload_bytes == color_uploads);
            CHECK(instance.wasm_statistics().host_calls == color_calls);

            const auto initial_stats = instance.statistics();
            const auto initial_guest = instance.wasm_statistics();
            const auto replay_ghost_x = std::min(extent - 1,
                static_cast<unsigned>(8.0 * scale));
            const auto replay_ghost_y = std::min(extent - 1,
                static_cast<unsigned>(16.0 * scale));
            CHECK(matte.pixel(static_cast<int>(replay_ghost_x),
                static_cast<int>(replay_ghost_y))[0] > 8);
            auto close = input_for(2, Event::Close, {11.0, 8.0, 16.0, 19.0});
            CHECK(observe_project(instance, close, bank(0.F, 1.F, 0.F), error));
            const auto pending_close = instance.window_pose(WindowPoseSelection::Staged);
            CHECK(pending_close && pending_close->tick == 2);
            // The retained Close source is a different lease. Neither the old
            // mapped pose nor the staged Close is authorized for mask replay.
            const auto staged_passes = instance.statistics().render_passes;
            const auto staged_guest = instance.wasm_statistics();
            const unsigned staged_uploads = upload_probe::calls;
            CHECK(!raster_pair(WindowDrawMode::Replay, 1));
            CHECK(!raster_pair(WindowDrawMode::Replay, 2));
            CHECK(instance.statistics().render_passes == staged_passes);
            CHECK(instance.window_pose(WindowPoseSelection::Staged) == pending_close);
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            CHECK(raster_pair(WindowDrawMode::Owner, 2));
            const auto committed_close = instance.window_pose(WindowPoseSelection::Committed);
            CHECK(committed_close && committed_close->tick == 2 &&
                committed_close->frame.event == Event::Close);
            CHECK(instance.statistics().upload_bytes > initial_stats.upload_bytes);
            CHECK(instance.wasm_statistics().host_calls > initial_guest.host_calls);
            CHECK(instance.wasm_statistics().host_calls == staged_guest.host_calls);
            CHECK(upload_probe::calls == staged_uploads + 2);

            std::array<unsigned, 4> color_bounds{extent, extent, 0, 0};
            std::array<unsigned, 4> matte_bounds{extent, extent, 0, 0};
            std::size_t covered = 0, shape_covered = 0, glass_pixels = 0;
            std::size_t non_rectangular = 0;
            for (unsigned y = 0; y < extent; ++y) {
                for (unsigned x = 0; x < extent; ++x) {
                    const auto c = color.pixel(static_cast<int>(x), static_cast<int>(y));
                    const auto m = matte.pixel(static_cast<int>(x), static_cast<int>(y));
                    const bool c_covered = c[3] > 8;
                    const bool m_covered = m[0] > 8;
                    CHECK(!c_covered || m_covered);
                    if (m_covered && !c_covered) {
                        CHECK(std::abs(static_cast<double>(y) + .5 - extent / 2.0) < extent * .065);
                        ++glass_pixels;
                    }
                    if (c_covered) {
                        ++covered;
                        color_bounds[0] = std::min(color_bounds[0], x);
                        color_bounds[1] = std::min(color_bounds[1], y);
                        color_bounds[2] = std::max(color_bounds[2], x);
                        color_bounds[3] = std::max(color_bounds[3], y);
                    }
                    if (m_covered) {
                        ++shape_covered;
                        matte_bounds[0] = std::min(matte_bounds[0], x);
                        matte_bounds[1] = std::min(matte_bounds[1], y);
                        matte_bounds[2] = std::max(matte_bounds[2], x);
                        matte_bounds[3] = std::max(matte_bounds[3], y);
                    }
                    const double ny = 2 * (static_cast<double>(y) + .5) / extent - 1;
                    const double nx = 2 * (static_cast<double>(x) + .5) / extent - 1 - .24 * ny;
                    const double margin = 2.0 / extent;
                    if (std::abs(nx) > .4 + margin || std::abs(ny) > .6 + margin) {
                        CHECK(c == Pixel{} && m == Pixel{});
                    } else if (std::abs(nx) < .4 - margin && std::abs(ny) < .6 - margin) {
                        CHECK(m_covered);
                    }
                }
            }
            for (unsigned y = color_bounds[1] + 1; y < color_bounds[3]; ++y) {
                for (unsigned x = color_bounds[0] + 1; x < color_bounds[2]; ++x) {
                    if ((x + y) % 7 == 0 &&
                        color.pixel(static_cast<int>(x), static_cast<int>(y))[3] == 0)
                        ++non_rectangular;
                }
            }
            CHECK(covered > 0 && glass_pixels > 0 && shape_covered == covered + glass_pixels);
            CHECK(color_bounds == matte_bounds);
            CHECK(non_rectangular > 0);

            // The backdrop is deterministic, alternating high/low contrast. The
            // test oracle applies synthetic reduced contrast through the matte;
            // production only produced the color and shape attachments above.
            const auto backdrop = [](unsigned x, unsigned y) {
                const std::uint8_t value = ((x + y) & 1U) ? 232 : 24;
                return Pixel{value, value, value, 255};
            };
            const auto center_x = (color_bounds[0] + color_bounds[2]) / 2;
            const auto center_y = (color_bounds[1] + color_bounds[3]) / 2;
            const auto glass = color.pixel(static_cast<int>(center_x), static_cast<int>(center_y));
            const auto shape = matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y));
            const auto background = backdrop(center_x, center_y);
            const auto synthetic_blur = static_cast<std::uint8_t>(
                (unsigned(backdrop(center_x, center_y)[0]) +
                    unsigned(backdrop(center_x + 1, center_y)[0])) / 2);
            const auto composed = static_cast<std::uint8_t>(
                (unsigned(shape[0]) * synthetic_blur +
                    unsigned(255 - shape[0]) * background[0]) / 255);
            CHECK(pixel_is(glass, {0, 0, 0, 0}, "transparent glass has only blur coverage"));
            CHECK(std::abs(static_cast<int>(composed) - static_cast<int>(background[0])) > 20);
            CHECK(std::abs(static_cast<int>(composed) - static_cast<int>(synthetic_blur)) > 18 &&
                std::abs(static_cast<int>(composed) - static_cast<int>(synthetic_blur)) < 30);
            const auto old_x = std::min(extent - 1,
                static_cast<unsigned>(8.0 * scale));
            const auto old_y = std::min(extent - 1,
                static_cast<unsigned>(16.0 * scale));
            CHECK(pixel_is(color.pixel(static_cast<int>(old_x), static_cast<int>(old_y)),
                {0, 0, 0, 0}, "Close raster erases the earlier ghost footprint"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(old_x), static_cast<int>(old_y)),
                {0, 0, 0, 0}, "Close matte erases the earlier ghost footprint"));

            TargetImage mapped_color_image(2, 2), mapped_shape_image(2, 2);
            CHECK(mapped_color_image.valid && mapped_shape_image.valid);
            if (!mapped_color_image.valid || !mapped_shape_image.valid) continue;
            mapped_color_image.fill({29, 71, 133, 241});
            mapped_shape_image.fill({197, 9, 23, 0});
            const IsolatedSnapshotSampling mapped_sampling{
                .backing_size = {2, 2}, .crop_origin = {0, 0},
                .presentation = {0, 0, 2, 2}};
            Source mapped_color, mapped_shape;
            mapped_color.texture = mapped_color_image.target.texture;
            mapped_color.width = mapped_color_image.target.width;
            mapped_color.height = mapped_color_image.target.height;
            mapped_color.snapshot_sampling = mapped_sampling;
            mapped_shape.texture = mapped_shape_image.target.texture;
            mapped_shape.width = mapped_shape_image.target.width;
            mapped_shape.height = mapped_shape_image.target.height;
            mapped_shape.snapshot_sampling = mapped_sampling;
            WindowMatteTarget mapped_request{
                matte.target.framebuffer, matte.target.texture, &mapped_shape};

            // Matching crop metadata is still denied for a committed Close.
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            const auto close_pair_passes = instance.statistics().render_passes;
            CHECK(!instance.render_window_pair(mapped_color, color.target,
                WindowDrawMode::Replay, 2, &mapped_request, error));
            CHECK(instance.statistics().render_passes == close_pair_passes);
            CHECK(pixel_is(color.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "mapped snapshot stays denied for Close color"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "mapped snapshot stays denied for Close matte"));

            // A live mapped pose accepts an exact color/shape sampling lease.
            Instance mapped_instance;
            CHECK(mapped_instance.initialize(program, extent, extent, error));
            if (!observe_project(mapped_instance, input_for(1, Event::Open,
                    {4.0, 4.0, 24.0, 24.0}), red, error)) continue;
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            CHECK(mapped_instance.render_window_pair(mapped_color, color.target,
                WindowDrawMode::Owner, 1, &mapped_request, error));
            CHECK(pixel_is(matte.pixel(static_cast<int>(replay_ghost_x), static_cast<int>(replay_ghost_y)),
                {197, 197, 197, 197}, "matching isolated metadata pairs on a mapped Open pose"));
            auto mismatched_shape = mapped_shape;
            mismatched_shape.snapshot_sampling->crop_origin[0] = 1;
            WindowMatteTarget mismatched_request{
                matte.target.framebuffer, matte.target.texture, &mismatched_shape};
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            const auto mapped_pair_passes = mapped_instance.statistics().render_passes;
            CHECK(!mapped_instance.render_window_pair(mapped_color, color.target,
                WindowDrawMode::Replay, 1, &mismatched_request, error));
            CHECK(mapped_instance.statistics().render_passes == mapped_pair_passes);
            CHECK(pixel_is(color.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "mismatched isolated shape crop denies color pair"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "mismatched isolated shape crop leaves matte untouched"));

            auto invalid_source = color_source.source;
            invalid_source.snapshot_sampling = IsolatedSnapshotSampling{
                .backing_size = {1, 1}, .crop_origin = {0, 0},
                .presentation = {0, 0, 1, 1}};
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            CHECK(!instance.render_window_pair(invalid_source, color.target,
                WindowDrawMode::Replay, 2, &pair_matte, error));
            CHECK(pixel_is(color.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "combined snapshot lease cannot be paired"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "denied combined snapshot leaves matte untouched"));
            CHECK(!instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Replay, 3, &pair_matte, error));
            auto absent_shape = pair_matte;
            absent_shape.shape = nullptr;
            CHECK(!instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Replay, 2, &absent_shape, error));
            auto aliased_pair = pair_matte;
            aliased_pair.texture = color.target.texture;
            CHECK(!instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Replay, 2, &aliased_pair, error));
            CHECK(pixel_is(color.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "aliased private pair cannot be presented"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "aliased pair denial leaves matte untouched"));
            CHECK(pixel_is(color.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "denied stale or absent pair leaves color unpresented"));
            CHECK(pixel_is(matte.pixel(static_cast<int>(center_x), static_cast<int>(center_y)),
                OLD_PIXEL, "denied stale or absent pair leaves matte unpresented"));

            // Rasterize the terminal pose into already occupied attachments.
            // Missing either clear would leave the underlying checkerboard altered.
            auto finished = input_for(3, Event::Close, {11.0, 8.0, 16.0, 19.0});
            finished.event_elapsed_s = finished.requested_duration_s;
            finished.previous_event = HYPRIMATE_CLOSE;
            CHECK(observe_project(instance, finished, bank(0.F, 1.F, 0.F), error));
            color.target.private_clip = Clip{0, 0, static_cast<GLsizei>(extent / 2),
                static_cast<GLsizei>(extent)};
            CHECK(raster_pair(WindowDrawMode::Owner, 3));
            for (unsigned y = 0; y < extent; ++y)
                for (unsigned x = 0; x < extent; ++x) {
                    CHECK(color.pixel(static_cast<int>(x), static_cast<int>(y)) == Pixel{});
                    CHECK(matte.pixel(static_cast<int>(x), static_cast<int>(y)) == Pixel{});
                }

            instance.release();
            CHECK(!raster_pair(WindowDrawMode::Replay, 3));

            // A late matte error follows a visibly different color raster. The
            // owner is retired rather than replaying its now-hidden GPU geometry.
            Instance failure_instance;
            const bool initialized = failure_instance.initialize(program, extent, extent, error);
            CHECK(initialized);
            if (!initialized) continue;
            color.target.private_clip.reset();
            if (!observe_project(failure_instance, input_for(1, Event::Open,
                    {4.0, 4.0, 24.0, 24.0}), red, error)) continue;
            CHECK(failure_instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Owner, 1, &pair_matte, error));
            const auto committed_before = failure_instance.window_pose(WindowPoseSelection::Committed);
            CHECK(committed_before && committed_before->tick == 1);
            if (!committed_before) continue;
            const auto committed_before_tick = committed_before->tick;
            const auto sample_y = static_cast<int>(12.0 * scale);
            unsigned old_left = extent;
            for (unsigned x = 0; x < extent; ++x)
                if (color.pixel(static_cast<int>(x), sample_y)[3] > 8) {
                    old_left = x;
                    break;
                }
            CHECK(old_left < extent);
            if (!observe_project(failure_instance, input_for(2, Event::Move,
                    {6.0, 7.0, 20.0, 18.0}), bank(0.F, 0.F, 1.F), error)) continue;
            const auto pending_move = failure_instance.window_pose(WindowPoseSelection::Staged);
            CHECK(pending_move && pending_move->tick == 2);
            draw_probe::fail_on_framebuffer = static_cast<GLint>(matte.target.framebuffer);
            CHECK(!failure_instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Owner, 2, &pair_matte, error));
            CHECK(draw_probe::fail_on_framebuffer == 0);
            draw_probe::fail_on_framebuffer = 0;
            unsigned new_left = extent;
            for (unsigned x = 0; x < extent; ++x)
                if (color.pixel(static_cast<int>(x), sample_y)[3] > 8) {
                    new_left = x;
                    break;
                }
            CHECK(new_left < extent && new_left > old_left);
            const auto committed_after = failure_instance.window_pose(WindowPoseSelection::Committed);
            CHECK(!committed_after || committed_after->tick == committed_before_tick);
            CHECK(failure_instance.take_window_handoff().bytes.empty());
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            const auto before_hidden_replay_uploads = upload_probe::calls;
            const auto before_hidden_replay_passes = failure_instance.statistics().render_passes;
            CHECK(!failure_instance.render_window_pair(color_source.source, color.target,
                WindowDrawMode::Replay, 1, &pair_matte, error));
            CHECK(upload_probe::calls == before_hidden_replay_uploads);
            CHECK(failure_instance.statistics().render_passes == before_hidden_replay_passes);
            CHECK(pixel_is(color.pixel(16, 16), OLD_PIXEL,
                "failed matte does not replay hidden new color geometry"));
            CHECK(pixel_is(matte.pixel(16, 16), OLD_PIXEL,
                "failed matte does not replay hidden new shape geometry"));
            failure_instance.release();
        }
    }

    void lifecycle_blur_worker_pair(const std::string &wasm, const std::string &normalized_wasm) {
        for (const auto &[worker_version, normalized] : {
                 std::pair{1u, false}, std::pair{3u, true}}) {
            struct WorkerGateRelease {
                void release() const noexcept {
                    worker_lane_gate.store(3, std::memory_order_release);
                    worker_lane_gate.notify_all();
                }
                ~WorkerGateRelease() { release(); }
            } worker_gate;
            const auto wait_for_worker_gate = [&] {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
                while (worker_lane_gate.load(std::memory_order_acquire) != 2 &&
                    std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                const bool reached = worker_lane_gate.load(std::memory_order_acquire) == 2;
                CHECK(reached);
                return reached;
            };
            const auto &guest = normalized ? normalized_wasm : wasm;
            auto package = make_indexed_worker_package(guest);
            package.window_lifecycle->worker_version = worker_version;
            package.window_lifecycle->worker_normalized = normalized;
            package.blur_mask = true;
            package.events = {Event::Move};
            if (normalized)
                package.window_lifecycle->motion_trigger = WindowMotionTrigger::Translation;
            package.window_lifecycle->blur_source.reset();
            package.window_lifecycle->close_blur.reset();
            package.passes.back().fragment = R"(
                in highp vec4 vertex_tint;
                layout(location = 0) out highp vec4 color;
                void main() {
                    vec4 sampled = hypr_sample_source(hypr_uv);
                    color = hypr_blur_mask ? vec4(sampled.r * vertex_tint.a)
                        : sampled * vertex_tint * tint * phase;
                }
            )";
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) continue;
            Program program;
            std::string error;
            const bool prepared = program.initialize_window(std::move(package), *values,
                error, eglGetProcAddress);
            if (!prepared)
                std::fprintf(stderr, "prepare worker blur pair v%u normalized=%d: %s\n",
                    worker_version, normalized ? 1 : 0, error.c_str());
            CHECK(prepared);
            if (!prepared) continue;
            auto pool = normalized ? std::make_shared<hyprimate::wasm::WindowWorkerPool>(1) :
                                     make_window_worker_pool();
            CHECK(pool != nullptr);
            if (!pool) continue;
            Instance instance;
            SourceImage color_source, shape_source;
            color_source.set({17, 83, 191, 223});
            shape_source.set({197, 9, 23, 0});
            TargetImage color(32, 32), matte(32, 32);
            CHECK(color.valid && matte.valid && instance.initialize(program, 32, 32, error));
            if (!color.valid || !matte.valid || g_failures) continue;
            instance.profile_wasm(true);
            const WindowMatteTarget pair_matte{
                matte.target.framebuffer, matte.target.texture, &shape_source.source};
            const auto raster_pair = [&](WindowDrawMode mode, std::uint64_t expected_tick) {
                return instance.render_window_pair(color_source.source, color.target,
                    mode, expected_tick, &pair_matte, error);
            };

            constexpr std::uint64_t seed = INDEXED_U16_SEED;
            std::uint64_t tick = 1;
            if (normalized) {
                auto input = worker_observation(tick, seed);
                input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                CHECK(project_worker(instance, input, *values, error) == WindowProjectStatus::Awaiting);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                auto status = WindowProjectStatus::Awaiting;
                for (unsigned poll = 0; poll < 30; ++poll) {
                    ++tick;
                    input = worker_observation(tick, seed);
                    input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                    status = project_worker(instance, input, *values, error);
                    CHECK(status != WindowProjectStatus::Error && status != WindowProjectStatus::Complete);
                    if (status == WindowProjectStatus::Staged) break;
                    CHECK(status == WindowProjectStatus::Awaiting || status == WindowProjectStatus::Committed);
                    if (status == WindowProjectStatus::Error || status == WindowProjectStatus::Complete) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                CHECK(status == WindowProjectStatus::Staged);
            } else {
                CHECK(project_worker(instance, worker_observation(tick, seed), *values, error) ==
                    WindowProjectStatus::Awaiting);
                CHECK(instance.authorize_worker_window(tick, *pool, error));
                CHECK(wait_for_worker_frame(instance, *values, error, seed, tick, 1));
            }
            const auto staged = instance.window_pose(WindowPoseSelection::Staged);
            CHECK(staged && staged->tick == tick && staged->frame.tick == 1);
            if (!staged) continue;

            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            const auto unowned_uploads = upload_probe::calls;
            const auto unowned_draws = draw_probe::indexed_calls;
            const auto unowned_passes = instance.statistics().render_passes;
            CHECK(!raster_pair(WindowDrawMode::Owner, tick));
            CHECK(upload_probe::calls == unowned_uploads);
            CHECK(draw_probe::indexed_calls == unowned_draws);
            CHECK(instance.statistics().render_passes == unowned_passes);
            CHECK(pixel_is(color.pixel(16, 16), OLD_PIXEL,
                "unowned worker pair preserves color target"));
            CHECK(pixel_is(matte.pixel(16, 16), OLD_PIXEL,
                "unowned worker pair preserves matte target"));

            if (normalized) {
                worker_lane_gate.store(1, std::memory_order_release);
                const bool authorized = instance.authorize_worker_window(tick, *pool, error);
                CHECK(authorized);
                if (!authorized || !wait_for_worker_gate()) continue;
            } else {
                CHECK(instance.authorize_worker_window(tick, *pool, error));
            }
            const auto owner_uploads = upload_probe::calls;
            const auto owner_draws = draw_probe::indexed_calls;
            const auto owner_guest_calls = instance.wasm_statistics().host_calls;
            CHECK(raster_pair(WindowDrawMode::Owner, tick));
            CHECK(upload_probe::calls == owner_uploads + 3);
            CHECK(draw_probe::indexed_calls == owner_draws + 2);
            CHECK(instance.wasm_statistics().host_calls == owner_guest_calls);
            const auto committed = instance.window_pose(WindowPoseSelection::Committed);
            CHECK(committed && committed->tick == tick && committed->frame.tick == 1);
            if (!committed) continue;
            auto committed_tick = committed->tick;
            auto committed_frame_tick = committed->frame.tick;
            CHECK(pixel_is(matte.pixel(16, 16), {197, 197, 197, 197},
                "worker matte uses host shape red, not client color or alpha"));
            CHECK(color.pixel(16, 16)[0] != 197);

            if (normalized) {
                color.fill(OLD_PIXEL);
                matte.fill(OLD_PIXEL);
                const auto replay_uploads = upload_probe::calls;
                const auto replay_draws = draw_probe::indexed_calls;
                const auto replay_passes = instance.statistics().render_passes;
                CHECK(!raster_pair(WindowDrawMode::Replay, committed_tick));
                CHECK(upload_probe::calls == replay_uploads);
                CHECK(draw_probe::indexed_calls == replay_draws);
                CHECK(instance.statistics().render_passes == replay_passes);
                CHECK(pixel_is(color.pixel(16, 16), OLD_PIXEL,
                    "normalized worker rejects arbitrary committed replay"));
                CHECK(pixel_is(matte.pixel(16, 16), OLD_PIXEL,
                    "normalized worker replay denial preserves matte"));

                bool held_pair_drawn = false;
                for (unsigned attempt = 0; attempt < 4; ++attempt) {
                    const auto current_tick = tick + 1;
                    auto held = worker_observation(current_tick, seed);
                    held.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
                    held.flags |= HYPRIMATE_WINDOW_MOVE_HELD;
                    held.motion_flags = 0;
                    std::fill(std::begin(held.motion_from_body), std::end(held.motion_from_body), 0);
                    std::fill(std::begin(held.motion_from_capture), std::end(held.motion_from_capture), 0);
                    std::fill(std::begin(held.motion_body), std::end(held.motion_body), 0);
                    std::fill(std::begin(held.motion_capture), std::end(held.motion_capture), 0);
                    const auto status = project_worker(instance, held, *values, error);
                    CHECK(status == WindowProjectStatus::Staged || status == WindowProjectStatus::Committed);
                    if (status != WindowProjectStatus::Staged && status != WindowProjectStatus::Committed)
                        break;
                    if (status == WindowProjectStatus::Staged) {
                        const auto next_stage = instance.window_pose(WindowPoseSelection::Staged);
                        CHECK(next_stage && next_stage->tick == current_tick && next_stage->frame.tick == 1);
                        if (!next_stage) break;
                        const bool authorized = instance.authorize_worker_window(current_tick, *pool, error);
                        CHECK(authorized);
                        if (!authorized) break;
                        color.fill(OLD_PIXEL);
                        matte.fill(OLD_PIXEL);
                        const auto uploads = upload_probe::calls;
                        const auto draws = draw_probe::indexed_calls;
                        const auto guest_calls = instance.wasm_statistics().host_calls;
                        CHECK(raster_pair(WindowDrawMode::Owner, current_tick));
                        CHECK(upload_probe::calls == uploads + 3);
                        CHECK(draw_probe::indexed_calls == draws + 2);
                        CHECK(instance.wasm_statistics().host_calls == guest_calls);
                        CHECK(pixel_is(matte.pixel(16, 16), {197, 197, 197, 197},
                            "new normalized stage still uses host shape red"));
                        const auto next_committed = instance.window_pose(WindowPoseSelection::Committed);
                        CHECK(next_committed && next_committed->tick == current_tick &&
                            next_committed->frame.tick == 1);
                        if (!next_committed) break;
                        committed_tick = next_committed->tick;
                        committed_frame_tick = next_committed->frame.tick;
                        tick = current_tick;
                        continue;
                    }

                    CHECK(current_tick > committed_tick);
                    const bool authorized = instance.authorize_worker_window(current_tick, *pool, error);
                    CHECK(authorized);
                    if (!authorized) break;
                    color.fill(OLD_PIXEL);
                    matte.fill(OLD_PIXEL);
                    const auto held_uploads = upload_probe::calls;
                    const auto held_draws = draw_probe::indexed_calls;
                    const auto held_guest_calls = instance.wasm_statistics().host_calls;
                    CHECK(raster_pair(WindowDrawMode::Owner, current_tick));
                    CHECK(upload_probe::calls == held_uploads);
                    CHECK(draw_probe::indexed_calls == held_draws + 2);
                    CHECK(instance.wasm_statistics().host_calls == held_guest_calls);
                    const auto held_commit = instance.window_pose(WindowPoseSelection::Committed);
                    CHECK(held_commit && held_commit->tick == committed_tick &&
                        held_commit->frame.tick == committed_frame_tick);
                    CHECK(pixel_is(matte.pixel(16, 16), {197, 197, 197, 197},
                        "held normalized pose pairs at current owner tick"));
                    tick = current_tick;
                    held_pair_drawn = true;
                    break;
                }
                CHECK(held_pair_drawn);
                worker_gate.release();
            } else {
                color.fill(OLD_PIXEL);
                matte.fill(OLD_PIXEL);
                const auto replay_uploads = upload_probe::calls;
                const auto replay_draws = draw_probe::indexed_calls;
                const auto replay_guest_calls = instance.wasm_statistics().host_calls;
                CHECK(raster_pair(WindowDrawMode::Replay, committed_tick));
                CHECK(upload_probe::calls == replay_uploads);
                CHECK(draw_probe::indexed_calls == replay_draws + 2);
                CHECK(instance.wasm_statistics().host_calls == replay_guest_calls);
                CHECK(pixel_is(matte.pixel(16, 16), {197, 197, 197, 197},
                    "worker committed replay preserves the exact host shape mask"));
                color.fill(OLD_PIXEL);
                matte.fill(OLD_PIXEL);
                const auto stale_uploads = upload_probe::calls;
                const auto stale_draws = draw_probe::indexed_calls;
                CHECK(!raster_pair(WindowDrawMode::Replay, committed_tick + 1));
                CHECK(upload_probe::calls == stale_uploads);
                CHECK(draw_probe::indexed_calls == stale_draws);
                CHECK(pixel_is(color.pixel(16, 16), OLD_PIXEL,
                    "stale worker replay leaves color untouched"));
                CHECK(pixel_is(matte.pixel(16, 16), OLD_PIXEL,
                    "stale worker replay leaves matte untouched"));
            }
            // A stale authorization revokes this instance; it is not retryable.
            color.fill(OLD_PIXEL);
            matte.fill(OLD_PIXEL);
            const auto revoked_uploads = upload_probe::calls;
            const auto revoked_draws = draw_probe::indexed_calls;
            CHECK(!instance.authorize_worker_window(tick + 2, *pool, error));
            CHECK(!raster_pair(WindowDrawMode::Owner, tick));
            CHECK(upload_probe::calls == revoked_uploads);
            CHECK(draw_probe::indexed_calls == revoked_draws);
            CHECK(pixel_is(color.pixel(16, 16), OLD_PIXEL, "revoked owner preserves color"));
            CHECK(pixel_is(matte.pixel(16, 16), OLD_PIXEL, "revoked owner preserves matte"));
        }
    }
    void lifecycle_output_layout(const std::string &wasm) {
        auto exercise = [&](bool declared, Event event, const HyprimateWindowOutputLayoutV1 *layout,
                            bool available, bool project = false, bool bypass = false) {
            auto package = make_package(wasm);
            package.events.push_back(Event::Resize);
            package.window_lifecycle->output_layout = declared;
            package.passes[0].cpu = "layout_begin";
            package.passes[1].cpu = "layout_observe";
            package.passes[2].cpu = "layout_project";
            const auto values = parameter_values(package);
            CHECK(values.has_value());
            if (!values) return;
            std::string error;
            Program program;
            const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
            CHECK(prepared);
            if (!prepared) return;
            Instance instance;
            const bool initialized = instance.initialize(program, 32, 32, error);
            CHECK(initialized);
            if (!initialized) return;
            auto input = observation(1, event, available ? 99 : 1);
            if (bypass) input.flags |= HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
            HyprimateWindowStepResultV1 result{};
            const bool observed = layout ?
                instance.observe_window_with_output_layout(input, *values, result, error, *layout) :
                instance.observe_window(input, *values, result, error);
            if (!observed) std::fprintf(stderr, "layout observe: %s\n", error.c_str());
            CHECK(observed);
            if (!observed || !project) return;
            input.phase = HYPRIMATE_WINDOW_PROJECT;
            input.delta_s = 0;
            Frame frame{};
            frame.tick = input.tick;
            frame.seed = input.acquisition_seed;
            frame.event = event;
            frame.width = frame.height = 32;
            frame.scale = 1;
            frame.duration = 0.25F;
            CHECK(instance.project_window(input, frame, error));
        };
        HyprimateWindowOutputLayoutV1 good{};
        const double owner[]{-175, -40, 1920, 1080};
        const double second[]{1745, 60, 1280, 720};
        std::copy(std::begin(owner), std::end(owner), good.owner);
        std::copy(std::begin(owner), std::end(owner), good.boxes[0]);
        std::copy(std::begin(second), std::end(second), good.boxes[1]);
        good.count = 2;
        exercise(true, Event::Move, &good, true, true);
        exercise(true, Event::Resize, &good, true);
        exercise(false, Event::Move, &good, false);
        exercise(true, Event::Open, &good, false);
        exercise(true, Event::Move, &good, false, false, true);
        exercise(true, Event::Move, nullptr, false);
        auto invalid = good;
        invalid.count = HYPRIMATE_WINDOW_MAX_OUTPUTS + 1;
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.count = 0;
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.boxes[1][0] = std::numeric_limits<double>::quiet_NaN();
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.boxes[1][2] = 0;
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.owner[0] += 1;
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.boxes[2][0] = 1;
        exercise(true, Event::Move, &invalid, false);
        invalid = good; invalid.reserved = 1;
        exercise(true, Event::Move, &invalid, false);
    }

    void lifecycle_transient_resize(const std::string &wasm) {
        auto package = make_package(wasm);
        Texture scratch;
        scratch.name = "scratch";
        scratch.lifetime = Lifetime::Transient;
        package.textures.push_back(scratch);
        Pass raster;
        raster.name = "scratch_raster";
        raster.phase = Phase::Render;
        raster.vertex = package.passes.back().vertex;
        raster.mesh = 0;
        raster.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() { color = vec4(hypr_target_size / 255.0, vertex_tint.r * 0.001, 1.0); }
        )";
        raster.outputs = {{ResourceKind::Texture, 0, Side::Single}};
        raster.clear = true;
        auto &present = package.passes.back();
        present.vertex = default_vertex();
        present.mesh = -1;
        present.fragment = R"(
            uniform highp sampler2D scratch_input;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(scratch_input, hypr_uv); }
        )";
        present.inputs = {{"scratch_input", {ResourceKind::Texture, 0, Side::Single}}};
        package.passes.insert(package.passes.end() - 1, raster);
        const auto values = parameter_values(package);
        CHECK(values.has_value());
        if (!values) return;
        Program program;
        Instance instance;
        std::string error;
        const bool prepared = program.initialize_window(std::move(package), *values, error, eglGetProcAddress);
        CHECK(prepared);
        if (!prepared) return;
        CHECK(instance.initialize(program, 32, 32, error));
        SourceImage source;
        TargetImage initial(32, 32), grown(48, 24), shrunk(16, 20);
        CHECK(initial.valid && grown.valid && shrunk.valid);
        if (!initial.valid || !grown.valid || !shrunk.valid) return;
        CHECK(observe_project(instance, observation(1, Event::Open), *values, error));
        CHECK(render(instance, source, initial, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(initial.pixel(8, 16), {32, 32, 0, 255}, "initial private extent"));
        CHECK(observe_project(instance, observation(2, Event::Move, ACQUISITION_SEED, EVENT_SEED, 48, 24),
            *values, error));
        const auto before = instance.statistics();
        CHECK(render(instance, source, grown, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(grown.pixel(12, 12), {32, 32, 0, 255}, "replay retains committed private extent"));
        CHECK(instance.statistics().allocations == before.allocations);
        texture_probe::fail_next = true;
        CHECK(!instance.render_window(source.source, grown.target, WindowDrawMode::Owner, 2, error));
        CHECK(!texture_probe::fail_next);
        CHECK(instance.window_pose(WindowPoseSelection::Committed)->tick == 1);
        CHECK(render(instance, source, initial, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(initial.pixel(8, 16), {32, 32, 0, 255}, "failed resize preserves committed storage"));
        GLint framebuffer = 0, texture = 0, active = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        CHECK(render(instance, source, grown, WindowDrawMode::Owner, 2, error));
        GLint after = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &after);
        CHECK(after == framebuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &after);
        CHECK(after == active);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &after);
        CHECK(after == texture);
        CHECK(pixel_is(grown.pixel(24, 12), {48, 24, 0, 255}, "grown private extent"));
        const auto *pose = instance.window_pose(WindowPoseSelection::Committed);
        CHECK(pose && std::abs(pose->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED, EVENT_SEED), 2)) < 0.0001F);
        const auto allocated = instance.statistics().allocations;
        CHECK(render(instance, source, grown, WindowDrawMode::Owner, 2, error));
        CHECK(instance.statistics().allocations == allocated);
        CHECK(observe_project(instance, observation(3, Event::Move, ACQUISITION_SEED, EVENT_SEED, 16, 20),
            *values, error));
        shrunk.target.private_clip = Clip{0, 0, 16, 20};
        CHECK(render(instance, source, shrunk, WindowDrawMode::Owner, 3, error));
        CHECK(pixel_is(shrunk.pixel(8, 10), {16, 20, 0, 255}, "shrunk private extent"));
        pose = instance.window_pose(WindowPoseSelection::Committed);
        CHECK(pose && std::abs(pose->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED, EVENT_SEED), 3)) < 0.0001F);
        CHECK(instance.statistics().initialize_passes == 1);
    }

    Package depth_resize_package(const std::string &wasm, bool named, bool fixed) {
        auto package = make_package(wasm);
        Texture first;
        first.name = "resize_depth_first";
        first.lifetime = Lifetime::Transient;
        Texture second = first;
        second.name = "resize_depth_second";
        if (fixed) second.size.width = second.size.height = 32;
        package.textures = {first, second};
        Pass pass;
        pass.name = "resize_depth_first_pass";
        pass.phase = Phase::Render;
        pass.vertex = R"(
            layout(location = 0) in highp vec2 position;
            layout(location = 1) in highp vec4 vertex_color;
            out highp vec2 hypr_uv;
            out highp vec4 vertex_tint;
            void main() {
                const vec2 points[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
                vec2 p = points[gl_VertexID % 3] + 0.0001 * position;
                gl_Position = vec4(p, 0.0, 1.0);
                hypr_uv = p * 0.5 + 0.5;
                vertex_tint = vertex_color;
            }
        )";
        pass.mesh = 0;
        pass.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() { gl_FragDepth = 0.25; color = vec4(vertex_tint.r, 0.0, 0.0, vertex_tint.a); }
        )";
        pass.outputs = {{ResourceKind::Texture, 0, Side::Single}};
        pass.depth_test = DepthTest::Less;
        if (named) pass.depth_attachment = DepthAttachmentOptions{"resize_depth", true, true};
        pass.clear = true;
        Pass other = pass;
        other.name = "resize_depth_second_pass";
        other.outputs = {{ResourceKind::Texture, 1, Side::Single}};
        Pass load = pass;
        load.name = "resize_depth_load";
        load.depth_attachment = DepthAttachmentOptions{"resize_depth", false, false};
        load.clear = false;
        load.fragment = R"(
            in highp vec4 vertex_tint;
            layout(location = 0) out highp vec4 color;
            void main() { gl_FragDepth = 0.75; color = vec4(0.0, vertex_tint.g, 0.0, vertex_tint.a); }
        )";
        auto &present = package.passes.back();
        present.vertex = default_vertex();
        present.mesh = -1;
        present.fragment = R"(
            uniform highp sampler2D image;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(image, hypr_uv); }
        )";
        present.inputs = {{"image", {ResourceKind::Texture, static_cast<std::uint16_t>(named ? 0 : 1), Side::Single}}};
        if (named) package.passes.insert(package.passes.end() - 1, {pass, load, other});
        else package.passes.insert(package.passes.end() - 1, {pass, other});
        return package;
    }

    bool caller_depth_content_is_retained(const TargetImage &target) {
        const auto program = gl_harness::build_program(R"(#version 300 es
            void main() {
                vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
                gl_Position = vec4(p, 0.0, 1.0);
            })", R"(#version 300 es
            precision highp float;
            layout(location = 0) out vec4 color;
            void main() { gl_FragDepth = 0.5; color = vec4(0.0, 1.0, 0.0, 1.0); }
        )");
        if (!program) return false;
        GLint previous_program = 0, previous_vao = 0, function = 0;
        std::array<GLint, 4> viewport{};
        GLboolean mask = GL_FALSE;
        glGetIntegerv(GL_CURRENT_PROGRAM, &previous_program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vao);
        glGetIntegerv(GL_DEPTH_FUNC, &function);
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
        const bool enabled = glIsEnabled(GL_DEPTH_TEST);
        GLuint vao = 0;
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glUseProgram(program);
        glViewport(0, 0, 32, 32);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_FALSE);
        const std::array<GLfloat, 4> black{0, 0, 0, 1};
        glClearBufferfv(GL_COLOR, 0, black.data());
        glDrawArrays(GL_TRIANGLES, 0, 3);
        const bool retained = pixel_is(target.pixel(16, 16), {0, 0, 0, 255}, "caller depth content");
        glDepthMask(mask);
        glDepthFunc(static_cast<GLenum>(function));
        if (!enabled) glDisable(GL_DEPTH_TEST);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glUseProgram(static_cast<GLuint>(previous_program));
        glBindVertexArray(static_cast<GLuint>(previous_vao));
        glDeleteVertexArrays(1, &vao);
        glDeleteProgram(program);
        return retained;
    }

    void lifecycle_depth_resize(const std::string &wasm) {
        for (unsigned scenario = 0; scenario < 6; ++scenario) {
            const bool named = scenario != 4;
            const bool fixed = scenario == 4 || scenario == 5;
            auto package = depth_resize_package(wasm, named, fixed);
            const auto values = parameter_values(package);
            Program program;
            Instance instance;
            std::string error;
            if (!values || !program.initialize_window(std::move(package), *values, error, eglGetProcAddress)) {
                std::fprintf(stderr, "prepare depth resize scenario %u: %s\n", scenario,
                    values ? error.c_str() : "invalid parameter values");
                CHECK(false);
                continue;
            }
            texture_probe::first_name = 0;
            texture_probe::record = true;
            const bool initialized = instance.initialize(program, 32, 32, error);
            texture_probe::record = false;
            if (!initialized) std::fprintf(stderr, "initialize depth resize scenario %u: %s\n", scenario, error.c_str());
            CHECK(initialized);
            if (!initialized) continue;
            const auto old_texture = texture_probe::first_name;
            CHECK(old_texture != 0);
            SourceImage source;
            TargetImage initial(32, 32), grown(48, 24);
            if (!initial.valid || !grown.valid) { CHECK(false); continue; }
            if (!observe_project(instance, observation(1, Event::Open), *values, error)) continue;
            if (!render(instance, source, initial, WindowDrawMode::Owner, 1, error)) { CHECK(false); continue; }
            CHECK(pixel_is(initial.pixel(16, 16), {255, 0, 0, 255}, "depth before resize"));
            if (!observe_project(instance, observation(2, Event::Move, ACQUISITION_SEED, EVENT_SEED, 48, 24),
                    *values, error)) continue;
            GLuint caller_depth = 0;
            glGenRenderbuffers(1, &caller_depth);
            glBindRenderbuffer(GL_RENDERBUFFER, caller_depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 32, 32);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, initial.target.framebuffer);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, caller_depth);
            const GLfloat caller_depth_value = 0.25F;
            glDepthMask(GL_TRUE);
            glClearBufferfv(GL_DEPTH, 0, &caller_depth_value);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, scenario == 3 ? old_texture : source.source.texture);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, source.source.texture);
            const auto textures_before = texture_probe::calls;
            const auto depth_before = renderbuffer_probe::calls;
            if (scenario == 0) renderbuffer_probe::fail_next = true;
            if (scenario == 1) framebuffer_probe::fail_on_call = 2;
            if (scenario == 2) renderbuffer_probe::fail_restore = true;
            const bool grown_ok = instance.render_window(source.source, grown.target, WindowDrawMode::Owner, 2, error);
            if (scenario == 0) CHECK(!std::exchange(renderbuffer_probe::fail_next, false));
            if (scenario == 1) CHECK(std::exchange(framebuffer_probe::fail_on_call, 0) == 0);
            if (scenario == 2) {
                CHECK(!std::exchange(renderbuffer_probe::fail_restore, false));
                CHECK(!std::exchange(renderbuffer_probe::restore_pending, false));
            }
            if (scenario == 4) {
                CHECK(grown_ok);
                CHECK(renderbuffer_probe::calls == depth_before + 1);
                CHECK(observe_project(instance, observation(3, Event::Move, ACQUISITION_SEED, EVENT_SEED, 32, 32),
                    *values, error));
                initial.target.private_clip = Clip{0, 0, 16, 32};
                const auto before_merge = renderbuffer_probe::calls;
                CHECK(render(instance, source, initial, WindowDrawMode::Owner, 3, error));
                CHECK(renderbuffer_probe::calls == before_merge);
                CHECK(pixel_is(initial.pixel(8, 16), {255, 0, 0, 255}, "unchanged framebuffer after depth regroup"));
            } else {
                CHECK(!grown_ok);
                CHECK(!error.empty());
                if (scenario == 3 || scenario == 5) {
                    CHECK(texture_probe::calls == textures_before);
                    CHECK(renderbuffer_probe::calls == depth_before);
                }
                GLint active = 0, rb = 0, draw = 0, attached = 0, unit1 = 0;
                glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
                glGetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
                glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                    GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &attached);
                glActiveTexture(GL_TEXTURE1);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &unit1);
                glActiveTexture(GL_TEXTURE2);
                CHECK(active == GL_TEXTURE2 && rb == static_cast<GLint>(caller_depth));
                CHECK(draw == static_cast<GLint>(initial.target.framebuffer));
                CHECK(attached == static_cast<GLint>(caller_depth));
                CHECK(unit1 == static_cast<GLint>(scenario == 3 ? old_texture : source.source.texture));
                CHECK(caller_depth_content_is_retained(initial));
                if (scenario == 3) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0); glActiveTexture(GL_TEXTURE2); }
                CHECK(render(instance, source, initial, WindowDrawMode::Replay, 1, error));
                CHECK(pixel_is(initial.pixel(16, 16), {255, 0, 0, 255}, "depth rollback replay"));
                if (scenario != 5) {
                    CHECK(render(instance, source, grown, WindowDrawMode::Owner, 2, error));
                    CHECK(pixel_is(grown.pixel(24, 12), {255, 0, 0, 255}, "depth resize retry"));
                }
            }
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, initial.target.framebuffer);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            glDeleteRenderbuffers(1, &caller_depth);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, 0);
            glActiveTexture(GL_TEXTURE0);
        }
    }

    void lifecycle_depth_resize_budget(const std::string &wasm) {
        auto package = depth_resize_package(wasm, true, false);
        const auto values = parameter_values(package);
        Program program;
        Instance baseline;
        std::string error;
        const bool prepared = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            baseline.initialize(program, 32, 32, error);
        if (!prepared) std::fprintf(stderr, "prepare depth resize budget: %s\n",
            values ? error.c_str() : "invalid parameter values");
        CHECK(prepared);
        if (!prepared) return;
        const auto capacity = ancillary_capacity(baseline);
        constexpr std::uint64_t candidate_bytes = 3 * 48 * 24 * 4;
        CHECK(capacity > candidate_bytes);
        if (capacity <= candidate_bytes) return;
        baseline.release();
        for (unsigned over = 0; over != 2; ++over) {
            Instance instance;
            const auto reservation = capacity - candidate_bytes + over;
            if (!instance.initialize(program, 32, 32, error, reservation)) {
                std::fprintf(stderr, "initialize depth resize budget %u: %s\n", over, error.c_str());
                CHECK(false);
                continue;
            }
            SourceImage source;
            TargetImage initial(32, 32), grown(48, 24);
            if (!initial.valid || !grown.valid) { CHECK(false); continue; }
            if (!observe_project(instance, observation(1, Event::Open), *values, error)) continue;
            if (!render(instance, source, initial, WindowDrawMode::Owner, 1, error)) { CHECK(false); continue; }
            if (!observe_project(instance, observation(2, Event::Move, ACQUISITION_SEED, EVENT_SEED, 48, 24),
                    *values, error)) continue;
            const auto allocations = texture_probe::calls;
            const bool result = instance.render_window(source.source, grown.target, WindowDrawMode::Owner, 2, error);
            CHECK(result == (over == 0));
            if (over) {
                CHECK(error.find("128 MiB") != std::string::npos);
                CHECK(texture_probe::calls == allocations);
                CHECK(render(instance, source, initial, WindowDrawMode::Replay, 1, error));
                CHECK(pixel_is(initial.pixel(16, 16), {255, 0, 0, 255}, "depth budget rollback"));
            } else {
                CHECK(pixel_is(grown.pixel(24, 12), {255, 0, 0, 255}, "depth budget boundary"));
            }
        }
    }

    Package make_capture_package(std::string wasm, std::string project = "capture_project") {
        auto package = make_package(std::move(wasm));
        package.buffers.clear();
        package.meshes.clear();
        Parameter model;
        model.name = "model";
        model.initial = scalar(0.F);
        model.minimum = 0.0;
        model.maximum = 1.0;
        Parameter output = model;
        output.name = "output_value";
        Parameter previous = model;
        previous.name = "previous_value";
        Parameter history = model;
        history.name = "history";
        package.parameters = {model, output, previous, history};
        package.window_lifecycle->capture_projection = WindowCaptureProjection{
            .project = std::move(project), .model_parameters = {0}, .history_parameters = {3}};
        package.passes[0].cpu = "capture_begin";
        package.passes[1].cpu = "capture_observe";
        package.passes[1].cpu_parameters = {0};
        package.passes[2].cpu = "capture_live_project";
        package.passes[2].cpu_parameters = {1, 2};
        package.passes[2].outputs.clear();
        auto &raster = package.passes[3];
        raster.mesh = -1;
        raster.vertex = default_vertex();
        raster.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { color = vec4(output_value, previous_value, 0.0, 1.0); }
        )";
        return package;
    }

    std::string capture_guest(const char *path) {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    }
    bool capture_input(Instance &instance, HyprimateWindowObservationV1 &input) {
        const auto *model = instance.capture_model_observation();
        CHECK(model != nullptr);
        if (!model) return false;
        input = *model;
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        input.delta_s = 0;
        return true;
    }

    Frame capture_frame(const HyprimateWindowObservationV1 &input) {
        auto frame = worker_frame(input);
        frame.event = input.event == HYPRIMATE_OPEN ? Event::Open :
            input.event == HYPRIMATE_CLOSE ? Event::Close :
            input.event == HYPRIMATE_RESIZE ? Event::Resize : Event::Move;
        return frame;
    }

    bool project_capture(Instance &instance, const HyprimateWindowObservationV1 &input,
        std::string &error) {
        const bool result = instance.project_capture(input, capture_frame(input), error);
        if (!result) std::fprintf(stderr, "capture projection tick %llu: %s\n",
            static_cast<unsigned long long>(input.tick), error.c_str());
        return result;
    }
    void capture_depth_peak_boundary(SourceImage &source) {
        auto package = make_capture_package(capture_guest(HYPRIMATE_CAPTURE_GUEST));
        Texture intermediate;
        intermediate.name = "capture_depth_peak";
        intermediate.lifetime = Lifetime::Transient;
        package.textures.push_back(intermediate);
        Pass raster;
        raster.name = "capture_depth_peak_pass";
        raster.phase = Phase::Render;
        raster.vertex = default_vertex();
        raster.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { gl_FragDepth = 0.25; color = vec4(output_value, 0.0, 0.0, 1.0); }
        )";
        raster.outputs = {{ResourceKind::Texture, 0, Side::Single}};
        raster.depth_test = DepthTest::Less;
        raster.clear = true;
        package.passes.insert(package.passes.end() - 1, raster);
        auto &present = package.passes.back();
        present.fragment = R"(
            uniform highp sampler2D image;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(image, hypr_uv); }
        )";
        present.inputs = {{"image", {ResourceKind::Texture, 0, Side::Single}}};
        const auto values = parameter_values(package);
        Program program;
        Instance baseline;
        TargetImage owner(32, 32), captured(32, 32);
        std::string error;
        const bool prepared = values && owner.valid && captured.valid &&
            program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            baseline.initialize(program, 32, 32, error);
        if (!prepared) std::fprintf(stderr, "prepare capture depth peak: %s\n",
            values ? error.c_str() : "invalid parameter values");
        CHECK(prepared);
        if (!prepared) return;
        auto start = [&](Instance &instance, HyprimateWindowObservationV1 &capture) {
            return observe_project(instance, observation(1, Event::Open), *values, error) &&
                render(instance, source, owner, WindowDrawMode::Owner, 1, error) &&
                capture_input(instance, capture) && project_capture(instance, capture, error) &&
                instance.render_capture(source.source, captured.target, error);
        };
        HyprimateWindowObservationV1 capture{};
        if (!start(baseline, capture)) { CHECK(false); return; }
        const auto capacity = ancillary_capacity(baseline);
        constexpr std::uint64_t candidate_bytes = 2 * 48 * 24 * 4;
        CHECK(capacity > candidate_bytes);
        if (capacity <= candidate_bytes) return;
        baseline.release();
        for (unsigned over = 0; over != 2; ++over) {
            Instance instance;
            const auto reservation = capacity - candidate_bytes + over;
            if (!instance.initialize(program, 32, 32, error, reservation)) { CHECK(false); continue; }
            if (!start(instance, capture)) { CHECK(false); continue; }
            capture.capture[2] = 48;
            capture.capture[3] = 24;
            if (!project_capture(instance, capture, error)) { CHECK(false); continue; }
            const auto allocations = texture_probe::calls;
            const bool result = instance.render_capture(source.source, captured.target, error);
            CHECK(result == (over == 0));
            if (over) {
                CHECK(error.find("128 MiB") != std::string::npos);
                CHECK(texture_probe::calls == allocations);
                CHECK(render(instance, source, owner, WindowDrawMode::Replay, 1, error));
                CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "capture depth peak rollback"));
            } else {
                CHECK(pixel_is(captured.pixel(16, 16), {26, 0, 0, 255}, "capture depth peak boundary"));
            }
        }
    }

#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    void smoke_close_capture_isolation(SourceImage &source, bool enabled) {
        auto package = make_capture_package(capture_guest(HYPRIMATE_CAPTURE_GUEST));
        const auto values = parameter_values(package);
        Program program;
        Instance instance, control;
        TargetImage owner(32, 32), reference(32, 32), captured(32, 32);
        std::string error;
        const bool ready = values && owner.valid && reference.valid && captured.valid &&
            program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error) &&
            control.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        // Keep the independent control out of the private live-timing budget.
        control.diagnostic_timing(true);
        const auto open = observation(1, Event::Open);
        CHECK(observe_project(instance, open, *values, error));
        CHECK(observe_project(control, open, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        CHECK(render(control, source, reference, WindowDrawMode::Owner, 1, error));
        CHECK(owner.pixel(16, 16) == reference.pixel(16, 16));

        FILE *log = std::tmpfile();
        const int saved = dup(STDERR_FILENO);
        if (!log || saved < 0 || dup2(fileno(log), STDERR_FILENO) < 0) {
            if (saved >= 0) close(saved);
            if (log) std::fclose(log);
            CHECK(false);
            return;
        }
        for (std::uint64_t tick = 2; tick <= 6; ++tick) {
            auto input = observation(tick, Event::Close);
            input.previous_event = tick == 2 ? HYPRIMATE_OPEN : HYPRIMATE_CLOSE;
            CHECK(observe_project(instance, input, *values, error));
            CHECK(observe_project(control, input, *values, error));
            const auto *stage = instance.window_pose(WindowPoseSelection::Staged);
            CHECK(stage && stage->tick == tick);
            const float progress = stage ? stage->pose.progress : -1.F;
            const auto before = instance.statistics();
            const auto old_pixel = owner.pixel(16, 16);
            HyprimateWindowObservationV1 capture{};
            const bool have_capture = capture_input(instance, capture);
            CHECK(have_capture && capture.event == HYPRIMATE_CLOSE);
            std::fflush(stderr);
            const auto log_before = std::ftell(log);
            finish_probe::calls = 0;
            finish_probe::active = true;
            if (have_capture) {
                CHECK(project_capture(instance, capture, error));
                CHECK(instance.render_capture(source.source, captured.target, error));
                CHECK(project_capture(instance, capture, error));
                CHECK(instance.render_capture(source.source, captured.target, error));
            }
            finish_probe::active = false;
            std::fflush(stderr);
            CHECK(finish_probe::calls == 0);
            CHECK(std::ftell(log) == log_before);
            CHECK(instance.statistics().draws == before.draws);
            CHECK(instance.statistics().update_passes == before.update_passes);
            const auto captured_pixel = captured.pixel(16, 16);
            CHECK(captured_pixel[0] == captured_pixel[1]);
            CHECK(owner.pixel(16, 16) == old_pixel);
            stage = instance.window_pose(WindowPoseSelection::Staged);
            CHECK(stage && stage->tick == tick && stage->pose.progress == progress);

            finish_probe::calls = 0;
            finish_probe::active = true;
            CHECK(render(instance, source, owner, WindowDrawMode::Owner, tick, error));
            finish_probe::active = false;
            CHECK(finish_probe::calls == (enabled && tick <= 5 ? 4U : 0U));
            CHECK(render(control, source, reference, WindowDrawMode::Owner, tick, error));
            CHECK(captured_pixel[0] == owner.pixel(16, 16)[0]);
            CHECK(owner.pixel(16, 16) == reference.pixel(16, 16));
        }
        std::fflush(stderr);
        dup2(saved, STDERR_FILENO);
        close(saved);
        std::rewind(log);
        std::string output;
        char buffer[1024];
        while (const auto n = std::fread(buffer, 1, sizeof(buffer), log)) output.append(buffer, n);
        std::fclose(log);
        unsigned frames = 0;
        for (std::size_t pos = 0; (pos = output.find("smoke-live-frame number=", pos)) != std::string::npos;
             pos += sizeof("smoke-live-frame number=") - 1) ++frames;
        CHECK(frames == (enabled ? 4U : 0U));
    }
#endif



    void capture_lifecycle_tests(SourceImage &source) {
        const auto wasm = capture_guest(HYPRIMATE_CAPTURE_GUEST);
        CHECK(!wasm.empty());
        if (wasm.empty()) return;
        for (const char *path : {HYPRIMATE_CAPTURE_UNBOUNDED_GUEST, HYPRIMATE_CAPTURE_LARGE_GUEST}) {
            auto package = make_capture_package(capture_guest(path));
            const auto values = parameter_values(package);
            Program program;
            std::string error;
            CHECK(values && !program.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        }
        for (const char *name : {"missing_capture_project", "capture_wrong_signature"}) {
            auto package = make_capture_package(wasm, name);
            const auto values = parameter_values(package);
            Program rejected;
            std::string error;
            CHECK(values && !rejected.initialize_window(std::move(package), *values, error, eglGetProcAddress));
        }
        for (const char *export_name : {"capture_trap", "capture_forbidden_owner",
                 "capture_forbidden_undeclared"}) {
            auto package = make_capture_package(wasm, export_name);
            const auto values = parameter_values(package);
            Program program;
            Instance instance;
            std::string error;
            const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
                instance.initialize(program, 32, 32, error);
            CHECK(ready);
            if (!ready) continue;
            const auto input = observation(1, Event::Open);
            HyprimateWindowStepResultV1 step{};
            CHECK(instance.observe_window(input, *values, step, error));
            HyprimateWindowObservationV1 capture{};
            if (!capture_input(instance, capture)) continue;
            CHECK(!project_capture(instance, capture, error));
            CHECK(instance.capture_pose() == nullptr);
        }
        for (const auto failure : {101ULL, 102ULL, 103ULL, 104ULL}) {
            auto package = make_capture_package(wasm);
            const auto values = parameter_values(package);
            Program program;
            Instance instance;
            std::string error;
            const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
                instance.initialize(program, 32, 32, error);
            CHECK(ready);
            if (!ready) continue;
            HyprimateWindowStepResultV1 step{};
            auto first = observation(1, Event::Open);
            CHECK(instance.observe_window(first, *values, step, error));
            auto bad = observation(2, Event::Move, failure);
            CHECK(!instance.observe_window(bad, *values, step, error));
            const auto *published = instance.capture_model_observation();
            CHECK(published && published->tick == 1);
        }
        auto package = make_capture_package(wasm);
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        std::string error;
        const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        TargetImage owner(32, 32), captured(32, 32);
        auto input = observation(1, Event::Open);
        CHECK(observe_project(instance, input, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "live before capture"));
        HyprimateWindowObservationV1 capture{};
        if (!capture_input(instance, capture)) return;
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {26, 0, 0, 255}, "first capture model"));
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {26, 26, 0, 255}, "repeated capture history"));
        input = observation(2, Event::Move);
        CHECK(observe_project(instance, input, *values, error));
        if (!capture_input(instance, capture)) return;
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {51, 26, 0, 255}, "new observed capture model"));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 2, error));
        CHECK(pixel_is(owner.pixel(16, 16), {51, 0, 0, 255}, "live heap unaffected by capture"));
        draw_probe::fail_next = true;
        CHECK(project_capture(instance, capture, error));
        CHECK(!instance.render_capture(source.source, captured.target, error));
        CHECK(instance.capture_pose() == nullptr);
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {51, 0, 0, 255}, "capture retry after raster failure"));
        auto trapping_capture = capture;
        trapping_capture.capture[2] = 31;
        CHECK(!project_capture(instance, trapping_capture, error));
        CHECK(instance.capture_pose() == nullptr);
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {51, 0, 0, 255}, "capture retry after project trap"));
        instance.release();
        CHECK(instance.capture_model_observation() == nullptr);
        CHECK(instance.capture_pose() == nullptr);
    }

    void capture_gpu_isolation_tests(SourceImage &source) {
        const auto wasm = capture_guest(HYPRIMATE_CAPTURE_GUEST);
        auto package = make_capture_package(wasm);
        package.textures = {Texture{.name = "feedback", .ping_pong = true}};
        Pass update;
        update.name = "feedback_update";
        update.phase = Phase::Update;
        update.vertex = default_vertex();
        update.fragment = R"(
            uniform highp sampler2D previous;
            uniform highp sampler2D borrowed_source;
            layout(location = 0) out highp vec4 color;
            void main() { color = 0.5 * (texture(previous, hypr_uv) + texture(borrowed_source, hypr_uv)); }
        )";
        update.inputs = {
            Binding{"previous", Ref{ResourceKind::Texture, 0, Side::Read}},
            Binding{"borrowed_source", Ref{ResourceKind::Source, 0, Side::Single}},
        };
        update.outputs = {Ref{ResourceKind::Texture, 0, Side::Write}};
        update.clear = false;
        package.passes.insert(package.passes.begin() + 3, std::move(update));
        auto &raster = package.passes.back();
        raster.fragment = R"(
            uniform highp sampler2D feedback_read;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(feedback_read, hypr_uv); }
        )";
        raster.inputs = {Binding{"feedback_read", Ref{ResourceKind::Texture, 0, Side::Read}}};
        const auto values = parameter_values(package);
        Program program;
        Instance instance, control;
        std::string error;
        const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error) && control.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        TargetImage owner(32, 32), reference(32, 32), captured(32, 32);
        const auto input = observation(1, Event::Open);
        CHECK(observe_project(instance, input, *values, error));
        CHECK(observe_project(control, input, *values, error));
        source.set({200, 40, 20, 255});
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        CHECK(render(control, source, reference, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {100, 20, 10, 128}, "owner feedback before capture"));
        CHECK(pixel_is(reference.pixel(16, 16), owner.pixel(16, 16), "control owner feedback"));
        HyprimateWindowObservationV1 capture{};
        if (!capture_input(instance, capture)) return;
        source.set({20, 200, 60, 255});
        CHECK(project_capture(instance, capture, error));
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        finish_probe::calls = 0;
        finish_probe::active = true;
#endif
        CHECK(instance.render_capture(source.source, captured.target, error));
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        finish_probe::active = false;
        CHECK(finish_probe::calls == 0);
#endif
        CHECK(pixel_is(captured.pixel(16, 16), {10, 100, 30, 128}, "private capture feedback prime"));
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {15, 150, 45, 192}, "private capture feedback advances"));
        CHECK(render(instance, source, owner, WindowDrawMode::Replay, 1, error));
        CHECK(render(control, source, reference, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {100, 20, 10, 128}, "capture leaves owner feedback unchanged"));
        CHECK(pixel_is(owner.pixel(16, 16), reference.pixel(16, 16), "capture replay matches control"));
        source.set({255, 255, 255, 255});
    }

    void capture_combined_budget_test(SourceImage &source) {
        auto package = make_capture_package(capture_guest(HYPRIMATE_CAPTURE_GUEST));
        for (unsigned i = 0; i < 4; ++i) {
            Texture texture;
            texture.name = "budget_texture_" + std::to_string(i);
            texture.size.width = texture.size.height = 2048;
            package.textures.push_back(std::move(texture));
        }
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        std::string error;
        const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        TargetImage owner(32, 32), captured(32, 32);
        const auto input = observation(1, Event::Open);
        CHECK(observe_project(instance, input, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "budget owner before capture"));
        HyprimateWindowObservationV1 capture{};
        if (!capture_input(instance, capture)) return;
        const bool projected = project_capture(instance, capture, error);
        const bool rendered = projected && instance.render_capture(source.source, captured.target, error);
        CHECK(!rendered);
        CHECK(!error.empty());
        CHECK(render(instance, source, owner, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "budget rejection preserves live replay"));
    }

    void capture_resize_peak_budget(SourceImage &source) {
        auto package = make_capture_package(capture_guest(HYPRIMATE_CAPTURE_GUEST));
        for (unsigned i = 0; i < 2; ++i) {
            Texture fixed;
            fixed.name = "peak_fixed_" + std::to_string(i);
            fixed.size.width = fixed.size.height = 2048;
            package.textures.push_back(std::move(fixed));
        }
        Texture transient;
        transient.name = "peak_transient";
        transient.lifetime = Lifetime::Transient;
        package.textures.push_back(std::move(transient));
        Pass intermediate;
        intermediate.name = "peak_intermediate";
        intermediate.phase = Phase::Render;
        intermediate.vertex = default_vertex();
        intermediate.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() { color = vec4(output_value, 0.0, 0.0, 1.0); }
        )";
        intermediate.outputs = {Ref{ResourceKind::Texture, 2, Side::Single}};
        package.passes.insert(package.passes.end() - 1, std::move(intermediate));
        auto &raster = package.passes.back();
        raster.fragment = R"(
            uniform highp sampler2D intermediate_image;
            layout(location = 0) out highp vec4 color;
            void main() { color = texture(intermediate_image, hypr_uv); }
        )";
        raster.inputs = {Binding{"intermediate_image", Ref{ResourceKind::Texture, 2, Side::Single}}};
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        std::string error;
        const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 1536, 1536, error);
        CHECK(ready);
        if (!ready) return;
        TargetImage owner(32, 32), captured(32, 32);
        const auto input = observation(1, Event::Open, ACQUISITION_SEED, EVENT_SEED, 1536, 1536);
        CHECK(observe_project(instance, input, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        HyprimateWindowObservationV1 capture{};
        if (!capture_input(instance, capture)) return;
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {26, 0, 0, 255}, "capture before peak resize"));
        capture.capture[2] = capture.capture[3] = 2048;
        CHECK(project_capture(instance, capture, error));
        CHECK(!instance.render_capture(source.source, captured.target, error));
        CHECK(error.find("128 MiB") != std::string::npos);
        CHECK(instance.capture_pose() == nullptr);
        CHECK(render(instance, source, owner, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "resize peak rejection preserves owner"));
    }

    void capture_depth_resize_and_alias(SourceImage &source) {
        auto package = make_capture_package(capture_guest(HYPRIMATE_CAPTURE_GUEST));
        auto &raster = package.passes.back();
        raster.depth_test = DepthTest::Less;
        raster.fragment = R"(
            layout(location = 0) out highp vec4 color;
            void main() {
                gl_FragDepth = 0.25;
                color = vec4(output_value, previous_value, 0.0, 1.0);
            }
        )";
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        std::string error;
        const bool ready = values && program.initialize_window(std::move(package), *values, error, eglGetProcAddress) &&
            instance.initialize(program, 32, 32, error);
        CHECK(ready);
        if (!ready) return;
        TargetImage owner(32, 32), captured(32, 32), resized(48, 24);
        if (!owner.valid || !captured.valid || !resized.valid) { CHECK(false); return; }
        owner.target.window_scratch = WindowScratch{32, 32, 32 * 32 * 8 + 48 * 24 * 4};
        captured.target.window_scratch = WindowScratch{32, 32, 32 * 32 * 8 + 48 * 24 * 4};
        resized.target.window_scratch = WindowScratch{48, 24, 32 * 32 * 8 + 48 * 24 * 4};
        const auto input = observation(1, Event::Open);
        CHECK(observe_project(instance, input, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        HyprimateWindowObservationV1 capture{};
        if (!capture_input(instance, capture)) return;
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {26, 0, 0, 255}, "capture depth first draw"));

        capture.capture[2] = 48;
        capture.capture[3] = 24;
        CHECK(project_capture(instance, capture, error));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, owner.target.framebuffer);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, source.source.texture);
        CHECK(instance.render_capture(source.source, resized.target, error));
        GLint framebuffer = 0, active = 0, texture = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        CHECK(framebuffer == static_cast<GLint>(owner.target.framebuffer));
        CHECK(active == GL_TEXTURE2);
        CHECK(texture == static_cast<GLint>(source.source.texture));
        CHECK(pixel_is(resized.pixel(16, 12), {26, 26, 0, 255}, "resized capture retains history"));

        CHECK(project_capture(instance, capture, error));
        auto aliased = source.source;
        aliased.texture = resized.target.texture;
        CHECK(!instance.render_capture(aliased, resized.target, error));
        CHECK(instance.capture_pose() == nullptr);
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, resized.target, error));
        CHECK(pixel_is(resized.pixel(16, 12), {26, 0, 0, 255}, "alias rejection discards capture history"));
        CHECK(render(instance, source, owner, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(owner.pixel(16, 16), {26, 0, 0, 255}, "capture resize leaves owner intact"));
        instance.release();
        CHECK(instance.initialize(program, 32, 32, error));
        CHECK(observe_project(instance, input, *values, error));
        CHECK(render(instance, source, owner, WindowDrawMode::Owner, 1, error));
        CHECK(capture_input(instance, capture));
        CHECK(project_capture(instance, capture, error));
        CHECK(instance.render_capture(source.source, captured.target, error));
        CHECK(pixel_is(captured.pixel(16, 16), {26, 0, 0, 255}, "reinitialized capture starts clean"));
        glActiveTexture(GL_TEXTURE0);
    }

    bool run(const std::string &guest_path, const std::string &worker_guest_path,
        const std::string &handoff_guest_path, const std::string &close_guest_path,
        hyprimate::compute::Backend backend) {
        std::ifstream guest(guest_path, std::ios::binary);
        std::ifstream worker_guest(worker_guest_path, std::ios::binary);
        std::ifstream handoff_guest(handoff_guest_path, std::ios::binary);
        std::ifstream close_guest(close_guest_path, std::ios::binary);
        if (!guest || !worker_guest || !handoff_guest || !close_guest) {
            std::fprintf(stderr, "cannot read lifecycle, worker, handoff, or Close guest\n");
            return false;
        }
        const std::string wasm{std::istreambuf_iterator<char>{guest}, std::istreambuf_iterator<char>{}};
        const std::string worker_wasm{std::istreambuf_iterator<char>{worker_guest},
            std::istreambuf_iterator<char>{}};
        const std::string handoff_wasm{std::istreambuf_iterator<char>{handoff_guest},
            std::istreambuf_iterator<char>{}};
        const std::string close_wasm{std::istreambuf_iterator<char>{close_guest},
            std::istreambuf_iterator<char>{}};
        CHECK(!wasm.empty());
        CHECK(!worker_wasm.empty());
        CHECK(!handoff_wasm.empty());
        CHECK(!close_wasm.empty());
        if (wasm.empty() || worker_wasm.empty() || handoff_wasm.empty() || close_wasm.empty()) return false;

        auto package = make_package(wasm);
        const auto defaults = parameter_values(package);
        CHECK(defaults.has_value());
        if (!defaults) return false;
        std::string error;
        Program program;
        const bool prepared = program.initialize_window(std::move(package), *defaults, error,
            eglGetProcAddress);
        if (!prepared) std::fprintf(stderr, "prepare lifecycle package: %s\n", error.c_str());
        CHECK(prepared);
        if (!prepared) return false;

        SourceImage source;
        capture_lifecycle_tests(source);
        capture_gpu_isolation_tests(source);
        capture_combined_budget_test(source);
        capture_depth_resize_and_alias(source);
        capture_resize_peak_budget(source);
        lifecycle_depth_resize(wasm);
        lifecycle_depth_resize_budget(wasm);
        capture_depth_peak_boundary(source);
        TargetImage target(32, 32);
        TargetImage resized(48, 24);
        TargetImage clipped(32, 32);
        TargetImage fault_target(32, 32);
        TargetImage healthy_target(32, 32);
        CHECK(target.valid && resized.valid && clipped.valid && fault_target.valid && healthy_target.valid);
        if (!target.valid || !resized.valid || !clipped.valid || !fault_target.valid ||
            !healthy_target.valid) return false;

        Instance primary;
        Instance sibling;
        CHECK(primary.initialize(program, 32, 32, error));
        CHECK(sibling.initialize(program, 32, 32, error));
        if (g_failures) return false;
        const auto red = bank(1.F, 0.F, 0.F);
        const auto green = bank(0.F, 1.F, 0.F);
        const auto blue = bank(0.F, 0.F, 1.F);

        // Pre-paint only stages guest data: it cannot upload or publish a receipt.
        target.fill(OLD_PIXEL);
        const unsigned before_first_draw = upload_probe::calls;
        auto tick1 = observation(1, Event::Open);
        CHECK(observe_project(primary, tick1, red, error));
        const auto staged1 = primary.window_pose(WindowPoseSelection::Staged);
        CHECK(staged1 && staged1->tick == 1);
        CHECK(staged1 && staged1->pose.bounds[2] == 32.0);
        CHECK(primary.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(upload_probe::calls == before_first_draw);
        CHECK(!render(primary, source, target, WindowDrawMode::Replay, 1, error));
        CHECK(!render(primary, source, target, WindowDrawMode::Owner, 0, error));
        CHECK(upload_probe::calls == before_first_draw);
        CHECK(primary.window_pose(WindowPoseSelection::Staged) &&
            primary.window_pose(WindowPoseSelection::Staged)->tick == 1);
        CHECK(primary.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(pixel_is(target.pixel(8, 16), OLD_PIXEL, "unapproved stage leaves target untouched"));

        CHECK(render(primary, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(upload_probe::calls == before_first_draw + 2);
        const auto committed1 = primary.window_pose(WindowPoseSelection::Committed);
        CHECK(committed1 && committed1->tick == 1);
        CHECK(committed1 && std::abs(committed1->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED, EVENT_SEED), 1)) < 0.0001F);
        CHECK(pixel_is(target.pixel(8, 16), {128, 0, 0, 128}, "first authorized owner commits stage one"));
        CHECK(pixel_is(target.pixel(24, 16), {0, 0, 0, 0}, "first stage leaves right side clear"));

        // Duplicate ownership is idempotent: no second upload and no guest step.
        const float committed_progress = committed1 ? committed1->pose.progress : 0.F;
        CHECK(render(primary, source, target, WindowDrawMode::Owner, 1, error));
        CHECK(upload_probe::calls == before_first_draw + 2);
        const auto duplicate = primary.window_pose(WindowPoseSelection::Committed);
        CHECK(duplicate && duplicate->tick == 1 && duplicate->pose.progress == committed_progress);

        // Stage a different event bank, then deliberately miss its owner draw.
        auto tick2 = observation(2, Event::Move);
        CHECK(observe_project(primary, tick2, green, error));
        const auto staged2 = primary.window_pose(WindowPoseSelection::Staged);
        CHECK(staged2 && staged2->tick == 2);
        CHECK(staged2 && staged2->pose.bounds[2] == 33.0);
        CHECK(staged2 && std::abs(staged2->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED, EVENT_SEED), 2)) < 0.0001F);
        CHECK(upload_probe::calls == before_first_draw + 2);
        target.fill(OLD_PIXEL);
        CHECK(render(primary, source, target, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(target.pixel(8, 16), {128, 0, 0, 128}, "missed draw replays committed event bank"));
        CHECK(pixel_is(target.pixel(16, 16), {0, 0, 0, 0}, "missed draw does not publish pending geometry"));

        // A differently sized capture replays the committed receipt, not the pending one.
        resized.fill(OLD_PIXEL);
        CHECK(render(primary, source, resized, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(resized.pixel(12, 12), {128, 0, 0, 128}, "resized replay retains committed values"));
        CHECK(primary.window_pose(WindowPoseSelection::Staged) == staged2);
        CHECK(upload_probe::calls == before_first_draw + 2);

        // A newer observe replaces the missed stage without consuming it during replay.
        auto tick3 = observation(3, Event::Move);
        CHECK(observe_project(primary, tick3, green, error));
        const auto staged3 = primary.window_pose(WindowPoseSelection::Staged);
        CHECK(staged3 && staged3->tick == 3);
        CHECK(staged3 && staged3->pose.bounds[2] == 33.0);
        CHECK(staged3 && std::abs(staged3->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED, EVENT_SEED), 3)) < 0.0001F);
        CHECK(upload_probe::calls == before_first_draw + 2);
        CHECK(!render(primary, source, target, WindowDrawMode::Owner, 2, error));
        CHECK(upload_probe::calls == before_first_draw + 2);
        CHECK(primary.window_pose(WindowPoseSelection::Committed) &&
            primary.window_pose(WindowPoseSelection::Committed)->tick == 1);
        CHECK(primary.window_pose(WindowPoseSelection::Staged) &&
            primary.window_pose(WindowPoseSelection::Staged)->tick == 3);
        CHECK(render(primary, source, resized, WindowDrawMode::Replay, 1, error));
        CHECK(pixel_is(resized.pixel(12, 12), {128, 0, 0, 128}, "replay after replacement remains committed"));
        CHECK(upload_probe::calls == before_first_draw + 2);

        // Clear the complete private target before constraining the raster to its clip.
        const Clip owner_clip{0, 0, 16, 32};
        clipped.fill(OLD_PIXEL);
        clipped.target.private_clip = owner_clip;
        target.target.private_clip = owner_clip;
        CHECK(render(primary, source, clipped, WindowDrawMode::Owner, 3, error));
        const auto committed3 = primary.window_pose(WindowPoseSelection::Committed);
        CHECK(committed3 && committed3->tick == 3);
        CHECK(committed3 && staged3 && committed3->pose.progress == staged3->pose.progress);
        CHECK(upload_probe::calls == before_first_draw + 4);
        CHECK(pixel_is(clipped.pixel(14, 16), {0, 255, 0, 255}, "geometry inside private clip"));
        CHECK(pixel_is(clipped.pixel(24, 16), {0, 0, 0, 0}, "clip clears old pixels outside geometry"));
        CHECK(pixel_is(clipped.pixel(2, 16), {0, 0, 0, 0}, "clip clears empty pixels inside target"));
        CHECK(render(primary, source, target, WindowDrawMode::Owner, 3, error));
        CHECK(upload_probe::calls == before_first_draw + 4);
        CHECK(pixel_is(target.pixel(14, 16), {0, 255, 0, 255}, "duplicate owner retains newest event bank"));
        CHECK(pixel_is(target.pixel(24, 16), {0, 0, 0, 0}, "duplicate owner reuses its committed clip"));
        CHECK(primary.window_pose(WindowPoseSelection::Committed) &&
            primary.window_pose(WindowPoseSelection::Committed)->pose.progress ==
                (committed3 ? committed3->pose.progress : -1.F));

        auto bypass_tick = observation(4, Event::Move);
        bypass_tick.flags |= HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
        CHECK(observe_only(primary, bypass_tick, green, error));
        CHECK(primary.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(observe_only(primary, observation(5, Event::Close), green, error));
        CHECK(primary.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(observe_project(primary, observation(6, Event::Move), green, error));
        const auto after_close_stage = primary.window_pose(WindowPoseSelection::Staged);
        CHECK(after_close_stage && after_close_stage->tick == 6 &&
            after_close_stage->pose.bounds[2] == 35.0);

        // A second Store starts its own solver/RNG and uses its own compatible event bank.
        auto sibling_tick = observation(1, Event::Open, ACQUISITION_SEED + 1, EVENT_SEED + 2);
        CHECK(observe_project(sibling, sibling_tick, blue, error));
        const auto sibling_stage = sibling.window_pose(WindowPoseSelection::Staged);
        CHECK(sibling_stage && sibling_stage->tick == 1);
        CHECK(sibling_stage && sibling_stage->pose.bounds[2] == 32.0);
        CHECK(sibling_stage && std::abs(sibling_stage->pose.progress -
            expected_progress(initial_rng(ACQUISITION_SEED + 1, EVENT_SEED + 2), 1)) < 0.0001F);
        CHECK(render(sibling, source, healthy_target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(healthy_target.pixel(8, 16), {0, 0, 128, 128}, "independent Store keeps its bank and step count"));
        CHECK(primary.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(primary.window_pose(WindowPoseSelection::Staged) == after_close_stage);

        // The second of two staged-buffer uploads fails. The owner retires atomically,
        // restores incoming GLES bindings, and leaves another Store usable.
        Instance fault;
        Instance survivor;
        CHECK(fault.initialize(program, 32, 32, error));
        CHECK(survivor.initialize(program, 32, 32, error));
        CHECK(observe_project(fault, observation(1, Event::Open), red, error));
        CHECK(render(fault, source, fault_target, WindowDrawMode::Owner, 1, error));
        CHECK(observe_project(fault, observation(2, Event::Move), green, error));
        fault_target.fill(OLD_PIXEL);
        GLuint sentinel_buffer = 0;
        glGenBuffers(1, &sentinel_buffer);
        glBindBuffer(GL_ARRAY_BUFFER, sentinel_buffer);
        glBufferData(GL_ARRAY_BUFFER, 16, nullptr, GL_STATIC_DRAW);
        glBindFramebuffer(GL_FRAMEBUFFER, healthy_target.target.framebuffer);
        GLint prior_array = 0, prior_framebuffer = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prior_array);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prior_framebuffer);
        GLint prior_active_texture = 0, prior_texture = 0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prior_active_texture);
        glActiveTexture(GL_TEXTURE3);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prior_texture);
        GLuint sentinel_texture = 0;
        glGenTextures(1, &sentinel_texture);
        glBindTexture(GL_TEXTURE_2D, sentinel_texture);
        CHECK(glGetError() == GL_NO_ERROR);
        upload_probe::armed_calls = 0;
        upload_probe::fail_second = true;
        const bool fault_owner = render(fault, source, fault_target, WindowDrawMode::Owner, 2, error);
        CHECK(!fault_owner);
        CHECK(!upload_probe::fail_second);
        CHECK(upload_probe::armed_calls == 2);
        GLint restored_array = 0, restored_framebuffer = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &restored_array);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &restored_framebuffer);
        CHECK(restored_array == prior_array);
        CHECK(restored_framebuffer == prior_framebuffer);
        GLint restored_active_texture = 0, restored_texture = 0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &restored_active_texture);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &restored_texture);
        CHECK(restored_active_texture == GL_TEXTURE3);
        CHECK(restored_texture == static_cast<GLint>(sentinel_texture));
        CHECK(glGetError() == GL_NO_ERROR);
        CHECK(!render(fault, source, fault_target, WindowDrawMode::Replay, 1, error));
        CHECK(fault.window_pose(WindowPoseSelection::Committed) == nullptr);
        CHECK(pixel_is(fault_target.pixel(8, 16), OLD_PIXEL, "failed owner does not partially render"));

        CHECK(observe_project(survivor, observation(1, Event::Open), blue, error));
        CHECK(render(survivor, source, healthy_target, WindowDrawMode::Owner, 1, error));
        CHECK(pixel_is(healthy_target.pixel(8, 16), {0, 0, 128, 128}, "upload fault leaves sibling Store healthy"));
        glDeleteBuffers(1, &sentinel_buffer);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prior_texture));
        glDeleteTextures(1, &sentinel_texture);
        glActiveTexture(static_cast<GLenum>(prior_active_texture));
        CHECK(glGetError() == GL_NO_ERROR);
        lifecycle_output_layout(wasm);
        lifecycle_blur_replay(wasm);
        lifecycle_blur_pair_pose(wasm);
        lifecycle_blur_worker_pair(worker_wasm, close_wasm);
        lifecycle_private_intermediates(wasm);
        lifecycle_transient_resize(wasm);
        lifecycle_output_depth(wasm, source);
        lifecycle_final_depth_shared(wasm, source);
        lifecycle_block_destination_over(wasm);
        snapshot_affine(wasm, source, healthy_target);
        lower_scene_input(wasm, source, healthy_target);
        canonical_receipt_policy();
        cropped_receipt_viewport(wasm, source);
        physical_viewport_replay(wasm, source);
        lifecycle_input_projection(wasm, source);
        clipped_receipt_point_raster(wasm, source);
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        diagnostic_committed_replay(wasm, source);
        diagnostic_solver_trials(wasm, source);
#endif
        owned_update_tail(wasm, source, healthy_target);
        owned_field_feedback(wasm, source, healthy_target, backend);
        first_owner_extent(wasm);
        worker_lifecycle(worker_wasm, backend);
        open_worker_host_drive(worker_wasm);
        open_worker_preparation_backpressure(worker_wasm);
        v3_worker_move_resize_admission(close_wasm);
        v3_normalized_indexed_motion(close_wasm);
        v3_motion_backpressure(close_wasm);
        v3_worker_edge_admission(close_wasm);
        v3_worker_obstacle_admission(close_wasm);
        v3_open_close_host_adapter(close_wasm, backend);
        window_handoff_host_transfer(handoff_wasm, worker_wasm);
        static_indexed_prefix(wasm);
        worker_indexed_streams(worker_wasm);
        return g_failures == 0;
    }
}  // namespace

int main(int argc, char **argv) {
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    const bool smoke_diagnostics = argc == 3 && (std::string_view(argv[1]) == "--smoke-diagnostics" ||
        std::string_view(argv[1]) == "--smoke-live-off" || std::string_view(argv[1]) == "--smoke-live-on");
#else
    constexpr bool smoke_diagnostics = false;
#endif
    const bool require_es30 = argc == 6 && std::string_view(argv[5]) == "--require-es30";
    if (!smoke_diagnostics && ((argc != 5 && !require_es30) || (argc == 6 && !require_es30))) {
        std::fprintf(stderr, "usage: %s <guest.wasm> <worker-guest.wasm> <handoff-guest.wasm> <close-guest.wasm> [--require-es30]\n", argv[0]);
        return 2;
    }
    gl_harness::CContext context(64, 64);
    if (!context.valid()) {
        std::fprintf(stderr, "SKIP: no GLES context\n");
        return 77;
    }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    if (smoke_diagnostics) {
        std::ifstream guest(argv[2], std::ios::binary);
        if (!guest) {
            std::fprintf(stderr, "cannot read lifecycle guest\n");
            return 1;
        }
        const std::string wasm{std::istreambuf_iterator<char>{guest}, std::istreambuf_iterator<char>{}};
        if (wasm.empty()) return 1;
        SourceImage source;
        if (std::string_view(argv[1]) == "--smoke-diagnostics") {
            diagnostic_committed_replay(wasm, source);
            diagnostic_solver_trials(wasm, source);
        } else {
            smoke_live_timing(wasm, source, std::string_view(argv[1]) == "--smoke-live-on");
            capture_gpu_isolation_tests(source);
            smoke_close_capture_isolation(source, std::string_view(argv[1]) == "--smoke-live-on");
        }
        return g_failures == 0 ? 0 : 1;
    }
#endif
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (require_es30 && (major != 3 || minor != 0)) {
        std::fprintf(stderr, "SKIP: test requires an actual GLES 3.0 context\n");
        return 77;
    }
    if (!require_es30 && !(major > 3 || (major == 3 && minor >= 1))) {
        std::fprintf(stderr, "SKIP: native window compute proof requires GLES 3.1+\n");
        return 77;
    }
    std::fprintf(stderr, "%s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    const auto backend = require_es30 ? hyprimate::compute::Backend::Slibs
                                     : hyprimate::compute::Backend::Native;
    return run(argv[1], argv[2], argv[3], argv[4], backend) ? 0 : 1;
}
