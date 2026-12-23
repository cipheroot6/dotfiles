#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl32.h>

#include "Check.hpp"
#include "GlHarness.hpp"
#include "LavaRendererTestFixture.hpp"
#include "shader/GlesRuntime.hpp"
#include "workspace/WorkspaceTransition.hpp"
#include "workspace/lava/LavaRenderer.hpp"

namespace {
    using hyprimate::shader::Package;
    using hyprimate::shader::ValueType;
    using hyprimate::shader::WorkspaceView;
    using hyprimate::workspace::Direction;
    using hyprimate::workspace::lava::Material;
    using hyprimate::workspace::lava::Renderer;
    using hyprimate::workspace::lava::WindowPlanes;
    using lava_renderer_tests::default_material;
    using lava_renderer_tests::read_output;

    constexpr int WIDTH = 128;
    constexpr int HEIGHT = 96;
    constexpr std::array<double, 6> PHASES{0.0, 0.19, 0.43, 0.71, 0.986, 1.0};
    constexpr std::size_t MODE_COUNT = 2;
    constexpr std::size_t VARIANT_COUNT = 4;
    constexpr std::size_t DIRECTION_COUNT = 2;
    using Pixels = std::vector<unsigned char>;
    using DirectionImages = std::array<Pixels, DIRECTION_COUNT>;
    using VariantImages = std::array<DirectionImages, VARIANT_COUNT>;
    using ModeImages = std::array<VariantImages, MODE_COUNT>;

    auto resolver(const char *name) -> hyprimate::shader::GlProc {
        return eglGetProcAddress(name);
    }

    struct Capture {
        Pixels composite;
        Pixels before_windows;
        Pixels after_windows;
        Pixels after_shell;
    };

    void over(Pixels &image,
        std::size_t offset,
        const std::array<unsigned char, 3> &color,
        unsigned char coverage) {
        const unsigned inverse = 255U - coverage;
        for (std::size_t channel = 0; channel != 3; ++channel) {
            const unsigned old_value = image[offset + channel];
            const unsigned new_value = color[channel];
            image[offset + channel] = static_cast<unsigned char>(
                (old_value * inverse + new_value * coverage + 127U) / 255U);
        }
        const unsigned old_coverage = image[offset + 3];
        image[offset + 3] = static_cast<unsigned char>(
            coverage + (old_coverage * inverse + 127U) / 255U);
    }

