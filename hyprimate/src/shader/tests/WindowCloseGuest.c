#include "hyprimate_window_v1.h"
#include "hyprimate_window_worker_v1.h"
#include "hyprimate_window_worker_v3.h"
#include "hyprimate_wasm_v1.h"

#include <stdint.h>

static const float positions[12] = {
    -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f,
    -0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f,
};
static const float colors[24] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
};
static const uint16_t indices[6] = {0, 1, 2, 3, 4, 5};
static uint32_t close_started;
static uint8_t handoff[15080];
/* Private host backpressure fixture; the ordinary Close guest is unchanged. */
static uint32_t pressure_stage;
static uint64_t pressure_serial;

HYPRIMATE_ENTRY("worker")
int32_t worker(void) {
    HyprimateWindowWorkerJobV1 job = {0};
    HyprimateWindowWorkerPublicationV3 publication = {0};
    if (hyprimate_worker_job(&job) != 0 || hyprimate_worker_publication(&publication) != 0 ||
        job.reserved || job.observation.reserved || job.observation.phase != HYPRIMATE_WINDOW_PROJECT) return 1;
    if (job.observation.event == HYPRIMATE_OPEN) {
        if (publication.open_to_close || job.observation.delta_s != 0 ||
            !(job.observation.flags & HYPRIMATE_WINDOW_OPEN_ENABLED)) return 1;
    } else if (job.observation.event == HYPRIMATE_CLOSE) {
        if (job.op != HYPRIMATE_WINDOW_WORKER_ADVANCE ||
            (close_started == 0 && (!publication.open_to_close ||
                publication.last_drawn_serial != 1 || job.advance_s != 0)) ||
            (close_started != 0 && publication.open_to_close)) return 1;
        close_started = 1;
        if (!(job.observation.flags & HYPRIMATE_WINDOW_DYING)) return 1;
        HyprimateParameterV1 tint = {0};
        if (hyprimate_parameter(0, &tint) != 0 || tint.type != HYPRIMATE_VEC4 ||
            tint.words[0] != 0 || tint.words[1] != 0 || tint.words[2] != 0x3f800000u ||
            tint.words[3] != 0x3f800000u) return 1;
    } else if (job.observation.event != HYPRIMATE_MOVE && job.observation.event != HYPRIMATE_RESIZE) return 1;

    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = job.observation.capture[2];
    pose.bounds[3] = job.observation.capture[3];
    pose.progress = job.observation.event == HYPRIMATE_OPEN ? 1.0f : 0.5f;
    const int pressure = (job.observation.acquisition_seed & ~UINT64_C(3)) ==
        UINT64_C(0x725192c0);
    float pressure_positions[12];
    float pressure_colors[24];
    if (pressure) {
        const uint32_t held_mask = job.observation.event == HYPRIMATE_RESIZE ?
            HYPRIMATE_WINDOW_RESIZE_HELD : HYPRIMATE_WINDOW_MOVE_HELD;
        const uint64_t tick = job.observation.tick;
        if (tick == 100) return 1; /* This older target must be superseded. */
        if (tick == 101) {
            if (pressure_stage != 0 || !(job.observation.flags & held_mask) ||
                !(job.observation.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) ||
                job.observation.motion_capture[0] != 10 ||
                job.advance_s > 1.0 / 60.0) return 1;
            pressure_stage = 1;
            pressure_serial = job.serial;
        } else if (tick == 103 || tick == 104) {
            const uint32_t wanted = tick == 103 ? 1 : 2;
            if (pressure_stage != wanted || job.serial != pressure_serial + 1 ||
                !!(job.observation.flags & held_mask) != (tick == 104) ||
                job.advance_s > 1.0 / 60.0) return 1;
            ++pressure_stage;
            pressure_serial = job.serial;
        } else if (tick == 102) {
            return 1; /* A stationary tick must not erase the real target. */
        }
        pose.progress = 0.2f + pressure_stage * 0.2f;
        for (uint32_t i = 0; i < 12; ++i)
            pressure_positions[i] = positions[i] + ((i % 2 == 0) ? pressure_stage * 0.04f : 0);
        for (uint32_t i = 0; i < 24; i += 4) {
            pressure_colors[i] = pose.progress;
            pressure_colors[i + 1] = 0;
            pressure_colors[i + 2] = 0;
            pressure_colors[i + 3] = 1;
        }
    }
    if (job.observation.acquisition_seed == 0xface1234u &&
        hyprimate_worker_stage_handoff(handoff, sizeof handoff) != 0) return 1;
    HyprimateWindowWorkerResultV1 result = {0};
    result.status = HYPRIMATE_WINDOW_WORKER_POSE;
    if ((job.observation.acquisition_seed == UINT64_C(0x6a09e667f3bcc909) || pressure) &&
        hyprimate_window_stage_output(2, indices, sizeof indices) != 0) return 1;
    if (hyprimate_window_pose_result(&pose) != 0 ||
        hyprimate_window_stage_output(0, pressure ? pressure_positions : positions, sizeof positions) != 0 ||
        hyprimate_window_stage_output(1, pressure ? pressure_colors : colors, sizeof colors) != 0 ||
        hyprimate_worker_result(&result) != 0) return 1;
    return 0;
}
