// Seeded native/package pose, material and asymmetric-source RGBA replay through the
// actual worker mailbox, owner receipt and package GLES renderer.
#define main cloth_move_replay_main
#include "ClothPackageReplay.cpp"
#undef main

#include <optional>
#include <fstream>
#include "SyntheticWindowRecording.hpp"
#include "window/cloth/ClothTransitionStep.hpp"

namespace {
constexpr double SLICE = 1.0 / 240.0;
constexpr unsigned LIMIT = 700;
namespace rec = hyprimate::test::recording;
std::vector<rec::Frame> recorded_inputs;
std::vector<rec::Frame> playback_inputs;
std::size_t playback_index = 0;
bool recording_enabled = false, playback_enabled = false, best_effort_close = false;

HyprimateWindowObservationV1 synthetic_input(HyprimateWindowObservationV1 input) {
    rec::Frame generated{input, {1280, 960}, 0};
    if (playback_enabled) {
        require(playback_index < playback_inputs.size(), "synthetic playback exhausted");
        const auto &selected = playback_inputs[playback_index++];
        require(selected.output_transform == 0 && selected.output_extent == std::array<unsigned, 2>{1280, 960},
            "Cloth specimen requires the declared normal 1280x960 output");
        require(selected.input.event == input.event, "unexpected synthetic playback event");
        return selected.input;
    }
    const auto decoded = rec::decode(rec::encode({generated}));
    if (recording_enabled) recorded_inputs.push_back(decoded.front());
    return decoded.front().input;
}


struct ProgramFixture {
    s::Program program;
    s::Values values;
    explicit ProgramFixture(const char *manifest) {
        auto package = s::load_package(manifest);
        require(bool(package), package ? "" : package.error());
        auto parsed = s::parameter_values(*package);
        require(bool(parsed), parsed ? "" : parsed.error());
        values = *parsed;
        std::string error;
        const bool ready = program.initialize_window(std::move(*package), values, error, eglGetProcAddress);
        require(ready, "program initialize: " + error);
    }
};

struct TickReference {
    ClothFlutter native;
    Box capture{};
};
struct TrackResult {
    ClothFlutter native;
    Box capture{};
    std::vector<std::uint8_t> pixels;
    std::uint64_t accepted_serial = 0;
    std::vector<std::uint8_t> accepted_pixels;
    unsigned draws = 0;
};

HyprimateWindowObservationV1 wire_for(std::uint64_t tick, s::Event event, Box capture, Box previous,
    double delta, double elapsed, bool first, bool motion, bool from_open) {
    auto wire = observation(tick, capture, previous, motion);
    wire.event = event == s::Event::Open ? HYPRIMATE_OPEN : event == s::Event::Close ? HYPRIMATE_CLOSE :
        event == s::Event::Resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE;
    wire.previous_event = from_open ? static_cast<std::uint32_t>(HYPRIMATE_OPEN) : HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    wire.flags = HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | (first ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
    if (event == s::Event::Open) wire.flags |= HYPRIMATE_WINDOW_OPEN_ENABLED;
    if (event == s::Event::Close) wire.flags |= HYPRIMATE_WINDOW_DYING;
    if (event == s::Event::Move || event == s::Event::Resize)
        wire.flags |= HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            (event == s::Event::Resize ? HYPRIMATE_WINDOW_RESIZE_HELD : HYPRIMATE_WINDOW_MOVE_HELD);
    if (event == s::Event::Resize && motion) wire.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
    if (event == s::Event::Open || event == s::Event::Close) {
        wire.edge = HYPRIMATE_WINDOW_EDGE_BOTTOM;
        wire.edge_frame[0] = 1;
    }
    wire.delta_s = delta;
    wire.event_elapsed_s = elapsed;
    wire.requested_duration_s = 1.4;
    return wire;
}

void check_synthetic_codec() {
    std::vector<rec::Frame> frames;
    Box current = REST;
    for (const auto event : {s::Event::Open, s::Event::Move, s::Event::Resize, s::Event::Close}) {
        const auto previous = current;
        const bool motion = event == s::Event::Move || event == s::Event::Resize;
        if (motion) { current.x += .5; current.y += .25; }
        if (event == s::Event::Resize) { current.w += 1; current.h += .5; }
        auto input = wire_for(frames.size() + 1, event, current, previous, SLICE, SLICE, true, motion, false);
        input.flags |= HYPRIMATE_WINDOW_POINTER_VALID;
        input.pointer[0] = input.body[0] + 10; input.pointer[1] = input.body[1] + 20;
        if (motion) {
            input.motion_flags |= HYPRIMATE_WINDOW_PRESENTED_GEOMETRY |
                HYPRIMATE_WINDOW_SELECTED_MOTION_ACTIVE;
            box_wire(input.presented_body, current);
            box_wire(input.previous_presented_body, previous);
        }
        frames.push_back({input, {1280, 960}, 1});
    }
    const auto text = rec::encode(frames);
    const auto decoded = rec::decode(text);
    require(rec::encode(decoded) == text, "synthetic input codec round trip");
    require(rec::device_point(10, 20, 2, {1280, 960}, 1) == std::array{920.0, 20.0},
        "device scale and output transform order");
    const auto rejects = [](rec::Json data) {
        try { (void)rec::decode(data.dump()); } catch (const std::exception &) { return true; }
        return false;
    };
    const auto original = rec::Json::parse(text);
    auto bad = original; bad["version"] = 2; require(rejects(bad), "recording accepted unknown version");
    bad = original; bad["frames"][1]["tick"] = 1; require(rejects(bad), "recording accepted duplicate tick");
    bad = original; bad["frames"][1]["body"][2] = 0; require(rejects(bad), "recording accepted empty body");
    bad = original; bad["frames"][1]["flags"] = 0x80000000u; require(rejects(bad), "recording accepted unknown flag");
    bad = original; bad["frames"][1]["pointer"] = {1, 2}; bad["frames"][1]["flags"] = 0;
    require(rejects(bad), "recording accepted unavailable nonzero pointer");
    bad = original; bad["frames"][1]["sample_s"] = -1; require(rejects(bad), "recording accepted negative sample");
    bad = original; bad["frames"][1]["output_transform"] = 8; require(rejects(bad), "recording accepted bad transform");
    bad = original; bad["frames"][1]["motion_flags"] = HYPRIMATE_WINDOW_TRANSLATED;
    require(rejects(bad), "recording accepted unavailable motion");
}

// Compare the recognizable specimen, not exact solver folds or raster edges.
void compare_appearance(const std::vector<std::uint8_t> &native,
    const std::vector<std::uint8_t> &package, s::Event event, std::uint64_t tick,
    std::uint64_t pose_tick, const ClothFlutter &native_state, bool allow_previsible = false) {
    std::size_t intersection = 0, union_pixels = 0, native_pixels = 0, package_pixels = 0;
    std::array<std::uint64_t, 4> native_sum{}, package_sum{};
    for (std::size_t i = 0; i < native.size(); i += 4) {
        const bool a = native[i + 3] > 2, b = package[i + 3] > 2;
        native_pixels += a; package_pixels += b;
        intersection += a && b; union_pixels += a || b;
        for (unsigned channel = 0; channel < 4; ++channel) {
            native_sum[channel] += native[i + channel];
            package_sum[channel] += package[i + channel];
        }
    }
    if (allow_previsible && native_pixels <= 32 && package_pixels <= 32) return;
    if (!(native_pixels > 32 && package_pixels > 32 && union_pixels &&
        intersection * 2 >= union_pixels)) {
        std::fprintf(stderr, "silhouette: event=%u tick=%llu pose_tick=%llu active=%d closed=%d opacity=%.9g "
            "native_pixels=%zu package_pixels=%zu intersection=%zu union=%zu\n",
            static_cast<unsigned>(event), static_cast<unsigned long long>(tick),
            static_cast<unsigned long long>(pose_tick), native_state.active(), native_state.closed(),
            native_state.opacity(), native_pixels, package_pixels, intersection, union_pixels);
        require(false, "specimen silhouette is blank or diverges");
    }
    for (unsigned channel = 0; channel < 4; ++channel) {
        const auto a = static_cast<double>(native_sum[channel]) / native_pixels;
        const auto b = static_cast<double>(package_sum[channel]) / package_pixels;
        require(std::abs(a - b) < 80, "specimen color or opacity diverges");
    }
}

void compare_continuity(const std::vector<std::uint8_t> &previous,
    const std::vector<std::uint8_t> &current) {
    std::uint64_t difference = 0;
    for (std::size_t i = 0; i < previous.size(); ++i)
        difference += static_cast<unsigned>(std::abs(int(previous[i]) - int(current[i])));
    require(difference < std::uint64_t{previous.size()} * 160, "specimen motion discontinuity");
}

std::vector<std::uint8_t> blur_shape_pixels() {
    std::vector<std::uint8_t> pixels(RGBA_BYTES);
    constexpr double radius = .24;
    for (unsigned y = 0; y < HEIGHT; ++y) for (unsigned x = 0; x < WIDTH; ++x) {
        const double u = double(x) / (WIDTH - 1), v = double(y) / (HEIGHT - 1);
        const double cx = std::clamp(u, radius, 1.0 - radius);
        const double cy = std::clamp(v, radius, 1.0 - radius);
        const bool inside = (u - cx) * (u - cx) + (v - cy) * (v - cy) <= radius * radius;
        const std::size_t offset = (std::size_t(y) * WIDTH + x) * 4;
        pixels[offset] = inside ? 192 : 0;
        pixels[offset + 1] = 13;
        pixels[offset + 2] = 241;
        pixels[offset + 3] = 255;
    }
    return pixels;
}

std::vector<std::uint8_t> transparent_glass_pixels() {
    std::vector<std::uint8_t> pixels(RGBA_BYTES);
    for (std::size_t offset = 0; offset < pixels.size(); offset += 4) {
        pixels[offset] = 231;
        pixels[offset + 1] = 17;
        pixels[offset + 2] = 197;
        pixels[offset + 3] = 0;
    }
    return pixels;
}

std::size_t vertex_at_uv(Vec2 wanted) {
    std::size_t closest = 0;
    double best = 1e9;
    for (std::size_t id = 0; id < SHEET_GRID_VERTICES; ++id) {
        const auto uv = sheet_uv(id);
        const double distance = (uv.x - wanted.x) * (uv.x - wanted.x) +
            (uv.y - wanted.y) * (uv.y - wanted.y);
        if (distance < best) { best = distance; closest = id; }
    }
    return closest;
}

std::array<int, 2> frame_pixel(const SheetFrame &frame, std::size_t id) {
    const auto &position = frame.position[id];
    return {static_cast<int>(std::lround(WIDTH * (.5 + position.x))),
        static_cast<int>(std::lround(HEIGHT * (.5 + position.y)))};
}

void verify_shape_matte(s::Instance &instance, Targets &targets, const SheetFrame &frame,
    std::uint64_t request_tick, std::uint64_t pose_tick, float opacity) {
    const auto shape_pixels = blur_shape_pixels();
    const auto glass_pixels = transparent_glass_pixels();
    struct SampleTextures {
        GLuint ids[2]{};
        SampleTextures() {
            glGenTextures(2, ids);
            for (const auto id : ids) {
                glBindTexture(GL_TEXTURE_2D, id);
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, HEIGHT);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
        }
        ~SampleTextures() { glDeleteTextures(2, ids); }
    } samples;
    const auto upload = [](GLuint texture, const std::vector<std::uint8_t> &pixels) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        require(glGetError() == GL_NO_ERROR, "shape matte fixture upload failed");
    };
    upload(samples.ids[0], shape_pixels);
    upload(samples.ids[1], glass_pixels);

    const s::Source shape{.texture = samples.ids[0], .width = WIDTH, .height = HEIGHT};
    const s::Source glass{.texture = samples.ids[1], .width = WIDTH, .height = HEIGHT};
    const s::WindowMatteTarget matte{
        .framebuffer = targets.native_shade_framebuffer, .texture = targets.native_shade, .shape = &shape};

    const auto inside_frame = [](const std::array<int, 2> &p) {
        return p[0] >= 0 && p[0] < static_cast<int>(WIDTH) &&
            p[1] >= 0 && p[1] < static_cast<int>(HEIGHT);
    };
    const auto center_id = vertex_at_uv({.5, .5});
    const auto center = frame_pixel(frame, center_id);
    require(inside_frame(center), "fractional-opacity Cloth center is outside the raster target");

    auto target = targets.dst();
    std::string error;
    const bool rendered = instance.render_window_pair(glass, target, s::WindowDrawMode::Replay,
        request_tick, &matte, error);
    const std::string detail = error.empty() ? "no renderer diagnostic" : error;
    require(rendered, "Cloth transparent-glass shape matte replay: " + detail);
    std::vector<std::uint8_t> pixels(RGBA_BYTES), color(RGBA_BYTES);
    read_rgba(targets.native_shade_framebuffer, pixels);
    read_rgba(targets.framebuffer, color);

    for (unsigned y = 0; y < HEIGHT; ++y) for (unsigned x = 0; x < WIDTH; ++x) {
        const std::size_t offset = (std::size_t(y) * WIDTH + x) * 4;
        require(color[offset + 3] == 0, "transparent Cloth source unexpectedly contributed color alpha");
        require(pixels[offset] == pixels[offset + 1] && pixels[offset] == pixels[offset + 2] &&
                pixels[offset] == pixels[offset + 3],
            "Cloth shape red coverage was tinted by lighting, source RGB, or alpha");
    }

    const int expected = static_cast<int>(std::lround(192.0 * opacity));
    bool opacity_witness = false;
    for (int y = center[1] - 3; y <= center[1] + 3; ++y) for (int x = center[0] - 3; x <= center[0] + 3; ++x) {
        if (x < 0 || x >= static_cast<int>(WIDTH) || y < 0 || y >= static_cast<int>(HEIGHT)) continue;
        const auto offset = (std::size_t(y) * WIDTH + x) * 4;
        opacity_witness |= std::abs(int(pixels[offset]) - expected) <= 2;
    }
    require(opacity_witness, "Cloth matte did not preserve selected animation opacity");

    bool corner_checked = false;
    constexpr std::array<Vec2, 4> corners{{{1.0 / 24.0, 1.0 / 24.0},
        {23.0 / 24.0, 1.0 / 24.0}, {1.0 / 24.0, 23.0 / 24.0}, {23.0 / 24.0, 23.0 / 24.0}}};
    for (const auto uv : corners) {
        const auto point = frame_pixel(frame, vertex_at_uv(uv));
        if (!inside_frame(point) || point[0] < 2 || point[1] < 2 ||
            point[0] + 2 >= static_cast<int>(WIDTH) || point[1] + 2 >= static_cast<int>(HEIGHT)) continue;
        for (int y = point[1] - 2; y <= point[1] + 2; ++y) for (int x = point[0] - 2; x <= point[0] + 2; ++x) {
            const auto offset = (std::size_t(y) * WIDTH + x) * 4;
            require(pixels[offset] == 0, "Cloth rounded source corner hole filled in the shape matte");
        }
        corner_checked = true;
        break;
    }
    require(corner_checked, "fractional-opacity Cloth pose had no visible rounded-corner witness");
    const auto *committed = instance.window_pose(s::WindowPoseSelection::Committed);
    require(committed && committed->tick == request_tick && committed->frame.tick == pose_tick,
        "Cloth paired matte changed the selected worker pose");
}

TrackResult drive(s::Instance &instance, const s::Values &values, hyprimate::wasm::WindowWorkerPool &pool,
    Targets &targets, NativeSheetRenderer &renderer, ClothFlutter &native, s::Event event,
    Box start, std::uint64_t &tick, unsigned stop_after_draws, bool from_open,
    const std::vector<std::uint8_t> *expected_first = nullptr, bool prepared_first = false,
    bool accept_every = true, bool held_fade = false) {
    const bool motion = event == s::Event::Move || event == s::Event::Resize;
    ClothMovementParams material{.strength = static_cast<double>(.65F), .flutter = .5,
        .shading = static_cast<double>(.7F), .variation = .5};
    std::vector<TickReference> references;
    references.resize(static_cast<std::size_t>(tick + LIMIT + 1));
    std::vector<std::uint8_t> actual(RGBA_BYTES), expected(RGBA_BYTES);
    TrackResult result;
    result.capture = start;
    if (prepared_first) {
        require(tick > 0, "prepared first worker tick is missing");
        references[static_cast<std::size_t>(tick)] = {native, start};
    }
    bool drawn = false, complete = false;
    bool visible = false;
    bool visible_close_motion = false;
    double elapsed = 0;
    bool shape_mask_checked = false;
    for (unsigned iteration = 0; iteration < LIMIT; ++iteration) {
        const bool first = iteration == 0 && !prepared_first;
        if (playback_enabled && (playback_index == playback_inputs.size() ||
            playback_inputs[playback_index].input.event != static_cast<unsigned>(event))) break;
        const Box previous = result.capture;
        if (!playback_enabled && motion) {
            if (held_fade && event == s::Event::Resize) {
                // Drag the top-left corner while the bottom-right stays fixed.
                result.capture.x -= 2;
                result.capture.y -= 1;
                result.capture.w += 2;
                result.capture.h += 1;
                require(result.capture.x + result.capture.w == REST.x + REST.w &&
                    result.capture.y + result.capture.h == REST.y + REST.h,
                    "held resize moved its opposite corner");
            } else {
                // Give the scratch-only case enough drag to leave its initially flat pose.
                result.capture.x += accept_every ? 1 : 6;
                result.capture.y += accept_every ? 1 : 3;
                if (event == s::Event::Resize) {
                    result.capture.w += 1;
                    result.capture.h += 1;
                }
            }
        }
        // BEGIN and the fixed Open relaxation quanta do not advance either
        // visible timeline. Captured clocks are independent of mailbox timing.
        const bool preparing_open = event == s::Event::Open &&
            iteration <= hyprimate::cloth_detail::OPEN_RELAX_STEPS;
        const double generated_delta = motion || (!first && !preparing_open &&
            (drawn || recording_enabled)) ? SLICE : 0;
        elapsed += generated_delta;
        auto input = synthetic_input(wire_for(tick + 1, event, result.capture, previous,
            generated_delta, elapsed, first, motion, from_open));
        require(input.tick > tick && input.tick <= 4096 && input.acquisition_seed == SEED &&
            input.scale == 1 && input.requested_duration_s == static_cast<double>(1.4),
            "unsupported Cloth playback input");
        require(bool(input.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) == first,
            "unexpected synthetic event entry");
        tick = input.tick;
        elapsed = input.event_elapsed_s;
        if (playback_enabled) result.capture = {input.capture[0], input.capture[1], input.capture[2], input.capture[3]};
        if (motion) {
            if (input.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) native.begin_movement(material, SEED,
                {input.motion_from_capture[0], input.motion_from_capture[1],
                 input.motion_from_capture[2], input.motion_from_capture[3]});
            native.update_movement(result.capture, input.delta_s);
            native.advance(input.delta_s);
            require(native.wait_for_snapshots(static_cast<int>(iteration / 2 + 2), 10), "motion snapshot timeout");
        } else if (input.delta_s > 0) {
            native.advance(input.delta_s);
        }
        if (references.size() <= tick) references.resize(static_cast<std::size_t>(tick + 1));
        references[static_cast<std::size_t>(tick)] = {native, result.capture};
        HyprimateWindowStepResultV1 step{};
        std::string error;
        require(instance.observe_window(input, values, step, error), "observe: " + error);
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        input.delta_s = 0;
        s::Frame frame{};
        frame.tick = tick;
        frame.seed = SEED;
        frame.event = event;
        frame.width = static_cast<float>(result.capture.w);
        frame.height = static_cast<float>(result.capture.h);
        frame.scale = 1;
        frame.duration = 1.4F;
        const auto status = instance.project_worker_window(input, frame, error);
        require(status != s::WindowProjectStatus::Error, "project: " + error);
        if (status == s::WindowProjectStatus::Complete) { complete = true; break; }
        const bool authorized = instance.authorize_worker_window(tick, pool, error);
        require(authorized, "authorize: " + error);
        if (status == s::WindowProjectStatus::Staged) {
            const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->frame.tick < references.size(), "invalid receipt provenance");
            const auto pose_tick = staged->frame.tick;
            const auto &reference = references[static_cast<std::size_t>(staged->frame.tick)];
            SheetFrame native_frame;
            reference.native.frame({result.capture.w, result.capture.h}, native_frame);
            const bool ok = instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Owner, tick, error);
            require(ok, "owner draw: " + error);
            read_rgba(targets.framebuffer, actual);
            renderer.render(native_frame, static_cast<float>(reference.native.opacity()), material.shading > 0, targets);
            read_rgba(targets.native_output_framebuffer, expected);
            bool shape_visible = false;
            std::size_t shape_visible_pixels = 0;
            for (std::size_t i = 3; i < actual.size() && shape_visible_pixels <= 32; i += 4)
                if (actual[i] > 2 && ++shape_visible_pixels > 32) shape_visible = true;
            if (!shape_mask_checked && event == s::Event::Open && shape_visible &&
                reference.native.opacity() > .15 && reference.native.opacity() < .9) {
                verify_shape_matte(instance, targets, native_frame, tick, pose_tick,
                    static_cast<float>(reference.native.opacity()));
                shape_mask_checked = true;
            }
            if ((!drawn || accept_every) &&
                (event == s::Event::Move || event == s::Event::Resize || event == s::Event::Open)) {
                result.accepted_serial = instance.window_worker_serial(false);
                if (!drawn && motion) {
                    const auto unaccepted = instance.retire_window_worker_for_close(result.accepted_serial);
                    require(unaccepted.serial == 0 && unaccepted.bytes.empty(),
                        "scratch-only raster acquired scene acceptance");
                }
                if (best_effort_close && motion) {
                    // Live best-effort acceptance: the presentation is noted and
                    // confirmed without scene-accepting the raster. Retirement
                    // must refuse until acceptance is aligned (see below).
                    require(instance.note_owner_draw(result.accepted_serial, 1, tick) &&
                        instance.confirm_presented(result.accepted_serial, 1, tick,
                            s::PresentationProvenance::BestEffort), "best-effort presentation confirmation");
                } else {
                    require(instance.accept_window_worker_raster(result.accepted_serial),
                        "scene-acceptance gate rejected the selected raster");
                    require(instance.note_owner_draw(result.accepted_serial, 1, tick) &&
                        instance.confirm_presented(result.accepted_serial, 1, tick,
                            s::PresentationProvenance::Exact), "presentation confirmation");
                }
                result.accepted_pixels = actual;
            }
            // A sub-two-pixel strip at the capture boundary can rasterize to
            // the same zero coverage as a fully outside sheet. Only the
            // blank/blank arm below may use this geometric visibility margin;
            // one-sided or premature interior blanks remain hard failures.
            const double margin_x = 2.0 / result.capture.w, margin_y = 2.0 / result.capture.h;
            const bool outside = native_frame.max_position.x <= -.5 + margin_x ||
                native_frame.min_position.x >= .5 - margin_x ||
                native_frame.max_position.y <= -.5 + margin_y ||
                native_frame.min_position.y >= .5 - margin_y;
            compare_appearance(expected, actual, event, tick, staged->frame.tick, reference.native,
                (event == s::Event::Open && !visible) ||
                (event == s::Event::Close && (outside || (held_fade && drawn))));
            for (std::size_t i = 3, pixels = 0; i < actual.size() && !visible; i += 4)
                if (actual[i] > 2 && ++pixels > 32) visible = true;
            if (held_fade && event == s::Event::Close && drawn && !visible_close_motion &&
                expected_first && reference.native.opacity() > .5) {
                std::size_t shifted = 0, covered = 0;
                for (std::size_t i = 3; i < actual.size(); i += 4) {
                    const bool shown = actual[i] > 2;
                    shifted += shown != ((*expected_first)[i] > 2);
                    covered += shown;
                }
                visible_close_motion = shifted > 32 && covered > 32;
            }
            if (drawn) compare_continuity(result.pixels, actual);
            if (!drawn && expected_first) require(actual == *expected_first, "first Close is not the drawn predecessor");
            result.native = reference.native;
            result.pixels = actual;
            ++result.draws;
            drawn = true;
            if (!recording_enabled && !playback_enabled && stop_after_draws && result.draws >= stop_after_draws) break;
        }
        // The input schedule does not depend on mailbox readiness.
        if (recording_enabled && iteration + 1 >=
            (event == s::Event::Open ? 120U : motion ? 24U : 12U)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    require(result.draws > 0, "worker produced no owner draws");
    require(event != s::Event::Open || visible, "Open never reached a visible native/package pose");
    require(event != s::Event::Open || shape_mask_checked,
        "Open missed a visible fractional-opacity shape matte pose");
    if (!stop_after_draws) require(complete, "worker did not complete");
    if (held_fade && event == s::Event::Close) {
        require(visible && result.draws > 1 && visible_close_motion,
            "held-fade Close lacked visible motion");
    }
    std::printf("event=%u poses=%u complete=%d\n", static_cast<unsigned>(event), result.draws, complete);
    return result;
}
bool same_window_pose(const s::WindowPose &left, const s::WindowPose &right) {
    const auto &a = left.frame;
    const auto &b = right.frame;
    if (left.tick != right.tick || a.tick != b.tick || a.seed != b.seed || a.event != b.event ||
        a.progress != b.progress || a.elapsed != b.elapsed || a.delta != b.delta ||
        a.duration != b.duration || a.width != b.width || a.height != b.height ||
        a.scale != b.scale || a.pointer_x != b.pointer_x || a.pointer_y != b.pointer_y ||
        a.pointer_valid != b.pointer_valid || a.fullscreen != b.fullscreen ||
        a.geometry != b.geometry || a.previous_geometry != b.previous_geometry ||
        a.velocity != b.velocity || a.direction != b.direction || a.held != b.held ||
        a.settling != b.settling || a.window_body != b.window_body ||
        a.window_goal_body != b.window_goal_body || a.window_cursor != b.window_cursor ||
        a.drag_velocity != b.drag_velocity || a.window_cursor_valid != b.window_cursor_valid ||
        a.drag_velocity_valid != b.drag_velocity_valid || left.pose.progress != right.pose.progress ||
        left.pose.flags != right.pose.flags)
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        if (left.pose.bounds[i] != right.pose.bounds[i] || left.pose.clip[i] != right.pose.clip[i])
            return false;
    }
    return true;
}

