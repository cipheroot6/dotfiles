// Actual-Cloth fault isolation for the Move (wasm-cloth) and Resize
// (wasm-cloth-resize) worker packages.
//
// The generic hostile-guest cases in WasmPackageTests exercise compute/index
// passes, not the Cloth window-worker path. Here the real package manifests,
// guests, meshes and shaders are driven through the compositor-facing
// Instance API (observe/project/authorize/render_window) and faults are
// injected into the Cloth package itself:
//   trap     - `unreachable` inserted at the guest `simulate` entry point
//   fuel     - worker fuel_per_quantum narrowed to a single unit
//   host-call budget - `simulate` entry loops the repeatable `parameter` host
//              import past the per-tick host-call budget
//   bad pose - mesh vertex count narrowed below the indices the guest writes
// A faulted instance must retire without touching the target (sentinel pixels
// byte-identical), refuse Owner and Replay draws afterwards, and leave a
// healthy sibling instance of the same package rendering normally. Open/Close
// lifecycle failures are intentionally out of scope.
//
//   shader-cloth-fault-tests <wasm-cloth-dir> <wasm-cloth-resize-dir> [--require-es30]
#define main cloth_move_replay_main
#include "ClothPackageReplay.cpp"
#undef main

namespace {

    struct Outcome {
        bool rendered = false;
        bool ended = false;  // project Error / Complete, or a rejected observe/authorize/render
        std::string error;
    };

    // Drive one instance tick by tick (mirroring ClothPackageReplay) until its
    // first successful Owner draw or until the host ends the instance.
    Outcome drive(s::Instance &instance,
        wasm::WindowWorkerPool &pool,
        const Targets &targets,
        const s::Values &defaults,
        bool resize) {
        Outcome outcome;
        Box capture = REST;
        const auto source = targets.src();
        const auto target = targets.dst();
        for (std::uint64_t tick = 1; tick <= 90 && !outcome.rendered && !outcome.ended; ++tick) {
            const Box previous = capture;
            if (resize) {
                capture.x += tick < 12 ? -4.25 : 4.25;
                capture.y += tick < 12 ? -2.125 : 2.125;
                capture.w = tick % 2 ? 640 : 620.375;
                capture.h = tick % 2 ? 360 : 380.625;
            } else {
                capture.x += 8;
                capture.y += 3;
            }
            auto wire = observation(tick, capture, previous, true);
            if (resize) {
                wire.event = HYPRIMATE_RESIZE;
                wire.previous_event = tick == 1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT
                                                : static_cast<std::uint32_t>(HYPRIMATE_RESIZE);
                wire.flags &= ~HYPRIMATE_WINDOW_MOVE_HELD;
                wire.flags |= HYPRIMATE_WINDOW_RESIZE_HELD;
                wire.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
            }
            wire.scale = 1;  // normalized v3 workers are scale-1 only
            std::string error;
            HyprimateWindowStepResultV1 step{};
            if (!instance.observe_window(wire, defaults, step, error)) {
                outcome.ended = true;
                outcome.error = error;
                break;
            }
            wire.phase = HYPRIMATE_WINDOW_PROJECT;
            wire.delta_s = 0;
            s::Frame frame{};
            frame.tick = tick;
            frame.seed = SEED;
            frame.event = resize ? s::Event::Resize : s::Event::Move;
            frame.elapsed = static_cast<float>(wire.event_elapsed_s);
            frame.delta = static_cast<float>(DT);
            frame.width = static_cast<float>(capture.w);
            frame.height = static_cast<float>(capture.h);
            frame.scale = 1;
            frame.geometry = {static_cast<float>(capture.x),
                static_cast<float>(capture.y),
                static_cast<float>(capture.w),
                static_cast<float>(capture.h)};
            frame.previous_geometry = {static_cast<float>(previous.x),
                static_cast<float>(previous.y),
                static_cast<float>(previous.w),
                static_cast<float>(previous.h)};
            frame.held = true;
            const auto status = instance.project_worker_window(wire, frame, error);
            if (status == s::WindowProjectStatus::Error ||
                status == s::WindowProjectStatus::Complete) {
                outcome.ended = true;
                outcome.error = error;
                break;
            }
            if (!instance.authorize_worker_window(tick, pool, error)) {
                outcome.ended = true;
                outcome.error = error;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            if (status == s::WindowProjectStatus::Staged ||
                status == s::WindowProjectStatus::Committed) {
                if (instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error)) {
                    outcome.rendered = true;
                } else {
                    outcome.ended = true;
                    outcome.error = error;
                }
            }
        }
        return outcome;
    }

