#include "HyprContinuationOutputImpl.hpp"


using namespace hyprimate::animation;

#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
namespace {
    class CBodyDrawState {
      public:
        explicit CBodyDrawState(Render::CRenderContext &ctx)
            : m_context(ctx), m_backend(*Render::GL::g_pHyprOpenGL), m_bindings{Render::GL::g_pHyprOpenGL},
              m_draw(ctx.saveDrawState()), m_scissor_enabled(glIsEnabled(GL_SCISSOR_TEST)),
              m_blend_enabled(m_backend.blendEnabled()) {
            glGetIntegerv(GL_SCISSOR_BOX, m_scissor.data());
            glGetIntegerv(GL_BLEND_SRC_RGB, &m_blend_src);
            glGetIntegerv(GL_BLEND_DST_RGB, &m_blend_dst);
            glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blend_src_alpha);
            glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blend_dst_alpha);
            glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_equation_rgb);
            glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_equation_alpha);
            if (m_equation_rgb != GL_FUNC_ADD || m_equation_alpha != GL_FUNC_ADD)
                glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
            m_backend.blend(true);
            if (m_blend_src_alpha != GL_ONE || m_blend_dst_alpha != GL_ONE_MINUS_SRC_ALPHA)
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        }

        ~CBodyDrawState() {
            m_backend.scissor(m_context, m_scissor[0], m_scissor[1], m_scissor[2], m_scissor[3], false);
            if (!m_scissor_enabled) m_backend.disableScissor();
            m_backend.blend(m_blend_enabled);
            // Keep the native RGB cache synchronized, including uncommon
            // callers that entered with separate alpha factors.
            m_backend.blendFunc(static_cast<GLenum>(m_blend_src), static_cast<GLenum>(m_blend_dst));
            if (m_blend_src_alpha != m_blend_src || m_blend_dst_alpha != m_blend_dst)
                glBlendFuncSeparate(static_cast<GLenum>(m_blend_src), static_cast<GLenum>(m_blend_dst),
                    static_cast<GLenum>(m_blend_src_alpha), static_cast<GLenum>(m_blend_dst_alpha));
            if (m_equation_rgb != GL_FUNC_ADD || m_equation_alpha != GL_FUNC_ADD)
                glBlendEquationSeparate(static_cast<GLenum>(m_equation_rgb), static_cast<GLenum>(m_equation_alpha));
            // Leave the native program bound: useShader owns its cached identity.
        }

      private:
        Render::CRenderContext &m_context;
        Render::GL::CHyprOpenGLImpl &m_backend;
        Render::GL::CFramebufferBindingGuard m_bindings;
        decltype(m_context.saveDrawState()) m_draw;
        bool m_scissor_enabled, m_blend_enabled;
        std::array<GLint, 4> m_scissor{};
        GLint m_blend_src = GL_ONE, m_blend_dst = GL_ZERO;
        GLint m_blend_src_alpha = GL_ONE, m_blend_dst_alpha = GL_ZERO;
        GLint m_equation_rgb = GL_FUNC_ADD, m_equation_alpha = GL_FUNC_ADD;
    };
}
#endif