struct IsolatedRasterSource {
    GLuint texture = 0;

    explicit IsolatedRasterSource(std::uint8_t opacity = 255) {
        std::vector<std::uint8_t> pixels(RGBA_BYTES);
        for (unsigned y = 0; y < HEIGHT; ++y) {
            for (unsigned x = 0; x < WIDTH; ++x) {
                const std::size_t offset = (static_cast<std::size_t>(y) * WIDTH + x) * 4;
                // Premultiply an opaque asymmetric window by synthetic native opacity.
                pixels[offset] = static_cast<std::uint8_t>((230 - 170 * y / (HEIGHT - 1)) * opacity / 255);
                pixels[offset + 1] = static_cast<std::uint8_t>((18 + 190 * x / (WIDTH - 1)) * opacity / 255);
                pixels[offset + 2] = static_cast<std::uint8_t>(
                    (32 + 160 * (x + y) / (WIDTH + HEIGHT - 2)) * opacity / 255);
                pixels[offset + 3] = opacity;
            }
        }
        glGenTextures(1, &texture);
        require(texture != 0, "could not allocate isolated predecessor source");
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, HEIGHT);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    ~IsolatedRasterSource() {
        if (texture) glDeleteTextures(1, &texture);
    }

    s::Source source() const { return {texture, WIDTH, HEIGHT}; }
};

