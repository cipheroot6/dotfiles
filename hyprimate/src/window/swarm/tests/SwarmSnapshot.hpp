#pragma once

#include <bit>
#include <cstdint>
#include <vector>
#include "window/swarm/Swarm.hpp"

namespace hyprimate {
// Explicit wire words: no object representation, pointers, capacity or padding.
struct SwarmTestAccess {
    std::vector<std::uint64_t> words;
    void add(double x) { words.push_back(std::bit_cast<std::uint64_t>(x)); }
    void add(std::uint64_t x) { words.push_back(x); }
    void add(Vec2 x) { add(x.x); add(x.y); }
    void add(Box x) { add(x.x); add(x.y); add(x.w); add(x.h); }
    void add(const SwarmParams &p) {
        add(static_cast<std::uint64_t>(p.count)); add(p.speed); add(p.stagger);
        add(p.cohesion); add(p.separation); add(p.responsiveness); add(p.settling);
        add(p.wander); add(p.variation);
    }
    void add(const SwarmAgent &a) {
        add(a.tile); add(a.home); add(a.fit); add(a.reach); add(a.position);
        add(a.heading); add(a.rest); add(a.turn); add(a.lock); add(a.travel); add(a.walk);
        add(static_cast<std::uint64_t>(a.visible)); add(a.velocity); add(a.exit);
        add(a.delay); add(a.due); add(a.pace); add(a.grip); add(a.pace_draw);
        add(a.grip_draw); add(a.reaction_draw); add(a.arc_draw); add(a.reaction);
        add(a.pause); add(a.settle_wait); add(a.arc); add(a.weave); add(a.weave_rate);
        add(a.gait); add(a.gait_rate); add(static_cast<std::uint64_t>(a.docked));
        add(static_cast<std::uint64_t>(a.leaving)); add(static_cast<std::uint64_t>(a.gone));
    }
    void add(const std::vector<std::uint32_t> &v) {
        add(static_cast<std::uint64_t>(v.size()));
        for (auto x : v) add(static_cast<std::uint64_t>(x));
    }
    static void crowded_edge_case(Swarm &swarm) {
        if (swarm.m_agents.size() < 2) return;
        auto &first = swarm.m_agents[0];
        auto &second = swarm.m_agents[1];
        first.position = {-0.0, 0.0};
        second.position = {0.0, -0.0};
        first.velocity = {-0.0, 0.0};
        second.velocity = {0.0, -0.0};
        first.visible = second.visible = true;
        first.docked = second.docked = false;
        first.delay = second.delay = 0.0;
        first.pause = 0.0;
        second.pause = 1.0 / 240.0;
        first.due = second.due = 0.0;
    }
    static std::vector<std::uint64_t> snapshot(const Swarm &s) {
        SwarmTestAccess a;
        a.add(static_cast<std::uint64_t>(s.m_phase)); a.add(s.m_params);
        a.add(static_cast<std::uint64_t>(s.m_agents.size()));
        for (const auto &agent : s.m_agents) a.add(agent);
        a.add(static_cast<std::uint64_t>(s.m_rows)); a.add(s.m_origin); a.add(s.m_size);
        a.add(s.m_body); a.add(s.m_screen); a.add(s.m_spacing); a.add(s.m_shift);
        a.add(s.m_window_speed); a.add(s.m_still); a.add(s.m_time); a.add(s.m_rounding);
        a.add(s.m_accumulator); a.add(s.m_requested_ms); a.add(s.m_elapsed_ms);
        a.add(s.m_simulation_seconds); a.add(s.m_rng);
        a.add(s.m_cell_start); a.add(s.m_cell_items); a.add(s.m_cell_of);
        return a.words;
    }
};
}
