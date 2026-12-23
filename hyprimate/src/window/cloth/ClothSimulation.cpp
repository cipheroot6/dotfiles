#include "window/cloth/ClothSimulation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mdspan>
#include <new>
#include <numbers>
#include <optional>
#include <span>
#include <thread>

#include "perf/LiveProfiler.hpp"
#include "shared/Core.hpp"
#include "window/cloth/ClothPocket.hpp"
#include "window/cloth/ClothPrivate.hpp"
#include "window/cloth/ClothRecording.hpp"
#include "window/cloth/ClothSolver.hpp"
#include "window/cloth/ClothWorkers.hpp"
#include "window/shared/SheetFrame.hpp"

namespace hyprimate::cloth_detail {
    namespace {

        TerminalReason publish_movement(Run &run,
            double time,
            std::span<const cloth::Point> positions,
            std::span<const cloth::Point> velocities) {
            const unsigned HEAD = run.output_head.load(std::memory_order_relaxed);
            if (HEAD - run.output_tail.load(std::memory_order_acquire) == Run::OUTPUT_CAPACITY) {
                run.overflow.store(true, std::memory_order_release);
                return TerminalReason::QueueOverflow;
            }
            auto &snapshot = run.snapshots.at(run.output_write_index);
            snapshot.time = time;
            snapshot.rigid_velocity = run.snapshot_rigid_velocity;
            for (std::size_t i = 0; i < positions.size(); ++i) {
                const auto POSITION = positions[i];
                const auto VELOCITY = velocities[i];
                // Header vertices follow the rod directly; only the free panel uses the partial
                // inertial rebase.
                const auto &frame_velocity =
                    i < GRID ? run.snapshot_rigid_velocity : run.publish_velocity;
                if (!std::isfinite(POSITION.x) || !std::isfinite(POSITION.y) ||
                    !std::isfinite(POSITION.z) || !std::isfinite(VELOCITY.x) ||
                    !std::isfinite(VELOCITY.y) || !std::isfinite(VELOCITY.z)) {
                    return TerminalReason::RecordingFailure;
                }
                snapshot.values[i] = {
                    .position = {POSITION.x, POSITION.y, POSITION.z},
                    .velocity =
                        {
                            static_cast<float>(VELOCITY.x + frame_velocity.x),
                            static_cast<float>(VELOCITY.y + frame_velocity.y),
                            static_cast<float>(VELOCITY.z + frame_velocity.z),
                        },
                };
            }
            run.output_write_index = (run.output_write_index + 1) % Run::OUTPUT_CAPACITY;
            run.output_head.store(HEAD + 1, std::memory_order_release);
            run.recorded.fetch_add(1, std::memory_order_release);
            return TerminalReason::Running;
        }
    }  // namespace

    // NOLINTNEXTLINE(readability-function-cognitive-complexity): Splitting risks publication
    // ordering.
    TerminalReason simulate_movement(Run &run, double phase) {
        std::optional<perf::CpuScope> setup_profile{std::in_place,
            perf::Key{perf::Domain::Window, "cloth", "move"},
            perf::Phase::Worker};
        const auto STOPPED = [&] { return run.stop.stop_requested(); };
        if (STOPPED()) {
            return TerminalReason::Cancelled;
        }
        MovementStepper stepper(run.start, run.velocity, run.window, run.movement, phase);
        if (const auto FIRST =
                publish_movement(run, -STEP_SECONDS, stepper.positions(), stepper.velocities());
            FIRST != TerminalReason::Running) {
            return FIRST;
        }
        if (const auto SECOND = publish_movement(run, 0, stepper.positions(), stepper.velocities());
            SECOND != TerminalReason::Running) {
            return SECOND;
        }
        setup_profile.reset();
        while (!STOPPED()) {
            if (s_pause.load(std::memory_order_acquire) &&
                run.recorded.load(std::memory_order_relaxed) >=
                    s_pause_after.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            const unsigned TAIL = run.input_tail.load(std::memory_order_relaxed);
            if (TAIL == run.input_head.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            const Run::Target TARGET = run.targets.at(TAIL % Run::INPUT_CAPACITY);
            const perf::CpuScope PROFILE{
                {perf::Domain::Window, "cloth", "move"}, perf::Phase::Worker};
            run.input_tail.store(TAIL + 1, std::memory_order_release);
            const auto RESULT = stepper.advance_to(
                TARGET,
                [&run](double time,
                    std::span<const cloth::Point> positions,
                    std::span<const cloth::Point> velocities,
                    Vec3 rigid_velocity,
                    Vec3 publish_velocity) {
                    run.snapshot_rigid_velocity = rigid_velocity;
                    run.publish_velocity = publish_velocity;
                    return publish_movement(run, time, positions, velocities);
                },
                STOPPED);
            if (RESULT != TerminalReason::Running) {
                return RESULT;
            }
        }
        return TerminalReason::Cancelled;
    }

    // NOLINTNEXTLINE(readability-function-cognitive-complexity): Splitting risks per-vertex
    // calls and neighbor update ordering.
    TerminalReason simulate(Run &run, const SimInput &input) {
        const perf::Key key{
            perf::Domain::Window, "cloth", run.kind == Transition::Close ? "close" : "open"};
        std::optional<perf::CpuScope> setup_profile{std::in_place, key, perf::Phase::Worker};
        const auto stopped = [&] { return run.stop.stop_requested(); };
        const auto wait_publication = [&] {
            while (s_pause.load(std::memory_order_acquire) &&
                   run.recorded.load(std::memory_order_acquire) >=
                       s_pause_after.load(std::memory_order_relaxed) && !stopped())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return !stopped();
        };
        if (!wait_publication()) return TerminalReason::Cancelled;
        try {
            allocate_recording(run);
        } catch (const std::bad_alloc &) {
            return TerminalReason::RecordingAllocationFailure;
        }
        if (setup_profile->session() != 0)
            perf::resource_sample(key,
                sizeof(Run) + static_cast<std::uint64_t>(run.frames) * sizeof(Run::Frame) +
                    (run.solver_input ? sizeof(Run::SolverInput) : 0),
                0, setup_profile->session());
        if (stopped()) return TerminalReason::Cancelled;
        const SheetGrid &start = run.solver_input ? run.solver_input->start : run.start;
        const SheetGrid &velocity = run.solver_input ? run.solver_input->velocity : run.velocity;
        TransitionStepper stepper(run.kind, start, velocity, run.length, run.travel,
            run.max_initial_speed, run.movement.springiness,
            {input.flutter, input.phase_a, input.phase_b, input.freq_a}, input.obstacles);
        setup_profile.reset();
        if (run.kind == Transition::Open) {
            for (unsigned step = 0; step < OPEN_RELAX_STEPS; ++step) {
                const perf::CpuScope profile{key, perf::Phase::Worker};
                if (!wait_publication()) return TerminalReason::Cancelled;
                stepper.relax_open();
            }
            stepper.finish_open_relaxation();
        }
        setup_profile.emplace(key, perf::Phase::Worker);
        if (!record(run, 0, stepper.positions(), stepper.velocities()))
            return TerminalReason::RecordingFailure;
        setup_profile.reset();
        for (int step = 1; step < run.frames; ++step) {
            if (!wait_publication()) return TerminalReason::Cancelled;
            const perf::CpuScope profile{key, perf::Phase::Worker};
            if (!stepper.step(step)) return TerminalReason::SolverFailure;
            if (!record(run, step, stepper.positions(), stepper.velocities()))
                return TerminalReason::RecordingFailure;
        }
        return TerminalReason::Completed;
    }
}  // namespace hyprimate::cloth_detail
