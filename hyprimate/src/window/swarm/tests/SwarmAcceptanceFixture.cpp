#include "SwarmAcceptanceFixture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace swarm_acceptance_fixture {
    namespace s = hyprimate::shader;

    namespace {
        void require(bool condition, const std::string &message) {
            if (!condition) {
                throw std::runtime_error(message);
            }
        }
    }

    std::size_t parameter_index(const s::Package &package, std::string_view name) {
        const auto found = std::ranges::find(package.parameters, name, &s::Parameter::name);
        require(found != package.parameters.end(), "Swarm package is missing parameter " + std::string(name));
        return static_cast<std::size_t>(found - package.parameters.begin());
    }

    double float_parameter(const s::Package &package, const s::Values &values, std::string_view name) {
        const auto index = parameter_index(package, name);
        require(index < values.size() && values[index].type == s::ValueType::Float,
            "Swarm package parameter " + std::string(name) + " is not a float");
        return values[index].numbers[0];
    }

    int int_parameter(const s::Package &package, const s::Values &values, std::string_view name) {
        const auto index = parameter_index(package, name);
        require(index < values.size() && values[index].type == s::ValueType::Int,
            "Swarm package parameter " + std::string(name) + " is not an integer");
        return values[index].integer;
    }

    bool close(double actual, double expected, double tolerance) {
        return std::isfinite(actual) && std::isfinite(expected) && std::abs(actual - expected) <= tolerance;
    }

    SwarmParams matched_default_parameters(const s::Package &package, const s::Values &values) {
        SwarmParams defaults{};
        require(int_parameter(package, values, "count") == defaults.count &&
                int_parameter(package, values, "lone_window_sides") == 15,
            "Swarm package defaults do not match native agent count or all-edge lone-window policy");
        constexpr std::array<std::pair<std::string_view, double SwarmParams::*>, 8> fields{{
            {"speed", &SwarmParams::speed}, {"stagger", &SwarmParams::stagger},
            {"cohesion", &SwarmParams::cohesion}, {"separation", &SwarmParams::separation},
            {"responsiveness", &SwarmParams::responsiveness}, {"settling", &SwarmParams::settling},
            {"wander", &SwarmParams::wander}, {"variation", &SwarmParams::variation}}};
        for (const auto &[name, member] : fields) {
            const auto value = float_parameter(package, values, name);
            require(close(value, defaults.*member),
                "Swarm package default differs from native parameter " + std::string(name));
            // Both solvers need the same effective input, including the f32 bank's 0.6 rounding.
            defaults.*member = value;
        }
        return defaults;
    }
    Box padded_native_bounds(const hyprimate::Swarm &native) {
        Box bounds = native.bounds();
        if (bounds.w > 0.0 && bounds.h > 0.0) {
            bounds.x -= 2.0;
            bounds.y -= 2.0;
            bounds.w += 4.0;
            bounds.h += 4.0;
        } else {
            // The guest keeps ownership of the first all-invisible published frame with an empty draw.
            bounds = {0.0, 0.0, native.size().x, native.size().y};
        }
        return bounds;
    }

    void put_box(double (&wire)[4], const Box &box) {
        wire[0] = box.x;
        wire[1] = box.y;
        wire[2] = box.w;
        wire[3] = box.h;
    }

    HyprimateWindowObservationV1 observation(std::uint64_t tick, double elapsed,
        const Box &goal, const Box &screen) {
        HyprimateWindowObservationV1 input{};
        input.tick = tick;
        input.acquisition_seed = ACQUISITION_SEED;
        input.event_seed = EVENT_SEED;
        input.event = HYPRIMATE_OPEN;
        input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
        input.phase = HYPRIMATE_WINDOW_OBSERVE;
        input.flags = HYPRIMATE_WINDOW_OPEN_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) input.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        input.delta_s = FRAME_SECONDS;
        input.event_elapsed_s = elapsed;
        input.requested_duration_s = DURATION_SECONDS;
        input.scale = 1.0;
        put_box(input.body, goal);
        put_box(input.capture, goal);
        put_box(input.goal_body, goal);
        put_box(input.rest_capture, goal);
        put_box(input.screen, screen);
        put_box(input.work_area, screen);
        return input;
    }

    HyprimateWindowObservationV1 move_observation(std::uint64_t tick, const Box &capture,
        const Box *from, bool held, const Box &screen) {
        HyprimateWindowObservationV1 input{};
        input.tick = tick;
        input.acquisition_seed = ACQUISITION_SEED;
        input.event_seed = EVENT_SEED;
        input.event = HYPRIMATE_MOVE;
        input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
        input.phase = HYPRIMATE_WINDOW_OBSERVE;
        input.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if (tick == 1) input.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
        if (held) input.flags |= HYPRIMATE_WINDOW_MOVE_HELD;
        input.delta_s = FRAME_SECONDS;
        input.event_elapsed_s = static_cast<double>(tick) * FRAME_SECONDS;
        input.requested_duration_s = DURATION_SECONDS;
        input.scale = 1.0;
        put_box(input.body, capture);
        put_box(input.capture, capture);
        put_box(input.goal_body, capture);
        put_box(input.rest_capture, capture);
        put_box(input.screen, screen);
        put_box(input.work_area, screen);
        if (from) {
            input.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
            put_box(input.motion_from_body, *from);
            put_box(input.motion_from_capture, *from);
            put_box(input.motion_body, capture);
            put_box(input.motion_capture, capture);
            input.sample_s = FRAME_SECONDS;
        }
        return input;
    }
}
