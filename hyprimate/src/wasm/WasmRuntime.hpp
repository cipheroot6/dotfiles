#pragma once

#include "../../examples/shaders/hyprimate_window_worker_v3.h"
#include "window/ContinuationFacts.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hyprimate::wasm {
    inline constexpr std::size_t MemoryBytes = std::size_t{32} * 1024 * 1024;
    inline constexpr std::size_t MaxModuleBytes = std::size_t{512} * 1024;
    inline constexpr std::size_t FrameBytes = 128;
    inline constexpr std::size_t ParameterBytes = 24;
    inline constexpr std::size_t OutputInfoBytes = 24;
    inline constexpr std::size_t WindowObservationBytes = 544;
    inline constexpr std::size_t WindowStepResultBytes = 48;
    inline constexpr std::size_t WindowPoseResultBytes = 72;
    inline constexpr std::size_t WindowLastPromotedTickBytes = sizeof(std::uint64_t);
    inline constexpr std::uint64_t FuelPerTick = 32'000'000;
    inline constexpr std::uint64_t MaxWorkerFuelPerQuantum = 128'000'000;
    inline constexpr std::size_t HostCallsPerTick = 64;
    inline constexpr std::size_t LifecycleMathCallsPerTick = std::size_t{1} << 21;
    inline constexpr std::size_t WorkerMathCallsPerQuantum = 131'072;
    // One worker invocation may resume across at most this many fuel quanta.
    inline constexpr std::uint64_t MaxWorkerQuanta = 16;
    inline constexpr std::size_t TransferBytesPerTick = std::size_t{8} * 1024 * 1024;

    // Additive measurements for calls made with a non-null profile pointer.
    // host_calls and transfer_bytes exclude math; math_calls counts operations,
    // and math_host_calls counts scalar and batch crossings.
    // inclusive_ns covers the Wasmtime function call and host_ns covers data
    // callback validation and handling, but not separately bounded math.
    // Their difference is not pure guest time.
    struct ExecutionStatistics {
        std::uint64_t entry_calls{};
        std::uint64_t host_calls{};
        std::uint64_t math_calls{};
        std::uint64_t math_host_calls{};
        std::uint64_t transfer_bytes{};
        std::uint64_t inclusive_ns{};
        std::uint64_t host_ns{};
        // Fuel consumed by worker exports, measured from the actual Store balance.
        std::uint64_t worker_fuel{};
    };

    enum class Operation { Frame, Parameter, SetParameter, OutputInfo, Upload, UploadIndices,
                           WindowObservation, WindowStepResult, WindowPoseResult, WindowStageOutput,
                           WindowLastPromotedTick, WindowEdgeSides, WindowOutputLayout, WorkerJob, WorkerResult,
                           WorkerPublication, WorkerSceneSerial, WorkerStageHandoff, WorkerReadHandoff, WorkerObstacles,
                           ContinuationStageRecords, ContinuationRecordCount, ContinuationReadRecords,
                           ContinuationFrameResult, ContinuationScreen, ContinuationOutput,
                           ContinuationRecordInfo, ContinuationCanStage, ContinuationObserveGeometry,
                           ContinuationNoticeCount, ContinuationReadNotices,
                           ContinuationStageRecordsV2, ContinuationPublicationResult,
                           ContinuationSourceToken, ContinuationStageRecordsV3,
                           ContinuationStageRecordsV4, ContinuationPublicationResultV4,
                           ContinuationAcknowledgeV4 };
    enum class ImportProfile { Legacy, WindowLifecycleV1, WindowLifecycleEdgeSidesV1,
                               WindowLifecycleHandoffV1, WindowLifecycleHandoffEdgeSidesV1,
                               WindowWorkerV1, WindowWorkerResizeV2, WindowWorkerV3,
                               WindowWorkerV3Obstacles, PaperOpenFiberProbe };
    using Host = std::int32_t (*)(void*, Operation, std::uint32_t slot, std::span<std::byte>);
    using WindowHost = std::int32_t (*)(void*, Operation, std::uint32_t slot, std::uint32_t offset,
                                        std::span<std::byte>);
    enum class ContinuationPhase { ProducerObserve, ProducerProject, ConsumerUpdate };
    struct ContinuationInvocation {
        ContinuationPhase phase;
        // Producer selects by declaration; consumer uses element zero.
        std::span<const std::uint16_t> strides;
        std::uint16_t max_draws = 0;
    };
    using ReadRange = std::expected<void, std::string> (*)(void*, std::span<const std::byte>);

    inline constexpr std::size_t WorkerMaxOutputs = 16;
    inline constexpr std::size_t WorkerMaxPacketBytes = 512 * 1024;
    enum class WorkerOutputFormat { F32, U16, U32 };
    struct WorkerOutputSpec {
        WorkerOutputFormat format = WorkerOutputFormat::F32;
        std::uint32_t bytes{}, vertices{};
    };
    inline constexpr std::size_t WorkerMaxContinuations = 8;
    struct WorkerContinuationSpec {
        std::uint16_t stride = 0, records = 0;
        std::uint32_t bytes = 0;
    };
    struct WorkerSourceReservation {
        std::uint64_t token{};
        std::uint8_t declarations{};
    };
    enum class WorkerStatus { Pending, Pose, Complete };
    struct WorkerPacket {
        struct Continuation { std::uint32_t bytes{}; std::uint16_t records{}; std::uint64_t correlation{}; };
        struct Output { std::uint32_t end{}, max_index{}; };
        HyprimateWindowPoseResultV1 pose{};
        std::array<Output, WorkerMaxOutputs> outputs{};
        std::uint32_t output_count{};
        std::array<Continuation, WorkerMaxContinuations> continuations{};
        std::uint64_t source_token{};
        std::uint32_t handoff_end{};
    };
    inline constexpr std::size_t WorkerMaxHandoffBytes = 80 * 1024;
    inline bool valid_worker_obstacles(const HyprimateWindowWorkerObstaclesV3 &value) noexcept {
        if (value.reserved || value.count > HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES) return false;
        for (std::size_t i = 0; i < HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES; ++i) {
            const auto &box = value.boxes[i];
            if (i >= value.count) {
                for (double lane : box) if (lane != 0) return false;
            } else if (!std::isfinite(box[0]) || !std::isfinite(box[1]) ||
                !std::isfinite(box[2]) || !std::isfinite(box[3]) ||
                std::abs(box[0]) > 1e9 || std::abs(box[1]) > 1e9 ||
                box[2] < 1 || box[3] < 1 || box[2] > 1e7 || box[3] > 1e7) return false;
        }
        return true;
    }
    struct WorkerExchange {
        std::span<const std::byte> handoff;
        std::uint32_t handoff_bytes{};
        std::uint64_t last_drawn_serial{};
        std::uint64_t scene_serial{};
        std::uint64_t confirmed_serial{}, rollback_serial{}, retain_from_serial{};
        bool presentation_checkpoints = false;
        WorkerSourceReservation source{};
        bool publish_eligible = true;
        bool open_to_close = false;
        const HyprimateWindowWorkerObstaclesV3 *obstacles = nullptr;
        std::span<const WorkerContinuationSpec> continuation_specs;
        std::span<std::span<std::byte>> continuation_buffers;
        std::span<const std::shared_ptr<animation::PublicationReceipt>> publication_receipts;
    };
    // Reserve space for the host publication slot's receipt and pin metadata.
    inline constexpr std::size_t WorkerMaxPayloadBytes = WorkerMaxPacketBytes - sizeof(WorkerPacket) - 64;
    [[nodiscard]] bool valid_worker_output_specs(std::span<const WorkerOutputSpec> specs) noexcept;

    // A reservation may be acquired before enqueue and follows the store until
    // destruction. Failed initialization leaves the caller's reservation intact.
    class StoreReservation {
      public:
        StoreReservation() = default;
        ~StoreReservation();
        StoreReservation(const StoreReservation&) = delete;
        StoreReservation& operator=(const StoreReservation&) = delete;
        StoreReservation(StoreReservation&& other) noexcept;
        StoreReservation& operator=(StoreReservation&& other) noexcept;
        [[nodiscard]] static StoreReservation try_acquire();
        [[nodiscard]] explicit operator bool() const noexcept { return held_; }
      private:
        bool held_{};
        friend class Instance;
    };

    class Module {
      public:
        Module();
        ~Module();
        Module(const Module&) = delete;
        Module& operator=(const Module&) = delete;

        [[nodiscard]] std::expected<void, std::string> prepare(std::span<const std::byte> bytes,
            std::span<const std::string_view> exports, ImportProfile profile = ImportProfile::Legacy,
            bool continuations = false);

        // nullopt means the module is unprepared or its memory has no declared
        // maximum. A bounded maximum is reported in bytes, including zero.
        [[nodiscard]] std::optional<std::uint64_t> declared_max_memory_bytes() const noexcept;

      private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
        friend class Instance;
    };

    class Instance {
      public:
        Instance();
        ~Instance();
        Instance(const Instance&) = delete;
        Instance& operator=(const Instance&) = delete;

        [[nodiscard]] std::expected<void, std::string> initialize(const Module& module);
        // Fresh ordinary consumer Store, independent of any worker producer.
        [[nodiscard]] std::expected<void, std::string> initialize_continuation(const Module& module);
        [[nodiscard]] std::expected<void, std::string> initialize_worker(const Module& module, StoreReservation&& reservation);
        // Exclusively owned by one lane. Pending retains the same invocation;
        // poll it again on that lane. No borrowed guest memory escapes. Errors
        // fault the worker; explicit cancellation discards output without faulting it.
        [[nodiscard]] std::expected<WorkerStatus, std::string> run_worker(
            const HyprimateWindowWorkerJobV1& job, std::span<const HyprimateParameterV1> parameters,
            std::span<const WorkerOutputSpec> output_specs, WorkerPacket& packet,
            std::span<std::byte> storage, ExecutionStatistics* profile = nullptr,
            std::uint64_t fuel_per_quantum = FuelPerTick, const WorkerExchange* exchange = nullptr);
        [[nodiscard]] bool worker_pending() const noexcept;
        [[nodiscard]] std::expected<void, std::string> cancel_worker() noexcept;
        // Private numerical probe only. A budget is granted once for the entire
        // activation; pending polls never refill it. The callback context must
        // outlive the future, which must be polled, cancelled and destroyed on
        // its starting thread. Each live Wasmtime fiber also uses the SDK's
        // default 2 MiB native stack, separate from bounded guest linear memory.
        enum class FiberPoll { Pending, Returned, FuelExhausted };
        [[nodiscard]] std::expected<void, std::string> begin_paper_fiber_budget(
            std::uint64_t total_fuel, std::uint64_t yield_interval);
        [[nodiscard]] std::expected<void, std::string> start_paper_fiber(
            std::size_t export_index, WindowHost host, void* context);
        [[nodiscard]] std::expected<FiberPoll, std::string> poll_paper_fiber();
        [[nodiscard]] std::expected<void, std::string> cancel_paper_fiber();
        [[nodiscard]] std::expected<std::uint64_t, std::string> paper_fuel_consumed() const;
        [[nodiscard]] std::expected<void, std::string> begin_tick(std::uint64_t fuel = FuelPerTick);
        [[nodiscard]] std::expected<void, std::string> run(std::size_t export_index, Host host, void* context,
                                                           ExecutionStatistics* profile = nullptr);
        [[nodiscard]] std::expected<void, std::string> run_window(std::size_t export_index, WindowHost host, void* context,
                                                                  ExecutionStatistics* profile = nullptr);
        // The selected phase grants only its continuation imports for this call.
        [[nodiscard]] std::expected<void, std::string> run_continuation(std::size_t export_index,
            WindowHost host, void* context, const ContinuationInvocation &invocation,
            ExecutionStatistics* profile = nullptr);
        // Borrow a subrange staged by the last successful window export, against current memory.
        // The callback is synchronous; Store operations and guest calls are rejected until it returns.
        // Staged bytes were already metered. A subsequent invocation or begin_tick invalidates them.
        [[nodiscard]] std::expected<void, std::string> with_read_range(std::uint32_t offset, std::uint32_t size,
                                                                       ReadRange read, void* context);

      private:
        struct Impl;
        [[nodiscard]] std::expected<void, std::string> initialize_reserved(const Module&, StoreReservation&);
        std::unique_ptr<Impl> impl_;
    };
}
