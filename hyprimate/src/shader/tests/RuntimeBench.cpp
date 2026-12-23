#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"

namespace {
    using Clock = std::chrono::steady_clock;
    using BeginQuery = void (*)(GLenum, GLuint);
    using EndQuery = void (*)(GLenum);
    using QueryResult = void (*)(GLuint, GLenum, GLuint64 *);
    constexpr GLenum TIME_ELAPSED = 0x88BF, GPU_DISJOINT = 0x8FBB;

    hyprimate::compute::GlResolver::Proc resolve_compute(const char *name, void *) noexcept {
        return reinterpret_cast<hyprimate::compute::GlResolver::Proc>(eglGetProcAddress(name));
    }

    bool compute_context_current(void *context) noexcept {
        return eglGetCurrentContext() == *static_cast<const EGLContext *>(context);
    }

    bool run(const std::filesystem::path &path, unsigned width, unsigned height,
        std::string_view workload = "window", unsigned active_count = 0, bool wasm_profile = false) {
        const auto parse_start = Clock::now();
        auto loaded = hyprimate::shader::load_package(path.string());
        if (!loaded) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), loaded.error().c_str());
            return false;
        }
        auto package = std::move(*loaded);
        auto values = hyprimate::shader::parameter_values(package);
        if (!values) return false;
        const auto compile_start = Clock::now();
        EGLContext context = eglGetCurrentContext();
        hyprimate::shader::Program program;
        hyprimate::shader::Instance instance;
        std::string error;
        const bool has_wasm = std::ranges::any_of(package.passes,
            [](const auto &pass) { return !pass.cpu.empty(); });
        if (wasm_profile && !has_wasm) {
            std::fprintf(stderr, "%s: --wasm-profile requires a package with a WASM CPU stage\n",
                path.c_str());
            return false;
        }
        const hyprimate::compute::GlResolver compute{resolve_compute, compute_context_current, &context};
        const bool prepared = program.initialize(std::move(package), *values, error, eglGetProcAddress, compute);
        const auto allocation_start = Clock::now();
        if (!prepared || !instance.initialize(program, width, height, error)) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
            instance.release();
            program.release();
            return false;
        }
        const auto allocated = Clock::now();
        GLuint textures[2]{}, framebuffer = 0;
        glGenTextures(2, textures);
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4, 255);
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = 64;
            pixels[i + 1] = 128;
            pixels[i + 2] = 192;
        }
        for (unsigned i = 0; i < 2; ++i) {
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, static_cast<GLsizei>(width),
                static_cast<GLsizei>(height));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
        glBindTexture(GL_TEXTURE_2D, textures[0]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(width),
            static_cast<GLsizei>(height), GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
        using namespace hyprimate::shader;
        Source source{textures[0], width, height};
        std::array<Interaction, MAX_INTERACTIONS> records{};
        const bool wallpaper = program.package().environment.original;
        const bool settled = workload == "settled";
        const bool tail = workload == "tail";
        const auto set_batch = [&](unsigned count, unsigned step) {
            for (unsigned i = 0; i < count; ++i) {
                const auto x = float((step + i * 11) % 70) * .01F;
                const auto y = float(i % 3) * .16F + .27F;
                records[i] = {{{x, y, .28F, .32F}, {x - .01F, y, .28F, .32F},
                    {.6F, 0, 0, 0}, {2.F, 1.F, float(i + 1), 1.F}}};
            }
            source.environment.interactions = std::span{records}.first(count);
        };
        if (wallpaper) {
            source.environment.original = source.texture;
            source.environment.output_size = {float(width), float(height)};
        }
        const hyprimate::shader::Target target{framebuffer, textures[1], width, height};
        hyprimate::shader::Frame frame;
        frame.event = wallpaper ? Event::Wallpaper : Event::Open;
        frame.width = static_cast<float>(width);
        frame.height = static_cast<float>(height);
        frame.duration = 3;
        frame.delta = 1.0F / 60;
        frame.seed = 42;
        frame.pointer_valid = true;
        bool success = true;
        auto first_submit = Clock::duration::zero();
        for (unsigned i = 0; i < 8; ++i) {
            frame.tick = i + 1;
            frame.elapsed += frame.delta;
            frame.progress = settled ? 1.F : frame.elapsed / frame.duration;
            set_batch(tail ? 3 : active_count, i);
            instance.advance(frame);
            const auto submit_start = Clock::now();
            if (!instance.render(source, target, true, error)) { success = false; break; }
            if (i == 0) first_submit = Clock::now() - submit_start;
        }
        // Only measurement boundaries synchronize; production execution must not.
        glFinish();
        if (wasm_profile) instance.profile_wasm(true);
        const auto before = instance.statistics();
        auto begin = reinterpret_cast<BeginQuery>(eglGetProcAddress("glBeginQueryEXT"));
        auto end = reinterpret_cast<EndQuery>(eglGetProcAddress("glEndQueryEXT"));
        auto result = reinterpret_cast<QueryResult>(eglGetProcAddress("glGetQueryObjectui64vEXT"));
        const auto *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
        const bool timer = begin && end && result && extensions &&
                           std::string_view(extensions).find("GL_EXT_disjoint_timer_query") != std::string_view::npos;
        GLuint query = 0;
        if (timer) { glGenQueries(1, &query); begin(TIME_ELAPSED, query); }
        constexpr unsigned FRAMES = 120;
        const bool custom = workload == "custom";
        std::array<Clock::duration, FRAMES> submit_samples;
        const auto start = Clock::now();
        for (unsigned i = 0; success && i < FRAMES; ++i) {
            ++frame.tick;
            frame.elapsed += frame.delta;
            frame.progress = settled ? 1.F : std::min(frame.elapsed / frame.duration, 0.95F);
            set_batch(active_count, i + 8);
            if (!settled) instance.advance(frame);
            const auto frame_start = custom ? Clock::now() : Clock::time_point{};
            success = instance.render(source, target, !settled, error);
            if (custom) submit_samples[i] = Clock::now() - frame_start;
        }
        const auto submitted = Clock::now();
        if (timer) end(TIME_ELAPSED);
        glFinish();
        const auto complete = Clock::now();
        GLuint64 gpu_ns = 0;
        GLint disjoint = 0;
        if (timer) {
            result(query, GL_QUERY_RESULT, &gpu_ns);
            glGetIntegerv(GPU_DISJOINT, &disjoint);
            glDeleteQueries(1, &query);
        }
        const auto after = instance.statistics();
        const double submit_us = std::chrono::duration<double, std::micro>(submitted - start).count() / FRAMES;
        const double completed_us = std::chrono::duration<double, std::micro>(complete - start).count() / FRAMES;
        std::printf("{\"effect\":\"%s\",\"width\":%u,\"height\":%u,\"frames\":%u,"
                    "\"submit_us_per_frame\":%.3f,\"completed_us_per_frame\":%.3f,",
            custom ? "custom" : path.parent_path().filename().c_str(), width, height, FRAMES,
            submit_us, completed_us);
        if (timer && !disjoint) std::printf("\"gpu_us_per_frame\":%.3f,", static_cast<double>(gpu_ns) / (1000 * FRAMES));
        else std::printf("\"gpu_us_per_frame\":null,");
        std::printf("\"workload\":\"%.*s\",\"interactions\":%u,", static_cast<int>(workload.size()),
            workload.data(), active_count);
        auto us = [](Clock::duration duration) { return std::chrono::duration<double, std::micro>(duration).count(); };
        if (custom && success) {
            std::ranges::sort(submit_samples);
            const auto percentile = [&](unsigned p) {
                return us(submit_samples[(FRAMES * p + 99) / 100 - 1]);
            };
            std::printf("\"submit_p50_us\":%.3f,\"submit_p95_us\":%.3f,\"submit_p99_us\":%.3f,",
                percentile(50), percentile(95), percentile(99));
        }
        if (wasm_profile) {
            const auto stats = instance.wasm_statistics();
            const auto entries = stats.entry_calls;
            const auto host_calls = stats.host_calls;
            const auto math_calls = stats.math_calls;
            const auto transfer_bytes = stats.transfer_bytes;
            const auto inclusive_ns = stats.inclusive_ns;
            const auto host_ns = stats.host_ns;
            const auto worker_fuel = stats.worker_fuel;
            // Residual includes engine-boundary/runtime overhead and instrumentation;
            // it is not pure guest execution time.
            const auto guest_bridge_ns = inclusive_ns >= host_ns ? inclusive_ns - host_ns : 0;
            const double divisor = static_cast<double>(entries);
            std::printf("\"wasm_profile\":true,\"wasm_entry_calls\":%llu,"
                        "\"wasm_host_calls\":%llu,\"wasm_transfer_bytes\":%llu,"
                        "\"wasm_worker_fuel\":%llu,\"wasm_mean_inclusive_us_per_entry\":%.3f,"
                        "\"wasm_mean_host_us_per_entry\":%.3f,"
                        "\"wasm_mean_guest_plus_bridge_us_per_entry\":%.3f,",
                static_cast<unsigned long long>(entries), static_cast<unsigned long long>(host_calls),
                static_cast<unsigned long long>(transfer_bytes),
                static_cast<unsigned long long>(worker_fuel),
                entries ? inclusive_ns / divisor / 1000.0 : 0.0,
                entries ? host_ns / divisor / 1000.0 : 0.0,
                entries ? guest_bridge_ns / divisor / 1000.0 : 0.0);
        }
        std::printf("\"parse_us\":%.3f,\"prepare_us\":%.3f,\"allocate_us\":%.3f,\"first_submit_us\":%.3f,",
            us(compile_start - parse_start), us(allocation_start - compile_start),
            us(allocated - allocation_start), us(first_submit));
        std::printf("\"allocation_calls_during_frames\":%llu,\"upload_bytes_during_frames\":%llu,"
                    "\"copy_bytes_during_frames\":%llu,\"draws_during_frames\":%llu,"
                    "\"instance_bytes\":%llu}\n",
            static_cast<unsigned long long>(after.allocations - before.allocations),
            static_cast<unsigned long long>(after.upload_bytes - before.upload_bytes),
            static_cast<unsigned long long>(after.copy_bytes - before.copy_bytes),
            static_cast<unsigned long long>(after.draws - before.draws),
            static_cast<unsigned long long>(after.allocated_bytes));
        if (!success) std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
        success = success && after.allocations == before.allocations && after.copy_bytes == before.copy_bytes;
        instance.release();
        program.release();
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(2, textures);
        return success && glGetError() == GL_NO_ERROR;
    }
}