struct TargetSourceOverride {
    Targets &targets;
    GLuint original;

    TargetSourceOverride(Targets &targets, GLuint source) : targets(targets), original(targets.source) {
        targets.source = source;
    }
    ~TargetSourceOverride() { targets.source = original; }
};

void replay_retired_predecessor(s::Instance &instance, s::Program &close_program,
    const s::Values &close_values, const std::array<Box, 2> &close_obstacles,
    const HyprimateWindowWorkerObstaclesV3 &wire_close_obstacles,
    hyprimate::wasm::WindowWorkerPool &pool, Targets &targets, NativeSheetRenderer &renderer,
    ClothFlutter &native, s::Event predecessor, const Box &capture,
    const std::vector<std::uint8_t> &predecessor_pixels, bool retired_only, std::uint64_t last_tick,
    bool held_fade = false) {
    require(predecessor == s::Event::Move || predecessor == s::Event::Resize,
        "retired predecessor must be Move or Resize");
    SheetFrame native_frame;
    native.frame({capture.w, capture.h}, native_frame);
    if (held_fade) {
        SheetFrame flat;
        flat_sheet(flat);
        double displacement = 0;
        for (std::size_t i = 0; i < native_frame.position.size(); ++i) {
            displacement = std::max(displacement, std::abs(native_frame.position[i].x - flat.position[i].x));
            displacement = std::max(displacement, std::abs(native_frame.position[i].y - flat.position[i].y));
        }
        require(displacement > .001, "held predecessor is not visibly deformed");
        std::size_t partial_pixels = 0;
        for (std::size_t i = 3; i < predecessor_pixels.size(); i += 4)
            partial_pixels += predecessor_pixels[i] > 2 && predecessor_pixels[i] < 255;
        require(partial_pixels > 32, "held predecessor lacks a visible translucent source");
    }
    const auto *committed = instance.window_pose(s::WindowPoseSelection::Committed);
    const auto accepted_serial = instance.window_worker_serial(false);
    require(committed && accepted_serial != 0, "accepted motion pose or serial is missing");
    const s::WindowPose accepted_pose = *committed;
    if (best_effort_close) {
        const auto refused = instance.retire_window_worker_for_close(accepted_serial);
        require(refused.serial == 0 && refused.bytes.empty(),
            "best-effort-only acceptance acquired motion retirement authority");
        require(instance.accept_window_worker_raster(accepted_serial),
            "best-effort predecessor could not align scene acceptance for retirement");
    }


    const auto wrong_serial = accepted_serial ^ 1ULL;
    const auto wrong_handoff = instance.retire_window_worker_for_close(wrong_serial);
    require(wrong_handoff.serial == 0 && wrong_handoff.bytes.empty(),
        "wrong serial acquired motion retirement authority");
    require(instance.retired_window_pose(accepted_serial) == nullptr &&
        instance.window_pose(s::WindowPoseSelection::Committed) == committed,
        "wrong serial retired the accepted motion pose");

    const auto handoff = instance.retire_window_worker_for_close(accepted_serial);
    require(handoff.serial == accepted_serial && handoff.bytes.size() == 78008,
        "accepted motion retirement did not return its exact Close handoff");
    const auto *retired_pose = instance.retired_window_pose(accepted_serial);
    require(retired_pose && same_window_pose(*retired_pose, accepted_pose),
        "retired motion pose differs from the previously accepted pose");
    require(instance.retired_window_pose(wrong_serial) == nullptr,
        "retired pose accepted a different serial");
    require(instance.window_pose(s::WindowPoseSelection::Committed) == nullptr &&
        instance.window_pose(s::WindowPoseSelection::Staged) == nullptr &&
        instance.window_worker_serial(false) == 0,
        "retired instance retained an ordinary live pose or worker serial");

    s::Instance close_instance;
    std::string error;
    require(close_instance.initialize(close_program, WIDTH, HEIGHT, error), "close instance: " + error);
    require(close_instance.set_window_obstacles(wire_close_obstacles), "Close obstacle snapshot");
    require(close_instance.set_window_handoff(handoff.bytes, handoff.serial), "Close handoff");

    std::uint64_t close_tick = last_tick + 1;
    auto input = synthetic_input(wire_for(close_tick, s::Event::Close, capture, capture, 0, 0, true, false, false));
    require(input.tick > last_tick && input.tick <= 4096 && input.acquisition_seed == SEED &&
        input.capture[0] == capture.x && input.capture[1] == capture.y &&
        input.capture[2] == capture.w && input.capture[3] == capture.h,
        "Close playback does not match the accepted predecessor");
    close_tick = input.tick;
    HyprimateWindowStepResultV1 step{};
    require(close_instance.observe_window(input, close_values, step, error), "Close observe: " + error);
    input.phase = HYPRIMATE_WINDOW_PROJECT;
    input.delta_s = 0;
    s::Frame frame{};
    frame.tick = close_tick;
    frame.seed = SEED;
    frame.event = s::Event::Close;
    frame.width = static_cast<float>(capture.w);
    frame.height = static_cast<float>(capture.h);
    frame.scale = 1;
    frame.duration = 1.4F;
    const auto status = close_instance.project_worker_window(input, frame, error);
    require(status == s::WindowProjectStatus::Awaiting,
        "new Close did not begin without polling a result: " + error);
    const bool close_authorized = close_instance.authorize_worker_window(close_tick, pool, error);
    require(close_authorized, "Close authorize: " + error);

    IsolatedRasterSource isolated;
    require(isolated.texture != targets.source && glIsTexture(isolated.texture),
        "retired draw source is not an independent GLES texture");
    const auto source = isolated.source();
    auto target = targets.dst();
    const auto scratch_bytes = std::uint64_t{target.width} * target.height * 4;
    target.window_scratch = s::WindowScratch{target.width, target.height, scratch_bytes};
    require(instance.fits_window_output(target.width, target.height, scratch_bytes),
        "existing replay target does not fit the retired output budget");

    require(!instance.render_retired_window(source, target, wrong_serial,
        static_cast<unsigned>(capture.w), static_cast<unsigned>(capture.h), error),
        "retired draw accepted a different serial");
    require(!instance.render_retired_window(source, target, accepted_serial, 0,
        static_cast<unsigned>(capture.h), error),
        "retired draw accepted an invalid presentation extent");
    auto wrong_target = target;
    wrong_target.window_scratch = s::WindowScratch{
        target.width - 1, target.height, std::uint64_t{target.width - 1} * target.height * 4};
    require(!instance.render_retired_window(source, wrong_target, accepted_serial,
        static_cast<unsigned>(capture.w), static_cast<unsigned>(capture.h), error),
        "retired draw escaped its target scratch extent");

    const auto uploads = instance.statistics().upload_bytes;
    const auto guest_calls = instance.wasm_statistics().host_calls;
    probe::uploads.clear();
    probe::capture = true;
    const bool rendered = instance.render_retired_window(source, target, accepted_serial,
        static_cast<unsigned>(capture.w), static_cast<unsigned>(capture.h), error);
    probe::capture = false;
    require(rendered, "retired predecessor draw: " + error);
    require(probe::uploads.empty() && instance.statistics().upload_bytes == uploads &&
        instance.wasm_statistics().host_calls == guest_calls,
        "retired replay uploaded data or updated guest state");
    require(handoff.serial == accepted_serial && handoff.bytes.size() == 78008,
        "retired raster replay consumed the Close handoff");

    const auto *still_retired = instance.retired_window_pose(accepted_serial);
    require(still_retired && same_window_pose(*still_retired, accepted_pose),
        "retired replay changed its saved pose");
    require(!instance.render_window(source, target, s::WindowDrawMode::Owner, accepted_pose.tick, error) &&
        instance.window_pose(s::WindowPoseSelection::Committed) == nullptr,
        "retired instance accepted an ordinary live draw");

    std::vector<std::uint8_t> actual(RGBA_BYTES), expected(RGBA_BYTES);
    read_rgba(targets.framebuffer, actual);
    {
        TargetSourceOverride override(targets, isolated.texture);
        renderer.render(native_frame, static_cast<float>(native.opacity()), true, targets);
    }
    read_rgba(targets.native_output_framebuffer, expected);
    compare_appearance(expected, actual, predecessor, last_tick, accepted_pose.tick, native);
    require(instance.render_retired_window(targets.src(), target, accepted_serial,
        static_cast<unsigned>(capture.w), static_cast<unsigned>(capture.h), error),
        "accepted raster replay: " + error);
    read_rgba(targets.framebuffer, actual);
    require(actual == predecessor_pixels, "accepted pose did not reraster exactly");
    constexpr ClothParams params{.duration = 1.4, .flutter = .5, .shading = static_cast<double>(.7F)};
    native.begin(Transition::Close, params, SEED ^ 0xabcdef1234567890ULL, capture, close_obstacles,
        ClothCloseGeometry{Edge::Bottom, SCREEN});
    require(native.wait_for_recording(), "native interrupted Close recording");

    drive(close_instance, close_values, pool, targets, renderer, native, s::Event::Close,
        capture, close_tick, retired_only ? 2U : 0U, false, &predecessor_pixels, true, true, held_fade);
    if (held_fade) {
        require(close_instance.window_pose(s::WindowPoseSelection::Committed) == nullptr,
            "completed Close retained a drawable pose");
        instance.release();
        require(instance.retired_window_pose(accepted_serial) == nullptr,
            "released predecessor retained its retired pose");
        glBindFramebuffer(GL_FRAMEBUFFER, targets.framebuffer);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        read_rgba(targets.framebuffer, actual);
        require(std::all_of(actual.begin(), actual.end(), [](auto byte) { return byte == 0; }),
            "could not clear retired target");
        require(!instance.render_retired_window(targets.src(), target, accepted_serial,
            static_cast<unsigned>(capture.w), static_cast<unsigned>(capture.h), error),
            "released predecessor accepted a stale redraw");
        require(!close_instance.render_window(targets.src(), targets.dst(),
            s::WindowDrawMode::Replay, close_tick, error), "completed Close accepted a stale redraw");
        read_rgba(targets.framebuffer, expected);
        require(actual == expected, "stale retired redraw changed the cleared target");
        std::printf("held-fade predecessor=%s serial=%llu bridge=exact first_close=exact erasure=exact\n",
            predecessor == s::Event::Resize ? "resize" : "move",
            static_cast<unsigned long long>(accepted_serial));
    }
}


