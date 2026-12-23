// Seeded native-versus-package oracle for the ordinary Cloth translated-Move package.
//
// One fixed track (drag out, reverse, release, settle, exact-flat fallback) drives the native
// ClothFlutter and WASM worker package with the same acquisition seed and parameters. The first
// translated sample begins from the previous capture; subsequent frames post motion samples and
// elapsed time. Each published pose's staged geometry/material/bounds and RGBA pixels are compared
// against the native model at the same worker tick. Pixel parity uses an asymmetric source image
// and an independent native-style sheet, shade-ramp and blend renderer in both shading modes. The
// native solver snapshots are awaited while the package solves inline.
//
//   shader-cloth-package-replay effect.json [--require-es30]
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "GlHarness.hpp"
#include "../../../../examples/shaders/hyprimate_window_v1.h"
#include "shader/GlesRuntime.hpp"
#include "window/cloth/ClothFlutter.hpp"
#include "window/shared/SheetFrame.hpp"

namespace probe {
struct Upload {
    std::vector<std::byte> bytes;
};
bool capture = false;
std::vector<Upload> uploads;
}  // namespace probe

// Linked with --wrap=glBufferSubData: records what the runtime uploads while `capture` is set.
extern "C" void GL_APIENTRY __real_glBufferSubData(GLenum, GLintptr, GLsizeiptr, const void *);
extern "C" void GL_APIENTRY __wrap_glBufferSubData(
    GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
    if (probe::capture && target == GL_COPY_WRITE_BUFFER && size > 0) {
        probe::Upload upload{std::vector<std::byte>(static_cast<std::size_t>(size))};
        std::memcpy(upload.bytes.data(), data, upload.bytes.size());
        probe::uploads.push_back(std::move(upload));
    }
    __real_glBufferSubData(target, offset, size, data);
}

namespace {
namespace s = hyprimate::shader;
using namespace hyprimate;

constexpr unsigned WIDTH = 640, HEIGHT = 360, MAX_TICKS = 110, HELD_TICKS = 24, REVERSE_TICK = 13;
constexpr double DT = 1.0 / 60.0;
constexpr std::uint64_t SEED = 0x8d41aa10305f21b7ULL;
constexpr Box SCREEN{0, 0, 1280, 960};
constexpr Box REST{300, 240, static_cast<double>(WIDTH), static_cast<double>(HEIGHT)};
// Native solver snapshots are only awaited while the worker is running; it stops when the
// model begins its exact-flat fallback (0.5 s after the last motion).
constexpr unsigned LAST_AWAITED_TICK = 50;
constexpr float POSITION_TOLERANCE = 2.0e-5F;
constexpr double BOUNDS_TOLERANCE = 1.0e-3;
constexpr float ALPHA_TOLERANCE = 1.0e-6F;
// Allow a small number of edge-owned samples for raster fixed-point variation.
constexpr int RGBA_CHANNEL_TOLERANCE = 2;
constexpr std::size_t EDGE_COVERAGE_TOLERANCE = 8;
constexpr std::size_t RGBA_BYTES = static_cast<std::size_t>(WIDTH) * HEIGHT * 4;
constexpr std::size_t VERTEX_BYTES = 2 * SHEET_GRID_VERTICES * 5 * sizeof(float);
constexpr std::size_t INDEX_BYTES = SHEET_TRIANGLES * 3 * sizeof(std::uint16_t);
constexpr std::size_t MATERIAL_BYTES = 4 * sizeof(float);

void require(bool ok, std::string_view message) {
    if (!ok) throw std::runtime_error(std::string(message));
}

void box_wire(double (&out)[4], const Box &b) {
    out[0] = b.x;
    out[1] = b.y;
    out[2] = b.w;
    out[3] = b.h;
}

struct Targets {
    GLuint source = 0, output = 0, framebuffer = 0;
    GLuint native_window = 0, native_shade = 0, native_output = 0;
    GLuint native_window_framebuffer = 0, native_shade_framebuffer = 0, native_output_framebuffer = 0;
    Targets() {
        for (GLuint *texture :
            {&source, &output, &native_window, &native_shade, &native_output}) {
            glGenTextures(1, texture);
            glBindTexture(GL_TEXTURE_2D, *texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, HEIGHT);
        }
        const auto attach = [](GLuint &fbo, GLuint texture) {
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "Cloth replay framebuffer is incomplete");
        };
        attach(framebuffer, output);
        attach(native_window_framebuffer, native_window);
        attach(native_shade_framebuffer, native_shade);
        attach(native_output_framebuffer, native_output);

