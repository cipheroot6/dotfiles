#ifndef HYPRIMATE_WINDOW_WORKER_V1_H
#define HYPRIMATE_WINDOW_WORKER_V1_H

#include "hyprimate_window_v1.h"

/* Worker profile versions are independent of manifest version 2 / CPU ABI 1.
 * v2 reuses these records with normalized Resize semantics; v3 adds a separate
 * import namespace without changing job/result. Incompatible records or call
 * semantics require a new profile/namespace, not reinterpretation of v1 bytes.
 * job/result records require 8-byte-aligned guest offsets. Imports return zero
 * on success; invalid pointers, ordering, duplicates or records trap. job writes
 * a guest-owned copy once per invocation; result synchronously reads a copy.
 * Neither import retains guest pointers. See docs/wasm-effects.md. */

#ifdef __cplusplus
extern "C" {
#define HYPRIMATE_WORKER_ALIGN8 alignas(8)
#define HYPRIMATE_WORKER_ALIGNOF(t) alignof(t)
#define HYPRIMATE_WORKER_ASSERT(c, m) static_assert(c, m)
#else
#define HYPRIMATE_WORKER_ALIGN8 _Alignas(8)
#define HYPRIMATE_WORKER_ALIGNOF(t) _Alignof(t)
#define HYPRIMATE_WORKER_ASSERT(c, m) _Static_assert(c, m)
#endif

enum HyprimateWindowWorkerOperationV1 {
    HYPRIMATE_WINDOW_WORKER_BEGIN = 1, HYPRIMATE_WINDOW_WORKER_ADVANCE = 2
};
enum HyprimateWindowWorkerStatusV1 {
    HYPRIMATE_WINDOW_WORKER_POSE = 1, HYPRIMATE_WINDOW_WORKER_COMPLETE = 2
};

/* Little-endian; reserved fields are zero. BEGIN has zero advance; on ADVANCE,
 * advance_s is the integration delta, not the original observation.sample_s.
 * observation is a mapped Project observation and has delta_s = 0. Worker
 * profile v1 permits sole-event Open or Move; normalized profile v2 permits Resize. */
typedef struct {
    uint32_t op, reserved;
    uint64_t serial;
    double advance_s;
    HyprimateWindowObservationV1 observation;
} HyprimateWindowWorkerJobV1;

typedef struct {
    HYPRIMATE_WORKER_ALIGN8 uint32_t status;
    uint32_t reserved;
} HyprimateWindowWorkerResultV1;

HYPRIMATE_WORKER_ASSERT(sizeof(HyprimateWindowWorkerJobV1) == 568, "worker job wire size");
HYPRIMATE_WORKER_ASSERT(HYPRIMATE_WORKER_ALIGNOF(HyprimateWindowWorkerJobV1) == 8, "worker job alignment");
HYPRIMATE_WORKER_ASSERT(offsetof(HyprimateWindowWorkerJobV1, serial) == 8, "worker job serial offset");
HYPRIMATE_WORKER_ASSERT(offsetof(HyprimateWindowWorkerJobV1, advance_s) == 16, "worker job advance offset");
HYPRIMATE_WORKER_ASSERT(offsetof(HyprimateWindowWorkerJobV1, observation) == 24, "worker job observation offset");
HYPRIMATE_WORKER_ASSERT(sizeof(HyprimateWindowWorkerResultV1) == 8, "worker result wire size");
HYPRIMATE_WORKER_ASSERT(HYPRIMATE_WORKER_ALIGNOF(HyprimateWindowWorkerResultV1) == 8, "worker result alignment");
#undef HYPRIMATE_WORKER_ALIGN8
#undef HYPRIMATE_WORKER_ALIGNOF
#undef HYPRIMATE_WORKER_ASSERT

#if defined(__wasm32__)
#define HYPRIMATE_WORKER_IMPORT(name) __attribute__((import_module("hyprimate_window_worker_v1"), import_name(name)))
/* Read the job once. A POSE result needs one pose_result and one stage_output
 * per declared slot (including empty prefixes). COMPLETE needs neither.
 * Declared slots select F32, little-endian U16 or little-endian U32. Stage
 * nonempty prefixes at 4-byte-aligned addresses; empty is {NULL, 0}.
 * The entry point returns zero; its staged prefixes must remain valid through return. */
int32_t hyprimate_worker_job(HyprimateWindowWorkerJobV1 *job) HYPRIMATE_WORKER_IMPORT("job");
int32_t hyprimate_worker_result(const HyprimateWindowWorkerResultV1 *result) HYPRIMATE_WORKER_IMPORT("result");
#undef HYPRIMATE_WORKER_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
