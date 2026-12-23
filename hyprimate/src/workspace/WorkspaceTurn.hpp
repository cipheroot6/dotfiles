#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "shared/Core.hpp"
#include "workspace/WorkspaceCapturePolicy.hpp"
#include "workspace/WorkspaceDirection.hpp"
#include "workspace/WorkspaceInventory.hpp"
#include "workspace/WorkspaceJourney.hpp"

namespace hyprimate::workspace {
    template <class Texture>
    struct WallpaperIdentity {
        Texture texture;
        std::uint64_t generation = 0;
        bool operator==(const WallpaperIdentity &) const = default;
    };

    template <class Texture>
    bool wallpaper_matches(std::span<const WallpaperIdentity<Texture>> source,
        std::span<const WallpaperIdentity<Texture>> destination) {
        return std::ranges::equal(source, destination);
    }

    template <class Workspace>
    struct TurnComposition {
        std::int64_t identity = 0;
        Workspace workspace{};
        std::optional<std::uint32_t> numbered;
        bool special = false;
        std::uint32_t logical_order = 0;
        std::uint64_t placement = 0;
        std::uint64_t owner = 0;
        double monitor_x = 0;
        double monitor_y = 0;
        double monitor_width = 1;
        double monitor_height = 1;
        [[nodiscard]] JourneyEndpoint endpoint() const {
            return {.identity = identity,
                .numbered = numbered,
                .special = special,
                .logical_order = logical_order,
                .placement = placement,
                .owner = owner,
                .monitor_x = monitor_x,
                .monitor_y = monitor_y,
                .monitor_width = monitor_width,
                .monitor_height = monitor_height};
        }
    };

    enum class HudReplay { Bottom, Blur, Top, Overlay, Popups, RestoreBlur };
    struct InactiveSourceFacts {
        bool monitor = true;
        bool source = true;
        bool active_special = false;
        bool popup = false;
        bool shell_matches = true;
    };
    struct MutationFacts {
        bool enabled = false;
        int capture_depth = 0;
        int mutation_depth = 0;
    };

    struct StagedMutationFacts {
        bool ready = false;
        bool same_lifecycle = false;
        bool same_turn = false;
        bool same_revision = false;
    };
    constexpr bool staged_mutation_current(const StagedMutationFacts &facts) {
        return facts.ready && facts.same_lifecycle && facts.same_turn && facts.same_revision;
    }
    inline bool configured_transition_available(
        bool settings_enabled, bool external_effect, double built_in_duration, bool effect_required) {
        return settings_enabled &&
               (external_effect || (!effect_required && std::isfinite(built_in_duration) &&
                   built_in_duration > 0));
    }

    struct LatchedShaderFacts {
        bool active = false;
        bool has_program = false;
        bool usable = false;
    };
    constexpr bool preserve_latched_shader_pair(const LatchedShaderFacts &facts) {
        return facts.active && facts.has_program && facts.usable;
    }

    struct DestinationAdmissionFacts {
        bool new_pair_admitted = false;
        bool active_pair = false;
        std::int64_t requested = 0;
        std::int64_t source = 0;
        std::int64_t destination = 0;
    };
    constexpr bool transition_destination_allowed(const DestinationAdmissionFacts &facts) {
        return facts.new_pair_admitted ||
               (facts.active_pair &&
                   (facts.requested == facts.source || facts.requested == facts.destination));
    }
    struct QueueFacts {
        bool monitor = false;
        int capture_depth = 0;
        bool capture = false;
        bool snapshot = false;
        bool read_only = false;
    };
    struct NativePrimeFacts {
        bool enabled = false;
        bool output_configured = false;
        bool presented = false;
    };
    struct FloatingFacts {
        std::int64_t identity = 0;
        std::array<double, 4> rect{};
        float opacity = 1.F;
        double order = 0.0;
    };
    struct FloatingPresentation {
        std::size_t index = 0;
        bool stale = false;
        std::optional<std::size_t> previous = std::nullopt;
        FloatingFacts facts;
        float live_mix = 1.F;
    };

