// Opt-in real-time witness for the GLES worker mailbox and fresh Paper Close.
#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "wasm/WindowWorker.hpp"

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>

namespace s = hyprimate::shader;
namespace {
void require(bool ok, const std::string &message) {
    if (!ok) throw std::runtime_error(message);
}
void box(double (&v)[4], double x, double y, double w, double h) {
    v[0] = x; v[1] = y; v[2] = w; v[3] = h;
}
struct Image {
    GLuint texture{}, framebuffer{};
    Image(int width, int height) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "framebuffer incomplete");
    }
    ~Image() { glDeleteFramebuffers(1, &framebuffer); glDeleteTextures(1, &texture); }
};
}

int main(int argc, char **argv) try {
    if (argc != 2) { std::fprintf(stderr, "usage: %s effect.json\n", argv[0]); return 2; }
    gl_harness::CContext context(384, 304);
    if (!context.valid()) return 77;
    auto package = s::load_package(argv[1]);
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package, R"({"duration_ms":5000,"simulation_quality":1})");
    require(bool(values), values ? "" : values.error());
    std::string error;
    s::Program program;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), "program: " + error);
    s::Instance instance;
    require(instance.initialize(program, 320, 240, error), "instance: " + error);
    auto pool = s::make_window_worker_pool();
    require(bool(pool), "worker pool unavailable");
    Image source_image(320, 240), target_image(384, 304);
    const s::Source source{.texture=source_image.texture, .width=320, .height=240};
    const s::Target target{.framebuffer=target_image.framebuffer, .texture=target_image.texture,
        .width=384, .height=304, .domain={-0.1F, -32.F/240.F, 1.2F, 304.F/240.F},
        .clear_before_render=true};
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto previous = start;
    unsigned draws = 0;
    for (std::uint64_t tick = 1; tick <= 1200; ++tick) {
        std::this_thread::sleep_until(start + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>((tick - 1) / 60.0)));
        const auto now = Clock::now();
        const double elapsed = std::chrono::duration<double>(now - start).count();
        const double delta = std::chrono::duration<double>(now - previous).count();
        previous = now;
        HyprimateWindowObservationV1 o{};
        o.tick=tick; o.acquisition_seed=37; o.event_seed=41; o.event=HYPRIMATE_CLOSE;
        o.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT; o.phase=HYPRIMATE_WINDOW_OBSERVE;
        o.flags=HYPRIMATE_WINDOW_DYING | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
        o.delta_s=delta; o.sample_s=delta; o.event_elapsed_s=elapsed;
        o.requested_duration_s=5; o.scale=1;
        box(o.body,100,100,320,240); box(o.goal_body,100,100,320,240);
        box(o.capture,0,0,320,240); box(o.rest_capture,0,0,320,240);
        box(o.screen,0,0,1280,960); box(o.work_area,0,0,1280,960);
        HyprimateWindowStepResultV1 step{};
        require(instance.observe_window(o, *values, step, error), "observe: " + error);
        const s::Frame frame{.tick=tick, .event=s::Event::Close, .elapsed=float(elapsed),
            .delta=float(delta), .duration=5, .width=320, .height=240, .scale=1};
        o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0;
        const auto status = instance.project_worker_window(o, frame, error);
        require(status != s::WindowProjectStatus::Error, "project: " + error);
        if (status == s::WindowProjectStatus::Complete) {
            std::printf("Paced fresh Close wall_s=%.6f ticks=%llu draws=%u\n", elapsed,
                static_cast<unsigned long long>(tick), draws);
            return 0;
        }
        if (!instance.authorize_worker_window(tick, *pool, error))
            throw std::runtime_error("authorize: " + error);
        if (status == s::WindowProjectStatus::Staged) {
            const auto serial = instance.window_worker_serial(true);
            require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error), "draw: " + error);
            require(instance.note_owner_draw(serial, 1, tick) &&
                instance.confirm_presented(serial, 1, tick, s::PresentationProvenance::Exact), "presentation confirmation");
            ++draws;
        }
    }
    throw std::runtime_error("fresh Close did not complete within 20 seconds");
} catch (const std::exception &e) {
    std::fprintf(stderr, "Paper Close pacing replay: %s\n", e.what());
    return 1;
}
