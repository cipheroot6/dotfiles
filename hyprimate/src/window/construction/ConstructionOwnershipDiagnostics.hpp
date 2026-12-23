#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>

#include "perf/SmokeEvidence.hpp"

namespace hyprimate::construction::ownership_diagnostics {
    inline std::atomic<std::uint64_t> next_owner{1};
    inline std::atomic<std::uint64_t> native_shared_owners{0};
    inline std::atomic<std::uint64_t> package_animation_owners{0};

    inline bool enabled() noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        return smoke_evidence::enabled();
#else
        return false;
#endif
    }

    inline std::uint64_t new_owner() noexcept {
        return next_owner.fetch_add(1, std::memory_order_relaxed);
    }

    inline std::atomic<std::uint64_t> &counter(const char *backend) noexcept {
        return backend[0] == 'n' ? native_shared_owners : package_animation_owners;
    }

    inline void emit(const char *backend, const char *scope, const char *event,
        std::uint64_t seed, std::uint64_t owner, std::uint64_t live, std::uint64_t resource_count) noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!enabled()) return;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        std::fprintf(stderr, backend[0] == 'p'
                ? "[hyprimate] package-window ownership backend=%s scope=%s event=%s seed=%llu owner=%llu live_owners=%llu resource_count=%llu mono_ns=%llu\n"
                : "[hyprimate] construction ownership backend=%s scope=%s event=%s seed=%llu owner=%llu live_owners=%llu resource_count=%llu mono_ns=%llu\n",
            backend, scope, event, static_cast<unsigned long long>(seed),
            static_cast<unsigned long long>(owner), static_cast<unsigned long long>(live),
            static_cast<unsigned long long>(resource_count), static_cast<unsigned long long>(ns));
#else
        (void)backend; (void)scope; (void)event; (void)seed; (void)owner; (void)live; (void)resource_count;
#endif
    }

    inline void acquired(const char *backend, const char *scope, std::uint64_t seed,
        std::uint64_t owner) noexcept {
        auto &count = counter(backend);
        const auto live = count.fetch_add(1, std::memory_order_relaxed) + 1;
        emit(backend, scope, "acquire", seed, owner, live, 1);
    }

    inline void released(const char *backend, const char *scope, std::uint64_t seed,
        std::uint64_t owner) noexcept {
        auto &count = counter(backend);
        const auto live = count.fetch_sub(1, std::memory_order_relaxed) - 1;
        emit(backend, scope, "release", seed, owner, live, 0);
        emit(backend, scope, "snapshot", seed, owner, live, 0);
    }

    inline void snapshot(const char *backend, const char *scope, std::uint64_t seed,
        std::uint64_t owner, bool owner_live) noexcept {
        emit(backend, scope, "snapshot", seed, owner,
            counter(backend).load(std::memory_order_relaxed), owner_live ? 1 : 0);
    }
}
