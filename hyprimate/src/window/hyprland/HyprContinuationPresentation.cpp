#include "HyprContinuationPresentation.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "gl/CompositorContext.hpp"
#include "shader/ContinuationConsumer.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"
#include "window/hyprland/HyprContinuationOutput.hpp"

using namespace hyprimate;
using namespace hyprimate::animation;

using namespace hyprimate::shader;

namespace {
#ifdef HYPRIMATE_DIAGNOSTICS
    unsigned long long monotonic_ns() noexcept {
        return static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
#endif

    bool valid_witness(const SubmissionWitness &w) noexcept {
        if (w.evidence == ContinuationEvidence::Stock)
            return w.output.monitor && w.output.incarnation && w.serial && w.model_frame && w.stock_token &&
                w.regular_workspace && w.width && w.height && w.transform <= 7 && !w.exclusion_epoch &&
                std::isfinite(w.logical_x) && std::isfinite(w.logical_y) &&
                std::isfinite(w.logical_width) && std::isfinite(w.logical_height) &&
                std::isfinite(w.scale) && w.scale > 0 && w.logical_width > 0 && w.logical_height > 0 &&
                w.time != Clock::time_point{};
        return w.output.monitor && w.output.incarnation && w.serial && w.model_frame && w.exclusion_epoch &&
            w.physical_output && w.swapchain && w.buffer && w.renderbuffer && w.regular_workspace &&
            w.scene_resources && w.context && w.backend && w.egl_owner && w.primary_pass &&
            w.main_fb && w.main_color && w.out_fb && w.width && w.height && w.transform <= 7 &&
            std::isfinite(w.logical_x) && std::isfinite(w.logical_y) &&
            std::isfinite(w.logical_width) && std::isfinite(w.logical_height) &&
            std::isfinite(w.logical_x + w.logical_width) && std::isfinite(w.logical_y + w.logical_height) &&
            std::isfinite(w.scale) && w.scale > 0 && w.logical_width > 0 && w.logical_height > 0 &&
            w.time != Clock::time_point{};
    }

    bool visible(const ScopedContinuation &s, const SubmissionWitness &w) noexcept {
        return s.key.output == w.output && s.key.prepared_generation &&
            ((s.scope.kind == ScopeKind::Pinned && !s.scope.workspace) ||
             (s.scope.kind == ScopeKind::Regular && s.scope.workspace && s.scope.workspace == w.regular_workspace) ||
             (s.scope.kind == ScopeKind::Special && s.scope.workspace && s.scope.workspace == w.special_workspace));
    }
}

CHyprContinuationPresentation::Scope::Scope(
    CHyprContinuationOutput &output, ScopedContinuation scope, std::shared_ptr<WindowProgram> p)
    : id(scope), program(std::move(p)), consumer(output, scope) {}

struct CHyprContinuationPresentation::Dispatch {
    CHyprContinuationPresentation &self;
    explicit Dispatch(CHyprContinuationPresentation &driver) noexcept : self(driver) { ++self.m_dispatch_depth; }
    ~Dispatch() {
        if (!--self.m_dispatch_depth) self.drain();
    }
};

CHyprContinuationPresentation::CHyprContinuationPresentation(CHyprContinuationOutput &output) noexcept
    : m_output(output) {}

CHyprContinuationPresentation::~CHyprContinuationPresentation() {
    Dispatch dispatch{*this};
    m_stopping = true;
    for (auto &s : m_scopes) if (s) {
        if (auto *submission = find_output(s->id.key.output.monitor);
            submission && submission->witness.output == s->id.key.output)
            submission->clean = true;
        retire(*s);
    }
}

bool CHyprContinuationPresentation::supports(const ContinuationDeclaration &d) const noexcept {
    const bool body = m_output.body_witness();
    const auto under = std::uint64_t{1} << static_cast<unsigned>(ContinuationPlacement::UnderOwner);
    const auto post = std::uint64_t{1} << static_cast<unsigned>(ContinuationPlacement::PostWindows);
    const auto post_wallpaper = std::uint64_t{1} << static_cast<unsigned>(ContinuationPlacement::PostWallpaper);
    if (d.version != 1 || d.diagnostic_only) return false;
    if (d.wallpaper == ContinuationWallpaper::Original)
        return !body && m_output.stock_profile() && m_output.scoped_observation_capture_exclusion() &&
            d.ingress == PublicationKind::ApprovedPrepaintObservation &&
            d.observation_scope == ContinuationObservationScope::CurrentOutput &&
            d.limits.placements == post_wallpaper && d.slices.size() == 1 &&
            d.slices.front().placement == ContinuationPlacement::PostWallpaper;
    if (d.ingress == PublicationKind::ApprovedPrepaintObservation)
        return !body && m_output.scoped_observation_capture_exclusion() &&
            d.observation_scope == ContinuationObservationScope::CurrentOutput &&
            d.limits.placements == post && d.slices.size() == 1 &&
            d.slices.front().placement == ContinuationPlacement::PostWindows;
    if (d.ingress != PublicationKind::AcceptedOwnerDraw) return false;
    // Stock: PostWallpaper and PostWindows are drawn; UnderOwner is declared but always skipped.
    if (!body && m_output.stock_profile())
        return (d.limits.placements == post && d.slices.size() == 1 &&
                d.slices.front().placement == ContinuationPlacement::PostWindows) ||
            (d.limits.placements == (under | post) && d.slices.size() == 2 &&
             d.slices[0].placement == ContinuationPlacement::UnderOwner &&
             d.slices[1].placement == ContinuationPlacement::PostWindows);
    if (!body) return d.limits.placements == post && d.slices.size() == 1 &&
        d.slices.front().placement == ContinuationPlacement::PostWindows;
    return (d.limits.placements == under && d.slices.size() == 1 &&
            d.slices.front().placement == ContinuationPlacement::UnderOwner) ||
        (d.limits.placements == (under | post) && d.slices.size() == 2 &&
         d.slices[0].placement == ContinuationPlacement::UnderOwner &&
         d.slices[1].placement == ContinuationPlacement::PostWindows);
}

CHyprContinuationPresentation::Submission *CHyprContinuationPresentation::find_output(std::uint64_t monitor) noexcept {
    for (auto &s : m_submissions) if (s.phase != Phase::Idle && s.witness.output.monitor == monitor) return &s;
    return nullptr;
}
CHyprContinuationPresentation::Submission *CHyprContinuationPresentation::find_submission(const SubmissionWitness &w) noexcept {
    auto *s = find_output(w.output.monitor);
    return s && s->witness == w ? s : nullptr;
}
bool CHyprContinuationPresentation::has_scope(OutputEpoch output) const noexcept {
    for (const auto &s : m_scopes) if (s && !s->drop && s->id.key.output == output) return true;
    return false;
}
void CHyprContinuationPresentation::retire(Scope &s) noexcept {
    if (s.drop) return;
    s.drop = true;
    const gl::ScopedCompositorContext context{*s.program->owner};
    if (context) s.consumer.retire();
    else s.consumer.abandon();
}
bool CHyprContinuationPresentation::retire_output(OutputEpoch output) noexcept {
    bool found = false;
    for (auto &s : m_scopes) if (s && !s->drop && s->id.key.output == output) {
        found = true;
        retire(*s);
    }
    return found;
}
void CHyprContinuationPresentation::drain() noexcept {
    if (m_dispatch_depth) return;
    // retire_scope and require_clean can synchronously revoke the output. Retain
    // every Scope until all nested driver and consumer calls have returned.
    ++m_dispatch_depth;
    for (;;) {
        bool removed = false;
        for (auto &s : m_scopes) if (s && s->drop) {
            auto old = std::move(s);
            const gl::ScopedCompositorContext context{*old->program->owner};
            if (!context) old->consumer.abandon();
            old.reset();
            removed = true;
        }
        bool cleaned = false;
        for (auto &s : m_submissions) if (s.clean) {
            s.clean = false;
            if (valid_witness(s.witness)) m_output.require_clean(s.witness);
            cleaned = true;
        }
        if (!removed && !cleaned) break;
    }
    for (auto &s : m_submissions) if (s.phase == Phase::Revoked) s = {};
    --m_dispatch_depth;
}

void CHyprContinuationPresentation::on_acquired(const SubmissionWitness &w, Admission admission) noexcept {
    Dispatch dispatch{*this};
    if (m_stopping || !valid_witness(w) || !(admission.fence_available || admission.stock_available) ||
        admission.collect == admission.full_repair) return;
    auto *slot = find_output(w.output.monitor);
    if (slot && slot->phase != Phase::Revoked) {
        if (slot->witness == w) return;
        // A new admission cannot inherit an unfinished transaction or an old epoch.
        if (slot->phase != Phase::Settled) {
            retire_output(slot->witness.output);
            slot->clean = true;
            return;
        }
        if (slot->witness.output != w.output) retire_output(slot->witness.output);
    }
    if (!slot) for (auto &candidate : m_submissions) if (candidate.phase == Phase::Idle) { slot = &candidate; break; }
    if (!slot) return;
    *slot = {.witness = w, .phase = admission.collect ? Phase::Acquired : Phase::Revoked};
}

void CHyprContinuationPresentation::on_plan(const SubmissionWitness &w, ContinuationPlanStage stage) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(w);
    const bool initial = submission && submission->phase == Phase::Acquired;
    const bool second_stage = submission && submission->phase == Phase::Planned &&
        stage == ContinuationPlanStage::PostWindows && submission->post_wallpaper_planned &&
        !submission->post_windows_planned;
    if (m_stopping || !submission || (stage != ContinuationPlanStage::PostWallpaper &&
        stage != ContinuationPlanStage::PostWindows) || (!initial && !second_stage) ||
        (stage == ContinuationPlanStage::PostWallpaper ? submission->post_wallpaper_planned :
            submission->post_windows_planned)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (m_output.stock_profile())
            std::fprintf(stderr, "[hyprimate] stock continuation denied: on_plan submission=%d phase=%d\n",
                int(submission != nullptr), submission ? int(submission->phase) : -1);
#endif
        return;
    }
    if (stage == ContinuationPlanStage::PostWallpaper) submission->post_wallpaper_planned = true;
    else submission->post_windows_planned = true;
    submission->phase = Phase::Planned;
    std::array<CHyprContinuationOutput::ReadyScope, MAX_SCOPES> ready{};
    const auto count = m_output.ready_scopes(w, ready);

