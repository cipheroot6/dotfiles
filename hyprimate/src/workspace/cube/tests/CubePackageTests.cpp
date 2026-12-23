#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "GlHarness.hpp"
#include "production_gl.hpp"
#include "shader/GlesRuntime.hpp"

namespace {
    using namespace hyprimate;
    using workspace::Direction;
    using workspace::cube::Material;
    using workspace::cube::Settings;
    using workspace::cube::Variant;
    using cube_offscreen::Pixel;
    constexpr std::array<GLfloat, 4> CANARY{1, 0, 1, 1};
    constexpr Pixel CANARY_PIXEL{255, 0, 255, 255};
    constexpr std::array<double, 13> PHASES{0, .0001, .025, .1, .2, .35, .499, .5, .65, .8, .975, .9999, 1};

    auto resolver(const char *name) -> shader::GlProc {
        return reinterpret_cast<shader::GlProc>(eglGetProcAddress(name));
    }

    struct Size { unsigned width, height; };

    std::vector<Pixel> desktop(Size size, bool second) {
        std::vector<Pixel> image(std::size_t(size.width) * size.height);
        for (unsigned y = 0; y < size.height; ++y) {
            for (unsigned x = 0; x < size.width; ++x) {
                const auto u = (x + .5) / size.width;
                const auto v = (y + .5) / size.height;
                const auto across = static_cast<std::uint8_t>(30 + 115 * u);
                const auto down = static_cast<std::uint8_t>(25 + 105 * v);
                const bool witness = u > .32 && v > .19 && v < .72 &&
                    (u < .40 || (v < .27 && u < .61) || (v > .43 && v < .49 && u < .52));
                image[std::size_t(y) * size.width + x] = witness ? Pixel{24, 239, 24, 255}
                    : second ? Pixel{down, across, 224, 255} : Pixel{224, across, down, 255};
            }
        }
        return image;
    }

    class Pair {
      public:
        Pair(Size size, Material &native, shader::Program &bundle) : size(size),
            frame(static_cast<int>(size.width), static_cast<int>(size.height)),
            native(native), bundle(bundle), reference(std::size_t(size.width) * size.height),
            candidate(reference.size()) {}

        bool initialize(std::string &error) {
            if (!frame.valid() || !instance.initialize(bundle, size.width, size.height, error)) return false;
            frame.upload(false, desktop(size, false));
            frame.upload(true, desktop(size, true));
            frame.clear(CANARY);
            GLint framebuffer = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
            target = {.framebuffer = static_cast<GLuint>(framebuffer), .texture = frame.output(),
                .width = size.width, .height = size.height};
            return glGetError() == GL_NO_ERROR;
        }

