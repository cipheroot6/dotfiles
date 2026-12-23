#include "hyprimate_window_worker_v1.h"
#include "hyprimate_window_worker_v3.h" /* v3 handoff/publication is available when opted in. */

static const float positions[6] = {-1, -1, 3, -1, -1, 3};

HYPRIMATE_ENTRY("simulate") int32_t simulate(void) {
    HyprimateWindowWorkerJobV1 job = {0};
    HyprimateWindowPoseResultV1 pose = {0};
    HyprimateWindowWorkerResultV1 result = {0};
    if (hyprimate_worker_job(&job) != 0) return 1;
    for (unsigned i = 0; i < 4; ++i) pose.bounds[i] = job.observation.capture[i];
    result.status = HYPRIMATE_WINDOW_WORKER_POSE;
    if (hyprimate_window_pose_result(&pose) != 0 ||
        hyprimate_window_stage_output(0, positions, sizeof positions) != 0 ||
        hyprimate_worker_result(&result) != 0) return 1;
    return 0;
}