    template <class Port>
    class WorkspaceTurn {
      public:
        using Composition = TurnComposition<typename Port::Workspace>;
        explicit WorkspaceTurn(Port &port) : m_port(&port) {
        }
        [[nodiscard]] static bool intercept_mutation(const MutationFacts &facts) {
            return facts.enabled && facts.capture_depth <= 0 && facts.mutation_depth <= 0;
        }
        [[nodiscard]] static bool queue_context(const QueueFacts &facts) {
            return facts.monitor && facts.capture_depth <= 0 && !facts.capture && !facts.snapshot &&
                   !facts.read_only;
        }
        [[nodiscard]] static bool prime_native(const NativePrimeFacts &facts) {
            return facts.enabled && facts.output_configured && !facts.presented;
        }

        bool stage(const Composition &current) {
            invalidate_frame();
            const auto revision = m_revision;
            const bool buffered = m_port->buffers(m_active);
            if (m_revision != revision) {
                return false;
            }
            if (!buffered) {
                cancel("stage-buffers");
                return false;
            }
            if (m_active) {
                if (!m_presented) {
                    return true;
                }
                bool captured = true;
                if (current.identity == m_source.identity &&
                    should_refresh(CaptureKind::SourceIsolated)) {
                    captured = capture(CaptureKind::SourceIsolated, current);
                    if (m_revision != revision) {
                        return false;
                    }
                } else if (current.identity == m_destination.identity &&
                           should_refresh(CaptureKind::DestinationLive)) {
                    captured = capture(CaptureKind::DestinationLive, current);
                    if (m_revision != revision) {
                        return false;
                    }
                    m_destination_ready = captured;
                }
                if (!captured) {
                    cancel("stage-capture");
                }
                return captured;
            }
            if (m_staged && m_staged_identity == current.identity) {
                return true;
            }
            const bool captured = capture(CaptureKind::SourceIsolated, current);
            if (m_revision != revision) {
                return false;
            }
            m_staged = captured;
            m_staged_identity = current.identity;
            return m_staged;
        }

        void release_gesture() {
            invalidate_frame();
            if (!m_active) {
                m_staged = false;
            }
        }

        void begin(Composition before,
            Composition after,
            double base_duration,
            Transition::Curve curve,
            std::optional<Direction> native_direction = std::nullopt) {
            invalidate_frame();
            const auto revision = m_revision;
            preserve_logical_hop(before, after);
            if (before.identity == after.identity) {
                if (!m_active) {
                    m_staged = false;
                }
                return;
            }
            if (!m_active && !m_staged) {
                cancel("unstaged-request");
                return;
            }
            const Composition *from = &before;
            if (m_active && !m_presented) {
                from = &m_source;
            } else if (m_active && after.identity != m_source.identity &&
                       after.identity != m_destination.identity) {
                from = m_transition.target_destination() ? &m_destination : &m_source;
            }
            const bool RETARGET =
                m_active && m_presented &&
                (after.identity == m_source.identity || after.identity == m_destination.identity);
            // A reversal traverses the original pair, not the last (possibly queued) native
            // workspace.
            const double DURATION =
                RETARGET
                    ? m_port->duration(m_source.endpoint(), m_destination.endpoint(), base_duration)
                    : m_port->duration(from->endpoint(), after.endpoint(), base_duration);
            if (m_revision != revision) {
                return;
            }
            if (!std::isfinite(DURATION) || DURATION <= 0.0) {
                cancel("invalid-duration");
                return;
            }
            const auto DIRECTION = native_direction.value_or(
                direction_between(from->numbered, after.numbered, from->special, after.special));
            m_duration = DURATION;
            m_curve = std::move(curve);
            if (!m_active) {
                m_source = before;
                m_destination = after;
                m_active = m_transition.begin(DIRECTION, DURATION, m_curve);
                start_presentation_clock(DURATION);
                m_destination_ready = false;
            } else if (!m_presented) {
                if (after.identity == m_source.identity) {
                    cancel();
                    return;
                }
                m_destination = after;
                m_pending.reset();
                m_transition.begin(DIRECTION, DURATION, m_curve);
                start_presentation_clock(DURATION);
                m_destination_ready = false;
            } else if (after.identity == m_source.identity ||
                       after.identity == m_destination.identity) {
                m_pending.reset();
                const bool DESTINATION = after.identity == m_destination.identity;
                if (DESTINATION != m_transition.target_destination()) {
                    const double STARTED = m_port->now();
                    if (!sample_transition(revision, [&](Transition &next) {
                            next.retarget(
                                DESTINATION, DURATION, m_last_presented, m_port->travel());
                        })) {
                        if (m_revision == revision) {
                            cancel("curve-sample");
                        }
                        return;
                    }
                    m_retarget_time = STARTED;
                }
            } else {
                m_pending = after;
                m_pending_direction = DIRECTION;
            }
            m_staged = false;
            m_port->damage();
        }

