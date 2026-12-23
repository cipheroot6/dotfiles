#pragma once

// Private nested-session evidence only. This does not authorize rendering or
// retain a framebuffer; each scope lasts only for one synchronous draw.
#ifdef HYPRIMATE_DIAGNOSTICS
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "window/WindowAnimationFacts.hpp"

namespace hyprimate::smoke_evidence {
    inline bool enabled() noexcept {
        static const bool value = std::getenv("HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE") != nullptr;
        return value;
    }
    inline bool lifecycle_enabled() noexcept {
        static const bool value = [] {
            const char *mode = std::getenv("HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS");
            return mode && std::strcmp(mode, "lifecycle") == 0;
        }();
        return value;
    }
    struct Raster {
        const void *renderer = nullptr;
        std::uint64_t window = 0, monitor = 0, model_frame = 0, tick = 0, acquisition = 0;
        unsigned event = 0;
        Box source{}, bounds{};
        bool valid = false;
    };
    struct Scope {
        Raster raster{};
        Scope *previous = nullptr;
        Scope() noexcept;
        ~Scope();
        Scope(const Scope &) = delete;
        Scope &operator=(const Scope &) = delete;
    };
    inline thread_local Scope *current = nullptr;
    inline Scope::Scope() noexcept : previous(current) { current = this; }
    inline Scope::~Scope() { current = previous; }
    struct OutputFrame {
        std::uint64_t monitor = 0, frame = 0;
        const void *context = nullptr;
    };
    inline thread_local OutputFrame pending{}, active{};
    inline void prepare(std::uint64_t monitor, std::uint64_t value) noexcept {
        pending = {.monitor = monitor, .frame = value};
        active = {};
    }
    inline void begin(std::uint64_t monitor, const void *context) noexcept {
        active = pending.monitor == monitor && pending.frame && context
            ? OutputFrame{.monitor = monitor, .frame = pending.frame, .context = context} : OutputFrame{};
        pending = {};
    }
    inline void end(std::uint64_t monitor) noexcept {
        if (active.monitor == monitor) active = {};
        if (pending.monitor == monitor) pending = {};
    }
    inline void clear() noexcept { active = {}; pending = {}; }
    inline std::uint64_t frame(std::uint64_t monitor, const void *context) noexcept {
        return active.monitor == monitor && active.context == context ? active.frame : 0;
    }
    inline void raster(const Raster &value) noexcept {
        if (current) current->raster = value;
    }
}
#endif
