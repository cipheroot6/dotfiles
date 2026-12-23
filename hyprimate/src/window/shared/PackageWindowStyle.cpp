#include "window/shared/PackageWindowStyle.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <exception>
#include <string_view>
#include <utility>

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/output/Monitor.hpp>

#include "shader/GlesRuntime.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"
#include "perf/WorkerReceiptMarker.hpp"
#include "window/shared/EdgeFrame.hpp"
#include "window/WindowAnimationGeometry.hpp"
#include "perf/SmokeEvidence.hpp"

using namespace hyprimate;
using namespace hyprimate::animation;

namespace {
    constexpr std::array EVENTS{shader::Event::Open, shader::Event::Close,
        shader::Event::Move, shader::Event::Resize};
    constexpr std::array EVENT_NAMES{"open", "close", "move", "resize"};
    constexpr std::size_t OPEN = 0, CLOSE = 1, MOVE = 2, RESIZE = 3;
#ifdef HYPRIMATE_DIAGNOSTICS
    void trace_package_window_event(const char *event, std::uint64_t seed) noexcept {
        if (!smoke_evidence::enabled()) return;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch());
        std::fprintf(stderr, "[hyprimate] package-window event=%s seed=%llu mono_ns=%llu backend=package\n",
            event, static_cast<unsigned long long>(seed), static_cast<unsigned long long>(ns.count()));
    }
#endif


    constexpr std::size_t motion_index(MotionKind kind) noexcept {
        return kind == MotionKind::Move ? MOVE : RESIZE;
    }

    bool motion_event(shader::Event event) noexcept {
        return event == shader::Event::Move || event == shader::Event::Resize;
    }

    bool trusted_package(const SPackageWindowSelection &selection) noexcept {
        return selection.program && selection.program->origin == shader::WindowProgramOrigin::TrustedSwarm;
    }

    bool active_duration(const SPackageWindowSelection &selection) noexcept {
        return selection.program && (selection.duration > 0 ||
            (selection.duration < 0 && trusted_package(selection)));
    }

    bool mapped_blur_supported(const SPackageWindowSelection &selection) noexcept {
        if (!selection.program) return false;
        const auto &profile = selection.program->program.package().window_lifecycle;
        // A plain package pairs its own color render with a matte; a lifecycle one needs the shape source.
        return !profile || profile->maps_blur();
    }

    bool same_value_bits(const shader::Value &left, const shader::Value &right) noexcept {
        if (left.type != right.type || left.integer != right.integer) return false;
        for (std::size_t i = 0; i < left.numbers.size(); ++i)
            if (std::bit_cast<std::uint32_t>(left.numbers[i]) !=
                std::bit_cast<std::uint32_t>(right.numbers[i])) return false;
        return true;
    }

    bool update_values(shader::Values &target, const shader::Values &source,
        SPackageWindowBackend::ValuesUpdater updater) noexcept {
        if (updater) return updater(target, source);
        bool changed = false;
        for (std::size_t i = 0; i < target.size(); ++i) {
            if (same_value_bits(target[i], source[i])) continue;
            target[i] = source[i];
            changed = true;
        }
        return changed;
    }

    void refresh_trusted_package_banks(SPackageWindowState &state,
        const SPackageWindowBackend::Settings &resources, SPackageWindowBackend::ValuesUpdater updater) noexcept {
        const auto active = state.banks[static_cast<std::size_t>(state.event)].program;
        if (!active || active->origin != shader::WindowProgramOrigin::TrustedSwarm) return;
        for (std::size_t i = 0; i < state.banks.size(); ++i) {
            auto &bank = state.banks[i];
            const auto &current = resources[i];
            if (bank.program != active || current.program != active || !trusted_package(current)) continue;
            update_values(bank.values, current.values, updater);
            bank.duration = current.duration;
            bank.selected = current.selected;
            bank.request_valid = current.request_valid;
        }
    }

    bool retain_trusted_package_bank(SPackageWindowState &state,
        const SPackageWindowBackend::ResourceData &resources, std::size_t target_index,
        SPackageWindowBackend::ValuesUpdater updater) noexcept {
        const auto source_index = static_cast<std::size_t>(state.event);
        const auto &source = state.banks[source_index];
        auto &target = state.banks[target_index];
        const auto &current = resources.prepared[target_index];
        if (!trusted_package(source)) return true;
        if (target.program != source.program || current.program != source.program || !trusted_package(current))
            return false;
        update_values(target.values, source.values, nullptr);
        update_values(target.values, current.values, updater);
        target.duration = current.duration;
        target.selected = current.selected;
        target.request_valid = current.request_valid;
        return true;
    }

    void trace_failure(SPackageWindowState &state, shader::Event event, std::string_view reason) noexcept {
        state.failed = true;
        try {
            const bool instance_only = !state.banks[static_cast<std::size_t>(event)].allow_native_fallback ||
                (event == shader::Event::Close && state.renderer &&
                    state.renderer->requests_retained_close_recenter());
            LOG(Log::WARN, "[hyprimate] shader {} {}: {}", EVENT_NAMES[static_cast<std::size_t>(event)],
                instance_only ? "instance fault" : "using native fallback", reason);
        } catch (const std::bad_alloc &) {}
    }

    void store_box(double (&out)[4], const Box &box) noexcept {
        out[0] = box.x; out[1] = box.y; out[2] = box.w; out[3] = box.h;
    }

    std::uint32_t edge_code(std::optional<Edge> edge) noexcept {
        if (!edge) return HYPRIMATE_WINDOW_EDGE_NONE;
        switch (*edge) {
            case Edge::Top: return HYPRIMATE_WINDOW_EDGE_TOP;
            case Edge::Bottom: return HYPRIMATE_WINDOW_EDGE_BOTTOM;
            case Edge::Left: return HYPRIMATE_WINDOW_EDGE_LEFT;
            case Edge::Right: return HYPRIMATE_WINDOW_EDGE_RIGHT;
        }
        return HYPRIMATE_WINDOW_EDGE_NONE;
    }

    Edge configured_edge(shader::WindowEdge edge) noexcept {
        switch (edge) {
            case shader::WindowEdge::Top: return Edge::Top;
            case shader::WindowEdge::Bottom: return Edge::Bottom;
            case shader::WindowEdge::Left: return Edge::Left;
            case shader::WindowEdge::Right: return Edge::Right;
        }
        return Edge::Bottom;
    }

    CloseSide configured_side(shader::WindowCloseSide side) noexcept {
        switch (side) {
            case shader::WindowCloseSide::Auto: return CloseSide::Auto;
            case shader::WindowCloseSide::Nearest: return CloseSide::Nearest;
            case shader::WindowCloseSide::Origin: return CloseSide::Origin;
            case shader::WindowCloseSide::Top: return CloseSide::Top;
            case shader::WindowCloseSide::Bottom: return CloseSide::Bottom;
            case shader::WindowCloseSide::Left: return CloseSide::Left;
            case shader::WindowCloseSide::Right: return CloseSide::Right;
        }
        return CloseSide::Auto;
    }

    std::optional<Edge> preferred_edge(const shader::WindowEdgeFrame &rule,
        const shader::Values &values) noexcept {
        switch (values[*rule.preferred_parameter].integer) {
            case -1: return rule.fallback ? std::optional{configured_edge(*rule.fallback)} : std::nullopt;
            case HYPRIMATE_WINDOW_EDGE_TOP: return Edge::Top;
            case HYPRIMATE_WINDOW_EDGE_BOTTOM: return Edge::Bottom;
            case HYPRIMATE_WINDOW_EDGE_LEFT: return Edge::Left;
            case HYPRIMATE_WINDOW_EDGE_RIGHT: return Edge::Right;
            default: return std::nullopt;
        }
    }
    std::uint32_t edge_side_bits(EdgeSet sides) noexcept {
        std::uint32_t bits = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE;
        if (sides.has(Edge::Top)) bits |= 1U << HYPRIMATE_WINDOW_EDGE_TOP;
        if (sides.has(Edge::Bottom)) bits |= 1U << HYPRIMATE_WINDOW_EDGE_BOTTOM;
        if (sides.has(Edge::Left)) bits |= 1U << HYPRIMATE_WINDOW_EDGE_LEFT;
        if (sides.has(Edge::Right)) bits |= 1U << HYPRIMATE_WINDOW_EDGE_RIGHT;
        return bits;
    }


    std::uint64_t next_continuation_epoch() noexcept {
        static std::atomic<std::uint64_t> next{0};
        auto value = next.load(std::memory_order_relaxed);
        while (value != UINT64_MAX) {
            if (next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed))
                return value + 1;
        }
        return 0;
    }

    bool configure_event(SPackageWindowState &state, const Place &place, shader::Event event, bool retained) {
        const auto &selection = state.banks[static_cast<std::size_t>(event)];
        const auto &profile = *selection.program->program.package().window_lifecycle;
        const auto epoch = selection.program->program.package().continuations.empty() ? 0 : next_continuation_epoch();
        if (!selection.program->program.package().continuations.empty() && !epoch) return false;
        if (profile.worker_obstacles) {
            if (place.near.obstacles.size() > HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES) return false;
            state.worker_obstacles = {};
            state.worker_obstacles.count = static_cast<std::uint32_t>(place.near.obstacles.size());
            for (std::size_t i = 0; i < place.near.obstacles.size(); ++i) {
                const auto &box = place.near.obstacles[i];
                state.worker_obstacles.boxes[i][0] = box.x;
                state.worker_obstacles.boxes[i][1] = box.y;
                state.worker_obstacles.boxes[i][2] = box.w;
                state.worker_obstacles.boxes[i][3] = box.h;
            }
            if (!wasm::valid_worker_obstacles(state.worker_obstacles)) return false;
        }
        if (profile.edge_sides && (event == shader::Event::Open || event == shader::Event::Close)) {
            const auto &body = event == shader::Event::Open ? place.goal_body : place.body;
            if (place.near.alone) {
                state.edge_sides =
                    HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE | HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;
            } else {
                const auto resolved = resolve_edge_sides(body, place.screen, place.near.tiled_goals);
                state.edge_sides = edge_side_bits(resolved);
            }
        }
        const auto &rule = event == shader::Event::Open ? profile.open_edge : profile.close_edge;
        state.edge_frame.reset();
        if ((event == shader::Event::Open || event == shader::Event::Close) && rule) {
            const bool open = event == shader::Event::Open;
            const auto &body = open ? place.goal_body : place.body;
            const auto &capture = open ? place.rest_capture : place.capture;
            const auto &bounds = rule->bounds == shader::WindowEdgeBounds::Screen ? place.screen : place.work_area;
            if (rule->preferred_parameter) {
                if (const auto edge = preferred_edge(*rule, selection.values))
                    state.edge_frame = resolve_edge_frame(body, capture, bounds,
                        place.near.tiled_goals, *edge, true);
            } else {
                const auto fallback = configured_edge(*rule->fallback);
                state.edge_frame = open
                    ? resolve_edge_frame(body, capture, bounds, place.near.tiled_goals,
                        fallback, place.near.alone)
                    : resolve_close_edge_frame(body, capture, bounds, place.near.tiled_goals,
                        fallback, configured_side(rule->side),
                        state.opening_edge ? state.opening_edge : place.opening_edge, place.near.alone);
                if (!state.edge_frame) return false;
            }
        }
        state.previous_event = retained ? static_cast<std::uint32_t>(state.event) : HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
        state.event = event;
        state.event_seed = place.seed;
        state.continuation_epoch = epoch;
        state.event_entry = true;
        state.retained_entry = retained;
        state.elapsed = 0;
        state.window_elapsed = 0;
        state.duration = selection.duration;
        store_box(state.observation.body, place.body);
        store_box(state.observation.capture, place.capture);
        store_box(state.observation.goal_body, place.goal_body);
        store_box(state.observation.rest_capture, place.rest_capture);
        store_box(state.observation.screen, place.screen);
        store_box(state.observation.work_area, place.work_area);
        state.pointer_valid = place.near.cursor.has_value();
        if (place.near.cursor) {
            state.observation.pointer[0] = place.near.cursor->x;
            state.observation.pointer[1] = place.near.cursor->y;
        }
        if (event == shader::Event::Open && state.edge_frame) state.opening_edge = state.edge_frame->edge;
        return true;
    }

    bool begin(SPackageWindowState &state, const Place &place, const SPackageWindowBackend::Settings &settings,
        shader::Event event, shader::WindowHandoff handoff = {}) try {
        const auto &selection = settings[static_cast<std::size_t>(event)];
        state.banks = settings;
        state.event = event;
        if (!active_duration(selection) || !is_usable(place.capture)) return false;
        const bool profile = selection.program->program.package().window_lifecycle.has_value();
        const auto seed = state.seed;
        auto renderer = std::make_unique<shader::WindowRenderer>(selection.program, profile ? seed : place.seed);
        if (!handoff.bytes.empty() && !renderer->set_window_handoff(std::move(handoff))) return false;
        std::string error;
        const auto &initial_capture = profile && event == shader::Event::Open &&
            selection.program->program.package().window_lifecycle->worker_version
            ? place.rest_capture : place.capture;
        if ((!profile || event != shader::Event::Close) && !renderer->resize(initial_capture, place.scale, error)) {
            trace_failure(state, event, error);
            return false;
        }
        auto banks = std::move(state.banks);
        state = SPackageWindowState{.renderer = std::move(renderer), .seed = profile ? seed : place.seed,
            .duration = selection.duration, .event = event, .banks = std::move(banks)};
        if (profile) {
            state.monitor = place.monitor;
            state.scale = place.scale;
            state.workspace = place.workspace;
            state.opening_edge = place.opening_edge;
            if (!configure_event(state, place, event, false)) return false;
        }
        if (place.near.cursor) {
            state.pointer_x = static_cast<float>((place.near.cursor->x - place.capture.x) / place.capture.w);
            state.pointer_y = static_cast<float>((place.near.cursor->y - place.capture.y) / place.capture.h);
            state.pointer_valid = std::isfinite(state.pointer_x) && std::isfinite(state.pointer_y);
            if (!state.pointer_valid) state.pointer_x = state.pointer_y = 0.5F;
        }
        if (event == shader::Event::Open) {
            try {
                LOG(Log::DEBUG, "[hyprimate] shader open source copies=0 copy_bytes=0");
            } catch (const std::bad_alloc &) {}
        }
        return true;
    } catch (const std::exception &error) {
        trace_failure(state, event, error.what());
        return false;
    }
    std::array<float, 4> geometry(const Box &box) noexcept {
        return {static_cast<float>(box.x), static_cast<float>(box.y),
            static_cast<float>(box.w), static_cast<float>(box.h)};
    }

    hyprimate::animation::Frame tick(SPackageWindowState &state, const Step &step) noexcept {
        const bool MOTION = motion_event(state.event);
        const auto DELTA = static_cast<float>(step.elapsed);
        const auto PREVIOUS = state.elapsed;
        state.elapsed = MOTION ? PREVIOUS + DELTA : std::min(state.duration, PREVIOUS + DELTA);
        const auto *sample = step.motion_geometry ? &*step.motion_geometry : nullptr;
        const bool SETTLING = MOTION && sample && !sample->active;
        if (MOTION) {
            state.settle_elapsed = SETTLING ? std::min(state.duration, state.settle_elapsed + DELTA) : 0;
        }
        shader::Frame frame{.tick = ++state.tick, .seed = state.seed, .event = state.event,
            .progress = (MOTION ? state.settle_elapsed : state.elapsed) / state.duration,
            .elapsed = state.elapsed, .delta = MOTION ? DELTA : state.elapsed - PREVIOUS,
            .duration = state.duration,
            .width = static_cast<float>(step.capture.w), .height = static_cast<float>(step.capture.h),
            .scale = static_cast<float>(step.scale), .pointer_x = state.pointer_x,
            .pointer_y = state.pointer_y, .pointer_valid = state.pointer_valid,
            .fullscreen = step.fullscreen,
            .geometry = geometry(sample ? sample->current : step.body),
            .previous_geometry = geometry(sample ? sample->previous : step.body),
            .held = MOTION && (state.event == shader::Event::Move ? step.held : step.resize_held),
            .settling = SETTLING};
        if (sample && sample->active && sample->sample_seconds > 0) {
            const auto &from = sample->previous;
            const auto &to = sample->current;
            frame.velocity = geometry({(to.x - from.x) / sample->sample_seconds,
                (to.y - from.y) / sample->sample_seconds, (to.w - from.w) / sample->sample_seconds,
                (to.h - from.h) / sample->sample_seconds});
            for (auto &component : frame.velocity) {
                if (!std::isfinite(component)) component = 0;
            }
        }
        state.renderer->advance(frame);
        return {.running = true, .bounds = state.renderer->bounds({0, 0, step.capture.w, step.capture.h})};
    }
}


