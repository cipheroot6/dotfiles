#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>

#include <lua.hpp>

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <GLES3/gl32.h>

namespace {
    constexpr const char *TARGET_TITLE = "PaperEvidence-workspace-revocation";
    // Preserve the five bottom-panel witnesses and add a top-panel point to this same readback.
    constexpr std::array<std::pair<int, int>, 6> SAMPLES{{
        {900, 500}, {896, 500}, {904, 500}, {900, 496}, {900, 504}, {1100, 900}}};

    struct ProbeState {
        CHyprSignalListener stage;
        PHLWINDOWREF target;
        PHLMONITORREF monitor;
        std::uint64_t frame = 0;
        std::uint64_t revocation_frame = 0;
        bool armed = false;
        bool restore_pending = false;
    } state;

    void diagnostic(const char *event, std::uint64_t frame, const char *details) {
        LOG(Log::DEBUG, "workspace-revocation-probe {} frame={} {}", event, frame, details);
    }

    class CWorkspaceRevocationReadback final : public IPassElement {
      public:
        CWorkspaceRevocationReadback(std::uint64_t frame, PHLMONITOR monitor, PHLWINDOWREF target)
            : m_frame(frame), m_monitor(std::move(monitor)), m_target(std::move(target)) {}

        std::vector<UP<IPassElement>> draw(Render::CRenderContext &ctx) override {
            const auto target = m_target.lock();
            const bool protected_content = target && target->mapped() && target->m_ruleApplicator &&
                target->m_ruleApplicator->noScreenShare().valueOrDefault();
            if (!ctx.active() || ctx.m_mode != Render::RENDER_MODE_NORMAL ||
                ctx.m_data.pMonitor.lock() != m_monitor || !ctx.m_data.currentFB) {
                diagnostic("pass-invalid", m_frame, "context=invalid");
                return {};
            }

            const int width = static_cast<int>(ctx.m_data.currentFB->m_size.x);
            const int height = static_cast<int>(ctx.m_data.currentFB->m_size.y);
            if (width <= SAMPLES.back().first || height <= SAMPLES.back().second) {
                diagnostic("pass-invalid", m_frame, "workbuffer=too-small");
                return {};
            }

            const pixman_box32_t full{0, 0, width, height};
            const bool full_damage = pixman_region32_contains_rectangle(
                ctx.m_data.damage.pixman(), &full) == PIXMAN_REGION_IN;

            // Sample the work framebuffer, not whichever read target Hyprland
            // used before the pass. Restore the host's pack state after reading.
            auto *work = dynamic_cast<Render::GL::CGLFramebuffer *>(ctx.m_data.currentFB.get());
            const GLuint work_name = work ? work->getFBID() : 0;
            if (!work_name) {
                diagnostic("pass-invalid", m_frame, "workbuffer=not-gles");
                return {};
            }
            GLint previous_read = 0, previous_pack_buffer = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous_pack_buffer);
            constexpr std::array<GLenum, 4> PACK{GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH,
                GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
            std::array<GLint, PACK.size()> previous_pack{};
            glBindFramebuffer(GL_READ_FRAMEBUFFER, work_name);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            for (std::size_t i = 0; i < PACK.size(); ++i) {
                glGetIntegerv(PACK[i], &previous_pack[i]);
                glPixelStorei(PACK[i], i == 0 ? 1 : 0);
            }
            std::array<std::array<unsigned char, 4>, SAMPLES.size()> pixels{};
            for (std::size_t i = 0; i < SAMPLES.size(); ++i) {
                pixels[i].fill(255);
                const auto [x, y] = SAMPLES[i];
                glReadPixels(x, height - y - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels[i].data());
            }
            for (std::size_t i = 0; i < PACK.size(); ++i)
                glPixelStorei(PACK[i], previous_pack[i]);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, previous_pack_buffer);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, previous_read);

