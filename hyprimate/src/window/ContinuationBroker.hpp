#pragma once

#include <memory>
#include <optional>
#include <span>

#include "ContinuationFacts.hpp"

namespace hyprimate::animation {
    // All calls are compositor-thread only. Host callbacks must not retain spans
    // returned by packet_bytes across any broker mutation.
    class ContinuationBroker {
      public:
        static constexpr std::size_t MAX_DECLARATIONS = 8, MAX_PRODUCERS = 256;
        static constexpr std::size_t MAX_AGGREGATES = 32, MAX_PACKET_RECORDS = 256;
        static constexpr std::size_t MAX_SAMPLES_PER_PRODUCER = 8;
        static constexpr std::size_t MAX_PACKET_BYTES = 64 * 1024;
        static constexpr std::size_t MAX_TICK_RECORDS = 1024, MAX_TICK_BYTES = 256 * 1024;
        static constexpr std::size_t ADAPTER_BYTES = 16 * 1024 * 1024, MAX_LANES = 64;
        ContinuationBroker();
        ~ContinuationBroker();
        ContinuationBroker(const ContinuationBroker &) = delete;
        ContinuationBroker &operator=(const ContinuationBroker &) = delete;

        // Full repair may acquire a replacement output while older debt exists,
        // but cannot collect, advance, replay or paint a continuation.
        // Abandon an uncomposed Stock admission only before any scope tick has
        // begun on it. Once a tick starts, the consumer may have mutated its
        // simulator: failed execution/presentation must retire that scope.
        bool abandon_stock_submission(const SubmissionWitness &) noexcept;
        bool acquire_submission(const SubmissionWitness &, Admission);
        bool reserve_producer(ProducerKey, std::uint8_t declaration, PublicationKind,
            const ContinuationLimits &, std::span<const RecordLane>);
        // Each declaration retains at most MAX_SAMPLES_PER_PRODUCER approved
        // samples until every destination commits or is invalidated. A full
        // queue refuses new reservations; callers must not relabel a sample.
        // nullopt: not reserved; false: reserved but busy or finished.
        std::optional<bool> producer_ready(ProducerKey, std::uint8_t declaration) const noexcept;
        // Distinguishes bounded accepted-sample exhaustion from a pending stage.
        std::optional<bool> producer_full(ProducerKey, std::uint8_t declaration) const noexcept;
        bool reserve_sample(ProducerKey, std::uint8_t declarations, OwnerRevision, ProducerSample,
            std::uint64_t token) noexcept;
        void cancel_sample(ProducerKey, std::uint64_t token) noexcept;
        // Record the native final-body receipt against the exact live reservation.
        bool prove_reserved_owner(ProducerKey, std::uint64_t token,
            const SubmissionWitness &, ScopeKey) noexcept;
        std::optional<StagedContinuation> adopt_reserved(ProducerKey, std::uint8_t declaration,
            std::uint64_t token, std::uint16_t count, ReservedBlock &&input, ReservedBlock &recycled);
        bool reserve_scope(const ScopedContinuation &, const ContinuationLimits &);
        std::optional<StagedContinuation> stage_records(ProducerKey, std::uint8_t declaration, OwnerRevision,
            ProducerSample, std::uint16_t count, std::span<const std::byte>);
        // `recycled` must be distinct and unowned. On every valid call the
        // input is consumed and recycled receives one pre-reserved block,
        // including on validation failure; acceptance still requires a receipt.
        std::optional<StagedContinuation> adopt_staged(ProducerKey, std::uint8_t declaration, OwnerRevision,
            ProducerSample, std::uint16_t count, ReservedBlock &&input, ReservedBlock &recycled);
        // Rejecting a private draw releases its reservation without publishing;
        // the revision remains consumed and cannot be replayed.
        bool discard_staged(const StagedContinuation &);
        bool revoke_staged(const StagedContinuation &);
        // Bind a claimed guest correlation to an unapproved staged packet.
        bool bind_publication_receipt(const StagedContinuation &,
            std::shared_ptr<PublicationReceipt>, std::uint64_t correlation) noexcept;
        // Rebind a private, unapproved first-close observation without moving its bytes.
        bool rebind_staged(const StagedContinuation &, ProducerSample from, ProducerSample to) noexcept;
        bool accept_owner(const OwnerDrawReceipt &);
        // Stock proof is the owner's live real animation draw in this exact
        // frame, not a native fence or an authorisation to retime a sample.
        bool accept_stock_owner(const OwnerDrawReceipt &);
        bool accept_observation(const ObservationApproval &);
        // Seal the observation input for this producer/declaration permanently.
        bool seal_observation(ProducerKey, std::uint8_t declaration) noexcept;
        [[nodiscard]] bool observation_sealed(ProducerKey, std::uint8_t declaration) const noexcept;
        // Trusted host notice for the last accepted revision and its certified
        // seed. Progress and terminal capacity is reserved independently of
        // data; Interrupted is not Completed. The broker stamps each delivered
        // scope, and blocks later packets for that partition until the notice
        // batch commits. Callers must handle backpressure without dropping it.
        // Revocation never depends on publishing a notice.
        bool publish_notice(ProducerNotice);
        // Expires unbound packets and deferred routes using the host clock.
        void expire(std::chrono::steady_clock::time_point now);
        bool seal_collection(const SubmissionWitness &);
        std::optional<ScreenTick> begin_output_tick(const ScopedContinuation &,
            const SubmissionWitness &, std::chrono::steady_clock::time_point, bool visible);
        [[nodiscard]] bool scope_needs_tick(const ScopedContinuation &, const SubmissionWitness &) const noexcept;
        [[nodiscard]] bool retained_work(const ScopedContinuation &) const noexcept;
        // The scope has committed material, nothing in flight or queued, and that material stopped
        // running: with no further input it can never produce another frame.
        [[nodiscard]] bool scope_settled(const ScopedContinuation &) const noexcept;
        std::optional<ContinuationPacket> packet(const ScreenTick &, std::size_t) const;
        std::span<const std::byte> packet_bytes(const ScreenTick &, std::size_t) const;
        // One synchronous, read-only loan after metadata lookups. Neither the
        // reader nor any code it calls may call the broker or host until it returns.
        bool with_packet_bytes(const ScreenTick &, ContinuationPacketReader, void *) const noexcept;
        std::optional<ProducerNotice> notice(const ScreenTick &, std::size_t) const;
        // Called after the native paint fence authorizes the exact scene write,
        // before drawing so a partial failure still leaves cleanup debt.
        bool note_screen_paint(const ScopedContinuation &, ScreenRevision, const SubmissionWitness &) noexcept;
        bool stage_screen(const ScreenTick &, const ScreenMaterial &);
        bool account_placement(const ScreenTick &, const SubmissionWitness &,
            std::uint64_t placement, PlacementResult);
        bool accept_screen_draw(const ScreenTick &, const SubmissionWitness &);
        // A mutated consumer that cannot be rolled back must be retired.
        bool reject_screen(const ScreenTick &, const SubmissionWitness &);
        std::optional<CommittedScreen> replay(const ScopedContinuation &,
            const SubmissionWitness &) const;
        // Fence results certify native submission; stock results carry only
        // ordinary-render execution and presentation evidence.
        bool composed(const CompositionReceipt &);
        bool commit_queued(const SubmissionWitness &, std::uint64_t commit_id);
        bool commit_result(const CommitReceipt &);
        // An exact native terminal failure before a queued ID exists.
        // This retires pending work, never substitutes a synchronous receipt.
        bool cancel_unassociated(const SubmissionWitness &);
        // Available only for the scope actually promoted by the exact accepted
        // result, until the next acquisition. This is not authority to replay.
        [[nodiscard]] std::optional<ScreenRevision> committed_revision(
            const ScopedContinuation &, const CommitReceipt &) const;
        bool acknowledge_native_cleanup(const NativeCleanupReceipt &);
        [[nodiscard]] std::optional<EraseDebt> erase_debt(OutputEpoch) const;
        [[nodiscard]] bool needs_frame(OutputEpoch) const;
        // Retires an expired/faulted scope after its consumer releases it.
        // Damage debt survives this call; no native target is released here.
        void retire_scope(const ScopedContinuation &);
        void revoke_producer(ProducerKey);
        // Revokes the exact admission without abandoning the physical output.
        // A later exclusion epoch can reopen only after its required repair.
        bool revoke_exclusion(const SubmissionWitness &);
        // Trusted native owner teardown, followed by its exact committed repair.
        bool begin_owner_detach(const SubmissionWitness &, std::uint64_t cleanup_serial);
        bool finish_owner_detach(const SubmissionWitness &repair, std::uint64_t cleanup_serial);
        void revoke_output(OutputEpoch);
        // Only after the host permanently destroys the monotonic logical
        // monitor identity and completes/transfers its cleanup.
        bool forget_monitor(std::uint64_t monitor);
        void retire_generation(std::uint64_t);
        void shutdown();
      private:
        bool accept_owner_receipt(const OwnerDrawReceipt &, bool stock);
        struct Impl;
        std::unique_ptr<Impl> m;
    };
} // namespace hyprimate::animation
