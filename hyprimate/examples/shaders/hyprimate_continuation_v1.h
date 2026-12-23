#ifndef HYPRIMATE_CONTINUATION_V1_H
#define HYPRIMATE_CONTINUATION_V1_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum HyprimateContinuationStatusV1 {
    HYPRIMATE_CONTINUATION_RUNNING = 0,
    HYPRIMATE_CONTINUATION_COMPLETE = 1
};
enum HyprimateContinuationPlacementV1 {
    HYPRIMATE_CONTINUATION_POST_WALLPAPER = 0,
    HYPRIMATE_CONTINUATION_UNDER_OWNER = 1,
    HYPRIMATE_CONTINUATION_POST_WINDOWS = 2
};
typedef struct {
    uint64_t tick;
    double elapsed_s, delta_s;
    uint32_t width, height, reserved[2];
} HyprimateContinuationScreenV1;
typedef struct {
    double logical[4], scale;
    // Nonzero tags identify regular/special authority. Both zero means output-wide pinned;
    // only that partition uses zero as its record/notice scope tag.
    uint32_t regular_scope, special_scope;
    uint64_t stream_seed;
} HyprimateContinuationOutputV1;

enum HyprimateContinuationObserveFlagsV1 { HYPRIMATE_CONTINUATION_HAS_MOTION = 1 };
typedef struct {
    double presentation_offset[2], body[4], capture[4], from_capture[4];
    uint32_t flags, reserved;
} HyprimateContinuationObserveGeometryV1;

enum HyprimateContinuationNoticeKindV1 {
    HYPRIMATE_CONTINUATION_PROGRESS = 0,
    HYPRIMATE_CONTINUATION_COMPLETED = 1,
    HYPRIMATE_CONTINUATION_INTERRUPTED = 2,
    HYPRIMATE_CONTINUATION_OWNER_DETACHED = 3
};
typedef struct {
    uint64_t producer_token, revision, event_seed;
    uint32_t scope_tag, kind;
    float progress;
    uint32_t reserved;
} HyprimateContinuationNoticeV1;


typedef struct {
    uint64_t producer_token;
    float progress;
    uint32_t scope_tag;
    uint32_t reserved[2];
} HyprimateContinuationRecordInfoV1;


typedef struct {
    uint64_t producer_token; // Required for under-owner; zero for output-wide placements.
    uint32_t placement, first, count, reserved;
    float clip[4];
} HyprimateContinuationDrawV1;

typedef struct {
    uint32_t version, status, draw_count, reserved;
    float footprint[4];
    // Immediately followed in guest memory by draw_count HyprimateContinuationDrawV1 entries.
} HyprimateContinuationFrameResultV1;
// Publication acknowledgments are independent of draw promotion. A zero id
// means no terminal result has been recorded for this declaration.
enum HyprimateContinuationPublicationResultV2 {
    HYPRIMATE_CONTINUATION_PUBLICATION_PENDING = 0,
    HYPRIMATE_CONTINUATION_PUBLICATION_ACCEPTED = 1,
    HYPRIMATE_CONTINUATION_PUBLICATION_REJECTED = 2,
    HYPRIMATE_CONTINUATION_PUBLICATION_EXPIRED = 3,
    HYPRIMATE_CONTINUATION_PUBLICATION_REVOKED = 4
};
typedef struct {
    uint64_t id;
    uint32_t result, reserved;
} HyprimateContinuationPublicationV2;
// The uint64_t correlation ID is immediately followed by count records.
// IDs are nonzero and strictly increasing per declaration.
// A return of 1 means the ID is duplicate, out of order, or another batch is
// pending; no new publication is created. Zero means staged, not accepted.
// The result remains readable until a later batch reaches a terminal outcome.
typedef struct { uint64_t id; } HyprimateContinuationBatchV2;
// Worker-only reservation: source_token is host-issued for the current
// offered sample and declaration. It is not a publication correlation ID.
// Zero means no reservation. The host can revoke it before publication.
typedef struct { uint64_t id, source_token; } HyprimateContinuationBatchV3;
// Records immediately follow this header. A return of 1 means the token or
// correlation was rejected; no record bytes were staged.
// V4 keeps at most eight IDs outstanding per declaration, including terminal
// results not yet acknowledged. IDs must be strictly increasing. The batch
// uses the V3 header; source_token is zero for synchronous producer calls and
// the offered source token for worker calls. A staged batch returns 0, while
// capacity, correlation or source rejection returns 1 without staging.
// Poll returns the oldest terminal result, or id=0 when the head is pending
// or the queue is empty. Acknowledge removes only that exact terminal head.
#define HYPRIMATE_CONTINUATION_MAX_OUTSTANDING 8

