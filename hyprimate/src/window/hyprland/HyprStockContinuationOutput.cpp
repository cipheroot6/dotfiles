#include "HyprStockContinuationOutput.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>

#include <aquamarine/output/Output.hpp>
#include <hyprland/src/output/MonitorResources.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>

#include "HyprContinuationOutputImpl.hpp"
#include "shader/hyprland/HyprWallpaperSource.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"

using namespace hyprimate::animation;

#ifdef HYPRIMATE_DIAGNOSTICS
#define STOCK_DENY(reason) std::fprintf(stderr, "[hyprimate] stock continuation denied: %s\n", reason)
#else
#define STOCK_DENY(reason) ((void)0)
#endif

namespace {
    struct RasterPoolReceipt {
        std::uint64_t output, incarnation, submission, placement, monotonic_ns;
        std::uint32_t width, height;
        bool allocated;
    };
    struct RasterPoolReceipts {
        std::array<RasterPoolReceipt, 256> entries;
        std::size_t count = 0, dropped = 0;
    };
    thread_local RasterPoolReceipts *raster_pool_receipts = nullptr;

    bool raster_pool_detail_enabled() noexcept {
        static const bool enabled = [] {
            const char *tail = std::getenv("HYPRIMATE_BURN_TAIL_COST");
            const char *detail = std::getenv("HYPRIMATE_BURN_RASTER_DETAIL");
            return tail && detail && std::strcmp(tail, "1") == 0 && std::strcmp(detail, "1") == 0;
        }();
        return enabled;
    }

    class TailCost {
      public:
        TailCost(const char *stage, const SubmissionWitness &w) noexcept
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

    constexpr auto UNDER = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::UnderOwner);
    constexpr auto POST = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::PostWindows);
    constexpr auto POST_WALLPAPER = std::uint64_t{1} << static_cast<unsigned>(hyprimate::shader::ContinuationPlacement::PostWallpaper);

    // Plugin-owned pass element for a continuation placement.
    // It carries only host-issued identity; every fact is revalidated at execution.
    class CStockPassElement final : public IPassElement {
      public:
        CStockPassElement(CHyprStockContinuationOutput *host, std::weak_ptr<int> alive, SubmissionWitness witness,
            std::uint64_t token, CBox box, double scale, WindowId owner = 0)
            : m_host(host), m_alive(std::move(alive)), m_witness(witness), m_token(token),
              m_box(box), m_scale(scale), m_owner(owner) {}
        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            if (!m_alive.lock() || !m_host) return {};
            m_host->execute_element(m_witness, m_token, ctx, CRegion{m_box}, m_owner);
            return {};
        }
        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        const char *passName() override { return "hyprimate-continuation"; }
        ePassElementType type() override { return EK_CUSTOM; }
        std::optional<CBox> boundingBox(Render::CRenderContext &) override {
            return m_box.copy().scale(1.0 / m_scale).round();
        }
        CRegion opaqueRegion(Render::CRenderContext &) override { return {}; }

      private:
        CHyprStockContinuationOutput *m_host;
        std::weak_ptr<int> m_alive;
        SubmissionWitness m_witness;
        std::uint64_t m_token;
        CBox m_box;
        double m_scale;
        WindowId m_owner;
    };
}

CHyprStockContinuationOutput *CHyprStockContinuationOutput::s_capture_owner = nullptr;

bool CHyprStockContinuationOutput::observation_scope(const ScopedContinuation &scope) const noexcept {
    const auto *decl = m->declaration(scope.key.prepared_generation, scope.key.declaration);
    return decl && decl->observation_scope == hyprimate::shader::ContinuationObservationScope::CurrentOutput;
}

void CHyprStockContinuationOutput::remove_capture_hooks() noexcept {
    m_capture_hooks_active = false;
    for (auto &foot : m_feet) {
        if (!foot.capture_dirty) continue;
        if (const auto monitor = foot.native_monitor.lock()) {
            if (monitor->resources()) monitor->resources()->invalidateMirrorFB();
            monitor->m_damage.damageEntire();
            monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
        }
    }
    if (m_commit_hook) HyprlandAPI::removeFunctionHook(m->plugin, m_commit_hook);
    if (m_save_hook) HyprlandAPI::removeFunctionHook(m->plugin, m_save_hook);
    m_commit_hook = nullptr;
    m_save_hook = nullptr;
    if (s_capture_owner == this) s_capture_owner = nullptr;
}

bool CHyprStockContinuationOutput::save_mirror_hook(Render::GL::CHyprOpenGLImpl *gl,
    Render::CRenderContext &ctx, const CBox &box) {
    auto *self = s_capture_owner;
    const auto original = reinterpret_cast<bool (*)(Render::GL::CHyprOpenGLImpl *, Render::CRenderContext &, const CBox &)>(
        self->m_save_hook->m_original);
    const auto monitor = ctx.m_data.pMonitor.lock();
    auto *foot = monitor ? self->footprint(self->m->port.monitor_identity(monitor), false) : nullptr;
    if (!monitor) {
        bool dirty = false;
        for (const auto &entry : self->m_feet) dirty |= entry.capture_dirty;
        if (dirty) return false;
    }
    if (!foot || !foot->capture_dirty) return original(gl, ctx, box);
    bool latest = false;
    for (const auto &frame : self->m->frames)
        if (frame.monitor.lock() == monitor && frame.stamp.frame && frame.stamp.frame == foot->repair_frame)
            latest = true;
    const auto size = monitor->m_transformedSize;
    const bool positive_size = size.x > 0 && size.y > 0;
    const bool hook_route = ctx.active() && ctx.m_mode == Render::RENDER_MODE_NORMAL &&
        ctx.m_swapchainAcquired && !ctx.readOnlyEffects() && !ctx.m_renderingCapture &&
        !ctx.m_renderingSnapshot && !ctx.m_gl.fakeFrame && positive_size;
    CRegion missing;
    if (hook_route) {
        missing = CRegion{0, 0, size.x, size.y};
        missing.subtract(ctx.m_data.finalDamage);
    }
    const bool repair = latest && foot->native_monitor.lock() == monitor && hook_route && missing.empty();
    if (repair && original(gl, ctx, box)) {
        const auto frame = foot->repair_frame;
        foot->capture_dirty = false;
        foot->repair_frame = 0;
        std::fprintf(stderr, "[hyprimate] stock continuation capture repaired output=%llu frame=%llu\n",
            static_cast<unsigned long long>(foot->monitor), static_cast<unsigned long long>(frame));
        return true;
    }
    monitor->m_damage.damageEntire();
    monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
    return false;
}

void CHyprStockContinuationOutput::output_commit_hook(Screenshare::CScreenshareManager *manager,
    PHLMONITOR monitor, bool prepared) {
    auto *self = s_capture_owner;
    const auto original = reinterpret_cast<void (*)(Screenshare::CScreenshareManager *, PHLMONITOR, bool)>(
        self->m_commit_hook->m_original);
    const auto *foot = monitor ? self->footprint(self->m->port.monitor_identity(monitor), false) : nullptr;
    const bool dirty = foot && foot->capture_dirty;
    if (dirty && monitor->needsACopyFB()) {
        monitor->m_damage.damageEntire();
        monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
    }
    original(manager, monitor, prepared && !dirty);
}

CHyprStockContinuationOutput::CHyprStockContinuationOutput(void *plugin, CHyprWindowPort &port, ContinuationBroker &broker)
    : CHyprContinuationOutput(plugin, port, broker) {}

CHyprStockContinuationOutput::~CHyprStockContinuationOutput() {
    remove_capture_hooks();
    m_alive.reset();
    m_present.clear();
}

bool CHyprStockContinuationOutput::install() noexcept {
    if (m->installed || !m->callbacks) return false;
    const auto version = HyprlandAPI::getHyprlandVersion(m->plugin);
    // This release implements dirty as GIT_DIRTY != "", which is true for both
    // "clean" and "dirty". Pin every informative release field instead.
    const bool supported_version = version.hash == "11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947" &&
        version.tag == "v0.57.2" && version.branch == "v0.57.2" &&
        version.message == "VERSION: bump to 0.57.2" && version.commits == "8015";
#ifdef HYPRIMATE_DIAGNOSTICS
    std::fprintf(stderr, "[hyprimate] stock capture version=%s supported=%d occupied=%d\n",
        version.hash.c_str(), int(supported_version), int(s_capture_owner != nullptr));
#endif
    if (!s_capture_owner && supported_version) {
        const auto exact = [](const std::vector<SFunctionMatch> &matches, const char *signature) -> void * {
            void *address = nullptr;
            unsigned count = 0;
            for (const auto &match : matches) if (match.demangled == signature) {
                address = match.address;
                ++count;
            }
            return count == 1 ? address : nullptr;
        };
        const auto save = exact(HyprlandAPI::findFunctionsByName(m->plugin, "saveBufferForMirror"),
            "Render::GL::CHyprOpenGLImpl::saveBufferForMirror(Render::CRenderContext&, Hyprutils::Math::CBox const&)");
        const auto commit = exact(HyprlandAPI::findFunctionsByName(m->plugin, "onOutputCommit"),
            "Screenshare::CScreenshareManager::onOutputCommit(Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, bool)");
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] stock capture hooks save=%d commit=%d\n",
            int(save != nullptr), int(commit != nullptr));
#endif
        if (save && commit) {
            s_capture_owner = this;
            m_save_hook = HyprlandAPI::createFunctionHook(m->plugin, save, reinterpret_cast<const void *>(&save_mirror_hook));
            m_commit_hook = HyprlandAPI::createFunctionHook(m->plugin, commit, reinterpret_cast<const void *>(&output_commit_hook));
            if (m_save_hook && m_commit_hook && m_save_hook->hook() && m_commit_hook->hook())
                m_capture_hooks_active = true;
            else
                remove_capture_hooks();
        }
    }
#ifdef HYPRIMATE_DIAGNOSTICS
    std::fprintf(stderr, "[hyprimate] stock capture enforcement active=%d\n", int(m_capture_hooks_active));
#endif
    m->installed = true;
    return true;
}

std::uint64_t &CHyprStockContinuationOutput::incarnation(MonitorId monitor) noexcept {
    for (std::size_t i = 0; i < m_incarnation_monitor.size(); ++i)
        if (m_incarnation_monitor[i] == monitor) return m_incarnations[i];
    for (std::size_t i = 0; i < m_incarnation_monitor.size(); ++i)
        if (!m_incarnation_monitor[i]) {
            m_incarnation_monitor[i] = monitor;
            m_incarnations[i] = 1;
            return m_incarnations[i];
        }
    // More monitors than slots: reuse the last, which only costs a spurious epoch bump.
    m_incarnation_monitor.back() = monitor;
    m_incarnations.back() = 1;
    return m_incarnations.back();
}

