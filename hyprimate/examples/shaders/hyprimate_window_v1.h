#ifndef HYPRIMATE_WINDOW_V1_H
#define HYPRIMATE_WINDOW_V1_H

#include <stddef.h>
#include <float.h>
#include <stdint.h>
#include "hyprimate_wasm_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* All records are little-endian. Optional absent fields and reserved fields are zero. */
enum HyprimateWindowPhaseV1 {
    HYPRIMATE_WINDOW_INITIALIZE = 0, HYPRIMATE_WINDOW_OBSERVE = 1, HYPRIMATE_WINDOW_PROJECT = 2
};
enum HyprimateWindowEdgeV1 {
    HYPRIMATE_WINDOW_EDGE_NONE = 0, HYPRIMATE_WINDOW_EDGE_TOP = 1,
    HYPRIMATE_WINDOW_EDGE_BOTTOM = 2, HYPRIMATE_WINDOW_EDGE_LEFT = 3, HYPRIMATE_WINDOW_EDGE_RIGHT = 4
};
enum HyprimateWindowFlagsV1 {
    HYPRIMATE_WINDOW_EVENT_ENTRY = 1u << 0, HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY = 1u << 1,
    HYPRIMATE_WINDOW_DYING = 1u << 2, HYPRIMATE_WINDOW_STALLED = 1u << 3,
    HYPRIMATE_WINDOW_MOVE_HELD = 1u << 4, HYPRIMATE_WINDOW_RESIZE_HELD = 1u << 5,
    HYPRIMATE_WINDOW_MOVEMENT_ENABLED = 1u << 6, HYPRIMATE_WINDOW_OPEN_ENABLED = 1u << 7,
    HYPRIMATE_WINDOW_WORKSPACE_VISIBLE = 1u << 8, HYPRIMATE_WINDOW_WORKSPACE_MOVING = 1u << 9,
    HYPRIMATE_WINDOW_PINNED = 1u << 10, HYPRIMATE_WINDOW_POINTER_VALID = 1u << 11,
    HYPRIMATE_WINDOW_WORKSPACE_BYPASS = 1u << 12
};
enum HyprimateWindowEdgeSidesV1 {
    HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE = 1u << 0,
    HYPRIMATE_WINDOW_EDGE_SIDES_TOP = 1u << HYPRIMATE_WINDOW_EDGE_TOP,
    HYPRIMATE_WINDOW_EDGE_SIDES_BOTTOM = 1u << HYPRIMATE_WINDOW_EDGE_BOTTOM,
    HYPRIMATE_WINDOW_EDGE_SIDES_LEFT = 1u << HYPRIMATE_WINDOW_EDGE_LEFT,
    HYPRIMATE_WINDOW_EDGE_SIDES_RIGHT = 1u << HYPRIMATE_WINDOW_EDGE_RIGHT,
    HYPRIMATE_WINDOW_EDGE_SIDES_ALONE = 1u << 5
};
enum HyprimateWindowMotionFlagsV1 {
    HYPRIMATE_WINDOW_MOTION_SAMPLE = 1u << 0, HYPRIMATE_WINDOW_TRANSLATED = 1u << 1,
    HYPRIMATE_WINDOW_RESIZED = 1u << 2, HYPRIMATE_WINDOW_CAPTURE_CHANGED = 1u << 3,
    HYPRIMATE_WINDOW_LAYOUT_ANIMATED = 1u << 4, HYPRIMATE_WINDOW_WORKSPACE_SHIFTED = 1u << 5,
    HYPRIMATE_WINDOW_PRESENTED_GEOMETRY = 1u << 6, HYPRIMATE_WINDOW_SELECTED_MOTION_ACTIVE = 1u << 7
};
enum HyprimateWindowStatusV1 {
    HYPRIMATE_WINDOW_DECLINE = 0, HYPRIMATE_WINDOW_DRAW = 1,
    HYPRIMATE_WINDOW_NATIVE = 2, HYPRIMATE_WINDOW_COMPLETE = 3
};
enum HyprimateWindowActionV1 {
    HYPRIMATE_WINDOW_ACTION_NONE = 0, HYPRIMATE_WINDOW_DRIVE = 1, HYPRIMATE_WINDOW_RELEASE = 2
};
enum HyprimateWindowPoseFlagsV1 { HYPRIMATE_WINDOW_CLIP_PRESENT = 1u << 0 };
#define HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT UINT32_MAX