        std::vector<std::uint8_t> image(static_cast<std::size_t>(WIDTH) * HEIGHT * 4);
        for (unsigned y = 0; y < HEIGHT; ++y) {
            for (unsigned x = 0; x < WIDTH; ++x) {
                const std::size_t pixel = (static_cast<std::size_t>(y) * WIDTH + x) * 4;
                image[pixel] = static_cast<std::uint8_t>(
                    16 + (170 * x / (WIDTH - 1)) + (32 * y / (HEIGHT - 1)));
                image[pixel + 1] = static_cast<std::uint8_t>(
                    24 + (34 * x / (WIDTH - 1)) + (180 * y / (HEIGHT - 1)));
                image[pixel + 2] = static_cast<std::uint8_t>(
                    18 + (126 * (WIDTH - 1 - x) / (WIDTH - 1)) + (82 * y / (HEIGHT - 1)));
                image[pixel + 3] = static_cast<std::uint8_t>(
                    90 + (95 * x / (WIDTH - 1)) + (70 * y / (HEIGHT - 1)));
            }
        }
        glBindTexture(GL_TEXTURE_2D, source);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    ~Targets() {
        for (GLuint *framebuffer :
            {&framebuffer, &native_window_framebuffer, &native_shade_framebuffer, &native_output_framebuffer}) {
            glDeleteFramebuffers(1, framebuffer);
        }
        for (GLuint *texture : {&source, &output, &native_window, &native_shade, &native_output}) {
            glDeleteTextures(1, texture);
        }
    }
    s::Source src() const {
        return {source, WIDTH, HEIGHT};
    }
    s::Target dst() const {
        return {.framebuffer = framebuffer,
            .texture = output,
            .width = WIDTH,
            .height = HEIGHT,
            .clear_before_render = true};
    }
};

struct NativeVertex {
    float x, y, u, v, shade_u;
};

constexpr std::string_view NATIVE_SHEET_VERTEX_SHADER = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 sheet_position;
layout(location = 1) in vec2 sheet_uv;
layout(location = 2) in float shade_u;
uniform vec2 sheet_size;
out vec2 image_uv;
out float ramp_u;
void main() {
    vec2 pixel = sheet_size * (vec2(0.5) + sheet_position);
    gl_Position = vec4(2.0 * pixel / sheet_size - vec2(1.0), 0.0, 1.0);
    image_uv = sheet_uv;
    ramp_u = shade_u;
}
)";

constexpr std::string_view NATIVE_WINDOW_FRAGMENT_SHADER = R"(#version 300 es
precision highp float;
in vec2 image_uv;
uniform sampler2D source_image;
uniform float opacity;
layout(location = 0) out vec4 color;
void main() { color = texture(source_image, image_uv) * opacity; }
)";

constexpr std::string_view NATIVE_SHADE_FRAGMENT_SHADER = R"(#version 300 es
precision highp float;
in float ramp_u;
uniform sampler2D shade_ramp;
layout(location = 0) out vec4 color;
void main() { color = texture(shade_ramp, vec2(ramp_u, 0.5)); }
)";

constexpr std::string_view NATIVE_COMPOSITE_VERTEX_SHADER = R"(#version 300 es
precision highp float;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr std::string_view NATIVE_COMPOSITE_FRAGMENT_SHADER = R"(#version 300 es
precision highp float;
uniform sampler2D layer;
layout(location = 0) out vec4 color;
void main() { color = texelFetch(layer, ivec2(gl_FragCoord.xy), 0); }
)";

