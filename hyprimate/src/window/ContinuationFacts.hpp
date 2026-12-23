#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "shared/Core.hpp"

namespace hyprimate::animation {
    // Epochs and resource identities are issued by host owners; zero is unknown.
    // None is an address, GL name, or a value read from a guest packet.
    struct OutputEpoch {
        std::uint64_t monitor = 0, incarnation = 0;
        bool operator==(const OutputEpoch &) const = default;
    };
    struct ProducerKey {
        std::uint64_t incarnation = 0, prepared_generation = 0;
        std::uint32_t handle_index = 0, handle_generation = 0;
        bool operator==(const ProducerKey &) const = default;
    };
    struct ContinuationKey {
        std::uint64_t prepared_generation = 0;
        std::uint8_t declaration = 0;
        OutputEpoch output;
        bool operator==(const ContinuationKey &) const = default;
    };
    enum class ScopeKind : std::uint8_t { Regular, Special, Pinned };
    struct ScopeKey {
        ScopeKind kind = ScopeKind::Regular;
        std::uint64_t workspace = 0; // Workspace incarnation; zero only for Pinned.
        bool operator==(const ScopeKey &) const = default;
    };
    struct ScopedContinuation {
        ContinuationKey key;
        ScopeKey scope;
        bool operator==(const ScopedContinuation &) const = default;
    };
    struct OwnerRevision {
        std::uint64_t value = 0;
        bool operator==(const OwnerRevision &) const = default;
    };
    struct ScreenRevision {
        std::uint64_t value = 0;
        bool operator==(const ScreenRevision &) const = default;
    };
    struct EraseRevision {
        std::uint64_t value = 0;
        bool operator==(const EraseRevision &) const = default;
    };
    enum class ContinuationEvidence : std::uint8_t { Fence, Stock };
    struct SubmissionWitness {
        OutputEpoch output;
        std::uint64_t serial = 0, model_frame = 0, exclusion_epoch = 0;
        std::uint64_t physical_output = 0, swapchain = 0, buffer = 0, renderbuffer = 0;
        std::uint64_t regular_workspace = 0, special_workspace = 0;
        std::uint64_t scene_resources = 0, context = 0, backend = 0, egl_owner = 0;
        std::uint64_t primary_pass = 0, main_fb = 0, main_color = 0, out_fb = 0;
        double logical_x = 0, logical_y = 0, logical_width = 0, logical_height = 0, scale = 0;
        std::uint32_t width = 0, height = 0;
        std::uint8_t transform = 0;
        std::chrono::steady_clock::time_point time{};
        // Stock tokens are host-issued and never substitute for native identities.
        ContinuationEvidence evidence = ContinuationEvidence::Fence;
        std::uint64_t stock_token = 0;
        bool operator==(const SubmissionWitness &) const = default;
    };
    // A current-output observation must be wholly contained and must not
    // overlap any other output, including mirrored or overlapping layouts.
    inline bool current_output_footprint(const Box &box, const SubmissionWitness &w,
        std::span<const std::uint64_t> overlaps) noexcept {
        return is_usable(box) && std::isfinite(box.x) && std::isfinite(box.y) &&
            std::isfinite(box.x + box.w) && std::isfinite(box.y + box.h) &&
            std::isfinite(w.logical_x) && std::isfinite(w.logical_y) &&
            std::isfinite(w.logical_width) && std::isfinite(w.logical_height) &&
            w.logical_width > 0 && w.logical_height > 0 &&
            std::isfinite(w.logical_x + w.logical_width) && std::isfinite(w.logical_y + w.logical_height) &&
            box.x >= w.logical_x && box.y >= w.logical_y &&
            box.x + box.w <= w.logical_x + w.logical_width &&
            box.y + box.h <= w.logical_y + w.logical_height &&
            overlaps.size() == 1 && overlaps.front() == w.output.monitor;
    }
    // Fence receipts certify native composition and exclusion. Stock receipts
    // certify ordinary-render execution/presentation only, not exclusion or
    // native commit identity; they must never be promoted to fence evidence.
    struct CompositionReceipt {
        SubmissionWitness witness;
        // Zero is a synchronous result; nullopt awaits an exact native queue ID.
        std::optional<std::uint64_t> commit_id;
        EraseRevision clean_erase{}; // Full clean scene and final/backing repair, or zero.
        ContinuationEvidence evidence = ContinuationEvidence::Fence;
    };
    struct CommitReceipt {
        SubmissionWitness witness;
        std::uint64_t commit_id = 0;
        bool success = false;
        ContinuationEvidence evidence = ContinuationEvidence::Fence;
    };
    struct Admission {
        bool collect = false, full_repair = false, fence_available = false, stock_available = false;
    };
    enum class NativeCleanupKind : std::uint8_t { Transferred, Completed };
    // A native-owned receipt covers the old debt and the exact clean/repair
    // submission. Transferred means native cleanup survives plugin removal.
    struct NativeCleanupReceipt {
        OutputEpoch old_output;
        EraseRevision erase;
        SubmissionWitness repair_witness;
        std::uint64_t cleanup_serial = 0;
        NativeCleanupKind kind = NativeCleanupKind::Completed;
    };
    enum class PublicationKind : std::uint8_t { AcceptedOwnerDraw, ApprovedPrepaintObservation };
    enum class PublicationResult : std::uint32_t { Pending, Accepted, Rejected, Expired, Revoked };
    struct PublicationSnapshot {
        std::uint64_t id = 0;
        PublicationResult result = PublicationResult::Pending;
    };
    // One receipt per producer declaration, shared across worker and compositor.
    // V4 retains up to eight outstanding correlations until explicitly acknowledged.
    class PublicationReceipt {
      public:
        bool begin(std::uint64_t id) noexcept {
            std::lock_guard lock(m_mutex);
            if (!id || id <= m_last_id || m_pending) return false;
            m_last_id = m_pending = id;
            return true;
        }
        bool begin_fifo(std::uint64_t id) noexcept {
            std::lock_guard lock(m_mutex);
            if (!id || id <= m_last_id || m_pending || m_count == m_fifo.size()) return false;
            m_last_id = id;
            m_fifo[(m_head + m_count++) % m_fifo.size()] = {id, PublicationResult::Pending};
            return true;
        }
        bool finish(std::uint64_t id, PublicationResult result) noexcept {
            std::lock_guard lock(m_mutex);
            if (!id || result == PublicationResult::Pending) return false;
            for (std::size_t i = 0; i < m_count; ++i) {
                auto &entry = m_fifo[(m_head + i) % m_fifo.size()];
                if (entry.id == id) {
                    if (entry.result != PublicationResult::Pending) return false;
                    entry.result = result;
                    return true;
                }
            }
            if (id != m_pending) return false;
            m_terminal = {id, result};
            m_pending = 0;
            return true;
        }
        void revoke_pending() noexcept {
            std::lock_guard lock(m_mutex);
            for (std::size_t i = 0; i < m_count; ++i) {
                auto &entry = m_fifo[(m_head + i) % m_fifo.size()];
                if (entry.result == PublicationResult::Pending) entry.result = PublicationResult::Revoked;
            }
            if (m_pending) {
                m_terminal = {m_pending, PublicationResult::Revoked};
                m_pending = 0;
            }
        }
        bool ready() const noexcept {
            std::lock_guard lock(m_mutex);
            return m_pending == 0 && m_count < m_fifo.size();
        }
        PublicationSnapshot snapshot() const noexcept {
            std::lock_guard lock(m_mutex);
            return m_terminal;
        }
        PublicationSnapshot fifo_snapshot() const noexcept {
            std::lock_guard lock(m_mutex);
            if (!m_count || m_fifo[m_head].result == PublicationResult::Pending) return {};
            return m_fifo[m_head];
        }
        bool acknowledge(std::uint64_t id) noexcept {
            std::lock_guard lock(m_mutex);
            if (!id || !m_count || m_fifo[m_head].id != id ||
                m_fifo[m_head].result == PublicationResult::Pending) return false;
            m_fifo[m_head] = {};
            m_head = (m_head + 1) % m_fifo.size();
            --m_count;
            return true;
        }
      private:
        mutable std::mutex m_mutex;
        std::uint64_t m_last_id = 0, m_pending = 0;
        PublicationSnapshot m_terminal{};
        std::array<PublicationSnapshot, 8> m_fifo{};
        std::size_t m_head = 0, m_count = 0;
    };
    // An exclusive, host-owned, pre-sized packet allocation. This is a
    // resource transfer, not publication authority or a borrowed guest span.
    class ReservedBlock {
      public:
        ReservedBlock() = default;
        ReservedBlock(std::vector<std::byte> &&storage, std::size_t used) noexcept
            : m_storage(std::move(storage)), m_used(used) {}
        ReservedBlock(const ReservedBlock &) = delete;
        ReservedBlock &operator=(const ReservedBlock &) = delete;
        ReservedBlock(ReservedBlock &&other) noexcept
            : m_storage(std::move(other.m_storage)), m_used(std::exchange(other.m_used, 0)) {}
        ReservedBlock &operator=(ReservedBlock &&other) noexcept {
            if (this != &other) {
                m_storage = std::move(other.m_storage);
                m_used = std::exchange(other.m_used, 0);
            }
            return *this;
        }
        [[nodiscard]] explicit operator bool() const noexcept { return m_storage.capacity() != 0; }
        [[nodiscard]] std::size_t capacity() const noexcept { return m_storage.capacity(); }
        [[nodiscard]] std::size_t storage_size() const noexcept { return m_storage.size(); }
        [[nodiscard]] std::size_t used() const noexcept { return m_used; }
        [[nodiscard]] std::span<const std::byte> bytes() const noexcept {
            return m_used <= m_storage.size() ? std::span<const std::byte>{m_storage.data(), m_used} :
                std::span<const std::byte>{};
        }
        [[nodiscard]] std::vector<std::byte> release() && noexcept {
            m_used = 0;
            return std::move(m_storage);
        }
      private:
        friend class ContinuationBroker;
        std::vector<std::byte> m_storage;
        std::size_t m_used = 0;
    };
    struct StagedContinuation {
        ProducerKey producer;
        std::uint8_t declaration = 0;
        OwnerRevision revision;
        PublicationKind kind = PublicationKind::AcceptedOwnerDraw;
        bool operator==(const StagedContinuation &) const = default;
    };
    struct ProducerSample {
        std::uint64_t model_frame = 0;
        // A retained first pose is staged before its next output frame exists.
        // Only the verified fadeout may bind it to that later frame.
        std::uint64_t first_close_fadeout = 0;
    };
    enum class OwnerDrawProof : std::uint8_t { FinalMappedBody, FinalRetainedComposite, StockLiveDraw };
    struct OwnerDrawReceipt {
        StagedContinuation staged;
        SubmissionWitness witness;
        ScopeKey scope;
        OwnerDrawProof proof{};
        float progress = 0;
        // Host-observed seed, never derived from staged guest bytes. The flag
        // distinguishes unknown from a certified seed whose value is zero.
        std::uint64_t event_seed = 0;
        bool event_seed_certified = false;
    };
    struct ObservationRoute {
        OutputEpoch output;
        std::uint64_t exclusion_epoch = 0;
        // A positive host liveness/overlap/scope check, not supplied by the guest.
        ScopeKey scope;
        std::chrono::steady_clock::time_point expires{};
    };
    struct ObservationApproval {
        StagedContinuation staged;
        SubmissionWitness witness;
        ScopeKey scope;
        std::span<const ObservationRoute> routes;
        float progress = 0;
        // Same host certification as OwnerDrawReceipt; zero is a valid seed.
        std::uint64_t event_seed = 0;
        bool event_seed_certified = false;
    };
    enum class ProducerNoticeKind : std::uint8_t { Progress, Completed, Interrupted, OwnerDetached };
    struct ProducerNotice {
        ProducerKey producer;
        std::uint8_t declaration = 0;
        OwnerRevision revision;
        ProducerNoticeKind kind = ProducerNoticeKind::Progress;
        float progress = 0;
        std::uint64_t event_seed = 0;
        // Stamped by the broker on delivery, not taken from the publisher.
        ScopeKey scope;
    };
    enum class RecordLaneKind : std::uint8_t { F32, I32, U32, Zero };
    struct RecordLane {
        std::uint16_t offset = 0;
        RecordLaneKind kind = RecordLaneKind::Zero;
        // Integer lanes can optionally constrain host-validated enum/range values.
        std::int64_t minimum = 0, maximum = 0;
        bool constrained = false;
        bool operator==(const RecordLane &) const = default;
    };
    struct ContinuationLimits {
        std::uint16_t stride = 0, packet_records = 0, tick_records = 0;
        std::uint32_t packet_bytes = 0, tick_bytes = 0;
        std::uint64_t placements = 0;
        bool operator==(const ContinuationLimits &) const = default;
    };
    struct ScreenTick {
        ScopedContinuation continuation;
        ScreenRevision revision;
        std::uint64_t submission = 0;
        std::chrono::steady_clock::time_point time;
        double elapsed = 0;
        std::size_t packets = 0, notices = 0;
        bool visible = false;
    };
    struct ContinuationPacket {
        ProducerKey producer;
        OwnerRevision revision;
        float progress = 0;
        std::uint16_t records = 0;
        std::size_t bytes = 0;
    };
    using ContinuationPacketBytes = std::span<const std::byte>;
    using ContinuationPacketReader = bool (*)(void *, std::span<const ContinuationPacketBytes>) noexcept;
    struct ScreenMaterial {
        std::uint64_t placements = 0; // Bounded host-declared placement bits, not native handles.
        Box footprint{};              // Clipped by the broker to the physical output.
        bool running = false;
    };
    enum class PlacementResult : std::uint8_t { Composited, Skipped };
    struct CommittedScreen {
        ScreenRevision revision;
        std::chrono::steady_clock::time_point time;
        ScreenMaterial material;
        ContinuationEvidence evidence = ContinuationEvidence::Fence;
    };
    struct EraseDebt {
        OutputEpoch output;
        EraseRevision revision;
        Box footprint; // Conservative bounding union; repair still requires full damage.
    };
} // namespace hyprimate::animation
