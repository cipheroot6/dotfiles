#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <ranges>

#include "BurnDynamics.hpp"
#include "window/WindowAnimationFacts.hpp"

// Independent wallpaper damage. No client or retained window references live here.
class CBurnGround {
  public:
    using MonitorId = hyprimate::animation::MonitorId;
    using ScreenFacts = hyprimate::animation::ScreenFacts;
    static constexpr std::size_t WIDTH = 96, HEIGHT = 64, MAX_AREAS = 8, MAX_PARTICLES = 128;
    struct Cell {
        double age = 0, lifetime = 0, healing = 0;
        float severity = 0;
        [[nodiscard]] float damage() const noexcept;
        [[nodiscard]] float heat() const noexcept;
        [[nodiscard]] float movement_damage() const noexcept;
        [[nodiscard]] float movement_heat() const noexcept;
        [[nodiscard]] bool active() const noexcept { return severity > 0 || m_coverage != 0; }
        [[nodiscard]] bool movement_active() const noexcept { return m_movement.severity > 0; }
        [[nodiscard]] float visual_heat() const noexcept {
            // With severity at most one, these ages put heat below half an RGBA8 step.
            const float scorch = severity > 0 && (severity > 1 || age < 1.14) ? heat() : 0;
            const float movement = movement_active() && (m_movement.severity > 1 || m_movement.age < .97F)
                ? movement_heat() : 0;
            return scorch > movement ? scorch : movement;
        }

      private:
        friend class CBurnGround;
        float kindle(std::uint16_t bit, std::size_t index, float stay, float recover) noexcept;
        std::uint16_t m_coverage = 0, m_regrown = 0;
        struct Movement {
            float age = 0, lifetime = 0, healing = 0, severity = 0, regrowth = 0;
        } m_movement;
    };
    struct Particle {
        enum class Kind : std::uint8_t { Paper, Smoke, Ember };
        std::uint64_t owner = 0;
        Kind kind = Kind::Paper;
        bool window_owned = false;
        hyprimate::Vec2 position, source;  // World logical; source stays at the point of ignition.
        double age = 0, lifetime = 1, size = 1;  // Size is a logical bounding radius.
        double angle = 0, fold = 1, char_depth = 0, shape = 0;
        hyprimate::Vec2 velocity, terminal;
        double flutter = 0, drag = 1, spin = 0;
        hyprimate::Edge edge = hyprimate::Edge::Left;
        double held_until = 0, edge_fraction = 0, edge_gap = 0;
    };
    struct Opening {
        hyprimate::BurnFront front;
        double width = .055, variation = .7, untouched = 0;
    };
    struct Area {
        MonitorId monitor = 0;
        hyprimate::animation::WorkspaceId workspace = 0;
        hyprimate::Box screen;
        std::array<Cell, WIDTH * HEIGHT> cells{};
#if defined(__wasm32__)
        // Half-open conservative bounds of cells with scorch or movement coverage.
        std::size_t cell_left = WIDTH, cell_top = HEIGHT, cell_right = 0, cell_bottom = 0;
        void include_cell(std::size_t x, std::size_t y) noexcept {
            if (x < cell_left) cell_left = x;
            if (y < cell_top) cell_top = y;
            if (x >= cell_right) cell_right = x + 1;
            if (y >= cell_bottom) cell_bottom = y + 1;
        }
        void clear_cell_bounds() noexcept {
            cell_left = WIDTH; cell_top = HEIGHT; cell_right = cell_bottom = 0;
        }
#endif
        std::array<Particle, MAX_PARTICLES> particles{};
        std::size_t particle_count = 0;
        std::array<Opening, 32> openings{};
        std::size_t opening_count = 0;
        hyprimate::animation::Clock::time_point last{};
        bool clock_started = false;
        bool erase_pending = false;
        [[nodiscard]] hyprimate::Vec2 position(std::size_t x, std::size_t y) const noexcept;
        [[nodiscard]] bool active() const noexcept;
    };
    void stamp(const hyprimate::BurnFront &front,
        const hyprimate::BurnParams &params,
        const hyprimate::animation::Step &step,
        bool opening = true);
    // The continuation broker already authorized and resolved this packet to
    // exactly one output/scope. Do not discover or fan out destinations here.
    void stamp_routed(const hyprimate::BurnFront &, const hyprimate::BurnParams &,
        const hyprimate::animation::Step &, bool opening);
    void release_routed(std::uint64_t seed, hyprimate::animation::WindowId window) noexcept;
    // Only a fresh output partition may establish its host-derived stream.
    [[nodiscard]] bool initialize_stream(std::uint64_t seed) noexcept;
    void tick(const ScreenFacts &screen);
    void cancel(std::uint64_t owner) noexcept;
    void clear(std::optional<MonitorId> monitor = std::nullopt) noexcept;
    [[nodiscard]] bool active(MonitorId monitor) const noexcept;
    // The view borrows the ground; clearing an area invalidates references to it.
    [[nodiscard]] auto areas() const noexcept {
        return m_areas | std::views::filter([](const auto &area) { return bool(area); }) |
               std::views::transform([](const auto &area) -> const Area & { return *area; });
    }

  private:
    struct Owner {
        std::uint64_t seed = 0;
        double progress = 0;
    };
    Owner &closing_owner(std::uint64_t seed) noexcept;
    void stamp_area(const hyprimate::BurnFront &front,
        const hyprimate::BurnParams &params,
        const hyprimate::animation::Step &step,
        bool opening,
        double previous);
    void stamp_movement(Area &area,
        std::uint64_t seed,
        hyprimate::animation::WindowId window,
        const hyprimate::BurnParams &params,
        const hyprimate::animation::Motion &motion);
    void cancel_owner(std::uint64_t seed, hyprimate::animation::WindowId window) noexcept;
    std::array<ScreenFacts, MAX_AREAS> m_screens{};
    Area *area_for(const hyprimate::animation::Step &step);
#if defined(__wasm32__)
    // Guest storage is reserved inside the Store; admitting an area never grows its heap.
    std::array<std::optional<Area>, MAX_AREAS> m_areas;
#else
    std::array<std::unique_ptr<Area>, MAX_AREAS> m_areas;
#endif
    std::array<Owner, 256> m_owners{};
    std::size_t m_next_owner = 0;
    std::uint64_t m_rng = 1;
};
