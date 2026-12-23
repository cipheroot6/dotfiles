// Render-proof tests for the staged compute and geometry WASM packages.
#include "shader/GlesRuntime.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "Check.hpp"
#include "GlHarness.hpp"

namespace {
    bool fail_next_field_upload = false;
}

extern "C" void GL_APIENTRY __real_glTexSubImage2D(GLenum target, GLint level, GLint x,
    GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *data);
extern "C" void GL_APIENTRY __wrap_glTexSubImage2D(GLenum target, GLint level, GLint x,
    GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *data) {
    if (fail_next_field_upload && (format == GL_RED_INTEGER || format == GL_RGBA_INTEGER)) {
        fail_next_field_upload = false;
        width = -1;
    }
    __real_glTexSubImage2D(target, level, x, y, width, height, format, type, data);
}

namespace {
    using namespace hyprimate::shader;
    using Pixel = std::array<std::uint8_t, 4>;

    hyprimate::compute::GlResolver::Proc resolve_compute(const char *name, void *) noexcept {
        return reinterpret_cast<hyprimate::compute::GlResolver::Proc>(eglGetProcAddress(name));
    }
    bool compute_context_current(void *owner) noexcept {
        return owner && eglGetCurrentContext() == *static_cast<EGLContext *>(owner);
    }

    struct Images {
        Source source{};
        Target target{};
        bool valid = false;

        explicit Images(Pixel source_color) {
            glGenTextures(1, &source.texture);
            glBindTexture(GL_TEXTURE_2D, source.texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                source_color.data());
            source.width = source.height = 1;

            glGenTextures(1, &target.texture);
            glBindTexture(GL_TEXTURE_2D, target.texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
            glGenFramebuffers(1, &target.framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                target.texture, 0);
            target.width = target.height = 32;
            valid = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        ~Images() {
            glDeleteFramebuffers(1, &target.framebuffer);
            glDeleteTextures(1, &target.texture);
            glDeleteTextures(1, &source.texture);
        }
        Pixel pixel(GLint x, GLint y) const {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, target.framebuffer);
            Pixel result{};
            glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
            return result;
        }
        Pixel center() const { return pixel(16, 16); }
    };

    bool pixel_is(Pixel actual, Pixel expected, const char *what) {
        for (std::size_t i = 0; i < actual.size(); ++i) {
            if (std::abs(static_cast<int>(actual[i]) - static_cast<int>(expected[i])) > 2) {
                std::fprintf(stderr, "%s pixel was (%u,%u,%u,%u), expected (%u,%u,%u,%u)\n",
                    what, unsigned(actual[0]), unsigned(actual[1]), unsigned(actual[2]), unsigned(actual[3]),
                    unsigned(expected[0]), unsigned(expected[1]), unsigned(expected[2]), unsigned(expected[3]));
                return false;
            }
        }
        return true;
    }

