#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "../../../../examples/shaders/hyprimate_window_v1.h"
#include "shader/GlesRuntime.hpp"
#include "window/swarm/Swarm.hpp"

namespace swarm_acceptance_fixture {
    using hyprimate::Box;
    using hyprimate::SwarmParams;

    inline constexpr std::uint64_t ACQUISITION_SEED = 0x123456789abcdef0ULL;
    inline constexpr std::uint64_t EVENT_SEED = 0x0fedcba987654321ULL;
    inline constexpr double FRAME_SECONDS = 1.0 / 64.0;
    inline constexpr double DURATION_SECONDS = 1.5;

    void put_box(double (&wire)[4], const Box &box);
    HyprimateWindowObservationV1 observation(std::uint64_t tick, double elapsed,
        const Box &goal, const Box &screen);
    HyprimateWindowObservationV1 move_observation(std::uint64_t tick, const Box &capture,
        const Box *from, bool held, const Box &screen);

    std::size_t parameter_index(const hyprimate::shader::Package &package, std::string_view name);
    double float_parameter(const hyprimate::shader::Package &package,
        const hyprimate::shader::Values &values, std::string_view name);
    int int_parameter(const hyprimate::shader::Package &package,
        const hyprimate::shader::Values &values, std::string_view name);
    bool close(double actual, double expected, double tolerance = 1.0e-5);
    SwarmParams matched_default_parameters(const hyprimate::shader::Package &package,
        const hyprimate::shader::Values &values);
    Box padded_native_bounds(const hyprimate::Swarm &native);
}