CHyprStockContinuationOutput::Output *CHyprStockContinuationOutput::find(const PHLMONITOR &monitor) noexcept {
    for (auto &o : m_outputs) if (o.used && o.monitor.lock() == monitor) return &o;
    return nullptr;
}
CHyprStockContinuationOutput::Output *CHyprStockContinuationOutput::find(MonitorId monitor) noexcept {
    for (auto &o : m_outputs) if (o.used && o.witness.output.monitor == monitor) return &o;
    return nullptr;
}
CHyprStockContinuationOutput::Output *CHyprStockContinuationOutput::find(const SubmissionWitness &w) noexcept {
    for (auto &o : m_outputs) if (o.used && o.witness == w) return &o;
    return nullptr;
}

Render::CRenderContext *CHyprStockContinuationOutput::context_for(const Output &out) const noexcept {
    // consumer planning at RENDER_POST_WALLPAPER or RENDER_POST_WINDOWS, and the element's own draw.
    if (m_planning && m_plan_output == &out) return m_plan_context;
    if (m_draw_output == &out) return m_draw_context;
    return nullptr;
}

bool CHyprStockContinuationOutput::live_route(const Output &out, Render::CRenderContext &ctx, bool owner_draw) const noexcept {
    const auto monitor = out.monitor.lock();
    return monitor && m->port.session_unlocked() && ctx.active() && ctx.m_mode == Render::RENDER_MODE_NORMAL &&
        ctx.m_swapchainAcquired && !ctx.readOnlyEffects() && !ctx.m_renderingSnapshot && !ctx.m_renderingCapture &&
        !ctx.m_gl.fakeFrame && !ctx.m_gl.applyFinalShader && (owner_draw || !ctx.m_data.renderingTransformedSource) &&
        ctx.m_data.mouseZoomFactor == 1.F && ctx.m_data.pMonitor.lock() == monitor &&
        &Render::IHyprRenderer::currentPass(ctx) == &ctx.m_pass && !monitor->isMirror() &&
        WorkspaceCaptureScope::for_context(ctx) == nullptr && !WorkspaceCaptureScope::is_destination_live(ctx) &&
        monitor->m_position.x == out.witness.logical_x && monitor->m_position.y == out.witness.logical_y &&
        monitor->m_size.x == out.witness.logical_width && monitor->m_size.y == out.witness.logical_height &&
        m->port.workspace_identity(monitor->m_activeWorkspace) == out.witness.regular_workspace &&
        m->port.workspace_identity(monitor->m_activeSpecialWorkspace) == out.witness.special_workspace &&
        monitor->m_scale == out.witness.scale &&
        monitor->m_transformedSize.x == out.witness.width && monitor->m_transformedSize.y == out.witness.height;
}
#ifdef HYPRIMATE_DIAGNOSTICS
const char *CHyprStockContinuationOutput::live_route_failure(const Output &out, Render::CRenderContext &ctx) const noexcept {
    const auto monitor = out.monitor.lock();
    if (!monitor) return "monitor_mismatch";
    if (!m->port.session_unlocked()) return "locked";
    if (!ctx.active()) return "inactive";
    if (ctx.m_mode != Render::RENDER_MODE_NORMAL) return "mode";
    if (!ctx.m_swapchainAcquired) return "swapchain";
    if (ctx.readOnlyEffects()) return "readonly";
    if (ctx.m_renderingSnapshot) return "snapshot";
    if (ctx.m_renderingCapture) return "capture";
    if (ctx.m_gl.fakeFrame) return "fake";
    if (ctx.m_gl.applyFinalShader) return "final_shader";
    if (ctx.m_data.renderingTransformedSource) return "transformed_source";
    if (ctx.m_data.mouseZoomFactor != 1.F) return "zoom";
    if (ctx.m_data.pMonitor.lock() != monitor) return "monitor_mismatch";
    if (&Render::IHyprRenderer::currentPass(ctx) != &ctx.m_pass) return "pass";
    if (monitor->isMirror()) return "mirror";
    if (WorkspaceCaptureScope::for_context(ctx) || WorkspaceCaptureScope::is_destination_live(ctx)) return "workspace_capture";
    if (monitor->m_position.x != out.witness.logical_x || monitor->m_position.y != out.witness.logical_y) return "position";
    if (monitor->m_size.x != out.witness.logical_width || monitor->m_size.y != out.witness.logical_height) return "size";
    if (m->port.workspace_identity(monitor->m_activeWorkspace) != out.witness.regular_workspace) return "workspace";
    if (m->port.workspace_identity(monitor->m_activeSpecialWorkspace) != out.witness.special_workspace) return "special_workspace";
    if (monitor->m_scale != out.witness.scale) return "scale";
    if (monitor->m_transformedSize.x != out.witness.width || monitor->m_transformedSize.y != out.witness.height) return "transformed_size";
    return "unknown";
}
#endif

void CHyprStockContinuationOutput::attach_present(const PHLMONITOR &monitor) noexcept {
    if (!monitor || !monitor->m_output) return;
    for (const auto &entry : m_present) if (entry.monitor.lock() == monitor) return;
    const auto id = m->port.monitor_identity(monitor);
    const PHLMONITORREF weak{monitor};
    const std::weak_ptr<int> alive = m_alive;
    try {
        auto listener = monitor->m_output->events.present.listen(
            [this, id, alive](const Aquamarine::IOutput::SPresentEvent &event) {
                if (!alive.lock()) return;
                if (!event.presented) {
                    // A frame the output did not present is not evidence of a committed wake.
                    if (auto *o = find(id); o && o->composed) fail(*o, "output did not present the frame");
                    return;
                }
                frame_presented(id);
            });
        m_present.push_back({weak, std::move(listener)});
    } catch (...) {}
}

void CHyprStockContinuationOutput::fail(Output &o, const char *reason) noexcept {
    const auto w = o.witness;
    const auto id = w.output.monitor;
    STOCK_DENY(reason);
    // Close the broker's in-flight transaction with a failure, never a success.
    if (o.composed) {
        if (o.queued) m->broker.commit_result(CommitReceipt{w, o.commit_id, false, ContinuationEvidence::Stock});
        else m->broker.cancel_unassociated(w);
    }
    m->broker.revoke_output(w.output);
    incarnation(id) += 1;
    m->discard_layers(w.output);
    for (std::size_t i = 0; i < m->scopes.size(); ++i) {
        if (!m->scopes[i] || m->scopes[i]->key.output != w.output) continue;
#ifdef HYPRIMATE_DIAGNOSTICS
        m->report_sealed_retired(*m->scopes[i], "output");
#endif
        m->clear_scope(i);
    }
    for (auto &tick : m->ticks) if (tick && tick->continuation.key.output == w.output) tick.reset();
    for (auto &sample : m->worker_samples)
        if (sample.token && sample.stamp.monitor == id) m->cancel_sample(sample);
    for (auto &item : m->pending) {
        if (!item.used || item.stamp.monitor != id) continue;
        m->broker.revoke_staged(item.staged);
        item = {};
    }
    if (m_result_authority && m_result_authority->witness == w) m_result_authority.reset();
    if (m_plan_output == &o) { m_plan_output = nullptr; m_plan_context = nullptr; m_planning = false; }
    o = {};
    if (m->callbacks) m->callbacks->on_revoked(w);
}

CHyprStockContinuationOutput::Footprint *CHyprStockContinuationOutput::footprint(MonitorId monitor, bool create) noexcept {
    for (auto &entry : m_feet) if (entry.monitor == monitor && monitor) return &entry;
    if (!create) return nullptr;
    for (auto &entry : m_feet) if (!entry.monitor) { entry = {}; entry.monitor = monitor; return &entry; }
    return nullptr;
}
const CHyprStockContinuationOutput::Footprint *CHyprStockContinuationOutput::footprint(MonitorId monitor) const noexcept {
    for (const auto &entry : m_feet) if (entry.monitor == monitor && monitor) return &entry;
    return nullptr;
}

void CHyprStockContinuationOutput::frame(const PHLMONITOR &monitor, const FrameStamp &stamp) noexcept {
    CHyprContinuationOutput::frame(monitor, stamp);
    if (!m->installed || !monitor) return;
    attach_present(monitor);
    if (monitor->needsACopyFB()) {
        for (std::size_t i = 0; i < m->scopes.size(); ++i) {
            if (!m->scopes[i] || m->scopes[i]->key.output.monitor != stamp.monitor ||
                !observation_scope(*m->scopes[i])) continue;
            const auto scope = *m->scopes[i];
            m->retire_scope(scope);
            std::fprintf(stderr, "[hyprimate] stock continuation capture scope revoked output=%llu incarnation=%llu generation=%llu declaration=%llu\n",
                static_cast<unsigned long long>(scope.key.output.monitor),
                static_cast<unsigned long long>(scope.key.output.incarnation),
                static_cast<unsigned long long>(scope.key.prepared_generation),
                static_cast<unsigned long long>(scope.key.declaration));
        }
        if (auto *foot = footprint(stamp.monitor, false); foot && foot->capture_dirty) {
            foot->repair_frame = stamp.frame;
            monitor->m_damage.damageEntire();
            monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
        }
    }
    // Wakes are not window damage. Damage only what they cover: the footprint drawn last frame plus
    // a margin for this tick's growth. The first frame of a wake has no footprint yet and damages
    // the output once.
    if (!needs_frame(stamp.monitor)) {
        if (auto *foot = footprint(stamp.monitor, false)) foot->primed = false;
        return;
    }
    auto *foot = footprint(stamp.monitor, true);
    const double width = monitor->m_transformedSize.x, height = monitor->m_transformedSize.y;
    double area = 0;
    if (foot && foot->valid) {
        constexpr double MARGIN = 96;
        const double x0 = std::max(0.0, foot->last.x - MARGIN), y0 = std::max(0.0, foot->last.y - MARGIN);
        const double x1 = std::min(width, foot->last.x + foot->last.w + MARGIN);
        const double y1 = std::min(height, foot->last.y + foot->last.h + MARGIN);
        if (x1 > x0 && y1 > y0) {
            monitor->addDamage(CBox{x0, y0, x1 - x0, y1 - y0});
            area = (x1 - x0) * (y1 - y0);
        }
    } else if (!foot || !foot->primed) {
        monitor->m_damage.damageEntire();
        area = width * height;
        if (foot) foot->primed = true;
    }
    if (area == 0) {
        // Work is pending but its last drawing covered nothing (or was already erased): without
        // damage Hyprland skips the render pass, so the continuation would never tick and a later
        // tick would be refused as stalled. One pixel keeps the pass, and with it the tick, alive.
        monitor->addDamage(CBox{0, 0, 1, 1});
        area = 1;
    }
#ifdef HYPRIMATE_DIAGNOSTICS
    std::fprintf(stderr, "[hyprimate] stock damage monitor=%llu area=%.0f output=%.0f\n",
        static_cast<unsigned long long>(stamp.monitor), area, width * height);
#endif
    monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
}