bool SPackageWindowBackend::prepare_package_selection(ResourceData &resources, shader::Event event,
    shader::Package package, shader::Values values, float duration_ms,
    shader::WindowProgramOrigin origin, std::string &error) {
    error.clear();
    std::size_t index = 0;
    switch (event) {
        case shader::Event::Open: index = OPEN; break;
        case shader::Event::Close: index = CLOSE; break;
        case shader::Event::Move: index = MOVE; break;
        case shader::Event::Resize: index = RESIZE; break;
        default:
            error = "unsupported package window event";
            return false;
    }
    const auto invalidate = [&] {
        resources.prepared[index] = {.program = {}, .values = {}, .duration = 0,
            .selected = true, .request_valid = false};
        return false;
    };
    if (!std::isfinite(duration_ms) || duration_ms < -60000 || duration_ms > 60000 ||
        (duration_ms < 0 && (origin != shader::WindowProgramOrigin::TrustedSwarm || duration_ms != -1.0F))) {
        error = "invalid package window duration";
        return invalidate();
    }
    if (duration_ms == 0) {
        resources.prepared[index] = {.program = {}, .values = {}, .duration = 0,
            .selected = true, .request_valid = true};
        return true;
    }
    try {
        auto candidate = shader::prepare_window_selection_from_package(event, std::move(package),
            std::move(values), origin, error);
        if (!candidate.program) return invalidate();
        SPackageWindowSelection next{.program = std::move(candidate.program), .values = std::move(candidate.values),
            .duration = duration_ms * 0.001F, .selected = true, .request_valid = true};
        auto &current = resources.prepared[index];
        const bool values_unchanged = current.values.size() == next.values.size() &&
            std::equal(current.values.begin(), current.values.end(), next.values.begin(), same_value_bits);
        if (current.program == next.program && values_unchanged &&
            std::bit_cast<std::uint32_t>(current.duration) == std::bit_cast<std::uint32_t>(next.duration) &&
            current.selected && current.request_valid) return true;
        current = std::move(next);
        return true;
    } catch (const std::exception &exception) {
        error = exception.what();
        return invalidate();
    }
}

SPackageWindowBackend::Prepared SPackageWindowBackend::prepare_settings(const Settings &settings) {
    return settings;
}

SPackageWindowBackend::State SPackageWindowBackend::start(const ResourceData &, std::uint64_t seed) {
    return {.renderer = {}, .seed = seed};
}

bool SPackageWindowBackend::open(State &state, const Place &place, ResourceData &resources, Effects &effects) {
    // Keep the compositor fade live for native fallback.
    if (!begin(state, place, resources.prepared, EVENTS[OPEN])) {
        if (resources.prepared[OPEN].program) note_backend_fault(resources, EVENTS[OPEN], state.banks[OPEN]);
        return false;
    }
#ifdef HYPRIMATE_DIAGNOSTICS
    trace_package_window_event("open", state.seed);
#endif
    if (state.edge_frame) effects.opening_edge = state.edge_frame->edge;
    return true;
}


bool SPackageWindowBackend::uses_window_lifecycle(const State &state) noexcept {
    return state.renderer && state.renderer->uses_window_lifecycle();
}

bool SPackageWindowBackend::accepts_partial_close_source(const State &state) noexcept {
    return state.renderer && state.renderer->accepts_partial_close_source();
}

bool SPackageWindowBackend::settles_open_alpha(const State &state, const ResourceData &) noexcept {
    return state.renderer && state.event == shader::Event::Open &&
        (state.event_entry || state.renderer->uses_window_worker()) &&
        !state.retained_entry && state.renderer->settles_open_alpha();
}

bool SPackageWindowBackend::accepts_mapped_capture(const Box &capture, double scale) noexcept {
    return shader::WindowRenderer::accepts_mapped_capture(capture, scale);
}

bool SPackageWindowBackend::accepts_motion_sample(const ResourceData &resources, MotionKind kind,
    const std::optional<Motion> &motion) noexcept {
    const auto &selection = resources.prepared[motion_index(kind)];
    if (!selection.program) return false;
    const auto &profile = selection.program->program.package().window_lifecycle;
    return !profile || profile->motion_trigger != shader::WindowMotionTrigger::Translation ||
        (motion && motion->translated);
}

