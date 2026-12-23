#include "wasm/WindowWorker.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <new>
#include <thread>
#include <utility>
#include <vector>

#include "perf/WorkerReceiptMarker.hpp"

#ifdef HYPRIMATE_WORKER_TEST_HOOK
void hyprimate_worker_after_status_load();
#endif

#ifdef HYPRIMATE_WORKER_WITNESS_HOLD
#include <string>
#endif

namespace hyprimate::wasm {
    namespace {
        constexpr std::size_t InputCount = 32, OutputCount = 4, MaxRuns = 16;
        constexpr double MaxQueuedSeconds = 0.05;
        constexpr double TimeUnitsPerSecond = 0x1p64;
        constexpr auto MaxQueuedTime = static_cast<std::uint64_t>(MaxQueuedSeconds * TimeUnitsPerSecond);
        constexpr auto StartSpacing = std::chrono::nanoseconds{2'083'334};
        std::atomic<unsigned> stagingReservations{};

#ifdef HYPRIMATE_WORKER_WITNESS_HOLD
        // Private integration witness: never compiled into ordinary builds.
        std::atomic_flag witnessHeld = ATOMIC_FLAG_INIT;

        bool hold_witness(std::uint64_t token, std::uint64_t serial, std::uint64_t correlation,
            const std::atomic<bool>& revoked, const std::atomic<bool>& stopping) {
            const char* prefix = std::getenv("HYPRIMATE_WORKER_WITNESS_HOLD");
            if (!prefix || !*prefix || !token || !correlation ||
                witnessHeld.test_and_set(std::memory_order_relaxed)) return true;
            const std::string held = std::string(prefix) + ".held";
            const std::string temporary = held + ".tmp";
            const std::string release = std::string(prefix) + ".release";
            auto* file = std::fopen(temporary.c_str(), "w");
            if (!file) {
                std::fprintf(stderr, "[hyprimate] worker-witness hold-file-error source_token=%llu serial=%llu correlation=%llu\n",
                    static_cast<unsigned long long>(token), static_cast<unsigned long long>(serial),
                    static_cast<unsigned long long>(correlation));
                return true;
            }
            const int written = std::fprintf(file, "source_token=%llu serial=%llu correlation=%llu\n",
                static_cast<unsigned long long>(token), static_cast<unsigned long long>(serial),
                static_cast<unsigned long long>(correlation));
            const int closed = std::fclose(file);
            if (written < 0 || closed != 0 || std::rename(temporary.c_str(), held.c_str()) != 0) {
                std::remove(temporary.c_str());
                std::fprintf(stderr, "[hyprimate] worker-witness hold-file-error source_token=%llu serial=%llu correlation=%llu\n",
                    static_cast<unsigned long long>(token), static_cast<unsigned long long>(serial),
                    static_cast<unsigned long long>(correlation));
                return true;
            }
            std::fprintf(stderr, "[hyprimate] worker-witness held source_token=%llu serial=%llu correlation=%llu\n",
                static_cast<unsigned long long>(token), static_cast<unsigned long long>(serial),
                static_cast<unsigned long long>(correlation));
            bool cancelled = false;
            for (;;) {
                if (revoked.load(std::memory_order_acquire) || stopping.load(std::memory_order_acquire)) {
                    cancelled = true;
                    break;
                }
                if (auto* signal = std::fopen(release.c_str(), "r")) {
                    std::fclose(signal);
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            std::fprintf(stderr, "[hyprimate] worker-witness %s source_token=%llu serial=%llu correlation=%llu\n",
                cancelled ? "cancelled" : "released", static_cast<unsigned long long>(token),
                static_cast<unsigned long long>(serial), static_cast<unsigned long long>(correlation));
            return !cancelled;
        }
#endif

        bool reserve_staging() noexcept {
            auto count = stagingReservations.load(std::memory_order_relaxed);
            return count < MaxRuns && stagingReservations.compare_exchange_strong(
                count, count + 1, std::memory_order_relaxed, std::memory_order_relaxed);
        }

        using Payload = std::array<std::byte, WorkerMaxPayloadBytes>;
        struct OutputStorage {
            // Only the ranges sealed in a Ready packet are initialized and visible.
            std::array<Payload, OutputCount> payloads;
        };
        struct Sidebands {
            std::array<std::array<std::vector<std::byte>, WorkerMaxContinuations>, OutputCount> buffers;
        };

        struct StagingLimit {};
        template<class T> struct StagingAllocator {
            using value_type = T;
            StagingAllocator() = default;
            template<class U> StagingAllocator(const StagingAllocator<U>&) noexcept {}
            template<class U> bool operator==(const StagingAllocator<U>&) const noexcept { return true; }

            T* allocate(std::size_t n) {
                // allocate_shared rebinds T to its combined Run and control block.
                // Leave room for the shared wake and allocation overhead as well.
                constexpr auto metadataBudget = WindowWorkerStagingBytes - sizeof(OutputStorage) -
                    WindowWorkerFiberStackBytes - WindowWorkerAdapterBytes - 1024;
                static_assert(sizeof(T) <= metadataBudget, "worker mailbox exceeds its reserved staging envelope");
                if (n > metadataBudget / sizeof(T)) throw std::bad_alloc{};
                if (!reserve_staging()) throw StagingLimit{};
                try {
                    return std::allocator<T>{}.allocate(n);
                } catch (...) {
                    stagingReservations.fetch_sub(1, std::memory_order_relaxed);
                    throw;
                }
            }
            void deallocate(T* ptr, std::size_t n) noexcept {
                std::allocator<T>{}.deallocate(ptr, n);
                stagingReservations.fetch_sub(1, std::memory_order_relaxed);
            }
        };

        struct Wake {
            std::atomic<std::uint64_t> generation{};
            void notify() noexcept {
                generation.fetch_add(1, std::memory_order_release);
                generation.notify_one();
            }
        };

        std::uint64_t charge(double seconds) noexcept {
            // Binary horizons wrap at one second, so subtraction stays exact
            // indefinitely. Round only sub-2^-64 fractions up; even 32 roundings
            // add less than two attoseconds and three nominal 60 Hz jobs fit.
            const double scaled = seconds * TimeUnitsPerSecond;
            const auto units = static_cast<std::uint64_t>(scaled);
            return units + (static_cast<double>(units) < scaled);
        }
    }

    struct WindowWorkerPool::Run {
        enum class SlotState : unsigned char { Free, Writing, Ready };
        enum class Status : unsigned char { Active, Paused, Complete, Fault };
        struct Input {
            HyprimateWindowWorkerJobV1 job{};
            std::uint64_t advance_total{};
            WorkerSourceReservation source{};
            bool publish = true;
        };
        struct Slot {
            std::atomic<SlotState> state{SlotState::Free};
            WorkerPacket packet{};
            std::uint64_t sequence{}, serial{};
            WorkerStatus status{WorkerStatus::Pose};
            unsigned pins{}; // Consumer thread only.
        };
        static_assert(sizeof(Slot) + sizeof(Payload) <= WorkerMaxPacketBytes);

        explicit Run(std::shared_ptr<const Module> m, StoreReservation&& credit, std::shared_ptr<Wake> w)
            : module(std::move(m)), reservation(std::move(credit)), wake(std::move(w)) {}
        std::shared_ptr<const Module> module;
        StoreReservation reservation;
        std::shared_ptr<Wake> wake;
        std::unique_ptr<Instance> instance; // Constructed and destroyed only on the lane.
        std::unique_ptr<OutputStorage> storage; // Allocated once on the lane; retained by pins.
        std::array<HyprimateParameterV1, WindowWorkerMaxParameters> parameters{};
        std::array<WorkerOutputSpec, WorkerMaxOutputs> specs{};
        std::unique_ptr<Sidebands> sidebands;
        std::array<WorkerContinuationSpec, WorkerMaxContinuations> continuation_specs{};
        std::size_t continuation_count{};
        std::array<std::shared_ptr<animation::PublicationReceipt>, WorkerMaxContinuations> publication_receipts{};
        void discard(Slot &slot, animation::PublicationResult result) noexcept {
            for (std::size_t i = 0; i < continuation_count; ++i)
                if (const auto id = slot.packet.continuations[i].correlation)
                    (void)publication_receipts[i]->finish(id, result);
        }
        void revoke_publications() noexcept {
            for (std::size_t i = 0; i < continuation_count; ++i)
                publication_receipts[i]->revoke_pending();
        }
        std::size_t parameter_count{}, output_count{};
        std::vector<std::byte> handoff;
        std::uint32_t handoff_bytes{};
        bool continuation{};
        Input close_input{};
        std::array<HyprimateParameterV1, WindowWorkerMaxParameters> close_parameters{};
        std::size_t close_parameter_count{};
        HyprimateWindowWorkerObstaclesV3 obstacles{}, close_obstacles{};
        std::atomic<bool> close_pending{};
        std::atomic<bool> suspended{};
        std::atomic<std::uint64_t> drawn_serial{};
        std::atomic<std::uint64_t> scene_serial{};
        std::atomic<std::uint64_t> confirmed_serial{}, rollback_serial{}, retain_from_serial{};
        std::atomic<bool> presentation_checkpoints{};
        std::atomic<std::uint64_t> fence_ack{};
        std::uint64_t fence_serial{}; // Lane only.
        std::uint64_t close_serial{}; // Consumer only.
        std::array<Input, InputCount> inputs{};
        std::array<Slot, OutputCount> slots;
        std::atomic<std::uint64_t> input_write{}, input_read{};
        std::uint64_t offered_advance{}, last_serial{};
        bool began{};
        std::atomic<bool> revoked{};
        std::atomic<Status> status{Status::Active};
        std::atomic<std::uint64_t> frontier{};
        std::uint64_t next_sequence{}; // Lane only.
        bool open_ready{}; // Lane only; includes poses coalesced out of publication.
        std::uint64_t fuel_per_quantum = FuelPerTick;
        std::size_t selected{OutputCount}; // Consumer only.
        std::size_t active_slot{OutputCount}; // Lane only while a future is suspended.
        bool pending{}; // Lane only.
        bool pending_close{}; // The suspended invocation belongs to the Close transition.
        WorkerExchange exchange{}; // Stable through every poll of the invocation.
        std::array<std::span<std::byte>, WorkerMaxContinuations> continuation_buffers{};
        unsigned pin_count{}; // Consumer only.
    };


    struct WindowWorkerPool::State {
        // Only the compositor fills an empty registration; only its lane
        // clears it. The pointer handoff orders access to the owning reference.
        // Scanning for free slots never locks or takes a shared reference.
        struct Registration {
            std::shared_ptr<Run> owner;
            std::atomic<Run*> ready{};
        };
        struct Lane {
            std::shared_ptr<Wake> wake{std::make_shared<Wake>()};
            std::array<Registration, MaxRuns> runs{};
            std::atomic<bool> stopping{};
            std::thread thread;
            std::size_t cursor{};
            std::chrono::steady_clock::time_point last_start{};

            void run() noexcept {
                using Clock = std::chrono::steady_clock;
                for (;;) {
                    const auto observed = wake->generation.load(std::memory_order_acquire);
                    const bool stop = stopping.load(std::memory_order_acquire);
                    bool did_work = false;
                    for (std::size_t n = 0; n < MaxRuns; ++n) {
                        const auto index = (cursor + n) % MaxRuns;
                        auto& registration = runs[index];
                        auto* item = registration.ready.load(std::memory_order_acquire);
                        if (!item) continue;
                        if (stop || item->revoked.load(std::memory_order_acquire)) {
                            if (stop) item->revoked.store(true, std::memory_order_release);
                            item->instance.reset();
                            item->revoke_publications();
                            item->reservation = {};
                            registration.owner.reset();
                            registration.ready.store(nullptr, std::memory_order_release);
                            did_work = true;
                            continue;
                        }
                        auto status = item->status.load(std::memory_order_acquire);
#ifdef HYPRIMATE_WORKER_TEST_HOOK
                        hyprimate_worker_after_status_load();
#endif
                        const bool closing = item->close_pending.load(std::memory_order_acquire);
                        // Acquiring close_pending also observes the preceding suspension.
                        if (closing) status = item->status.load(std::memory_order_acquire);
                        if (status == Run::Status::Paused && closing) {
                            item->status.store(Run::Status::Active, std::memory_order_release);
                        } else if (status != Run::Status::Active) {
                            // Keep paused and speculative Open COMPLETE stores
                            // until the compositor chooses Close or revokes.
                            if (!(item->continuation &&
                                  (status == Run::Status::Paused || status == Run::Status::Complete))) {
                                item->instance.reset();
                                item->reservation = {};
                            }
                            continue;
                        }
                        if (!closing && item->suspended.load(std::memory_order_acquire)) continue;
                        if (!closing && item->fence_serial &&
                            item->fence_ack.load(std::memory_order_acquire) < item->fence_serial) continue;
                        const auto read = item->input_read.load(std::memory_order_relaxed);
                        if (!closing && read == item->input_write.load(std::memory_order_acquire)) continue;
                        if (closing && item->pending && !item->pending_close) {
                            const auto active = item->active_slot;
                            const auto cancelled = item->instance->cancel_worker();
                            if (!cancelled) {
                                item->status.store(Run::Status::Fault, std::memory_order_release);
                                continue;
                            }
                            item->pending = false;
                            item->active_slot = OutputCount;
                            if (active < OutputCount)
                                item->slots[active].state.store(Run::SlotState::Free, std::memory_order_release);
                        }
                        Run::Slot* output = nullptr;
                        if (item->pending && item->active_slot < OutputCount) {
                            output = &item->slots[item->active_slot];
                        } else {
                            for (auto& slot : item->slots) {
                                auto free = Run::SlotState::Free;
                                if (slot.state.compare_exchange_strong(free, Run::SlotState::Writing,
                                        std::memory_order_acquire, std::memory_order_relaxed)) {
                                    output = &slot;
                                    break;
                                }
                            }
                        }
                        if (!output) continue;
                        const auto& input = closing ? item->close_input : item->inputs[read % InputCount];
                        const auto& job = input.job;
                        cursor = (index + 1) % MaxRuns;
                        // A resumed invocation has already consumed its start slot.
                        // Round-robin after each quantum still bounds peer latency.
                        if (!item->pending) {
                            const auto deadline = last_start + StartSpacing;
                            if (Clock::now() < deadline) std::this_thread::sleep_until(deadline);
                        }
                        if (stopping.load(std::memory_order_acquire) || item->revoked.load(std::memory_order_acquire)) {
                            output->state.store(Run::SlotState::Free, std::memory_order_release);
                            did_work = true;
                            break;
                        }
                        bool publish = false;
                        bool ran = false;
                        bool yielded = false;
                        try {
                            if (!item->instance) {
                                item->instance = std::make_unique<Instance>();
                                const auto init = item->instance->initialize_worker(*item->module, std::move(item->reservation));
                                if (init) item->storage = std::make_unique_for_overwrite<OutputStorage>();
                                else item->status.store(Run::Status::Fault, std::memory_order_release);
                            }
                            if (item->status.load(std::memory_order_relaxed) == Run::Status::Active &&
                                !item->revoked.load(std::memory_order_acquire) &&
                                !stopping.load(std::memory_order_acquire)) {
                                // Initialization cannot bank credits; resumptions do not
                                // start a new invocation and must not consume a start slot.
                                if (!item->pending) {
                                    const auto start_deadline = last_start + StartSpacing;
                                    if (Clock::now() < start_deadline) std::this_thread::sleep_until(start_deadline);
                                    last_start = Clock::now();
                                }
                                if (closing) {
                                    std::copy_n(item->close_parameters.begin(), item->close_parameter_count,
                                        item->parameters.begin());
                                    item->parameter_count = item->close_parameter_count;
                                    item->obstacles = item->close_obstacles;
                                }
                                if (!item->pending) {
                                    for (std::size_t i = 0; i < item->continuation_count; ++i)
                                        item->continuation_buffers[i] =
                                            item->sidebands->buffers[output - item->slots.data()][i];
                                    item->exchange = {
                                        .handoff = item->handoff,
                                        .handoff_bytes = item->handoff_bytes,
                                        .last_drawn_serial = item->drawn_serial.load(std::memory_order_acquire),
                                        .scene_serial = item->scene_serial.load(std::memory_order_acquire),
                                        .confirmed_serial = item->confirmed_serial.load(std::memory_order_acquire),
                                        .rollback_serial = closing ? item->rollback_serial.exchange(0, std::memory_order_acq_rel) : 0,
                                        .retain_from_serial = item->retain_from_serial.load(std::memory_order_acquire),
                                        .presentation_checkpoints = item->presentation_checkpoints.load(std::memory_order_acquire),
                                        .source = input.publish ? input.source : WorkerSourceReservation{},
                                        .publish_eligible = input.publish,
                                        .open_to_close = closing, .obstacles = &item->obstacles,
                                        .continuation_specs = {item->continuation_specs.data(), item->continuation_count},
                                        .continuation_buffers = {item->continuation_buffers.data(), item->continuation_count},
                                        .publication_receipts = {item->publication_receipts.data(), item->continuation_count}};
                                }
                                ran = true;
                                static const bool trace_timing = std::getenv("HYPRIMATE_WORKER_TIMING_TRACE") != nullptr;
                                const auto poll_start = trace_timing ? Clock::now() : Clock::time_point{};
                                const bool resumed = item->pending;
                                timespec cpu_start{};
                                if (trace_timing) clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu_start);
                                const auto result = item->instance->run_worker(job,
                                    std::span(item->parameters.data(), item->parameter_count),
                                    std::span(item->specs.data(), item->output_count),
                                    output->packet, item->storage->payloads[output - item->slots.data()],
                                    nullptr, item->fuel_per_quantum, &item->exchange);
                                if (trace_timing) {
                                    const auto poll_end = Clock::now();
                                    timespec cpu_end{};
                                    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu_end);
                                    const auto cpu_ns = (cpu_end.tv_sec - cpu_start.tv_sec) * 1'000'000'000LL +
                                        cpu_end.tv_nsec - cpu_start.tv_nsec;
                                    std::fprintf(stderr, "[hyprimate] worker-poll serial=%llu resume=%d start_ns=%lld elapsed_ns=%lld cpu_ns=%lld pending=%d\n",
                                        static_cast<unsigned long long>(job.serial), int(resumed),
                                        static_cast<long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(poll_start.time_since_epoch()).count()),
                                        static_cast<long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(poll_end - poll_start).count()),
                                        static_cast<long long>(cpu_ns), int(result && *result == WorkerStatus::Pending));
                                }
                                yielded = result && *result == WorkerStatus::Pending;
                                if (yielded) {
                                    item->pending_close = closing;
                                    item->pending = true;
                                    item->active_slot = static_cast<std::size_t>(output - item->slots.data());
                                    did_work = true;
                                    break;
                                }
                                item->pending = false;
                                item->pending_close = false;
                                item->active_slot = OutputCount;
                                const bool open_pose = result && *result == WorkerStatus::Pose &&
                                    job.observation.event == HYPRIMATE_OPEN;
                                const float progress = output->packet.pose.progress;
                                if (!result || (open_pose && ((progress != 0 && progress != 1) ||
                                                              (item->open_ready && progress != 1)))) {
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
                                    if (!result && perf::worker_receipt::enabled()) {
                                        const auto &o = job.observation;
                                        std::fprintf(stderr,
                                            "[hyprimate] window worker fault event=%s seed=%llu serial=%llu "
                                            "source=%.0fx%.0f duration_s=%.9g prior=%llu reason=%s\n",
                                            perf::worker_receipt::event_name(o.event),
                                            static_cast<unsigned long long>(o.event_seed),
                                            static_cast<unsigned long long>(job.serial),
                                            o.capture[2], o.capture[3], o.requested_duration_s,
                                            static_cast<unsigned long long>(item->exchange.last_drawn_serial),
                                            result.error().c_str());
                                    }
#endif
                                    item->status.store(Run::Status::Fault, std::memory_order_release);
                                } else if (!item->revoked.load(std::memory_order_acquire) &&
                                           !stopping.load(std::memory_order_acquire) &&
                                           (closing || (!item->close_pending.load(std::memory_order_acquire) &&
                                               !item->suspended.load(std::memory_order_acquire)))) {
                                    if (open_pose) item->open_ready = progress == 1;
                                    if (input.publish || *result == WorkerStatus::Complete) {
                                        output->serial = job.serial;
                                        output->sequence = ++item->next_sequence;
                                        output->status = *result;
                                        publish = true;
#ifdef HYPRIMATE_WORKER_WITNESS_HOLD
                                        for (std::size_t i = 0; i < item->continuation_count; ++i) {
                                            const auto correlation = output->packet.continuations[i].correlation;
                                            if (output->packet.source_token && correlation) {
                                                publish = hold_witness(output->packet.source_token, job.serial,
                                                    correlation, item->revoked, stopping);
                                                break;
                                            }
                                        }
#endif
                                        if (item->continuation && open_pose && progress == 1) {
                                            bool indexed = false, nonempty = false;
                                            for (std::size_t i = 0; i < item->output_count; ++i) {
                                                if (item->specs[i].format != WorkerOutputFormat::F32) {
                                                    indexed = true;
                                                    const auto start = i ? output->packet.outputs[i - 1].end : 0;
                                                    nonempty |= output->packet.outputs[i].end > start;
                                                }
                                            }
                                            if (!indexed || nonempty) item->fence_serial = job.serial;
                                        }
                                        if (*result == WorkerStatus::Pose && job.observation.event == HYPRIMATE_CLOSE &&
                                            (closing || job.op == HYPRIMATE_WINDOW_WORKER_BEGIN))
                                            item->fence_serial = job.serial;
                                    }
                                }
                            }
                        } catch (...) {
                            item->status.store(Run::Status::Fault, std::memory_order_release);
                        }
                        // Ready/frontier must expose the reclaimed queue slot and
                        // integration credit via the one SPSC retirement index.
                        if (!yielded && closing && ran) {
                            item->input_read.store(item->input_write.load(std::memory_order_acquire), std::memory_order_release);
                            item->close_pending.store(false, std::memory_order_release);
                        } else if (!yielded && !closing) item->input_read.store(read + 1, std::memory_order_release);
                        if (publish && output->status == WorkerStatus::Complete) {
                            auto active = Run::Status::Active;
                            publish = item->status.compare_exchange_strong(active, Run::Status::Complete,
                                std::memory_order_acq_rel, std::memory_order_acquire);
                        }
                        if (publish) {
                            output->state.store(Run::SlotState::Ready, std::memory_order_release);
                            item->frontier.store(output->sequence, std::memory_order_release);
                        } else {
                            item->discard(*output, (item->revoked.load(std::memory_order_acquire) ||
                                item->close_pending.load(std::memory_order_acquire) ||
                                item->suspended.load(std::memory_order_acquire)) ?
                                animation::PublicationResult::Revoked : animation::PublicationResult::Rejected);
                            output->state.store(Run::SlotState::Free, std::memory_order_release);
                        }
                        did_work = true;
                        break; // One quantum per runnable run before moving the cursor.
                    }
                    if (stop) return;
                    if (!did_work) wake->generation.wait(observed, std::memory_order_acquire);
                }
            }
        };
        std::array<Lane, 4> lanes;
        unsigned count{};
        bool stopped{};
    };

    unsigned WindowWorkerPool::default_lane_count() noexcept {
        return std::clamp(std::thread::hardware_concurrency() / 3, 1u, 4u);
    }

    WindowWorkerPool::WindowWorkerPool(unsigned lanes) : state_(std::make_unique<State>()) {
        state_->count = std::clamp(lanes, 1u, 4u);
        try {
            for (unsigned i = 0; i < state_->count; ++i) {
                auto* lane = &state_->lanes[i];
                lane->thread = std::thread([lane] { lane->run(); });
            }
        } catch (...) {
            stop();
            throw;
        }
    }
    WindowWorkerPool::~WindowWorkerPool() { stop(); }

    void WindowWorkerPool::stop() noexcept {
        if (!state_ || state_->stopped) return;
        state_->stopped = true;
        for (unsigned i = 0; i < state_->count; ++i) {
            auto& lane = state_->lanes[i];
            lane.stopping.store(true, std::memory_order_release);
            lane.wake->notify();
        }
        for (unsigned i = 0; i < state_->count; ++i)
            if (state_->lanes[i].thread.joinable()) state_->lanes[i].thread.join();
    }

    std::expected<WindowWorkerPool::Lease, std::string_view> WindowWorkerPool::admit(
        std::shared_ptr<const Module> module, std::span<const HyprimateParameterV1> parameters,
        std::span<const WorkerOutputSpec> output_specs, std::uint64_t fuel_per_quantum,
        std::uint32_t handoff_bytes, std::span<const std::byte> handoff, bool continuation,
        std::uint64_t handoff_serial, bool produces_handoff,
        const HyprimateWindowWorkerObstaclesV3 *obstacles,
        std::span<const WorkerContinuationSpec> continuations) {
        if (!state_ || state_->stopped || !module || parameters.size() > WindowWorkerMaxParameters ||
            !valid_worker_output_specs(output_specs) || fuel_per_quantum == 0 ||
            fuel_per_quantum > MaxWorkerFuelPerQuantum || handoff_bytes > WorkerMaxHandoffBytes ||
            (!handoff.empty() && handoff.size() != handoff_bytes) || (handoff.empty() != (handoff_serial == 0)) ||
            (obstacles && !valid_worker_obstacles(*obstacles)))
            return std::unexpected("invalid worker admission");
        if (continuations.size() > WorkerMaxContinuations) return std::unexpected("too many continuation declarations");
        for (const auto &spec : continuations)
            if (!spec.stride || spec.stride % 4 || spec.stride > 256 || !spec.records ||
                spec.records > 256 || !spec.bytes || spec.bytes > 65536 ||
                std::uint64_t{spec.stride} * spec.records > spec.bytes)
                return std::unexpected("invalid continuation reservation");
        if (produces_handoff) {
            std::size_t available = WorkerMaxPayloadBytes - handoff_bytes;
            for (const auto& spec : output_specs) {
                if (spec.bytes > available) return std::unexpected("worker output and handoff capacity exceeded");
                available -= spec.bytes;
            }
        }
        auto reservation = StoreReservation::try_acquire();
        if (!reservation) return std::unexpected("worker store limit reached or contended");
        unsigned best = 0;
        std::size_t best_count = MaxRuns + 1, empty = MaxRuns;
        for (unsigned i = 0; i < state_->count; ++i) {
            std::size_t count = 0, available = MaxRuns;
            for (std::size_t j = 0; j < MaxRuns; ++j) {
                if (state_->lanes[i].runs[j].ready.load(std::memory_order_acquire)) ++count;
                else if (available == MaxRuns) available = j;
            }
            if (available != MaxRuns && count < best_count) { best = i; best_count = count; empty = available; }
        }
        if (empty == MaxRuns) return std::unexpected("worker lane registration full");
        try {
            auto& lane = state_->lanes[best];
            auto run = std::allocate_shared<Run>(StagingAllocator<Run>{}, std::move(module), std::move(reservation), lane.wake);
            std::copy(parameters.begin(), parameters.end(), run->parameters.begin());
            std::copy(output_specs.begin(), output_specs.end(), run->specs.begin());
            run->parameter_count = parameters.size();
            run->output_count = output_specs.size();
            std::copy(continuations.begin(), continuations.end(), run->continuation_specs.begin());
            run->continuation_count = continuations.size();
            if (!continuations.empty()) {
                run->sidebands = std::make_unique<Sidebands>();
                for (std::size_t i = 0; i < continuations.size(); ++i)
                    run->publication_receipts[i] = std::make_shared<animation::PublicationReceipt>();
                for (auto &slot : run->sidebands->buffers)
                    for (std::size_t i = 0; i < continuations.size(); ++i) {
                        slot[i].resize(continuations[i].bytes);
                        if (slot[i].capacity() != continuations[i].bytes)
                            return std::unexpected("worker continuation allocation has unexpected capacity");
                    }
            }
            run->fuel_per_quantum = fuel_per_quantum;
            run->handoff_bytes = handoff_bytes;
            run->handoff.assign(handoff.begin(), handoff.end());
            run->continuation = continuation;
            run->drawn_serial.store(handoff_serial, std::memory_order_relaxed);
            run->scene_serial.store(handoff_serial, std::memory_order_relaxed);
            if (obstacles) run->obstacles = *obstacles;
            auto& registration = lane.runs[empty];
            registration.owner = run;
            registration.ready.store(run.get(), std::memory_order_release);
            lane.wake->notify();
            return Lease(std::move(run));
        } catch (const StagingLimit&) {
            return std::unexpected("worker staging limit reached or contended");
        } catch (const std::bad_alloc&) {
            return std::unexpected("worker staging allocation failed");
        }
    }

    WindowWorkerPool::Lease::Lease(std::shared_ptr<Run> run) noexcept : run_(std::move(run)) {}
    WindowWorkerPool::Lease::~Lease() { cancel(); }
    WindowWorkerPool::Lease::Lease(Lease&& other) noexcept : run_(std::move(other.run_)) {}
    WindowWorkerPool::Lease& WindowWorkerPool::Lease::operator=(Lease&& other) noexcept {
        if (this != &other) { cancel(); run_ = std::move(other.run_); }
        return *this;
    }
    void WindowWorkerPool::Lease::cancel() noexcept {
        if (!run_) return;
        run_->revoked.store(true, std::memory_order_release);
        run_->revoke_publications();
        run_->wake->notify();
        run_.reset();
    }
    bool WindowWorkerPool::Lease::live() const noexcept {
        return run_ && !run_->revoked.load(std::memory_order_acquire);
    }

    bool WindowWorkerPool::Lease::failed() const noexcept {
        return run_ && run_->status.load(std::memory_order_acquire) == Run::Status::Fault;
    }
    std::shared_ptr<animation::PublicationReceipt>
    WindowWorkerPool::Lease::publication_receipt(std::size_t declaration) const noexcept {
        return run_ && declaration < run_->continuation_count ? run_->publication_receipts[declaration] : nullptr;
    }
    bool WindowWorkerPool::Lease::exchange_continuation(Pin &pin, std::size_t declaration,
        Adopt adopt, void *context) noexcept {
        if (!run_ || pin.run_ != run_ || !adopt || !live() || failed() ||
            pin.slot_ != run_->selected || declaration >= run_->continuation_count)
            return false;
        const auto retained = run_;
        auto &slot = retained->slots[pin.slot_];
        auto &record = slot.packet.continuations[declaration];
        auto &storage = retained->sidebands->buffers[pin.slot_][declaration];
        const auto &spec = retained->continuation_specs[declaration];
        if (slot.state.load(std::memory_order_acquire) != Run::SlotState::Ready ||
            !record.bytes || !record.records || storage.size() != spec.bytes ||
            record.bytes > storage.size()) return false;
        const auto index = pin.slot_;
        ++slot.pins;
        ++retained->pin_count;
        struct HeldSlot {
            std::shared_ptr<Run> run;
            std::size_t index;
            ~HeldSlot() {
                auto &slot = run->slots[index];
                --slot.pins;
                --run->pin_count;
                if (!slot.pins && (run->selected != index || run->revoked.load(std::memory_order_acquire))) {
                    slot.state.store(Run::SlotState::Free, std::memory_order_release);
                    run->wake->notify();
                }
            }
        } held{retained, index};
        animation::ReservedBlock input(std::move(storage), record.bytes), recycled;
        const bool accepted = adopt(context, record.records, std::move(input), recycled);
        if (!recycled || recycled.storage_size() != spec.bytes || recycled.capacity() != spec.bytes) {
            if (record.correlation)
                (void)retained->publication_receipts[declaration]->finish(
                    record.correlation, animation::PublicationResult::Rejected);
            retained->revoked.store(true, std::memory_order_release);
            retained->wake->notify();
            return false;
        }
        storage = std::move(recycled).release();
        if (!accepted || retained->revoked.load(std::memory_order_acquire)) {
            if (record.correlation)
                (void)retained->publication_receipts[declaration]->finish(record.correlation,
                    retained->revoked.load(std::memory_order_acquire) ?
                        animation::PublicationResult::Revoked : animation::PublicationResult::Rejected);
            retained->revoked.store(true, std::memory_order_release);
            retained->wake->notify();
            return false;
        }
        record = {};
        return true;
    }
    void WindowWorkerPool::Lease::acknowledge(std::uint64_t serial) noexcept {
        if (!run_ || !live() || failed() || !serial || run_->selected >= OutputCount ||
            serial < run_->fence_ack.load(std::memory_order_acquire) ||
            run_->slots[run_->selected].state.load(std::memory_order_acquire) != Run::SlotState::Ready ||
            run_->slots[run_->selected].serial != serial) return;
        run_->drawn_serial.store(serial, std::memory_order_release);
        run_->fence_ack.store(serial, std::memory_order_release);
        run_->wake->notify();
    }
    void WindowWorkerPool::Lease::acknowledge_scene(std::uint64_t serial) noexcept {
        if (!run_ || !live() || failed() || !serial ||
            serial > run_->drawn_serial.load(std::memory_order_acquire) ||
            serial <= run_->scene_serial.load(std::memory_order_acquire)) return;
        run_->scene_serial.store(serial, std::memory_order_release);
        run_->wake->notify();
    }
    void WindowWorkerPool::Lease::set_presentation_serials(std::uint64_t confirmed_serial,
        std::uint64_t rollback_serial, std::uint64_t retain_from_serial) noexcept {
        if (!run_) return;
        run_->confirmed_serial.store(confirmed_serial, std::memory_order_release);
        run_->rollback_serial.store(rollback_serial, std::memory_order_release);
        run_->retain_from_serial.store(retain_from_serial, std::memory_order_release);
        run_->presentation_checkpoints.store(true, std::memory_order_release);
    }
    void WindowWorkerPool::Lease::suspend_for_close() noexcept {
        if (!run_ || !run_->continuation) return;
        run_->suspended.store(true, std::memory_order_release);
        auto status = run_->status.load(std::memory_order_acquire);
        while ((status == Run::Status::Active || status == Run::Status::Complete) &&
               !run_->status.compare_exchange_weak(status, Run::Status::Paused,
                   std::memory_order_acq_rel, std::memory_order_acquire)) {}
        run_->wake->notify();
    }
    bool WindowWorkerPool::Lease::continue_close(const HyprimateWindowWorkerJobV1& job,
        std::span<const HyprimateParameterV1> parameters, std::uint64_t scene_serial,
        const HyprimateWindowWorkerObstaclesV3 *obstacles) noexcept {
        if (!run_ || !run_->continuation || !live() || failed() || !scene_serial ||
            (run_->presentation_checkpoints.load(std::memory_order_acquire) ?
                scene_serial != run_->rollback_serial.load(std::memory_order_acquire) :
                scene_serial != run_->scene_serial.load(std::memory_order_acquire)) ||
            run_->close_serial || job.serial <= run_->last_serial || job.reserved ||
            job.op != HYPRIMATE_WINDOW_WORKER_ADVANCE || job.advance_s != 0 ||
            job.observation.event != HYPRIMATE_CLOSE || parameters.size() > WindowWorkerMaxParameters ||
            (obstacles && !valid_worker_obstacles(*obstacles)))
            return false;
        run_->close_input = {job, run_->offered_advance, {}, true};
        std::copy(parameters.begin(), parameters.end(), run_->close_parameters.begin());
        run_->close_parameter_count = parameters.size();
        run_->close_obstacles = obstacles ? *obstacles : HyprimateWindowWorkerObstaclesV3{};
        run_->close_serial = run_->last_serial = job.serial;
        run_->revoke_publications();
        run_->selected = OutputCount;
        for (auto& slot : run_->slots) {
            if (slot.state.load(std::memory_order_acquire) != Run::SlotState::Ready) continue;
            run_->discard(slot, animation::PublicationResult::Revoked);
            if (!slot.pins) slot.state.store(Run::SlotState::Free, std::memory_order_release);
        }
        run_->close_pending.store(true, std::memory_order_release);
        run_->suspended.store(false, std::memory_order_release);
        run_->wake->notify();
        return true;
    }
    std::uint64_t WindowWorkerPool::Lease::sample_ready() const noexcept {
        return run_ && !run_->revoked.load(std::memory_order_acquire) ?
            run_->frontier.load(std::memory_order_acquire) : 0;
    }
    WindowWorkerPool::Offer WindowWorkerPool::Lease::offer(const HyprimateWindowWorkerJobV1& job,
        bool publish, WorkerSourceReservation source) noexcept {
        return offer_impl(std::span(&job, 1), publish, source).result;
    }

    WindowWorkerPool::BatchOffer WindowWorkerPool::Lease::offer_batch(
        std::span<const HyprimateWindowWorkerJobV1> jobs,
        WorkerSourceReservation source) noexcept {
        return offer_impl(jobs, true, source);
    }

    WindowWorkerPool::BatchOffer WindowWorkerPool::Lease::offer_impl(
        std::span<const HyprimateWindowWorkerJobV1> jobs, bool publish,
        WorkerSourceReservation source) noexcept {
        if (jobs.empty()) return {Offer::Accepted, 0};
        if (!run_ || run_->revoked.load(std::memory_order_acquire) ||
            run_->status.load(std::memory_order_acquire) != Run::Status::Active)
            return {Offer::Retired, 0};
        if (run_->close_pending.load(std::memory_order_acquire)) return {Offer::Full, 0};
        if (bool(source.token) != bool(source.declarations) ||
            (std::uint32_t{source.declarations} >> run_->continuation_count)) return {Offer::Invalid, 0};

        const auto write = run_->input_write.load(std::memory_order_relaxed);
        const auto read = run_->input_read.load(std::memory_order_acquire);
        // Snapshot the retirement credit before writing: the final available
        // input slot may overwrite the preceding consumed record.
        const auto consumed_advance = run_->inputs[(read - 1) % InputCount].advance_total;
        auto offered_advance = run_->offered_advance;
        auto last_serial = run_->last_serial;
        auto began = run_->began;
        std::size_t accepted = 0;
        auto result = Offer::Accepted;
        for (const auto& job : jobs) {
            // Only the last accepted job receives the source below, before the
            // producer publishes the prefix to the worker lane.
            if (job.reserved || !job.serial || (began && job.serial <= last_serial) ||
                (!began && job.op != HYPRIMATE_WINDOW_WORKER_BEGIN) ||
                (began && job.op != HYPRIMATE_WINDOW_WORKER_ADVANCE) ||
                !std::isfinite(job.advance_s) || job.advance_s < 0 || job.advance_s > MaxQueuedSeconds ||
                !std::isfinite(job.observation.sample_s) || job.observation.sample_s < 0 ||
                (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN && job.advance_s != 0)) {
                result = Offer::Invalid;
                break;
            }
            if (write - read + accepted >= InputCount) {
                result = Offer::Full;
                break;
            }
            const auto advance_time = charge(job.advance_s);
            if (offered_advance - consumed_advance + advance_time > MaxQueuedTime) {
                result = Offer::AdvanceLimit;
                break;
            }
            offered_advance += advance_time;
            run_->inputs[(write + accepted) % InputCount] = {job, offered_advance, {}, false};
            last_serial = job.serial;
            began = true;
            ++accepted;
        }
        if (accepted) {
            run_->inputs[(write + accepted - 1) % InputCount].source = source;
            run_->inputs[(write + accepted - 1) % InputCount].publish = publish;
            run_->offered_advance = offered_advance;
            run_->last_serial = last_serial;
            run_->began = began;
            // The lane cannot see any member until the final publication flag
            // and the whole accepted prefix have been written.
            run_->input_write.store(write + accepted, std::memory_order_release);
            run_->wake->notify();
        }
        return {result, accepted};
    }

    WindowWorkerPool::Pin WindowWorkerPool::Lease::select(std::uint64_t cutoff) noexcept {
        if (!run_ || !cutoff || run_->revoked.load(std::memory_order_acquire) || run_->pin_count >= 2) return {};
        std::size_t best = OutputCount;
        std::uint64_t sequence = 0;
        for (std::size_t i = 0; i < OutputCount; ++i) {
            const auto& slot = run_->slots[i];
            if (slot.state.load(std::memory_order_acquire) == Run::SlotState::Ready &&
                slot.sequence <= cutoff && slot.sequence > sequence &&
                (!run_->close_serial || slot.serial >= run_->close_serial)) {
                sequence = slot.sequence;
                best = i;
            }
        }
        if (best == OutputCount) return {};
        run_->selected = best;
        bool freed = false;
        for (std::size_t i = 0; i < OutputCount; ++i) {
            auto& slot = run_->slots[i];
            if (i != best && slot.state.load(std::memory_order_acquire) == Run::SlotState::Ready &&
                slot.sequence < sequence && slot.pins == 0) {
                run_->discard(slot, animation::PublicationResult::Rejected);
                slot.state.store(Run::SlotState::Free, std::memory_order_release);
                freed = true;
            }
        }
        if (freed) run_->wake->notify();
        return Pin(run_, best);
    }

    WindowWorkerPool::Pin::Pin(const std::shared_ptr<Run>& run, std::size_t slot) noexcept : run_(run), slot_(slot) {
        ++run_->slots[slot_].pins;
        ++run_->pin_count;
    }
    WindowWorkerPool::Pin::~Pin() { release(); }
    WindowWorkerPool::Pin::Pin(Pin&& other) noexcept : run_(std::move(other.run_)), slot_(other.slot_) {}
    WindowWorkerPool::Pin& WindowWorkerPool::Pin::operator=(Pin&& other) noexcept {
        if (this != &other) { release(); run_ = std::move(other.run_); slot_ = other.slot_; }
        return *this;
    }
    void WindowWorkerPool::Pin::release() noexcept {
        if (!run_) return;
        auto& slot = run_->slots[slot_];
        --slot.pins;
        --run_->pin_count;
        if (slot.pins == 0 && (run_->selected != slot_ || run_->revoked.load(std::memory_order_acquire))) {
            run_->discard(slot, run_->revoked.load(std::memory_order_acquire) ?
                animation::PublicationResult::Revoked : animation::PublicationResult::Rejected);
            slot.state.store(Run::SlotState::Free, std::memory_order_release);
            run_->wake->notify();
        }
        run_.reset();
    }
    std::uint64_t WindowWorkerPool::Pin::serial() const noexcept { return run_->slots[slot_].serial; }
    WorkerStatus WindowWorkerPool::Pin::status() const noexcept { return run_->slots[slot_].status; }
    const WorkerPacket& WindowWorkerPool::Pin::packet() const noexcept { return run_->slots[slot_].packet; }
    std::span<const std::byte> WindowWorkerPool::Pin::output(std::size_t index) const noexcept {
        const auto& slot = run_->slots[slot_];
        if (index >= slot.packet.output_count) return {};
        const auto start = index ? slot.packet.outputs[index - 1].end : 0;
        return std::span(run_->storage->payloads[slot_]).subspan(start, slot.packet.outputs[index].end - start);
    }
    std::span<const std::byte> WindowWorkerPool::Pin::handoff() const noexcept {
        const auto& packet = run_->slots[slot_].packet;
        if (run_->revoked.load(std::memory_order_acquire) ||
            run_->status.load(std::memory_order_acquire) == Run::Status::Fault) return {};
        const auto start = packet.output_count ? packet.outputs[packet.output_count - 1].end : 0;
        if (packet.handoff_end < start) return {};
        return std::span(run_->storage->payloads[slot_]).subspan(start, packet.handoff_end - start);
    }
}
