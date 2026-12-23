// Screen-layer authoring SDK (header-only C++, freestanding-friendly).
//
// A screen layer is state that outlives the window that produced it: wakes, deposits, afterimages.
// The window-side guest emits typed records; a screen-side guest simulates them independently on
// the monitor's clock and returns bounded draws. This header hides the wire protocol on both
// sides (receipt queue, availability policy, producer tokens, notice ordering, placement,
// footprint, vertex prefix upload), so an author writes only the effect:
//
//   window side  Emitter<Record, MaxPerTick>   poll() / ready() / add() / flush()
//   screen side  Layer<Policy>                 policy supplies create / advance / done / present
//
// The host owns placement, clipping, lifetime and retirement. See docs/screen-layers.md.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

#include "hyprimate_continuation_v1.h"
#if defined(__wasm32__)
#include "hyprimate_wasm_v1.h"
#endif

namespace hyprimate::screen {

// The wire imports exist in a guest. A native test host that declares and defines them itself
// defines HYPRIMATE_SCREEN_LAYER_IMPORTS_DECLARED to compile the window-side Emitter.
#if defined(__wasm32__) || defined(HYPRIMATE_SCREEN_LAYER_IMPORTS_DECLARED)
// ---------------------------------------------------------------------------------------------
// Window side
// ---------------------------------------------------------------------------------------------

// Stages records for one screen layer (declaration index `Declaration`) from a Project pass.
//
// Emission is optional decoration of the body animation: when the host cannot take a sample this
// tick the records are dropped, never queued for a later tick or published under another owner,
// and the body keeps rendering. Only a protocol fault is an error.
template <typename Record, std::size_t MaxPerTick, std::uint32_t Declaration = 0>
class Emitter {
    static_assert(std::is_trivially_copyable_v<Record>);
    static_assert(MaxPerTick > 0);

  public:
    // First call of every Project tick: retires terminal receipts in order. False is a protocol fault.
    bool poll() {
        for (;;) {
            HyprimateContinuationPublicationV2 receipt{};
            if (hyprimate_continuation_publication_result_v4(Declaration, &receipt) || receipt.reserved) return false;
            if (!receipt.id) return receipt.result == HYPRIMATE_CONTINUATION_PUBLICATION_PENDING;
            if (!pending_count_ || receipt.id != pending_[pending_head_] ||
                receipt.result < HYPRIMATE_CONTINUATION_PUBLICATION_ACCEPTED ||
                receipt.result > HYPRIMATE_CONTINUATION_PUBLICATION_REVOKED ||
                hyprimate_continuation_acknowledge_v4(Declaration, &receipt.id)) return false;
            pending_head_ = (pending_head_ + 1) % pending_.size();
            --pending_count_;
        }
    }
    // True once this tick's records were staged; a repeated Project of the same tick has nothing to do.
    bool staged(std::uint64_t tick) const { return tick == last_tick_; }
    // True when the host can take a sample for this tick. `blocked` is the author's own extra
    // condition (for example a workspace in motion); false means drop this tick's records.
    bool ready(bool blocked = false) const {
        return !blocked && pending_count_ != pending_.size() && hyprimate_continuation_can_stage(Declaration);
    }
    // Global logical coordinates of the capture centre, for records stored in global coordinates.
    bool capture_centre(double &x, double &y) const {
        HyprimateContinuationObserveGeometryV1 geometry{};
        if (hyprimate_continuation_observe_geometry(&geometry)) return false;
        x = geometry.capture[0] + geometry.capture[2] * .5;
        y = geometry.capture[1] + geometry.capture[3] * .5;
        return std::isfinite(x) && std::isfinite(y);
    }
    // Appends one zeroed record, or null when the tick is full.
    Record *add() {
        if (count_ == MaxPerTick) return nullptr;
        batch_.records[count_] = {};
        return &batch_.records[count_++];
    }
    std::size_t count() const { return count_; }
    // Discards the records added this tick.
    void drop() { count_ = 0; }
    // Stages the added records as one batch and clears them. False is a protocol fault.
    bool flush(std::uint64_t tick) {
        if (!count_) return true;
        if (!next_id_ || pending_count_ == pending_.size()) return false;
        batch_.header.id = next_id_++;
        batch_.header.source_token = 0;
        last_tick_ = tick;
        const auto n = count_;
        count_ = 0;
        if (hyprimate_continuation_stage_records_v4(Declaration, &batch_.header, static_cast<std::uint32_t>(n)))
            return false;
        pending_[(pending_head_ + pending_count_++) % pending_.size()] = batch_.header.id;
        return true;
    }