#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
void CHyprContinuationOutput::Impl::event(const Event &event) {
    using E = Render::Continuation::eEvent;
    using R = Render::Continuation::eResult;
    using Mode = Render::Continuation::eCommitMode;
    const auto monitor = event.monitor.lock();
    if (!monitor) return;
    const auto monitor_id = port.monitor_identity(monitor);
    if (!monitor_id) return;
    const OutputEpoch epoch{monitor_id, event.submission.incarnation};
#if defined(HYPRIMATE_HAS_SCENE_CAPTURE_FENCE) && defined(HYPRIMATE_CONTINUATION_WITNESS)
    if (event.kind == E::ACQUIRED || event.kind == E::REVOKED || event.kind == E::COMPOSED ||
        event.kind == E::RESULT)
        scene_crop.clear();
#endif

    if (event.kind == E::ACQUIRED) {
        if ((!event.admitted && !event.fullRepair) || !event.submission.incarnation || !event.submission.serial ||
            !event.submission.epoch || !event.submission.output || !event.submission.swapchain ||
            !event.submission.buffer || !event.submission.renderbuffer || !event.submission.resources ||
            !event.submission.scene || !event.submission.context || !event.submission.backend ||
            !event.submission.eglDisplay || !event.submission.eglContext || !event.submission.pass ||
            !event.submission.mainFB || !event.submission.mainColor || !event.submission.outFB) return;
        const Frame *frame = nullptr;
        for (const auto &item : frames) if (item.monitor.lock() == monitor) { frame = &item; break; }
        if (!frame || !frame->stamp.frame || frame->stamp.monitor != monitor_id) return;
        for (auto &old : outputs) {
            if (!old.used || old.witness.output.monitor != monitor_id ||
                old.witness.output.incarnation >= epoch.incarnation) continue;
            broker.revoke_output(old.witness.output);
            for (auto &sample : worker_samples)
                if (sample.token && sample.stamp.monitor == monitor_id) cancel_sample(sample);
            for (auto &item : pending) if (item.used && item.owner_proven && item.stamp.monitor == monitor_id) {
                broker.revoke_staged(item.staged);
                item = {};
            }
            if (old.active) revoke_admission(old);
            if (!old.composed && !broker.erase_debt(old.witness.output)) old = {};
        }
        auto *output = find_epoch(epoch);
        bool created = false;
        if (!output) {
            for (auto &item : outputs) if (!item.used) {
                item.used = true; item.monitor = event.monitor;
                for (auto &id : item.stable) id = identity();
                output = &item;
                created = true;
                break;
            }
        }
        if (!output) return;
        if (output->active || output->composed || std::ranges::any_of(output->stable, [](auto id) { return !id; })) {
            if (created) *output = {};
            return;
        }
        const auto &native = event.submission;
        SubmissionWitness witness{
            .output = epoch, .serial = native.serial, .model_frame = frame->stamp.frame,
            .exclusion_epoch = native.epoch,
            .physical_output = output->stable[0], .swapchain = output->stable[1],
            .buffer = identity(), .renderbuffer = identity(),
            .regular_workspace = port.workspace_identity(monitor->m_activeWorkspace),
            .special_workspace = port.workspace_identity(monitor->m_activeSpecialWorkspace),
            .scene_resources = output->stable[2], .context = output->stable[3],
            .backend = output->stable[4], .egl_owner = output->stable[5],
            .primary_pass = output->stable[6], .main_fb = identity(), .main_color = identity(), .out_fb = identity(),
            .logical_x = monitor->m_position.x, .logical_y = monitor->m_position.y,
            .logical_width = monitor->m_size.x, .logical_height = monitor->m_size.y, .scale = native.scale,
            .width = native.width, .height = native.height, .transform = static_cast<std::uint8_t>(native.transform),
            .time = frame->stamp.now,
        };
        if (!broker.acquire_submission(witness, {.collect = event.admitted, .full_repair = event.fullRepair, .fence_available = true})) {
            if (created) *output = {};
            return;
        }
        output->native = native; output->witness = witness; output->active = true;
        output->commit_mode = Mode::NONE;
        const bool work = event.admitted &&
            std::ranges::any_of(scopes, [&](const auto &scope) { return scope && broker.scope_needs_tick(*scope, witness); });
        output->full_damage = work && event.context && api->requestFullDamage(plugin, *event.context, native);
        if (work && !output->full_damage) {
            revoke_admission(*output);
            api->invalidate(plugin, event.monitor);
            return;
        }
        if (callbacks) {
            const auto admitted = Admission{.collect = event.admitted, .full_repair = event.fullRepair, .fence_available = true};
            callbacks->on_acquired(witness, admitted);
        }
        if (!installed || !output->active || output->witness != witness) return;

        if (!event.admitted) return;
        for (auto &item : pending) {
            if (!item.used || !item.approved || item.sample.model_frame != witness.model_frame ||
                item.stamp.monitor != monitor_id || item.staged.kind != PublicationKind::ApprovedPrepaintObservation)
                continue;
            if (refuse_sealed_observation(item)) continue;
            const auto same_box = [](const hyprimate::Box &a, const hyprimate::Box &b) {
                return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
            };
            ScopeKey scope{};
            bool valid = port.session_unlocked();
            bool security_revoked = !valid;
            if (item.retained) {
                const auto now = port.continuation_close_facts(item.fadeout.fadeout);
                const auto privacy = port.owner_privacy(item.window);
                security_revoked |= privacy.state == OwnerPrivacyState::Unknown || privacy.protected_owner ||
                    (now && now->no_screen_share);
#ifdef HYPRIMATE_DIAGNOSTICS
                if (valid && now && now->alive && now->image_available && now->no_screen_share) {
                    const auto *decl = declaration(item.staged.producer.prepared_generation, item.staged.declaration);
                    if (decl && decl->observation_scope == hyprimate::shader::ContinuationObservationScope::CurrentOutput)
                        SCOPED_RECEIPT("scoped observation denied reason=protected");
                }
#endif
                const auto &before = item.fadeout;
                valid = valid && now && now->alive && now->image_available && !now->no_screen_share &&
                    now->continuation_owner && before.continuation_owner &&
                    *now->continuation_owner == *before.continuation_owner &&
                    now->continuation_owner->unambiguous && now->continuation_owner->window == item.window &&
                    close_producer(*now->continuation_owner, item.staged.producer) &&
                    now->monitor == before.monitor && now->workspace == before.workspace &&
                    now->workspace_bound == before.workspace_bound && now->scale == before.scale &&
                    now->blurred == before.blurred && now->pre_blur == before.pre_blur &&
                    now->pre_blur_info == before.pre_blur_info && same_box(now->native_box, before.native_box) &&
                    now->image_size.x == before.image_size.x && now->image_size.y == before.image_size.y;
                if (valid) scope = now->continuation_owner->scope;
            } else {
                const auto now = port.observe_id(item.window);
                security_revoked |= now && now->no_screen_share;
#ifdef HYPRIMATE_DIAGNOSTICS
                if (valid && now && now->mapped && !now->hidden && now->no_screen_share) {
                    const auto *decl = declaration(item.staged.producer.prepared_generation, item.staged.declaration);
                    if (decl && decl->observation_scope == hyprimate::shader::ContinuationObservationScope::CurrentOutput)
                        SCOPED_RECEIPT("scoped observation denied reason=protected");
                }
#endif
                const auto &before = item.observation;
                valid = valid && now && now->mapped && !now->hidden && !now->no_screen_share && now->workspace_visible &&
                    !now->workspace_moving && now->window == before.window && now->monitor == before.monitor &&
                    now->workspace == before.workspace && now->pinned == before.pinned && now->scale == before.scale &&
                    same_box(now->body, before.body) && same_box(now->capture, before.capture) &&
                    same_box(now->screen, before.screen) && now->workspace_offset.x == before.workspace_offset.x &&
                    now->workspace_offset.y == before.workspace_offset.y && now->floating_offset.x == before.floating_offset.x &&
                    now->floating_offset.y == before.floating_offset.y;
                if (valid) {
                    if (now->pinned) scope = {ScopeKind::Pinned, 0};
                    else if (now->workspace && now->workspace == witness.special_workspace) scope = {ScopeKind::Special, now->workspace};
                    else scope = {ScopeKind::Regular, now->workspace};
                }
            }
            if (!valid) {
                if (security_revoked || item.geometry.completed) broker.revoke_producer(item.staged.producer);
                else broker.discard_staged(item.staged);
                item = {}; continue;
            }
            if ((scope.kind == ScopeKind::Regular && scope.workspace != witness.regular_workspace) ||
                (scope.kind == ScopeKind::Special && scope.workspace != witness.special_workspace) ||
                (scope.kind != ScopeKind::Pinned && !scope.workspace)) {
                broker.discard_staged(item.staged);
                if (item.geometry.completed) broker.revoke_producer(item.staged.producer);
                item = {}; continue;
            }

            const auto *decl = declaration(item.staged.producer.prepared_generation, item.staged.declaration);
            const bool current_only = decl &&
                decl->observation_scope == hyprimate::shader::ContinuationObservationScope::CurrentOutput;
            const auto overlaps = current_only ? port.monitors_overlapping(item.geometry.footprint) : decltype(port.monitors_overlapping(item.geometry.footprint)){};
            if (current_only && !current_output_footprint(item.geometry.footprint, witness, overlaps)) {
#ifdef HYPRIMATE_DIAGNOSTICS
                if (std::ranges::any_of(overlaps, [&](auto id) { return id != witness.output.monitor; }))
                    SCOPED_RECEIPT("scoped observation denied reason=overlap");
                else if (!current_output_footprint(item.geometry.footprint, witness, std::array{witness.output.monitor}))
                    SCOPED_RECEIPT("scoped observation denied reason=containment");
                else
                    SCOPED_RECEIPT("scoped observation denied reason=output");
#endif
                broker.discard_staged(item.staged);
                if (item.geometry.completed) broker.revoke_producer(item.staged.producer);
                item = {}; continue;
            }

            std::array<ObservationRoute, ContinuationBroker::MAX_AGGREGATES> routes{};
            std::size_t count = 0;
            bool ready = true;
            for (const auto destination : port.monitors_overlapping(item.geometry.footprint)) {
                Output *target = nullptr;
                for (auto &candidate : outputs) {
                    if (!candidate.used || candidate.witness.output.monitor != destination || !candidate.monitor) continue;
                    std::uint64_t incarnation = 0, exclusion = 0;
                    if (api->routeEligible(plugin, candidate.monitor, &incarnation, &exclusion) &&
                        candidate.witness.output.incarnation == incarnation && candidate.witness.exclusion_epoch == exclusion)
                        target = &candidate;
                }
                if (!target || count == routes.size() ||
                    (current_only && target->witness.output != witness.output)) { ready = false; break; }
                ScopeKey destination_scope{scope.kind, 0};
                if (scope.kind == ScopeKind::Regular) destination_scope.workspace = target->witness.regular_workspace;
                if (scope.kind == ScopeKind::Special && target->witness.special_workspace != scope.workspace) continue;
                if (scope.kind == ScopeKind::Special) destination_scope.workspace = target->witness.special_workspace;
                if (scope.kind != ScopeKind::Pinned && !destination_scope.workspace) { ready = false; break; }
                if (current_only && destination_scope != scope) { ready = false; break; }
                if (current_only && !reserve_scope({{item.staged.producer.prepared_generation,
                        item.staged.declaration, target->witness.output}, destination_scope})) {
                    ready = false; break;
                }
                routes[count++] = {target->witness.output, target->witness.exclusion_epoch,
                    destination_scope, witness.time + std::chrono::seconds(2)};
            }
            if (ready && count && broker.accept_observation({item.staged, witness, scope,
                    {routes.data(), count}, item.progress, item.geometry.event_seed, true})) {
                auto *last = accepted(item);
                if (!last || (current_only && !remember_observation(item,
                        {{item.staged.producer.prepared_generation, item.staged.declaration, witness.output}, scope},
                        witness))) {
                    broker.revoke_producer(item.staged.producer);
                    if (current_only) retire_scope({{item.staged.producer.prepared_generation,
                        item.staged.declaration, witness.output}, scope});
                } else {
                    for (std::size_t i = 0; i < count; ++i)
                        remember_scope(item.staged.producer, item.staged.declaration, routes[i].output, routes[i].scope);
                    *last = {item.staged.revision, item.geometry.event_seed, item.progress, true, false};
                    const auto kind = item.geometry.completed ? ProducerNoticeKind::Completed : ProducerNoticeKind::Progress;
                    const bool notified = broker.publish_notice({item.staged.producer, item.staged.declaration,
                        item.staged.revision, kind, item.progress, item.geometry.event_seed});
                    last->finished = notified && item.geometry.completed;
                    if (!notified) broker.revoke_producer(item.staged.producer);
#ifdef HYPRIMATE_DIAGNOSTICS
                    if (current_only && notified)
                        std::fprintf(stderr, "[hyprimate] scoped observation accepted reason=current_output owner=%llu revision=%llu\n",
                            static_cast<unsigned long long>(item.window),
                            static_cast<unsigned long long>(item.staged.revision.value));
#endif
                }
                item = {};
            } else {
                broker.discard_staged(item.staged);
                if (item.geometry.completed) broker.revoke_producer(item.staged.producer);
                item = {};
            }
        }
        return;
    }

    auto *output = find_native(event.submission, monitor);
    if (!output) return;
#if defined(HYPRIMATE_HAS_SCENE_CAPTURE_FENCE) && defined(HYPRIMATE_CONTINUATION_WITNESS)
    if (event.kind == E::PRE_OWNER) {
        if (output->active && event.context && real_route(*output, *event.context))
            capture_scene(event);
        return;
    }
#endif
#if defined(HYPRLAND_CONTINUATION_OWNER_DETACH) && defined(HYPRIMATE_CONTINUATION_WITNESS)
    if (event.kind == E::OWNER_DETACHED) {
        const auto window = port.identity(event.owner);
        const bool known = window && std::ranges::any_of(owners, [&](const auto &owner) {
            if (!owner.used || owner.window != window) return false;
            for (std::size_t i = 0; i < scopes.size(); ++i)
                if (owner.scopes[i] && scopes[i] && scopes[i]->key.output == output->witness.output &&
                    scopes[i]->key.declaration < owner.accepted.size() &&
                    owner.accepted[scopes[i]->key.declaration].valid) return true;
            return false;
        });
        if (body_package.empty() || !known || !event.cleanupSerial || event.oldSubmission != event.submission ||
            !port.session_unlocked() || !broker.begin_owner_detach(output->witness, event.cleanupSerial)) {
            revoke_admission(*output);
            return;
        }
        output->detach_cleanup = event.cleanupSerial;
        output->detached_window = window;
        output->detach_submission = event.submission;
        for (auto &sample : worker_samples) if (sample.token && sample.window == window) cancel_sample(sample);
        for (auto &item : pending) if (item.used && item.window == window) {
            broker.revoke_staged(item.staged);
            item = {};
        }
        return;
    }
#elif defined(HYPRLAND_CONTINUATION_OWNER_DETACH)
    if (event.kind == E::OWNER_DETACHED) {
        revoke_admission(*output);
        return;
    }
#endif
    if (event.kind == E::REVOKED) {
        revoke_admission(*output);
    } else if (event.kind == E::BODY && output->active && callbacks && event.owner) {
        const auto witness = output->witness;
        const auto window = port.identity(event.owner);
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        if (!body_package.empty()) {
            if (body.witness != witness || !body.placement_token || body.accepted || body.event ||
                !window || !event.admitted || event.token || !event.damage || event.damage->empty() || !event.context ||
                !body_route(witness, *event.context)) return;
            if (window != body.window) {
                std::fprintf(stderr, "hyprimate continuation body denied output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu reason=wrong_owner\n",
                    static_cast<unsigned long long>(witness.output.monitor), static_cast<unsigned long long>(witness.output.incarnation),
                    static_cast<unsigned long long>(witness.serial), static_cast<unsigned long long>(witness.exclusion_epoch),
                    static_cast<unsigned long long>(window));
                return;
            }
            if (active(witness) != output || body.witness != witness || !body_owner(*output, event)) return;
            body.event = &event;
            callbacks->on_body(witness, window);
            if (body.event == &event) body.event = nullptr;
            return;
        }
#endif
        if (window) callbacks->on_body(witness, window);
    } else if (event.kind == E::DRAW && output->active && callbacks && event.damage) {
        std::array<hyprimate::Box, 64> rectangles{};
        std::size_t count = 0;
        bool overflow = false;
        event.damage->forEachRect([&](const auto &rect) {
            if (count == rectangles.size()) { overflow = true; return; }
            rectangles[count++] = {double(rect.x1), double(rect.y1),
                double(rect.x2 - rect.x1), double(rect.y2 - rect.y1)};
        });
        if (overflow) { api->invalidate(plugin, event.monitor); return; }
        const auto witness = output->witness;
        callbacks->on_draw(witness, event.token, {rectangles.data(), count});
    } else if (event.kind == E::OWNER_ACCEPTED && output->active && event.admitted &&
        event.damage && !event.damage->empty()) {
        const auto owner = event.owner.lock();
        for (auto &sample : worker_samples) {
            if (!sample.token || sample.kind != PublicationKind::AcceptedOwnerDraw ||
                sample.token != event.token || !owner || sample.window != port.identity(event.owner) ||
                !sample.approved || !sample.geometry.owner_requested ||
                sample.sample.model_frame != output->witness.model_frame ||
                sample.stamp.monitor != output->witness.output.monitor || Clock::now() >= sample.expires) continue;
            const auto current = port.observe(event.owner);
            const auto &before = sample.observation;
            if (!current || !port.session_unlocked() || current->no_screen_share || !current->mapped ||
                current->hidden || !current->workspace_visible || current->workspace_moving ||
                current->monitor != before.monitor || current->workspace != before.workspace ||
                current->pinned != before.pinned || current->scale != before.scale ||
                current->capture.x != before.capture.x || current->capture.y != before.capture.y ||
                current->capture.w != before.capture.w || current->capture.h != before.capture.h ||
                current->workspace_offset.x != before.workspace_offset.x ||
                current->workspace_offset.y != before.workspace_offset.y ||
                current->floating_offset.x != before.floating_offset.x ||
                current->floating_offset.y != before.floating_offset.y) {
                cancel_sample(sample);
                continue;
            }
            const auto scope = current->pinned ? ScopeKey{ScopeKind::Pinned, 0} :
                ScopeKey{current->workspace == output->witness.special_workspace ? ScopeKind::Special : ScopeKind::Regular,
                    current->workspace};
            if (broker.prove_reserved_owner(sample.reservation.producer, sample.token, output->witness, scope)) {
                sample.owner_proof = output->witness;
                sample.owner_scope = scope;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
                if (!body_package.empty() && std::getenv("HYPRIMATE_CONTINUATION_WORKER_WITNESS"))
                    std::fprintf(stderr, "hyprimate continuation worker proof token=%llu owner=%llu source_frame=%llu revision=%llu output=%llu incarnation=%llu submission=%llu exclusion=%llu\n",
                        static_cast<unsigned long long>(sample.token), static_cast<unsigned long long>(sample.window),
                        static_cast<unsigned long long>(sample.sample.model_frame),
                        static_cast<unsigned long long>(sample.reservation.revision.value),
                        static_cast<unsigned long long>(output->witness.output.monitor),
                        static_cast<unsigned long long>(output->witness.output.incarnation),
                        static_cast<unsigned long long>(output->witness.serial),
                        static_cast<unsigned long long>(output->witness.exclusion_epoch));
#endif
            }
        }
        for (auto &item : pending) {
            if (!item.used || item.staged.kind != PublicationKind::AcceptedOwnerDraw ||
                item.native_token != event.token || !owner || item.window != port.identity(event.owner) ||
                ((!item.owner_proven && item.sample.model_frame != output->witness.model_frame) ||
                 (item.owner_proven && (item.proof_output != output->witness.output ||
                     Clock::now() >= item.expires)))) continue;
            const auto current = port.observe(event.owner);
            const auto &before = item.observation;
            if (!item.approved || !item.geometry.owner_requested || !current || !port.session_unlocked() ||
                current->no_screen_share || !current->mapped || current->hidden || !current->workspace_visible ||
                current->monitor != output->witness.output.monitor || current->workspace != before.workspace ||
                current->pinned != before.pinned || current->scale != before.scale ||
                current->capture.x != before.capture.x || current->capture.y != before.capture.y ||
                current->capture.w != before.capture.w || current->capture.h != before.capture.h ||
                current->workspace_offset.x != before.workspace_offset.x || current->workspace_offset.y != before.workspace_offset.y ||
                current->floating_offset.x != before.floating_offset.x || current->floating_offset.y != before.floating_offset.y) {
                if (!port.session_unlocked() || (current && current->no_screen_share))
                    broker.revoke_producer(item.staged.producer);
                else broker.discard_staged(item.staged);
                item = {}; continue;
            }
            const auto scope = current->pinned ? ScopeKey{ScopeKind::Pinned, 0} :
                ScopeKey{current->workspace == output->witness.special_workspace ? ScopeKind::Special : ScopeKind::Regular, current->workspace};
            if (item.owner_proven && item.proof_scope != scope) {
                broker.discard_staged(item.staged);
                item = {};
                continue;
            }
            const auto &w = output->witness;
            const ScopedContinuation partition{
                {item.staged.producer.prepared_generation, item.staged.declaration, w.output}, scope};
            const bool visible = scope.kind == ScopeKind::Pinned || (scope.workspace &&
                scope.workspace == (scope.kind == ScopeKind::Special ? w.special_workspace : w.regular_workspace));
#ifdef HYPRIMATE_CONTINUATION_WITNESS
            if (!body_package.empty()) {
                prune_body_reservations();
                // The private BODY partition may contain several event epochs
                // only when all of them belong to the same native owner.
                bool selected_other = false;
                for (std::size_t i = 0; i < scopes.size(); ++i) {
                    if (!scopes[i] || *scopes[i] != partition) continue;
                    selected_other = std::ranges::any_of(owners, [&](const auto &entry) {
                        return entry.used && entry.scopes[i] && entry.window != item.window;
                    });
                    break;
                }
                if (selected_other) {
                    broker.discard_staged(item.staged);
                    item = {};
                    continue;
                }
            }
#endif
            if (visible && reserve_scope(partition) &&
                broker.accept_owner({item.staged, w, scope, OwnerDrawProof::FinalMappedBody,
                    item.progress, item.geometry.event_seed, true})) {
                if (auto *last = accepted(item)) {
                    *last = {item.staged.revision, item.geometry.event_seed, item.progress, true, false};
                    remember_scope(item.staged.producer, item.staged.declaration, output->witness.output, scope);
                    const bool notified = broker.publish_notice({item.staged.producer, item.staged.declaration,
                        item.staged.revision, ProducerNoticeKind::Progress, item.progress, item.geometry.event_seed});
                    if (!notified) broker.revoke_producer(item.staged.producer);
#ifdef HYPRIMATE_DIAGNOSTICS
                    if (notified) std::fprintf(stderr, "[hyprimate] continuation accepted owner=%llu producer=%llu revision=%llu generation=%llu declaration=%u\n",
                        static_cast<unsigned long long>(item.window), static_cast<unsigned long long>(item.native_token),
                        static_cast<unsigned long long>(item.staged.revision.value),
                        static_cast<unsigned long long>(item.staged.producer.prepared_generation), unsigned(item.staged.declaration));
#endif
#ifdef HYPRIMATE_CONTINUATION_WITNESS
                    if (notified && !body_package.empty()) std::fprintf(stderr,
                        "hyprimate continuation body publication output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu producer=%llu owner_revision=%llu generation=%llu declaration=%u workspace=%llu scope=%u\n",
                        static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
                        static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch),
                        static_cast<unsigned long long>(item.window), static_cast<unsigned long long>(item.native_token),
                        static_cast<unsigned long long>(item.staged.revision.value),
                        static_cast<unsigned long long>(item.staged.producer.prepared_generation), unsigned(item.staged.declaration),
                        static_cast<unsigned long long>(scope.workspace), unsigned(scope.kind));
#endif
                } else
                    broker.revoke_producer(item.staged.producer);
            } else {
                broker.discard_staged(item.staged);
            }
            item = {};
        }
    } else if (event.kind == E::COMPOSED && output->active) {
        if (event.commitID || (event.commitMode != Mode::SYNCHRONOUS && event.commitMode != Mode::ASYNCHRONOUS) ||
            (event.admitted && (!validate_observations(output->witness) || !broker.seal_collection(output->witness)))) {
            revoke_admission(*output);
            api->invalidate(plugin, event.monitor);
            return;
        }
        const CompositionReceipt receipt{output->witness,
            event.commitMode == Mode::SYNCHRONOUS ? std::optional<std::uint64_t>{0} : std::nullopt, {}};
        output->composed = broker.composed(receipt);
        output->active = false;
        if (!output->composed) {
            revoke_admission(*output);
            api->invalidate(plugin, event.monitor);
            return;
        }
        output->commit_mode = event.commitMode;
        if (callbacks) callbacks->on_composed(receipt);
    } else if (event.kind == E::QUEUED && output->composed &&
        output->commit_mode == Mode::ASYNCHRONOUS && event.commitMode == Mode::ASYNCHRONOUS) {
        if (broker.commit_queued(output->witness, event.commitID) && callbacks)
            callbacks->on_queued(output->witness, event.commitID);
    } else if (event.kind == E::RESULT &&
        (event.result == R::COMMITTED || event.result == R::FAILED || event.result == R::REJECTED)) {
        const auto w = output->witness;
        if (event.commitMode == Mode::NONE) {
            if (event.commitID || event.result == R::COMMITTED ||
                (output->composed && !broker.cancel_unassociated(w))) return;
            output->composed = false;
            output->commit_mode = Mode::NONE;
            revoke_admission(*output);
            if (broker.erase_debt(w.output)) api->invalidate(plugin, event.monitor);
            return;
        }
        if (!output->composed || output->commit_mode != event.commitMode ||
            (event.commitMode == Mode::SYNCHRONOUS ? event.commitID != 0 : event.commitID == 0)) return;
        const CommitReceipt receipt{w, event.commitID, event.result == R::COMMITTED};
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        if (body.witness == w) body = {};
#endif
        const bool observations_valid = !receipt.success || validate_observations(w);
        if (!broker.commit_result(receipt)) return;
        if (!observations_valid) {
            output->composed = false;
            output->commit_mode = Mode::NONE;
            revoke_admission(*output);
            api->invalidate(plugin, event.monitor);
            return;
        }
        output->composed = false;
        output->commit_mode = Mode::NONE;
        if (receipt.success) result_authority = receipt;
        if (callbacks) callbacks->on_result(receipt);
        result_authority.reset();
        for (auto &tick : ticks) if (tick && tick->continuation.key.output == w.output &&
            tick->submission == w.serial) tick.reset();
    } else if (event.kind == E::CLEANUP_TRANSFERRED || event.kind == E::CLEANUP_COMPLETED) {
        const OutputEpoch old{monitor_id, event.oldSubmission.incarnation};
#if defined(HYPRLAND_CONTINUATION_OWNER_DETACH) && defined(HYPRIMATE_CONTINUATION_WITNESS)
        if (output->detach_cleanup) {
            if (event.kind == E::CLEANUP_TRANSFERRED) return;
            std::uint64_t incarnation = 0, exclusion = 0;
            const auto debt = broker.erase_debt(old);
            if (event.cleanupSerial != output->detach_cleanup || event.oldSubmission != output->detach_submission ||
                old != output->witness.output || event.result != R::COMMITTED || !event.fullRepair || !debt ||
                !port.session_unlocked() ||
                !broker.acknowledge_native_cleanup({old, debt->revision, output->witness,
                    event.cleanupSerial, NativeCleanupKind::Completed}) ||
                !api->routeEligible(plugin, event.monitor, &incarnation, &exclusion) ||
                incarnation != old.incarnation || exclusion != output->witness.exclusion_epoch ||
                !broker.finish_owner_detach(output->witness, event.cleanupSerial)) {
                revoke_admission(*output);
                return;
            }
            bool notified = true;
            for (auto &owner : owners) if (owner.used && owner.window == output->detached_window)
                for (std::size_t declaration = 0; declaration < owner.accepted.size(); ++declaration) {
                    auto &last = owner.accepted[declaration];
                    if (!last.valid) continue;
                    if (last.pending_interrupt) {
                        last.finished = broker.publish_notice({owner.producer, static_cast<std::uint8_t>(declaration),
                            last.revision, ProducerNoticeKind::Interrupted, last.progress, last.event_seed});
                        last.pending_interrupt = false;
                        notified &= last.finished;
                    }
                    const bool detached = broker.publish_notice({owner.producer, static_cast<std::uint8_t>(declaration),
                        last.revision, ProducerNoticeKind::OwnerDetached, last.progress, last.event_seed});
                    notified &= detached;
#ifdef HYPRIMATE_DIAGNOSTICS
                    if (detached) std::fprintf(stderr, "[hyprimate] continuation detached owner=%llu producer=%llu revision=%llu generation=%llu declaration=%u\n",
                        static_cast<unsigned long long>(owner.window), static_cast<unsigned long long>(owner.native_token),
                        static_cast<unsigned long long>(last.revision.value),
                        static_cast<unsigned long long>(owner.producer.prepared_generation), unsigned(declaration));
#endif
                }
            if (notified) for (auto &owner : owners)
                if (owner.used && owner.window == output->detached_window) owner.detached = true;
            output->detach_cleanup = 0;
            output->detached_window = 0;
            output->detach_submission = {};
            if (!notified) revoke_admission(*output);
            return;
        }
#endif
        if (const auto debt = broker.erase_debt(old); debt && event.cleanupSerial) {
            const bool acknowledged = broker.acknowledge_native_cleanup({old, debt->revision, output->witness, event.cleanupSerial,
                event.kind == E::CLEANUP_TRANSFERRED ? NativeCleanupKind::Transferred : NativeCleanupKind::Completed});
#ifdef HYPRIMATE_DIAGNOSTICS
            if (acknowledged) std::fprintf(stderr, "[hyprimate] continuation cleanup output=%llu incarnation=%llu debt_remaining=%u completed=%u\n",
                static_cast<unsigned long long>(old.monitor), static_cast<unsigned long long>(old.incarnation),
                unsigned(broker.erase_debt(old).has_value()), unsigned(event.kind == E::CLEANUP_COMPLETED));
#else
            (void)acknowledged;
#endif
        }
    }
}
#endif