void CHyprStockContinuationOutput::render_begin(const PHLMONITOR &monitor, Render::CRenderContext &ctx) noexcept {
    if (!m->installed || !m->callbacks || !monitor) return;
    const auto id = m->port.monitor_identity(monitor);
    if (!id) return;
    if (auto *previous = find(monitor)) {
        STOCK_DENY("previous frame unresolved (present missing)");
        // An unresolved frame (no present before this render) never becomes a success.
        fail(*previous, "previous frame unresolved");
        return;
    }
    // Samples are staged during the owner's draw, after this stage: a live owner
    // binding is enough to need a submission that its draw can be proven against.
    const bool work = std::ranges::any_of(m->pending, [](const auto &item) { return item.used; }) ||
        std::ranges::any_of(m->owners, [](const auto &owner) { return owner.used; }) ||
        std::ranges::any_of(m->scopes, [](const auto &scope) { return scope.has_value(); });
    if (!work) return;
    if (!m->port.session_unlocked()) {
        STOCK_DENY("render_begin not a live route reason=locked");
        return;
    }
    // Rotated outputs are not supported by the full-size private layer.
    if (static_cast<unsigned>(monitor->m_transform) != 0) { STOCK_DENY("rotated output"); return; }
    const FrameStamp *stamp = nullptr;
    for (const auto &item : m->frames) if (item.monitor.lock() == monitor) { stamp = &item.stamp; break; }
    if (!stamp || !stamp->frame || stamp->monitor != id || m_next_serial == UINT64_MAX || m_next_token == UINT64_MAX) {
        STOCK_DENY("no frame stamp"); return;
    }
    const auto regular = m->port.workspace_identity(monitor->m_activeWorkspace);
    if (!regular) { STOCK_DENY("no workspace"); return; }
    Output *slot = nullptr;
    for (auto &o : m_outputs) if (!o.used) { slot = &o; break; }
    if (!slot) { STOCK_DENY("no output slot"); return; }
    SubmissionWitness w{
        .output = {id, incarnation(id)}, .serial = ++m_next_serial, .model_frame = stamp->frame,
        .regular_workspace = regular,
        .special_workspace = m->port.workspace_identity(monitor->m_activeSpecialWorkspace),
        .logical_x = monitor->m_position.x, .logical_y = monitor->m_position.y,
        .logical_width = monitor->m_size.x, .logical_height = monitor->m_size.y, .scale = monitor->m_scale,
        .width = static_cast<std::uint32_t>(monitor->m_transformedSize.x),
        .height = static_cast<std::uint32_t>(monitor->m_transformedSize.y),
        .transform = static_cast<std::uint8_t>(monitor->m_transform), .time = stamp->now,
        .evidence = ContinuationEvidence::Stock, .stock_token = ++m_next_token};
    Output candidate{};
    candidate.used = true;
    candidate.monitor = PHLMONITORREF{monitor};
    candidate.witness = w;
    if (!live_route(candidate, ctx)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] stock continuation denied: render_begin not a live route reason=%s monitor=%llu zoom=%.3f\n",
            live_route_failure(candidate, ctx), static_cast<unsigned long long>(id), double(ctx.m_data.mouseZoomFactor));
#endif
        return;
    }
    const Admission admission{.collect = true, .full_repair = false, .fence_available = false, .stock_available = true};
    if (!m->broker.acquire_submission(w, admission)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] stock continuation denied: broker refused acquisition mon=%llu inc=%llu serial=%llu frame=%llu ws=%llu %ux%u t=%u scale=%f\n",
            (unsigned long long)w.output.monitor, (unsigned long long)w.output.incarnation, (unsigned long long)w.serial,
            (unsigned long long)w.model_frame, (unsigned long long)w.regular_workspace, w.width, w.height, unsigned(w.transform), w.scale);
#endif
        return;
    }
    candidate.active = true;
    *slot = candidate;
    m->callbacks->on_acquired(w, admission);
    if (auto *out = find(w); out && out->active && live_route(*out, ctx) && m->validate_observations(w))
        process_observations(*out, ctx);
}

void CHyprStockContinuationOutput::process_observations(Output &out, Render::CRenderContext &ctx) noexcept {
    const auto w = out.witness;
    const auto monitor = out.monitor.lock();
    if (!out.active || !monitor || !live_route(out, ctx)) return;
    const auto same_box = [](const hyprimate::Box &a, const hyprimate::Box &b) {
        return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
    };
    for (auto &item : m->pending) {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (item.used && item.retained && item.stamp.monitor == w.output.monitor &&
            item.staged.kind == PublicationKind::ApprovedPrepaintObservation &&
            (!item.approved || item.sample.model_frame != w.model_frame))
            std::fprintf(stderr, "[hyprimate] retained observation skipped reason=%s owner=%llu sample_frame=%llu frame=%llu\n",
                !item.approved ? "unapproved" : "frame", static_cast<unsigned long long>(item.window),
                static_cast<unsigned long long>(item.sample.model_frame), static_cast<unsigned long long>(w.model_frame));
#endif
        if (!item.used || !item.approved || item.stamp.monitor != w.output.monitor ||
            item.sample.model_frame != w.model_frame ||
            item.staged.kind != PublicationKind::ApprovedPrepaintObservation) continue;
        if (m->refuse_sealed_observation(item)) continue;
        const auto *decl = m->declaration(item.staged.producer.prepared_generation, item.staged.declaration);
        bool valid = scoped_observation_capture_exclusion() && !monitor->needsACopyFB() && decl && decl->observation_scope ==
            hyprimate::shader::ContinuationObservationScope::CurrentOutput && item.geometry.observation_requested;
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!scoped_observation_capture_exclusion())
            std::fprintf(stderr, "[hyprimate] scoped observation denied reason=capture_exclusion_unavailable output=%llu owner=%llu\n",
                static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(item.window));
#endif
        if (valid) {
            const auto overlaps = m->port.monitors_overlapping(item.geometry.footprint);
            valid = current_output_footprint(item.geometry.footprint, w, overlaps);
#ifdef HYPRIMATE_DIAGNOSTICS
            if (!valid && std::ranges::any_of(overlaps, [&](auto id) { return id != w.output.monitor; }))
                SCOPED_RECEIPT("scoped observation denied reason=overlap");
            else if (!valid && !current_output_footprint(item.geometry.footprint, w, std::array{w.output.monitor}))
                SCOPED_RECEIPT("scoped observation denied reason=containment");
            else if (!valid)
                SCOPED_RECEIPT("scoped observation denied reason=output");
#endif
        }
        bool security_revoked = !m->port.session_unlocked();
        ScopeKey scope{};
        if (item.retained) {
            const auto now = m->port.continuation_close_facts(item.fadeout.fadeout);
            const auto privacy = m->port.owner_privacy(item.window);
            const auto &before = item.fadeout;
            security_revoked |= privacy.state == OwnerPrivacyState::Unknown || privacy.protected_owner ||
                (now && now->no_screen_share);
            if (valid && now && now->alive && now->image_available && now->no_screen_share)
                SCOPED_RECEIPT("scoped observation denied reason=protected");
            valid = valid && now && now->alive && now->image_available && !now->no_screen_share &&
                now->continuation_owner && before.continuation_owner &&
                *now->continuation_owner == *before.continuation_owner &&
                now->continuation_owner->unambiguous && now->continuation_owner->window == item.window &&
                m->close_producer(*now->continuation_owner, item.staged.producer) && now->monitor == before.monitor &&
                now->monitor == w.output.monitor && now->workspace == before.workspace &&
                now->workspace_bound == before.workspace_bound && now->scale == before.scale &&
                now->blurred == before.blurred && now->pre_blur == before.pre_blur &&
                now->pre_blur_info == before.pre_blur_info && same_box(now->native_box, before.native_box) &&
                now->image_size.x == before.image_size.x && now->image_size.y == before.image_size.y;
            if (valid) scope = now->continuation_owner->scope;
        } else {
            const auto now = m->port.observe_id(item.window);
            const auto &before = item.observation;
            security_revoked |= now && now->no_screen_share;
            if (valid && now && now->mapped && !now->hidden && now->no_screen_share)
                SCOPED_RECEIPT("scoped observation denied reason=protected");
            valid = valid && now && now->mapped && !now->hidden && !now->no_screen_share &&
                now->workspace_visible && !now->workspace_moving && now->window == before.window &&
                now->monitor == before.monitor && now->monitor == w.output.monitor &&
                now->workspace == before.workspace && now->pinned == before.pinned && now->scale == before.scale &&
                same_box(now->body, before.body) && same_box(now->capture, before.capture) &&
                same_box(now->screen, before.screen) && now->workspace_offset.x == before.workspace_offset.x &&
                now->workspace_offset.y == before.workspace_offset.y && now->floating_offset.x == before.floating_offset.x &&
                now->floating_offset.y == before.floating_offset.y;
            if (valid) scope = now->pinned ? ScopeKey{ScopeKind::Pinned, 0} :
                ScopeKey{now->workspace == w.special_workspace ? ScopeKind::Special : ScopeKind::Regular, now->workspace};
        }
        valid = valid && !security_revoked &&
            (scope.kind == ScopeKind::Pinned ? !scope.workspace :
                scope.workspace && scope.workspace ==
                    (scope.kind == ScopeKind::Special ? w.special_workspace : w.regular_workspace));
        const ScopedContinuation partition{{item.staged.producer.prepared_generation, item.staged.declaration, w.output}, scope};
        const ObservationRoute route{w.output, w.exclusion_epoch, scope, w.time + std::chrono::seconds(2)};
        if (valid && m->reserve_scope(partition) &&
            m->broker.accept_observation({item.staged, w, scope, {&route, 1},
                item.progress, item.geometry.event_seed, true})) {
            if (auto *last = m->accepted(item); last && m->remember_observation(item, partition, w)) {
                m->remember_scope(item.staged.producer, item.staged.declaration, w.output, scope);
                *last = {item.staged.revision, item.geometry.event_seed, item.progress, true, false};
                const auto kind = item.geometry.completed ? ProducerNoticeKind::Completed : ProducerNoticeKind::Progress;
                const bool notified = m->broker.publish_notice({item.staged.producer, item.staged.declaration,
                    item.staged.revision, kind, item.progress, item.geometry.event_seed});
                last->finished = notified && item.geometry.completed;
                if (!notified) m->broker.revoke_producer(item.staged.producer);
#ifdef HYPRIMATE_DIAGNOSTICS
                if (notified)
                    std::fprintf(stderr, "[hyprimate] scoped observation accepted reason=current_output owner=%llu revision=%llu\n",
                        static_cast<unsigned long long>(item.window),
                        static_cast<unsigned long long>(item.staged.revision.value));
#endif
            } else {
                m->broker.revoke_producer(item.staged.producer);
                m->retire_scope(partition);
            }
        } else if (security_revoked || item.geometry.completed) {
            m->broker.revoke_producer(item.staged.producer);
        } else m->broker.discard_staged(item.staged);
#ifdef HYPRIMATE_DIAGNOSTICS
        if (item.retained && !valid) {
            const auto now = m->port.fadeout_facts(item.fadeout.fadeout);
            const char *why = !decl ? "declaration" : !item.geometry.observation_requested ? "not_requested" :
                !now ? "fadeout_missing" : !now->alive ? "fadeout_dead" : !now->image_available ? "no_image" :
                !now->continuation_owner ? "no_owner" : !item.fadeout.continuation_owner ? "no_prior_owner" :
                !(*now->continuation_owner == *item.fadeout.continuation_owner) ? "owner_changed" :
                !now->continuation_owner->unambiguous ? "ambiguous" :
                now->continuation_owner->window != item.window ? "window" :
                !m->close_producer(*now->continuation_owner, item.staged.producer) ? "producer" :
                now->monitor != w.output.monitor ? "monitor" : now->workspace != item.fadeout.workspace ? "workspace" :
                !same_box(now->native_box, item.fadeout.native_box) ? "box" :
                (now->image_size.x != item.fadeout.image_size.x || now->image_size.y != item.fadeout.image_size.y) ? "image_size" :
                security_revoked ? "security" : "scope_or_footprint";
            std::fprintf(stderr, "[hyprimate] retained observation denied reason=%s owner=%llu revision=%llu\n", why,
                static_cast<unsigned long long>(item.window), static_cast<unsigned long long>(item.staged.revision.value));
        }
#endif
        item = {};
    }
}