    Capture make_capture(bool destination) {
        Capture capture;
        const std::size_t byte_count = static_cast<std::size_t>(WIDTH) * HEIGHT * 4;
        capture.before_windows.resize(byte_count);
        capture.after_windows.resize(byte_count);
        for (int y = 0; y != HEIGHT; ++y) {
            for (int x = 0; x != WIDTH; ++x) {
                const std::size_t offset =
                    (static_cast<std::size_t>(y) * WIDTH + static_cast<std::size_t>(x)) * 4;
                capture.before_windows[offset] = static_cast<unsigned char>(
                    24 + ((x * (destination ? 3 : 7) + y * 5 + (destination ? 31 : 11)) % 71));
                capture.before_windows[offset + 1] = static_cast<unsigned char>(
                    29 + ((x * 2 + y * (destination ? 9 : 3) + (destination ? 17 : 43)) % 67));
                capture.before_windows[offset + 2] = static_cast<unsigned char>(
                    36 + ((x * (destination ? 5 : 4) + y * 7 + (destination ? 53 : 19)) % 61));
                capture.before_windows[offset + 3] = 255;
                std::copy_n(capture.before_windows.data() + offset, 3,
                    capture.after_windows.data() + offset);
                capture.after_windows[offset + 3] = 0;
            }
        }

        const int left = destination ? 37 : 17;
        const int right = destination ? 111 : 83;
        const int top = destination ? 12 : 19;
        const int bottom = destination ? 68 : 73;
        const int second_left = destination ? 13 : 57;
        const int second_right = destination ? 61 : 104;
        const int second_top = destination ? 47 : 39;
        const int second_bottom = destination ? 85 : 82;
        for (int y = 0; y != HEIGHT; ++y) {
            for (int x = 0; x != WIDTH; ++x) {
                const std::size_t offset =
                    (static_cast<std::size_t>(y) * WIDTH + static_cast<std::size_t>(x)) * 4;
                const bool first_window = x >= left && x < right && y >= top && y < bottom &&
                    !(x == left + 12 && y > top + 5 && y < bottom - 4);
                if (first_window) {
                    const std::array<unsigned char, 3> dark{
                        static_cast<unsigned char>(8 + ((x + y) % 9)),
                        static_cast<unsigned char>(11 + ((2 * x + y) % 11)),
                        static_cast<unsigned char>(15 + ((x + 3 * y) % 13))};
                    over(capture.after_windows, offset, dark, 188);
                    if (y == top + 2 || x == left + 1) {
                        over(capture.after_windows, offset, {51, 43, 36}, 164);
                    }
                }
                const bool second_window = x >= second_left && x < second_right &&
                    y >= second_top && y < second_bottom &&
                    (x < second_left + 29 || y < second_top + 14 || (x + y) % 7 != 0);
                if (second_window) {
                    const std::array<unsigned char, 3> dark{16, 20,
                        static_cast<unsigned char>(26 + ((x + y) % 8))};
                    over(capture.after_windows, offset, dark, 137);
                }
            }
        }

        capture.after_shell = capture.after_windows;
        for (std::size_t offset = 3; offset < capture.after_shell.size(); offset += 4) {
            capture.after_shell[offset] = 0;
        }
        const int shield_y = destination ? 48 : 31;
        const int shield_left = destination ? 22 : 12;
        const int shield_right = destination ? 116 : 94;
        for (int x = shield_left; x < shield_right; ++x) {
            const std::size_t offset =
                (static_cast<std::size_t>(shield_y) * WIDTH + static_cast<std::size_t>(x)) * 4;
            over(capture.after_shell, offset, {198, 164, 91}, 255);
        }
        const int shell_left = destination ? 77 : 36;
        const int shell_top = destination ? 20 : 51;
        for (int y = shell_top; y < shell_top + 9; ++y) {
            for (int x = shell_left; x < shell_left + 12; ++x) {
                const std::size_t offset =
                    (static_cast<std::size_t>(y) * WIDTH + static_cast<std::size_t>(x)) * 4;
                over(capture.after_shell, offset, {92, 137, 174}, 178);
            }
        }

        capture.composite = capture.after_shell;
        for (std::size_t offset = 3; offset < capture.composite.size(); offset += 4) {
            capture.composite[offset] = 255;
        }
        return capture;
    }

