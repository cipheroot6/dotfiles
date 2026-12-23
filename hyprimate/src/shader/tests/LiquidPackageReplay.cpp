#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "window/liquid/LiquidLifecycle.hpp"

using namespace hyprimate;
namespace s = hyprimate::shader;

static void require(bool condition, std::string error) {
    if (!condition) throw std::runtime_error(error);
}
static void put(double (&wire)[4], Box box) {
    wire[0] = box.x; wire[1] = box.y; wire[2] = box.w; wire[3] = box.h;
}
static void compare(const double (&wire)[4], Box box, const char *what) {
    const std::array expected{box.x, box.y, box.w, box.h};
    for (unsigned i = 0; i < 4; ++i)
        if (!std::isfinite(wire[i]) || !std::isfinite(expected[i]) || std::abs(expected[i] - wire[i]) > 1e-5)
            throw std::runtime_error(std::string(what) + " component " + std::to_string(i) + ": " +
                std::to_string(expected[i]) + " vs " + std::to_string(wire[i]));
}

class NativeLiquidRaster {
  public:
    NativeLiquidRaster() {
        m_program = gl_harness::build_program(
            R"(#version 300 es
precision highp float;
layout(location = 0) in vec4 position_uv;
out vec2 source_uv;
void main() {
    source_uv = position_uv.zw;
    gl_Position = vec4(position_uv.xy * 2.0 - 1.0, 0.0, 1.0);
}
)",
            R"(#version 300 es
precision highp float;
in vec2 source_uv;
uniform sampler2D image;
uniform vec4 material_color;
uniform bool sample_image;
uniform bool shape_mask;
uniform vec4 source_rect;
layout(location = 0) out vec4 color;
void main() {
    if (sample_image) {
        vec4 sampled = texture(image, source_rect.xy + source_uv * source_rect.zw);
        color = shape_mask ? vec4(sampled.r) : sampled;
    } else color = vec4(material_color.rgb * material_color.a, material_color.a);
}
)");
        require(m_program != 0, "native Liquid raster shader");
        m_image = glGetUniformLocation(m_program, "image");
        m_material_color = glGetUniformLocation(m_program, "material_color");
        m_sample_image = glGetUniformLocation(m_program, "sample_image");
        m_shape_mask = glGetUniformLocation(m_program, "shape_mask");
        m_source_rect = glGetUniformLocation(m_program, "source_rect");
        require(m_image >= 0 && m_material_color >= 0 && m_sample_image >= 0 && m_shape_mask >= 0 && m_source_rect >= 0,
            "native Liquid raster uniforms");
        glGenVertexArrays(1, &m_vao);
        glGenBuffers(1, &m_vertices);
        require(m_vao != 0 && m_vertices != 0, "native Liquid raster buffers");
    }

    ~NativeLiquidRaster() {
        if (m_vertices) glDeleteBuffers(1, &m_vertices);
        if (m_vao) glDeleteVertexArrays(1, &m_vao);
        if (m_program) glDeleteProgram(m_program);
    }

    void render(GLuint framebuffer,
        GLuint source,
        GLsizei width,
        GLsizei height,
        std::span<const LiquidVertex> surface,
        std::span<const LiquidVertex> meniscus,
        animation::Rgba meniscus_color, std::array<float, 4> source_rect = {0, 0, 1, 1},
        bool shape_mask = false) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glViewport(0, 0, width, height);
        glDisable(GL_SCISSOR_TEST);
        constexpr std::array<GLfloat, 4> CLEAR{};
        glClearBufferfv(GL_COLOR, 0, CLEAR.data());

        glUseProgram(m_program);
        glBindVertexArray(m_vao);
        glBindBuffer(GL_ARRAY_BUFFER, m_vertices);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(LiquidVertex), nullptr);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, source);
        glBindSampler(0, 0); // Native meshes use the source texture's own linear/clamp state.
        glUniform1i(m_image, 0);
        glUniform4fv(m_source_rect, 1, source_rect.data());
        glUniform1i(m_shape_mask, shape_mask ? GL_TRUE : GL_FALSE);

        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        if (!meniscus.empty() && !shape_mask) {
            glUniform1i(m_sample_image, GL_FALSE);
            glUniform4f(m_material_color, meniscus_color.r, meniscus_color.g,
                meniscus_color.b, meniscus_color.a);
            submit(meniscus);
        }
        if (!surface.empty()) {
            // The source fixture is opaque, so this premultiplied draw matches the native
            // window-layer replacement while also using the package pass's source-over state.
            glUniform1i(m_sample_image, GL_TRUE);
            submit(surface);
        }
        glDisable(GL_BLEND);
        glUseProgram(0);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

  private:
    void submit(std::span<const LiquidVertex> vertices) {
        glBufferData(GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(vertices.size_bytes()),
            vertices.data(),
            GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
    }

    GLuint m_program = 0, m_vao = 0, m_vertices = 0;
    GLint m_image = -1, m_material_color = -1, m_sample_image = -1, m_shape_mask = -1, m_source_rect = -1;
};

