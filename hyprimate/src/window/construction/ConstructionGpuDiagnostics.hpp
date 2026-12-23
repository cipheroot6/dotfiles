#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <time.h>
#include <EGL/egl.h>

#include "perf/SmokeEvidence.hpp"

namespace hyprimate::construction::gpu_diagnostics {
    inline std::atomic<std::uint64_t> next_allocation{1};
    inline std::atomic<std::uint64_t> native_objects{0}, package_objects{0};
    inline std::atomic<std::uint64_t> native_known_bytes{0}, package_known_bytes{0};
    inline std::atomic<std::uint64_t> native_unknown_bytes{0}, package_unknown_bytes{0};

    inline bool enabled() noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        return smoke_evidence::enabled();
#else
        return false;
#endif
    }

    inline std::uint64_t mono_ns() noexcept {
        timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
        return static_cast<std::uint64_t>(now.tv_sec) * 1000000000ULL +
            static_cast<std::uint64_t>(now.tv_nsec);
    }

    inline std::uintptr_t display_token() noexcept {
        return reinterpret_cast<std::uintptr_t>(eglGetCurrentDisplay());
    }
    inline std::uintptr_t context_token() noexcept {
        return reinterpret_cast<std::uintptr_t>(eglGetCurrentContext());
    }

    inline std::atomic<std::uint64_t> &objects(const char *backend) noexcept {
        return backend[0] == 'n' ? native_objects : package_objects;
    }
    inline std::atomic<std::uint64_t> &known_bytes(const char *backend) noexcept {
        return backend[0] == 'n' ? native_known_bytes : package_known_bytes;
    }
    inline std::atomic<std::uint64_t> &unknown_bytes(const char *backend) noexcept {
        return backend[0] == 'n' ? native_unknown_bytes : package_unknown_bytes;
    }

    inline void emit(const char *backend, const char *scope, const char *event, const char *type,
        std::uint32_t name, std::uint64_t allocation_id, std::uint64_t seed, std::uint64_t owner,
        std::uint64_t bytes, bool bytes_known, std::uintptr_t display, std::uintptr_t context,
        const char *context_relation, std::uint64_t live_objects, std::uint64_t live_known_bytes,
        std::uint64_t live_unknown_bytes) noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!enabled()) return;
        std::fprintf(stderr,
            "[hyprimate] gpu-resource backend=%s scope=%s event=%s type=%s name=%u allocation_id=%llu seed=%llu owner=%llu bytes=%llu bytes_known=%u bytes_semantics=%s display=0x%llx context=0x%llx context_relation=%s outstanding_objects=%llu outstanding_requested_storage_bytes=%llu outstanding_unknown_size_objects=%llu accounting_complete=0 mono_ns=%llu\n",
            backend, scope, event, type, name, static_cast<unsigned long long>(allocation_id),
            static_cast<unsigned long long>(seed), static_cast<unsigned long long>(owner),
            static_cast<unsigned long long>(bytes), bytes_known ? 1U : 0U,
            bytes_known ? "requested-storage" : "unknown",
            static_cast<unsigned long long>(display), static_cast<unsigned long long>(context),
            context_relation, static_cast<unsigned long long>(live_objects),
            static_cast<unsigned long long>(live_known_bytes),
            static_cast<unsigned long long>(live_unknown_bytes),
            static_cast<unsigned long long>(mono_ns()));
#else
        (void)backend; (void)scope; (void)event; (void)type; (void)name; (void)allocation_id;
        (void)seed; (void)owner; (void)bytes; (void)bytes_known; (void)display; (void)context;
        (void)context_relation; (void)live_objects; (void)live_known_bytes; (void)live_unknown_bytes;
#endif
    }

    inline std::uint64_t allocated(const char *backend, const char *scope, const char *type,
        std::uint32_t name, std::uint64_t seed, std::uint64_t owner, std::uint64_t bytes = 0,
        bool bytes_known = false, const char *context_relation = "borrowed") noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!enabled() || !name) return 0;
        const auto id = next_allocation.fetch_add(1, std::memory_order_relaxed);
        const auto live = objects(backend).fetch_add(1, std::memory_order_relaxed) + 1;
        auto &known = known_bytes(backend);
        const auto total_known = bytes_known ? known.fetch_add(bytes, std::memory_order_relaxed) + bytes : known.load(std::memory_order_relaxed);
        auto &unknown = unknown_bytes(backend);
        const auto total_unknown = bytes_known ? unknown.load(std::memory_order_relaxed) : unknown.fetch_add(1, std::memory_order_relaxed) + 1;
        emit(backend, scope, "allocate", type, name, id, seed, owner, bytes, bytes_known,
            display_token(), context_token(), context_relation, live, total_known, total_unknown);
        return id;
#else
        (void)backend; (void)scope; (void)type; (void)name; (void)seed; (void)owner; (void)bytes;
        (void)bytes_known; (void)context_relation;
        return 0;