bool SPackageWindowBackend::needs_visible_outputs(const ResourceData &resources) noexcept {
    for (const auto index : {MOVE, RESIZE}) {
        const auto &selection = resources.prepared[index];
        if (!active_duration(selection)) continue;
        const auto &profile = selection.program->program.package().window_lifecycle;
        if (profile && profile->output_layout) return true;
    }
    return false;
}

bool SPackageWindowBackend::is_window_lifecycle_selection(const ResourceData &resources, MotionKind kind) noexcept {
    const auto &program = resources.prepared[motion_index(kind)].program;
    return program && program->program.package().window_lifecycle.has_value();
}

bool SPackageWindowBackend::can_handoff_motion(const State &state, MotionKind kind,
    const std::optional<Motion> &motion, const ResourceData &resources, bool require_sample) noexcept {
    if (!uses_window_lifecycle(state)) return false;
    const auto index = motion_index(kind);
    const auto &target = state.banks[index];
    const auto &current = state.banks[static_cast<std::size_t>(state.event)];
    if (!active_duration(target) || target.program != resources.prepared[index].program ||
        !active_duration(resources.prepared[index])) return false;
    const auto &from = current.program->program.package().window_lifecycle;
    const auto &to = target.program->program.package().window_lifecycle;
    if (!from || !to || from->worker_version != 3 || to->worker_version != 3 ||
        !from->handoff_bytes || from->handoff_bytes != to->handoff_bytes) return false;
    return !require_sample || to->motion_trigger != shader::WindowMotionTrigger::Translation ||
        (motion && motion->translated);
}

bool SPackageWindowBackend::retain_move_during_resize(const State &state, const ResourceData &) noexcept {
    if (state.event != shader::Event::Move || !uses_window_lifecycle(state)) return false;
    const auto &selection = state.banks[MOVE];
    if (!selection.program) return false;
    const auto &profile = selection.program->program.package().window_lifecycle;
    return profile && !profile->worker_version &&
        profile->motion_trigger == shader::WindowMotionTrigger::Translation;
}

bool SPackageWindowBackend::retain_open_during_motion(const State &state, const ResourceData &resources) noexcept {
    if (state.event != shader::Event::Open || !uses_window_lifecycle(state)) return false;
    const auto &open = state.banks[OPEN];
    const auto &move = state.banks[MOVE];
    if (!open.program || open.program != move.program ||
        move.program != resources.prepared[MOVE].program || !active_duration(move) ||
        !active_duration(resources.prepared[MOVE])) return false;
    const auto &profile = open.program->program.package().window_lifecycle;
    return profile && !profile->worker_version &&
        profile->motion_trigger == shader::WindowMotionTrigger::Translation;
}

bool SPackageWindowBackend::can_retain_close(const State &state, const ResourceData &resources) noexcept {
    if (!uses_window_lifecycle(state)) return true;
    const auto &target = state.banks[CLOSE];
    if (!active_duration(target) || target.program != resources.prepared[CLOSE].program ||
        !active_duration(resources.prepared[CLOSE])) return false;
    if (target.program == state.banks[static_cast<std::size_t>(state.event)].program) return true;
    const auto &source = state.banks[static_cast<std::size_t>(state.event)].program;
    const auto &to = target.program->program.package().window_lifecycle;
    const auto &from = source->program.package().window_lifecycle;
    return motion_event(state.event) && from && to && to->worker_version == 3 &&
        from->handoff_bytes && from->handoff_bytes == to->handoff_bytes;
}
bool SPackageWindowBackend::supports_mapped_capture(const State &state, ResourceData &) noexcept {
    return state.renderer && state.event != shader::Event::Close && state.renderer->uses_capture_projection();
}

bool SPackageWindowBackend::rebind_trusted_window_lifecycle(State &state, const Step &step) noexcept {
    try {
        const auto event_index = static_cast<std::size_t>(state.event);
        if (!state.renderer || state.failed || event_index >= EVENT_COUNT ||
            !trusted_package(state.banks[event_index]) || !uses_window_lifecycle(state) ||
            state.renderer->uses_window_worker()) return false;
        if (step.monitor == state.monitor && step.scale == state.scale) return true;
        if (!std::isfinite(step.scale) || step.scale <= 0 || state.tick == UINT64_MAX) return false;

        std::string error;
        if (!state.renderer->rebind_window_lifecycle(step.capture, step.scale, state.tick + 1, error)) {
            trace_failure(state, state.event, error);
            return false;
        }
        state.monitor = step.monitor;
        state.scale = step.scale;
        state.workspace = step.workspace;
        state.observation = {};
        state.pointer_valid = false;
        state.pointer_x = state.pointer_y = 0.5F;
        state.capture_close_step.reset();
        state.close_bridge.reset();
        state.close_handoff = {};
        state.bridge_source_bound = false;
        state.rebind_pending = true;
        return true;
    } catch (const std::exception &error) {
        trace_failure(state, state.event, error.what());
    } catch (...) {
        trace_failure(state, state.event, "trusted package lifecycle rebind failed");
    }
    return false;
}


bool SPackageWindowBackend::recenter_close(const State &state) noexcept {
    if (!uses_window_lifecycle(state)) return false;
    const auto &profile = state.banks[static_cast<std::size_t>(state.event)].program->program.package().window_lifecycle;
    return profile && profile->close_placement == shader::WindowClosePlacement::Recenter;
}
hyprimate::animation::RetainedCloseRecenter SPackageWindowBackend::retained_close_recenter(
    const State &state) noexcept {
    using hyprimate::animation::RetainedCloseRecenter;
    if (!state.renderer || state.event != shader::Event::Close ||
        !state.renderer->requests_retained_close_recenter()) return RetainedCloseRecenter::None;
    return state.renderer->requires_retained_close_recenter() ? RetainedCloseRecenter::Required :
        RetainedCloseRecenter::Optional;
}
bool SPackageWindowBackend::retained_close_recenter_available(const State &state) noexcept {
    return state.renderer && !state.renderer->uses_window_worker();
}


bool SPackageWindowBackend::can_begin_motion(const ResourceData &resources, MotionKind kind, bool blurred) noexcept {
    const auto &selection = resources.prepared[motion_index(kind)];
    return active_duration(selection) && (!blurred || mapped_blur_supported(selection));
}
bool SPackageWindowBackend::requests_large_sweep(const ResourceData &resources, MotionKind kind) noexcept {
    const auto &selection = resources.prepared[motion_index(kind)];
    if (!selection.program) return false;
    const auto &package = selection.program->program.package();
    return package.window_lifecycle && !package.window_lifecycle->worker_version &&
        std::ranges::any_of(package.continuations, [](const auto &decl) {
            return !decl.diagnostic_only &&
                decl.ingress == hyprimate::animation::PublicationKind::ApprovedPrepaintObservation;
        });
}

bool SPackageWindowBackend::supports_open_blur(const ResourceData &resources) noexcept {
    return mapped_blur_supported(resources.prepared[OPEN]);
}

bool SPackageWindowBackend::mapped_blur_safe(const State &state) noexcept {
    // Only lifecycle packages keep their event banks; a plain package is its single renderer.
    if (state.renderer && !uses_window_lifecycle(state)) return true;
    return mapped_blur_supported(state.banks[static_cast<std::size_t>(state.event)]);
}

bool SPackageWindowBackend::close_blur_safe(const State &state) noexcept {
    return state.event == shader::Event::Close && state.renderer;
}

bool SPackageWindowBackend::requires_posed_close_blur(const State &state) noexcept {
    return state.event == shader::Event::Close && state.renderer &&
        state.banks[CLOSE].program->program.package().requires_posed_close_blur();
}

bool SPackageWindowBackend::close_uses_native_blur(const State &state) noexcept {
    if (state.event != shader::Event::Close || !state.renderer) return false;
    // A plain package has no retained posed shape: Hyprland blurs the native rectangle under its Close.
    if (!uses_window_lifecycle(state)) return true;
    const auto &profile = state.banks[static_cast<std::size_t>(state.event)].program->program.package().window_lifecycle;
    return profile && profile->close_blur == shader::WindowCloseBlur::NativeUnwarped;
}

bool SPackageWindowBackend::begin_motion(State &state, const Place &place, ResourceData &resources,
    MotionKind kind, ValuesUpdater update_values) {
    const auto INDEX = motion_index(kind);
    if (!state.renderer) {
        const bool begun = begin(state, place, resources.prepared, EVENTS[INDEX]);
        if (!begun && resources.prepared[INDEX].program) note_backend_fault(resources, EVENTS[INDEX], state.banks[INDEX]);
        return begun;
    }
    if (uses_window_lifecycle(state) && state.banks[INDEX].program == resources.prepared[INDEX].program &&
        state.banks[INDEX].program == state.banks[static_cast<std::size_t>(state.event)].program &&
        active_duration(state.banks[INDEX])) {
        if (!retain_trusted_package_bank(state, resources, INDEX, update_values)) return false;
        return configure_event(state, place, EVENTS[INDEX], true);
    }
    auto handoff = state.renderer && uses_window_lifecycle(state) ?
        state.renderer->take_window_handoff() : shader::WindowHandoff{};
    if (handoff.bytes.empty()) return false;
    return begin(state, place, resources.prepared, EVENTS[INDEX], std::move(handoff));
}

bool SPackageWindowBackend::uses_drawn_open_close(const State &state) noexcept {
    if (state.event != shader::Event::Open || !state.renderer || !state.renderer->uses_window_worker() ||
        !state.banks[OPEN].program) return false;
    const auto &profile = state.banks[OPEN].program->program.package().window_lifecycle;
    return profile && profile->presentation_checkpoints && profile->continue_open_to_close;
}
bool SPackageWindowBackend::requests_drawn_open_close(const ResourceData &resources) noexcept {
    const auto &target = resources.prepared[CLOSE];
    if (!target.program) return false;
    const auto &profile = target.program->program.package().window_lifecycle;
    return profile && profile->presentation_checkpoints && profile->continue_open_to_close;
}