    std::vector<std::uint8_t> sentinel(const Targets &targets) {
        glBindFramebuffer(GL_FRAMEBUFFER, targets.framebuffer);
        glClearColor(0.25F, 0.5F, 0.75F, 1.0F);
        glClear(GL_COLOR_BUFFER_BIT);
        std::vector<std::uint8_t> pixels(RGBA_BYTES);
        read_rgba(targets.framebuffer, pixels);
        return pixels;
    }

    std::vector<std::uint8_t> snapshot(const Targets &targets) {
        std::vector<std::uint8_t> pixels(RGBA_BYTES);
        read_rgba(targets.framebuffer, pixels);
        return pixels;
    }

    // Insert `unreachable` (0x00) as the first instruction of the exported
    // `simulate` function. Code/data offsets are internal to the code section,
    // so growing the function body and code section by one byte (same-width LEB
    // fields) keeps the module valid and traps on the first guest entry.
    bool patch_simulate_to_trap(std::string &wasm) {
        const auto uleb = [&wasm](std::size_t &at, std::uint64_t &value) {
            value = 0;
            unsigned shift = 0;
            while (at < wasm.size()) {
                const auto byte = static_cast<unsigned char>(wasm[at++]);
                value |= std::uint64_t{byte & 0x7fU} << shift;
                if (!(byte & 0x80)) return true;
                shift += 7;
            }
            return false;
        };
        const auto put_uleb_same_width =
            [&wasm](std::size_t at, std::size_t width, std::uint64_t value) {
                for (std::size_t i = 0; i < width; ++i) {
                    auto byte = static_cast<unsigned char>(value & 0x7f);
                    value >>= 7;
                    if (i + 1 < width) byte |= 0x80;
                    wasm[at + i] = static_cast<char>(byte);
                }
            };
        const auto fits_same_width = [](std::uint64_t value, std::size_t width) {
            return width >= 8 || value < (std::uint64_t{1} << (7 * width));
        };
        std::uint64_t imported_funcs = 0, simulate_index = UINT64_MAX;
        std::size_t section_size_at = 0, section_size_width = 0;
        std::size_t body_size_at = 0, body_size_width = 0, insert_at = 0;
        std::size_t at = 8;  // wasm magic + version
        while (at < wasm.size()) {
            const auto section = static_cast<unsigned char>(wasm[at++]);
            const std::size_t field_at = at;
            std::uint64_t size = 0;
            if (!uleb(at, size)) return false;
            const std::size_t content = at;
            const std::size_t end = content + static_cast<std::size_t>(size);
            if (section == 2) {
                std::uint64_t count = 0;
                if (!uleb(at, count)) return false;
                for (std::uint64_t i = 0; i < count; ++i) {
                    for (int name = 0; name < 2; ++name) {
                        std::uint64_t length = 0;
                        if (!uleb(at, length)) return false;
                        at += static_cast<std::size_t>(length);
                    }
                    const auto kind = static_cast<unsigned char>(wasm[at++]);
                    if (kind == 0) {
                        ++imported_funcs;
                        std::uint64_t type = 0;
                        if (!uleb(at, type)) return false;
                    } else if (kind == 1) {
                        ++at;  // element type
                        std::uint64_t flags = 0, ignored = 0;
                        if (!uleb(at, flags) || !uleb(at, ignored)) return false;
                        if (flags & 1) {
                            if (!uleb(at, ignored)) return false;
                        }
                    } else if (kind == 2) {
                        std::uint64_t flags = 0, ignored = 0;
                        if (!uleb(at, flags) || !uleb(at, ignored)) return false;
                        if (flags & 1) {
                            if (!uleb(at, ignored)) return false;
                        }
                    } else if (kind == 3) {
                        at += 2;  // value type + mutability
                    } else {
                        return false;
                    }
                }
            } else if (section == 7) {
                std::uint64_t count = 0;
                if (!uleb(at, count)) return false;
                for (std::uint64_t i = 0; i < count; ++i) {
                    std::uint64_t length = 0;
                    if (!uleb(at, length)) return false;
                    const std::string name = wasm.substr(at, static_cast<std::size_t>(length));
                    at += static_cast<std::size_t>(length);
                    const auto kind = static_cast<unsigned char>(wasm[at++]);
                    std::uint64_t index = 0;
                    if (!uleb(at, index)) return false;
                    if (name == "simulate" && kind == 0) simulate_index = index;
                }
            } else if (section == 10) {
                if (simulate_index == UINT64_MAX || simulate_index < imported_funcs) return false;
                section_size_at = field_at;
                section_size_width = at - field_at;
                if (!fits_same_width(size + 1, section_size_width)) return false;
                std::uint64_t count = 0;
                if (!uleb(at, count)) return false;
                const std::uint64_t target = simulate_index - imported_funcs;
                for (std::uint64_t i = 0; i < count; ++i) {
                    const std::size_t field = at;
                    std::uint64_t body_size = 0;
                    if (!uleb(at, body_size)) return false;
                    if (i == target) {
                        body_size_at = field;
                        body_size_width = at - field;
                        if (!fits_same_width(body_size + 1, body_size_width)) return false;
                        std::uint64_t groups = 0;
                        if (!uleb(at, groups)) return false;
                        for (std::uint64_t group = 0; group < groups; ++group) {
                            std::uint64_t run_length = 0;
                            if (!uleb(at, run_length)) return false;
                            ++at;  // value type
                        }
                        insert_at = at;
                        put_uleb_same_width(body_size_at, body_size_width, body_size + 1);
                        put_uleb_same_width(section_size_at, section_size_width, size + 1);
                        wasm.insert(insert_at, 1, '\0');
                        return true;
                    }
                    at += static_cast<std::size_t>(body_size);
                }
                return false;
            }
            at = end;
        }
        return false;
    }

