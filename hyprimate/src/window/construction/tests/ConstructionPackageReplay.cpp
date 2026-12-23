#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <png.h>

#include "construction_atlas_generated.hpp"
#include "GlHarness.hpp"
#include "gl/GlProgram.hpp"
#include "gl/RawGlState.hpp"
#include "shader/GlesRuntime.hpp"
#include "window/WindowAnimationFacts.hpp"
#include "window/construction/ConstructionMaterial.hpp"
#include "window/construction/ConstructionShaders.hpp"
#include "window/construction/ConstructionMotionSite.hpp"
#include "window/construction/ConstructionCloseSite.hpp"
#include "window/construction/ConstructionPublication.hpp"
#include "window/construction/ConstructionSite.hpp"
#include "../../../../examples/shaders/hyprimate_window_v1.h"

namespace {
namespace s = hyprimate::shader;
using namespace hyprimate;
constexpr unsigned W = 440, H = 300, OUT_W = 1024, OUT_H = 768;
constexpr double DT = 1.0 / 64.0, DURATION = 1.5;
constexpr std::uint64_t SEED = 0x0fedcba987654321ULL;
constexpr Box BODY{300, 210, W, H}, SCREEN{0, 0, 1280, 960};

void require(bool value, const std::string &message) { if (!value) throw std::runtime_error(message); }
void put(double (&v)[4], Box b) { v[0] = b.x; v[1] = b.y; v[2] = b.w; v[3] = b.h; }
HyprimateWindowObservationV1 observation(unsigned tick) {
    HyprimateWindowObservationV1 o{};
    o.tick = tick; o.acquisition_seed = 7; o.event_seed = SEED;
    o.event = HYPRIMATE_OPEN; o.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    o.phase = HYPRIMATE_WINDOW_OBSERVE;
    o.flags = HYPRIMATE_WINDOW_OPEN_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
    if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
    o.delta_s = DT; o.event_elapsed_s = tick * DT; o.requested_duration_s = DURATION; o.scale = 1;
    put(o.body, BODY); put(o.capture, BODY); put(o.goal_body, BODY); put(o.rest_capture, BODY);
    put(o.screen, SCREEN); put(o.work_area, SCREEN);
    return o;
}
bool identity(const ConstructionBatch &batch) {
    if (batch.count != 1) return false;
    const auto &q = batch.quads[0];
    return q.surface == ConstructionSurface::Client && q.origin == std::array{0.f, 0.f, 0.f} &&
        q.u == std::array{float(W), 0.f, 0.f} && q.v == std::array{0.f, float(H), 0.f} &&
        q.uv == std::array{0.f, 0.f, float(W), float(H)} &&
        q.tint == std::array<unsigned char, 4>{255, 255, 255, 255};
}
struct Shadow { void forget_framebuffer(GLuint) const {} void sync(const gl::SRawGlShadowState &) const {} };
struct Images {
    std::array<GLuint, 3> texture{};
    std::array<GLuint, 2> framebuffer{};
    explicit Images(unsigned width = W, unsigned height = H) {
        glGenTextures(3, texture.data());
        for (unsigned i = 0; i < texture.size(); ++i) {
            glBindTexture(GL_TEXTURE_2D, texture[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, i == 0 ? width : OUT_W, i == 0 ? height : OUT_H);
        }
        std::vector<std::uint8_t> pixels(width * height * 4);
        for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
            const unsigned a = (x < 50 && y < 40) ? 0 : 80 + (x * 7 + y * 13) % 176;
            const auto i = (y * width + x) * 4;
            pixels[i] = ((x * 3 + 31) % 256) * a / 255;
            pixels[i+1] = ((y * 5 + 47) % 256) * a / 255;
            pixels[i+2] = ((x + y * 3 + 11) % 256) * a / 255;
            pixels[i+3] = a;
        }
        glBindTexture(GL_TEXTURE_2D, texture[0]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glGenFramebuffers(2, framebuffer.data());
        for (unsigned i = 0; i < framebuffer.size(); ++i) {
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture[i+1], 0);
            require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "incomplete replay target");
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    ~Images() { glDeleteFramebuffers(2, framebuffer.data()); glDeleteTextures(3, texture.data()); }
    std::vector<std::uint8_t> read(unsigned index) const {
        std::vector<std::uint8_t> result(OUT_W * OUT_H * 4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer[index]);
        glReadPixels(0, 0, OUT_W, OUT_H, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        return result;
    }
};
void compare_pixels(const Images &images, unsigned tick, bool require_visible = true) {
    const auto native = images.read(0), candidate = images.read(1);
    std::uint64_t total = 0, large = 0, visible = 0;
    for (std::size_t i = 0; i < native.size(); ++i) {
        const unsigned difference = std::abs(int(native[i]) - int(candidate[i]));
        total += difference;
        large += difference > 16;
        if (i % 4 == 3 && native[i] != 0) ++visible;
    }
    require(!require_visible || visible > 100, "native material fixture is unexpectedly empty");
    require(double(total) / native.size() < 0.2 && large < native.size() / 1000,
        "native/package material mismatch at tick " + std::to_string(tick));
}
void run_fractional_open(const char *path, CConstructionMaterial &material, Shadow &shadow,
    double scale, bool body_outside = false) {
    auto package = s::load_package(path);
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    const unsigned width = unsigned(W * scale), height = unsigned(H * scale);
    Images images(width, height);
    s::Instance instance;
    require(instance.initialize(program, width, height, error), error);
    Box body = BODY;
    if (body_outside) body.x -= 10;
    ConstructionSite native; native.build(body, BODY, SCREEN, SEED, DURATION);
    if (body_outside) {
        require(!native.active(), "native unexpectedly accepted body outside capture");
        auto o = observation(1); o.scale = scale; put(o.goal_body, body);
        HyprimateWindowStepResultV1 result{};
        require(!instance.observe_window(o, *values, result, error), "package accepted an unsupported open site");
        return;
    }
    const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {200, 180, double(width), double(height)}, .body = body, .capture = BODY,
        .image_origin = {200, 180}, .image_size = {double(width), double(height)}, .scale = scale});
    require(bool(view), "fractional native view rejected");
    const s::Source source{images.texture[0], width, height};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {-200.f/width, -180.f/height, float(OUT_W)/width, float(OUT_H)/height},
        .clear_before_render = true};
    bool compared = false;
    for (unsigned tick = 1; tick <= 90; ++tick) {
        auto o = observation(tick); o.scale = scale; put(o.goal_body, body);
        animation::Step step{}; step.elapsed = DT; step.capture = BODY;
        native.step(step);
        const auto expected = !native.active() ? HYPRIMATE_WINDOW_COMPLETE :
            identity(native.batch()) ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
        HyprimateWindowStepResultV1 result{};
        const bool accepted = instance.observe_window(o, *values, result, error);
        require(accepted && result.status == expected,
            "fractional open status mismatch at " + std::to_string(tick) + " expected=" +
                std::to_string(expected) + " actual=" + std::to_string(result.status) + " " + error);
        if (expected == HYPRIMATE_WINDOW_COMPLETE) break;
        if (expected != HYPRIMATE_WINDOW_DRAW || (tick != 32 && tick != 64)) continue;
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Open;
        frame.width = W; frame.height = H; frame.scale = scale; frame.duration = DURATION;
        frame.elapsed = tick * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error), "fractional open project: " + error);
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error), error);
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw(native.batch(), *view, images.texture[0], images.texture[1]), "fractional native draw failed");
        }
        compare_pixels(images, tick);
        compared = true;
    }
    require(compared, "fractional open did not draw");
}