CloseStart SPackageWindowBackend::close(State &state, const Place &place, ResourceData &resources,
    ValuesUpdater update_values) {
    if (uses_window_lifecycle(state) && can_retain_close(state, resources)) {
        const auto previous = state.event;
        const auto &target = state.banks[CLOSE];
        if (state.renderer->uses_window_worker() &&
                ((!state.accepted_worker_serial && !(state.worker_close_continuation && state.drawn_worker_serial)) ||
                    (state.accepted_worker_serial && (state.accepted_worker_monitor != place.monitor ||
                    state.accepted_worker_workspace != place.workspace || state.accepted_worker_scale != place.scale ||
                    state.accepted_worker_transform != place.output_transform))))
            return CloseStart::Declined;
        // Synchronous motion and Close share one Store; no worker handoff is needed.
        if (target.program == state.banks[static_cast<std::size_t>(previous)].program &&
            (!state.renderer->uses_window_worker() || previous == shader::Event::Open)) {
            if (state.renderer->uses_window_worker() && !state.worker_close_continuation)
                return CloseStart::Declined;
            if (!retain_trusted_package_bank(state, resources, CLOSE, update_values)) return CloseStart::Declined;
            return configure_event(state, place, EVENTS[CLOSE], true) ? CloseStart::Owned : CloseStart::Declined;
        }
        auto handoff = std::move(state.close_handoff);
        // The predecessor must survive begin() below either way: as a retired
        // raster when retirement verified, or as its still-committed pose
        // when only the handoff verified. Dropping it here is what presented
        // the flat native snapshot while Close was pending.
        auto predecessor = state.accepted_worker_serial ? std::move(state.renderer) : nullptr;
        const auto accepted_serial = state.accepted_worker_serial;
        const auto accepted_source = state.accepted_worker_source;
        const auto accepted_monitor = state.accepted_worker_monitor;
        const auto accepted_workspace = state.accepted_worker_workspace;
        const auto accepted_scale = state.accepted_worker_scale;
        const auto accepted_transform = state.accepted_worker_transform;
        if (handoff.bytes.empty()) return CloseStart::Declined;
        if (!begin(state, place, resources.prepared, EVENTS[CLOSE]) ||
            !state.renderer->set_window_handoff(std::move(handoff))) {
            if (resources.prepared[CLOSE].program) note_backend_fault(resources, EVENTS[CLOSE], state.banks[CLOSE]);
            return CloseStart::Declined;
        }
        state.close_bridge = std::move(predecessor);
        state.accepted_worker_serial = accepted_serial;
        state.accepted_worker_source = accepted_source;
        state.accepted_worker_monitor = accepted_monitor;
        state.accepted_worker_workspace = accepted_workspace;
        state.accepted_worker_scale = accepted_scale;
        state.accepted_worker_transform = accepted_transform;
        state.previous_event = static_cast<std::uint32_t>(previous);
        return CloseStart::Owned;
    }
    if (!begin(state, place, resources.prepared, EVENTS[CLOSE])) {
        if (resources.prepared[CLOSE].program) note_backend_fault(resources, EVENTS[CLOSE], state.banks[CLOSE]);
        return CloseStart::Declined;
    }
    return CloseStart::Owned;
}

bool SPackageWindowBackend::bind_close_source(State &state, const Box &source,
    const CHyprAnimationCanvas::Image &image) noexcept {
    try {
        std::string error;
        if (uses_window_lifecycle(state)) {
            const auto &v = state.observation.capture;
            if (recenter_close(state) ||
                !state.renderer->resize({v[0], v[1], v[2], v[3]}, state.scale, error)) {
                trace_failure(state, shader::Event::Close, error);
                return false;
            }
        }
        if (state.renderer && state.renderer->bind_close_source(source, image, error)) {
            const auto &capture = state.observation.capture;
            state.bridge_source_bound = source.w == capture[2] && source.h == capture[3];
            if (state.close_bridge) {
                // A non-retired predecessor replays its committed pose as a
                // closing draw over this same snapshot; bind it identically.
                // Failure is safe: the bridge draw then fails closed.
                std::string bridge_error;
                state.close_bridge->bind_close_source(source, image, bridge_error);
            }
            return true;
        }
        trace_failure(state, shader::Event::Close, error);
    } catch (const std::exception &error) {
        trace_failure(state, shader::Event::Close, error.what());
    }
    return false;
}

bool SPackageWindowBackend::bind_recentered_close_source(State &state, const Box &source,
    const Box &paint, Vec2 backing_size, const CHyprAnimationCanvas::Image &image) noexcept {
    try {
        std::string error;
        const auto &v = state.observation.capture;
        if (state.renderer && state.renderer->resize({v[0], v[1], v[2], v[3]}, state.scale, error) &&
            state.renderer->bind_recentered_close_source(source, paint, backing_size, image, error))
            return true;
        trace_failure(state, shader::Event::Close, error);
    } catch (const std::exception &error) {
        trace_failure(state, shader::Event::Close, error.what());
    }
    return false;
}

bool SPackageWindowBackend::bind_interior_close_source(State &state, const Box &source, Vec2 backing_size,
    const CHyprAnimationCanvas::Image &image) noexcept {
    try {
        std::string error;
        const auto &v = state.observation.capture;
        if (state.renderer && state.renderer->resize({v[0], v[1], v[2], v[3]}, state.scale, error) &&
            state.renderer->bind_interior_close_source(source, backing_size, image, error)) return true;
        trace_failure(state, shader::Event::Close, error);
    } catch (const std::exception &error) {
        trace_failure(state, shader::Event::Close, error.what());
    }
    return false;
}


namespace {
    HyprimateWindowObservationV1 observe_wire(SPackageWindowState &state, const Step &step) {
        HyprimateWindowObservationV1 wire{};
        if (state.pointer_valid) {
            wire.pointer[0] = state.observation.pointer[0];
            wire.pointer[1] = state.observation.pointer[1];
        }
        wire.tick = ++state.tick;
        wire.acquisition_seed = state.seed;
        wire.event_seed = state.event_seed;
        wire.event = static_cast<std::uint32_t>(state.event);
        wire.previous_event = state.previous_event;
        wire.phase = HYPRIMATE_WINDOW_OBSERVE;
        wire.flags = (state.event_entry ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0) |
            (state.retained_entry ? HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY : 0) |
            (step.dying ? HYPRIMATE_WINDOW_DYING : 0) |
            (step.stalled ? HYPRIMATE_WINDOW_STALLED : 0) |
            (step.held ? HYPRIMATE_WINDOW_MOVE_HELD : 0) |
            (step.resize_held ? HYPRIMATE_WINDOW_RESIZE_HELD : 0) |
            (step.movement_enabled ? HYPRIMATE_WINDOW_MOVEMENT_ENABLED : 0) |
            (step.open_enabled ? HYPRIMATE_WINDOW_OPEN_ENABLED : 0) |
            (step.workspace_visible ? HYPRIMATE_WINDOW_WORKSPACE_VISIBLE : 0) |
            (step.workspace_moving ? HYPRIMATE_WINDOW_WORKSPACE_MOVING : 0) |
            (step.pinned ? HYPRIMATE_WINDOW_PINNED : 0) |
            (state.pointer_valid ? HYPRIMATE_WINDOW_POINTER_VALID : 0) |
            (step.workspace_bypass ? HYPRIMATE_WINDOW_WORKSPACE_BYPASS : 0);
        wire.motion_flags = 0;
        wire.edge = edge_code(state.edge_frame ? std::optional<Edge>{state.edge_frame->edge} : std::nullopt);
        wire.opening_edge = edge_code(state.opening_edge);
        if (state.edge_frame) {
            const auto &f = *state.edge_frame;
            wire.edge_frame[0] = f.edge_distance; wire.edge_frame[1] = f.capture_far;
            wire.edge_frame[2] = f.body_near; wire.edge_frame[3] = f.body_far;
            wire.edge_frame[4] = f.body_t0; wire.edge_frame[5] = f.body_t1;
        } else std::fill(std::begin(wire.edge_frame), std::end(wire.edge_frame), 0.0);
        wire.delta_s = step.elapsed;
        state.window_elapsed += step.elapsed;
        wire.event_elapsed_s = state.window_elapsed;
        wire.requested_duration_s = state.duration;
        wire.scale = step.scale;
        store_box(wire.body, step.body); store_box(wire.capture, step.capture);
        store_box(wire.goal_body, step.goal_body); store_box(wire.rest_capture, step.rest_capture);
        store_box(wire.screen, step.screen); store_box(wire.work_area, step.work_area);
        if (step.motion) {
            const auto &m = *step.motion;
            wire.motion_flags |= HYPRIMATE_WINDOW_MOTION_SAMPLE |
                (m.translated ? HYPRIMATE_WINDOW_TRANSLATED : 0) |
                (m.resized ? HYPRIMATE_WINDOW_RESIZED : 0) |
                (m.capture_changed ? HYPRIMATE_WINDOW_CAPTURE_CHANGED : 0) |
                (m.layout_animated ? HYPRIMATE_WINDOW_LAYOUT_ANIMATED : 0) |
                (m.workspace_shifted ? HYPRIMATE_WINDOW_WORKSPACE_SHIFTED : 0);
            store_box(wire.motion_from_body, m.from_body); store_box(wire.motion_from_capture, m.from_capture);
            store_box(wire.motion_body, m.body); store_box(wire.motion_capture, m.capture);
            wire.sample_s = m.sample_seconds;
        } else {
            wire.sample_s = 0;
            std::fill(std::begin(wire.motion_from_body), std::end(wire.motion_from_body), 0.0);
            std::fill(std::begin(wire.motion_from_capture), std::end(wire.motion_from_capture), 0.0);
            std::fill(std::begin(wire.motion_body), std::end(wire.motion_body), 0.0);
            std::fill(std::begin(wire.motion_capture), std::end(wire.motion_capture), 0.0);
        }
        if (step.motion_geometry) {
            wire.motion_flags |= HYPRIMATE_WINDOW_PRESENTED_GEOMETRY |
                (step.motion_geometry->active ? HYPRIMATE_WINDOW_SELECTED_MOTION_ACTIVE : 0);
            store_box(wire.presented_body, step.motion_geometry->current);
            store_box(wire.previous_presented_body, step.motion_geometry->previous);
        } else {
            std::fill(std::begin(wire.presented_body), std::end(wire.presented_body), 0.0);
            std::fill(std::begin(wire.previous_presented_body), std::end(wire.previous_presented_body), 0.0);
        }
        return wire;
    }

    HyprimateContinuationObserveGeometryV1 continuation_geometry(const Step &step) noexcept {
        HyprimateContinuationObserveGeometryV1 result{};
        result.presentation_offset[0] = step.presentation_offset.x;
        result.presentation_offset[1] = step.presentation_offset.y;
        const auto translated = [&](const Box &box) {
            return Box{box.x + step.presentation_offset.x, box.y + step.presentation_offset.y, box.w, box.h};
        };
        store_box(result.body, translated(step.body));
        store_box(result.capture, translated(step.capture));
        if (step.motion && !step.motion->workspace_shifted &&
            (step.motion->translated || step.motion->resized)) {
            result.flags = HYPRIMATE_CONTINUATION_HAS_MOTION;
            store_box(result.from_capture, translated(step.motion->from_capture));
        }
        return result;
    }

