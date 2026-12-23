#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

#include "window/ContinuationFacts.hpp"
#include "window/WindowAnimationFacts.hpp"
#include "window/WindowAnimationPort.hpp"

namespace hyprimate::shader {
    class WindowProgram;
    struct ContinuationDeclaration;
    struct ContinuationReservation {
        animation::ProducerKey producer;
        animation::OwnerRevision revision;
        std::uint8_t declarations = 0;
    };
    struct WorkerSampleReservation {
        std::uint64_t token = 0;
        std::uint8_t declarations = 0;
    };
    struct WorkerSampleClaim {
        ContinuationReservation reservation;
        animation::ProducerSample sample;
        animation::WindowId window = 0;
        float progress = 0;
        std::uint64_t event_seed = 0;
    };
    // Trusted compositor-side bridge only. None of these values are guest ABI.
    // All calls are synchronous on the compositor thread. A host must reject an
    // unknown or stale witness rather than reconstructing native identity.
    struct ContinuationRect {
        std::int32_t x = 0, y = 0;
        std::uint32_t width = 0, height = 0;
    };
    // Pixel coordinates are output-local; UVs refer only to this owned layer.
    // The host validates and binds these values to the lease at acquisition.
    struct ContinuationGeometry {
        ContinuationRect destination, clip;
        float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    };
    struct ContinuationOutputFacts {
        Box logical;
        double scale = 0;
        std::uint32_t regular_scope = 0, special_scope = 0;
        std::uint64_t stream_seed = 0; // Stable for this generation/output/scope partition.
    };
    enum class ContinuationLayerState : std::uint8_t { Candidate, Committed };
    struct ContinuationLayer {
        std::uint64_t lease = 0, generation = 0, context_owner = 0;
        std::uint32_t width = 0, height = 0;
        animation::ScreenRevision revision;
        std::uint64_t placement = 0;
        ContinuationGeometry geometry;
        ContinuationLayerState state = ContinuationLayerState::Candidate;
    };
    // Names are private to this synchronous callback and are not identity.
    struct ContinuationTarget {
        std::uint32_t framebuffer = 0, texture = 0, width = 0, height = 0;
    };
    using ContinuationRender = bool (*)(void *, const ContinuationTarget &) noexcept;
    using ContinuationBufferUpdate = bool (*)(void *) noexcept;
    enum class PostWallpaperFormat : std::uint8_t { RGBA8, RGBA16F };
    enum class PostWallpaperOrientation : std::uint8_t { TopFirst, BottomFirst };
    struct PostWallpaperRequest {
        Box logical_crop;
        std::uint8_t max_bilinear_taps = 0;
    };
    struct PostWallpaperEvidence {
        animation::SubmissionWitness witness;
        std::uint64_t source_framebuffer = 0, source_color = 0, context_owner = 0, egl_owner = 0;
        std::uint64_t roots_epoch = 0, fadeouts_epoch = 0, damage_serial = 0;
        std::uint64_t source_privacy_epoch = 0, destination_privacy_epoch = 0;
        ContinuationRect crop, bilinear_valid;
        std::array<double, 6> logical_to_uv{};
        double scale = 0;
        std::uint32_t width = 0, height = 0;
        std::uint8_t transform = 0, max_bilinear_taps = 0;
        PostWallpaperFormat format{};
        PostWallpaperOrientation orientation{};
        bool source_public = false, destination_public = false, roots_complete = false;
    };
    // Borrowed GLES name and evidence exist only during the callback. The
    // texture is never guest-visible or retained/exported by the consumer.
    struct PostWallpaperView {
        PostWallpaperEvidence evidence;
        std::uint32_t texture = 0;
    };
    using PostWallpaperRender = bool (*)(void *, const PostWallpaperView &) noexcept;
    // Original source is authorized separately from a composed wallpaper checkpoint.
    struct OriginalWallpaperRequest { Box logical_crop; std::uint8_t max_bilinear_taps = 0; };
    struct OriginalWallpaperEvidence {
        animation::SubmissionWitness witness;
        std::uint64_t texture_identity = 0, owner_identity = 0, content_revision = 0;
        std::uint64_t context_owner = 0, egl_owner = 0, egl_display_owner = 0, privacy_epoch = 0;
        std::array<float, 4> uv{};
        std::uint32_t width = 0, height = 0;
        bool source_public = false;
    };
    struct OriginalWallpaperView { OriginalWallpaperEvidence evidence; std::uint32_t texture = 0; };
    using OriginalWallpaperRender = bool (*)(void *, const OriginalWallpaperView &) noexcept;

    enum class ContinuationPlanStage : std::uint8_t { PostWallpaper, PostWindows };