typedef struct {
    uint64_t tick, acquisition_seed, event_seed;
    uint32_t event, previous_event, phase, flags, motion_flags, edge, opening_edge, reserved;
    double delta_s, event_elapsed_s, sample_s, requested_duration_s, scale;
    double body[4], capture[4], goal_body[4], rest_capture[4], screen[4], work_area[4];
    double motion_from_body[4], motion_from_capture[4], motion_body[4], motion_capture[4];
    double pointer[2];
    /* edge_distance, capture_far, body_near, body_far, body_t0, body_t1 */
    double edge_frame[6];
    double presented_body[4], previous_presented_body[4];
} HyprimateWindowObservationV1;

/* Adjusted logical coordinates share a top-left origin (+X right, +Y down).
 * Rectangles are half-open. Cursor availability does not imply it is inside
 * the body: preserve the signed position for gestures starting outside it. */
static inline int hyprimate_window_local_cursor(
    const HyprimateWindowObservationV1 *observation, double out[2]) {
    out[0] = out[1] = 0;
    if (!(observation->flags & HYPRIMATE_WINDOW_POINTER_VALID)) return 0;
    const double x = observation->pointer[0] - observation->body[0];
    const double y = observation->pointer[1] - observation->body[1];
    if (!(x >= -DBL_MAX && x <= DBL_MAX && y >= -DBL_MAX && y <= DBL_MAX)) return 0;
    out[0] = x;
    out[1] = y;
    return 1;
}

/* Raw observed position delta per sample second, not presented geometry,
 * delta_s, or the derivative of the size. A stationary valid sample is zero
 * with a true return; missing input is zero with a false return. */
static inline int hyprimate_window_drag_velocity(
    const HyprimateWindowObservationV1 *observation, double out[2]) {
    out[0] = out[1] = 0;
    const double sample = observation->sample_s;
    if (!(observation->motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) ||
        !(sample > 0 && sample <= DBL_MAX)) return 0;
    const double x = (observation->motion_body[0] - observation->motion_from_body[0]) / sample;
    const double y = (observation->motion_body[1] - observation->motion_from_body[1]) / sample;
    if (!(x >= -DBL_MAX && x <= DBL_MAX && y >= -DBL_MAX && y <= DBL_MAX)) return 0;
    out[0] = x;
    out[1] = y;
    return 1;
}

/* Opt in with window_lifecycle.output_layout: true (synchronous lifecycle
 * with Move or Resize). Rectangles are x, y, width, height in adjusted logical
 * coordinates shared with observation body and capture. Available only during
 * mapped Move/Resize Observe; a return of 1 means unavailable and leaves the
 * destination untouched. Unused boxes and reserved are zero. No output
 * identifiers or native handles are exposed. */
#define HYPRIMATE_WINDOW_MAX_OUTPUTS 32
typedef struct {
    double owner[4];
    uint32_t count, reserved;
    double boxes[HYPRIMATE_WINDOW_MAX_OUTPUTS][4];
} HyprimateWindowOutputLayoutV1;

enum HyprimateWindowOutputLayoutStatusV1 {
    HYPRIMATE_WINDOW_OUTPUT_LAYOUT_OK = 0, HYPRIMATE_WINDOW_OUTPUT_LAYOUT_UNAVAILABLE = 1
};

typedef struct {
    uint32_t status, action, reserved[2];
    double body[4];
} HyprimateWindowStepResultV1;

