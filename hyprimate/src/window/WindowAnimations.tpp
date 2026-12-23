#pragma once

#include <algorithm>
#include <utility>

#include "WindowTracker.hpp"
#include "Profiling.hpp"
#include "perf/Diagnostics.hpp"
#include "WindowAnimationClock.hpp"
#include "WindowAnimationGeometry.hpp"
#include "perf/SmokeEvidence.hpp"

namespace hyprimate::animation {
    namespace detail {
        inline bool same_box(const Box &lhs, const Box &rhs) {
            return lhs.x == rhs.x && lhs.y == rhs.y && lhs.w == rhs.w && lhs.h == rhs.h;
        }
        inline Box translated(Box box, Vec2 offset) {
            box.x += offset.x;
            box.y += offset.y;
            return box;
        }

        template <class Port>
        bool current_output_matches(Port &port, const Observation &observation) {
            const auto facts = port.monitor_facts(observation.monitor);
            return facts && facts->monitor == observation.monitor && facts->scale == observation.scale &&
                same_box(facts->screen, observation.screen);
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        inline bool liquid_timing_trace_enabled() {
            static const bool enabled = std::getenv("HYPRIMATE_LIQUID_TIMING_TRACE") != nullptr;
            return enabled;
        }
#endif
    }  // namespace detail

    template <class Port, class... Styles>
    template <class Function>
    bool CWindowAnimations<Port, StyleList<Styles...>>::visit(Handle handle, Function &&function) {
        bool found = false;
        (
            [&] {
                if (handle.style != Styles::KIND) {
                    return;
                }
                auto &resources = m_resources.template get<Styles>();
                auto *slot = resources.animations.get({handle.index, handle.generation});
                if (slot != nullptr) {
                    std::forward<Function>(function).template operator()<Styles>(*slot, resources);
                    found = true;
                }
            }(),
            ...);
        return found;
    }

