#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <hyprland/src/plugins/PluginAPI.hpp>

#include <hyprutils/math/Region.hpp>

#include "HyprContinuationOutput.hpp"
namespace Render::GL { class CHyprOpenGLImpl; }
namespace Screenshare { class CScreenshareManager; }


// Continuation host for STOCK Hyprland: no private fence, no exclusion proof.
//
// Ordinary continuations remain source-free and draw over the windows; opt-in
// original-wallpaper continuations borrow only the authorized original source
// and draw at PostWallpaper. Their stock evidence is deliberately weaker than
// the fence's and is recorded as ContinuationEvidence::Stock:
//   issued    a PostWallpaper or PostWindows pass element was added for this frame;
//   executed  that element's draw ran in a live, real, non-capture target on
//             the intended monitor with the session unlocked;
//   presented the monitor's output present event arrived after execution.
// composed is derived from executed, queued/result from presented. A frame
// whose element did not execute, or whose present never arrives before the next
// acquisition, fails closed and retires the output's scopes; nothing is rolled
// back. Stock receipts are never cleanup or exclusion evidence.
//
// Owner proof: the owner's own live real animation draw for the same frame
// (CHyprWindowPort::continuation_owner_drew) authorizes publication of the
// sample staged for that frame. A sample whose owner did not draw is discarded.
//
// Placement follows native: while its owner window is rendered a wake is queued
// as a pass element ahead of that window (RENDER_PRE_WINDOW); once the owner is
// not rendered the host publishes OwnerDetached (once per producer, never
// retimed) and the wake lies over the windows. Wakes persist on the broker's
// clock, outlive their owner, and keep frames scheduled while retained work exists.
class CHyprStockContinuationOutput final : public CHyprContinuationOutput {
  public:
    CHyprStockContinuationOutput(void *plugin, CHyprWindowPort &port,
        hyprimate::animation::ContinuationBroker &broker);
    ~CHyprStockContinuationOutput() override;

    [[nodiscard]] bool install() noexcept override;
    [[nodiscard]] bool stock_profile() const noexcept override { return true; }
    [[nodiscard]] bool scoped_observation_capture_exclusion() const noexcept override { return m_capture_hooks_active; }
    void frame(const PHLMONITOR &, const hyprimate::animation::FrameStamp &) noexcept override;
    void render_begin(const PHLMONITOR &, Render::CRenderContext &) noexcept override;
    void plan(const PHLMONITOR &, Render::CRenderContext &, hyprimate::shader::ContinuationPlanStage) noexcept override;
    void before_window(const PHLMONITOR &, Render::CRenderContext &, const PHLWINDOW &) noexcept override;
    void render_end(const PHLMONITOR &) noexcept override;
    void frame_presented(hyprimate::animation::MonitorId) noexcept override;
    void invalidate(const PHLMONITORREF & = {}) noexcept override;
    void remove_monitor(const PHLMONITOR &) noexcept override;
    [[nodiscard]] bool needs_frame(hyprimate::animation::MonitorId) const noexcept override;
    [[nodiscard]] std::size_t ready_scopes(const hyprimate::animation::SubmissionWitness &,
        std::span<ReadyScope>) const noexcept override;
    [[nodiscard]] std::optional<hyprimate::animation::ScreenRevision> committed_revision(
        const hyprimate::animation::ScopedContinuation &, const hyprimate::animation::CommitReceipt &) const noexcept override;
    void require_clean(const hyprimate::animation::SubmissionWitness &) noexcept override {}

    void owner_live_draw(hyprimate::animation::Handle, const PHLWINDOWREF &, Render::CRenderContext &) noexcept override;
    void stage_owner(hyprimate::animation::Handle, const PHLWINDOWREF &, Render::CRenderContext &) noexcept override {}
    [[nodiscard]] bool tag_transformer(const PHLWINDOWREF &, Render::IWindowTransformer *) noexcept override { return true; }

    std::optional<hyprimate::shader::ContinuationOutputFacts> output_facts(const hyprimate::animation::ScopedContinuation &,
        const hyprimate::animation::SubmissionWitness &) const noexcept override;
    bool stage_screen(const hyprimate::animation::ScreenTick &, const hyprimate::animation::ScreenMaterial &) noexcept override;
    bool with_original_wallpaper(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::shader::OriginalWallpaperRequest &, hyprimate::shader::OriginalWallpaperRender,
        void *) noexcept override;
    bool validate_original_wallpaper(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::shader::OriginalWallpaperRequest &,
        const hyprimate::shader::OriginalWallpaperEvidence &) noexcept override;
    bool original_wallpaper_identity_still_authorized(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::shader::OriginalWallpaperRequest &,
        const hyprimate::shader::OriginalWallpaperEvidence &) noexcept override;
    bool queue(const hyprimate::animation::SubmissionWitness &, hyprimate::shader::ContinuationPlanStage, std::uint64_t) noexcept override;
    std::optional<hyprimate::shader::ContinuationLayer> acquire_layer(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::animation::ScopedContinuation &, hyprimate::animation::ScreenRevision, std::uint64_t, std::uint32_t,
        std::uint32_t, const hyprimate::shader::ContinuationGeometry &) noexcept override;
    bool supports_buffer_update() const noexcept override;
    bool with_buffer_update(const hyprimate::animation::SubmissionWitness &, const hyprimate::animation::ScreenTick &,
        hyprimate::shader::ContinuationBufferUpdate, void *) noexcept override;
    bool with_layer_target(const hyprimate::animation::SubmissionWitness &, const hyprimate::shader::ContinuationLayer &,
        hyprimate::shader::ContinuationRender, void *) noexcept override;
    bool with_initialized_layer_target(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::shader::ContinuationLayer &, hyprimate::shader::ContinuationRender, void *) noexcept override;
    bool promote_layer(const hyprimate::animation::SubmissionWitness &, const hyprimate::shader::ContinuationLayer &) noexcept override;
    void release_layer(const hyprimate::shader::ContinuationLayer &) noexcept override;
    bool begin_paint(const hyprimate::animation::SubmissionWitness &, std::uint64_t,
        const hyprimate::shader::ContinuationLayer &) noexcept override;
    bool accept_body(const hyprimate::animation::SubmissionWitness &, hyprimate::animation::WindowId) noexcept override;
    [[nodiscard]] std::optional<std::size_t> resolve_body_tokens(const hyprimate::animation::SubmissionWitness &,
        hyprimate::animation::WindowId, std::span<std::uint64_t>) const noexcept override;
    [[nodiscard]] bool plan_body(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::animation::ScopedContinuation &, std::uint64_t) noexcept override;