void run_carry(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-crew-carry.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    require(package->window_lifecycle && package->supports(s::Event::Move), "missing transport lifecycle");
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    constexpr auto variant = construction::TransportVariant::CrewCarry;
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    construction::MotionSite native(7, variant);
    const s::Source source{images.texture[0], W, H};
    Box previous = BODY;
    std::vector<std::uint8_t> previous_pixels;
    std::uint64_t previous_tick = 0;
    bool saw_native = false, saw_draw = false, saw_crew = false, saw_lift = false;
    bool saw_settled_source = false, completed = false;
    for (unsigned tick = 1; tick <= 180; ++tick) {
        Box body = BODY;
        body.x += tick <= 30 ? 2 * tick : tick <= 45 ? 60 - 2 * (tick - 30) : 30;
        auto o = observation(tick);
        o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        if (tick <= 75) o.flags |= HYPRIMATE_WINDOW_MOVE_HELD;
        put(o.body, body); put(o.capture, body);
        animation::Step step{};
        step.elapsed = DT; step.body = body; step.capture = body;
        step.screen = SCREEN; step.work_area = SCREEN;
        step.movement_enabled = true; step.held = tick <= 75;
        if (body.x != previous.x) {
            o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                HYPRIMATE_WINDOW_CAPTURE_CHANGED;
            o.sample_s = DT;
            put(o.motion_from_body, previous); put(o.motion_from_capture, previous);
            put(o.motion_body, body); put(o.motion_capture, body);
            step.motion = animation::Motion{.from_body = previous, .from_capture = previous,
                .body = body, .capture = body, .translated = true, .capture_changed = true,
                .sample_seconds = DT};
        }
        const auto frame = native.advance(step);
        require(!frame.interrupted, "native carry interrupted");
        const auto expected = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
            frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "carry observe: " + error);
        require(result.status == expected && result.action == HYPRIMATE_WINDOW_ACTION_NONE,
            "carry lifecycle mismatch at " + std::to_string(tick));
        if (expected == HYPRIMATE_WINDOW_COMPLETE) { completed = true; break; }
        if (expected == HYPRIMATE_WINDOW_NATIVE) { saw_native = true; previous = body; continue; }
        saw_draw = true;
        const auto &batch = native.batch();
        for (std::size_t i = 0; i < batch.count; ++i) {
            const auto &q = batch.quads[i];
            saw_crew |= q.surface == ConstructionSurface::Atlas;
            saw_lift |= q.surface == ConstructionSurface::Client &&
                (q.origin[0] != 0 || q.origin[1] != 0 || q.u[1] != 0 || q.v[0] != 0);
            if (tick > 75 && q.surface == ConstructionSurface::Client &&
                q.origin == std::array{0.f, 0.f, 0.f} && q.u == std::array{float(W), 0.f, 0.f} &&
                q.v == std::array{0.f, float(H), 0.f} && q.uv == std::array{0.f, 0.f, float(W), float(H)})
                saw_settled_source = true;
        }
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame project{}; project.tick = tick; project.event = s::Event::Move;
        project.width = W; project.height = H; project.scale = 1; project.duration = DURATION;
        project.elapsed = tick * DT; project.delta = DT;
        require(instance.project_window(o, project, error), "carry project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose && pose->tick == tick, "missing carry staged pose");
        const std::array expected_bounds{frame.bounds.x, frame.bounds.y, frame.bounds.w, frame.bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - expected_bounds[i]) < .002, "carry bounds mismatch");
        const float x = 200 + static_cast<float>(body.x - BODY.x);
        const float y = 180 + static_cast<float>(body.y - BODY.y);
        const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
            .width = OUT_W, .height = OUT_H,
            .domain = {-x/W, -y/H, float(OUT_W)/W, float(OUT_H)/H}, .clear_before_render = true};
        if (previous_tick && body.x == previous.x) {
            const auto uploads = instance.statistics().upload_bytes;
            require(instance.render_window(source, target, s::WindowDrawMode::Replay, previous_tick, error),
                "carry replay failed: " + error);
            const auto committed = instance.window_pose(s::WindowPoseSelection::Committed);
            const auto staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(instance.statistics().upload_bytes == uploads && committed && committed->tick == previous_tick &&
                staged && staged->tick == tick && images.read(1) == previous_pixels,
                "carry replay advanced or overwrote a pose");
        }
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "carry render: " + error);
        previous_pixels = images.read(1); previous_tick = tick;
        if (tick == 20 || tick == 32 || tick == 48 || tick == 64 || tick == 80 || tick == 96) {
            const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                .source = {x, y, W, H}, .body = body, .capture = body,
                .image_origin = {x, y}, .image_size = {W, H}, .scale = 1});
            require(bool(view), "carry native material view rejected");
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw(batch, *view, images.texture[0], images.texture[1]), "carry native draw failed");
            }
            compare_pixels(images, tick);
            {
                auto mask_target = target;
                mask_target.blur_mask = true;
                require(instance.render_window(source, mask_target, s::WindowDrawMode::Replay, tick, error),
                    "transport matte replay: " + error);
                const auto mask = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                    .source = {x, y, W, H}, .body = body, .capture = body,
                    .image_origin = {x, y}, .image_size = {W, H}, .scale = 1,
                    .mask_mode = ConstructionMaskMode::Image});
                require(bool(mask), "transport native matte view rejected");
                {
                    gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                        .framebuffer = images.framebuffer[0]}, shadow);
                    require(material.draw(batch, *mask, images.texture[0], images.texture[1]),
                        "transport native matte draw failed");
                }
                compare_pixels(images, tick, false);
            }
        }
        previous = body;
    }
    require(saw_native && saw_draw && saw_crew && saw_lift && saw_settled_source && completed,
        "carry fixture missed pickup, lifted or settled source, art or completion");
    for (unsigned invalid = 0; invalid < 7; ++invalid) {
        s::Instance denied; require(denied.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_MOVE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
            HYPRIMATE_WINDOW_CAPTURE_CHANGED;
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box moved = BODY; moved.x += 2;
        put(o.body, moved); put(o.capture, moved); put(o.motion_body, moved); put(o.motion_capture, moved);
        if (invalid == 0) {
            // No-sample wire shape: flags clear and motion boxes zeroed.
            o.motion_flags = 0;
            put(o.motion_from_body, Box{}); put(o.motion_from_capture, Box{});
            put(o.motion_body, Box{}); put(o.motion_capture, Box{});
        }
        if (invalid == 1) o.motion_flags &= ~HYPRIMATE_WINDOW_TRANSLATED;
        if (invalid == 2) o.motion_flags |= HYPRIMATE_WINDOW_WORKSPACE_SHIFTED;
        if (invalid == 3) o.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
        if (invalid == 4) o.flags &= ~HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (invalid == 5) o.scale = 0;
        if (invalid == 6) o.motion_from_capture[2] = 0;
        HyprimateWindowStepResultV1 result{};
        if (invalid == 0) {
            // A held entry with no motion sample yet defers natively and
            // stays pending; it must not fault the instance (the grab may
            // simply not have moved yet). Malformed samples still reject.
            require(denied.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "stationary held carry entry faulted: " + error);
        } else {
            require(!denied.observe_window(o, *values, result, error), "unsupported carry accepted");
        }
    }
    {
        // Held-stationary regression: a physical grab presses the button
        // before the pointer moves, so entry arrives with no motion
        // sample. The same instance must defer natively while stationary
        // (not fault), then play the transport identically to a moving
        // entry once the first admitted sample arrives.
        s::Instance held; require(held.initialize(program, W, H, error), error);
        HyprimateWindowStepResultV1 result{};
        for (unsigned tick = 1; tick <= 3; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                HYPRIMATE_WINDOW_MOVE_HELD | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
            require(held.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "stationary held carry did not defer natively: " + error);
        }
        construction::MotionSite reference(7, variant);
        Box previous = BODY;
        bool saw_draw = false, finished = false;
        for (unsigned tick = 4; tick <= 183; ++tick) {
            const unsigned k = tick - 3;
            Box body = BODY;
            body.x += k <= 30 ? 2 * int(k) : k <= 45 ? int(60 - 2 * (k - 30)) : 30;
            auto o = observation(tick); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                (k <= 75 ? HYPRIMATE_WINDOW_MOVE_HELD : 0);
            put(o.body, body); put(o.capture, body);
            animation::Step step{};
            step.elapsed = DT; step.body = body; step.capture = body;
            step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true;
            step.held = k <= 75;
            if (body.x != previous.x) {
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                    HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                o.sample_s = DT;
                put(o.motion_from_body, previous); put(o.motion_from_capture, previous);
                put(o.motion_body, body); put(o.motion_capture, body);
                step.motion = animation::Motion{.from_body = previous, .from_capture = previous,
                    .body = body, .capture = body, .translated = true, .capture_changed = true,
                    .sample_seconds = DT};
            }
            const auto frame = reference.advance(step);
            require(!frame.interrupted && held.observe_window(o, *values, result, error),
                "held-stationary carry failed after deferral: " + error);
            const auto expected = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
                frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
            require(result.status == expected, "held-stationary carry lifecycle mismatch");
            saw_draw |= expected == HYPRIMATE_WINDOW_DRAW;
            previous = body;
            if (!frame.running) { finished = true; break; }
        }
        require(saw_draw && finished, "held-stationary carry missed draw or completion");
    }
    {
        // Held grab released without movement: the pending deferral must
        // complete, not wait forever. A sample-less entry that was never
        // held completes immediately.
        s::Instance released; require(released.initialize(program, W, H, error), error);
        HyprimateWindowStepResultV1 result{};
        for (unsigned tick = 1; tick <= 3; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                HYPRIMATE_WINDOW_MOVE_HELD | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
            require(released.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "held-stationary carry did not defer natively: " + error);
        }
        {
            auto o = observation(4); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            require(released.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_COMPLETE,
                "released stationary carry did not complete: " + error);
        }
        s::Instance unheld; require(unheld.initialize(program, W, H, error), error);
        {
            auto o = observation(1); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
                HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            require(unheld.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_COMPLETE,
                "unheld sample-less carry entry did not complete: " + error);
        }
    }
    {
        s::Instance programmatic; require(programmatic.initialize(program, W, H, error), error);
        construction::MotionSite reference(7, variant);
        Box moved = BODY; moved.x += 24;
        HyprimateWindowStepResultV1 result{};
        bool finished = false;
        for (unsigned tick = 1; tick <= 180; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            put(o.body, moved); put(o.capture, moved);
            animation::Step step{}; step.elapsed = DT; step.body = moved; step.capture = moved;
            step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true;
            if (tick == 1) {
                o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                    HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                o.sample_s = DT;
                put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
                put(o.motion_body, moved); put(o.motion_capture, moved);
                step.motion = animation::Motion{.from_body = BODY, .from_capture = BODY,
                    .body = moved, .capture = moved, .translated = true, .capture_changed = true,
                    .sample_seconds = DT};
            }
            const auto frame = reference.advance(step);
            require(!frame.interrupted && programmatic.observe_window(o, *values, result, error),
                "programmatic carry failed: " + error);
            const auto expected = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
                frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
            require(result.status == expected && result.action == HYPRIMATE_WINDOW_ACTION_NONE,
                "programmatic carry lifecycle mismatch");
            if (!frame.running) { finished = true; break; }
        }
        require(finished, "programmatic carry did not settle");
    }
    {
        s::Instance changed; require(changed.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
            HYPRIMATE_WINDOW_CAPTURE_CHANGED;
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box moved = BODY; moved.x += 2;
        put(o.body, moved); put(o.capture, moved); put(o.motion_body, moved); put(o.motion_capture, moved);
        HyprimateWindowStepResultV1 result{};
        require(changed.observe_window(o, *values, result, error), "carry acquisition failed: " + error);
        o.tick = 2; o.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY; o.motion_flags = 0;
        o.capture[2] += 1;
        require(!changed.observe_window(o, *values, result, error), "changed carry capture accepted");
    }
}
void run_resize(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow,
    construction::TransportVariant variant = construction::TransportVariant::CrewCarry) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-resize.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    require(package->window_lifecycle && package->supports(s::Event::Resize) &&
        !package->supports(s::Event::Move), "missing resize lifecycle");
    auto values = s::parameter_values(*package,
        variant == construction::TransportVariant::Crane ? R"({"transport":2})" :
        variant == construction::TransportVariant::PieceByPiece ? R"({"transport":3})" : "{}");
    require(bool(values), values ? "" : values.error());
    auto hidden_values = s::parameter_values(*package, R"({"worker_size":0})");
    require(bool(hidden_values), hidden_values ? "" : hidden_values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    construction::MotionSite native(7, variant);
    const auto capture_for = [](Box b) { return Box{b.x - 6, b.y - 10, b.w + 12, b.h + 18}; };
    Box previous = BODY;
    std::vector<std::uint8_t> previous_pixels;
    std::uint64_t previous_tick = 0;
    bool saw_native = false, saw_draw = false, saw_crew = false, completed = false, replayed = false;
    bool grew = false, shrank = false, reversed = false;
    for (unsigned tick = 1; tick <= 220; ++tick) {
        const int d = tick <= 20 ? int(2 * tick) : tick <= 50 ? 40 - int(2 * (tick - 20)) :
            tick <= 60 ? -20 + int(2 * (tick - 50)) : 0;
        Box body{BODY.x - d, BODY.y, BODY.w + d, BODY.h + d / 2};
        const Box capture = capture_for(body), old_capture = capture_for(previous);
        const bool changed = body.x != previous.x || body.w != previous.w || body.h != previous.h;
        grew |= body.w > previous.w;
        shrank |= body.w < previous.w;
        reversed |= tick > 50 && body.w > previous.w;
        auto o = observation(tick);
        o.event = HYPRIMATE_RESIZE;
        o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        if (tick <= 75) o.flags |= HYPRIMATE_WINDOW_RESIZE_HELD;
        put(o.body, body); put(o.capture, capture);
        animation::Step step{};
        step.elapsed = DT; step.body = body; step.capture = capture;
        step.screen = SCREEN; step.work_area = SCREEN;
        step.movement_enabled = true; step.resize_held = tick <= 75;
        if (changed) {
            o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                HYPRIMATE_WINDOW_RESIZED | HYPRIMATE_WINDOW_CAPTURE_CHANGED;
            o.sample_s = DT;
            put(o.motion_from_body, previous); put(o.motion_from_capture, old_capture);
            put(o.motion_body, body); put(o.motion_capture, capture);
            step.motion = animation::Motion{.from_body = previous, .from_capture = old_capture,
                .body = body, .capture = capture, .translated = true, .resized = true,
                .capture_changed = true, .sample_seconds = DT};
        }
        const auto frame = native.advance(step);
        require(!frame.interrupted, "native resize interrupted");
        const auto expected = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
            frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "resize observe: " + error);
        require(result.status == expected && result.action == HYPRIMATE_WINDOW_ACTION_NONE,
            "resize lifecycle mismatch at " + std::to_string(tick));
        if (expected == HYPRIMATE_WINDOW_COMPLETE) {
            require(!instance.window_pose(s::WindowPoseSelection::Committed), "resize completion retained pose");
            completed = true; break;
        }
        if (expected == HYPRIMATE_WINDOW_NATIVE) {
            saw_native = true; previous = body; previous_tick = 0; continue;
        }
        saw_draw = true;
        const auto &batch = native.batch();
        require(batch.count > 1 && batch.quads[0].surface == ConstructionSurface::Client &&
            batch.quads[0].origin == std::array{0.f, 0.f, 0.f} &&
            batch.quads[0].u == std::array{float(capture.w), 0.f, 0.f} &&
            batch.quads[0].v == std::array{0.f, float(capture.h), 0.f} &&
            batch.quads[0].uv == std::array{0.f, 0.f, float(capture.w), float(capture.h)},
            "resize did not use current capture as intact source");
        for (std::size_t i = 1; i < batch.count; ++i)
            saw_crew |= batch.quads[i].surface == ConstructionSurface::Atlas;
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame project{}; project.tick = tick; project.event = s::Event::Resize;
        project.width = float(capture.w); project.height = float(capture.h);
        project.scale = 1; project.duration = DURATION; project.elapsed = tick * DT; project.delta = DT;
        require(instance.project_window(o, project, error), "resize project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose && pose->tick == tick, "missing resize staged pose");
        const std::array bounds{frame.bounds.x, frame.bounds.y, frame.bounds.w, frame.bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - bounds[i]) < .002, "resize bounds mismatch");

        const unsigned w = unsigned(capture.w), h = unsigned(capture.h);
        std::vector<std::uint8_t> pixels(w * h * 4);
        for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
            const unsigned a = (x < 50 && y < 40) ? 0 : 80 + (x * 7 + y * 13) % 176;
            const auto i = (y * w + x) * 4;
            pixels[i] = ((x * 3 + 31) % 256) * a / 255;
            pixels[i+1] = ((y * 5 + 47) % 256) * a / 255;
            pixels[i+2] = ((x + y * 3 + 11) % 256) * a / 255;
            pixels[i+3] = a;
        }
        GLuint texture = 0; glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const s::Source source{texture, w, h};
        const float x = 200 + float(capture.x - capture_for(BODY).x);
        const float y = 180 + float(capture.y - capture_for(BODY).y);
        const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
            .width = OUT_W, .height = OUT_H,
            .domain = {-x/w, -y/h, float(OUT_W)/w, float(OUT_H)/h}, .clear_before_render = true};
        if (previous_tick && !changed) {
            const auto uploads = instance.statistics().upload_bytes;
            require(instance.render_window(source, target, s::WindowDrawMode::Replay, previous_tick, error),
                "resize replay: " + error);
            const auto committed = instance.window_pose(s::WindowPoseSelection::Committed);
            const auto staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(instance.statistics().upload_bytes == uploads && committed && committed->tick == previous_tick &&
                staged && staged->tick == tick && images.read(1) == previous_pixels,
                "resize replay advanced or overwrote a pose");
            replayed = true;
        }
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "resize render: " + error);
        previous_pixels = images.read(1); previous_tick = tick;
        if (tick % 8 == 0 || tick == 21 || tick == 51) {
            const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                .source = {x, y, double(w), double(h)}, .body = body, .capture = capture,
                .image_origin = {x, y}, .image_size = {double(w), double(h)}, .scale = 1});
            require(bool(view), "resize native material view rejected");
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw(batch, *view, texture, images.texture[1]), "resize native draw failed");
            }
            compare_pixels(images, tick);
            if (tick == 32 || tick == 64) {
                auto matte = target;
                matte.blur_mask = true;
                require(instance.render_window(source, matte, s::WindowDrawMode::Replay, tick, error),
                    "resize matte replay: " + error);
                const auto mask = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                    .source = {x, y, double(w), double(h)}, .body = body, .capture = capture,
                    .image_origin = {x, y}, .image_size = {double(w), double(h)}, .scale = 1,
                    .mask_mode = ConstructionMaskMode::Image});
                require(bool(mask), "resize native matte view rejected");
                {
                    gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                        .framebuffer = images.framebuffer[0]}, shadow);
                    require(material.draw(batch, *mask, texture, images.texture[1]), "resize native matte draw failed");
                }
                compare_pixels(images, tick, false);
            }
        }
        glDeleteTextures(1, &texture);
        previous = body;
    }
    require(grew && shrank && reversed && saw_draw && saw_crew && completed && replayed,
        "resize fixture missed growth, shrink, reversal, art, replay or completion");
    for (unsigned invalid = 0; invalid < 12; ++invalid) {
        s::Instance denied; require(denied.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_RESIZE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_RESIZE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_RESIZED |
            HYPRIMATE_WINDOW_CAPTURE_CHANGED;
        o.sample_s = DT;
        Box body = BODY; body.w += 2;
        put(o.body, body); put(o.capture, capture_for(body));
        put(o.motion_from_body, BODY); put(o.motion_from_capture, capture_for(BODY));
        put(o.motion_body, body); put(o.motion_capture, capture_for(body));
        if (invalid == 0) {
            // No-sample wire shape: flags clear and motion boxes zeroed.
            o.motion_flags = 0;
            put(o.motion_from_body, Box{}); put(o.motion_from_capture, Box{});
            put(o.motion_body, Box{}); put(o.motion_capture, Box{});
        }
        if (invalid == 1) o.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
        if (invalid >= 2 && invalid <= 4) o.previous_event = invalid == 2 ? HYPRIMATE_MOVE :
            invalid == 3 ? HYPRIMATE_OPEN : HYPRIMATE_CLOSE;
        if (invalid == 5) o.flags |= HYPRIMATE_WINDOW_WORKSPACE_MOVING;
        if (invalid == 6) o.motion_flags |= HYPRIMATE_WINDOW_WORKSPACE_SHIFTED;
        if (invalid == 7) o.scale = 0;
        if (invalid == 8) o.capture[0] += .5;
        if (invalid == 9) o.flags &= ~HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
        if (invalid == 10) o.motion_from_capture[0] += .5;
        if (invalid == 11) o.motion_flags &= ~HYPRIMATE_WINDOW_RESIZED;
        HyprimateWindowStepResultV1 result{};
        if (invalid == 0) {
            require(denied.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "stationary held resize entry faulted: " + error);
        } else if (invalid == 6 || invalid == 8 || invalid == 10) {
            // Native accepts a real resize despite a workspace-shift flag,
            // as well as fractional presented/from capture geometry.
            require(denied.observe_window(o, *values, result, error) &&
                (result.status == HYPRIMATE_WINDOW_DRAW || result.status == HYPRIMATE_WINDOW_NATIVE),
                "fractional resize geometry produced no visible output: " + error);
            if (result.status == HYPRIMATE_WINDOW_DRAW) {
                o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
                s::Frame project{};
                project.tick = o.tick; project.event = s::Event::Resize;
                project.width = W; project.height = H; project.scale = 1;
                project.duration = DURATION; project.elapsed = o.tick * DT; project.delta = DT;
                require(denied.project_window(o, project, error),
                    "fractional resize project rejected: " + error);
                const auto pose = denied.window_pose(s::WindowPoseSelection::Staged);
                require(pose && pose->tick == o.tick, "missing fractional resize staged pose");
            }
        } else {
            require(!denied.observe_window(o, *values, result, error), "unsupported resize accepted");
        }
    }
    {
        // Held-stationary regression (resize): a physical edge grab presses
        // before any resize sample exists. Defer natively on the same
        // instance, then match the native lifecycle from the first sample.
        s::Instance held; require(held.initialize(program, W, H, error), error);
        HyprimateWindowStepResultV1 result{};
        const Box rest_capture = capture_for(BODY);
        for (unsigned tick = 1; tick <= 3; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                HYPRIMATE_WINDOW_RESIZE_HELD | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
            put(o.capture, rest_capture);
            require(held.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "stationary held resize did not defer natively: " + error);
        }
        construction::MotionSite reference(7, variant);
        Box previous = BODY;
        bool saw_draw = false, finished = false;
        for (unsigned tick = 4; tick <= 223; ++tick) {
            const unsigned k = tick - 3;
            const int d = k <= 20 ? int(2 * k) : k <= 50 ? int(40 - 2 * (k - 20)) :
                k <= 60 ? int(-20 + 2 * (k - 50)) : 0;
            Box body{BODY.x - d, BODY.y, BODY.w + d, BODY.h + d / 2};
            const Box capture = capture_for(body), old_capture = capture_for(previous);
            const bool changed = body.x != previous.x || body.w != previous.w || body.h != previous.h;
            auto o = observation(tick); o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                (k <= 75 ? HYPRIMATE_WINDOW_RESIZE_HELD : 0);
            put(o.body, body); put(o.capture, capture);
            animation::Step step{};
            step.elapsed = DT; step.body = body; step.capture = capture;
            step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true;
            step.resize_held = k <= 75;
            if (changed) {
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                    HYPRIMATE_WINDOW_RESIZED | HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                o.sample_s = DT;
                put(o.motion_from_body, previous); put(o.motion_from_capture, old_capture);
                put(o.motion_body, body); put(o.motion_capture, capture);
                step.motion = animation::Motion{.from_body = previous, .from_capture = old_capture,
                    .body = body, .capture = capture, .translated = true, .resized = true,
                    .capture_changed = true, .sample_seconds = DT};
            }
            const auto frame = reference.advance(step);
            require(!frame.interrupted && held.observe_window(o, *values, result, error),
                "held-stationary resize failed after deferral: " + error);
            const auto expected = !frame.running ? HYPRIMATE_WINDOW_COMPLETE :
                frame.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
            require(result.status == expected, "held-stationary resize lifecycle mismatch");
            saw_draw |= expected == HYPRIMATE_WINDOW_DRAW;
            previous = body;
            if (!frame.running) { finished = true; break; }
        }
        require(saw_draw && finished, "held-stationary resize missed draw or completion");
    }
    {
        // Edge grab released without a resize sample: pending completes.
        s::Instance released; require(released.initialize(program, W, H, error), error);
        HyprimateWindowStepResultV1 result{};
        const Box release_capture = capture_for(BODY);
        for (unsigned tick = 1; tick <= 3; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                HYPRIMATE_WINDOW_RESIZE_HELD | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
            put(o.capture, release_capture);
            require(released.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_NATIVE,
                "held-stationary resize did not defer natively: " + error);
        }
        {
            auto o = observation(4); o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            put(o.capture, release_capture);
            require(released.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_COMPLETE,
                "released stationary resize did not complete: " + error);
        }
        s::Instance unheld; require(unheld.initialize(program, W, H, error), error);
        {
            auto o = observation(1); o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
                HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
            put(o.capture, release_capture);
            require(unheld.observe_window(o, *values, result, error) &&
                result.status == HYPRIMATE_WINDOW_COMPLETE,
                "unheld sample-less resize entry did not complete: " + error);
        }
    }
    {
        s::Instance hidden; require(hidden.initialize(program, W, H, error), error);
        construction::MotionSite reference(7, construction::TransportVariant::CrewCarry, 0);
        Box body = BODY; body.w += 2;
        auto o = observation(1); o.event = HYPRIMATE_RESIZE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_RESIZE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_RESIZED |
            HYPRIMATE_WINDOW_CAPTURE_CHANGED;
        o.sample_s = DT;
        put(o.body, body); put(o.capture, capture_for(body));
        put(o.motion_from_body, BODY); put(o.motion_from_capture, capture_for(BODY));
        put(o.motion_body, body); put(o.motion_capture, capture_for(body));
        animation::Step step{};
        step.elapsed = DT; step.body = body; step.capture = capture_for(body);
        step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true; step.resize_held = true;
        step.motion = animation::Motion{.from_body = BODY, .from_capture = capture_for(BODY),
            .body = body, .capture = capture_for(body), .resized = true, .capture_changed = true,
            .sample_seconds = DT};
        const auto frame = reference.advance(step);
        HyprimateWindowStepResultV1 result{};
        require(frame.running && frame.native_presentation &&
            hidden.observe_window(o, *hidden_values, result, error) && result.status == HYPRIMATE_WINDOW_NATIVE,
            "hidden resize crew did not hand off to native presentation");
        saw_native = true;
    }
    require(saw_native, "resize fixture missed native presentation");
    {
        s::Instance changed; require(changed.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_RESIZE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_RESIZE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_RESIZED |
            HYPRIMATE_WINDOW_CAPTURE_CHANGED;
        o.sample_s = DT;
        Box body = BODY; body.w += 2;
        put(o.body, body); put(o.capture, capture_for(body));
        put(o.motion_from_body, BODY); put(o.motion_from_capture, capture_for(BODY));
        put(o.motion_body, body); put(o.motion_capture, capture_for(body));
        HyprimateWindowStepResultV1 result{};
        s::Instance bad_project; require(bad_project.initialize(program, W, H, error), error);
        require(bad_project.observe_window(o, *values, result, error), "resize project acquisition failed: " + error);
        auto projected = o; projected.phase = HYPRIMATE_WINDOW_PROJECT; projected.delta_s = 0;
        projected.capture[2] += 1;
        s::Frame bad_frame{}; bad_frame.tick = 1; bad_frame.event = s::Event::Resize;
        bad_frame.width = float(projected.capture[2]); bad_frame.height = float(projected.capture[3]);
        bad_frame.scale = 1; bad_frame.duration = DURATION; bad_frame.delta = DT; bad_frame.elapsed = DT;
        require(!bad_project.project_window(projected, bad_frame, error) &&
            !bad_project.window_pose(s::WindowPoseSelection::Staged), "changed project capture accepted");
        require(changed.observe_window(o, *values, result, error), "resize acquisition failed: " + error);
        o.tick = 2; o.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY; o.motion_flags = 0;
        o.screen[0] += 1;
        require(!changed.observe_window(o, *values, result, error), "changed resize output accepted");
    }
}
void run_close(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-close.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    require(package->window_lifecycle && package->supports(s::Event::Close), "missing close lifecycle");
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    const Box body{BODY.x + 9, BODY.y + 13, W - 18, H - 21};
    construction::CloseSite native;
    require(native.start(body, BODY, std::nullopt, SEED, DURATION), "native close rejected");
    require(native.can_capture({0, 0, W, H}, 1), "native close crop rejected");
    const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {200, 180, W, H}, .body = body, .capture = BODY,
        .image_origin = {200, 180}, .image_size = {W, H}, .scale = 1});
    require(bool(view), "close native view rejected");
    const s::Source source{images.texture[0], W, H};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {-200.f/W, -180.f/H, float(OUT_W)/W, float(OUT_H)/H}, .clear_before_render = true};
    const auto mask_view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {200, 180, W, H}, .body = body, .capture = BODY,
        .image_origin = {200, 180}, .image_size = {W, H}, .scale = 1,
        .mask_mode = ConstructionMaskMode::Body, .mask_rounding = 16, .mask_rounding_power = 2});
    require(bool(mask_view), "close native matte view rejected");
    std::vector<std::uint8_t> shape(W * H * 4, 255);
    constexpr double radius = 16, edge = 3.141592653589793 / 5.34665792551;
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        const double px = x + .5, py = y + .5;
        const bool inside = px >= 9 && px < W - 9 && py >= 13 && py < H - 8;
        double coverage = inside ? 1 : 0;
        const double cx = radius - std::min(px - 9, W - 9 - px);
        const double cy = radius - std::min(py - 13, H - 8 - py);
        if (inside && cx > 0 && cy > 0) {
            const double t = std::clamp((std::hypot(cx, cy) - (radius - edge)) / (2 * edge), 0.0, 1.0);
            coverage = 1 - t * t * (3 - 2 * t);
        }
        const auto value = static_cast<std::uint8_t>(std::lround(255 * coverage));
        for (unsigned c = 0; c < 3; ++c) shape[4 * (y * W + x) + c] = value;
    }
    GLuint shape_texture = 0;
    glGenTextures(1, &shape_texture);
    glBindTexture(GL_TEXTURE_2D, shape_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, shape.data());
    const s::Source shape_source{shape_texture, W, H};
    auto mask_target = target;
    mask_target.blur_mask = true;
    construction::studies::RegionalClose::Frame mesh;
    ConstructionBatch effects, empty;
    std::vector<std::uint8_t> previous_pixels, initial_print;
    std::uint64_t previous_tick = 0;
    bool completed = false, folded = false, visible_fold = false, saw_effects = false, overlapped = false;
    for (unsigned tick = 1; tick <= 110; ++tick) {
        auto o = observation(tick); o.event = HYPRIMATE_CLOSE;
        o.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        put(o.body, body);
        animation::Step step{}; step.elapsed = DT; step.body = body; step.capture = BODY;
        step.screen = SCREEN; step.dying = true;
        const auto native_frame = native.advance(step);
        require(!native_frame.interrupted, "native close interrupted");
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "close observe: " + error);
        require(result.status == (native_frame.running ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE) &&
            result.action == HYPRIMATE_WINDOW_ACTION_NONE, "close lifecycle mismatch");
        if (!native_frame.running) { completed = true; break; }
        require(native.emit({0, 0, W, H}, mesh, effects), "native close emit failed");
        for (const auto &v : mesh.source_vertices())
            folded |= std::abs(v.position.x - v.source.x) > .1 ||
                std::abs(v.position.y - v.source.y) > .1 || std::abs(v.position.z) > .1;
        saw_effects |= effects.count != 0;
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame project{}; project.tick = tick; project.event = s::Event::Close;
        project.width = W; project.height = H; project.scale = 1; project.duration = DURATION;
        project.elapsed = tick * DT; project.delta = DT;
        require(instance.project_window(o, project, error), "close project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose && pose->tick == tick, "missing close pose");
        const std::array bounds{native_frame.bounds.x, native_frame.bounds.y,
            native_frame.bounds.w, native_frame.bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - bounds[i]) < .002, "close bounds mismatch");
        if (previous_tick) {
            const auto uploads = instance.statistics().upload_bytes;
            require(instance.render_window(source, target, s::WindowDrawMode::Replay, previous_tick, error),
                "close replay: " + error);
            const auto committed = instance.window_pose(s::WindowPoseSelection::Committed);
            const auto staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(instance.statistics().upload_bytes == uploads && committed && committed->tick == previous_tick &&
                staged && staged->tick == tick && images.read(1) == previous_pixels,
                "close replay advanced or overwrote a pose");
        }
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "close render: " + error);
        previous_pixels = images.read(1); previous_tick = tick;
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw_close(mesh, effects, *view, images.texture[0], images.texture[1]),
                "native close draw failed");
        }
        compare_pixels(images, tick, false);
        if (tick == 16 || tick == 32 || tick == 48 || tick == 64) {
            require(instance.render_window(shape_source, mask_target, s::WindowDrawMode::Replay, tick, error),
                "close matte replay: " + error);
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw_close(mesh, effects, *mask_view, images.texture[0], images.texture[1]),
                    "close native matte draw failed");
            }
            compare_pixels(images, tick, false);
        }
        if ((!overlapped && effects.count && !mesh.source_faces().empty()) || !visible_fold) {
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw_close(mesh, empty, *view, images.texture[0], images.texture[1]),
                    "native close print draw failed");
            }
            const auto print = images.read(0);
            if (initial_print.empty()) initial_print = print;
            if (folded && !visible_fold) {
                std::size_t changed = 0;
                for (std::size_t i = 0; i < print.size(); i += 4)
                    if (print[i + 3] && initial_print[i + 3] &&
                        (std::abs(int(print[i]) - int(initial_print[i])) > 16 ||
                         std::abs(int(print[i + 1]) - int(initial_print[i + 1])) > 16 ||
                         std::abs(int(print[i + 3]) - int(initial_print[i + 3])) > 16)) ++changed;
                visible_fold = changed > 500;
            }
            if (!overlapped && effects.count && !mesh.source_faces().empty()) {
                {
                    gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                        .framebuffer = images.framebuffer[0]}, shadow);
                    require(material.draw(effects, *view, images.texture[0], images.texture[1]),
                        "native close effects draw failed");
                }
                const auto art = images.read(0);
                for (std::size_t i = 3; i < print.size(); i += 4)
                    if (print[i] && art[i]) { overlapped = true; break; }
            }
        }
    }
    glDeleteTextures(1, &shape_texture);
    require(visible_fold && saw_effects && overlapped && completed, "close fixture missed visible fold, overlapping effects or terminal");
    for (unsigned invalid = 0; invalid < 11; ++invalid) {
        s::Instance denied; require(denied.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_CLOSE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        put(o.body, body);
        if (invalid == 0) o.previous_event = HYPRIMATE_OPEN;
        if (invalid == 1) o.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
        if (invalid == 2) o.scale = 0;
        if (invalid == 3) o.capture[0] = body.x + 1;
        if (invalid == 4) o.capture[0] = -1;
        if (invalid == 5) o.flags |= HYPRIMATE_WINDOW_STALLED;
        if (invalid == 6) o.flags &= ~HYPRIMATE_WINDOW_DYING;
        if (invalid == 7) o.flags |= HYPRIMATE_WINDOW_WORKSPACE_MOVING;
        if (invalid == 8) o.scale = -1;
        if (invalid == 9) o.capture[2] = 1;
        if (invalid == 10) o.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
        HyprimateWindowStepResultV1 result{};
        require(!denied.observe_window(o, *values, result, error), "unsupported close accepted");
    }
    {
        s::Instance changed; require(changed.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_CLOSE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        put(o.body, body);
        HyprimateWindowStepResultV1 result{};
        require(changed.observe_window(o, *values, result, error), "close acquisition failed: " + error);
        o.tick = 2; o.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY; o.capture[2] -= 1;
        require(!changed.observe_window(o, *values, result, error), "reframed close accepted");
    }
}
void run_native_opt_out(const char *open_path) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-unified.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package, R"({"transport":0})");
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    for (const auto event : {HYPRIMATE_MOVE, HYPRIMATE_RESIZE}) {
        s::Instance instance;
        require(instance.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = event;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
            (event == HYPRIMATE_MOVE ? HYPRIMATE_WINDOW_TRANSLATED : HYPRIMATE_WINDOW_RESIZED);
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box changed = BODY;
        if (event == HYPRIMATE_MOVE) changed.x += 8;
        else changed.w += 8;
        put(o.body, changed); put(o.capture, changed); put(o.motion_body, changed); put(o.motion_capture, changed);
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error) &&
            result.status == HYPRIMATE_WINDOW_COMPLETE && result.action == HYPRIMATE_WINDOW_ACTION_NONE,
            "native transport must opt out of Move and Resize: " + error);
    }
    for (const auto *parameters : {R"({"transport":2})", R"({"transport":3})"}) {
        auto alternate = s::parameter_values(program.package(), parameters);
        require(bool(alternate), alternate ? "" : alternate.error());
        s::Instance instance;
        require(instance.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_MOVE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
            HYPRIMATE_WINDOW_TRANSLATED;
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box moved = BODY; moved.x += 8;
        put(o.body, moved); put(o.capture, moved); put(o.motion_body, moved); put(o.motion_capture, moved);
        HyprimateWindowStepResultV1 result{};
        require(!instance.observe_window(o, *alternate, result, error),
            "alternate Move must decline without authorized output inventory");
    }
}