#endif
    }

    inline void storage(const char *backend, const char *scope, const char *type, std::uint32_t name,
        std::uint64_t allocation_id, std::uint64_t seed, std::uint64_t owner, std::uint64_t bytes,
        bool bytes_known, const char *context_relation = "borrowed") noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!enabled() || !allocation_id) return;
        auto &known = known_bytes(backend);
        auto &unknown = unknown_bytes(backend);
        std::uint64_t total_known = known.load(std::memory_order_relaxed);
        std::uint64_t total_unknown = unknown.load(std::memory_order_relaxed);
        if (bytes_known) {
            total_known = known.fetch_add(bytes, std::memory_order_relaxed) + bytes;
            if (total_unknown) total_unknown = unknown.fetch_sub(1, std::memory_order_relaxed) - 1;
        }
        emit(backend, scope, "storage-request", type, name, allocation_id, seed, owner, bytes,
            bytes_known, display_token(), context_token(), context_relation,
            objects(backend).load(std::memory_order_relaxed), total_known, total_unknown);
#else
        (void)backend; (void)scope; (void)type; (void)name; (void)allocation_id; (void)seed;
        (void)owner; (void)bytes; (void)bytes_known; (void)context_relation;
#endif
    }

    inline void deleted(const char *backend, const char *scope, const char *type, std::uint32_t name,
        std::uint64_t allocation_id, std::uint64_t seed, std::uint64_t owner, std::uint64_t bytes,
        bool bytes_known, const char *context_relation = "borrowed") noexcept {
#ifdef HYPRIMATE_DIAGNOSTICS
        if (!enabled() || !allocation_id) return;
        const auto live = objects(backend).fetch_sub(1, std::memory_order_relaxed) - 1;
        auto &known = known_bytes(backend);
        const auto total_known = bytes_known ? known.fetch_sub(bytes, std::memory_order_relaxed) - bytes : known.load(std::memory_order_relaxed);
        auto &unknown = unknown_bytes(backend);
        const auto total_unknown = bytes_known ? unknown.load(std::memory_order_relaxed) : unknown.fetch_sub(1, std::memory_order_relaxed) - 1;
        emit(backend, scope, "delete-request", type, name, allocation_id, seed, owner, bytes,
            bytes_known, display_token(), context_token(), context_relation, live, total_known,
            total_unknown);
#else
        (void)backend; (void)scope; (void)type; (void)name; (void)allocation_id; (void)seed;
        (void)owner; (void)bytes; (void)bytes_known; (void)context_relation;
#endif
    }

    inline void unavailable(const char *backend, const char *scope, const char *type,
        std::uint32_t name, std::uint64_t allocation_id, std::uint64_t seed, std::uint64_t owner,
        std::uint64_t bytes = 0, bool bytes_known = false) noexcept {
        if (!allocation_id) return;
        emit(backend, scope, "delete-unavailable", type, name, allocation_id, seed, owner, bytes,
            bytes_known, 0, 0, "context-unavailable",
            objects(backend).load(std::memory_order_relaxed),
            known_bytes(backend).load(std::memory_order_relaxed),
            unknown_bytes(backend).load(std::memory_order_relaxed));
    }

    inline void borrowed(const char *backend, const char *scope, const char *type,
        std::uint32_t name, std::uint64_t seed, std::uint64_t owner) noexcept {
        if (!enabled() || !name) return;
        emit(backend, scope, "borrowed-use", type, name, 0, seed, owner, 0, false,
            display_token(), context_token(), "borrowed", objects(backend).load(std::memory_order_relaxed),
            known_bytes(backend).load(std::memory_order_relaxed),
            unknown_bytes(backend).load(std::memory_order_relaxed));
    }
    inline void coverage_gap(const char *backend, const char *scope, const char *reason,
        std::uint64_t seed, std::uint64_t owner) noexcept {
        if (!enabled()) return;
        emit(backend, scope, "coverage-gap", reason, 0, 0, seed, owner, 0, false,
            display_token(), context_token(), "unknown", objects(backend).load(std::memory_order_relaxed),
            known_bytes(backend).load(std::memory_order_relaxed),
            unknown_bytes(backend).load(std::memory_order_relaxed));
    }


    inline void snapshot(const char *backend, const char *scope, std::uint64_t seed,
        std::uint64_t owner, const char *context_relation = "borrowed") noexcept {
        emit(backend, scope, "snapshot", "all", 0, 0, seed, owner, 0, false,
            context_relation[0] == 'b' ? display_token() : 0,
            context_relation[0] == 'b' ? context_token() : 0, context_relation,
            objects(backend).load(std::memory_order_relaxed),
            known_bytes(backend).load(std::memory_order_relaxed),
            unknown_bytes(backend).load(std::memory_order_relaxed));
    }
}  // namespace hyprimate::construction::gpu_diagnostics
