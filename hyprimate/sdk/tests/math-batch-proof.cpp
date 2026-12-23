#include "wasm/WasmRuntime.hpp"
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <span>
#include <string_view>
#include <vector>

int main(int argc, char **argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: %s guest.wasm\n", argv[0]); return 2; }
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) { std::fprintf(stderr, "cannot open guest module\n"); return 1; }
    const std::vector<char> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    using namespace hyprimate::wasm;
    Module module;
    const std::array<std::string_view, 3> exports{"begin", "observe", "project"};
    auto prepared = module.prepare(std::as_bytes(std::span(bytes)), exports, ImportProfile::WindowLifecycleV1);
    if (!prepared) { std::fprintf(stderr, "%s\n", prepared.error().c_str()); return 1; }
    Instance instance;
    auto initialized = instance.initialize(module);
    if (!initialized) { std::fprintf(stderr, "%s\n", initialized.error().c_str()); return 1; }
    const auto host = [](void*, Operation, std::uint32_t, std::uint32_t, std::span<std::byte>) -> std::int32_t {
        return -1;
    };
    ExecutionStatistics stats{};
    if (auto tick = instance.begin_tick(); !tick) { std::fprintf(stderr, "%s\n", tick.error().c_str()); return 1; }
    for (std::size_t entry = 0; entry < exports.size(); ++entry) {
        stats = {};
        if (auto result = instance.run_window(entry, host, nullptr, &stats); !result) {
            std::fprintf(stderr, "%s\n", result.error().c_str()); return 1;
        }
        const std::uint64_t expected_ops = entry == 1 ? 64 : 0;
        const std::uint64_t expected_crossings = entry == 1 ? 40 : 0;
        if (stats.math_calls != expected_ops || stats.math_host_calls != expected_crossings || stats.host_calls != 0) {
            std::fprintf(stderr, "%.*s stats mismatch: operations=%llu crossings=%llu data_calls=%llu\n",
                static_cast<int>(exports[entry].size()), exports[entry].data(),
                static_cast<unsigned long long>(stats.math_calls),
                static_cast<unsigned long long>(stats.math_host_calls),
                static_cast<unsigned long long>(stats.host_calls));
            return 1;
        }
        std::printf("%.*s: math_calls=%llu math_host_calls=%llu host_calls=%llu\n",
            static_cast<int>(exports[entry].size()), exports[entry].data(),
            static_cast<unsigned long long>(stats.math_calls),
            static_cast<unsigned long long>(stats.math_host_calls),
            static_cast<unsigned long long>(stats.host_calls));
    }
    std::puts("PASS: SDK batch results match scalar imports bit-for-bit");
}
