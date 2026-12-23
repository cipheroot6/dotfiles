#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <png.h>

#include "GlHarness.hpp"
#include "PlanetTestRenderer.hpp"
#include "shader/GlesRuntime.hpp"
#include "workspace/planet_hop/PlanetScene.hpp"

namespace {
    namespace shader = hyprimate::shader;
    namespace planet = hyprimate::workspace::planet_hop;
    using hyprimate::workspace::JourneyEndpoint;
    using hyprimate::workspace::PlanetCaptureTextures;
    using hyprimate::workspace::PlanetFrameTextures;
    using hyprimate::workspace::PlanetLayerTextures;
    using hyprimate::workspace::PlanetRenderSettings;
    using shader::WorkspaceView;
    using Pixels = std::vector<unsigned char>;

    constexpr int WIDTH = 160, HEIGHT = 100;
    constexpr float DURATION = .8F;
    constexpr std::array<float, 9> PHASES{0.F, .025F, .1F, .25F, .5F, .75F, .9F, .975F, 1.F};
    constexpr std::array<WorkspaceView, 4> PLANES{WorkspaceView::Wallpaper,
        WorkspaceView::BeforeWindows, WorkspaceView::AfterWindows, WorkspaceView::AfterShell};
    bool BENCH = false;
    double bench_native_ms = 0, bench_package_ms = 0;
    long bench_native_frames = 0, bench_package_frames = 0;
    std::string DEPTH_PNG = "examples/shaders/planet-hop/depth.png";

    shader::GlProc resolver(const char *name) {
        return reinterpret_cast<shader::GlProc>(eglGetProcAddress(name));
    }

    void over(Pixels &image, std::size_t offset, std::array<unsigned char, 3> color, unsigned alpha) {
        for (std::size_t c = 0; c < 3; ++c) {
            image[offset + c] = static_cast<unsigned char>(
                (image[offset + c] * (255 - alpha) + color[c] * alpha + 127) / 255);
        }
        image[offset + 3] = static_cast<unsigned char>(alpha +
            (image[offset + 3] * (255 - alpha) + 127) / 255);
    }

