#include "hyprimate_window_v1.h"

static uint32_t heap_count;

static int32_t set_float(uint32_t slot, float number) {
    union { float f; uint32_t u; } bits = {number};
    HyprimateParameterV1 value = {0};
    value.type = HYPRIMATE_FLOAT;
    value.words[0] = bits.u;
    return hyprimate_set_parameter(slot, &value);
}

HYPRIMATE_ENTRY("capture_begin")
int32_t capture_begin(void) { heap_count = 0; return 0; }

HYPRIMATE_ENTRY("capture_observe")
int32_t capture_observe(void) {
    HyprimateWindowObservationV1 input = {0};
    if (hyprimate_window_observation(&input)) return 1;
    ++heap_count;
    if (input.acquisition_seed != 101 && set_float(0, (float)input.tick / 10.0f)) return 1;
    if (input.acquisition_seed == 102) {
        HyprimateParameterV1 invalid = {0};
        invalid.type = HYPRIMATE_INT;
        if (hyprimate_set_parameter(0, &invalid)) return 1;
    }
    if (input.acquisition_seed == 103) __builtin_trap();
    HyprimateWindowStepResultV1 result = {0};
    result.status = input.acquisition_seed == 104 ? 999 : HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

static int32_t pose(float progress) {
    HyprimateWindowPoseResultV1 result = {0};
    result.bounds[2] = result.bounds[3] = 32;
    result.progress = progress;
    return hyprimate_window_pose_result(&result);
}

HYPRIMATE_ENTRY("capture_live_project")
int32_t capture_live_project(void) {
    if (set_float(0, (float)heap_count / 10.0f) || set_float(1, 0.0f)) return 1;
    return pose((float)heap_count / 10.0f);
}

HYPRIMATE_ENTRY("capture_project")
int32_t capture_project(void) {
    HyprimateWindowObservationV1 input = {0};
    if (hyprimate_window_observation(&input)) return 1;
    if (input.capture[2] == 31.0) __builtin_trap();
    HyprimateParameterV1 model = {0}, history = {0};
    if (hyprimate_parameter(0, &model) || hyprimate_parameter(3, &history)) return 1;
    ++heap_count;
    if (hyprimate_set_parameter(0, &model) || hyprimate_set_parameter(1, &history) ||
        hyprimate_set_parameter(2, &model)) return 1;
    return pose((float)heap_count / 10.0f);
}

HYPRIMATE_ENTRY("capture_wrong_signature")
int32_t capture_wrong_signature(int32_t argument) { return argument; }

HYPRIMATE_ENTRY("capture_forbidden_undeclared")
int32_t capture_forbidden_undeclared(void) {
    return set_float(3, 0.5f) == 0 ? pose(0.5f) : 1;
}

HYPRIMATE_ENTRY("capture_trap")
int32_t capture_trap(void) { __builtin_trap(); }

HYPRIMATE_ENTRY("capture_forbidden_owner")
int32_t capture_forbidden_owner(void) {
    uint64_t tick = 0;
    return hyprimate_window_last_promoted_tick(&tick) == 0 ? pose(0.5f) : 1;
}