CHyprContinuationOutput::CHyprContinuationOutput(void *plugin, CHyprWindowPort &port, ContinuationBroker &broker)
    : m(std::make_unique<Impl>(plugin, port, broker)) {}
CHyprContinuationOutput::~CHyprContinuationOutput() { shutdown(); }
bool CHyprContinuationOutput::capable() const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    return m->api != nullptr;
#else
    return false;
#endif
}
void CHyprContinuationOutput::set_callbacks(hyprimate::shader::ContinuationCallbacks *callbacks) noexcept {
    if (!m->installed) m->callbacks = callbacks;
}
bool CHyprContinuationOutput::installed() const noexcept { return m->installed; }
std::optional<CHyprContinuationOutput::LowerSceneCrop> CHyprContinuationOutput::lower_scene(
    Render::CRenderContext &ctx, const PHLWINDOWREF &owner, const hyprimate::Box &rect,
    const SP<Render::IFramebuffer> &target) noexcept {
#if defined(HYPRIMATE_HAS_SCENE_CAPTURE_FENCE) && defined(HYPRIMATE_CONTINUATION_WITNESS)
    auto &crop = m->scene_crop;
    if (!m->installed || !m->api || !m->api->validateScene || !crop.texture || !owner ||
        crop.owner != owner || !hyprimate::is_usable(rect) || !m->port.session_unlocked() ||
        !ctx.m_data.mainFB || !target ||
        !hyprimate::shader::hyprland::same_encoding(ctx.m_data.mainFB, target) ||
        !crop.gl_owner.ensure_current())
        return std::nullopt;
    const auto submission = crop.submission;
    if (!m->api->validateScene(m->plugin, ctx, submission, owner) ||
        !crop.texture || crop.submission != submission || crop.owner != owner)
        return std::nullopt;
    const auto observation = m->port.observe(owner);
    const auto &before = crop.observation;
    if (!observation || !observation->mapped || observation->hidden || observation->no_screen_share ||
        !observation->workspace_visible || observation->workspace_moving ||
        observation->monitor != before.monitor || observation->workspace != before.workspace ||
        observation->pinned != before.pinned || observation->scale != before.scale ||
        observation->capture.x != before.capture.x || observation->capture.y != before.capture.y ||
        observation->capture.w != before.capture.w || observation->capture.h != before.capture.h ||
        observation->workspace_offset.x != before.workspace_offset.x ||
        observation->workspace_offset.y != before.workspace_offset.y ||
        observation->floating_offset.x != before.floating_offset.x ||
        observation->floating_offset.y != before.floating_offset.y ||
        rect.x < crop.physical.x || rect.y < crop.physical.y ||
        rect.x + rect.w > crop.physical.x + crop.physical.w ||
        rect.y + rect.h > crop.physical.y + crop.physical.h)
        return std::nullopt;
    return LowerSceneCrop{crop.texture, crop.physical, crop.bytes};
#else
    (void)ctx; (void)owner; (void)rect; (void)target;
    return std::nullopt;
#endif
}
bool CHyprContinuationOutput::body_witness() const noexcept {
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    return !m->body_package.empty();
#else
    return false;
#endif
}
bool CHyprContinuationOutput::detached_scope(const ScopedContinuation &scope) const noexcept {
    for (std::size_t i = 0; i < m->scopes.size(); ++i) if (m->scopes[i] && *m->scopes[i] == scope) {
        bool found = false;
        for (const auto &owner : m->owners) if (owner.used && owner.scopes[i]) {
            if (!owner.detached) return false;
            found = true;
        }
        return found;
    }
    return false;
}
bool CHyprContinuationOutput::plan_body(const SubmissionWitness &w,
    const ScopedContinuation &scope, std::uint64_t placement) noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    auto *out = m->active(w);
    if (m->body_package.empty() || !out || !out->full_damage || !placement || !m->planning ||
        m->body_plan_context(*out) != m->plan_context || !m->plan_context ||
        !m->real_route(*out, *m->plan_context) || m->body.event || scope.key.output != w.output) return false;
    std::size_t index = 0;
    for (; index < m->scopes.size(); ++index) if (m->scopes[index] && *m->scopes[index] == scope) break;
    if (index == m->scopes.size() || !m->ticks[index]) return false;
    const auto &tick = *m->ticks[index];
    if (tick.submission != w.serial || tick.continuation != scope || !tick.revision.value)
        return false;
    const Impl::OwnerBinding *selected = nullptr;
    for (const auto &owner : m->owners) {
        if (!owner.used || !owner.scopes[index] || !owner.window || !owner.native_token ||
            owner.producer.prepared_generation != scope.key.prepared_generation ||
            scope.key.declaration >= owner.accepted.size() || !owner.accepted[scope.key.declaration].valid) continue;
        if (selected && selected->window != owner.window) return false;
        if (!selected) selected = &owner;
    }
    if (!selected) return false;
    const auto belongs = [&](ProducerKey producer) {
        return std::ranges::any_of(m->owners, [&](const auto &owner) {
            return owner.used && owner.scopes[index] && owner.window == selected->window &&
                owner.producer == producer && owner.native_token;
        });
    };
    for (std::size_t i = 0; i < tick.packets; ++i) {
        const auto packet = m->broker.packet(tick, i);
        if (!packet || !belongs(packet->producer)) return false;
    }
    for (std::size_t i = 0; i < tick.notices; ++i) {
        const auto notice = m->broker.notice(tick, i);
        if (!notice || !belongs(notice->producer) || notice->declaration != scope.key.declaration ||
            notice->scope != scope.scope) return false;
    }
    m->body = {.witness = w, .scope = scope, .revision = tick.revision,
        .producer = selected->producer, .window = selected->window,
        .producer_token = selected->native_token, .placement_token = placement};
    std::fprintf(stderr, "hyprimate continuation body planned output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu producer=%llu token=%llu revision=%llu generation=%llu declaration=%u workspace=%llu scope=%u\n",
        static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
        static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch),
        static_cast<unsigned long long>(selected->window), static_cast<unsigned long long>(selected->native_token),
        static_cast<unsigned long long>(placement), static_cast<unsigned long long>(tick.revision.value),
        static_cast<unsigned long long>(scope.key.prepared_generation), unsigned(scope.key.declaration),
        static_cast<unsigned long long>(scope.scope.workspace), unsigned(scope.scope.kind));
    return true;
#else
    (void)w; (void)scope; (void)placement;
    return false;
#endif
}

bool CHyprContinuationOutput::install() noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (m->installed || !m->callbacks || !m->api || !m->api->subscribe(m->plugin, m.get(), &Impl::observe)) return false;
    m->installed = true;
    // Every existing plugin transformer must become native-owned before any
    // detached work is admitted. Partial tagging is rolled back by unsubscribe.
    for (const auto &window : Desktop::windowState()->windows()) {
        if (!window) continue;
        auto *transformer = window->effects().transformers()->get<CAnimationTransformer>();
        if (transformer && !m->api->tagTransformer(m->plugin, PHLWINDOWREF{window}, transformer)) {
            shutdown();
            return false;
        }
    }
    return true;
#else
    return false;