        enum class FrameOutcome { Continued, Finished, Superseded };
        FrameOutcome frame(const Composition &current, double elapsed) {
            invalidate_frame();
            const auto REVISION = m_revision;
            const auto FINISH = [&](std::string_view reason = {}) {
                cancel_impl(reason, false);
                return m_revision == REVISION ? FrameOutcome::Finished : FrameOutcome::Superseded;
            };
            if (!m_active) {
                return FrameOutcome::Continued;
            }
            if (!m_port->scene_safe()) {
                return FINISH("scene-unsafe");
            }
            if (m_port->native_hud() && !m_port->hud_safe()) {
                return FINISH("hud-unsafe");
            }
            const bool BUFFERED = m_port->buffers(true);
            if (m_revision != REVISION) {
                return FrameOutcome::Superseded;
            }
            if (!BUFFERED) {
                return FINISH("frame-buffers");
            }
            if (m_presented) {
                if (!std::isfinite(elapsed) || elapsed < 0.0) {
                    return FINISH("clock-stall");
                }
                const double STEP = m_retarget_time
                                        ? std::clamp(m_port->now() - *m_retarget_time, 0.0, elapsed)
                                        : elapsed;
                m_retarget_time.reset();
                if (STEP > m_port->max_frame_gap()) {
                    return FINISH("clock-stall");
                }
                if (!sample_transition(REVISION, [&](Transition &next) { next.advance(STEP); })) {
                    if (m_revision != REVISION) {
                        return FrameOutcome::Superseded;
                    }
                    return FINISH("curve-sample");
                }
                m_elapsed += STEP;
                // Sampled completion is provisional until the endpoint was actually
                // drawn. A request between pre-render and draw still uses the last visible frame.
                if (!m_transition.active() &&
                    m_last_presented.position == m_transition.progress() &&
                    m_last_presented.velocity == 0.0) {
                    m_port->landed();
                    if (m_revision != REVISION) {
                        return FrameOutcome::Superseded;
                    }
                    if (!m_pending) {
                        return FINISH({});
                    }
                    if constexpr (requires {
                                      m_port->next_pair(m_source.endpoint(), m_pending->endpoint());
                                  }) {
                        const auto &landed =
                            m_transition.target_destination() ? m_destination : m_source;
                        auto next = m_port->next_pair(landed.endpoint(), m_pending->endpoint());
                        if (m_revision != REVISION) {
                            return FrameOutcome::Superseded;
                        }
                        if (next) {
                            auto &[duration, curve] = *next;
                            if (!std::isfinite(duration) || duration <= 0.0 || !curve) {
                                return FINISH({});
                            }
                            m_duration = duration;
                            m_curve = std::move(curve);
                        }
                    }
                    if (m_transition.target_destination()) {
                        m_port->swap_slots();
                        std::swap(m_source_blend, m_destination_blend);
                        m_source = m_destination;
                    }
                    reset_blend(CaptureKind::SourceIsolated);
                    reset_blend(CaptureKind::DestinationLive);
                    m_destination = *m_pending;
                    m_pending.reset();
                    m_presented = false;
                    m_destination_ready = false;
                    m_transition.begin(m_pending_direction, m_duration, m_curve);
                    start_presentation_clock(m_duration);
                }
            }
            bool captured = true;
            const bool LIVE_SOURCE = should_refresh(CaptureKind::SourceIsolated);
            if (current.identity == m_source.identity && LIVE_SOURCE) {
                captured = capture(CaptureKind::SourceIsolated, current);
                if (m_revision != REVISION) {
                    return FrameOutcome::Superseded;
                }
            } else if (current.identity == m_destination.identity) {
                if (m_presented && LIVE_SOURCE) {
                    captured = refresh_inactive_source();
                    if (m_revision != REVISION) {
                        return FrameOutcome::Superseded;
                    }
                }
                if (captured &&
                    (!m_destination_ready || should_refresh(CaptureKind::DestinationLive))) {
                    captured = capture(CaptureKind::DestinationLive, current);
                    if (m_revision != REVISION) {
                        return FrameOutcome::Superseded;
                    }
                    m_destination_ready = captured;
                }
            }
            if (!captured || !m_destination_ready) {
                return FINISH(captured ? "destination-not-ready" : "frame-capture");
            }
            m_port->damage();
            return m_revision == REVISION ? FrameOutcome::Continued : FrameOutcome::Superseded;
        }

