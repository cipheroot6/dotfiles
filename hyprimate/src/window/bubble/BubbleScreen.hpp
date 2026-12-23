#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "window/bubble/Bubble.hpp"
#include "window/bubble/BubbleWake.hpp"

namespace hyprimate::bubble_screen {
    inline constexpr std::size_t MAX_RECORDS = 40, MAX_BEADS = 64;
    enum class Kind : std::uint32_t { Trail = 1, Release = 2, Impact = 3 };
    enum Flag : std::uint32_t { Provisional = 1, Last = 2 };
    // Versioned typed records: no native pointer, owner handle, GL object or native struct copy.
    // Wire origins are global; stores retain those coordinates across output layout changes.
    struct Record {
        std::uint32_t version = 1, kind = 0, flags = 0, strand = 0;
        std::array<float, 2> origin{}, position{}, velocity{}, anchor{}, squash{}, squash_rate{};
        float radius = 0, width = 0, thickness = 0, seed = 0, flow = 0, attach = 0, life = 0, delay = 0;
        // Physical transition duration in seconds. Continuation metadata progress is
        // normalized; impact delays and the native impact clock are in seconds.
        float duration = 1;
    };
    struct Frame {
        std::uint64_t revision = 0;
        double delta = 0, producer_progress = 0;
        bool ended = false, cancelled = false;
    };
    // Flat finite F32 publication; unused suffixes are zero. The arrays hold native wake
    // nodes (two lanes each), segments, microbubble instances, and glass particles.
    using Lane = std::array<float,4>;
    struct View {
        Lane bounds{}, wake_bounds{}, counts{}, material{}; // material.x is the wake seed
        std::array<Lane,K_BUBBLE_WAKE_NODES*2> nodes{};
        std::array<Lane,K_BUBBLE_WAKE_SEGMENTS> segments{};
        std::array<std::array<Lane,4>,K_BUBBLE_WAKE_BUBBLES> bubbles{};
        std::array<std::array<Lane,2>,MAX_BEADS> beads{};
    };
    class Store {
      public:
        explicit Store(std::uint64_t serial) noexcept;
        // All-or-nothing on invalid/duplicate revisions, malformed records, or capacity.
        bool advance(Frame frame, std::span<const Record> records) noexcept;
        // Pending impacts also keep the independent screen simulation alive.
        [[nodiscard]] bool done() const noexcept { return bead_count == 0 && wake.done(); }
        void view(View &out) const noexcept;
      private:
        struct Bead { Vec2 position{}, drift{}; double radius=0, age=0, lifetime=0, land=0; bool pending=false; };
        BubbleWake wake;
        std::array<Bead,MAX_BEADS> beads{};
        std::size_t bead_count=0;
        std::uint64_t last_revision=0;
        double last_progress=0;
    };
}
