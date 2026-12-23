#pragma once

#include <cassert>
#ifdef HYPRIMATE_DIAGNOSTICS
#include <cstdlib>
#include <cstring>
#endif
#include <optional>
#include <span>
#include <vector>

#include "CloseBatch.hpp"
#include "WindowAnimationPort.hpp"
#include "WindowStyle.hpp"
#include "shared/WindowStyleList.hpp"

namespace hyprimate::animation {
    template <class Port, class List>
    class CWindowAnimations;

    template <class Port, class... Styles>
    class CWindowAnimations<Port, StyleList<Styles...>> {
        static_assert(WindowPort<Port>);
        static_assert((WindowStyle<Styles, typename Port::Canvas> && ...));
        static consteval bool unique_kinds() {
            constexpr std::array<config::Style, sizeof...(Styles)> KINDS{Styles::KIND...};
            for (std::size_t left = 0; left < KINDS.size(); ++left) {
                for (std::size_t right = left + 1; right < KINDS.size(); ++right) {
                    if (KINDS[left] == KINDS[right]) {
                        return false;
                    }
                }
            }
            return true;
        }
        static_assert(unique_kinds(), "Window Styles must have distinct IDs");

      public:
        using Canvas = Port::Canvas;
        using Resources = StyleResources<StyleList<Styles...>>;
        CWindowAnimations(Port &port, Resources &resources, std::uint64_t initial_seed = 0)
            : m_port(port), m_resources(resources), m_seed(initial_seed) {
        }
        ~CWindowAnimations() {
            assert(m_entries.empty());
        }
        CWindowAnimations(const CWindowAnimations &) = delete;
        CWindowAnimations &operator=(const CWindowAnimations &) = delete;
        CWindowAnimations(CWindowAnimations &&) = delete;
        CWindowAnimations &operator=(CWindowAnimations &&) = delete;

        void configure(const Policy &policy);
        template <class Style>
        void update_settings(const Style::Settings &settings);
        void track(Port::WindowRef window);
        void unmap(WindowId window_id);
        void destroyed(WindowId window_id);
        void close(WindowId window_id, Clock::time_point now);
        void bind_fadeout(
            WindowId window_id, const FadeoutFacts &fadeout, Port::RetainedImage image);
        void frame(const FrameStamp &stamp);
        // Restore plugin-driven bodies before capturing either endpoint of a turn.
        bool prepare_workspace_capture(MonitorId monitor);
        void before_window(
            WindowId window_id, Canvas &canvas, MonitorId render_monitor = 0, FrameId render_frame = 0);
        void before_windows(MonitorId monitor, Canvas &canvas);
        void after_windows(MonitorId monitor, Canvas &canvas);
        bool needs_frame(MonitorId monitor) const;
        void monitor_changed(MonitorId monitor);
        void monitor_removed(MonitorId monitor);
        void reload();
        bool active(Handle handle) const;
        std::optional<Frame> view(Handle handle) const;
        std::optional<Frame> mapped_view(Handle handle) const;
        [[nodiscard]] bool mapped_blur_safe(Handle handle) const {
            bool safe = false;
            visit(handle, [&]<class Style>(const auto &slot, const auto &) {
                if constexpr (requires { Style::mapped_blur_safe(slot.state); })
                    safe = Style::mapped_blur_safe(slot.state);
            });
            return safe;
        }
        std::optional<Handle> pending_for(WindowId window_id) const;
        // Frozen placement for checking the snapshot producer before retaining pixels.
        std::optional<PendingPublicClose> pending_public_close(Handle handle) const;
        std::optional<FadeoutFacts> continuation_close_facts(std::uint64_t fadeout) const;
        void interrupt_public_close(Handle handle);
        void confirm_public_close_presented(Handle handle, Clock::time_point now, bool submitted);
        // Fault a mapped owner without destroying the transformer executing the callback.
        void fail_mapped_lifecycle(Handle handle, MonitorId owner_monitor);
        bool confirm_lifecycle_close_presented(
            Handle handle, std::uint64_t fadeout, std::uint64_t revision, Clock::time_point now);
        bool lifecycle_close_receipt_valid(
            Handle handle, std::uint64_t fadeout, const ClosePoseReceipt &pose, bool owner);
        bool close_bridge_receipt_valid(
            Handle handle, std::uint64_t fadeout, const CloseBridgeReceipt &bridge);
        bool confirm_close_bridge_presented(
            Handle handle, std::uint64_t fadeout, const CloseBridgeReceipt &bridge);
        bool confirm_mapped_worker_presented(Handle handle, const Draw<Canvas> &draw);
        // Best-effort private draw checkpoint; never compositor acceptance.
        bool confirm_mapped_worker_drawn(Handle handle, const Draw<Canvas> &draw);
        bool confirm_mapped_worker_best_effort(Handle handle, std::uint64_t serial,
            MonitorId monitor, FrameId frame);
        void discard_mapped_worker_presentation(Handle handle, std::uint64_t serial,
            MonitorId monitor, FrameId frame);
        std::span<const DyingView> dying_views() const;
        // Allocation-free value lookup for reentrant close-renderer collection.
        std::optional<DyingView> dying_view_for(std::uint64_t fadeout) const;
        bool suppresses(std::uint64_t fadeout) const;
        void native_finished(std::uint64_t fadeout);
        Box extents(Handle handle, const Box &capture) const;
        Box planned_extents(Handle handle, const Box &capture) const;
        [[nodiscard]] bool allows_draw(const Canvas &canvas) const {
            return m_policy.during_workspace_switch || !canvas.workspace_switch();
        }
        bool draw(Handle handle, const Draw<Canvas> &draw);
        bool tail_allowed(Handle handle, const Canvas &canvas, bool retained_no_screen_share) const;
        bool draw_tail(Handle handle, const Draw<Canvas> &draw, bool retained_no_screen_share);
        template <class Display>
        bool display_tail(Handle handle,
            const Draw<Canvas> &draw,
            bool retained_no_screen_share,
            Display &&display);
        void detach_transformers();
        void end_all();
        [[nodiscard]] CallbackLifetime::Ticket callback_ticket() const {
            return m_callbacks.ticket();
        }
        // A successful transform is only an offscreen receipt. A final, executed
        // native display pass consumes receipts; captures/snapshots must not call it.
        void profile_transformed(Handle handle, MonitorId monitor);
        void profile_frame_presented(MonitorId monitor);