void run_alternate_move(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow,
    construction::TransportVariant variant, const char *manifest) {
    const auto path = std::filesystem::path(open_path).parent_path() / manifest;
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    const auto parameters = variant == construction::TransportVariant::Crane ?
        R"({"transport":2})" : R"({"transport":3})";
    auto values = s::parameter_values(*package, parameters);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    constexpr Box owner{-30, -20, 1340, 1000}, neighbour{-550, -20, 400, 1000};
    constexpr std::array outputs{neighbour, owner};
    HyprimateWindowOutputLayoutV1 layout{};
    put(layout.owner, owner); layout.count = outputs.size();
    for (std::size_t i = 0; i < outputs.size(); ++i) put(layout.boxes[i], outputs[i]);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    construction::MotionSite native(7, variant);
    const s::Source source{images.texture[0], W, H};
    Box previous = BODY;
    bool drew = false, art = false, client = false, completed = false, compared = false, matte_compared = false;
    for (unsigned tick = 1; tick <= 1600; ++tick) {
        Box body = BODY;
        body.x += tick <= 30 ? 2 * tick : 60;
        auto o = observation(tick); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        if (tick <= 80) o.flags |= HYPRIMATE_WINDOW_MOVE_HELD;
        put(o.body, body); put(o.capture, body);
        animation::Step step{};
        step.elapsed = DT; step.body = body; step.capture = body;
        step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true;
        step.held = tick <= 80; step.visible_output_owner = owner; step.visible_outputs = outputs;
        if (std::string_view(manifest) == "effect-unified.json") {
            o.flags |= HYPRIMATE_WINDOW_PINNED;
            step.pinned = true;
        }
        if (body.x != previous.x) {
            o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                HYPRIMATE_WINDOW_CAPTURE_CHANGED;
            o.sample_s = DT;
            put(o.motion_from_body, previous); put(o.motion_from_capture, previous);
            put(o.motion_body, body); put(o.motion_capture, body);
            step.motion = animation::Motion{.from_body = previous, .from_capture = previous,
                .body = body, .capture = body, .translated = true, .capture_changed = true,
                .sample_seconds = DT};
        }
        const auto expected = native.advance(step);
        require(!expected.interrupted, "native alternate Move interrupted");
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window_with_output_layout(o, *values, result, error, layout),
            "alternate Move observe: " + error);
        require(result.status == (!expected.running ? HYPRIMATE_WINDOW_COMPLETE :
                expected.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW) &&
            result.action == HYPRIMATE_WINDOW_ACTION_NONE, "alternate Move lifecycle mismatch");
        previous = body;
        if (!expected.running) { completed = true; break; }
        if (expected.native_presentation) continue;
        drew = true;
        for (std::size_t i = 0; i < native.batch().count; ++i) {
            art |= native.batch().quads[i].surface == ConstructionSurface::Atlas;
            client |= native.batch().quads[i].surface == ConstructionSurface::Client;
        }
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame project{}; project.tick = tick; project.event = s::Event::Move;
        project.width = W; project.height = H; project.scale = 1; project.duration = DURATION;
        project.elapsed = tick * DT; project.delta = DT;
        require(instance.project_window(o, project, error), "alternate Move project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose && pose->tick == tick, "missing alternate Move pose");
        const std::array bounds{expected.bounds.x, expected.bounds.y, expected.bounds.w, expected.bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - bounds[i]) < .002, "alternate Move bounds mismatch");
        if (tick % 32 != 0 && compared) continue;
        const float x = 200 + float(body.x - BODY.x), y = 180;
        const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
            .width = OUT_W, .height = OUT_H,
            .domain = {-x/W, -y/H, float(OUT_W)/W, float(OUT_H)/H}, .clear_before_render = true};
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "alternate Move render: " + error);
        const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
            .source = {x, y, W, H}, .body = body, .capture = body,
            .image_origin = {x, y}, .image_size = {W, H}, .scale = 1});
        require(bool(view), "alternate Move native view rejected");
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw(native.batch(), *view, images.texture[0], images.texture[1]),
                "alternate Move native draw failed");
        }
        compare_pixels(images, tick, false);
        compared = true;
        if (!matte_compared || tick == 64) {
            auto mask_target = target; mask_target.blur_mask = true;
            require(instance.render_window(source, mask_target, s::WindowDrawMode::Replay, tick, error),
                "alternate Move matte replay: " + error);
            const auto mask = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                .source = {x, y, W, H}, .body = body, .capture = body,
                .image_origin = {x, y}, .image_size = {W, H}, .scale = 1,
                .mask_mode = ConstructionMaskMode::Image});
            require(bool(mask), "alternate Move native matte view rejected");
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw(native.batch(), *mask, images.texture[0], images.texture[1]),
                    "alternate Move native matte draw failed");
            }
            compare_pixels(images, tick, false);
            matte_compared = true;
        }
    }
    require(drew && art && client && compared && matte_compared && completed,
        "alternate Move missed art, source, replay or completion");

    for (unsigned invalid = 0; invalid < 10; ++invalid) {
        if (invalid == 9 && variant != construction::TransportVariant::PieceByPiece) continue;
        s::Instance denied; require(denied.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_MOVE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
            HYPRIMATE_WINDOW_TRANSLATED;
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box moved = BODY; moved.x += 8;
        put(o.body, moved); put(o.capture, moved); put(o.motion_body, moved); put(o.motion_capture, moved);
        auto bad = layout;
        if (invalid == 1) put(bad.boxes[0], Box{moved.x + 10, moved.y, 500, 900});
        if (invalid == 2) bad.count = 0;
        if (invalid == 3) bad.reserved = 1;
        if (invalid == 4) bad.owner[2] = 0;
        if (invalid == 5) bad.owner[0] += 1;
        if (invalid == 6) bad.count = HYPRIMATE_WINDOW_MAX_OUTPUTS + 1;
        if (invalid == 7) bad.boxes[0][2] = 0;
        if (invalid == 8) bad.boxes[2][0] = 1;
        if (invalid == 9) put(bad.boxes[0], Box{BODY.x, BODY.y, 4, BODY.h});
        HyprimateWindowStepResultV1 result{};
        const bool accepted = invalid == 0 ? denied.observe_window(o, *values, result, error) :
            denied.observe_window_with_output_layout(o, *values, result, error, bad);
        require(!accepted, "alternate Move accepted missing, overlapping or invalid layout");
    }
    for (unsigned invalid = 0; invalid < 3; ++invalid) {
        s::Instance changed; require(changed.initialize(program, W, H, error), error);
        auto o = observation(1); o.event = HYPRIMATE_MOVE;
        o.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_MOVE_HELD;
        o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
            HYPRIMATE_WINDOW_TRANSLATED;
        o.sample_s = DT;
        put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
        Box moved = BODY; moved.x += 8;
        put(o.body, moved); put(o.capture, moved); put(o.motion_body, moved); put(o.motion_capture, moved);
        HyprimateWindowStepResultV1 result{};
        require(changed.observe_window_with_output_layout(o, *values, result, error, layout),
            "alternate Move acquisition failed: " + error);
        o.tick = 2; o.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY; o.motion_flags = 0;
        auto changed_layout = layout;
        if (invalid == 1) {
            changed_layout.owner[0] -= 1;
            changed_layout.boxes[1][0] -= 1;
        }
        if (invalid == 2) o.acquisition_seed++;
        const bool accepted = invalid == 0 ? changed.observe_window(o, *values, result, error) :
            changed.observe_window_with_output_layout(o, *values, result, error, changed_layout);
        require(!accepted, "alternate Move accepted missing layout or changed scope");
    }
    if (variant == construction::TransportVariant::Crane &&
            std::string_view(manifest) == "effect-unified.json") {
        s::Instance attached; require(attached.initialize(program, W, H, error), error);
        Box moved = BODY; moved.x += 8;
        bool promoted = false;
        unsigned tick = 0;
        for (tick = 1; tick <= 80; ++tick) {
            auto o = observation(tick); o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                HYPRIMATE_WINDOW_MOVE_HELD;
            put(o.body, moved); put(o.capture, moved);
            if (tick == 1) {
                o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
                    HYPRIMATE_WINDOW_TRANSLATED;
                o.sample_s = DT;
                put(o.motion_from_body, BODY); put(o.motion_from_capture, BODY);
                put(o.motion_body, moved); put(o.motion_capture, moved);
            }
            HyprimateWindowStepResultV1 result{};
            require(attached.observe_window_with_output_layout(o, *values, result, error, layout),
                "attached crane observe: " + error);
            if (result.status != HYPRIMATE_WINDOW_DRAW) continue;
            o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
            s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Move;
            frame.width = W; frame.height = H; frame.scale = 1; frame.duration = DURATION;
            frame.elapsed = tick * DT; frame.delta = DT;
            const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
                .width = OUT_W, .height = OUT_H,
                .domain = {-208.f/W, -180.f/H, float(OUT_W)/W, float(OUT_H)/H},
                .clear_before_render = true};
            require(attached.project_window(o, frame, error) &&
                attached.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                "attached crane promotion: " + error);
            promoted = true; break;
        }
        require(promoted, "attached crane did not publish a pose");
        auto close = observation(tick + 1); close.event = HYPRIMATE_CLOSE;
        close.previous_event = HYPRIMATE_MOVE;
        close.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY |
            HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        put(close.body, moved); put(close.capture, moved);
        HyprimateWindowStepResultV1 result{};
        require(!attached.observe_window(close, *values, result, error),
            "retained Close accepted an attached crane");
    }
}

