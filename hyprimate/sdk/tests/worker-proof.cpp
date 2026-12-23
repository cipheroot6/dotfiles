// Regression witness for the SDK's externally built worker package.
#include "shader/Package.hpp"
#include "wasm/WasmRuntime.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>

int main(int argc, char **argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: %s effect.json\n", argv[0]); return 2; }
    auto package = hyprimate::shader::load_package(argv[1]);
    if (!package) { std::fprintf(stderr, "%s\n", package.error().c_str()); return 1; }
    using namespace hyprimate::wasm;
    Module module;
    const std::array<std::string_view, 1> exports{"simulate"};
    auto prepared = module.prepare(std::as_bytes(std::span(package->wasm)), exports, ImportProfile::WindowWorkerV1);
    if (!prepared) { std::fprintf(stderr, "%s\n", prepared.error().c_str()); return 1; }
    Instance instance;
    auto reservation = StoreReservation::try_acquire();
    auto ready = instance.initialize_worker(module, std::move(reservation));
    if (!ready) { std::fprintf(stderr, "%s\n", ready.error().c_str()); return 1; }
    HyprimateWindowWorkerJobV1 job{};
    job.op = HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial = 1;
    job.observation.tick = 1; job.observation.event = HYPRIMATE_MOVE;
    job.observation.phase = HYPRIMATE_WINDOW_PROJECT; job.observation.scale = 1;
    for (auto *box : {job.observation.body, job.observation.capture, job.observation.goal_body,
                      job.observation.rest_capture, job.observation.screen, job.observation.work_area}) {
        box[2] = 64; box[3] = 48;
    }
    constexpr std::array capacities{WorkerOutputSpec{WorkerOutputFormat::F32, 24, 0}};
    std::array<std::byte, 24> storage{};
    for (int i = 0; i != 2; ++i) {
        WorkerPacket packet{};
        auto status = instance.run_worker(job, {}, capacities, packet, storage);
        if (!status) { std::fprintf(stderr, "%s\n", status.error().c_str()); return 1; }
        constexpr float expected[]{-1, -1, 3, -1, -1, 3};
        if (*status != WorkerStatus::Pose || packet.output_count != 1 || packet.outputs[0].end != sizeof expected ||
            packet.pose.bounds[2] != 64 || packet.pose.bounds[3] != 48 ||
            std::memcmp(storage.data(), expected, sizeof expected) != 0) {
            std::fprintf(stderr, "worker packet mismatch\n"); return 1;
        }
        job.op = HYPRIMATE_WINDOW_WORKER_ADVANCE; job.advance_s = 0.01;
        ++job.serial; ++job.observation.tick;
    }
    std::puts("PASS: external worker BEGIN and ADVANCE produced valid pose and vertex data");
}
