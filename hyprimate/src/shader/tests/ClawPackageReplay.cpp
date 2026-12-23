#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "shared/Core.hpp"

namespace s = hyprimate::shader;
using hyprimate::Box;
namespace {
constexpr unsigned WIDTH = 160, HEIGHT = 120, CANVAS_W = 640, CANVAS_H = 480;
constexpr Box CAPTURE{400, 200, WIDTH, HEIGHT};
constexpr Box SCREEN{0, 0, 1280, 960};
constexpr std::uint64_t SEED = 0x5EED0C1A5ULL;
constexpr double DT = 1.0 / 64.0, DURATION = 2.2;
constexpr unsigned WINDOW_X0 = 200, WINDOW_X1 = 280, WINDOW_Y0 = 100, WINDOW_Y1 = 160;
using Pixels = std::vector<unsigned char>;
void require(bool ok, const std::string &message) {
    if (!ok) throw std::runtime_error(message);
}
void threshold(bool ok, const char *name, unsigned tick, std::size_t actual, std::size_t limit,
    const char *relation = "at least") {
    if (ok) return;
    std::fprintf(stderr, "threshold failure: %s tick=%u actual=%zu required %s %zu\n",
        name, tick, actual, relation, limit);
    throw std::runtime_error(std::string("threshold failed: ") + name);
}
void put(double (&v)[4], Box b) { v[0] = b.x; v[1] = b.y; v[2] = b.w; v[3] = b.h; }
HyprimateWindowObservationV1 observation(std::uint64_t tick, std::uint64_t seed = SEED) {
    HyprimateWindowObservationV1 o{};
    o.tick = tick; o.acquisition_seed = seed; o.event_seed = seed;
    o.event = HYPRIMATE_CLOSE; o.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    o.phase = HYPRIMATE_WINDOW_OBSERVE;
    o.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
    if (tick == 1) o.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
    o.delta_s = DT; o.event_elapsed_s = tick * DT; o.requested_duration_s = DURATION; o.scale = 1;
    put(o.body, CAPTURE); put(o.capture, CAPTURE); put(o.rest_capture, CAPTURE); put(o.goal_body, CAPTURE);
    put(o.screen, SCREEN); put(o.work_area, SCREEN);
    return o;
}
GLuint texture(unsigned w, unsigned h, const void *data = nullptr) {
    GLuint result = 0;
    glGenTextures(1, &result); glBindTexture(GL_TEXTURE_2D, result);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    return result;
}
GLuint framebuffer(GLuint color) {
    GLuint result = 0; glGenFramebuffers(1, &result); glBindFramebuffer(GL_FRAMEBUFFER, result);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "framebuffer incomplete");
    return result;
}
Pixels pixels(GLuint fbo) {
    Pixels result(CANVAS_W * CANVAS_H * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, CANVAS_W, CANVAS_H, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
    return result;
}
std::size_t at(unsigned x, unsigned y) {
    return (static_cast<std::size_t>(y) * CANVAS_W + x) * 4;
}
struct Stats { std::size_t opaque = 0, below = 0, above = 0; double centroid_y = 0; };
Stats stats(const Pixels &p) {
    Stats s{}; double sum_y = 0;
    // glReadPixels row zero is the logical top row for this replay target; keep raw row order.
    for (unsigned y = 0; y < CANVAS_H; ++y) for (unsigned x = 0; x < CANVAS_W; ++x) {
        const auto i = at(x, y);
        if (p[i + 3] <= 128) continue;
        ++s.opaque; sum_y += y;
        if (y >= 160) ++s.below;
        if (y < 82) ++s.above;
    }
    s.centroid_y = s.opaque ? sum_y / s.opaque : 0;
    return s;
}
std::size_t count_alpha_below(const Pixels &p, unsigned limit) {
    std::size_t count = 0;
    for (unsigned y = WINDOW_Y0; y < WINDOW_Y1; ++y) for (unsigned x = WINDOW_X0; x < WINDOW_X1; ++x)
        count += p[at(x, y) + 3] < limit;
    return count;
}
void check_initial(const Pixels &p, const std::array<unsigned char, WIDTH * HEIGHT * 4> &image, unsigned tick) {
    std::size_t bad = 0, outside = 0;
    for (unsigned y = 0; y < CANVAS_H; ++y) for (unsigned x = 0; x < CANVAS_W; ++x) {
        const auto i = at(x, y);
        if (x >= WINDOW_X0 && x < WINDOW_X1 && y >= WINDOW_Y0 && y < WINDOW_Y1) {
            const unsigned sx = (x - WINDOW_X0) * WIDTH / (WINDOW_X1 - WINDOW_X0);
            const unsigned sy = (y - WINDOW_Y0) * HEIGHT / (WINDOW_Y1 - WINDOW_Y0);
            for (unsigned c = 0; c < 4; ++c) bad += std::abs(int(p[i + c]) - int(image[(sy * WIDTH + sx) * 4 + c])) > 1;
        } else outside += p[i + 3] != 0;
    }
    threshold(bad == 0, "initial source block mismatch", tick, bad, 0, "at most");
    threshold(outside == 0, "initial outside alpha", tick, outside, 0, "at most");
}
struct SavedFrames {
    std::vector<std::pair<unsigned, Pixels>> frames;
    unsigned last_tick = 0;
    Pixels last;
};
}
int main(int argc, char **argv) try {
    const bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if ((argc != 2 && !es30) || (argc == 3 && !es30)) {
        std::fprintf(stderr, "usage: %s effect.json [--require-es30]\n", argv[0]); return 2;
    }
    gl_harness::CContext context(CANVAS_W, CANVAS_H);
    if (!context.valid()) { std::fprintf(stderr, "SKIP: no GLES context\n"); return 77; }
    GLint major = 0, minor = 0; glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (es30 && (major != 3 || minor != 0)) {
        std::fprintf(stderr, "SKIP: test requires an actual GLES 3.0 context\n"); return 77;
    }
    std::fprintf(stderr, "%s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    auto package = s::load_package(argv[1]); require(bool(package), package ? "" : package.error());
    require(package->supports(s::Event::Close) && !package->supports(s::Event::Open) &&
        !package->supports(s::Event::Move) && !package->supports(s::Event::Resize), "unsupported event admitted");
    require(package->window_lifecycle.has_value(), "window lifecycle missing");
    auto defaults = s::parameter_values(*package); require(bool(defaults), defaults ? "" : defaults.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package), *defaults, error, eglGetProcAddress), error);

    std::array<unsigned char, WIDTH * HEIGHT * 4> image{};
    for (unsigned y = 0; y < HEIGHT; ++y) for (unsigned x = 0; x < WIDTH; ++x) {
        const unsigned bx = x / 10, by = y / 10, i = (y * WIDTH + x) * 4;
        image[i] = static_cast<unsigned char>(16 * bx); image[i + 1] = static_cast<unsigned char>(20 * by);
        image[i + 2] = static_cast<unsigned char>(255 - 10 * bx); image[i + 3] = 255;
    }
    const GLuint src = texture(WIDTH, HEIGHT, image.data());
    const GLuint color = texture(CANVAS_W, CANVAS_H); const GLuint fbo = framebuffer(color);
    const s::Source source{src, WIDTH, HEIGHT};
    s::Target target{fbo, color, CANVAS_W, CANVAS_H};
    target.domain = {-2.5F, -200.0F / 120.0F, 8.0F, 8.0F};
    target.clear_before_render = true;
    target.window_scratch = s::WindowScratch{CANVAS_W, CANVAS_H, CANVAS_W * CANVAS_H * 4};

    const auto parameter_index = [&](std::string_view name) {
        const auto &ps = program.package().parameters;
        const auto it = std::find_if(ps.begin(), ps.end(), [&](const auto &p) { return p.name == name; });
        require(it != ps.end(), "missing parameter: " + std::string(name));
        return static_cast<std::size_t>(it - ps.begin());
    };
    const auto swipes_index = parameter_index("swipes"), talons_index = parameter_index("talons");

    auto run = [&](std::uint64_t seed, const s::Values &values, unsigned stop_tick,
                   bool collect_checks) -> SavedFrames {
        s::Instance instance; require(instance.initialize(program, WIDTH, HEIGHT, error), "instance initialize: " + error);
        instance.profile_wasm(true);
        SavedFrames saved;
        unsigned completed = 0;
        bool saw_gashes = false;
        std::size_t max_gashes = 0;
        unsigned gashes_tick = 0;
        double max_bounds_bottom = 0;
        std::array<Stats, 3> fall_samples{};
        std::array<bool, 3> has_fall_sample{};
        for (unsigned tick = 1; tick <= stop_tick; ++tick) {
            auto wire = observation(tick, seed);
            HyprimateWindowStepResultV1 step{};
            require(instance.observe_window(wire, values, step, error),
                "observe tick " + std::to_string(tick) + ": " + error);
            require(step.action == HYPRIMATE_WINDOW_ACTION_NONE, "close drove body at tick " + std::to_string(tick));
            // A COMPLETE observation ends this tick without invoking the project pass.
            if (step.status == HYPRIMATE_WINDOW_COMPLETE) { completed = tick; break; }
            require(step.status == HYPRIMATE_WINDOW_DRAW, "unexpected close status at tick " + std::to_string(tick));
            wire.phase = HYPRIMATE_WINDOW_PROJECT; wire.delta_s = 0;
            s::Frame frame{.tick = tick, .seed = seed, .event = s::Event::Close,
                .elapsed = static_cast<float>(tick * DT), .duration = static_cast<float>(DURATION),
                .width = static_cast<float>(WIDTH), .height = static_cast<float>(HEIGHT), .scale = 1};
            require(instance.project_window(wire, frame, error),
                "project tick " + std::to_string(tick) + ": " + error);
            const auto *pose = instance.window_pose(s::WindowPoseSelection::Staged);
            require(pose && pose->tick == tick, "staged pose receipt at tick " + std::to_string(tick));
            if (collect_checks && tick == 1) {
                require(!instance.render_window(source, target, s::WindowDrawMode::Replay, tick, error),
                    "uncommitted replay was accepted");
            }
            require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                "owner render tick " + std::to_string(tick) + ": " + error);
            auto rendered = pixels(fbo);
            const unsigned sample = tick == 29 ? 0 : tick == 38 ? 1 : tick == 48 ? 2 : 3;
            if (collect_checks) {
                if (tick == 1) check_initial(rendered, image, tick);
                const double time = tick * DT;
                if (time <= .14) {
                    std::size_t outside = 0;
                    for (unsigned y = 0; y < CANVAS_H; ++y) for (unsigned x = 0; x < CANVAS_W; ++x) {
                        if (x < WINDOW_X0 || x >= WINDOW_X1 || y < WINDOW_Y0 || y >= WINDOW_Y1)
                            outside += rendered[at(x, y) + 3] != 0;
                    }
                    threshold(outside == 0, "pre-release outside alpha", tick, outside, 0, "at most");
                    const auto gashes = count_alpha_below(rendered, 16);
                    if (gashes > max_gashes) { max_gashes = gashes; gashes_tick = tick; }
                    saw_gashes |= gashes >= 10 && gashes <= 1200;
                    threshold(gashes <= 1200, "gash pixel count", tick, gashes, 1200, "at most");
                }
                if (tick == 1) {
                    const auto uploads = instance.statistics().upload_bytes;
                    const auto host_calls = instance.wasm_statistics().host_calls;
                    require(instance.render_window(source, target, s::WindowDrawMode::Replay, tick, error),
                        "committed replay: " + error);
                    require(instance.statistics().upload_bytes == uploads &&
                        instance.wasm_statistics().host_calls == host_calls, "replay changed receipt statistics");
                    require(rendered == pixels(fbo), "replay did not reproduce identical pixels");
                    require(!instance.render_window(source, target, s::WindowDrawMode::Replay, tick + 1, error),
                        "wrong-tick replay was accepted");
                }
                if (sample < 3) {
                    max_bounds_bottom = std::max(max_bounds_bottom, pose->pose.bounds[1] + pose->pose.bounds[3]);
                    const auto current = stats(rendered);
                    fall_samples[sample] = current;
                    has_fall_sample[sample] = true;
                    threshold(current.above <= 96, "pixels above window", tick, current.above, 96, "at most");
                    if (sample == 0)
                        threshold(current.opaque >= 2400, "legible piece area", tick, current.opaque, 2400);
                    if (sample == 1)
                        threshold(current.below >= 300, "below-window opaque pixels", tick, current.below, 300);
                }
            }
            if (tick == 1 || sample < 3 || tick == stop_tick)
                saved.frames.emplace_back(tick, rendered);
            saved.last_tick = tick;
            saved.last = std::move(rendered);
        }
        require(!completed || completed <= static_cast<unsigned>(std::ceil(DURATION / DT)) + 2,
            "completion exceeded requested duration");
        if (collect_checks) {
            require(completed != 0, "close never completed");
            threshold(saw_gashes, "visible early gash frame", gashes_tick, max_gashes, 10);
            if (max_bounds_bottom <= 170) {
                std::fprintf(stderr, "threshold failure: pose bounds bottom actual=%.3f required > 170\n",
                    max_bounds_bottom);
                throw std::runtime_error("pose bounds did not follow pieces below the window");
            }
            require(std::all_of(has_fall_sample.begin(), has_fall_sample.end(),
                [](bool present) { return present; }), "missing falling centroid sample");
            threshold(fall_samples[1].centroid_y >= fall_samples[0].centroid_y + 5,
                "falling centroid 0.45 to 0.60", 38,
                static_cast<std::size_t>(std::max(0.0, fall_samples[1].centroid_y - fall_samples[0].centroid_y)), 5);
            threshold(fall_samples[2].centroid_y >= fall_samples[1].centroid_y + 5,
                "falling centroid 0.60 to 0.75", 48,
                static_cast<std::size_t>(std::max(0.0, fall_samples[2].centroid_y - fall_samples[1].centroid_y)), 5);
            threshold(stats(saved.last).opaque <= 96, "last frame before COMPLETE", saved.last_tick,
                stats(saved.last).opaque, 96, "at most");
        }
        return saved;
    };

    auto values = *defaults;
    constexpr unsigned variety_tick = 38;
    const auto baseline = run(SEED, values, 300, true);
    const auto same_seed = run(SEED, values, variety_tick, false);
    const auto alternate = run(SEED + 1, values, variety_tick, false);
    auto frame_at = [](const SavedFrames &frames, unsigned tick) -> const Pixels & {
        const auto it = std::find_if(frames.frames.begin(), frames.frames.end(),
            [&](const auto &frame) { return frame.first == tick; });
        require(it != frames.frames.end(), "requested replay tick was not rendered"); return it->second;
    };
    require(frame_at(baseline, variety_tick) == frame_at(same_seed, variety_tick),
        "same-seed replay is not deterministic");
    const auto &repeat_pixels = frame_at(same_seed, variety_tick);
    const auto &alternate_pixels = frame_at(alternate, variety_tick);
    std::size_t different = 0;
    for (std::size_t i = 0; i < repeat_pixels.size(); i += 4)
        different += !std::equal(repeat_pixels.begin() + i, repeat_pixels.begin() + i + 4,
            alternate_pixels.begin() + i);
    threshold(different >= 96, "alternate-seed changed pixels", variety_tick, different, 96);
    auto rejection = [&](auto mutate, const char *label) {
        s::Instance instance; require(instance.initialize(program, WIDTH, HEIGHT, error), "rejection instance: " + error);
        auto wire = observation(1); mutate(wire);
        HyprimateWindowStepResultV1 result{};
        require(!instance.observe_window(wire, values, result, error), std::string(label) + " was admitted");
    };
    rejection([](auto &o) { o.event = HYPRIMATE_OPEN; }, "Open event");
    rejection([](auto &o) { o.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY; }, "retained entry");
    {
        s::Instance instance; require(instance.initialize(program, WIDTH, HEIGHT, error), "capture rejection instance: " + error);
        auto first = observation(1); HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(first, values, result, error), "valid first close tick: " + error);
        first = observation(2); first.capture[0] += 1;
        require(!instance.observe_window(first, values, result, error), "changed capture was admitted");
    }
    auto dense = *defaults; dense[swipes_index].integer = 3; dense[talons_index].integer = 4;
    const auto dense_frames = run(SEED, dense, variety_tick, false);
    check_initial(frame_at(dense_frames, 1), image, 1);
    const auto dense_below = stats(frame_at(dense_frames, variety_tick)).below;
    threshold(dense_below >= 300, "dense below-window opaque pixels", variety_tick, dense_below, 300);
    glDeleteFramebuffers(1, &fbo); glDeleteTextures(1, &color); glDeleteTextures(1, &src);
    require(glGetError() == GL_NO_ERROR, "GLES error after replay");
    std::printf("claw replay complete: frames=%zu same_seed=identical alternate_seed_changed=%zu dense_below=%zu\n",
        baseline.frames.size(), different, dense_below);
    return 0;
} catch (const std::exception &e) {
    std::fprintf(stderr, "Claw package replay: %s\n", e.what()); return 1;
}