#endif
}
void CHyprContinuationOutput::shutdown() noexcept {
    revoke_all();
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (m->installed) {
        if (m->api) m->api->unsubscribe(m->plugin);
        m->installed = false;
    }
#endif
    for (auto &entry : m->pending) {
        if (entry.used) m->broker.discard_staged(entry.staged);
        entry = {};
    }
}
void CHyprContinuationOutput::revoke_handle(Handle handle) noexcept {
    for (auto &proof : m->observation_proofs) if (proof.used && proof.sample.handle == handle) {
        const auto scope = proof.scope;
        const auto witness = proof.witness;
#ifdef HYPRIMATE_DIAGNOSTICS
        m->report_sealed_retired(scope, "producer");
#endif
        m->retire_scope(scope);
        if (m->callbacks) m->callbacks->on_revoked(witness);
    }
    for (auto &sample : m->worker_samples)
        if (sample.token && sample.handle == handle) m->cancel_sample(sample);
    for (auto &owner : m->owners) {
        if (owner.used && owner.handle == handle) {
            m->broker.revoke_producer(owner.producer);
            owner = {};
        }
    }
    for (auto &entry : m->pending) if (entry.used && entry.handle == handle) entry = {};
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    m->prune_body_reservations();
#endif
}
void CHyprContinuationOutput::interrupt_handle(Handle handle) noexcept {
    for (auto &sample : m->worker_samples)
        if (sample.token && sample.handle == handle) m->cancel_sample(sample);
    for (auto &owner : m->owners) {
        if (!owner.used || owner.handle != handle) continue;
        bool revoke = false;
        for (std::size_t declaration = 0; declaration < owner.accepted.size(); ++declaration) {
            auto &last = owner.accepted[declaration];
            if (!last.valid || last.finished) continue;
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
            if (std::ranges::any_of(m->outputs, [&](const auto &output) {
                    return output.detach_cleanup && output.detached_window == owner.window;
                })) {
                last.pending_interrupt = true;
                continue;
            }
#endif
            last.finished = m->broker.publish_notice({owner.producer, static_cast<std::uint8_t>(declaration),
                last.revision, ProducerNoticeKind::Interrupted, last.progress, last.event_seed});
            revoke |= !last.finished;
        }
        if (revoke) m->broker.revoke_producer(owner.producer);
    }
    for (auto &entry : m->pending) {
        if (!entry.used || entry.handle != handle) continue;
        m->broker.revoke_staged(entry.staged);
        entry = {};
    }
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (body_witness()) {
        m->prune_body_reservations();
        for (auto &owner : m->owners) {
            if (!owner.used || owner.handle != handle || std::ranges::any_of(owner.scopes, std::identity{})) continue;
            m->broker.revoke_producer(owner.producer);
            owner = {};
        }
    }
#endif
}
void CHyprContinuationOutput::revoke_all() noexcept {
    for (auto &sample : m->worker_samples) m->cancel_sample(sample);
    for (auto &owner : m->owners) {
        if (owner.used) m->broker.revoke_producer(owner.producer);
        owner = {};
    }
    for (auto &entry : m->pending) {
        if (entry.used) m->broker.discard_staged(entry.staged);
        entry = {};
    }
    invalidate();
    for (std::size_t i = 0; i < m->scopes.size(); ++i) m->clear_scope(i);
    for (auto &generation : m->generations) {
        if (generation.id) m->broker.retire_generation(generation.id);
        generation = {};
    }
}
void CHyprContinuationOutput::retire_generation(std::uint64_t generation) noexcept {
    if (!generation) return;
    for (auto &sample : m->worker_samples)
        if (sample.token && sample.reservation.producer.prepared_generation == generation) m->cancel_sample(sample);
    m->broker.retire_generation(generation);
    for (auto &owner : m->owners)
        if (owner.used && owner.producer.prepared_generation == generation) owner = {};
    for (auto &entry : m->pending)
        if (entry.used && entry.staged.producer.prepared_generation == generation) entry = {};
    for (std::size_t i = 0; i < m->scopes.size(); ++i) {
        if (!m->scopes[i] || m->scopes[i]->key.prepared_generation != generation) continue;
#ifdef HYPRIMATE_DIAGNOSTICS
        m->report_sealed_retired(*m->scopes[i], "producer");
#endif
        m->clear_scope(i);
    }
    for (auto &entry : m->generations)
        if (entry.id == generation) entry = {};
    invalidate();
}
void CHyprContinuationOutput::frame(const PHLMONITOR &monitor, const FrameStamp &stamp) noexcept {
    if (!monitor || !stamp.monitor || !stamp.frame) return;
    if (!m->port.session_unlocked()) {
        for (auto &proof : m->observation_proofs) if (proof.used && proof.sealed) {
            const auto witness = proof.witness;
            const auto scope = proof.scope;
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] sealed continuation retired reason=lock output=%llu incarnation=%llu generation=%llu declaration=%u\n",
                static_cast<unsigned long long>(scope.key.output.monitor), static_cast<unsigned long long>(scope.key.output.incarnation),
                static_cast<unsigned long long>(scope.key.prepared_generation), unsigned(scope.key.declaration));
#endif
            m->retire_scope(scope);
            if (m->callbacks) m->callbacks->on_revoked(witness);
        }
    }
    for (auto &proof : m->observation_proofs) {
        if (!proof.used || !proof.sealed || proof.scope.key.output.monitor != stamp.monitor) continue;
        auto current = proof.witness;
        current.regular_workspace = m->port.workspace_identity(monitor->m_activeWorkspace);
        current.special_workspace = m->port.workspace_identity(monitor->m_activeSpecialWorkspace);
        current.logical_x = monitor->m_position.x;
        current.logical_y = monitor->m_position.y;
        current.logical_width = monitor->m_size.x;
        current.logical_height = monitor->m_size.y;
        current.scale = monitor->m_scale;
        current.width = static_cast<std::uint32_t>(monitor->m_transformedSize.x);
        current.height = static_cast<std::uint32_t>(monitor->m_transformedSize.y);
        current.transform = static_cast<std::uint8_t>(monitor->m_transform);
        const auto *failure = m->observation_host_failure(proof, current);
        if (!failure && stamp.now - proof.sealed_at >= std::chrono::seconds(60)) failure = "cap";
        if (!failure) continue;
        const auto scope = proof.scope;
        const auto witness = proof.witness;
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] sealed continuation retired reason=%s output=%llu incarnation=%llu generation=%llu declaration=%u\n",
            failure, static_cast<unsigned long long>(scope.key.output.monitor), static_cast<unsigned long long>(scope.key.output.incarnation),
            static_cast<unsigned long long>(scope.key.prepared_generation), unsigned(scope.key.declaration));
#endif
        m->retire_scope(scope);
        if (m->callbacks) m->callbacks->on_revoked(witness);
    }
    m->broker.expire(stamp.now);
    for (auto &sample : m->worker_samples)
        if (sample.token && (stamp.now >= sample.expires ||
            (sample.stamp.monitor == stamp.monitor && sample.stamp.frame < stamp.frame &&
             !(sample.kind == PublicationKind::AcceptedOwnerDraw && sample.owner_proof))))
            m->cancel_sample(sample);
    for (auto &entry : m->pending) {
        if (entry.used && m->refuse_sealed_observation(entry)) continue;
        // First-close samples may be rebound on a later frame, but cannot
        // outlive the broker's staged-publication lifetime indefinitely.
        if (entry.used && entry.sample.first_close_fadeout && !entry.approved &&
            stamp.now >= entry.expires) {
            m->broker.revoke_staged(entry.staged);
            entry = {};
            continue;
        }
        if (entry.used && !entry.sample.first_close_fadeout &&
            ((entry.owner_proven && stamp.now >= entry.expires) ||
             (!entry.owner_proven && entry.sample.model_frame < stamp.frame && entry.stamp.monitor == stamp.monitor))) {
            m->broker.discard_staged(entry.staged);
            if (entry.geometry.completed) m->broker.revoke_producer(entry.staged.producer);
            entry = {};
        }
    }
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    m->prune_body_reservations();
#endif
    for (auto &entry : m->frames) {
        if (entry.monitor.lock() == monitor || !entry.monitor) {
            entry = {PHLMONITORREF{monitor}, stamp};
            return;
        }
    }
}
void CHyprContinuationOutput::plan(const PHLMONITOR &monitor, Render::CRenderContext &ctx,
    hyprimate::shader::ContinuationPlanStage stage) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->installed || !m->callbacks || m->planning || m->callback_event || !monitor) return;
    if (stage != hyprimate::shader::ContinuationPlanStage::PostWallpaper &&
        stage != hyprimate::shader::ContinuationPlanStage::PostWindows) return;
    for (auto &out : m->outputs) {
        if (!out.used || !out.active || out.monitor.lock() != monitor ||
            out.native.context != reinterpret_cast<std::uintptr_t>(&ctx) ||
            out.native.pass != reinterpret_cast<std::uintptr_t>(&ctx.m_pass)) continue;
        const auto witness = out.witness;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        if (body_witness() && (stage != hyprimate::shader::ContinuationPlanStage::PostWindows ||
            !m->body_route(witness, ctx) || m->active(witness) != &out)) return;
#endif
        m->planning = true;
        m->plan_context = &ctx;
        m->plan_output = &out;
        m->plan_stage = stage;
        m->callbacks->on_plan(witness, stage);
        m->planning = false;
        m->plan_context = nullptr;
        m->plan_output = nullptr;
        return;
    }
#else
    (void)monitor; (void)ctx; (void)stage;
#endif
}
void CHyprContinuationOutput::invalidate(const PHLMONITORREF &monitor) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    for (auto &output : m->outputs) {
        if (!output.used || (monitor && output.monitor != monitor)) continue;
        m->revoke_admission(output);
    }
    if (m->installed && m->api) m->api->invalidate(m->plugin, monitor);
#else
    (void)monitor;
#endif
}
void CHyprContinuationOutput::remove_monitor(const PHLMONITOR &monitor) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->installed || !monitor) return;
    const auto id = m->port.monitor_identity(monitor);
    invalidate(PHLMONITORREF{monitor});
    for (auto &sample : m->worker_samples)
        if (sample.token && sample.stamp.monitor == id) m->cancel_sample(sample);
    for (auto &item : m->pending) if (item.used && item.stamp.monitor == id) {
        m->broker.revoke_staged(item.staged);
        item = {};
    }
    for (auto &frame : m->frames) if (frame.stamp.monitor == id) frame = {};
    for (auto &proof : m->observation_proofs) if (proof.used && proof.sealed && proof.scope.key.output.monitor == id) {
        const auto scope = proof.scope;
#ifdef HYPRIMATE_DIAGNOSTICS
        m->report_sealed_retired(scope, "output");
#endif
        m->retire_scope(scope);
    }
    for (auto &out : m->outputs) if (out.used && out.witness.output.monitor == id)
        m->broker.revoke_output(out.witness.output);
    // A removed monitor is no longer admissible. Keep any outstanding
    // matching commit or dirty backing debt until native retirement.
    if (m->broker.forget_monitor(id))
        for (auto &out : m->outputs) if (out.used && out.witness.output.monitor == id) out = {};
#else
    (void)monitor;
#endif
}
bool CHyprContinuationOutput::needs_frame(MonitorId monitor) const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    for (const auto &proof : m->observation_proofs)
        if (proof.used && proof.sealed && proof.scope.key.output.monitor == monitor) return true;
    for (const auto &output : m->outputs)
        if (output.used && output.witness.output.monitor == monitor && m->broker.needs_frame(output.witness.output)) return true;
#else
    (void)monitor;
#endif
    return false;
}
std::size_t CHyprContinuationOutput::ready_scopes(const SubmissionWitness &w, std::span<ReadyScope> scopes) const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    const auto *out = m->active(w);
    if (!out || !m->planning || m->plan_output != out) return scopes.size() + 1;
    std::size_t count = 0;
    for (const auto &scope : m->scopes) {
        if (!scope || !m->broker.scope_needs_tick(*scope, w)) continue;
        const auto *generation = m->generation(scope->key.prepared_generation);
        if (!out->full_damage || !generation || count == scopes.size()) return scopes.size() + 1;
        scopes[count++] = {*scope, generation->program};
    }
    return count;
#else
    (void)w; (void)scopes;
    return 0;
#endif
}
bool CHyprContinuationOutput::retained_work(const ScopedContinuation &scope) const noexcept {
    return m->installed && m->broker.retained_work(scope);
}
#ifdef HYPRIMATE_DIAGNOSTICS
void CHyprContinuationOutput::report_sealed_complete(const ScopedContinuation &scope) const noexcept {
    if (!std::ranges::any_of(m->observation_proofs, [&](const auto &proof) {
            return proof.used && proof.sealed && proof.scope == scope;
        })) return;
    std::fprintf(stderr, "[hyprimate] sealed continuation retired reason=complete output=%llu incarnation=%llu generation=%llu declaration=%u\n",
        static_cast<unsigned long long>(scope.key.output.monitor), static_cast<unsigned long long>(scope.key.output.incarnation),
        static_cast<unsigned long long>(scope.key.prepared_generation), unsigned(scope.key.declaration));
}
#endif
std::optional<ScreenRevision> CHyprContinuationOutput::committed_revision(
    const ScopedContinuation &scope, const CommitReceipt &result) const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->result_authority || m->result_authority->witness != result.witness ||
        m->result_authority->commit_id != result.commit_id || !result.success) return std::nullopt;
    return m->broker.committed_revision(scope, result);
#else
    (void)scope; (void)result;
    return std::nullopt;
#endif
}
void CHyprContinuationOutput::require_clean(const SubmissionWitness &w) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    auto *out = m->find_epoch(w.output);
    if (m->installed && out && out->witness == w && m->broker.erase_debt(w.output))
        m->api->invalidate(m->plugin, out->monitor);
#else
    (void)w;
#endif
}
std::optional<hyprimate::shader::ContinuationReservation> CHyprContinuationOutput::prepare_advance(
    Handle handle, const std::shared_ptr<hyprimate::shader::WindowProgram> &program, PublicationKind kind,
    std::uint64_t event_epoch) noexcept {
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    const bool trace = !m->body_package.empty() && std::getenv("HYPRIMATE_CONTINUATION_WORKER_WITNESS");
    const auto denied = [&](const char *reason) -> std::optional<hyprimate::shader::ContinuationReservation> {
        if (trace) std::fprintf(stderr, "hyprimate continuation worker prepare-denied reason=%s\n", reason);
        return std::nullopt;
    };
#else
    const auto denied = [](const char *reason) -> std::optional<hyprimate::shader::ContinuationReservation> {
#ifdef HYPRIMATE_DIAGNOSTICS
        // A package without this ingress kind is the normal case, not a denial.
        if (std::strcmp(reason, "no-matching-ingress") != 0)
            std::fprintf(stderr, "[hyprimate] continuation reservation denied: %s\n", reason);
#else
        (void)reason;
#endif
        return std::nullopt;
    };
#endif
    if (!m->installed || !program || !handle.generation || !event_epoch) return denied("invalid-input");
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty()) {
        const auto &package = program->program.package();
        if (package.path != m->body_package) {
            if (trace) std::fprintf(stderr, "hyprimate continuation worker package-mismatch actual=%s expected=%s\n",
                package.path.c_str(), m->body_package.c_str());
            return denied("package-path");
        }
        if (package.continuations.size() != 1 || package.continuations.front().diagnostic_only ||
            kind != PublicationKind::AcceptedOwnerDraw) return denied("body-contract");
        m->prune_body_reservations();
    }