  private:
    struct Batch {
        HyprimateContinuationBatchV3 header{};
        std::array<Record, MaxPerTick> records{};
    };
    static_assert(offsetof(Batch, records) == sizeof(HyprimateContinuationBatchV3),
        "records must immediately follow the batch header");
    Batch batch_{};
    std::size_t count_ = 0;
    std::uint64_t next_id_ = 1, last_tick_ = 0;
    std::array<std::uint64_t, HYPRIMATE_CONTINUATION_MAX_OUTSTANDING> pending_{};
    std::size_t pending_head_ = 0, pending_count_ = 0;
};

#endif

// ---------------------------------------------------------------------------------------------
// Screen side
// ---------------------------------------------------------------------------------------------

// Frame result with room for `MaxDraws` draws; the header and draws are contiguous as the wire needs.
template <std::size_t MaxDraws>
struct Frame {
    HyprimateContinuationFrameResultV1 header{};
    std::array<HyprimateContinuationDrawV1, MaxDraws> draws{};
    static_assert(sizeof(HyprimateContinuationFrameResultV1) % alignof(HyprimateContinuationDrawV1) == 0);

    // Union of two positive rectangles {x, y, w, h}; empty rectangles are ignored.
    static void include(float (&a)[4], const float (&b)[4]) {
        if (!(b[2] > 0 && b[3] > 0)) return;
        if (!(a[2] > 0 && a[3] > 0)) { for (int i = 0; i < 4; ++i) a[i] = b[i]; return; }
        const float x = a[0] < b[0] ? a[0] : b[0], y = a[1] < b[1] ? a[1] : b[1];
        const float r = a[0] + a[2] > b[0] + b[2] ? a[0] + a[2] : b[0] + b[2];
        const float t = a[1] + a[3] > b[1] + b[3] ? a[1] + a[3] : b[1] + b[3];
        a[0] = x; a[1] = y; a[2] = r - x; a[3] = t - y;
    }
    // One draw of `count` vertices from `first`, clipped to `clip` {x, y, w, h} (output pixels).
    // Placement follows the owner: under it while it draws, over the windows once it is gone.
    bool add(std::uint64_t token, bool detached, std::uint32_t first, std::uint32_t count, const float (&clip)[4]) {
        if (header.draw_count == MaxDraws) return false;
        auto &draw = draws[header.draw_count++];
        draw = {};
        draw.producer_token = detached ? 0 : token;
        draw.placement = detached ? HYPRIMATE_CONTINUATION_POST_WINDOWS : HYPRIMATE_CONTINUATION_UNDER_OWNER;
        draw.first = first;
        draw.count = count;
        for (int i = 0; i < 4; ++i) draw.clip[i] = clip[i];
        float footprint[4] = {header.footprint[0], header.footprint[1], header.footprint[2], header.footprint[3]};
        include(footprint, clip);
        for (int i = 0; i < 4; ++i) header.footprint[i] = footprint[i];
        return true;
    }
};

static_assert(offsetof(Frame<1>, draws) == sizeof(HyprimateContinuationFrameResultV1),
    "draws must immediately follow the frame result header");

// Vertex storage; only the used prefix is uploaded each tick.
template <typename Vertex, std::size_t Capacity>
struct Vertices {
    std::array<Vertex, Capacity> data{};
    std::size_t used = 0;
    bool append(const Vertex &vertex) {
        if (used == Capacity) return false;
        data[used++] = vertex;
        return true;
    }
};

// What a policy's present() returns: the frame result (header followed by its draws) and the
// upload for output 0, which may be a vertex prefix (draw layers) or a published view (replay).
struct Present {
    HyprimateContinuationFrameResultV1 *result = nullptr;
    const void *upload = nullptr;
    std::uint32_t upload_bytes = 0;
};

// A view of one live owner handed to present().
template <typename Owner>
struct OwnerView {
    Owner &state;
    std::uint64_t token;
    bool detached;
};

#if defined(__wasm32__)
// Policy requirements:
//   using Record = ...;                       trivially copyable, matching the manifest record
//   using Owner = ...;                        per-owner simulation state
//   static constexpr std::size_t MaxOwners, MaxRecords;
//   static constexpr bool NeedsSize;          the layer needs a nonzero target size (draw layers)
//   static void create(void *storage, std::uint64_t seed);     placement-new an Owner
//   static void destroy(Owner &);
//   static bool advance(Owner &, std::uint64_t revision, std::span<const Record>, double delta_s,
//                       double progress_s, bool ended, bool cancelled);   false rejects the input;
//                       revision counts this owner's advances from 1
//   static bool done(const Owner &);                           true once nothing remains to draw
//   static bool present(Layer &, const Clock &, const Output &, Present &out);
// where each owner's `duration` (seconds) comes from its records' `duration` lane via
// `Policy::duration(const Record &)`.
template <typename Policy>
class Layer {
  public:
    using Record = typename Policy::Record;
    using Owner = typename Policy::Owner;
    using Clock = HyprimateContinuationScreenV1;
    using Output = HyprimateContinuationOutputV1;
    static constexpr std::size_t MaxOwners = Policy::MaxOwners, MaxRecords = Policy::MaxRecords;
    static_assert(std::is_trivially_copyable_v<Record>);