void CHyprStockContinuationOutput::process_owner(Output &out, Handle handle, const PHLWINDOWREF &window) noexcept {
    const auto &w = out.witness;
    const auto owner = window.lock();
    const auto id = owner ? m->port.identity(window) : 0;
    if (!id) return;
    for (auto &item : m->pending) {
        if (!item.used || item.handle != handle || item.window != id ||
            item.staged.kind != PublicationKind::AcceptedOwnerDraw || item.stamp.monitor != w.output.monitor ||
            item.sample.model_frame != w.model_frame) continue;
        const auto current = m->port.observe(window);
        const auto &before = item.observation;
        if (!item.approved || !item.geometry.owner_requested || !current || !m->port.session_unlocked() ||
            current->no_screen_share || !current->mapped || current->hidden || !current->workspace_visible ||
            current->workspace_moving || current->monitor != w.output.monitor || current->workspace != before.workspace ||
            current->pinned != before.pinned || current->scale != before.scale ||
            current->capture.x != before.capture.x || current->capture.y != before.capture.y ||
            current->capture.w != before.capture.w || current->capture.h != before.capture.h ||
            current->workspace_offset.x != before.workspace_offset.x ||
            current->workspace_offset.y != before.workspace_offset.y ||
            current->floating_offset.x != before.floating_offset.x ||
            current->floating_offset.y != before.floating_offset.y) {
            STOCK_DENY("owner observation changed or unapproved");
            if (!m->port.session_unlocked() || (current && current->no_screen_share))
                m->broker.revoke_producer(item.staged.producer);
            else m->broker.discard_staged(item.staged);
            item = {};
            continue;
        }
        const ScopeKey scope = current->pinned ? ScopeKey{ScopeKind::Pinned, 0} :
            ScopeKey{current->workspace == w.special_workspace ? ScopeKind::Special : ScopeKind::Regular,
                current->workspace};
        const ScopedContinuation partition{{item.staged.producer.prepared_generation, item.staged.declaration, w.output}, scope};
        const bool visible = scope.kind == ScopeKind::Pinned || (scope.workspace &&
            scope.workspace == (scope.kind == ScopeKind::Special ? w.special_workspace : w.regular_workspace));
        if (visible && m->reserve_scope(partition) &&
            m->broker.accept_stock_owner({item.staged, w, scope, OwnerDrawProof::StockLiveDraw,
                item.progress, item.geometry.event_seed, true})) {
            if (auto *last = m->accepted(item)) {
                *last = {item.staged.revision, item.geometry.event_seed, item.progress, true, false};
                m->remember_scope(item.staged.producer, item.staged.declaration, w.output, scope);
                // No detach here: the wake stays under its owner while the owner is rendered.
                for (auto &binding : m->owners)
                    if (binding.used && binding.handle == handle && binding.producer == item.staged.producer)
                        binding.monitor = w.output.monitor;
#ifdef HYPRIMATE_DIAGNOSTICS
                std::fprintf(stderr, "[hyprimate] continuation accepted owner=%llu producer=%llu revision=%llu generation=%llu declaration=%u\n",
                    static_cast<unsigned long long>(item.window), static_cast<unsigned long long>(item.native_token),
                    static_cast<unsigned long long>(item.staged.revision.value),
                    static_cast<unsigned long long>(item.staged.producer.prepared_generation), unsigned(item.staged.declaration));
#endif
            } else {
                m->broker.revoke_producer(item.staged.producer);
            }
        } else {
            m->broker.discard_staged(item.staged);
        }
        item = {};
    }
}

void CHyprStockContinuationOutput::owner_live_draw(Handle handle, const PHLWINDOWREF &window, Render::CRenderContext &ctx) noexcept {
    if (!m->installed || !window) return;
    const auto monitor = ctx.m_data.pMonitor.lock();
    auto *out = monitor ? find(monitor) : nullptr;
    if (!out) { STOCK_DENY("owner draw: no stock output for monitor"); return; }
    if (!out->active) { STOCK_DENY("owner draw: output not active"); return; }
    if (!live_route(*out, ctx, true)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        const auto mon = out->monitor.lock();
        std::fprintf(stderr, "[hyprimate] stock continuation denied: owner draw not a live route mode=%d acquired=%d ro=%d snap=%d cap=%d fake=%d final=%d xform=%d zoom=%f mon=%d pass=%d mirror=%d\n",
            int(ctx.m_mode), int(ctx.m_swapchainAcquired), int(ctx.readOnlyEffects()), int(ctx.m_renderingSnapshot),
            int(ctx.m_renderingCapture), int(ctx.m_gl.fakeFrame), int(ctx.m_gl.applyFinalShader),
            int(ctx.m_data.renderingTransformedSource), double(ctx.m_data.mouseZoomFactor),
            int(ctx.m_data.pMonitor.lock() == mon), int(&Render::IHyprRenderer::currentPass(ctx) == &ctx.m_pass),
            int(mon && mon->isMirror()));
#endif
        return;
    }
    process_owner(*out, handle, window);
}

void CHyprStockContinuationOutput::plan(const PHLMONITOR &monitor, Render::CRenderContext &ctx,
    hyprimate::shader::ContinuationPlanStage stage) noexcept {
    if (!m->installed || !m->callbacks || m_planning || !monitor ||
        (stage != hyprimate::shader::ContinuationPlanStage::PostWallpaper &&
            stage != hyprimate::shader::ContinuationPlanStage::PostWindows)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (stage == hyprimate::shader::ContinuationPlanStage::PostWallpaper ||
            stage == hyprimate::shader::ContinuationPlanStage::PostWindows)
            std::fprintf(stderr, "[hyprimate] stock continuation denied: plan placement installed=%d callbacks=%d planning=%d\n",
                int(m->installed), int(m->callbacks != nullptr), int(m_planning));
#endif
        return;
    }
    auto *out = find(monitor);
    if (!out || !out->active) {
        // No admitted submission this frame: nothing to plan (not an error).
        return;
    }
    if (!live_route(*out, ctx)) { STOCK_DENY("plan: placement context is not a live route"); return; }
    process_observations(*out, ctx);
    const auto w = out->witness;
    m_planning = true;
    m_plan_context = &ctx;
    m_plan_output = out;
    m->callbacks->on_plan(w, stage);
    m_planning = false;
    m_plan_context = nullptr;
    m_plan_output = nullptr;
}

void CHyprStockContinuationOutput::before_window(const PHLMONITOR &monitor, Render::CRenderContext &ctx,
    const PHLWINDOW &window) noexcept {
    if (!m->installed || !m->callbacks || m_planning || !monitor || !window) return;
    auto *out = find(monitor);
    if (!out || !out->active || !live_route(*out, ctx)) return;
    const auto id = m->port.identity(PHLWINDOWREF{window});
    if (!id) return;
    // A window can run this stage once per pass (main and popups); queue its wake once.
    for (unsigned i = 0; i < out->seen_count && i < out->seen.size(); ++i) if (out->seen[i] == id) return;
    if (out->seen_count < out->seen.size()) out->seen[out->seen_count] = id;
    ++out->seen_count;
    const bool live = std::ranges::any_of(m->owners, [&](const auto &owner) {
        return owner.used && owner.window == id && !owner.detached && owner.monitor == out->witness.output.monitor &&
            std::ranges::any_of(owner.accepted, [](const auto &last) { return last.valid; });
    });
    if (!live || m->next_lease == std::numeric_limits<std::uint64_t>::max() || m_next_token == UINT64_MAX) return;
    const auto &w = out->witness;
    try {
        // Queued ahead of the window's own elements, exactly as native queue_under does. The
        // draw is speculative: it paints only draws that exist for this owner when it runs.
        Render::IHyprRenderer::addPassElement(ctx, makeUnique<CStockPassElement>(this, m_alive, w, ++m_next_token,
            CBox{0, 0, double(w.width), double(w.height)}, w.scale, id));
    } catch (...) {}
}

bool CHyprStockContinuationOutput::plan_body(const SubmissionWitness &w, const ScopedContinuation &scope,
    std::uint64_t token) noexcept {
    auto *out = find(w);
    if (!out || !out->active || !token || !m_planning || m_plan_output != out || scope.key.output != w.output ||
        out->under_count == out->under_tokens.size()) return false;
    out->under_tokens[out->under_count++] = token;
    return true;
}