#endif
    const auto &decls = program->program.package().continuations;
    if (decls.empty() || !m->callbacks || std::ranges::any_of(decls, [&](const auto &declaration) {
            return !declaration.diagnostic_only && declaration.ingress == kind && !m->callbacks->supports(declaration);
        })) return denied("unsupported-declaration");
    try {
        auto generation = std::ranges::find_if(m->generations, [&](const auto &g) { return g.program == program; });
        if (generation == m->generations.end()) {
            generation = std::ranges::find_if(m->generations, [](const auto &g) { return !g.program; });
            if (generation == m->generations.end() || m->next_generation == UINT64_MAX) return denied("generation-capacity");
            *generation = {++m->next_generation, program};
        }
        auto owner = std::ranges::find_if(m->owners, [&](const auto &o) {
            return o.used && o.handle == handle && o.producer.prepared_generation == generation->id && o.event_epoch == event_epoch;
        });
        ProducerKey key{};
        if (owner != m->owners.end()) key = owner->producer;
        else {
            if (m->next_producer == UINT64_MAX) return denied("producer-capacity");
            key = {++m->next_producer, generation->id, handle.index, handle.generation};
        }
        std::uint8_t mask = 0, required = 0;
        for (std::size_t i = 0; i < decls.size() && i < ContinuationBroker::MAX_DECLARATIONS; ++i) {
            if (decls[i].diagnostic_only || decls[i].ingress != kind) continue;
            required |= static_cast<std::uint8_t>(1u << i);
            const auto declaration = static_cast<std::uint8_t>(i);
            auto ready = m->broker.producer_ready(key, declaration);
            if (!ready) {
                if (!reserve_producer(handle, key, declaration)) return denied("reserve-producer");
                auto binding = std::ranges::find_if(m->owners, [&](const auto &o) { return o.used && o.producer == key; });
                if (binding == m->owners.end()) return denied("owner-missing");
                binding->event_epoch = event_epoch;
                ready = m->broker.producer_ready(key, declaration);
                if (!ready) return denied("producer-missing");
            }
            if (!*ready && m->broker.producer_full(key, declaration).value_or(false)) {
                m->broker.revoke_producer(key);
                return denied("sample-capacity");
            }
            if (*ready) mask |= static_cast<std::uint8_t>(1u << i);
        }
        if (!required) return denied("no-matching-ingress");
        // Backpressure forbids publishing this frame, not drawing the owner.
        // can_stage() remains false until all declarations have reserved space.
        if (mask != required) return hyprimate::shader::ContinuationReservation{key, {}, 0};
        owner = std::ranges::find_if(m->owners, [&](const auto &o) { return o.used && o.producer == key; });
        if (owner == m->owners.end() || owner->revision == UINT64_MAX) return denied("owner-missing");
        return hyprimate::shader::ContinuationReservation{key, {++owner->revision}, mask};
    } catch (...) { return denied("exception"); }
}
hyprimate::shader::WorkerSampleReservation CHyprContinuationOutput::reserve_worker_sample(
    Handle handle, const std::shared_ptr<hyprimate::shader::WindowProgram> &program, PublicationKind kind,
    ProducerSample sample, WindowId window, float progress, std::uint64_t seed, std::uint64_t event_epoch) noexcept {
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    const bool trace = !m->body_package.empty() && std::getenv("HYPRIMATE_CONTINUATION_WORKER_WITNESS");
    const auto denied = [&](const char *reason) {
        if (trace) std::fprintf(stderr, "hyprimate continuation worker reserve-denied owner=%llu source_frame=%llu reason=%s\n",
            static_cast<unsigned long long>(window), static_cast<unsigned long long>(sample.model_frame), reason);
        return hyprimate::shader::WorkerSampleReservation{};
    };
#else
    const auto denied = [](const char *) { return hyprimate::shader::WorkerSampleReservation{}; };
#endif
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    // The private harness opens this gate only after its synthetic scene is
    // positioned and stacked. It never fabricates a reservation or a proof.
    if (trace && program && program->program.package().path == m->body_package) {
        if (const char *ready = std::getenv("HYPRIMATE_CONTINUATION_WORKER_READY"); ready && *ready) {
            auto *file = std::fopen(ready, "r");
            if (!file) return {};
            std::fclose(file);
        }
    }
#endif
    if (!m->installed || !sample.model_frame || sample.first_close_fadeout || !window ||
        !std::isfinite(progress) || progress < 0 || progress > 1) return denied("invalid-input");
    const FrameStamp *source_frame = nullptr;
    for (const auto &frame : m->frames) {
        if (!frame.monitor || frame.stamp.frame != sample.model_frame) continue;
        if (source_frame) return denied("ambiguous-frame");
        source_frame = &frame.stamp;
    }
    if (!source_frame) return denied("missing-frame");
    const auto now = Clock::now();
    for (auto &entry : m->worker_samples) {
        if (entry.token && entry.expires <= now) m->cancel_sample(entry);
    }
    auto slot = std::ranges::find_if(m->worker_samples, [](const auto &entry) { return !entry.token; });
    if (slot == m->worker_samples.end() || m->next_token == UINT64_MAX) return denied("capacity");
    const auto reservation = prepare_advance(handle, program, kind, event_epoch);
    if (!reservation || !reservation->declarations) return denied(reservation ? "backpressure" : "prepare");
    const auto token = ++m->next_token;
    if (!m->broker.reserve_sample(reservation->producer, reservation->declarations, reservation->revision, sample, token))
        return denied("broker");
    slot->token = token;
    slot->handle = handle;
    slot->reservation = *reservation;
    slot->kind = kind;
    slot->sample = sample;
    slot->window = window;
    slot->progress = progress;
    slot->event_seed = seed;
    slot->stamp = *source_frame;
    slot->expires = now + std::chrono::seconds(2);
    slot->remaining = reservation->declarations;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty() && std::getenv("HYPRIMATE_CONTINUATION_WORKER_WITNESS"))
        std::fprintf(stderr, "hyprimate continuation worker reserve token=%llu owner=%llu source_frame=%llu revision=%llu output=%llu\n",
            static_cast<unsigned long long>(token), static_cast<unsigned long long>(window),
            static_cast<unsigned long long>(sample.model_frame),
            static_cast<unsigned long long>(reservation->revision.value),
            static_cast<unsigned long long>(source_frame->monitor));
#endif
    return {token, reservation->declarations};
}
std::optional<hyprimate::shader::WorkerSampleClaim> CHyprContinuationOutput::take_worker_sample(
    Handle handle, std::uint64_t token, ProducerSample current) noexcept {
    for (auto &entry : m->worker_samples) {
        if (!token || entry.token != token || entry.handle != handle) continue;
        const bool frame_live = std::ranges::any_of(m->frames, [&](const auto &frame) {
            return frame.monitor && frame.stamp.monitor == entry.stamp.monitor &&
                frame.stamp.frame == current.model_frame &&
                (entry.kind == PublicationKind::AcceptedOwnerDraw && entry.owner_proof ?
                    current.model_frame >= entry.sample.model_frame : frame.stamp.now == entry.stamp.now);
        });
        if (!m->installed || entry.claimed || !entry.approved || Clock::now() >= entry.expires ||
            (entry.kind == PublicationKind::AcceptedOwnerDraw ? !entry.owner_proof :
                current.model_frame != entry.sample.model_frame) ||
            current.first_close_fadeout != entry.sample.first_close_fadeout || !frame_live) {
            m->cancel_sample(entry);
            return std::nullopt;
        }
        entry.claimed = true;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        if (!m->body_package.empty() && std::getenv("HYPRIMATE_CONTINUATION_WORKER_WITNESS"))
            std::fprintf(stderr, "hyprimate continuation worker claim token=%llu owner=%llu source_frame=%llu frame=%llu revision=%llu\n",
                static_cast<unsigned long long>(token), static_cast<unsigned long long>(entry.window),
                static_cast<unsigned long long>(entry.sample.model_frame), static_cast<unsigned long long>(current.model_frame),
                static_cast<unsigned long long>(entry.reservation.revision.value));
#endif
        return hyprimate::shader::WorkerSampleClaim{entry.reservation, entry.sample, entry.window,
            entry.progress, entry.event_seed};
    }
    return std::nullopt;
}
void CHyprContinuationOutput::cancel_worker_sample(Handle handle, std::uint64_t token) noexcept {
    for (auto &entry : m->worker_samples)
        if (token && entry.token == token && entry.handle == handle) { m->cancel_sample(entry); return; }
}
bool CHyprContinuationOutput::reserve_producer(Handle handle, ProducerKey key, std::uint8_t declaration) noexcept {
    const auto *decl = m->declaration(key.prepared_generation, declaration);
    if (!m->installed || !decl || key.handle_index != handle.index || key.handle_generation != handle.generation) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] reserve_producer denied: identity installed=%d decl=%d\n", int(m->installed), int(decl != nullptr));
#endif
        return false;
    }
    auto owner = std::ranges::find_if(m->owners, [&](const auto &entry) {
        return entry.used && entry.handle == handle && entry.producer == key;
    });
    const bool created = owner == m->owners.end();
    std::uint64_t token = 0;
    if (created) {
        if (m->next_token == std::numeric_limits<std::uint64_t>::max()) return false;
        token = ++m->next_token;
    }
    if (created) {
        owner = std::ranges::find_if(m->owners, [](const auto &entry) { return !entry.used; });
        if (owner == m->owners.end()) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] reserve_producer denied: no free owner binding\n");
#endif
            return false;
        }
    }
    try {
        if (!m->broker.reserve_producer(key, declaration, decl->ingress, decl->limits, decl->lanes)) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] reserve_producer denied: broker refused producer=%llu generation=%llu handle=%u:%u decl=%u stride=%u packet=%u bytes=%u lanes=%zu\n",
                (unsigned long long)key.incarnation, (unsigned long long)key.prepared_generation, unsigned(key.handle_index), unsigned(key.handle_generation),
                unsigned(declaration), unsigned(decl->limits.stride), unsigned(decl->limits.packet_records), unsigned(decl->limits.packet_bytes), decl->lanes.size());
#endif
            return false;
        }
    } catch (...) { return false; }
    if (created) *owner = {true, handle, key, token};
    return true;
}
bool CHyprContinuationOutput::reserve_scope(const ScopedContinuation &scope) noexcept {
    return m->reserve_scope(scope);
}
std::optional<StagedContinuation> CHyprContinuationOutput::stage_records(Handle handle, ProducerKey key, std::uint8_t declaration,
    OwnerRevision revision, ProducerSample sample, std::uint16_t count, std::span<const std::byte> bytes,
    WindowId window, float progress) noexcept {
    if (!m->installed || key.handle_index != handle.index || key.handle_generation != handle.generation) return std::nullopt;
    try {
        const auto staged = m->broker.stage_records(key, declaration, revision, sample, count, bytes);
        if (!staged) return std::nullopt;
        if (remember_staged(handle, *staged, sample, window, progress)) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] continuation staged owner=%llu revision=%llu generation=%llu declaration=%u records=%u\n",
                static_cast<unsigned long long>(window), static_cast<unsigned long long>(revision.value),
                static_cast<unsigned long long>(key.prepared_generation), unsigned(declaration), unsigned(count));
#endif
            return staged;
        }
        m->broker.discard_staged(*staged);
    } catch (...) {}
    return std::nullopt;
}
std::optional<StagedContinuation> CHyprContinuationOutput::adopt_staged(Handle handle, ProducerKey key,
    std::uint8_t declaration, OwnerRevision revision, ProducerSample sample, std::uint16_t count,
    ReservedBlock &&input, ReservedBlock &recycled, WindowId window, float progress, std::uint64_t token) noexcept {
    if (&input == &recycled || recycled || recycled.used() != 0) return std::nullopt;
    const bool known = m->installed && key.handle_index == handle.index && key.handle_generation == handle.generation &&
        std::ranges::any_of(m->owners, [&](const auto &owner) {
            return owner.used && owner.handle == handle && owner.producer == key;
        });
    if (!known) {
        recycled = std::move(input);
        return std::nullopt;
    }
    Impl::WorkerSample *source = nullptr;
    if (token) {
        for (auto &entry : m->worker_samples)
            if (entry.token == token && entry.handle == handle) { source = &entry; break; }
        const bool frame_live = source && std::ranges::any_of(m->frames, [&](const auto &frame) {
            return frame.monitor && frame.stamp.monitor == source->stamp.monitor &&
                (source->kind == PublicationKind::AcceptedOwnerDraw && source->owner_proof ?
                    frame.stamp.frame >= source->stamp.frame :
                    frame.stamp.frame == source->stamp.frame && frame.stamp.now == source->stamp.now);
        });
        if (!source || !source->claimed || !source->approved || !frame_live || Clock::now() >= source->expires ||
            source->reservation.producer != key || source->reservation.revision != revision ||
            source->sample.model_frame != sample.model_frame ||
            source->sample.first_close_fadeout != sample.first_close_fadeout ||
            source->window != window || source->progress != progress ||
            declaration >= ContinuationBroker::MAX_DECLARATIONS ||
            !(source->remaining & (1u << declaration))) {
            recycled = std::move(input);
            return std::nullopt;
        }
        source->remaining &= static_cast<std::uint8_t>(~(1u << declaration));
    }
    try {
        const auto staged = source
            ? m->broker.adopt_reserved(key, declaration, token, count, std::move(input), recycled)
            : m->broker.adopt_staged(key, declaration, revision, sample, count, std::move(input), recycled);
        if (!staged) return std::nullopt;
        if (remember_staged(handle, *staged, sample, window, progress)) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] continuation staged owner=%llu revision=%llu generation=%llu declaration=%u records=%u\n",
                static_cast<unsigned long long>(window), static_cast<unsigned long long>(revision.value),
                static_cast<unsigned long long>(key.prepared_generation), unsigned(declaration), unsigned(count));
