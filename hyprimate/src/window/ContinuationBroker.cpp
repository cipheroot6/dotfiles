#include "ContinuationBroker.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace hyprimate::animation {
    namespace {
        constexpr std::size_t N = ContinuationBroker::MAX_PRODUCERS;
        constexpr std::size_t A = ContinuationBroker::MAX_AGGREGATES;
        bool valid_scope(ScopeKey scope) {
            return scope.kind == ScopeKind::Pinned ? scope.workspace == 0 :
                (scope.kind == ScopeKind::Regular || scope.kind == ScopeKind::Special) && scope.workspace != 0;
        }
        bool visible_scope(ScopeKey scope, const SubmissionWitness &w) {
            return scope.kind == ScopeKind::Pinned ||
                (scope.kind == ScopeKind::Regular && scope.workspace == w.regular_workspace) ||
                (scope.kind == ScopeKind::Special && scope.workspace == w.special_workspace);
        }
        bool valid_witness(const SubmissionWitness &w) {
            const bool common = w.output.monitor && w.output.incarnation && w.serial && w.model_frame &&
                w.regular_workspace && w.width && w.height && w.transform <= 7 &&
                std::isfinite(w.logical_x) && std::isfinite(w.logical_y) &&
                std::isfinite(w.logical_width) && std::isfinite(w.logical_height) &&
                std::isfinite(w.logical_x + w.logical_width) && std::isfinite(w.logical_y + w.logical_height) &&
                std::isfinite(w.scale) && w.scale > 0 && w.logical_width > 0 && w.logical_height > 0 &&
                w.time != std::chrono::steady_clock::time_point{};
            if (!common) return false;
            if (w.evidence == ContinuationEvidence::Stock)
                return w.stock_token && !w.exclusion_epoch && !w.physical_output && !w.swapchain &&
                    !w.buffer && !w.renderbuffer && !w.scene_resources && !w.context && !w.backend &&
                    !w.egl_owner && !w.primary_pass && !w.main_fb && !w.main_color && !w.out_fb;
            return w.evidence == ContinuationEvidence::Fence && !w.stock_token && w.exclusion_epoch &&
                w.physical_output && w.swapchain && w.buffer && w.renderbuffer &&
                w.scene_resources && w.context && w.backend && w.egl_owner && w.primary_pass &&
                w.main_fb && w.main_color && w.out_fb;
        }
        bool same_epoch_resources(const SubmissionWitness &a, const SubmissionWitness &b) {
            return a.evidence == b.evidence && a.physical_output == b.physical_output && a.swapchain == b.swapchain &&
                a.scene_resources == b.scene_resources && a.context == b.context &&
                a.backend == b.backend && a.egl_owner == b.egl_owner &&
                a.width == b.width && a.height == b.height && a.transform == b.transform &&
                a.logical_x == b.logical_x && a.logical_y == b.logical_y &&
                a.logical_width == b.logical_width && a.logical_height == b.logical_height && a.scale == b.scale;
        }
        bool valid_limits(const ContinuationLimits &l) {
            return l.stride && l.stride % 4 == 0 && l.packet_records &&
                l.packet_records <= ContinuationBroker::MAX_PACKET_RECORDS && l.packet_bytes &&
                l.packet_bytes <= ContinuationBroker::MAX_PACKET_BYTES && l.tick_records &&
                l.tick_records <= ContinuationBroker::MAX_TICK_RECORDS && l.tick_bytes &&
                l.tick_bytes <= ContinuationBroker::MAX_TICK_BYTES && l.placements &&
                l.stride <= l.packet_bytes && l.stride <= l.tick_bytes;
        }
        Box clipped(Box b, const SubmissionWitness &w) {
            if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.w) || !std::isfinite(b.h) ||
                b.w <= 0 || b.h <= 0 || !std::isfinite(b.x + b.w) || !std::isfinite(b.y + b.h)) return {};
            const double x = std::clamp(b.x, 0.0, double(w.width));
            const double y = std::clamp(b.y, 0.0, double(w.height));
            const double r = std::clamp(b.x + b.w, 0.0, double(w.width));
            const double d = std::clamp(b.y + b.h, 0.0, double(w.height));
            return r > x && d > y ? Box{x, y, r - x, d - y} : Box{};
        }
        Box unite(Box a, Box b) {
            if (!is_usable(a)) return b;
            if (!is_usable(b)) return a;
            const double x = std::min(a.x, b.x), y = std::min(a.y, b.y);
            const double r = std::max(a.x + a.w, b.x + b.w), d = std::max(a.y + a.h, b.y + b.h);
            return {x, y, r - x, d - y};
        }
    }
    struct ContinuationBroker::Impl {
        struct Producer {
            struct Sample {
                std::vector<std::byte> storage;
                std::size_t references = 0, bytes = 0;
                std::uint16_t records = 0;
                std::uint64_t revision = 0;
                float progress = 0;
            };
            std::array<Sample, MAX_SAMPLES_PER_PRODUCER> samples{};
            bool used = false, staged = false, accepted = false, finished = false, accepted_seed_known = false, detached = false;
            bool observation_sealed = false;
            ProducerKey key{};
            std::uint8_t declaration = 0;
            PublicationKind kind{};
            ContinuationLimits limits{};
            std::array<RecordLane, MAX_LANES> lanes{};
            std::size_t lane_count = 0, references = 0, bytes = 0;
            std::uint16_t records = 0;
            std::uint64_t last_revision = 0, accepted_revision = 0, accepted_seed = 0;
            ProducerSample sample{};
            std::uint64_t reservation_token = 0;
            OwnerRevision reservation_revision{};
            ProducerSample reservation_sample{};
            std::optional<SubmissionWitness> owner_proof;
            ScopeKey owner_proof_scope{};
            std::uint64_t owner_proof_token = 0;
            std::chrono::steady_clock::time_point stage_deadline{};
            float progress = 0;
            std::vector<std::byte> storage;
            std::shared_ptr<PublicationReceipt> receipt;
            std::uint64_t correlation = 0;
            void finish_publication(PublicationResult result) noexcept {
                if (receipt) receipt->finish(correlation, result);
                receipt.reset();
                correlation = 0;
            }
            Sample *free_sample() noexcept {
                for (auto &sample : samples) if (!sample.references) return &sample;
                return nullptr;
            }
            bool has_free_sample() const noexcept {
                return std::any_of(samples.begin(), samples.end(),
                    [](const auto &sample) { return !sample.references; });
            }
            std::size_t storage_capacity() const noexcept {
                std::size_t total = storage.capacity();
                for (const auto &sample : samples) total += sample.storage.capacity();
                return total;
            }
        };
        struct PacketRef {
            std::uint16_t producer = 0;
            std::uint8_t sample = 0;
            std::uint64_t exclusion_epoch = 0;
            std::chrono::steady_clock::time_point expires{};
        };
        struct Bank {
            std::array<PacketRef, N> producers{};
            std::size_t count = 0, records = 0, bytes = 0;
            // Independent fixed reservations for progress, terminal and detachment.
            std::array<ProducerNotice, 3 * N> notices{};
            std::size_t notice_count = 0;
            std::bitset<N> progress_notices{}, terminal_notices{}, detached_notices{};
        };
        struct Aggregate {
            ScopedContinuation id{};
            ContinuationLimits limits{};
            std::array<Bank, 3> banks{};
            std::uint8_t collecting_index = 0, sealed_index = 1, inflight_index = 2;
            Bank &collecting() { return banks[collecting_index]; }
            const Bank &collecting() const { return banks[collecting_index]; }
            Bank &sealed() { return banks[sealed_index]; }
            Bank &inflight() { return banks[inflight_index]; }
            const Bank &inflight() const { return banks[inflight_index]; }
            bool sealed_ready = false, in_flight = false, staged = false, accepted = false;
            bool stepped = false, retired = false, visible = false;
            bool paint_started = false;
            std::uint64_t last_frame = 0, next_revision = 0, sealed_submission = 0, accounted = 0;
            std::chrono::steady_clock::time_point last_time{};
            std::array<std::chrono::steady_clock::time_point, STALL_LIMIT> stalls{};
            std::size_t stall_count = 0;
            ScreenTick tick{};
            ScreenMaterial candidate{};
            std::optional<CommittedScreen> committed;
            std::uint64_t committed_submission = 0;
            bool retained_work() const noexcept {
                return !retired && (sealed_ready || collecting().count || collecting().notice_count ||
                    (committed && committed->material.running));
            }
            void note_paint(Impl &broker) noexcept {
                if (paint_started) return;
                paint_started = true;
                broker.debt(id.key.output, candidate.footprint);
            }
            std::bitset<N> members{};
        };
        struct Output {
            bool used = false, admitted = false, composed = false, revoked = false;
            bool collect = false, full_repair = false, tick_started = false;
            SubmissionWitness witness{};
            std::uint64_t last_serial = 0, debt_version = 0;
            std::uint64_t revoked_exclusion_epoch = 0;
            std::optional<std::uint64_t> commit_id, successful_commit_id;
            EraseRevision clean{};
            std::optional<SubmissionWitness> last_repair;
            std::uint64_t detach_cleanup = 0;
            std::uint64_t detach_epoch = 0;
            std::array<std::uint64_t, A> repair_versions{}, last_repair_versions{};
            Box debt{};
        };
        std::array<Producer, N> producers{};
        std::array<std::unique_ptr<Aggregate>, A> aggregates{};
        std::array<Output, A> outputs{};
        std::size_t reserved = 0;
        std::uint64_t last_producer_incarnation = 0;
        bool stopped = false;

        Producer *producer(ProducerKey key, std::uint8_t declaration) {
            for (auto &p : producers)
                if (p.used && p.key == key && p.declaration == declaration) return &p;
            return nullptr;
        }
        bool valid_stage(const Producer *p, OwnerRevision revision, ProducerSample sample,
            std::uint16_t count, std::span<const std::byte> bytes) const {
            if (stopped || !p || p->finished || !p->has_free_sample() || p->staged || p->reservation_token || !revision.value ||
                revision.value <= p->last_revision || !sample.model_frame || !count ||
                count > p->limits.packet_records || bytes.size() != std::size_t(count) * p->limits.stride ||
                bytes.size() > p->limits.packet_bytes) return false;
            for (std::size_t record = 0; record < count; ++record) {
                for (std::size_t i = 0; i < p->lane_count; ++i) {
                    const auto &lane = p->lanes[i];
                    std::uint32_t bits{};
                    std::memcpy(&bits, bytes.data() + record * p->limits.stride + lane.offset, 4);
                    if (lane.kind == RecordLaneKind::Zero && bits != 0) return false;
                    if (lane.kind == RecordLaneKind::F32) {
                        float value{};
                        std::memcpy(&value, &bits, 4);
                        if (!std::isfinite(value)) return false;
                    } else if (lane.constrained) {
                        const std::int64_t value = lane.kind == RecordLaneKind::I32 ?
                            std::int64_t(static_cast<std::int32_t>(bits)) : std::int64_t(bits);
                        if (value < lane.minimum || value > lane.maximum) return false;
                    }
                }
            }
            return true;
        }
        static StagedContinuation finish_stage(Producer &p, OwnerRevision revision, ProducerSample sample,
            std::uint16_t count, std::size_t bytes) {
            p.last_revision = revision.value;
            p.sample = sample;
            p.records = count;
            p.bytes = bytes;
            p.stage_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            p.staged = true;
            p.accepted = false;
            return {p.key, p.declaration, revision, p.kind};
        }
        bool producer_exists(ProducerKey key) const {
            return std::any_of(producers.begin(), producers.end(),
                [&](const auto &p) { return p.used && p.key == key; });
        }
        Aggregate *aggregate(const ScopedContinuation &id) const {
            for (auto &a : aggregates) if (a && a->id == id) return a.get();
            return nullptr;
        }
        Output *output(OutputEpoch id) {
            for (auto &o : outputs) if (o.used && o.witness.output == id) return &o;
            return nullptr;
        }
        const Output *output(OutputEpoch id) const {
            for (auto &o : outputs) if (o.used && o.witness.output == id) return &o;
            return nullptr;
        }
        bool submission_admitted(const SubmissionWitness &w) const {
            auto *o = output(w.output);
            return o && o->admitted && !o->composed && o->witness == w;
        }
        bool admitted(const SubmissionWitness &w) const {
            auto *o = output(w.output);
            return o && o->collect && submission_admitted(w);
        }
        void debt(OutputEpoch id, Box box) {
            if (!is_usable(box)) return;
            if (auto *o = output(id); o && o->witness.evidence == ContinuationEvidence::Fence) {
                o->debt = unite(o->debt, box);
                if (o->debt_version != std::numeric_limits<std::uint64_t>::max()) ++o->debt_version;
            }
        }
        void release(Bank &b) {
            for (std::size_t i = 0; i < b.count; ++i) {
                auto &p = producers[b.producers[i].producer];
                auto &sample = p.samples[b.producers[i].sample];
                if (sample.references) --sample.references;
                if (p.references) --p.references;
            }
            b.count = b.records = b.bytes = b.notice_count = 0;
            b.progress_notices.reset();
            b.terminal_notices.reset();
            b.detached_notices.reset();
        }
        void invalidate(Aggregate &a) {
            release(a.collecting()); release(a.sealed()); release(a.inflight());
            a.sealed_ready = a.in_flight = a.staged = a.accepted = false;
            a.committed.reset();
            a.retired = true;
        }
        void revoke_submissions(Output &output) {
            output.detach_cleanup = output.detach_epoch = 0;
            for (auto &a : aggregates) if (a && a->id.key.output == output.witness.output) {
                invalidate(*a);
                a.reset();
                reserved -= sizeof(Aggregate);
            }
            output.admitted = false;
            output.collect = false;
            output.revoked_exclusion_epoch = output.witness.exclusion_epoch;
        }
        void invalidate_members(const std::bitset<N> &members) {
            for (auto &a : aggregates)
                if (a && !a->retired && (a->members & members).any()) invalidate(*a);
        }
        bool tick_matches(const Aggregate &a, const ScreenTick &t) const {
            return a.in_flight && a.tick.revision == t.revision && a.tick.submission == t.submission &&
                a.tick.continuation == t.continuation;
        }
        bool room(const Aggregate &a, const Producer &p) const {
            const auto &b = a.collecting();
            return !a.retired && b.count < b.producers.size() &&
                // Progress and terminal notices order against later data; an OwnerDetached
                // notice does not, so it never holds back the next packet.
                std::none_of(a.banks.begin(), a.banks.end(),
                    [](const auto &bank) { return bank.progress_notices.any() || bank.terminal_notices.any(); }) &&
                b.records + p.records <= a.limits.tick_records && b.bytes + p.bytes <= a.limits.tick_bytes;
        }
        void enqueue(Aggregate &a, Producer &p, Producer::Sample &sample, std::uint64_t epoch,
            std::chrono::steady_clock::time_point expires) {
            auto &b = a.collecting();
            const auto i = static_cast<std::size_t>(&p - producers.data());
            const auto slot = static_cast<std::size_t>(&sample - p.samples.data());
            b.producers[b.count++] = {static_cast<std::uint16_t>(i), static_cast<std::uint8_t>(slot), epoch, expires};
            b.records += sample.records; b.bytes += sample.bytes; ++p.references; ++sample.references;
            a.members.set(i);
        }
        Producer::Sample &capture(Producer &p) {
            auto &sample = *p.free_sample();
            sample.storage.swap(p.storage);
            sample.records = p.records;
            sample.bytes = p.bytes;
            sample.revision = p.last_revision;
            sample.progress = p.progress;
            return sample;
        }
    };
    ContinuationBroker::ContinuationBroker() : m(std::make_unique<Impl>()) {
        m->reserved = sizeof(Impl);
    }
    ContinuationBroker::~ContinuationBroker() = default;

    bool ContinuationBroker::acquire_submission(const SubmissionWitness &w, Admission admission) {
        if (m->stopped || admission.collect == admission.full_repair || !valid_witness(w) ||
            (w.evidence == ContinuationEvidence::Fence ? (!admission.fence_available || admission.stock_available) :
                (!admission.stock_available || admission.fence_available || admission.full_repair))) return false;
        auto *o = m->output(w.output);
        for (auto &old : m->outputs) {
            if (!old.used || old.witness.output.monitor != w.output.monitor || &old == o) continue;
            if (old.witness.output.incarnation >= w.output.incarnation || w.serial <= old.last_serial) return false;
            if (admission.collect && (!old.revoked || old.composed || is_usable(old.debt))) return false;
            if (old.revoked && !old.admitted && !old.composed && !is_usable(old.debt)) old = {};
        }
        if (!o) {
            for (auto &free : m->outputs) if (!free.used) { o = &free; break; }
            if (!o) return false;
            *o = {}; o->used = true;
        } else {
            if (w.serial <= o->last_serial || (o->revoked && admission.collect)) return false;
            if (o->detach_cleanup && !admission.full_repair) return false;
            if (!same_epoch_resources(o->witness, w)) {
                revoke_output(w.output);
                return false;
            }
            if (w.exclusion_epoch < o->witness.exclusion_epoch) return false;
            if (w.exclusion_epoch > o->witness.exclusion_epoch) {
                if (!(o->detach_cleanup && admission.full_repair && !o->composed &&
                        w.exclusion_epoch > o->detach_epoch))
                    m->revoke_submissions(*o);
                if (o->composed) return false;
            } else if (o->admitted || o->composed) {
                return false;
            }
            if (admission.collect && o->revoked_exclusion_epoch &&
                (w.exclusion_epoch <= o->revoked_exclusion_epoch || is_usable(o->debt))) return false;
        }
        o->witness = w; o->last_serial = w.serial; o->admitted = true;
        o->successful_commit_id.reset();
        o->collect = admission.collect; o->full_repair = admission.full_repair;
        o->tick_started = false;
        if (admission.collect) o->revoked_exclusion_epoch = 0;
        o->repair_versions = {};
        if (admission.full_repair) for (std::size_t i = 0; i < m->outputs.size(); ++i) {
            const auto &old = m->outputs[i];
            if (old.used && old.witness.output.monitor == w.output.monitor && is_usable(old.debt))
                o->repair_versions[i] = old.debt_version;
        }
        return true;
    }
    bool ContinuationBroker::abandon_stock_submission(const SubmissionWitness &w) noexcept {
        auto *o = m->output(w.output);
        if (w.evidence != ContinuationEvidence::Stock || !o || !m->submission_admitted(w) || o->tick_started)
            return false;
        o->admitted = false;
        o->collect = false;
        return true;
    }
    bool ContinuationBroker::reserve_producer(ProducerKey key, std::uint8_t declaration,
        PublicationKind kind, const ContinuationLimits &limits, std::span<const RecordLane> lanes) {
        if (m->stopped || !key.incarnation ||
            (key.incarnation <= m->last_producer_incarnation && !m->producer_exists(key)) ||
            !key.prepared_generation || !key.handle_generation ||
            declaration >= MAX_DECLARATIONS || !valid_limits(limits) || lanes.empty() ||
            lanes.size() > MAX_LANES || limits.stride / 4 != lanes.size() || m->producer(key, declaration) ||
            m->reserved + (MAX_SAMPLES_PER_PRODUCER + 1) * limits.packet_bytes > ADAPTER_BYTES ||
            (kind != PublicationKind::AcceptedOwnerDraw && kind != PublicationKind::ApprovedPrepaintObservation)) return false;
        std::array<bool, MAX_LANES> seen{};
        for (const auto &lane : lanes) {
            if (lane.offset % 4 || lane.offset / 4 >= lanes.size() || seen[lane.offset / 4] ||
                lane.kind > RecordLaneKind::Zero || (lane.constrained && lane.minimum > lane.maximum) ||
                (lane.constrained && (lane.kind == RecordLaneKind::F32 || lane.kind == RecordLaneKind::Zero))) return false;
            seen[lane.offset / 4] = true;
        }
        for (auto &p : m->producers) if (!p.used) {
            try {
                p.storage.resize(limits.packet_bytes);
                for (auto &sample : p.samples) sample.storage.resize(limits.packet_bytes);
            } catch (...) { p = {}; return false; }
            if (std::any_of(p.samples.begin(), p.samples.end(), [&](const auto &sample) {
                    return sample.storage.capacity() != p.storage.capacity();
                })) { p = {}; return false; }
            if (p.storage_capacity() > ADAPTER_BYTES - m->reserved) {
                p = {};
                return false;
            }
            p.used = true; p.key = key; p.declaration = declaration; p.kind = kind; p.limits = limits;
            p.lane_count = lanes.size(); std::copy(lanes.begin(), lanes.end(), p.lanes.begin());
            m->reserved += p.storage_capacity();
            m->last_producer_incarnation = std::max(m->last_producer_incarnation, key.incarnation);
            return true;
        }
        return false;
    }
    std::optional<bool> ContinuationBroker::producer_ready(ProducerKey key, std::uint8_t declaration) const noexcept {
        const auto *p = m->producer(key, declaration);
        if (!p || m->stopped) return std::nullopt;
        return !p->finished && p->has_free_sample() && !p->staged && !p->reservation_token;
    }
    std::optional<bool> ContinuationBroker::producer_full(ProducerKey key, std::uint8_t declaration) const noexcept {
        const auto *p = m->producer(key, declaration);
        if (!p || m->stopped) return std::nullopt;
        return !p->has_free_sample();
    }
    bool ContinuationBroker::reserve_sample(ProducerKey key, std::uint8_t declarations,
        OwnerRevision revision, ProducerSample sample, std::uint64_t token) noexcept {
        if (m->stopped || !declarations || !revision.value || !sample.model_frame || !token) return false;
        for (std::size_t i = 0; i < MAX_DECLARATIONS; ++i) if (declarations & (1u << i)) {
            const auto *p = m->producer(key, static_cast<std::uint8_t>(i));
            if (!p || p->finished || !p->has_free_sample() || p->staged || p->reservation_token ||
                revision.value <= p->last_revision) return false;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        for (std::size_t i = 0; i < MAX_DECLARATIONS; ++i) if (declarations & (1u << i)) {
            auto *p = m->producer(key, static_cast<std::uint8_t>(i));
            p->reservation_token = token;
            p->owner_proof.reset();
            p->owner_proof_token = 0;
            p->reservation_revision = revision;
            p->reservation_sample = sample;
            p->stage_deadline = deadline;
        }
        return true;
    }
    bool ContinuationBroker::prove_reserved_owner(ProducerKey key, std::uint64_t token,
        const SubmissionWitness &w, ScopeKey scope) noexcept {
        if (w.evidence != ContinuationEvidence::Fence || !token || !m->admitted(w) ||
            !valid_scope(scope) || !visible_scope(scope, w)) return false;
        bool found = false;
        for (auto &p : m->producers) if (p.used && p.key == key && p.reservation_token == token) {
            if (p.kind != PublicationKind::AcceptedOwnerDraw || p.reservation_sample.model_frame != w.model_frame ||
                p.owner_proof || std::chrono::steady_clock::now() >= p.stage_deadline) return false;
            found = true;
        }
        if (!found) return false;
        for (auto &p : m->producers) if (p.used && p.key == key && p.reservation_token == token) {
            p.owner_proof = w;
            p.owner_proof_scope = scope;
            p.owner_proof_token = token;
        }
        return true;
    }
    void ContinuationBroker::cancel_sample(ProducerKey key, std::uint64_t token) noexcept {
        if (!token) return;
        for (auto &p : m->producers)
            if (p.used && p.key == key && p.reservation_token == token) {
                p.reservation_token = 0;
                p.owner_proof.reset();
                p.owner_proof_token = 0;
            }
    }
    std::optional<StagedContinuation> ContinuationBroker::adopt_reserved(
        ProducerKey key, std::uint8_t declaration, std::uint64_t token, std::uint16_t count,
        ReservedBlock &&input, ReservedBlock &recycled) {
        auto *p = m->producer(key, declaration);
        if (!p || !token || p->reservation_token != token ||
            std::chrono::steady_clock::now() > p->stage_deadline) {
            if (&input != &recycled && !recycled && !recycled.used()) recycled = std::move(input);
            return std::nullopt;
        }
        const auto revision = p->reservation_revision;
        const auto sample = p->reservation_sample;
        const auto deadline = p->stage_deadline;
        p->reservation_token = 0;
        auto staged = adopt_staged(key, declaration, revision, sample, count, std::move(input), recycled);
        if (staged) p->stage_deadline = deadline;
        return staged;
    }
    bool ContinuationBroker::rebind_staged(const StagedContinuation &staged, ProducerSample from, ProducerSample to) noexcept {
        auto *p = m->producer(staged.producer, staged.declaration);
        if (m->stopped || !p || !p->staged || p->accepted || p->finished || p->references ||
            staged.kind != PublicationKind::ApprovedPrepaintObservation || p->kind != staged.kind ||
            p->last_revision != staged.revision.value || p->sample.model_frame != from.model_frame ||
            !from.first_close_fadeout || p->sample.first_close_fadeout != from.first_close_fadeout ||
            to.first_close_fadeout || !from.model_frame || to.model_frame <= from.model_frame ||
            std::chrono::steady_clock::now() > p->stage_deadline) return false;
        p->sample = to;
        return true;
    }
    bool ContinuationBroker::reserve_scope(const ScopedContinuation &id, const ContinuationLimits &limits) {
        const auto *output = m->output(id.key.output);
        if (m->stopped || !id.key.prepared_generation || id.key.declaration >= MAX_DECLARATIONS ||
            !valid_scope(id.scope) || !valid_limits(limits) || !output || !output->collect ||
            !output->admitted || output->revoked || m->aggregate(id) ||
            m->reserved + sizeof(Impl::Aggregate) > ADAPTER_BYTES) return false;
        for (auto &a : m->aggregates) if (!a) {
            try { a = std::make_unique<Impl::Aggregate>(); } catch (...) { return false; }
            a->id = id; a->limits = limits; m->reserved += sizeof(Impl::Aggregate); return true;
        }
        return false;
    }
    std::optional<StagedContinuation> ContinuationBroker::stage_records(
        ProducerKey key, std::uint8_t declaration, OwnerRevision rev,
        ProducerSample sample, std::uint16_t count, std::span<const std::byte> bytes) {
        auto *p = m->producer(key, declaration);
        if (!m->valid_stage(p, rev, sample, count, bytes)) return std::nullopt;
        std::copy(bytes.begin(), bytes.end(), p->storage.begin());
        return Impl::finish_stage(*p, rev, sample, count, bytes.size());
    }
    std::optional<StagedContinuation> ContinuationBroker::adopt_staged(
        ProducerKey key, std::uint8_t declaration, OwnerRevision rev,
        ProducerSample sample, std::uint16_t count, ReservedBlock &&input, ReservedBlock &recycled) {
        if (&input == &recycled || recycled || recycled.used() != 0) return std::nullopt;
        recycled = std::move(input);
        auto *p = m->producer(key, declaration);
        const auto bytes = recycled.bytes();
        if (!m->valid_stage(p, rev, sample, count, bytes) ||
            recycled.storage_size() != p->limits.packet_bytes ||
            recycled.capacity() != p->storage.capacity()) return std::nullopt;
        // Both allocations remain pre-sized and capacity-identical. Swapping
        // transfers the worker bytes without copying or changing the budget.
        p->storage.swap(recycled.m_storage);
        recycled.m_used = 0;
        return Impl::finish_stage(*p, rev, sample, count, bytes.size());
    }
    bool ContinuationBroker::bind_publication_receipt(const StagedContinuation &staged,
        std::shared_ptr<PublicationReceipt> receipt, std::uint64_t correlation) noexcept {
        auto *p = m->producer(staged.producer, staged.declaration);
        if (!p || !p->staged || p->accepted || p->last_revision != staged.revision.value ||
            p->kind != staged.kind || p->receipt || !receipt || !correlation) return false;
        p->receipt = std::move(receipt);
        p->correlation = correlation;
        return true;
    }
    bool ContinuationBroker::discard_staged(const StagedContinuation &staged) {
        auto *p = m->producer(staged.producer, staged.declaration);
        if (!p || !p->staged || p->accepted || p->last_revision != staged.revision.value ||
            p->kind != staged.kind) return false;
        p->finish_publication(PublicationResult::Rejected);
        p->staged = false;
        p->owner_proof.reset();
        p->owner_proof_token = 0;
        return true;
    }
    bool ContinuationBroker::revoke_staged(const StagedContinuation &staged) {
        auto *p = m->producer(staged.producer, staged.declaration);
        if (!p || !p->staged || p->accepted || p->last_revision != staged.revision.value ||
            p->kind != staged.kind) return false;
        p->finish_publication(PublicationResult::Revoked);
        p->staged = false;
        p->owner_proof.reset();
        p->owner_proof_token = 0;
        return true;
    }
    bool ContinuationBroker::accept_owner(const OwnerDrawReceipt &r) {
        return accept_owner_receipt(r, false);
    }
    bool ContinuationBroker::accept_stock_owner(const OwnerDrawReceipt &r) {
        return accept_owner_receipt(r, true);
    }
    bool ContinuationBroker::accept_owner_receipt(const OwnerDrawReceipt &r, bool stock) {
        auto *p = m->producer(r.staged.producer, r.staged.declaration);
        if (!p || !p->staged || p->accepted || r.staged.revision.value != p->last_revision ||
            r.staged.kind != PublicationKind::AcceptedOwnerDraw || p->kind != r.staged.kind ||
            (stock ? (r.witness.evidence != ContinuationEvidence::Stock || r.proof != OwnerDrawProof::StockLiveDraw ||
                         r.witness.model_frame != p->sample.model_frame || p->owner_proof.has_value()) :
                (r.witness.evidence != ContinuationEvidence::Fence ||
                    (r.proof != OwnerDrawProof::FinalMappedBody && r.proof != OwnerDrawProof::FinalRetainedComposite))) ||
            !m->admitted(r.witness) ||
            (!stock && r.witness.model_frame != p->sample.model_frame &&
                (!p->owner_proof || !p->owner_proof_token ||
                 p->owner_proof->model_frame != p->sample.model_frame ||
                 p->owner_proof->output != r.witness.output ||
                 p->owner_proof->exclusion_epoch != r.witness.exclusion_epoch ||
                 p->owner_proof_scope != r.scope || r.witness.serial <= p->owner_proof->serial)) ||
            !valid_scope(r.scope) || !visible_scope(r.scope, r.witness) ||
            !std::isfinite(r.progress) || r.progress < 0 || r.progress > 1 ||
            std::chrono::steady_clock::now() > p->stage_deadline) return false;
        ScopedContinuation id{{p->key.prepared_generation, p->declaration, r.witness.output}, r.scope};
        auto *a = m->aggregate(id);
        if (!a || a->limits != p->limits || !p->has_free_sample() || !m->room(*a, *p) ||
            (p->owner_proof && std::chrono::steady_clock::now() >= p->owner_proof->time + std::chrono::seconds(2)))
            return false;
        p->progress = r.progress;
        p->accepted_revision = r.staged.revision.value;
        p->accepted_seed = r.event_seed;
        p->accepted_seed_known = r.event_seed_certified;
        auto &sample = m->capture(*p);
        const auto source_time = p->owner_proof ? p->owner_proof->time : r.witness.time;
        m->enqueue(*a, *p, sample, r.witness.exclusion_epoch, source_time + std::chrono::seconds(2));
        p->finish_publication(PublicationResult::Accepted);
        p->owner_proof.reset();
        p->owner_proof_token = 0;
        p->accepted = true; p->staged = false; return true;
    }
    bool ContinuationBroker::seal_observation(ProducerKey key, std::uint8_t declaration) noexcept {
        auto *p = m->producer(key, declaration);
        if (!p || p->kind != PublicationKind::ApprovedPrepaintObservation || !p->accepted_seed_known) return false;
        p->observation_sealed = true;
        return true;
    }
    bool ContinuationBroker::observation_sealed(ProducerKey key, std::uint8_t declaration) const noexcept {
        const auto *p = m->producer(key, declaration);
        return p && p->observation_sealed;
    }
    bool ContinuationBroker::accept_observation(const ObservationApproval &r) {
        auto *p = m->producer(r.staged.producer, r.staged.declaration);
        const auto NOW = std::chrono::steady_clock::now();
        if (!p || p->observation_sealed || !p->staged || p->accepted || p->kind != PublicationKind::ApprovedPrepaintObservation ||
            r.staged.kind != p->kind || r.staged.revision.value != p->last_revision ||
            !m->admitted(r.witness) || r.witness.model_frame != p->sample.model_frame ||
            !valid_scope(r.scope) || !visible_scope(r.scope, r.witness) ||
            !std::isfinite(r.progress) || r.progress < 0 || r.progress > 1 ||
            NOW > p->stage_deadline ||
            r.routes.empty() || r.routes.size() > A || !p->has_free_sample()) return false;
        if (r.witness.evidence == ContinuationEvidence::Stock &&
            (r.routes.size() != 1 || r.routes.front().output != r.witness.output ||
                r.routes.front().scope != r.scope)) return false;
        std::array<Impl::Aggregate *, A> destinations{};
        for (std::size_t i = 0; i < r.routes.size(); ++i) {
            const auto &route = r.routes[i];
            auto *o = m->output(route.output);
            if (!o || o->revoked || !o->collect || o->witness.evidence != r.witness.evidence ||
                o->witness.exclusion_epoch != route.exclusion_epoch ||
                !valid_scope(route.scope) || route.scope.kind != r.scope.kind ||
                (r.scope.kind == ScopeKind::Special && route.scope.workspace != r.scope.workspace) ||
                !visible_scope(route.scope, o->witness) || route.expires <= r.witness.time ||
                route.expires <= NOW ||
                route.expires - r.witness.time > std::chrono::seconds(2)) return false;
            ScopedContinuation id{{p->key.prepared_generation, p->declaration, route.output}, route.scope};
            auto *a = m->aggregate(id);
            if (!a || a->limits != p->limits || !m->room(*a, *p) ||
                std::find(destinations.begin(), destinations.begin() + i, a) != destinations.begin() + i) return false;
            destinations[i] = a;
        }
        p->progress = r.progress;
        p->accepted_revision = r.staged.revision.value;
        p->accepted_seed = r.event_seed;
        p->accepted_seed_known = r.event_seed_certified;
        auto &sample = m->capture(*p);
        for (std::size_t i = 0; i < r.routes.size(); ++i)
            m->enqueue(*destinations[i], *p, sample, r.routes[i].exclusion_epoch, r.routes[i].expires);
        p->finish_publication(PublicationResult::Accepted);
        p->accepted = true; p->staged = false; return true;
    }
    bool ContinuationBroker::publish_notice(ProducerNotice n) {
        auto *p = m->producer(n.producer, n.declaration);
        const bool DETACHED = n.kind == ProducerNoticeKind::OwnerDetached;
        if (!p || (p->finished && !DETACHED) || (DETACHED && p->detached) || !p->accepted_seed_known || !n.revision.value ||
            n.revision.value != p->accepted_revision || n.event_seed != p->accepted_seed || !std::isfinite(n.progress) ||
            n.progress < 0 || n.progress > 1 || n.kind > ProducerNoticeKind::OwnerDetached) return false;
        const auto index = static_cast<std::size_t>(p - m->producers.data());
        const bool TERMINAL = n.kind == ProducerNoticeKind::Completed || n.kind == ProducerNoticeKind::Interrupted;
        for (auto &a : m->aggregates) if (a && !a->retired && a->members.test(index)) {
            const auto *output = m->output(a->id.key.output);
            const auto &bank = a->collecting();
            if (!output || (output->full_repair && (output->admitted || output->composed)) ||
                (DETACHED ? bank.detached_notices.test(index) :
                 TERMINAL ? bank.terminal_notices.test(index) : bank.progress_notices.test(index))) return false;
        }
        bool sent = false;
        for (auto &a : m->aggregates) if (a && !a->retired && a->members.test(index)) {
            auto &bank = a->collecting();
            n.scope = a->id.scope;
            bank.notices[bank.notice_count++] = n;
            (DETACHED ? bank.detached_notices : TERMINAL ? bank.terminal_notices : bank.progress_notices).set(index);
            sent = true;
        }
        if (sent && DETACHED) p->detached = true;
        if (sent && TERMINAL) {
            p->finished = true;
            if (p->staged) p->finish_publication(PublicationResult::Revoked);
            p->staged = false; // An unapproved later Project cannot outlive cancellation.
        }
        return sent;
    }
    void ContinuationBroker::expire(std::chrono::steady_clock::time_point now) {
        for (auto &p : m->producers) {
            if (!p.used || now <= p.stage_deadline) continue;
            p.reservation_token = 0;
            p.owner_proof.reset();
            p.owner_proof_token = 0;
            if (p.staged) {
                p.finish_publication(PublicationResult::Expired);
                p.staged = false;
            }
        }
        std::bitset<N> expired;
        for (const auto &a : m->aggregates) if (a && !a->retired)
            for (const auto &bank : a->banks)
                for (std::size_t i = 0; i < bank.count; ++i)
                    if (now > bank.producers[i].expires) expired.set(bank.producers[i].producer);
        m->invalidate_members(expired);
    }
    bool ContinuationBroker::seal_collection(const SubmissionWitness &w) {
        if (!m->admitted(w)) return false;
        expire(w.time);
        for (auto &a : m->aggregates) if (a && a->id.key.output == w.output && !a->retired) {
            const auto &bank = a->collecting();
            for (std::size_t i = 0; i < bank.count; ++i) {
                if (bank.producers[i].exclusion_epoch != w.exclusion_epoch) {
                    std::bitset<N> affected;
                    affected.set(bank.producers[i].producer);
                    m->invalidate_members(affected);
                    return false;
                }
            }
        }
        for (auto &a : m->aggregates) if (a && a->id.key.output == w.output && !a->retired &&
            a->sealed_ready && (a->collecting().count || a->collecting().notice_count)) return false;
        for (auto &a : m->aggregates) if (a && a->id.key.output == w.output && !a->retired &&
            !a->sealed_ready && (a->collecting().count || a->collecting().notice_count)) {
            std::swap(a->sealed_index, a->collecting_index); a->sealed_ready = true; a->sealed_submission = w.serial;
        }
        return true;
    }
    std::optional<ScreenTick> ContinuationBroker::begin_output_tick(const ScopedContinuation &id,
        const SubmissionWitness &w, std::chrono::steady_clock::time_point now, bool visible) {
        expire(w.time);
        auto *a = m->aggregate(id);
        if (!a || a->retired || !m->admitted(w) || w.output != id.key.output || a->in_flight ||
            (visible && !visible_scope(id.scope, w)) ||
            (a->sealed_ready && w.serial <= a->sealed_submission) ||
            (a->stepped && w.model_frame <= a->last_frame) || a->next_revision == UINT64_MAX) return std::nullopt;
        if (a->sealed_ready) for (std::size_t i = 0; i < a->sealed().count; ++i) {
            if (a->sealed().producers[i].exclusion_epoch != w.exclusion_epoch) {
                std::bitset<N> affected;
                affected.set(a->sealed().producers[i].producer);
                m->invalidate_members(affected);
                return std::nullopt;
            }
        }
        const double elapsed = a->stepped ? std::chrono::duration<double>(now - a->last_time).count() : 0;
        if (!std::isfinite(elapsed) || elapsed < 0 || elapsed > STALL_WINDOW_SECONDS) { m->invalidate(*a); return std::nullopt; }
        if (elapsed > STALL_SECONDS) {
            std::size_t kept = 0;
            for (std::size_t i = 0; i < a->stall_count; ++i)
                if (std::chrono::duration<double>(now - a->stalls[i]).count() <= STALL_WINDOW_SECONDS) a->stalls[kept++] = a->stalls[i];
            a->stall_count = kept; a->stalls[a->stall_count++] = now;
            if (a->stall_count == a->stalls.size()) { m->invalidate(*a); return std::nullopt; }
        }
        if (a->sealed_ready) { std::swap(a->inflight_index, a->sealed_index); a->sealed_ready = false; }
        a->stepped = true; a->last_frame = w.model_frame; a->last_time = now; a->in_flight = true;
        m->output(w.output)->tick_started = true;
        a->staged = a->accepted = a->paint_started = false; a->accounted = 0; a->visible = visible;
        a->tick = {id, ScreenRevision{++a->next_revision}, w.serial, now, elapsed,
            a->inflight().count, a->inflight().notice_count, visible};
        return a->tick;
    }
    bool ContinuationBroker::scope_needs_tick(const ScopedContinuation &id, const SubmissionWitness &w) const noexcept {
        const auto *a = m->aggregate(id);
        return a && !a->retired && !a->in_flight && id.key.output == w.output && m->admitted(w) &&
            visible_scope(id.scope, w) && (!a->stepped || w.model_frame > a->last_frame) &&
            (a->sealed_ready ? w.serial > a->sealed_submission : a->committed && a->committed->material.running);
    }
    bool ContinuationBroker::retained_work(const ScopedContinuation &id) const noexcept {
        const auto *a = m->aggregate(id);
        return a && a->retained_work();
    }
    bool ContinuationBroker::scope_settled(const ScopedContinuation &id) const noexcept {
        const auto *a = m->aggregate(id);
        return a && !a->retired && !a->in_flight && a->committed && !a->retained_work();
    }
    std::optional<ContinuationPacket> ContinuationBroker::packet(const ScreenTick &t, std::size_t i) const {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || i >= a->inflight().count) return std::nullopt;
        const auto &ref = a->inflight().producers[i];
        const auto &p = m->producers[ref.producer];
        const auto &sample = p.samples[ref.sample];
        return ContinuationPacket{p.key, OwnerRevision{sample.revision}, sample.progress, sample.records, sample.bytes};
    }
    std::span<const std::byte> ContinuationBroker::packet_bytes(const ScreenTick &t, std::size_t i) const {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || i >= a->inflight().count) return {};
        const auto &ref = a->inflight().producers[i];
        const auto &sample = m->producers[ref.producer].samples[ref.sample];
        return {sample.storage.data(), sample.bytes};
    }
    bool ContinuationBroker::with_packet_bytes(const ScreenTick &t, ContinuationPacketReader read,
        void *context) const noexcept {
        const auto *a = m->aggregate(t.continuation);
        const auto *output = m->output(t.continuation.key.output);
        if (!read || !a || !output || !m->admitted(output->witness) || output->witness.serial != t.submission ||
            !m->tick_matches(*a, t) || a->inflight().count != t.packets) return false;
        std::array<ContinuationPacketBytes, N> packets;
        for (std::size_t i = 0; i < t.packets; ++i) {
            const auto &ref = a->inflight().producers[i];
            const auto &sample = m->producers[ref.producer].samples[ref.sample];
            packets[i] = {sample.storage.data(), sample.bytes};
        }
        return read(context, {packets.data(), t.packets});
    }
    std::optional<ProducerNotice> ContinuationBroker::notice(const ScreenTick &t, std::size_t i) const {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || i >= a->inflight().notice_count) return std::nullopt;
        return a->inflight().notices[i];
    }
    bool ContinuationBroker::stage_screen(const ScreenTick &t, const ScreenMaterial &material) {
        auto *a = m->aggregate(t.continuation); auto *o = m->output(t.continuation.key.output);
        if (!a || !o || !m->tick_matches(*a, t) || a->staged || !m->admitted(o->witness) ||
            o->witness.serial != t.submission || (material.placements & ~a->limits.placements) ||
            (!a->visible && material.placements)) return false;
        a->candidate = material; a->candidate.footprint = clipped(material.footprint, o->witness);
        if (material.placements && !is_usable(a->candidate.footprint)) return false;
        a->staged = true; return true;
    }
    bool ContinuationBroker::note_screen_paint(const ScopedContinuation &scope, ScreenRevision revision,
        const SubmissionWitness &w) noexcept {
        auto *a = m->aggregate(scope);
        if (!a || a->retired || scope.key.output != w.output || !m->admitted(w) ||
            !visible_scope(scope.scope, w)) return false;
        if (!a->in_flight) {
            if (!a->committed || a->committed->revision != revision || !a->committed->material.placements)
                return false;
            m->debt(w.output, a->committed->material.footprint);
            return true;
        }
        if (!a->staged || a->accepted || !a->candidate.placements ||
            a->tick.revision != revision || a->tick.submission != w.serial) return false;
        a->note_paint(*m);
        return true;
    }
    bool ContinuationBroker::account_placement(const ScreenTick &t, const SubmissionWitness &w,
        std::uint64_t placement, PlacementResult result) {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || !a->staged || !m->admitted(w) || w.serial != t.submission ||
            w.output != t.continuation.key.output || !placement || (placement & (placement - 1)) ||
            !(a->candidate.placements & placement) || (a->accounted & placement) ||
            (result != PlacementResult::Composited && result != PlacementResult::Skipped)) return false;
        a->accounted |= placement;
        if (result == PlacementResult::Composited) a->note_paint(*m);
        return true;
    }
    bool ContinuationBroker::accept_screen_draw(const ScreenTick &t, const SubmissionWitness &w) {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || !a->staged || a->accepted || !m->admitted(w) ||
            w.output != t.continuation.key.output || w.serial != t.submission ||
            a->accounted != a->candidate.placements) return false;
        a->accepted = true; return true;
    }
    bool ContinuationBroker::reject_screen(const ScreenTick &t, const SubmissionWitness &w) {
        auto *a = m->aggregate(t.continuation);
        if (!a || !m->tick_matches(*a, t) || !m->admitted(w) ||
            w.output != t.continuation.key.output || w.serial != t.submission) return false;
        m->invalidate(*a);
        return true;
    }
    std::optional<CommittedScreen> ContinuationBroker::replay(const ScopedContinuation &id,
        const SubmissionWitness &w) const {
        auto *a = m->aggregate(id);
        if (!a || a->retired || !m->admitted(w) || id.key.output != w.output ||
            !visible_scope(id.scope, w) || (a->committed && a->committed->evidence != w.evidence)) return std::nullopt;
        return a->committed;
    }
    bool ContinuationBroker::composed(const CompositionReceipt &r) {
        auto *o = m->output(r.witness.output);
        if (!o || !m->submission_admitted(r.witness) || r.evidence != r.witness.evidence ||
            (r.evidence == ContinuationEvidence::Stock && r.clean_erase.value) ||
            (r.clean_erase.value && (r.clean_erase.value != o->debt_version ||
                o->debt_version == std::numeric_limits<std::uint64_t>::max()))) return false;
        o->composed = true; o->admitted = false; o->commit_id = r.commit_id; o->clean = r.clean_erase;
        return true;
    }
    bool ContinuationBroker::commit_queued(const SubmissionWitness &w, std::uint64_t commit_id) {
        auto *o = m->output(w.output);
        if (!o || !o->composed || o->witness != w || !commit_id || o->commit_id) return false;
        o->commit_id = commit_id;
        return true;
    }
    bool ContinuationBroker::cancel_unassociated(const SubmissionWitness &w) {
        auto *o = m->output(w.output);
        if (!o || o->witness != w || !o->composed || o->commit_id) return false;
        m->revoke_submissions(*o);
        o->composed = false;
        o->clean = {};
        return true;
    }
    bool ContinuationBroker::commit_result(const CommitReceipt &r) {
        auto *o = m->output(r.witness.output);
        if (!o || !o->composed || o->witness != r.witness || r.evidence != r.witness.evidence ||
            !o->commit_id || r.commit_id != *o->commit_id) return false;
        for (auto &a : m->aggregates) if (a && a->id.key.output == r.witness.output && a->in_flight &&
            a->tick.submission == r.witness.serial) {
            if (!r.success || !a->accepted) { m->invalidate(*a); continue; }
            a->committed = CommittedScreen{a->tick.revision, a->tick.time, a->candidate, r.evidence};
            a->committed_submission = r.witness.serial;
            m->release(a->inflight()); a->in_flight = a->staged = a->accepted = false;
        }
        if (r.success && o->full_repair) {
            o->last_repair = r.witness;
            o->last_repair_versions = o->repair_versions;
        }
        if (r.success) o->successful_commit_id = r.commit_id;
        o->composed = false; o->commit_id.reset(); o->clean = {}; return true;
    }
    std::optional<ScreenRevision> ContinuationBroker::committed_revision(
        const ScopedContinuation &id, const CommitReceipt &receipt) const {
        if (!receipt.success || receipt.evidence != receipt.witness.evidence ||
            receipt.witness.output != id.key.output) return std::nullopt;
        const auto *o = m->output(id.key.output);
        if (!o || o->revoked || o->witness != receipt.witness ||
            o->successful_commit_id != receipt.commit_id) return std::nullopt;
        const auto *a = m->aggregate(id);
        if (!a || a->retired || !a->committed || a->committed_submission != receipt.witness.serial)
            return std::nullopt;
        return a->committed->revision;
    }
    bool ContinuationBroker::acknowledge_native_cleanup(const NativeCleanupReceipt &r) {
        auto *old = m->output(r.old_output);
        auto *repair = m->output(r.repair_witness.output);
        if (r.repair_witness.evidence != ContinuationEvidence::Fence || !old || !repair ||
            old->witness.evidence != ContinuationEvidence::Fence || !r.cleanup_serial || !r.erase.value ||
            !is_usable(old->debt) || old->debt_version != r.erase.value ||
            old->debt_version == std::numeric_limits<std::uint64_t>::max() ||
            ((old->composed || old->admitted) && !(old == repair && old->full_repair)) ||
            r.repair_witness.output.monitor != r.old_output.monitor ||
            r.repair_witness.output.incarnation < r.old_output.incarnation ||
            (r.kind != NativeCleanupKind::Completed && r.kind != NativeCleanupKind::Transferred)) return false;
        const auto index = static_cast<std::size_t>(old - m->outputs.data());
        const bool completed = repair->last_repair && *repair->last_repair == r.repair_witness &&
            repair->last_repair_versions[index] == r.erase.value;
        const bool transferred = r.kind == NativeCleanupKind::Transferred && repair->full_repair &&
            repair->witness == r.repair_witness && (repair->admitted || repair->composed) &&
            repair->repair_versions[index] == r.erase.value;
        if ((r.kind == NativeCleanupKind::Completed && !completed) ||
            (r.kind == NativeCleanupKind::Transferred && !transferred && !completed)) return false;
        old->debt = {};
        return true;
    }
    std::optional<EraseDebt> ContinuationBroker::erase_debt(OutputEpoch id) const {
        auto *o = m->output(id);
        if (!o || !is_usable(o->debt)) return std::nullopt;
        return EraseDebt{id, EraseRevision{o->debt_version}, o->debt};
    }
    bool ContinuationBroker::needs_frame(OutputEpoch id) const {
        if (erase_debt(id)) return true;
        for (auto &a : m->aggregates) if (a && a->id.key.output == id && !a->retired &&
            (a->in_flight || a->sealed_ready || a->collecting().count || a->collecting().notice_count ||
                (a->committed && a->committed->material.running))) return true;
        return false;
    }
    void ContinuationBroker::retire_scope(const ScopedContinuation &id) {
        for (auto &p : m->producers) if (p.owner_proof &&
            p.key.prepared_generation == id.key.prepared_generation && p.declaration == id.key.declaration &&
            p.owner_proof->output == id.key.output && p.owner_proof_scope == id.scope) {
            p.owner_proof.reset();
            p.owner_proof_token = 0;
        }
        for (auto &a : m->aggregates) if (a && a->id == id) {
            m->invalidate(*a);
            a.reset();
            m->reserved -= sizeof(Impl::Aggregate);
            break;
        }
        // Completed producer identities cannot be recycled while any mixed
        // partition still contains their derived state.
        for (auto &p : m->producers) if (p.used && p.finished && !p.references) {
            const auto index = static_cast<std::size_t>(&p - m->producers.data());
            const bool retained = std::any_of(m->aggregates.begin(), m->aggregates.end(),
                [index](const auto &a) { return a && a->members.test(index); });
            if (!retained) { m->reserved -= p.storage_capacity(); p = {}; }
        }
    }
    void ContinuationBroker::revoke_producer(ProducerKey key) {
        for (auto &p : m->producers) if (p.used && p.key == key) {
            p.finish_publication(PublicationResult::Revoked);
            const auto index = static_cast<std::size_t>(&p - m->producers.data());
            for (auto &a : m->aggregates) if (a && a->members.test(index)) m->invalidate(*a);
            m->reserved -= p.storage_capacity(); p = {};
        }
    }
    bool ContinuationBroker::begin_owner_detach(const SubmissionWitness &w, std::uint64_t serial) {
        auto *o = m->output(w.output);
        if (w.evidence != ContinuationEvidence::Fence || !o || o->witness != w || !serial || o->revoked || o->admitted || o->composed ||
            o->detach_cleanup || !is_usable(o->debt)) return false;
        for (const auto &a : m->aggregates)
            if (a && a->id.key.output == w.output && a->in_flight) return false;
        o->detach_cleanup = serial;
        o->detach_epoch = w.exclusion_epoch;
        return true;
    }
    bool ContinuationBroker::finish_owner_detach(const SubmissionWitness &w, std::uint64_t serial) {
        auto *o = m->output(w.output);
        if (w.evidence != ContinuationEvidence::Fence || !o || !serial || o->detach_cleanup != serial || !o->last_repair ||
            *o->last_repair != w || o->witness != w || o->revoked ||
            w.exclusion_epoch <= o->detach_epoch || is_usable(o->debt)) return false;
        for (auto &a : m->aggregates) if (a && a->id.key.output == w.output)
            for (auto &bank : a->banks)
                for (std::size_t i = 0; i < bank.count; ++i)
                    bank.producers[i].exclusion_epoch = w.exclusion_epoch;
        o->detach_cleanup = o->detach_epoch = 0;
        return true;
    }
    bool ContinuationBroker::revoke_exclusion(const SubmissionWitness &w) {
        auto *o = m->output(w.output);
        if (w.evidence != ContinuationEvidence::Fence || !o || o->witness != w || o->revoked) return false;
        for (auto &p : m->producers) if (p.owner_proof && p.owner_proof->output == w.output) {
            p.owner_proof.reset();
            p.owner_proof_token = 0;
        }
        m->revoke_submissions(*o);
        return true;
    }
    void ContinuationBroker::revoke_output(OutputEpoch id) {
        auto *o = m->output(id); if (!o) return;
        for (auto &p : m->producers) if (p.owner_proof && p.owner_proof->output == id) {
            p.owner_proof.reset();
            p.owner_proof_token = 0;
        }
        m->revoke_submissions(*o);
        o->revoked = true;
        // Retain the incarnation and debt until a native clean/transfer receipt.
    }
    bool ContinuationBroker::forget_monitor(std::uint64_t monitor) {
        bool found = false;
        for (const auto &o : m->outputs) if (o.used && o.witness.output.monitor == monitor) {
            found = true;
            if (!o.revoked || o.admitted || o.composed || is_usable(o.debt)) return false;
        }
        if (!found) return false;
        for (auto &o : m->outputs) if (o.used && o.witness.output.monitor == monitor) o = {};
        return true;
    }
    void ContinuationBroker::retire_generation(std::uint64_t generation) {
        for (auto &p : m->producers) if (p.used && p.key.prepared_generation == generation) revoke_producer(p.key);
        for (auto &a : m->aggregates) if (a && a->id.key.prepared_generation == generation) {
            m->invalidate(*a); a.reset(); m->reserved -= sizeof(Impl::Aggregate);
        }
    }
    void ContinuationBroker::shutdown() {
        if (m->stopped) return;
        for (auto &a : m->aggregates) if (a) {
            m->invalidate(*a); a.reset(); m->reserved -= sizeof(Impl::Aggregate);
        }
        for (auto &p : m->producers) if (p.used) {
            p.finish_publication(PublicationResult::Revoked);
            m->reserved -= p.storage_capacity(); p = {};
        }
        for (auto &o : m->outputs) o.admitted = false;
        m->stopped = true;
    }
} // namespace hyprimate::animation
