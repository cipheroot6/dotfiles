#include "hyprimate_window_v1.h"
#include "hyprimate_continuation_v1.h"
#ifdef WORKER_WITNESS
#include "hyprimate_window_worker_v3.h"
#endif

/* The producer store and each output consumer store are independent. */
static unsigned offers;
static int active;
static double start;
static float position[2];
#ifdef BODY_WITNESS
static uint64_t producer;
static unsigned scope;
static int terminal;
#endif

#ifndef WORKER_WITNESS
HYPRIMATE_ENTRY("begin") int begin(void) { offers = 0; return 0; }
HYPRIMATE_ENTRY("observe") int observe(void) {
    HyprimateWindowStepResultV1 step = {0};
    step.status = HYPRIMATE_WINDOW_DRAW;
    return hyprimate_window_step_result(&step);
}
HYPRIMATE_ENTRY("project") int project(void) {
    HyprimateWindowObservationV1 o = {0};
    if (hyprimate_window_observation(&o)) return 1;
    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = o.capture[2]; pose.bounds[3] = o.capture[3];
    pose.progress = 0.5f;
    if (hyprimate_window_pose_result(&pose)) return 1;
    /* Staging is provisional. A few owner frames can straddle startup;
       the consumer latches only its first accepted record. */
    if (offers < 8 && o.event == HYPRIMATE_OPEN && o.scale == 1.0 &&
        o.goal_body[2] > 0 && o.goal_body[3] >= 16 && hyprimate_continuation_can_stage(0) > 0) {
#ifdef BODY_WITNESS
        float record[2] = {(float)(o.goal_body[0] + 56), (float)(o.goal_body[1] + 56)};
#else
        float record[2] = {(float)(o.goal_body[0] + o.goal_body[2]), (float)(o.goal_body[1] + 8)};
#endif
        if (hyprimate_continuation_stage_records(0, record, 1)) return 1;
        ++offers;
    }
    return 0;
}
#else
HYPRIMATE_ENTRY("simulate") int simulate(void) {
    HyprimateWindowWorkerJobV1 job = {0};
    if (hyprimate_worker_job(&job)) return 1;
    HyprimateWindowWorkerPublicationV3 publication = {0};
    if (hyprimate_worker_publication(&publication)) return 1;
    const HyprimateWindowObservationV1 *o = &job.observation;
    if (job.op != HYPRIMATE_WINDOW_WORKER_BEGIN && job.op != HYPRIMATE_WINDOW_WORKER_ADVANCE) return 1;
    HyprimateWindowPoseResultV1 pose = {0};
    pose.bounds[2] = o->capture[2]; pose.bounds[3] = o->capture[3];
    pose.progress = 1.0f;
    if (hyprimate_window_pose_result(&pose) || hyprimate_window_stage_output(0, 0, 0)) return 1;
    if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE && o->event == HYPRIMATE_OPEN &&
        o->scale == 1.0 && o->goal_body[2] > 0 && o->goal_body[3] >= 16 &&
        hyprimate_continuation_can_stage(0) > 0) {
        uint64_t token = 0;
        if (hyprimate_continuation_source_token(0, &token) || !token) return 1;
        struct { HyprimateContinuationBatchV3 header; float record[2]; } batch = {
            {job.serial, token ^ UINT64_C(0x8000000000000000)},
            {(float)(o->goal_body[0] + 56), (float)(o->goal_body[1] + 56)}
        };
        /* A rejected token must not consume the valid reservation. */
        if (hyprimate_continuation_stage_records_v3(0, &batch.header, 1) != 1) return 1;
        batch.header.source_token = token;
        if (hyprimate_continuation_stage_records_v3(0, &batch.header, 1)) return 1;
    }
    HyprimateWindowWorkerResultV1 result = {HYPRIMATE_WINDOW_WORKER_POSE, 0};
    return hyprimate_worker_result(&result);
}
#endif
HYPRIMATE_ENTRY("marker_begin") int marker_begin(void) {
    active = 0;
#ifdef BODY_WITNESS
    producer = 0; scope = 0; terminal = 0;
#endif
    return 0;
}
HYPRIMATE_ENTRY("marker_update") int marker_update(void) {
    HyprimateContinuationScreenV1 screen = {0};
    HyprimateContinuationOutputV1 output = {0};
    if (hyprimate_continuation_screen(&screen) || hyprimate_continuation_output(&output) || output.scale != 1.0) return 1;
    int count = hyprimate_continuation_record_count();
#ifdef BODY_WITNESS
    if (count < 0 || count > 1) return 1;
    float records[1][2];
    HyprimateContinuationRecordInfoV1 info[1];
    if (count && (hyprimate_continuation_read_records(0, records, count) ||
                  hyprimate_continuation_record_info(0, info, count))) return 1;
    const unsigned current_scope = output.regular_scope ? output.regular_scope : output.special_scope;
    if (count) {
        if (!info[0].producer_token || info[0].scope_tag != current_scope ||
            (producer && producer != info[0].producer_token) || (active && scope != info[0].scope_tag)) return 1;
        if (!active) {
            position[0] = records[0][0]; position[1] = records[0][1];
            producer = info[0].producer_token; scope = info[0].scope_tag;
            start = screen.elapsed_s; active = 1;
        }
    }
#else
    float records[16][2];
    if (count < 0 || count > 16 || (count && hyprimate_continuation_read_records(0, records, count))) return 1;
#endif
    const int notice_count = hyprimate_continuation_notice_count();
    HyprimateContinuationNoticeV1 notices[16];
    if (notice_count < 0 || notice_count > 16 ||
        (notice_count && hyprimate_continuation_read_notices(0, notices, notice_count))) return 1;
#ifdef BODY_WITNESS
    for (int i = 0; i < notice_count; ++i) {
        const HyprimateContinuationNoticeV1 *notice = &notices[i];
        if (!producer || notice->producer_token != producer || notice->scope_tag != scope ||
            !notice->revision || notice->kind > HYPRIMATE_CONTINUATION_INTERRUPTED) return 1;
        if (notice->kind == HYPRIMATE_CONTINUATION_COMPLETED ||
            notice->kind == HYPRIMATE_CONTINUATION_INTERRUPTED) terminal = 1;
    }
#else
    if (count && !active) { position[0] = records[0][0]; position[1] = records[0][1]; start = screen.elapsed_s; active = 1; }
#endif
    struct { HyprimateContinuationFrameResultV1 header; HyprimateContinuationDrawV1 draw; } result = {0};
    result.header.version = 1;
#ifdef BODY_WITNESS
    result.header.status = active && !terminal && screen.elapsed_s - start < 2.0 ?
        HYPRIMATE_CONTINUATION_RUNNING : HYPRIMATE_CONTINUATION_COMPLETE;
    const float marker_width = 128.0f, marker_height = 24.0f;
#else
    result.header.status = active && screen.elapsed_s - start < 2.0 ? HYPRIMATE_CONTINUATION_RUNNING : HYPRIMATE_CONTINUATION_COMPLETE;
    const float marker_width = 32.0f, marker_height = 16.0f;
#endif
    float vertices[12] = {0};
    if (result.header.status == HYPRIMATE_CONTINUATION_RUNNING) {
        float x = position[0] - (float)output.logical[0], y = position[1] - (float)output.logical[1];
        if (x < 0 || y < 0 || x + marker_width > screen.width || y + marker_height > screen.height) return 1;
        float x0 = 2*x/screen.width-1, x1 = 2*(x+marker_width)/screen.width-1;
        float y0 = 1-2*y/screen.height, y1 = 1-2*(y+marker_height)/screen.height;
        const float marker[12] = {x0,y0,x1,y0,x1,y1,x0,y0,x1,y1,x0,y1};
        for (unsigned i = 0; i < 12; ++i) vertices[i] = marker[i];
        result.header.draw_count = 1;
        result.header.footprint[0] = x; result.header.footprint[1] = y;
        result.header.footprint[2] = marker_width; result.header.footprint[3] = marker_height;
#ifdef BODY_WITNESS
        result.draw.producer_token = producer;
        result.draw.placement = HYPRIMATE_CONTINUATION_UNDER_OWNER;
#else
        result.draw.placement = HYPRIMATE_CONTINUATION_POST_WINDOWS;
#endif
        result.draw.count = 6;
        result.draw.clip[0] = x; result.draw.clip[1] = y;
        result.draw.clip[2] = marker_width; result.draw.clip[3] = marker_height;
    }
    if (hyprimate_upload(0, vertices, sizeof vertices)) return 1;
    return hyprimate_continuation_frame_result(&result.header);
}