void run_motion_handoffs(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-unified.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    {
        constexpr auto variant = construction::TransportVariant::CrewCarry;
        auto values = s::parameter_values(*package, R"({"transport":1})");
        require(bool(values), values ? "" : values.error());
        s::Program program; std::string error;
        require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
        s::Instance instance;
        require(instance.initialize(program, W, H, error), error);
        construction::MotionSite native(7, variant);
        Box previous = BODY;
        for (unsigned tick = 1; tick <= 36; ++tick) {
            const bool resize = tick > 12 && tick <= 24;
            const bool entry = tick == 1 || tick == 13 || tick == 25;
            Box body = previous;
            if (resize) body.w += 2;
            else body.x += 2;
            auto o = observation(tick);
            o.event = resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE;
            o.previous_event = tick <= 12 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT :
                tick <= 24 ? HYPRIMATE_MOVE : HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                (resize ? HYPRIMATE_WINDOW_RESIZE_HELD : HYPRIMATE_WINDOW_MOVE_HELD);
            if (entry) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
            if (entry && tick > 1) o.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_CAPTURE_CHANGED |
                (resize ? HYPRIMATE_WINDOW_RESIZED : HYPRIMATE_WINDOW_TRANSLATED);
            o.sample_s = DT;
            put(o.body, body); put(o.capture, body); put(o.motion_from_body, previous);
            put(o.motion_from_capture, previous); put(o.motion_body, body); put(o.motion_capture, body);
            animation::Step step{};
            step.elapsed = DT; step.body = body; step.capture = body;
            step.screen = SCREEN; step.work_area = SCREEN; step.movement_enabled = true;
            step.held = !resize; step.resize_held = resize;
            step.motion = animation::Motion{.from_body = previous, .from_capture = previous,
                .body = body, .capture = body, .translated = !resize, .resized = resize,
                .capture_changed = true, .sample_seconds = DT};
            const auto expected = native.advance(step);
            HyprimateWindowStepResultV1 result{};
            require(!expected.interrupted && instance.observe_window(o, *values, result, error),
                "motion handoff observe: " + error);
            require(result.status == (!expected.running ? HYPRIMATE_WINDOW_COMPLETE :
                expected.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW),
                "motion handoff status mismatch");
            if (result.status == HYPRIMATE_WINDOW_DRAW) {
                o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
                s::Frame frame{}; frame.tick = tick; frame.event = static_cast<s::Event>(o.event);
                frame.width = float(body.w); frame.height = float(body.h); frame.scale = 1;
                frame.duration = DURATION; frame.elapsed = tick * DT; frame.delta = DT;
                require(instance.project_window(o, frame, error), "motion handoff project: " + error);
                const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
                require(pose != nullptr, "missing motion handoff pose");
                const std::array bounds{expected.bounds.x, expected.bounds.y,
                    expected.bounds.w, expected.bounds.h};
                for (unsigned i = 0; i < 4; ++i)
                    require(std::abs(pose->pose.bounds[i] - bounds[i]) < .002, "motion handoff bounds mismatch");
                const unsigned w = unsigned(body.w), h = unsigned(body.h);
                std::vector<std::uint8_t> pixels(w * h * 4);
                for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
                    const unsigned a = (x < 50 && y < 40) ? 0 : 80 + (x * 7 + y * 13) % 176;
                    const auto i = (y * w + x) * 4;
                    pixels[i] = ((x * 3 + 31) % 256) * a / 255;
                    pixels[i + 1] = ((y * 5 + 47) % 256) * a / 255;
                    pixels[i + 2] = ((x + y * 3 + 11) % 256) * a / 255;
                    pixels[i + 3] = a;
                }
                GLuint texture = 0;
                glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                const s::Source source{texture, w, h};
                const float x = 200 + float(body.x - BODY.x), y = 180 + float(body.y - BODY.y);
                const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
                    .width = OUT_W, .height = OUT_H,
                    .domain = {-x/w, -y/h, float(OUT_W)/w, float(OUT_H)/h}, .clear_before_render = true};
                require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                    "motion handoff render: " + error);
                const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                    .source = {x, y, double(w), double(h)}, .body = body, .capture = body,
                    .image_origin = {x, y}, .image_size = {double(w), double(h)}, .scale = 1});
                require(bool(view), "motion handoff native view rejected");
                {
                    gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                        .framebuffer = images.framebuffer[0]}, shadow);
                    require(material.draw(native.batch(), *view, texture, images.texture[1]),
                        "motion handoff native draw failed");
                }
                compare_pixels(images, tick);
                glDeleteTextures(1, &texture);
            }
            previous = body;
        }
    }
}