    hyprimate::animation::Frame observe_profile(SPackageWindowState &state, const Step &step, Effects &effects,
        const SPackageWindowBackend::ResourceData &resources, SPackageWindowBackend::ValuesUpdater update_values) {
        if (state.failed || step.monitor != state.monitor || step.scale != state.scale)
            return {.interrupted = true};
        std::string error;
        if (!state.renderer->validate_window_capture(step.capture, step.scale, error)) {
            trace_failure(state, state.event, error); return {.interrupted = true};
        }
        refresh_trusted_package_banks(state, resources.prepared, update_values);
        auto wire = observe_wire(state, step);
        const auto &profile = state.banks[static_cast<std::size_t>(state.event)].program->program.package().window_lifecycle;
        if (state.event_entry && profile && profile->worker_obstacles &&
            !state.renderer->set_window_obstacles(state.worker_obstacles)) {
            trace_failure(state, state.event, "invalid worker obstacle snapshot"); return {.interrupted = true};
        }
        HyprimateWindowOutputLayoutV1 layout;
        const HyprimateWindowOutputLayoutV1 *layout_snapshot = nullptr;
        if (profile && profile->output_layout && motion_event(state.event) && !step.workspace_bypass &&
            step.visible_output_owner && !step.visible_outputs.empty() &&
            step.visible_outputs.size() <= HYPRIMATE_WINDOW_MAX_OUTPUTS) {
            store_box(layout.owner, *step.visible_output_owner);
            layout.count = static_cast<std::uint32_t>(step.visible_outputs.size());
            layout.reserved = 0;
            for (std::size_t i = 0; i < layout.count; ++i)
                store_box(layout.boxes[i], step.visible_outputs[i]);
            for (std::size_t i = layout.count; i < HYPRIMATE_WINDOW_MAX_OUTPUTS; ++i)
                std::fill(std::begin(layout.boxes[i]), std::end(layout.boxes[i]), 0.0);
            layout_snapshot = &layout;
        }
        HyprimateWindowStepResultV1 result{};
        std::array<hyprimate::animation::StagedContinuation, 8> staged{};
        std::size_t staged_count = 0;
        const auto *advance = step.continuation;
        const auto &program = state.banks[static_cast<std::size_t>(state.event)].program;
        const auto reservation = advance && advance->host && step.model_frame && step.window &&
                !state.renderer->uses_window_worker() && !step.workspace_bypass ?
            advance->host->prepare_advance(advance->handle, program,
                hyprimate::animation::PublicationKind::ApprovedPrepaintObservation, state.continuation_epoch) : std::nullopt;
        if (advance && advance->host && !state.renderer->uses_window_worker() &&
            !step.workspace_bypass && !reservation &&
            std::ranges::any_of(program->program.package().continuations, [](const auto &decl) {
                return !decl.diagnostic_only &&
                    decl.ingress == hyprimate::animation::PublicationKind::ApprovedPrepaintObservation;
            })) {
            trace_failure(state, state.event, "continuation observation reservation unavailable");
            return {.interrupted = true};
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        const auto lifecycle_log = [&](const char *branch) {
            if (!smoke_evidence::lifecycle_enabled() || state.event != shader::Event::Close) return;
            std::fprintf(stderr, "[hyprimate] smoke-lifecycle model branch=%s window=%llu handle=%u:%u monitor=%llu fadeout=%llu frame=%llu tick=%llu event=%u requested_duration_s=%.17g delta_s=%.17g event_elapsed_s=%.17g\n",
                branch, static_cast<unsigned long long>(step.window),
                advance ? advance->handle.index : 0, advance ? advance->handle.generation : 0,
                static_cast<unsigned long long>(step.monitor),
                static_cast<unsigned long long>(advance ? advance->fadeout : 0),
                static_cast<unsigned long long>(step.model_frame), static_cast<unsigned long long>(wire.tick),
                wire.event, wire.requested_duration_s, wire.delta_s, wire.event_elapsed_s);
        };
        if (state.event_entry) lifecycle_log("entry");
#endif
#ifdef HYPRIMATE_DIAGNOSTICS
        if (smoke_evidence::enabled() && state.event == shader::Event::Close && state.event_entry) {
            const auto *committed = state.renderer->window_pose(shader::WindowPoseSelection::Committed);
            std::fprintf(stderr, "[hyprimate] smoke-evidence entry renderer=%p window=%llu handle=%u:%u monitor=%llu frame=%llu tick=%llu incoming=%llu acquisition=%llu previous=%u retained=%u fadeout=%llu\n",
                static_cast<void *>(state.renderer.get()), static_cast<unsigned long long>(step.window),
                advance ? advance->handle.index : 0, advance ? advance->handle.generation : 0,
                static_cast<unsigned long long>(step.monitor), static_cast<unsigned long long>(step.model_frame),
                static_cast<unsigned long long>(committed ? committed->tick : 0),
                static_cast<unsigned long long>(wire.tick), static_cast<unsigned long long>(wire.acquisition_seed),
                state.previous_event, state.retained_entry ? 1U : 0U,
                static_cast<unsigned long long>(advance ? advance->fadeout : 0));
        }
#endif
        bool observed = false;
        if (reservation && reservation->declarations) {
            const auto geometry = continuation_geometry(step);
            const float progress = state.duration > 0 ? std::clamp(state.window_elapsed / state.duration, 0.0, 1.0) : 0;
            shader::ContinuationIngress ingress{*advance->host, advance->handle, reservation->producer,
                reservation->revision, {step.model_frame, advance->first_close ? advance->fadeout : 0},
                step.window, progress,
                staged, 0, step.event_seed, true, reservation->declarations, geometry};
            observed = state.renderer->observe_window_with_continuations(wire,
                state.banks[static_cast<std::size_t>(state.event)].values, result, ingress, error,
                step.workspace_bypass ? 0 : state.edge_sides, layout_snapshot);
            staged_count = ingress.count;
        } else {
            observed = state.renderer->observe_window(wire, state.banks[static_cast<std::size_t>(state.event)].values,
                result, error, step.workspace_bypass ? 0 : state.edge_sides, layout_snapshot);
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!observed) lifecycle_log("observe-failed");
        else if (result.status == HYPRIMATE_WINDOW_DECLINE) lifecycle_log("decline");
        else if (result.status == HYPRIMATE_WINDOW_COMPLETE) lifecycle_log("complete");
#endif
        if (!observed) {
            trace_failure(state, state.event, error); return {.interrupted = true};
        }
        state.observation = wire;
        state.rebind_pending = false;
        state.event_entry = state.retained_entry = false;
        if (result.action == HYPRIMATE_WINDOW_DRIVE)
            effects.drive_body = Box{result.body[0], result.body[1], result.body[2], result.body[3]};
        else if (result.action == HYPRIMATE_WINDOW_RELEASE) effects.release_body = true;
        if (result.status == HYPRIMATE_WINDOW_DECLINE) {
            if (advance && advance->host) while (staged_count) advance->host->discard_staged(staged[--staged_count]);
            return {.interrupted = true};
        }
        const bool requested = staged_count != 0;
        if (result.status == HYPRIMATE_WINDOW_COMPLETE) return {.publish_continuation_observation = requested};
        if (result.status == HYPRIMATE_WINDOW_NATIVE || step.workspace_bypass)
            return {.running = true, .native_presentation = true, .publish_continuation_observation = requested};
        return {.running = true, .publish_continuation_observation = requested};
    }
}

hyprimate::animation::Frame SPackageWindowBackend::initial_close_frame(State &state, const Step &step,
    ResourceData &resources, ValuesUpdater update_values) noexcept {
    try {
        if (!state.renderer) return {.interrupted = true};
        if (state.blank_close) return {};
        if (!uses_window_lifecycle(state)) return tick(state, step);
        Effects effects;
        const auto observed = observe_profile(state, step, effects, resources, update_values);
        if (!observed.running || observed.native_presentation) return {.interrupted = true};
        auto projected = project_mapped(state, step, resources);
        projected.publish_continuation_observation = observed.publish_continuation_observation;
        return projected;
    } catch (const std::exception &error) {
        trace_failure(state, shader::Event::Close, error.what());
        return {.interrupted = true};
    }
}

hyprimate::animation::Frame SPackageWindowBackend::advance(State &state, const Step &step, ResourceData &resources,
    Effects &effects, ValuesUpdater update_values) {
    if (uses_window_lifecycle(state)) {
        if (state.renderer->uses_window_worker() && step.workspace_visible &&
            step.workspace != state.workspace) {
            state.renderer->revoke_window_worker();
            return {.interrupted = true};
        }
        auto result = observe_profile(state, step, effects, resources, update_values);
        if (state.event == shader::Event::Close && result.running && !result.native_presentation) {
            auto projected = project_mapped(state, step, resources);
            projected.publish_continuation_observation = result.publish_continuation_observation;
            return projected;
        }
        if (state.event == shader::Event::Close && result.native_presentation)
            return {.interrupted = true};
        return result;
    }
    const bool CLOSING = state.event == shader::Event::Close;
    const bool MOTION = motion_event(state.event);
    if (!state.renderer || state.failed || (state.event == shader::Event::Open && !step.open_enabled) ||
        (MOTION && (!step.movement_enabled || !step.motion_geometry))) {
        return {.interrupted = true};
    }
    if (MOTION ? (!step.motion_geometry->active && state.settle_elapsed >= state.duration)
               : state.elapsed >= state.duration) return {};
    if (!CLOSING) {
        try {
            std::string error;
            if (!state.renderer->resize(step.capture, step.scale, error)) {
                trace_failure(state, state.event, error);
                return {.interrupted = true};
            }
        } catch (const std::exception &error) {
            trace_failure(state, state.event, error.what());
            return {.interrupted = true};
        }
    }
    return tick(state, step);
}

namespace {
    shader::Frame mapped_project_input(SPackageWindowState &state, const Step &actual,
        HyprimateWindowObservationV1 &wire) {
        wire.phase = HYPRIMATE_WINDOW_PROJECT;
        wire.delta_s = 0;
        wire.scale = actual.scale;
        store_box(wire.body, actual.body);
        store_box(wire.capture, actual.capture);
        store_box(wire.goal_body, actual.goal_body);
        store_box(wire.rest_capture, actual.rest_capture);
        store_box(wire.screen, actual.screen);
        store_box(wire.work_area, actual.work_area);
        if (actual.motion_geometry) {
            store_box(wire.presented_body, actual.motion_geometry->current);
            store_box(wire.previous_presented_body, actual.motion_geometry->previous);
        }
        shader::Frame frame{.tick = wire.tick, .seed = state.seed, .event = state.event,
            .elapsed = static_cast<float>(state.window_elapsed),
            .delta = static_cast<float>(state.observation.delta_s), .duration = state.duration,
            .width = static_cast<float>(actual.capture.w), .height = static_cast<float>(actual.capture.h),
            .scale = static_cast<float>(actual.scale), .pointer_x = state.pointer_x,
            .pointer_y = state.pointer_y, .pointer_valid = state.pointer_valid,
            .fullscreen = actual.fullscreen,
            .geometry = geometry(actual.motion_geometry ? actual.motion_geometry->current : actual.body),
            .previous_geometry = geometry(actual.motion_geometry ? actual.motion_geometry->previous : actual.body),
            .held = actual.held || actual.resize_held,
            .settling = actual.motion_geometry && !actual.motion_geometry->active};
        if (actual.motion_geometry && actual.motion_geometry->active && actual.motion_geometry->sample_seconds > 0) {
            const auto &from = actual.motion_geometry->previous;
            const auto &to = actual.motion_geometry->current;
            const auto dt = actual.motion_geometry->sample_seconds;
            frame.velocity = geometry({(to.x - from.x) / dt, (to.y - from.y) / dt,
                (to.w - from.w) / dt, (to.h - from.h) / dt});
            for (auto &component : frame.velocity) if (!std::isfinite(component)) component = 0;
        }
        return frame;
    }
}

hyprimate::animation::Frame SPackageWindowBackend::project_mapped(State &state, const Step &actual, ResourceData &) {
    if (!uses_window_lifecycle(state) || state.rebind_pending ||
        actual.monitor != state.monitor || actual.scale != state.scale)
        return {.interrupted = true};
    if (state.renderer->uses_window_worker() && actual.workspace_visible &&
        actual.workspace != state.workspace) {
        state.renderer->revoke_window_worker();
        return {.interrupted = true};
    }
    std::string error;
    if (!state.renderer->validate_window_capture(actual.capture, actual.scale, error)) {
        trace_failure(state, state.event, error); return {.interrupted = true};
    }
    if (state.event == shader::Event::Close && state.renderer->uses_capture_projection()) {
        state.capture_close_step = actual;
        state.capture_close_step->visible_outputs = {};
        state.capture_close_step->continuation = nullptr;
    }
    auto wire = state.observation;
    auto frame = mapped_project_input(state, actual, wire);
    if (state.renderer->uses_window_worker()) {
        switch (state.renderer->project_worker_window(wire, frame, error)) {
            case shader::WindowProjectStatus::Awaiting:
                if (state.event == shader::Event::Open) {
                    state.worker_open_pending = true;
                    state.worker_capture_width = actual.capture.w;
                    state.worker_capture_height = actual.capture.h;
                    return {.running = true, .bounds = {0, 0, actual.capture.w, actual.capture.h},
                        .owner_pending = true, .publish_projected_work = true};
                }
                if (state.event == shader::Event::Close) {
                    const Box source{(actual.capture.x + actual.presentation_offset.x - actual.screen.x) * actual.scale,
                        (actual.capture.y + actual.presentation_offset.y - actual.screen.y) * actual.scale,
                        actual.capture.w * actual.scale, actual.capture.h * actual.scale};
                    const auto &accepted = state.accepted_worker_source;
                    const bool same_anchor = source.x == accepted.x && source.y == accepted.y;
                    const bool same_extent = source.w == accepted.w && source.h == accepted.h;
                    const bool compatible = state.close_bridge && state.bridge_source_bound &&
                        state.accepted_worker_serial && state.accepted_worker_monitor == actual.monitor &&
                        state.accepted_worker_workspace == actual.workspace && !actual.workspace_bypass &&
                        state.accepted_worker_scale == 1 && actual.scale == 1 && same_anchor &&
                        (state.close_bridge->uses_normalized_worker() || same_extent) &&
                        std::floor(source.w) == source.w && std::floor(source.h) == source.h;
                    if (compatible) {
                        const auto *pose = state.close_bridge->retired_window_pose(state.accepted_worker_serial);
                        const bool fixed_geometry = pose && (state.close_bridge->uses_normalized_worker() ||
                            (pose->frame.width == accepted.w && pose->frame.height == accepted.h));
                        const auto bounds = fixed_geometry ? state.close_bridge->retired_window_bounds(
                            state.accepted_worker_serial, actual.capture) : Box{};
                        if (is_usable(bounds))
                            return {.running = true, .bounds = bounds, .owner_pending = true,
                                .publish_projected_work = true, .close_bridge_serial = state.accepted_worker_serial};
                        // Retirement can lag best-effort acceptance while the
                        // handoff verifies. The predecessor's committed pose
                        // for the same accepted serial is the same exact pose;
                        // publish it (committed only, never a staged scratch
                        // pose) until the first Close raster replaces it.
                        if (!state.close_bridge->retired_window_pose(state.accepted_worker_serial) &&
                            state.close_bridge->committed_worker_serial() == state.accepted_worker_serial) {
                            const auto *committed = state.close_bridge->window_pose(
                                shader::WindowPoseSelection::Committed);
                            const bool motion_pose = committed &&
                                (committed->frame.event == shader::Event::Move ||
                                    committed->frame.event == shader::Event::Resize);
                            const bool fixed = motion_pose &&
                                (state.close_bridge->uses_normalized_worker() ||
                                    (committed->frame.width == accepted.w &&
                                        committed->frame.height == accepted.h));
                            if (fixed) {
                                const auto &v = committed->pose.bounds;
                                const Box committed_bounds = state.close_bridge->uses_normalized_worker()
                                    ? Box{actual.capture.w * (0.5 + v[0]) - 4,
                                        actual.capture.h * (0.5 + v[1]) - 4,
                                        std::max(1.0, actual.capture.w * v[2]) + 8,
                                        std::max(1.0, actual.capture.h * v[3]) + 8}
                                    : Box{v[0], v[1], v[2], v[3]};
                                if (is_usable(committed_bounds))
                                    return {.running = true, .bounds = committed_bounds,
                                        .owner_pending = true, .publish_projected_work = true,
                                        .close_bridge_serial = state.accepted_worker_serial};
                            }
                        }
                    }
                    // Same-package Open->Close: the suspended worker's committed
                    // Open pose is the authorized predecessor. Publish it as the
                    // bridge only while it is still the accepted serial, on the
                    // accepted monitor/workspace, and over the bound close source.
                    if (!state.close_bridge && state.worker_close_continuation &&
                        state.bridge_source_bound && state.accepted_worker_serial &&
                        state.accepted_worker_serial == state.renderer->committed_worker_serial() &&
                        state.accepted_worker_monitor == actual.monitor &&
                        state.accepted_worker_workspace == actual.workspace && !actual.workspace_bypass &&
                        state.accepted_worker_scale == 1 && actual.scale == 1 && same_anchor &&
                        (state.renderer->uses_normalized_worker() || same_extent) &&
                        std::floor(source.w) == source.w && std::floor(source.h) == source.h) {
                        const auto *pose = state.renderer->window_pose(shader::WindowPoseSelection::Committed);
                        const bool fixed_geometry = pose && pose->frame.event == shader::Event::Open &&
                            (state.renderer->uses_normalized_worker() ||
                             (pose->frame.width == accepted.w && pose->frame.height == accepted.h));
                        const auto bounds = fixed_geometry ? state.renderer->window_bounds(actual.capture) : Box{};
                        if (is_usable(bounds))
                            return {.running = true, .bounds = bounds, .owner_pending = true,
                                .publish_projected_work = true, .close_bridge_serial = state.accepted_worker_serial};
                    }
                    // A claimed Open->Close continuation whose predecessor cannot
                    // be verified must refuse, never present an unverified pose.
                    if (state.worker_close_continuation && !recenter_close(state))
                        return {.interrupted = true};
                    return {.running = true, .bounds = {0, 0, actual.capture.w, actual.capture.h},
                        .owner_pending = true, .publish_projected_work = true};
                }
                return {.running = true, .bounds = {0, 0, actual.capture.w, actual.capture.h},
                    .native_presentation = true, .publish_projected_work = true};
            case shader::WindowProjectStatus::Staged:
            case shader::WindowProjectStatus::Committed:
                state.worker_open_pending = false;
                return {.running = true, .bounds = state.renderer->window_bounds(actual.capture),
                    .publish_projected_work = true};
            case shader::WindowProjectStatus::Complete:
                return {};
            case shader::WindowProjectStatus::Error:
                trace_failure(state, state.event, error);
                return {.interrupted = true};
        }
    }
    std::array<hyprimate::animation::StagedContinuation, 8> staged{};
    const auto *advance = actual.continuation;
    const auto &program = state.banks[static_cast<std::size_t>(state.event)].program;
    const auto reservation = advance && advance->host && actual.model_frame && actual.window && !advance->first_close ?
        advance->host->prepare_advance(advance->handle, program,
            hyprimate::animation::PublicationKind::AcceptedOwnerDraw, state.continuation_epoch) : std::nullopt;
    if (advance && advance->host && actual.model_frame && actual.window && !advance->first_close && !reservation &&
        std::ranges::any_of(program->program.package().continuations, [](const auto &decl) {
            return !decl.diagnostic_only && decl.ingress == hyprimate::animation::PublicationKind::AcceptedOwnerDraw;
        })) {
        trace_failure(state, state.event, "continuation projection reservation unavailable");
        return {.interrupted = true};
    }
    std::size_t staged_count = 0;
    bool projected = false;
    if (reservation && reservation->declarations) {
        const float progress = state.duration > 0 ? std::clamp(state.window_elapsed / state.duration, 0.0, 1.0) : 0;
        shader::ContinuationIngress ingress{*advance->host, advance->handle, reservation->producer,
            reservation->revision, {actual.model_frame}, actual.window,
            progress,
            staged, 0, actual.event_seed, true, reservation->declarations, continuation_geometry(actual)};
        projected = state.renderer->project_window_with_continuations(wire, frame, ingress, error);
        staged_count = ingress.count;
    } else projected = state.renderer->project_window(wire, frame, error);
    if (!projected) {
        trace_failure(state, state.event, error); return {.interrupted = true};
    }
    return {.running = true, .bounds = state.renderer->window_bounds(actual.capture),
        .backdrop = program->program.package().requests_live_lower_scene(state.event),
        .publish_continuation_owner = staged_count != 0};
}

void SPackageWindowBackend::prepare_mapped_close(State &state, ResourceData &resources) noexcept {
    if (!state.renderer) return;
    const auto &target = resources.prepared[CLOSE];
    const auto &current = state.banks[static_cast<std::size_t>(state.event)];
    if (state.event == shader::Event::Open && target.program && target.program == current.program &&
        state.accepted_worker_serial &&
        state.accepted_worker_serial == state.renderer->committed_worker_serial() &&
        state.renderer->suspend_window_worker_for_close()) {
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        perf::worker_receipt::selected(static_cast<std::uint32_t>(state.event), state.renderer->drawn_worker_serial());
#endif
        state.worker_close_continuation = true;
        return;
    }
    if (motion_event(state.event) && target.program &&
        can_retain_close(state, resources) && state.renderer->uses_window_worker()) {
        const auto &profile = current.program->program.package().window_lifecycle;
        auto selected = profile && profile->presentation_checkpoints
            ? state.renderer->select_continuation() : state.accepted_worker_serial;
        if (profile && profile->presentation_checkpoints && selected &&
            selected != state.renderer->committed_worker_serial()) {
            // The newest owner draw is already committed and in the current
            // monitor frame, but its present event has not landed yet, so
            // selection still points one tick back. Confirming it here (and
            // retiring it below) is sound only because the retired bridge
            // presents that exact pose before the first Close raster.
            const auto committed = state.renderer->committed_worker_serial();
            const auto &candidate = state.candidate_worker_raster;
            if (candidate.serial == committed &&
                state.renderer->pending_drawn_serial() == committed &&
                confirm_mapped_worker_best_effort(state, committed, candidate.monitor, candidate.frame))
                selected = committed;
        }
        if (selected && selected == state.accepted_worker_serial) {
            // Retire the accepted predecessor so its exact pose survives as the
            // Close bridge until the first Close raster is presented. Retirement
            // fails closed unless the selected checkpoint is the committed,
            // scene-accepted handoff; then keep the prior handoff-only path.
            state.worker_retired_for_close = false;
            state.close_handoff = state.renderer->retire_window_worker_for_close(selected);
            if (!state.close_handoff.bytes.empty()) state.worker_retired_for_close = true;
            else state.close_handoff = state.renderer->take_window_handoff();
            if (state.close_handoff.serial == selected && !state.close_handoff.bytes.empty()) {
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
                perf::worker_receipt::selected(static_cast<std::uint32_t>(state.event), selected);
#endif
                return;
            }
        }
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        if (perf::worker_receipt::enabled())
            std::fprintf(stderr, "[hyprimate] window worker cross-package refused accepted=%llu candidate=%llu\n",
                static_cast<unsigned long long>(state.accepted_worker_serial),
                static_cast<unsigned long long>(state.candidate_worker_serial));
#endif
        state.close_handoff = {};
        state.renderer->revoke_window_worker();
        return;
    }
    if (state.renderer->uses_window_worker()) {
        // A scratch checkpoint is not scene acceptance.
        state.close_handoff = {};
        state.renderer->revoke_window_worker();
        return;
    }
    if (target.program && target.program != current.program) {
        const auto &profile = target.program->program.package().window_lifecycle;
        if (profile && profile->worker_version) {
            // Synchronous scratch has no exact native scene receipt suitable
            // for inheriting a worker Close checkpoint.
            state.close_handoff = {};
            return;
        }
    }
    state.close_handoff = state.renderer->take_window_handoff();
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
    perf::worker_receipt::selected(static_cast<std::uint32_t>(state.event), state.close_handoff.serial);
#endif
}

bool SPackageWindowBackend::confirm_mapped_worker_drawn(State &state,
    const Draw<CHyprAnimationCanvas> &draw) noexcept {
    const auto &candidate = state.candidate_worker_raster;
    if (!state.renderer || !state.renderer->uses_window_worker() || !candidate.serial ||
        candidate.serial != draw.worker_raster_serial ||
        candidate.serial != state.renderer->committed_worker_serial() ||
        candidate.frame != draw.frame || candidate.window != draw.window ||
        candidate.monitor != draw.monitor || candidate.scale != draw.scale ||
        candidate.output_transform != draw.output_transform ||
        candidate.source.x != draw.source.x || candidate.source.y != draw.source.y ||
        candidate.source.w != draw.source.w || candidate.source.h != draw.source.h)
        return false;
    if (!state.renderer->note_owner_draw(candidate.serial, candidate.monitor, candidate.frame)) return false;
    state.presentation_rasters[state.next_presentation_raster] = candidate;
    state.next_presentation_raster = (state.next_presentation_raster + 1) % state.presentation_rasters.size();
    state.drawn_worker_serial = candidate.serial;
    return true;
}

bool SPackageWindowBackend::confirm_mapped_worker_best_effort(State &state, std::uint64_t serial,
    MonitorId monitor, FrameId frame) noexcept {
    if (!state.renderer) return false;
    const auto &current = state.candidate_worker_raster;
    for (const auto &raster : state.presentation_rasters) {
        if (raster.serial != serial || raster.monitor != monitor || raster.frame != frame ||
            raster.source.x != current.source.x || raster.source.y != current.source.y ||
            raster.source.w != current.source.w || raster.source.h != current.source.h ||
            raster.scale != current.scale || raster.output_transform != current.output_transform) continue;
        if (!state.renderer->confirm_presented(serial, monitor, frame,
                shader::PresentationProvenance::BestEffort)) return false;
        // Best-effort presentation is the acceptance recorded below; align the
        // worker's scene-accepted serial/handoff with it (the exact path calls
        // accept unconditionally) so Close retirement can verify the same
        // predecessor instead of falling back to handoff-only.
        state.renderer->accept_window_worker_raster(serial);
        state.accepted_worker_serial = serial;
        state.accepted_worker_source = raster.source;
        state.accepted_worker_monitor = monitor;
        state.accepted_worker_workspace = state.workspace;
        state.accepted_worker_scale = raster.scale;
        state.accepted_worker_transform = raster.output_transform;
        return true;
    }
    return false;
}
void SPackageWindowBackend::discard_mapped_worker_presentation(State &state, std::uint64_t serial,
    MonitorId monitor, FrameId frame) noexcept {
    if (state.renderer) state.renderer->discard_pending_presentation(serial, monitor, frame);
}
std::uint64_t SPackageWindowBackend::select_mapped_worker_continuation(const State &state) noexcept {
    return state.renderer ? state.renderer->select_continuation() : 0;
}

bool SPackageWindowBackend::prepare_drawn_mapped_close(State &state, ResourceData &resources,
    std::uint64_t serial) noexcept {
    const auto &target = resources.prepared[CLOSE];
    if (!uses_drawn_open_close(state) || !serial || serial != state.renderer->select_continuation() ||
        !target.request_valid || target.duration <= 0 ||
        !state.banks[CLOSE].request_valid ||
        target.program != state.banks[OPEN].program ||
        !resources.requested[CLOSE] || resources.requested[CLOSE]->path.empty() ||
        resources.requested[CLOSE]->duration <= 0 ||
        !state.renderer->suspend_window_worker_for_drawn_close(serial)) {
        revoke_mapped_worker(state, resources);
        return false;
    }
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
    perf::worker_receipt::selected(static_cast<std::uint32_t>(state.event), serial);
#endif
    state.worker_close_continuation = true;
    return true;
}

bool SPackageWindowBackend::confirm_mapped_worker_presented(State &state,
    const Draw<CHyprAnimationCanvas> &draw) noexcept {
    const auto &candidate = state.candidate_worker_raster;
    if (!state.renderer || !state.renderer->uses_window_worker() ||
        !candidate.serial || candidate.serial != draw.worker_raster_serial ||
        candidate.frame != draw.frame || candidate.window != draw.window ||
        candidate.monitor != draw.monitor || candidate.scale != draw.scale ||
        candidate.output_transform != draw.output_transform ||
        candidate.source.x != draw.source.x || candidate.source.y != draw.source.y ||
        candidate.source.w != draw.source.w || candidate.source.h != draw.source.h) return false;
    const auto &current = state.banks[static_cast<std::size_t>(state.event)];
    const auto *profile = current.program ? &current.program->program.package().window_lifecycle : nullptr;
    const bool opted_in = profile && *profile && (*profile)->presentation_checkpoints;
    const bool exact = opted_in && state.renderer->confirm_presented(candidate.serial, candidate.monitor,
        candidate.frame, shader::PresentationProvenance::Exact);
    const bool legacy = state.renderer->accept_window_worker_raster(candidate.serial);
    if (opted_in ? !exact : !legacy) return false;
    state.accepted_worker_serial = candidate.serial;
    state.candidate_worker_serial = 0;
    state.candidate_worker_raster = {};
    state.accepted_worker_source = draw.source;
    state.accepted_worker_monitor = draw.monitor;
    state.accepted_worker_workspace = state.workspace;
    state.accepted_worker_scale = draw.scale;
    state.accepted_worker_transform = draw.output_transform;
    return true;
}

void SPackageWindowBackend::release_close_bridge(State &state) noexcept {
    state.close_bridge.reset();
    state.accepted_worker_serial = 0;
    state.bridge_source_bound = false;
    state.worker_retired_for_close = false;
}

void SPackageWindowBackend::revoke_mapped_worker(State &state, ResourceData &) noexcept {
    state.close_handoff = {};
    state.drawn_worker_serial = 0;
    state.worker_close_continuation = false;
    release_close_bridge(state);
    if (state.renderer && state.renderer->uses_window_worker()) state.renderer->revoke_window_worker();
}

bool SPackageWindowBackend::authorize_projected_mapped(State &state, ResourceData &resources, const Box &source_device,
    const Step &step) {
    if (!state.renderer || !state.renderer->uses_window_worker()) return true;
    std::string error;
    const auto *advance = step.continuation;
    const auto &program = state.banks[static_cast<std::size_t>(state.event)].program;
    const float progress = state.duration > 0 ? std::clamp(state.window_elapsed / state.duration, 0.0, 1.0) : 0;
    shader::WorkerSampleReservation source{};
    if (advance && advance->host && !advance->first_close && step.window && step.model_frame &&
        program && !program->program.package().continuations.empty())
        source = advance->host->reserve_worker_sample(advance->handle, program,
            hyprimate::animation::PublicationKind::AcceptedOwnerDraw, {step.model_frame}, step.window,
            progress, step.event_seed, state.continuation_epoch);
    bool source_queued = false;
    if (resources.workers && state.renderer->authorize_worker_window(state.observation.tick, *resources.workers,
            source_device, error, source.token, source.declarations, &source_queued)) {
        if (source.token && !source_queued && advance && advance->host)
            advance->host->cancel_worker_sample(advance->handle, source.token);
        if (state.worker_open_pending)
            LOG(Log::DEBUG, "[hyprimate] shader worker open pending tick={} capture={}x{}",
                state.observation.tick, static_cast<int>(state.worker_capture_width),
                static_cast<int>(state.worker_capture_height));
        return true;
    }
    if (source.token && advance && advance->host)
        advance->host->cancel_worker_sample(advance->handle, source.token);
    trace_failure(state, state.event, error.empty() ? "window worker pool unavailable" : error);
    return false;
}

bool SPackageWindowBackend::stage_approved_mapped(State &state, const Step &step) {
    if (!state.renderer || !state.renderer->uses_window_worker()) return true;
    const auto *advance = step.continuation;
    const auto &program = state.banks[static_cast<std::size_t>(state.event)].program;
    if (!advance || !advance->host || advance->first_close || !step.window || !step.model_frame ||
        !state.renderer->window_pose(shader::WindowPoseSelection::Staged) || !program ||
        program->program.package().continuations.empty()) return true;
    const float progress = state.duration > 0 ? std::clamp(state.window_elapsed / state.duration, 0.0, 1.0) : 0;
    std::array<hyprimate::animation::StagedContinuation, 8> staged{};
    shader::ContinuationIngress ingress{*advance->host, advance->handle, {}, {}, {step.model_frame},
        step.window, progress,
        staged, 0, step.event_seed, true, 0};
    std::string error;
    if (state.renderer->stage_worker_continuations(ingress, error)) return true;
    trace_failure(state, state.event, error);
    return false;
}

namespace {
    bool draw_projected_capture(SPackageWindowState &state, const Draw<CHyprAnimationCanvas> &draw,
        Step actual, std::string &error) {
        const auto *model = state.renderer->capture_model_observation();
        if (!model || !std::isfinite(draw.scale) || draw.scale <= 0 || actual.scale != draw.scale) {
            error = "capture model observation or scale unavailable";
            return false;
        }
        actual.capture.w = draw.source.w / draw.scale;
        actual.capture.h = draw.source.h / draw.scale;
        if (!state.renderer->validate_window_capture(actual.capture, draw.scale, error)) return false;
        auto wire = *model;
        auto frame = mapped_project_input(state, actual, wire);
        frame.elapsed = static_cast<float>(model->event_elapsed_s);
        frame.delta = static_cast<float>(model->delta_s);
        return state.renderer->draw(draw, state.event == shader::Event::Close, error, nullptr, &wire, &frame);
    }

