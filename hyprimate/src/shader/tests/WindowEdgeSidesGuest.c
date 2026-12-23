#include "hyprimate_window_v1.h"

static uint32_t initial_sides;
static uint32_t observed_sides;
static uint32_t observations;

HYPRIMATE_ENTRY("begin") int32_t begin(void) {
    HyprimateWindowObservationV1 input;
    if (hyprimate_window_observation(&input) || input.reserved) return 1;
    initial_sides = hyprimate_window_edge_sides();
    return 0;
}

HYPRIMATE_ENTRY("observe") int32_t observe(void) {
    HyprimateWindowObservationV1 input;
    if (hyprimate_window_observation(&input) || input.reserved) return 1;
    observed_sides = hyprimate_window_edge_sides();
    if ((observations++ == 0 && observed_sides != initial_sides) ||
        (((input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) || input.event == HYPRIMATE_MOVE ||
          input.event == HYPRIMATE_RESIZE) && observed_sides != 0)) return 1;
    const HyprimateWindowStepResultV1 step = {.status = HYPRIMATE_WINDOW_DRAW};
    return hyprimate_window_step_result(&step);
}

HYPRIMATE_ENTRY("project") int32_t project(void) {
    if (hyprimate_window_edge_sides() != observed_sides) return 1;
    const HyprimateWindowPoseResultV1 pose = {
        .bounds = {0, 0, 32, 32}, .progress = (float)observed_sides / 64.0f};
    return hyprimate_window_pose_result(&pose);
}
