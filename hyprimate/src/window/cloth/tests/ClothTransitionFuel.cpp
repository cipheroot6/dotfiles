#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <string_view>
#include <vector>

#include "Check.hpp"
#include "wasm/WasmRuntime.hpp"
#include "window/cloth/ClothHandoff.hpp"

using namespace hyprimate;
using namespace hyprimate::wasm;

namespace {
constexpr std::array<std::string_view, 1> EXPORTS{"simulate"};
constexpr std::array SPECS{
    WorkerOutputSpec{WorkerOutputFormat::F32, 129960, 0},
    WorkerOutputSpec{WorkerOutputFormat::U16, 37632, 6498},
    WorkerOutputSpec{WorkerOutputFormat::F32, 16, 0}};

std::array<HyprimateParameterV1, 4> parameters() {
    std::array<HyprimateParameterV1, 4> result{};
    constexpr std::array values{.5F, .7F, 0.F, .5F};
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i].type = HYPRIMATE_FLOAT;
        result[i].words[0] = std::bit_cast<std::uint32_t>(values[i]);
    }
    return result;
}
HyprimateWindowWorkerJobV1 job(unsigned event) {
    HyprimateWindowWorkerJobV1 value{};
    value.op = HYPRIMATE_WINDOW_WORKER_BEGIN;
    value.serial = 1;
    auto &o = value.observation;
    o.tick = 1; o.event = event; o.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    o.phase = HYPRIMATE_WINDOW_PROJECT; o.scale = 1.25; o.requested_duration_s = 1.4;
    o.acquisition_seed = 10; o.event_seed = 20;
    o.flags = event == HYPRIMATE_OPEN ? HYPRIMATE_WINDOW_OPEN_ENABLED : HYPRIMATE_WINDOW_DYING;
    o.edge = HYPRIMATE_WINDOW_EDGE_BOTTOM;
    o.edge_frame[0] = 1;
    for (auto *b : {o.body, o.capture, o.goal_body, o.rest_capture}) {
        b[0] = 300.25; b[1] = 240.5; b[2] = 640.375; b[3] = 360.625;
    }
    for (auto *b : {o.screen, o.work_area}) { b[2] = 1280; b[3] = 960; }
    return value;
}
bool initialize(Instance &instance, const Module &module) {
    auto reservation = StoreReservation::try_acquire();
    return reservation && instance.initialize_worker(module, std::move(reservation)).has_value();
}
void replay(const Module &module, unsigned event) {
    Instance instance;
    CHECK(initialize(instance, module));
    auto work = job(event);
    auto params = parameters();
    HyprimateWindowWorkerObstaclesV3 obstacles{};
    WorkerExchange exchange{};
    exchange.handoff_bytes = cloth_detail::handoff::Bytes;
    exchange.presentation_checkpoints = true;
    exchange.publish_eligible = false;
    exchange.obstacles = &obstacles;
    std::vector<std::byte> storage(WorkerMaxPayloadBytes);
    WorkerPacket packet{};
    std::uint64_t max_fuel = 0;
    unsigned poses = 0;
    bool complete = false;
    for (unsigned tick = 0; tick < 600; ++tick) {
        if (tick) {
            work.op = HYPRIMATE_WINDOW_WORKER_ADVANCE;
            work.advance_s = tick < 26 && event == HYPRIMATE_OPEN ? 0 : 1.0 / 240.0;
            work.serial = tick + 1;
            work.observation.tick = tick + 1;
        }
        ExecutionStatistics stats{};
        const auto result = instance.run_worker(work, params, SPECS, packet, storage, &stats,
            MaxWorkerFuelPerQuantum, &exchange);
        CHECK(result.has_value());
        if (!result) { std::fprintf(stderr, "tick=%u %s\n", tick, result.error().c_str()); break; }
        max_fuel = std::max(max_fuel, stats.worker_fuel);
        if (*result == WorkerStatus::Complete) { complete = true; break; }
        ++poses;
    }
    CHECK(complete);
    CHECK(poses > 24);
    CHECK(max_fuel <= MaxWorkerFuelPerQuantum);
    std::printf("event=%u poses=%u max_fuel=%llu cap=%llu\n", event, poses,
        static_cast<unsigned long long>(max_fuel), static_cast<unsigned long long>(MaxWorkerFuelPerQuantum));
}
void checkpoint_rollback(const Module &module, bool missing) {
    Instance instance;
    CHECK(initialize(instance, module));
    auto work = job(HYPRIMATE_OPEN);
    auto params = parameters();
    HyprimateWindowWorkerObstaclesV3 obstacles{};
    WorkerExchange exchange{};
    exchange.handoff_bytes = cloth_detail::handoff::Bytes;
    exchange.presentation_checkpoints = true;
    exchange.obstacles = &obstacles;
    exchange.publish_eligible = false;
    std::vector<std::byte> storage(WorkerMaxPayloadBytes);
    WorkerPacket packet{};
    std::vector<std::byte> first;
    for (std::uint64_t serial = 1; serial <= 29; ++serial) {
        work.serial = serial;
        work.observation.tick = serial;
        if (serial > 1) {
            work.op = HYPRIMATE_WINDOW_WORKER_ADVANCE;
            work.advance_s = serial <= 25 ? 0 : 1.0 / 120;
        }
        exchange.publish_eligible = serial >= 27;
        if (serial == 28) exchange.last_drawn_serial = 27;
        if (serial == 29) exchange.last_drawn_serial = 28;
        const auto result = instance.run_worker(work, params, SPECS, packet, storage, nullptr,
            MaxWorkerFuelPerQuantum, &exchange);
        CHECK(result && *result == WorkerStatus::Pose);
        if (!result || *result != WorkerStatus::Pose) return;
        if (serial == 27) first.assign(storage.begin(), storage.begin() + packet.outputs[2].end);
    }
    CHECK(!first.empty());
    work.serial = 30;
    work.advance_s = 0;
    work.observation.tick = 30;
    work.observation.event = HYPRIMATE_CLOSE;
    work.observation.previous_event = HYPRIMATE_OPEN;
    work.observation.flags = HYPRIMATE_WINDOW_DYING;
    exchange.open_to_close = true;
    exchange.rollback_serial = missing ? 26 : 27;
    exchange.confirmed_serial = 27;
    exchange.retain_from_serial = 27;
    const auto result = instance.run_worker(work, params, SPECS, packet, storage, nullptr,
        MaxWorkerFuelPerQuantum, &exchange);
    if (missing) {
        CHECK(!result);
    } else {
        CHECK(result && *result == WorkerStatus::Pose);
        if (result && *result == WorkerStatus::Pose) {
            CHECK(packet.outputs[2].end == first.size());
            CHECK(packet.outputs[2].end == first.size() &&
                std::equal(first.begin(), first.end(), storage.begin()));
        }
    }
}