    bool render(Instance &instance, Images &images, bool live, std::string &error) {
        return instance.render(images.source, images.target, live, error);
    }

bool run_package(const std::string &package_dir, hyprimate::compute::Backend backend,
    GLint major, GLint minor, const hyprimate::compute::GlResolver &compute_resolver) {
    auto loaded = load_package(package_dir + "/effect.json");
    CHECK(loaded.has_value());
    if (!loaded) {
        std::fprintf(stderr, "%s\n", loaded.error().c_str());
        return false;
    }
    auto values = parameter_values(*loaded);
    CHECK(values.has_value());
    if (!values) return false;

    Program program;
    std::string error;
    if (!program.initialize(std::move(*loaded), *values, error, eglGetProcAddress,
            compute_resolver, backend)) {
        std::fprintf(stderr, "prepare: %s\n", error.c_str());
        CHECK(false);
        return false;
    }
    Images first_images({20, 128, 30, 255});
    Images sibling_images({220, 64, 10, 255});
    CHECK(first_images.valid && sibling_images.valid);
    if (!first_images.valid || !sibling_images.valid) return false;
    Instance first, sibling;
    CHECK(!first.initialize(program, 32, 32, error, MAX_INSTANCE_BYTES - 31 * 1024 * 1024));
    CHECK(error.find("storage budget") != std::string::npos);
    CHECK(first.initialize(program, 32, 32, error));
    CHECK(sibling.initialize(program, 32, 32, error));
    if (g_failures) return false;

    CHECK(!render(first, first_images, false, error));
    CHECK(render(first, first_images, true, error));
    CHECK(pixel_is(first_images.center(), {72, 128, 8, 255}, "first initialization"));
    CHECK(render(sibling, sibling_images, true, error));
    CHECK(pixel_is(sibling_images.center(), {72, 64, 8, 255}, "independent sibling initialization"));

    const auto primed = first.compute_statistics();
    const bool native = backend == hyprimate::compute::Backend::Native;
    CHECK(primed.native_dispatches == (native ? 1u : 0u));
    CHECK(primed.slibs_dispatches == (native ? 0u : 1u));
    if (major == 3 && minor == 0) CHECK(primed.slibs_dispatches == 1);

    Frame tick{};
    tick.tick = 1;
    tick.delta = 0.1F;
    first.advance(tick);
    tick.delta = 0.9F;
    first.advance(tick);  // Duplicate IDs are ignored rather than consuming another update.
    CHECK(render(first, first_images, false, error));
    CHECK(pixel_is(first_images.center(), {72, 128, 8, 255}, "read-only capture"));
    CHECK(first.compute_statistics().native_dispatches == primed.native_dispatches);
    CHECK(first.compute_statistics().slibs_dispatches == primed.slibs_dispatches);

    CHECK(render(first, first_images, true, error));
    CHECK(pixel_is(first_images.center(), {143, 128, 88, 255}, "single committed update"));
    CHECK(first.compute_statistics().native_dispatches == (native ? 2u : 0u));
    CHECK(first.compute_statistics().slibs_dispatches == (native ? 0u : 2u));
    CHECK(render(sibling, sibling_images, false, error));
    CHECK(pixel_is(sibling_images.center(), {72, 64, 8, 255}, "sibling redraw uses its own parameters"));

    tick.tick = 2;
    tick.delta = 0.1F;
    first.advance(tick);
    CHECK(render(first, first_images, false, error));
    CHECK(pixel_is(first_images.center(), {143, 128, 88, 255}, "capture leaves later update pending"));
    CHECK(render(first, first_images, true, error));
    CHECK(pixel_is(first_images.center(), {223, 128, 167, 255}, "post-replay advancement"));

    tick.tick = 1;
    tick.delta = 0.1F;
    sibling.advance(tick);
    CHECK(render(sibling, sibling_images, true, error));
    CHECK(pixel_is(sibling_images.center(), {143, 64, 88, 255}, "sibling owns independent WASM and GPU state"));

    const auto stats = first.compute_statistics();
    CHECK(stats.native_dispatches == (native ? 3u : 0u));
    CHECK(stats.slibs_dispatches == (native ? 0u : 3u));

    // Author a deliberately narrower parameter grant. The first update fits;
    // the next does not. A failed live pass must not present or be replayed.
    Package limited = program.package();
    limited.parameters.front().maximum = 0.2;
    Program fault_program;
    if (!fault_program.initialize(std::move(limited), *values, error, eglGetProcAddress,
            compute_resolver, backend)) {
        std::fprintf(stderr, "prepare fault program: %s\n", error.c_str());
        return false;
    }
    Instance fault, survivor;
    CHECK(fault.initialize(fault_program, 32, 32, error));
    CHECK(survivor.initialize(fault_program, 32, 32, error));
    tick.tick = 1;
    fault.advance(tick);
    CHECK(render(fault, first_images, true, error));
    tick.tick = 2;
    fault.advance(tick);
    CHECK(!render(fault, first_images, true, error));
    CHECK(error.find("invalid typed parameter") != std::string::npos);
    CHECK(pixel_is(first_images.center(), {143, 128, 88, 255}, "fault leaves target untouched"));
    CHECK(!render(fault, first_images, false, error));
    CHECK(render(survivor, sibling_images, true, error));
    CHECK(pixel_is(sibling_images.center(), {72, 64, 8, 255}, "healthy sibling after fault"));

    // An error inside the portable uploader must stop the current live
    // transaction before either dispatch or final presentation.
    tick.tick = 3;
    first.advance(tick);
    fail_next_field_upload = true;
    CHECK(!render(first, first_images, true, error));
    CHECK(!fail_next_field_upload);
    CHECK(error.find("uploading WASM field") != std::string::npos);
    CHECK(pixel_is(first_images.center(), {143, 128, 88, 255}, "GL fault leaves target untouched"));
    CHECK(!render(first, first_images, false, error));
    CHECK(render(sibling, sibling_images, false, error));
    CHECK(pixel_is(sibling_images.center(), {143, 64, 88, 255}, "GL fault does not corrupt sibling"));
    CHECK(glGetError() == GL_NO_ERROR);
    return g_failures == 0;
}