    // Insert an unrolled preamble at the entry of the late helper called by
    // the `simulate` thunk (after the impl has read the job and staged its
    // outputs) that calls the repeatable `parameter` host import (slot 0,
    // scratch guest offset) far more times than the per-tick host-call
    // budget (64). The parameter read is side-effect free apart from its
    // scratch write and may repeat indefinitely, so the budget trap is the
    // only thing that can stop it; the uncommitted packet is then discarded
    // whole. Section and body sizes are re-encoded canonically rather than
    // kept same-width, since the preamble is hundreds of bytes.
    bool patch_simulate_to_exhaust_host_calls(std::string &wasm, int repetitions) {
        const auto put_uleb = [](std::string &out, std::uint64_t value) {
            do {
                auto byte = static_cast<unsigned char>(value & 0x7f);
                value >>= 7;
                if (value) byte |= 0x80;
                out.push_back(static_cast<char>(byte));
            } while (value);
        };
        const auto read_uleb = [&wasm](std::size_t &at, std::uint64_t &value) {
            value = 0;
            unsigned shift = 0;
            while (at < wasm.size()) {
                const auto byte = static_cast<unsigned char>(wasm[at++]);
                value |= std::uint64_t{byte & 0x7f} << shift;
                if (!(byte & 0x80)) return true;
                shift += 7;
            }
            return false;
        };
        const auto read_name = [&wasm, &read_uleb](std::size_t &at, std::string &name) {
            std::uint64_t length = 0;
            if (!read_uleb(at, length) || length > wasm.size() - at) return false;
            name = wasm.substr(at, static_cast<std::size_t>(length));
            at += static_cast<std::size_t>(length);
            return true;
        };
        std::uint64_t imported_funcs = 0, parameter_index = UINT64_MAX, simulate_index = UINT64_MAX;
        std::uint64_t memory_pages = 0;
        std::size_t code_id_at = 0, code_end = 0;
        std::uint64_t code_count = 0;
        std::vector<std::pair<std::size_t, std::size_t>> bodies;
        std::size_t target_content_at = 0, target_insert_at = 0, target_end = 0;
        std::uint64_t target_body = UINT64_MAX;
        std::size_t at = 8;
        while (at < wasm.size()) {
            const std::size_t section_at = at;
            const auto section = static_cast<unsigned char>(wasm[at++]);
            std::uint64_t size = 0;
            if (!read_uleb(at, size) || size > wasm.size() - at) return false;
            const std::size_t end = at + static_cast<std::size_t>(size);
            if (section == 2) {
                std::uint64_t count = 0;
                if (!read_uleb(at, count)) return false;
                for (std::uint64_t i = 0; i < count; ++i) {
                    std::string module, name;
                    if (!read_name(at, module) || !read_name(at, name) || at >= end) return false;
                    const auto kind = static_cast<unsigned char>(wasm[at++]);
                    if (kind == 0) {
                        if (name == "parameter") parameter_index = imported_funcs;
                        ++imported_funcs;
                        std::uint64_t type = 0;
                        if (!read_uleb(at, type)) return false;
                    } else if (kind == 1) {
                        ++at;
                        std::uint64_t flags = 0, ignored = 0;
                        if (!read_uleb(at, flags) || !read_uleb(at, ignored)) return false;
                        if (flags & 1) {
                            if (!read_uleb(at, ignored)) return false;
                        }
                    } else if (kind == 2) {
                        std::uint64_t flags = 0, ignored = 0;
                        if (!read_uleb(at, flags) || !read_uleb(at, ignored)) return false;
                        if (flags & 1) {
                            if (!read_uleb(at, ignored)) return false;
                        }
                    } else if (kind == 3) {
                        at += 2;
                    } else {
                        return false;
                    }
                }
            } else if (section == 5) {
                std::uint64_t count = 0, flags = 0, minimum = 0, ignored = 0;
                if (!read_uleb(at, count) || count != 1 || !read_uleb(at, flags) ||
                    !read_uleb(at, minimum))
                    return false;
                if ((flags & 1) && !read_uleb(at, ignored)) return false;
                memory_pages = minimum;
            } else if (section == 7) {
                std::uint64_t count = 0;
                if (!read_uleb(at, count)) return false;
                for (std::uint64_t i = 0; i < count; ++i) {
                    std::string name;
                    if (!read_name(at, name) || at >= end) return false;
                    const auto kind = static_cast<unsigned char>(wasm[at++]);
                    std::uint64_t index = 0;
                    if (!read_uleb(at, index)) return false;
                    if (name == "simulate" && kind == 0) simulate_index = index;
                }
            } else if (section == 10) {
                if (parameter_index == UINT64_MAX || simulate_index == UINT64_MAX ||
                    simulate_index < imported_funcs || memory_pages < 2)
                    return false;
                code_id_at = section_at;
                code_end = end;
                if (!read_uleb(at, code_count)) return false;
                const std::uint64_t simulate_body = simulate_index - imported_funcs;
                for (std::uint64_t i = 0; i < code_count; ++i) {
                    const std::size_t field_at = at;
                    std::uint64_t body_size = 0;
                    if (!read_uleb(at, body_size) || body_size > end - at) return false;
                    const std::size_t body_end = at + static_cast<std::size_t>(body_size);
                    bodies.emplace_back(field_at, body_end);
                    at = body_end;
                }
                if (simulate_body >= code_count) return false;
                // The exported `simulate` is a thunk (call impl, call late
                // helper, end). The preamble goes at the late helper's entry:
                // by then the impl has read the job (the worker callback
                // rejects other host ops before that) and staged its outputs
                // into the uncommitted packet, so exhaustion there discards
                // the whole invocation with the target untouched. The thunk
                // body is only calls and end, which is all that is parsed.
                std::uint64_t late_index = UINT64_MAX;
                {
                    std::size_t thunk_at = bodies[static_cast<std::size_t>(simulate_body)].first;
                    std::uint64_t thunk_size = 0;
                    if (!read_uleb(thunk_at, thunk_size)) return false;
                    const std::size_t thunk_end = thunk_at + static_cast<std::size_t>(thunk_size);
                    std::uint64_t groups = 0;
                    if (!read_uleb(thunk_at, groups)) return false;
                    for (std::uint64_t group = 0; group < groups; ++group) {
                        std::uint64_t run_length = 0;
                        if (!read_uleb(thunk_at, run_length) || thunk_at >= thunk_end) return false;
                        ++thunk_at;
                    }
                    while (thunk_at < thunk_end) {
                        const auto opcode = static_cast<unsigned char>(wasm[thunk_at++]);
                        if (opcode == 0x0b) break;
                        if (opcode != 0x10) return false;
                        std::uint64_t callee = 0;
                        if (!read_uleb(thunk_at, callee)) return false;
                        late_index = callee;
                    }
                }
                if (late_index == UINT64_MAX || late_index < imported_funcs ||
                    late_index == simulate_index)
                    return false;
                target_body = late_index - imported_funcs;
                if (target_body >= code_count) return false;
                {
                    std::size_t body_at = bodies[static_cast<std::size_t>(target_body)].first;
                    std::uint64_t body_size = 0;
                    if (!read_uleb(body_at, body_size)) return false;
                    target_content_at = body_at;
                    target_end = body_at + static_cast<std::size_t>(body_size);
                    std::uint64_t groups = 0;
                    if (!read_uleb(body_at, groups)) return false;
                    for (std::uint64_t group = 0; group < groups; ++group) {
                        std::uint64_t run_length = 0;
                        if (!read_uleb(body_at, run_length) || body_at >= target_end) return false;
                        ++body_at;
                    }
                    target_insert_at = body_at;
                }
                // Scratch: mid initial guest memory, beyond the guest's
                // statics/stack/heap working set and below its stack top;
                // the under-budget control verifies this offset is unused
                // (offset 0 and the last page are live guest state).
                const std::uint64_t scratch = memory_pages * 65536 / 2;
                const auto put_sleb = [](std::string &out, std::int64_t value) {
                    bool more = true;
                    while (more) {
                        auto byte = static_cast<unsigned char>(value & 0x7f);
                        value >>= 7;
                        more = (value != 0 || (byte & 0x40)) && (value != -1 || !(byte & 0x40));
                        if (more) byte |= 0x80;
                        out.push_back(static_cast<char>(byte));
                    }
                };
                std::string preamble;
                for (int i = 0; i < repetitions; ++i) {
                    preamble.push_back(static_cast<char>(0x41));
                    preamble.push_back(0);
                    preamble.push_back(static_cast<char>(0x41));
                    put_sleb(preamble, static_cast<std::int64_t>(scratch));
                    preamble.push_back(static_cast<char>(0x10));
                    put_uleb(preamble, parameter_index);
                    preamble.push_back(static_cast<char>(0x1a));
                }
                std::string content;
                put_uleb(content, code_count);
                for (std::uint64_t i = 0; i < code_count; ++i) {
                    const auto [begin, body_end] = bodies[static_cast<std::size_t>(i)];
                    if (i != target_body) {
                        content.append(wasm, begin, body_end - begin);
                    } else {
                        put_uleb(content, (target_end - target_content_at) + preamble.size());
                        content.append(wasm, target_content_at, target_insert_at - target_content_at);
                        content += preamble;
                        content.append(wasm, target_insert_at, target_end - target_insert_at);
                    }
                }
                std::string rebuilt = wasm.substr(0, code_id_at + 1);
                put_uleb(rebuilt, content.size());
                rebuilt += content;
                rebuilt.append(wasm, code_end, wasm.size() - code_end);
                wasm = std::move(rebuilt);
                return true;
            }
            at = end;
        }
        return false;
    }

