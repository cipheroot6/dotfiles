#include "hyprimate_window_v1.h"

static uint64_t last_promoted_tick;

static uint32_t step_count;
static uint32_t random_state;
static float positions[12];
static const float colors[24] = {
    1, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1,
    1, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1,
};

HYPRIMATE_ENTRY("begin")
int32_t begin(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_INITIALIZE ||
        hyprimate_window_last_promoted_tick(&last_promoted_tick) != 0 || last_promoted_tick != 0) return 1;
    random_state = (uint32_t)(observation.acquisition_seed ^ observation.event_seed ^ 0x9e3779b9u);
    if (random_state == 0) random_state = 1;
    step_count = 0;
    return 0;
}

HYPRIMATE_ENTRY("observe")
int32_t observe(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_OBSERVE ||
        hyprimate_window_last_promoted_tick(&last_promoted_tick) != 0) return 1;

    ++step_count;
    random_state = random_state * 1664525u + 1013904223u;

    HyprimateWindowStepResultV1 result = {0};
    result.status = HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

static int32_t project_buffers(uint32_t material_only) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_PROJECT || step_count == 0 ||
        hyprimate_window_last_promoted_tick(&last_promoted_tick) != 0) return 1;

    /* The output depends on persistent per-Store state, not on a replay call. */
    const float phase = step_count < 3u ? 0.25f * (float)(step_count + 1u) : 1.0f;
    union {
        float value;
        uint32_t bits;
    } encoded_phase = {phase};
    HyprimateParameterV1 parameter = {0};
    parameter.type = HYPRIMATE_FLOAT;
    parameter.words[0] = encoded_phase.bits;
    if (hyprimate_set_parameter(0, &parameter) != 0) return 1;

    float x_offset = 0.0f;
    switch ((step_count - 1u) % 3u) {
        case 0: x_offset = -0.5f; break;
        case 1: x_offset = 0.0f; break;
        default: x_offset = 0.25f; break;
    }
    positions[0] = -0.4f + x_offset;
    positions[1] = -0.6f;
    positions[2] = 0.4f + x_offset;
    positions[3] = -0.6f;
    positions[4] = 0.4f + x_offset;
    positions[5] = 0.6f;
    positions[6] = -0.4f + x_offset;
    positions[7] = -0.6f;
    positions[8] = 0.4f + x_offset;
    positions[9] = 0.6f;
    positions[10] = -0.4f + x_offset;
    positions[11] = 0.6f;
    if (hyprimate_window_stage_output(0, positions, sizeof positions) != 0) return 1;
    if (material_only) {
        static float material[4] = {1, 1, 1, 1};
        material[0] = step_count == 1u ? 1.0f : 0.5f;
        if (hyprimate_window_stage_output(1, material, sizeof material) != 0) return 1;
    } else if (hyprimate_window_stage_output(1, colors, sizeof colors) != 0) {
        return 1;
    }

    HyprimateWindowPoseResultV1 pose = {0};
    /* Encode the test receipt without moving the origin or excluding the clip. */
    pose.bounds[2] = 32.0 + (double)last_promoted_tick;
    pose.bounds[3] = 32.0;
    if (step_count == 3u) {
        pose.clip[0] = 0.0;
        pose.clip[1] = 0.0;
        pose.clip[2] = 16.0;
        pose.clip[3] = 32.0;
        pose.flags = HYPRIMATE_WINDOW_CLIP_PRESENT;
    }
    pose.progress = (float)(random_state >> 24) / 255.0f;
    return hyprimate_window_pose_result(&pose);
}

HYPRIMATE_ENTRY("project")
int32_t project(void) { return project_buffers(0); }

HYPRIMATE_ENTRY("project_material")
int32_t project_material(void) { return project_buffers(1); }

static uint32_t extent_step_count;
static uint64_t extent_last_promoted_tick;

static int32_t extent_set_int(uint32_t slot, int32_t number) {
    HyprimateParameterV1 parameter = {0};
    parameter.type = HYPRIMATE_INT;
    parameter.words[0] = (uint32_t)number;
    return hyprimate_set_parameter(slot, &parameter);
}

HYPRIMATE_ENTRY("indexed_prefix_project")
int32_t indexed_prefix_project(void) {
    HyprimateWindowObservationV1 observation = {0};
    static const float vertices[12] = {
        -0.75f, -0.75f, 0.75f, -0.75f, 0.0f, 0.75f,
        -0.75f, -0.75f, 0.75f, -0.75f, 0.0f, 0.75f,
    };
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_PROJECT || step_count == 0) return 1;
    const int32_t count = observation.acquisition_seed == 0x243f6a8885a308d3ULL ? 4 :
        step_count == 1 ? 9 : step_count == 2 ? 0 : step_count == 3 ? 3 : 6;
    const uint32_t vertex_count = step_count == 1 ? 6 : step_count == 2 ? 0 : 3;
    if (extent_set_int(0, count) != 0 ||
        hyprimate_window_stage_output(0, vertex_count ? vertices : 0,
            vertex_count * 2 * sizeof(float)) != 0 ||
        hyprimate_window_stage_output(1, vertex_count ? colors : 0,
            vertex_count * 4 * sizeof(float)) != 0) return 1;
    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = pose.bounds[3] = 32;
    return hyprimate_window_pose_result(&pose);
}