    bool run_mesh(const std::string &package_dir) {
        const auto loaded = load_package(package_dir + "/effect.json");
        if (!loaded) {
            std::fprintf(stderr, "load mesh package: %s\n", loaded.error().c_str());
            return false;
        }
        const auto values = parameter_values(*loaded);
        if (!values) return false;
        auto invalid = *loaded;
        invalid.meshes.front().instances = 2; // The declared parameter can still select three.
        CHECK(!validate_package(invalid));
        invalid = *loaded;
        invalid.meshes.front().indices.resize(3); // Six is outside the index prefix.
        CHECK(!validate_package(invalid));
        invalid = *loaded;
        invalid.parameters.front().initial.type = ValueType::Float;
        CHECK(!validate_package(invalid));

        Program program;
        Instance instance;
        std::string error;
        if (!program.initialize(*loaded, *values, error, eglGetProcAddress) ||
            !instance.initialize(program, 32, 32, error)) {
            std::fprintf(stderr, "prepare mesh package: %s\n", error.c_str());
            return false;
        }
        CHECK(program.compute_capabilities() == nullptr);
        constexpr Pixel BASE{35, 54, 73, 255};
        Images images(BASE);
        if (!images.valid) return false;
        const auto draw = [&](bool live) {
            const bool ok = render(instance, images, live, error);
            if (!ok) std::fprintf(stderr, "draw mesh package: %s\n", error.c_str());
            CHECK(ok);
        };
        draw(true);
        CHECK(pixel_is(images.pixel(6, 16), BASE, "zero instances leave source unmodified"));
        CHECK(instance.statistics().draws == 1); // Only the source was submitted.

        Frame frame{.tick = 1, .progress = 0.25F};
        instance.advance(frame);
        draw(true);
        CHECK(pixel_is(images.pixel(6, 16), {255, 0, 0, 255}, "one visible indexed instance"));
        CHECK(pixel_is(images.center(), BASE, "second instance is hidden"));

        frame.tick = 2;
        frame.progress = 0.55F;
        instance.advance(frame);
        draw(false);
        CHECK(pixel_is(images.center(), BASE, "replay retains the committed instance count"));
        draw(true);
        CHECK(pixel_is(images.center(), {0, 255, 0, 255}, "second instance after live update"));
        CHECK(pixel_is(images.pixel(25, 16), BASE, "third instance is hidden"));

        frame.tick = 3;
        frame.progress = 0.85F;
        instance.advance(frame);
        draw(true);
        CHECK(pixel_is(images.pixel(24, 14), {0, 0, 255, 255}, "third instance uses first triangle"));
        CHECK(pixel_is(images.pixel(27, 18), BASE, "second triangle is outside the index prefix"));

        auto direct = *loaded;
        std::erase_if(direct.passes, [](const Pass &pass) { return pass.name == "source"; });
        const auto zero_indices = parameter_values(direct,
            R"({"visibleIndices":0,"visibleInstances":3})");
        Program direct_program;
        Instance direct_instance;
        if (!zero_indices || !direct_program.initialize(std::move(direct), *zero_indices, error, eglGetProcAddress) ||
            !direct_instance.initialize(direct_program, 32, 32, error)) {
            std::fprintf(stderr, "prepare direct mesh package: %s\n", error.c_str());
            return false;
        }
        CHECK(direct_program.can_composite_direct());
        const std::array clips{Clip{0, 0, 32, 32}};
        bool submitted = false;
        Target target = images.target;
        target.composite = true;
        target.clips = clips;
        target.submitted = &submitted;
        CHECK(direct_instance.render(images.source, target, true, error));
        CHECK(!submitted);
        CHECK(direct_instance.statistics().draws == 0);
        CHECK(pixel_is(images.pixel(24, 14), {0, 0, 255, 255}, "empty direct draw preserves existing target"));
        CHECK(glGetError() == GL_NO_ERROR);
        return g_failures == 0;
    }

