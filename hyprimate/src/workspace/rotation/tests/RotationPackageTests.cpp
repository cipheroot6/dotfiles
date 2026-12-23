#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl32.h>

#include "Check.hpp"
#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "workspace/rotation/GapFill.hpp"
#include "workspace/rotation/RotationRenderer.hpp"
#include "workspace/rotation/RotationShaders.hpp"

#ifndef HYPRIMATE_ROTATION_PACKAGE
#error HYPRIMATE_ROTATION_PACKAGE must name the rotation effect.json
#endif

namespace {
    using namespace hyprimate;
    using workspace::Direction;
    using workspace::GapFill;
    using workspace::GapFillStyle;
    using Pixel = std::array<std::uint8_t, 4>;
    using shader::WorkspaceView;
    constexpr int WIDTH = 96;
    constexpr int HEIGHT = 64;
    constexpr std::size_t PIXEL_COUNT = static_cast<std::size_t>(WIDTH) * HEIGHT;
    constexpr std::array<double, 5> PHASES{0.0, 0.2, 0.5, 0.8, 1.0};
    constexpr std::array<GapFillStyle, 4> STYLES{
        GapFillStyle::Morph, GapFillStyle::Background, GapFillStyle::Wallpaper, GapFillStyle::Still};
    constexpr Pixel CANARY{255, 0, 255, 255};

    shader::GlProc resolve(const char *name) {
        return reinterpret_cast<shader::GlProc>(eglGetProcAddress(name));
    }