void rejected_inputs(const Module &module) {
    const auto params = parameters();
    std::vector<std::byte> storage(WorkerMaxPayloadBytes);
    WorkerPacket packet{};
    HyprimateWindowWorkerObstaclesV3 obstacles{};
    WorkerExchange exchange{};
    exchange.handoff_bytes = cloth_detail::handoff::Bytes;
    exchange.presentation_checkpoints = true;
    exchange.publish_eligible = false;
    exchange.obstacles = &obstacles;
    {
        Instance instance; CHECK(initialize(instance, module));
        auto work = job(HYPRIMATE_OPEN);
        // One fuel unit is a yield interval, not the total invocation budget.
        // Poll the same invocation until its fixed 16-quantum budget traps.
        std::fill(storage.begin(), storage.end(), std::byte{0xa5});
        bool exhausted = false;
        unsigned pending = 0;
        for (std::uint64_t poll = 0; poll <= MaxWorkerQuanta + 1; ++poll) {
            packet.output_count = 0xdeadbeef;
            packet.pose.progress = .625;
            const auto result = instance.run_worker(work, params, SPECS, packet, storage, nullptr, 1, &exchange);
            CHECK(packet.output_count == 0 && packet.handoff_end == 0 && packet.source_token == 0);
            CHECK(packet.pose.progress == 0 && packet.pose.flags == 0 &&
                std::ranges::all_of(packet.pose.bounds, [](double v) { return v == 0; }) &&
                std::ranges::all_of(packet.pose.clip, [](double v) { return v == 0; }));
            CHECK(std::ranges::all_of(packet.outputs, [](const auto &v) { return v.end == 0 && v.max_index == 0; }));
            CHECK(std::ranges::all_of(packet.continuations, [](const auto &v) {
                return v.bytes == 0 && v.records == 0 && v.correlation == 0;
            }));
            CHECK(std::ranges::all_of(storage, [](std::byte b) { return b == std::byte{0xa5}; }));
            if (!result) {
                CHECK(result.error().find("fuel") != std::string::npos);
                exhausted = true;
                break;
            }
            CHECK(*result == WorkerStatus::Pending);
            if (*result != WorkerStatus::Pending) break;
            ++pending;
        }
        CHECK(exhausted);
        CHECK(pending > 0);
        if (!exhausted && instance.worker_pending()) CHECK(instance.cancel_worker().has_value());
        if (exhausted) {
            CHECK(!instance.worker_pending());
            CHECK(!instance.run_worker(work, params, SPECS, packet, storage, nullptr,
                MaxWorkerFuelPerQuantum, &exchange));
        }
        // A fault in one Store must not poison another instance of the same module.
        Instance isolated; CHECK(initialize(isolated, module));
        WorkerPacket isolated_packet{};
        std::vector<std::byte> isolated_storage(WorkerMaxPayloadBytes);
        bool produced = false;
        for (std::uint64_t poll = 0; poll <= MaxWorkerQuanta + 1; ++poll) {
            const auto result = isolated.run_worker(work, params, SPECS, isolated_packet, isolated_storage,
                nullptr, MaxWorkerFuelPerQuantum, &exchange);
            CHECK(result.has_value());
            if (!result) break;
            if (*result != WorkerStatus::Pending) {
                produced = *result == WorkerStatus::Pose;
                break;
            }
        }
        CHECK(produced);
        if (isolated.worker_pending()) CHECK(isolated.cancel_worker().has_value());
    }
    {
        Instance instance; CHECK(initialize(instance, module));
        auto work = job(HYPRIMATE_OPEN);
        work.observation.capture[0] = std::numeric_limits<double>::quiet_NaN();
        CHECK(!instance.run_worker(work, params, SPECS, packet, storage, nullptr, MaxWorkerFuelPerQuantum, &exchange));
    }
    {
        Instance instance; CHECK(initialize(instance, module));
        auto work = job(HYPRIMATE_OPEN);
        obstacles.count = HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES + 1;
        CHECK(!instance.run_worker(work, params, SPECS, packet, storage, nullptr, MaxWorkerFuelPerQuantum, &exchange));
        obstacles = {};
    }
    {
        Instance instance; CHECK(initialize(instance, module));
        auto work = job(HYPRIMATE_CLOSE);
        cloth_detail::handoff::Buffer bytes{};
        auto position = cloth_detail::rest_grid();
        SheetGrid velocity{};
        CHECK(cloth_detail::handoff::encode(position, velocity, 1, 0, 77, bytes));
        bytes[0] ^= std::byte{1};
        exchange.handoff = bytes;
        exchange.last_drawn_serial = 77;
        CHECK(!instance.run_worker(work, params, SPECS, packet, storage, nullptr, MaxWorkerFuelPerQuantum, &exchange));
    }
    {
        Instance instance; CHECK(initialize(instance, module));
        auto work = job(HYPRIMATE_CLOSE);
        std::array<std::byte, 1> bytes{};
        exchange.handoff = bytes;
        exchange.last_drawn_serial = 77;
        CHECK(!instance.run_worker(work, params, SPECS, packet, storage, nullptr, MaxWorkerFuelPerQuantum, &exchange));
    }
}
}
int main(int argc, char **argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: %s simulation.wasm\n", argv[0]); return 2; }
    std::ifstream stream(argv[1], std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(stream), {}};
    Module module;
    const auto prepared = module.prepare(std::as_bytes(std::span(bytes)), EXPORTS, ImportProfile::WindowWorkerV3Obstacles);
    CHECK(prepared.has_value());
    if (!prepared) return 1;
    replay(module, HYPRIMATE_OPEN);
    replay(module, HYPRIMATE_CLOSE);
    rejected_inputs(module);
    checkpoint_rollback(module, false);
    checkpoint_rollback(module, true);
    return g_failures == 0 ? 0 : 1;
}
