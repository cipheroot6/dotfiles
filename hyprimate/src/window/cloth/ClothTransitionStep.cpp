#include "window/cloth/ClothTransitionStep.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace hyprimate::cloth_detail {
    namespace {
        constexpr double RADIUS = 0.002, OPEN_AIR_DRAG = 4.0;
        constexpr std::uint64_t BASE_SEED = 0xC1074F1A77E2ULL;

        cloth::Solver make_solver(const SheetGrid &rest, const SheetGrid &start, const SheetGrid &velocity) {
            std::array<cloth::Point, SHEET_GRID_VERTICES> positions, velocities;
            std::array<float, SHEET_GRID_VERTICES> inverse_masses;
            for (int j = 0; j < GRID; ++j) {
                const float inv_mass = pinned_row(j) ? 0 : cloth_inverse_mass(j);
                for (int i = 0; i < GRID; ++i) {
                    const auto vertex = index(i, j);
                    positions[vertex] = to_point(start[vertex]);
                    velocities[vertex] = to_point(velocity[vertex]);
                    inverse_masses[vertex] = inv_mass;
                }
            }
            return cloth::Solver(rest, positions, velocities, inverse_masses);
        }
    }

    SheetGrid curtain_grid() noexcept {
        std::array<Vec2, GRID> header{};
        auto *previous = header.data();
        auto *current = std::next(previous);
        for (int i = 1; i < GRID; ++i, ++previous, ++current) {
            const double angle = 1.1 * std::sin(10 * std::numbers::pi * (i - .5) / SHEET_CELLS);
            *current = {previous->x + std::cos(angle) / SHEET_CELLS,
                previous->y + std::sin(angle) / SHEET_CELLS};
        }
        SheetGrid out{};
        auto *vertex = out.data();
        for (int j = 0; j < GRID; ++j) {
            for (const auto &fold : header) {
                const double down = static_cast<double>(j) / SHEET_CELLS;
                *vertex++ = {fold.x - header.back().x / 2, -down,
                    fold.y * smoothstep(0, .18, down)};
            }
        }
        return out;
    }

    Vec3 close_travel(Box window, Box screen, Edge edge) noexcept {
        Vec3 travel{};
        if (edge == Edge::Bottom) travel.y = -(std::max(0.0, (screen.y + screen.h - window.y) / window.h) + 2.5);
        if (edge == Edge::Top) travel.y = std::max(0.0, (window.y - screen.y) / window.h) + 2.5;
        if (edge == Edge::Left) travel.x = -(std::max(0.0, (window.x - screen.x) / window.w) + 2.5);
        if (edge == Edge::Right) travel.x = std::max(0.0, (screen.x + screen.w - window.x - window.w) / window.w) + 2.5;
        return travel;
    }

    double scale_inherited_velocity(SheetGrid &velocity, double rate) noexcept {
        constexpr double max_speed = 50;
        double maximum = 0;
        for (auto &v : velocity) {
            const double component = std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
            if (component > 0) {
                const Vec3 direction{v.x / component, v.y / component, v.z / component};
                const double length = std::hypot(direction.x, direction.y, direction.z);
                const double scaled = component / rate;
                if (!std::isfinite(scaled) || scaled > max_speed / length)
                    v = mul(direction, max_speed / length);
                else
                    v = mul(v, 1 / rate);
            }
            maximum = std::max(maximum, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
        }
        return maximum;
    }

    TransitionDrive transition_drive(const ClothParams &params, std::uint64_t seed) noexcept {
        std::uint64_t base = BASE_SEED, random = seed;
        const auto draw = [&] {
            const double fixed = unit_draw(base), varied = unit_draw(random);
            return fixed + params.variation * (varied - fixed);
        };
        TransitionDrive drive;
        drive.flutter = params.flutter;
        drive.phase_a = 2 * std::numbers::pi * draw();
        drive.phase_b = 2 * std::numbers::pi * draw();
        drive.freq_a = 9 + 4 * draw();
        return drive;
    }

    TransitionStepper::TransitionStepper(Transition kind, const SheetGrid &start, const SheetGrid &velocity,
        double length, Vec3 travel, double max_initial_speed, double springiness,
        TransitionDrive drive, std::span<const Box> obstacles)
        : m_start(start), m_rest(rest_grid()), m_solver(make_solver(m_rest, start, velocity)),
          m_drive(drive), m_kind(kind), m_travel(travel), m_length(length),
          m_top_velocity_x(velocity.front().x), m_top_velocity_y(velocity.front().y), m_max_initial_speed(max_initial_speed),
          m_springiness(springiness),
          m_open_air_drag(static_cast<float>(1 - std::exp(-OPEN_AIR_DRAG * STEP_SECONDS))) {
        const auto count = std::min(obstacles.size(), m_boxes.size());
        for (std::size_t i = 0; i < count; ++i) {
            const auto &o = obstacles[i];
            m_boxes[i] = {to_point({o.x + o.w / 2, o.y + o.h / 2, -.485F}),
                to_point({o.w / 2, o.h / 2, .515F})};
        }
        m_settings = {.gravity = static_cast<float>(-GRAVITY), .damping = 1.5F,
            .speedCap = static_cast<float>(std::max(500.0,
                1.5 * max_initial_speed + 8 * std::hypot(travel.x, travel.y) / length)),
            .boxes = std::span(m_boxes).first(count),
            .backing = {{0, 0, 1}, 1.F + static_cast<float>(-1 - 2 * RADIUS)},
            .radius = static_cast<float>(RADIUS), .friction = std::sqrt(0.3F * 0.2F)};
        if (drive.flutter > 0) {
            int column = 0;
            for (auto &gust : m_gust_columns)
                gust = std::sin(8 * std::numbers::pi * column++ / SHEET_CELLS + drive.phase_a);
        }
        if (kind == Transition::Close && springiness > 0) {
            ClothPocket::Samples x, vx;
            for (std::size_t i = 0; i < x.size(); ++i) {
                x[i] = static_cast<float>(start[i].x);
                vx[i] = static_cast<float>(velocity[i].x * springiness);
            }
            m_pocket.emplace(x, vx);
        }
    }

    void TransitionStepper::relax_open() noexcept {
        m_settings.damping = 8;
        m_solver.step(m_settings);
    }
    void TransitionStepper::finish_open_relaxation() noexcept {
        std::ranges::fill(m_solver.velocities(), cloth::Point{});
        m_settings.damping = 1.5F;
    }
    bool TransitionStepper::step(int frame) noexcept {
        const double time = (frame - 1) * STEP_SECONDS;
        auto positions = m_solver.positions();
        auto velocities = m_solver.velocities();
        if (m_pocket) {
            const double progress = std::clamp((time + STEP_SECONDS) / m_length, 0.0, 1.0);
            const double rod_velocity = m_travel.x * 30 * progress * progress *
                (1 - progress) * (1 - progress) / m_length;
            if (!m_pocket->update(0, rod_velocity, 0, m_springiness)) return false;
        }
        if (m_kind == Transition::Open)
            m_settings.damping = static_cast<float>(1.5 + 8 * smoothstep(0.65, 0.95, time / m_length));
        const double spread = m_kind == Transition::Open ? smoothstep(0, .72, (time + STEP_SECONDS) / m_length) : 0;
        const auto *start = m_start.data();
        const auto *rest = m_rest.data();
        for (int j = 0; j < GRID; ++j) {
            const double row_gust = m_drive.flutter > 0 ?
                std::sin(m_drive.freq_a * time + .8 * static_cast<double>(j) / SHEET_CELLS + m_drive.phase_b) : 0;
            const auto *gust = m_gust_columns.data();
            for (int i = 0; i < GRID; ++i) {
                const auto vertex = index(i, j);
                auto &velocity = velocities[vertex];
                const Vec3 &initial = *start++;
                const Vec3 &target_rest = *rest++;
                if (pinned_row(j)) {
                    Vec3 target = initial;
                    if (m_kind == Transition::Open) target = lerp(target, target_rest, spread);
                    if (m_kind == Transition::Close) {
                        const double progress = std::clamp((time + STEP_SECONDS) / m_length, 0.0, 1.0);
                        const double distance = progress * progress * progress * (10 + progress * (-15 + 6 * progress));
                        const double inherited = (time + STEP_SECONDS) * (1 - progress) * (1 - progress);
                        target.x = (m_pocket ? m_pocket->position(i) : target.x + m_top_velocity_x * inherited) +
                            m_travel.x * distance;
                        target.y += m_travel.y * distance + m_top_velocity_y * inherited;
                        target.z = 0;
                    }
                    velocity = (to_point(target) - positions[vertex]) / cloth::Solver::kTick;
                } else if (m_kind == Transition::Open || m_drive.flutter > 0) {
                    const auto tangent_x = positions[index(std::min(i + 1, SHEET_CELLS), j)] -
                        positions[index(std::max(i - 1, 0), j)];
                    const auto tangent_y = positions[index(i, std::min(j + 1, SHEET_CELLS))] -
                        positions[index(i, std::max(j - 1, 0))];
                    const auto cross = cloth::cross(tangent_x, tangent_y);
                    const float square = cloth::lengthSquared(cross);
                    const auto normal = square > 0 ? cross / std::sqrt(square) : cloth::Point{0, 0, 1};
                    if (m_kind == Transition::Open)
                        velocity -= normal * (cloth::dot(velocity, normal) * m_open_air_drag);
                    if (m_drive.flutter > 0) {
                        const double wave = *gust * row_gust;
                        velocity += normal * static_cast<float>(5 * m_drive.flutter * wave * STEP_SECONDS * normal.z *
                            (cloth_inverse_mass(j) / CLOTH_INV_MASS));
                    }
                }
                ++gust;
            }
        }
        m_solver.step(m_settings);
        return true;
    }
    bool TransitionStepper::record(TransitionFrame &out) const noexcept {
        const double travel = std::hypot(m_travel.x, m_travel.y);
        const double position_limit = 16 + travel + GRAVITY * m_length * m_length + m_max_initial_speed * m_length;
        const double velocity_limit = 50 + 8 * travel / m_length + 3 * GRAVITY * m_length + 1.5 * m_max_initial_speed;
        const auto bounded = [](cloth::Point p, double limit) {
            return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
                std::abs(p.x) <= limit && std::abs(p.y) <= limit && std::abs(p.z) <= limit;
        };
        const auto positions = m_solver.positions(), velocities = m_solver.velocities();
        for (std::size_t i = 0; i < positions.size(); ++i) {
            if (!bounded(positions[i], position_limit) || !bounded(velocities[i], velocity_limit)) return false;
            out[i] = {positions[i], velocities[i]};
        }
        return true;
    }
    bool TransitionStepper::outside(Box window, Box screen, Edge edge) const noexcept {
        const double scale = std::sqrt(window.w * window.h), focal = 3 * scale;
        for (const auto p : m_solver.positions()) {
            const double projection = focal / std::max(.25 * focal, focal - p.z * scale);
            const double x = window.x + window.w / 2 + p.x * window.w * projection;
            const double y = window.y + window.h / 2 + (-p.y * window.h - window.h / 2) * projection;
            if ((edge == Edge::Bottom && y <= screen.y + screen.h) ||
                (edge == Edge::Top && y >= screen.y) || (edge == Edge::Left && x >= screen.x) ||
                (edge == Edge::Right && x <= screen.x + screen.w)) return false;
        }
        return true;
    }
        bool valid_box(const Box &box) noexcept {
            // Logical desktop geometry is far smaller than these bounds. Reject values that cannot
            // safely pass through float collision geometry and pixel-space projection, even
            // when the original doubles are finite.
            return std::isfinite(box.x) && std::isfinite(box.y) && std::isfinite(box.w) &&
                   std::isfinite(box.h) && std::abs(box.x) <= 1e9 && std::abs(box.y) <= 1e9 &&
                   box.w >= 1 && box.h >= 1 && box.w <= 1e7 && box.h <= 1e7;
        }
        void collect_obstacles(std::vector<Box> &out,
            std::span<const Box> obstacles,
            const Box &window,
            Transition kind,
            Edge edge) {
            std::vector<std::pair<double, Box>> nearest;
            for (const Box &obstacle : obstacles) {
                if (!valid_box(obstacle) ||
                    (obstacle.x < window.x + window.w && obstacle.x + obstacle.w > window.x &&
                        obstacle.y < window.y + window.h && obstacle.y + obstacle.h > window.y)) {
                    continue;
                }
                // Leave the closing sheet's exit corridor clear, while retaining adjacent
                // obstacles.
                if (kind == Transition::Close) {
                    const bool OVERLAP_X =
                        obstacle.x < window.x + window.w && obstacle.x + obstacle.w > window.x;
                    const bool OVERLAP_Y =
                        obstacle.y < window.y + window.h && obstacle.y + obstacle.h > window.y;
                    if ((edge == Edge::Bottom && OVERLAP_X && obstacle.y >= window.y + window.h) ||
                        (edge == Edge::Top && OVERLAP_X && obstacle.y + obstacle.h <= window.y) ||
                        (edge == Edge::Left && OVERLAP_Y && obstacle.x + obstacle.w <= window.x) ||
                        (edge == Edge::Right && OVERLAP_Y && obstacle.x >= window.x + window.w)) {
                        continue;
                    }
                }
                const double GAP_X = std::max(
                    {window.x - obstacle.x - obstacle.w, obstacle.x - window.x - window.w, 0.0});
                const double GAP_Y = std::max(
                    {window.y - obstacle.y - obstacle.h, obstacle.y - window.y - window.h, 0.0});
                nearest.push_back({std::hypot(GAP_X, GAP_Y),
                    {.x = (obstacle.x - window.x - (window.w / 2)) / window.w,
                        .y = -(obstacle.y + obstacle.h - window.y) / window.h,
                        .w = obstacle.w / window.w,
                        .h = obstacle.h / window.h}});
            }
            std::ranges::stable_sort(nearest,
                [](const auto &left, const auto &right) { return left.first < right.first; });
            for (const auto &obstacle : std::span(nearest).first(
                     std::min(nearest.size(), static_cast<std::size_t>(MAX_OBSTACLES)))) {
                out.push_back(obstacle.second);
            }
        }
    void sample_transition(std::span<const TransitionFrame> published, double time,
        SheetGrid &positions, SheetGrid &velocities) noexcept {
        const int count = static_cast<int>(published.size());
        const double frame_pos = std::clamp(time / STEP_SECONDS, 0.0, static_cast<double>(count - 1));
        const int frame_before = std::min(static_cast<int>(frame_pos), count - 2);
        sample_transition(published[static_cast<std::size_t>(frame_before)],
            published[static_cast<std::size_t>(frame_before + 1)],
            time - frame_before * STEP_SECONDS, positions, velocities);
    }
    void sample_transition(const TransitionFrame &before, const TransitionFrame &after, double time,
        SheetGrid &positions, SheetGrid &velocities) noexcept {
        const double frame_pos = std::clamp(time / STEP_SECONDS, 0.0, 1.0);
        constexpr int frame_before = 0;
        const double f = frame_pos - frame_before, f2 = f * f, f3 = f2 * f;
        const double h00 = 2 * f3 - 3 * f2 + 1, h10 = f3 - 2 * f2 + f;
        const double h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
        const double d00 = (6 * f2 - 6 * f) / STEP_SECONDS, d10 = 3 * f2 - 4 * f + 1;
        const double d01 = (-6 * f2 + 6 * f) / STEP_SECONDS, d11 = 3 * f2 - 2 * f;
        const double extra = std::clamp(time - STEP_SECONDS, 0.0, STEP_SECONDS);
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const auto &a = before[i], &b = after[i];
            const Vec3 pa{a.position.x, a.position.y, a.position.z};
            const Vec3 va{a.velocity.x, a.velocity.y, a.velocity.z};
            const Vec3 pb{b.position.x, b.position.y, b.position.z};
            const Vec3 vb{b.velocity.x, b.velocity.y, b.velocity.z};
            if (i < GRID) {
                positions[i] = lerp(pa, pb, f);
                velocities[i] = lerp(va, vb, f);
                continue;
            }
            positions[i] = add(add(mul(pa, h00), mul(va, h10 * STEP_SECONDS)),
                add(mul(pb, h01), mul(vb, h11 * STEP_SECONDS)));
            velocities[i] = add(add(mul(pa, d00), mul(va, d10)), add(mul(pb, d01), mul(vb, d11)));
            
            positions[i] = add(positions[i], mul(velocities[i], extra));
        }
    }
    void settle_open(SheetGrid &positions, SheetGrid &velocities, double time, double length) noexcept {
        constexpr double from = .84;
        const double blend = smoothstep(from, 1, time / length);
        const double progress = std::clamp((time / length - from) / (1 - from), 0.0, 1.0);
        const double rate = 6 * progress * (1 - progress) / (1 - from) / length;
        const auto rest = rest_grid();
        for (std::size_t i = 0; i < positions.size(); ++i) {
            velocities[i] = add(mul(velocities[i], 1 - blend), mul(sub(rest[i], positions[i]), rate));
            positions[i] = lerp(positions[i], rest[i], blend);
        }
    }
    double transition_opacity(Transition kind, double time, double length,
        double initial_opacity, int outside_frame) noexcept {
        if (kind == Transition::Open) return smoothstep(0, 0.08, time / length);
        const double outside_time = outside_frame * STEP_SECONDS;
        return initial_opacity * (1 - smoothstep(outside_time, std::max(outside_time + STEP_SECONDS, length), time));
    }
}
