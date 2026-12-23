#include "perf/LiveProfiler.hpp"

#include <atomic>
#include <iostream>
#include <thread>

using namespace hyprimate::perf;
namespace {
    constexpr Key PAPER{Domain::Window, "paper", "close"};
    constexpr Key SMOKE{Domain::Window, "smoke", "shared"};
    constexpr Key CUBE{Domain::Workspace, "cube", "transition"};
    void emit(const char *name) { std::cout << "{\"case\":\"" << name << "\",\"report\":" << report() << "}\n"; }
    void frame(std::uint64_t monitor, Key key, std::uint64_t stamp) {
        frame_begin(monitor, 100);
        touch(key, monitor);
        touch(key, monitor); // Multiple windows/passes of one style are one pacing sample.
        frame_end(monitor);
        present(monitor, stamp, true, 100);
    }
}
int main() {
    { CpuScope disabled(PAPER, Phase::Update); }
    gpu_sample(PAPER, generation(), 1000);
    emit("disabled");
    start();
    const auto first = generation();
    {
        CpuScope update(PAPER, Phase::Update);
        for (unsigned i = 0; i < 10000; ++i) std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    std::thread worker([] {
        CpuScope simulation(PAPER, Phase::Worker);
        for (unsigned i = 0; i < 10000; ++i) std::atomic_signal_fence(std::memory_order_seq_cst);
    });
    worker.join();
    gpu_status(first, GpuStatus::Available);
    gpu_sample(PAPER, first, 2'000'000);
    gpu_sample(SMOKE, first, 4'000'000);
    gpu_sample(CUBE, first, 6'000'000);
    resource_sample(PAPER, 1000, 2000);
    resource_sample(PAPER, 900, 3000);
    worker_overload(PAPER, 0.125, 2, 1, 2);
    worker_overload(PAPER, 0.025, 1, 0, 1);
    frame(11, PAPER, 1'000'000'000);
    emit("first_draw");
    frame(11, PAPER, 1'010'000'000);
    frame(11, PAPER, 1'040'000'000);
    // Another monitor's clock/cadence must never join monitor 11's interval sequence.
    frame(12, PAPER, 5'000'000'000);
    frame_begin(11, 100);
    frame_end(11);
    present(11, 1'050'000'000, true, 100);
    frame(11, PAPER, 2'000'000'000); // First frame after idle is not a 950 ms style hitch.
    sample_memory(11);
    emit("measured");
    stop();
    gpu_sample(PAPER, first, 99'000'000);
    frame(11, PAPER, 2'030'000'000);
    { CpuScope disabled(PAPER, Phase::Draw); }
    emit("stopped");
    stop();
    emit("stopped_again");
    start();
    gpu_sample(PAPER, first, 99'000'000);
    emit("new_session");
    {
        CpuScope stale(PAPER, Phase::Setup);
        reset();
        resource_sample(PAPER, 123, 456, stale.session());
    }
    emit("stale_scope");
    const auto session = generation();
    for (unsigned i = 0; i < 600; ++i) gpu_sample(PAPER, session, i * 1'000'000ULL);
    gpu_dropped(session);
    gpu_status(session, GpuStatus::Disjoint);
    emit("bounded");
    reset();
    frame(11, PAPER, 1'000'000'000);
    present(11, 1'010'000'000, false, 100);
    frame(11, PAPER, 1'040'000'000);
    emit("rejected");
    stop();
    reset();
    emit("reset_stopped");
    start();
    frame(11, PAPER, 0);
    frame(11, PAPER, 0);
    frame(11, PAPER, 0);
    emit("untimestamped");
    reset();
    frame(11, PAPER, 1'000'000'000);
    present(11, 1'010'000'000, true, 100);
    present(11, 1'020'000'000, true, 100);
    frame(11, PAPER, 1'030'000'000);
    emit("unassociated");
    reset();
    frame_begin(11, 100);
    std::uint64_t first_frame = 0, second_frame = 0;
    {
        FrameScope a(SMOKE, 11);
        first_frame = a.token();
        frame_gpu_begin(first_frame, a.session());
    }
    {
        FrameScope b(SMOKE, 11);
        frame_gpu_begin(b.token(), b.session());
        frame_gpu_finish(b.token(), b.session(), true, 2'000'000);
    }
    frame_end(11);
    frame_begin(12, 100);
    {
        FrameScope a(SMOKE, 12);
        second_frame = a.token();
        frame_gpu_begin(second_frame, a.session());
    }
    frame_end(12);
    frame_gpu_finish(second_frame, generation(), true, 7'000'000);
    emit("frame_pending");
    frame_gpu_finish(first_frame, generation(), true, 3'000'000);
    frame_begin(11, 100);
    {
        FrameScope a(SMOKE, 11);
        frame_gpu_begin(a.token(), a.session());
        frame_gpu_finish(a.token(), a.session(), false, 0);
    }
    frame_end(11);
    emit("frame_complete");
    reset();
    frame_gpu_finish(first_frame, generation() - 2, true, 99'000'000);
    emit("frame_stale");

    // Outside-output intervals; harness sets HYPRIMATE_OUTPUT_TIMING=1. No sleeps.
    reset();
    start();
    {
        OutsideOutputScope outer(11, "outer");
        { OutsideOutputScope inner(11, "inner"); } // Nested collapses into outermost.
    }
    emit("outside_nested");
    reset();
    start();
    output_interval(true); // Inside an output callback.
    { OutsideOutputScope inside(11, "inside_output"); } // Skipped, not counted/dropped.
    output_interval(false);
    emit("outside_inside_output");
    reset();
    start();
    {
        OutsideOutputScope crossing(11, "epoch_crossing");
        output_interval(true);
        output_interval(false); // Epoch advances while the scope is open.
    }
    emit("outside_epoch_crossing");
    reset();
    start();
    {
        OutsideOutputScope stale(11, "stale");
        reset(); // Stale generation: destructor discards without recording.
    }
    emit("outside_stale_scope");
    reset();
    start();
    {
        const auto sess = generation();
        // Legacy wall (300M) excludes initial finish (200M); total (500M) includes it once.
        output_sample(sess, 11, 300'000'000, 60'000'000, 1'450'000'000, 1'000'000'000,
                      500'000'000, 100'000'000, 200'000'000);
    }
    emit("outside_raw_fields");
    reset();
    start();
    {
        const auto stale_sess = generation();
        reset();
        start();
        output_sample(stale_sess, 11, 300'000'000, 60'000'000, 1'450'000'000,
                      1'000'000'000, 500'000'000, 100'000'000, 200'000'000);
    }
    emit("outside_stale_sample");
    stop();
}