// Independent offscreen reference for the native sheet's textured window, RGBA shade ramp, and
// GL_DST_ALPHA tint passes. Its inputs are native SheetFrame snapshots, not package shader output.
class NativeSheetRenderer {
  public:
    NativeSheetRenderer() {
        m_window_program =
            gl_harness::build_program(NATIVE_SHEET_VERTEX_SHADER, NATIVE_WINDOW_FRAGMENT_SHADER);
        m_shade_program =
            gl_harness::build_program(NATIVE_SHEET_VERTEX_SHADER, NATIVE_SHADE_FRAGMENT_SHADER);
        m_composite_program =
            gl_harness::build_program(NATIVE_COMPOSITE_VERTEX_SHADER, NATIVE_COMPOSITE_FRAGMENT_SHADER);
        require(m_window_program && m_shade_program && m_composite_program,
            "could not compile the native sheet reference shaders");
        m_window_size = glGetUniformLocation(m_window_program, "sheet_size");
        m_window_opacity = glGetUniformLocation(m_window_program, "opacity");
        m_window_source = glGetUniformLocation(m_window_program, "source_image");
        m_shade_size = glGetUniformLocation(m_shade_program, "sheet_size");
        m_shade_ramp = glGetUniformLocation(m_shade_program, "shade_ramp");
        m_composite_layer = glGetUniformLocation(m_composite_program, "layer");

        glGenVertexArrays(1, &m_vao);
        glBindVertexArray(m_vao);
        glGenBuffers(1, &m_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(NativeVertex),
            reinterpret_cast<const void *>(offsetof(NativeVertex, x)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(NativeVertex),
            reinterpret_cast<const void *>(offsetof(NativeVertex, u)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(NativeVertex),
            reinterpret_cast<const void *>(offsetof(NativeVertex, shade_u)));
        m_vertices.reserve(SHEET_TRIANGLES * 3);

        std::array<std::uint8_t, 256 * 4> ramp{};
        for (int i = 0; i < 256; ++i) {
            const double shade = std::max((i - 128) / 127.0, -1.0);
            const auto byte = [](double unit) {
                return static_cast<std::uint8_t>(std::lround(std::clamp(unit, 0.0, 1.0) * 255.0));
            };
            const std::uint8_t light = byte(std::max(shade, 0.0) * 0.45);
            const std::uint8_t alpha = shade < 0.0 ? byte(-shade * 0.6) : light;
            ramp[static_cast<std::size_t>(i) * 4] = light;
            ramp[(static_cast<std::size_t>(i) * 4) + 1] = light;
            ramp[(static_cast<std::size_t>(i) * 4) + 2] = light;
            ramp[(static_cast<std::size_t>(i) * 4) + 3] = alpha;
        }
        glGenTextures(1, &m_ramp_texture);
        glBindTexture(GL_TEXTURE_2D, m_ramp_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, ramp.data());
        glBindVertexArray(0);
    }

    ~NativeSheetRenderer() {
        glUseProgram(0);
        glDeleteTextures(1, &m_ramp_texture);
        glDeleteBuffers(1, &m_vbo);
        glDeleteVertexArrays(1, &m_vao);
        glDeleteProgram(m_window_program);
        glDeleteProgram(m_shade_program);
        glDeleteProgram(m_composite_program);
    }

    void render(const SheetFrame &frame, float opacity, bool shaded, const Targets &targets) {
        m_vertices.clear();
        for (const std::size_t triangle : frame.order) {
            const auto &corners = sheet_triangle(triangle);
            for (std::size_t corner = 0; corner < corners.size(); ++corner) {
                const std::size_t id = corners[corner];
                const Vec2 uv = sheet_uv(id);
                const double texel =
                    128 + (std::clamp(static_cast<double>(frame.shade[triangle][corner]), -1.0, 1.0) *
                              127.0);
                m_vertices.push_back({.x = static_cast<float>(frame.position[id].x),
                    .y = static_cast<float>(frame.position[id].y),
                    .u = static_cast<float>(uv.x),
                    .v = static_cast<float>(uv.y),
                    .shade_u = static_cast<float>((texel + 0.5) / 256.0)});
            }
        }
        glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
        glBufferData(GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(m_vertices.size() * sizeof(NativeVertex)),
            m_vertices.data(),
            GL_STREAM_DRAW);
        glBindVertexArray(m_vao);

        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        draw_sheet_layer(targets.native_window_framebuffer, m_window_program, targets.source,
            m_window_size, m_window_source, opacity);
        if (shaded) {
            draw_sheet_layer(targets.native_shade_framebuffer, m_shade_program, m_ramp_texture,
                m_shade_size, m_shade_ramp, 1.F);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, targets.native_output_framebuffer);
        glViewport(0, 0, WIDTH, HEIGHT);
        glClearColor(0.F, 0.F, 0.F, 0.F);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_BLEND);
        draw_composite_layer(targets.native_window);
        if (shaded) {
            glEnable(GL_BLEND);
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_DST_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            draw_composite_layer(targets.native_shade);
            glDisable(GL_BLEND);
        }
        glBindVertexArray(0);
    }

  private:
    void draw_sheet_layer(GLuint framebuffer, GLuint program, GLuint texture,
        GLint size_uniform, GLint sampler_uniform, float opacity) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glViewport(0, 0, WIDTH, HEIGHT);
        glClearColor(0.F, 0.F, 0.F, 0.F);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        glUniform2f(size_uniform, static_cast<float>(WIDTH), static_cast<float>(HEIGHT));
        if (program == m_window_program) glUniform1f(m_window_opacity, opacity);
        glUniform1i(sampler_uniform, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));
    }

    void draw_composite_layer(GLuint texture) {
        glUseProgram(m_composite_program);
        glUniform1i(m_composite_layer, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    GLuint m_window_program = 0, m_shade_program = 0, m_composite_program = 0;
    GLuint m_vao = 0, m_vbo = 0, m_ramp_texture = 0;
    GLint m_window_size = -1, m_window_opacity = -1, m_window_source = -1;
    GLint m_shade_size = -1, m_shade_ramp = -1, m_composite_layer = -1;
    std::vector<NativeVertex> m_vertices;
};

void read_rgba(GLuint framebuffer, std::vector<std::uint8_t> &pixels) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}