void run_case(const char *transition_manifest, const char *motion_manifest, s::Event predecessor,
    bool interrupt, bool retired_only = false, bool scratch_negative = false, bool held_fade = false) {
    ProgramFixture transition(transition_manifest);
    std::optional<ProgramFixture> motion;
    if (predecessor == s::Event::Move || predecessor == s::Event::Resize) motion.emplace(motion_manifest);
    s::Instance instance;
    std::string error;
    require(instance.initialize(motion ? motion->program : transition.program, WIDTH, HEIGHT, error), "instance: " + error);
    const std::array<Box, 2> open_obstacles{{
        {REST.x - 20, REST.y, 16, REST.h},
        {REST.x + REST.w + 4, REST.y + 10, 18, REST.h / 2},
    }};
    const std::array<Box, 2> close_obstacles{{
        {REST.x - 14, REST.y + 12, 10, REST.h},
        {REST.x, REST.y + REST.h + 8, REST.w, 20},
    }};
    const auto wire_obstacles = [](const auto &boxes) {
        HyprimateWindowWorkerObstaclesV3 wire{};
        wire.count = static_cast<std::uint32_t>(boxes.size());
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            wire.boxes[i][0] = boxes[i].x;
            wire.boxes[i][1] = boxes[i].y;
            wire.boxes[i][2] = boxes[i].w;
            wire.boxes[i][3] = boxes[i].h;
        }
        return wire;
    };
    if (!motion) require(instance.set_window_obstacles(wire_obstacles(open_obstacles)), "Open obstacles");
    auto pool = s::make_window_worker_pool();
    require(bool(pool), "worker pool");
    Targets targets;
    std::optional<IsolatedRasterSource> faded_source;
    std::optional<TargetSourceOverride> faded_override;
    if (held_fade) {
        // This is a retained premultiplied source at one synthetic opacity, not a fade timeline.
        faded_source.emplace(160);
        faded_override.emplace(targets, faded_source->texture);
    }
    NativeSheetRenderer renderer;
    ClothPhysics physics;
    ClothFlutter native;
    ClothParams params{.duration = 1.4, .flutter = .5, .shading = static_cast<double>(.7F)};
    std::uint64_t tick = 0;
    Box capture = REST;
    std::vector<std::uint8_t> predecessor_pixels;
    if (playback_enabled) {
        const auto &initial = playback_inputs.front().input.capture;
        capture = {initial[0], initial[1], initial[2], initial[3]};
        if (predecessor == s::Event::Move || predecessor == s::Event::Resize) {
            const auto &from = playback_inputs.front().input.motion_from_capture;
            capture = {from[0], from[1], from[2], from[3]};
        }
    }
    if (predecessor == s::Event::Open) {
        native.begin(Transition::Open, params, SEED ^ 0xabcdef1234567890ULL, capture, open_obstacles);
        require(native.wait_for_recording(), "native Open recording");
        auto opened = drive(instance, transition.values, *pool, targets, renderer, native,
            s::Event::Open, capture, tick, interrupt ? 24 : 0, false);
        if (!interrupt) return;
        native = opened.native;
        capture = opened.capture;
        predecessor_pixels = std::move(opened.pixels);
        const auto selected = instance.select_continuation();
        require(selected && instance.suspend_window_worker_for_drawn_close(selected),
            "suspend exact-presented Open checkpoint");
    } else if (motion) {
        auto moved = drive(instance, motion->values, *pool, targets, renderer, native,
            predecessor, capture, tick, scratch_negative ? 12U : retired_only ? 1U : 24U, false,
            nullptr, false, !scratch_negative, held_fade);
        native = moved.native;
        capture = moved.capture;
        if (scratch_negative) {
            const auto newer_serial = instance.window_worker_serial(false);
            require(moved.accepted_serial && newer_serial != moved.accepted_serial,
                "scratch-only draw did not replace the accepted serial");
            require(moved.accepted_pixels != moved.pixels, "scratch-only raster did not visibly change");
            require(!instance.accept_window_worker_raster(moved.accepted_serial),
                "a stale raster obtained scene acceptance");
            const auto refused = instance.retire_window_worker_for_close(moved.accepted_serial);
            require(refused.serial == 0 && refused.bytes.empty(),
                "scratch-only checkpoint displaced the earlier accepted handoff");
            instance.revoke_window_worker();
            return;
        }
        predecessor_pixels = std::move(moved.pixels);
        replay_retired_predecessor(instance, transition.program, transition.values, close_obstacles,
            wire_obstacles(close_obstacles), *pool, targets, renderer, native, predecessor,
            capture, predecessor_pixels, retired_only, tick, held_fade);
        return;
    }
    require(instance.set_window_obstacles(wire_obstacles(close_obstacles)), "Close obstacle snapshot");
    native.begin(Transition::Close, params, SEED ^ 0xabcdef1234567890ULL, capture, close_obstacles,
        ClothCloseGeometry{Edge::Bottom, SCREEN});
    require(native.wait_for_recording(), "native Close recording");
    drive(instance, transition.values, *pool, targets, renderer, native, s::Event::Close,
        capture, tick, (recording_enabled || playback_enabled) ? 2U : 0U,
        predecessor == s::Event::Open, interrupt ? &predecessor_pixels : nullptr);
}
}