void run_open_close_handoff(const char *open_path, Images &images, CConstructionMaterial &material, Shadow &shadow) {
    const auto path = std::filesystem::path(open_path).parent_path() / "effect-unified.json";
    auto package = s::load_package(path.string());
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    ConstructionSite opening;
    opening.build(BODY, BODY, SCREEN, SEED, DURATION, 1);
    const s::Source source{images.texture[0], W, H};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {-200.f/W, -180.f/H, float(OUT_W)/W, float(OUT_H)/H}, .clear_before_render = true};
    construction::Publication publication;
    ConstructionBatch last;
    unsigned handoff_tick = 0;
    for (unsigned tick = 1; tick <= 48; ++tick) {
        auto o = observation(tick);
        opening.step({.elapsed = DT, .capture = BODY});
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "handoff open observe: " + error);
        if (result.status != HYPRIMATE_WINDOW_DRAW) continue;
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Open;
        frame.width = W; frame.height = H; frame.scale = 1; frame.duration = DURATION;
        frame.elapsed = tick * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error) &&
            instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "handoff open publication: " + error);
        last = opening.batch();
        publication.remember(last, BODY, BODY, {0, 0, W, H});
        require(publication.known, "native publication rejected");
        if (publication.count >= 2) { handoff_tick = tick; break; }
    }
    require(handoff_tick != 0, "opening did not publish multiple source regions");
    construction::CloseSite native;
    require(native.start(BODY, BODY, std::span(publication.faces).first(publication.count),
        SEED + 1, DURATION, 1) && native.depart(last) && native.can_capture({0, 0, W, H}, 1),
        "native retained close rejected published geometry");
    const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {200, 180, W, H}, .body = BODY, .capture = BODY,
        .image_origin = {200, 180}, .image_size = {W, H}, .scale = 1});
    require(bool(view), "handoff close view rejected");
    construction::studies::RegionalClose::Frame mesh;
    ConstructionBatch effects;
    bool complete = false;
    for (unsigned n = 1; n <= 110; ++n) {
        const unsigned tick = handoff_tick + n;
        auto o = observation(tick);
        o.event = HYPRIMATE_CLOSE; o.previous_event = HYPRIMATE_OPEN; o.event_seed = SEED + 1;
        o.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (n == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
        animation::Step step{}; step.elapsed = DT; step.body = BODY; step.capture = BODY;
        step.screen = SCREEN; step.dying = true;
        const auto expected = native.advance(step);
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "retained close observe: " + error);
        require(!expected.interrupted && result.status ==
            (expected.running ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE),
            "retained close status mismatch");
        if (!expected.running) { complete = true; break; }
        require(native.emit({0, 0, W, H}, mesh, effects), "retained native close emit");
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Close;
        frame.width = W; frame.height = H; frame.scale = 1; frame.duration = DURATION;
        frame.elapsed = n * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error), "retained close project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose != nullptr, "missing retained close pose");
        const std::array bounds{expected.bounds.x, expected.bounds.y, expected.bounds.w, expected.bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - bounds[i]) < .002, "retained close bounds mismatch");
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
            "retained close render: " + error);
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw_close(mesh, effects, *view, images.texture[0], images.texture[1]),
                "retained native close draw failed");
        }
        compare_pixels(images, tick, false);
    }
    require(complete, "retained close failed to complete");
}