    // Entry point of the plugin-owned pass element. Returns whether the draw ran.
    bool execute_element(const hyprimate::animation::SubmissionWitness &, std::uint64_t token,
        Render::CRenderContext &, const CRegion &damage, hyprimate::animation::WindowId owner = 0) noexcept;
    [[nodiscard]] std::weak_ptr<int> alive() const noexcept { return m_alive; }

  private:
    bool with_layer_target_impl(const hyprimate::animation::SubmissionWitness &,
        const hyprimate::shader::ContinuationLayer &, hyprimate::shader::ContinuationRender, void *, bool initialized) noexcept;
    static bool save_mirror_hook(Render::GL::CHyprOpenGLImpl *, Render::CRenderContext &, const CBox &);
    static void output_commit_hook(Screenshare::CScreenshareManager *, PHLMONITOR, bool);
    void remove_capture_hooks() noexcept;
    [[nodiscard]] bool observation_scope(const hyprimate::animation::ScopedContinuation &) const noexcept;
    static CHyprStockContinuationOutput *s_capture_owner;
    CFunctionHook *m_save_hook = nullptr, *m_commit_hook = nullptr;
    bool m_capture_hooks_active = false;
    struct Output {
        bool used = false, active = false, composed = false, queued = false, issued = false, executed = false;
        bool ticked = false;
        PHLMONITORREF monitor;
        // Windows whose RENDER_PRE_WINDOW ran this frame (an under-owner element is queued once
        // per window) and the placement tokens the consumer planned for under-owner draws.
        std::array<hyprimate::animation::WindowId, 32> seen{};
        std::array<std::uint64_t, 8> under_tokens{};
        unsigned seen_count = 0, under_count = 0;
        std::uint64_t wallpaper_token = 0;
        hyprimate::animation::SubmissionWitness witness{};
        std::uint64_t commit_id = 0;
    };
    Output *find(const PHLMONITOR &) noexcept;
    Output *find(hyprimate::animation::MonitorId) noexcept;
    Output *find(const hyprimate::animation::SubmissionWitness &) noexcept;
    [[nodiscard]] Render::CRenderContext *context_for(const Output &) const noexcept;
    [[nodiscard]] bool live_route(const Output &, Render::CRenderContext &, bool owner_draw = false) const noexcept;
#ifdef HYPRIMATE_DIAGNOSTICS
    [[nodiscard]] const char *live_route_failure(const Output &, Render::CRenderContext &) const noexcept;
#endif
    void fail(Output &, const char *reason) noexcept;
    void process_owner(Output &, hyprimate::animation::Handle, const PHLWINDOWREF &) noexcept;
    void process_observations(Output &, Render::CRenderContext &) noexcept;

    static constexpr std::size_t MAX_OUTPUTS = hyprimate::animation::ContinuationBroker::MAX_AGGREGATES;
    std::array<Output, MAX_OUTPUTS> m_outputs{};
    // Footprint of the wake drawn on each monitor. The next frame damages it (plus a margin for the
    // growth the next tick will add) so the old pixels are repainted and the new ones land; a frame
    // that drew nothing after a drawing one erases it once and stops.
    struct Footprint {
        hyprimate::animation::MonitorId monitor = 0;
        PHLMONITORREF native_monitor;
        std::uint64_t repair_frame = 0;
        bool capture_dirty = false;
        CBox last{}, current{};
        bool valid = false, has_current = false, primed = false;
    };
    std::array<Footprint, 8> m_feet{};
    Footprint *footprint(hyprimate::animation::MonitorId, bool create) noexcept;
    [[nodiscard]] const Footprint *footprint(hyprimate::animation::MonitorId) const noexcept;
    std::array<std::uint64_t, 64> m_incarnations{};
    std::array<hyprimate::animation::MonitorId, 64> m_incarnation_monitor{};
    std::uint64_t m_next_serial = 0, m_next_token = 0, m_next_commit = 0;
    struct PresentListener {
        PHLMONITORREF monitor;
        CHyprSignalListener listener;
    };
    std::vector<PresentListener> m_present;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    std::uint64_t &incarnation(hyprimate::animation::MonitorId) noexcept;
    void attach_present(const PHLMONITOR &) noexcept;
    Render::CRenderContext *m_plan_context = nullptr;
    Output *m_plan_output = nullptr;
    bool m_planning = false;
    bool m_buffer_updating = false;
    // Set only for the synchronous duration of one element draw.
    Render::CRenderContext *m_draw_context = nullptr;
    const CRegion *m_draw_damage = nullptr;
    std::uint64_t m_draw_token = 0;
    hyprimate::animation::WindowId m_draw_owner = 0;
    Output *m_draw_output = nullptr;
    std::optional<hyprimate::animation::CommitReceipt> m_result_authority;
};