        enum class Presentation { Skipped, Cancelled, Displayed, FirstDisplay };
        struct PresentationSample {
            std::uint64_t generation;
            std::uint64_t tick;
            double progress;
            double elapsed;
            double delta;
            double duration;
            Direction direction;
        };
        // The built-in style writes offscreen. An optional alternate display may
        // submit directly, but may decline only before changing the output.
        // Renderer calls can replace the turn; re-resolve before using it again.
        template <class Resolve, class Render, class Display, class Alternate = std::nullptr_t>
        static Presentation draw_queued(
            std::uint64_t ticket, Resolve resolve, Render render, Display display,
            Alternate alternate = nullptr) {
            auto *turn = ticket ? resolve() : nullptr;
            if (!turn || turn->m_queued != ticket || !turn->drawable()) {
                return Presentation::Skipped;
            }
            turn->m_queued = 0;
            turn->m_drawing = ticket;
            auto result = Presentation::Skipped;
            const auto CURRENT = [&]() -> WorkspaceTurn * {
                auto *current = resolve();
                return current && current->m_drawing == ticket && current->drawable() ? current
                                                                                      : nullptr;
            };
            const auto ALLOWED = [&](WorkspaceTurn *current) -> WorkspaceTurn * {
                if (!current) {
                    return nullptr;
                }
                bool safe = current->m_port->scene_safe();
                if (!(current = CURRENT())) {
                    return nullptr;
                }
                if (safe && current->m_port->native_hud()) {
                    safe = current->m_port->hud_safe();
                    if (!(current = CURRENT())) {
                        return nullptr;
                    }
                }
                if (!safe) {
                    current->cancel("draw-unsafe");
                    result = Presentation::Cancelled;
                    return nullptr;
                }
                return current;
            };
            turn = ALLOWED(turn);
            if (!turn) {
                return result;
            }
            bool displayed = false;
            if constexpr (!std::is_same_v<Alternate, std::nullptr_t>) {
                try {
                    displayed = alternate(PresentationSample{
                        .generation = turn->m_generation,
                        .tick = turn->m_presented_frames + 1,
                        .progress = turn->progress(),
                        .elapsed = turn->m_elapsed,
                        .delta = turn->m_elapsed - turn->m_presented_elapsed,
                        .duration = turn->m_pair_duration,
                        .direction = turn->direction()});
                } catch (...) {
                    // As with display(), never replay a submission that may have
                    // touched the output.
                    if (auto *current = CURRENT()) {
                        current->cancel("workspace-display");
                        return Presentation::Cancelled;
                    }
                    return result;
                }
                if (!displayed && !(turn = ALLOWED(CURRENT()))) {
                    return result;
                }
            }
            if (!displayed) {
                bool rendered = false;
                try {
                    rendered = render(turn->progress(), turn->direction());
                } catch (...) {
                    // Re-resolve below: the throwing callback may have installed a newer turn.
                }
                turn = ALLOWED(CURRENT());
                if (!turn) {
                    return result;
                }
                if (!rendered) {
                    turn->presented(false);
                    return Presentation::Cancelled;
                }
                try {
                    displayed = display();
                } catch (...) {
                    // Submission may already have touched the output; never replay it.
                    displayed = false;
                }
            }
            turn = CURRENT();
            if (turn != nullptr) {
                if (!displayed) {
                    turn->cancel("workspace-display");
                    return Presentation::Cancelled;
                }
                turn->m_drawing = 0;
                result =
                    turn->presented_once() ? Presentation::Displayed : Presentation::FirstDisplay;
                turn->presented(true);
            }
            return result;
        }
        template <class History, class Observation, class Copy>
        static void observe_wallpaper(
            History &history, const Observation &observation, Copy &&copy) {
            history.remember(observation.workspace,
                observation.monitor,
                observation.signature,
                std::forward<Copy>(copy));
        }