#endif
            if (source) for (auto &entry : m->pending) if (entry.used && entry.staged == *staged) {
                entry.observation = source->observation;
                entry.fadeout = source->fadeout;
                entry.geometry = source->geometry;
                entry.stamp = source->stamp;
                entry.retained = source->retained;
                entry.approved = true;
                if (source->owner_proof) {
                    entry.owner_proven = true;
                    entry.proof_output = source->owner_proof->output;
                    entry.proof_scope = source->owner_scope;
                    entry.expires = source->expires;
                }
                break;
            }
            return staged;
        }
        m->broker.discard_staged(*staged);
    } catch (...) {
        if (!recycled && recycled.used() == 0) recycled = std::move(input);
    }
    return std::nullopt;
}
bool CHyprContinuationOutput::remember_staged(Handle handle, const StagedContinuation &staged,
    const ProducerSample &sample, WindowId window, float progress) noexcept {
    if (!m->installed || !window || !sample.model_frame || !std::isfinite(progress) || progress < 0 || progress > 1 ||
        staged.producer.handle_index != handle.index || staged.producer.handle_generation != handle.generation || !staged.revision.value) return false;
    const FrameStamp *stamp = nullptr;
    for (const auto &frame : m->frames)
        if (frame.monitor && frame.stamp.frame == sample.model_frame) { stamp = &frame.stamp; break; }
    if (!stamp) for (const auto &source : m->worker_samples)
        if (source.token && source.claimed && source.handle == handle && source.sample.model_frame == sample.model_frame &&
            source.reservation.producer == staged.producer && source.reservation.revision == staged.revision &&
            source.owner_proof) { stamp = &source.stamp; break; }
    if (!stamp) return false;
    auto owner = std::ranges::find_if(m->owners, [&](const auto &entry) {
        return entry.used && entry.handle == handle && entry.producer == staged.producer;
    });
    if (owner == m->owners.end() || !owner->native_token) return false;
    if (owner->window && owner->window != window) return false;
    for (auto &entry : m->pending) {
        if (!entry.used || entry.handle != handle || entry.staged.declaration != staged.declaration) continue;
        if (entry.staged.producer == staged.producer) {
            // Reaching this point means the broker accepted the new revision,
            // so the old staged revision is no longer live there (for example,
            // it expired just before this staging). Do not revoke the new one.
            if (entry.sample.first_close_fadeout && !entry.approved &&
                entry.staged.revision.value < staged.revision.value &&
                entry.sample.model_frame < sample.model_frame) {
                entry = {};
                continue;
            }
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] staging refused reason=pending_same_producer approved=%u first_close=%llu old_rev=%llu new_rev=%llu\n",
                unsigned(entry.approved), static_cast<unsigned long long>(entry.sample.first_close_fadeout),
                static_cast<unsigned long long>(entry.staged.revision.value), static_cast<unsigned long long>(staged.revision.value));
#endif
            return false;
        }
        const auto previous = std::ranges::find_if(m->owners, [&](const auto &binding) {
            return binding.used && binding.handle == handle && binding.producer == entry.staged.producer;
        });
        // Only a known, newer event can supersede an unconsumed publication.
        // An older worker result must not displace the current event's sample.
        if (previous == m->owners.end() || !previous->event_epoch || !owner->event_epoch ||
            previous->event_epoch >= owner->event_epoch) return false;
    }
    for (auto &entry : m->pending) {
        if (!entry.used || entry.handle != handle || entry.staged.declaration != staged.declaration) continue;
        m->broker.revoke_staged(entry.staged);
        entry = {};
    }
    owner->window = window;
    for (auto &entry : m->pending) if (!entry.used) {
        entry.used = true; entry.handle = handle; entry.staged = staged; entry.sample = sample; entry.progress = progress;
        entry.stamp = *stamp;
        if (sample.first_close_fadeout) entry.expires = Clock::now() + std::chrono::seconds(2);
        entry.window = window; entry.native_token = owner->native_token;
        return true;
    }
    return false;
}
void CHyprContinuationOutput::approve_observation(Handle handle, const Observation &observation, const FrameStamp &stamp,
    const ContinuationObservationGeometry &geometry) noexcept {
    if (!m->installed || !observation.mapped || observation.hidden || observation.no_screen_share ||
        !observation.workspace_visible || observation.workspace_moving || observation.monitor != stamp.monitor || !stamp.frame ||
        !hyprimate::is_usable(geometry.footprint) || !std::isfinite(geometry.footprint.x + geometry.footprint.w) ||
        !std::isfinite(geometry.footprint.y + geometry.footprint.h)) return;
    for (auto &entry : m->worker_samples) {
        if (!entry.token || entry.claimed || entry.handle != handle || entry.window != observation.window ||
            entry.sample.model_frame != stamp.frame || entry.stamp.monitor != stamp.monitor ||
            entry.stamp.now != stamp.now || entry.event_seed != geometry.event_seed ||
            (entry.kind == PublicationKind::ApprovedPrepaintObservation && !geometry.observation_requested) ||
            (entry.kind == PublicationKind::AcceptedOwnerDraw && !geometry.owner_requested)) continue;
        entry.observation = observation;
        entry.geometry = geometry;
        entry.stamp = stamp;
        entry.retained = false;
        entry.approved = true;
    }
    for (auto &entry : m->pending) {
        if (!entry.used || entry.handle != handle || entry.window != observation.window || entry.sample.model_frame != stamp.frame ||
            (entry.staged.kind == PublicationKind::ApprovedPrepaintObservation && !geometry.observation_requested) ||
            (entry.staged.kind == PublicationKind::AcceptedOwnerDraw && !geometry.owner_requested)) continue;
        entry.observation = observation; entry.geometry = geometry; entry.stamp = stamp;
        entry.retained = false; entry.approved = true;
    }
}
void CHyprContinuationOutput::approve_close_observation(Handle handle, const FadeoutFacts &facts, const FrameStamp &stamp,
    const ContinuationObservationGeometry &geometry) noexcept {
    const auto privacy = facts.continuation_owner ? m->port.owner_privacy(facts.continuation_owner->window) : OwnerPrivacy{};
    if (!m->installed || privacy.state == OwnerPrivacyState::Unknown || privacy.protected_owner ||
        !m->port.session_unlocked() || !geometry.observation_requested || !facts.alive || !facts.image_available || facts.no_screen_share ||
        !facts.continuation_owner || !facts.continuation_owner->unambiguous || facts.monitor != stamp.monitor ||
        !stamp.frame || !hyprimate::is_usable(geometry.footprint) ||
        !std::isfinite(geometry.footprint.x + geometry.footprint.w) ||
        !std::isfinite(geometry.footprint.y + geometry.footprint.h)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] close approval refused reason=%s\n",
            !geometry.observation_requested ? "not_requested" : !facts.alive ? "dead" : !facts.image_available ? "no_image" :
            facts.no_screen_share ? "protected" : !facts.continuation_owner ? "no_owner" :
            !facts.continuation_owner->unambiguous ? "ambiguous" : facts.monitor != stamp.monitor ? "monitor" :
            !stamp.frame ? "frame" : "footprint");
#endif
        return;
    }
    for (auto &entry : m->worker_samples) {
        if (!entry.token || entry.claimed || entry.handle != handle ||
            entry.window != facts.continuation_owner->window ||
            !m->close_producer(*facts.continuation_owner, entry.reservation.producer) ||
            entry.kind != PublicationKind::ApprovedPrepaintObservation ||
            entry.sample.model_frame != stamp.frame || entry.stamp.monitor != stamp.monitor ||
            entry.stamp.now != stamp.now || entry.event_seed != geometry.event_seed) continue;
        entry.fadeout = facts;
        entry.geometry = geometry;
        entry.stamp = stamp;
        entry.retained = true;
        entry.approved = true;
    }
    for (auto &entry : m->pending) {
        if (!entry.used || entry.handle != handle || entry.window != facts.continuation_owner->window ||
            !m->close_producer(*facts.continuation_owner, entry.staged.producer) ||
            entry.staged.kind != PublicationKind::ApprovedPrepaintObservation) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (entry.used && entry.handle == handle)
                std::fprintf(stderr, "[hyprimate] close approval mismatch handle=%u window=%u producer=%u kind=%u inc=%llu/%llu gen=%llu/%llu\n",
                    unsigned(entry.handle != handle), unsigned(entry.window != facts.continuation_owner->window),
                    unsigned(!m->close_producer(*facts.continuation_owner, entry.staged.producer)),
                    unsigned(entry.staged.kind != PublicationKind::ApprovedPrepaintObservation),
                    static_cast<unsigned long long>(entry.staged.producer.incarnation),
                    static_cast<unsigned long long>(facts.continuation_owner->producer.incarnation),
                    static_cast<unsigned long long>(entry.staged.producer.prepared_generation),
                    static_cast<unsigned long long>(facts.continuation_owner->producer.prepared_generation));
#endif
            continue;
        }
        if (entry.sample.first_close_fadeout) {
            if (entry.sample.first_close_fadeout != facts.fadeout || entry.stamp.monitor != stamp.monitor ||
                !m->broker.rebind_staged(entry.staged, entry.sample, ProducerSample{stamp.frame})) {
#ifdef HYPRIMATE_DIAGNOSTICS
                std::fprintf(stderr, "[hyprimate] close approval skipped reason=first_close_rebind\n");
#endif
                continue;
            }
            entry.sample = ProducerSample{stamp.frame};
        } else if (entry.sample.model_frame != stamp.frame) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] close approval skipped reason=frame sample=%llu stamp=%llu\n",
                static_cast<unsigned long long>(entry.sample.model_frame), static_cast<unsigned long long>(stamp.frame));
#endif
            continue;
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] close approval matched owner=%llu revision=%llu\n",
            static_cast<unsigned long long>(entry.window), static_cast<unsigned long long>(entry.staged.revision.value));
#endif
        entry.fadeout = facts; entry.geometry = geometry; entry.stamp = stamp;
        entry.retained = true; entry.approved = true;
    }
}
std::optional<ContinuationCloseIdentity> CHyprContinuationOutput::close_identity(
    Handle handle, WindowId window, ScopeKey scope) const noexcept {
    if (!m->installed || !window ||
        (scope.kind == ScopeKind::Pinned ? scope.workspace != 0 : !scope.workspace)) return std::nullopt;
    const Impl::OwnerBinding *selected = nullptr;
    for (const auto &owner : m->owners) {
        if (!owner.used || owner.handle != handle) continue;
        if (!selected || owner.event_epoch > selected->event_epoch) selected = &owner;
    }
    // The Close event's producer is reserved after the fadeout is associated, so an identity may
    // precede every producer of the handle. It then names only the handle; close_producer()
    // admits the newest producer of that handle, never one from another lifecycle.
    if (!selected) return ContinuationCloseIdentity{scope, ProducerKey{0, 0, handle.index, handle.generation}, window, true};
    if (!selected->producer.incarnation || !selected->producer.prepared_generation) return std::nullopt;
    return ContinuationCloseIdentity{scope, selected->producer, window, true};
}
bool CHyprContinuationOutput::tag_transformer(const PHLWINDOWREF &window, Render::IWindowTransformer *transformer) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    return !m->installed || m->api->tagTransformer(m->plugin, window, transformer);
#else
    (void)window; (void)transformer; return true;
#endif
}
void CHyprContinuationOutput::stage_owner(Handle handle, const PHLWINDOWREF &window, Render::CRenderContext &ctx) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->installed || !window) return;
    const auto id = m->port.identity(window);
    if (!id) return;
    for (const auto &entry : m->pending) {
        if (entry.used && entry.approved && entry.geometry.owner_requested && entry.handle == handle &&
            entry.window == id && entry.staged.kind == PublicationKind::AcceptedOwnerDraw &&
            m->api->stageOwner(m->plugin, ctx, window, entry.native_token)) return;
    }
    for (const auto &entry : m->worker_samples) {
        if (entry.token && !entry.claimed && !entry.owner_proof && entry.approved &&
            entry.geometry.owner_requested && entry.handle == handle && entry.window == id &&
            entry.kind == PublicationKind::AcceptedOwnerDraw && Clock::now() < entry.expires &&
            m->api->stageOwner(m->plugin, ctx, window, entry.token)) return;
    }
#else
    (void)handle; (void)window; (void)ctx;
#endif
}

bool CHyprContinuationOutput::discard_staged(const StagedContinuation &staged) noexcept {
    for (auto &item : m->pending) if (item.used && item.staged == staged) item = {};
    return m->broker.discard_staged(staged);
}
bool CHyprContinuationOutput::bind_publication_receipt(const StagedContinuation &staged,
    std::shared_ptr<PublicationReceipt> receipt, std::uint64_t correlation) noexcept {
    return m->installed && m->broker.bind_publication_receipt(staged, std::move(receipt), correlation);
}
bool CHyprContinuationOutput::publish_notice(const ProducerNotice &notice) noexcept {
    return m->installed && m->broker.publish_notice(notice);
}
bool CHyprContinuationOutput::seal_collection(const SubmissionWitness &w) noexcept {
    return m->installed && m->validate_observations(w) && m->broker.seal_collection(w);
}
std::optional<ScreenTick> CHyprContinuationOutput::begin_output_tick(
    const ScopedContinuation &scope, const SubmissionWitness &w, Clock::time_point now, bool visible) noexcept {
    if (!m->installed) return std::nullopt;
    if (!m->validate_observations(w)) return std::nullopt;
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness()) {
        const auto *out = m->active(w);
        if (!out || !m->body_plan_context(*out)) return std::nullopt;
    }
#endif
    for (std::size_t i = 0; i < m->scopes.size(); ++i) {
        if (!m->scopes[i] || *m->scopes[i] != scope) continue;
        if (m->ticks[i]) {
#ifdef HYPRIMATE_DIAGNOSTICS
            std::fprintf(stderr, "[hyprimate] continuation tick refused: previous tick still held\n");
#endif
            continue;
        }
        auto tick = m->broker.begin_output_tick(scope, w, now, visible);
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!tick) std::fprintf(stderr, "[hyprimate] continuation tick refused by broker (serial=%llu frame=%llu)\n",
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.model_frame));
#endif
        if (tick) {
            m->ticks[i] = *tick;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
            if (body_witness()) m->body_started[i] = true;
#endif
        }
        return tick;
    }
    return std::nullopt;
}
std::optional<std::uint64_t> CHyprContinuationOutput::resolve_producer_token(
    const ScopedContinuation &scope, ProducerKey key) const noexcept {
    if (!m->installed || scope.key.prepared_generation != key.prepared_generation ||
        !m->declaration(key.prepared_generation, scope.key.declaration)) return std::nullopt;
    for (std::size_t i = 0; i < m->scopes.size(); ++i) if (m->scopes[i] && *m->scopes[i] == scope)
        for (const auto &owner : m->owners)
            if (owner.used && owner.producer == key && owner.scopes[i] && owner.native_token)
                return owner.native_token;
    return std::nullopt;
}
std::optional<std::size_t> CHyprContinuationOutput::resolve_body_tokens(
    const SubmissionWitness &w, WindowId window, std::span<std::uint64_t> tokens) const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty()) {
        const auto *out = m->active(w);
        const auto &body = m->body;
        if (!out || !m->body_dispatch(*out) || body.window != window ||
            !body.producer_token || tokens.empty() || !m->body_owner(*out, *body.event)) return std::nullopt;
        std::size_t index = 0, count = 0;
        for (; index < m->scopes.size(); ++index) if (m->scopes[index] && *m->scopes[index] == body.scope) break;
        if (index == m->scopes.size()) return std::nullopt;
        for (const auto &owner : m->owners) {
            if (!owner.used || !owner.scopes[index] || owner.window != window || !owner.native_token) continue;
            if (count == tokens.size()) return std::nullopt;
            tokens[count++] = owner.native_token;
        }
        return count;
    }
#endif
    const auto *out = m->find_epoch(w.output);
    if (!m->installed || !out || !out->active || out->witness != w || !window) return std::nullopt;
    std::size_t count = 0;
    for (const auto &owner : m->owners) {
        if (!owner.used || owner.window != window) continue;
        bool visible = false;
        for (std::size_t i = 0; i < m->scopes.size(); ++i) {
            if (!owner.scopes[i] || !m->scopes[i] || m->scopes[i]->key.output != w.output) continue;
            const auto scope = m->scopes[i]->scope;
            visible |= scope.kind == ScopeKind::Pinned ||
                (scope.kind == ScopeKind::Regular && scope.workspace == w.regular_workspace) ||
                (scope.kind == ScopeKind::Special && scope.workspace == w.special_workspace);
        }
        if (!visible) continue;
        if (std::find(tokens.begin(), tokens.begin() + count, owner.native_token) != tokens.begin() + count) continue;
        if (count == tokens.size()) return std::nullopt;
        tokens[count++] = owner.native_token;
    }
    return count;
