#include "hyprimate_window_v1.h"
#include "hyprimate_window_worker_v3.h"

#include <stdint.h>

#define HANDOFF_BYTES 15080u

static float positions[12] = {
    -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f,
    -0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f,
};
static const float colors[24] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
};
static uint8_t handoff[HANDOFF_BYTES];

HYPRIMATE_ENTRY("begin")
int32_t begin(void) {
    HyprimateWindowObservationV1 observation = {0};
    return hyprimate_window_observation(&observation) == 0 &&
        observation.phase == HYPRIMATE_WINDOW_INITIALIZE ? 0 : 1;
}

HYPRIMATE_ENTRY("observe")
int32_t observe(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_OBSERVE || observation.event != HYPRIMATE_RESIZE) return 1;
    HyprimateWindowStepResultV1 result = {0};
    result.status = HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

HYPRIMATE_ENTRY("project_handoff")
int32_t project_handoff(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_PROJECT || observation.event != HYPRIMATE_RESIZE) return 1;
    for (uint32_t i = 0; i < HANDOFF_BYTES; ++i) handoff[i] = (uint8_t)(i * 37u + 11u);
    handoff[0] = 'P'; handoff[1] = 'I'; handoff[2] = 'H'; handoff[3] = '1';
    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = observation.capture[2];
    pose.bounds[3] = observation.capture[3];
    if (hyprimate_window_pose_result(&pose) != 0 ||
        hyprimate_window_stage_output(0, positions, sizeof positions) != 0 ||
        hyprimate_window_stage_output(1, colors, sizeof colors) != 0) return 1;
    return hyprimate_worker_stage_handoff(handoff, sizeof handoff);
}