std::optional<std::size_t> CHyprStockContinuationOutput::resolve_body_tokens(const SubmissionWitness &w,
    WindowId window, std::span<std::uint64_t> tokens) const noexcept {
    if (!window || tokens.empty()) return std::nullopt;
    bool active = false;
    for (const auto &o : m_outputs) active |= o.used && o.active && o.witness == w;
    if (!active) return std::nullopt;
    std::size_t count = 0;
    for (const auto &owner : m->owners) {
        if (!owner.used || owner.window != window || !owner.native_token || owner.monitor != w.output.monitor) continue;
        if (count == tokens.size()) return std::nullopt;
        tokens[count++] = owner.native_token;
    }
    return count;
}

bool CHyprStockContinuationOutput::accept_body(const SubmissionWitness &w, WindowId window) noexcept {
    const auto *out = find(w);
    return out && out->active && window && m_draw_output == out && m_draw_owner == window;
}

bool CHyprStockContinuationOutput::queue(const SubmissionWitness &w,
    hyprimate::shader::ContinuationPlanStage stage, std::uint64_t token) noexcept {
    auto *out = find(w);
    if (!token || !out || !out->active || !m_planning || m_plan_output != out || !m_plan_context ||
        (stage != hyprimate::shader::ContinuationPlanStage::PostWallpaper &&
            stage != hyprimate::shader::ContinuationPlanStage::PostWindows) || m->rendering_layer ||
        !live_route(*out, *m_plan_context)) return false;
    try {
        Render::IHyprRenderer::addPassElement(*m_plan_context, makeUnique<CStockPassElement>(this, m_alive, w, token,
            CBox{0, 0, double(w.width), double(w.height)}, w.scale));
    } catch (...) { return false; }
    if (stage == hyprimate::shader::ContinuationPlanStage::PostWallpaper) out->wallpaper_token = token;
    out->issued = true;
    return true;
}

bool CHyprStockContinuationOutput::execute_element(const SubmissionWitness &w, std::uint64_t token,
    Render::CRenderContext &ctx, const CRegion &damage, WindowId owner) noexcept {
    auto *out = find(w);
    if (!out || !out->active || !m->callbacks || m_draw_output) { STOCK_DENY("element: no active output or nested"); return false; }
    if (!live_route(*out, ctx)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        const auto mon = out->monitor.lock();
        std::fprintf(stderr, "[hyprimate] stock continuation denied: element not a live route unlocked=%d active=%d mode=%d acquired=%d ro=%d snap=%d cap=%d fake=%d final=%d xform=%d mon=%d pass=%d\n",
            int(m->port.session_unlocked()), int(ctx.active()), int(ctx.m_mode), int(ctx.m_swapchainAcquired), int(ctx.readOnlyEffects()),
            int(ctx.m_renderingSnapshot), int(ctx.m_renderingCapture), int(ctx.m_gl.fakeFrame), int(ctx.m_gl.applyFinalShader),
            int(ctx.m_data.renderingTransformedSource), int(ctx.m_data.pMonitor.lock() == mon),
            int(&Render::IHyprRenderer::currentPass(ctx) == &ctx.m_pass));
#endif
        return false;
    }
    if (!m->validate_observations(w)) return false;
    std::array<hyprimate::Box, 64> rectangles{};
    std::size_t count = 0;
    bool overflow = false;
    damage.forEachRect([&](const auto &rect) {
        if (count == rectangles.size()) { overflow = true; return; }
        rectangles[count++] = {double(rect.x1), double(rect.y1), double(rect.x2 - rect.x1), double(rect.y2 - rect.y1)};
    });
    if (overflow) return false;
    m_draw_context = &ctx;
    m_draw_damage = &damage;
    m_draw_token = token;
    m_draw_owner = owner;
    m_draw_output = out;
    RasterPoolReceipts *receipts = nullptr;
    if (raster_pool_detail_enabled() && !raster_pool_receipts) {
        static thread_local RasterPoolReceipts storage;
        storage.count = storage.dropped = 0;
        raster_pool_receipts = receipts = &storage;
    }
    if (owner) m->callbacks->on_body(w, owner);
    else m->callbacks->on_draw(w, token, {rectangles.data(), count});
    const auto *after = find(w);
    const bool executed = after && after->executed;
    m_draw_context = nullptr;
    m_draw_damage = nullptr;
    m_draw_token = 0;
    m_draw_owner = 0;
    m_draw_output = nullptr;
    if (!receipts) return executed;
    raster_pool_receipts = nullptr;
    // The clock and receipt write perturb acquire slightly; stderr is deferred
    // until the draw callback and its consumer timing scopes have returned.
    for (std::size_t i = 0; i < receipts->count; ++i) {
        const auto &r = receipts->entries[i];
        std::fprintf(stderr,
            "continuation raster_pool output=%llu incarnation=%llu submission=%llu placement=%llu monotonic_ns=%llu width=%u height=%u result=%s\n",
            static_cast<unsigned long long>(r.output), static_cast<unsigned long long>(r.incarnation),
            static_cast<unsigned long long>(r.submission), static_cast<unsigned long long>(r.placement),
            static_cast<unsigned long long>(r.monotonic_ns), r.width, r.height, r.allocated ? "allocated" : "hit");
    }
    if (receipts->dropped)
        std::fprintf(stderr, "continuation raster_pool dropped=%zu\n", receipts->dropped);
    return executed;
}

void CHyprStockContinuationOutput::render_end(const PHLMONITOR &monitor) noexcept {
    if (!m->installed || !m->callbacks || !monitor) return;
    auto *out = find(monitor);
    if (!out || !out->active) {
        // A locked pass cannot certify repair of the live desktop backing.
        if (m->port.session_unlocked())
            if (auto *foot = footprint(m->port.monitor_identity(monitor), false)) foot->valid = false;
        return;
    }
    const auto w = out->witness;
    const bool ticked = std::ranges::any_of(m->ticks, [&](const auto &tick) {
        return tick && tick->continuation.key.output == w.output && tick->submission == w.serial;
    });
    // Once a tick has begun its simulator is mutated: an issued element that never
    // ran cannot be rolled back, so the output fails closed. A tick that issued
    // no element (nothing visible to draw) has nothing to execute.
    if (ticked && out->issued && !out->executed) { fail(*out, "tick began but element never executed"); return; }
    m->callbacks->on_end(w);
    out = find(w);
    if (!out) return;
    if (auto *foot = footprint(w.output.monitor, false)) {
        foot->valid = foot->has_current;
        foot->last = foot->current;
        foot->has_current = false;
    }
    // An owner that was not rendered this frame has left: the wake goes over the windows. One
    // OwnerDetached per producer, published with its last accepted revision, never retimed.
    // (An overflowing window list proves nothing, so it detaches nobody.)
    if (out->seen_count <= out->seen.size()) for (auto &binding : m->owners) {
        if (!binding.used || binding.detached || !binding.window || binding.monitor != w.output.monitor ||
            std::find(out->seen.begin(), out->seen.begin() + out->seen_count, binding.window) !=
                out->seen.begin() + out->seen_count) continue;
        bool all = true, any = false;
        for (std::size_t declaration = 0; declaration < binding.accepted.size(); ++declaration) {
            const auto &last = binding.accepted[declaration];
            if (!last.valid) continue; // a finished wake still needs its placement
            any = true;
            all &= m->broker.publish_notice({binding.producer, static_cast<std::uint8_t>(declaration), last.revision,
                ProducerNoticeKind::OwnerDetached, last.progress, last.event_seed});
        }
        binding.detached = any && all;
    }
    if (!m->validate_observations(w) || !m->broker.seal_collection(w)) {
        fail(*out, "seal_collection refused"); return;
    }
    const CompositionReceipt receipt{w, std::nullopt, {}, ContinuationEvidence::Stock};
    out->composed = m->broker.composed(receipt);
    out->active = false;
    if (!out->composed) { fail(*out, "composed refused"); return; }
    m->callbacks->on_composed(receipt);
    out = find(w);
    if (!out) return;
    out->commit_id = ++m_next_commit;
    if (!m->broker.commit_queued(w, out->commit_id)) { fail(*out, "commit_queued refused"); return; }
    out->queued = true;
    m->callbacks->on_queued(w, out->commit_id);
}

void CHyprStockContinuationOutput::frame_presented(MonitorId monitor) noexcept {
    auto *out = find(monitor);
    if (!out || !out->composed || !out->queued || !m->callbacks) return;
    const auto w = out->witness;
    if (!m->validate_observations(w)) { fail(*out, "observation revoked before present"); return; }
    const CommitReceipt receipt{w, out->commit_id, true, ContinuationEvidence::Stock};
    if (!m->broker.commit_result(receipt)) { fail(*out, "commit_result refused"); return; }
    m_result_authority = receipt;
    m->callbacks->on_result(receipt);
    m_result_authority.reset();
    for (auto &tick : m->ticks) if (tick && tick->continuation.key.output == w.output && tick->submission == w.serial)
        tick.reset();
    if (auto *again = find(w)) *again = {};
}

void CHyprStockContinuationOutput::invalidate(const PHLMONITORREF &monitor) noexcept {
    for (auto &o : m_outputs)
        if (o.used && (!monitor || o.monitor == monitor)) fail(o, "invalidated");
}

void CHyprStockContinuationOutput::remove_monitor(const PHLMONITOR &monitor) noexcept {
    if (!m->installed || !monitor) return;
    const auto id = m->port.monitor_identity(monitor);
    invalidate(PHLMONITORREF{monitor});
    for (std::size_t i = 0; i < m->scopes.size(); ++i) {
        if (!m->scopes[i] || m->scopes[i]->key.output.monitor != id) continue;
#ifdef HYPRIMATE_DIAGNOSTICS
        m->report_sealed_retired(*m->scopes[i], "output");
#endif
        const auto output = m->scopes[i]->key.output;
        m->broker.revoke_output(output);
        m->discard_layers(output);
        m->clear_scope(i);
    }
    m->broker.revoke_output({id, incarnation(id)});
    ++incarnation(id);
    if (auto *foot = footprint(id, false)) {
        if (foot->capture_dirty && monitor->resources()) monitor->resources()->invalidateMirrorFB();
        *foot = {};
    }
    for (auto &sample : m->worker_samples) if (sample.token && sample.stamp.monitor == id) m->cancel_sample(sample);
    for (auto &item : m->pending) if (item.used && item.stamp.monitor == id) {
        m->broker.revoke_staged(item.staged);
        item = {};
    }
    for (auto &frame : m->frames) if (frame.stamp.monitor == id) frame = {};
    std::erase_if(m_present, [&](const auto &entry) { return entry.monitor.lock() == monitor; });
    m->broker.forget_monitor(id);
}