    enum class Fault { Trap, Fuel, HostCalls, BadPose };

    void fault_case(const char *manifest,
        bool resize,
        Fault fault,
        const char *name,
        wasm::WindowWorkerPool &pool,
        const Targets &targets) {
        auto loaded = s::load_package((std::string(manifest) + "/effect.json").c_str());
        require(static_cast<bool>(loaded), loaded ? "" : loaded.error());
        auto defaults = s::parameter_values(*loaded);
        require(static_cast<bool>(defaults), defaults ? "" : defaults.error());

        // Healthy sibling program from the same unmutated package.
        s::Program healthy;
        std::string error;
        {
            auto copy = loaded;
            require(
                healthy.initialize_window(std::move(*copy), *defaults, error, eglGetProcAddress),
                "healthy program: " + error);
        }

        if (fault == Fault::Trap) {
            require(patch_simulate_to_trap(loaded->wasm), "could not patch simulate to trap");
        } else if (fault == Fault::HostCalls) {
            require(patch_simulate_to_exhaust_host_calls(loaded->wasm, 80),
                "could not patch simulate to exhaust the host-call budget");
        } else if (fault == Fault::Fuel) {
            require(loaded->window_lifecycle.has_value(), "cloth package has no worker lifecycle");
            loaded->window_lifecycle->worker_fuel_per_quantum = 1;
        } else {
            require(!loaded->meshes.empty() && loaded->meshes.front().count > 6,
                "cloth mesh count too small to narrow");
            loaded->meshes.front().count = 6;  // guest indices reach 3248
        }

        s::Program program;
        require(program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress),
            std::string("faulted program (" + std::string(name) + "): ") + error);
        s::Instance bad;
        require(bad.initialize(program, WIDTH, HEIGHT, error),
            std::string("faulted instance (") + name + "): " + error);

