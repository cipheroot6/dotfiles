#include "hyprimate_window_v1.h"

static HyprimateWindowObservationV1 observation;
static HyprimateWindowPoseResultV1 pose;
static uint64_t observed_tick;
static unsigned projected;

HYPRIMATE_ENTRY("initialize") int initialize(void) {
    return hyprimate_window_observation(&observation) || observation.event != HYPRIMATE_CLOSE;
}

HYPRIMATE_ENTRY("observe") int observe(void) {
    if (hyprimate_window_observation(&observation) || observation.tick <= observed_tick)
        return 1;
    // Only the off-centre fault specimen consumes its entire fuel quantum.
    if (observation.body[0] < 64.0)
        for (;;) __asm__ volatile("");
    observed_tick = observation.tick;
    projected = 0;
    const HyprimateWindowStepResultV1 step = {
        .status = observation.event_elapsed_s < observation.requested_duration_s
            ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE,
    };
    return hyprimate_window_step_result(&step);
}

HYPRIMATE_ENTRY("project") int project(void) {
    if (hyprimate_window_observation(&observation) || observation.tick != observed_tick || projected)
        return 1;
    projected = 1;
    pose.bounds[2] = observation.capture[2];
    pose.bounds[3] = observation.capture[3];
    pose.progress = (float)(observation.event_elapsed_s / observation.requested_duration_s);
    return hyprimate_window_pose_result(&pose);
}