// A frame's observation as the host builds it for a translated Move.
HyprimateWindowObservationV1 observation(
    std::uint64_t tick, const Box &current, const Box &previous, bool moved) {
    HyprimateWindowObservationV1 o{};
    o.tick = tick;
    o.acquisition_seed = SEED;
    o.event_seed = SEED ^ 0xabcdef1234567890ULL;
    o.event = HYPRIMATE_MOVE;
    o.previous_event = tick == 1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT :
        static_cast<std::uint32_t>(HYPRIMATE_MOVE);
    o.phase = HYPRIMATE_WINDOW_OBSERVE;
    o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
    if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
    if (moved) o.flags |= HYPRIMATE_WINDOW_MOVE_HELD;
    o.delta_s = DT;
    o.event_elapsed_s = static_cast<double>(tick) * DT;
    o.scale = 1;
    box_wire(o.body, current);
    box_wire(o.capture, current);
    box_wire(o.goal_body, current);
    box_wire(o.rest_capture, current);
    box_wire(o.screen, SCREEN);
    box_wire(o.work_area, SCREEN);
    if (moved) {
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
        box_wire(o.motion_from_body, previous);
        box_wire(o.motion_from_capture, previous);
        box_wire(o.motion_body, current);
        box_wire(o.motion_capture, current);
        o.sample_s = DT;
    }
    return o;
}

// What the native model displays for one frame, in the package's staging layout.
struct NativePose {
    std::vector<float> vertices;
    std::array<double, 4> bounds{};
    float alpha = 0;
    float lit = 0;
    double width = WIDTH, height = HEIGHT;
};

NativePose native_pose(
    const ClothFlutter &native, const ClothMovementParams &params, SheetFrame &frame,
    double width = WIDTH, double height = HEIGHT) {
    native.frame({width, height}, frame);
    NativePose pose;
    pose.width = width;
    pose.height = height;
    pose.vertices.reserve(SHEET_TRIANGLES * 9);
    // The handoff canonicalizes each sampled position to binary32 before
    // depth sorting. Use that order solely for structural corner matching;
    // native frame positions, shading and the independent pixel oracle below
    // remain untouched, so pose and RGBA tolerances are unchanged.
    auto order = frame.order;
    if (native.active()) {
        SheetGrid positions, velocities;
        native.sample_vertices(positions, velocities);
        for (auto &position : positions) position.z = static_cast<float>(position.z);
        std::ranges::sort(order, [&](std::uint16_t a, std::uint16_t b) {
            const auto depth = [&](std::uint16_t triangle) {
                const auto &c = sheet_triangle(triangle);
                return (positions[c[0]].z + positions[c[1]].z + positions[c[2]].z) / 3.0;
            };
            const double left = depth(a), right = depth(b);
            return left != right ? left < right : a < b;
        });
    }
    for (const std::size_t triangle : order) {
        const auto &corners = sheet_triangle(triangle);
        for (std::size_t c = 0; c < corners.size(); ++c) {
            const std::size_t id = corners[c];
            const float shade = std::clamp(frame.shade[triangle][c], -1.F, 1.F);
            const int q = static_cast<int>(std::lround((shade + 1.F) * 1023.5F));
            pose.vertices.push_back(static_cast<float>(frame.position[id].x));
            pose.vertices.push_back(static_cast<float>(frame.position[id].y));
            pose.vertices.push_back(static_cast<float>(id + (4096 * static_cast<std::size_t>(q))));
        }
    }
    const double min_x = width * (0.5 + frame.min_position.x);
    const double min_y = height * (0.5 + frame.min_position.y);
    const double max_x = width * (0.5 + frame.max_position.x);
    const double max_y = height * (0.5 + frame.max_position.y);
    pose.bounds = {min_x - 4, min_y - 4, std::max(1.0, max_x - min_x) + 8,
        std::max(1.0, max_y - min_y) + 8};
    pose.alpha = static_cast<float>(native.opacity());
    pose.lit = params.shading > 0 ? 1.F : 0.F;
    return pose;
}