    bool draw_mapped_capture(SPackageWindowState &state, const Draw<CHyprAnimationCanvas> &draw,
        std::string &error) {
        const auto *model = state.renderer->capture_model_observation();
        if (!draw.canvas->captures_pixels() || !draw.queued_source || !model) {
            error = "admitted mapped capture geometry or model unavailable";
            return false;
        }
        const auto &source = *draw.queued_source;
        Step actual{};
        actual.goal_body = {model->goal_body[0], model->goal_body[1], model->goal_body[2], model->goal_body[3]};
        actual.body = source.body;
        actual.capture = source.capture;
        actual.rest_capture = hyprimate::animation::detail::rest_capture(source, actual.goal_body);
        actual.screen = source.screen;
        actual.work_area = source.work_area;
        actual.monitor = source.monitor;
        actual.workspace = source.workspace;
        actual.workspace_visible = source.workspace_visible;
        actual.workspace_moving = source.workspace_moving;
        actual.pinned = source.pinned;
        actual.scale = source.scale;
        actual.fullscreen = source.fullscreen;
        actual.held = source.held;
        actual.resize_held = source.resize_held;
        if (model->motion_flags & HYPRIMATE_WINDOW_PRESENTED_GEOMETRY) {
            actual.motion_geometry = MotionGeometry{
                hyprimate::animation::detail::presented_body(source),
                {model->previous_presented_body[0], model->previous_presented_body[1],
                    model->previous_presented_body[2], model->previous_presented_body[3]},
                model->sample_s, bool(model->motion_flags & HYPRIMATE_WINDOW_SELECTED_MOTION_ACTIVE)};
        }
        return draw_projected_capture(state, draw, actual, error);
    }
}

bool SPackageWindowBackend::draw(State &state, const Draw<CHyprAnimationCanvas> &draw, ResourceData &) {
    if (!state.renderer || state.failed || !draw.canvas ||
        (draw.canvas->pass() == PassKind::Inert && !uses_window_lifecycle(state))) return false;
    const bool live = draw.real_pass && !draw.canvas->captures_pixels() && !draw.canvas->blur_mask();
#ifdef HYPRIMATE_DIAGNOSTICS
    const bool capture_evidence = smoke_evidence::enabled() && draw.canvas->captures_pixels() &&
        draw.canvas->workspace_switch();
    const auto capture_result = [&](const char *result, const char *path, const char *reason) {
        if (!capture_evidence) return;
        const auto *committed = state.renderer->window_pose(shader::WindowPoseSelection::Committed);
        const auto *staged = state.renderer->window_pose(shader::WindowPoseSelection::Staged);
        std::fprintf(stderr, "[hyprimate] smoke-evidence workspace-capture window=%llu renderer=%p monitor=%llu frame=%llu pass=%u result=%s path=%s committed=%llu staged=%llu event=%u reason=%s\n",
            static_cast<unsigned long long>(draw.window), static_cast<void *>(state.renderer.get()),
            static_cast<unsigned long long>(draw.monitor), static_cast<unsigned long long>(draw.frame),
            static_cast<unsigned>(draw.canvas->pass()), result, path,
            static_cast<unsigned long long>(committed ? committed->tick : 0),
            static_cast<unsigned long long>(staged ? staged->tick : 0),
            static_cast<unsigned>(state.event), reason);
    };
#endif
    try {
        std::string error;
        const bool projected_workspace_capture = draw.canvas->pass() == PassKind::WorkspaceSource &&
            state.renderer->uses_capture_projection();
        if (draw.close_bridge_serial) {
            if (state.event != shader::Event::Close ||
                draw.close_bridge_serial != state.accepted_worker_serial || !state.bridge_source_bound)
                return false;
            if (state.close_bridge) {
                if (state.renderer->draw_close_bridge(draw, *state.close_bridge, error)) return true;
                // Non-retired predecessor (retirement lagged acceptance): replay
                // its committed motion pose over the bound Close source, only
                // while it is still the accepted serial.
                if (draw.close_bridge_serial == state.close_bridge->committed_worker_serial()) {
                    const auto *pose = state.close_bridge->window_pose(
                        shader::WindowPoseSelection::Committed);
                    if (pose && (pose->frame.event == shader::Event::Move ||
                            pose->frame.event == shader::Event::Resize) &&
                        state.close_bridge->draw(draw, true, error)) return true;
                }
            } else if (state.worker_close_continuation && state.renderer->uses_window_worker() &&
                       draw.close_bridge_serial == state.renderer->committed_worker_serial()) {
                // Same-package Open->Close: replay the still-committed Open pose
                // over the bound Close source until a Close raster is presented.
                const auto *pose = state.renderer->window_pose(shader::WindowPoseSelection::Committed);
                if (pose && pose->frame.event == shader::Event::Open &&
                    state.renderer->draw(draw, true, error)) return true;
            }
        } else if ((projected_workspace_capture
                ? (state.event == shader::Event::Close
                    ? state.capture_close_step && draw_projected_capture(state, draw, *state.capture_close_step, error)
                    : draw_mapped_capture(state, draw, error))
                : state.renderer->draw(draw, state.event == shader::Event::Close, error))) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (live && state.seed && smoke_evidence::enabled()) {
                const auto monitor = draw.canvas->context().m_data.pMonitor.lock();
                if (monitor) {
                    const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        Clock::now().time_since_epoch()).count();
                    std::fprintf(stderr, "[hyprimate] package-window draw seed=%llu backend=package mono_ns=%llu monitor=%s output_generation=%llu real_pass=1 site=%llu source_x=%.9g source_y=%.9g source_w=%.9g source_h=%.9g\n",
                        static_cast<unsigned long long>(state.seed), static_cast<unsigned long long>(now),
                        monitor->m_name.c_str(), static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(monitor.get())),
                        static_cast<unsigned long long>(state.seed),
                        draw.source.x, draw.source.y, draw.source.w, draw.source.h);
                }
            }
#endif
#ifdef HYPRIMATE_DIAGNOSTICS
            capture_result("drawn", projected_workspace_capture ? "isolated-capture" : "renderer-replay", "none");
#endif
            if (live && state.event != shader::Event::Close && state.renderer->uses_window_worker()) {
                state.candidate_worker_serial = state.renderer->committed_worker_serial();
                state.candidate_worker_raster = {.serial = state.candidate_worker_serial,
                    .frame = draw.frame, .window = draw.window, .monitor = draw.monitor,
                    .source = draw.source, .scale = draw.scale, .output_transform = draw.output_transform};
                if (draw.worker_raster) *draw.worker_raster = state.candidate_worker_raster;
            }
            return true;
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        capture_result("refused", "not-drawn", error.c_str());
#endif
        if (live) trace_failure(state, state.event, error);
    } catch (const std::exception &error) {
#ifdef HYPRIMATE_DIAGNOSTICS
        capture_result("exception", "not-drawn", error.what());
#endif
        if (live) trace_failure(state, state.event, error.what());
    }
    // Mirror/readonly failures must not abort the authoritative live instance.
    if (live) state.failed = true;
    return false;
}

