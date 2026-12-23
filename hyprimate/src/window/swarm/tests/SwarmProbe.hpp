#pragma once
#include "hyprimate_window_v1.h"
#include "SwarmSnapshot.hpp"

namespace hyprimate {
// Test-only command encoded in the existing opaque observation record.
inline void swarm_probe_command(Swarm &swarm, const HyprimateWindowObservationV1 &cmd) {
    SwarmParams p;
    p.count = static_cast<int>(cmd.edge);
    p.speed = cmd.work_area[0]; p.stagger = cmd.work_area[1];
    p.cohesion = cmd.work_area[2]; p.separation = cmd.work_area[3];
    p.responsiveness = cmd.pointer[0]; p.settling = cmd.pointer[1];
    p.wander = cmd.edge_frame[0]; p.variation = cmd.edge_frame[1];
    const auto box = [](const double *v) { return Box{v[0], v[1], v[2], v[3]}; };
    const SwarmPlacement place{box(cmd.capture), box(cmd.body), box(cmd.screen)};
    switch (cmd.event) {
    case 0: swarm.begin(Transition::Open, p, cmd.event_seed, place, EdgeSet{15}, cmd.requested_duration_s); break;
    case 1: swarm.begin_movement(p, cmd.event_seed, place); break;
    case 2: swarm.update_movement(place); break;
    case 3: swarm.set_movement_params(p); break;
    case 4: swarm.advance(cmd.delta_s, cmd.flags != 0); break;
    case 5: swarm.begin(Transition::Close, p, cmd.event_seed, place, EdgeSet{15}, cmd.requested_duration_s); break;
    case 6: swarm.reset(); break;
    case 7: SwarmTestAccess::crowded_edge_case(swarm); break;
    }
}
}