    const bool body = m_output.body_witness();
    if (count > ready.size() || (body && count > 1)) {
        if (body) std::fprintf(stderr, "hyprimate continuation body denied output=%llu incarnation=%llu submission=%llu exclusion=%llu reason=ambiguous_scope\n",
            static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch));
        retire_output(w.output); submission->clean = true; return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto &r = ready[i];
        if (!visible(r.scope, w) || !r.program || !r.program->owner) {
            retire_output(w.output); submission->clean = true; return;
        }
        const auto &declarations = r.program->program.package().continuations;
        if (r.scope.key.declaration >= declarations.size() || !supports(declarations[r.scope.key.declaration])) {
            retire_output(w.output);
            submission->clean = true;
            return;
        }
        for (std::size_t j = 0; j < i; ++j) if (ready[j].scope == r.scope) {
            retire_output(w.output); submission->clean = true; return;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (submission->phase != Phase::Planned) return;
        auto &r = ready[i];
        const auto &declarations = r.program->program.package().continuations;
        if (r.scope.key.declaration >= declarations.size()) continue;
        const bool wallpaper = declarations[r.scope.key.declaration].wallpaper == ContinuationWallpaper::Original;
        if (wallpaper != (stage == ContinuationPlanStage::PostWallpaper)) continue;
        Scope *scope = nullptr;
        for (auto &s : m_scopes) if (s && !s->drop && s->id == r.scope) { scope = s.get(); break; }
        if (scope && scope->program != r.program) { retire(*scope); submission->clean = true; return; }
        if (!scope) {
            for (auto &s : m_scopes) if (!s) {
                try { s = std::make_unique<Scope>(m_output, r.scope, r.program); }
                catch (...) { submission->clean = true; return; }
                scope = s.get();
                break;
            }
        }
        if (!scope) { submission->clean = true; return; }
        scope->witness = w;
        scope->attempted = true;
        scope->composed = scope->drawn = scope->post_drawn = false;
        scope->token = scope->post_token = 0;
        scope->post_placement = stage == ContinuationPlanStage::PostWallpaper ?
            ContinuationPlacement::PostWallpaper : ContinuationPlacement::PostWindows;
        const gl::ScopedCompositorContext context{*scope->program->owner};
        if (!context) { retire(*scope); submission->clean = true; return; }
        try {
            std::string error;
            if (!scope->consumer.begin(scope->program->program, w, true, error) || scope->drop) {
#ifdef HYPRIMATE_DIAGNOSTICS
                if (m_output.stock_profile())
                    std::fprintf(stderr, "[hyprimate] stock continuation denied: consumer begin failed drop=%d error=%s\n",
                        int(scope->drop), error.c_str());
#endif
                retire(*scope); submission->clean = true; return;
            }
            if (!body && m_output.stock_profile() &&
                scope->consumer.has_candidate_placement(ContinuationPlacement::UnderOwner)) {
                // Stock: each owner's under-owner element was queued ahead of its window at
                // RENDER_PRE_WINDOW. Its draw dispatches to on_body; leftovers are skipped in on_end.
                if (m_next_token == std::numeric_limits<std::uint64_t>::max()) {
                    retire(*scope); submission->clean = true; return;
                }
                scope->token = ++m_next_token;
                if (!m_output.plan_body(w, scope->id, scope->token)) {
                    retire(*scope); submission->clean = true; return;
                }
            } else if (body && scope->consumer.has_candidate_placement(ContinuationPlacement::UnderOwner) &&
                m_output.detached_scope(scope->id)) {
                if (!scope->consumer.skip(w, ContinuationPlacement::UnderOwner)) {
                    retire(*scope); submission->clean = true; return;
                }
            } else if (body && scope->consumer.has_candidate_placement(ContinuationPlacement::UnderOwner)) {
                if (m_next_token == std::numeric_limits<std::uint64_t>::max()) {
                    retire(*scope); submission->clean = true; return;
                }
                scope->token = ++m_next_token;
                if (!m_output.plan_body(w, scope->id, scope->token)) {
                    retire(*scope); submission->clean = true; return;
                }
            }
            if (scope->consumer.has_candidate_placement(scope->post_placement)) {
                if (m_next_token == std::numeric_limits<std::uint64_t>::max()) {
                    retire(*scope); submission->clean = true; return;
                }
                scope->post_token = ++m_next_token;
                if (!scope->consumer.plan(ContinuationConsumer::Paint::Candidate, w,
                        scope->post_placement, scope->post_token)) {
                    retire(*scope); submission->clean = true; return;
                }
            }
            if (scope->consumer.retired()) { retire(*scope); submission->clean = true; return; }
        } catch (...) {
            retire(*scope); submission->clean = true; return;
        }
    }
}

