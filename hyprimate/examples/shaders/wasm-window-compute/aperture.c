#include "hyprimate_window_v1.h"

static uint32_t seed_offset;

HYPRIMATE_ENTRY("begin") int32_t begin(void) {
    HyprimateWindowObservationV1 observation;
    if (hyprimate_window_observation(&observation) != 0) return 1;
    seed_offset = (uint32_t)(observation.acquisition_seed >> 17) & 255u;
    return 0;
}

HYPRIMATE_ENTRY("observe") int32_t observe(void) {
    HyprimateWindowObservationV1 observation;
    if (hyprimate_window_observation(&observation) != 0) return 1;
    HyprimateWindowStepResultV1 result = {0};
    result.status = observation.event_elapsed_s < observation.requested_duration_s
        ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
    if (result.status == HYPRIMATE_WINDOW_DRAW && (observation.flags & HYPRIMATE_WINDOW_EVENT_ENTRY)) {
        result.action = HYPRIMATE_WINDOW_DRIVE;
        for (unsigned i = 0; i < 4; ++i) result.body[i] = observation.goal_body[i];
    }
    return hyprimate_window_step_result(&result);
}

HYPRIMATE_ENTRY("project") int32_t project(void) {
    HyprimateWindowObservationV1 observation;
    if (hyprimate_window_observation(&observation) != 0 ||
        !(observation.requested_duration_s > observation.event_elapsed_s)) return 1;
    double t = observation.event_elapsed_s / observation.requested_duration_s;
    double smooth = t * t * (3.0 - 2.0 * t);
    HyprimateParameterV1 advance = {HYPRIMATE_BOOL, 0, {t > 0.0, 0, 0, 0}};
    HyprimateParameterV1 front = {HYPRIMATE_INT, 0, {(uint32_t)(smooth * 1024.0), 0, 0, 0}};
    HyprimateParameterV1 seed = {HYPRIMATE_INT, 0, {seed_offset, 0, 0, 0}};
    if (hyprimate_set_parameter(0, &advance) || hyprimate_set_parameter(1, &front) ||
        hyprimate_set_parameter(2, &seed)) return 1;
    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = observation.capture[2];
    pose.bounds[3] = observation.capture[3];
    pose.progress = (float)t;
    return hyprimate_window_pose_result(&pose);
}
