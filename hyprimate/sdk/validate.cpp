// Host-side package validator, linked against the same parser and GLES runtime as Hyprimate.
#include "shader/GlesRuntime.hpp"
#include "GlHarness.hpp"
#include <EGL/egl.h>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace hyprimate;
compute::GlResolver::Proc resolve(const char *name, void *) noexcept {
    return reinterpret_cast<compute::GlResolver::Proc>(eglGetProcAddress(name));
}
bool current(void *owner) noexcept { return eglGetCurrentContext() == *static_cast<EGLContext *>(owner); }
}
int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        std::fprintf(stderr, "usage: %s effect.json [auto|native|slibs]\n", argv[0]); return 2;
    }
    compute::Backend backend = compute::Backend::Auto;
    if (argc == 3) {
        const std::string_view route(argv[2]);
        if (route == "native") backend = compute::Backend::Native;
        else if (route == "slibs") backend = compute::Backend::Slibs;
        else if (route != "auto") { std::fprintf(stderr, "invalid backend\n"); return 2; }
    }
    auto package = shader::load_package(argv[1]);
    if (!package) { std::fprintf(stderr, "package: %s\n", package.error().c_str()); return 1; }
    auto values = shader::parameter_values(*package);
    if (!values) { std::fprintf(stderr, "parameters: %s\n", values.error().c_str()); return 1; }
    gl_harness::CContext context(32, 32);
    if (!context.valid()) { std::fprintf(stderr, "no GLES context; set EGL_PLATFORM=surfaceless if supported\n"); return 1; }
    std::fprintf(stderr, "%s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    EGLContext owner = eglGetCurrentContext();
    compute::GlResolver resolver{resolve, current, &owner};
    shader::Program program;
    std::string error;
    bool window = package->window_lifecycle.has_value();
    bool ok = window ? program.initialize_window(std::move(*package), *values, error, eglGetProcAddress, resolver, backend)
                     : program.initialize(std::move(*package), *values, error, eglGetProcAddress, resolver, backend);
    if (!ok) { std::fprintf(stderr, "prepare: %s\n", error.c_str()); return 1; }
    shader::Instance instance;
    if (!instance.initialize(program, 32, 32, error)) {
        std::fprintf(stderr, "instance: %s\n", error.c_str()); return 1;
    }
    std::printf("PASS: package parsed, validated, compiled and allocated; guest stages and draws not executed\n");
    return 0;
}