bool CHyprStockContinuationOutput::needs_frame(MonitorId monitor) const noexcept {
    if (!m->installed) return false;
    for (const auto &proof : m->observation_proofs)
        if (proof.used && proof.sealed && proof.scope.key.output.monitor == monitor) return true;
    if (const auto *foot = footprint(monitor); foot && foot->valid) return true; // erase the last drawing once
    for (const auto &o : m_outputs) if (o.used && o.witness.output.monitor == monitor && (o.composed || o.active)) return true;
    for (const auto &scope : m->scopes)
        if (scope && scope->key.output.monitor == monitor && m->broker.retained_work(*scope)) return true;
    for (const auto &item : m->pending) if (item.used && item.stamp.monitor == monitor) return true;
    return false;
}

std::size_t CHyprStockContinuationOutput::ready_scopes(const SubmissionWitness &w, std::span<ReadyScope> scopes) const noexcept {
    const Output *out = nullptr;
    for (const auto &o : m_outputs) if (o.used && o.witness == w) { out = &o; break; }
    if (!out || !out->active || !m_planning || m_plan_output != out) return scopes.size() + 1;
    const auto monitor = out->monitor.lock();
    const bool copying = !monitor || monitor->needsACopyFB();
    std::size_t count = 0;
    for (const auto &scope : m->scopes) {
        if (!scope || !m->broker.scope_needs_tick(*scope, w)) continue;
        if (copying && observation_scope(*scope)) continue;
        const auto *generation = m->generation(scope->key.prepared_generation);
        if (!generation || count == scopes.size()) return scopes.size() + 1;
        scopes[count++] = {*scope, generation->program};
    }
    return count;
}

std::optional<ScreenRevision> CHyprStockContinuationOutput::committed_revision(
    const ScopedContinuation &scope, const CommitReceipt &result) const noexcept {
    if (!m_result_authority || m_result_authority->witness != result.witness ||
        m_result_authority->commit_id != result.commit_id || !result.success ||
        result.evidence != ContinuationEvidence::Stock) return std::nullopt;
    return m->broker.committed_revision(scope, result);
}

std::optional<hyprimate::shader::ContinuationOutputFacts> CHyprStockContinuationOutput::output_facts(
    const ScopedContinuation &scope, const SubmissionWitness &w) const noexcept {
    const Output *out = nullptr;
    for (const auto &o : m_outputs) if (o.used && o.witness == w) { out = &o; break; }
    if (!m->installed || !out || !out->active || scope.key.output != w.output ||
        !m->declaration(scope.key.prepared_generation, scope.key.declaration)) {
        STOCK_DENY("output_facts: no active output or declaration");
        return std::nullopt;
    }
    std::size_t index = 0;
    for (; index < m->scopes.size(); ++index) if (m->scopes[index] && *m->scopes[index] == scope) break;
    if (index == m->scopes.size()) { STOCK_DENY("output_facts: scope not reserved"); return std::nullopt; }
    std::uint64_t seed = scope.key.prepared_generation ^ (w.output.monitor * 0x9e3779b97f4a7c15ULL) ^
        (w.output.incarnation * 0xbf58476d1ce4e5b9ULL) ^ scope.scope.workspace ^ (std::uint64_t(index + 1) << 32);
    if (!seed) seed = 1;
    return hyprimate::shader::ContinuationOutputFacts{
        {w.logical_x, w.logical_y, w.logical_width, w.logical_height}, w.scale,
        scope.scope.kind == ScopeKind::Regular ? static_cast<std::uint32_t>(index + 1) : 0u,
        scope.scope.kind == ScopeKind::Special ? static_cast<std::uint32_t>(index + 1) : 0u, seed};
}
bool CHyprStockContinuationOutput::with_original_wallpaper(const SubmissionWitness &w,
    const hyprimate::shader::OriginalWallpaperRequest &request,
    hyprimate::shader::OriginalWallpaperRender render, void *data) noexcept {
    using namespace hyprimate::shader;
    auto *out = find(w);
    auto *ctx = out && m_draw_output == out ? m_draw_context : nullptr;
    const auto monitor = out ? out->monitor.lock() : PHLMONITOR{};
    const auto exact_crop = request.logical_crop.x == w.logical_x && request.logical_crop.y == w.logical_y &&
        request.logical_crop.w == w.logical_width && request.logical_crop.h == w.logical_height;
    const auto egl_context = eglGetCurrentContext();
    const auto egl_display = eglGetCurrentDisplay();
    const auto authorized = [&]() -> std::optional<OriginalWallpaper> {
        if (!m->installed || !m_capture_hooks_active || !out || !out->active || out->witness != w ||
            !ctx || !render || !exact_crop || request.max_bilinear_taps || !monitor || monitor->needsACopyFB() ||
            !m->port.session_unlocked() || !live_route(*out, *ctx) || !m->validate_observations(w) ||
            !m_draw_token || m_draw_token != out->wallpaper_token || egl_context == EGL_NO_CONTEXT || egl_display == EGL_NO_DISPLAY ||
            eglGetCurrentContext() != egl_context || eglGetCurrentDisplay() != egl_display)
            return std::nullopt;
        auto source = original_wallpaper(monitor, configured_wallpaper_namespace());
        if (!source || !source.texture->m_texID || !source.texture->ok()) return std::nullopt;
        return source;
    };
    const auto source = authorized();
    if (!source) return false;
    const auto owner = source->owner.lock();
    OriginalWallpaperEvidence evidence{.witness = w,
        .texture_identity = reinterpret_cast<std::uintptr_t>(source->texture.get()),
        .owner_identity = reinterpret_cast<std::uintptr_t>(owner.get()), .content_revision = 0,
        .context_owner = reinterpret_cast<std::uintptr_t>(ctx),
        .egl_owner = reinterpret_cast<std::uintptr_t>(egl_context),
        .egl_display_owner = reinterpret_cast<std::uintptr_t>(egl_display), .privacy_epoch = 0,
        .uv = source->uv, .width = static_cast<std::uint32_t>(source->texture->m_size.x),
        .height = static_cast<std::uint32_t>(source->texture->m_size.y), .source_public = true};
    if (!evidence.texture_identity || !evidence.width || !evidence.height) return false;
    const OriginalWallpaperView view{evidence, source->texture->m_texID};
    const bool rendered = render(data, view);
    const auto after = authorized();
    if (!rendered || !after || after->texture.get() != source->texture.get() || after->owner.lock() != owner ||
        after->uv != source->uv || after->texture->m_size != source->texture->m_size) return false;
#ifdef HYPRIMATE_DIAGNOSTICS
    std::fprintf(stderr, "[hyprimate] continuation original wallpaper sampled output=%llu submission=%llu\n",
        static_cast<unsigned long long>(w.output.monitor), static_cast<unsigned long long>(w.serial));
#endif
    return true;
}

bool CHyprStockContinuationOutput::validate_original_wallpaper(const SubmissionWitness &w,
    const hyprimate::shader::OriginalWallpaperRequest &request,
    const hyprimate::shader::OriginalWallpaperEvidence &evidence) noexcept {
    if (evidence.witness != w || !evidence.source_public || !evidence.texture_identity ||
        evidence.context_owner != reinterpret_cast<std::uintptr_t>(m_draw_context) ||
        evidence.egl_owner != reinterpret_cast<std::uintptr_t>(eglGetCurrentContext()) ||
        evidence.egl_display_owner != reinterpret_cast<std::uintptr_t>(eglGetCurrentDisplay()) ||
        evidence.content_revision != 0 || request.max_bilinear_taps ||
        request.logical_crop.x != w.logical_x || request.logical_crop.y != w.logical_y ||
        request.logical_crop.w != w.logical_width || request.logical_crop.h != w.logical_height) return false;
    auto *out = find(w);
    const auto monitor = out ? out->monitor.lock() : PHLMONITOR{};
    if (!m->installed || !m_capture_hooks_active || !out || !out->active || !monitor ||
        monitor->needsACopyFB() || !m->port.session_unlocked() || !m_draw_context ||
        m_draw_output != out || m_draw_token != out->wallpaper_token || !live_route(*out, *m_draw_context) ||
        !m->validate_observations(w)) return false;
    const auto source = hyprimate::shader::original_wallpaper(monitor,
        hyprimate::shader::configured_wallpaper_namespace());
    const auto owner = source.owner.lock();
    return source && source.texture->ok() && source.texture->m_texID &&
        reinterpret_cast<std::uintptr_t>(source.texture.get()) == evidence.texture_identity &&
        reinterpret_cast<std::uintptr_t>(owner.get()) == evidence.owner_identity &&
        source.uv == evidence.uv && static_cast<std::uint32_t>(source.texture->m_size.x) == evidence.width &&
        static_cast<std::uint32_t>(source.texture->m_size.y) == evidence.height;
}

bool CHyprStockContinuationOutput::original_wallpaper_identity_still_authorized(const SubmissionWitness &w,
    const hyprimate::shader::OriginalWallpaperRequest &request,
    const hyprimate::shader::OriginalWallpaperEvidence &evidence) noexcept {
    if (evidence.witness.output != w.output || evidence.content_revision != 0 || request.max_bilinear_taps ||
        request.logical_crop.x != w.logical_x || request.logical_crop.y != w.logical_y ||
        request.logical_crop.w != w.logical_width || request.logical_crop.h != w.logical_height) return false;
    auto *out = find(w);
    auto *ctx = out && m_draw_output == out ? m_draw_context : nullptr;
    const auto monitor = out ? out->monitor.lock() : PHLMONITOR{};
    if (!m->installed || !m_capture_hooks_active || !out || !out->active || !monitor || !ctx ||
        monitor->needsACopyFB() || !m->port.session_unlocked() || m_draw_token != out->wallpaper_token ||
        !live_route(*out, *ctx) || !m->validate_observations(w)) return false;
    const auto source = hyprimate::shader::original_wallpaper(monitor,
        hyprimate::shader::configured_wallpaper_namespace());
    const auto owner = source.owner.lock();
    // The old raster is never presented: this only decides whether its simulator can
    // remain alive while the prior footprint is repaired by this frame's damage.
    return source && source.texture->ok() && source.texture->m_texID &&
        reinterpret_cast<std::uintptr_t>(source.texture.get()) == evidence.texture_identity &&
        reinterpret_cast<std::uintptr_t>(owner.get()) == evidence.owner_identity &&
        source.uv == evidence.uv && static_cast<std::uint32_t>(source.texture->m_size.x) == evidence.width &&
        static_cast<std::uint32_t>(source.texture->m_size.y) == evidence.height;
}


