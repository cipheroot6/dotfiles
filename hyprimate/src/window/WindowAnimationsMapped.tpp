#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

namespace hyprimate::animation {
    namespace detail {
        inline bool finite_box(const Box &box) noexcept {
            return is_usable(box) && std::isfinite(box.x + box.w) && std::isfinite(box.y + box.h);
        }

        inline Box mapped_capture(const Observation &observation) noexcept {
            return translated(observation.capture,
                {observation.workspace_offset.x + observation.floating_offset.x,
                    observation.workspace_offset.y + observation.floating_offset.y});
        }

        inline bool mapped_drive_allowed(const Box &box, const Step &step) noexcept {
            if (!finite_box(box) || !finite_box(step.screen) || !finite_box(step.goal_body) ||
                !finite_box(step.rest_capture)) {
                return false;
            }
            const auto fits = [](double start, double extent, double screen_start,
                                  double screen_extent, double goal_extent, double rest_extent) {
                const double margin = 256 + .25 * screen_extent;
                const double lower = screen_start - margin;
                const double upper = screen_start + screen_extent + margin;
                const double cap = 1.25 * std::max(goal_extent, rest_extent) + 256;
                return std::isfinite(lower) && std::isfinite(upper) && std::isfinite(cap) &&
                    start >= lower && start + extent <= upper && extent <= cap;
            };
            return fits(box.x, box.w, step.screen.x, step.screen.w, step.goal_body.w, step.rest_capture.w) &&
                fits(box.y, box.h, step.screen.y, step.screen.h, step.goal_body.h, step.rest_capture.h);
        }
        inline bool same_observation(const Observation &lhs, const Observation &rhs) noexcept {
            return lhs.window == rhs.window && lhs.monitor == rhs.monitor && lhs.workspace == rhs.workspace &&
                same_box(lhs.body, rhs.body) && same_box(lhs.capture, rhs.capture) &&
                same_box(lhs.goal_body, rhs.goal_body) && same_box(lhs.screen, rhs.screen) &&
                same_box(lhs.work_area, rhs.work_area) &&
                lhs.workspace_offset.x == rhs.workspace_offset.x &&
                lhs.workspace_offset.y == rhs.workspace_offset.y &&
                lhs.floating_offset.x == rhs.floating_offset.x &&
                lhs.floating_offset.y == rhs.floating_offset.y && lhs.scale == rhs.scale &&
                lhs.mapped == rhs.mapped && lhs.fullscreen == rhs.fullscreen &&
                lhs.hidden == rhs.hidden && lhs.floating == rhs.floating &&
                lhs.animating_in == rhs.animating_in && lhs.layout_animated == rhs.layout_animated &&
                lhs.held == rhs.held && lhs.workspace_visible == rhs.workspace_visible &&
                lhs.workspace_moving == rhs.workspace_moving && lhs.pinned == rhs.pinned &&
                lhs.no_screen_share == rhs.no_screen_share && lhs.resize_held == rhs.resize_held;
        }
    }  // namespace detail

    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::warp_body(
        const Port::WindowRef &window, WindowId id, std::uint64_t incarnation, const Box &box) {
        InFlightWarp flight{.window = window, .id = id, .incarnation = incarnation, .previous = m_warps};
        m_warps = &flight;
        const auto TICKET = callback_ticket();
        const auto *owner = tracked(id);
        const auto CURRENT_HANDLE = owner ? owner->handle : std::nullopt;
        const bool RESTORING = owner == nullptr || !owner->driven;
        const auto continuing = [&] {
            if (!TICKET.valid()) return false;
            const auto *current = tracked(id);
            if (RESTORING) {
                return current == nullptr || (current->incarnation == incarnation &&
                    !current->driven && (!current->handle || current->handle == CURRENT_HANDLE));
            }
            const auto *entry = CURRENT_HANDLE ? record(*CURRENT_HANDLE) : nullptr;
            return current != nullptr && current->incarnation == incarnation &&
                current->handle == CURRENT_HANDLE && current->driven &&
                entry != nullptr && entry->life == Life::Mapped;
        };
        try {
            m_port.warp_body(window, box, {.state = &continuing, .check = [](const void *state) {
                return (*static_cast<const decltype(continuing) *>(state))();
            }});
        } catch (...) {
            if (TICKET.alive()) {
                m_warps = flight.previous;
                finish_warp(flight);
            }
            throw;
        }
        if (TICKET.alive()) {
            m_warps = flight.previous;
            finish_warp(flight);
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::finish_warp(InFlightWarp &flight) {
        const auto TICKET = callback_ticket();
        if (flight.restore) {
            const auto *current = tracked(flight.id);
            if (current == nullptr ||
                (current->incarnation == flight.incarnation && !current->driven &&
                    (!current->handle || current->handle == flight.restore_handle))) {
                warp_body(flight.window, flight.id, flight.incarnation, *flight.restore);
                if (!TICKET.alive()) return;
                m_port.damage_window(flight.window);
            }
        }
        if (!TICKET.alive() || m_warps != nullptr) return;
        for (;;) {
            const auto pending = std::find_if(m_entries.begin(), m_entries.end(),
                [](const auto &entry) { return entry.warp_end.has_value(); });
            if (pending == m_entries.end()) break;
            const auto CURRENT_HANDLE = pending->handle;
            const auto WHY = *pending->warp_end;
            const auto ORIGIN = pending->origin;
            pending->ending = false;
            pending->warp_end.reset();
            end(CURRENT_HANDLE, WHY);
            if (!TICKET.alive()) return;
            const auto *current = tracked(ORIGIN);
            if (current != nullptr && current->expired && !current->handle) unmap(ORIGIN);
            if (!TICKET.alive()) return;
        }
        for (const auto &[window, handle] : flight.detaches) {
            m_port.detach_transformer(window, handle);
            if (!TICKET.alive()) return;
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::detach_transformer(
        const Port::WindowRef &window, Handle handle) {
        if (m_warps == nullptr) {
            m_port.detach_transformer(window, handle);
            return;
        }
        auto *outermost = m_warps;
        while (outermost->previous != nullptr) outermost = outermost->previous;
        outermost->detaches.emplace_back(window, handle);
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::release_drive(Tracked &tracked_window) {
        if (!tracked_window.driven) {
            return;
        }
        const auto WINDOW = tracked_window.window;
        const auto ID = tracked_window.id;
        const auto INCARNATION = tracked_window.incarnation;
        const auto LAST_WARP = tracked_window.last_warp;
        const auto CURRENT_HANDLE = tracked_window.handle;
        auto goal = tracked_window.goal;
        // A warp can synchronously re-enter release through unmap or close.
        tracked_window.driven = false;
        const auto OBSERVED = m_port.observe(WINDOW);
        if (!OBSERVED && !m_port.window_alive(WINDOW)) {
            return;
        }
        if (m_warps == nullptr && OBSERVED && is_usable(OBSERVED->goal_body) &&
            !detail::same_box(OBSERVED->goal_body, LAST_WARP)) {
            goal = OBSERVED->goal_body;
        }
        if (auto *current = tracked(ID); current != nullptr) {
            if (current->incarnation != INCARNATION || current->driven) {
                return;
            }
            current->goal = goal;
        }
        InFlightWarp *outermost = nullptr;
        for (auto *flight = m_warps; flight != nullptr; flight = flight->previous) {
            if (flight->id == ID && flight->incarnation == INCARNATION) outermost = flight;
        }
        if (outermost != nullptr) {
            outermost->restore = goal;
            outermost->restore_handle = CURRENT_HANDLE;
            return;
        }
        warp_body(WINDOW, ID, INCARNATION, goal);
        m_port.damage_window(WINDOW);
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::prepare_workspace_capture(MonitorId monitor) {
        // A callback may request a capture while a native box write is only
        // partly applied.  The caller must take its incomplete-capture path.
        if (m_warps != nullptr) {
            return false;
        }
        if (m_policy.during_workspace_switch) {
            return true;
        }
        const auto LIMIT = m_next_incarnation;
        std::size_t index = 0;
        while (index < m_tracked.size() && m_tracked[index].incarnation <= LIMIT) {
            const auto ID = m_tracked[index].id;
            const auto SERIAL = m_tracked[index].incarnation;
            const auto WINDOW = m_tracked[index].window;
            if (m_tracked[index].driven) {
                const auto observation = m_port.observe(WINDOW);
                auto *current = tracked(ID);
                if (observation && observation->monitor == monitor && current != nullptr &&
                    current->incarnation == SERIAL && current->driven) {
                    release_drive(*current);
                    current = tracked(ID);
                    if (current != nullptr && current->incarnation == SERIAL) {
                        const auto after = m_port.observe(WINDOW);
                        current = tracked(ID);
                        if (current != nullptr && current->incarnation == SERIAL) current->previous = after;
                    }
                }
            }
            if (index < m_tracked.size() && m_tracked[index].incarnation == SERIAL) {
                ++index;
            } else {
                index = static_cast<std::size_t>(std::upper_bound(m_tracked.begin(), m_tracked.end(),
                    SERIAL, [](std::uint64_t serial, const auto &window) {
                        return serial < window.incarnation;
                    }) - m_tracked.begin());
            }
        }
        return m_warps == nullptr;
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::apply(
        Tracked &tracked_window, const Observation &observation, const Effects &effects) {
        if ((effects.drive_body && effects.snap_to_goal) ||
            (effects.drive_body && !is_usable(*effects.drive_body)) ||
            (effects.snap_to_goal && !is_usable(observation.goal_body))) {
            return false;
        }
        const auto ID = tracked_window.id;
        const auto INCARNATION = tracked_window.incarnation;
        const auto CURRENT_HANDLE = tracked_window.handle;
        const auto WINDOW = tracked_window.window;
        const auto CONFIGURE_REVISION = m_configure_revision;
        const auto TICKET = callback_ticket();
        const auto unchanged = [&] {
            return TICKET.valid() && m_configure_revision == CONFIGURE_REVISION;
        };
        const auto current = [&]() -> Tracked * {
            if (!unchanged()) return nullptr;
            auto *window = tracked(ID);
            const auto *entry = CURRENT_HANDLE ? record(*CURRENT_HANDLE) : nullptr;
            return window != nullptr && window->incarnation == INCARNATION &&
                           window->handle == CURRENT_HANDLE && entry != nullptr && entry->life == Life::Mapped
                       ? window : nullptr;
        };
        if (tracked_window.driven &&
            !detail::same_box(observation.goal_body, tracked_window.last_warp)) {
            tracked_window.goal = observation.goal_body;
        }
        if (effects.release_body) {
            release_drive(tracked_window);
            if (!unchanged()) return false;
        }
        auto *window = current();
        if (window == nullptr) return false;
        const bool SWITCHING =
            !m_policy.during_workspace_switch && m_port.workspace_switch(observation.monitor);
        window = current();
        if (window == nullptr) return false;
        if (SWITCHING) {
            release_drive(*window);
            if (current() == nullptr) return false;
            if (effects.settle_native_open_alpha) {
                m_port.settle_open_alpha(WINDOW);
            }
            return current() != nullptr;
        }
        if (effects.drive_body || effects.snap_to_goal) {
            if (!window->driven) {
                window->goal = observation.goal_body;
            }
            const auto BOX = effects.drive_body ? *effects.drive_body : observation.goal_body;
            // Publish ownership before warp; a synchronous unmap must restore it.
            window->last_warp = BOX;
            window->driven = true;
            warp_body(WINDOW, ID, INCARNATION, BOX);
            if (current() == nullptr) return false;
        }
        if (effects.settle_native_open_alpha) {
            m_port.settle_open_alpha(WINDOW);
        }
        return current() != nullptr;
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::interrupt_mapped(Handle handle) {
        const auto *entry = record(handle);
        std::optional<MonitorId> retry_monitor;
        if (entry && entry->native_open_fallback && !entry->mapped_motion && !entry->open_visible_pose) {
            auto *window = tracked(entry->origin);
            if (window && window->handle == handle && entry->native_open_fallback == m_policy.style) {
                bool retry = false;
                visit(handle, [&]<class Style>(const auto &slot, const auto &) {
                    if constexpr (requires { Style::retry_native_open(slot.state, m_policy.style); })
                        retry = Style::retry_native_open(slot.state, m_policy.style);
                });
                if (retry) {
                    // Do not restart from package-driven geometry or an old source.
                    // The next tick sees the restored body and rechecks admission.
                    window->native_open_retry = entry->native_open_fallback;
                    retry_monitor = entry->monitor;
                }
            }
        }
        const auto ticket = callback_ticket();
        end(handle, End::Interrupted);
        if (retry_monitor && ticket.valid()) m_port.schedule(*retry_monitor);
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::begin_mapped(
        Tracked &window, std::optional<Observation> &sample, const std::optional<Motion> &motion,
        std::optional<MotionKind> active_motion,
        std::optional<config::Style> motion_style_override, bool open_interpolation) {
        const auto &observation = *sample;
        const auto WINDOW_ID = window.id;
        const auto INCARNATION = window.incarnation;
        const auto *BORROW = &window;
        const auto still_borrowed = [&] {
            const auto *current = tracked(WINDOW_ID);
            return current == BORROW && current != nullptr && current->incarnation == INCARNATION;
        };
        const auto retry = std::exchange(window.native_open_retry, std::nullopt);
        const bool RETRY_NATIVE = !window.handle && retry == m_policy.style &&
            public_mapped_source_allowed(window, observation);
        const bool OPENING = !observation.floating &&
            (RETRY_NATIVE || (!retry && observation.animating_in && !window.opening_seen));
        if (OPENING) {
            window.opening_edge.reset();
            window.native_open_goal = observation.goal_body;
        }
        if (!observation.animating_in) window.native_open_goal.reset();
        window.opening_seen = observation.animating_in;
        bool open_override = OPENING && !RETRY_NATIVE && m_policy.opening && m_policy.enabled && !m_policy.inert &&
                             m_policy.open_style.has_value();
        const auto OPEN_KIND = m_policy.open_style.value_or(m_policy.style);
        const auto mapped_allowed = [&](config::Style kind, const Record *entry,
                                        std::optional<MotionKind> starting_motion = {}) {
            bool allowed = true;
            selected(kind, [&]<class Style>(auto &resources) {
                if constexpr (requires { Style::PUBLIC_MAPPED_ONLY; }) {
                    if (Style::PUBLIC_MAPPED_ONLY) {
                        allowed = public_mapped_source_allowed(window, observation);
                    }
                }
                if constexpr (requires { Style::NATIVE_PROTECTED_MAPPED; }) {
                    allowed &= !Style::NATIVE_PROTECTED_MAPPED || !observation.no_screen_share;
                }
                if (allowed && entry) {
                    allowed = entry->allows_mapped_blur || !m_port.mapped_blur_required(window.window);
                } else if (allowed && starting_motion) {
                    if constexpr (requires { Style::can_begin_motion(resources, *starting_motion, false); }) {
                        allowed = Style::can_begin_motion(resources, *starting_motion,
                            m_port.mapped_blur_required(window.window));
                    } else {
                        allowed = false;
                    }
                } else if constexpr (requires { Style::DRAWS_MAPPED_UNDER_BLUR; }) {
                    if (allowed && !Style::DRAWS_MAPPED_UNDER_BLUR &&
                        m_port.mapped_blur_required(window.window)) {
                        if constexpr (requires { Style::supports_open_blur(resources); }) {
                            allowed = Style::supports_open_blur(resources);
                        } else {
                            allowed = false;
                        }
                    }
                }
            });
            return allowed;
        };
        const auto base_moves = [&] {
            bool moves = false;
            if (motion && m_policy.movement && m_policy.enabled && !m_policy.inert) {
                selected(m_policy.style, [&]<class Style>(auto &resources) {
                    if constexpr (requires { Style::moves(*motion, resources); }) {
                        moves = Style::moves(*motion, resources);
                    } else {
                        moves = motion->translated;
                    }
                });
            }
            return moves;
        };
        const auto independent_motion = [&](const Box &opening_goal) {
            // Ignore native pop-in/slide interpolation toward the original layout
            // goal, not an actual drag, workspace slide or layout retarget.
            return motion && (observation.held || observation.resize_held ||
                motion->workspace_shifted || !detail::same_box(observation.goal_body, opening_goal) ||
                (!observation.layout_animated &&
                    !(window.previous && window.previous->layout_animated)));
        };
        auto *current = window.handle ? record(*window.handle) : nullptr;
        bool retain_open_motion = false;
        if (current && current->window_lifecycle && !current->mapped_motion && active_motion &&
            (motion_style_override ? motion_style_override : m_policy.move_style) == current->handle.style &&
            (*active_motion == MotionKind::Move || !m_policy.resize_style)) {
            visit(current->handle, [&]<class Style>(auto &slot, auto &resources) {
                if constexpr (requires { Style::retain_open_during_motion(slot.state, resources); }) {
                    retain_open_motion = Style::retain_open_during_motion(slot.state, resources);
                }
            });
            if (retain_open_motion) active_motion.reset();
        }
        if (!active_motion && current && current->window_lifecycle && !window.driven) {
            active_motion = current->pending_lifecycle_motion;
        }
        auto motion_style = active_motion == MotionKind::Resize ? m_policy.resize_style :
            active_motion == MotionKind::Move ? m_policy.move_style : std::nullopt;
        if (active_motion && motion_style_override) motion_style = motion_style_override;
        if (active_motion && current && current->mapped_motion == active_motion) {
            motion_style = current->handle.style;  // Keep the acquired generation through reload.
        }
        if (current && current->window_lifecycle && active_motion &&
            current->pending_lifecycle_motion != active_motion) {
            current->pending_lifecycle_motion.reset();
        }
        const bool PENDING_HANDOFF = current && current->window_lifecycle && active_motion &&
            current->pending_lifecycle_motion == active_motion;
        bool eligible_motion = true;
        bool profile_motion_selection = false;
        if (active_motion && motion_style && !PENDING_HANDOFF &&
            (!current || current->mapped_motion != active_motion)) {
            selected(*motion_style, [&]<class Style>(auto &resources) {
                if constexpr (requires { Style::is_window_lifecycle_selection(resources, *active_motion); }) {
                    profile_motion_selection =
                        Style::is_window_lifecycle_selection(resources, *active_motion);
                }
                if constexpr (requires { Style::accepts_motion_sample(resources, *active_motion, motion); }) {
                    eligible_motion = Style::accepts_motion_sample(resources, *active_motion, motion);
                }
            });
        }
        bool compatible_handoff = false;
        if (current && current->window_lifecycle && active_motion && motion_style &&
            current->mapped_motion != active_motion && eligible_motion &&
            *motion_style == current->handle.style) {
            visit(current->handle, [&]<class Style>(auto &slot, auto &resources) {
                if constexpr (requires {
                    Style::can_handoff_motion(slot.state, *active_motion, motion, resources, true);
                }) {
                    compatible_handoff = Style::can_handoff_motion(
                        slot.state, *active_motion, motion, resources, !PENDING_HANDOFF);
                }
            });
        }
        if (window.rejected_motion != active_motion) window.rejected_motion.reset();
        open_override = open_override && mapped_allowed(OPEN_KIND, nullptr);
        bool exclusive_open = false;
        if (open_override) {
            selected(OPEN_KIND, [&]<class Style>(auto &) {
                if constexpr (requires { Style::EXCLUSIVE_OPEN; }) {
                    exclusive_open = Style::EXCLUSIVE_OPEN;
                }
            });
            if (exclusive_open && !((!eligible_motion && profile_motion_selection &&
                    motion_style == OPEN_KIND) ||
                    (current && current->window_lifecycle && compatible_handoff)) && (motion_style ||
                (window.previous && independent_motion(window.previous->goal_body) && base_moves()))) {
                open_override = false;
            }
        }
        if (current) {
            const bool PROFILE = current->window_lifecycle;
            const bool MOTION_HANDOFF = active_motion && eligible_motion &&
                ((current->mapped_motion && current->mapped_motion != active_motion) ||
                    (motion_style && current->mapped_motion != active_motion));
            const bool KEEP_OPEN = PROFILE && compatible_handoff && !current->mapped_motion && window.driven;
            const bool HANDOFF = PROFILE && compatible_handoff && !KEEP_OPEN;
            if (KEEP_OPEN) current->pending_lifecycle_motion = active_motion;
            if (!mapped_allowed(current->handle.style, current) ||
                (motion_style && current->handle.style != *motion_style) ||
                (OPENING && m_policy.open_style && !active_motion &&
                    current->handle.style != *m_policy.open_style) ||
                (MOTION_HANDOFF && !KEEP_OPEN && !HANDOFF) ||
                (open_override && (current->handle.style != OPEN_KIND || current->mapped_motion)) ||
                (window.exclusive_open_goal && independent_motion(*window.exclusive_open_goal) &&
                    base_moves() && !retain_open_motion &&
                    !(PROFILE && (!eligible_motion || compatible_handoff)))) {
#ifdef HYPRIMATE_DIAGNOSTICS
                if (PROFILE && observation.no_screen_share && smoke_evidence::enabled())
                    std::fprintf(stderr, "[hyprimate] smoke-evidence denied window=%llu handle=%u:%u reason=protected\n",
                        static_cast<unsigned long long>(window.id), current->handle.index, current->handle.generation);
#endif
                const bool REREAD = window.driven;
                end(current->handle, End::Interrupted);
                if (!still_borrowed()) return;
                if (REREAD) {
                    sample = m_port.observe(window.window);
                    if (!still_borrowed() || !usable_observation(window, sample) || !still_borrowed()) return;
                }
            } else if (HANDOFF) {
                const auto CURRENT_HANDLE = current->handle;
                bool accepted = false;
                std::uint64_t handoff_seed = 0;
                visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                    if constexpr (requires {
                        Style::begin_motion(slot.state, Place{}, resources, *active_motion);
                    }) {
                        handoff_seed = next_seed();
                        auto place = detail::place(observation, m_port.neighbourhood(window.window), handoff_seed);
                        if (window.driven && detail::same_box(observation.goal_body, window.last_warp)) {
                            place.goal_body = window.goal;
                            place.rest_capture = detail::rest_capture(observation, window.goal);
                        }
                        accepted = Style::begin_motion(slot.state, place, resources, *active_motion);
                    }
                });
                if (!still_borrowed()) return;
                if (!accepted) {
                    const bool REREAD = window.driven;
                    end(CURRENT_HANDLE, End::Interrupted);
                    if (REREAD) {
                        sample = m_port.observe(window.window);
                        if (!still_borrowed() || !usable_observation(window, sample) || !still_borrowed()) return;
                    }
                } else {
                    auto &continued = *record(CURRENT_HANDLE);
                    continued.continuation_event_seed = handoff_seed;
                    continued.mapped_motion = active_motion;
                    continued.pending_lifecycle_motion.reset();
                    window.exclusive_open_goal.reset();
                }
            }
        }
        const auto KIND = open_override ? OPEN_KIND : m_policy.style;
        const bool TRY_OPEN = OPENING && m_policy.opening && m_policy.enabled && !m_policy.inert &&
                              (open_override || (!motion_style && (RETRY_NATIVE || !m_policy.open_style) &&
                                  mapped_allowed(KIND, nullptr)));
        bool acquired = false;
        if (!window.handle && TRY_OPEN) {
            acquired = acquire(window, observation, next_seed(), KIND).has_value();
        }
        if (window.handle && TRY_OPEN) {
            const auto CURRENT_HANDLE = *window.handle;
            Effects effects;
            bool accepted = false;
            bool strict_open = false;
            const auto INITIAL = detail::place(
                observation, m_port.neighbourhood(window.window), acquired ? m_seed : next_seed());
            visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                const perf::CpuScope PROFILE{profile_key(Style::KIND, "open"), perf::Phase::Setup};
                if constexpr (requires { Style::retry_native_open(slot.state, m_policy.style); }) {
                    if (open_override) record(CURRENT_HANDLE)->native_open_fallback = m_policy.style;
                }
                accepted = Style::open(slot.state, INITIAL, resources, effects);
                if constexpr (requires { Style::strict_open_request(slot.state); })
                    strict_open = open_override && Style::strict_open_request(slot.state);
                if constexpr (requires { Style::uses_window_lifecycle(slot.state); }) {
                    // Profile setup selects the event; Observe owns every action.
                    if (accepted && Style::uses_window_lifecycle(slot.state) &&
                        (effects.drive_body || effects.release_body || effects.snap_to_goal ||
                            effects.settle_native_open_alpha)) {
                        accepted = false;
                    }
                }
                if constexpr (requires { Style::uses_window_lifecycle(slot.state); }) {
                    if (accepted) {
                        auto *entry = record(CURRENT_HANDLE);
                        entry->window_lifecycle = Style::uses_window_lifecycle(slot.state);
                        if (entry->window_lifecycle) entry->captured_scale = observation.scale;
                    }
                }
                if constexpr (requires { Style::mapped_blur_safe(slot.state); }) {
                    if (accepted) record(CURRENT_HANDLE)->allows_mapped_blur = Style::mapped_blur_safe(slot.state);
                }
            });
            if ((!accepted && acquired) || (accepted && !apply(window, observation, effects))) {
                if (const auto *entry = record(CURRENT_HANDLE);
                    entry != nullptr && entry->life == Life::Mapped) {
                    interrupt_mapped(CURRENT_HANDLE);
                }
                if (!still_borrowed()) return;
                if (const auto *entry = record(CURRENT_HANDLE);
                    entry != nullptr && entry->life != Life::Mapped) return;
                if (window.native_open_retry) return;
                if (strict_open && !(window.native_open_goal && independent_motion(*window.native_open_goal))) return;
            } else if (accepted) {
                if (auto *entry = record(CURRENT_HANDLE)) entry->continuation_event_seed = INITIAL.seed;
                if (exclusive_open) {
                    window.exclusive_open_goal = observation.goal_body;
                }
                window.opening_edge = effects.opening_edge;
                sample = m_port.observe(window.window);
                if (!sample) return;
                return;
            }
        }
        if (!window.handle && motion_style) {
            if (window.rejected_motion || !eligible_motion ||
                !mapped_allowed(*motion_style, nullptr, active_motion)) {
                return;  // A selected but unavailable event presents natively.
            }
            if (const auto handle = acquire(window, observation, next_seed(), *motion_style)) {
                bool accepted = false;
                visit(*handle, [&]<class Style>(auto &slot, auto &resources) {
                    const auto MOTION = *active_motion;
                    const perf::CpuScope PROFILE{profile_key(Style::KIND,
                        MOTION == MotionKind::Move ? "move" : "resize"), perf::Phase::Setup};
                    if constexpr (requires { Style::begin_motion(slot.state, Place{}, resources, MOTION); }) {
                        const auto place = detail::place(observation, m_port.neighbourhood(window.window), m_seed);
                        accepted = Style::begin_motion(slot.state, place, resources, MOTION);
                        if (accepted) {
                            auto *entry = record(*handle);
                            entry->continuation_event_seed = place.seed;
                            entry->mapped_motion = MOTION;
                            if constexpr (requires { Style::uses_window_lifecycle(slot.state); }) {
                                entry->window_lifecycle = Style::uses_window_lifecycle(slot.state);
                                if (entry->window_lifecycle) entry->captured_scale = observation.scale;
                            }
                            if constexpr (requires { Style::mapped_blur_safe(slot.state); }) {
                                entry->allows_mapped_blur = Style::mapped_blur_safe(slot.state);
                            }
                        }
                    }
                });
                if (!accepted) {
                    window.rejected_motion = active_motion;
                    end(*handle, End::Interrupted);
                }
            }
        } else if (!window.handle && !(m_policy.open_style && open_interpolation) &&
            base_moves() && mapped_allowed(m_policy.style, nullptr)) {
            // An overridden Open's interpolation is not base-style motion, even after
            // the Open instance ended early (e.g. an instance-only package fault).
            acquire(window, observation, next_seed(), m_policy.style);
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::present_mapped(
        Tracked &window, Record &entry, const Observation &observation) {
        const auto ID = window.id;
        const auto INCARNATION = window.incarnation;
        const auto CURRENT_HANDLE = entry.handle;
        const auto WINDOW = window.window;
        const auto current_window = [&]() -> Tracked * {
            auto *current = tracked(ID);
            return current != nullptr && current->incarnation == INCARNATION &&
                           current->handle == CURRENT_HANDLE ? current : nullptr;
        };
        // Effects may change body and capture; presentation and the next baseline use the reread.
        auto after = entry.window_lifecycle ? std::optional<Observation>{observation}
                                            : m_port.observe(WINDOW);
        auto *current = current_window();
        auto *recorded = record(CURRENT_HANDLE);
        if (current == nullptr || recorded == nullptr || recorded->life != Life::Mapped) return;
        if (after) current->previous = *after;
        const auto &presented = after ? *after : observation;
        const Vec2 OFFSET{presented.workspace_offset.x + presented.floating_offset.x,
            presented.workspace_offset.y + presented.floating_offset.y};
        const auto CAPTURE = detail::translated(presented.capture, OFFSET);
        if (presented.workspace_visible) {
            current->tail_capture = CAPTURE;
            current->tail_capture_valid = true;
        }
        recorded->footprint = detail::translated(recorded->current.bounds, {CAPTURE.x, CAPTURE.y});
        const auto FOOTPRINT = recorded->footprint;
        if (is_usable(FOOTPRINT)) detail::damage_box(m_port, FOOTPRINT, recorded->window_lifecycle);
        current = current_window();
        recorded = record(CURRENT_HANDLE);
        if (current == nullptr || recorded == nullptr || recorded->life != Life::Mapped) return;
        if (!recorded->current.running) {
            if (recorded->mapped_motion && recorded->current.interrupted) {
                current->rejected_motion = recorded->mapped_motion;
            }
            end(CURRENT_HANDLE, recorded->current.interrupted ? End::Interrupted : End::Completed);
            return;
        }
        if (recorded->current.native_presentation) {
            detach_transformer(WINDOW, CURRENT_HANDLE);
        } else {
            m_port.ensure_transformer(WINDOW, CURRENT_HANDLE);
        }
        recorded = record(CURRENT_HANDLE);
        if (current_window() == nullptr || recorded == nullptr || recorded->life != Life::Mapped) return;
        if (!recorded->window_lifecycle) m_port.damage_window(WINDOW);
        recorded = record(CURRENT_HANDLE);
        if (current_window() == nullptr || recorded == nullptr || recorded->life != Life::Mapped) return;
        for (const auto MONITOR : m_port.monitors_overlapping(FOOTPRINT)) {
            m_port.schedule(MONITOR);
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::frame_mapped(
        Tracked &window, const FrameStamp &stamp) {
        const auto WINDOW_ID = window.id;
        const auto INCARNATION = window.incarnation;
        const auto *BORROW = &window;
        const auto still_borrowed = [&] {
            const auto *current = tracked(WINDOW_ID);
            return current == BORROW && current != nullptr && current->incarnation == INCARNATION;
        };
        auto observation = sample_window(window, stamp);
        if (!observation || !still_borrowed()) {
            return;
        }
        if (window.handle) {
            auto *active = record(*window.handle);
            if (active && active->window_lifecycle) {
                const bool dynamic_geometry = supports_output_geometry_changes(active->handle);
                const bool geometry_changed = observation->monitor != active->monitor ||
                    observation->scale != active->captured_scale;
                if (active->mapped_failed || (!dynamic_geometry && geometry_changed) ||
                    !public_mapped_source_allowed(window, *observation) ||
                    (dynamic_geometry && !detail::current_output_matches(m_port, *observation)) ||
                    (!active->allows_mapped_blur && m_port.mapped_blur_required(window.window))) {
#ifdef HYPRIMATE_DIAGNOSTICS
                    if (observation->no_screen_share && smoke_evidence::enabled())
                        std::fprintf(stderr, "[hyprimate] smoke-evidence denied window=%llu handle=%u:%u reason=protected\n",
                            static_cast<unsigned long long>(window.id), active->handle.index, active->handle.generation);
#endif
                    if (observation->no_screen_share || !m_port.session_unlocked()) {
                        if constexpr (requires { m_port.revoke_continuation(active->handle); })
                            m_port.revoke_continuation(active->handle);
                    }
                    if (active->mapped_motion) window.rejected_motion = active->mapped_motion;
                    interrupt_mapped(active->handle);
                    if (still_borrowed()) window.previous = m_port.observe(window.window);
                    return;
                }
                if (geometry_changed) {
                    const auto handle = active->handle;
                    const auto old_monitor = active->monitor;
                    const auto old_footprint = active->footprint;
                    const Step rebound_step{.body = observation->body, .capture = observation->capture,
                        .goal_body = observation->goal_body,
                        .rest_capture = detail::rest_capture(*observation, observation->goal_body),
                        .screen = observation->screen, .work_area = observation->work_area,
                        .monitor = observation->monitor, .workspace = observation->workspace,
                        .window = window.id, .scale = observation->scale, .model_frame = stamp.frame};
                    bool rebound = false;
                    visit(handle, [&]<class Style>(auto &slot, auto &) {
                        if constexpr (requires { Style::rebind_window_lifecycle(slot.state, rebound_step); })
                            rebound = Style::rebind_window_lifecycle(slot.state, rebound_step);
                    });
                    if (!still_borrowed()) return;
                    active = record(handle);
                    if (!active || active->life != Life::Mapped || window.handle != handle) return;
                    if (!rebound) {
                        end(handle, End::Interrupted);
                        if (still_borrowed()) {
                            window.previous = *observation;
                            window.previous_sample = stamp.now;
                            window.workspace_movement = m_policy.workspace_movement && !observation->pinned;
                        }
                        return;
                    }
                    active->monitor = observation->monitor;
                    active->workspace = observation->workspace;
                    active->captured_scale = observation->scale;
                    active->publication_frame = 0;
                    active->source_device = {};
                    active->current.publish_projected_work = false;
                    if (old_monitor != observation->monitor) {
                        active->stepped = false;
                        active->stall_count = 0;
                    }
                    m_port.release_mapped_image(handle);
                    if (is_usable(old_footprint)) detail::damage_box(m_port, old_footprint, true);
                    m_port.schedule(old_monitor);
                    m_port.schedule(observation->monitor);
                    m_port.recheck_scanout(old_monitor);
                    m_port.recheck_scanout(observation->monitor);
                    if (!still_borrowed() || !record(handle)) return;
                }
            }
        }
        const bool WORKSPACE_BYPASS =
            !m_policy.during_workspace_switch && m_port.workspace_switch(stamp.monitor);
        std::optional<Observation> bypass_sample;
        if (WORKSPACE_BYPASS && window.driven && window.handle) {
            const auto *entry = record(*window.handle);
            if (entry && entry->window_lifecycle) bypass_sample = observation;
        }
        if (WORKSPACE_BYPASS && window.driven) {
            release_drive(window);
            if (!still_borrowed()) return;
            if (window.handle) {
                const auto *entry = record(*window.handle);
                if (entry != nullptr && entry->life != Life::Mapped) return;
            }
            observation = m_port.observe(window.window);
            if (!still_borrowed()) return;
            if (!observation) {
                if (window.handle) {
                    const auto *entry = record(*window.handle);
                    if (entry && entry->window_lifecycle) end(entry->handle, End::Interrupted);
                }
                return;
            }
            if (!bypass_sample) window.previous = *observation;
        }
        std::optional<Motion> motion;
        const bool WORKSPACE_MOVEMENT = m_policy.workspace_movement && !observation->pinned;
        if (window.previous) {
            bool SWEEP = ([&] {
                if constexpr (requires { Styles::SWEEPS_LARGE_MOVES; }) {
                    return Styles::SWEEPS_LARGE_MOVES && m_policy.style == Styles::KIND &&
                           m_policy.movement;
                }
                return false;
            }() || ...);
            if constexpr (requires { m_port.continuation_host(); }) {
                if (m_policy.movement && m_port.continuation_host()) {
                    const auto &sample = bypass_sample ? *bypass_sample : *observation;
                    const auto kind = sample.resize_held ? MotionKind::Resize : sample.held ? MotionKind::Move :
                        (sample.body.w != window.previous->body.w || sample.body.h != window.previous->body.h) ?
                            MotionKind::Resize : MotionKind::Move;
                    const auto style = kind == MotionKind::Move ? m_policy.move_style.value_or(m_policy.style) :
                        m_policy.resize_style.value_or(m_policy.style);
                    selected(style, [&]<class Style>(auto &resources) {
                        if constexpr (requires { Style::requests_large_sweep(resources, kind); })
                            SWEEP |= Style::requests_large_sweep(resources, kind);
                    });
                }
            }
            motion = observe_motion(*window.previous,
                bypass_sample ? *bypass_sample : *observation,
                window.workspace_movement,
                WORKSPACE_MOVEMENT,
                SWEEP);
            if (motion && window.previous_sample != Clock::time_point{}) {
                motion->sample_seconds =
                    std::chrono::duration<double>(stamp.now - window.previous_sample).count();
            }
        }
        const auto &CLASSIFIED = bypass_sample ? *bypass_sample : *observation;
        auto ACTIVE_MOTION = motion_kind(window, CLASSIFIED, motion);
        // Classified before begin_mapped clears the opening goals for this sample.
        const bool OPEN_INTERPOLATION = !ACTIVE_MOTION && motion && !CLASSIFIED.held && !CLASSIFIED.resize_held &&
            open_interpolation(window, CLASSIFIED, *motion);
        std::optional<config::Style> motion_style_override;
        if (ACTIVE_MOTION == MotionKind::Resize && !m_policy.resize_style && motion && motion->translated) {
            bool translated_resize = false;
            selected(m_policy.style, [&]<class Style>(auto &) {
                if constexpr (requires { Style::MAP_TRANSLATED_RESIZE_TO_MOVE; })
                    translated_resize = Style::MAP_TRANSLATED_RESIZE_TO_MOVE;
            });
            if (translated_resize) {
                ACTIVE_MOTION = MotionKind::Move;
                motion_style_override = m_policy.style;
            }
        }
        if (ACTIVE_MOTION == MotionKind::Resize && !m_policy.resize_style && window.handle) {
            const auto *entry = record(*window.handle);
            if (entry && entry->window_lifecycle && entry->mapped_motion == MotionKind::Move) {
                bool retain = false;
                visit(entry->handle, [&]<class Style>(auto &slot, auto &resources) {
                    if constexpr (requires { Style::retain_move_during_resize(slot.state, resources); }) {
                        retain = Style::retain_move_during_resize(slot.state, resources);
                    }
                });
                if (retain) ACTIVE_MOTION = MotionKind::Move;
            }
        }
        window.previous_sample = stamp.now;
        window.workspace_movement = WORKSPACE_MOVEMENT;
        begin_mapped(window, observation, motion, ACTIVE_MOTION, motion_style_override, OPEN_INTERPOLATION);
        if (!observation || !still_borrowed()) {
            return;
        }
        auto *entry = window.handle ? record(*window.handle) : nullptr;
        const auto PREVIOUS_BODY = entry && entry->mapped_motion && window.previous
            ? std::optional{detail::presented_body(*window.previous)} : std::nullopt;
        if (!entry || !entry->window_lifecycle) window.previous = *observation;
        if (!entry || entry->life != Life::Mapped) return;
        const auto CURRENT_HANDLE = entry->handle;
        const auto owner_output_allowed = [&](const Observation &observed) {
            const auto output = m_port.monitor_facts(observed.monitor);
            return output && output->monitor == observed.monitor && output->scale == observed.scale &&
                detail::same_box(output->screen, observed.screen);
        };
        if (entry->window_lifecycle &&
            (entry->mapped_failed || observation->monitor != entry->monitor ||
                observation->scale != entry->captured_scale ||
                !owner_output_allowed(*observation) ||
                !public_mapped_source_allowed(window, *observation) ||
                (!entry->allows_mapped_blur && m_port.mapped_blur_required(window.window)))) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (observation->no_screen_share && smoke_evidence::enabled())
                std::fprintf(stderr, "[hyprimate] smoke-evidence denied window=%llu handle=%u:%u reason=protected\n",
                    static_cast<unsigned long long>(window.id), CURRENT_HANDLE.index, CURRENT_HANDLE.generation);
#endif
            if (observation->no_screen_share || !m_port.session_unlocked()) {
                if constexpr (requires { m_port.revoke_continuation(CURRENT_HANDLE); })
                    m_port.revoke_continuation(CURRENT_HANDLE);
            }
            end(CURRENT_HANDLE, End::Interrupted);
            return;
        }
        const auto ELAPSED = detail::step_clock(entry->stepped, entry->last_step,
            entry->last_frame, entry->stall_count, entry->stalls, stamp);
        if (!ELAPSED) {
            end(CURRENT_HANDLE, End::Interrupted);
            return;
        }
        // Hyprland's warp replaces the native goal with the last presented box.
        // Keep the layout target until the compositor supplies a different goal.
        const auto &GOAL = window.driven && detail::same_box(observation->goal_body, window.last_warp)
                               ? window.goal
                               : observation->goal_body;
        Step STEP{.elapsed = *ELAPSED,
            .stalled = *ELAPSED > STALL_SECONDS,
            .body = observation->body,
            .capture = observation->capture,
            .goal_body = GOAL,
            .rest_capture = detail::rest_capture(*observation, GOAL),
            .screen = observation->screen,
            .work_area = observation->work_area,
            .motion = motion,
            .movement_enabled = m_policy.movement,
            .open_enabled = m_policy.opening,
            .held = observation->held,
            .workspace_visible = observation->workspace_visible,
            .workspace_moving = observation->workspace_moving,
            .monitor = observation->monitor,
            .workspace = observation->workspace,
            .pinned = observation->pinned,
            .window = window.id,
            .resize_held = observation->resize_held,
            .scale = observation->scale,
            .fullscreen = observation->fullscreen,
            .workspace_bypass = WORKSPACE_BYPASS,
            .model_frame = stamp.frame,
            .event_seed = entry->continuation_event_seed,
            .presentation_offset = {observation->workspace_offset.x + observation->floating_offset.x,
                observation->workspace_offset.y + observation->floating_offset.y}};
        if (entry->mapped_motion) {
            const auto CURRENT_BODY = detail::presented_body(*observation);
            const bool ACTIVE = entry->mapped_motion == ACTIVE_MOTION;
            const auto INTERVAL = motion ? motion->sample_seconds : 0;
            STEP.motion_geometry = MotionGeometry{CURRENT_BODY, PREVIOUS_BODY.value_or(CURRENT_BODY),
                INTERVAL > 0 && INTERVAL <= STALL_SECONDS ? INTERVAL : 0, ACTIVE};
        }
        ContinuationAdvance continuation{};
        if constexpr (requires { m_port.continuation_host(); }) {
            continuation = {m_port.continuation_host(), CURRENT_HANDLE, stamp};
            STEP.continuation = &continuation;
        }
        Effects effects;
        const bool HAD_TAIL = entry->current.tail;
        if (is_usable(entry->footprint)) {
            detail::damage_box(m_port, entry->footprint, entry->window_lifecycle);
        }
        const bool LIFECYCLE = entry->window_lifecycle;
        const auto capture_allowed = [&](const Box &capture, double scale) {
            bool allowed = false;
            visit(CURRENT_HANDLE, [&]<class Style>(auto &, auto &) {
                if constexpr (requires { Style::accepts_mapped_capture(capture, scale); }) {
                    allowed = Style::accepts_mapped_capture(capture, scale);
                }
            });
            return allowed && detail::raster_safe(capture, scale);
        };
        const auto retire = [&](const Box &attempted) {
            if (entry->mapped_motion) window.rejected_motion = entry->mapped_motion;
            if (detail::raster_safe(attempted, STEP.scale)) detail::damage_box(m_port, attempted, true);
            interrupt_mapped(CURRENT_HANDLE);
            if (!still_borrowed()) return;
            if (const auto restored = m_port.observe(window.window)) {
                const auto capture = detail::mapped_capture(*restored);
                if (detail::raster_safe(capture, restored->scale)) detail::damage_box(m_port, capture, true);
                window.previous = *restored;
            }
        };
        if (LIFECYCLE &&
            (!detail::finite_box(STEP.body) || !detail::finite_box(STEP.goal_body) ||
                !detail::finite_box(STEP.rest_capture) || !detail::finite_box(STEP.screen) ||
                !detail::finite_box(STEP.work_area) ||
                !detail::raster_safe(detail::mapped_capture(*observation), STEP.scale) ||
                !capture_allowed(STEP.capture, STEP.scale))) {
            retire(detail::mapped_capture(*observation));
            return;
        }
        bool SETTLE_OPEN_ALPHA = false;
        if (!WORKSPACE_BYPASS && !entry->mapped_motion && observation->animating_in &&
            !entry->open_alpha_settled) {
            visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                if constexpr (requires { Style::settles_open_alpha(slot.state, resources); }) {
                    SETTLE_OPEN_ALPHA = Style::settles_open_alpha(slot.state, resources);
                }
            });
        }
        entry = record(CURRENT_HANDLE);
        auto *before_advance = tracked(WINDOW_ID);
        if (entry == nullptr || before_advance == nullptr ||
            before_advance->incarnation != INCARNATION || before_advance->handle != CURRENT_HANDLE ||
            entry->life != Life::Mapped) return;
        Frame next;
        {
            InFlightDraw flight{*this, CURRENT_HANDLE};
            visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                if constexpr (requires {
                                  Style::needs_visible_outputs(resources);
                                  m_port.visible_outputs(Vec2{});
                              }) {
                    if (STEP.movement_enabled && Style::needs_visible_outputs(resources)) {
                        const Vec2 OFFSET{
                            observation->workspace_offset.x + observation->floating_offset.x,
                            observation->workspace_offset.y + observation->floating_offset.y};
                        STEP.visible_output_owner = detail::translated(STEP.screen, {-OFFSET.x, -OFFSET.y});
                        STEP.visible_outputs = m_port.visible_outputs(OFFSET);
                    }
                }
                const perf::CpuScope PROFILE{profile_key(Style::KIND), perf::Phase::Update};
                if (perf::enabled()) {
                    perf::resource_sample(profile_key(Style::KIND), sizeof(slot.state), 0);
                }
                next = Style::advance(slot.state, STEP, resources, effects);
            });
        }
        entry = record(CURRENT_HANDLE);
        auto *current_window = tracked(WINDOW_ID);
        if (entry == nullptr || current_window == nullptr ||
            current_window->incarnation != INCARNATION || current_window->handle != CURRENT_HANDLE ||
            entry->life != Life::Mapped) {
            return;
        }
        if (next.interrupted && !entry->window_lifecycle && entry->native_open_fallback) {
            interrupt_mapped(CURRENT_HANDLE);
            return;
        }
        entry->current = next;
        if (!still_borrowed()) return;
        // Observe and Project are independent phases. Preserve an explicit
        // observation request when a later projection replaces the Frame.
        const bool OBSERVATION_REQUESTED = entry->current.publish_continuation_observation;
        const bool OBSERVATION_NATIVE_INTERVAL = entry->current.native_presentation;
#ifdef HYPRIMATE_DIAGNOSTICS
        if (LIFECYCLE && smoke_evidence::enabled() &&
            (WORKSPACE_BYPASS || OBSERVATION_NATIVE_INTERVAL)) {
            std::fprintf(stderr, "[hyprimate] smoke-evidence bypass window=%llu handle=%u:%u frame=%llu\n",
                static_cast<unsigned long long>(window.id), CURRENT_HANDLE.index, CURRENT_HANDLE.generation,
                static_cast<unsigned long long>(stamp.frame));
        }
#endif
        if (HAD_TAIL && !entry->current.tail) {
            m_port.release_mapped_image(CURRENT_HANDLE);
        }
        if (LIFECYCLE) {
            const Box BEFORE = detail::mapped_capture(*observation);
            if ((!entry->current.running || entry->current.native_presentation) && window.driven &&
                !effects.drive_body) {
                effects.release_body = true;
            }
            Box predicted = observation->capture;
            if (effects.drive_body) {
                predicted.x += effects.drive_body->x - observation->body.x;
                predicted.y += effects.drive_body->y - observation->body.y;
                predicted.w += effects.drive_body->w - observation->body.w;
                predicted.h += effects.drive_body->h - observation->body.h;
            } else if (effects.release_body && window.driven) {
                predicted = STEP.rest_capture;
            }
            const auto ATTEMPTED = detail::translated(predicted,
                {observation->workspace_offset.x + observation->floating_offset.x,
                    observation->workspace_offset.y + observation->floating_offset.y});
            const bool INVALID_ACTION = effects.snap_to_goal || effects.settle_native_open_alpha ||
                (effects.release_body && effects.drive_body) ||
                (effects.drive_body && (entry->mapped_motion ||
                    !entry->current.running || (entry->current.native_presentation && !WORKSPACE_BYPASS) ||
                    !detail::mapped_drive_allowed(detail::translated(*effects.drive_body,
                        {observation->workspace_offset.x + observation->floating_offset.x,
                            observation->workspace_offset.y + observation->floating_offset.y}), STEP)));
            if (entry->current.interrupted || INVALID_ACTION ||
                !detail::raster_safe(ATTEMPTED, STEP.scale) || !capture_allowed(predicted, STEP.scale)) {
                retire({});
                return;
            }
            // A bypass still advances the guest, but never grants placement.
            if (WORKSPACE_BYPASS) effects.drive_body.reset();
            const auto APPLY_WINDOW = window.id;
            const auto APPLY_TRACKED_REVISION = m_tracked_revision;
            const auto APPLY_CONFIGURE_REVISION = m_configure_revision;
            const auto APPLY_CONTINUATION_REVISION = m_continuation_revision;
            const auto APPLY_TICKET = callback_ticket();
            const bool APPLIED = apply(window, *observation, effects);
            if (!APPLY_TICKET.valid() || m_tracked_revision != APPLY_TRACKED_REVISION ||
                m_configure_revision != APPLY_CONFIGURE_REVISION ||
                m_continuation_revision != APPLY_CONTINUATION_REVISION ||
                !tracked(APPLY_WINDOW) || record(CURRENT_HANDLE) != entry) return;
            if (!APPLIED) {
                retire({});
                return;
            }
            auto actual = m_port.observe(window.window);
            if (!actual || actual->window != window.id || actual->monitor != entry->monitor ||
                actual->scale != entry->captured_scale || !actual->mapped || actual->hidden ||
                actual->fullscreen || !owner_output_allowed(*actual) ||
                !public_mapped_source_allowed(window, *actual) ||
                (!entry->allows_mapped_blur && m_port.mapped_blur_required(window.window)) ||
                !detail::finite_box(actual->body) || !detail::finite_box(actual->goal_body) ||
                !detail::finite_box(actual->screen) || !detail::finite_box(actual->work_area) ||
                !detail::raster_safe(detail::mapped_capture(*actual), actual->scale) ||
                !capture_allowed(actual->capture, actual->scale)) {
                retire(ATTEMPTED);
                return;
            }
            detail::damage_box(m_port, BEFORE, true);
            detail::damage_box(m_port, ATTEMPTED, true);
            detail::damage_box(m_port, detail::mapped_capture(*actual), true);
            bool PROJECTED = false;
            if (entry->current.running && !entry->current.native_presentation && !WORKSPACE_BYPASS) {
                Step projected = STEP;
                projected.elapsed = 0;
                projected.body = actual->body;
                projected.capture = actual->capture;
                projected.goal_body = window.driven && detail::same_box(actual->goal_body, window.last_warp)
                    ? window.goal : actual->goal_body;
                projected.rest_capture = detail::rest_capture(*actual, projected.goal_body);
                projected.screen = actual->screen;
                projected.work_area = actual->work_area;
                projected.monitor = actual->monitor;
                projected.workspace = actual->workspace;
                projected.workspace_visible = actual->workspace_visible;
                projected.workspace_moving = actual->workspace_moving;
                projected.pinned = actual->pinned;
                projected.scale = actual->scale;
                projected.fullscreen = actual->fullscreen;
                projected.presentation_offset = {actual->workspace_offset.x + actual->floating_offset.x,
                    actual->workspace_offset.y + actual->floating_offset.y};
                if (projected.motion_geometry) {
                    projected.motion_geometry->current = detail::presented_body(*actual);
                }
                bool projected_ok = false;
                bool completed = false;
                visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                    if constexpr (requires { Style::project_mapped(slot.state, projected, resources); }) {
                        entry->current = Style::project_mapped(slot.state, projected, resources);
                        projected_ok = entry->current.running && !entry->current.interrupted;
                        completed = !entry->current.running && !entry->current.interrupted;
                    }
                });
                if (completed && !OBSERVATION_REQUESTED) {
                    present_mapped(window, *entry, *actual);
                    return;
                }
                if (!completed) {
                if (entry->current.owner_pending &&
                    (!m_policy.close_available || !entry->current.publish_projected_work)) {
                    // Without the close snapshot hook an early Close could
                    // reveal an already-owned transparent Open as a flat fadeout.
                    retire(ATTEMPTED);
                    return;
                }
                const auto bounds = entry->current.bounds;
                // Admit a canvas near the actual capture even if native bypass is disabled.
                Box domain = bounds;
                if (detail::finite_box(bounds)) {
                    const double left = std::min(bounds.x, 0.0);
                    const double top = std::min(bounds.y, 0.0);
                    const double right = std::max(bounds.x + bounds.w, actual->capture.w);
                    const double bottom = std::max(bounds.y + bounds.h, actual->capture.h);
                    domain = {left, top, right - left, bottom - top};
                }
                // AnimationTransformer expands by one device pixel per side before rounding.
                const double pad = 2.0 / actual->scale;
                const Box canvas{domain.x - pad, domain.y - pad,
                    domain.w + 2 * pad, domain.h + 2 * pad};
                const auto origin = detail::mapped_capture(*actual);
                const auto placed = detail::translated(canvas, {origin.x, origin.y});
                if (!projected_ok || !detail::finite_box(projected.rest_capture) ||
                    !detail::raster_safe(placed, actual->scale) || !capture_allowed(canvas, actual->scale)) {
                    retire(ATTEMPTED);
                    return;
                }
                if (entry->current.publish_projected_work) {
                    bool authorized = false;
                    visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &resources) {
                        if constexpr (requires { Style::authorize_projected_mapped(slot.state, resources,
                                                  detail::source_device(*actual), projected); })
                            authorized = Style::authorize_projected_mapped(slot.state, resources,
                                detail::source_device(*actual), projected);
                        else if constexpr (requires { Style::authorize_projected_mapped(slot.state, resources,
                                                  detail::source_device(*actual)); })
                            authorized = Style::authorize_projected_mapped(slot.state, resources,
                                detail::source_device(*actual));
                        else if constexpr (requires { Style::authorize_projected_mapped(slot.state, resources); })
                            authorized = Style::authorize_projected_mapped(slot.state, resources);
                    });
                    if (!authorized) {
                        retire(ATTEMPTED);
                        return;
                    }
                }
                if (entry->current.owner_pending) entry->open_pending_owned = true;
                PROJECTED = !entry->current.native_presentation;
                }
            } else if (WORKSPACE_BYPASS && entry->current.running) {
                entry->current.native_presentation = true;
            }
            const auto approve_observation = [&](const Observation &approved) {
                if (!APPLY_TICKET.valid() || m_configure_revision != APPLY_CONFIGURE_REVISION ||
                    m_continuation_revision != APPLY_CONTINUATION_REVISION) return false;
                auto *owner = tracked(APPLY_WINDOW);
                auto *current = record(CURRENT_HANDLE);
                if (!owner || current != entry || owner->handle != CURRENT_HANDLE) return false;
                bool observe_requested = OBSERVATION_REQUESTED || current->current.publish_continuation_observation;
                const bool owner_requested = current->current.running &&
                    (current->current.publish_projected_work || current->current.publish_continuation_owner) &&
                    !current->current.native_presentation;
                if ((!observe_requested && !owner_requested) ||
                    WORKSPACE_BYPASS || (!current->current.running && !OBSERVATION_REQUESTED) || current->current.interrupted ||
                    (current->current.native_presentation && !OBSERVATION_NATIVE_INTERVAL) ||
                    !m_port.session_unlocked() || !public_mapped_source_allowed(*owner, approved)) return true;
                if (STEP.workspace_moving || approved.workspace_moving) return true;
                const auto bounds_union = [](const Box &a, const Box &b) {
                    const double x = std::min(a.x, b.x), y = std::min(a.y, b.y);
                    return Box{x, y, std::max(a.x + a.w, b.x + b.w) - x,
                        std::max(a.y + a.h, b.y + b.h) - y};
                };
                Box footprint;
                if (current->mapped_motion) {
                    const bool valid_motion = STEP.motion && !STEP.motion->workspace_shifted &&
                        (STEP.motion->translated || STEP.motion->resized) &&
                        detail::finite_box(STEP.motion->from_capture) && detail::finite_box(STEP.motion->capture);
                    if (!valid_motion) {
                        observe_requested = false;
                        if (!owner_requested || !detail::finite_box(STEP.capture)) return true;
                        footprint = STEP.capture;
                    } else {
                        footprint = bounds_union(STEP.motion->from_capture, STEP.motion->capture);
                    }
                    if (STEP.open_enabled && approved.animating_in) {
                        if (!detail::finite_box(STEP.capture) || !detail::finite_box(STEP.rest_capture)) return true;
                        footprint = bounds_union(footprint, bounds_union(STEP.capture, STEP.rest_capture));
                    }
                } else {
                    // Observation ingress describes pre-Project geometry and must
                    // match the settled capture. Owner-draw ingress describes the
                    // actual Project followed by its separate native draw receipt.
                    if (SETTLE_OPEN_ALPHA && !detail::same_box(STEP.rest_capture, approved.capture))
                        observe_requested = false;
                    if (observe_requested) {
                        if (!detail::finite_box(STEP.capture) || !detail::finite_box(STEP.rest_capture)) return true;
                        footprint = bounds_union(STEP.capture, STEP.rest_capture);
                    } else if (owner_requested) {
                        footprint = approved.capture;
                    } else {
                        return true;
                    }
                }
                const Vec2 offset{approved.workspace_offset.x + approved.floating_offset.x,
                    approved.workspace_offset.y + approved.floating_offset.y};
                footprint = detail::translated(footprint, offset);
                if (!detail::finite_box(footprint)) return true;
                const bool has_motion = current->mapped_motion && STEP.motion &&
                    !STEP.motion->workspace_shifted && (STEP.motion->translated || STEP.motion->resized) &&
                    detail::finite_box(STEP.motion->from_capture) && detail::finite_box(STEP.motion->capture);
                const ContinuationObservationGeometry geometry{
                    .footprint = footprint, .presentation_offset = offset,
                    .body = detail::translated(observe_requested ? STEP.body : approved.body, offset),
                    .capture = detail::translated(observe_requested ? STEP.capture : approved.capture, offset),
                    .from_capture = has_motion ? detail::translated(STEP.motion->from_capture, offset) : Box{},
                    .event_seed = current->continuation_event_seed,
                    .has_motion = has_motion, .observation_requested = observe_requested,
                    .owner_requested = owner_requested, .completed = !current->current.running};
                if (!detail::finite_box(geometry.body) ||
                    !detail::finite_box(geometry.capture) || (has_motion && !detail::finite_box(geometry.from_capture))) return true;
                if constexpr (requires {
                                  m_port.approve_continuation_observation(CURRENT_HANDLE, approved, stamp, geometry);
                              }) {
                    const auto WINDOW_ID = APPLY_WINDOW;
                    const auto TRACKED_REVISION = m_tracked_revision;
                    const auto CONFIGURE_REVISION = m_configure_revision;
                    const auto TICKET = callback_ticket();
                    m_port.approve_continuation_observation(CURRENT_HANDLE, approved, stamp, geometry);
                    if (!TICKET.valid() || m_tracked_revision != TRACKED_REVISION ||
                        m_configure_revision != CONFIGURE_REVISION ||
                        m_continuation_revision != APPLY_CONTINUATION_REVISION) return false;
                    auto *fresh_window = tracked(WINDOW_ID);
                    auto *fresh_entry = record(CURRENT_HANDLE);
                    if (!fresh_window || fresh_entry != entry || fresh_window->handle != CURRENT_HANDLE ||
                        fresh_entry->last_frame != stamp.frame || fresh_entry->mapped_failed) return false;
                    const auto fresh = m_port.observe(fresh_window->window);
                    return fresh && detail::same_observation(*fresh, approved) &&
                        m_port.session_unlocked() && owner_output_allowed(*fresh) &&
                        public_mapped_source_allowed(*fresh_window, *fresh) &&
                        (m_policy.during_workspace_switch || !m_port.workspace_switch(fresh->monitor));
                }
                return true;
            };
            const auto stage_approved = [&] {
                bool ok = true;
                if (PROJECTED && entry->current.publish_projected_work) {
                    visit(CURRENT_HANDLE, [&]<class Style>(auto &slot, auto &) {
                        if constexpr (requires { Style::stage_approved_mapped(slot.state, STEP); })
                            ok = Style::stage_approved_mapped(slot.state, STEP);
                    });
                }
                return ok;
            };
            if (SETTLE_OPEN_ALPHA && PROJECTED) {
                const auto WINDOW_ID = window.id;
                const auto EXPECTED = *actual;
                entry->open_alpha_settled = true;
                m_port.settle_open_alpha(window.window);
                if (!APPLY_TICKET.valid() || m_configure_revision != APPLY_CONFIGURE_REVISION ||
                    m_continuation_revision != APPLY_CONTINUATION_REVISION) return;
                auto *fresh_window = tracked(WINDOW_ID);
                auto *fresh_entry = record(CURRENT_HANDLE);
                if (!fresh_window || fresh_entry != entry || fresh_window->handle != CURRENT_HANDLE) return;
                const auto fresh = m_port.observe(fresh_window->window);
                if (!fresh || !detail::same_observation(*fresh, EXPECTED) ||
                    (!m_policy.during_workspace_switch && m_port.workspace_switch(fresh->monitor)) ||
                    fresh_entry->last_frame != stamp.frame || fresh_entry->mapped_failed ||
                    fresh->monitor != fresh_entry->monitor || fresh->scale != fresh_entry->captured_scale ||
                    !owner_output_allowed(*fresh) || !public_mapped_source_allowed(*fresh_window, *fresh) ||
                    (!fresh_entry->allows_mapped_blur &&
                        m_port.mapped_blur_required(fresh_window->window))) {
                    end(CURRENT_HANDLE, End::Interrupted);
                    return;
                }
                if (!approve_observation(*fresh)) return;
                if (!stage_approved()) { retire(ATTEMPTED); return; }
                present_mapped(*fresh_window, *fresh_entry, *fresh);
                return;
            }
            if (!approve_observation(*actual)) return;
            if (!stage_approved()) { retire(ATTEMPTED); return; }
            present_mapped(window, *entry, *actual);
            return;
        }
        entry = record(CURRENT_HANDLE);
        current_window = tracked(WINDOW_ID);
        if (entry == nullptr || current_window == nullptr ||
            current_window->incarnation != INCARNATION || current_window->handle != CURRENT_HANDLE ||
            entry->life != Life::Mapped) {
            return;
        }
        if (!apply(*current_window, *observation, effects)) {
            if (const auto *remaining = record(CURRENT_HANDLE);
                remaining != nullptr && remaining->life == Life::Mapped) {
                end(CURRENT_HANDLE, End::Interrupted);
            }
            return;
        }
        entry = record(CURRENT_HANDLE);
        current_window = tracked(WINDOW_ID);
        if (entry == nullptr || current_window == nullptr ||
            current_window->incarnation != INCARNATION || current_window->handle != CURRENT_HANDLE ||
            entry->life != Life::Mapped) {
            return;
        }
        present_mapped(*current_window, *entry, *observation);
    }
}  // namespace hyprimate::animation