    int begin() {
        if (started_) return -1;
        started_ = true;
        return 0;
    }

    // Calls f(OwnerView) for every live owner in a stable order.
    template <typename F>
    bool for_each(F &&f) {
        for (auto &slot : slots_) if (slot.state)
            if (!f(OwnerView<Owner>{*slot.state, slot.token, slot.detached})) return false;
        return true;
    }

    int step() {
        Clock clock{};
        Output output{};
        if (!started_ || hyprimate_continuation_screen(&clock) || hyprimate_continuation_output(&output) ||
            !clock.tick || clock.tick <= last_tick_ || !std::isfinite(clock.delta_s) || clock.delta_s < 0 ||
            !output.stream_seed || !std::isfinite(output.logical[0]) || !std::isfinite(output.logical[1]) ||
            !std::isfinite(output.scale) || output.scale <= 0) return -1;
        if (Policy::NeedsSize && (!clock.width || !clock.height)) return -1;
        if (!stream_seed_) stream_seed_ = output.stream_seed;
        else if (stream_seed_ != output.stream_seed) return -1;

        const int count = hyprimate_continuation_record_count();
        if (count < 0 || count > static_cast<int>(records_.size()) ||
            (count && (hyprimate_continuation_read_records(0, records_.data(), count) ||
                       hyprimate_continuation_record_info(0, info_.data(), count)))) return -1;
        const int notice_count = hyprimate_continuation_notice_count();
        if (notice_count < 0 || notice_count > static_cast<int>(notices_.size()) ||
            (notice_count && hyprimate_continuation_read_notices(0, notices_.data(), notice_count))) return -1;

        for (int i = 0; i < count; ++i) {
            const auto &m = info_[i];
            const double duration = Policy::duration(records_[i]);
            if (!m.producer_token || !scope_valid(m.scope_tag, output) || m.reserved[0] || m.reserved[1] ||
                !std::isfinite(m.progress) || m.progress < 0 || m.progress > 1 ||
                !std::isfinite(duration) || duration <= 0) return -1;
            auto *slot = find(m.producer_token, m.scope_tag);
            if (!slot || slot->finished || m.progress < slot->progress ||
                (slot->duration && slot->duration != duration)) return -1;
            slot->duration = static_cast<float>(duration);
        }
        for (int i = 0; i < notice_count; ++i) {
            const auto &n = notices_[i];
            if (!n.producer_token || !scope_valid(n.scope_tag, output) || n.reserved || !n.revision ||
                n.kind > HYPRIMATE_CONTINUATION_OWNER_DETACHED || !std::isfinite(n.progress) ||
                n.progress < 0 || n.progress > 1 || !find_existing(n.producer_token, n.scope_tag)) return -1;
        }
        for (auto &slot : slots_) if (slot.state && !advance(slot, count, notice_count, clock)) return -1;

        Present out{};
        if (!Policy::present(*this, clock, output, out) || !out.result) return -1;

        bool complete = seen_;
        for (auto &slot : slots_) if (slot.state) {
            if (slot.finished && Policy::done(*slot.state)) {
                Policy::destroy(*slot.state);
                slot = {};
            } else complete = false;
        }
        last_tick_ = clock.tick;
        out.result->version = 1;
        out.result->status = complete ? HYPRIMATE_CONTINUATION_COMPLETE : HYPRIMATE_CONTINUATION_RUNNING;
        return hyprimate_upload(0, out.upload, out.upload_bytes) ||
            hyprimate_continuation_frame_result(out.result);
    }

  private:
    struct Slot {
        alignas(Owner) unsigned char storage[sizeof(Owner)];
        Owner *state = nullptr;
        std::uint64_t token = 0, event_seed = 0, notice_revision = 0, revision = 0;
        std::uint32_t scope = 0;
        float duration = 0, progress = 0;
        bool finished = false, event_known = false, detached = false;
    };