void SPackageWindowBackend::note_backend_fault(ResourceData &resources, shader::Event event,
    const Selection &selection) noexcept {
    const auto index = static_cast<std::size_t>(event);
    if (index >= EVENT_COUNT || resources.backend_faulted[index] || !selection.allow_native_fallback ||
        selection.request_generation != resources.prepared[index].request_generation) return;
    // The trusted Swarm package has no native counterpart in production.
    if (selection.program && (selection.program->origin == shader::WindowProgramOrigin::TrustedSwarm ||
        (event == shader::Event::Close && selection.program->program.package().requests_retained_close_recenter())))
        return;
    resources.backend_faulted[index] = true;
    if (!resources.backend_warned[index]) {
        resources.backend_warned[index] = true;
        try {
            LOG(Log::WARN, "[hyprimate] shader {} package backend faulted; falling back to the native renderer",
                EVENT_NAMES[index]);
        } catch (...) {}
    }
}

void SPackageWindowBackend::end(State &state, ResourceData &resources, End) noexcept {
    // A failed opt-in instance must not blacklist its package for siblings or future closes.
    if (state.failed && retained_close_recenter(state) == hyprimate::animation::RetainedCloseRecenter::None)
        note_backend_fault(resources, state.event, state.banks[static_cast<std::size_t>(state.event)]);
    const auto seed = state.seed;
    const bool retired = bool(state.renderer) || bool(state.close_bridge);
    state.renderer.reset();
    state.close_bridge.reset();
#ifdef HYPRIMATE_DIAGNOSTICS
    if (retired) trace_package_window_event("end", seed);
#endif
}