        template <class InventoryPort>
        void prepare_inventory(InventoryPort &port) {
            if (drawable()) {
                m_inventory.prepare(port, m_source.endpoint(), m_destination.endpoint());
            }
        }

        void presented(bool success) {
            if (!m_active) {
                return;
            }
            if (!success) {
                cancel("style-draw");
                return;
            }
            m_presented = true;
            ++m_presented_frames;
            m_presented_elapsed = m_elapsed;
            m_last_presented = m_transition.motion();
            m_port->damage();
        }
        void cancel(std::string_view reason = {}) {
            cancel_impl(reason, true);
        }

        template <class Prepare>
        std::uint64_t queue(bool resources_ready, Prepare &&prepare) {
            invalidate_frame();
            const auto revision = m_revision;
            if (!drawable()) {
                return 0;
            }
            if (!resources_ready) {
                cancel("queue-resources");
                return 0;
            }
            if (!m_port->scene_safe()) {
                cancel("queue-scene-unsafe");
                return 0;
            }
            if (m_port->native_hud() && !m_port->hud_safe()) {
                cancel("queue-hud-unsafe");
                return 0;
            }
            const bool prepared = std::forward<Prepare>(prepare)();
            if (m_revision != revision) {
                return 0;
            }
            if (!prepared) {
                cancel("queue-prepare");
                return 0;
            }
            // Issued on the compositor thread; a removed/recreated turn cannot reuse a live ticket.
            m_queued = ++s_next_ticket;
            return m_queued;
        }
        template <class Replay>
        void replay_hud(const Replay &replay) const {
            if (!m_port->native_hud()) {
                return;
            }
            const auto revision = m_revision;
            for (const auto STEP : {HudReplay::Bottom,
                     HudReplay::Blur,
                     HudReplay::Top,
                     HudReplay::Overlay,
                     HudReplay::Popups,
                     HudReplay::RestoreBlur}) {
                replay(STEP);
                if (m_revision != revision) {
                    return;
                }
            }
        }
        [[nodiscard]] double blend_mix(CaptureKind kind) {
            auto &blend = blend_state(kind);
            if (!blend.active) {
                return 1.0;
            }
            const double TIME = (m_port->now() - blend.started) / .08;
            const double DISTANCE = std::max(0.0, std::min(progress(), 1.0 - progress()));
            blend.mix = std::clamp(
                std::max({blend.mix, TIME, 1.0 - (DISTANCE / blend.start_distance)}), 0.0, 1.0);
            if (blend.mix >= 1.0) {
                m_port->release_blend(kind);
                blend.active = false;
            }
            return blend.mix;
        }