    using Capture = std::array<Pixels, 4>;
    Capture make_capture(bool destination, bool previous, bool shell_free) {
        Capture result;
        for (auto &plane : result) plane.resize(static_cast<std::size_t>(WIDTH) * HEIGHT * 4);
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                const auto i = static_cast<std::size_t>(y * WIDTH + x) * 4;
                // Different wallpapers and retained generations, with gradients that expose flips.
                result[0][i] = static_cast<unsigned char>((destination ? 35 : 105) + x / 4 + (previous ? 24 : 0));
                result[0][i + 1] = static_cast<unsigned char>(35 + y / 2 + (previous ? 28 : 0));
                result[0][i + 2] = static_cast<unsigned char>((destination ? 135 : 35) + y / 4 - (previous ? 15 : 0));
                result[0][i + 3] = 255;
                for (int plane = 1; plane < 4; ++plane) {
                    std::copy_n(result[plane - 1].data() + i, 3, result[plane].data() + i);
                    result[plane][i + 3] = 0; // coverage of this boundary only
                    if (!shell_free && plane == 1 && y > (destination ? 13 : 8) && y < (destination ? 45 : 38) &&
                        x > (destination ? 35 : 8) && x < (destination ? 148 : 112))
                        over(result[plane], i, destination ? std::array<unsigned char, 3>{35, 220, 160}
                                                         : std::array<unsigned char, 3>{220, 145, 30}, previous ? 150 : 105);
                    if (plane == 2) {
                        const int shift = destination ? 22 : 0;
                        if (x > 23 + shift && x < 100 + shift && y > 25 && y < 77)
                            over(result[plane], i, previous ? std::array<unsigned char, 3>{190, 55, 100}
                                                           : std::array<unsigned char, 3>{35, 75, 205}, 255);
                        if (x > 61 - shift && x < 135 - shift && y > 50 && y < 91)
                            over(result[plane], i, {215, 205, 55}, 145);
                    }
                    if (!shell_free && plane == 3 && x > (destination ? 4 : 12) && x < (destination ? 105 : 147) &&
                        y > (destination ? 70 : 4) && y < (destination ? 94 : 17))
                        over(result[plane], i, previous ? std::array<unsigned char, 3>{235, 60, 180}
                                                       : std::array<unsigned char, 3>{65, 230, 225}, destination ? 95 : 165);
                }
            }
        }
        return result;
    }

    GLuint texture(const Pixels *pixels = nullptr) {
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, WIDTH, HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE,
            pixels ? pixels->data() : nullptr);
        return id;
    }

    class Fixture {
      public:
        explicit Fixture(bool shell_free = false) {
            for (int previous = 0; previous < 2; ++previous) {
                for (int destination = 0; destination < 2; ++destination) {
                    captures[previous][destination] = make_capture(destination != 0, previous != 0, shell_free);
                    for (std::size_t plane = 0; plane < PLANES.size(); ++plane) {
                        const auto index = shader::workspace_view_index(destination != 0, PLANES[plane], previous != 0);
                        views[index] = texture(&captures[previous][destination][plane]);
                    }
                }
            }
            output = texture();
            glGenFramebuffers(1, &framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
        }
        Fixture(const Fixture &) = delete;
        Fixture &operator=(const Fixture &) = delete;
        ~Fixture() {
            glDeleteFramebuffers(1, &framebuffer);
            glDeleteTextures(1, &output);
            glDeleteTextures(static_cast<GLsizei>(views.size()), views.data());
        }
        bool valid() const {
            return output != 0 && framebuffer != 0 && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                glGetError() == GL_NO_ERROR;
        }
        GLuint view(bool destination, WorkspaceView plane, bool previous = false) const {
            return views[shader::workspace_view_index(destination, plane, previous)];
        }
        PlanetCaptureTextures native_capture(bool destination, float mix) const {
            const auto layer = [&](WorkspaceView image, WorkspaceView backdrop) -> PlanetLayerTextures {
                return {.image = view(destination, image), .backdrop = view(destination, backdrop),
                    .previous_image = view(destination, image, true),
                    .previous_backdrop = view(destination, backdrop, true), .live_mix = mix};
            };
            return {.composite = view(destination, WorkspaceView::AfterShell),
                .wallpaper = view(destination, WorkspaceView::Wallpaper),
                .bottom = layer(WorkspaceView::BeforeWindows, WorkspaceView::Wallpaper),
                .windows = layer(WorkspaceView::AfterWindows, WorkspaceView::BeforeWindows),
                .top = layer(WorkspaceView::AfterShell, WorkspaceView::AfterWindows),
                .floating = {},
                .previous_wallpaper = view(destination, WorkspaceView::Wallpaper, true), .live_mix = mix};
        }
        PlanetFrameTextures native(float source_mix, float destination_mix, bool reversed) const {
            return {.source = native_capture(reversed, source_mix),
                .destination = native_capture(!reversed, destination_mix),
                .output = output, .width = WIDTH, .height = HEIGHT, .top_first = true,
                .source_identity = reversed ? 2 : 1, .destination_identity = reversed ? 1 : 2};
        }
        shader::Source source(float source_mix, float destination_mix, bool reversed) const {
            for (std::size_t previous = 0; previous < 2; ++previous) {
                for (std::size_t destination = 0; destination < 2; ++destination) {
                    for (std::size_t plane = 0; plane < shader::WORKSPACE_VIEW_PLANES; ++plane) {
                        const auto kind = static_cast<WorkspaceView>(plane);
                        const auto target = shader::workspace_view_index(destination != 0, kind, previous != 0);
                        mapped_views[target] = view(reversed ? destination == 0 : destination != 0, kind, previous != 0);
                    }
                }
            }
            return {.width = WIDTH, .height = HEIGHT, .workspace_views = mapped_views,
                .workspace_view_mix = {source_mix, destination_mix}};
        }
        shader::Target target() const {
            return {.framebuffer = framebuffer, .texture = output, .width = WIDTH, .height = HEIGHT};
        }
        void clear() const {
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glViewport(0, 0, WIDTH, HEIGHT);
            glDisable(GL_SCISSOR_TEST);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearColor(1, 0, 1, 0);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        Pixels read() const {
            Pixels pixels(static_cast<std::size_t>(WIDTH) * HEIGHT * 4);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            return pixels;
        }
        const Pixels &endpoint(bool reversed, bool destination) const {
            return captures[0][(destination != reversed) ? 1 : 0][3];
        }
      private:
        std::array<std::array<Capture, 2>, 2> captures;
        std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> views{};
        mutable std::array<GLuint, shader::WORKSPACE_VIEW_COUNT> mapped_views{};
        GLuint output = 0, framebuffer = 0;
    };

    bool endpoint_matches(const Pixels &actual, const Pixels &expected) {
        for (std::size_t i = 0; i < actual.size(); i += 4) {
            if (actual[i] != expected[i] || actual[i + 1] != expected[i + 1] ||
                actual[i + 2] != expected[i + 2] || actual[i + 3] != 255) return false;
        }
        return true;
    }
    // Native HUD endpoint drawing can round the shell-free plane by one
    // channel value while the package ABI must copy its capture exactly.
    bool hud_endpoint_near(const Pixels &native, const Pixels &candidate) {
        for (std::size_t i = 0; i < native.size(); i += 4) {
            for (std::size_t c = 0; c < 3; ++c)
                if (std::abs(int(native[i + c]) - int(candidate[i + c])) > 1) return false;
            if (native[i + 3] != 255 || candidate[i + 3] != 255) return false;
        }
        return true;
    }
    bool opaque(const Pixels &image) {
        for (std::size_t offset = 3; offset < image.size(); offset += 4) {
            if (image[offset] != 255) return false;
        }
        return true;
    }

    std::size_t changed(const Pixels &a, const Pixels &b) {
        std::size_t count = 0;
        for (std::size_t i = 0; i < a.size(); i += 4)
            count += std::max({std::abs(int(a[i]) - int(b[i])), std::abs(int(a[i + 1]) - int(b[i + 1])),
                std::abs(int(a[i + 2]) - int(b[i + 2]))}) > 2;
        return count;
    }

    bool compare(const Pixels &native, const Pixels &candidate, bool endpoint) {
        std::uint64_t total = 0;
        std::size_t outliers = 0, alpha_errors = 0;
        int maximum = 0;
        for (std::size_t i = 0; i < native.size(); i += 4) {
            int worst = 0;
            for (std::size_t c = 0; c < 3; ++c) {
                const int delta = std::abs(int(native[i + c]) - int(candidate[i + c]));
                total += static_cast<unsigned>(delta);
                worst = std::max(worst, delta);
            }
            maximum = std::max(maximum, worst);
            outliers += worst > 24;
            alpha_errors += native[i + 3] != 255 || candidate[i + 3] != 255;
        }
        const double mean = static_cast<double>(total) / (3 * (native.size() / 4));
        // Same mesh and depth: allow small floating-point differences and at most
        // 0.2% high-contrast pixels from raster edge ownership, not broad drift.
        const bool ok = alpha_errors == 0 && (endpoint ? total == 0 :
            mean <= .5 && outliers * 500 <= native.size() / 4);
        if (!ok) std::fprintf(stderr, "Planet mismatch mean=%.5f max=%d outliers=%zu/%zu alpha=%zu\n",
            mean, maximum, outliers, native.size() / 4, alpha_errors);
        return ok;
    }

    bool dump(const char *label, int direction, float phase, const Pixels &pixels) {
        const char *directory = std::getenv("HYPRIMATE_PLANET_FRAME_DIR");
        if (!directory || !*directory) return true;
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return false;
        const auto path = std::filesystem::path(directory) /
            (std::string("package-") + label + "-" + std::to_string(direction) + "-" + std::to_string(phase) + ".png");
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        image.width = WIDTH;
        image.height = HEIGHT;
        image.format = PNG_FORMAT_RGBA;
        return png_image_write_to_file(&image, path.c_str(), 0, pixels.data(), 0, nullptr) != 0;
    }

    bool run(const shader::Package &package, bool overlay_world, bool window_fade, Pixels &witness, bool hud = false,
             const PlanetRenderSettings *material = nullptr, const std::string &material_overrides = {},
             std::string_view material_label = "default", double coverage = .7, bool depth_png = false) {
        if (package.parameters.size() != 25 || package.workspace_capture.profile != shader::WorkspaceCaptureProfile::SceneStack ||
            package.workspace_capture.timing != shader::WorkspaceCaptureTiming::Configured ||
            package.workspace_capture.live_layers != hud ||
            std::abs(package.workspace_capture.live_boundary - .22) > 1e-9 || !package.supports(shader::Event::Workspace)) {
            std::fprintf(stderr, "Planet manifest does not declare the focused scene_stack contract\n");
            return false;
        }
        const auto overrides = std::string("{\"overlay_world\":") + (overlay_world ? "true" : "false") +
            ",\"window_fade\":" + (window_fade ? "true" : "false") +
            (material_overrides.empty() ? "" : "," + material_overrides) + "}";
        // Exercise the actual defaults as well as the explicit variants.
        auto values = (overlay_world || window_fade || material) ? shader::parameter_values(package, overrides) :
            shader::parameter_values(package);
        std::string error;
        shader::Program program;
        shader::Instance instance;
        if (!values || !program.initialize(package, *values, error, resolver) ||
            !instance.initialize(program, WIDTH, HEIGHT, error)) {
            std::fprintf(stderr, "Planet package initialization failed: %s\n", values ? error.c_str() : values.error().c_str());
            return false;
        }
        Fixture fixture(hud);
        if (!fixture.valid()) { std::fprintf(stderr, "Planet fixture framebuffer failed\n"); return false; }
        PlanetTestRenderer renderer;
        if (!renderer.initialize_raw() || !renderer.prepare_depth(depth_png ? DEPTH_PNG : "")) {
            std::fprintf(stderr, "native Planet renderer initialization failed\n");
            return false;
        }
        PlanetRenderSettings settings{};
        if (material) settings = *material;
        settings.overlay_mode = hud ? 1 : (overlay_world ? 0 : 2);
        settings.window_mode = window_fade ? 2 : 0;
        const auto variant = std::string(hud ? "-hud-overlay" : "-overlay") + (overlay_world ? "world" : "fade") +
            "-windows" + (window_fade ? "fade" : "surface") + "-" + std::string(material_label);
        std::uint64_t tick = 0;
        const auto render_package = [&](float progress, int direction, float smix, float dmix,
                                        bool reversed, bool live) {
            if (live) instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                .progress = progress, .elapsed = progress * DURATION, .duration = DURATION,
                .width = WIDTH, .height = HEIGHT, .direction = static_cast<float>(direction)});
            fixture.clear();
            return instance.render(fixture.source(smix, dmix, reversed), fixture.target(), live, error);
        };
        for (int direction : {1, -1}) {
            const bool reversed = direction < 0;
            const JourneyEndpoint from{.identity = reversed ? 2 : 1,
                .numbered = reversed ? 2U : 1U, .logical_order = reversed ? 2U : 1U};
            const JourneyEndpoint to{.identity = reversed ? 1 : 2,
                .numbered = reversed ? 1U : 2U, .logical_order = reversed ? 1U : 2U};
            planet::SceneOptions journey_options{};
            journey_options.planet_coverage = coverage;
            if (material) {
                journey_options.rotation_enabled = material->rotation_enabled;
                journey_options.rotation_limit = material->rotation_limit;
            }
            const auto journey = planet::make_journey(from, to, journey_options, double(WIDTH) / HEIGHT);
            for (const auto mixes : {std::array{1.F, 1.F}, std::array{.3F, .7F}, std::array{0.F, 0.F}}) {
                for (bool descending : {false, true}) {
                    for (std::size_t phase_index = 0; phase_index < PHASES.size(); ++phase_index) {
                        const float phase = PHASES[descending ? PHASES.size() - 1 - phase_index : phase_index];
                        Pixels native;
                        {
                            auto native_textures = fixture.native(mixes[0], mixes[1], reversed);
                            native_textures.native_hud = hud;
                            fixture.clear();
                            const auto bench_start = std::chrono::steady_clock::now();
                            if (!renderer.draw_raw(native_textures, planet::evaluate(journey, phase, double(WIDTH) / HEIGHT), phase, settings)) {
                                std::fprintf(stderr, "native Planet draw rejected direction=%d phase=%g\n", direction, phase);
                                return false;
                            }
                            if (BENCH) {
                                glFinish();
                                bench_native_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bench_start).count();
                                ++bench_native_frames;
                            }
                            native = fixture.read();
                        }
                        const auto bench_start = std::chrono::steady_clock::now();
                        const bool bench_ok = render_package(phase, direction, mixes[0], mixes[1], reversed, true);
                        if (BENCH) {
                            glFinish();
                            bench_package_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bench_start).count();
                            ++bench_package_frames;
                        }
                        if (!bench_ok) {
                            std::fprintf(stderr, "Planet package render failed: %s\n", error.c_str());
                            return false;
                        }
                        const auto candidate = fixture.read();
                        const bool endpoint = phase == 0 || phase == 1;
                        if (!dump(("native" + variant).c_str(), direction, phase, native) ||
                            !dump(("candidate" + variant).c_str(), direction, phase, candidate)) {
                            std::fprintf(stderr, "writing Planet PNG evidence failed\n");
                            return false;
                        }
                        if (!opaque(candidate) ||
                            !(hud && endpoint ? hud_endpoint_near(native, candidate) : compare(native, candidate, endpoint)) ||
                            (endpoint && !endpoint_matches(candidate, fixture.endpoint(reversed, phase == 1)))) {
                            std::fprintf(stderr, "direction=%d phase=%g mixes=%g,%g; output was incomplete or mismatched\n",
                                direction, phase, mixes[0], mixes[1]);
                            return false;
                        }
                        if (endpoint && !hud && !endpoint_matches(native, fixture.endpoint(reversed, phase == 1))) return false;
                        if (direction == 1 && mixes[0] == 1.F && !descending && phase == .5F)
                            witness = candidate;
                        if ((phase == .25F || phase == .5F || phase == .75F) &&
                            changed(fixture.endpoint(reversed, false), candidate) < 32) {
                            std::fprintf(stderr, "Planet transition is unexpectedly flat at phase=%g\n", phase);
                            return false;
                        }
                        if (phase == .5F) {
                            instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                                .progress = .85F, .elapsed = .85F * DURATION, .duration = DURATION,
                                .width = WIDTH, .height = HEIGHT, .direction = static_cast<float>(direction)});
                            if (!render_package(phase, direction, mixes[0], mixes[1], reversed, false) ||
                                fixture.read() != candidate) {
                                std::fprintf(stderr, "Planet replay did not preserve committed frame: %s\n", error.c_str());
                                return false;
                            }
                        }
                    }
                }
            }
            if (!render_package(.25F, direction, 1.F, 1.F, reversed, true)) return false;
            const auto current = fixture.read();
            if (!render_package(.25F, direction, 0.F, 0.F, reversed, true)) return false;
            if (changed(current, fixture.read()) < 32) {
                std::fprintf(stderr, "Planet current/previous history is not visible\n");
                return false;
            }
        }
        // draw_raw leaves its native program bound. Unbind before its
        // renderer destroys the program and the next variant captures GL state.
        glUseProgram(0);
        if (glGetError() != GL_NO_ERROR) { std::fprintf(stderr, "Planet comparison left a GL error\n"); return false; }
        return true;
    }
    bool run_wide(const shader::Package &package, bool hud, bool floating, bool inventory,
             const PlanetRenderSettings *material = nullptr, const std::string &material_overrides = {},
             std::string_view material_label = "default", double coverage = .7, bool depth_png = false) {
        if (package.parameters.size() != 18 || package.workspace_capture.scene != shader::WorkspaceScene::PlanetHop ||
            package.workspace_capture.profile != shader::WorkspaceCaptureProfile::SceneStack ||
            package.workspace_capture.live_layers != hud) {
            std::fprintf(stderr, "wide Planet manifest does not declare the scene_stack planet_hop contract\n");
            return false;
        }
        auto values = material_overrides.empty() ? shader::parameter_values(package) :
            shader::parameter_values(package, "{" + material_overrides + "}");
        std::string error;
        shader::Program program;
        shader::Instance instance;
        if (!values || !program.initialize(package, *values, error, resolver) ||
            !instance.initialize(program, WIDTH, HEIGHT, error)) {
            std::fprintf(stderr, "wide Planet package initialization failed: %s\n",
                values ? error.c_str() : values.error().c_str());
            return false;
        }
        Fixture fixture(hud);
        PlanetTestRenderer renderer;
        if (!fixture.valid() || !renderer.initialize_raw() || !renderer.prepare_depth(depth_png ? DEPTH_PNG : "")) return false;
        PlanetRenderSettings settings{};
        if (material) settings = *material;
        settings.overlay_mode = hud ? 1 : 2;
        settings.window_mode = floating ? 1 : 0;
        std::uint64_t tick = 0;
        for (auto layout : {planet::Layout::Monitor, planet::Layout::All, planet::Layout::SolarSystem}) {
            bool preview_seen = false;
            for (int direction : {1, -1}) {
                const bool reversed = direction < 0;
                const JourneyEndpoint from{.identity = reversed ? 2 : 1,
                    .numbered = reversed ? 2U : 1U, .logical_order = reversed ? 2U : 1U,
                    .placement = reversed ? 1U : 0U, .owner = 0,
                    .monitor_width = WIDTH, .monitor_height = HEIGHT};
                const JourneyEndpoint to{.identity = reversed ? 1 : 2,
                    .numbered = reversed ? 1U : 2U, .logical_order = reversed ? 1U : 2U,
                    .placement = reversed ? 0U : 1U, .owner = 0,
                    .monitor_width = WIDTH, .monitor_height = HEIGHT};
                planet::SceneOptions options{};
                options.planet_layout = layout;
                options.planet_coverage = coverage;
                if (material) {
                    options.rotation_enabled = material->rotation_enabled;
                    options.rotation_limit = material->rotation_limit;
                }
                const auto journey = planet::make_journey(from, to, options, double(WIDTH) / HEIGHT);
                for (bool descending : {false, true}) {
                    for (std::size_t phase_index = 0; phase_index < PHASES.size(); ++phase_index) {
                        const float phase = PHASES[descending ? PHASES.size()-1-phase_index : phase_index];
                        const auto frame = planet::evaluate(journey, phase, double(WIDTH) / HEIGHT);
                        auto native_textures = fixture.native(.3F, .7F, reversed);
                        native_textures.native_hud = hud;
                        std::array<hyprimate::workspace::PlanetFloatingTextures, 2> windows{};
                        if (floating) {
                            windows[0] = {.layer = native_textures.source.windows,
                                .rect = hud ? std::array{0.F,0.F,1.F,1.F} :
                                    std::array{.15F,.15F,.65F,.7F}, .cropped = false};
                            windows[1] = {.layer = native_textures.destination.windows,
                                .rect = hud ? std::array{0.F,0.F,1.F,1.F} :
                                    std::array{.2F,.2F,.65F,.7F}, .cropped = false};
                            native_textures.source.floating = std::span{windows}.first(1);
                            native_textures.destination.floating = std::span{windows}.subspan(1, 1);
                            if (hud) {
                                native_textures.source.windows = {
                                    .image=native_textures.source.wallpaper,
                                    .backdrop=native_textures.source.wallpaper};
                                native_textures.destination.windows = {
                                    .image=native_textures.destination.wallpaper,
                                    .backdrop=native_textures.destination.wallpaper};
                            }
                        }
                        std::vector<hyprimate::workspace::PlanetNeighborTextures> neighbors;
                        const unsigned count = layout == planet::Layout::SolarSystem ? 20U : 3U;
                        if (inventory) for (unsigned slot = 2; slot < count; ++slot) {
                            const JourneyEndpoint neighbor{.identity=std::int64_t(slot+1), .numbered=slot+1,
                                .logical_order=slot+1, .placement=slot, .owner=0,
                                .monitor_width=WIDTH, .monitor_height=HEIGHT};
                            const auto position = planet::layout_position(neighbor, options, frame.aspect);
                            const planet::Vec3 center{position.x-frame.world_origin.x,
                                position.y-frame.world_origin.y, position.z-frame.world_origin.z};
                            if (!planet::neighbor_visible(frame, center,
                                    frame.radius*settings.solar_background_scale)) continue;
                            neighbors.push_back({.endpoint=neighbor, .center=center,
                                .image=fixture.view(false, WorkspaceView::AfterShell),
                                .previous_image=fixture.view(true, WorkspaceView::AfterShell), .live_mix=.5F});
                        }
                        fixture.clear();
                        if (!renderer.draw_raw(native_textures, frame, phase, settings, neighbors)) return false;
                        const auto native = fixture.read();
                        if (!neighbors.empty() && phase > 0 && phase < 1 && !descending) {
                            fixture.clear();
                            if (!renderer.draw_raw(native_textures, frame, phase, settings)) return false;
                            preview_seen |= changed(native, fixture.read()) > 2;
                        }
                        shader::WorkspaceSceneInputs scene{};
                        const auto vec = [](planet::Vec3 v, double w) {
                            return std::array<float,4>{float(v.x),float(v.y),float(v.z),float(w)};
                        };
                        scene.projection = frame.view_projection;
                        scene.inverse = frame.inverse_view_projection;
                        scene.from = vec(frame.source_center, frame.source_curvature);
                        scene.to = vec(frame.destination_center, frame.destination_curvature);
                        scene.camera = vec(frame.camera_position, frame.endpoint_envelope);
                        scene.origin = vec(frame.world_origin, frame.travel_progress);
                        scene.options = {float(frame.radius), float(frame.coverage), settings.rotation_enabled ? float(settings.rotation_limit) : 0.F, settings.elevation};
                        std::vector<shader::WorkspaceSceneItem> previews;
                        for (const auto &neighbor : neighbors) {
                            const auto slot = neighbor.endpoint.placement;
                            shader::WorkspaceSceneItem preview{};
                            const float phase_offset=float((slot*11400714819323198485ULL)>>56U)/255.F-.5F;
                            const float limit = settings.rotation_enabled ? std::clamp(settings.rotation_limit, 0.F, .5F) : 0.F;
                            const float angle=limit*float(frame.endpoint_envelope)*
                                (.3F*phase_offset+.08F*float(std::sin(phase*3.141592653589793)));
                            preview.geometry=vec(neighbor.center, frame.radius*settings.solar_background_scale);
                            preview.material={float(WIDTH)/HEIGHT,angle,.5F,float(slot%3)};
                            const float tint=.04F*float(frame.endpoint_envelope);
                            preview.tint[slot%3]=-tint;
                            preview.tint[((slot/3)+1)%3]-=tint*.5F;
                            preview.tint[3]=3.F;
                            preview.textures={neighbor.image,0,neighbor.previous_image,0};
                            previews.push_back(preview);
                        }
                        scene.previews=previews;
                        std::vector<shader::WorkspaceSceneItem> layers;
                        const auto append = [&](const PlanetLayerTextures &layer, int kind, int side,
                                                float opacity) {
                            shader::WorkspaceSceneItem item{};
                            item.textures = {layer.image, layer.backdrop, layer.previous_image, layer.previous_backdrop};
                            item.material = {float(kind), layer.live_mix, opacity, float(side)};
                            layers.push_back(item);
                        };
                        for (int side = 0; side < 2; ++side) {
                            const auto &capture = side ? native_textures.destination : native_textures.source;
                            const float d = side ? 1.F-phase : phase;
                            const float a = std::clamp(d/std::clamp(settings.fade, .02F, 1.F), 0.F, 1.F);
                            const float fade = 1.F-a*a*(3.F-2.F*a);
                            if (!hud) append(capture.bottom, 0, side, fade);
                            if (!floating) append(capture.windows, 1, side, 1.F);
                            else {
                                const auto &window = windows[side];
                                const auto &rect = window.rect;
                                const double u = rect[0] + rect[2]*.5, v = rect[1] + rect[3]*.5;
                                const auto center = side ? frame.destination_center : frame.source_center;
                                const auto &rotation = side ? frame.destination_rotation : frame.source_rotation;
                                const double curve = side ? frame.destination_curvature : frame.source_curvature;
                                const auto project = [&](double x, double elevation) {
                                    return planet::project_surface({.u=x,.v=v,.aspect=frame.aspect,
                                        .radius=frame.radius,.coverage=frame.coverage,.curvature=curve,
                                        .rotation=rotation,.center=center,.elevation=elevation});
                                };
                                const auto anchor = project(u, (settings.depth_enabled ? std::abs(settings.depth_strength)*.5F : 0.F) + std::max(0.F, settings.elevation));
                                const auto east = project(u+.001,0).position, west = project(u-.001,0).position;
                                planet::Vec3 right{east.x-west.x,east.y-west.y,east.z-west.z};
                                const double length = std::hypot(right.x,right.y,right.z);
                                if (length > 1e-6) {
                                    right = {right.x/length,right.y/length,right.z/length};
                                    const auto n=anchor.normal;
                                    const planet::Vec3 up{n.y*right.z-n.z*right.y,n.z*right.x-n.x*right.z,
                                        n.x*right.y-n.y*right.x};
                                    const float w=2.F*float(frame.aspect)*rect[2], h=2.F*rect[3];
                                    shader::WorkspaceSceneItem item{};
                                    const auto &layer=window.layer;
                                    item.textures={layer.image,layer.backdrop,layer.previous_image,layer.previous_backdrop};
                                    item.transform={float(right.x)*w,float(right.y)*w,float(right.z)*w,0,
                                        float(up.x)*h,float(up.y)*h,float(up.z)*h,0,0,0,1,0,
                                        float(anchor.position.x),float(anchor.position.y),float(anchor.position.z),1};
                                    item.geometry=rect;
                                    item.material={2.F,layer.live_mix,1.F,float(side)};
                                    layers.push_back(item);
                                }
                            }
                            if (!hud) append(capture.top, 3, side, fade);
                        }
                        scene.foreground = layers;
                        auto source = fixture.source(.3F, .7F, reversed);
                        source.workspace_scene = &scene;
                        instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                            .progress = phase, .elapsed = phase*DURATION, .duration = DURATION,
                            .width = WIDTH, .height = HEIGHT, .direction = float(direction)});
                        fixture.clear();
                        if (!instance.render(source, fixture.target(), true, error)) {
                            std::fprintf(stderr, "wide Planet render failed: %s\n", error.c_str());
                            return false;
                        }
                        const auto actual = fixture.read();
                        const bool endpoint = phase == 0 || phase == 1;
                        if (!(hud && endpoint ? hud_endpoint_near(native, actual) : compare(native, actual, endpoint))) {
                            std::fprintf(stderr, "wide Planet mismatch layout=%d direction=%d phase=%g hud=%d\n",
                                int(layout), direction, phase, hud);
                            return false;
                        }
                        if (endpoint && !endpoint_matches(actual, fixture.endpoint(reversed, phase == 1))) return false;
                        if (phase == .5F && !descending) {
                            const auto committed = actual;
                            instance.advance({.tick = ++tick, .event = shader::Event::Workspace,
                                .progress = .85F, .duration = DURATION, .width = WIDTH,
                                .height = HEIGHT, .direction = float(direction)});
                            fixture.clear();
                            if (!instance.render(source, fixture.target(), false, error) ||
                                fixture.read() != committed) {
                                std::fprintf(stderr, "wide Planet replay changed the committed frame: %s\n", error.c_str());
                                return false;
                            }
                            auto invalid = layers;
                            invalid.front().textures[0] = fixture.target().texture;
                            scene.foreground = invalid;
                            fixture.clear();
                            const auto untouched = fixture.read();
                            if (instance.render(source, fixture.target(), true, error) ||
                                fixture.read() != untouched) {
                                std::fprintf(stderr, "wide Planet accepted aliased scene capture\n");
                                return false;
                            }
                            scene.foreground = layers;
                        }
                    }
                }
            }
            if (inventory && !preview_seen) {
                std::fprintf(stderr, "wide Planet preview did not affect any frame for layout=%d\n", int(layout));
                return false;
            }
        }
        glUseProgram(0);
        return glGetError() == GL_NO_ERROR;
    }
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3 || (argc == 3 && std::string_view(argv[2]) != "--require-es30" && std::string_view(argv[2]) != "--bench")) {
        std::fprintf(stderr, "usage: planet-package-tests EFFECT.json [--require-es30|--bench]\n");
        return 2;
    }
    const gl_harness::CContext context(WIDTH, HEIGHT);
    if (!context.valid()) return 77;
    const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    std::printf("Planet package: %s | %s\n", version, glGetString(GL_RENDERER));
    if (argc == 3 && std::string_view(argv[2]) == "--require-es30" && (!version || !std::string_view(version).starts_with("OpenGL ES 3.0 "))) {
        std::fprintf(stderr, "Mesa lane requires genuine GLES 3.0\n");
        return 1;
    }
    DEPTH_PNG = (std::filesystem::path(argv[1]).parent_path() / "depth.png").string();
    const auto package = shader::load_package(argv[1]);
    if (!package) { std::fprintf(stderr, "Planet package load failed: %s\n", package.error().c_str()); return 1; }
    if (argc == 3 && std::string_view(argv[2]) == "--bench") {
        BENCH = true;
        std::vector<double> native_means, package_means;
        for (int rep = 0; rep < 5; ++rep) {
            bench_native_ms = bench_package_ms = 0;
            bench_native_frames = bench_package_frames = 0;
            Pixels witness;
            if (!run(*package, false, false, witness)) {
                std::fprintf(stderr, "Planet bench run failed\n");
                return 1;
            }
            const double n = bench_native_ms / bench_native_frames, p = bench_package_ms / bench_package_frames;
            native_means.push_back(n);
            package_means.push_back(p);
            std::printf("bench rep=%d native=%.3fms/frame package=%.3fms/frame ratio=%.3f frames=%ld\n", rep, n, p, p / n, bench_native_frames);
        }
        auto median = [](std::vector<double> v) { std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
        const double n = median(native_means), p = median(package_means);
        std::printf("bench median native=%.3fms/frame package=%.3fms/frame ratio=%.3f\n", n, p, p / n);
        return 0;
    }
    std::array<Pixels, 4> witnesses;
    for (int overlay = 0; overlay < 2; ++overlay) {
        for (int windows = 0; windows < 2; ++windows) {
            if (!run(*package, overlay != 0, windows != 0, witnesses[overlay * 2 + windows])) {
                std::fprintf(stderr, "Planet variant overlay_world=%d window_fade=%d failed\n", overlay, windows);
                return 1;
            }
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (changed(witnesses[i], witnesses[2 + i]) < 32 ||
            changed(witnesses[i * 2], witnesses[i * 2 + 1]) < 32) {
            std::fprintf(stderr, "Planet variant selection produced no visible layer change\n");
            return 1;
        }
    }
    {
        Pixels witness;
        PlanetRenderSettings off{};
        off.star_density = off.atmosphere_intensity = 0;
        off.lighting = off.clouds = off.depth_enabled = false;
        if (!run(*package, false, false, witness, false, &off,
                "\"stars_enabled\":false,\"atmosphere_enabled\":false,\"lighting_enabled\":false,"
                "\"clouds_enabled\":false,\"depth_enabled\":false",
                "material-off")) {
            std::fprintf(stderr, "Planet material-off comparison failed\n");
            return 1;
        }
        {
            Pixels witness;
            PlanetRenderSettings depth{};
            depth.depth_strength = .06F;
            if (!run(*package, false, false, witness, false, &depth,
                    "\"depth_png\":true,\"depth_strength\":0.06",
                    "material-depth", .7, true)) {
                std::fprintf(stderr, "Planet material-depth comparison failed\n");
                return 1;
            }
        }
        PlanetRenderSettings alternate{};
        alternate.star_density = .9F;
        alternate.star_parallax = 1.7F;
        alternate.atmosphere_intensity = .85F;
        alternate.atmosphere_thickness = .18F;
        alternate.light_direction = {.7F, -.25F, .45F};
        alternate.night_brightness = .12F;
        alternate.indirect_brightness = .55F;
        alternate.cloud_coverage = .82F;
        alternate.cloud_opacity = .55F;
        alternate.cloud_speed = .35F;
        alternate.depth_strength = .06F;
        alternate.elevation = .55F;
        alternate.fade = .45F;
        alternate.rotation_limit = 1.2F;
        if (!run(*package, false, false, witness, false, &alternate,
                "\"star_density\":0.9,\"star_parallax\":1.7,\"atmosphere_intensity\":0.85,"
                "\"atmosphere_thickness\":0.18,\"light_direction\":[0.7,-0.25,0.45],"
                "\"night_brightness\":0.12,\"indirect_brightness\":0.55,\"cloud_coverage\":0.82,"
                "\"cloud_opacity\":0.55,\"cloud_speed\":0.35,\"depth_strength\":0.06,"
                "\"elevation\":0.55,\"fade\":0.45,\"planet_coverage\":0.45,\"rotation_limit\":1.2",
                "material-alternate", .45)) {
            std::fprintf(stderr, "Planet material-alternate comparison failed\n");
            return 1;
        }
        for (int quality = 0; quality < 2; ++quality) {
            PlanetRenderSettings sampled{};
            sampled.quality = quality;
            if (!run(*package, false, false, witness, false, &sampled,
                    "\"sampling_quality\":" + std::to_string(quality),
                    quality == 0 ? "quality0" : "quality1")) {
                std::fprintf(stderr, "Planet sampling quality=%d comparison failed\n", quality);
                return 1;
            }
        }
    }
    const auto hud_package = shader::load_package((std::filesystem::path(argv[1]).parent_path() /
        "effect-live-layers.json").string());
    if (!hud_package) { std::fprintf(stderr, "Planet HUD package load failed: %s\n", hud_package.error().c_str()); return 1; }
    std::array<Pixels, 4> hud_witnesses;
    for (int overlay = 0; overlay < 2; ++overlay) {
        for (int windows = 0; windows < 2; ++windows) {
            if (!run(*hud_package, overlay != 0, windows != 0, hud_witnesses[overlay * 2 + windows], true)) {
                std::fprintf(stderr, "Planet HUD variant overlay_world=%d window_fade=%d failed\n", overlay, windows);
                return 1;
            }
        }
    }
    for (int windows = 0; windows < 2; ++windows) {
        if (hud_witnesses[windows] != hud_witnesses[2 + windows]) {
            std::fprintf(stderr, "Planet HUD unexpectedly draws captured shell layers\n");
            return 1;
        }
    }
    if (changed(hud_witnesses[0], hud_witnesses[1]) < 32) {
        std::fprintf(stderr, "Planet HUD window modes produced no visible difference\n");
        return 1;
    }
    for (bool hud : {false, true}) {
        const auto wide = shader::load_package((std::filesystem::path(argv[1]).parent_path() /
            (hud ? "effect-wide-live-layers.json" : "effect-wide.json")).string());
        if (!wide) {
            std::fprintf(stderr, "wide Planet package failed: %s\n", wide.error().c_str());
            return 1;
        }
        for (bool floating : {false, true})
            for (bool inventory : {false, true})
                if (!run_wide(*wide, hud, floating, inventory)) {
                    std::fprintf(stderr, "wide Planet replay failed hud=%d floating=%d inventory=%d\n",
                        hud, floating, inventory);
                    return 1;
                }
        if (!hud) {
            PlanetRenderSettings off{};
            off.star_density = off.atmosphere_intensity = 0;
            off.lighting = off.clouds = off.depth_enabled = false;
            if (!run_wide(*wide, false, true, true, &off,
                    "\"stars_enabled\":false,\"atmosphere_enabled\":false,\"lighting_enabled\":false,"
                    "\"clouds_enabled\":false,\"depth_enabled\":false",
                    "material-off")) {
                std::fprintf(stderr, "wide Planet material-off comparison failed\n");
                return 1;
            }
            PlanetRenderSettings depth{};
            depth.depth_strength = .06F;
            if (!run_wide(*wide, false, true, true, &depth,
                    "\"depth_png\":true,\"depth_strength\":0.06",
                    "material-depth", .7, true)) {
                std::fprintf(stderr, "wide Planet material-depth comparison failed\n");
                return 1;
            }
            PlanetRenderSettings alternate{};
            alternate.star_density = .9F;
            alternate.star_parallax = 1.7F;
            alternate.atmosphere_intensity = .85F;
            alternate.atmosphere_thickness = .18F;
            alternate.light_direction = {.7F, -.25F, .45F};
            alternate.night_brightness = .12F;
            alternate.indirect_brightness = .55F;
            alternate.cloud_coverage = .82F;
            alternate.cloud_opacity = .55F;
            alternate.cloud_speed = .35F;
            alternate.depth_strength = .06F;
            alternate.elevation = .55F;
            alternate.fade = .45F;
            alternate.rotation_limit = 1.2F;
            if (!run_wide(*wide, false, true, true, &alternate,
                    "\"star_density\":0.9,\"star_parallax\":1.7,\"atmosphere_intensity\":0.85,"
                    "\"atmosphere_thickness\":0.18,\"light_direction\":[0.7,-0.25,0.45],"
                    "\"night_brightness\":0.12,\"indirect_brightness\":0.55,\"cloud_coverage\":0.82,"
                    "\"cloud_opacity\":0.55,\"cloud_speed\":0.35,\"depth_strength\":0.06",
                    "material-alternate", .45)) {
                std::fprintf(stderr, "wide Planet material-alternate comparison failed\n");
                return 1;
            }
            for (int quality = 0; quality < 2; ++quality) {
                PlanetRenderSettings sampled{};
                sampled.quality = quality;
                if (!run_wide(*wide, false, true, true, &sampled,
                        "\"sampling_quality\":" + std::to_string(quality),
                        quality == 0 ? "quality0" : "quality1")) {
                    std::fprintf(stderr, "wide Planet sampling quality=%d comparison failed\n", quality);
                    return 1;
                }
            }
        }
    }
    std::puts("focused and wide Planet packages matched native and replay in both directions with capture history");
    return 0;
}
