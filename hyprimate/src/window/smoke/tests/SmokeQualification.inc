// Opt-in same-context native material versus package qualification.
namespace {
    int run_smoke_qualification(int argc, char **argv, Harness &harness, double native_program_ms, double native_material_ms) try {
        using namespace smoke_package_replay;
        std::filesystem::path package_path, baseline_path, solver_baseline_path, capture, timing_json;
        bool report_only = false, skip_timing = false, es30 = false, nvidia = false;
        std::optional<unsigned> experimental_pressure_iterations, capture_stride, solver_repetitions;
        std::optional<std::string> solver_state;
        for (int i = 2; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--package" && i + 1 < argc) package_path = argv[++i];
            else if (arg == "--baseline-package" && i + 1 < argc) baseline_path = argv[++i];
            else if ((arg == "--render-node" || arg == "--require-pci") && i + 1 < argc) ++i;
            else if (arg == "--solver-baseline-package" && i + 1 < argc) {
                require(solver_baseline_path.empty(), "solver baseline specified more than once");
                solver_baseline_path = argv[++i];
            }
            else if (arg == "--solver-state" && i + 1 < argc) {
                require(!solver_state, "solver state specified more than once");
                solver_state = argv[++i];
            }
            else if (arg == "--solver-repetitions" && i + 1 < argc) {
                const std::string_view value(argv[++i]);
                unsigned count = 0;
                const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), count);
                require(!solver_repetitions && ec == std::errc{} && end == value.data() + value.size() &&
                    count > 0 && count <= 100, "solver repetitions must be an integer from 1 to 100");
                solver_repetitions = count;
            }
            else if (arg == "--capture-dir" && i + 1 < argc) capture = argv[++i];
            else if (arg == "--timing-json" && i + 1 < argc) {
                require(timing_json.empty(), "timing JSON specified more than once");
                timing_json = argv[++i];
                require(!timing_json.empty(), "timing JSON path must not be empty");
            }
            else if (arg == "--capture-stride" && i + 1 < argc) {
                const std::string_view value(argv[++i]);
                unsigned stride = 0;
                const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), stride);
                require(ec == std::errc{} && end == value.data() + value.size() && stride > 0,
                    "capture stride must be a positive integer");
                require(!capture_stride, "capture stride specified more than once");
                capture_stride = stride;
            }
            else if (arg == "--experimental-pressure-iterations" && i + 1 < argc) {
                const std::string_view value(argv[++i]);
                unsigned iterations = 0;
                const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), iterations);
                require(ec == std::errc{} && end == value.data() + value.size() && iterations > 0 && iterations <= 22,
                    "experimental pressure iterations must be an integer from 1 to 22");
                require(!experimental_pressure_iterations, "experimental pressure iterations specified more than once");
                experimental_pressure_iterations = iterations;
            }
            else if (arg == "--report-only") report_only = true;
            else if (arg == "--skip-timing") skip_timing = true;
            else if (arg == "--require-es30") es30 = true;
            else if (arg == "--require-nvidia") nvidia = true;
            else fail("usage: smoke-package-replay --qualify --package /absolute/effect.json [--baseline-package /absolute/effect.json | --solver-baseline-package /absolute/effect.json [--solver-state all|open-early|open-mid|open-late|close-early|close-mid|close-late] [--solver-repetitions N]] [--experimental-pressure-iterations N] [--require-es30|--require-nvidia --render-node /dev/dri/renderDNN --require-pci BDF] [--report-only] [--skip-timing] [--capture-dir DIR] [--capture-stride N] [--timing-json FILE]");
        }
        require(!package_path.empty() && package_path.is_absolute(), "qualification requires an absolute package path");
        require(baseline_path.empty() || baseline_path.is_absolute(), "baseline package path must be absolute");
        require(solver_baseline_path.empty() || solver_baseline_path.is_absolute(), "solver baseline package path must be absolute");
        require(!solver_baseline_path.empty() || (!solver_state && !solver_repetitions),
            "solver state and repetitions require --solver-baseline-package");
        require(solver_baseline_path.empty() || (baseline_path.empty() && !experimental_pressure_iterations &&
            capture.empty() && !capture_stride), "solver comparison is separate from composite replay, capture and approximate schedules");
        const std::string selected_solver_state = solver_state.value_or("all");
        const std::array<std::string_view, 7> solver_states{"all", "open-early", "open-mid", "open-late",
            "close-early", "close-mid", "close-late"};
        require(std::ranges::find(solver_states, selected_solver_state) != solver_states.end(), "unknown solver state");
        if (!solver_baseline_path.empty()) {
            require(std::getenv("HYPRIMATE_RASTER_PASS_PROFILE") == nullptr &&
                std::getenv("HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS") == nullptr,
                "solver comparison requires HYPRIMATE_RASTER_PASS_PROFILE and HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS unset from process startup");
            std::puts("Solver provenance: HYPRIMATE_RASTER_PASS_PROFILE=unset HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS=unset");
        }
        require(!experimental_pressure_iterations || baseline_path.empty(),
            "experimental pressure schedules cannot use same-state --baseline-package replay");
        const unsigned pressure_iterations = experimental_pressure_iterations.value_or(22);
#ifndef HYPRIMATE_SMOKE_DIAGNOSTICS
        require(baseline_path.empty() && solver_baseline_path.empty(), "baseline comparison requires HYPRIMATE_SMOKE_DIAGNOSTICS");