    GLuint make_texture(const std::vector<Pixel> &pixels) {
        GLuint name = 0;
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, WIDTH, HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE,
            pixels.data());
        return name;
    }

    struct Target {
        GLuint texture = 0;
        GLuint framebuffer = 0;

        Target() {
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, HEIGHT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glGenFramebuffers(1, &framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        }
        Target(const Target &) = delete;
        Target &operator=(const Target &) = delete;
        ~Target() {
            glDeleteFramebuffers(1, &framebuffer);
            glDeleteTextures(1, &texture);
        }
        void clear(Pixel value = CANARY) const {
            const std::array<GLfloat, 4> color{value[0] / 255.F, value[1] / 255.F,
                value[2] / 255.F, value[3] / 255.F};
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
            glClearBufferfv(GL_COLOR, 0, color.data());
        }
        std::vector<Pixel> read() const {
            std::vector<Pixel> pixels(PIXEL_COUNT);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
            glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            return pixels;
        }
    };

    struct Endpoint {
        std::vector<Pixel> wallpaper;
        std::vector<Pixel> bottom;
        std::vector<Pixel> windows;
        std::vector<Pixel> shell;
        std::vector<Pixel> aggregate;
    };

    Pixel over(Pixel foreground, Pixel backdrop) {
        const float alpha = foreground[3] / 255.F;
        Pixel result{};
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const float value = foreground[channel] / 255.F + backdrop[channel] / 255.F * (1.F - alpha);
            result[channel] = static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.F, 1.F) * 255.F));
        }
        const float alpha_out = alpha + backdrop[3] / 255.F * (1.F - alpha);
        result[3] = static_cast<std::uint8_t>(std::lround(alpha_out * 255.F));
        return result;
    }

    // Static HUD panels as the host replays them after the scene draw
    // (native keep_overlays_static / package live layers): the authorized
    // capture planes exclude the panels, and the same premultiplied panels
    // are composited over every frame, so they stay fixed while the scene
    // moves beneath. Rows follow the texture/readback order used above.
    bool in_hud(int x, int y) {
        return (x >= 4 && x < 40 && y >= 6 && y < 26) || (x >= 56 && x < 92 && y >= 38 && y < 58);
    }

    Pixel hud_pixel(int x, int y) {
        if (x >= 4 && x < 40 && y >= 6 && y < 26) return Pixel{157, 64, 21, 170};
        if (x >= 56 && x < 92 && y >= 38 && y < 58) return Pixel{15, 85, 113, 120};
        return Pixel{0, 0, 0, 0};
    }

    std::vector<Pixel> replay_hud(const std::vector<Pixel> &scene) {
        auto result = scene;
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                const Pixel hud = hud_pixel(x, y);
                if (hud[3] != 0) {
                    const std::size_t index = static_cast<std::size_t>(y) * WIDTH + x;
                    result[index] = over(hud, result[index]);
                }
            }
        }
        return result;
    }

    std::vector<Pixel> settled_with_hud(const std::vector<Pixel> &aggregate) {
        auto opaque = aggregate;
        for (auto &pixel : opaque) pixel[3] = 255;
        return replay_hud(opaque);
    }

    Endpoint make_endpoint(bool destination, bool matching_wallpaper) {
        Endpoint endpoint;
        endpoint.wallpaper.resize(PIXEL_COUNT);
        endpoint.bottom.resize(PIXEL_COUNT);
        endpoint.windows.resize(PIXEL_COUNT);
        endpoint.shell.resize(PIXEL_COUNT);
        endpoint.aggregate.resize(PIXEL_COUNT);
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                const auto index = static_cast<std::size_t>(y) * WIDTH + x;
                const int stripe = ((x / 5) + (y / 7)) % 2;
                const Pixel wall = destination && !matching_wallpaper
                    ? Pixel{static_cast<std::uint8_t>(24 + stripe * 120),
                        static_cast<std::uint8_t>(30 + (x * 2) % 90), 205, 255}
                    : Pixel{210, static_cast<std::uint8_t>(24 + stripe * 125),
                        static_cast<std::uint8_t>(25 + (y * 2) % 90), 255};
                endpoint.wallpaper[index] = wall;

                // Three non-aliasing coverage masks. RGB is premultiplied at each
                // stage, as in the compositor's accumulated workspace captures.
                const bool bottom_covered = x > 8 && x < 53 && y > 9 && y < 56;
                const bool window_covered = x > 31 && x < 83 && y > 17 && y < 49 && ((x + y) % 5 != 0);
                const bool shell_covered = x > 61 && x < 91 && y > 4 && y < 22;
                const auto layer = [](bool covered, Pixel color, std::uint8_t alpha) {
                    if (!covered) return Pixel{0, 0, 0, 0};
                    const float a = alpha / 255.F;
                    for (std::size_t channel = 0; channel < 3; ++channel)
                        color[channel] = static_cast<std::uint8_t>(std::lround(color[channel] * a));
                    color[3] = alpha;
                    return color;
                };
                const auto red = destination ? Pixel{35, 215, 55, 0} : Pixel{235, 40, 25, 0};
                const auto green = destination ? Pixel{40, 210, 225, 0} : Pixel{30, 225, 205, 0};
                const auto blue = destination ? Pixel{225, 55, 210, 0} : Pixel{220, 205, 35, 0};
                const Pixel bottom = layer(bottom_covered, red, 177);
                const Pixel window = layer(window_covered, green, 151);
                const Pixel shell = layer(shell_covered, blue, 199);
                // Package capture planes contain the accumulated scene color
                // over wallpaper, but alpha records only the last stage.
                endpoint.bottom[index] = over(bottom, wall);
                endpoint.windows[index] = over(window, endpoint.bottom[index]);
                endpoint.shell[index] = over(shell, endpoint.windows[index]);
                Pixel aggregate = endpoint.shell[index];
                aggregate[3] = over(shell, over(window, bottom))[3];
                endpoint.aggregate[index] = aggregate;
                endpoint.bottom[index][3] = bottom[3];
                endpoint.windows[index][3] = window[3];
                endpoint.shell[index][3] = shell[3];
            }
        }
        return endpoint;
    }

    class Native {
      public:
        bool initialize() {
            program = gl_harness::build_program(workspace::VERTEX_SHADER, workspace::FRAGMENT_SHADER);
            if (!program || !workspace::rotation_uniforms(program, uniforms)) return false;
            glGenVertexArrays(1, &vao);
            return vao != 0;
        }
        void release() {
            glDeleteVertexArrays(1, &vao);
            glDeleteProgram(program);
        }
        bool draw(GLuint source, GLuint destination, GLuint output, GLuint source_fb,
            GLuint output_fb, double phase, Direction direction, const GapFill &gap,
            bool matching, GLuint source_wall, GLuint destination_wall) const {
            return workspace::draw_rotation(program, vao, uniforms, source, destination, output,
                source_fb, output_fb, WIDTH, HEIGHT, phase, direction, gap, matching,
                source_wall, destination_wall);
        }
      private:
        GLuint program = 0, vao = 0;
        workspace::RotationUniforms uniforms{};
    };

    struct Pair {
        Endpoint source;
        Endpoint destination;
        std::array<GLuint, 8> textures{};
        Target output;
        Target native_source, native_destination;
        Target package_output;

        explicit Pair(bool matching_wallpaper)
            : source(make_endpoint(false, matching_wallpaper)),
              destination(make_endpoint(true, matching_wallpaper)) {
            textures = {make_texture(source.wallpaper), make_texture(source.bottom),
                make_texture(source.windows), make_texture(source.shell), make_texture(destination.wallpaper),
                make_texture(destination.bottom), make_texture(destination.windows), make_texture(destination.shell)};
            upload_target(native_source, source.aggregate);
            upload_target(native_destination, destination.aggregate);
        }
        Pair(const Pair &) = delete;
        Pair &operator=(const Pair &) = delete;
        ~Pair() { glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data()); }

        static void upload_target(const Target &target, const std::vector<Pixel> &pixels) {
            glBindTexture(GL_TEXTURE_2D, target.texture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        }
        std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> views() const {
            std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> result{};
            for (const bool is_destination : {false, true}) {
                const std::size_t base = is_destination ? 4 : 0;
                result[shader::workspace_view_index(is_destination, WorkspaceView::Wallpaper)] = textures[base];
                result[shader::workspace_view_index(is_destination, WorkspaceView::BeforeWindows)] = textures[base + 1];
                result[shader::workspace_view_index(is_destination, WorkspaceView::AfterWindows)] = textures[base + 2];
                result[shader::workspace_view_index(is_destination, WorkspaceView::AfterShell)] = textures[base + 3];
            }
            return result;
        }
    };

    shader::Values values_for(const shader::Package &package, GapFillStyle style,
        std::array<float, 4> straight_color, float blur) {
        const auto overrides = std::string{"{\"gap_fill_style\":"} +
            std::to_string(static_cast<int>(style)) + ",\"gap_fill_color\":[" +
            std::to_string(straight_color[0]) + "," + std::to_string(straight_color[1]) + "," +
            std::to_string(straight_color[2]) + "," + std::to_string(straight_color[3]) +
            "],\"gap_fill_blur\":" + std::to_string(blur) + "}";
        const auto result = shader::parameter_values(package, overrides);
        if (!result) {
            std::fprintf(stderr, "rotation parameter overrides: %s\n", result.error().c_str());
            return {};
        }
        return *result;
    }

    bool pixels_match(const std::vector<Pixel> &reference, const std::vector<Pixel> &candidate,
        bool exact, const char *label) {
        std::size_t outliers = 0;
        std::uint64_t total = 0;
        int largest = 0;
        for (std::size_t i = 0; i < reference.size(); ++i) {
            if (candidate[i] == CANARY) {
                std::fprintf(stderr, "%s left canary at pixel %zu\n", label, i);
                return false;
            }
            for (std::size_t c = 0; c < 4; ++c) {
                const int delta = std::abs(static_cast<int>(reference[i][c]) - candidate[i][c]);
                largest = std::max(largest, delta);
                total += static_cast<unsigned>(delta);
                outliers += delta > 3;
            }
        }
        const double mean = static_cast<double>(total) / (4 * reference.size());
        const bool passed = exact ? largest == 0 : largest <= 3 && mean <= 0.55 && outliers == 0;
        if (!passed)
            std::fprintf(stderr, "%s mismatch mean=%.4f max=%d pixels=%zu\n", label, mean, largest, outliers);
        return passed;
    }

    bool run_case(const shader::Package &package, Native &native, GapFillStyle style,
        Direction direction, bool matching, bool include_effects, bool hud) {
        constexpr std::array<float, 4> STRAIGHT_COLOR{0.42F, 0.18F, 0.08F, 0.4F};
        constexpr std::array<float, 4> PREMULTIPLIED_COLOR{0.168F, 0.072F, 0.032F, 0.4F};
        const float blur = include_effects ? 13.F : 0.F;
        const auto values = values_for(package, style, STRAIGHT_COLOR, blur);
        CHECK(!values.empty());
        std::string error;
        shader::Program program;
        if (!program.initialize(package, values, error, resolve)) {
            std::fprintf(stderr, "rotation package prepare: %s\n", error.c_str());
            return false;
        }
        Pair pair(matching);
        shader::Instance instance;
        if (!instance.initialize(program, WIDTH, HEIGHT, error)) {
            std::fprintf(stderr, "rotation instance prepare: %s\n", error.c_str());
            return false;
        }
        const auto workspace_views = pair.views();
        shader::Target target{.framebuffer = pair.package_output.framebuffer,
            .texture = pair.package_output.texture, .width = WIDTH, .height = HEIGHT};
        const GapFill gap{.style = style,
            .color = PREMULTIPLIED_COLOR,
            .blur = blur};
        std::vector<std::vector<Pixel>> raw_candidates;
        for (const double phase : PHASES) {
            pair.output.clear();
            if (!native.draw(pair.native_source.texture, pair.native_destination.texture,
                    pair.output.texture, pair.native_source.framebuffer, pair.output.framebuffer,
                    phase, direction, gap, matching, pair.textures[0], pair.textures[4])) {
                std::fprintf(stderr, "native rotation draw rejected phase %.3f\n", phase);
                return false;
            }
            const auto reference = pair.output.read();
            pair.package_output.clear();
            instance.advance({.tick = static_cast<std::uint64_t>(phase * 1000 + 1),
                .event = shader::Event::Workspace, .progress = static_cast<float>(phase),
                .width = static_cast<float>(WIDTH), .height = static_cast<float>(HEIGHT),
                .direction = direction == Direction::Forward ? 1.F : -1.F});
            shader::Source source{.width = WIDTH, .height = HEIGHT,
                .workspace_views = workspace_views, .workspace_same_wallpaper = matching};
            if (!instance.render(source, target, true, error)) {
                std::fprintf(stderr, "rotation package draw: %s\n", error.c_str());
                return false;
            }
            const auto candidate = pair.package_output.read();
            char label[160];
            std::snprintf(label,
                sizeof(label),
                "style=%d direction=%d matching=%d phase=%.2f blur=%.1f hud=%d",
                static_cast<int>(style),
                static_cast<int>(direction),
                matching,
                phase,
                blur,
                hud ? 1 : 0);
            const bool exact = phase == 0.0 || phase == 1.0;
            CHECK(pixels_match(reference, candidate, exact, label));
            if (hud) {
                const std::string hud_label = std::string(label) + " hud-replay";
                const auto replayed_reference = replay_hud(reference);
                const auto replayed_candidate = replay_hud(candidate);
                CHECK(
                    pixels_match(replayed_reference, replayed_candidate, exact, hud_label.c_str()));
                if (exact) {
                    const auto &settled =
                        phase == 0.0 ? pair.source.aggregate : pair.destination.aggregate;
                    CHECK(pixels_match(
                        settled_with_hud(settled), replayed_candidate, true, hud_label.c_str()));
                }
                raw_candidates.push_back(candidate);
            }
        }
        if (hud) {
            // The panels are static, so this only witnesses that the scene moved
            // beneath them between phases 0.2 and 0.8; replay_hud holds them fixed.
            std::size_t moved = 0;
            if (raw_candidates.size() == PHASES.size()) {
                for (int y = 0; y < HEIGHT; ++y) {
                    for (int x = 0; x < WIDTH; ++x) {
                        if (!in_hud(x, y)) continue;
                        const std::size_t index = static_cast<std::size_t>(y) * WIDTH + x;
                        if (raw_candidates[1][index] != raw_candidates[3][index]) ++moved;
                    }
                }
            }
            if (moved < 100)
                std::fprintf(stderr,
                    "static HUD witness lacks moving scene beneath panels (moved=%zu)\n",
                    moved);
            CHECK(moved >= 100);
        }
        return glGetError() == GL_NO_ERROR;
    }

    bool prove(const shader::Package &package) {
        Native native;
        if (!native.initialize()) {
            std::fprintf(stderr, "native rotation program initialization failed\n");
            return false;
        }
        bool passed = true;
        for (const Direction direction : {Direction::Forward, Direction::Backward}) {
            for (const auto style : STYLES) {
                for (const bool matching : {false, true}) {
                    // Baseline checks every style and wallpaper metadata state;
                    // effect cases explicitly prove blur and straight-color conversion.
                    passed &= run_case(package, native, style, direction, matching, false, false);
                    if (style == GapFillStyle::Wallpaper || style == GapFillStyle::Background)
                        passed &=
                            run_case(package, native, style, direction, matching, true, false);
                    // Static-HUD cases replay the same fixed panels over the native and
                    // package frames; endpoints must settle to the captured workspace
                    // plus those panels, for every gap fill including blur/colour.
                    passed &= run_case(package, native, style, direction, matching, false, true);
                    if (style == GapFillStyle::Wallpaper || style == GapFillStyle::Background)
                        passed &= run_case(package, native, style, direction, matching, true, true);
                }
            }
        }
        native.release();
        return passed;
    }
}  // namespace

int main(int argc, char **argv) {
    const bool require_es30 = argc == 2 && std::string_view(argv[1]) == "--require-es30";
    if (argc > 2 || (argc == 2 && !require_es30)) return 2;
    const gl_harness::CContext context{WIDTH, HEIGHT};
    if (!context.valid()) return 77;
    const auto version = std::string_view{reinterpret_cast<const char *>(glGetString(GL_VERSION))};
    std::printf("%s | %s\n", version.data(), glGetString(GL_RENDERER));
    if (require_es30 && !version.starts_with("OpenGL ES 3.0 ")) return 1;
    auto package = shader::load_package(HYPRIMATE_ROTATION_PACKAGE);
    if (!package) {
        std::fprintf(stderr, "rotation package load: %s\n", package.error().c_str());
        return 1;
    }
    const bool passed = prove(*package);
    if (passed) std::puts("rotation native/package frames matched across directions, gap modes, endpoints, seams, effects, and static-HUD replay");
    return passed && g_failures == 0 ? 0 : 1;
}