    GLuint make_texture(const Pixels &pixels) {
        GLuint texture = 0;
        glGenTextures(1, &texture);
        if (texture == 0) {
            return 0;
        }
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,
            0,
            GL_RGBA8,
            WIDTH,
            HEIGHT,
            0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            pixels.data());
        return texture;
    }

    class WorkspacePair {
      public:
        WorkspacePair() : source(make_capture(false)), destination(make_capture(true)) {
            upload(false, source);
            upload(true, destination);
        }
        WorkspacePair(const WorkspacePair &) = delete;
        WorkspacePair &operator=(const WorkspacePair &) = delete;
        ~WorkspacePair() {
            glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        }

        GLuint view(bool is_destination, WorkspaceView kind) const {
            return textures[hyprimate::shader::workspace_view_index(is_destination, kind)];
        }

        WindowPlanes planes() const {
            return {.source_bottom = view(false, WorkspaceView::BeforeWindows),
                .source_windows = view(false, WorkspaceView::AfterWindows),
                .destination_bottom = view(true, WorkspaceView::BeforeWindows),
                .destination_windows = view(true, WorkspaceView::AfterWindows)};
        }

        hyprimate::shader::Source shader_source() const {
            return {.width = WIDTH, .height = HEIGHT, .workspace_views = textures};
        }

        const Capture &capture(bool is_destination) const {
            return is_destination ? destination : source;
        }

      private:
        void upload(bool is_destination, const Capture &capture) {
            const std::array<const Pixels *, 4> images{
                &capture.composite,
                &capture.before_windows,
                &capture.after_windows,
                &capture.after_shell};
            constexpr std::array views{WorkspaceView::Composite,
                WorkspaceView::BeforeWindows,
                WorkspaceView::AfterWindows,
                WorkspaceView::AfterShell};
            for (std::size_t i = 0; i != views.size(); ++i) {
                const auto index = hyprimate::shader::workspace_view_index(is_destination, views[i]);
                textures[index] = make_texture(*images[i]);
                CHECK(textures[index] != 0);
            }
        }

      public:
        Capture source;
        Capture destination;
        std::array<GLuint, hyprimate::shader::WORKSPACE_VIEW_COUNT> textures{};
    };

    class Target {
      public:
        Target() {
            const Pixels blank(static_cast<std::size_t>(WIDTH) * HEIGHT * 4, 0);
            texture = make_texture(blank);
            glGenFramebuffers(1, &framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glFramebufferTexture2D(
                GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            CHECK(texture != 0);
            CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        }
        Target(const Target &) = delete;
        Target &operator=(const Target &) = delete;
        ~Target() {
            glDeleteFramebuffers(1, &framebuffer);
            glDeleteTextures(1, &texture);
        }

        hyprimate::shader::Target shader_target() const {
            return {.framebuffer = framebuffer,
                .texture = texture,
                .width = WIDTH,
                .height = HEIGHT};
        }

        GLuint texture = 0;
        GLuint framebuffer = 0;
    };

    bool check_material_parameters(const Package &package,
        const hyprimate::shader::Values &values,
        const Material &material,
        int variant) {
        bool matched = true;
        const auto check_float = [&](std::string_view name, float expected) {
            const auto parameter = std::find_if(package.parameters.begin(),
                package.parameters.end(), [&](const auto &item) { return item.name == name; });
            if (parameter == package.parameters.end() || values.size() != package.parameters.size()) {
                matched = false;
                CHECK(false);
                return;
            }
            const auto index = static_cast<std::size_t>(parameter - package.parameters.begin());
            CHECK(values[index].type == ValueType::Float);
            CHECK(std::abs(values[index].numbers[0] - expected) < 0.000001F);
        };
        const auto variant_parameter = std::find_if(package.parameters.begin(),
            package.parameters.end(), [](const auto &item) { return item.name == "variant"; });
        if (variant_parameter == package.parameters.end() || values.size() != package.parameters.size()) {
            CHECK(false);
            return false;
        }
        const auto variant_index =
            static_cast<std::size_t>(variant_parameter - package.parameters.begin());
        CHECK(values[variant_index].type == ValueType::Int);
        CHECK(values[variant_index].integer == variant);
        const std::array<std::pair<std::string_view, float>, 8> common{
            {{"viscosity", material.sharedA[0]},
                {"cooling_rate", material.sharedA[1]},
                {"crust_amount", material.sharedA[2]},
                {"glow_intensity", material.sharedA[3]},
                {"detail_preservation", material.sharedB[0]},
                {"trail_smear", material.sharedB[1]},
                {"edge_drip", material.sharedB[2]},
                {"ash_amount", material.sharedB[3]}}};
        for (const auto &[name, expected] : common) {
            check_float(name, expected);
        }
        constexpr std::array<std::array<std::string_view, 4>, 4> SPECIAL_NAMES{{
            {{"cooling_flow_leading_bulge",
                "cooling_flow_trailing_stretch",
                "cooling_flow_molten_turbulence",
                ""}},
            {{"basalt_flow_crust_thickness",
                "basalt_flow_fissure_width",
                "basalt_flow_ember_visibility",
                "basalt_flow_mass_density"}},
            {{"pahoehoe_rope_strength",
                "pahoehoe_fold_scale",
                "pahoehoe_ripple_speed",
                "pahoehoe_surface_roll"}},
            {{"crust_plates_plate_size",
                "crust_plates_plate_rigidity",
                "crust_plates_seam_glow",
                "crust_plates_plate_drift"}},
        }};
        for (std::size_t i = 0; i < SPECIAL_NAMES[static_cast<std::size_t>(variant)].size(); ++i) {
            const auto name = SPECIAL_NAMES[static_cast<std::size_t>(variant)][i];
            if (!name.empty()) {
                check_float(name, material.specialA[i]);
            }
        }
        if (variant == 3) {
            check_float("crust_plates_plate_compression", material.specialB[0]);
            check_float("crust_plates_submelt_visibility", material.specialB[1]);
        }
        return matched;
    }

    bool prepare_instance(const Package &package,
        int variant,
        Material &material,
        hyprimate::shader::Program &program,
        hyprimate::shader::Instance &instance,
        std::string &error) {
        const std::string overrides = "{\"variant\":" + std::to_string(variant) + "}";
        auto values = hyprimate::shader::parameter_values(package, overrides);
        if (!values) {
            std::fprintf(stderr, "Lava package parameter preparation failed: %s\n", values.error().c_str());
            CHECK(false);
            return false;
        }
        material = default_material(variant);
        CHECK(check_material_parameters(package, *values, material, variant));
        if (!program.initialize(package, std::move(*values), error, resolver)) {
            std::fprintf(stderr, "Lava package program initialization failed: %s\n", error.c_str());
            CHECK(false);
            return false;
        }
        if (!instance.initialize(program, WIDTH, HEIGHT, error)) {
            std::fprintf(stderr, "Lava package instance initialization failed: %s\n", error.c_str());
            CHECK(false);
            return false;
        }
        return true;
    }

    bool render_package(hyprimate::shader::Instance &instance,
        const WorkspacePair &pair,
        const Target &target,
        double progress,
        Direction direction,
        std::uint64_t tick,
        std::string &error) {
        const hyprimate::shader::Frame frame{.tick = tick,
            .event = hyprimate::shader::Event::Workspace,
            .progress = static_cast<float>(progress),
            .width = static_cast<float>(WIDTH),
            .height = static_cast<float>(HEIGHT),
            .direction = direction == Direction::Forward ? 1.F : -1.F};
        instance.advance(frame);
        return instance.render(pair.shader_source(), target.shader_target(), true, error);
    }

    bool endpoint_matches(const Pixels &actual, const Pixels &expected_scene) {
        if (actual.size() != expected_scene.size()) {
            return false;
        }
        for (std::size_t offset = 0; offset < actual.size(); offset += 4) {
            if (actual[offset] != expected_scene[offset] ||
                actual[offset + 1] != expected_scene[offset + 1] ||
                actual[offset + 2] != expected_scene[offset + 2] || actual[offset + 3] != 255) {
                return false;
            }
        }
        return true;
    }

    bool opaque_alpha(const Pixels &image) {
        for (std::size_t offset = 3; offset < image.size(); offset += 4) {
            if (image[offset] != 255) {
                return false;
            }
        }
        return true;
    }

    struct PairError {
        double mean = 0;
        int maximum = 0;
        std::size_t alpha_errors = 0;
    };

    PairError paired_error(const Pixels &native, const Pixels &package) {
        PairError error{};
        if (native.size() != package.size()) {
            error.maximum = 255;
            error.mean = 255;
            error.alpha_errors = 1;
            return error;
        }
        std::uint64_t total = 0;
        for (std::size_t offset = 0; offset < native.size(); offset += 4) {
            error.alpha_errors += native[offset + 3] != package[offset + 3];
            for (std::size_t channel = 0; channel != 3; ++channel) {
                const int delta = std::abs(
                    static_cast<int>(native[offset + channel]) - package[offset + channel]);
                error.maximum = std::max(error.maximum, delta);
                total += static_cast<unsigned>(delta);
            }
        }
        error.mean = static_cast<double>(total) / (3 * (native.size() / 4));
        return error;
    }

    std::size_t different_pixels(const Pixels &first, const Pixels &second, int threshold = 2) {
        if (first.size() != second.size()) {
            return std::max(first.size(), second.size());
        }
        std::size_t different = 0;
        for (std::size_t offset = 0; offset < first.size(); offset += 4) {
            const int delta = std::max({
                std::abs(static_cast<int>(first[offset]) - second[offset]),
                std::abs(static_cast<int>(first[offset + 1]) - second[offset + 1]),
                std::abs(static_cast<int>(first[offset + 2]) - second[offset + 2])});
            different += static_cast<std::size_t>(delta > threshold);
        }
        return different;
    }

    bool verify_package_endpoints(const Package &package,
        bool burn,
        const WorkspacePair &pair,
        const Target &target) {
        bool valid = true;
        for (int variant = 0; variant != static_cast<int>(VARIANT_COUNT); ++variant) {
            hyprimate::shader::Program program;
            hyprimate::shader::Instance instance;
            Material material;
            std::string error;
            if (!prepare_instance(package, variant, material, program, instance, error)) {
                valid = false;
                continue;
            }
            for (int direction_index = 0; direction_index != static_cast<int>(DIRECTION_COUNT);
                 ++direction_index) {
                const Direction direction = direction_index == 0 ? Direction::Forward : Direction::Backward;
                for (const auto &[progress, destination] :
                    {std::pair{0.0, false}, std::pair{1.0, true}}) {
                    if (!render_package(instance,
                            pair,
                            target,
                            progress,
                            direction,
                            static_cast<std::uint64_t>(1 + direction_index * 2 + destination),
                            error)) {
                        std::fprintf(stderr, "Lava package endpoint render failed: %s\n", error.c_str());
                        CHECK(false);
                        valid = false;
                        continue;
                    }
                    const Pixels actual = read_output(target.framebuffer, WIDTH, HEIGHT);
                    CHECK(endpoint_matches(actual, burn ? pair.capture(destination).after_shell
                                                        : pair.capture(destination).composite));
                    CHECK(opaque_alpha(actual));
                }
            }
        }
        return valid;
    }

    bool verify_native_pair(const std::array<Package, MODE_COUNT> &packages,
        WorkspacePair &pair,
        Target &target,
        Renderer &renderer) {
        constexpr std::size_t WITNESS_PHASE = 2;
        ModeImages native_witnesses{};
        bool valid = true;
        for (std::size_t mode = 0; mode != MODE_COUNT; ++mode) {
            const bool burn = mode != 0;
            for (int variant = 0; variant != static_cast<int>(VARIANT_COUNT); ++variant) {
                hyprimate::shader::Program program;
                hyprimate::shader::Instance instance;
                Material material;
                std::string error;
                if (!prepare_instance(packages[mode], variant, material, program, instance, error)) {
                    valid = false;
                    continue;
                }
                material.burn_up = burn;
                const GLuint source_image = pair.view(false,
                    burn ? WorkspaceView::AfterShell : WorkspaceView::Composite);
                const GLuint destination_image = pair.view(true,
                    burn ? WorkspaceView::AfterShell : WorkspaceView::Composite);
                for (std::size_t direction_index = 0; direction_index != DIRECTION_COUNT;
                     ++direction_index) {
                    const Direction direction = direction_index == 0 ? Direction::Forward : Direction::Backward;
                    for (std::size_t phase_index = 0; phase_index != PHASES.size(); ++phase_index) {
                        const double progress = PHASES[phase_index];
                        if (!lava_renderer_tests::draw(renderer,
                                source_image,
                                destination_image,
                                target.texture,
                                target.framebuffer,
                                WIDTH,
                                HEIGHT,
                                progress,
                                direction,
                                material,
                                burn ? pair.planes() : WindowPlanes{})) {
                            std::fprintf(stderr,
                                "native Lava raw draw rejected mode=%s variant=%d direction=%s progress=%.3f\n",
                                burn ? "burn" : "melt",
                                variant,
                                direction == Direction::Forward ? "forward" : "backward",
                                progress);
                            CHECK(false);
                            valid = false;
                            continue;
                        }
                        Pixels native = read_output(target.framebuffer, WIDTH, HEIGHT);
                        if (!render_package(instance,
                                pair,
                                target,
                                progress,
                                direction,
                                static_cast<std::uint64_t>(1 + direction_index * PHASES.size() + phase_index),
                                error)) {
                            std::fprintf(stderr,
                                "Lava package render failed mode=%s variant=%d direction=%s progress=%.3f: %s\n",
                                burn ? "burn" : "melt",
                                variant,
                                direction == Direction::Forward ? "forward" : "backward",
                                progress,
                                error.c_str());
                            CHECK(false);
                            valid = false;
                            continue;
                        }
                        const Pixels candidate = read_output(target.framebuffer, WIDTH, HEIGHT);
                        CHECK(opaque_alpha(native));
                        CHECK(opaque_alpha(candidate));
                        if (progress == 0.0 || progress == 1.0) {
                            const bool destination = progress == 1.0;
                            const Pixels &expected = burn
                                ? pair.capture(destination).after_shell
                                : pair.capture(destination).composite;
                            CHECK(endpoint_matches(native, expected));
                            CHECK(endpoint_matches(candidate, expected));
                            CHECK(native == candidate);
                        } else {
                            const PairError difference = paired_error(native, candidate);
                            if (difference.alpha_errors != 0 || difference.maximum > 2 ||
                                difference.mean > 0.25) {
                                std::fprintf(stderr,
                                    "Lava paired mismatch mode=%s variant=%d direction=%s progress=%.3f mean=%.4f max=%d alpha=%zu\n",
                                    burn ? "burn" : "melt",
                                    variant,
                                    direction == Direction::Forward ? "forward" : "backward",
                                    progress,
                                    difference.mean,
                                    difference.maximum,
                                    difference.alpha_errors);
                            }
                            CHECK(difference.alpha_errors == 0);
                            CHECK(difference.maximum <= 2);
                            CHECK(difference.mean <= 0.25);
                        }
                        if (phase_index == WITNESS_PHASE)
                            native_witnesses[mode][static_cast<std::size_t>(variant)][direction_index] = std::move(native);
                    }
                }
            }
        }

        for (std::size_t variant = 0; variant != VARIANT_COUNT; ++variant) {
            for (std::size_t direction = 0; direction != DIRECTION_COUNT; ++direction) {
                const auto &melt = native_witnesses[0][variant][direction];
                const auto &burn = native_witnesses[1][variant][direction];
                CHECK(different_pixels(melt, burn) > 32);
            }
            CHECK(different_pixels(native_witnesses[0][variant][0], native_witnesses[0][variant][1]) > 32);
        }
        return valid;
    }

    bool load_package(const char *path, Package &package) {
        auto loaded = hyprimate::shader::load_package(path);
        if (!loaded) {
            std::fprintf(stderr, "cannot load Lava package %s: %s\n", path, loaded.error().c_str());
            CHECK(false);
            return false;
        }
        package = std::move(*loaded);
        return true;
    }

    int run(int argc, char **argv) {
        const bool package_only_es30 = argc == 4 && std::string_view(argv[3]) == "--package-only-es30";
        if (argc != (package_only_es30 ? 4 : 3)) {
            std::fprintf(stderr,
                "usage: lava-package-tests MELT.json BURN-UP.json [--package-only-es30]\n");
            return 2;
        }
        const gl_harness::CContext context(WIDTH, HEIGHT);
        if (!context.valid()) {
            std::fprintf(stderr, "could not create surfaceless GLES context\n");
            return 77;
        }
        GLint major = 0;
        GLint minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        std::printf("Lava package tests: GLES %d.%d\n", major, minor);
        if (package_only_es30) {
            if (major != 3 || minor != 0) {
                std::fprintf(stderr, "package-only ES3.0 lane requires exactly GLES 3.0\n");
                return 1;
            }
        } else if (major < 3 || (major == 3 && minor < 1)) {
            std::puts("native burn raw parity skipped: Renderer::draw_raw burn validates external texture levels with GLES 3.1 queries; lava-package-es30-tests covers deterministic package endpoints only");
            return 77;
        }

        std::array<Package, MODE_COUNT> packages;
        if (!load_package(argv[1], packages[0]) || !load_package(argv[2], packages[1])) {
            return 1;
        }
        WorkspacePair pair;
        Target target;
        if (package_only_es30) {
            const bool melt = verify_package_endpoints(packages[0], false, pair, target);
            const bool burn = verify_package_endpoints(packages[1], true, pair, target);
            if (melt && burn) {
                std::puts("GLES 3.0 package endpoints matched all synthetic composite and after-shell views");
            }
            return g_failures == 0 ? 0 : 1;
        }

        Renderer renderer;
        if (!renderer.initialize()) {
            std::fprintf(stderr, "could not initialize native Lava renderer\n");
            CHECK(false);
            return 1;
        }
        const bool paired = verify_native_pair(packages, pair, target, renderer);
        renderer.release();
        if (paired && g_failures == 0) {
            std::puts("paired 4-variant Lava packages matched native RGBA8 renders across both modes, directions and six phases");
        }
        return g_failures == 0 ? 0 : 1;
    }
}  // namespace

int main(int argc, char **argv) {
    return run(argc, argv);
}