            const auto channel = [&](std::size_t pixel, std::size_t component) {
                return static_cast<unsigned>(pixels[pixel][component]);
            };
            const auto details = std::format(
                "protected={} damage_full={} work={}x{} samples={},{},{};{},{},{};{},{},{};{},{},{};{},{},{};{},{},{}",
                protected_content ? "true" : "false", full_damage ? "true" : "false", width, height,
                channel(0, 0), channel(0, 1), channel(0, 2), channel(1, 0), channel(1, 1), channel(1, 2),
                channel(2, 0), channel(2, 1), channel(2, 2), channel(3, 0), channel(3, 1), channel(3, 2),
                channel(4, 0), channel(4, 1), channel(4, 2), channel(5, 0), channel(5, 1), channel(5, 2));
            diagnostic("pass", m_frame, details.c_str());
            return {};
        }

        bool needsLiveBlur(Render::CRenderContext &) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext &) override { return false; }
        bool undiscardable(Render::CRenderContext &) override { return true; }
        bool disableSimplification(Render::CRenderContext &) override { return true; }
        const char *passName() override { return "workspace-revocation-readback"; }
        ePassElementType type() override { return EK_CUSTOM; }

      private:
        std::uint64_t m_frame;
        PHLMONITOR m_monitor;
        PHLWINDOWREF m_target;
    };

    void restore(const char *reason, bool schedule_recovery) {
        const auto target = state.target.lock();
        const auto monitor = state.monitor.lock();
        bool was_protected = false;
        bool is_protected = false;
        if (target && target->m_ruleApplicator) {
            auto &property = target->m_ruleApplicator->noScreenShare();
            was_protected = property.valueOrDefault();
            property.unset(Desktop::Types::PRIORITY_SET_PROP);
            is_protected = property.valueOrDefault();
        }
        if (schedule_recovery && monitor) {
            monitor->addDamage(CBox{0, 0, monitor->m_transformedSize.x, monitor->m_transformedSize.y});
            monitor->scheduleFrame();
        }
        const auto frame = state.revocation_frame;
        diagnostic("restored", frame,
            std::format("prior={} protected={} stage={} recovery_scheduled={}",
                was_protected ? "true" : "false", is_protected ? "true" : "false", reason,
                schedule_recovery && monitor ? "true" : "false").c_str());
        state.target.reset();
        state.monitor.reset();
        state.armed = false;
        state.restore_pending = false;
        state.revocation_frame = 0;
        // IPC-side readiness travels over stderr; native chronology is verified
        // from the finalized compositor log, which may buffer these debug lines.
        if (schedule_recovery) {
            std::fputs("workspace-revocation-probe recovery ready\n", stderr);
            std::fflush(stderr);
        }
    }

    int arm(lua_State *L) {
        if (lua_gettop(L) != 0) return luaL_error(L, "arm expects no arguments");
        if (state.armed || state.restore_pending) return luaL_error(L, "probe is already armed");
        if (!Desktop::windowState()) return luaL_error(L, "window state is unavailable");

        PHLWINDOW target;
        for (const auto &window : Desktop::windowState()->windows()) {
            if (!window || !window->mapped() || window->metadata().title() != TARGET_TITLE ||
                !window->m_ruleApplicator) continue;
            if (target) return luaL_error(L, "multiple mapped revocation marker windows");
            target = window;
        }
        if (!target) return luaL_error(L, "mapped revocation marker window not found");
        if (target->m_ruleApplicator->noScreenShare().valueOrDefault()) {
            return luaL_error(L, "revocation marker is protected before the test turn");
        }
        const auto monitor = target->m_monitor.lock();
        if (!monitor || !monitor->m_enabled || !monitor->m_output) {
            return luaL_error(L, "revocation marker has no enabled output");
        }

        state.target = target;
        state.monitor = monitor;
        state.armed = true;
        diagnostic("armed", state.frame, "mapped=true protected=false");
        lua_pushboolean(L, true);
        return 1;
    }

    void on_render_stage(const Event::SRenderStageEvent &event) {
        const auto monitor = state.monitor.lock();
        if (event.stage == RENDER_BEGIN && event.context && event.monitor == monitor &&
            event.context->get().m_mode == Render::RENDER_MODE_NORMAL) {
            ++state.frame;
            return;
        }
        if (event.stage == RENDER_LAST_MOMENT && state.armed && event.context &&
            event.monitor == monitor) {
            auto &ctx = event.context->get();
            if (!ctx.active() || ctx.m_mode != Render::RENDER_MODE_NORMAL || ctx.m_renderingCapture ||
                ctx.m_renderingSnapshot || ctx.readOnlyEffects()) return;
            const auto target = state.target.lock();
            if (!target || !target->mapped() || !target->m_ruleApplicator ||
                target->m_monitor.lock() != event.monitor) return;

            auto &property = target->m_ruleApplicator->noScreenShare();
            const bool before = property.valueOrDefault();
            property.set(true, Desktop::Types::PRIORITY_SET_PROP);
            const bool after = property.valueOrDefault();
            state.armed = false;
            state.restore_pending = true;
            state.revocation_frame = state.frame;
            diagnostic("revoked", state.frame,
                std::format("prior={} protected={} stage=last-moment",
                    before ? "true" : "false", after ? "true" : "false").c_str());
            Render::IHyprRenderer::addPassElement(ctx,
                makeUnique<CWorkspaceRevocationReadback>(state.frame, event.monitor, state.target));
            return;
        }
        if (event.stage == RENDER_POST && state.restore_pending && event.monitor == monitor) {
            restore("post", true);
        }
    }
}  // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    if (std::string(__hyprland_api_get_hash()) != std::string(__hyprland_api_get_client_hash())) {
        throw std::runtime_error("Hyprland/header version mismatch; rebuild against the running compositor");
    }
    if (!HyprlandAPI::addLuaFunction(handle, "workspace_revocation_test", "arm", &arm)) {
        throw std::runtime_error("Failed to register workspace revocation probe Lua function");
    }
    state.stage = Event::bus()->m_events.render.stage.listen(on_render_stage);
    return {"workspace-revocation-probe", "late workspace protection revocation evidence", "Hyprimate test", "1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    state.stage.reset();
    if (state.restore_pending) restore("unload", false);
}