typedef struct {
    double bounds[4], clip[4];
    float progress;
    uint32_t flags;
} HyprimateWindowPoseResultV1;

#ifdef __cplusplus
#define HYPRIMATE_WINDOW_ASSERT(c, m) static_assert(c, m)
#define HYPRIMATE_WINDOW_ALIGNOF(t) alignof(t)
#else
#define HYPRIMATE_WINDOW_ASSERT(c, m) _Static_assert(c, m)
#define HYPRIMATE_WINDOW_ALIGNOF(t) _Alignof(t)
#endif
HYPRIMATE_WINDOW_ASSERT(sizeof(HyprimateWindowObservationV1) == 544, "observation wire size");
HYPRIMATE_WINDOW_ASSERT(HYPRIMATE_WINDOW_ALIGNOF(HyprimateWindowObservationV1) == 8, "observation alignment");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, event) == 24, "observation event offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, delta_s) == 56, "observation clock offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, body) == 96, "observation geometry offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, pointer) == 416, "observation pointer offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, edge_frame) == 432, "observation edge offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowObservationV1, presented_body) == 480, "observation presented offset");
HYPRIMATE_WINDOW_ASSERT(sizeof(HyprimateWindowOutputLayoutV1) == 1064, "output layout wire size");
HYPRIMATE_WINDOW_ASSERT(HYPRIMATE_WINDOW_ALIGNOF(HyprimateWindowOutputLayoutV1) == 8, "output layout alignment");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowOutputLayoutV1, count) == 32, "output layout count offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowOutputLayoutV1, boxes) == 40, "output layout boxes offset");
HYPRIMATE_WINDOW_ASSERT(sizeof(HyprimateWindowStepResultV1) == 48, "step wire size");
HYPRIMATE_WINDOW_ASSERT(HYPRIMATE_WINDOW_ALIGNOF(HyprimateWindowStepResultV1) == 8, "step alignment");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowStepResultV1, body) == 16, "step body offset");
HYPRIMATE_WINDOW_ASSERT(sizeof(HyprimateWindowPoseResultV1) == 72, "pose wire size");
HYPRIMATE_WINDOW_ASSERT(HYPRIMATE_WINDOW_ALIGNOF(HyprimateWindowPoseResultV1) == 8, "pose alignment");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowPoseResultV1, progress) == 64, "pose progress offset");
HYPRIMATE_WINDOW_ASSERT(offsetof(HyprimateWindowPoseResultV1, flags) == 68, "pose flags offset");
#undef HYPRIMATE_WINDOW_ASSERT
#undef HYPRIMATE_WINDOW_ALIGNOF

#if defined(__wasm32__)
#define HYPRIMATE_WINDOW_IMPORT(name) __attribute__((import_module("hyprimate_window_v1"), import_name(name)))
int32_t hyprimate_window_observation(HyprimateWindowObservationV1 *observation) HYPRIMATE_WINDOW_IMPORT("observation");
int32_t hyprimate_window_step_result(const HyprimateWindowStepResultV1 *result) HYPRIMATE_WINDOW_IMPORT("step_result");
int32_t hyprimate_window_pose_result(const HyprimateWindowPoseResultV1 *result) HYPRIMATE_WINDOW_IMPORT("pose_result");
int32_t hyprimate_window_stage_output(uint32_t slot, const void *data, uint32_t bytes) HYPRIMATE_WINDOW_IMPORT("stage_output");
int32_t hyprimate_window_last_promoted_tick(uint64_t *tick) HYPRIMATE_WINDOW_IMPORT("last_promoted_tick");
int32_t hyprimate_window_edge_sides(void) HYPRIMATE_WINDOW_IMPORT("edge_sides");
int32_t hyprimate_window_output_layout(HyprimateWindowOutputLayoutV1 *layout) HYPRIMATE_WINDOW_IMPORT("output_layout");
#undef HYPRIMATE_WINDOW_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