    static bool scope_valid(std::uint32_t scope, const Output &output) {
        return scope ? scope == output.regular_scope || scope == output.special_scope :
            !output.regular_scope && !output.special_scope;
    }
    Slot *find_existing(std::uint64_t token, std::uint32_t scope) {
        for (auto &slot : slots_) if (slot.token == token) return slot.scope == scope ? &slot : nullptr;
        return nullptr;
    }
    // Owners are created on first sight and keyed by (token, scope).
    Slot *find(std::uint64_t token, std::uint32_t scope) {
        for (auto &slot : slots_) if (slot.token == token) return slot.scope == scope ? &slot : nullptr;
        for (auto &slot : slots_) if (!slot.token) {
            slot.token = token;
            slot.scope = scope;
            Policy::create(slot.storage, stream_seed_ ^ token);
            slot.state = std::launder(reinterpret_cast<Owner *>(slot.storage));
            seen_ = true;
            return &slot;
        }
        return nullptr;
    }
    // Feeds one owner its records (split where progress changes) and its notices, in order.
    bool advance(Slot &slot, int count, int notice_count, const Clock &clock) {
        std::size_t size = 0;
        float progress = slot.progress;
        double delta = clock.delta_s;
        const auto flush = [&]() {
            if (!Policy::advance(*slot.state, slot.revision + 1, std::span<const Record>(batch_.data(), size),
                    delta, double(progress) * slot.duration, false, false)) return false;
            ++slot.revision;
            delta = 0;
            size = 0;
            slot.progress = progress;
            return true;
        };
        for (int i = 0; i < count; ++i) if (info_[i].producer_token == slot.token) {
            if (info_[i].progress < progress) return false;
            if (size && info_[i].progress != progress && !flush()) return false;
            progress = info_[i].progress;
            batch_[size++] = records_[i];
        }
        if (!flush()) return false;
        for (int i = 0; i < notice_count; ++i) if (notices_[i].producer_token == slot.token) {
            const auto &n = notices_[i];
            const bool detached = n.kind == HYPRIMATE_CONTINUATION_OWNER_DETACHED;
            // Terminal notices and OwnerDetached repeat the revision of the last accepted data.
            const bool same_revision_ok = detached || n.kind == HYPRIMATE_CONTINUATION_COMPLETED ||
                n.kind == HYPRIMATE_CONTINUATION_INTERRUPTED;
            if ((!detached && slot.finished) || (detached && slot.detached) || n.scope_tag != slot.scope ||
                (same_revision_ok ? n.revision < slot.notice_revision : n.revision <= slot.notice_revision) ||
                (slot.event_known && n.event_seed != slot.event_seed) || (!detached && n.progress < slot.progress))
                return false;
            // OwnerDetached may share a tick with later data, so its progress can lag.
            slot.event_seed = n.event_seed;
            slot.event_known = true;
            slot.notice_revision = n.revision;
            if (!detached) slot.progress = n.progress;
            if (detached) { slot.detached = true; continue; }
            const bool ended = n.kind == HYPRIMATE_CONTINUATION_COMPLETED;
            const bool cancelled = n.kind == HYPRIMATE_CONTINUATION_INTERRUPTED;
            if (!Policy::advance(*slot.state, slot.revision + 1, {}, 0, double(slot.progress) * slot.duration,
                    ended, cancelled)) return false;
            ++slot.revision;
            slot.finished = ended || cancelled;
        }
        return true;
    }

    std::array<Slot, MaxOwners> slots_{};
    // Raw storage: a Record with default member values would make the whole layer non-zero
    // initialized data (hundreds of KB per owner slot) instead of BSS.
    template <std::size_t N>
    struct RecordArray {
        alignas(Record) unsigned char bytes[sizeof(Record) * N]{};
        Record *data() { return std::launder(reinterpret_cast<Record *>(bytes)); }
        Record &operator[](std::size_t i) { return data()[i]; }
        static constexpr std::size_t size() { return N; }
    };
    RecordArray<MaxRecords> records_{}, batch_{};
    std::array<HyprimateContinuationRecordInfoV1, MaxRecords> info_{};
    std::array<HyprimateContinuationNoticeV1, MaxRecords> notices_{};
    std::uint64_t stream_seed_ = 0, last_tick_ = 0;
    bool started_ = false, seen_ = false;
};

#endif

} // namespace hyprimate::screen