bool CHyprStockContinuationOutput::stage_screen(const ScreenTick &t, const ScreenMaterial &s) noexcept {
    if (s.placements & ~(UNDER | POST | POST_WALLPAPER)) { STOCK_DENY("stage_screen: unsupported placement"); return false; }
    const auto *out = find(t.continuation.key.output.monitor);
    if (!(m->installed && out && out->active && out->witness.output == t.continuation.key.output &&
          out->witness.serial == t.submission)) { STOCK_DENY("stage_screen: output mismatch"); return false; }
    if (!m->broker.stage_screen(t, s)) {
#ifdef HYPRIMATE_DIAGNOSTICS
        std::fprintf(stderr, "[hyprimate] stock continuation denied: broker refused screen placements=%llu footprint=%g,%g %gx%g\n",
            static_cast<unsigned long long>(s.placements), s.footprint.x, s.footprint.y, s.footprint.w, s.footprint.h);
#endif
        return false;
    }
    return true;
}

std::optional<hyprimate::shader::ContinuationLayer> CHyprStockContinuationOutput::acquire_layer(
    const SubmissionWitness &w, const ScopedContinuation &scope, ScreenRevision revision, std::uint64_t placement,
    std::uint32_t width, std::uint32_t height, const hyprimate::shader::ContinuationGeometry &geometry) noexcept {
    auto *out = find(w);
    auto *ctx = out ? context_for(*out) : nullptr;
    const auto generation = scope.key.prepared_generation;
    const auto &d = geometry.destination;
    const auto &c = geometry.clip;
    const auto deny = [](const char *why) -> std::optional<hyprimate::shader::ContinuationLayer> {
        STOCK_DENY(why);
        return std::nullopt;
    };
    if (!ctx) return deny("acquire_layer: no plan context");
    if (!out->active) return deny("acquire_layer: output inactive");
    if (m->rendering_layer || m_buffer_updating) return deny("acquire_layer: already rendering a layer");
    if (!generation || !revision.value || !width || !height) return deny("acquire_layer: empty identity");
    if (w.transform != 0) return deny("acquire_layer: transformed output");
    if (width > 8192 || height > 8192 || d.x != c.x || d.y != c.y || d.width != width || d.height != height)
        return deny("acquire_layer: destination geometry");
    if (c.x < 0 || c.y < 0 || !c.width || !c.height || c.width > width || c.height > height ||
        std::uint64_t(c.x) + c.width > w.width || std::uint64_t(c.y) + c.height > w.height)
        return deny("acquire_layer: clip geometry");
    if (geometry.u0 != 0 || geometry.v0 != 0 || geometry.u1 != 1 || geometry.v1 != 1) return deny("acquire_layer: uv");
    if (eglGetCurrentContext() == EGL_NO_CONTEXT || eglGetCurrentDisplay() == EGL_NO_DISPLAY)
        return deny("acquire_layer: no current EGL context");
    if (m->next_lease == std::numeric_limits<std::uint64_t>::max()) return deny("acquire_layer: lease exhausted");
    if (!live_route(*out, *ctx)) return deny("acquire_layer: not a live route");
    const auto scene = ctx->m_data.mainFB;
    if (!scene) return deny("acquire_layer: no scene framebuffer");
    if (hyprimate::shader::hyprland::alpha_format(scene->m_drmFormat) != DRM_FORMAT_ABGR8888)
        return deny("acquire_layer: scene format is not ABGR8888");
    const auto encoding = scene->imageDescription();
    if (!encoding) return deny("acquire_layer: scene has no image description");
    const ScreenTick *match = nullptr;
    for (const auto &tick : m->ticks) {
        if (!tick || tick->continuation != scope || scope.key.output != w.output ||
            tick->submission != w.serial || tick->revision != revision) continue;
        if (match) return std::nullopt;
        match = &*tick;
    }
    if (!match || !m->declaration(generation, match->continuation.key.declaration)) return deny("acquire_layer: no matching tick");
    const auto bytes = std::uint64_t(width) * height * 4;
    std::uint64_t total = 0;
    Impl::LayerSlot *slot = nullptr;
    for (auto &entry : m->layers) {
        if (entry.image) total += std::uint64_t(entry.image->m_size.x) * std::uint64_t(entry.image->m_size.y) * 4;
        if (!slot && !entry.lease.lease && !entry.borrowed && entry.image &&
            entry.output == w.output && entry.image->m_size == Vector2D(double(width), double(height)) &&
            hyprimate::gl::native_current(entry.image)) slot = &entry;
    }
    const bool allocated = !slot;
    if (!slot) {
        if (bytes > Impl::MAX_LAYER_BYTES) return deny("acquire_layer: requested image exceeds byte budget");
        Impl::LayerSlot *idle = nullptr;
        std::uint64_t reclaimable = 0;
        for (auto &entry : m->layers) {
            if (entry.lease.lease || entry.borrowed) continue;
            if (!entry.image) {
                if (!slot) slot = &entry;
            } else {
                if (!idle) idle = &entry;
                reclaimable += std::uint64_t(entry.image->m_size.x) * std::uint64_t(entry.image->m_size.y) * 4;
            }
        }
        if (!slot) slot = idle;
        if (!slot) return deny("acquire_layer: all layer slots are leased or borrowed");
        if (total > Impl::MAX_LAYER_BYTES - bytes && total - (Impl::MAX_LAYER_BYTES - bytes) > reclaimable)
            return deny("acquire_layer: byte budget held by leased or borrowed layers");

        const auto evict = [&total](Impl::LayerSlot &entry) {
            total -= std::uint64_t(entry.image->m_size.x) * std::uint64_t(entry.image->m_size.y) * 4;
            entry.image.reset();
            entry.output = {};
            entry.scope = {};
            entry.rendered = false;
        };
        // Prefer an empty slot, then evict idle images in stable slot order.
        if (slot->image) evict(*slot);
        for (auto &entry : m->layers) {
            if (total <= Impl::MAX_LAYER_BYTES - bytes) break;
            if (entry.image && !entry.lease.lease && !entry.borrowed) evict(entry);
        }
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
        slot->scope = {};
        slot->rendered = false;
        return std::nullopt;
    }
    slot->image->setImageDescription(encoding);
    // Raw GLSL puts logical top at high GL y; Hyprland samples output textures with top at v=0.
    texture->m_transform = HYPRUTILS_TRANSFORM_FLIPPED_180;
    slot->scope = match->continuation;
    slot->output = w.output;
    slot->rendered = false;
    slot->lease = {++m->next_lease, generation, w.context, width, height, revision, placement, geometry,
        hyprimate::shader::ContinuationLayerState::Candidate};
    if (raster_pool_receipts && placement) {
        auto &receipts = *raster_pool_receipts;
        if (receipts.count == receipts.entries.size()) {
            ++receipts.dropped;
        } else {
            timespec now{};
            const auto timestamp = clock_gettime(CLOCK_MONOTONIC, &now) == 0
                ? std::uint64_t(now.tv_sec) * 1000000000ULL + std::uint64_t(now.tv_nsec) : 0;
            receipts.entries[receipts.count++] = {w.output.monitor, w.output.incarnation, w.serial,
                placement, timestamp, width, height, allocated};
        }
    }
    return slot->lease;
}