        template <class PresentationPort>
        bool present_floating(CaptureKind kind, PresentationPort &port, double mix) {
            auto &blend = blend_state(kind);
            try {
                index_floating(blend, port);
                blend.commands.clear();
                blend.commands.reserve(port.old_count() + port.live_count());
                std::ranges::fill(blend.matched, 0);
                for (std::size_t index = 0; index < port.live_count(); ++index) {
                    auto facts = port.live_window(index);
                    const auto FOUND = std::ranges::lower_bound(
                        blend.old_order, facts.identity, {}, [](const auto &item) {
                            return item.first;
                        });
                    FloatingPresentation command{.index = index, .facts = facts};
                    if (FOUND == blend.old_order.end() || FOUND->first != facts.identity) {
                        command.facts.opacity *= static_cast<float>(mix);
                    } else {
                        const auto PREVIOUS = FOUND->second;
                        blend.matched[PREVIOUS] = 1;
                        const auto OLD = port.old_window(PREVIOUS);
                        command.previous = PREVIOUS;
                        command.live_mix = static_cast<float>(mix);
                        for (std::size_t axis = 0; axis < facts.rect.size(); ++axis) {
                            command.facts.rect[axis] =
                                std::lerp(OLD.rect[axis], facts.rect[axis], mix);
                        }
                        command.facts.order = std::lerp(OLD.order, facts.order, mix);
                    }
                    blend.commands.push_back(command);
                }
                append_retired_floating(blend, port, mix);
                std::ranges::sort(
                    blend.commands, {}, [](const auto &command) { return command.facts.order; });
                port.begin(blend.commands.size());
                for (const auto &command : blend.commands) {
                    port.emit(command);
                }
            } catch (...) {
                return false;
            }
            return true;
        }
        [[nodiscard]] bool active() const {
            return m_active;
        }
        [[nodiscard]] std::uint64_t revision() const {
            return m_revision;
        }
        [[nodiscard]] bool drawable() const {
            return m_active && m_destination_ready;
        }
        template <class Owns>
        [[nodiscard]] bool previews_current(std::uint64_t revision, const Owns &owns) const {
            return m_inventory.current(revision, owns);
        }
        [[nodiscard]] double progress() const {
            return m_transition.progress();
        }
        [[nodiscard]] Direction direction() const {
            return m_transition.direction();
        }
        [[nodiscard]] const Composition &source() const {
            return m_source;
        }
        [[nodiscard]] const Composition &destination() const {
            return m_destination;
        }
        [[nodiscard]] bool presented_once() const {
            return m_presented;
        }
        void invalidate_callbacks() {
            invalidate_frame();
        }

      private:
        void start_presentation_clock(double duration) {
            ++m_generation;
            m_presented_frames = 0;
            m_elapsed = m_presented_elapsed = 0.0;
            m_pair_duration = duration;
        }