      private:
        struct Tracked {
            Port::WindowRef window;
            WindowId id = 0;
            std::uint64_t incarnation = 0;
            std::optional<Observation> previous;
            Clock::time_point previous_sample{};
            std::optional<Handle> handle;
            std::optional<Edge> opening_edge;
            std::optional<Box> exclusive_open_goal{};
            std::optional<Box> native_open_goal{};
            std::optional<config::Style> native_open_retry{};
            std::optional<MotionKind> rejected_motion{};
            bool opening_seen = false;
            bool expired = false;
            bool driven = false;
            std::optional<config::Style> interrupted_drawn_open;
            bool workspace_movement = false;
            bool tail_capture_valid = false;
            Box tail_capture{};
            Box goal{}, last_warp{};
        };
        struct Record {
            WindowId origin = 0;
            std::uint64_t serial = 0;
            MonitorId monitor = 0;
            WorkspaceId workspace = 0;
            Clock::time_point last_step, pending_since;
            FrameId last_frame = 0;
            FrameId publication_frame = 0;
            std::size_t stall_count = 0;
            std::uint64_t fadeout = 0;
            std::uint64_t continuation_event_seed = 0;
            double captured_scale = 1;
            std::array<Clock::time_point, STALL_LIMIT> stalls{};
            Box source_device{};
            std::optional<Observation> drawn_worker_place;
            std::uint64_t drawn_worker_serial = 0;
            Box footprint{};
            Box native_blur_footprint{};
            Frame current{};
            FadeoutFacts fadeout_info{};
            std::optional<ClosePreBlur> close_blur_source;
            std::optional<ContinuationCloseIdentity> continuation_close_owner;
            Place close_place{};
            float captured_alpha = 1;
            Handle handle;
            Life life = Life::Mapped;
            bool stepped = false;
            CloseStart ownership = CloseStart::Declined;
            bool no_screen_share = false;
            bool tracks_mapped_publication = false;
            bool public_close_only = false;
            bool awaiting_close_presentation = false;
            bool public_mapped_only = false;
            bool allows_mapped_blur = true;
            bool preserve_on_reload = false;
            bool allows_close_blur = false;
            bool allows_close_pre_blur = true;
            bool requires_posed_close_blur = false;
            bool native_close_blur = false;
            bool window_lifecycle = false;
            bool mapped_failed = false;
            bool open_alpha_settled = false;
            bool open_pending_owned = false;
            bool open_visible_pose = false;
            std::optional<config::Style> native_open_fallback{};
            bool blank_pending_close = false;
            bool recenter_close = false;
            RetainedCloseRecenter retained_close_recenter = RetainedCloseRecenter::None;
            bool centered_close = false, centered_close_presented = false;
            bool centered_close_supported = true;
            bool drawn_worker_close = false;
            bool close_interior_only = false;
            std::optional<MotionKind> pending_lifecycle_motion{};
            std::uint64_t close_revision = 0;
            std::optional<ClosePoseReceipt> committed_close{};
            FrameId close_bridge_presented_frame = 0;
            bool retained_no_screen_share = false;
            MonitorId profile_monitor = 0;
            std::uint64_t profile_generation = 0;
            std::optional<MotionKind> mapped_motion{};
            bool ending = false;
            std::optional<End> warp_end;
        };
        struct FadeoutTombstone {
            std::uint64_t fadeout;
            bool blank_open;
        };
        template <class Function>
        bool visit(Handle handle, Function &&function);
        template <class Function>
        bool visit(Handle handle, Function &&function) const;
        template <class Function>
        bool selected(config::Style kind, Function &&function);
        Tracked *tracked(WindowId window_id);
        template <class Function>
        void for_each_entry_reverse(Function &&function);
        const Tracked *tracked(WindowId window_id) const;
        Record *record(Handle handle);
        const Record *record(Handle handle) const;
        DyingView dying_view(const Record &entry) const;
        struct InFlightDraw {
            InFlightDraw(CWindowAnimations &module, Handle draw_handle)
                : owner(module),
                  handle(draw_handle),
                  previous(module.m_draws),
                  ticket(module.callback_ticket()) {
                module.m_draws = this;
            }
            ~InFlightDraw() {
                if (ticket.alive()) {
                    owner.finish_draw(*this);
                }
            }
            InFlightDraw(const InFlightDraw &) = delete;
            InFlightDraw &operator=(const InFlightDraw &) = delete;
            CWindowAnimations &owner;
            Handle handle;
            InFlightDraw *previous;
            CallbackLifetime::Ticket ticket;
            std::optional<End> deferred;
        };
        void finish_draw(InFlightDraw &flight);
        struct InFlightWarp {
            Port::WindowRef window;
            WindowId id;
            std::uint64_t incarnation;
            InFlightWarp *previous;
            std::optional<Box> restore;
            std::optional<Handle> restore_handle;
            std::vector<std::pair<typename Port::WindowRef, Handle>> detaches;
        };
        void warp_body(const Port::WindowRef &window, WindowId id,
            std::uint64_t incarnation, const Box &box);
        void finish_warp(InFlightWarp &flight);
        void detach_transformer(const Port::WindowRef &window, Handle handle);
        std::optional<Handle> acquire(
            Tracked &tracked, const Observation &observation, std::uint64_t seed, config::Style kind);
        void end(Handle handle, End why);
        void reset(bool preserve_pinned);
        bool public_mapped_source_allowed(const Tracked &window, const Observation &observation) const;
        bool supports_output_geometry_changes(Handle handle) const;
        bool mapped_worker_draw_valid(Handle handle, const Draw<Canvas> &draw,
            Observation *observation = nullptr) const;
        void release_drive(Tracked &tracked);
        void interrupt_mapped(Handle handle);
        bool apply(Tracked &tracked, const Observation &observation, const Effects &effects);
        void tick_screens(const FrameStamp &stamp);
        template <class Style>
        void tick_screen(ScreenFacts &facts, MonitorId monitor);
        bool usable_observation(Tracked &window, const std::optional<Observation> &observation);
        std::optional<Observation> sample_window(Tracked &window, const FrameStamp &stamp);
        // Native or exclusive Open interpolation toward the opening goal; not a move/resize request.
        bool open_interpolation(const Tracked &window, const Observation &observation, const Motion &motion) const;
        std::optional<MotionKind> motion_kind(const Tracked &window, const Observation &observation,
            const std::optional<Motion> &motion) const;
        void begin_mapped(
            Tracked &window, std::optional<Observation> &observation, const std::optional<Motion> &motion,
            std::optional<MotionKind> active_motion,
            std::optional<config::Style> motion_style_override, bool open_interpolation);
        void present_mapped(Tracked &window, Record &entry, const Observation &observation);
        void frame_mapped(Tracked &window, const FrameStamp &stamp);
        bool refresh_fadeout(Record &entry, const std::optional<FadeoutFacts> &fadeout);
        static bool close_blur_allowed(const Record &entry, const FadeoutFacts &fadeout);
        static std::optional<ClosePreBlur> close_pose_blur(const Record &entry, const FadeoutFacts &fadeout);
        bool lifecycle_close_geometry_allowed(const Record &entry, const DyingView &view) const;
        void damage_dying(Record &entry, const DyingView &view);
        void damage_native_close_blur(Record &entry, const FadeoutFacts *fadeout);
        bool public_close_revoked(Record &entry);
        void frame_dying(Record &entry, const FrameStamp &stamp);
        std::uint64_t next_seed() noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
            static const bool FIXED = [] {
                const auto *value = std::getenv("HYPRIMATE_BENCHMARK_FIXED_SEED");
                return value && std::strcmp(value, "1") == 0;
            }();
            if (FIXED) return m_seed = 0x1177ULL;
#endif
            return ++m_seed;
        }
        Port &m_port;
        Resources &m_resources;
        Policy m_policy{};
        std::vector<Tracked> m_tracked;
        std::vector<Record> m_entries;
        std::vector<FadeoutTombstone> m_tombstones;
        std::vector<std::pair<MonitorId, FrameId>> m_screen_frames;
        mutable std::vector<DyingView> m_views;
        std::uint64_t m_configure_revision = 0;
        // Continuation authority is revoked even when reload preserves a
        // pinned animation and its general callback ticket remains valid.
        std::uint64_t m_continuation_revision = 0;
        std::uint64_t m_tracked_revision = 0;
        std::uint64_t m_seed = 0;
        std::uint64_t m_next_incarnation = 0;
        std::uint64_t m_next_record = 0;
        CallbackLifetime m_callbacks;
        InFlightDraw *m_draws = nullptr;
        InFlightWarp *m_warps = nullptr;
    };
}  // namespace hyprimate::animation

#include "WindowAnimations.tpp"
#include "WindowAnimationsMapped.tpp"
#include "WindowAnimationsClose.tpp"
#include "WindowAnimationsDraw.tpp"
