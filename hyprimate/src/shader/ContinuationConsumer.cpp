#include "ContinuationConsumer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace hyprimate::shader {
    namespace {
        class TailCost {
          public:
            TailCost(const char *stage, const animation::SubmissionWitness &w) noexcept
                : m_stage(stage), m_output(w.output.monitor), m_incarnation(w.output.incarnation), m_submission(w.serial) {
                static const bool enabled = [] {
                    const char *value = std::getenv("HYPRIMATE_BURN_TAIL_COST");
                    return value && std::strcmp(value, "1") == 0;
                }();
                m_enabled = enabled && clock_gettime(CLOCK_MONOTONIC, &m_wall) == 0 &&
                    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &m_cpu) == 0;
            }
            ~TailCost() {
                if (!m_enabled) return;
                timespec cpu{}, wall{};
                if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu) != 0 ||
                    clock_gettime(CLOCK_MONOTONIC, &wall) != 0) return;
                const auto ns = [](const timespec &t) {
                    return static_cast<unsigned long long>(t.tv_sec) * 1000000000ULL +
                        static_cast<unsigned long long>(t.tv_nsec);
                };
                const auto end = ns(wall);
                std::fprintf(stderr,
                    "continuation cost stage=%s submission=%llu output=%llu incarnation=%llu monotonic_ns=%llu cpu_ns=%llu wall_ns=%llu duration_ns=%llu\n",
                    m_stage, m_submission, m_output, m_incarnation, end, ns(cpu) - ns(m_cpu),
                    end - ns(m_wall), end - ns(m_wall));
            }
          private:
            const char *m_stage;
            unsigned long long m_output, m_incarnation, m_submission;
            timespec m_wall{}, m_cpu{};
            bool m_enabled = false;
        };

        struct RasterDetail {
            struct Stamp {
                timespec wall{}, cpu{};
            };
            const animation::SubmissionWitness &witness;
            Stamp start{}, leased{}, wrapper_start{}, callback_start{}, render_start{}, render_end{},
                callback_end{}, wrapper_end{};
            unsigned width = 0, height = 0, framebuffer = 0;
            bool valid = true, wrapped = false, invoked = false, rendered = false;

            static bool enabled() noexcept {
                static const bool detail = [] {
                    const char *tail = std::getenv("HYPRIMATE_BURN_TAIL_COST");
                    const char *value = std::getenv("HYPRIMATE_BURN_RASTER_DETAIL");
                    return tail && std::strcmp(tail, "1") == 0 && value && std::strcmp(value, "1") == 0;
                }();
                return detail;
            }
            explicit RasterDetail(const animation::SubmissionWitness &w) noexcept : witness(w) { mark(start); }
            void mark(Stamp &stamp) noexcept {
                if (clock_gettime(CLOCK_MONOTONIC, &stamp.wall) != 0 ||
                    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &stamp.cpu) != 0) valid = false;
            }
            ~RasterDetail() {
                if (!valid) return;
                const auto ns = [](const timespec &t) {
                    return static_cast<unsigned long long>(t.tv_sec) * 1000000000ULL +
                        static_cast<unsigned long long>(t.tv_nsec);
                };
                const auto delta = [&](const Stamp &a, const Stamp &b, bool cpu) {
                    return ns(cpu ? b.cpu : b.wall) - ns(cpu ? a.cpu : a.wall);
                };
                std::fprintf(stderr,
                    "continuation raster_detail submission=%llu output=%llu incarnation=%llu width=%u height=%u framebuffer=%u invoked=%u rendered=%u lease_wall_ns=%llu lease_cpu_ns=%llu setup_wall_ns=%llu setup_cpu_ns=%llu wrapper_pre_wall_ns=%llu wrapper_pre_cpu_ns=%llu render_wall_ns=%llu render_cpu_ns=%llu wrapper_post_wall_ns=%llu wrapper_post_cpu_ns=%llu callback_overhead_wall_ns=%llu callback_overhead_cpu_ns=%llu\n",
                    static_cast<unsigned long long>(witness.serial),
                    static_cast<unsigned long long>(witness.output.monitor),
                    static_cast<unsigned long long>(witness.output.incarnation), width, height, framebuffer,
                    unsigned(invoked), unsigned(rendered),
                    delta(start, leased, false), delta(start, leased, true),
                    wrapped ? delta(leased, wrapper_start, false) : 0ULL,
                    wrapped ? delta(leased, wrapper_start, true) : 0ULL,
                    wrapped ? delta(wrapper_start, invoked ? callback_start : wrapper_end, false) : 0ULL,
                    wrapped ? delta(wrapper_start, invoked ? callback_start : wrapper_end, true) : 0ULL,
                    rendered ? delta(render_start, render_end, false) : 0ULL,
                    rendered ? delta(render_start, render_end, true) : 0ULL,
                    invoked ? delta(callback_end, wrapper_end, false) : 0ULL,
                    invoked ? delta(callback_end, wrapper_end, true) : 0ULL,
                    rendered ? delta(callback_start, render_start, false) + delta(render_end, callback_end, false) : 0ULL,
                    rendered ? delta(callback_start, render_start, true) + delta(render_end, callback_end, true) : 0ULL);
            }
        };

        constexpr std::uint64_t bit(ContinuationPlacement p) noexcept {
            return std::uint64_t{1} << static_cast<unsigned>(p);
        }
        bool valid_placement(ContinuationPlacement p) noexcept {
            return static_cast<unsigned>(p) <= static_cast<unsigned>(ContinuationPlacement::PostWindows);
        }
        bool same_rect(const ContinuationRect &a, const ContinuationRect &b) noexcept {
            return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
        }
        bool same_geometry(const ContinuationGeometry &a, const ContinuationGeometry &b) noexcept {
            return same_rect(a.destination, b.destination) && same_rect(a.clip, b.clip) &&
                a.u0 == b.u0 && a.v0 == b.v0 && a.u1 == b.u1 && a.v1 == b.v1;
        }
        // The update pass draws nothing: its private target only needs to exist.
        ContinuationGeometry scratch_geometry(const animation::SubmissionWitness &w) noexcept {
            ContinuationGeometry result;
            result.destination = result.clip = {0, 0, std::min(w.width, 64U), std::min(w.height, 64U)};
            return result;
        }
        // A footprint layer is an image of the clip rounded up to whole tiles, so a wake that
        // grows a few pixels a frame reuses its pooled image. The host composites the whole
        // image at the clip origin; everything outside the clip is transparent.
        constexpr std::uint32_t LAYER_TILE = 64;
        std::uint32_t tile_up(std::uint32_t value, std::uint32_t limit) noexcept {
            const auto rounded = (value + LAYER_TILE - 1) / LAYER_TILE * LAYER_TILE;
            return std::max(value, std::min(rounded, limit));
        }
        // Restrict each draw to both its declared clip and the frame footprint.
        // The host performs this clip again at composition, including damage.
        bool clipped_geometry(const animation::SubmissionWitness &w, const float *clip,
            const float *footprint, ContinuationGeometry &geometry) noexcept {
            const double x = std::max({0.0, double(clip[0]), double(footprint[0])});
            const double y = std::max({0.0, double(clip[1]), double(footprint[1])});
            const double r = std::min({double(w.width), double(clip[0]) + clip[2],
                double(footprint[0]) + footprint[2]});
            const double b = std::min({double(w.height), double(clip[1]) + clip[3],
                double(footprint[1]) + footprint[3]});
            if (!(r > x && b > y)) return false;
            geometry = {};
            const auto left = static_cast<std::uint32_t>(std::floor(x));
            const auto top = static_cast<std::uint32_t>(std::floor(y));
            const auto right = static_cast<std::uint32_t>(std::ceil(r));
            const auto bottom = static_cast<std::uint32_t>(std::ceil(b));
            geometry.clip = {static_cast<std::int32_t>(left), static_cast<std::int32_t>(top),
                right - left, bottom - top};
            geometry.destination = {geometry.clip.x, geometry.clip.y,
                tile_up(geometry.clip.width, w.width), tile_up(geometry.clip.height, w.height)};
            return true;
        }
    }

    // Public operations reject nested dispatch. A revocation during any host
    // call is deferred until the borrowed layer/packet callback has returned.
    struct ContinuationConsumer::Call {
        ContinuationConsumer &self;
        bool entered;
        explicit Call(ContinuationConsumer &s) noexcept : self(s), entered(!s.m_busy && !s.retired()) {
            if (entered) s.m_busy = true;
        }
        ~Call() {
            if (!entered) return;
            self.m_busy = false;
            if (self.m_revoke) self.retire_now();
        }
        explicit operator bool() const noexcept { return entered; }
    };

    ContinuationConsumer::ContinuationConsumer(ContinuationHost &host, animation::ScopedContinuation scope)
        : m_host(host), m_scope(scope) {}
    ContinuationConsumer::~ContinuationConsumer() { retire(); }

    bool ContinuationConsumer::matching(const animation::SubmissionWitness &w) const noexcept {
        return m_tick && w == m_witness && w.output == m_scope.key.output && w.serial == m_tick->submission;
    }

    std::optional<ContinuationLayer> ContinuationConsumer::lease(std::uint64_t token,
        const ContinuationGeometry &geometry) {
        const auto &image = geometry.destination;
        const std::uint64_t bytes = std::uint64_t{image.width} * image.height * 4;
        if (!m_instance.fits_ancillary(m_bytes, bytes)) return std::nullopt;
        auto layer = m_host.acquire_layer(m_witness, m_scope, m_tick->revision,
            token, image.width, image.height, geometry);
        if (!layer) return std::nullopt;
        if (m_revoke || !layer->lease || layer->generation != m_scope.key.prepared_generation ||
            layer->context_owner != m_witness.context || layer->revision != m_tick->revision ||
            layer->placement != token || layer->width != image.width || layer->height != image.height ||
            layer->state != ContinuationLayerState::Candidate || !same_geometry(layer->geometry, geometry)) {
            m_host.release_layer(*layer);
            return std::nullopt;
        }
        m_bytes += bytes;
        return layer;
    }

    void ContinuationConsumer::release_layers(Layers &layers) noexcept {
        for (std::size_t i = 0; i < layers.count; ++i) if (layers.draws[i].layer) {
            const auto &layer = *layers.draws[i].layer;
            const std::uint64_t bytes = std::uint64_t{layer.width} * layer.height * 4;
            m_host.release_layer(layer);
            m_bytes -= bytes;
            layers.draws[i].layer.reset();
        }
        layers.count = 0;
        layers.revision = {};
    }

    void ContinuationConsumer::retire_now() noexcept {
        if (m_retired) return;
        m_retired = true;
        m_revoke = false;
        if (m_tick) {
            m_instance.reject_continuation();
            m_host.reject_screen(*m_tick, m_witness);
        }
        m_host.retire_scope(m_scope);
        release_layers(m_layers[0]);
        release_layers(m_layers[1]);
        m_tick.reset();
        if (m_abandon) m_instance.abandon();
        else m_instance.release();
    }
    void ContinuationConsumer::retire() noexcept {
        if (m_retired) return;
        if (m_busy) { m_revoke = true; return; }
        retire_now();
    }
    void ContinuationConsumer::abandon() noexcept {
        m_abandon = true;
        if (m_busy) { m_revoke = true; return; }
        retire_now();
    }

    bool ContinuationConsumer::update(Program &program, const ContinuationTarget *target,
        const ContinuationOutputFacts &facts, HyprimateContinuationFrameResultV1 &result,
        std::span<HyprimateContinuationDrawV1> draws, std::string &error) {
        // The update pass draws nothing, so its private scratch target may be small.
        if (target && (!target->framebuffer || !target->texture)) return false;
        if (!m_initialized) {
            if (!m_instance.initialize_continuation(program, m_scope.key.declaration,
                    m_witness.width, m_witness.height, error, m_bytes)) return false;
            m_initialized = true;
        }
        const auto &tick = *m_tick;
        std::array<ContinuationInput, animation::ContinuationBroker::MAX_PRODUCERS> inputs{};
        std::array<HyprimateContinuationNoticeV1, 3 * animation::ContinuationBroker::MAX_PRODUCERS> notices{};
        if (tick.packets > inputs.size() || tick.notices > notices.size()) return false;
        std::uint32_t scope_tag = 0;
        switch (m_scope.scope.kind) {
            case animation::ScopeKind::Regular:
                if (!facts.regular_scope || facts.special_scope) return false;
                scope_tag = facts.regular_scope; break;
            case animation::ScopeKind::Special:
                if (facts.regular_scope || !facts.special_scope) return false;
                scope_tag = facts.special_scope; break;
            case animation::ScopeKind::Pinned:
                if (facts.regular_scope || facts.special_scope) return false;
                break;
            default: return false;
        }
        const auto &decl = program.package().continuations[m_scope.key.declaration];
        std::array<std::size_t, animation::ContinuationBroker::MAX_PRODUCERS> packet_sizes{};
        for (std::size_t i = 0; i < tick.packets; ++i) {
            const auto packet = m_host.packet(tick, i);
            if (m_revoke || !packet || packet->producer.prepared_generation != m_scope.key.prepared_generation)
                return false;
            const auto token = m_host.resolve_producer_token(m_scope, packet->producer);
            if (m_revoke || !token || !*token ||
                packet->bytes != std::size_t{packet->records} * decl.limits.stride) return false;
            packet_sizes[i] = packet->bytes;
            inputs[i] = {*token, packet->progress, scope_tag, {}};
        }
        for (std::size_t i = 0; i < tick.notices; ++i) {
            const auto notice = m_host.notice(tick, i);
            if (m_revoke || !notice || notice->declaration != m_scope.key.declaration || notice->scope != m_scope.scope ||
                notice->producer.prepared_generation != m_scope.key.prepared_generation) return false;
            const auto token = m_host.resolve_producer_token(m_scope, notice->producer);
            if (m_revoke || !token || !*token) return false;
            notices[i] = {*token, notice->revision.value, notice->event_seed, scope_tag,
                static_cast<std::uint32_t>(notice->kind), notice->progress, 0};
        }
        // The broker tolerates isolated stalls (and counts repeated ones); the guest only accepts
        // steps up to this bound. A stalled tick advances the simulation by the bound, never
        // catching up the whole gap.
        constexpr double MAX_STEP_SECONDS = 0.25;
        const double step = std::min<double>(tick.elapsed, MAX_STEP_SECONDS);
        const HyprimateContinuationScreenV1 screen{tick.revision.value, m_elapsed + step,
            step, m_witness.width, m_witness.height, {0, 0}};
        const HyprimateContinuationOutputV1 output{{facts.logical.x, facts.logical.y, facts.logical.w, facts.logical.h},
            facts.scale, facts.regular_scope, facts.special_scope, facts.stream_seed};
        std::optional<Target> scratch;
        if (target) scratch.emplace(Target{.framebuffer = target->framebuffer, .texture = target->texture,
            .width = target->width, .height = target->height, .clear_before_render = true});
        struct Borrow {
            ContinuationConsumer &self;
            std::span<ContinuationInput> inputs;
            std::span<const std::size_t> sizes;
            std::span<const HyprimateContinuationNoticeV1> notices;
            const HyprimateContinuationScreenV1 &screen;
            const HyprimateContinuationOutputV1 &output;
            const std::optional<Target> &scratch;
            bool buffer_only;
            HyprimateContinuationFrameResultV1 &result;
            std::span<HyprimateContinuationDrawV1> draws;
            std::string &error;
            bool invoked = false, ok = false;
            static bool read(void *opaque, std::span<const animation::ContinuationPacketBytes> packets) noexcept {
                auto &b = *static_cast<Borrow *>(opaque);
                if (b.invoked || b.self.m_revoke || packets.size() != b.inputs.size()) return false;
                b.invoked = true;
                for (std::size_t i = 0; i < packets.size(); ++i) {
                    if (packets[i].size() != b.sizes[i]) return false;
                    b.inputs[i].records = packets[i];
                }
                try {
                    b.ok = b.buffer_only
                        ? b.self.m_instance.update_continuation_buffers(b.screen, b.output, b.inputs,
                            b.result, b.draws, b.error, b.notices)
                        : b.self.m_instance.update_continuation(b.screen, b.output, b.inputs, *b.scratch,
                            b.result, b.draws, b.error, b.notices);
                } catch (...) { return false; }
                return b.ok && !b.self.m_revoke;
            }
        } borrow{*this, {inputs.data(), tick.packets}, {packet_sizes.data(), tick.packets},
            {notices.data(), tick.notices}, screen, output, scratch, !target, result, draws, error};
        if (m_revoke || !m_host.with_packet_bytes(tick, &Borrow::read, &borrow) ||
            !borrow.invoked || !borrow.ok || m_revoke) return false;
        m_elapsed = screen.elapsed_s;
        return true;
    }

    bool ContinuationConsumer::begin(Program &program, const animation::SubmissionWitness &w,
        bool visible, std::string &error) {
        Call call(*this);
        if (!call) return false;
        if (m_tick) return false;
        if (w.output != m_scope.key.output || !m_scope.key.prepared_generation ||
            m_scope.key.declaration >= program.package().continuations.size() || !w.width || !w.height ||
            w.width > compute::MAX_EXTENT || w.height > compute::MAX_EXTENT) return false;
        m_wallpaper_original = program.package().continuations[m_scope.key.declaration].wallpaper ==
            ContinuationWallpaper::Original;
        const auto facts = m_host.output_facts(m_scope, w);
        if (!facts || m_revoke) return false;
        m_tick = m_host.begin_output_tick(m_scope, w, w.time, visible);
        if (!m_tick) return false;
        m_witness = w;
        m_accepted = m_composed = false; m_commit_id.reset(); m_placements = m_accounted = 0;
        auto &layers = candidate();
        release_layers(layers);
        if (m_revoke) return false;
        layers.revision = m_tick->revision;
        HyprimateContinuationFrameResultV1 result{};
        std::array<HyprimateContinuationDrawV1, MAX_DRAWS> draws{};
        struct UpdateCall {
            ContinuationConsumer &self; Program &program; const ContinuationOutputFacts &facts;
            HyprimateContinuationFrameResultV1 &result; std::span<HyprimateContinuationDrawV1> draws;
            std::string &error; bool invoked = false, ok = false;
            static bool run(void *opaque, const ContinuationTarget &target) noexcept {
                auto &c = *static_cast<UpdateCall *>(opaque);
                if (c.invoked) return false;
                c.invoked = true;
                try { return c.ok = c.self.update(c.program, &target, c.facts, c.result, c.draws, c.error); }
                catch (...) { return false; }
            }
            static bool run_buffers(void *opaque) noexcept {
                auto &c = *static_cast<UpdateCall *>(opaque);
                if (c.invoked) return false;
                c.invoked = true;
                try { return c.ok = c.self.update(c.program, nullptr, c.facts, c.result, c.draws, c.error); }
                catch (...) { return false; }
            }
        } state{*this, program, *facts, result, draws, error};
        bool updated;
        if (m_initialized && m_instance.can_update_continuation_buffers() && m_host.supports_buffer_update()) {
            TailCost cost("consumer_buffer_update", w);
            updated = m_host.with_buffer_update(w, *m_tick, &UpdateCall::run_buffers, &state);
        } else {
            auto scratch = lease(0, scratch_geometry(w));
            if (!scratch || m_revoke) { retire(); return false; }
            {
                TailCost cost("consumer_update", w);
                updated = m_initialized
                    ? m_host.with_initialized_layer_target(w, *scratch, &UpdateCall::run, &state)
                    : m_host.with_layer_target(w, *scratch, &UpdateCall::run, &state);
            }
            m_host.release_layer(*scratch);
            m_bytes -= std::uint64_t{scratch->width} * scratch->height * 4;
        }
        if (!updated || !state.invoked || !state.ok || m_revoke || result.draw_count > MAX_DRAWS) {
            retire(); return false;
        }
        layers.count = result.draw_count;
        for (std::size_t i = 0; i < layers.count; ++i) {
            const auto &d = draws[i];
            auto &item = layers.draws[i];
            item = {};
            item.placement = static_cast<ContinuationPlacement>(d.placement);
            item.producer = d.producer_token;
            // Empty intersections require an explicit host skip, not an invented receipt.
            clipped_geometry(w, d.clip, result.footprint, item.geometry);
            if (visible) m_placements |= bit(item.placement);
        }
        const animation::ScreenMaterial material{m_placements,
            {result.footprint[0], result.footprint[1], result.footprint[2], result.footprint[3]},
            result.status == HYPRIMATE_CONTINUATION_RUNNING};
        if (!m_host.stage_screen(*m_tick, material) || m_revoke) { retire(); return false; }
        if (!visible) {
            for (std::size_t i = 0; i < layers.count; ++i) {
                if (!m_instance.skip_continuation_draw(i)) { retire(); return false; }
                layers.draws[i].done = true;
            }
        }
        if (!account()) { retire(); return false; }
        return !m_revoke;
    }

    bool ContinuationConsumer::account() noexcept {
        auto &layers = candidate();
        for (unsigned p = 0; p <= static_cast<unsigned>(ContinuationPlacement::PostWindows); ++p) {
            const auto mask = std::uint64_t{1} << p;
            if (!(m_placements & mask) || (m_accounted & mask)) continue;
            bool all = true, painted = false;
            for (std::size_t i = 0; i < layers.count; ++i) if (bit(layers.draws[i].placement) == mask) {
                all &= layers.draws[i].done;
                painted |= layers.draws[i].layer.has_value();
            }
            if (all) {
                if (!m_host.account_placement(*m_tick, m_witness, mask, painted ?
                        animation::PlacementResult::Composited : animation::PlacementResult::Skipped) || m_revoke)
                    return false;
                m_accounted |= mask;
            }
        }
        if (!m_accepted && m_accounted == m_placements) {
            if (!m_host.accept_screen_draw(*m_tick, m_witness) || m_revoke) return false;
            m_accepted = true;
        }
        return true;
    }

    ContinuationConsumer::Layers *ContinuationConsumer::select(Paint mode,
        const animation::SubmissionWitness &w) noexcept {
        if (mode == Paint::Candidate) return matching(w) && !m_composed ? &candidate() : nullptr;
        if (mode != Paint::Replay || m_tick || w.output != m_scope.key.output) return nullptr;
        const auto revision = m_host.replay(m_scope, w);
        if (!revision || m_revoke || revision->evidence != w.evidence ||
            revision->revision != committed().revision || !committed().revision.value)
            return nullptr;
        if (m_replay_witness != w) {
            m_replay_witness = w;
            for (std::size_t i = 0; i < committed().count; ++i) committed().draws[i].done = false;
        }
        return &committed();
    }

    bool ContinuationConsumer::plan(Paint mode, const animation::SubmissionWitness &w,
        ContinuationPlacement placement, std::uint64_t token) noexcept {
        Call call(*this);
        if (!call || !valid_placement(placement) || placement == ContinuationPlacement::UnderOwner || !token)
            return false;
        auto *layers = select(mode, w);
        if (!layers) return false;
        bool any = false;
        for (std::size_t i = 0; i < layers->count; ++i)
            any |= layers->draws[i].placement == placement &&
                (mode == Paint::Candidate ? !layers->draws[i].done : layers->draws[i].layer.has_value());
        const auto stage = placement == ContinuationPlacement::PostWallpaper ?
            ContinuationPlanStage::PostWallpaper : ContinuationPlanStage::PostWindows;
        return any && m_host.queue(w, stage, token) && !m_revoke;
    }

    bool ContinuationConsumer::raster(Draw &item, unsigned index, std::uint64_t token) {
        if (!item.geometry.clip.width || !item.geometry.clip.height) return false;
        std::optional<RasterDetail> detail;
        if (RasterDetail::enabled()) detail.emplace(m_witness);
        TailCost cost("consumer_raster", m_witness);
        auto layer = lease(token, item.geometry);
        if (detail) detail->mark(detail->leased);
        if (!layer) return false;
        if (detail) {
            detail->width = layer->width;
            detail->height = layer->height;
        }
        std::optional<OriginalWallpaperRequest> wallpaper_request;
        if (m_wallpaper_original) wallpaper_request.emplace(OriginalWallpaperRequest{
            {m_witness.logical_x, m_witness.logical_y, m_witness.logical_width, m_witness.logical_height}, 0});
        struct RenderCall {
            ContinuationConsumer &self; unsigned index; Clip view; std::string error; RasterDetail *detail;
            const OriginalWallpaperRequest *wallpaper_request = nullptr;
            ContinuationTarget target{};
            std::optional<OriginalWallpaperEvidence> evidence;
            bool invoked = false, wallpaper_invoked = false, ok = false;
            bool render(const ContinuationTarget &target, const EnvironmentInputs *environment) noexcept {
                if (invoked || !target.framebuffer || !target.texture) return false;
                invoked = true;
                if (detail) { detail->invoked = true; detail->framebuffer = target.framebuffer; detail->mark(detail->callback_start); }
                try {
                    const Target private_target{.framebuffer = target.framebuffer, .texture = target.texture,
                        .width = target.width, .height = target.height, .clear_before_render = true, .final_viewport = view};
                    if (detail) { detail->rendered = true; detail->mark(detail->render_start); }
                    ok = self.m_instance.render_continuation(index, private_target, environment, error);
                } catch (...) { ok = false; }
                if (detail) { if (detail->rendered) detail->mark(detail->render_end); detail->mark(detail->callback_end); }
                return ok;
            }
            static bool run_source(void *opaque, const OriginalWallpaperView &source) noexcept {
                auto &c = *static_cast<RenderCall *>(opaque);
                if (c.wallpaper_invoked || !source.texture || source.evidence.witness != c.self.m_witness) return false;
                c.wallpaper_invoked = true; c.evidence = source.evidence;
                EnvironmentInputs env{}; env.original = source.texture; env.original_uv = source.evidence.uv;
                env.output_size = {static_cast<float>(c.self.m_witness.logical_width), static_cast<float>(c.self.m_witness.logical_height)};
                env.output_origin = {static_cast<float>(c.self.m_witness.logical_x), static_cast<float>(c.self.m_witness.logical_y)};
                return c.render(c.target, &env);
            }
            static bool run(void *opaque, const ContinuationTarget &target) noexcept {
                auto &c = *static_cast<RenderCall *>(opaque);
                c.target = target;
                if (c.wallpaper_request) {
                    const bool borrowed = c.self.m_host.with_original_wallpaper(c.self.m_witness,
                        *c.wallpaper_request, &RenderCall::run_source, &c);
                    if (c.wallpaper_invoked) return borrowed && c.ok;
                    if (!borrowed) return c.render(target, nullptr);
                    return false;
                }
                return c.render(target, nullptr);
            }
        } state{*this, index,
            // The guest draws in output pixels. The layer is an upright GL image whose top
            // edge is the footprint's top edge (the geometry is y-down), so the viewport moves
            // the output so that its footprint lands on the image: x by -clip.x, GL y by
            // image height - output height + clip.y.
            {-item.geometry.clip.x,
                static_cast<GLint>(layer->height) - static_cast<GLint>(m_witness.height) + item.geometry.clip.y,
                static_cast<GLsizei>(m_witness.width), static_cast<GLsizei>(m_witness.height)},
            {}, detail ? &*detail : nullptr, wallpaper_request ? &*wallpaper_request : nullptr, {}, std::nullopt};
        if (detail) {
            detail->wrapped = true;
            detail->mark(detail->wrapper_start);
        }
        const bool rendered = m_host.with_layer_target(m_witness, *layer, &RenderCall::run, &state);
        if (detail) detail->mark(detail->wrapper_end);
        if (!rendered || !state.invoked || !state.ok || m_revoke) {
            m_host.release_layer(*layer);
            m_bytes -= std::uint64_t{layer->width} * layer->height * 4;
            return false;
        }
        item.layer = std::move(layer);
        if (state.evidence) {
            item.wallpaper_request = wallpaper_request;
            item.wallpaper_evidence = state.evidence;
        }
        return true;
    }

    bool ContinuationConsumer::paint(Paint mode, Layers &layers, const animation::SubmissionWitness &w,
        ContinuationPlacement placement, std::span<const std::uint64_t> producers, std::uint64_t token,
        animation::WindowId body) {
        bool found = false;
        for (std::size_t i = 0; i < layers.count; ++i) {
            auto &d = layers.draws[i];
            if (d.placement != placement || d.done ||
                (placement == ContinuationPlacement::UnderOwner &&
                    std::find(producers.begin(), producers.end(), d.producer) == producers.end()) ||
                (mode == Paint::Replay && !d.layer)) continue;
            found = true;
            if (d.wallpaper_evidence) {
                if (!d.wallpaper_request) { retire(); return false; }
                if (mode == Paint::Replay) {
                    if (!m_host.original_wallpaper_identity_still_authorized(w, *d.wallpaper_request, *d.wallpaper_evidence)) {
                        retire(); return false;
                    }
                    d.done = true;
                    continue;
                }
                if (!m_host.validate_original_wallpaper(w, *d.wallpaper_request, *d.wallpaper_evidence)) {
                    retire(); return false;
                }
            }
            if ((mode == Paint::Candidate && !raster(d, static_cast<unsigned>(i), token)) || m_revoke ||
                !m_host.begin_paint(w, token, *d.layer) || m_revoke) {
                retire();
                return false;
            }
            d.done = true;
        }
        if (found && body && (!m_host.accept_body(w, body) || m_revoke)) {
            retire();
            return false;
        }
        if (mode == Paint::Candidate && found && !account()) { retire(); return false; }
        return found && !m_revoke;
    }

    bool ContinuationConsumer::draw(Paint mode, const animation::SubmissionWitness &w,
        ContinuationPlacement placement, std::uint64_t token) {
        Call call(*this);
        if (!call || !valid_placement(placement) || placement == ContinuationPlacement::UnderOwner || !token)
            return false;
        auto *layers = select(mode, w);
        return layers && paint(mode, *layers, w, placement, {}, token);
    }
    bool ContinuationConsumer::body(Paint mode, const animation::SubmissionWitness &w,
        animation::WindowId window, std::uint64_t token) {
        Call call(*this);
        if (!call || !window || !token) return false;
        auto *layers = select(mode, w);
        if (!layers) return false;
        std::array<std::uint64_t, animation::ContinuationBroker::MAX_PRODUCERS> producers{};
        const auto count = m_host.resolve_body_tokens(w, window, producers);
        if (!count || *count > producers.size() || !*count || m_revoke) return false;
        return paint(mode, *layers, w, ContinuationPlacement::UnderOwner,
            {producers.data(), *count}, token, window);
    }
    bool ContinuationConsumer::under_pending(const animation::SubmissionWitness &w, animation::WindowId window) noexcept {
        Call call(*this);
        if (!call || !window) return false;
        if (!matching(w) || m_composed) return false;
        const Layers *layers = &candidate();
        std::array<std::uint64_t, animation::ContinuationBroker::MAX_PRODUCERS> producers{};
        const auto count = m_host.resolve_body_tokens(w, window, producers);
        if (!count || !*count || *count > producers.size()) return false;
        for (std::size_t i = 0; i < layers->count; ++i) {
            const auto &d = layers->draws[i];
            if (!d.done && d.placement == ContinuationPlacement::UnderOwner &&
                std::find(producers.begin(), producers.begin() + *count, d.producer) != producers.begin() + *count)
                return true;
        }
        return false;
    }
    bool ContinuationConsumer::fallback(Paint mode, const animation::SubmissionWitness &w,
        std::uint64_t producer, std::uint64_t token) {
        Call call(*this);
        if (!call || !producer || !token) return false;
        auto *layers = select(mode, w);
        return layers && paint(mode, *layers, w, ContinuationPlacement::UnderOwner, {&producer, 1}, token);
    }
    bool ContinuationConsumer::skip(const animation::SubmissionWitness &w,
        ContinuationPlacement placement, std::uint64_t producer) noexcept {
        Call call(*this);
        if (!call || !matching(w) || !valid_placement(placement) || m_composed ||
            (placement != ContinuationPlacement::UnderOwner && producer)) return false;
        bool found = false;
        auto &layers = candidate();
        for (std::size_t i = 0; i < layers.count; ++i) {
            auto &d = layers.draws[i];
            if (d.done || d.placement != placement || (producer && producer != d.producer)) continue;
            if (!m_instance.skip_continuation_draw(i)) { retire(); return false; }
            d.done = found = true;
        }
        if (found && !account()) { retire(); return false; }
        return found && !m_revoke;
    }

    bool ContinuationConsumer::composed(const animation::CompositionReceipt &receipt) noexcept {
        Call call(*this);
        if (!call || !matching(receipt.witness) || receipt.evidence != receipt.witness.evidence ||
            !m_accepted || m_composed) return false;
        m_composed = true;
        m_commit_id = receipt.commit_id;
        return true;
    }
    bool ContinuationConsumer::commit_queued(const animation::SubmissionWitness &w, std::uint64_t id) noexcept {
        Call call(*this);
        if (!call || !matching(w) || !m_composed || m_commit_id || !id) return false;
        m_commit_id = id;
        return true;
    }
    bool ContinuationConsumer::result(const animation::CommitReceipt &receipt,
        std::optional<animation::ScreenRevision> broker_committed) noexcept {
        Call call(*this);
        if (!call || !matching(receipt.witness) || receipt.evidence != receipt.witness.evidence ||
            !m_composed || !m_commit_id || receipt.commit_id != *m_commit_id) return false;
        if (!receipt.success || !broker_committed || *broker_committed != m_tick->revision) {
            retire(); return false;
        }
        auto &layers = candidate();
        for (std::size_t i = 0; i < layers.count; ++i) if (layers.draws[i].layer) {
            if (!m_host.promote_layer(m_witness, *layers.draws[i].layer) || m_revoke) {
                retire(); return false;
            }
            layers.draws[i].layer->state = ContinuationLayerState::Committed;
        }
        if (!m_instance.accept_continuation(m_tick->revision.value) || m_revoke) { retire(); return false; }
        release_layers(committed());
        if (m_revoke) return false;
        m_committed = 1 - m_committed;
        m_tick.reset(); m_commit_id.reset(); m_accepted = m_composed = false;
        m_replay_witness = {};
        return true;
    }
} // namespace hyprimate::shader