        void cancel_impl(std::string_view reason, bool invalidate) {
            if (invalidate) {
                invalidate_frame();
            }
            const auto REVISION = m_revision;
            const bool WAS_ACTIVE = m_active;
            m_active = m_presented = m_destination_ready = m_staged = false;
            m_pending.reset();
            m_transition.cancel();
            m_retarget_time.reset();
            reset_blend(CaptureKind::SourceIsolated);
            if (m_revision != REVISION) {
                return;
            }
            reset_blend(CaptureKind::DestinationLive);
            if (m_revision != REVISION) {
                return;
            }
            if (!reason.empty()) {
                m_port->diagnostic(reason);
            }
            if (m_revision != REVISION) {
                return;
            }
            if (WAS_ACTIVE) {
                m_port->damage();
            }
        }
        template <class Sample>
        bool sample_transition(std::uint64_t revision, Sample sample) {
            // Keep the last committed timeline available to a nested gesture/retarget.
            // A callback may invalidate this sample without cancelling the turn.
            auto next = m_transition;
            try {
                sample(next);
            } catch (...) {
                return false;
            }
            if (m_revision != revision) {
                return false;
            }
            m_transition = std::move(next);
            return true;
        }
        void invalidate_frame() {
            ++m_revision;
            m_queued = 0;
            m_drawing = 0;
        }
        template <class PresentationPort>
        static void index_floating(auto &blend, const PresentationPort &port) {
            if (blend.indexed) {
                return;
            }
            blend.old_order.clear();
            blend.old_order.reserve(port.old_count());
            for (std::size_t index = 0; index < port.old_count(); ++index) {
                blend.old_order.emplace_back(port.old_window(index).identity, index);
            }
            std::ranges::sort(blend.old_order, {}, [](const auto &item) { return item.first; });
            blend.matched.resize(port.old_count());
            blend.indexed = true;
        }
        template <class PresentationPort>
        static void append_retired_floating(auto &blend, const PresentationPort &port, double mix) {
            for (std::size_t index = 0; index < port.old_count(); ++index) {
                if (blend.matched[index] != 0) {
                    continue;
                }
                auto facts = port.old_window(index);
                facts.opacity *= static_cast<float>(1.0 - mix);
                blend.commands.push_back({.index = index, .stale = true, .facts = facts});
            }
        }
        static void preserve_logical_hop(Composition &before, Composition &after) {
            if (before.numbered && after.numbered && before.numbered != after.numbered &&
                before.logical_order == after.logical_order) {
                if (*before.numbered < *after.numbered) {
                    ++after.logical_order;
                } else {
                    ++before.logical_order;
                }
            }
        }
        WorkspaceInventory<typename Port::Workspace, typename Port::Preview> m_inventory;
        struct Blend {
            double started = 0.0;
            double start_distance = 0.0;
            double mix = 0.0;
            bool active = false;
            bool cached = false;
            bool indexed = false;
            std::vector<std::pair<std::int64_t, std::size_t>> old_order;
            std::vector<std::uint8_t> matched;
            std::vector<FloatingPresentation> commands;
        };
        Blend &blend_state(CaptureKind kind) {
            return kind == CaptureKind::SourceIsolated ? m_source_blend : m_destination_blend;
        }
        void reset_blend(CaptureKind kind) {
            auto &blend = blend_state(kind);
            blend.started = blend.start_distance = blend.mix = 0.0;
            blend.active = blend.cached = blend.indexed = false;
            blend.old_order.clear();
            blend.matched.clear();
            blend.commands.clear();
            m_port->release_blend(kind);
        }
        bool should_refresh(CaptureKind kind) {
            if (m_port->reuse_captures()) {
                return false;
            }
            const double BOUNDARY = std::clamp(m_port->live_boundary(), 0.0, 1.0);
            const bool REFRESH = progress() <= BOUNDARY || (kind == CaptureKind::DestinationLive &&
                                                               progress() >= 1.0 - BOUNDARY);
            if (!REFRESH) {
                blend_state(kind).cached = true;
            }
            return REFRESH;
        }
        bool begin_refresh(CaptureKind kind) {
            auto &blend = blend_state(kind);
            const auto revision = m_revision;
            if (!m_port->layered() || !m_presented || !blend.cached || blend.active) {
                return true;
            }
            if (!m_port->clone_capture(kind)) {
                return false;
            }
            if (m_revision != revision) {
                return false;
            }
            blend.start_distance = std::max(1e-6, std::min(progress(), 1.0 - progress()));
            blend.started = m_port->now();
            blend.mix = 0.0;
            blend.active = true;
            blend.indexed = false;
            return true;
        }
        bool capture(CaptureKind kind, const Composition &composition) {
            const auto revision = m_revision;
            if (!begin_refresh(kind)) {
                // The caller checks revision before modifying or cancelling the turn.
                m_port->diagnostic("capture-clone");
                return false;
            }
            if (m_revision != revision) {
                return false;
            }
            const bool captured = m_port->capture(kind, composition);
            if (m_revision != revision) {
                return false;
            }
            if (!captured) {
                m_port->diagnostic(
                    kind == CaptureKind::SourceIsolated ? "capture-source" : "capture-destination");
                return false;
            }
            blend_state(kind).cached = false;
            return true;
        }
        bool refresh_inactive_source() {
            if (!m_port->layered()) {
                return true;
            }
            const auto FACTS = m_port->inactive_source_facts(m_source);
            const auto revision = m_revision;
            if (!FACTS.monitor || !m_port->scene_safe()) {
                return false;
            }
            if (!FACTS.source || m_source.special || FACTS.active_special ||
                (!m_port->native_hud() && FACTS.popup) || !FACTS.shell_matches) {
                return true;
            }
            const auto source = m_source;
            if (!begin_refresh(CaptureKind::SourceIsolated) || m_revision != revision ||
                !m_port->capture_inactive_source(source)) {
                return false;
            }
            if (m_revision != revision) {
                return false;
            }
            m_source_blend.cached = false;
            return true;
        }
        Blend m_source_blend;
        Blend m_destination_blend;
        Port *m_port;
        inline static std::uint64_t s_next_ticket = 0;
        std::uint64_t m_queued = 0;
        std::uint64_t m_drawing = 0;
        std::uint64_t m_revision = 0;
        Composition m_source{};
        Composition m_destination{};
        std::optional<Composition> m_pending;
        Direction m_pending_direction = Direction::Forward;
        Transition m_transition;
        WorkspaceMotion m_last_presented;
        std::optional<double> m_retarget_time;
        Transition::Curve m_curve;
        double m_duration = 0.0;
        std::uint64_t m_generation = 0;
        std::uint64_t m_presented_frames = 0;
        double m_elapsed = 0.0;
        double m_presented_elapsed = 0.0;
        double m_pair_duration = 0.0;
        std::int64_t m_staged_identity = 0;
        bool m_active = false;
        bool m_presented = false;
        bool m_destination_ready = false;
        bool m_staged = false;
    };