float float_at(const probe::Upload &upload, std::size_t index) {
    float value = 0;
    std::memcpy(&value, upload.bytes.data() + (index * sizeof(float)), sizeof(float));
    return value;
}

const probe::Upload &upload_of(std::size_t bytes) {
    for (const auto &upload : probe::uploads) {
        if (upload.bytes.size() == bytes) return upload;
    }
    throw std::runtime_error("expected a " + std::to_string(bytes) + "-byte output upload");
}

struct Errors {
    float position = 0, alpha = 0;
    double bounds = 0;
    int shade_steps = 0;
};

// V3 uses indexed two-sided normals rather than the old duplicated shade stream.
// Reconstruct the same projected corner order, vertex IDs, lighting and bounds.
void compare_pose(const NativePose &expected, const std::array<double, 4> &bounds,
    std::uint64_t tick, Errors &errors) {
    const auto &vertices = upload_of(VERTEX_BYTES);
    const auto &indices = upload_of(INDEX_BYTES);
    const auto &material = upload_of(MATERIAL_BYTES);
    const std::string where = "tick " + std::to_string(tick);
    const float shading = float_at(material, 1), shine = float_at(material, 2);
    const float light_length = std::sqrt(.35F * .35F + .55F * .55F + .76F * .76F);
    const float lx = -.35F / light_length, ly = -.55F / light_length, lz = .76F / light_length;
    const float depth = std::sqrt(static_cast<float>(expected.width * expected.height));
    for (std::size_t corner = 0; corner < SHEET_TRIANGLES * 3; ++corner) {
        std::uint16_t id = 0;
        std::memcpy(&id, indices.bytes.data() + corner * sizeof(id), sizeof(id));
        const int wanted = static_cast<int>(std::lround(expected.vertices[corner * 3 + 2]));
        require(id % SHEET_GRID_VERTICES == static_cast<unsigned>(wanted & 4095),
            where + " indexed vertex order mismatch at corner " + std::to_string(corner));
        for (std::size_t axis = 0; axis < 2; ++axis) {
            const float actual = float_at(vertices, id * 5 + axis);
            const float error = std::abs(actual - expected.vertices[corner * 3 + axis]);
            errors.position = std::max(errors.position, error);
            require(std::isfinite(actual) && error <= POSITION_TOLERANCE, where + " position mismatch");
        }
        const float nx = float_at(vertices, id * 5 + 2) * static_cast<float>(expected.height) * depth;
        const float ny = float_at(vertices, id * 5 + 3) * static_cast<float>(expected.width) * depth;
        const float nz = float_at(vertices, id * 5 + 4) * static_cast<float>(expected.width * expected.height);
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        float shade = 0;
        if (length >= 1e-12F && shading > 0) {
            const float diff = (nx * lx + ny * ly + nz * lz) / length - lz;
            shade = std::clamp((diff >= 0 ? diff / (1 - lz) : diff / (1 + lz)) * 1.8F * shading, -1.F, 1.F);
            if (shade > 0) shade *= shine;
        }
        const int got = static_cast<int>(std::lround((shade + 1.F) * 1023.5F));
        const int steps = std::abs(got - (wanted >> 12));
        errors.shade_steps = std::max(errors.shade_steps, steps);
        require(steps <= 1, where + " shade mismatch at corner " + std::to_string(corner));
    }
    errors.alpha = std::max(errors.alpha, std::abs(float_at(material, 0) - expected.alpha));
    require(errors.alpha <= ALPHA_TOLERANCE, where + " opacity mismatch");
    require((shading > 0 ? 1.F : 0.F) == expected.lit, where + " lit flag mismatch");
    const std::array<double, 4> pixel_bounds{
        expected.width * (.5 + bounds[0]) - 4, expected.height * (.5 + bounds[1]) - 4,
        std::max(1.0, expected.width * bounds[2]) + 8, std::max(1.0, expected.height * bounds[3]) + 8};
    for (std::size_t i = 0; i < 4; ++i)
        errors.bounds = std::max(errors.bounds, std::abs(pixel_bounds[i] - expected.bounds[i]));
    require(errors.bounds <= BOUNDS_TOLERANCE, where + " bounds mismatch");
}
struct RenderErrors {
    int max_channel_error = 0;
    std::size_t max_edge_pixels = 0;
    unsigned visible_frames = 0;
};

