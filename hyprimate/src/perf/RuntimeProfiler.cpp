#include "RuntimeProfiler.hpp"

#include <algorithm>
#include <stdexcept>
#include <cstdlib>
#include <cstring>
#include <time.h>
#include <GLES3/gl3.h>
#include <string_view>
#include <vector>
#include <aquamarine/output/Output.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
#include <GLES3/gl3.h>
#include <hyprland/src/render/pass/RectPassElement.hpp>
#endif
#include <hyprland/src/state/MonitorState.hpp>
#include "OutputTimingPair.hpp"

#include "GpuTimer.hpp"
#include "LiveProfiler.hpp"
#include "MonitorIdentity.hpp"
#include "WorkerReceiptMarker.hpp"
#include "gl/CompositorContext.hpp"
#include "window/hyprland/HyprWindowPort.hpp"
#include "workspace/WorkspaceCaptureScope.hpp"

namespace hyprimate::perf {
    namespace {
        CHyprWindowPort *identity_port = nullptr;
        constexpr std::string_view COMMAND = "hyprimate:profile";
        using PresentationCallback = std::function<void(std::uint64_t)>;
        constexpr const char *PRESENTATION_PASS = "hyprimate-profile-presentation";
        std::uint64_t output_clock(clockid_t clock) noexcept {
            timespec value{};
            if (clock_gettime(clock, &value) != 0) return 0;
            return static_cast<std::uint64_t>(value.tv_sec) * 1'000'000'000ULL + value.tv_nsec;
        }
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        void paint_worker_receipt(Render::CRenderContext &ctx, std::uint64_t monitor) {
            const bool dual = worker_receipt::dual_enabled();
            worker_receipt::Receipt receipts[2]{};
            if (dual) worker_receipt::consume_dual(monitor, receipts);
            else receipts[0] = worker_receipt::consume(monitor);
            if (!receipts[0].valid || !ctx.m_data.currentFB || !g_pHyprRenderer) return;
            const auto batch = dual ? ++worker_receipt::next_batch : 0;
            const auto saved = ctx.saveDrawState();
            ctx.m_data.damage = CRegion{4.0, 4.0, dual ? 80.0 : 40.0, 24.0};
            ctx.m_data.clipBox = {};
            ctx.m_data.renderModif = {};
            ctx.m_data.transformDamage = false;
            g_pHyprRenderer->setProjectionType(ctx, Render::RPT_MONITOR);
            CRectPassElement::SRectData rect{};
            for (unsigned slot = 0; slot < (dual ? 2u : 1u); ++slot) {
                const auto &receipt = receipts[slot];
                const double x = 4.0 + 40.0 * slot;
                rect.box = {x, 4, 40, 24};
                rect.color = CHyprColor(0, 0, 0, 1);
                g_pHyprRenderer->draw(ctx, rect, ctx.m_data.damage);
                if (!receipt.valid) continue;
                rect.color = CHyprColor(1, 1, 1, 1);
                for (unsigned bit = 0; bit < 32; ++bit) {
                    if ((receipt.marker & (std::uint32_t{1} << bit)) == 0) continue;
                    rect.box = {x + 4.0 + 4.0 * (bit % 8), 8.0 + 4.0 * (bit / 8), 4, 4};
                    g_pHyprRenderer->draw(ctx, rect, ctx.m_data.damage);
                }
                if (glGetError() != GL_NO_ERROR) return;
                const auto now = std::chrono::steady_clock::now().time_since_epoch();
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
                if (dual)
                    std::fprintf(stderr, "[hyprimate] window worker marker id=%u event=%s serial=%llu tick=%llu monitor=%llu handle=%u:%u revision=%llu mono_ns=%lld batch=%llu slot=%u\n",
                        receipt.marker, worker_receipt::event_name(receipt.event),
                        static_cast<unsigned long long>(receipt.serial), static_cast<unsigned long long>(receipt.tick),
                        static_cast<unsigned long long>(receipt.monitor), receipt.index, receipt.generation,
                        static_cast<unsigned long long>(receipt.revision), static_cast<long long>(ns),
                        static_cast<unsigned long long>(batch), slot);
                else
                    std::fprintf(stderr, "[hyprimate] window worker marker id=%u event=%s serial=%llu tick=%llu monitor=%llu handle=%u:%u revision=%llu mono_ns=%lld\n",
                        receipt.marker, worker_receipt::event_name(receipt.event),
                        static_cast<unsigned long long>(receipt.serial), static_cast<unsigned long long>(receipt.tick),
                        static_cast<unsigned long long>(receipt.monitor), receipt.index, receipt.generation,
                        static_cast<unsigned long long>(receipt.revision), static_cast<long long>(ns));
            }
        }
#endif

