#include "wasm/WasmRuntime.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace hyprimate::wasm;
namespace {
    using Clock = std::chrono::steady_clock;
    constexpr auto duration = std::chrono::milliseconds(100);
    volatile double sink;
    volatile double native_outputs[512];
    volatile double packed[512 * 3];
    std::int32_t host(void*, Operation, std::uint32_t, std::uint32_t, std::span<std::byte>) { return 0; }
    double native(unsigned op, double x, double y, double z) {
        switch (op) {
        case 1: return std::sin(x);
        case 2: return std::cos(x);
        case 3: return std::exp(x);
        case 4: return std::expm1(x);
        case 5: return std::atan2(x, y);
        case 6: return std::hypot(x, y);
        case 7: return std::hypot(x, y, z);
        default: return std::pow(x, y);
        }
    }
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: shader-wasm-math-crossing-bench guest.wasm\n"; return 2; }
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<char> raw{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (raw.empty()) { std::cerr << "cannot read guest\n"; return 1; }
    std::vector<std::byte> bytes(raw.size());
    std::memcpy(bytes.data(), raw.data(), raw.size());
    constexpr std::array sizes{0, 1, 8, 64, 256, 512};
    std::vector<std::string> names;
    names.reserve(50);
    for (unsigned op = 1; op <= 8; ++op)
        for (int size : sizes) names.push_back("m" + std::to_string(op) + "_" + std::to_string(size));
    names.emplace_back("empty_scalar"); names.emplace_back("empty_batch");
    std::vector<std::string_view> exports;
    for (const auto& name : names) exports.push_back(name);
    Module module;
    auto prepared = module.prepare(bytes, exports, ImportProfile::WindowLifecycleV1);
    if (!prepared) { std::cerr << prepared.error() << '\n'; return 1; }
    Instance instance;
    auto initialized = instance.initialize(module);
    if (!initialized) { std::cerr << initialized.error() << '\n'; return 1; }
    std::cout << "operation,variant,batch_size,invocations,work_items,math_host_calls_per_invocation,wall_ns_per_item_or_invocation\n";
    for (unsigned op = 1; op <= 8; ++op) {
        std::uint64_t rounds = 0;
        const unsigned arity = op <= 4 ? 1 : op == 7 ? 3 : 2;
        const auto packing_start = Clock::now();
        do {
            for (unsigned i = 0; i < 512; ++i) {
                packed[i * arity] = 0.25 + double(i % 17) * 0.01;
                if (arity > 1) packed[i * arity + 1] = 0.75;
                if (arity > 2) packed[i * arity + 2] = 1.5;
            }
            sink = packed[511 * arity];
            ++rounds;
        } while (Clock::now() - packing_start < duration);
        const auto packing_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - packing_start).count();
        std::cout << op << ",native_packing_only,0," << rounds << ',' << rounds * 512 << ",0,"
                  << double(packing_ns) / double(rounds * 512) << '\n';
        rounds = 0;
        const auto start = Clock::now();
        do {
            for (unsigned i = 0; i < 512; ++i)
                native_outputs[i] = native(op, 0.25 + double(i % 17) * 0.01, 0.75, 1.5);
            sink = native_outputs[511];
            ++rounds;
        } while (Clock::now() - start < duration);
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        std::cout << op << ",native_eval,0," << rounds << ',' << rounds * 512 << ",0,"
                  << double(ns) / double(rounds * 512) << '\n';
        for (std::size_t s = 0; s < sizes.size(); ++s) {
            ExecutionStatistics stats{};
            auto sample_tick = instance.begin_tick();
            if (!sample_tick) { std::cerr << sample_tick.error() << '\n'; return 1; }
            auto sample = instance.run_window((op - 1) * sizes.size() + s, host, nullptr, &stats);
            if (!sample) { std::cerr << sample.error() << '\n'; return 1; }
            rounds = 0;
            const auto begin = Clock::now();
            do {
                auto tick = instance.begin_tick();
                if (!tick) { std::cerr << tick.error() << '\n'; return 1; }
                auto result = instance.run_window((op - 1) * sizes.size() + s, host, nullptr);
                if (!result) { std::cerr << result.error() << '\n'; return 1; }
                ++rounds;
            } while (Clock::now() - begin < duration);
            const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count();
            std::cout << op << ',' << (sizes[s] ? "batch" : "scalar") << ',' << sizes[s] << ','
                      << rounds << ',' << stats.math_calls * rounds << ',' << stats.math_host_calls << ','
                      << double(wall) / double(stats.math_calls * rounds) << '\n';
        }
    }
    for (std::size_t index = 48; index < 50; ++index) {
        ExecutionStatistics stats{};
        auto sample_tick = instance.begin_tick();
        if (!sample_tick) { std::cerr << sample_tick.error() << '\n'; return 1; }
        auto sample = instance.run_window(index, host, nullptr, &stats);
        if (!sample) { std::cerr << sample.error() << '\n'; return 1; }
        std::uint64_t rounds = 0;
        const auto start = Clock::now();
        do {
            auto tick = instance.begin_tick();
            if (!tick) { std::cerr << tick.error() << '\n'; return 1; }
            auto result = instance.run_window(index, host, nullptr);
            if (!result) { std::cerr << result.error() << '\n'; return 1; }
            ++rounds;
        } while (Clock::now() - start < duration);
        const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        std::cout << "0," << names[index] << ",0," << rounds << ",0,"
                  << stats.math_host_calls << ',' << double(wall) / double(rounds) << '\n';
    }
}
