#include "window/cloth/ClothMovementStep.hpp"

#include <cmath>
#include <numbers>

namespace hyprimate::cloth_detail {
    namespace {
        cloth::Solver make_solver(
            const SheetGrid &start, const SheetGrid &velocity, const SheetGrid &rest) {
            std::array<cloth::Point, SHEET_GRID_VERTICES> positions, velocities;
            std::array<float, SHEET_GRID_VERTICES> inverse_masses;
            for (int j = 0; j < GRID; ++j) {
                const float INV_MASS = pinned_row(j) ? 0 : cloth_inverse_mass(j);
                for (int i = 0; i < GRID; ++i) {
                    const auto VERTEX = index(i, j);
                    positions[VERTEX] = to_point(start[VERTEX]);
                    velocities[VERTEX] = to_point(velocity[VERTEX]);
                    inverse_masses[VERTEX] = INV_MASS;
                }
            }
            return cloth::Solver(rest, positions, velocities, inverse_masses);
        }
    }  // namespace

    MovementStepper::MovementStepper(const SheetGrid &start,
        const SheetGrid &velocity,
        const Box &window,
        const ClothMovementParams &movement,
        double phase)
        : m_start(start),
          m_rest(rest_grid()),
          m_solver(make_solver(start, velocity, m_rest)),
          m_previous{.time = 0, .box = window},
          m_box(window),
          m_phase(phase) {
        int column = 0;
        for (auto &pleat : m_pleats) {
            pleat = std::sin((8 * std::numbers::pi * column++ / SHEET_CELLS) + phase);
        }
        if (movement.springiness > 0) {
            ClothPocket::Samples x, vx;
            for (std::size_t i = 0; i < x.size(); ++i) {
                x[i] = static_cast<float>(start[i].x);
                vx[i] = static_cast<float>(velocity[i].x * movement.springiness);
            }
            m_pocket.emplace(x, vx);
        }
    }

    ClothPocket MovementStepper::pocket_from(std::span<const cloth::Point> positions,
        std::span<const cloth::Point> velocities) const noexcept {
        ClothPocket::Samples x, vx;
        for (std::size_t i = 0; i < x.size(); ++i) {
            x[i] = positions[i].x;
            vx[i] = velocities[i].x;
        }
        return ClothPocket{x, vx};
    }
}  // namespace hyprimate::cloth_detail