#ifdef __cplusplus
#define HYPRIMATE_CONTINUATION_ASSERT(c, m) static_assert(c, m)
#else
#define HYPRIMATE_CONTINUATION_ASSERT(c, m) _Static_assert(c, m)
#endif
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationScreenV1) == 40, "screen wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationOutputV1) == 56, "output wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationRecordInfoV1) == 24, "record metadata wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationDrawV1) == 40, "draw wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationFrameResultV1) == 32, "frame result wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationObserveGeometryV1) == 120, "observe geometry wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationNoticeV1) == 40, "notice wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationPublicationV2) == 16, "publication wire size");
HYPRIMATE_CONTINUATION_ASSERT(sizeof(HyprimateContinuationBatchV3) == 16, "reserved batch wire size");
#undef HYPRIMATE_CONTINUATION_ASSERT

#if defined(__wasm32__)
#define HYPRIMATE_CONTINUATION_IMPORT(name) __attribute__((import_module("hyprimate_continuation_v1"), import_name(name)))
// Availability is not publication approval; staging can still fail.
int32_t hyprimate_continuation_can_stage(uint32_t declaration)
    HYPRIMATE_CONTINUATION_IMPORT("can_stage");
int32_t hyprimate_continuation_observe_geometry(HyprimateContinuationObserveGeometryV1 *geometry)
    HYPRIMATE_CONTINUATION_IMPORT("observe_geometry");
// Eligible producer Observe or Project only. The host copies before return.
int32_t hyprimate_continuation_stage_records(uint32_t declaration, const void *records, uint32_t count)
    HYPRIMATE_CONTINUATION_IMPORT("stage_records");
// Consumer Update only. The count and record layout belong to the active declaration.
int32_t hyprimate_continuation_screen(HyprimateContinuationScreenV1 *screen)
    HYPRIMATE_CONTINUATION_IMPORT("screen");
int32_t hyprimate_continuation_output(HyprimateContinuationOutputV1 *output)
    HYPRIMATE_CONTINUATION_IMPORT("output");
int32_t hyprimate_continuation_record_info(uint32_t first, HyprimateContinuationRecordInfoV1 *info,
    uint32_t count) HYPRIMATE_CONTINUATION_IMPORT("record_info");
int32_t hyprimate_continuation_record_count(void) HYPRIMATE_CONTINUATION_IMPORT("record_count");
int32_t hyprimate_continuation_read_records(uint32_t first, void *records, uint32_t count)
    HYPRIMATE_CONTINUATION_IMPORT("read_records");
int32_t hyprimate_continuation_notice_count(void) HYPRIMATE_CONTINUATION_IMPORT("notice_count");
int32_t hyprimate_continuation_read_notices(uint32_t first, HyprimateContinuationNoticeV1 *notices,
    uint32_t count) HYPRIMATE_CONTINUATION_IMPORT("read_notices");
int32_t hyprimate_continuation_frame_result(const HyprimateContinuationFrameResultV1 *result)
    HYPRIMATE_CONTINUATION_IMPORT("frame_result");
int32_t hyprimate_continuation_stage_records_v2(uint32_t declaration,
    const HyprimateContinuationBatchV2 *batch, uint32_t count)
    __attribute__((import_module("hyprimate_continuation_v2"), import_name("stage_records")));
int32_t hyprimate_continuation_publication_result(uint32_t declaration,
    HyprimateContinuationPublicationV2 *result)
    __attribute__((import_module("hyprimate_continuation_v2"), import_name("publication_result")));
int32_t hyprimate_continuation_source_token(uint32_t declaration, uint64_t *token)
    __attribute__((import_module("hyprimate_continuation_v3"), import_name("source_token")));
int32_t hyprimate_continuation_stage_records_v3(uint32_t declaration,
    const HyprimateContinuationBatchV3 *batch, uint32_t count)
    __attribute__((import_module("hyprimate_continuation_v3"), import_name("stage_records")));
int32_t hyprimate_continuation_stage_records_v4(uint32_t declaration,
    const HyprimateContinuationBatchV3 *batch, uint32_t count)
    __attribute__((import_module("hyprimate_continuation_v4"), import_name("stage_records")));
int32_t hyprimate_continuation_publication_result_v4(uint32_t declaration,
    HyprimateContinuationPublicationV2 *result)
    __attribute__((import_module("hyprimate_continuation_v4"), import_name("publication_result")));
int32_t hyprimate_continuation_acknowledge_v4(uint32_t declaration, const uint64_t *id)
    __attribute__((import_module("hyprimate_continuation_v4"), import_name("acknowledge")));
#undef HYPRIMATE_CONTINUATION_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