    bool run_index(const std::string &package_dir) {
        const auto loaded = load_package(package_dir + "/effect.json");
        if (!loaded) {
            std::fprintf(stderr, "load streamed indices: %s\n", loaded.error().c_str());
            return false;
        }
        auto overwritten = *loaded;
        overwritten.meshes.front().indices = {0, 1, 2};
        CHECK(!validate_package(overwritten));
        auto missing_writer = *loaded;
        missing_writer.passes.front().outputs.clear();
        const auto invalid_producer = validate_package(missing_writer);
        CHECK(!invalid_producer);
        if (!invalid_producer)
            CHECK(invalid_producer.error().find("mesh index stream read before CPU producer") != std::string::npos);
        std::string error;
        const auto prepare = [&](const Package &package, Program &program, Instance &instance) {
            const auto values = parameter_values(package);
            return values && program.initialize(package, *values, error, eglGetProcAddress) &&
                   instance.initialize(program, 32, 32, error);
        };
        Images images({0, 0, 0, 255});
        if (!images.valid) return false;
        constexpr Pixel INK{235, 61, 184, 255}, EMPTY{0, 0, 0, 0};
        auto unconsumed = *loaded;
        unconsumed.passes.back().mesh = -1;
        unconsumed.passes.back().vertex = default_vertex();
        Program unconsumed_program;
        Instance unconsumed_instance;
        if (!prepare(unconsumed, unconsumed_program, unconsumed_instance)) {
            std::fprintf(stderr, "prepare unused mesh indices: %s\n", error.c_str());
            return false;
        }
        CHECK(render(unconsumed_instance, images, true, error));
        CHECK(pixel_is(images.pixel(16, 16), INK, "unused update-only mesh does not block presentation"));

        const auto is = [&](Pixel left, Pixel right) {
            return pixel_is(images.pixel(8, 16), left, "left streamed triangle") &&
                   pixel_is(images.pixel(24, 16), right, "right streamed triangle");
        };
        Program program;
        Instance instance;
        if (!prepare(*loaded, program, instance)) {
            std::fprintf(stderr, "prepare streamed indices: %s\n", error.c_str());
            return false;
        }
        CHECK(!render(instance, images, true, error));
        CHECK(error.find("requires an initial update tick") != std::string::npos);
        Frame frame{.tick = 1, .progress = .2F};
        instance.advance(frame);
        CHECK(render(instance, images, true, error));
        CHECK(is(INK, EMPTY));
        frame = {.tick = 2, .progress = .5F};
        instance.advance(frame);
        CHECK(render(instance, images, false, error));
        CHECK(is(INK, EMPTY));
        CHECK(render(instance, images, true, error));
        CHECK(is(EMPTY, INK));
        frame = {.tick = 3, .progress = .8F};
        instance.advance(frame);
        CHECK(render(instance, images, true, error));
        CHECK(is(EMPTY, EMPTY));

        auto wide = *loaded;
        wide.meshes.front().index_stream->format = IndexFormat::U32;
        wide.meshes.front().count = 65537;
        wide.passes.front().cpu = "wide_indices";
        std::ifstream wide_guest(HYPRIMATE_WASM_TEST_GUEST, std::ios::binary);
        wide.wasm.assign(std::istreambuf_iterator<char>{wide_guest}, std::istreambuf_iterator<char>{});
        wide.passes.back().vertex = R"(
            out highp vec2 hypr_uv;
            void main() {
                vec2 p = gl_VertexID == 0 ? vec2(-.88, -.58) :
                    gl_VertexID == 1 ? vec2(-.12, -.58) :
                    gl_VertexID == 65536 ? vec2(-.50, .58) : vec2(-3., -3.);
                gl_Position = vec4(p, 0., 1.);
                hypr_uv = p * .5 + .5;
            })";
        Program wide_program;
        Instance wide_instance;
        if (!prepare(wide, wide_program, wide_instance)) {
            std::fprintf(stderr, "prepare u32 indices: %s\n", error.c_str());
            return false;
        }
        wide_instance.advance({.tick = 1, .progress = .2F});
        CHECK(render(wide_instance, images, true, error));
        CHECK(is(INK, EMPTY));
        wide_instance.advance({.tick = 2, .progress = .5F});
        CHECK(!render(wide_instance, images, true, error));
        CHECK(error.find("mesh index exceeds vertex count") != std::string::npos);
        CHECK(is(INK, EMPTY));