int main(int argc, char **argv) {
    const auto option = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
    const bool environment = argc == 2 && option == "--environment";
    const bool custom = argc == 3 && option == "--package";
    const bool wasm_profile = argc == 3 && option == "--wasm-profile";
    if (argc > 1 && !environment && !custom && !wasm_profile) {
        std::fprintf(stderr,
            "usage: %s [--environment | --package effect.json | --wasm-profile effect.json]\n",
            argv[0]);
        return EXIT_FAILURE;
    }
    gl_harness::CContext context;
    if (!context.valid()) return 77;
    std::fprintf(stderr, "GL_VENDOR=%s\nGL_RENDERER=%s\nGL_VERSION=%s\n",
        glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));
    if (custom || wasm_profile)
        return run(argv[2], 1920, 1080, "custom", 0, wasm_profile) ? EXIT_SUCCESS : EXIT_FAILURE;
    bool success = true;
    for (const auto &[width, height] : {std::pair{1280U, 720U}, std::pair{1920U, 1080U},
             std::pair{2560U, 1440U}, std::pair{3840U, 2160U}}) {
        if (environment) {
            if (height == 720) continue;
            for (const auto *name : {"reactive-water", "reactive-burn"}) {
                const auto path = std::filesystem::path{HYPRIMATE_SHADER_EXAMPLES} / name / "effect.json";
                const std::array workloads{std::pair{"one", 1U}, std::pair{"multiple", 8U},
                    std::pair{"tail", 0U}, std::pair{"continuous", 0U}, std::pair{"settled", 0U}};
                for (const auto &[label, count] : workloads) {
                    success = run(path, width, height, label, count) && success;
                }
            }
            continue;
        }
        for (const auto *name : {"fade", "diffusion", "particles"}) {
            success = run(std::filesystem::path{HYPRIMATE_SHADER_EXAMPLES} / name / "effect.json",
                          width, height) && success;
        }
    }
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