        const auto before = sentinel(targets);
        const auto outcome = drive(bad, pool, targets, *defaults, resize);
        std::printf("%s fault=%s ended=%d rendered=%d error=%s\n",
            resize ? "resize" : "move",
            name,
            outcome.ended ? 1 : 0,
            outcome.rendered ? 1 : 0,
            outcome.error.c_str());
        require(!outcome.rendered, std::string(name) + ": faulted Cloth instance rendered");
        require(outcome.ended, std::string(name) + ": faulted Cloth instance never retired");
        // HostCalls: the preamble parameter reads are valid and repeatable,
        // so budget exhaustion is the only trap source; the under-budget
        // differential control in run_package proves the patched guest
        // otherwise renders normally.
        require(snapshot(targets) == before,
            std::string(name) + ": faulted Cloth instance touched the target");

        const auto source = targets.src();
        const auto target = targets.dst();
        require(!bad.render_window(source, target, s::WindowDrawMode::Owner, 91, error),
            std::string(name) + ": retired instance accepted an Owner draw");
        require(!bad.render_window(source, target, s::WindowDrawMode::Replay, 91, error),
            std::string(name) + ": retired instance accepted a Replay draw");
        require(
            snapshot(targets) == before, std::string(name) + ": retired draw touched the target");
        require(glGetError() == GL_NO_ERROR, std::string(name) + ": GL error after fault");