void run_seated_close(const char *path, bool changed) {
    auto package = s::load_package(path);
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance; require(instance.initialize(program, W, H, error), error);
    unsigned seated = 0;
    for (unsigned tick = 1; tick < 100; ++tick) {
        auto o = observation(tick); HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "seated open: " + error);
        if (result.status == HYPRIMATE_WINDOW_NATIVE) { seated = tick; break; }
        require(result.status == HYPRIMATE_WINDOW_DRAW, "open completed before seating");
    }
    require(seated != 0, "open never seated");
    auto close = observation(seated + 1);
    close.event = HYPRIMATE_CLOSE; close.previous_event = HYPRIMATE_OPEN;
    close.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
        HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
    if (changed) close.capture[0] += 1;
    HyprimateWindowStepResultV1 result{};
    const bool accepted = instance.observe_window(close, *values, result, error);
    require(changed ? !accepted : accepted && result.status == HYPRIMATE_WINDOW_DRAW,
        "seated close geometry admission mismatch: " + error);
}

void run_fractional_close_admission(const char *path, CConstructionMaterial &material, Shadow &shadow,
    double scale, bool clipped) {
    auto package = s::load_package(path);
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance; require(instance.initialize(program, unsigned(W * scale), unsigned(H * scale), error), error);
    Box capture = BODY;
    if (clipped) capture.x = -40;
    construction::CloseSite native;
    require(native.start(capture, capture, std::nullopt, SEED, DURATION) &&
        native.can_capture({clipped ? 40.0 : 0.0, 0, clipped ? W - 40.0 : double(W), H}, scale),
        "native fractional close refused fixture");
    const unsigned width = unsigned(W * scale), height = unsigned(H * scale);
    const unsigned cut = clipped ? unsigned(40 * scale) : 0;
    Images images(width, height);
    GLuint cropped = 0, read_fbo = 0;
    glGenTextures(1, &cropped); glBindTexture(GL_TEXTURE_2D, cropped);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width - cut, height);
    glGenFramebuffers(1, &read_fbo); glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images.texture[0], 0);
    require(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "close source framebuffer");
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cut, 0, width - cut, height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0); glDeleteFramebuffers(1, &read_fbo);
    const double x = clipped ? -double(cut) : 200;
    const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {x, 180, double(width), double(height)}, .body = capture, .capture = capture,
        .image_origin = {clipped ? 0.0 : x, 180}, .image_size = {double(width - cut), double(height)}, .scale = scale});
    require(bool(view), "fractional close native view rejected");
    const s::Source source{images.texture[0], width, height};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {float(-x/width), -180.f/height, float(OUT_W)/width, float(OUT_H)/height},
        .clear_before_render = true};
    construction::studies::RegionalClose::Frame mesh;
    ConstructionBatch effects;
    for (unsigned tick = 1; tick <= 64; ++tick) {
        auto o = observation(tick); o.event = HYPRIMATE_CLOSE; o.scale = scale;
        o.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
            (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
        put(o.body, capture); put(o.capture, capture);
        animation::Step step{}; step.elapsed = DT; step.body = capture; step.capture = capture;
        step.screen = SCREEN; step.dying = true;
        const auto expected = native.advance(step);
        HyprimateWindowStepResultV1 result{};
        require(!expected.interrupted && instance.observe_window(o, *values, result, error) &&
            result.status == (expected.running ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE),
            "fractional close status: " + error);
        if (!expected.running) break;
        if (tick != 32 && tick != 64) continue;
        require(native.emit({clipped ? 40.0 : 0.0, 0, clipped ? W - 40.0 : double(W), H}, mesh, effects),
            "fractional close native emit");
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Close;
        frame.width = W; frame.height = H; frame.scale = scale; frame.duration = DURATION;
        frame.elapsed = tick * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error), "fractional close projection: " + error);
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error), error);
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw_close(mesh, effects, *view, cropped, images.texture[1]), "fractional close native draw");
        }
        compare_pixels(images, tick, false);
    }
    glDeleteTextures(1, &cropped);
}