    class ContinuationCallbacks {
      public:
        virtual ~ContinuationCallbacks() = default;
        virtual bool supports(const ContinuationDeclaration &) const noexcept = 0;
        virtual void on_acquired(const animation::SubmissionWitness &, animation::Admission) noexcept = 0;
        // Invoked only at the named native stage, with the acquired submission.
        virtual void on_plan(const animation::SubmissionWitness &, ContinuationPlanStage) noexcept {}
        // Resolve the previously approved owner association; ambiguity denies paint.
        virtual void on_body(const animation::SubmissionWitness &, animation::WindowId) noexcept = 0;
        virtual void on_draw(const animation::SubmissionWitness &, std::uint64_t placement_token,
            std::span<const Box> damage) noexcept = 0;
        virtual void on_composed(const animation::CompositionReceipt &) noexcept = 0;
        virtual void on_queued(const animation::SubmissionWitness &, std::uint64_t commit_id) noexcept = 0;
        virtual void on_revoked(const animation::SubmissionWitness &) noexcept = 0;
        // Revoke only this exact scope; retirement is synchronous, with destruction
        // deferred until any reentrant callback using it has returned.
        virtual void on_scope_revoked(const animation::ScopedContinuation &) noexcept = 0;
        virtual void on_result(const animation::CommitReceipt &) noexcept = 0;
        // After every element of the frame ran, before the submission is sealed.
        virtual void on_end(const animation::SubmissionWitness &) noexcept {}
    };