#else
    (void)w; (void)window; (void)tokens;
    return std::nullopt;
#endif
}
std::optional<hyprimate::shader::ContinuationOutputFacts> CHyprContinuationOutput::output_facts(
    const ScopedContinuation &scope, const SubmissionWitness &w) const noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    const auto *out = m->find_epoch(w.output);
    if (!m->installed || !out || !out->active || out->witness != w || scope.key.output != w.output ||
        !m->declaration(scope.key.prepared_generation, scope.key.declaration)) return std::nullopt;
    std::size_t index = 0;
    for (; index < m->scopes.size(); ++index) if (m->scopes[index] && *m->scopes[index] == scope) break;
    if (index == m->scopes.size()) return std::nullopt;
    std::uint64_t seed = scope.key.prepared_generation ^ (w.output.monitor * 0x9e3779b97f4a7c15ULL) ^
        (w.output.incarnation * 0xbf58476d1ce4e5b9ULL) ^ scope.scope.workspace ^ (std::uint64_t(index + 1) << 32);
    if (!seed) seed = 1;
    return hyprimate::shader::ContinuationOutputFacts{
        {w.logical_x, w.logical_y, w.logical_width, w.logical_height}, w.scale,
        scope.scope.kind == ScopeKind::Regular ? static_cast<std::uint32_t>(index + 1) : 0u,
        scope.scope.kind == ScopeKind::Special ? static_cast<std::uint32_t>(index + 1) : 0u, seed};
#else
    (void)scope; (void)w;
    return std::nullopt;
#endif
}
std::optional<ContinuationPacket> CHyprContinuationOutput::packet(const ScreenTick &t, std::size_t i) const noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness() && !m->body_records(t)) return std::nullopt;
#endif
    auto packet = m->installed ? m->broker.packet(t, i) : std::nullopt;
#ifdef HYPRIMATE_DIAGNOSTICS
    if (packet) for (const auto &owner : m->owners) if (owner.used && owner.producer == packet->producer) {
        std::fprintf(stderr, "[hyprimate] continuation packet owner=%llu producer=%llu revision=%llu generation=%llu declaration=%u submission=%llu records=%u\n",
            static_cast<unsigned long long>(owner.window), static_cast<unsigned long long>(owner.native_token),
            static_cast<unsigned long long>(packet->revision.value),
            static_cast<unsigned long long>(packet->producer.prepared_generation),
            unsigned(t.continuation.key.declaration), static_cast<unsigned long long>(t.submission), unsigned(packet->records));
        break;
    }
#endif
    return packet;
}
bool CHyprContinuationOutput::with_packet_bytes(const ScreenTick &t, ContinuationPacketReader reader, void *data) const noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness()) {
        if (!m->body_records(t)) return false;
        const auto witness = m->plan_output->witness;
        if (!m->body_route(witness, *m->plan_context) || !m->body_records(t)) return false;
    }
#endif
    return m->installed && m->broker.with_packet_bytes(t, reader, data);
}
std::optional<ProducerNotice> CHyprContinuationOutput::notice(const ScreenTick &t, std::size_t i) const noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness() && !m->body_records(t)) return std::nullopt;
#endif
    auto notice = m->installed ? m->broker.notice(t, i) : std::nullopt;
#ifdef HYPRIMATE_DIAGNOSTICS
    if (notice && notice->kind == ProducerNoticeKind::OwnerDetached) {
        for (const auto &owner : m->owners) if (owner.used && owner.producer == notice->producer) {
            std::fprintf(stderr, "[hyprimate] continuation notice owner=%llu producer=%llu revision=%llu generation=%llu declaration=%u submission=%llu\n",
                static_cast<unsigned long long>(owner.window), static_cast<unsigned long long>(owner.native_token),
                static_cast<unsigned long long>(notice->revision.value),
                static_cast<unsigned long long>(notice->producer.prepared_generation), unsigned(notice->declaration),
                static_cast<unsigned long long>(t.submission));
            break;
        }
    }
#endif
    return notice;
}
bool CHyprContinuationOutput::stage_screen(const ScreenTick &t, const ScreenMaterial &s) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty()) {
        const auto under = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::UnderOwner);
        const auto post = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::PostWindows);
        if (s.placements & ~(under | post)) return false;
    }
#endif
    const auto *out = m->find_epoch(t.continuation.key.output);
    return m->installed && out && out->active && out->full_damage && out->witness.serial == t.submission &&
        m->broker.stage_screen(t, s);
#else
    (void)t; (void)s;
    return false;
#endif
}
bool CHyprContinuationOutput::account_placement(const ScreenTick &t, const SubmissionWitness &w,
    std::uint64_t placement, PlacementResult result) noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->body_package.empty()) {
        const auto *out = m->active(w);
        const auto &body = m->body;
        const auto under = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::UnderOwner);
        const auto post = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::PostWindows);
        const bool skipped_detached = out && placement == under && result == PlacementResult::Skipped &&
            m->body_plan_context(*out) && detached_scope(t.continuation);
        if (!out || (placement == under && !skipped_detached && (!m->body_dispatch(*out) || !body.accepted ||
                body.scope != t.continuation || body.revision != t.revision)) ||
            (placement == post && (!m->callback_event || !m->callback_context ||
                m->callback_event->kind != Render::Continuation::eEvent::DRAW ||
                m->callback_event->submission != out->native)) ||
            (placement != under && placement != post) ||
            !m->broker.account_placement(t, w, placement, result)) return false;
        if (placement != under || skipped_detached) return true;
        std::fprintf(stderr, "hyprimate continuation body placed output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu producer=%llu token=%llu revision=%llu generation=%llu declaration=%u\n",
            static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch),
            static_cast<unsigned long long>(body.window), static_cast<unsigned long long>(body.producer_token),
            static_cast<unsigned long long>(body.placement_token), static_cast<unsigned long long>(body.revision.value),
            static_cast<unsigned long long>(body.scope.key.prepared_generation), unsigned(body.scope.key.declaration));
        return true;
    }
#endif
    return m->installed && m->broker.account_placement(t, w, placement, result);
}
bool CHyprContinuationOutput::accept_screen_draw(const ScreenTick &t, const SubmissionWitness &w) noexcept {
#if defined(HYPRIMATE_CONTINUATION_WITNESS) && defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness()) {
        const auto *out = m->active(w);
        if (!out || !m->context_for(*out)) return false;
    }
#endif
    return m->installed && m->broker.accept_screen_draw(t, w);
}
bool CHyprContinuationOutput::reject_screen(const ScreenTick &t, const SubmissionWitness &w) noexcept {
    if (!m->installed || !m->broker.reject_screen(t, w)) return false;
    for (auto &tick : m->ticks) if (tick && tick->continuation == t.continuation &&
        tick->revision == t.revision && tick->submission == t.submission) tick.reset();
    return true;
}
std::optional<CommittedScreen> CHyprContinuationOutput::replay(const ScopedContinuation &scope,
    const SubmissionWitness &w) const noexcept {
    return m->installed && !body_witness() ? m->broker.replay(scope, w) : std::nullopt;
}
void CHyprContinuationOutput::retire_scope(const ScopedContinuation &scope) noexcept {
    m->retire_scope(scope);
}
bool CHyprContinuationOutput::queue(const SubmissionWitness &w,
    hyprimate::shader::ContinuationPlanStage stage, std::uint64_t token) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (body_witness() && (stage != hyprimate::shader::ContinuationPlanStage::PostWindows ||
            !m->plan_context || !m->body_route(w, *m->plan_context))) return false;
    const auto *out = m->active(w);
    return token && out && m->planning && m->plan_stage == stage && m->plan_output == out && m->plan_context &&
        !m->rendering_layer && m->api->queue(m->plugin, *m->plan_context, out->native, token);
#else
    (void)w; (void)stage; (void)token; return false;
#endif
}
bool CHyprContinuationOutput::accept_body(const SubmissionWitness &w, WindowId window) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty()) {
        auto *out = m->active(w);
        auto &body = m->body;
        if (!out || !m->body_dispatch(*out) || !body.paint_reserved || body.accepted || body.window != window ||
            !m->body_owner(*out, *body.event) || !m->body_route(w, *m->callback_context) ||
            m->active(w) != out || !m->body_dispatch(*out) ||
            !m->api->acceptBody(m->plugin, *m->callback_context, out->native, body.event->owner) ||
            m->active(w) != out || !m->body_dispatch(*out)) return false;
        body.accepted = true;
        std::fprintf(stderr, "hyprimate continuation body accepted output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu producer=%llu token=%llu revision=%llu generation=%llu declaration=%u\n",
            static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
            static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch),
            static_cast<unsigned long long>(window), static_cast<unsigned long long>(body.producer_token),
            static_cast<unsigned long long>(body.placement_token), static_cast<unsigned long long>(body.revision.value),
            static_cast<unsigned long long>(body.scope.key.prepared_generation), unsigned(body.scope.key.declaration));
        return true;
    }
#endif
    const auto *out = m->find_epoch(w.output);
    return m->installed && out && out->active && out->witness == w && m->callback_context && m->callback_event &&
        m->callback_event->kind == Render::Continuation::eEvent::BODY &&
        m->port.identity(m->callback_event->owner) == window &&
        m->api->acceptBody(m->plugin, *m->callback_context, out->native, m->callback_event->owner);
#else
    (void)w; (void)window; return false;
#endif
}

// The source-free fence provides no independently authorized wallpaper image.
bool CHyprContinuationOutput::with_post_wallpaper(const SubmissionWitness &,
    const hyprimate::shader::PostWallpaperRequest &, hyprimate::shader::PostWallpaperRender, void *) noexcept {
    return false;
}
bool CHyprContinuationOutput::with_original_wallpaper(const SubmissionWitness &,
    const hyprimate::shader::OriginalWallpaperRequest &,
    hyprimate::shader::OriginalWallpaperRender, void *) noexcept {
    return false;
}
bool CHyprContinuationOutput::validate_original_wallpaper(const SubmissionWitness &,
    const hyprimate::shader::OriginalWallpaperRequest &,
    const hyprimate::shader::OriginalWallpaperEvidence &) noexcept {
    return false;
}
bool CHyprContinuationOutput::original_wallpaper_identity_still_authorized(const SubmissionWitness &,
    const hyprimate::shader::OriginalWallpaperRequest &,
    const hyprimate::shader::OriginalWallpaperEvidence &) noexcept {
    return false;
}
std::optional<hyprimate::shader::ContinuationLayer> CHyprContinuationOutput::acquire_layer(
    const SubmissionWitness &w, const ScopedContinuation &scope, ScreenRevision revision, std::uint64_t placement,
    std::uint32_t width, std::uint32_t height, const hyprimate::shader::ContinuationGeometry &geometry) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    auto *out = m->active(w);
    auto *ctx = out ? m->context_for(*out) : nullptr;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (body_witness()) ctx = m->body_target_context(w, scope, revision, placement);
