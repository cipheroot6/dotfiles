#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace hyprimate::perf {
    enum class Domain { Window, Workspace, Wallpaper };
    enum class GpuStatus { NoContext, Unsupported, Available, Disjoint };
    enum class Phase { Setup, Update, Draw, Worker, Capture };

    // Callers supply static style/operation names, never window titles or application data.
    struct Key {
        Domain domain;
        std::string_view style;
        std::string_view operation;
    };
    void gpu_status(std::uint64_t session, GpuStatus status) noexcept;

    [[nodiscard]] bool enabled() noexcept;
    [[nodiscard]] std::uint64_t generation() noexcept;
    void start();
    void stop() noexcept;
    void reset();
    [[nodiscard]] std::string report();
    enum class OutputDrop { Preempted, Unmatched, NonNormal, Context, Clock, Removed };
    void output_sample(std::uint64_t session, std::uint64_t monitor,
        std::uint64_t wall, std::uint64_t cpu, std::uint64_t finish,
        std::uint64_t start, std::uint64_t total_wall, std::uint64_t total_cpu,
        std::uint64_t initial_finish) noexcept;
    void output_drop(std::uint64_t session, OutputDrop reason) noexcept;
    void output_interval(bool active) noexcept;

    // Opt-in calling-thread intervals outside output callbacks. Nested scopes
    // collapse to their outermost interval; overlap with an output is rejected.
    class OutsideOutputScope {
      public:
        OutsideOutputScope(std::uint64_t monitor, std::string_view operation) noexcept;
        ~OutsideOutputScope();
        OutsideOutputScope(const OutsideOutputScope &) = delete;
        OutsideOutputScope &operator=(const OutsideOutputScope &) = delete;
      private:
        std::string_view m_operation;
        std::uint64_t m_monitor = 0, m_session = 0, m_wall = 0, m_cpu = 0, m_epoch = 0;
        bool m_counted = false;
    };

    class CpuScope {
      public:
        CpuScope(Key key, Phase phase) noexcept;
        ~CpuScope();
        CpuScope(const CpuScope &) = delete;
        CpuScope(CpuScope &&) = delete;
        CpuScope &operator=(CpuScope &&) = delete;
        CpuScope &operator=(const CpuScope &) = delete;
        [[nodiscard]] std::uint64_t session() const noexcept { return m_generation; }
      private:
        Key m_key;
        Phase m_phase;
        std::uint64_t m_generation = 0;
        std::uint64_t m_cpu = 0;
        std::uint64_t m_wall = 0;
    };

    // Measures the calling-thread submission work of explicitly attributed live
    // window draws. Concurrent instances of a key are combined per output frame.
    class FrameScope {
      public:
        FrameScope(Key key, std::uint64_t monitor) noexcept;
        ~FrameScope();
        FrameScope(const FrameScope &) = delete;
        FrameScope &operator=(const FrameScope &) = delete;
        [[nodiscard]] std::uint64_t token() const noexcept { return m_token; }
        [[nodiscard]] std::uint64_t session() const noexcept { return m_session; }
      private:
        std::uint64_t m_token = 0, m_session = 0, m_cpu = 0;
    };

    // The query retains this token until its asynchronous result or failure.
    void frame_gpu_begin(std::uint64_t token, std::uint64_t session) noexcept;
    void frame_gpu_finish(std::uint64_t token, std::uint64_t session,
        bool valid, std::uint64_t elapsed_ns) noexcept;

    // Called only for actual draws, not queued/discarded pass elements. Monitor IDs must
    // match frame_begin/frame_end/present. The collector deduplicates styles per frame.
    void touch(Key key, std::uint64_t monitor) noexcept;
    void frame_begin(std::uint64_t monitor, double refresh_hz) noexcept;
    void frame_end(std::uint64_t monitor) noexcept;
    void present(std::uint64_t monitor, std::uint64_t timestamp_ns, bool presented,
        double refresh_hz) noexcept;
    void remove_monitor(std::uint64_t monitor) noexcept;
    void sample_memory(std::uint64_t monitor = 0) noexcept;

    // Lower-bound resource sample for one animation, not driver VRAM residency or a
    // complete per-style heap census. Shared/borrowed resources must not be counted.
    void resource_sample(Key key, std::uint64_t cpu_bytes, std::uint64_t gpu_bytes) noexcept;
    void resource_sample(Key key, std::uint64_t cpu_bytes, std::uint64_t gpu_bytes,
        std::uint64_t session) noexcept;
    void gpu_sample(Key key, std::uint64_t session, std::uint64_t elapsed_ns) noexcept;
    void gpu_dropped(std::uint64_t session) noexcept;
    // Add deltas from a worker instance during the current profiling session.
    void worker_overload(Key key, double dropped_seconds, std::uint64_t overload_events,
        std::uint64_t stretch_timeouts, std::uint64_t clipped_poses) noexcept;
}  // namespace hyprimate::perf