bool CHyprStockContinuationOutput::supports_buffer_update() const noexcept {
    static const bool enabled = [] {
        const char *value = std::getenv("HYPRIMATE_CONTINUATION_BUFFER_UPDATE");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

bool CHyprStockContinuationOutput::with_buffer_update(const SubmissionWitness &w, const ScreenTick &requested,
    hyprimate::shader::ContinuationBufferUpdate update, void *data) noexcept {
    if (!supports_buffer_update() || !update || m_buffer_updating || m->rendering_layer) return false;
    const auto context = eglGetCurrentContext();
    const auto display = eglGetCurrentDisplay();
    auto *out = find(w);
    auto *ctx = out && m_planning && m_plan_output == out ? m_plan_context : nullptr;
    if (!ctx || context == EGL_NO_CONTEXT || display == EGL_NO_DISPLAY) return false;
    const auto *generation = m->generation(requested.continuation.key.prepared_generation);
    const auto program = generation ? generation->program : nullptr;
    const auto owner = program ? program->owner : nullptr;
    if (!program || !owner) return false;
    const auto valid = [&]() {
        if (!m->installed || !m_planning || m_plan_output != out || m_plan_context != ctx ||
            find(w) != out || !out->active || w.transform != 0 ||
            eglGetCurrentContext() != context || eglGetCurrentDisplay() != display ||
            !live_route(*out, *ctx) || !m->declaration(requested.continuation.key.prepared_generation,
                requested.continuation.key.declaration)) return false;
        const auto *current_generation = m->generation(requested.continuation.key.prepared_generation);
        if (!current_generation || current_generation->program != program || program->owner != owner ||
            !owner->matches_compositor() ||
            owner->classify_current() != hyprimate::gl::ContextOwnerState::current) return false;
        const auto scene = ctx->m_data.mainFB;
        if (!scene || hyprimate::shader::hyprland::alpha_format(scene->m_drmFormat) != DRM_FORMAT_ABGR8888 ||
            !scene->imageDescription()) return false;
        std::size_t matches = 0;
        for (std::size_t i = 0; i < m->scopes.size(); ++i) {
            if (!m->scopes[i] || *m->scopes[i] != requested.continuation || !m->ticks[i]) continue;
            const auto &tick = *m->ticks[i];
            if (tick.continuation == requested.continuation && tick.revision == requested.revision &&
                tick.submission == requested.submission && tick.time == requested.time &&
                tick.elapsed == requested.elapsed && tick.packets == requested.packets &&
                tick.notices == requested.notices && tick.visible == requested.visible) ++matches;
        }
        return matches == 1 && requested.continuation.key.output == w.output &&
            requested.submission == w.serial && requested.revision.value;
    };
    m_buffer_updating = true;
    const bool admitted = valid() && m->validate_observations(w) && valid();
    const bool ok = admitted && update(data);
    const bool result = ok && valid() && m->validate_observations(w) && valid();
    m_buffer_updating = false;
    return result;
}

bool CHyprStockContinuationOutput::with_layer_target(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer, hyprimate::shader::ContinuationRender render, void *data) noexcept {
    return with_layer_target_impl(w, layer, render, data, false);
}

bool CHyprStockContinuationOutput::with_initialized_layer_target(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer, hyprimate::shader::ContinuationRender render, void *data) noexcept {
    return with_layer_target_impl(w, layer, render, data, true);
}

bool CHyprStockContinuationOutput::with_layer_target_impl(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer, hyprimate::shader::ContinuationRender render, void *data,
    bool initialized) noexcept {
    auto *out = find(w);
    auto *ctx = out ? context_for(*out) : nullptr;
    if (!ctx || !out->active || !render || m->rendering_layer || m_buffer_updating ||
        layer.state != hyprimate::shader::ContinuationLayerState::Candidate ||
        eglGetCurrentContext() == EGL_NO_CONTEXT || eglGetCurrentDisplay() == EGL_NO_DISPLAY ||
        !live_route(*out, *ctx)) { STOCK_DENY("with_layer_target: context or route"); return false; }
    for (auto &slot : m->layers) {
        if (!slot.image || slot.borrowed || slot.rendered || slot.output != w.output ||
            !Impl::same_layer(slot.lease, layer) || !hyprimate::gl::native_current(slot.image)) continue;
        bool current = false;
        for (const auto &tick : m->ticks)
            current |= tick && tick->continuation == slot.scope && tick->submission == w.serial &&
                tick->revision == layer.revision;
        if (!current) { STOCK_DENY("with_layer_target: tick not current"); return false; }
        auto image = slot.image;
        auto *fb = dynamic_cast<Render::GL::CGLFramebuffer *>(image.get());
        auto texture = image->getTexture();
        const auto scene = ctx->m_data.mainFB;
        const auto output = ctx->m_data.outFB;
        const auto scene_color = scene ? scene->getTexture() : nullptr;
        const auto output_color = output ? output->getTexture() : nullptr;
        if (!fb || !texture || !texture->m_texID || !fb->getFBID() || !scene_color || !output ||
            image == scene || image == output || texture->m_texID == scene_color->m_texID ||
            (output_color && texture->m_texID == output_color->m_texID) ||
            !hyprimate::shader::hyprland::same_encoding(scene, image)) { STOCK_DENY("with_layer_target: framebuffer aliasing or encoding"); return false; }
        bool ok = false;
        slot.borrowed = true;
        m->rendering_layer = true;
        {
            // Scratch callbacks may use the narrow guard only after initialization,
            // and only when all non-render passes are CPU-only. Material callbacks
            // retain their existing restriction against GPU kernels.
            const auto *generation = m->generation(slot.scope.key.prepared_generation);
            const auto *declaration = m->declaration(slot.scope.key.prepared_generation, slot.scope.key.declaration);
            bool narrow = (layer.placement || initialized) && generation && declaration;
            if (narrow) {
                const auto &passes = generation->program->program.package().passes;
                narrow = declaration->begin <= declaration->end && declaration->end <= passes.size() &&
                    std::none_of(passes.begin() + declaration->begin, passes.begin() + declaration->end,
                        [&](const auto &pass) {
                            return !pass.kernel.empty() || (!layer.placement &&
                                pass.phase != hyprimate::shader::Phase::Render && (pass.cpu.empty() || pass.compute));
                        });
            }
            std::optional<hyprimate::gl::CRawGlBracket<1>> full;
            std::optional<Render::GL::CFramebufferBindingGuard> bindings;
            std::optional<hyprimate::gl::SFramebufferGuardRegistration> deletion;
            if (narrow) {
                bindings.emplace(g_pHyprRenderer->glBackend());
                deletion.emplace(Render::GL::g_pHyprOpenGL.get(), [](void *backend, GLuint name) {
                    static_cast<Render::GL::CHyprOpenGLImpl *>(backend)->onFramebufferDeleted(name);
                });
                Render::GL::g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, fb->getFBID());
            } else {
                full.emplace(hyprimate::gl::SShadowedState{.viewport_width = static_cast<GLsizei>(layer.width),
                    .viewport_height = static_cast<GLsizei>(layer.height), .framebuffer = fb->getFBID()});
                glBindFramebuffer(GL_READ_FRAMEBUFFER, fb->getFBID());
            }
            const auto valid_target = [&] {
                return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                    hyprimate::gl::framebuffer_attachment_is(GL_COLOR_ATTACHMENT0, texture->m_texID, GL_TEXTURE) &&
                    hyprimate::gl::framebuffer_has_single_draw_buffer(GL_COLOR_ATTACHMENT0);
            };
            if (valid_target()) {
                ok = render(data, {fb->getFBID(), texture->m_texID, layer.width, layer.height});
                if (narrow)
                    Render::GL::g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, fb->getFBID());
                else
                    glBindFramebuffer(GL_FRAMEBUFFER, fb->getFBID());
                ok = ok && valid_target();
            }
        }
        m->rendering_layer = false;
        slot.borrowed = false;
        auto *after = find(w);
        auto *after_ctx = after ? context_for(*after) : nullptr;
        current = false;
        for (const auto &tick : m->ticks)
            current |= tick && tick->continuation == slot.scope && tick->submission == w.serial &&
                tick->revision == layer.revision;
        const auto after_scene = after_ctx ? after_ctx->m_data.mainFB : nullptr;
        const auto after_output = after_ctx ? after_ctx->m_data.outFB : nullptr;
        const auto after_scene_color = after_scene ? after_scene->getTexture() : nullptr;
        const auto after_output_color = after_output ? after_output->getTexture() : nullptr;
        if (!ok || !after || !after->active || !after_ctx || !live_route(*after, *after_ctx) || !current ||
            slot.image != image || !Impl::same_layer(slot.lease, layer) || !hyprimate::gl::native_current(image) ||
            !after_scene_color || !after_output || image == after_scene || image == after_output ||
            texture->m_texID == after_scene_color->m_texID ||
            (after_output_color && texture->m_texID == after_output_color->m_texID) ||
            !hyprimate::shader::hyprland::same_encoding(after_scene, image)) {
            STOCK_DENY(ok ? "with_layer_target: layer or route changed" : "with_layer_target: render callback failed");
            return false;
        }
        slot.rendered = true;
        return true;
    }
    STOCK_DENY("with_layer_target: no matching layer slot");
    return false;
}

bool CHyprStockContinuationOutput::promote_layer(const SubmissionWitness &w,
    const hyprimate::shader::ContinuationLayer &layer) noexcept {
    if (!m->installed || !m_result_authority || m_result_authority->witness != w || !m_result_authority->success ||
        m_result_authority->evidence != ContinuationEvidence::Stock ||
        layer.state != hyprimate::shader::ContinuationLayerState::Candidate) return false;
    for (auto &slot : m->layers) {
        if (!slot.image || slot.borrowed || !slot.rendered || slot.output != w.output ||
            !Impl::same_layer(slot.lease, layer)) continue;
        const auto revision = m->broker.committed_revision(slot.scope, *m_result_authority);
        if (!revision || *revision != layer.revision) return false;
        slot.lease.state = hyprimate::shader::ContinuationLayerState::Committed;
        return true;
    }
    return false;
}

void CHyprStockContinuationOutput::release_layer(const hyprimate::shader::ContinuationLayer &layer) noexcept {
    for (auto &slot : m->layers) if (slot.image && Impl::same_layer(slot.lease, layer)) {
        slot.lease = {};
        slot.rendered = false;
        return;
    }
}

bool CHyprStockContinuationOutput::begin_paint(const SubmissionWitness &w, std::uint64_t token,
    const hyprimate::shader::ContinuationLayer &layer) noexcept {
    TailCost cost("stock_paint", w);
    auto *out = m_draw_output;
    auto *ctx = m_draw_context;
    const bool under_token = m_draw_owner && out && std::ranges::find(out->under_tokens.begin(),
        out->under_tokens.begin() + out->under_count, token) != out->under_tokens.begin() + out->under_count;
    if (!out || !ctx || out->witness != w || !out->active || !m_draw_damage || !token ||
        (m_draw_owner ? !under_token : token != m_draw_token) ||
        w.transform != 0 || m->rendering_layer || !live_route(*out, *ctx)) { STOCK_DENY("begin_paint: identity or route"); return false; }
    if (!m->validate_observations(w)) return false;
    if (ctx->m_data.currentFB != ctx->m_data.mainFB ||
        (ctx->m_data.projectionType != Render::RPT_MONITOR && ctx->m_data.projectionType != Render::RPT_OUTPUT) ||
        (ctx->m_data.renderModif.enabled && !ctx->m_data.renderModif.modifs.empty())) {
        STOCK_DENY("begin_paint: framebuffer, projection or render modifier");
        return false;
    }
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
        if (!hyprimate::shader::hyprland::same_encoding(ctx->m_data.mainFB, slot.image)) { STOCK_DENY("begin_paint: encoding mismatch"); return false; }
        auto damage = m_draw_damage->copy().intersect(clip.x, clip.y, clip.width, clip.height);
        if (!ctx->m_data.clipBox.empty()) damage.intersect(CRegion{ctx->m_data.clipBox});
        if (damage.empty()) { STOCK_DENY("begin_paint: empty damage"); return false; }
        Footprint *capture_foot = nullptr;
        if (observation_scope(slot.scope)) {
            const auto monitor = out->monitor.lock();
            if (!m_capture_hooks_active || !monitor || monitor->needsACopyFB() ||
                !(capture_foot = footprint(w.output.monitor, true))) return false;
            capture_foot->native_monitor = PHLMONITORREF{monitor};
        }
        if (!m->broker.note_screen_paint(slot.scope, layer.revision, w)) { STOCK_DENY("begin_paint: note_screen_paint refused"); return false; }
        Render::GL::CHyprOpenGLImpl::STextureRenderData data{};
        data.damage = &damage;
        data.a = 1.F;
        const hyprimate::gl::NativeMeshSamplers samplers;
        if (capture_foot) {
            capture_foot->capture_dirty = true;
            capture_foot->repair_frame = 0;
        }
        Render::GL::g_pHyprOpenGL->renderTexture(*ctx, slot.image->getTexture(),
            CBox{double(layer.geometry.destination.x), double(layer.geometry.destination.y),
                double(layer.width), double(layer.height)}, data);
        const bool ok = glGetError() == GL_NO_ERROR && find(w) && Impl::same_layer(slot.lease, layer);
        if (ok) {
            out->executed = true;
            if (auto *foot = footprint(w.output.monitor, true)) {
                const CBox box{double(clip.x), double(clip.y), double(clip.width), double(clip.height)};
                if (!foot->has_current) foot->current = box;
                else {
                    const double x0 = std::min(foot->current.x, box.x), y0 = std::min(foot->current.y, box.y);
                    const double x1 = std::max(foot->current.x + foot->current.w, box.x + box.w);
                    const double y1 = std::max(foot->current.y + foot->current.h, box.y + box.h);
                    foot->current = CBox{x0, y0, x1 - x0, y1 - y0};
                }
                foot->has_current = true;
            }
        }
        return ok;
    }
    return false;
}
