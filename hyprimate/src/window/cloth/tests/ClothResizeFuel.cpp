// Actual v3 worker exports, measured before considering host profile admission.
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>
#include "wasm/WasmRuntime.hpp"

using namespace hyprimate::wasm;
int main(int argc, char **argv) {
    if (argc != 2) { std::cerr << "usage: cloth-resize-fuel simulation.wasm\n"; return 2; }
    std::ifstream stream(argv[1], std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(stream), {}};
    constexpr std::array<std::string_view, 1> exports{"simulate"};
    Module module;
    if (auto r = module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowWorkerV3); !r) {
        std::cerr << r.error() << '\n'; return 1;
    }
    Instance instance;
    auto reservation = StoreReservation::try_acquire();
    if (auto r = instance.initialize_worker(module, std::move(reservation)); !r) {
        std::cerr << r.error() << '\n'; return 1;
    }
    std::array<HyprimateParameterV1, 7> parameters{};
    constexpr std::array values{0.5f, 1.f, 0.7f, 0.5f, 0.5f, 1.5f, 0.5f};
    for (std::size_t i = 0; i < values.size(); ++i) {
        parameters[i].type = HYPRIMATE_FLOAT;
        parameters[i].words[0] = std::bit_cast<std::uint32_t>(values[i]);
    }
    constexpr std::array specs{
        WorkerOutputSpec{WorkerOutputFormat::F32, 129960, 0},
        WorkerOutputSpec{WorkerOutputFormat::U16, 37632, 6498},
        WorkerOutputSpec{WorkerOutputFormat::F32, 16, 0}};
    std::vector<std::byte> storage(WorkerMaxPayloadBytes);
    WorkerExchange exchange{};
    exchange.handoff_bytes = 78008;
    exchange.presentation_checkpoints = true;
    HyprimateWindowWorkerJobV1 job{};
    job.op = HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial = 1;
    auto &o = job.observation;
    o.tick = 1; o.event = HYPRIMATE_RESIZE; o.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    o.phase = HYPRIMATE_WINDOW_PROJECT; o.scale = 1;
    o.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
    o.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED;
    for (auto *b : {o.body, o.capture, o.goal_body, o.rest_capture, o.motion_from_body,
                    o.motion_from_capture, o.motion_body, o.motion_capture}) {
        b[0] = 200; b[1] = 180; b[2] = 640; b[3] = 360;
    }
    for (auto *b : {o.screen, o.work_area}) { b[2] = 1920; b[3] = 1080; }
    o.motion_body[0] -= 5; o.motion_capture[0] -= 5;
    o.motion_body[2] += 5; o.motion_capture[2] += 5;
    WorkerPacket packet{};
    std::array<std::uint64_t, 3> maximum{};
    std::uint64_t begin_fuel = 0;
    bool complete = false;
    for (unsigned tick = 0; tick < 90; ++tick) {
        job.op = tick ? HYPRIMATE_WINDOW_WORKER_ADVANCE : HYPRIMATE_WINDOW_WORKER_BEGIN;
        job.serial = tick + 1; o.tick = tick + 1;
        const unsigned steps = tick == 0 ? 0 : tick == 1 ? 0 : tick == 2 ? 1 : 2;
        job.advance_s = steps / 120.0;
        if (tick > 1 && tick < 18) {
            const double sign = tick < 10 ? -1 : 1;
            o.motion_body[0] += sign * 3; o.motion_capture[0] += sign * 3;
            o.motion_body[1] += sign * 2; o.motion_capture[1] += sign * 2;
            o.motion_body[2] -= sign * 3; o.motion_capture[2] -= sign * 3;
            o.motion_body[3] -= sign * 2; o.motion_capture[3] -= sign * 2;
            for (unsigned i = 0; i < 4; ++i) o.capture[i] = o.body[i] = o.motion_capture[i];
        }
        ExecutionStatistics stats{};
        auto result = instance.run_worker(job, parameters, specs, packet, storage, &stats,
            MaxWorkerFuelPerQuantum, &exchange);
        std::cout << (tick == 0 ? "BEGIN" : "ADVANCE") << " tick=" << tick << " steps=" << steps
                  << " fuel=" << stats.worker_fuel << '\n';
        if (!result) { std::cerr << "tick=" << tick << ": " << result.error() << '\n'; return 1; }
        if (tick == 0) begin_fuel = stats.worker_fuel;
        else maximum[steps] = std::max(maximum[steps], stats.worker_fuel);
        if (*result == WorkerStatus::Complete) { complete = true; break; }
    }
    if (!complete) { std::cerr << "resize track did not complete\n"; return 1; }
    std::cout << "fuel: BEGIN=" << begin_fuel << " zero-step=" << maximum[0] << " one-step=" << maximum[1]
              << " two-step=" << maximum[2] << "; configured cap=" << MaxWorkerFuelPerQuantum << '\n';
}