    template <class Monitor, class Port>
    class WorkspaceTurns {
      public:
        using Turn = WorkspaceTurn<Port>;
        std::shared_ptr<Turn> get(Monitor monitor, Port &port) {
            if (auto existing = pin(monitor)) {
                return existing;
            }
            return m_turns.emplace(monitor, std::make_shared<Turn>(port)).first->second;
        }
        Turn *find(Monitor monitor) {
            const auto FOUND = m_turns.find(monitor);
            return FOUND == m_turns.end() ? nullptr : FOUND->second.get();
        }
        // A renderer callback may remove the registry entry while a capture is on the stack.
        [[nodiscard]] std::shared_ptr<Turn> pin(Monitor monitor) const {
            const auto found = m_turns.find(monitor);
            return found == m_turns.end() ? nullptr : found->second;
        }
        void remove(Monitor monitor) {
            const auto found = m_turns.find(monitor);
            if (found == m_turns.end()) {
                return;
            }
            auto turn = std::move(found->second);
            m_turns.erase(found);
            turn->cancel();
        }
        void clear() {
            auto turns = std::exchange(m_turns, {});
            for (auto &item : turns) {
                item.second->cancel();
            }
        }
        template <class Resolve>
        void configure(bool enabled,
            std::uint64_t style,
            double duration,
            std::string_view curve_name,
            bool settings_changed,
            Resolve &&resolve) {
            const auto revision = ++m_configuration_revision;
            const bool HAS_DURATION = std::isfinite(duration) && duration > 0.0;
            const bool VALID = enabled && HAS_DURATION;
            if (m_enabled && (!VALID || style != m_style)) {
                clear();
                if (m_configuration_revision != revision) {
                    return;
                }
            }
            if (settings_changed || m_enabled != VALID || m_style != style ||
                m_duration != duration || m_curve_name != curve_name) {
                m_curve_dirty = true;
            }
            if (style != m_style) {
                m_curve = {};
            }
            m_enabled = VALID;
            m_style = style;
            m_duration = duration;
            if (m_curve_name != curve_name) {
                m_curve_name = curve_name;
            }
            if (HAS_DURATION && (m_curve_dirty || !m_curve)) {
                const auto name = m_curve_name;
                auto curve = std::forward<Resolve>(resolve)(name);
                if (m_configuration_revision != revision) {
                    return;
                }
                if (curve) {
                    m_curve = std::move(curve);
                    m_curve_dirty = false;
                }
            }
        }
        void reload() {
            ++m_configuration_revision;
            m_curve_dirty = true;
            for (auto &item : m_turns) {
                item.second->invalidate_callbacks();
            }
        }
        [[nodiscard]] bool enabled() const {
            return m_enabled && static_cast<bool>(m_curve);
        }
        [[nodiscard]] double duration() const {
            return m_duration;
        }
        [[nodiscard]] const Transition::Curve &curve() const {
            return m_curve;
        }

      private:
        std::unordered_map<Monitor, std::shared_ptr<Turn>> m_turns;
        std::uint64_t m_configuration_revision = 0;
        std::uint64_t m_style = 0;
        double m_duration = 0.0;
        std::string m_curve_name;
        Transition::Curve m_curve;
        bool m_enabled = false;
        bool m_curve_dirty = true;
    };

}  // namespace hyprimate::workspace