static int32_t extent_set_bool(uint32_t slot, int32_t enabled) {
    HyprimateParameterV1 parameter = {0};
    parameter.type = HYPRIMATE_BOOL;
    parameter.words[0] = (uint32_t)(enabled != 0);
    return hyprimate_set_parameter(slot, &parameter);
}

HYPRIMATE_ENTRY("extent_begin")
int32_t extent_begin(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_INITIALIZE ||
        hyprimate_window_last_promoted_tick(&extent_last_promoted_tick) != 0 ||
        extent_last_promoted_tick != 0) return 1;
    extent_step_count = 0;
    return 0;
}

HYPRIMATE_ENTRY("extent_observe")
int32_t extent_observe(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_OBSERVE ||
        hyprimate_window_last_promoted_tick(&extent_last_promoted_tick) != 0) return 1;
    ++extent_step_count;
    HyprimateWindowStepResultV1 result = {0};
    result.status = HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

static int32_t project_extent(uint32_t field_feedback) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0 ||
        observation.phase != HYPRIMATE_WINDOW_PROJECT || extent_step_count == 0 ||
        hyprimate_window_last_promoted_tick(&extent_last_promoted_tick) != 0) return 1;

    int32_t width = 13, height = 8, run = 1, feedback_delta = 4;
    switch (extent_step_count) {
        case 1: width = 2; height = 3; feedback_delta = 1; break;
        case 2: width = 9; height = 7; run = 0; feedback_delta = 2; break;
        case 3: width = 4; height = 11; feedback_delta = 3; break;
        default: break;
    }
    if (field_feedback) {
        run = (int32_t)(extent_step_count % 2u);
        feedback_delta = extent_step_count == 3u ? 1 : 3;
    }
    if (extent_set_int(0, width) != 0 || extent_set_int(1, height) != 0 ||
        extent_set_bool(2, run) != 0 || extent_set_int(3, feedback_delta) != 0) return 1;

    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = 32.0 + (double)extent_last_promoted_tick;
    pose.bounds[3] = 32.0;
    pose.progress = (float)extent_step_count / 10.0f;
    return hyprimate_window_pose_result(&pose);
}

HYPRIMATE_ENTRY("extent_project")
int32_t extent_project(void) { return project_extent(0); }

HYPRIMATE_ENTRY("feedback_project")
int32_t feedback_project(void) { return project_extent(1); }

/* Test that unavailable does not write the destination, including wrong phases. */
static int32_t layout_unavailable(void) {
    HyprimateWindowOutputLayoutV1 layout = {0};
    layout.owner[0] = 123.0;
    return hyprimate_window_output_layout(&layout) == HYPRIMATE_WINDOW_OUTPUT_LAYOUT_UNAVAILABLE &&
        layout.owner[0] == 123.0 && layout.count == 0;
}

HYPRIMATE_ENTRY("layout_begin")
int32_t layout_begin(void) { return layout_unavailable() ? begin() : 1; }

HYPRIMATE_ENTRY("layout_observe")
int32_t layout_observe(void) {
    HyprimateWindowObservationV1 observation = {0};
    if (hyprimate_window_observation(&observation) != 0) return 1;
    if (observation.acquisition_seed == 99) {
        HyprimateWindowOutputLayoutV1 layout = {0};
        if (hyprimate_window_output_layout(&layout) != HYPRIMATE_WINDOW_OUTPUT_LAYOUT_OK ||
            layout.count != 2 || layout.reserved ||
            layout.owner[0] != -175 || layout.owner[1] != -40 ||
            layout.owner[2] != 1920 || layout.owner[3] != 1080 ||
            layout.boxes[0][0] != -175 || layout.boxes[0][1] != -40 ||
            layout.boxes[0][2] != 1920 || layout.boxes[0][3] != 1080 ||
            layout.boxes[1][0] != 1745 || layout.boxes[1][1] != 60 ||
            layout.boxes[1][2] != 1280 || layout.boxes[1][3] != 720) return 1;
        for (unsigned i = 2; i < HYPRIMATE_WINDOW_MAX_OUTPUTS; ++i)
            for (unsigned j = 0; j < 4; ++j)
                if (layout.boxes[i][j] != 0) return 1;
    } else if (!layout_unavailable()) return 1;
    ++step_count;
    HyprimateWindowStepResultV1 result = {0};
    result.status = HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&result);
}

HYPRIMATE_ENTRY("layout_project")
int32_t layout_project(void) {
    return layout_unavailable() ? project_buffers(0) : 1;
}