struct OutputOracle {
    unsigned frames = 0;
    std::size_t native_coverage = 0, package_coverage = 0, common_coverage = 0;
    std::size_t coverage_mismatches = 0;
    unsigned max_rgb_error = 0, max_alpha_error = 0;
};

static void compare_rgba(const std::array<unsigned char, 96 * 64 * 4> &native,
    const std::array<unsigned char, 96 * 64 * 4> &package,
    unsigned tick,
    const char *phase,
    OutputOracle &totals) {
    constexpr unsigned COVERED_ALPHA = 128;
    // The asymmetric linear source changes by at most three levels per texel/channel.
    constexpr unsigned COLOR_TOLERANCE = 4;
    constexpr unsigned ALPHA_TOLERANCE = 2;
    std::size_t native_coverage = 0, package_coverage = 0, common_coverage = 0;
    std::size_t coverage_mismatches = 0, first_coverage = 0, first_color = 0;
    unsigned max_rgb_error = 0, max_alpha_error = 0;
    unsigned first_rgb_error = 0, first_alpha_error = 0;
    bool have_first_coverage = false, have_first_color = false;
    std::array<unsigned char, 4> first_native{}, first_package{};
    const auto PIXELS = native.size() / 4;
    for (std::size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const auto *reference = native.data() + (pixel * 4);
        const auto *actual = package.data() + (pixel * 4);
        const bool reference_covered = reference[3] >= COVERED_ALPHA;
        const bool package_covered = actual[3] >= COVERED_ALPHA;
        native_coverage += reference_covered;
        package_coverage += package_covered;
        if (reference_covered != package_covered) {
            if (!have_first_coverage) {
                first_coverage = pixel;
                std::copy_n(reference, 4, first_native.begin());
                std::copy_n(actual, 4, first_package.begin());
                have_first_coverage = true;
            }
            ++coverage_mismatches;
            continue;
        }
        if (!reference_covered) continue;
        ++common_coverage;
        unsigned rgb_error = 0;
        for (unsigned channel = 0; channel < 3; ++channel) {
            rgb_error = std::max(rgb_error, static_cast<unsigned>(
                std::abs(static_cast<int>(reference[channel]) - static_cast<int>(actual[channel]))));
        }
        const auto alpha_error = static_cast<unsigned>(
            std::abs(static_cast<int>(reference[3]) - static_cast<int>(actual[3])));
        max_rgb_error = std::max(max_rgb_error, rgb_error);
        max_alpha_error = std::max(max_alpha_error, alpha_error);
        if (!have_first_color && (rgb_error > COLOR_TOLERANCE || alpha_error > ALPHA_TOLERANCE)) {
            first_color = pixel;
            first_rgb_error = rgb_error;
            first_alpha_error = alpha_error;
            std::copy_n(reference, 4, first_native.begin());
            std::copy_n(actual, 4, first_package.begin());
            have_first_color = true;
        }
    }

    // Allow only a few edge-owned samples plus 0.1% for GLES raster fixed-point variation.
    const auto COVERAGE_TOLERANCE = std::max<std::size_t>(4, (native_coverage + 999) / 1000);
    const auto XY = [](std::size_t pixel) {
        return std::string("(") + std::to_string(pixel % 96) + "," +
            std::to_string(pixel / 96) + ")";
    };
    const auto RGBA = [](const std::array<unsigned char, 4> &value) {
        return std::string("[") + std::to_string(value[0]) + "," + std::to_string(value[1]) +
            "," + std::to_string(value[2]) + "," + std::to_string(value[3]) + "]";
    };
    const auto LABEL = std::string("Liquid ") + phase + " tick " + std::to_string(tick);
    if (coverage_mismatches > COVERAGE_TOLERANCE) {
        throw std::runtime_error(LABEL + " coverage differs by " +
            std::to_string(coverage_mismatches) + " pixels (tolerance " +
            std::to_string(COVERAGE_TOLERANCE) + "), first at " + XY(first_coverage) +
            ": native alpha " + std::to_string(first_native[3]) + " vs package alpha " +
            std::to_string(first_package[3]));
    }
    if (have_first_color) {
        throw std::runtime_error(LABEL + " color differs at " + XY(first_color) +
            ": native " + RGBA(first_native) + " vs package " + RGBA(first_package) +
            " (RGB error " + std::to_string(first_rgb_error) + "/" +
            std::to_string(COLOR_TOLERANCE) + ", alpha error " +
            std::to_string(first_alpha_error) + "/" + std::to_string(ALPHA_TOLERANCE) + ")");
    }
    ++totals.frames;
    totals.native_coverage += native_coverage;
    totals.common_coverage += common_coverage;
    totals.package_coverage += package_coverage;
    totals.coverage_mismatches += coverage_mismatches;
    totals.max_rgb_error = std::max(totals.max_rgb_error, max_rgb_error);
    totals.max_alpha_error = std::max(totals.max_alpha_error, max_alpha_error);
}