    class ContinuationHost {
      public:
        virtual ~ContinuationHost() = default;
        // The host pins a validated prepared generation; a caller-supplied
        // declaration or diagnostic flag never conveys authority.
        // A present reservation with zero declarations indicates backpressure:
        // the owner can run with no publication authority for this frame.
        virtual std::optional<ContinuationReservation> prepare_advance(animation::Handle,
            const std::shared_ptr<WindowProgram> &, animation::PublicationKind, std::uint64_t event_epoch) noexcept = 0;
        virtual WorkerSampleReservation reserve_worker_sample(animation::Handle,
            const std::shared_ptr<WindowProgram> &, animation::PublicationKind, animation::ProducerSample,
            animation::WindowId, float, std::uint64_t, std::uint64_t event_epoch) noexcept { return {}; }
        virtual std::optional<WorkerSampleClaim> take_worker_sample(animation::Handle, std::uint64_t,
            animation::ProducerSample) noexcept { return std::nullopt; }
        virtual void cancel_worker_sample(animation::Handle, std::uint64_t) noexcept {}
        // Resolve the immutable prepared generation and declaration locally.
        // Diagnostic-only or unknown declarations never reach the broker.
        virtual bool reserve_producer(animation::Handle, animation::ProducerKey, std::uint8_t) noexcept = 0;
        virtual bool reserve_scope(const animation::ScopedContinuation &) noexcept = 0;
        // Copies bytes before returning; never retains the span or a guest pointer.
        virtual std::optional<animation::StagedContinuation> stage_records(animation::Handle,
            animation::ProducerKey, std::uint8_t, animation::OwnerRevision, animation::ProducerSample,
            std::uint16_t count, std::span<const std::byte>, animation::WindowId, float progress) noexcept = 0;
        // Consumes input even on rejection and returns the pre-sized reusable
        // allocation in recycled. A block is storage, never publication authority.
        virtual std::optional<animation::StagedContinuation> adopt_staged(animation::Handle,
            animation::ProducerKey, std::uint8_t, animation::OwnerRevision, animation::ProducerSample,
            std::uint16_t count, animation::ReservedBlock &&input, animation::ReservedBlock &recycled,
            animation::WindowId, float progress, std::uint64_t token = 0) noexcept = 0;
        virtual bool discard_staged(const animation::StagedContinuation &) noexcept = 0;
        virtual bool bind_publication_receipt(const animation::StagedContinuation &,
            std::shared_ptr<animation::PublicationReceipt>, std::uint64_t) noexcept { return false; }
        virtual bool publish_notice(const animation::ProducerNotice &) noexcept = 0;
        virtual bool seal_collection(const animation::SubmissionWitness &) noexcept = 0;
        virtual std::optional<animation::ScreenTick> begin_output_tick(const animation::ScopedContinuation &,
            const animation::SubmissionWitness &, animation::Clock::time_point, bool visible) noexcept = 0;
        // Tokens are host-issued, continuation-local and stable across mapped
        // and retained acquisitions. Ambiguous or revoked associations deny.
        virtual std::optional<std::uint64_t> resolve_producer_token(const animation::ScopedContinuation &,
            animation::ProducerKey) const noexcept = 0;
        virtual std::optional<std::size_t> resolve_body_tokens(const animation::SubmissionWitness &,
            animation::WindowId, std::span<std::uint64_t> tokens) const noexcept = 0;
        virtual std::optional<ContinuationOutputFacts> output_facts(const animation::ScopedContinuation &,
            const animation::SubmissionWitness &) const noexcept = 0;
        virtual std::optional<animation::ContinuationPacket> packet(
            const animation::ScreenTick &, std::size_t index) const noexcept = 0;
        // Packet bytes are borrowed only inside this callback; no host mutation is permitted.
        virtual bool with_packet_bytes(const animation::ScreenTick &,
            animation::ContinuationPacketReader, void *) const noexcept = 0;
        virtual std::optional<animation::ProducerNotice> notice(
            const animation::ScreenTick &, std::size_t index) const noexcept = 0;
        virtual bool stage_screen(const animation::ScreenTick &, const animation::ScreenMaterial &) noexcept = 0;
        virtual bool account_placement(const animation::ScreenTick &, const animation::SubmissionWitness &,
            std::uint64_t placement, animation::PlacementResult) noexcept = 0;
        virtual bool accept_screen_draw(const animation::ScreenTick &,
            const animation::SubmissionWitness &) noexcept = 0;
        // Rejecting a mutated candidate retires the simulator; it cannot be replayed.
        virtual bool reject_screen(const animation::ScreenTick &,
            const animation::SubmissionWitness &) noexcept = 0;
        virtual std::optional<animation::CommittedScreen> replay(const animation::ScopedContinuation &,
            const animation::SubmissionWitness &) const noexcept = 0;
        virtual void retire_scope(const animation::ScopedContinuation &) noexcept = 0;
        // Separate sampled profile, never a relaxation of source-free rendering.
        // The host revalidates every witness/privacy/crop/tap fact synchronously.
        virtual bool with_post_wallpaper(const animation::SubmissionWitness &, const PostWallpaperRequest &,
            PostWallpaperRender, void *) noexcept = 0;
        // A source-specific borrow; evidence is not a post-wallpaper composite proof.
        virtual bool with_original_wallpaper(const animation::SubmissionWitness &, const OriginalWallpaperRequest &,
            OriginalWallpaperRender, void *) noexcept { return false; }
        // Re-resolves source identity and authorization on every candidate/replay use.
        virtual bool validate_original_wallpaper(const animation::SubmissionWitness &, const OriginalWallpaperRequest &,
            const OriginalWallpaperEvidence &) noexcept { return false; }
        // True only permits retaining simulation while suppressing the stale raster; it never
        // authorizes painting or reusing its sampled pixels.
        virtual bool original_wallpaper_identity_still_authorized(const animation::SubmissionWitness &,
            const OriginalWallpaperRequest &, const OriginalWallpaperEvidence &) noexcept { return false; }
        // Planning only. BODY paints synchronously; it must never queue.
        virtual bool queue(const animation::SubmissionWitness &, ContinuationPlanStage, std::uint64_t placement_token) noexcept = 0;
        // Host issues and owns the generation/context-bound private target.
        virtual std::optional<ContinuationLayer> acquire_layer(const animation::SubmissionWitness &,
            const animation::ScopedContinuation &, animation::ScreenRevision, std::uint64_t placement,
            std::uint32_t width, std::uint32_t height, const ContinuationGeometry &) noexcept = 0;
        // Synchronous, target-free update on an explicitly authorized host route.
        virtual bool supports_buffer_update() const noexcept { return false; }
        virtual bool with_buffer_update(const animation::SubmissionWitness &, const animation::ScreenTick &,
            ContinuationBufferUpdate, void *) noexcept { return false; }
        virtual bool with_layer_target(const animation::SubmissionWitness &, const ContinuationLayer &,
            ContinuationRender, void *) noexcept = 0;
        // Trusted consumer only: initialization has completed before this synchronous callback.
        virtual bool with_initialized_layer_target(const animation::SubmissionWitness &w, const ContinuationLayer &layer,
            ContinuationRender render, void *data) noexcept { return with_layer_target(w, layer, render, data); }
        virtual bool promote_layer(const animation::SubmissionWitness &, const ContinuationLayer &) noexcept = 0;
        virtual void release_layer(const ContinuationLayer &) noexcept = 0;
        // The layer is borrowed only for this call; the host validates the witness,
        // context, target and damage and performs the compositor-owned composite.
        virtual bool begin_paint(const animation::SubmissionWitness &, std::uint64_t placement_token,
            const ContinuationLayer &) noexcept = 0;
        virtual bool accept_body(const animation::SubmissionWitness &, animation::WindowId) noexcept = 0;
    };
} // namespace hyprimate::shader
