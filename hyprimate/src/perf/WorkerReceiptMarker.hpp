#pragma once

// Private test-only marker state. Production builds do not define
// HYPRIMATE_WORKER_RECEIPT_MARKER and compile every call out.
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>

namespace hyprimate::perf::worker_receipt {
    struct Receipt {
        std::uint64_t serial = 0, tick = 0, monitor = 0, revision = 0;
        std::uint32_t event = 0, index = 0, generation = 0, marker = 0;
        bool valid = false;
    };
    inline thread_local Receipt staged{}, accepted{};
    inline thread_local std::uint32_t next_marker = 0;
    inline thread_local Receipt dual_accepted[2]{};
    inline thread_local std::uint64_t next_batch = 0;
    inline bool enabled() noexcept {
        static const bool ENABLED = std::getenv("HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE") != nullptr;
        return ENABLED;
    }
    inline bool dual_enabled() noexcept {
        static const bool ENABLED = std::getenv("HYPRIMATE_WINDOW_WORKER_RECEIPT_DUAL") != nullptr;
        return enabled() && ENABLED;
    }
    inline const char *event_name(std::uint32_t event) noexcept {
        switch (event) {
            case 0: return "open";
            case 1: return "close";
            case 2: return "move";
            case 3: return "resize";
            default: return "other";
        }
    }
    inline void stage(std::uint32_t event, std::uint64_t serial, std::uint64_t tick) noexcept {
        if (!enabled()) return;
        staged = {.serial = serial, .tick = tick, .event = event, .valid = serial != 0};
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
        std::fprintf(stderr, "[hyprimate] window worker raster event=%s serial=%llu tick=%llu mono_ns=%lld\n",
            event_name(event), static_cast<unsigned long long>(serial),
            static_cast<unsigned long long>(tick), static_cast<long long>(ns));
    }
    inline void selected(std::uint32_t event, std::uint64_t serial) noexcept {
        if (!enabled()) return;
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
        std::fprintf(stderr, "[hyprimate] window worker handoff event=%s serial=%llu mono_ns=%lld\n",
            event_name(event), static_cast<unsigned long long>(serial), static_cast<long long>(ns));
    }
    inline void accept(std::uint32_t index, std::uint32_t generation,
        std::uint64_t monitor, std::uint64_t revision, bool close) noexcept {
        if (!enabled() || !staged.valid || (staged.event == 1) != close) return;
        Receipt *target = &accepted;
        if (dual_enabled()) {
            target = nullptr;
            for (auto &entry : dual_accepted) {
                if (entry.valid && entry.monitor == monitor &&
                    entry.index == index && entry.generation == generation) {
                    target = &entry;
                    break;
                }
                if (!entry.valid && !target) target = &entry;
            }
            // The private fixture has two owners. Never misattribute a third.
            if (!target) {
                staged.valid = false;
                return;
            }
        }
        *target = staged;
        target->index = index;
        target->generation = generation;
        target->monitor = monitor;
        target->revision = revision;
        if (++next_marker == 0) ++next_marker;
        target->marker = next_marker;
        staged.valid = false;
    }
    inline Receipt consume(std::uint64_t monitor) noexcept {
        if (!enabled() || !accepted.valid || accepted.monitor != monitor) return {};
        const auto result = accepted;
        accepted.valid = false;
        return result;
    }
    inline void consume_dual(std::uint64_t monitor, Receipt (&receipts)[2]) noexcept {
        for (auto &entry : dual_accepted) {
            if (entry.valid && entry.monitor == monitor) {
                const unsigned slot = receipts[0].valid ? 1 : 0;
                receipts[slot] = entry;
            }
            // Entries belong to the draw pass just completed, not a later frame.
            entry.valid = false;
        }
    }
}
#endif