static void fill_asymmetric_source(std::array<unsigned char, 96 * 64 * 4> &image) {
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 96; ++x) {
            const auto pixel = ((y * 96) + x) * 4;
            image[pixel] = static_cast<unsigned char>(20 + (2 * x) + (y / 2));
            image[pixel + 1] = static_cast<unsigned char>(24 + (3 * y) + (x / 3));
            image[pixel + 2] = static_cast<unsigned char>(30 + x + (2 * y));
            image[pixel + 3] = 255;
        }
    }
}

int main(int argc, char **argv) try {
    const bool require_es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if ((argc != 2 && !require_es30) || (argc == 3 && !require_es30)) {
        std::fprintf(stderr, "usage: %s <staged-effect.json> [--require-es30]\n", argv[0]);
        return 2;
    }
    gl_harness::CContext ctx(96, 64);
    if (!ctx.valid()) {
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
    auto package = s::load_package(argv[1]);
    if (!package) throw std::runtime_error(package.error());
    require(package->window_lifecycle.has_value(), "Liquid requires window lifecycle");
    // Exercise the independently declared posed Close matte as well as color
    // sampling; production selects native_unwarped instead.
    package->window_lifecycle->close_blur = s::WindowCloseBlur::Posed;
    std::fprintf(stderr, "Liquid replay: posed Close matte diagnostic\n");
    auto defaults = s::parameter_values(*package);
    if (!defaults) throw std::runtime_error(defaults.error());
    auto retimed = s::parameter_values(*package, "{\"natural_timing\":false}");
    if (!retimed) throw std::runtime_error(retimed.error());
    s::Program program;
    std::string error;
    require(program.initialize_window(std::move(*package), *defaults, error, eglGetProcAddress), error);
    // The native and package defaults use opaque black for both menisci.
    constexpr animation::Rgba native_meniscus_color{.r = 0, .g = 0, .b = 0, .a = 1};
    NativeLiquidRaster native_raster;
    GLuint textures[5]{}, fbo = 0, native_fbo = 0;
    glGenTextures(5, textures);
    for (auto texture : textures) {
        glBindTexture(GL_TEXTURE_2D, texture);
        const bool backing = texture == textures[3];
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, backing ? 192 : 96, backing ? 128 : 64);
        if (texture == textures[0] || texture == textures[3] || texture == textures[4]) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    std::array<unsigned char, 96 * 64 * 4> image{};
    fill_asymmetric_source(image);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    std::array<unsigned char, 192 * 128 * 4> backing{};
    for (unsigned y = 0; y < 64; ++y)
        for (unsigned x = 0; x < 96; ++x)
            std::copy_n(image.data() + (y * 96 + x) * 4, 4,
                backing.data() + ((y + 25) * 192 + x + 37) * 4);
    glBindTexture(GL_TEXTURE_2D, textures[3]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 192, 128, GL_RGBA, GL_UNSIGNED_BYTE, backing.data());
    std::array<unsigned char, 96 * 64 * 4> shape{};
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 96; ++x) {
            const auto pixel = (y * 96 + x) * 4;
            const double dx = std::max(0.0, 8.0 - std::min(double(x), 95.0 - x));
            const double dy = std::max(0.0, 8.0 - std::min(double(y), 63.0 - y));
            const auto coverage = static_cast<unsigned char>(std::clamp(
                (8.5 - std::hypot(dx, dy)) * 255.0, 0.0, 255.0));
            shape[pixel] = shape[pixel + 1] = shape[pixel + 2] = coverage;
            shape[pixel + 3] = 255;
        }
    }
    glBindTexture(GL_TEXTURE_2D, textures[4]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, shape.data());
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    glGenFramebuffers(1, &native_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, native_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[2], 0);
    require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
        "native Liquid reference framebuffer");
    const s::Source source{textures[0], 96, 64};
    s::Target target{fbo, textures[1], 96, 64};
    constexpr Box goal{300, 210, 440, 300}, screen{0, 0, 1280, 960};
    constexpr double elapsed = 1.0 / 60, duration = 0.88;
    constexpr std::uint64_t seed = 0xc0a5e6d468985fc3ULL;
    constexpr LiquidParams movement{.viscosity = .75F, .elasticity = .5F, .momentum = .5F, .variation = .5F};
    const auto edge = resolve_edge_frame(goal, goal, screen, {}, Edge::Bottom, true);
    require(edge.has_value(), "native edge");
    for (unsigned trial = 0; trial < 5; ++trial) {
        const bool retime = trial == 1;
        const bool interrupt = trial == 2;
        const bool move = trial >= 3;
        const bool resize = trial == 4;
        OutputOracle oracle;
        OutputOracle close_oracle;
        OutputOracle matte_oracle;
        s::Instance runtime;
        require(runtime.initialize(program, 440, 300, error), error);
        runtime.profile_wasm(true);
        LiquidLifecycle native{movement, seed};
        const TransitionParams tuning{.duration_ms = retime ? duration * 1000.0 : -1.0};
        if (!move) require(native.begin_open(*edge, tuning, .65F), "open native fixture");
        Box body = goal;
        Box rest = goal;
        unsigned phase_frames = 0;
        unsigned ever_ink = 0;
        unsigned finished = 0;
        std::vector<LiquidVertex> native_surface(LIQUID_RENDER_VERTEX_COUNT);
        std::array<LiquidVertex, LIQUID_MENISCUS_VERTEX_COUNT> native_meniscus{};
        std::array<unsigned char, 96 * 64 * 4> native_pixels{}, package_pixels{};
        auto event = move ? s::Event::Move : s::Event::Open;
        double time = 0;
        for (unsigned tick = 1; tick < 300; ++tick) {
            const bool close_now = interrupt && tick == 19;
            if (close_now) {
                require(native.begin_close(body, goal, edge, tuning, .65F, true) == LiquidClose::Owned,
                    "close native fixture");
                event = s::Event::Close;
                time = 0;
            }
            const bool resize_now = resize && tick == 19;
            if (resize_now) {
                event = s::Event::Resize;
                time = 0;
                body.w *= 1.1; body.h *= 1.1;
                rest.w = body.w; rest.h = body.h;
            }
            const Box previous = body;
            const bool translation = (move && tick <= 12) || (interrupt && tick == 8);
            if (translation) { body.x += (tick & 1) ? 10 : 17; body.y -= 6; }
            HyprimateWindowObservationV1 wire{};
            wire.tick = tick;
            wire.acquisition_seed = seed;
            wire.event_seed = seed + (event == s::Event::Close ? 2 : event == s::Event::Resize ? 3 : 1);
            wire.event = static_cast<std::uint32_t>(event);
            wire.previous_event = event == s::Event::Close ? static_cast<std::uint32_t>(HYPRIMATE_OPEN) :
                event == s::Event::Resize ? static_cast<std::uint32_t>(HYPRIMATE_MOVE) :
                HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
            wire.phase = HYPRIMATE_WINDOW_OBSERVE;
            wire.flags = HYPRIMATE_WINDOW_OPEN_ENABLED | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
                HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            if (tick == 1 || close_now || resize_now) wire.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
            if (close_now) wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            if (event == s::Event::Close) wire.flags |= HYPRIMATE_WINDOW_DYING;
            wire.delta_s = tick == 1 || close_now || resize_now ? 0 : elapsed;
            time += wire.delta_s;
            wire.event_elapsed_s = time;
            wire.requested_duration_s = duration;
            wire.scale = 1;
            put(wire.body, body); put(wire.capture, body); put(wire.goal_body, rest);
            put(wire.rest_capture, rest); put(wire.screen, screen); put(wire.work_area, screen);
            if (!move) {
                wire.edge = HYPRIMATE_WINDOW_EDGE_BOTTOM;
                wire.edge_frame[0] = edge->edge_distance; wire.edge_frame[1] = edge->capture_far;
                wire.edge_frame[2] = edge->body_near; wire.edge_frame[3] = edge->body_far;
                wire.edge_frame[4] = edge->body_t0; wire.edge_frame[5] = edge->body_t1;
            }
            std::optional<LiquidTranslation> input;
            if (translation) {
                input.emplace(previous, body);
                wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
                put(wire.motion_from_body, previous); put(wire.motion_from_capture, previous);
                put(wire.motion_body, body); put(wire.motion_capture, body);
                wire.sample_s = elapsed;
            }
            const auto expected = native.advance({wire.delta_s, body, body, rest, input, true, true},
                movement, {.65F}, {.5F});
            HyprimateWindowStepResultV1 result{};
            const bool observed = runtime.observe_window(wire, retime ? *retimed : *defaults, result, error);
            require(observed, "observe " + std::to_string(tick) + ": " + error);
            require(result.status == (expected.running ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE),
                "terminal stage differs at " + std::to_string(tick));
            require(result.action == (expected.placement == LiquidPlacement::Drive ? HYPRIMATE_WINDOW_DRIVE :
                expected.placement == LiquidPlacement::Release ? HYPRIMATE_WINDOW_RELEASE : HYPRIMATE_WINDOW_ACTION_NONE),
                "body action differs at " + std::to_string(tick));
            if (result.action == HYPRIMATE_WINDOW_DRIVE) { compare(result.body, expected.body, "body"); body = expected.body; }
            else if (result.action == HYPRIMATE_WINDOW_RELEASE) body = rest;
            if (!expected.running) { finished = tick; break; }
            wire.phase = HYPRIMATE_WINDOW_PROJECT;
            wire.delta_s = 0;
            put(wire.body, body); put(wire.capture, body);
            const s::Frame frame{.tick = tick, .seed = seed, .event = event, .elapsed = static_cast<float>(time),
                .duration = static_cast<float>(duration), .width = static_cast<float>(body.w),
                .height = static_cast<float>(body.h)};
            const bool projected = runtime.project_window(wire, frame, error);
            require(projected, "project " + std::to_string(tick) + ": " + error);
            const Box local{0, 0, body.w, body.h};
            const auto pose = native.fit_pose({body.w, body.h});
            Box bounds = liquid_render_extents(pose, local, native.grid);
            expand_box(bounds, native.dying ? 16.0 : 4.0);
            if (auto visible = liquid_visible_box(pose, local)) bounds = intersect_boxes(bounds, *visible);
            std::span<const LiquidVertex> native_surface_span;
            std::span<const LiquidVertex> native_meniscus_span;
            {
                // Build the reference from the native mesh's source UVs, triangle order,
                // orientation and meniscus placement; only the destination viewport is offscreen.
                const auto geometry = liquid_mesh_geometry(pose, local);
                Box surface_bounds{};
                (void)liquid_render_extents(pose, local, native.grid, geometry, &surface_bounds);
                const bool draw_surface = !geometry.visible ||
                    !empty_box(intersect_boxes(surface_bounds, *geometry.visible));
                const bool draw_meniscus = geometry.meniscus &&
                    (!geometry.visible ||
                        !empty_box(intersect_boxes(*geometry.meniscus, *geometry.visible)));
                if (draw_surface) {
                    fill_liquid_render_mesh(pose, local, 1.0, bounds, {0, 0},
                        {local.w, local.h}, native.grid, native_surface);
                    native_surface_span = native_surface;
                }
                if (draw_meniscus) {
                    write_liquid_meniscus_mesh(pose, local, 1.0, bounds,
                        std::span<LiquidVertex, LIQUID_MENISCUS_VERTEX_COUNT>{native_meniscus});
                    native_meniscus_span = native_meniscus;
                }
            }
            const auto *staged = runtime.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->tick == tick, "staged receipt");
            compare(staged->pose.bounds, bounds, "Liquid pose bounds");
            target.domain = {static_cast<float>(bounds.x / body.w), static_cast<float>(bounds.y / body.h),
                static_cast<float>(bounds.w / body.w), static_cast<float>(bounds.h / body.h)};
            target.private_clip = (staged->pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT)
                ? std::optional{s::Clip{0, 0, 96, 64}} : std::nullopt;
            const auto before_wasm = runtime.wasm_statistics();
            const float close_x = 45.F + static_cast<float>(tick % 13) * .125F;
            const float close_y = 30.F + static_cast<float>(tick % 11) * .125F;
            auto color_source = source;
            if (event == s::Event::Close) {
                // The retained crop is at (37,25); the recentered presentation
                // moves through subpixel positions near (45,30) on the backing.
                color_source.snapshot_sampling = s::IsolatedSnapshotSampling{
                    .backing_size = {192, 128}, .crop_origin = {37, 25},
                    .presentation = {close_x, close_y, 96, 64}};
            }
            const bool drawn = runtime.render_window(color_source, target, s::WindowDrawMode::Owner, tick, error);
            require(drawn, "render " + std::to_string(tick) + ": " + error);
            const auto committed_render = runtime.statistics();
            const auto committed_wasm = runtime.wasm_statistics();
            const auto *committed = runtime.window_pose(s::WindowPoseSelection::Committed);
            require(committed && committed->tick == tick, "render did not commit staged pose");
            const bool replayed = runtime.render_window(color_source, target, s::WindowDrawMode::Owner, tick, error);
            require(replayed, "repeat render " + std::to_string(tick) + ": " + error);
            require(runtime.statistics().upload_bytes == committed_render.upload_bytes,
                "repeat render uploaded staged state again");
            require(runtime.wasm_statistics().host_calls == committed_wasm.host_calls &&
                committed_wasm.host_calls >= before_wasm.host_calls,
                "repeat render replayed guest host calls");
            {
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glReadPixels(0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, package_pixels.data());
                const bool closing = event == s::Event::Close;
                const std::array<float, 4> native_rect = closing ?
                    std::array{close_x / 192, close_y / 128, 96.F / 192, 64.F / 128} :
                    std::array{0.F, 0.F, 1.F, 1.F};
                native_raster.render(native_fbo, closing ? textures[3] : textures[0], 96, 64,
                    native_surface_span, native_meniscus_span, native_meniscus_color, native_rect);
                glBindFramebuffer(GL_FRAMEBUFFER, native_fbo);
                glReadPixels(0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, native_pixels.data());
                // Native and package now sample the same monitor backing at the
                // recentered coordinates, including transparent exterior taps.
                compare_rgba(native_pixels, package_pixels, tick,
                    closing ? "synthetic retained close" : move ? "translated movement" : "opening",
                    closing ? close_oracle : oracle);
            }
            ++phase_frames;
            if (tick % 5 == 0) {
                const auto *rgba = package_pixels.data() + (32 * 96 + 48) * 4;
                ever_ink += rgba[0] > 20 && rgba[1] > 20 && rgba[2] > 20 && rgba[3] > 100;
            }
            {
                auto mask_target = target;
                mask_target.blur_mask = true;
                const s::Source mask_source{textures[4], 96, 64};
                const auto before = runtime.wasm_statistics();
                const auto uploads = runtime.statistics().upload_bytes;
                require(runtime.render_window(mask_source, mask_target, s::WindowDrawMode::Replay, tick, error),
                    "matte replay " + std::to_string(tick) + ": " + error);
                require(runtime.wasm_statistics().host_calls == before.host_calls &&
                    runtime.statistics().upload_bytes == uploads, "matte replay advanced simulation");
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glReadPixels(0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, package_pixels.data());
                native_raster.render(native_fbo, textures[4], 96, 64, native_surface_span,
                    {}, native_meniscus_color, {0, 0, 1, 1}, true);
                glBindFramebuffer(GL_FRAMEBUFFER, native_fbo);
                glReadPixels(0, 0, 96, 64, GL_RGBA, GL_UNSIGNED_BYTE, native_pixels.data());
                compare_rgba(native_pixels, package_pixels, tick, "native blur shape", matte_oracle);
            }
        }
        require(phase_frames > 10 && ever_ink && finished, "Liquid did not visibly finish");
        require(!resize || event == s::Event::Resize, "Move ended before Resize handoff");
        require(oracle.frames > 0 && oracle.native_coverage > 0 && oracle.common_coverage > 0,
            "native Liquid raster oracle had no covered samples");
        if (interrupt)
            require(close_oracle.frames > 0 && close_oracle.native_coverage > 0 &&
                close_oracle.common_coverage > 0, "native Liquid close raster oracle had no covered samples");
        require(matte_oracle.frames && matte_oracle.common_coverage,
            "native Liquid matte oracle had no covered samples");
        const auto wasm = runtime.wasm_statistics();
        std::printf("mode=%u projected=%u terminal=%u visible_center_samples=%u oracle_frames=%u "
                    "oracle_native_coverage=%zu oracle_package_coverage=%zu "
                    "oracle_common_coverage=%zu oracle_coverage_mismatches=%zu "
                    "oracle_max_rgb_error=%u oracle_max_alpha_error=%u host_calls=%llu "
                    "upload_bytes=%llu\n",
            trial, phase_frames, finished, ever_ink, oracle.frames, oracle.native_coverage,
            oracle.package_coverage, oracle.common_coverage, oracle.coverage_mismatches,
            oracle.max_rgb_error, oracle.max_alpha_error,
            static_cast<unsigned long long>(wasm.host_calls),
            static_cast<unsigned long long>(runtime.statistics().upload_bytes));
        if (interrupt)
            std::printf("synthetic_close_frames=%u coverage_mismatches=%zu max_rgb_error=%u "
                        "max_alpha_error=%u\n",
                close_oracle.frames, close_oracle.coverage_mismatches, close_oracle.max_rgb_error,
                close_oracle.max_alpha_error);
        std::printf("matte_frames=%u coverage_mismatches=%zu max_rgb_error=%u max_alpha_error=%u\n",
            matte_oracle.frames, matte_oracle.coverage_mismatches, matte_oracle.max_rgb_error,
            matte_oracle.max_alpha_error);
    }
    glDeleteFramebuffers(1, &native_fbo);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(5, textures);
    require(glGetError() == GL_NO_ERROR, "GLES error after replay");
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr, "Liquid package replay: %s\n", error.what());
    return 1;
}
