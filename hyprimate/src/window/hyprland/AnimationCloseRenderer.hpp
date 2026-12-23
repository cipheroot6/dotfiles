#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/desktop/state/WindowFadeout.hpp>
#include <hyprland/src/plugins/HookSystem.hpp>
#ifdef HYPRIMATE_DIAGNOSTICS
#include <hyprland/src/helpers/signal/Signal.hpp>
#endif
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include "HyprWindowAnimations.hpp"
#include "window/CloseBatch.hpp"
#include "window/WindowAnimationEntry.hpp"
#include "window/WindowAnimationPort.hpp"

class CHyprWindowPort;


// Associates native fadeouts with module-owned animations and preserves native batch ordering.
class CAnimationCloseRenderer {
  public:
    CAnimationCloseRenderer(HANDLE handle, HyprWindowAnimations &animations, CHyprWindowPort &port);
    ~CAnimationCloseRenderer();

    CAnimationCloseRenderer(const CAnimationCloseRenderer &) = delete;
    CAnimationCloseRenderer &operator=(const CAnimationCloseRenderer &) = delete;
    CAnimationCloseRenderer(CAnimationCloseRenderer &&) = delete;
    CAnimationCloseRenderer &operator=(CAnimationCloseRenderer &&) = delete;

    bool install(std::string &error);
    // Removes only hooks; entry destruction belongs to the module's explicit unload phase.
    void unhook();

    [[nodiscard]] std::optional<hyprimate::animation::Handle> pending_for(
        const PHLWINDOW &window) const;
    void note_monitor_snapshot(const PHLWINDOW &window,
        const PHLMONITOR &monitor,
        Render::CRenderContext &ctx);
    void begin_monitor_frame(const PHLMONITOR &monitor, Render::CRenderContext &ctx);
    void finish_monitor_frame(const PHLMONITOR &monitor, Render::CRenderContext &ctx);
    void on_fadeout_created(const PHLWINDOW &window,
        const SP<Desktop::CWindowFadeout> &created,
        hyprimate::animation::Handle pending
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        , const Desktop::SWindowSnapshotGeometry &geometry
#endif
    );
    [[nodiscard]] bool has_record_for(const PHLMONITOR &monitor,
        Desktop::eFadeoutPlane plane,
        const PHLWORKSPACE &workspace) const;
    void render_batch(Render::CRenderContext &ctx,
        const PHLMONITOR &monitor,
        Desktop::eFadeoutPlane plane,
        const PHLWORKSPACE &workspace);

    static CAnimationCloseRenderer *s_active;
    [[nodiscard]] void *create_original() const {
        return m_create_hook != nullptr ? m_create_hook->m_original : nullptr;
    }
    [[nodiscard]] void *render_original() const {
        return m_render_hook != nullptr ? m_render_hook->m_original : nullptr;
    }
    [[nodiscard]] hyprimate::animation::CallbackLifetime::Ticket callback_ticket() const {
        return m_callbacks.ticket();
    }

  private:
    struct Snapshot {
        hyprimate::animation::Handle pending;
        WP<Render::IFramebuffer> producer;
        PHLMONITORREF monitor;
        hyprimate::Box screen;
        hyprimate::Vec2 extent;
        std::uint32_t transform = 0;
#ifdef HYPRIMATE_HAS_SNAPSHOT_PAINT
        const Desktop::SWindowSnapshotGeometry *geometry = nullptr;
        bool isolated = false;
#endif
    };
    struct Record {
        std::uint64_t fadeout = 0;
        PHLMONITORREF monitor;
        WP<Desktop::IFadeout> native;
        PHLWORKSPACEREF workspace;
        bool workspace_bound = false;
        Desktop::eFadeoutPlane plane = Desktop::FADEOUT_PLANE_WINDOW_TILED;
        int z_index = 0;
        bool no_screen_share = false;
        WP<Render::IFramebuffer> producer;
        std::uint32_t transform = 0;
        bool awaiting_physical_queue = false;
        bool close_blur_reported = false;
        bool liquid_bench_close_reported = false;
        // Keep a prepublished association through reentrant pruning, but not past either owner.
        hyprimate::animation::CallbackLifetime::Ticket binding_renderer, binding_model;
    };
    struct BatchItem {
        SP<Desktop::IFadeout> fadeout;
        std::uint64_t fadeout_id = 0;
        std::optional<hyprimate::animation::DyingView> view;
        bool suppressed = false;
        PHLWORKSPACE workspace;
        Desktop::eFadeoutPlane plane = Desktop::FADEOUT_PLANE_WINDOW_TILED;
        hyprimate::animation::CloseBatchKey key;
    };
#ifdef HYPRIMATE_DIAGNOSTICS
    struct FadeoutReceipt {
        hyprimate::animation::WindowId owner;
        std::uint64_t fadeout;
        const void *address;
        const void *owner_address;
        WP<Desktop::IFadeout> native;
        PHLWINDOWREF window;
        bool fadeout_expired = false;
        bool owner_expired = false;
    };
    void drain_expired_fadeouts();
#endif
    void prune_records();
    template <class Emit>
    void collect_batch(Render::CRenderContext &ctx,
        const PHLMONITOR &monitor,
        Desktop::eFadeoutPlane plane,
        const PHLWORKSPACE &workspace,
        Emit &&emit);
    void draw_item(Render::CRenderContext &ctx, const PHLMONITOR &monitor, const BatchItem &item);

    HANDLE m_handle;
    HyprWindowAnimations &m_animations;
    CHyprWindowPort &m_port;
    CFunctionHook *m_create_hook = nullptr;
    CFunctionHook *m_render_hook = nullptr;
    std::vector<Record> m_records;
    std::vector<Snapshot> m_snapshots;
#ifdef HYPRIMATE_DIAGNOSTICS
    std::vector<FadeoutReceipt> m_fadeout_receipts;
    CHyprSignalListener m_fadeout_tick;
#endif
    hyprimate::animation::CallbackLifetime m_callbacks;
};