        // The guest still writes index 5 when picking the right-hand triangle.
        // With only five vertices admitted, the complete triangle publication
        // must be rejected before touching the borrowed target.
        auto invalid = *loaded;
        invalid.meshes.front().count = 5;
        Program smaller;
        Instance fault;
        if (!prepare(invalid, smaller, fault)) {
            std::fprintf(stderr, "prepare index bounds fixture: %s\n", error.c_str());
            return false;
        }
        fault.advance({.tick = 1, .progress = .2F});
        CHECK(render(fault, images, true, error));
        CHECK(is(INK, EMPTY));
        fault.advance({.tick = 2, .progress = .5F});
        CHECK(!render(fault, images, true, error));
        CHECK(is(INK, EMPTY));
        CHECK(!render(fault, images, false, error));
        instance.advance({.tick = 4, .progress = .5F});
        CHECK(render(instance, images, true, error));
        CHECK(is(EMPTY, INK));
        CHECK(glGetError() == GL_NO_ERROR);
        return g_failures == 0;
    }

    bool hostile_instances_retire(const std::string &package_dir,
        hyprimate::compute::Backend backend, const hyprimate::compute::GlResolver &resolver) {
        auto loaded = load_package(package_dir + "/effect.json");
        CHECK(loaded.has_value());
        if (!loaded) return false;
        auto values = parameter_values(*loaded);
        CHECK(values.has_value());
        if (!values) return false;
        std::ifstream guest(HYPRIMATE_WASM_TEST_GUEST, std::ios::binary);
        const std::string binary{std::istreambuf_iterator<char>{guest}, std::istreambuf_iterator<char>{}};
        CHECK(!binary.empty());
        if (binary.empty()) return false;
        std::string error;
        Program healthy_program;
        CHECK(healthy_program.initialize(*loaded, *values, error, eglGetProcAddress, resolver, backend));
        Images target({20, 128, 30, 255}), peer_target({220, 64, 10, 255});
        CHECK(target.valid && peer_target.valid);
        if (!target.valid || !peer_target.valid) return false;
        // Each hostile export must retire only its own rendering instance and
        // leave the target and a sibling program untouched.
        for (const auto attack : {"trap", "fuel", "call_budget", "bad_range", "bad_alignment",
                                  "direct_oob", "healthy"}) {
            Package hostile = *loaded;
            hostile.wasm = binary;
            for (auto &pass : hostile.passes) if (!pass.cpu.empty()) pass.cpu = attack;
            Program program;
            if (!program.initialize(std::move(hostile), *values, error, eglGetProcAddress, resolver, backend)) {
                std::fprintf(stderr, "prepare %s: %s\n", attack, error.c_str());
                CHECK(false);
                continue;
            }
            Instance bad, peer;
            CHECK(bad.initialize(program, 32, 32, error));
            CHECK(peer.initialize(healthy_program, 32, 32, error));
            glBindFramebuffer(GL_FRAMEBUFFER, target.target.framebuffer);
            glClearColor(0.25F, 0.5F, 0.75F, 1.0F);
            glClear(GL_COLOR_BUFFER_BIT);
            CHECK(!render(bad, target, true, error));
            CHECK(!error.empty());
            CHECK(pixel_is(target.center(), {64, 128, 191, 255}, attack));
            bad.advance({.tick = 2, .delta = 0.01F});
            CHECK(!render(bad, target, true, error));
            CHECK(!render(bad, target, false, error));
            CHECK(render(peer, peer_target, true, error));
            CHECK(pixel_is(peer_target.center(), {72, 64, 8, 255}, "sibling after hostile export"));
            CHECK(glGetError() == GL_NO_ERROR);
        }
        return g_failures == 0;
    }

}