        bool package(double progress, Direction direction, bool live, std::string &error) {
            const bool reverse = direction == Direction::Backward;
            if (live) {
                instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                    .progress = static_cast<float>(progress), .width = static_cast<float>(size.width),
                    .height = static_cast<float>(size.height), .direction = reverse ? -1.F : 1.F});
            }
            std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> views{};
            views[shader::workspace_view_index(false, shader::WorkspaceView::Composite)] = frame.capture(reverse);
            views[shader::workspace_view_index(true, shader::WorkspaceView::Composite)] = frame.capture(!reverse);
            const shader::Source source{.width = size.width,
                .height = size.height, .workspace_views = views};
            return instance.render(source, target, live, error);
        }

        bool compare(double progress, Direction direction, const Settings &settings, std::string &error) {
            frame.clear(CANARY);
            if (!frame.draw(native, progress, direction, settings)) return false;
            frame.read(reference);
            frame.clear(CANARY);
            if (!package(progress, direction, true, error)) return false;
            frame.read(candidate);
            if (!match(progress == 0 || progress == 1, settings.variant == Variant::InsideOut)) return false;
            // Queue a different pose. Replaying must not consume it or alter the prior pose.
            if (progress == .5) {
                const auto committed = candidate;
                instance.advance({.tick = ++tick, .event = shader::Event::Workspace, .progress = .85F});
                frame.clear(CANARY);
                if (!package(progress, direction, false, error)) return false;
                frame.read(candidate);
                if (candidate != committed) {
                    error = "capture replay did not preserve the committed Cube image";
                    return false;
                }
            }
            return glGetError() == GL_NO_ERROR;
        }

        bool match(bool exact, bool room) const {
            std::size_t outliers = 0, alpha_errors = 0, seam_pixels = 0;
            std::uint64_t total = 0;
            for (std::size_t i = 0; i < reference.size(); ++i) {
                if (candidate[i] == CANARY_PIXEL) {
                    std::fprintf(stderr, "Cube package left an uncovered pixel at %zu\n", i);
                    return false;
                }
                alpha_errors += reference[i][3] != candidate[i][3];
                int worst = 0;
                unsigned sum = 0;
                for (int c = 0; c < 3; ++c) {
                    const int delta = std::abs(reference[i][c] - candidate[i][c]);
                    sum += delta;
                    worst = std::max(worst, delta);
                }
                // The authored room overlaps independently clipped neighbor
                // faces by a subpixel amount. Accept changed edge ownership
                // only if the candidate matches an adjacent native face.
                if (!exact && room && worst > 24 && matches_neighbor(i)) {
                    ++seam_pixels;
                    continue;
                }
                total += sum;
                outliers += worst > 24;
            }
            const auto mean = static_cast<double>(total) / (3 * reference.size());
            const bool within_tolerance =
                mean <= .50 && outliers * 500 <= reference.size() && seam_pixels * 100 <= reference.size();
            if (alpha_errors == 0 && (exact ? total == 0 : within_tolerance))
                return true;
            std::fprintf(stderr, "Cube image mismatch: mean=%.4f alpha=%zu seam=%zu outliers=%zu/%zu\n",
                mean, alpha_errors, seam_pixels, outliers, reference.size());
            return false;
        }

        void capture(const std::filesystem::path &out, const std::string &stem) const {
            ppm(out / (stem + "-native.ppm"), reference);
            ppm(out / (stem + "-package.ppm"), candidate);
        }

      private:
        bool matches_neighbor(std::size_t i) const {
            const auto matches = [&](std::size_t j) {
                const auto &pixel = reference[j];
                return pixel != CANARY_PIXEL &&
                    std::abs(pixel[0] - candidate[i][0]) <= 8 &&
                    std::abs(pixel[1] - candidate[i][1]) <= 8 &&
                    std::abs(pixel[2] - candidate[i][2]) <= 8;
            };
            const auto x = i % size.width;
            return (x > 0 && matches(i - 1)) || (x + 1 < size.width && matches(i + 1)) ||
                (i >= size.width && matches(i - size.width)) ||
                (i + size.width < reference.size() && matches(i + size.width));
        }

        void ppm(const std::filesystem::path &path, std::span<const Pixel> image) const {
            std::ofstream file(path, std::ios::binary);
            file << "P6\n" << size.width << ' ' << size.height << "\n255\n";
            for (const auto &pixel : image)
                file.write(reinterpret_cast<const char *>(pixel.data()), 3);
            file.close();
            if (!file)
                throw std::filesystem::filesystem_error("writing evidence image", path,
                    std::make_error_code(std::errc::io_error));
        }

        Size size;
        cube_offscreen::Frame frame;
        Material &native;
        shader::Program &bundle;
        shader::Instance instance;
        shader::Target target;
        std::uint64_t tick = 0;
        std::vector<Pixel> reference, candidate;
    };


    auto half_bits(float value) -> std::uint16_t {
        // Test values are small and finite; plain IEEE754 binary16 conversion suffices.
        const auto bits = std::bit_cast<std::uint32_t>(value);
        const auto sign = static_cast<std::uint16_t>((bits >> 16) & 0x8000U);
        int exponent = static_cast<int>((bits >> 23) & 0xFFU) - 127;
        std::uint32_t fraction = bits & 0x7FFFFFU;
        if (exponent >= 16) return static_cast<std::uint16_t>(sign | 0x7C00U);
        if (exponent < -24) return sign;
        if (exponent < -14) {
            fraction |= 0x800000U;
            const int shift = -14 - exponent;
            fraction = shift >= 25 ? 0U : fraction >> shift;
            return static_cast<std::uint16_t>(sign | static_cast<std::uint16_t>(fraction));
        }
        return static_cast<std::uint16_t>(sign |
            static_cast<std::uint16_t>((exponent + 15) << 10) |
            static_cast<std::uint16_t>(fraction >> 13));
    }

    // Simulated HDR: no HDR output is needed to exercise the data path. Feed
    // both renderers RGBA16F workspace views whose destination exceeds 1.0
    // (impossible in an SDR capture) and require the values to survive
    // unclamped and agree between native and package.
    bool extended_range(Material &native, const shader::Package &package) {
        constexpr Size size{96, 64};
        constexpr std::array<float, 4> SOURCE{0.20F, 0.35F, 0.50F, 1.0F};
        constexpr std::array<float, 4> DEST{2.50F, 1.50F, 0.75F, 1.0F};
        std::array<GLuint, 3> textures{};
        glGenTextures(3, textures.data());
        const auto make = [&](GLuint texture, const std::array<float, 4> &color) {
            std::vector<std::uint16_t> pixels(std::size_t(size.width) * size.height * 4);
            for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
                for (int c = 0; c < 4; ++c) pixels[i + c] = half_bits(color[c]);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(size.width),
                         static_cast<GLsizei>(size.height), 0, GL_RGBA, GL_HALF_FLOAT, pixels.data());
            glBindTexture(GL_TEXTURE_2D, 0);
        };
        make(textures[0], SOURCE);
        make(textures[1], DEST);
        glBindTexture(GL_TEXTURE_2D, textures[2]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(size.width),
                     static_cast<GLsizei>(size.height), 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[2], 0);
        glDisable(GL_DITHER);
        const bool renderable = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!renderable) {
            std::puts("extended-range RGBA16F Cube render: skipped (not color-renderable)");
            glDeleteFramebuffers(1, &framebuffer);
            glDeleteTextures(3, textures.data());
            return true;
        }
        const auto read = [&]() {
            std::vector<float> pixels(std::size_t(size.width) * size.height * 4);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
            glReadPixels(0, 0, static_cast<GLsizei>(size.width), static_cast<GLsizei>(size.height),
                         GL_RGBA, GL_FLOAT, pixels.data());
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            return pixels;
        };
        bool ok = glGetError() == GL_NO_ERROR;
        for (const auto variant : {Variant::Solid, Variant::InsideOut}) {
            const Settings settings{variant, -20.F, 0.25F};
            const auto overrides = std::string{"{\"variant\":"} +
                (variant == Variant::Solid ? "0" : "1") + ",\"tiltDegrees\":-20,\"zoom\":0.25}";
            const auto values = shader::parameter_values(package, overrides);
            std::string error;
            shader::Program program;
            shader::Instance instance;
            if (!values || !program.initialize(package, *values, error, resolver) ||
                !instance.initialize(program, size.width, size.height, error)) {
                std::fprintf(stderr, "Cube extended-range setup: %s\n", error.c_str());
                ok = false;
                break;
            }
            const shader::Target target{.framebuffer = framebuffer, .texture = textures[2],
                                        .width = size.width, .height = size.height};
            std::uint64_t tick = 0;
            for (const double progress : {1.0, 0.5}) {
                std::array<GLfloat, 4> clear{0, 0, 0, 0};
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
                glClearBufferfv(GL_COLOR, 0, clear.data());
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                {
                    cube_offscreen::NoCompositorShadow shadow;
                    const hyprimate::gl::CRawGlState<2, cube_offscreen::NoCompositorShadow> guard(
                        {.viewport_width = static_cast<int>(size.width),
                         .viewport_height = static_cast<int>(size.height), .framebuffer = framebuffer},
                        shadow);
                    ok = native.draw(textures[0], textures[1], textures[2],
                                     static_cast<int>(size.width), static_cast<int>(size.height),
                                     progress, Direction::Forward, settings) && ok;
                }
                const std::vector<float> reference = read();
                std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> views{};
                views[shader::workspace_view_index(false, shader::WorkspaceView::Composite)] = textures[0];
                views[shader::workspace_view_index(true, shader::WorkspaceView::Composite)] = textures[1];
                const shader::Source source{.width = size.width, .height = size.height,
                                            .workspace_views = views};
                instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                                  .progress = static_cast<float>(progress),
                                  .width = static_cast<float>(size.width),
                                  .height = static_cast<float>(size.height), .direction = 1.F});
                ok = instance.render(source, target, true, error) && ok;
                const std::vector<float> candidate = read();
                float maximum_error = 0.F;
                float maximum_value = 0.F;
                std::size_t seam_errors = 0, clamped = 0, bright = 0;
                for (std::size_t i = 0; i + 3 < reference.size(); i += 4) {
                    float worst = 0.F;
                    for (int c = 0; c < 3; ++c) {
                        worst = std::max(worst, std::abs(reference[i + c] - candidate[i + c]));
                        maximum_error = std::max(maximum_error, worst);
                        maximum_value = std::max({maximum_value, reference[i + c], candidate[i + c]});
                    }
                    // Inside-out face seams may differ in subpixel ownership
                    // (the RGBA8 pair harness allows 1% seam pixels); with
                    // uniform HDR colors that shows as a large per-pixel delta.
                    if (worst > 0.05F) ++seam_errors;
                    if (reference[i] >= 2.0F) {
                        ++bright;
                        if (candidate[i] < 2.0F) ++clamped;
                    }
                }
                const std::size_t pixels = reference.size() / 4;
                if (progress == 1.0) {
                    if (maximum_error > 0.01F || maximum_value <= 2.0F) {
                        std::fprintf(stderr,
                            "Cube extended-range mismatch: variant=%d progress=%g max_error=%.5f max_value=%.3f\n",
                            int(variant), progress, maximum_error, maximum_value);
                        ok = false;
                    }
                } else if (seam_errors * 100 > pixels || bright == 0 || clamped * 100 > bright) {
                    std::fprintf(stderr,
                        "Cube extended-range mismatch: variant=%d progress=%g seam=%zu/%zu bright=%zu clamped=%zu max_value=%.3f\n",
                        int(variant), progress, seam_errors, pixels, bright, clamped, maximum_value);
                    ok = false;
                }
                if (progress == 1.0) {
                    for (std::size_t i = 0; i + 3 < reference.size(); i += 4) {
                        for (int c = 0; c < 3; ++c) {
                            if (std::abs(reference[i + c] - DEST[c]) > 0.01F ||
                                std::abs(candidate[i + c] - DEST[c]) > 0.01F) {
                                std::fprintf(stderr, "Cube extended-range endpoint clamped or altered\n");
                                ok = false;
                                break;
                            }
                        }
                    }
                }
            }
        }
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(3, textures.data());
        if (ok) std::puts("extended-range RGBA16F Cube render: values >2.0 preserved, native/package agree");
        return ok && glGetError() == GL_NO_ERROR;
    }

    bool verify(Material &native, const shader::Package &package, const std::filesystem::path &evidence) {
        for (const auto variant : {Variant::Solid, Variant::InsideOut}) {
            for (const auto tilt : {-20.F, 0.F, 20.F}) {
                for (const auto zoom : {0.F, 1.F}) {
                    const Settings settings{variant, tilt, zoom};
                    std::string error;
                    const auto overrides = std::string{"{\"variant\":"} +
                        (variant == Variant::Solid ? "0" : "1") + ",\"tiltDegrees\":" +
                        std::to_string(tilt) + ",\"zoom\":" + std::to_string(zoom) + "}";
                    const auto values = shader::parameter_values(package, overrides);
                    if (!values) {
                        std::fprintf(stderr, "Cube parameters: %s\n", values.error().c_str());
                        return false;
                    }
                    shader::Program program;
                    if (!program.initialize(package, *values, error, resolver)) {
                        std::fprintf(stderr, "Cube program: %s\n", error.c_str());
                        return false;
                    }
                    for (const auto size : {Size{320, 180}, Size{297, 127}, Size{131, 209}}) {
                        Pair pair(size, native, program);
                        if (!pair.initialize(error)) {
                            std::fprintf(stderr, "Cube pair initialization: %s\n", error.c_str());
                            return false;
                        }
                        for (const auto direction : {Direction::Forward, Direction::Backward}) {
                            for (const auto phase : PHASES) {
                                const bool matched = pair.compare(phase, direction, settings, error);
                                if (!evidence.empty() && !matched)
                                    pair.capture(evidence, "mismatch");
                                if (!matched) {
                                    std::fprintf(stderr, "%ux%u variant=%d tilt=%.0f zoom=%.0f direction=%d phase=%g: %s\n",
                                        size.width, size.height, int(variant), tilt, zoom, int(direction),
                                        phase, error.c_str());
                                    return false;
                                }
                                if (!evidence.empty() && size.width == 320 && tilt == -20 && zoom == 1 &&
                                    (phase == .2 || phase == .35 || phase == .5 || phase == .65 || phase == .8)) {
                                    pair.capture(evidence, std::to_string(int(variant)) + "-" +
                                        std::to_string(int(direction)) + "-" + std::to_string(int(phase * 100)));
                                }
                            }
                        }
                    }
                }
            }
        }
        return true;
    }
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) return 2;
    const bool require_es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    const gl_harness::CContext context(1, 1);
    if (!context.valid()) return 77;
    std::printf("%s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    if (const auto version = std::string_view{reinterpret_cast<const char *>(glGetString(GL_VERSION))};
        require_es30 && !version.starts_with("OpenGL ES 3.0 ")) return 1;
    const auto package = shader::load_package(argv[1]);
    if (!package) {
        std::fprintf(stderr, "%s\n", package.error().c_str());
        return 1;
    }
    Material native;
    if (!native.initialize()) return 1;
    const std::filesystem::path evidence = argc == 3 && !require_es30 ? argv[2] : "";
    if (!evidence.empty()) std::filesystem::create_directories(evidence);
    bool matched = verify(native, *package, evidence);
    if (matched) matched = extended_range(native, *package);
    native.release();
    if (matched) std::puts("936 paired Cube frames matched; both variants, directions and parameter extrema");
    return matched ? 0 : 1;
}