void compare_rgba(const std::vector<std::uint8_t> &native,
    const std::vector<std::uint8_t> &package, std::uint64_t tick, bool shaded, RenderErrors &errors) {
    require(native.size() == RGBA_BYTES && package.size() == RGBA_BYTES,
        "RGBA capture has the wrong size");
    const std::string where = "tick " + std::to_string(tick) +
                              (shaded ? " shaded" : " unshaded");
    std::size_t edge_pixels = 0;
    std::size_t native_only = 0, package_only = 0, first_edge = 0;
    bool native_visible = false;
    for (std::size_t pixel = 0; pixel < RGBA_BYTES / 4; ++pixel) {
        const std::size_t offset = pixel * 4;
        native_visible = native_visible || native[offset + 3] != 0;
        // At a fading edge, 0 versus 1 or 2 alpha units is a channel-rounding
        // difference, not evidence that a triangle is geometrically missing.
        // Keep the existing channel tolerance for those samples and the
        // existing coverage tolerance for perceptible coverage differences.
        if ((native[offset + 3] == 0) != (package[offset + 3] == 0) &&
            std::max(native[offset + 3], package[offset + 3]) > RGBA_CHANNEL_TOLERANCE) {
            if (!edge_pixels) first_edge = pixel;
            if (native[offset + 3]) ++native_only;
            else ++package_only;
            ++edge_pixels;
            continue;
        }
        for (std::size_t channel = 0; channel < 4; ++channel) {
            const int difference = std::abs(static_cast<int>(native[offset + channel]) -
                                            static_cast<int>(package[offset + channel]));
            errors.max_channel_error = std::max(errors.max_channel_error, difference);
            require(difference <= RGBA_CHANNEL_TOLERANCE,
                where + " RGBA mismatch at pixel (" + std::to_string(pixel % WIDTH) + "," +
                    std::to_string(pixel / WIDTH) + ") channel " + std::to_string(channel) +
                    ": package=" + std::to_string(package[offset + channel]) +
                    " native=" + std::to_string(native[offset + channel]));
        }
    }
    if (native_visible) ++errors.visible_frames;
    errors.max_edge_pixels = std::max(errors.max_edge_pixels, edge_pixels);
    require(edge_pixels <= EDGE_COVERAGE_TOLERANCE,
        where + " coverage-edge mismatch: " + std::to_string(edge_pixels) + " pixels (native-only=" +
        std::to_string(native_only) + ", package-only=" + std::to_string(package_only) +
        ", first pixel=(" + std::to_string(first_edge % WIDTH) + "," + std::to_string(first_edge / WIDTH) +
        "), alpha native=" + std::to_string(native[first_edge * 4 + 3]) +
        ", package=" + std::to_string(package[first_edge * 4 + 3]) + ")");
}