void CHyprContinuationPresentation::on_body(const SubmissionWitness &w, WindowId owner) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(w);
    const bool stock = m_output.stock_profile();
    if ((!m_output.body_witness() && !stock) || !submission || submission->phase != Phase::Planned) return;
    // The fence dispatches its one authorized physical BODY opportunity. The stock host
    // dispatches one element per owner window; each paints only that owner's draws.
    for (auto &s : m_scopes) {
        if (!s || s->drop || !s->attempted || s->witness != w || !s->token || (!stock && s->drawn)) continue;
        const gl::CurrentCompositorContext context;
        if (stock && !s->consumer.under_pending(w, owner)) continue;
        bool painted = false;
        if (context && s->program->owner->ensure_current(context)) try {
            painted = s->consumer.body(ContinuationConsumer::Paint::Candidate, w, owner, s->token);
        } catch (...) {}
        if (!painted || s->drop) { retire(*s); submission->clean = true; return; }
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] continuation draw placement=under_owner owner=%llu output=%llu incarnation=%llu submission=%llu generation=%llu declaration=%u\n",
            static_cast<unsigned long long>(owner), static_cast<unsigned long long>(w.output.monitor),
            static_cast<unsigned long long>(w.output.incarnation), static_cast<unsigned long long>(w.serial),
            static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration));
