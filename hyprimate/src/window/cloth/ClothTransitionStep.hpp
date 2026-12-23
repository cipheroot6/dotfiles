#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "window/cloth/ClothCommon.hpp"
#include "window/cloth/ClothFlutter.hpp"
#include "window/cloth/ClothPocket.hpp"

namespace hyprimate::cloth_detail {
    inline constexpr int MAX_OBSTACLES = 32;
    inline constexpr int TRANSITION_FRAMES = 169;
    inline constexpr double TRANSITION_LENGTH = (TRANSITION_FRAMES - 1) * STEP_SECONDS;
    inline constexpr unsigned OPEN_RELAX_STEPS = 24;

    struct TransitionDrive {
        double flutter = 0, phase_a = 0, phase_b = 0, freq_a = 0;
    };

    [[nodiscard]] bool valid_box(const Box &box) noexcept;
    [[nodiscard]] SheetGrid curtain_grid() noexcept;
    [[nodiscard]] Vec3 close_travel(Box window, Box screen, Edge edge) noexcept;
    [[nodiscard]] double scale_inherited_velocity(SheetGrid &velocity, double rate) noexcept;
    [[nodiscard]] TransitionDrive transition_drive(const ClothParams &params, std::uint64_t seed) noexcept;
    void collect_obstacles(std::vector<Box> &out, std::span<const Box> obstacles,
        const Box &window, Transition kind, Edge edge);

    struct TransitionSample {
        cloth::Point position, velocity;
    };
    using TransitionFrame = std::array<TransitionSample, SHEET_GRID_VERTICES>;
    static_assert(sizeof(TransitionSample) == 6 * sizeof(float));

    // One fixed transition step, independent of recording storage, worker scheduling and playback.
    class TransitionStepper {
      public:
        TransitionStepper(Transition kind, const SheetGrid &start, const SheetGrid &velocity,
            double length, Vec3 travel, double max_initial_speed, double springiness,
            TransitionDrive drive, std::span<const Box> obstacles);
        TransitionStepper(const TransitionStepper &) = delete;
        ~TransitionStepper() = default;
        TransitionStepper(TransitionStepper &&) = delete;
        TransitionStepper &operator=(TransitionStepper &&) = delete;
        TransitionStepper &operator=(const TransitionStepper &) = delete;

        void relax_open() noexcept;
        void finish_open_relaxation() noexcept;
        [[nodiscard]] bool step(int frame) noexcept;
        [[nodiscard]] bool record(TransitionFrame &out) const noexcept;
        [[nodiscard]] bool outside(Box window, Box screen, Edge edge) const noexcept;
        [[nodiscard]] std::span<const cloth::Point> positions() const noexcept {
            return m_solver.positions();
        }
        [[nodiscard]] std::span<const cloth::Point> velocities() const noexcept {
            return m_solver.velocities();
        }

      private:
        const SheetGrid &m_start;
        SheetGrid m_rest;
        cloth::Solver m_solver;
        std::array<cloth::Obstacle, MAX_OBSTACLES> m_boxes;
        cloth::StepSettings m_settings;
        std::array<double, GRID> m_gust_columns{};
        std::optional<ClothPocket> m_pocket;
        TransitionDrive m_drive;
        Transition m_kind;
        Vec3 m_travel;
        double m_length, m_top_velocity_x, m_top_velocity_y, m_max_initial_speed, m_springiness;
        float m_open_air_drag;
    };

    void sample_transition(std::span<const TransitionFrame> published, double time,
        SheetGrid &positions, SheetGrid &velocities) noexcept;
    void sample_transition(const TransitionFrame &before, const TransitionFrame &after, double time,
        SheetGrid &positions, SheetGrid &velocities) noexcept;
    void settle_open(SheetGrid &positions, SheetGrid &velocities, double time, double length) noexcept;
    [[nodiscard]] double transition_opacity(Transition kind, double time, double length,
        double initial_opacity, int outside_frame) noexcept;
}  // namespace hyprimate::cloth_detail