void run(const char *manifest, bool require_es30, bool shading_enabled, float scale) {
    gl_harness::CContext context(WIDTH, HEIGHT);
    if (!context.valid()) throw std::runtime_error("SKIP: no GLES context");
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (require_es30 && (major != 3 || minor != 0)) throw std::runtime_error("SKIP: requires GLES 3.0");

    auto loaded = s::load_package(manifest);
    require(static_cast<bool>(loaded), loaded ? "" : loaded.error());
    auto defaults = s::parameter_values(*loaded);
    require(static_cast<bool>(defaults), defaults ? "" : defaults.error());
    const auto shade_parameter =
        std::ranges::find(loaded->parameters, std::string_view("shading"), &s::Parameter::name);
    require(shade_parameter != loaded->parameters.end(), "missing Cloth parameter shading");
    if (!shading_enabled) {
        defaults->at(static_cast<std::size_t>(shade_parameter - loaded->parameters.begin())).numbers[0] = 0;
    }
    const auto parameter = [&](std::string_view name) {
        const auto it = std::ranges::find(loaded->parameters, name, &s::Parameter::name);
        require(it != loaded->parameters.end(), "missing Cloth parameter " + std::string(name));
        return defaults->at(static_cast<std::size_t>(it - loaded->parameters.begin())).numbers[0];
    };
    const ClothMovementParams params{.strength = parameter("strength"),
        .flutter = parameter("flutter"),
        .shading = parameter("shading"),
        .variation = parameter("variation"),
        .shine = parameter("shine"),
        .springiness = parameter("springiness"),
        .gravity = parameter("gravity")};
    require((parameter("shading") > 0) == shading_enabled,
        "Cloth shading mode did not match the requested replay");

    s::Program program;
    std::string error;
    const bool program_ready = program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress);
    require(program_ready, "package initialize: " + error);
    s::Instance instance;
    const bool instance_ready = instance.initialize(program, WIDTH, HEIGHT, error);
    require(instance_ready, "instance initialize: " + error);
    Targets targets;
    NativeSheetRenderer native_renderer;
    const auto source = targets.src();
    const auto target = targets.dst();
    auto pool = s::make_window_worker_pool();
    require(static_cast<bool>(pool), "cannot create the worker pool");

    ClothPhysics physics;
    ClothFlutter native;
    Box capture = REST;
    if (scale != 1) { capture.x += .25; capture.y += .5; }
    unsigned native_complete = 0, package_complete = 0, compared = 0;
    std::vector<NativePose> native_poses(MAX_TICKS + 1);
    std::vector<SheetFrame> native_frames(MAX_TICKS + 1);
    std::vector<std::uint8_t> native_pixels(RGBA_BYTES), package_pixels(RGBA_BYTES);
    Errors errors;
    RenderErrors render_errors;

    for (std::uint64_t tick = 1; tick <= MAX_TICKS; ++tick) {
        const bool moved = tick <= HELD_TICKS;
        const Box previous = capture;
        if (moved) {
            const double direction = tick < REVERSE_TICK ? 1 : -1;
            capture.x += 8 * direction;
            capture.y += 3 * direction;
        }
        // ClothLiveStyle::advance: the first translated sample begins from the previous
        // capture, then every sample updates the target before the frame advances.
        if (tick == 1) {
            native.begin_movement(params, SEED, previous);
            require(native.moving(), "native Cloth movement did not begin");
        }
        if (moved) native.update_movement(capture, DT);
        const bool active = native.advance(DT);
        if (tick <= LAST_AWAITED_TICK) {
            require(native.wait_for_snapshots(static_cast<int>((tick * 2) + 2), 10.0),
                "native solver did not publish the expected snapshots");
        }
        if (active) native_poses[tick] = native_pose(native, params, native_frames[tick]);
        else if (!native_complete) native_complete = static_cast<unsigned>(tick);

        auto wire = observation(tick, capture, previous, moved);
        wire.scale = scale;
        HyprimateWindowStepResultV1 result{};
        const bool observed = instance.observe_window(wire, *defaults, result, error);
        require(observed, "worker observe: " + error);
        require(result.status == HYPRIMATE_WINDOW_DRAW, "unexpected step status at tick " + std::to_string(tick));

        wire.phase = HYPRIMATE_WINDOW_PROJECT;
        wire.delta_s = 0;
        s::Frame frame{};
        frame.tick = tick;
        frame.seed = SEED;
        frame.event = s::Event::Move;
        frame.elapsed = static_cast<float>(wire.event_elapsed_s);
        frame.delta = static_cast<float>(DT);
        frame.width = WIDTH;
        frame.height = HEIGHT;
        frame.duration = 0;
        frame.scale = scale;
        frame.geometry = {static_cast<float>(capture.x), static_cast<float>(capture.y),
            static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
        frame.previous_geometry = {static_cast<float>(previous.x), static_cast<float>(previous.y),
            static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
        frame.held = moved;
        const auto status = instance.project_worker_window(wire, frame, error);
        require(status != s::WindowProjectStatus::Error, "worker project: " + error);
        if (status == s::WindowProjectStatus::Complete) {
            package_complete = static_cast<unsigned>(tick);
            break;
        }
        const bool authorized = instance.authorize_worker_window(tick, *pool, error);
        require(authorized, "worker authorization: " + error);
        // Let the lane publish this fixed-time step before submitting the next one. This
        // replay checks pose parity, not whether the lane meets a presentation deadline.
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        if (status != s::WindowProjectStatus::Staged) continue;
        const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
        require(staged && staged->tick == tick, "pose tick mismatch before owner draw");
        const std::uint64_t worker_tick = staged->frame.tick;
        require(worker_tick > 0 && worker_tick <= tick && native_poses[worker_tick].vertices.size() > 0,
            "worker receipt frame has no native counterpart");
        std::array<double, 4> bounds{};
        std::copy(std::begin(staged->pose.bounds), std::end(staged->pose.bounds), bounds.begin());

        probe::uploads.clear();
        probe::capture = true;
        const bool drew = instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error);
        probe::capture = false;
        require(drew, "owner render: " + error);
        compare_pose(native_poses[worker_tick], bounds, worker_tick, errors);

        probe::uploads.clear();
        probe::capture = true;
        const bool redrew = instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error);
        probe::capture = false;
        require(redrew && probe::uploads.empty(), "same-tick redraw uploaded or failed: " + error);
        probe::capture = true;
        const bool replayed = instance.render_window(source, target, s::WindowDrawMode::Replay, tick, error);
        probe::capture = false;
        require(!replayed && probe::uploads.empty(), "normalized worker accepted read-only replay");

        read_rgba(targets.framebuffer, package_pixels);
        const NativePose &native_pose_for_tick = native_poses[worker_tick];
        native_renderer.render(native_frames[worker_tick],
            native_pose_for_tick.alpha,
            native_pose_for_tick.lit != 0,
            targets);
        read_rgba(targets.native_output_framebuffer, native_pixels);
        compare_rgba(native_pixels, package_pixels, worker_tick, native_pose_for_tick.lit != 0,
            render_errors);
        ++compared;
    }

    require(native_complete > HELD_TICKS, "native movement did not settle");
    require(package_complete != 0 && package_complete >= native_complete &&
                package_complete <= native_complete + 3,
        "package completed at tick " + std::to_string(package_complete) + ", native at " +
            std::to_string(native_complete));
    require(render_errors.visible_frames > 0, "native pixel reference produced no visible pixels");
    require(compared > HELD_TICKS, "too few poses compared");
    std::printf("scale=%.2f shading=%s poses=%u native_complete=%u package_complete=%u "
                "max_position_error=%.3g max_shade_step_error=%d max_bounds_error=%.3g "
                "max_alpha_error=%.3g max_rgba_error=%d max_edge_pixels=%zu\n",
        static_cast<double>(scale), shading_enabled ? "enabled" : "disabled", compared, native_complete, package_complete,
        static_cast<double>(errors.position), errors.shade_steps, errors.bounds,
        static_cast<double>(errors.alpha), render_errors.max_channel_error,
        render_errors.max_edge_pixels);
}
}  // namespace

int main(int argc, char **argv) try {
    const bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if (argc != 2 && !es30) {
        std::fprintf(stderr, "usage: %s effect.json [--require-es30]\n", argv[0]);
        return 2;
    }
    // Normalized v3 workers are scale-1 only (worker_key_ok rejects any other
    // scale, and the live host gates on accepted_worker_scale == 1), so the
    // former scaled runs could never be observed; fractional capture offsets
    // are covered by the Resize replay's fractional extents at scale 1.
    run(argv[1], es30, true, 1);
    run(argv[1], es30, false, 1);
    return 0;
} catch (const std::exception &e) {
    if (std::string_view(e.what()).starts_with("SKIP:")) {
        std::fprintf(stderr, "%s\n", e.what());
        return 77;
    }
    std::fprintf(stderr, "Cloth package replay: %s\n", e.what());
    return 1;
}