int main(int argc, char **argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    const bool mesh_only = mode == "--mesh", indices = mode == "--index";
    const int path_index = mesh_only || indices ? 2 : 1;
    const bool require_es30 = argc == path_index + 2 &&
        std::string_view(argv[path_index + 1]) == "--require-es30";
    if (argc != path_index + 1 && !require_es30) {
        std::fprintf(stderr, "usage: %s [--mesh|--index] <package-directory> [--require-es30]\n", argv[0]);
        return 2;
    }
    const std::string package_dir = argv[path_index];

    gl_harness::CContext context(32, 32);
    if (!context.valid()) {
        std::fprintf(stderr, "SKIP: no GLES context\n");
        return 77;
    }
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (require_es30 && (major != 3 || minor != 0)) {
        std::fprintf(stderr, "SKIP: test requires an actual GLES 3.0 context\n");
        return 77;
    }
    std::fprintf(stderr, "%s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    if (mesh_only) return run_mesh(package_dir) ? 0 : 1;
    if (indices) return run_index(package_dir) ? 0 : 1;

    EGLContext owner = eglGetCurrentContext();
    const hyprimate::compute::GlResolver compute_resolver{
        resolve_compute, compute_context_current, &owner};
    hyprimate::compute::Device probe;
    auto ready = probe.initialize(compute_resolver);
    if (!ready) {
        std::fprintf(stderr, "SKIP: compute unavailable: %s\n", ready.error().c_str());
        return 77;
    }
    const auto caps = probe.capabilities();
    (void)probe.release();

    bool ran = false;
    bool passed = true;
    for (const auto backend : {hyprimate::compute::Backend::Native,
             hyprimate::compute::Backend::Slibs}) {
        const auto &limits = backend == hyprimate::compute::Backend::Native ? caps.native : caps.slibs;
        if (!limits.available) {
            std::fprintf(stderr, "SKIP %s: %s\n",
                backend == hyprimate::compute::Backend::Native ? "native" : "SLIBS",
                limits.reason.c_str());
            continue;
        }
        ran = true;
        std::fprintf(stderr, "Checking WASM pipeline on %s\n",
            backend == hyprimate::compute::Backend::Native ? "native" : "SLIBS");
        passed &= run_package(package_dir, backend, major, minor, compute_resolver);
        passed &= hostile_instances_retire(package_dir, backend, compute_resolver);
    }
    return !ran ? 77 : passed && g_failures == 0 ? 0 : 1;
}