    template <class Port, class... Styles>
    template <class Function>
    bool CWindowAnimations<Port, StyleList<Styles...>>::visit(
        Handle handle, Function &&function) const {
        bool found = false;
        (
            [&] {
                if (handle.style != Styles::KIND) {
                    return;
                }
                const auto &resources = m_resources.template get<Styles>();
                const auto *slot = resources.animations.get({handle.index, handle.generation});
                if (slot != nullptr) {
                    std::forward<Function>(function).template operator()<Styles>(*slot, resources);
                    found = true;
                }
            }(),
            ...);
        return found;
    }
    template <class Port, class... Styles>
    template <class Function>
    bool CWindowAnimations<Port, StyleList<Styles...>>::selected(config::Style kind, Function &&function) {
        bool found = false;
        (
            [&] {
                if (kind == Styles::KIND) {
                    std::forward<Function>(function).template operator()<Styles>(
                        m_resources.template get<Styles>());
                    found = true;
                }
            }(),
            ...);
        return found;
    }

    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::supports_output_geometry_changes(Handle handle) const {
        bool result = false;
        visit(handle, [&]<class Style>(const auto &, const auto &) {
            if constexpr (requires { Style::SUPPORTS_OUTPUT_GEOMETRY_CHANGES; })
                result = Style::SUPPORTS_OUTPUT_GEOMETRY_CHANGES;
        });
        return result;
    }
    template <class Port, class... Styles>
    auto CWindowAnimations<Port, StyleList<Styles...>>::tracked(WindowId window_id) -> Tracked * {
        const auto ITER = std::find_if(m_tracked.begin(),
            m_tracked.end(),
            [window_id](const auto &item) { return item.id == window_id; });
        return ITER == m_tracked.end() ? nullptr : &*ITER;
    }
    template <class Port, class... Styles>
    auto CWindowAnimations<Port, StyleList<Styles...>>::tracked(WindowId window_id) const
        -> const Tracked * {
        const auto ITER = std::find_if(m_tracked.begin(),
            m_tracked.end(),
            [window_id](const auto &item) { return item.id == window_id; });
        return ITER == m_tracked.end() ? nullptr : &*ITER;
    }
    template <class Port, class... Styles>
    auto CWindowAnimations<Port, StyleList<Styles...>>::record(Handle handle) -> Record * {
        const auto ITER = std::find_if(m_entries.begin(),
            m_entries.end(),
            [handle](const auto &item) { return item.handle == handle && !item.ending; });
        return ITER == m_entries.end() ? nullptr : &*ITER;
    }
    template <class Port, class... Styles>
    auto CWindowAnimations<Port, StyleList<Styles...>>::record(Handle handle) const
        -> const Record * {
        const auto ITER = std::find_if(m_entries.begin(),
            m_entries.end(),
            [handle](const auto &item) { return item.handle == handle && !item.ending; });
        return ITER == m_entries.end() ? nullptr : &*ITER;
    }
    template <class Port, class... Styles>
    template <class Function>
    void CWindowAnimations<Port, StyleList<Styles...>>::for_each_entry_reverse(Function &&function) {
        std::size_t index = m_entries.size();
        while (index != 0) {
            const auto SERIAL = m_entries[index - 1].serial;
            if (!m_entries[index - 1].ending) function(m_entries[index - 1]);
            if (index <= m_entries.size() && m_entries[index - 1].serial == SERIAL) {
                --index;
            } else {
                index = static_cast<std::size_t>(std::lower_bound(m_entries.begin(), m_entries.end(),
                    SERIAL, [](const auto &entry, std::uint64_t serial) {
                        return entry.serial < serial;
                    }) - m_entries.begin());
            }
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::track(Port::WindowRef window) {
        const auto WINDOW_ID = m_port.identity(window);
        if (WINDOW_ID == 0 || tracked(WINDOW_ID) != nullptr) {
            return;
        }
        m_tracked.push_back(Tracked{.window = std::move(window),
            .id = WINDOW_ID,
            .incarnation = ++m_next_incarnation,
            .previous = std::nullopt,
            .handle = std::nullopt,
            .opening_edge = std::nullopt});
        ++m_tracked_revision;
    }
    template <class Port, class... Styles>
    std::optional<Handle> CWindowAnimations<Port, StyleList<Styles...>>::acquire(
        Tracked &tracked_window, const Observation &observation, std::uint64_t seed, config::Style kind) {
        std::optional<Handle> result;
        selected(kind, [&]<class Style>(auto &resources) {
            const perf::CpuScope PROFILE{profile_key(Style::KIND), perf::Phase::Setup};
            const auto POOL_HANDLE = resources.animations.emplace(
                std::in_place, [&] { return Style::start(resources, seed); });
            const Handle ENTRY_HANDLE{Style::KIND, POOL_HANDLE.index, POOL_HANDLE.generation};
            try {
                m_port.acquire_visuals(ENTRY_HANDLE);
                m_views.reserve(m_entries.size() + 1);
                m_tombstones.reserve(m_tombstones.size() + m_entries.size() + 1);
                constexpr bool TRACKS_PUBLICATION = requires(typename Style::State &state) {
                    Style::invalidate_mapped_publication(state, resources);
                };
                constexpr bool PUBLIC_MAPPED_ONLY = [] {
                    if constexpr (requires { Style::PUBLIC_MAPPED_ONLY; }) {
                        return Style::PUBLIC_MAPPED_ONLY;
                    }
                    return false;
                }();
                constexpr bool ALLOWS_MAPPED_BLUR = [] {
                    if constexpr (requires { Style::DRAWS_MAPPED_UNDER_BLUR; }) {
                        return Style::DRAWS_MAPPED_UNDER_BLUR;
                    }
                    return true;
                }();
                constexpr bool PRESERVE_ON_RELOAD = [] {
                    if constexpr (requires { Style::PRESERVE_ON_RELOAD; }) {
                        return Style::PRESERVE_ON_RELOAD;
                    }
                    return false;
                }();
                m_entries.push_back(Record{.origin = tracked_window.id,
                    .serial = ++m_next_record,
                    .monitor = observation.monitor,
                    .workspace = observation.workspace,
                    .last_step = {},
                    .pending_since = {},
                    .continuation_event_seed = seed,
                    .handle = ENTRY_HANDLE,
                    .tracks_mapped_publication = TRACKS_PUBLICATION,
                    .public_mapped_only = PUBLIC_MAPPED_ONLY,
                    .allows_mapped_blur = ALLOWS_MAPPED_BLUR,
                    .preserve_on_reload = PRESERVE_ON_RELOAD});
            } catch (...) {
                m_port.release_visuals(ENTRY_HANDLE);
                auto *slot = resources.animations.get(POOL_HANDLE);
                Style::end(slot->state, resources, End::Interrupted);
                resources.animations.erase(POOL_HANDLE);
                throw;
            }
            tracked_window.handle = ENTRY_HANDLE;
            tracked_window.interrupted_drawn_open.reset();
            result = ENTRY_HANDLE;
        });
        return result;
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::end(Handle handle, End why) {
        auto *entry = record(handle);
        if (entry == nullptr) {
            return;
        }
        if (entry->life == Life::Mapped && m_warps != nullptr) {
            // Native animation callbacks share a manager across windows. Defer all
            // physical retirement, not only the window whose position is being written.
            entry->ending = true;
            entry->warp_end = why;
            return;
        }
        // Hide the handle before calling out; callbacks may end it again.
        const auto ITEM = *entry;
        entry->ending = true;
        const auto ORIGIN = ITEM.origin;
        const auto MONITOR = ITEM.monitor;
        const auto FADEOUT = ITEM.fadeout;
        const auto OWNERSHIP = ITEM.ownership;
        const auto LIFE = ITEM.life;
        const bool PUBLIC_OWNED = ITEM.public_close_only && LIFE == Life::DyingOwned;
        const perf::OutsideOutputScope RETIRE{MONITOR, "retire"};
        if (why == End::Interrupted) {
            if constexpr (requires { m_port.interrupt_continuation(handle); })
                m_port.interrupt_continuation(handle);
        }
#ifdef HYPRIMATE_DIAGNOSTICS
        if (smoke_evidence::enabled() && ITEM.window_lifecycle) {
            std::fprintf(stderr, "[hyprimate] smoke-evidence end window=%llu handle=%u:%u monitor=%llu fadeout=%llu life=%u ownership=%u why=%u\n",
                static_cast<unsigned long long>(ORIGIN), handle.index, handle.generation,
                static_cast<unsigned long long>(MONITOR), static_cast<unsigned long long>(FADEOUT),
                static_cast<unsigned>(LIFE), static_cast<unsigned>(OWNERSHIP), static_cast<unsigned>(why));
        }
#endif
        const bool BLANK_OPEN = ITEM.blank_pending_close;
        if (is_usable(ITEM.footprint)) {
            detail::damage_box(m_port, ITEM.footprint, ITEM.window_lifecycle);
        }
        if (is_usable(ITEM.native_blur_footprint)) {
            detail::damage_box(m_port, ITEM.native_blur_footprint, ITEM.window_lifecycle);
        }
        if (PUBLIC_OWNED && (why == End::Interrupted || !is_usable(ITEM.footprint))) {
            const auto &screen = ITEM.close_place.screen;
            const auto &source = ITEM.source_device;
            const auto SCALE = ITEM.captured_scale;
            const Box NATIVE{screen.x + source.x / SCALE,
                screen.y + source.y / SCALE,
                source.w / SCALE,
                source.h / SCALE};
            if (is_usable(NATIVE)) {
                detail::damage_box(m_port, NATIVE, ITEM.window_lifecycle);
            }
        }
        if (auto *window = tracked(ORIGIN); window != nullptr && window->handle == handle) {
            if constexpr (requires { m_port.supports_drawn_worker_close(); }) {
                if (LIFE == Life::Mapped && m_port.supports_drawn_worker_close()) {
                    visit(handle, [&]<class Style>(auto &slot, auto &) {
                        if constexpr (requires { Style::uses_drawn_open_close(slot.state); }) {
                            if (Style::uses_drawn_open_close(slot.state))
                                window->interrupted_drawn_open = why == End::Interrupted
                                    ? std::optional{handle.style} : std::nullopt;
                        }
                    });
                }
            }
            const auto WINDOW = window->window;
            const auto INCARNATION = window->incarnation;
            window->handle.reset();
            window->exclusive_open_goal.reset();
            release_drive(*window);
            // A nested callback may have installed a new generation.
            window = tracked(ORIGIN);
            if (window == nullptr || (window->incarnation == INCARNATION && !window->handle)) {
                detach_transformer(WINDOW, handle);
            }
        }
        InFlightDraw *deferred = nullptr;
        for (auto *flight = m_draws; flight != nullptr; flight = flight->previous) {
            if (flight->handle == handle) {
                deferred = flight;
            }
        }
        if (deferred != nullptr) {
            deferred->deferred = why;
        } else {
            visit(handle, [&]<class Style>(auto &slot, auto &resources) {
                Style::end(slot.state, resources, why);
                resources.animations.erase({handle.index, handle.generation});
            });
        }
        if (LIFE == Life::DyingOwned && why == End::Completed && FADEOUT != 0 &&
            OWNERSHIP == CloseStart::Owned) {
            auto facts = m_port.fadeout_facts(FADEOUT);
            if (facts && facts->alive &&
                (!PUBLIC_OWNED || (!facts->no_screen_share && m_port.session_unlocked()))) {
                m_tombstones.push_back({FADEOUT, BLANK_OPEN});
            } else {
                m_port.suppress_native(FADEOUT, false);
            }
        } else if (FADEOUT != 0 && OWNERSHIP == CloseStart::Owned) {
            m_port.suppress_native(FADEOUT, false);
        }
        if (deferred == nullptr) {
            m_port.release_visuals(handle);
        }
        m_port.recheck_scanout(MONITOR);
        std::erase_if(m_entries, [handle](const auto &item) { return item.handle == handle; });
#ifdef HYPRIMATE_DIAGNOSTICS
        if (detail::liquid_timing_trace_enabled()) {
            const auto MONOTONIC_NS = std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now().time_since_epoch()).count();
            std::fprintf(stderr,
                "liquid-bench-end style=%u monitor=%llu handle=%u:%u phase=%s monotonic_ns=%lld\n",
                static_cast<unsigned>(handle.style), static_cast<unsigned long long>(MONITOR), handle.index,
                handle.generation, LIFE == Life::Mapped ? "mapped" : "close",
                static_cast<long long>(MONOTONIC_NS));
        }
#endif
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::finish_draw(InFlightDraw &flight) {
        m_draws = flight.previous;
        if (!flight.deferred) {
            return;
        }
        visit(flight.handle, [&]<class Style>(auto &slot, auto &resources) {
            Style::end(slot.state, resources, *flight.deferred);
            resources.animations.erase({flight.handle.index, flight.handle.generation});
        });
        m_port.release_visuals(flight.handle);
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::configure(const Policy &requested) {
        Policy policy = requested;
        if (policy.movement && !policy.move_style) {
            // Selected styles may opt their default Move event into this policy.
            (
                [&] {
                    if constexpr (requires { Styles::DEFAULT_MAPPED_MOVE; }) {
                        if (policy.style == Styles::KIND && Styles::DEFAULT_MAPPED_MOVE)
                            policy.move_style = policy.style;
                    }
                }(),
                ...);
        }
        const auto REVISION = ++m_configure_revision;
        // Port calls can synchronously configure again and mutate the frame list.
        // Capture the affected Bubble outputs before making any such calls.
        std::vector<MonitorId> bubble_outputs;
        if (!policy.enabled || policy.inert ||
            !(policy.opening || policy.movement || policy.closing)) {
            (
                [&] {
                    if constexpr (Styles::KIND == config::Style::Bubble &&
                                  requires(const Styles::Resources &resources, MonitorId monitor) {
                                      Styles::Screen::needs_frame(resources, monitor);
                                  }) {
                        const auto &resources = m_resources.template get<Styles>();
                        for (const auto &[monitor, frame] : m_screen_frames) {
                            (void)frame;
                            if (Styles::Screen::needs_frame(resources, monitor)) {
                                bubble_outputs.push_back(monitor);
                            }
                        }
                    }
                }(),
                ...);
        }
        const bool SELECTION_CHANGED = m_policy.style != policy.style;
        const bool STOP_CAPTURE = !policy.enabled || policy.inert || !policy.close_available;
        const bool STOP_CLOSES = STOP_CAPTURE || !policy.closing;
        // End callbacks may remove entries or admit new ones. Only the original
        // selected handles belong to this cleanup, regardless of vector changes.
        std::vector<Handle> ending;
        for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it) {
            const auto &item = *it;
            if ((item.life == Life::Mapped &&
                    ((SELECTION_CHANGED && !item.preserve_on_reload) ||
                        !policy.enabled || policy.inert ||
                        (item.mapped_motion && !policy.movement) ||
                        (item.preserve_on_reload && !item.mapped_motion && !policy.opening))) ||
                (item.life != Life::Mapped && (item.blank_pending_close ? STOP_CAPTURE : STOP_CLOSES))) {
                ending.push_back(item.handle);
            }
        }
        m_policy = policy;
        for (const auto ENDING_HANDLE : ending) {
#ifdef HYPRIMATE_DIAGNOSTICS
            if (const auto *entry = record(ENDING_HANDLE);
                smoke_evidence::lifecycle_enabled() && entry && entry->window_lifecycle && entry->life != Life::Mapped)
                std::fprintf(stderr, "[hyprimate] smoke-lifecycle terminal branch=policy-reconfigure window=%llu handle=%u:%u monitor=%llu fadeout=%llu frame=0\n",
                    static_cast<unsigned long long>(entry->origin), ENDING_HANDLE.index, ENDING_HANDLE.generation,
                    static_cast<unsigned long long>(entry->monitor), static_cast<unsigned long long>(entry->fadeout));
#endif
            end(ENDING_HANDLE, End::Interrupted);
        }
        if (m_configure_revision != REVISION) return;
        if (STOP_CLOSES) {
            for (std::size_t index = m_tombstones.size(); index > 0; --index) {
                const auto tombstone = m_tombstones[index - 1];
                // This native image was never presented after a transparent Open.
                // A Close policy change must not reveal it partway through its fade.
                if (tombstone.blank_open) continue;
                m_tombstones.erase(m_tombstones.begin() + (index - 1));
                m_port.suppress_native(tombstone.fadeout, false);
                if (m_configure_revision != REVISION) return;
            }
        }
        (
            [&] {
                if (m_configure_revision != REVISION) return;
                if constexpr (requires(Styles::Resources &resources, const ScreenFacts &facts) {
                                  Styles::Screen::tick(resources, facts);
                              }) {
                    const bool RETAINED =
                        std::any_of(m_entries.begin(), m_entries.end(), [](const auto &entry) {
                            return entry.handle.style == Styles::KIND && entry.life != Life::Mapped;
                        });
                    auto &resources = m_resources.template get<Styles>();
                    const bool SCREEN_ACTIVE = std::any_of(
                        m_screen_frames.begin(), m_screen_frames.end(), [&](const auto &item) {
                            return Styles::Screen::needs_frame(resources, item.first);
                        });
                    ScreenFacts facts{};
                    facts.enabled = policy.enabled && !policy.inert &&
                                    (policy.opening || policy.movement || policy.closing) &&
                                    (policy.style == Styles::KIND || RETAINED || SCREEN_ACTIVE);
                    if constexpr (Styles::KIND == config::Style::Bubble) {
                        if (!facts.enabled) {
                            for (const auto MONITOR : bubble_outputs) {
                                const auto monitor_facts = m_port.monitor_facts(MONITOR);
                                if (m_configure_revision != REVISION) return;
                                if (monitor_facts) {
                                    m_port.damage(monitor_facts->screen);
                                    if (m_configure_revision != REVISION) return;
                                }
                                m_port.schedule(MONITOR);
                                if (m_configure_revision != REVISION) return;
                            }
                        }
                    }
                    const perf::CpuScope PROFILE{profile_key(Styles::KIND), perf::Phase::Update};
                    Styles::Screen::tick(resources, facts);
                    if constexpr (Styles::KIND == config::Style::Bubble) {
                        if (!facts.enabled) {
                            for (const auto MONITOR : bubble_outputs) {
                                // Scanout is recalculated from current state even if a
                                // callback reconfigures; every cleared output still needs it.
                                m_port.recheck_scanout(MONITOR);
                            }
                        }
                    }
                }
            }(),
            ...);
    }
    template <class Port, class... Styles>
    template <class Style>
    void CWindowAnimations<Port, StyleList<Styles...>>::update_settings(
        const Style::Settings &settings) {
        const perf::CpuScope PROFILE{profile_key(Style::KIND), perf::Phase::Setup};
        m_resources.template get<Style>().update(settings, Style::prepare_settings);
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::unmap(WindowId window_id) {
        auto *window = tracked(window_id);
        if (window == nullptr) {
            return;
        }
        if (window->handle) {
            const auto *entry = record(*window->handle);
            if (entry != nullptr && entry->life == Life::Mapped) {
                end(entry->handle, End::Interrupted);
            }
        }
        window = tracked(window_id);
        if (m_warps != nullptr && window != nullptr && window->handle &&
            record(*window->handle) == nullptr) window->expired = true;
        if (window == nullptr || window->handle) {
            return;
        }
        m_port.forget_window_reference(window_id);
        if (std::erase_if(m_tracked, [window_id](const auto &item) { return item.id == window_id; }))
            ++m_tracked_revision;
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::destroyed(WindowId window_id) {
        unmap(window_id);
    }

    template <class Port, class... Styles>
    template <class Style>
    void CWindowAnimations<Port, StyleList<Styles...>>::tick_screen(
        ScreenFacts &facts, MonitorId monitor) {
        if constexpr (requires(Style::Resources &resources, const ScreenFacts &screen) {
                          Style::Screen::tick(resources, screen);
                      }) {
            const bool RETAINED =
                std::any_of(m_entries.begin(), m_entries.end(), [](const auto &entry) {
                    return entry.handle.style == Style::KIND && entry.life != Life::Mapped;
                });
            auto &resources = m_resources.template get<Style>();
            const bool NEEDED_BEFORE = Style::Screen::needs_frame(resources, monitor);
            facts.enabled = m_policy.enabled && !m_policy.inert &&
                            (m_policy.opening || m_policy.movement || m_policy.closing) &&
                            (m_policy.style == Style::KIND || RETAINED || NEEDED_BEFORE);
            const perf::CpuScope PROFILE{profile_key(Style::KIND), perf::Phase::Update};
            Style::Screen::tick(resources, facts);
            const bool NEEDED_AFTER = Style::Screen::needs_frame(resources, monitor);
            if (NEEDED_BEFORE || NEEDED_AFTER) {
                m_port.damage(facts.screen);
            }
            if (NEEDED_BEFORE != NEEDED_AFTER) {
                m_port.recheck_scanout(monitor);
            }
            if (NEEDED_AFTER) {
                m_port.schedule(monitor);
            }
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::tick_screens(const FrameStamp &stamp) {
        const auto CLOCK = std::find_if(m_screen_frames.begin(),
            m_screen_frames.end(),
            [&](const auto &item) { return item.first == stamp.monitor; });
        if (CLOCK != m_screen_frames.end() && CLOCK->second == stamp.frame) {
            return;
        }
        if (CLOCK == m_screen_frames.end()) {
            m_screen_frames.emplace_back(stamp.monitor, stamp.frame);
        } else {
            CLOCK->second = stamp.frame;
        }
        if (auto facts = m_port.monitor_facts(stamp.monitor)) {
            facts->now = stamp.now;
            facts->frame = stamp.frame;
            (tick_screen<Styles>(*facts, stamp.monitor), ...);
        }
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::usable_observation(
        Tracked &window, const std::optional<Observation> &observation) {
        window.expired = !observation && !m_port.window_alive(window.window);
        if (!observation && !window.expired) {
            if (window.handle) {
                if (auto *entry = record(*window.handle);
                    entry != nullptr && entry->life == Life::Mapped) {
                    entry->stepped = false;
                    entry->stall_count = 0;
                }
            }
            window.previous.reset();
            return false;
        }
        bool hidden_tail = false;
        if (observation && observation->hidden && !observation->workspace_visible &&
            m_policy.workspace_movement && !observation->pinned && window.handle) {
            const auto *entry = record(*window.handle);
            hidden_tail = entry != nullptr && entry->life == Life::Mapped && entry->current.tail;
        }
        if (!observation || !observation->mapped || observation->fullscreen ||
            (observation->hidden && !hidden_tail) || !is_usable(observation->body) ||
            !is_usable(observation->capture)) {
            const auto ID = window.id;
            const auto INCARNATION = window.incarnation;
            if (window.handle) {
                const auto *entry = record(*window.handle);
                if (entry != nullptr && entry->life == Life::Mapped) {
                    end(entry->handle, End::Interrupted);
                }
            }
            if (auto *current = tracked(ID);
                current != nullptr && current->incarnation == INCARNATION) {
                current->native_open_retry.reset();
                current->previous.reset();
            }
            return false;
        }
        return true;
    }
    template <class Port, class... Styles>
    std::optional<Observation> CWindowAnimations<Port, StyleList<Styles...>>::sample_window(
        Tracked &window, const FrameStamp &stamp) {
        const auto ID = window.id;
        const auto INCARNATION = window.incarnation;
        const auto WINDOW = window.window;
        const auto *BORROW = &window;
        const auto still_borrowed = [&] {
            const auto *current = tracked(ID);
            return current == BORROW && current != nullptr && current->incarnation == INCARNATION;
        };
        auto observation = m_port.observe(window.window);
        if (!still_borrowed()) return std::nullopt;
        auto *entry = window.handle ? record(*window.handle) : nullptr;
        if (entry && entry->life == Life::Mapped && entry->window_lifecycle) {
            if (!observation) {
                if (entry->monitor == stamp.monitor) {
                    if (entry->mapped_motion) window.rejected_motion = entry->mapped_motion;
                    end(entry->handle, End::Interrupted);
                    if (still_borrowed()) (void)usable_observation(window, observation);
                }
                return std::nullopt;
            }
            if (observation->monitor != stamp.monitor) {
                if (entry->monitor == stamp.monitor) {
                    if (supports_output_geometry_changes(entry->handle)) {
                        const auto handle = entry->handle;
                        const auto footprint = entry->footprint;
                        const auto old_monitor = entry->monitor;
                        if (public_mapped_source_allowed(window, *observation) &&
                            detail::current_output_matches(m_port, *observation)) {
                            if (is_usable(footprint)) detail::damage_box(m_port, footprint, true);
                            m_port.schedule(old_monitor);
                            m_port.schedule(observation->monitor);
                            m_port.recheck_scanout(old_monitor);
                            m_port.recheck_scanout(observation->monitor);
                        } else {
                            end(handle, End::Interrupted);
                        }
                    } else if (entry->current.publish_projected_work) {
                        fail_mapped_lifecycle(entry->handle, entry->monitor);
                    }
                }
                return std::nullopt;
            }
        }
        if (!still_borrowed() || !usable_observation(window, observation) || !observation ||
            !still_borrowed()) return std::nullopt;
        if (observation->monitor != stamp.monitor) return std::nullopt;
        if (entry) {
            if (entry->life != Life::Mapped) return std::nullopt;
            if (entry->monitor != stamp.monitor && !entry->window_lifecycle) {
                entry->monitor = stamp.monitor;
                entry->stepped = false;
                entry->stall_count = 0;
                window.previous = *observation;
            }
            if (entry->monitor == stamp.monitor && entry->stepped && entry->last_frame == stamp.frame)
                return std::nullopt;
        }
        return observation;
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::public_mapped_source_allowed(
        const Tracked &window, const Observation &observation) const {
        return observation.window == window.id && observation.mapped && !observation.hidden &&
               observation.workspace_visible && !observation.no_screen_share &&
               m_port.tail_source_allowed(window.window, window.id, true);
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::open_interpolation(
        const Tracked &window, const Observation &observation, const Motion &motion) const {
        // Native open interpolation is not a move/resize request. A grab,
        // workspace shift, or retarget can still take over in this very sample.
        const Box *open_goal = window.exclusive_open_goal ? &*window.exclusive_open_goal :
            window.native_open_goal && (observation.animating_in || window.opening_seen)
                ? &*window.native_open_goal : nullptr;
        return open_goal && !motion.workspace_shifted &&
            detail::same_box(observation.goal_body, *open_goal) &&
            (observation.layout_animated || (window.previous && window.previous->layout_animated));
    }
    template <class Port, class... Styles>
    std::optional<MotionKind> CWindowAnimations<Port, StyleList<Styles...>>::motion_kind(
        const Tracked &window, const Observation &observation, const std::optional<Motion> &motion) const {
        if (!m_policy.enabled || m_policy.inert || !m_policy.movement) return std::nullopt;
        if (observation.resize_held) return MotionKind::Resize;
        if (observation.held) return MotionKind::Move;
        if (!motion || open_interpolation(window, observation, *motion)) return std::nullopt;
        if (motion->resized) return MotionKind::Resize;
        if (motion->translated) return MotionKind::Move;
        return std::nullopt;
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::frame(const FrameStamp &stamp) {
        // A render callback reached from a native geometry update must not
        // drive another window while the native animation manager is in use.
        if (m_warps != nullptr) return;
        tick_screens(stamp);
        // Visit only the generations present at entry. A callback may erase or
        // append windows, but must not skip an unrelated original generation.
        const auto LIMIT = m_next_incarnation;
        std::size_t index = 0;
        while (index < m_tracked.size() && m_tracked[index].incarnation <= LIMIT) {
            const auto SERIAL = m_tracked[index].incarnation;
            frame_mapped(m_tracked[index], stamp);
            if (index < m_tracked.size() && m_tracked[index].incarnation == SERIAL) {
                ++index;
            } else {
                index = static_cast<std::size_t>(std::upper_bound(m_tracked.begin(), m_tracked.end(),
                    SERIAL, [](std::uint64_t serial, const auto &window) {
                        return serial < window.incarnation;
                    }) - m_tracked.begin());
            }
        }
        for_each_entry_reverse([&](Record &entry) { frame_dying(entry, stamp); });
        for (;;) {
            const auto expired = std::find_if(m_tracked.begin(), m_tracked.end(),
                [](const auto &window) { return window.expired && !window.handle; });
            if (expired == m_tracked.end()) break;
            const auto ID = expired->id;
            m_tracked.erase(expired);
            ++m_tracked_revision;
            m_port.forget_window_reference(ID);
        }
    }

    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::active(Handle handle) const {
        return record(handle) != nullptr &&
               visit(handle, []<class Style>(const auto &, const auto &) {});
    }
    template <class Port, class... Styles>
    std::optional<Frame> CWindowAnimations<Port, StyleList<Styles...>>::view(Handle handle) const {
        const auto *entry = record(handle);
        if (entry == nullptr || !active(handle)) {
            return std::nullopt;
        }
        return entry->current;
    }
    template <class Port, class... Styles>
    std::optional<Frame> CWindowAnimations<Port, StyleList<Styles...>>::mapped_view(Handle handle) const {
        const auto *entry = record(handle);
        return entry != nullptr && entry->life == Life::Mapped ? view(handle) : std::nullopt;
    }
    template <class Port, class... Styles>
    bool CWindowAnimations<Port, StyleList<Styles...>>::needs_frame(MonitorId monitor) const {
        if (std::any_of(m_entries.begin(), m_entries.end(), [monitor](const auto &entry) {
                return entry.monitor == monitor && entry.life != Life::PendingCapture;
            })) {
            return true;
        }
        bool needed = false;
        (
            [&] {
                if constexpr (requires(const Styles::Resources &resources) {
                                  Styles::Screen::needs_frame(resources, monitor);
                              }) {
                    needed = needed || Styles::Screen::needs_frame(
                                           m_resources.template get<Styles>(), monitor);
                }
            }(),
            ...);
        return needed;
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::monitor_changed(MonitorId monitor) {
        ++m_continuation_revision;
        if (needs_frame(monitor)) {
            if (const auto facts = m_port.monitor_facts(monitor)) {
                m_port.damage(facts->screen);
            }
            m_port.schedule(monitor);
        }
        for_each_entry_reverse([&](const Record &entry) {
            if (entry.monitor == monitor && entry.life != Life::Mapped) {
#ifdef HYPRIMATE_DIAGNOSTICS
                if (smoke_evidence::lifecycle_enabled() && entry.window_lifecycle)
                    std::fprintf(stderr, "[hyprimate] smoke-lifecycle terminal branch=monitor-changed window=%llu handle=%u:%u monitor=%llu fadeout=%llu frame=0\n",
                        static_cast<unsigned long long>(entry.origin), entry.handle.index, entry.handle.generation,
                        static_cast<unsigned long long>(entry.monitor), static_cast<unsigned long long>(entry.fadeout));
#endif
                end(entry.handle, End::Interrupted);
            }
        });
        (
            [&] {
                if constexpr (requires(Styles::Resources &resources) {
                                  Styles::Screen::clear(resources, std::optional<MonitorId>{});
                              }) {
                    Styles::Screen::clear(
                        m_resources.template get<Styles>(), std::optional<MonitorId>{monitor});
                }
            }(),
            ...);
        std::erase_if(
            m_screen_frames, [monitor](const auto &item) { return item.first == monitor; });
        m_port.recheck_scanout(monitor);
    }

    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::monitor_removed(MonitorId monitor) {
        monitor_changed(monitor);
        for_each_entry_reverse([&](const Record &entry) {
            if (entry.life != Life::Mapped || entry.monitor != monitor ||
                !supports_output_geometry_changes(entry.handle)) return;
            const auto handle = entry.handle;
            const auto id = entry.origin;
            const auto footprint = entry.footprint;
            const auto *window = tracked(id);
            if (!window) { end(handle, End::Interrupted); return; }
            const auto incarnation = window->incarnation;
            const auto observation = m_port.observe(window->window);
            window = tracked(id);
            if (!window || window->incarnation != incarnation || window->handle != handle || !record(handle))
                return;
            if (observation && observation->monitor != monitor &&
                public_mapped_source_allowed(*window, *observation) &&
                detail::current_output_matches(m_port, *observation)) {
                if (is_usable(footprint)) detail::damage_box(m_port, footprint, true);
                m_port.schedule(monitor);
                m_port.schedule(observation->monitor);
                m_port.recheck_scanout(monitor);
                m_port.recheck_scanout(observation->monitor);
            } else {
                end(handle, End::Interrupted);
            }
        });
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::detach_transformers() {
        const auto LIMIT = m_next_incarnation;
        std::size_t index = 0;
        while (index < m_tracked.size() && m_tracked[index].incarnation <= LIMIT) {
            const auto SERIAL = m_tracked[index].incarnation;
            if (m_tracked[index].handle) {
                const auto WINDOW = m_tracked[index].window;
                detach_transformer(WINDOW, *m_tracked[index].handle);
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
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::end_all() {
        reset(false);
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::reset(bool preserve_pinned) {
        ++m_continuation_revision;
        std::vector<MonitorId> bubble_outputs;
        if (preserve_pinned) {
            (
                [&] {
                    if constexpr (Styles::KIND == config::Style::Bubble &&
                                  requires(const Styles::Resources &resources, MonitorId monitor) {
                                      Styles::Screen::needs_frame(resources, monitor);
                                  }) {
                        const auto &resources = m_resources.template get<Styles>();
                        for (const auto &[monitor, frame] : m_screen_frames) {
                            (void)frame;
                            if (Styles::Screen::needs_frame(resources, monitor)) {
                                bubble_outputs.push_back(monitor);
                            }
                        }
                    }
                }(),
                ...);
        }
        const bool HAS_PINNED = preserve_pinned &&
            std::ranges::any_of(m_entries, [](const auto &entry) { return entry.preserve_on_reload; });
        if (!HAS_PINNED) {
            m_callbacks.invalidate();
        }
        for (const auto &[monitor, frame] : m_screen_frames) {
            if (!needs_frame(monitor)) {
                continue;
            }
            if (const auto facts = m_port.monitor_facts(monitor)) {
                m_port.damage(facts->screen);
            }
            m_port.schedule(monitor);
        }
        for_each_entry_reverse([&](const Record &entry) {
            if (!preserve_pinned || !entry.preserve_on_reload) {
#ifdef HYPRIMATE_DIAGNOSTICS
                if (smoke_evidence::lifecycle_enabled() && entry.window_lifecycle && entry.life != Life::Mapped)
                    std::fprintf(stderr, "[hyprimate] smoke-lifecycle terminal branch=stop-cleanup window=%llu handle=%u:%u monitor=%llu fadeout=%llu frame=0\n",
                        static_cast<unsigned long long>(entry.origin), entry.handle.index, entry.handle.generation,
                        static_cast<unsigned long long>(entry.monitor), static_cast<unsigned long long>(entry.fadeout));
#endif
                end(entry.handle, End::Interrupted);
            }
        });
        // Completed owned closes still hide the native fade. A config reload
        // cannot resurrect one; only native completion or an explicit stop can.
        if (!preserve_pinned) {
            for (const auto &tombstone : m_tombstones) {
                m_port.suppress_native(tombstone.fadeout, false);
            }
            m_tombstones.clear();
        }
        (
            [&] {
                if constexpr (requires(Styles::Resources &resources) {
                                  Styles::Screen::clear(resources, std::optional<MonitorId>{});
                              }) {
                    Styles::Screen::clear(m_resources.template get<Styles>(), std::nullopt);
                }
            }(),
            ...);
        m_screen_frames.clear();
        for (const auto MONITOR : bubble_outputs) {
            m_port.recheck_scanout(MONITOR);
        }
    }
    template <class Port, class... Styles>
    void CWindowAnimations<Port, StyleList<Styles...>>::reload() {
        reset(true);
        for (auto &window : m_tracked) {
            if (window.handle) {
                continue;
            }
            window.previous = m_port.observe(window.window);
            window.previous_sample = {};
            window.opening_seen = window.previous && window.previous->animating_in;
            window.native_open_goal = window.opening_seen ? std::optional{window.previous->goal_body} : std::nullopt;
            window.rejected_motion.reset();
            window.workspace_movement =
                m_policy.workspace_movement && window.previous && !window.previous->pinned;
        }
    }
}  // namespace hyprimate::animation
