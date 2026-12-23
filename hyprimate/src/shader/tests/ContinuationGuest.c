#include "hyprimate_wasm_v1.h"
#include "hyprimate_continuation_v1.h"

static unsigned updates;
static struct {
    HyprimateContinuationFrameResultV1 header;
    HyprimateContinuationDrawV1 draw;
} result;

HYPRIMATE_ENTRY("begin") int begin(void) { return 0; }
HYPRIMATE_ENTRY("observe") int observe(void) { return 0; }
HYPRIMATE_ENTRY("project") int project(void) {
    const float record = 1.0f;
    return hyprimate_continuation_stage_records(0, &record, 1);
}
HYPRIMATE_ENTRY("consumer_init") int consumer_init(void) { updates = 0; return 0; }
HYPRIMATE_ENTRY("consumer_update") int consumer_update(void) {
    HyprimateContinuationScreenV1 screen = {0};
    HyprimateContinuationOutputV1 output = {0};
    HyprimateContinuationRecordInfoV1 info[16] = {{0}};
    float record = 0;
    if (hyprimate_continuation_screen(&screen) || hyprimate_continuation_output(&output) ||
        (output.stream_seed != 1 && output.stream_seed != 2)) return 1;
    const uint32_t scope = output.regular_scope ? output.regular_scope : output.special_scope;
    const int count = hyprimate_continuation_record_count();
    if (count < 0 || (count && hyprimate_continuation_read_records(0, &record, 1))) return 1;
    if (count && (hyprimate_continuation_record_info(0, info, (uint32_t)count) ||
        info[0].producer_token != 7 || info[0].scope_tag != scope)) return 1;
    const int notice_count = hyprimate_continuation_notice_count();
    HyprimateContinuationNoticeV1 notices[16] = {{0}};
    if (notice_count < 0 || notice_count > 16 ||
        (notice_count && hyprimate_continuation_read_notices(0, notices, (uint32_t)notice_count))) return 1;
    if (notice_count && (notices[0].producer_token != 7 || notices[0].scope_tag != scope ||
        notices[0].kind != HYPRIMATE_CONTINUATION_INTERRUPTED || notices[0].event_seed != 9)) return 1;
    if (record == 2.0f) __builtin_trap();
    result.header.reserved = record == 3.0f;
    ++updates;
    result.header.version = 1;
    result.header.status = HYPRIMATE_CONTINUATION_RUNNING;
    result.header.draw_count = 1;
    result.header.footprint[2] = (float)screen.width;
    result.header.footprint[3] = (float)screen.height;
    result.draw.placement = output.stream_seed == 2 ?
        HYPRIMATE_CONTINUATION_POST_WALLPAPER : HYPRIMATE_CONTINUATION_POST_WINDOWS;
    result.draw.first = 0;
    result.draw.count = 3;
    result.draw.clip[2] = (float)screen.width;
    result.draw.clip[3] = (float)screen.height;
    return hyprimate_continuation_frame_result(&result.header);
}

// Used by the consumer's instance-prefix regression: populate the tail first,
// then exercise an empty draw, a valid prefix, and a prefix that is too short.
HYPRIMATE_ENTRY("instance_update") int instance_update(void) {
    const float instances[4] = {1, 1, 1, 1};
    const unsigned lengths[] = {4, 0, 2, 1};
    const unsigned counts[] = {2, 0, 2, 2};
    const unsigned step = updates < 4 ? updates++ : 3;
    HyprimateParameterV1 count = {0};
    count.type = HYPRIMATE_INT;
    count.words[0] = counts[step];
    HyprimateContinuationScreenV1 screen = {0};
    if (hyprimate_continuation_screen(&screen) ||
        hyprimate_upload(0, instances, lengths[step] * sizeof(float)) ||
        hyprimate_set_parameter(0, &count)) return 1;
    result.header.version = 1;
    result.header.status = HYPRIMATE_CONTINUATION_RUNNING;
    result.header.draw_count = 1;
    result.header.reserved = 0;
    result.header.footprint[2] = (float)screen.width;
    result.header.footprint[3] = (float)screen.height;
    result.draw.placement = HYPRIMATE_CONTINUATION_POST_WINDOWS;
    result.draw.first = 0;
    result.draw.count = 3;
    result.draw.clip[2] = (float)screen.width;
    result.draw.clip[3] = (float)screen.height;
    return hyprimate_continuation_frame_result(&result.header);
}

// A shared vertex/instance buffer must be uploaded in full, even when the
// partial upload covers both the drawn vertices and instances.
HYPRIMATE_ENTRY("mixed_update") int mixed_update(void) {
    const float values[4] = {1, 1, 1, 1};
    const unsigned length = updates++ == 0 ? 4 : 3;
    HyprimateContinuationScreenV1 screen = {0};
    if (hyprimate_continuation_screen(&screen) ||
        hyprimate_upload(0, values, length * sizeof(float))) return 1;
    result.header.version = 1;
    result.header.status = HYPRIMATE_CONTINUATION_RUNNING;
    result.header.draw_count = 1;
    result.header.reserved = 0;
    result.header.footprint[2] = (float)screen.width;
    result.header.footprint[3] = (float)screen.height;
    result.draw.placement = HYPRIMATE_CONTINUATION_POST_WINDOWS;
    result.draw.first = 0;
    result.draw.count = 3;
    result.draw.clip[2] = (float)screen.width;
    result.draw.clip[3] = (float)screen.height;
    return hyprimate_continuation_frame_result(&result.header);
}