        // POST_WINDOW is emitted while building the pass. Consume transform receipts
        // only after the queued window passes have actually executed.
        class PresentationPass final : public IPassElement {
          public:
            PresentationPass(std::weak_ptr<PresentationCallback> callback, std::uint64_t monitor)
                : m_callback(std::move(callback)), m_monitor(monitor), m_session(generation()) {}
            std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
                if (!enabled() || generation() != m_session ||
                    ctx.m_mode != Render::RENDER_MODE_NORMAL || ctx.m_renderingSnapshot ||
                    ctx.m_renderingCapture || ctx.readOnlyEffects() ||
                    WorkspaceCaptureScope::for_context(ctx) ||
                    WorkspaceCaptureScope::is_destination_live(ctx) ||
                    monitor_identity(ctx.m_data.pMonitor.lock()) != m_monitor) return {};
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
                paint_worker_receipt(ctx, m_monitor);
#endif
                if (const auto callback = m_callback.lock()) {
                    (*callback)(m_monitor);
                    frame_end(m_monitor);
                    sample_memory(m_monitor);
                    poll_gpu();
                }
                return {};
            }
            bool needsLiveBlur(Render::CRenderContext &) override { return false; }
            bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
            bool undiscardable(Render::CRenderContext &) override { return true; }
            bool disableSimplification(Render::CRenderContext &) override { return true; }
            const char *passName() override { return PRESENTATION_PASS; }
            ePassElementType type() override { return EK_CUSTOM; }
          private:
            std::weak_ptr<PresentationCallback> m_callback;
            std::uint64_t m_monitor, m_session;
        };
    }
    std::uint64_t monitor_identity(const PHLMONITOR &monitor) noexcept {
        if (!identity_port) return 0;
        try {
            return identity_port->monitor_identity(monitor);
        } catch (const std::bad_alloc &) {
            return 0;
        }
    }

    class RuntimeProfiler::Impl {
      public:
        Impl(HANDLE handle, CHyprWindowPort &port, PresentationCallback presented)
            : m_handle(handle), m_port(port),
              m_presented(std::make_shared<PresentationCallback>(std::move(presented))) {
            m_stage = Event::bus()->m_events.render.stage.listen([this](const Event::SRenderStageEvent &event) {
                if (!enabled() || !event.monitor) return;
                const auto id = m_port.monitor_identity(event.monitor);
                if (event.stage == RENDER_BEGIN && event.context &&
                    event.context->get().m_mode == Render::RENDER_MODE_NORMAL) {
                    frame_begin(id, event.monitor->m_refreshRate);
                    poll_gpu();
                } else if (event.stage == RENDER_LAST_MOMENT && event.context &&
                    event.context->get().m_mode == Render::RENDER_MODE_NORMAL) {
                    Render::IHyprRenderer::addPassElement(event.context->get(),
                        makeUnique<PresentationPass>(m_presented, id));
                }
            });
            m_added = Event::bus()->m_events.monitor.added.listen([this](const PHLMONITOR &monitor) {
                attach(monitor);
            });
            m_removed = Event::bus()->m_events.monitor.preRemoved.listen([this](const PHLMONITOR &monitor) {
                if (!monitor) return;
                const auto session = m_output_pair.session();
                if (m_output_pair.remove(monitor_identity(monitor))) {
                    output_drop(session, OutputDrop::Removed);
                    clear_output();
                }
                remove_monitor(m_port.monitor_identity(monitor));
                std::erase_if(m_outputs, [&](const auto &entry) { return entry.monitor.lock() == monitor; });
            });
            for (const auto &monitor : State::monitorState()->monitors()) attach(monitor);
            m_command = HyprlandAPI::registerHyprCtlCommand(m_handle,
                {.name = std::string(COMMAND),
                    .match = IPC::Socket1::COMMAND_MATCH_PREFIX,
                    .handler = [this](const IPC::Socket1::SRequest &request) -> IPC::Socket1::SResponse {
                        return command(request.command);
                    }});
            if (!m_command) throw std::runtime_error("hyprimate: cannot register live profiling command");
            identity_port = &port;
        }
        ~Impl() {
            // Disconnect callbacks before unregistering or releasing context-owned queries.
            m_stage.reset();
            m_added.reset();
            m_removed.reset();
            m_outputs.clear();
            m_presented.reset();
            if (g_pHyprRenderer) {
                auto &ctx = g_pHyprRenderer->context();
                auto &pass = Render::IHyprRenderer::currentPass(ctx);
                pass.removeAllOfType(PRESENTATION_PASS);
                if (&pass != &ctx.m_pass) ctx.m_pass.removeAllOfType(PRESENTATION_PASS);
            }
            if (m_command) HyprlandAPI::unregisterHyprCtlCommand(m_handle, m_command);
            stop();
            release_gpu();
            if (identity_port == &m_port) identity_port = nullptr;
        }
        void output_pre(const PHLMONITOR &monitor) noexcept {
            if (!m_output_enabled || !enabled() || !monitor) return;
            const auto previous_session = m_output_pair.session();
            if (m_output_pair.preempt()) {
                output_drop(previous_session, OutputDrop::Preempted);
                clear_output();
            }
            const auto session = generation();
            const auto id = monitor_identity(monitor);
            if (!id) { output_drop(session, OutputDrop::Unmatched); return; }
            const auto total_wall = output_clock(CLOCK_MONOTONIC);
            const auto total_cpu = output_clock(CLOCK_THREAD_CPUTIME_ID);
            output_interval(true);
            gl::ScopedCompositorContext context;
            gl::CompositorContextOwner owner;
            if (!context || !owner.ensure_current()) {
                output_drop(session, OutputDrop::Context);
                output_interval(false);
                return;
            }
            const auto initial_start = output_clock(CLOCK_MONOTONIC);
            glFinish();
            const auto wall = output_clock(CLOCK_MONOTONIC);
            const auto cpu = output_clock(CLOCK_THREAD_CPUTIME_ID);
            if (!total_wall || !total_cpu || !initial_start || wall < initial_start || cpu < total_cpu) {
                output_drop(session, OutputDrop::Clock);
                output_interval(false);
                return;
            }
            m_output_owner = std::move(owner);
            m_output_pair.start(id, session);
            m_output_wall = wall;
            m_output_cpu = cpu;
            m_total_wall = total_wall;
            m_total_cpu = total_cpu;
            m_initial_finish = wall - initial_start;
        }
        void output_begin(const PHLMONITOR &monitor, bool normal) noexcept {
            if (!m_output_enabled || !enabled() || !m_output_pair.monitor()) return;
            const auto session = m_output_pair.session();
            const auto result = m_output_pair.begin(monitor ? monitor_identity(monitor) : 0, generation(), normal);
            if (result == OutputTimingPair::Result::NonNormal) output_drop(session, OutputDrop::NonNormal);
            if (result != OutputTimingPair::Result::Ready) clear_output();
        }
        void output_post(const PHLMONITOR &monitor) noexcept {
            if (!m_output_enabled || !enabled()) return;
            const auto session = m_output_pair.session();
            const auto id = m_output_pair.monitor();
            const auto result = m_output_pair.post(monitor ? monitor_identity(monitor) : 0, generation());
            if (result != OutputTimingPair::Result::Ready) {
                if (result == OutputTimingPair::Result::Empty) output_drop(generation(), OutputDrop::Unmatched);
                else if (result == OutputTimingPair::Result::Unmatched) output_drop(session, OutputDrop::Unmatched);
                clear_output();
                return;
            }
            std::uint64_t finish_start = 0, wall = 0, cpu = 0;
            {
                gl::ScopedCompositorContext context{m_output_owner};
                if (m_output_pair.finish(context && m_output_owner.ensure_current()) != OutputTimingPair::Result::Ready) {
                    output_drop(session, OutputDrop::Context);
                    clear_output();
                    return;
                }
                finish_start = output_clock(CLOCK_MONOTONIC);
                glFinish();
                wall = output_clock(CLOCK_MONOTONIC);
                cpu = output_clock(CLOCK_THREAD_CPUTIME_ID);
            }
            m_output_owner.reset();
            const auto total_end = output_clock(CLOCK_MONOTONIC);
            const auto total_cpu = output_clock(CLOCK_THREAD_CPUTIME_ID);
            if (!finish_start || wall < finish_start || wall < m_output_wall || cpu < m_output_cpu ||
                total_end < m_total_wall || total_cpu < m_total_cpu) {
                output_drop(session, OutputDrop::Clock);
                clear_output();
                return;
            }
            output_sample(session, id, wall - m_output_wall, cpu - m_output_cpu,
                wall - finish_start, m_total_wall, total_end - m_total_wall,
                total_cpu - m_total_cpu, m_initial_finish);
            clear_output();
        }
        void clear_output() noexcept {
            output_interval(false);
            m_output_pair.clear();
            m_output_wall = m_output_cpu = 0;
            m_total_wall = m_total_cpu = m_initial_finish = 0;
            m_output_owner.reset();
        }
        void discard_output(OutputDrop reason) noexcept {
            if (m_output_pair.monitor()) output_drop(m_output_pair.session(), reason);
            clear_output();
        }
      private:
        struct Output {
            PHLMONITORREF monitor;
            CHyprSignalListener present;
        };
        void attach(const PHLMONITOR &monitor) {
            if (!monitor || !monitor->m_output || std::ranges::any_of(m_outputs,
                [&](const auto &entry) { return entry.monitor.lock() == monitor; })) return;
            const auto id = m_port.monitor_identity(monitor);
            const PHLMONITORREF weak{monitor};
            auto listener = monitor->m_output->events.present.listen(
                [weak, id](const Aquamarine::IOutput::SPresentEvent &event) {
                    if (!enabled()) return;
                    const auto output = weak.lock();
                    if (!output) return;
                    std::uint64_t timestamp = 0;
                    if (event.when && event.when->tv_sec >= 0 && event.when->tv_nsec >= 0 &&
                        event.when->tv_nsec < 1'000'000'000) {
                        timestamp = static_cast<std::uint64_t>(event.when->tv_sec) * 1'000'000'000ULL +
                                    static_cast<std::uint64_t>(event.when->tv_nsec);
                    }
                    present(id, timestamp, event.presented,
                        event.refresh > 0 ? 1e9 / event.refresh : output->m_refreshRate);
                });
            m_outputs.push_back({.monitor = weak, .present = std::move(listener)});
        }
        std::string command(std::string_view request) {
            if (!request.starts_with(COMMAND)) return "error: invalid profiling command";
            request.remove_prefix(COMMAND.size());
            if (!request.empty() && request.front() != ' ') return "error: invalid profiling command";
            while (!request.empty() && request.front() == ' ') request.remove_prefix(1);
            while (!request.empty() && request.back() == ' ') request.remove_suffix(1);
            if (request == "start") {
                discard_output(OutputDrop::Unmatched);
                release_gpu();
                start();
                return "ok";
            }
            if (request == "reset") {
                discard_output(OutputDrop::Unmatched);
                release_gpu();
                reset();
                return "ok";
            }
            if (request == "stop") {
                discard_output(OutputDrop::Unmatched);
                if (enabled()) {
                    const gl::ScopedCompositorContext context{};
                    if (context) poll_gpu();
                    release_gpu();
                    stop();
                }
                return report();
            }
            if (request.empty() || request == "report") {
                if (enabled()) {
                    const gl::ScopedCompositorContext context{};
                    if (context) poll_gpu();
                }
                return report();
            }
            return "error: usage: hyprctl hyprimate:profile start|report|stop|reset";
        }
        HANDLE m_handle;
        CHyprWindowPort &m_port;
        SP<IPC::Socket1::SCommand> m_command;
        std::shared_ptr<PresentationCallback> m_presented;
        CHyprSignalListener m_stage, m_added, m_removed;
        std::vector<Output> m_outputs;
        const bool m_output_enabled = [] {
            const char *value = std::getenv("HYPRIMATE_OUTPUT_TIMING");
            return value && std::strcmp(value, "1") == 0;
        }();
        gl::CompositorContextOwner m_output_owner;
        OutputTimingPair m_output_pair;
        std::uint64_t m_output_wall = 0, m_output_cpu = 0;
        std::uint64_t m_total_wall = 0, m_total_cpu = 0, m_initial_finish = 0;
    };

    RuntimeProfiler::RuntimeProfiler(HANDLE handle, CHyprWindowPort &port,
        std::function<void(std::uint64_t)> presented)
        : m_impl(std::make_unique<Impl>(handle, port, std::move(presented))) {}
    RuntimeProfiler::~RuntimeProfiler() = default;
    void RuntimeProfiler::output_pre(const PHLMONITOR &monitor) noexcept { m_impl->output_pre(monitor); }
    void RuntimeProfiler::output_begin(const PHLMONITOR &monitor, bool normal) noexcept { m_impl->output_begin(monitor, normal); }
    void RuntimeProfiler::output_post(const PHLMONITOR &monitor) noexcept { m_impl->output_post(monitor); }
}
