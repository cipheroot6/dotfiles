// Reuse the independent native renderer and asymmetric source from the Move replay.
#include <iostream>
#define main cloth_move_replay_main
#include "ClothPackageReplay.cpp"
#undef main

namespace {
void resize_replay(const char *manifest, bool es30, float shading, float shine) {
    gl_harness::CContext context(WIDTH, HEIGHT);
    require(context.valid(), "no GLES context");
    GLint major{}, minor{};
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (es30 && (major != 3 || minor != 0)) throw std::runtime_error("requires actual GLES 3.0");
    auto loaded = s::load_package(manifest);
    require(bool(loaded), loaded ? "" : loaded.error());
    auto defaults = s::parameter_values(*loaded);
    require(bool(defaults), defaults ? "" : defaults.error());
    for (std::size_t i = 0; i < loaded->parameters.size(); ++i) {
        if (loaded->parameters[i].name == "shading") (*defaults)[i].numbers[0] = shading;
        if (loaded->parameters[i].name == "shine") (*defaults)[i].numbers[0] = shine;
    }
    auto value = [&](std::string_view name) {
        auto it = std::ranges::find(loaded->parameters, name, &s::Parameter::name);
        require(it != loaded->parameters.end(), "missing parameter");
        return (*defaults)[static_cast<std::size_t>(it - loaded->parameters.begin())].numbers[0];
    };
    const ClothMovementParams params{.strength = value("strength"), .flutter = value("flutter"),
        .shading = shading, .variation = value("variation"), .shine = shine,
        .springiness = value("springiness"), .gravity = value("gravity")};
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress), "program: " + error);
    s::Instance instance;
    require(instance.initialize(program, WIDTH, HEIGHT, error), "instance: " + error);
    Targets targets; NativeSheetRenderer native_renderer;
    auto pool = s::make_window_worker_pool();
    ClothPhysics physics;
    ClothFlutter native;
    Box capture = REST;
    constexpr unsigned TICKS = 24;
    std::vector<std::array<SheetFrame, 2>> reference(TICKS + 1);
    std::vector<float> opacity(TICKS + 1);
    std::vector<std::uint8_t> expected(RGBA_BYTES), actual(RGBA_BYTES);
    RenderErrors errors;
    unsigned compared = 0;
    std::uint64_t last_provenance = 0;
    unsigned last_aspect = 0;
    bool changed_extent_same_serial = false;
    for (unsigned tick = 1; tick <= TICKS; ++tick) {
        const Box previous = capture;
        capture.x += tick < 12 ? -4.25 : 4.25;
        capture.y += tick < 12 ? -2.125 : 2.125;
        const unsigned aspect = tick % 2;
        capture.w = aspect ? 640 : 620.375; capture.h = aspect ? 360 : 380.625;
        if (tick == 1) native.begin_movement(params, SEED, previous);
        native.update_movement(capture, DT); native.advance(DT);
        require(native.wait_for_snapshots(static_cast<int>(2 * tick + 2), 10),
            "native snapshot timeout at tick " + std::to_string(tick));
        native.frame({620.375, 380.625}, reference[tick][0]); native.frame({640, 360}, reference[tick][1]);
        opacity[tick] = static_cast<float>(native.opacity());
        auto wire = observation(tick, capture, previous, true);
        wire.scale = 1; // normalized v3 workers are scale-1 only
        wire.event = HYPRIMATE_RESIZE;
        wire.previous_event = tick == 1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT :
            static_cast<std::uint32_t>(HYPRIMATE_RESIZE);
        wire.flags &= ~HYPRIMATE_WINDOW_MOVE_HELD; wire.flags |= HYPRIMATE_WINDOW_RESIZE_HELD;
        wire.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(wire, *defaults, result, error), "observe: " + error);
        wire.phase = HYPRIMATE_WINDOW_PROJECT; wire.delta_s = 0;
        s::Frame frame{}; frame.tick = tick; frame.seed = SEED; frame.event = s::Event::Resize;
        frame.width = static_cast<float>(capture.w); frame.height = static_cast<float>(capture.h); frame.scale = 1;
        auto status = instance.project_worker_window(wire, frame, error);
        require(status != s::WindowProjectStatus::Error, "project: " + error);
        require(instance.authorize_worker_window(tick, *pool, error), "authorize: " + error);
        if (status == s::WindowProjectStatus::Staged || status == s::WindowProjectStatus::Committed) {
            auto *pose = instance.window_pose(status == s::WindowProjectStatus::Staged ?
                s::WindowPoseSelection::Staged : s::WindowPoseSelection::Committed);
            require(pose && pose->frame.tick <= tick && pose->frame.tick > 0, "missing pose provenance");
            const auto provenance = pose->frame.tick;
            changed_extent_same_serial |= provenance == last_provenance && aspect != last_aspect;
            last_provenance = provenance;
            last_aspect = aspect;
            probe::uploads.clear(); probe::capture = true;
            bool drawn = instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Owner, tick, error);
            probe::capture = false; require(drawn, "draw: " + error);
            // Before the CPU reference comparison, project a different authorized
            // extent while the freshly offered quantum is still in flight.
            if (compared >= 5 && !changed_extent_same_serial) {
                auto next = wire;
                next.tick = tick + 1; next.phase = HYPRIMATE_WINDOW_OBSERVE; next.delta_s = 0;
                next.motion_flags = 0;
                for (auto *box : {next.motion_from_body, next.motion_from_capture,
                                  next.motion_body, next.motion_capture})
                    std::fill(box, box + 4, 0.0);
                const unsigned other = 1 - aspect;
                next.capture[2] = next.body[2] = other ? 640 : 620.375;
                next.capture[3] = next.body[3] = other ? 360 : 380.625;
                HyprimateWindowStepResultV1 next_step{};
                require(instance.observe_window(next, *defaults, next_step, error), "second observe: " + error);
                next.phase = HYPRIMATE_WINDOW_PROJECT;
                auto next_frame = frame; next_frame.tick = next.tick;
                next_frame.width = static_cast<float>(next.capture[2]);
                next_frame.height = static_cast<float>(next.capture[3]);
                auto next_status = instance.project_worker_window(next, next_frame, error);
                require(next_status == s::WindowProjectStatus::Committed, "same serial not available at second extent");
                require(instance.authorize_worker_window(next.tick, *pool, error), "second authorization: " + error);
                const auto bytes_before = instance.statistics().upload_bytes;
                require(instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Owner, next.tick, error),
                    "changed-extent redraw: " + error);
                require(instance.statistics().upload_bytes == bytes_before, "changed-extent redraw uploaded");
                std::vector<std::uint8_t> second(RGBA_BYTES);
                read_rgba(targets.framebuffer, second);
                native_renderer.render(reference[provenance][other], opacity[provenance], shading > 0, targets);
                read_rgba(targets.native_output_framebuffer, expected);
                compare_rgba(expected, second, next.tick, shading > 0, errors);
                changed_extent_same_serial = true;
                ++compared;
                break;
            }
            read_rgba(targets.framebuffer, actual);
            native_renderer.render(reference[provenance][aspect], opacity[provenance], shading > 0, targets);
            read_rgba(targets.native_output_framebuffer, expected);
            compare_rgba(expected, actual, tick, shading > 0, errors);
            const auto before = instance.statistics().upload_bytes;
            require(instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Owner, tick, error), "redraw: " + error);
            require(instance.statistics().upload_bytes == before, "same serial uploaded again");
            require(!instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Replay, tick, error), "read-only replay accepted");
            require(instance.statistics().upload_bytes == before, "denied replay uploaded");
            std::vector<std::uint8_t> unchanged(RGBA_BYTES);
            read_rgba(targets.framebuffer, unchanged);
            require(unchanged == actual, "denied replay changed pixels");
            require(!instance.render_window(targets.src(), targets.dst(), s::WindowDrawMode::Owner, tick + 1, error),
                "stale owner receipt accepted");
            read_rgba(targets.framebuffer, unchanged);
            require(unchanged == actual && instance.statistics().upload_bytes == before,
                "stale owner receipt changed pixels or uploads");
            ++compared;
        }
        if (status != s::WindowProjectStatus::Staged)
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
    require(compared > 5, "too few resize poses");
    require(changed_extent_same_serial, "same serial did not redraw at a changed extent");
    std::cout << "resize shading=" << shading << " shine=" << shine << " compared=" << compared
              << " max-channel=" << errors.max_channel_error << " max-edge=" << errors.max_edge_pixels << '\n';
}
}
int main(int argc, char **argv) try {
    if (argc < 2 || argc > 3) return 2;
    bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    resize_replay(argv[1], es30, 0, 0);
    resize_replay(argv[1], es30, .7F, 0);
    resize_replay(argv[1], es30, .7F, .7F);
    return 0;
} catch (const std::exception &error) { std::cerr << "resize replay: " << error.what() << '\n'; return 1; }