#endif
        require(!(es30 && nvidia), "choose one backend requirement");
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
        require(renderer && version, "missing GL renderer/version");
        std::printf("GL_VERSION=%s GL_RENDERER=%s\n", version, renderer);
        using Clock = std::chrono::steady_clock;
        const auto milliseconds = [](Clock::duration duration) {
            return std::chrono::duration<double, std::milli>(duration).count();
        };
        std::ofstream timings;
        bool first_record = true;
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
            timings << "},\"cold_scope\":\"process-local; not driver-cache cold\","
                "\"diagnostics\":\"intrusive wall and calling-thread CPU timings, not pure GPU time\","
                "\"timing_skipped\":" << (skip_timing ? "true" : "false")
                << ",\"package_pressure_iterations\":" << pressure_iterations;
            if (!solver_baseline_path.empty())
                timings << ",\"solver_environment\":{\"HYPRIMATE_RASTER_PASS_PROFILE\":\"unset\","
                    "\"HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS\":\"unset\"}";
            timings << ",\"records\":[";
        }
        const auto record = [&](std::string_view kind, std::string_view owner, unsigned width, unsigned height,
                                std::string_view event, unsigned sample, double progress, double value) {
            if (!timings.is_open()) return;
            if (!first_record) timings << ',';
            first_record = false;
            timings << "{\"kind\":";
            json_string(timings, kind);
            timings << ",\"owner\":";
            json_string(timings, owner);
            timings << ",\"width\":" << width << ",\"height\":" << height << ",\"event\":";
            json_string(timings, event);
            timings << ",\"sample\":" << sample << ",\"elapsed_seconds\":" << progress << ",\"ms\":" << value << '}';
        };
        std::ostringstream visual_frames, lifecycle_results;
        visual_frames.precision(17);
        bool first_visual = true, first_lifecycle = true, policy_failed = false;
        const auto visual = [&](std::string_view case_name, std::string_view checkpoint,
                                std::uint64_t tick, unsigned width, unsigned height,
                                std::string_view reference_kind, const FrameErrors &frame) {
            const bool native_reference = reference_kind == "native";
            const bool expected_empty = native_reference && frame.reference_nonzero_pixels == 0;
            const bool policy = frame.visual_policy_pass(native_reference);
            policy_failed |= !policy;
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
        if (!skip_timing) {
            record("process_local_cold_program_initialize", "native", 0, 0, "none", 0, 0, native_program_ms);
            record("process_local_material_initialize", "native", 0, 0, "none", 0, 0, native_material_ms);
            std::printf("  native process-local program initialization %.3f ms, material initialization %.3f ms (not driver-cache cold; excludes shared fixture)\n",
                native_program_ms, native_material_ms);
        }
        if (es30) require(major == 3 && minor == 0 && std::string_view(renderer).find("llvmpipe") != std::string_view::npos,
            "Mesa llvmpipe with actual GLES 3.0 required");
        if (nvidia) require(major == 3 && minor == 2 && std::string_view(renderer).find("NVIDIA") != std::string_view::npos,
            "NVIDIA with actual GLES 3.2 required");
        if (!capture.empty()) std::filesystem::create_directories(capture);
        auto loaded = s::load_package(package_path.string());
        if (!loaded) fail("cannot load Smoke package: " + loaded.error());
        validate_package_contract(*loaded, pressure_iterations);
        auto values = s::parameter_values(*loaded);
        if (!values) fail("cannot read Smoke defaults: " + values.error());
        auto params = movement_parameters(*loaded, *values);
        s::Program program;
        std::string error;
        if (!skip_timing) glFinish();
        const auto program_start = !skip_timing ? Clock::now() : Clock::time_point{};
        if (!program.initialize_window(std::move(*loaded), *values, error, eglGetProcAddress))
            fail("cannot initialize Smoke package: " + error);
        if (!skip_timing) {
            glFinish();
            const double program_ms = milliseconds(Clock::now() - program_start);
            record("process_local_cold_program_initialize", "package", 0, 0, "none", 0, 0, program_ms);
            std::printf("  package process-local program initialization %.3f ms (not driver-cache cold; excludes shared fixture)\n", program_ms);
        }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        s::Program baseline_program;
        if (!baseline_path.empty() || !solver_baseline_path.empty()) {
            auto baseline = s::load_package((solver_baseline_path.empty() ? baseline_path : solver_baseline_path).string());
            if (!baseline) fail("cannot load baseline Smoke package: " + baseline.error());
            validate_package_contract(*baseline);
            auto baseline_values = s::parameter_values(*baseline);
            if (!baseline_values) fail("cannot read baseline Smoke defaults: " + baseline_values.error());
            if (!baseline_program.initialize_window(std::move(*baseline), *baseline_values, error, eglGetProcAddress))
                fail("cannot initialize baseline Smoke package: " + error);
        }
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        if (!solver_baseline_path.empty()) {
            constexpr unsigned width = 440, height = 300;
            const unsigned repetitions = solver_repetitions.value_or(4);
            auto canonical_values = s::parameter_values(baseline_program.package());
            if (!canonical_values) fail("cannot read solver baseline defaults: " + canonical_values.error());
            const auto canonical_params = movement_parameters(baseline_program.package(), *canonical_values);
            const std::array<std::string_view, 7> fields{
                "velocity", "pressure", "dye", "age", "divergence", "predicted", "predicted_age"};
            std::array<bool, 6> reached{};
            bool solver_failed = false;
            const auto read_field = [&](const s::Instance &instance, std::string_view name) {
                s::DiagnosticTextureImage image;
                error.clear();
                if (!instance.diagnostic_solver_read_texture(name, image, error))
                    fail("solver field readback failed for " + std::string(name) + ": " + error);
                return image;
            };
            const auto compare_field = [&](const s::DiagnosticTextureImage &a,
                                           const s::DiagnosticTextureImage &b, bool exact) {
                require(a.name == b.name && a.width == b.width && a.height == b.height &&
                    a.components == b.components && a.read_side == b.read_side &&
                    a.pixels.size() == b.pixels.size() && a.other_pixels.size() == b.other_pixels.size(),
                    "solver field dimensions, sides or parity differ for " + a.name);
                double maximum = 0, total = 0;
                std::size_t different = 0, count = 0;
                const auto compare_side = [&](const std::vector<float> &x, const std::vector<float> &y) {
                    for (std::size_t i = 0; i < x.size(); ++i) {
                        require(std::isfinite(x[i]) && std::isfinite(y[i]), "non-finite solver field " + a.name);
                        const double delta = std::abs(double(x[i]) - double(y[i]));
                        maximum = std::max(maximum, delta);
                        total += delta;
                        different += std::bit_cast<std::uint32_t>(x[i]) != std::bit_cast<std::uint32_t>(y[i]);
                        ++count;
                    }
                };
                compare_side(a.pixels, b.pixels);
                compare_side(a.other_pixels, b.other_pixels);
                if (exact) require(different == 0, "solver reset/control changed field " + a.name);
                else std::printf("    field=%s side=%u both-sides-values=%zu different=%zu mean-abs=%.9g max-abs=%.9g\n",
                    a.name.c_str(), a.read_side, count, different, count ? total / count : 0, maximum);
            };
            for (unsigned event_index = 0; event_index < 2; ++event_index) {
                const auto event = event_index == 0 ? s::Event::Open : s::Event::Close;
                if (selected_solver_state != "all" &&
                    !selected_solver_state.starts_with(event_index == 0 ? "open-" : "close-")) continue;
                s::Instance canonical, control, a, b;
                for (auto *instance : {&canonical, &control, &a}) {
                    error.clear();
                    if (!instance->initialize(baseline_program, width, height, error))
                        fail("cannot initialize solver baseline instance: " + error);
                }
                error.clear();
                if (!b.initialize(program, width, height, error))
                    fail("cannot initialize solver candidate instance: " + error);
                OutputTarget canonical_output(width, height), control_output(width, height), a_output(width, height), b_output(width, height);
                const Box box{.x = 0, .y = 0, .w = width, .h = height};
                const Box screen = box;
                const auto source_pixels = source_image(width, height);
                harness.upload(source_pixels, width, height);
                const s::Source source{.texture = harness.texture, .width = width, .height = height, .uv = {0.F, 0.F, 1.F, 1.F}};
                Smoke native, control_native;
                native.seed(ACQUISITION_SEED);
                control_native.seed(ACQUISITION_SEED);
                auto scenario_params = canonical_params;
                if (event == s::Event::Open)
                    scenario_params.turbulence = scalar(baseline_program.package(), *canonical_values, "cfg_transit_turbulence");
                double origin = 0, control_origin = 0;
                const double duration = event == s::Event::Open ? OPEN_SECONDS : CLOSE_SECONDS;
                for (unsigned sample = 0; sample < 600; ++sample) {
                    std::optional<hyprimate::EdgeFrame> edge;
                    if (event == s::Event::Close) edge = hyprimate::resolve_edge_frame(box, box, screen, {}, hyprimate::Edge::Bottom, true);
                    require(event != s::Event::Close || edge.has_value(), "cannot resolve solver Close edge");
                    const std::uint32_t flags = HYPRIMATE_WINDOW_OPEN_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE |
                        (event == s::Event::Close ? HYPRIMATE_WINDOW_DYING : 0) |
                        (sample == 0 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
                    const auto wire = make_observation(sample + 1, event, HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT, flags,
                        sample ? FRAME_SECONDS : 0, sample * FRAME_SECONDS, box, box, screen, std::nullopt,
                        ACQUISITION_SEED + 3, edge, duration);
                    const auto state = observe_project(canonical, native, scenario_params, *canonical_values, wire, origin, error);
                    const auto control_state = observe_project(control, control_native, scenario_params, *canonical_values, wire, control_origin, error);
                    require(state.terminal == control_state.terminal, "solver control lifecycle differs");
                    if (state.terminal) break;
                    const double progress = state.native_local_elapsed / duration;
                    int checkpoint = -1;
                    constexpr std::array<double, 3> thresholds{0.15, 0.50, 0.85};
                    for (unsigned j = 0; j < 3; ++j) {
                        const unsigned index = event_index * 3 + j;
                        if (!reached[index] && progress >= thresholds[j] &&
                            (selected_solver_state == "all" || selected_solver_state == solver_states[index + 1])) {
                            checkpoint = static_cast<int>(index);
                            break;
                        }
                    }
                    if (checkpoint >= 0) {
                        const auto label = solver_states[static_cast<unsigned>(checkpoint) + 1];
                        std::printf("solver checkpoint=%.*s tick=%llu progress=%.6f elapsed=%.6f repetitions=%u\n",
                            int(label.size()), label.data(), static_cast<unsigned long long>(state.tick),
                            progress, state.native_local_elapsed, repetitions);
                        const auto trial = [&](bool candidate, unsigned iteration, bool measured) {
                            auto &scratch = candidate ? b : a;
                            auto &output = candidate ? b_output : a_output;
                            error.clear();
                            if (!scratch.diagnostic_solver_reset(canonical, state.tick, error))
                                fail("solver reset failed: " + error);
                            for (const auto name : fields)
                                compare_field(read_field(canonical, name), read_field(scratch, name), true);
                            output.clear();
                            auto target = package_target(box, output);
                            target.clear_before_render = false;
                            s::DiagnosticSolverSample result{};
                            error.clear();
                            if (!scratch.diagnostic_solver_sample(source, target, result, error, measured))
                                fail("solver sample failed: " + error);
                            require(result.tick == state.tick && result.update_draws == 27 &&
                                result.composite_draws == 1 && result.timing_measured == measured,
                                "solver sample tick, draw count or timing state differs");
                            if (measured) {
                                const auto owner = candidate ? "candidate" : "baseline";
                                record("solver_update_finish_wall", owner, width, height, label, iteration, progress, result.update_finish_wall_ms);
                                record("solver_update_submit_cpu", owner, width, height, label, iteration, progress, result.update_submit_cpu_ms);
                                record("solver_composite_finish_wall", owner, width, height, label, iteration, progress, result.composite_finish_wall_ms);
                                record("solver_composite_submit_cpu", owner, width, height, label, iteration, progress, result.composite_submit_cpu_ms);
                                std::printf("    %s repeat=%u grid=%ux%u update-wall=%.6f update-cpu=%.6f composite-wall=%.6f composite-cpu=%.6f ms\n",
                                    owner, iteration, result.grid_width, result.grid_height, result.update_finish_wall_ms,
                                    result.update_submit_cpu_ms, result.composite_finish_wall_ms, result.composite_submit_cpu_ms);
                            }
                        };
                        trial(false, 0, false);
                        trial(true, 0, false);
                        for (const auto name : fields) compare_field(read_field(a, name), read_field(b, name), false);
                        Image a_pixels, b_pixels;
                        read_frame(a_output, a_pixels);
                        read_frame(b_output, b_pixels);
                        const auto pixels = frame_errors(a_pixels, b_pixels, width, 0, 0, width, height);
                        visual("solver", label, state.tick, width, height, "baseline-package", pixels);
                        const bool pixels_ok = pixels.mean() <= FULL_MEAN_TOLERANCE &&
                            pixels.percentile(999, 1000) <= FULL_P99_TOLERANCE && pixels.maximum <= FULL_MAX_TOLERANCE;
                        std::printf("    pixels mean=%.6f p99.9=%u max=%u visual=%s\n", pixels.mean(),
                            pixels.percentile(999, 1000), pixels.maximum, pixels_ok ? "PASS" : "FAIL");
                        solver_failed |= !pixels_ok;
                        for (unsigned repeat = 0; repeat < repetitions; ++repeat) {
                            if (repeat & 1U) { trial(true, repeat + 1, !skip_timing); trial(false, repeat + 1, !skip_timing); }
                            else { trial(false, repeat + 1, !skip_timing); trial(true, repeat + 1, !skip_timing); }
                        }
                        reached[static_cast<unsigned>(checkpoint)] = true;
                    }
                    canonical_output.clear();
                    control_output.clear();
                    const auto canonical_target = package_target(box, canonical_output);
                    const auto control_target = package_target(box, control_output);
                    error.clear();
                    if (!canonical.render_window(source, canonical_target, s::WindowDrawMode::Owner, state.tick, error))
                        fail("canonical solver promotion failed: " + error);
                    error.clear();
                    if (!control.render_window(source, control_target, s::WindowDrawMode::Owner, control_state.tick, error))
                        fail("independent solver control promotion failed: " + error);
                    if (checkpoint >= 0) {
                        for (const auto name : fields) compare_field(read_field(canonical, name), read_field(control, name), true);
                        Image canonical_pixels, control_pixels;
                        read_frame(canonical_output, canonical_pixels);
                        read_frame(control_output, control_pixels);
                        require(frame_errors(canonical_pixels, control_pixels, width, 0, 0, width, height).maximum == 0,
                            "solver diagnostics changed canonical promotion pixels");
                        if (selected_solver_state != "all") break;
                    }
                    if (reached[event_index * 3] && reached[event_index * 3 + 1] && reached[event_index * 3 + 2]) break;
                }
            }
            for (unsigned i = 0; i < reached.size(); ++i)
                if (selected_solver_state == "all" || selected_solver_state == solver_states[i + 1])
                    require(reached[i], "solver checkpoint was not reached: " + std::string(solver_states[i + 1]));
            finish_json();
            require(!timings.fail(), "cannot write timing JSON " + timing_json.string());
            std::puts("Solver A/B is not accumulated native visual qualification; run the independent full-lifecycle qualification separately.");
            require(glGetError() == GL_NO_ERROR, "GLES error during solver comparison");
            return policy_failed || (solver_failed && !report_only) ? 1 : 0;
        }
#endif
        bool failed = false;
        std::puts("Cold timings are process-local, not driver-cache cold; shared fixture setup is excluded.");
        std::puts("Offscreen CSmokeMaterial versus package owner render: synthetic opaque source, full-output RGBA8; no compositor clipping, blending, protected content or live capture.");
        if (experimental_pressure_iterations)
            std::printf("Experimental approximation: package pressure=%u iterations, native pressure=22; visual and timing gates unchanged.\n",
                pressure_iterations);
        std::printf("Legacy aggregate limits: channel mean<=%.3f, pixel p99.9<=%u, max<=%u (RGBA8 units); per-frame policy: pixel-max mean<=0.25, max<=8, fraction >5<=0.001, native-empty exact. Fractions >2/>8 are informational. Timing: package p50<=native p50+0.10 ms and p95<=native p95; Open samples 8-15, 48-55, 80-87; other events 8-31, after 8 warmup frames.\n",
            FULL_MEAN_TOLERANCE, FULL_P99_TOLERANCE, FULL_MAX_TOLERANCE);
        const auto percentile = [](std::vector<double> samples, double q) {
            if (samples.empty()) return 0.0;
            std::sort(samples.begin(), samples.end());
            return samples[static_cast<std::size_t>(std::ceil(q * samples.size())) - 1];
        };
        for (const auto [width, height] : {std::pair{440U, 300U}, std::pair{1280U, 720U}}) {
            for (const auto event : {s::Event::Open, s::Event::Move, s::Event::Resize, s::Event::Close}) {
              for (const bool inset : {false, true}) {
                if (inset && event != s::Event::Open) continue;
                const char *name = event == s::Event::Open ? (inset ? "Open-inset" : "Open") : event == s::Event::Move ? "Move" :
                    event == s::Event::Resize ? "Resize" : "Close";
                s::Instance instance;
                error.clear();
                if (!skip_timing) glFinish();
                const auto instance_start = !skip_timing ? Clock::now() : Clock::time_point{};
                if (!instance.initialize(program, width, height, error)) fail("cannot initialize instance: " + error);
                if (!skip_timing) {
                    glFinish();
                    const double instance_ms = milliseconds(Clock::now() - instance_start);
                    record("process_local_instance_initialize", "package", width, height, name, 0, 0, instance_ms);
                    std::printf("%ux%u %s package instance initialization %.3f ms (process-local; excludes shared fixture)\n",
                        width, height, name, instance_ms);
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                bool predicate_seen = false;
                bool diagnostic_fast_seen = false;
                unsigned predicate_frames = 0;
                unsigned paired_frames = 0;
#endif
                CSmokeField field;
                struct Release { CSmokeField &field; ~Release() { field.release(); } } release{field};
                Smoke native;
                native.seed(ACQUISITION_SEED);
                SmokeParams scenario_params = params;
                if (event == s::Event::Open) scenario_params.turbulence = scalar(program.package(), *values, "cfg_transit_turbulence");
                OutputTarget native_output(width, height), candidate_output(width, height);
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                std::optional<OutputTarget> baseline_output;
                if (!baseline_path.empty() && event == s::Event::Open) baseline_output.emplace(width, height);
                Image baseline_pixels, replay_pixels;
#endif
                const Box screen{.x = 0, .y = 0, .w = double(width), .h = double(height)};
                Box box = inset ? Box{.x = double(width / 10), .y = double(height / 10),
                    .w = double(width - 2 * (width / 10)), .h = double(height - 2 * (height / 10))}
                    : Box{.x = 0, .y = 0, .w = double(width), .h = double(height)};
                Image source_pixels = source_image(static_cast<int>(box.w), static_cast<int>(box.h));
                harness.upload(source_pixels, static_cast<int>(box.w), static_cast<int>(box.h));
                Image native_pixels, candidate_pixels;
                FrameErrors aggregate, original_aggregate;
                CaseSpanStatus frame_status, original_frame_status;
                std::vector<double> native_ms, package_ms;
                unsigned excluded_timing_samples = 0;
                double pair_native = 0, pair_package = 0, pair_elapsed = 0;
                bool pair_intrusive = false;
                double origin = 0;
                bool terminal = false;
                const bool lifecycle = event == s::Event::Open || event == s::Event::Close;
                unsigned rendered_frames = 0;
                std::uint64_t last_rendered_tick = 0;
                unsigned last_rendered_sample = 0;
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
                        require(lifecycle && sample >= 32, "qualification scenario terminated before the original sampling window");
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
                    const bool warm_sample = !skip_timing && (event == s::Event::Open
                        ? ((sample >= 8 && sample < 16) || (sample >= 48 && sample < 56) ||
                           (sample >= 80 && sample < 88))
                        : (sample >= 8 && sample < 32));
                    const bool trace_draws = !warm_sample && (sample >= 32 || (experimental_pressure_iterations && sample == 7));
                    const auto target = package_target(box, candidate_output);
                    double native_wall = 0, package_wall = 0;
                    unsigned native_solver_draws = 0, package_solver_draws = 0;
                    bool counted_package_draws = false;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                    const bool diagnostic_sample = !skip_timing && event == s::Event::Open &&
                        (sample == 32 || sample == 42 || (sample >= 88 && !diagnostic_fast_seen));
                    instance.diagnostic_timing(diagnostic_sample);
#endif
                    const auto draw_native = [&] {
                        native_output.clear();
                        harness.target = native_target;
                        harness.canvas = {double(width), double(height)};
                        if (!skip_timing) glFinish();
                        const auto start = !skip_timing ? Clock::now() : Clock::time_point{};
                        std::optional<DrawTrace> draws;
                        if (trace_draws) draws.emplace(width, height);
                        require(harness.material.simulate(field, state.native_frame, native_target, harness.images()), "native simulation failed");
                        glBindFramebuffer(GL_FRAMEBUFFER, native_output.framebuffer);
                        glViewport(0, 0, width, height);
                        harness.material.draw(field, state.native_frame, native_target, harness.images());
                        native_solver_draws = draws ? draws->internal_draws : 0;
                        draws.reset();
                        if (!skip_timing) {
                            glFinish();
                            native_wall = milliseconds(Clock::now() - start);
                        }
                    };
                    const auto draw_package = [&] {
                        candidate_output.clear();
                        if (!skip_timing) glFinish();
                        const auto start = !skip_timing ? Clock::now() : Clock::time_point{};
                        std::optional<DrawTrace> draws;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                        if (trace_draws && !diagnostic_sample) draws.emplace(width, height);
#else
                        if (trace_draws) draws.emplace(width, height);
#endif
                        error.clear();
                        if (!instance.render_window(source, target, s::WindowDrawMode::Owner, state.tick, error)) fail("package render failed: " + error);
                        counted_package_draws = draws.has_value();
                        package_solver_draws = draws ? draws->internal_draws : 0;
                        draws.reset();
                        if (!skip_timing) {
                            glFinish();
                            package_wall = milliseconds(Clock::now() - start);
                        }
                    };
                    if (sample & 1U) { draw_package(); draw_native(); }
                    else { draw_native(); draw_package(); }
                    if (counted_package_draws) {
                        require(native_solver_draws == 27 && package_solver_draws == pressure_iterations + 5,
                            "native/package solver draw counts differ from their schedules at tick " + std::to_string(state.tick));
                        if (sample == 7 && experimental_pressure_iterations)
                            std::printf("%ux%u %s observed solver draws: native=%u package=%u reduction=%u\n",
                                width, height, name, native_solver_draws, package_solver_draws, native_solver_draws - package_solver_draws);
                    }
                    if (!skip_timing && sample == 0) {
                        record("process_local_instance_first_draw", "native", width, height, name, sample, wire.event_elapsed_s, native_wall);
                        record("process_local_instance_first_draw", "package", width, height, name, sample, wire.event_elapsed_s, package_wall);
                        std::printf("%ux%u %s instance first draw native=%.3f package=%.3f ms (process-local; not driver-cache cold)\n",
                            width, height, name, native_wall, package_wall);
                    }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                    bool comparison_frame = false;
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                    if (event == s::Event::Open) {
                        s::Values committed;
                        require(instance.diagnostic_committed_values(committed), "missing committed diagnostic values");
                        const auto &p09 = parameter(program.package(), committed, "p09");
                        const auto &p12 = parameter(program.package(), committed, "p12");
                        const auto &p15 = parameter(program.package(), committed, "p15");
                        const auto &p07 = parameter(program.package(), committed, "p07");
                        const bool predicate = p09.numbers[2] < 0 && p12.numbers[3] <= 0 &&
                            !(p15.numbers[2] <= 0 && p07.numbers[3] <= 0);
                        comparison_frame = sample == 32 || sample == 42 || (predicate && !predicate_seen);
                        if (predicate) ++predicate_frames;
                        if (sample == 32 || sample == 42 || (predicate && !predicate_seen) || diagnostic_sample) {
                            std::printf("%ux%u %s tick=%llu elapsed=%.3f order=%.6g smoke=%.6g fade=%.6g mass=%.6g interior-fast-path=%s interior-pixels=%.0f exterior-pixels=%.0f\n",
                                width, height, name, static_cast<unsigned long long>(state.tick), wire.event_elapsed_s,
                                p09.numbers[2], p12.numbers[3], p15.numbers[2], p07.numbers[3], predicate ? "YES" : "NO",
                                box.w * box.h, double(width) * height - box.w * box.h);
                            if (diagnostic_sample) {
                                const auto timing = instance.diagnostic_timing();
                                require(native_solver_draws == 27 && timing.solver_draws == pressure_iterations + 5 &&
                                        timing.pressure_draws == pressure_iterations && timing.other_solver_draws == 5 &&
                                        timing.composite_draws == 1,
                                    "diagnostic owner draw counts differ from the pressure schedule, 5 other solver and one composite draws");
                                std::printf("  split ms bookkeeping-calling-thread-cpu=%.3f solver-wall=%.3f (%llu draws)"
                                    " pressure-wall=%.3f pressure-submit-calling-thread-cpu=%.3f (%llu draws)"
                                    " other-solver-wall=%.3f other-submit-calling-thread-cpu=%.3f (%llu draws)"
                                    " clear-wall=%.3f composite-wall=%.3f (%llu draws); native-owner-wall=%.3f (draw tracing enabled)\n",
                                    timing.bookkeeping_cpu_ms, timing.solver_wall_ms,
                                    static_cast<unsigned long long>(timing.solver_draws),
                                    timing.pressure_wall_ms, timing.pressure_cpu_ms,
                                    static_cast<unsigned long long>(timing.pressure_draws),
                                    timing.other_solver_wall_ms, timing.other_solver_cpu_ms,
                                    static_cast<unsigned long long>(timing.other_solver_draws),
                                    timing.clear_wall_ms, timing.composite_wall_ms,
                                    static_cast<unsigned long long>(timing.composite_draws),
                                    native_wall);
                                std::puts("  intrusive instrumentation adds per-pass glFinish synchronization; submission CPU excludes explicit glFinish but GL calls may block.");
                                record("intrusive_bookkeeping_calling_thread_cpu", "package", width, height, name, sample, wire.event_elapsed_s, timing.bookkeeping_cpu_ms);
                                record("intrusive_solver_wall", "package", width, height, name, sample, wire.event_elapsed_s, timing.solver_wall_ms);
                                record("intrusive_pressure_wall", "package", width, height, name, sample, wire.event_elapsed_s, timing.pressure_wall_ms);
                                record("intrusive_pressure_submit_calling_thread_cpu", "package", width, height, name, sample, wire.event_elapsed_s, timing.pressure_cpu_ms);
                                record("intrusive_other_solver_wall", "package", width, height, name, sample, wire.event_elapsed_s, timing.other_solver_wall_ms);
                                record("intrusive_other_submit_calling_thread_cpu", "package", width, height, name, sample, wire.event_elapsed_s, timing.other_solver_cpu_ms);
                                record("intrusive_clear_wall", "package", width, height, name, sample, wire.event_elapsed_s, timing.clear_wall_ms);
                                record("intrusive_composite_wall", "package", width, height, name, sample, wire.event_elapsed_s, timing.composite_wall_ms);
                                record("intrusive_owner_wall_draw_trace", "native", width, height, name, sample, wire.event_elapsed_s, native_wall);
                                diagnostic_fast_seen |= predicate;
                            }
                        }
                        predicate_seen |= predicate;
                    }
#endif
                    ++rendered_frames;
                    last_rendered_tick = state.tick;
                    last_rendered_sample = sample;
                    has_rendered_frame = true;
                    if (warm_sample) {
                        bool intrusive = false;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                        intrusive = diagnostic_sample || (baseline_output && comparison_frame);
#endif
                        if (!(sample & 1U)) {
                            pair_native = native_wall;
                            pair_package = package_wall;
                            pair_elapsed = wire.event_elapsed_s;
                            pair_intrusive = intrusive;
                        } else {
                            const bool excluded = pair_intrusive || intrusive;
                            if (excluded) excluded_timing_samples += 2;
                            else {
                                native_ms.push_back(pair_native);
                                package_ms.push_back(pair_package);
                                native_ms.push_back(native_wall);
                                package_ms.push_back(package_wall);
                            }
                            record(excluded ? "excluded_intrusive_pair_owner_first" : "warm_owner_first", "native", width, height, name, sample - 1, pair_elapsed, pair_native);
                            record(excluded ? "excluded_intrusive_pair_owner_second" : "warm_owner_second", "package", width, height, name, sample - 1, pair_elapsed, pair_package);
                            record(excluded ? "excluded_intrusive_pair_owner_second" : "warm_owner_second", "native", width, height, name, sample, wire.event_elapsed_s, native_wall);
                            record(excluded ? "excluded_intrusive_pair_owner_first" : "warm_owner_first", "package", width, height, name, sample, wire.event_elapsed_s, package_wall);
                        }
                    }
                    read_frame(native_output, native_pixels);
                    read_frame(candidate_output, candidate_pixels);
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                    if (baseline_output && event == s::Event::Open && comparison_frame) {
                        auto replay_target = package_target(box, candidate_output);
                        auto baseline_target = package_target(box, *baseline_output);
                        replay_target.clear_before_render = false;
                        baseline_target.clear_before_render = false;
                        const auto draw = [&](bool baseline) {
                            auto &output = baseline ? *baseline_output : candidate_output;
                            output.clear();
                            if (!skip_timing) glFinish();
                            error.clear();
                            if (!instance.diagnostic_replay(baseline ? baseline_program : program, source,
                                    baseline ? baseline_target : replay_target, state.tick, !skip_timing, error))
                                fail("same-state composite replay unavailable: " + error);
                            const auto timing = instance.diagnostic_replay_timing();
                            require(skip_timing || (timing.solver_draws == 0 && timing.composite_draws == 1),
                                "diagnostic replay did not execute exactly one composite and no solver draws");
                            return timing;
                        };
                        draw(true);
                        draw(false);
                        std::vector<double> deltas;
                        if (!skip_timing) {
                            for (unsigned pair = 0; pair < 4; ++pair) {
                                s::DiagnosticTiming a, b;
                                if ((pair & 1U) == 0) { a = draw(true); b = draw(false); }
                                else { b = draw(false); a = draw(true); }
                                deltas.push_back(b.composite_wall_ms - a.composite_wall_ms);
                                record((pair & 1U) ? "intrusive_replay_composite_second" : "intrusive_replay_composite_first", "baseline", width, height, name, sample, wire.event_elapsed_s, a.composite_wall_ms);
                                record((pair & 1U) ? "intrusive_replay_composite_first" : "intrusive_replay_composite_second", "package", width, height, name, sample, wire.event_elapsed_s, b.composite_wall_ms);
                                record("intrusive_replay_clear", "baseline", width, height, name, sample, wire.event_elapsed_s, a.clear_wall_ms);
                                record("intrusive_replay_clear", "package", width, height, name, sample, wire.event_elapsed_s, b.clear_wall_ms);
                                std::printf("  %s pair=%u composite-wall baseline=%.3f candidate=%.3f delta=%.3f ms clear-wall baseline=%.3f candidate=%.3f ms\n",
                                    name, pair + 1, a.composite_wall_ms, b.composite_wall_ms,
                                    b.composite_wall_ms - a.composite_wall_ms, a.clear_wall_ms, b.clear_wall_ms);
                            }
                        }
                        read_frame(*baseline_output, baseline_pixels);
                        read_frame(candidate_output, replay_pixels);
                        const auto ab = frame_errors(baseline_pixels, replay_pixels, width, 0, 0, width, height);
                        const auto bn = frame_errors(native_pixels, baseline_pixels, width, 0, 0, width, height);
                        const auto cn = frame_errors(native_pixels, replay_pixels, width, 0, 0, width, height);
                        visual("composite-baseline-candidate", {}, state.tick, width, height, "baseline-package", ab);
                        visual("composite-native-baseline", {}, state.tick, width, height, "native", bn);
                        visual("composite-native-candidate", {}, state.tick, width, height, "native", cn);
                        const auto pass = [](const FrameErrors &e) {
                            return e.mean() <= FULL_MEAN_TOLERANCE &&
                                e.percentile(999, 1000) <= FULL_P99_TOLERANCE && e.maximum <= FULL_MAX_TOLERANCE;
                        };
                        const auto report = [&](const char *label, const FrameErrors &e) {
                            std::printf("  tick=%llu %s mean=%.4f p99.9=%u max=%u visual=%s\n",
                                static_cast<unsigned long long>(state.tick), label, e.mean(),
                                e.percentile(999, 1000), e.maximum, pass(e) ? "PASS" : "FAIL");
                        };
                        report("baseline/candidate", ab);
                        report("baseline/native", bn);
                        report("candidate/native", cn);
                        if (inset) {
                            const auto inside = frame_errors(baseline_pixels, replay_pixels, width,
                                static_cast<unsigned>(box.x), static_cast<unsigned>(box.y),
                                static_cast<unsigned>(box.x + box.w), static_cast<unsigned>(box.y + box.h));
                            FrameErrors outside = ab;
                            outside.pixels -= inside.pixels;
                            outside.channel_error -= inside.channel_error;
                            for (std::size_t i = 0; i < outside.histogram.size(); ++i)
                                outside.histogram[i] -= inside.histogram[i];
                            outside.maximum = 255;
                            while (outside.maximum && !outside.histogram[outside.maximum]) --outside.maximum;
                            report("baseline/candidate interior", inside);
                            report("baseline/candidate exterior", outside);
                        }
                        if (!skip_timing)
                            std::printf("  paired composite delta candidate-baseline p50=%.3f ms (AB/BA; same committed state; pass setup/submission included)\n",
                                percentile(deltas, .5));
                        failed |= !pass(ab) || !pass(bn) || !pass(cn);
                        ++paired_frames;
                    }
#endif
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
                    const bool stride_capture = capture_stride &&
                        (sample % *capture_stride == 0 || sample == 31);
                    const bool legacy_capture = !capture_stride &&
                        (sample == 31 || frame.maximum > FULL_MAX_TOLERANCE);
                    if ((stride_capture || legacy_capture) && !capture.empty()) {
                        const auto dir = capture / (std::to_string(width) + "x" + std::to_string(height) + "-" + name);
                        save_pair(dir, state.tick, name, native_pixels, candidate_pixels);
                        if (capture_stride) {
                            const auto path = dir / ("tick-" + std::to_string(state.tick) + "-" + name + "-source.rgba8");
                            std::filesystem::create_directories(dir);
                            std::ofstream file(path, std::ios::binary);
                            if (!file) fail("cannot write source RGBA8 capture " + path.string());
                            file.write(reinterpret_cast<const char *>(source_pixels.data()),
                                static_cast<std::streamsize>(source_pixels.size() * sizeof(Pixel)));
                            if (!file) fail("short write of source RGBA8 capture " + path.string());
                        }
                    }
                }
                if (capture_stride && has_rendered_frame && last_rendered_sample % *capture_stride != 0 &&
                    last_rendered_sample != 31 && !capture.empty()) {
                    const auto dir = capture / (std::to_string(width) + "x" + std::to_string(height) + "-" + name);
                    save_pair(dir, last_rendered_tick, name, native_pixels, candidate_pixels);
                    const auto path = dir / ("tick-" + std::to_string(last_rendered_tick) + "-" + name + "-source.rgba8");
                    std::filesystem::create_directories(dir);
                    std::ofstream file(path, std::ios::binary);
                    if (!file) fail("cannot write source RGBA8 capture " + path.string());
                    file.write(reinterpret_cast<const char *>(source_pixels.data()),
                        static_cast<std::streamsize>(source_pixels.size() * sizeof(Pixel)));
                    if (!file) fail("short write of source RGBA8 capture " + path.string());
                }
                require(!lifecycle || terminal, "qualification lifecycle did not terminate within 600 frames");
                if (!skip_timing) {
                    require(native_ms.size() + excluded_timing_samples == 24 && package_ms.size() == native_ms.size() && !native_ms.empty(),
                        "qualification ended before all predeclared timing samples");
                    std::printf("  timing excluded=%u samples (intrusive diagnostic or baseline replay and paired opposite-order sample)\n",
                        excluded_timing_samples);
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                if (baseline_output && event == s::Event::Open)
                    require(paired_frames >= 3 && predicate_seen, "baseline comparison did not reach early, middle and fast-path Open states");
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                if (event == s::Event::Open)
                    std::printf("%ux%u %s interior-fast-path frames=%u/%u (source interior; excludes native shortcut)\n",
                        width, height, name, predicate_frames, rendered_frames);
                if (event == s::Event::Open) failed |= !predicate_seen;
#else
                if (event == s::Event::Open)
                    std::printf("%ux%u %s interior-fast-path coverage unavailable: diagnostic hooks disabled\n", width, height, name);
#endif
                const auto fraction = [&](unsigned threshold) {
                    std::uint64_t count = 0;
                    for (unsigned i = threshold + 1; i < aggregate.histogram.size(); ++i) count += aggregate.histogram[i];
                    return double(count) / double(aggregate.pixels);
                };
                const double n50 = percentile(native_ms, .5), n95 = percentile(native_ms, .95), n99 = percentile(native_ms, .99);
                const double p50 = percentile(package_ms, .5), p95 = percentile(package_ms, .95), p99 = percentile(package_ms, .99);
                const bool original_visual_ok = original_aggregate.mean() <= FULL_MEAN_TOLERANCE &&
                    original_aggregate.percentile(999, 1000) <= FULL_P99_TOLERANCE &&
                    original_aggregate.maximum <= FULL_MAX_TOLERANCE;
                const bool visual_ok = original_visual_ok && aggregate.mean() <= FULL_MEAN_TOLERANCE && aggregate.percentile(999, 1000) <= FULL_P99_TOLERANCE && aggregate.maximum <= FULL_MAX_TOLERANCE;
                std::printf("  legacy_first32: max=%u mean=%.4f p99.9=%u legacy_first32_aggregate=%s %s\n",
                    original_aggregate.maximum, original_aggregate.mean(), original_aggregate.percentile(999, 1000),
                    original_visual_ok ? "PASS" : "FAIL", original_frame_status.format().c_str());
                const bool timing_ok = skip_timing || (p50 <= n50 + .10 && p95 <= n95);
                std::printf("%ux%u %s: pixels max=%u mean=%.4f p99.9=%u >2=%.6f >8=%.6f legacy_aggregate=%s %s\n", width, height, name,
                    aggregate.maximum, aggregate.mean(), aggregate.percentile(999, 1000), fraction(2), fraction(8),
                    visual_ok ? "PASS" : "FAIL", frame_status.format().c_str());
                if (skip_timing) std::puts("  timing=SKIPPED");
                else std::printf("  glFinish ms native p50=%.3f p95=%.3f p99=%.3f package p50=%.3f p95=%.3f p99=%.3f delta p50=%.3f p95=%.3f p99=%.3f timing=%s\n",
                    n50, n95, n99, p50, p95, p99, p50 - n50, p95 - n95, p99 - n99, timing_ok ? "PASS" : "FAIL");
                failed |= !visual_ok || !timing_ok;
                report_lifecycle();
                instance.release();
              }
            }
        }
        program.release();
        finish_json();
        require(!timings.fail(), "cannot write timing JSON " + timing_json.string());
        require(glGetError() == GL_NO_ERROR, "GLES error during Smoke qualification");
        return policy_failed || (failed && !report_only) ? 1 : 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Smoke qualification: %s\n", e.what());
        return 1;
    }
}
