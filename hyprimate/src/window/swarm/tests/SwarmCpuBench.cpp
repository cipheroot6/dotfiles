#include "SwarmProbe.hpp"
#include "wasm/WasmRuntime.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>

using namespace hyprimate;
using namespace hyprimate::wasm;
namespace {
struct HostState { HyprimateWindowObservationV1 command{}; std::vector<std::byte> snapshot; };
std::int32_t host(void *context, Operation op, std::uint32_t, std::uint32_t, std::span<std::byte> data) {
    auto &state = *static_cast<HostState *>(context);
    if (op == Operation::WindowObservation && data.size() == sizeof state.command) {
        std::memcpy(data.data(), &state.command, data.size()); return 0;
    }
    if (op == Operation::WindowStageOutput) { state.snapshot.assign(data.begin(), data.end()); return 0; }
    return -1;
}
std::vector<std::byte> load(const char *path) {
    std::ifstream input(path, std::ios::binary);
    std::vector<char> raw{std::istreambuf_iterator<char>(input), {}};
    std::vector<std::byte> bytes(raw.size());
    if (!raw.empty()) std::memcpy(bytes.data(), raw.data(), raw.size());
    return bytes;
}
bool call(Instance &instance, unsigned index, HostState &state, ExecutionStatistics *stats = nullptr) {
    auto tick = instance.begin_tick();
    if (!tick) { std::cerr << tick.error() << '\n'; return false; }
    auto result = instance.run_window(index, host, &state, stats);
    if (!result) { std::cerr << result.error() << '\n'; return false; }
    return true;
}
bool run(const char *path, int mode, int count, int repetition) {
    const auto bytes = load(path);
    constexpr std::array<std::string_view, 3> exports{"initialize", "step", "snapshot"};
    Module module; auto prepared = module.prepare(bytes, exports, ImportProfile::WindowLifecycleV1);
    if (!prepared) { std::cerr << prepared.error() << '\n'; return false; }
    Instance instance; auto initialized = instance.initialize(module);
    if (!initialized) { std::cerr << initialized.error() << '\n'; return false; }
    HostState state; Swarm native;
    if (!call(instance, 0, state)) return false;
    auto &c = state.command;
    c.edge=count; c.event_seed=0x53a9; c.requested_duration_s=-1;
    const double capture[]{380,180,940,640}, body[]{400,200,900,600}, screen[]{0,0,1920,1080};
    std::memcpy(c.capture,capture,sizeof capture); std::memcpy(c.body,body,sizeof body); std::memcpy(c.screen,screen,sizeof screen);
    c.work_area[0]=1400; c.work_area[1]=0.15; c.work_area[2]=1; c.work_area[3]=1;
    c.pointer[0]=0.5; c.pointer[1]=0.5; c.edge_frame[0]=0.5; c.edge_frame[1]=0.5;
    c.event=0; swarm_probe_command(native,c); if (!call(instance,1,state)) return false;
    for (int frame=0; frame<80; ++frame) {
        c.event=4; c.delta_s=1.0/120.0;
        swarm_probe_command(native,c);
        if (!call(instance,1,state)) return false;
    }
    std::vector<std::uint64_t> timings;
    ExecutionStatistics total{};
    for (int frame=0; frame<30; ++frame) {
        c.event=4; c.delta_s=1.0/120.0;
        swarm_probe_command(native,c);
        auto tick=instance.begin_tick(); if (!tick) { std::cerr << tick.error() << '\n'; return false; }
        ExecutionStatistics sample{};
        const auto start=std::chrono::steady_clock::now();
        auto result=instance.run_window(1,host,&state,&sample);
        const auto end=std::chrono::steady_clock::now();
        if (!result) { std::cerr << result.error() << '\n'; return false; }
        timings.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
        total.math_calls+=sample.math_calls; total.math_host_calls+=sample.math_host_calls; total.host_ns+=sample.host_ns;
        if (!call(instance,2,state)) return false;
        const auto snapshot=SwarmTestAccess::snapshot(native);
        const auto expected=std::as_bytes(std::span(snapshot));
        if (state.snapshot.size()!=expected.size() || !std::equal(expected.begin(),expected.end(),state.snapshot.begin())) {
            std::cerr << "snapshot mismatch in benchmark at frame " << frame << '\n'; return false;
        }
    }
    std::ranges::sort(timings);
    const auto percentile=[&](std::size_t p) { return timings[((timings.size()-1)*p)/100]; };
    // Scratch is the declared maximum arrays, not measured resident memory or compiler stack usage.
    const auto batch = (mode==2 || mode==5) ? 400*(3*sizeof(double)+sizeof(std::uint32_t)) : 0;
    const auto label = mode == 0 ? "scalar" : mode == 4 ? "prune" : mode == 2 ? "batch" : "prune-batch";
    std::cout << "mode=" << mode << " variant=" << label << " count=" << count << " rep=" << repetition
              << " frames=" << timings.size() << " p50_ns=" << percentile(50) << " p95_ns=" << percentile(95)
              << " p99_ns=" << percentile(99) << " math_operations=" << total.math_calls
              << " math_host_calls=" << total.math_host_calls << " host_callback_ns=" << total.host_ns
              << " declared_batch_bytes=" << batch << '\n';
    return true;
}
}
int main(int argc,char **argv) {
    if (argc!=5) { std::cerr << "usage: swarm-cpu-bench mode0.wasm mode4.wasm mode2.wasm mode5.wasm\n"; return 2; }
    constexpr std::array<int, 4> modes{0,4,2,5};
    for (std::size_t i = 0; i < modes.size(); ++i) for (int count : {1,17,250,400})
        for (int repetition=0; repetition<3; ++repetition) if (!run(argv[i+1],modes[i],count,repetition)) return 1;
}