#endif
        s->drawn = true;
        if (!stock) return;
    }
}

void CHyprContinuationPresentation::on_end(const SubmissionWitness &w) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(w);
    if (!m_output.stock_profile() || !submission || submission->phase != Phase::Planned) return;
    // Under-owner draws whose owner element did not run (the owner was not drawn this frame)
    // are positively skipped, never retimed; the host detaches that owner next.
    for (auto &s : m_scopes) {
        if (!s || s->drop || !s->attempted || s->witness != w || !s->token) continue;
        const gl::ScopedCompositorContext context{*s->program->owner};
        if (!context) { retire(*s); submission->clean = true; return; }
        try { (void)s->consumer.skip(w, ContinuationPlacement::UnderOwner); } catch (...) { retire(*s); }
        if (s->drop || s->consumer.retired()) { retire(*s); submission->clean = true; return; }
    }
}

void CHyprContinuationPresentation::on_draw(const SubmissionWitness &w, std::uint64_t token,
    std::span<const Box>) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(w);
    if (!submission || submission->phase != Phase::Planned || !token) return;
    for (auto &item : m_scopes) {
        auto *s = item.get();
        if (!s || s->drop || !s->attempted || s->witness != w || s->post_token != token || s->post_drawn) continue;
        s->post_drawn = true;
        const gl::ScopedCompositorContext context{*s->program->owner};
        bool painted = false;
        if (context) try {
            painted = s->consumer.draw(ContinuationConsumer::Paint::Candidate, w, s->post_placement, token);
        } catch (...) {}
        if (!painted || s->drop) { retire(*s); submission->clean = true; return; }
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] continuation draw placement=%s output=%llu incarnation=%llu submission=%llu generation=%llu declaration=%u monotonic_ns=%llu\n",
            s->post_placement == ContinuationPlacement::PostWallpaper ? "post_wallpaper" : "post_windows",
            static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(s->id.key.prepared_generation),
            unsigned(s->id.key.declaration), monotonic_ns());