void run_fractional_motion(const char *path, CConstructionMaterial &material, Shadow &shadow,
    double scale, construction::TransportVariant variant, bool resize, bool incidental_resize = false) {
    auto package = s::load_package(path);
    require(bool(package), package ? "" : package.error());
    const auto settings = variant == construction::TransportVariant::Crane ? R"({"transport":2})" :
        variant == construction::TransportVariant::PieceByPiece ? R"({"transport":3})" : R"({"transport":1})";
    auto values = s::parameter_values(*package, settings);
    require(bool(values), values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    const unsigned width = unsigned(W * scale), height = unsigned(H * scale);
    Images images(width, height);
    s::Instance instance; require(instance.initialize(program, width, height, error), error);
    construction::MotionSite native(7, variant);
    constexpr std::array outputs{SCREEN};
    HyprimateWindowOutputLayoutV1 layout{}; put(layout.owner, SCREEN); layout.count = 1;
    put(layout.boxes[0], SCREEN);
    const s::Source source{images.texture[0], width, height};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {-200.f/width, -180.f/height, float(OUT_W)/width, float(OUT_H)/height},
        .clear_before_render = true};
    Box previous{BODY.x + 40, BODY.y + 30, BODY.w - 100, BODY.h - 70};
    bool compared = false;
    for (unsigned tick = 1; tick <= 120; ++tick) {
        Box body = previous;
        if (tick <= 40) {
            if (resize) body.w += .5;
            else { body.x += .5; if (incidental_resize) body.w += .25; }
        }
        auto o = observation(tick); o.scale = scale; o.event = resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE;
        const Box work_area = tick < 20 ? SCREEN : Box{0, 0, 1280, 940};
        const Box screen = tick >= 20 && variant == construction::TransportVariant::CrewCarry ?
            Box{0, 0, 1270, 960} : SCREEN;
        put(o.screen, screen);
        put(o.work_area, work_area);
        o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
            (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0) |
            (tick <= 75 ? (resize ? HYPRIMATE_WINDOW_RESIZE_HELD : HYPRIMATE_WINDOW_MOVE_HELD) : 0);
        put(o.body, body); put(o.capture, BODY);
        animation::Step step{}; step.elapsed = DT; step.body = body; step.capture = BODY;
        step.screen = screen; step.work_area = work_area; step.scale = scale;
        step.movement_enabled = true; step.held = !resize && tick <= 75;
        step.resize_held = resize && tick <= 75; step.visible_output_owner = SCREEN; step.visible_outputs = outputs;
        if (tick <= 40) {
            o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE |
                (resize ? HYPRIMATE_WINDOW_RESIZED : HYPRIMATE_WINDOW_TRANSLATED) |
                (incidental_resize ? HYPRIMATE_WINDOW_RESIZED : 0);
            o.sample_s = DT; put(o.motion_from_body, previous); put(o.motion_from_capture, BODY);
            put(o.motion_body, body); put(o.motion_capture, BODY);
            step.motion = animation::Motion{.from_body = previous, .from_capture = BODY,
                .body = body, .capture = BODY, .translated = !resize, .resized = resize || incidental_resize,
                .sample_seconds = DT};
        }
        const auto expected = native.advance(step);
        require(!expected.interrupted, "native fractional motion interrupted");
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window_with_output_layout(o, *values, result, error, layout),
            "fractional motion observe: " + error);
        require(result.status == (!expected.running ? HYPRIMATE_WINDOW_COMPLETE :
            expected.native_presentation ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW),
            "fractional motion lifecycle mismatch");
        previous = body;
        if (!expected.running) break;
        if (expected.native_presentation || (tick != 32 && tick != 64)) continue;
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = resize ? s::Event::Resize : s::Event::Move;
        frame.width = W; frame.height = H; frame.scale = scale; frame.duration = DURATION;
        frame.elapsed = tick * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error), "fractional motion project: " + error);
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error), error);
        const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
            .source = {200, 180, double(width), double(height)}, .body = body, .capture = BODY,
            .image_origin = {200, 180}, .image_size = {double(width), double(height)}, .scale = scale});
        require(bool(view), "fractional motion view rejected");
        {
            gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                .framebuffer = images.framebuffer[0]}, shadow);
            require(material.draw(native.batch(), *view, images.texture[0], images.texture[1]), "fractional motion draw failed");
        }
        compare_pixels(images, tick, false); compared = true;
    }
    require(compared, "fractional motion did not draw");
}

