// Offscreen package-versus-native Smoke visual qualification.
#include <optional>
#define main smoke_material_tests_unused_main
#include "SmokeMaterialTests.cpp"
#undef main
#include "compute/tests/DrmEglContext.hpp"
#include "SmokeFootprint.hpp"
#include "SmokeVisualHelpers.inc"
#include "SmokeVisualQualification.inc"

int main(int argc, char **argv) {
    using namespace smoke_package_replay;
    if (argc == 2 && std::strcmp(argv[1], "--visual-metrics-self-test") == 0) {
        try { return visual_metrics_self_test(); }
        catch (const std::exception &e) { std::fprintf(stderr, "visual metrics self-test: %s\n", e.what()); return 1; }
    }
    if (argc < 2 || std::strcmp(argv[1], "--qualify") != 0) {
        std::fprintf(stderr, "expected --qualify or --visual-metrics-self-test\n"); return 2;
    }
    std::string node, pci;
    bool nvidia = false, mesa = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view a(argv[i]);
        if (a == "--require-nvidia") nvidia = true;
        else if (a == "--require-es30") mesa = true;
        else if (a == "--render-node" || a == "--require-pci") {
            auto &v = a == "--render-node" ? node : pci;
            if (!v.empty() || i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--")) {
                std::fprintf(stderr, "invalid device option\n"); return 2;
            }
            v = argv[++i];
        } else if (a == "--package" || a == "--timing-json") {
            if (i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--")) {
                std::fprintf(stderr, "missing value for %s\n", argv[i]); return 2;
            }
            ++i;
        } else if (a != "--skip-timing") {
            std::fprintf(stderr, "unsupported qualification option: %s\n", argv[i]); return 2;
        }
    }
    if (std::find(argv + 1, argv + argc, std::string("--skip-timing")) == argv + argc) {
        std::fprintf(stderr, "visual qualification requires --skip-timing\n"); return 2;
    }
    bool has_package = false, has_timing_json = false;
    for (int i = 2; i + 1 < argc; ++i) {
        has_package |= std::strcmp(argv[i], "--package") == 0;
        has_timing_json |= std::strcmp(argv[i], "--timing-json") == 0;
    }
    if (!has_package || !has_timing_json) {
        std::fprintf(stderr, "visual qualification requires --package PATH and --timing-json PATH\n"); return 2;
    }
    if (nvidia == mesa || (nvidia && (node.empty() || pci.empty())) || (mesa && (!node.empty() || !pci.empty()))) {
        std::fprintf(stderr, "select --require-es30 or --require-nvidia with render node and --require-pci BDF\n"); return 2;
    }
    std::optional<hyprimate::compute::fixture::DrmEglContext> device;
    std::optional<gl_harness::CContext> software;
    if (nvidia) {
        std::error_code ec;
        const auto canonical = std::filesystem::canonical(node, ec);
        const auto name = canonical.filename().string();
        if (ec || canonical.parent_path() != "/dev/dri" || !std::string_view(name).starts_with("renderD") ||
            name.size() == 7 || name.find_first_not_of("0123456789", 7) != std::string::npos) {
            std::fprintf(stderr, "invalid DRM render node\n"); return 2;
        }
        const auto dev = std::filesystem::canonical(std::filesystem::path("/sys/class/drm") / name / "device", ec);
        if (ec || dev.filename() != pci) { std::fprintf(stderr, "render-node PCI mismatch\n"); return 2; }
        node = canonical.string();
        device.emplace(node, 1024, 512);
        if (!device->valid()) { std::fprintf(stderr, "requested EGL device unavailable\n"); return 1; }
    } else {
        const char *vendor = std::getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
        const char *forced = std::getenv("LIBGL_ALWAYS_SOFTWARE");
        const char *driver = std::getenv("GALLIUM_DRIVER");
        const std::string_view file = vendor ? vendor : "";
        if (file.find(':') != file.npos || !file.ends_with("mesa.json") || !forced || std::strcmp(forced, "1") ||
            !driver || std::strcmp(driver, "llvmpipe")) {
            std::fprintf(stderr, "Mesa requires one Mesa vendor file and forced llvmpipe\n"); return 2;
        }
        software.emplace(1024, 512);
        if (!software->valid()) { std::fprintf(stderr, "Mesa EGL unavailable\n"); return 1; }
    }
    const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    const auto *vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (!renderer || !version || !vendor) { std::fprintf(stderr, "missing GLES identity\n"); return 1; }
    try {
        if (nvidia) {
            if (std::string_view(vendor).find("NVIDIA") == std::string_view::npos ||
                std::string_view(renderer).find("NVIDIA") == std::string_view::npos)
                throw std::runtime_error("requires actual NVIDIA vendor and renderer");
            if (major != 3 || minor != 2) throw std::runtime_error("NVIDIA requires GLES 3.2");
        } else if (std::string_view(vendor).find("Mesa") == std::string_view::npos ||
                   std::string_view(renderer).find("llvmpipe") == std::string_view::npos || major != 3 || minor != 0) {
            throw std::runtime_error("requires actual Mesa llvmpipe GLES 3.0");
        }
    } catch (const std::exception &e) { std::fprintf(stderr, "device proof: %s\n", e.what()); return 1; }
    std::fprintf(stderr, "verified node=%s PCI=%s vendor=%s renderer=%s version=%s\n", node.c_str(), pci.c_str(), vendor, renderer, version);
    Harness h;
    SSmokePrograms programs;
    const std::array<const char *, SSmokePrograms::ProgramCount> sources{
        smoke_shader::VELOCITY.data(), smoke_shader::DIVERGENCE.data(), smoke_shader::PRESSURE.data(),
        smoke_shader::PROJECT.data(), smoke_shader::ADVECT.data(), smoke_shader::DYE.data(), smoke_shader::COMPOSITE.data()};
    for (std::size_t i = 0; i < sources.size(); ++i) {
        programs.ids[i] = gl_harness::build_program(smoke_shader::VERTEX.data(), sources[i]);
        if (!programs.ids[i]) { std::fprintf(stderr, "native program compilation failed\n"); return 1; }
    }
    if (!h.material.initialize(programs)) { std::fprintf(stderr, "native material initialization failed\n"); return 1; }
    create_source_texture(h, GL_LINEAR);
    h.upload(source_image(TW, TH));
    const int result = run_smoke_qualification(argc, argv, h);
    h.material.release();
    for (GLuint id : programs.ids) glDeleteProgram(id);
    glDeleteTextures(1, &h.texture);
    return result;
}