#endif
    const auto generation = scope.key.prepared_generation;
    const auto &d = geometry.destination;
    const auto &c = geometry.clip;
    if (!ctx || m->rendering_layer || !generation || !revision.value || !width || !height ||
        w.transform != 0 ||
        width > 8192 || height > 8192 || d.x != c.x || d.y != c.y || d.width != width || d.height != height ||
        c.x < 0 || c.y < 0 || !c.width || !c.height || c.width > width || c.height > height ||
        std::uint64_t(c.x) + c.width > w.width || std::uint64_t(c.y) + c.height > w.height ||
        geometry.u0 != 0 || geometry.v0 != 0 || geometry.u1 != 1 || geometry.v1 != 1 ||
        reinterpret_cast<std::uintptr_t>(eglGetCurrentContext()) != out->native.eglContext ||
        reinterpret_cast<std::uintptr_t>(eglGetCurrentDisplay()) != out->native.eglDisplay ||
        m->next_lease == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
    const auto scene = ctx->m_data.mainFB;
    if (!scene || reinterpret_cast<std::uintptr_t>(scene.get()) != out->native.mainFB ||
        hyprimate::shader::hyprland::alpha_format(scene->m_drmFormat) != DRM_FORMAT_ABGR8888) return std::nullopt;
    const auto encoding = scene->imageDescription();
    if (!encoding) return std::nullopt;
    const ScreenTick *match = nullptr;
    for (const auto &tick : m->ticks) {
        if (!tick || tick->continuation != scope || scope.key.output != w.output ||
            tick->submission != w.serial || tick->revision != revision) continue;
        if (match) return std::nullopt;
        match = &*tick;
    }
    if (!match || !m->declaration(generation, match->continuation.key.declaration)) return std::nullopt;
    const auto bytes = std::uint64_t(width) * height * 4;
    std::uint64_t total = 0;
    Impl::LayerSlot *slot = nullptr;
    for (auto &entry : m->layers) {
        if (entry.image) total += std::uint64_t(entry.image->m_size.x) * std::uint64_t(entry.image->m_size.y) * 4;
        if (!slot && !entry.lease.lease && !entry.borrowed && entry.image &&
            entry.output == w.output && entry.image->m_size == Vector2D(double(width), double(height)) &&
            hyprimate::gl::native_current(entry.image)) slot = &entry;
    }
    if (!slot) {
        for (auto &entry : m->layers) if (!entry.lease.lease && !entry.borrowed && !entry.image) { slot = &entry; break; }
        if (!slot || bytes > Impl::MAX_LAYER_BYTES || total > Impl::MAX_LAYER_BYTES - bytes) return std::nullopt;
        try {
            hyprimate::gl::CRawGlBracket<1> guard({.framebuffer = 0});
            auto image = hyprimate::gl::retain_native(g_pHyprRenderer->createFB("hyprimate continuation private"));
            if (!image || !hyprimate::gl::allocate_framebuffer(*image, width, height, DRM_FORMAT_ABGR8888))
                return std::nullopt;
            slot->image = std::move(image);
        } catch (...) { return std::nullopt; }
    }
    auto *fb = dynamic_cast<Render::GL::CGLFramebuffer *>(slot->image.get());
    const auto texture = slot->image->getTexture();
    if (!fb || !slot->image->isAllocated() || slot->image->getMirrorTexture() ||
        !fb->getFBID() || !texture || !texture->m_texID || texture->m_type != Render::TEXTURE_RGBA ||
        texture->m_size != Vector2D(double(width), double(height)) || !hyprimate::gl::native_current(slot->image)) {
        slot->image.reset();
        slot->output = {};
        return std::nullopt;
    }
    // The source-free pass writes in the scene's working encoding. This is
    // host color metadata for a fresh, independent destination, not a scene loan.
    slot->image->setImageDescription(encoding);
    // Raw GLSL puts logical top at high GL y. Hyprland samples native output
    // textures with their top at v=0. Flip the private image, not scene damage.
    texture->m_transform = HYPRUTILS_TRANSFORM_FLIPPED_180;
    slot->scope = match->continuation;
    slot->output = w.output;
    slot->rendered = false;
    slot->lease = {++m->next_lease, generation, w.context, width, height, revision, placement, geometry,
        hyprimate::shader::ContinuationLayerState::Candidate};
    return slot->lease;
#else
    (void)w; (void)scope; (void)revision; (void)placement; (void)width; (void)height; (void)geometry;
    return std::nullopt;
#endif
}
bool CHyprContinuationOutput::with_layer_target(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer, hyprimate::shader::ContinuationRender render, void *data) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    auto *out = m->active(w);
    auto *ctx = out ? m->context_for(*out) : nullptr;
    if (!ctx || !render || m->rendering_layer || layer.state != hyprimate::shader::ContinuationLayerState::Candidate ||
        reinterpret_cast<std::uintptr_t>(eglGetCurrentContext()) != out->native.eglContext ||
        reinterpret_cast<std::uintptr_t>(eglGetCurrentDisplay()) != out->native.eglDisplay) return false;
    for (auto &slot : m->layers) {
        if (!slot.image || slot.borrowed || slot.rendered || slot.output != w.output ||
            !Impl::same_layer(slot.lease, layer) || !hyprimate::gl::native_current(slot.image)) continue;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        const auto scope = slot.scope;
        if (body_witness() && m->body_target_context(w, scope, layer.revision, layer.placement) != ctx)
            return false;
#endif
        bool current = false;
        for (const auto &tick : m->ticks)
            current |= tick && tick->continuation == slot.scope && tick->submission == w.serial &&
                tick->revision == layer.revision;
        if (!current) return false;
        auto image = slot.image;
        auto *fb = dynamic_cast<Render::GL::CGLFramebuffer *>(image.get());
        auto texture = image->getTexture();
        const auto scene = ctx->m_data.mainFB;
        const auto output = ctx->m_data.outFB;
        const auto scene_color = scene ? scene->getTexture() : nullptr;
        const auto output_color = output ? output->getTexture() : nullptr;
        if (!fb || !texture || !texture->m_texID || !fb->getFBID() || !scene_color || !output ||
            image == scene || image == output || texture->m_texID == scene_color->m_texID ||
            (output_color && texture->m_texID == output_color->m_texID)) return false;
        if (!output_color) {
            // The acquired GL swapchain can be backed by an imported renderbuffer.
            // Require its exact framebuffer; the private color is a fresh GL texture.
            auto *rb = dynamic_cast<Render::GL::CGLRenderbuffer *>(ctx->m_currentRenderbuffer.get());
            if (!rb || !rb->good() || rb->getFB() != output ||
                reinterpret_cast<std::uintptr_t>(rb) != out->native.renderbuffer) return false;
        }
        bool ok = false;
        slot.borrowed = true;
        m->rendering_layer = true;
        {
            hyprimate::gl::CRawGlBracket<1> guard({.viewport_width = static_cast<GLsizei>(layer.width),
                .viewport_height = static_cast<GLsizei>(layer.height), .framebuffer = fb->getFBID()});
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fb->getFBID());
            const bool valid = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                hyprimate::gl::framebuffer_attachment_is(GL_COLOR_ATTACHMENT0, texture->m_texID, GL_TEXTURE) &&
                hyprimate::gl::framebuffer_has_single_draw_buffer(GL_COLOR_ATTACHMENT0);
            if (valid) {
#ifdef HYPRIMATE_CONTINUATION_WITNESS
                if (body_witness() && !layer.placement) m->body_scratch = &slot;
#endif
                ok = render(data, {fb->getFBID(), texture->m_texID, layer.width, layer.height});
#ifdef HYPRIMATE_CONTINUATION_WITNESS
                m->body_scratch = nullptr;
#endif
                glBindFramebuffer(GL_FRAMEBUFFER, fb->getFBID());
                ok = ok && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                    hyprimate::gl::framebuffer_attachment_is(GL_COLOR_ATTACHMENT0, texture->m_texID, GL_TEXTURE) &&
                    hyprimate::gl::framebuffer_has_single_draw_buffer(GL_COLOR_ATTACHMENT0);
            }
        }
        m->rendering_layer = false;
        slot.borrowed = false;
        if (!ok || !m->active(w) || !slot.image || !Impl::same_layer(slot.lease, layer)) return false;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
        if (body_witness() && m->body_target_context(w, scope, layer.revision, layer.placement) != ctx)
            return false;
#endif
        slot.rendered = true;
        return true;
    }
    return false;
#else
    (void)w; (void)layer; (void)render; (void)data; return false;
#endif
}
bool CHyprContinuationOutput::promote_layer(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    if (!m->installed || !m->result_authority || m->result_authority->witness != w ||
        !m->result_authority->success ||
        layer.state != hyprimate::shader::ContinuationLayerState::Candidate) return false;
    for (auto &slot : m->layers) {
        if (!slot.image || slot.borrowed || !slot.rendered || slot.output != w.output ||
            !Impl::same_layer(slot.lease, layer)) continue;
        const auto revision = m->broker.committed_revision(slot.scope, *m->result_authority);
        if (!revision || *revision != layer.revision) return false;
        slot.lease.state = hyprimate::shader::ContinuationLayerState::Committed;
        return true;
    }
    return false;
#else
    (void)w; (void)layer; return false;
#endif
}
void CHyprContinuationOutput::release_layer(const hyprimate::shader::ContinuationLayer &layer) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    for (auto &slot : m->layers) if (slot.image && Impl::same_layer(slot.lease, layer)) {
        slot.lease = {};
        slot.rendered = false;
        return;
    }
#else
    (void)layer;
#endif
}
bool CHyprContinuationOutput::begin_paint(const SubmissionWitness &w, std::uint64_t token,
    const hyprimate::shader::ContinuationLayer &layer) noexcept {
#if defined(HYPRIMATE_HAS_CONTINUATION_FENCE)
    auto *out = m->active(w);
    auto *ctx = out ? m->context_for(*out) : nullptr;
    if (!m->validate_observations(w)) return false;
    const auto *event = m->callback_event;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (!m->body_package.empty() && event && event->kind == Render::Continuation::eEvent::BODY) {
        auto &body = m->body;
        if (!out || !ctx || !event || m->body_target_context(w, body.scope, layer.revision, token) != ctx ||
            !token || token != layer.placement || layer.state != hyprimate::shader::ContinuationLayerState::Candidate ||
            w.transform != 0 || m->rendering_layer ||
            ctx->m_data.currentFB != ctx->m_data.mainFB ||
            (ctx->m_data.projectionType != Render::RPT_MONITOR && ctx->m_data.projectionType != Render::RPT_OUTPUT) ||
            (ctx->m_data.renderModif.enabled && !ctx->m_data.renderModif.modifs.empty())) return false;
        for (auto &slot : m->layers) {
            if (!slot.image || slot.borrowed || !slot.rendered || slot.output != w.output ||
                slot.scope != body.scope || !Impl::same_layer(slot.lease, layer) ||
                !hyprimate::gl::native_current(slot.image)) continue;
            const auto image = slot.image;
            const auto texture = image->getTexture();
            const auto scene = ctx->m_data.mainFB;
            const auto output = ctx->m_data.outFB;
            const auto scene_color = scene->getTexture();
            const auto output_color = output->getTexture();
            auto *main_fb = dynamic_cast<Render::GL::CGLFramebuffer *>(scene.get());
            GLint binding = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
            if (!texture || !texture->m_texID || texture->m_type != Render::TEXTURE_RGBA ||
                !scene_color || !scene_color->m_texID || !main_fb || !main_fb->isAllocated() ||
                !main_fb->getFBID() || static_cast<GLuint>(binding) != main_fb->getFBID() ||
                glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
                !hyprimate::gl::framebuffer_attachment_is(GL_COLOR_ATTACHMENT0, scene_color->m_texID, GL_TEXTURE) ||
                !hyprimate::gl::framebuffer_has_single_draw_buffer(GL_COLOR_ATTACHMENT0) ||
                image == scene || image == output || texture->m_texID == scene_color->m_texID ||
                (output_color && texture->m_texID == output_color->m_texID) ||
                !hyprimate::shader::hyprland::same_encoding(scene, image)) return false;
            if (!output_color) {
                auto *rb = dynamic_cast<Render::GL::CGLRenderbuffer *>(ctx->m_currentRenderbuffer.get());
                if (!rb || !rb->good() || rb->getFB() != output ||
                    reinterpret_cast<std::uintptr_t>(rb) != out->native.renderbuffer) return false;
            }
            const auto &clip = layer.geometry.clip;
            auto damage = event->damage->copy().intersect(clip.x, clip.y, clip.width, clip.height);
            if (!ctx->m_data.clipBox.empty()) damage.intersect(CRegion{ctx->m_data.clipBox});
            if (damage.empty()) return false;
            if (!m->api->paint(m->plugin, *ctx, out->native) ||
                m->active(w) != out || !m->body_dispatch(*out)) return false;
            if (!m->broker.note_screen_paint(slot.scope, layer.revision, w)) {
                m->api->invalidate(m->plugin, out->monitor);
                return false;
            }
            body.paint_reserved = true;
            std::fprintf(stderr, "hyprimate continuation body reserved output=%llu incarnation=%llu submission=%llu exclusion=%llu owner=%llu producer=%llu token=%llu revision=%llu generation=%llu declaration=%u\n",
                static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.output.incarnation),
                static_cast<unsigned long long>(w.serial), static_cast<unsigned long long>(w.exclusion_epoch),
                static_cast<unsigned long long>(body.window), static_cast<unsigned long long>(body.producer_token),
                static_cast<unsigned long long>(token), static_cast<unsigned long long>(layer.revision.value),
                static_cast<unsigned long long>(body.scope.key.prepared_generation), unsigned(body.scope.key.declaration));
            bool drawn = false;
            try {
                const CBodyDrawState saved{*ctx};
                ctx->m_data.currentWindow.reset();
                ctx->m_data.surface.reset();
                Render::GL::CHyprOpenGLImpl::STextureRenderData data{};
                data.damage = &damage;
                data.allowDim = false;
                data.allowCustomUV = false;
                const hyprimate::gl::NativeMeshSamplers samplers;
                Render::GL::g_pHyprOpenGL->renderTexture(*ctx, texture,
                    CBox{double(layer.geometry.destination.x), double(layer.geometry.destination.y),
                        double(layer.width), double(layer.height)}, data);
                drawn = true;
            } catch (...) {}
            const bool ok = drawn && glGetError() == GL_NO_ERROR && m->active(w) == out &&
                m->body_dispatch(*out) && m->real_route(*out, *ctx) && Impl::same_layer(slot.lease, layer);
            if (!ok && m->installed) m->api->invalidate(m->plugin, out->monitor);
            return ok;
        }
        return false;
    }
#endif
    // This witness profile accepts only queued PostWindows DRAW receipts.
    if (!ctx || !event || event->kind != Render::Continuation::eEvent::DRAW || !event->damage ||
        event->token != token || !token || w.transform != 0 || m->rendering_layer ||
        ctx->m_data.currentFB != ctx->m_data.mainFB ||
        (ctx->m_data.projectionType != Render::RPT_MONITOR && ctx->m_data.projectionType != Render::RPT_OUTPUT) ||
        (ctx->m_data.renderModif.enabled && !ctx->m_data.renderModif.modifs.empty())) return false;
#ifdef HYPRIMATE_CONTINUATION_WITNESS
    if (body_witness() && (!m->body_route(w, *ctx) || m->active(w) != out)) return false;
#endif
    for (auto &slot : m->layers) {
        if (!slot.image || slot.borrowed || !slot.rendered || slot.output != w.output ||
            !Impl::same_layer(slot.lease, layer) || !hyprimate::gl::native_current(slot.image) ||
            (layer.state == hyprimate::shader::ContinuationLayerState::Candidate && layer.placement != token))
            continue;
        if (layer.state == hyprimate::shader::ContinuationLayerState::Candidate) {
            bool current = false;
            for (const auto &tick : m->ticks)
                current |= tick && tick->continuation == slot.scope && tick->submission == w.serial &&
                    tick->revision == layer.revision;
            if (!current) return false;
        } else {
            const auto committed = m->broker.replay(slot.scope, w);
            if (!committed || committed->revision != layer.revision) return false;
        }
        const auto &clip = layer.geometry.clip;
        if (!hyprimate::shader::hyprland::same_encoding(ctx->m_data.mainFB, slot.image)) return false;
        auto damage = event->damage->copy().intersect(clip.x, clip.y, clip.width, clip.height);
        if (!ctx->m_data.clipBox.empty()) damage.intersect(CRegion{ctx->m_data.clipBox});
        if (damage.empty()) return false;
        if (!m->api->paint(m->plugin, *ctx, out->native)) return false;
        if (!m->broker.note_screen_paint(slot.scope, layer.revision, w)) {
            m->api->invalidate(m->plugin, out->monitor);
            return false;
        }
        Render::GL::CHyprOpenGLImpl::STextureRenderData data{};
        data.damage = &damage;
        data.a = 1.F;
        const hyprimate::gl::NativeMeshSamplers samplers;
        Render::GL::g_pHyprOpenGL->renderTexture(*ctx, slot.image->getTexture(),
            CBox{0, 0, double(layer.width), double(layer.height)}, data);
        const bool ok = glGetError() == GL_NO_ERROR && m->active(w) && Impl::same_layer(slot.lease, layer);
        if (!ok && m->installed) m->api->invalidate(m->plugin, out->monitor);
        return ok;
    }
    return false;
#else
    (void)w; (void)token; (void)layer; return false;
#endif
}

std::optional<FrameStamp> CHyprContinuationOutput::last_stamp(MonitorId monitor) const noexcept {
    if (!m->installed || !monitor) return std::nullopt;
    for (const auto &frame : m->frames)
        if (frame.monitor && frame.stamp.monitor == monitor && frame.stamp.frame) return frame.stamp;
    return std::nullopt;
}
