#include "SwarmProbe.hpp"
#include "wasm/WasmRuntime.hpp"
#include <array>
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
std::int32_t host(void *context, Operation op, std::uint32_t, std::uint32_t, std::span<std::byte> bytes) {
    auto &state = *static_cast<HostState *>(context);
    if (op == Operation::WindowObservation && bytes.size() == sizeof(state.command)) {
        std::memcpy(bytes.data(), &state.command, bytes.size()); return 0;
    }
    if (op == Operation::WindowStageOutput) { state.snapshot.assign(bytes.begin(), bytes.end()); return 0; }
    return -1;
}
std::vector<std::byte> load(const char *path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<char> data{std::istreambuf_iterator<char>(file), {}};
    std::vector<std::byte> result(data.size());
    if (!data.empty()) std::memcpy(result.data(), data.data(), data.size());
    return result;
}
bool invoke(Instance &instance, unsigned entry, HostState &host_state) {
    auto tick = instance.begin_tick();
    if (!tick) { std::cerr << tick.error() << '\n'; return false; }
    auto result = instance.run_window(entry, host, &host_state);
    if (!result) { std::cerr << result.error() << '\n'; return false; }
    return true;
}
bool exercise(const char *path) {
    auto bytes = load(path);
    constexpr std::array<std::string_view, 3> exports{"initialize", "step", "snapshot"};
    Module module;
    auto prepared = module.prepare(bytes, exports, ImportProfile::WindowLifecycleV1);
    if (!prepared) { std::cerr << path << ": " << prepared.error() << '\n'; return false; }
    Instance instance;
    auto initialized = instance.initialize(module);
    if (!initialized) { std::cerr << initialized.error() << '\n'; return false; }
    HostState state;
    Swarm native;
    if (!invoke(instance, 0, state)) return false;
    auto &c = state.command;
    c.edge = 17; c.event_seed = 0x53a9; c.requested_duration_s = -1;
    const double capture[]{380,180,940,640}, body[]{400,200,900,600}, screen[]{0,0,1920,1080};
    std::memcpy(c.capture, capture, sizeof capture); std::memcpy(c.body, body, sizeof body);
    std::memcpy(c.screen, screen, sizeof screen);
    c.work_area[0]=1400; c.work_area[1]=0.15; c.work_area[2]=1; c.work_area[3]=1;
    c.pointer[0]=0.5; c.pointer[1]=0.5; c.edge_frame[0]=0.5; c.edge_frame[1]=0.5;
    unsigned serial = 0;
    auto check = [&]() {
        swarm_probe_command(native, c);
        if (!invoke(instance, 1, state) || !invoke(instance, 2, state)) return false;
        const auto expected = SwarmTestAccess::snapshot(native);
        auto expected_bytes = std::as_bytes(std::span(expected));
        if (state.snapshot.size() != expected_bytes.size() ||
            !std::equal(state.snapshot.begin(), state.snapshot.end(), expected_bytes.begin())) {
            std::cerr << path << ": snapshot mismatch at command " << serial << " event " << c.event << '\n';
            return false;
        }
        ++serial; return true;
    };
    for (int seed = 0; seed < 4; ++seed) {
        c.work_area[3] = 1.0;
        c.edge_frame[0] = 0.5;
        c.flags = 0;
        c.event = 6; if (!check()) return false;
        c.edge = seed == 0 ? 1 : seed == 1 ? 17 : seed == 2 ? 250 : 400;
        c.event_seed = 0x53a9 + seed; c.event = 0; if (!check()) return false;
        c.event = 7; if (!check()) return false;
        for (int frame = 0; frame < 100; ++frame) {
            if (frame == 24) { c.event = 2; c.capture[0] += 7; c.body[0] += 7; if (!check()) return false; }
            if (frame == 50) { c.event = 2; c.capture[2] += 12; c.body[2] += 12; if (!check()) return false; }
            c.event = 4; c.delta_s = frame == 60 ? 0.25 : frame == 61 ? -0.0 : 1.0 / 144.0;
            if (!check()) return false;
        }
        c.event = 5; if (!check()) return false;
        for (int frame = 0; frame < 30; ++frame) { c.event = 4; c.delta_s = 1.0 / 120.0; if (!check()) return false; }
        c.event = 6; if (!check()) return false;
        c.event = 1; if (!check()) return false;
        c.event = 3; c.work_area[3] = 0.75; c.edge_frame[0] = 1; if (!check()) return false;
        c.event = 2; c.capture[1] += 30; c.body[1] += 30; if (!check()) return false;
        if (c.edge == 17) {
            // Keep movement active for 4096 fixed steps while repeatedly changing
            // placement, geometry and crowd parameters.
            for (int frame = 0; frame < 4096; ++frame) {
                if (frame % 128 == 0) {
                    const double shift = (frame / 128) % 2 == 0 ? 8.0 : -8.0;
                    c.capture[0] += shift; c.body[0] += shift;
                    c.capture[2] += shift; c.body[2] += shift;
                    c.event = 2; if (!check()) return false;
                }
                if (frame % 97 == 0) {
                    const bool alternate = (frame / 97) % 2 != 0;
                    c.work_area[3] = alternate ? 0.2 : 0.9;
                    c.edge_frame[0] = alternate ? 0.25 : 1.0;
                    c.event = 3; if (!check()) return false;
                }
                c.event = 4; c.flags = 1; c.delta_s = 1.0 / 120.0;
                if (!check() || !native.moving()) {
                    std::cerr << path << ": held movement stopped at frame " << frame << '\n';
                    return false;
                }
            }
        }
        for (int frame = 0; frame < 60; ++frame) { c.event = 4; c.flags = frame < 30; c.delta_s = 1.0 / 120.0; if (!check()) return false; }
        if (c.edge == 17) {
            // Follow released movement through its patience deadline and final docking.
            for (int frame = 0; frame < 650; ++frame) {
                c.event = 4; c.flags = 0; c.delta_s = 1.0 / 120.0;
                if (!check()) return false;
            }
            c.event = 5; if (!check()) return false;
            for (int frame = 0; frame < 60; ++frame) {
                c.event = 4; c.flags = 0; c.delta_s = 1.0 / 120.0;
                if (!check()) return false;
            }
        }
    }
    const auto setup_trajectory = [&](const double *capture, const double *body) {
        c.edge = 17; c.event_seed = 0x53a9; c.requested_duration_s = 1200;
        std::memcpy(c.capture, capture, sizeof(double) * 4);
        std::memcpy(c.body, body, sizeof(double) * 4);
        std::memcpy(c.screen, screen, sizeof screen);
        c.work_area[0]=1400; c.work_area[1]=0.15; c.work_area[2]=1; c.work_area[3]=1;
        c.pointer[0]=0.5; c.pointer[1]=0.5; c.edge_frame[0]=0.5; c.edge_frame[1]=0.5;
        c.delta_s = 1.0 / 120.0; c.flags = 0;
        c.event = 6; return check();
    };
    {
        const double capture[]{45,90,320,220}, body[]{53,98,304,204};
        c.scale = 1.25;
        if (!setup_trajectory(capture, body)) return false;
        c.event = 0; if (!check()) return false;
        for (int frame = 0; frame < 48; ++frame) { c.event = 4; c.flags = 0; if (!check()) return false; }
        c.event = 5; c.flags = 0; if (!check()) return false;
        for (int frame = 0; frame < 180; ++frame) { c.event = 4; c.flags = 0; if (!check()) return false; }
    }
    {
        const double capture[]{45.25,90.5,320,220}, body[]{53.25,98.5,304,204};
        c.scale = 1.0;
        if (!setup_trajectory(capture, body)) return false;
        c.event = 1; if (!check()) return false;
        c.event = 2; c.capture[0] += 20.25; c.body[0] += 20.25;
        c.capture[1] += 10.5; c.body[1] += 10.5; if (!check()) return false;
        for (int frame = 0; frame < 48; ++frame) { c.event = 4; c.flags = 1; if (!check()) return false; }
        c.event = 5; c.flags = 0; if (!check()) return false;
        for (int frame = 0; frame < 180; ++frame) { c.event = 4; c.flags = 0; if (!check()) return false; }
    }
    return true;
}
}
int main(int argc, char **argv) {
    if (argc != 5 && argc != 6) { std::cerr << "usage: swarm-cpu-parity mode0.wasm mode4.wasm mode2.wasm mode5.wasm [frozen.wasm]\n"; return 2; }
    constexpr std::array<int, 4> modes{0,4,2,5};
    for (int i = 1; i < argc; ++i) {
        if (i == 5) std::cout << "frozen reference: " << argv[i] << '\n';
        else std::cout << "mode " << modes[i - 1] << ": " << argv[i] << '\n';
        if (!exercise(argv[i])) return 1;
    }
    return 0;
}
