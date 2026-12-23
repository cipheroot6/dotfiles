// Opt-in same-context native material versus package qualification.
namespace {
    int run_smoke_qualification(int argc, char **argv, Harness &harness) try {
        using namespace smoke_package_replay;
        std::filesystem::path package_path, timing_json;
        for (int i = 2; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--package") {
                require(package_path.empty(), "package specified more than once");
                package_path = argv[++i];
            } else if (arg == "--timing-json") {
                require(timing_json.empty(), "timing JSON specified more than once");
                timing_json = argv[++i];
            } else if (arg == "--render-node" || arg == "--require-pci") {
                ++i;
            }
        }
        require(!package_path.empty() && package_path.is_absolute(), "qualification requires an absolute package path");
        require(!timing_json.empty(), "qualification requires a timing JSON path");
        const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
        require(renderer && version, "missing GL renderer/version");
        std::printf("GL_VERSION=%s GL_RENDERER=%s\n", version, renderer);
        std::ofstream timings;
        const auto json_string = [](std::ostream &out, std::string_view text) {
            static constexpr char hex[] = "0123456789abcdef";
            out << '"';
            for (const unsigned char c : text) {
                if (c == '"' || c == '\\') out << '\\' << char(c);
                else if (c < 0x20) out << "\\u00" << hex[c >> 4] << hex[c & 15];
                else out << char(c);
            }
            out << '"';
        };
        if (!timing_json.empty()) {
            timings.open(timing_json);
            require(bool(timings), "cannot open timing JSON " + timing_json.string());
            timings.precision(17);
            timings << "{\"unit\":\"ms\",\"backend\":{\"renderer\":";
            json_string(timings, renderer);
            timings << ",\"version\":";
            json_string(timings, version);
            timings << "},\"cold_scope\":\"not measured\","
                "\"diagnostics\":\"visual-only; no timings collected\","
                "\"timing_skipped\":true,\"package_pressure_iterations\":22,\"records\":[";
        }
        std::ostringstream visual_frames, lifecycle_results;
        visual_frames.precision(17);
        bool first_visual = true, first_lifecycle = true, policy_failed = false;
        unsigned total_frames = 0, total_empty = 0, total_terminal = 0;
        const auto visual = [&](std::string_view case_name, std::string_view checkpoint,
                                std::uint64_t tick, unsigned width, unsigned height,
                                std::string_view reference_kind, const FrameErrors &frame) {
            const bool native_reference = reference_kind == "native";
            const bool expected_empty = native_reference && frame.reference_nonzero_pixels == 0;
            const bool policy = frame.visual_policy_pass(native_reference);
            policy_failed |= !policy || !frame.legacy_visual_pass();
            ++total_frames;
            total_empty += expected_empty;
            if (!timings.is_open()) return;
            if (!first_visual) visual_frames << ',';
            first_visual = false;
            visual_frames << "{\"case\":";
            json_string(visual_frames, case_name);
            visual_frames << ",\"checkpoint\":";
            if (checkpoint.empty()) visual_frames << "null";
            else json_string(visual_frames, checkpoint);
            visual_frames << ",\"tick\":" << tick << ",\"width\":" << width << ",\"height\":" << height
                << ",\"reference_kind\":";
            json_string(visual_frames, reference_kind);
            visual_frames << ",\"channel_mean\":" << frame.mean()
                << ",\"pixel_max_mean\":" << frame.pixel_max_mean()
                << ",\"pixel_max_p99_9\":" << frame.percentile(999, 1000)
                << ",\"max_channel\":" << frame.maximum
                << ",\"fraction_pixels_gt_2\":" << frame.fraction_above(2)
                << ",\"fraction_pixels_gt_5\":" << frame.fraction_above(5)
                << ",\"fraction_pixels_gt_8\":" << frame.fraction_above(8)
                << ",\"reference_nonzero_pixels\":" << frame.reference_nonzero_pixels
                << ",\"expected_native_empty\":";
            if (!native_reference) visual_frames << "null,\"native_empty_exact\":null";
            else visual_frames << (expected_empty ? "true" : "false") << ",\"native_empty_exact\":"
                << (expected_empty && frame.maximum == 0 ? "true" : "false");
            visual_frames << ",\"legacy_gate_pass\":" << (frame.legacy_visual_pass() ? "true" : "false")
                << ",\"visual_policy_pass\":" << (policy ? "true" : "false") << '}';
        };
        const auto finish_json = [&] {
            if (!timings.is_open()) return;
            timings << "],\"visual_error_unit\":\"byte steps (1=1/255)\",\"visual_frames\":["
                << visual_frames.str() << "],\"lifecycle_results\":[" << lifecycle_results.str() << "]}\n";
            timings.close();
        };
        struct FinishJson {
            const decltype(finish_json) &finish;
            ~FinishJson() { finish(); }
        } finish_on_exit{finish_json};
        auto loaded = s::load_package(package_path.string());
        if (!loaded) fail("cannot load Smoke package: " + loaded.error());
        validate_package_contract(*loaded);
        auto values = s::parameter_values(*loaded);
        if (!values) fail("cannot read Smoke defaults: " + values.error());
        auto params = movement_parameters(*loaded, *values);
        s::Program program;
        std::string error;
        if (!program.initialize_window(std::move(*loaded), *values, error, eglGetProcAddress))
            fail("cannot initialize Smoke package: " + error);
        bool failed = false;
        std::puts("Offscreen CSmokeMaterial versus package owner render: synthetic opaque source, full-output RGBA8; no compositor clipping, blending, protected content or live capture.");
        std::printf("Legacy aggregate limits: channel mean<=%.3f, pixel p99.9<=%u, max<=%u (RGBA8 units); per-frame policy: pixel-max mean<=0.25, max<=8, fraction >5<=0.001, native-empty exact. Fractions >2/>8 are informational. Timing: SKIPPED.\n",
            FULL_MEAN_TOLERANCE, FULL_P99_TOLERANCE, FULL_MAX_TOLERANCE);
        for (const auto [width, height] : {std::pair{440U, 300U}, std::pair{1280U, 720U}}) {
            for (const auto event : {s::Event::Open, s::Event::Move, s::Event::Resize, s::Event::Close}) {
              for (const bool inset : {false, true}) {
                if (inset && event != s::Event::Open) continue;
                const char *name = event == s::Event::Open ? (inset ? "Open-inset" : "Open") : event == s::Event::Move ? "Move" :
                    event == s::Event::Resize ? "Resize" : "Close";
                auto &footprint = smoke_footprint::Recorder::get();
                if (footprint.enabled()) {
                    footprint.idle_control(8);
                    footprint.begin_case(std::string(name) + "@" + std::to_string(width) + "x" + std::to_string(height));
                }
                s::Instance instance;
                error.clear();
                {
                    auto probe = footprint.bracket(true);
                    if (!instance.initialize(program, width, height, error)) fail("cannot initialize instance: " + error);
                }
                CSmokeField field;
                struct Release {
                    CSmokeField &field;
                    ~Release() {
                        { auto probe = smoke_footprint::Recorder::get().bracket(false); field.release(); }
                        smoke_footprint::Recorder::get().end_case();
                    }
                } release{field};
                Smoke native;
                native.seed(ACQUISITION_SEED);
                SmokeParams scenario_params = params;
                if (event == s::Event::Open) scenario_params.turbulence = scalar(program.package(), *values, "cfg_transit_turbulence");
                OutputTarget native_output(width, height), candidate_output(width, height);
                const Box screen{.x = 0, .y = 0, .w = double(width), .h = double(height)};
                Box box = inset ? Box{.x = double(width / 10), .y = double(height / 10),
                    .w = double(width - 2 * (width / 10)), .h = double(height - 2 * (height / 10))}
                    : Box{.x = 0, .y = 0, .w = double(width), .h = double(height)};
                Image source_pixels = source_image(static_cast<int>(box.w), static_cast<int>(box.h));
                harness.upload(source_pixels, static_cast<int>(box.w), static_cast<int>(box.h));
                Image native_pixels, candidate_pixels;
                FrameErrors aggregate, original_aggregate;
                CaseSpanStatus frame_status, original_frame_status;
                double origin = 0;
                bool terminal = false;
                const bool lifecycle = event == s::Event::Open || event == s::Event::Close;
                unsigned rendered_frames = 0;
                std::uint64_t last_rendered_tick = 0;
                bool has_rendered_frame = false;
                std::optional<std::uint64_t> terminal_tick;
                unsigned natural_native_empty_frames = 0;
                bool lifecycle_reported = false;
                const auto report_lifecycle = [&] {
                    if (lifecycle_reported) return;
                    lifecycle_reported = true;
                    const bool staged = instance.window_pose(s::WindowPoseSelection::Staged) != nullptr;
                    const bool committed = instance.window_pose(s::WindowPoseSelection::Committed) != nullptr;
                    std::printf("%ux%u %s lifecycle completion-expected=%s completion-observed=%s natural-native-empty-close-frames=%u\n",
                        width, height, name, lifecycle ? "yes" : "no", terminal ? "yes" : "no",
                        natural_native_empty_frames);
                    if (!timings.is_open()) return;
                    if (!first_lifecycle) lifecycle_results << ',';
                    first_lifecycle = false;
                    lifecycle_results << "{\"case\":";
                    json_string(lifecycle_results, name);
                    lifecycle_results << ",\"event\":";
                    json_string(lifecycle_results, event == s::Event::Open ? "Open" : event == s::Event::Close ? "Close" :
                        event == s::Event::Move ? "Move" : "Resize");
                    lifecycle_results << ",\"width\":" << width << ",\"height\":" << height
                        << ",\"last_active_rendered_tick\":";
                    if (has_rendered_frame) lifecycle_results << last_rendered_tick;
                    else lifecycle_results << "null";
                    lifecycle_results << ",\"terminal_tick\":";
                    if (terminal_tick) lifecycle_results << *terminal_tick;
                    else lifecycle_results << "null";
                    lifecycle_results << ",\"completion_expected\":" << (lifecycle ? "true" : "false")
                        << ",\"completion_observed\":" << (terminal ? "true" : "false")
                        << ",\"native_active\":" << (native.active() ? "true" : "false")
                        << ",\"native_closed\":" << (native.closed() ? "true" : "false")
                        << ",\"native_closing\":" << (native.closing() ? "true" : "false")
                        << ",\"staged_pose_present\":" << (staged ? "true" : "false")
                        << ",\"committed_pose_present\":" << (committed ? "true" : "false")
                        << ",\"natural_native_empty_frame_count\":" << natural_native_empty_frames << '}';
                };
                struct ReportLifecycle {
                    const decltype(report_lifecycle) &report;
                    ~ReportLifecycle() { report(); }
                } report_lifecycle_on_exit{report_lifecycle};
                for (unsigned sample = 0; sample < (lifecycle ? 600U : 32U); ++sample) {
                    const Box previous = box;
                    if (event == s::Event::Move) box.x += 2;
                    if (event == s::Event::Resize) { box.x += 0.5; box.y += 0.5; box.w -= 1; box.h -= 1; }
                    // Native samples in texture pixels; the package samples the full source UV.
                    // A resized capture must therefore have matching texture dimensions.
                    if (event == s::Event::Resize) {
                        source_pixels = source_image(static_cast<int>(box.w), static_cast<int>(box.h));
                        harness.upload(source_pixels, static_cast<int>(box.w), static_cast<int>(box.h));
                    }
                    const auto motion = (event == s::Event::Move || event == s::Event::Resize)
                        ? std::optional{std::pair{previous, box}} : std::nullopt;
                    std::optional<hyprimate::EdgeFrame> edge;
                    if (event == s::Event::Close) edge = hyprimate::resolve_edge_frame(box, box, screen, {}, hyprimate::Edge::Bottom, true);
                    if (event == s::Event::Close) require(edge.has_value(), "cannot resolve Bottom Close edge");
                    const std::uint32_t flags = HYPRIMATE_WINDOW_OPEN_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                        ((event == s::Event::Move || event == s::Event::Resize) ? HYPRIMATE_WINDOW_MOVEMENT_ENABLED : 0) |
                        (event == s::Event::Close ? HYPRIMATE_WINDOW_DYING : 0) |
                        (sample == 0 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
                    const auto wire = make_observation(sample + 1, event, HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT, flags,
                        sample ? FRAME_SECONDS : 0, sample * FRAME_SECONDS, box, box, screen, motion,
                        ACQUISITION_SEED + 3, edge, event == s::Event::Open ? OPEN_SECONDS : CLOSE_SECONDS);
                    const auto state = observe_project(instance, native, scenario_params, *values, wire, origin, error);
                    if (state.terminal) {
                        terminal = true;
                        terminal_tick = state.tick;
                        ++total_terminal;
                        require(footprint.enabled() || (lifecycle && sample >= 32), "qualification scenario terminated before the original sampling window");
                        require(has_rendered_frame && last_rendered_tick + 1 == state.tick &&
                            !instance.window_pose(s::WindowPoseSelection::Staged) &&
                            !instance.window_pose(s::WindowPoseSelection::Committed),
                            "terminal qualification observation did not retire the last drawable receipt");
                        if (event == s::Event::Close)
                            require(native.closed() && !native.closing(),
                                "terminal qualification Close did not close the native model");
                        std::printf("%ux%u %s terminal tick=%llu elapsed=%.3f rendered=%u\n",
                            width, height, name, static_cast<unsigned long long>(state.tick),
                            wire.event_elapsed_s, rendered_frames);
                        break;
                    }
                    const SSmokeTarget native_target{.origin = {0, 0}, .source_pos = {box.x, box.y}, .source_size = {box.w, box.h}};
                    const s::Source source{.texture = harness.texture,
                        .width = static_cast<unsigned>(harness.texture_size.x),
                        .height = static_cast<unsigned>(harness.texture_size.y), .uv = {0.F, 0.F, 1.F, 1.F}};
                    const bool trace_draws = sample >= 32;
                    const auto target = package_target(box, candidate_output);
                    unsigned native_solver_draws = 0, package_solver_draws = 0;
                    bool counted_package_draws = false;
                    const auto draw_native = [&] {
                        native_output.clear();
                        harness.target = native_target;
                        harness.canvas = {double(width), double(height)};
                        std::optional<DrawTrace> draws;
                        if (trace_draws) draws.emplace(width, height);
                        auto probe = footprint.bracket(false);
                        require(harness.material.simulate(field, state.native_frame, native_target, harness.images()), "native simulation failed");
                        glBindFramebuffer(GL_FRAMEBUFFER, native_output.framebuffer);
                        glViewport(0, 0, width, height);
                        harness.material.draw(field, state.native_frame, native_target, harness.images());
                        native_solver_draws = draws ? draws->internal_draws : 0;
                        draws.reset();
                    };
                    const auto draw_package = [&] {
                        candidate_output.clear();
                        std::optional<DrawTrace> draws;
                        if (trace_draws) draws.emplace(width, height);
                        error.clear();
                        auto probe = footprint.bracket(true);
                        if (!instance.render_window(source, target, s::WindowDrawMode::Owner, state.tick, error)) fail("package render failed: " + error);
                        counted_package_draws = draws.has_value();
                        package_solver_draws = draws ? draws->internal_draws : 0;
                        draws.reset();
                    };
                    if (sample & 1U) { draw_package(); draw_native(); }
                    else { draw_native(); draw_package(); }
                    if (counted_package_draws) {
                        require(native_solver_draws == 27 && package_solver_draws == 27,
                            "native/package solver draw counts differ from their schedules at tick " + std::to_string(state.tick));
                    }
                    ++rendered_frames;
                    last_rendered_tick = state.tick;
                    has_rendered_frame = true;
                    read_frame(native_output, native_pixels);
                    read_frame(candidate_output, candidate_pixels);
                    const auto frame = frame_errors(native_pixels, candidate_pixels, width, 0, 0, width, height);
                    visual(name, {}, state.tick, width, height, "native", frame);
                    frame_status.add(frame, true);
                    if (sample < 32) original_frame_status.add(frame, true);
                    if (event == s::Event::Close && frame.reference_nonzero_pixels == 0)
                        ++natural_native_empty_frames;
                    aggregate.pixels += frame.pixels;
                    aggregate.channel_error += frame.channel_error;
                    aggregate.maximum = std::max(aggregate.maximum, frame.maximum);
                    for (std::size_t i = 0; i < aggregate.histogram.size(); ++i) aggregate.histogram[i] += frame.histogram[i];
                    if (sample < 32) {
                        original_aggregate.pixels += frame.pixels;
                        original_aggregate.channel_error += frame.channel_error;
                        original_aggregate.maximum = std::max(original_aggregate.maximum, frame.maximum);
                        for (std::size_t i = 0; i < original_aggregate.histogram.size(); ++i)
                            original_aggregate.histogram[i] += frame.histogram[i];
                    }
                }
                require(!lifecycle || terminal, "qualification lifecycle did not terminate within 600 frames");
                if (event == s::Event::Open)
                    std::printf("%ux%u %s interior-fast-path coverage unavailable: diagnostic hooks disabled\n", width, height, name);
                const auto fraction = [&](unsigned threshold) {
                    std::uint64_t count = 0;
                    for (unsigned i = threshold + 1; i < aggregate.histogram.size(); ++i) count += aggregate.histogram[i];
                    return double(count) / double(aggregate.pixels);
                };
                const bool original_visual_ok = original_aggregate.mean() <= FULL_MEAN_TOLERANCE &&
                    original_aggregate.percentile(999, 1000) <= FULL_P99_TOLERANCE &&
                    original_aggregate.maximum <= FULL_MAX_TOLERANCE;
                const bool visual_ok = original_visual_ok && aggregate.mean() <= FULL_MEAN_TOLERANCE && aggregate.percentile(999, 1000) <= FULL_P99_TOLERANCE && aggregate.maximum <= FULL_MAX_TOLERANCE;
                std::printf("  legacy_first32: max=%u mean=%.4f p99.9=%u legacy_first32_aggregate=%s %s\n",
                    original_aggregate.maximum, original_aggregate.mean(), original_aggregate.percentile(999, 1000),
                    original_visual_ok ? "PASS" : "FAIL", original_frame_status.format().c_str());
                std::printf("%ux%u %s: pixels max=%u mean=%.4f p99.9=%u >2=%.6f >8=%.6f legacy_aggregate=%s %s\n", width, height, name,
                    aggregate.maximum, aggregate.mean(), aggregate.percentile(999, 1000), fraction(2), fraction(8),
                    visual_ok ? "PASS" : "FAIL", frame_status.format().c_str());
                std::puts("  timing=SKIPPED");
                failed |= !visual_ok;
                report_lifecycle();
                { auto probe = footprint.bracket(true); instance.release(); }
              }
            }
        }
        program.release();
        std::printf("Qualification counts: frames=%u native-empty=%u natural-terminals=%u expected=988/14/6\n", total_frames, total_empty, total_terminal);
        failed |= total_frames != 988 || total_empty != 14 || total_terminal != 6;
        finish_json();
        require(!timings.fail(), "cannot write timing JSON " + timing_json.string());
        require(glGetError() == GL_NO_ERROR, "GLES error during Smoke qualification");
        return policy_failed || failed ? 1 : 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Smoke qualification: %s\n", e.what());
        return 1;
    }
}