void run(const char *path, bool require_es30) {
    gl_harness::CContext context(OUT_W, OUT_H);
    if (!context.valid()) throw std::runtime_error("SKIP: no GLES context");
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    std::printf("Construction replay: renderer=%s version=%s\n",
        glGetString(GL_RENDERER), glGetString(GL_VERSION));
    if (require_es30 && (major != 3 || minor != 0)) throw std::runtime_error("SKIP: requires GLES 3.0");
    auto package = s::load_package(path);
    require(bool(package), package ? "" : package.error());
    auto values = s::parameter_values(*package);
    require(bool(values), values ? "" : values.error());
    const auto atlas = std::ranges::find(package->textures, std::string_view{"atlas"}, &s::Texture::name);
    require(atlas != package->textures.end(), "missing construction atlas");
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    require(png_image_begin_read_from_memory(&png, construction_atlas::PNG.data(),
        construction_atlas::PNG.size()) != 0, "cannot decode native atlas");
    png.format = PNG_FORMAT_RGBA;
    std::vector<unsigned char> native_atlas(PNG_IMAGE_SIZE(png));
    const bool decoded = png_image_finish_read(&png, nullptr, native_atlas.data(), 0, nullptr) != 0;
    png_image_free(&png);
    require(decoded, "cannot read native atlas pixels");
    for (std::size_t i = 0; i < native_atlas.size(); i += 4)
        for (unsigned channel = 0; channel < 3; ++channel)
            native_atlas[i + channel] = (native_atlas[i + channel] * native_atlas[i + 3] + 127) / 255;
    require(atlas->image_width == 512 && atlas->image_height == 256 && atlas->image == native_atlas,
        "package atlas differs from native premultiplied art");
    require(package->window_lifecycle && package->window_lifecycle->settle_open_fade &&
        package->supports(s::Event::Open), "missing Open lifecycle or settled fade");
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *values, error, eglGetProcAddress), error);
    s::Instance instance;
    require(instance.initialize(program, W, H, error), error);
    Images images;
    const auto native_program = gl::build_program(construction_shader::VERTEX.data(),
        construction_shader::FRAGMENT.data(), "Construction replay");
    require(native_program != 0, "native material shader failed");
    CConstructionMaterial material; Shadow shadow;
    {
        gl::CRawGlState<2, Shadow> guard({}, shadow);
        require(material.initialize(native_program), "native material initialization failed");
    }
    const auto view = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
        .source = {200, 180, W, H}, .body = BODY, .capture = BODY,
        .image_origin = {200, 180}, .image_size = {W, H}, .scale = 1});
    require(bool(view), "native material view rejected");
    const s::Source source{images.texture[0], W, H};
    const s::Target target{.framebuffer = images.framebuffer[1], .texture = images.texture[2],
        .width = OUT_W, .height = OUT_H,
        .domain = {-200.f/W, -180.f/H, float(OUT_W)/W, float(OUT_H)/H}, .clear_before_render = true};
    ConstructionSite native; native.build(BODY, BODY, SCREEN, SEED, DURATION);
    require(native.active(), "native site rejected fixture");
    std::vector<std::uint8_t> previous_pixels;
    std::uint64_t previous_tick = 0;
    bool saw_crew = false, saw_client = false, saw_native = false, completed = false;
    for (unsigned tick = 1; tick <= 100; ++tick) {
        auto o = observation(tick);
        animation::Step step{}; step.elapsed = DT; step.capture = BODY;
        native.step(step);
        const auto &batch = native.batch();
        const auto expected = !native.active() ? HYPRIMATE_WINDOW_COMPLETE :
            identity(batch) ? HYPRIMATE_WINDOW_NATIVE : HYPRIMATE_WINDOW_DRAW;
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o, *values, result, error), "observe: " + error);
        require(result.status == expected, "native lifecycle status mismatch at " + std::to_string(tick));
        require(result.action == (tick == 1 ? HYPRIMATE_WINDOW_DRIVE :
            tick == 2 ? HYPRIMATE_WINDOW_RELEASE : HYPRIMATE_WINDOW_ACTION_NONE), "body action mismatch");
        if (expected == HYPRIMATE_WINDOW_COMPLETE) { completed = true; break; }
        if (expected == HYPRIMATE_WINDOW_NATIVE) { saw_native = true; continue; }
        for (std::size_t i = 0; i < batch.count; ++i) {
            saw_crew |= batch.quads[i].surface == ConstructionSurface::Atlas;
            saw_client |= batch.quads[i].surface == ConstructionSurface::Client;
        }
        o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.event = s::Event::Open;
        frame.width = W; frame.height = H; frame.scale = 1; frame.duration = DURATION;
        frame.elapsed = tick * DT; frame.delta = DT;
        require(instance.project_window(o, frame, error), "project: " + error);
        const auto pose = instance.window_pose(s::WindowPoseSelection::Staged);
        require(pose && pose->tick == tick, "missing staged pose");
        const auto bounds = native.bounds();
        const std::array expected_bounds{bounds.x, bounds.y, bounds.w, bounds.h};
        for (unsigned i = 0; i < 4; ++i)
            require(std::abs(pose->pose.bounds[i] - expected_bounds[i]) < .002, "native bounds mismatch");
        if (previous_tick != 0) {
            const auto uploads = instance.statistics().upload_bytes;
            require(instance.render_window(source, target, s::WindowDrawMode::Replay, previous_tick, error),
                "read-only replay failed: " + error);
            const auto committed = instance.window_pose(s::WindowPoseSelection::Committed);
            const auto staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(instance.statistics().upload_bytes == uploads && committed &&
                committed->tick == previous_tick && staged && staged->tick == tick &&
                images.read(1) == previous_pixels, "read-only replay advanced or overwrote a pose");
        }
        require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error), "render: " + error);
        previous_pixels = images.read(1);
        previous_tick = tick;
        if (tick == 16 || tick == 32 || tick == 48 || tick == 64 || tick == 80 || tick == 88) {
            {
                gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                    .framebuffer = images.framebuffer[0]}, shadow);
                require(material.draw(batch, *view, images.texture[0], images.texture[1]), "native draw failed");
            }
            compare_pixels(images, tick);
            if (tick == 32 || tick == 64) {
                auto matte = target;
                matte.blur_mask = true;
                require(instance.render_window(source, matte, s::WindowDrawMode::Replay, tick, error),
                    "open matte replay: " + error);
                const auto mask = CConstructionMaterial::prepare_view({.canvas = {0, 0, OUT_W, OUT_H},
                    .source = {200, 180, W, H}, .body = BODY, .capture = BODY,
                    .image_origin = {200, 180}, .image_size = {W, H}, .scale = 1,
                    .mask_mode = ConstructionMaskMode::Image});
                require(bool(mask), "open native matte view rejected");
                {
                    gl::CRawGlState<2, Shadow> guard({.viewport_width = OUT_W, .viewport_height = OUT_H,
                        .framebuffer = images.framebuffer[0]}, shadow);
                    require(material.draw(batch, *mask, images.texture[0], images.texture[1]), "open native matte draw failed");
                }
                compare_pixels(images, tick, false);
            }
        }
    }
    require(saw_crew && saw_client && saw_native && completed, "fixture missed art, seating or completion");
    for (unsigned invalid = 0; invalid < 4; ++invalid) {
        s::Instance denied; require(denied.initialize(program, W, H, error), error);
        auto o = observation(1);
        if (invalid == 0) o.scale = 0;
        if (invalid == 1) o.rest_capture[2] = 0;
        if (invalid == 2) o.flags |= HYPRIMATE_WINDOW_STALLED;
        if (invalid == 3) o.flags &= ~HYPRIMATE_WINDOW_OPEN_ENABLED;
        HyprimateWindowStepResultV1 result{};
        require(!denied.observe_window(o, *values, result, error), "unsupported opening accepted");
    }
    {
        s::Instance scaled;
        require(scaled.initialize(program, 2 * W, 2 * H, error), error);
        auto o = observation(1);
        o.scale = 2;
        HyprimateWindowStepResultV1 result{};
        require(scaled.observe_window(o, *values, result, error) &&
            result.status == HYPRIMATE_WINDOW_DRAW && result.action == HYPRIMATE_WINDOW_DRIVE,
            "integral scale Open rejected: " + error);
        o = observation(2);
        o.scale = 2;
        o.goal_body[0] += 1;
        require(!scaled.observe_window(o, *values, result, error), "changed goal was accepted");
    }
    {
        // Live-fractional regression (-207): the compositor presents
        // fractional intermediate body/capture during its own opening
        // animation. Live open ticks must anchor on goal/rest geometry
        // and keep running instead of faulting.
        s::Instance presented; require(presented.initialize(program, W, H, error), error);
        HyprimateWindowStepResultV1 result{};
        auto o = observation(1);
        require(presented.observe_window(o, *values, result, error) &&
            result.status == HYPRIMATE_WINDOW_DRAW && result.action == HYPRIMATE_WINDOW_DRIVE,
            "presented-geometry open entry rejected: " + error);
        for (unsigned tick = 2; tick <= 4; ++tick) {
            o = observation(tick);
            o.body[0] += .5; o.body[1] += .25; o.body[2] -= 1.5; o.body[3] -= .75;
            o.capture[0] += .25; o.capture[1] += .5; o.capture[2] -= .5; o.capture[3] -= 1.25;
            // Host recomputes rest_capture from presented margins each
            // tick, so it goes fractional too; entry geometry must anchor.
            o.rest_capture[0] += .25; o.rest_capture[2] -= .5;
            // Tick 2 legitimately carries RELEASE after tick 1's DRIVE;
            // the regression is that it must not fault or re-drive.
            require(presented.observe_window(o, *values, result, error) &&
                (result.status == HYPRIMATE_WINDOW_DRAW || result.status == HYPRIMATE_WINDOW_NATIVE) &&
                result.action != HYPRIMATE_WINDOW_DRIVE,
                "fractional presented open geometry faulted the instance: " + error);
            if (result.status == HYPRIMATE_WINDOW_DRAW) {
                o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
                s::Frame project{};
                project.tick = tick; project.event = s::Event::Open;
                project.width = W; project.height = H; project.scale = 1;
                project.duration = DURATION; project.elapsed = tick * DT; project.delta = DT;
                require(presented.project_window(o, project, error),
                    "fractional presented open project rejected: " + error);
                const auto pose = presented.window_pose(s::WindowPoseSelection::Staged);
                require(pose && pose->tick == tick, "missing fractional presented staged pose");
            }
        }
    }
    {
        // Live-fractional motion regression (-303): a physical drag presents
        // fractional body/capture every tick. Motion must admit usable
        // fractional geometry (host/native parity) with visible output and
        // proper completion, instead of faulting the instance.
        const auto carry_path = std::filesystem::path(path).parent_path() / "effect-crew-carry.json";
        auto carry_package = s::load_package(carry_path.string());
        require(bool(carry_package), carry_package ? "" : carry_package.error());
        auto carry_values = s::parameter_values(*carry_package);
        require(bool(carry_values), carry_values ? "" : carry_values.error());
        s::Program carry_program;
        require(carry_program.initialize_window(std::move(*carry_package), *carry_values, error,
            eglGetProcAddress), error);
        s::Instance fractional;
        require(fractional.initialize(carry_program, W, H, error), error);
        Box previous = BODY; previous.x += .25; previous.y += .5;
        HyprimateWindowStepResultV1 result{};
        bool saw_draw = false, completed = false;
        for (unsigned tick = 1; tick <= 400 && !completed; ++tick) {
            Box body = previous;
            if (tick > 1 && tick <= 30) { body.x += 2.5; body.y += .75; }
            auto o = observation(tick);
            o.event = HYPRIMATE_MOVE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0) |
                (tick <= 75 ? HYPRIMATE_WINDOW_MOVE_HELD : 0);
            put(o.body, body); put(o.capture, body);
            if (body.x != previous.x || body.y != previous.y) {
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                    HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                o.sample_s = DT;
                put(o.motion_from_body, previous); put(o.motion_from_capture, previous);
                put(o.motion_body, body); put(o.motion_capture, body);
            }
            require(fractional.observe_window(o, *carry_values, result, error),
                "fractional move faulted the instance: " + error);
            if (result.status == HYPRIMATE_WINDOW_COMPLETE) { completed = true; break; }
            if (result.status == HYPRIMATE_WINDOW_DRAW) {
                saw_draw = true;
                o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
                s::Frame project{};
                project.tick = tick; project.event = s::Event::Move;
                project.width = W; project.height = H; project.scale = 1;
                project.duration = DURATION; project.elapsed = tick * DT; project.delta = DT;
                require(fractional.project_window(o, project, error),
                    "fractional move project rejected: " + error);
                const auto pose = fractional.window_pose(s::WindowPoseSelection::Staged);
                require(pose && pose->tick == tick, "missing fractional move staged pose");
            }
            previous = body;
        }
        require(saw_draw && completed, "fractional move never drew or never completed");
    }
    {
        // Fractional resize: from_capture/capture fractional mid-drag, with
        // visible output, projection, and completion after release.
        const auto resize_path = std::filesystem::path(path).parent_path() / "effect-resize.json";
        auto resize_package = s::load_package(resize_path.string());
        require(bool(resize_package), resize_package ? "" : resize_package.error());
        auto resize_values = s::parameter_values(*resize_package);
        require(bool(resize_values), resize_values ? "" : resize_values.error());
        s::Program resize_program;
        require(resize_program.initialize_window(std::move(*resize_package), *resize_values, error,
            eglGetProcAddress), error);
        s::Instance fractional;
        require(fractional.initialize(resize_program, W, H, error), error);
        Box previous = BODY; previous.x += .25; previous.y += .5; previous.w -= .5; previous.h -= 1.25;
        HyprimateWindowStepResultV1 result{};
        bool saw_draw = false, completed = false;
        for (unsigned tick = 1; tick <= 400 && !completed; ++tick) {
            Box body = previous;
            if (tick > 1 && tick <= 30) { body.w += .5; body.h += .25; }
            auto o = observation(tick);
            o.event = HYPRIMATE_RESIZE;
            o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0) |
                (tick <= 60 ? HYPRIMATE_WINDOW_RESIZE_HELD : 0);
            put(o.body, body); put(o.capture, body);
            if (body.w != previous.w || body.h != previous.h) {
                o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_RESIZED |
                    HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                o.sample_s = DT;
                put(o.motion_from_body, previous); put(o.motion_from_capture, previous);
                put(o.motion_body, body); put(o.motion_capture, body);
            }
            require(fractional.observe_window(o, *resize_values, result, error),
                "fractional resize faulted the instance: " + error);
            if (result.status == HYPRIMATE_WINDOW_COMPLETE) { completed = true; break; }
            if (result.status == HYPRIMATE_WINDOW_DRAW) {
                saw_draw = true;
                o.phase = HYPRIMATE_WINDOW_PROJECT; o.delta_s = 0;
                s::Frame project{};
                project.tick = tick; project.event = s::Event::Resize;
                project.width = float(body.w); project.height = float(body.h); project.scale = 1;
                project.duration = DURATION; project.elapsed = tick * DT; project.delta = DT;
                require(fractional.project_window(o, project, error),
                    "fractional resize project rejected: " + error);
                const auto pose = fractional.window_pose(s::WindowPoseSelection::Staged);
                require(pose && pose->tick == tick, "missing fractional resize staged pose");
            }
            previous = body;
        }
        require(saw_draw && completed, "fractional resize never drew or never completed");
    }
    run_seated_close(path, false);
    run_seated_close(path, true);
    for (double scale : {1.25, 1.5})
        for (bool clipped : {false, true})
            run_fractional_close_admission(path, material, shadow, scale, clipped);
    for (double scale : {0.75, 1.25, 1.5}) run_fractional_open(path, material, shadow, scale);
    run_fractional_open(path, material, shadow, 1.25, true);
    for (double scale : {1.25, 1.5})
        for (const auto variant : {construction::TransportVariant::CrewCarry,
                construction::TransportVariant::Crane, construction::TransportVariant::PieceByPiece})
            for (bool resize : {false, true}) run_fractional_motion(path, material, shadow, scale, variant, resize);
    for (const auto variant : {construction::TransportVariant::CrewCarry, construction::TransportVariant::Crane})
        run_fractional_motion(path, material, shadow, 1.25, variant, false, true);
    run_carry(path, images, material, shadow);
    for (const auto variant : {construction::TransportVariant::Crane, construction::TransportVariant::PieceByPiece})
        for (const auto *manifest : {"effect-crew-carry.json", "effect-unified.json"})
            run_alternate_move(path, images, material, shadow, variant, manifest);
    run_resize(path, images, material, shadow);
    run_resize(path, images, material, shadow, construction::TransportVariant::Crane);
    run_resize(path, images, material, shadow, construction::TransportVariant::PieceByPiece);
    run_close(path, images, material, shadow);
    run_open_close_handoff(path, images, material, shadow);
    run_native_opt_out(path);
    run_motion_handoffs(path, images, material, shadow);
    { gl::CRawGlState<2, Shadow> guard({}, shadow); material.release(); }
    glDeleteProgram(native_program);
    require(glGetError() == GL_NO_ERROR, "GLES error in replay");
}
}
int main(int argc, char **argv) try {
    const bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if (argc != 2 && !es30) { std::fprintf(stderr, "usage: %s effect.json [--require-es30]\n", argv[0]); return 2; }
    try { run(argv[1], es30); }
    catch (const std::runtime_error &e) {
        if (std::string_view(e.what()).starts_with("SKIP:")) { std::fprintf(stderr, "%s\n", e.what()); return 77; }
        throw;
    }
    return 0;
} catch (const std::exception &e) { std::fprintf(stderr, "construction replay: %s\n", e.what()); return 1; }