int main(int argc, char **argv) try {
    const auto usage = [&] {
        std::fprintf(stderr, "usage: %s transition.json move.json resize.json [--require-es30] "
            "[--retired-only | --held-fade-close [--best-effort-close]] [--case open|move|resize] "
            "[--record-inputs PATH | --replay-inputs PATH]\n", argv[0]);
        return 2;
    };
    if (argc < 4) return usage();
    bool require_es30 = false, retired_only = false, held_fade = false;
    const char *record_path = nullptr, *replay_path = nullptr;
    std::optional<s::Event> selected_case;
    for (int i = 4; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--require-es30" && !require_es30) require_es30 = true;
        else if (option == "--retired-only" && !retired_only) retired_only = true;
        else if (option == "--held-fade-close" && !held_fade) held_fade = true;
        else if (option == "--best-effort-close" && !best_effort_close) { best_effort_close = true; held_fade = true; }
        else if (option == "--case" && !selected_case && i + 1 < argc) {
            const std::string_view name(argv[++i]);
            if (name == "open") selected_case = s::Event::Open;
            else if (name == "move") selected_case = s::Event::Move;
            else if (name == "resize") selected_case = s::Event::Resize;
            else return usage();
        }
        else if (option == "--record-inputs" && !record_path && !replay_path && i + 1 < argc)
            record_path = argv[++i];
        else if (option == "--replay-inputs" && !record_path && !replay_path && i + 1 < argc)
            replay_path = argv[++i];
        else return usage();
    }
    if (held_fade && (retired_only || selected_case || record_path || replay_path)) return usage();
    if (selected_case && !record_path && !replay_path) return usage();
    check_synthetic_codec();
    if (replay_path) {
        std::ifstream file(replay_path, std::ios::binary | std::ios::ate);
        require(bool(file), "cannot open synthetic playback");
        const auto length = file.tellg();
        require(length > 0 && length <= static_cast<std::streamoff>(rec::MaxBytes), "invalid playback size");
        std::string text(static_cast<std::size_t>(length), '\0');
        file.seekg(0);
        require(bool(file.read(text.data(), length)), "cannot read synthetic playback");
        playback_inputs = rec::decode(text);
        playback_enabled = true;
        const auto event = playback_inputs.front().input.event;
        std::optional<s::Event> inferred;
        if (event == HYPRIMATE_OPEN) inferred = s::Event::Open;
        else if (event == HYPRIMATE_MOVE) inferred = s::Event::Move;
        else if (event == HYPRIMATE_RESIZE) inferred = s::Event::Resize;
        require(inferred.has_value(), "unsupported synthetic predecessor event");
        require(!selected_case || selected_case == inferred, "synthetic playback case mismatch");
        selected_case = inferred;
    }
    recording_enabled = record_path != nullptr;
    gl_harness::CContext context(WIDTH, HEIGHT);
    require(context.valid(), "no GLES context");
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (require_es30) require(major == 3 && minor == 0, "requires actual GLES 3.0");
    std::printf("renderer=%s version=%s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    if (record_path || replay_path) {
        const auto predecessor = selected_case.value_or(s::Event::Move);
        run_case(argv[1], predecessor == s::Event::Resize ? argv[3] : argv[2],
            predecessor, true, predecessor != s::Event::Open);
        if (playback_enabled) require(playback_index == playback_inputs.size(), "unused synthetic playback frames");
        if (record_path) {
            const auto text = rec::encode(recorded_inputs);
            std::ofstream file(record_path, std::ios::binary | std::ios::trunc);
            require(bool(file) && bool(file.write(text.data(), static_cast<std::streamsize>(text.size()))),
                "cannot write synthetic recording");
        }
    } else if (held_fade) {
        run_case(argv[1], argv[2], s::Event::Move, true, false, false, true);
        run_case(argv[1], argv[3], s::Event::Resize, true, false, false, true);
    } else if (retired_only) {
        run_case(argv[1], argv[2], s::Event::Move, true, true);
        run_case(argv[1], argv[2], s::Event::Move, true, true, true);
        run_case(argv[1], argv[3], s::Event::Resize, true, true);
    } else {
        run_case(argv[1], argv[2], s::Event::Open, false);
        run_case(argv[1], argv[2], s::Event::Close, false);
        run_case(argv[1], argv[2], s::Event::Open, true);
        run_case(argv[1], argv[2], s::Event::Move, true);
        run_case(argv[1], argv[3], s::Event::Resize, true);
    }
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr, "Cloth transition replay: %s\n", error.what());
    return 1;
}