        // A healthy sibling of the same package must still render.
        s::Instance sibling;
        require(sibling.initialize(healthy, WIDTH, HEIGHT, error), "sibling initialize: " + error);
        const auto healthy_outcome = drive(sibling, pool, targets, *defaults, resize);
        require(healthy_outcome.rendered,
            std::string(name) +
                ": healthy sibling did not render after fault: " + healthy_outcome.error);
        require(
            snapshot(targets) != before, std::string(name) + ": sibling draw left sentinel pixels");
        std::printf("%s fault=%s sibling rendered\n", resize ? "resize" : "move", name);
    }

    void healthy_control(
        const char *manifest, bool resize, wasm::WindowWorkerPool &pool, const Targets &targets) {
        auto loaded = s::load_package((std::string(manifest) + "/effect.json").c_str());
        require(static_cast<bool>(loaded), loaded ? "" : loaded.error());
        auto defaults = s::parameter_values(*loaded);
        require(static_cast<bool>(defaults), defaults ? "" : defaults.error());
        s::Program program;
        std::string error;
        require(program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress),
            "healthy program: " + error);
        s::Instance instance;
        require(instance.initialize(program, WIDTH, HEIGHT, error), "healthy instance: " + error);
        const auto before = sentinel(targets);
        const auto outcome = drive(instance, pool, targets, *defaults, resize);
        require(outcome.rendered, "healthy Cloth instance did not render: " + outcome.error);
        require(snapshot(targets) != before, "healthy Cloth draw left sentinel pixels");
        std::printf("%s healthy control rendered\n", resize ? "resize" : "move");
    }

    // Differential control for the host-call fault: the same patched guest
    // with only eight preamble parameter reads (well under the 64-call
    // budget) must render normally, proving the patch machinery is sound
    // and that budget exhaustion is what stops the 80-read variant. The
    // exact stop count (64) is asserted at the WASM runtime layer in
    // RuntimeTests; the worker layer wraps the trap in a generic lease
    // error and exposes no per-lane host-call statistics on the Instance.
    void host_call_under_budget_control(
        const char *manifest, bool resize, wasm::WindowWorkerPool &pool, const Targets &targets) {
        auto loaded = s::load_package((std::string(manifest) + "/effect.json").c_str());
        require(static_cast<bool>(loaded), loaded ? "" : loaded.error());
        auto defaults = s::parameter_values(*loaded);
        require(static_cast<bool>(defaults), defaults ? "" : defaults.error());
        require(patch_simulate_to_exhaust_host_calls(loaded->wasm, 8),
            "could not patch simulate (under-budget control)");
        s::Program program;
        std::string error;
        require(program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress),
            "under-budget program: " + error);
        s::Instance instance;
        require(instance.initialize(program, WIDTH, HEIGHT, error), "under-budget instance: " + error);
        const auto before = sentinel(targets);
        const auto outcome = drive(instance, pool, targets, *defaults, resize);
        require(outcome.rendered,
            "under-budget Cloth instance did not render: " + outcome.error);
        require(snapshot(targets) != before, "under-budget Cloth draw left sentinel pixels");
        std::printf("%s host_call_budget under-budget control (8 reads) rendered\n",
            resize ? "resize" : "move");
    }

    void run_package(const char *manifest, bool resize, bool require_es30) {
        gl_harness::CContext context(WIDTH, HEIGHT);
        require(context.valid(), "SKIP: no GLES context");
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (require_es30 && (major != 3 || minor != 0))
            throw std::runtime_error("SKIP: requires actual GLES 3.0");
        Targets targets;
        auto pool = s::make_window_worker_pool();
        require(static_cast<bool>(pool), "cannot create the worker pool");
        healthy_control(manifest, resize, *pool, targets);
        fault_case(manifest, resize, Fault::Trap, "trap", *pool, targets);
        fault_case(manifest, resize, Fault::Fuel, "fuel", *pool, targets);
        fault_case(manifest, resize, Fault::HostCalls, "host_call_budget", *pool, targets);
        host_call_under_budget_control(manifest, resize, *pool, targets);
        fault_case(manifest, resize, Fault::BadPose, "bad_pose", *pool, targets);
    }

}  // namespace

int main(int argc, char **argv) try {
    const bool es30 = argc == 4 && std::string_view(argv[3]) == "--require-es30";
    if (argc != 3 && !es30) {
        std::fprintf(stderr,
            "usage: %s <wasm-cloth-dir> <wasm-cloth-resize-dir> [--require-es30]\n",
            argv[0]);
        return 2;
    }
    run_package(argv[1], false, es30);
    run_package(argv[2], true, es30);
    return 0;
} catch (const std::exception &e) {
    if (std::string_view(e.what()).starts_with("SKIP:")) {
        std::fprintf(stderr, "%s\n", e.what());
        return 77;
    }
    std::fprintf(stderr, "Cloth fault tests: %s\n", e.what());
    return 1;
}