#endif
        if (!s->reported_draw) {
            std::fprintf(stderr, "hyprimate continuation candidate painted output=%llu incarnation=%llu submission=%llu token=%llu generation=%llu declaration=%u\n",
                static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
                static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(token),
                static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration));
            s->reported_draw = true;
        }
        return;
    }
}

void CHyprContinuationPresentation::on_composed(const CompositionReceipt &receipt) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(receipt.witness);
    if (!submission || (submission->phase != Phase::Planned && submission->phase != Phase::Acquired)) return;
    submission->phase = Phase::Composed;
    submission->commit_id = receipt.commit_id;
    for (auto &s : m_scopes) if (s && !s->drop && s->attempted && s->witness == receipt.witness)
        s->composed = s->consumer.composed(receipt);
}
void CHyprContinuationPresentation::on_queued(const SubmissionWitness &w, std::uint64_t id) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(w);
    if (!submission || submission->phase != Phase::Composed || submission->commit_id || !id) return;
    submission->commit_id = id;
    for (auto &s : m_scopes) if (s && !s->drop && s->attempted && s->witness == w && s->composed)
        if (!s->consumer.commit_queued(w, id)) s->composed = false;
}
void CHyprContinuationPresentation::on_result(const CommitReceipt &receipt) noexcept {
    Dispatch dispatch{*this};
    auto *submission = find_submission(receipt.witness);
    if (!submission || submission->phase != Phase::Composed || !submission->commit_id ||
        *submission->commit_id != receipt.commit_id) {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (m_output.stock_profile())
            std::fprintf(stderr, "[hyprimate] stock continuation denied: on_result submission=%d phase=%d commit=%d\n",
                int(submission != nullptr), submission ? int(submission->phase) : -1,
                int(submission && submission->commit_id.has_value()));
#endif
        return;
    }
    bool failed = false, terminal = false;
    for (auto &s : m_scopes) {
        if (submission->phase != Phase::Composed) return;
        if (!s || s->drop || !s->attempted || s->witness != receipt.witness) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (s && m_output.stock_profile())
                std::fprintf(stderr, "[hyprimate] stock continuation denied: on_result skips scope drop=%d attempted=%d same=%d\n",
                    int(s->drop), int(s->attempted), int(s->witness == receipt.witness));
#endif
            continue;
        }
        const auto revision = m_output.committed_revision(s->id, receipt);
        const gl::ScopedCompositorContext context{*s->program->owner};
        const bool promoted = context && s->consumer.result(receipt, revision);
#ifdef HYPRIMATE_DIAGNOSTICS
        if (m_output.stock_profile() && !promoted)
            std::fprintf(stderr, "[hyprimate] stock continuation denied: result not promoted context=%d revision=%d\n",
                int(bool(context)), int(revision.has_value()));
#endif
        if (!promoted || s->drop) {
            retire(*s);
            failed = true;
            continue;
        }
        s->attempted = false;
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] continuation result promoted output=%llu incarnation=%llu submission=%llu commit=%llu generation=%llu declaration=%u monotonic_ns=%llu\n",
            static_cast<unsigned long long>(receipt.witness.output.monitor),
            static_cast<unsigned long long>(receipt.witness.output.incarnation),
            static_cast<unsigned long long>(receipt.witness.serial), static_cast<unsigned long long>(receipt.commit_id),
            static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration), monotonic_ns());
#endif
        if (m_output.body_witness()) {
            std::fprintf(stderr, "hyprimate continuation body committed output=%llu incarnation=%llu submission=%llu exclusion=%llu token=%llu revision=%llu generation=%llu declaration=%u commit_id=%llu\n",
                static_cast<unsigned long long>(receipt.witness.output.monitor),
                static_cast<unsigned long long>(receipt.witness.output.incarnation),
                static_cast<unsigned long long>(receipt.witness.serial),
                static_cast<unsigned long long>(receipt.witness.exclusion_epoch),
                static_cast<unsigned long long>(s->token), static_cast<unsigned long long>(revision->value),
                static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration),
                static_cast<unsigned long long>(receipt.commit_id));
        } else if (!s->reported_commit) {
            std::fprintf(stderr, "hyprimate continuation committed output=%llu incarnation=%llu submission=%llu revision=%llu generation=%llu declaration=%u\n",
                static_cast<unsigned long long>(receipt.witness.output.monitor),
                static_cast<unsigned long long>(receipt.witness.output.incarnation),
                static_cast<unsigned long long>(receipt.witness.serial),
                static_cast<unsigned long long>(revision->value),
                static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration));
            s->reported_commit = true;
        }
        if (!m_output.retained_work(s->id)) {
#ifdef HYPRIMATE_DIAGNOSTICS
            m_output.report_sealed_complete(s->id);
#endif
            retire(*s);
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] continuation terminal output=%llu incarnation=%llu generation=%llu declaration=%u retired=%u\n",
                static_cast<unsigned long long>(s->id.key.output.monitor),
                static_cast<unsigned long long>(s->id.key.output.incarnation),
                static_cast<unsigned long long>(s->id.key.prepared_generation), unsigned(s->id.key.declaration),
                unsigned(s->consumer.retired()));
#endif
            terminal = true;
        }
    }
    if (submission->phase != Phase::Composed) return;
    if (failed || (terminal && !has_scope(receipt.witness.output))) submission->clean = true;
    submission->phase = Phase::Settled;
}
void CHyprContinuationPresentation::on_revoked(const SubmissionWitness &w) noexcept {
    Dispatch dispatch{*this};
    if (!valid_witness(w)) return;
    retire_output(w.output);
    if (auto *submission = find_output(w.output.monitor); submission && submission->witness.output == w.output) {
        submission->phase = Phase::Revoked;
        submission->clean = false;
    }
}
void CHyprContinuationPresentation::on_scope_revoked(const ScopedContinuation &scope) noexcept {
    Dispatch dispatch{*this};
    for (auto &s : m_scopes) if (s && !s->drop && s->id == scope) {
        retire(*s);
        return;
    }
}
