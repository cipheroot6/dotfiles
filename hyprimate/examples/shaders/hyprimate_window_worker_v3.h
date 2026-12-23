#ifndef HYPRIMATE_WINDOW_WORKER_V3_H
#define HYPRIMATE_WINDOW_WORKER_V3_H

#include <stddef.h>
#include <stdint.h>
#include "hyprimate_window_worker_v1.h"

/* Additive imports for worker profile v3; job/result stay in the v1 namespace.
 * Record destinations are 8-byte aligned; opaque handoff offsets are 4-byte
 * aligned. Copies are synchronous except stage_handoff, whose guest-owned
 * bytes must remain stable through successful export return. No host pointer
 * is exposed or retained. Zero means success, read_handoff may return 1 for
 * absence; invalid use traps, not merely a negative return the guest can ignore.
 * publication is read exactly once after job; scene_serial/obstacles may repeat
 * within the host-call budget. Handoffs require an exact declared byte size,
 * are staged/read at most once, and are not authorization to draw or sample.
 * See docs/wasm-effects.md for phase grants and v3 publication compatibility. */

#ifdef __cplusplus
extern "C" {
#endif

#define HYPRIMATE_WINDOW_WORKER_PRESENTATION 1

/* Little-endian. An eligible POSE may be selected for owner presentation.
 * last_drawn_serial identifies the last successful owner draw, not the most
 * recently computed or staged result. open_to_close marks an ADVANCE that
 * starts Close in the existing Open instance with advance_s == 0.
 * Only manifests declaring presentation_checkpoints receive the final 24 bytes.
 * Restore rollback_serial exactly or reject the continuation. Prefer evicting
 * checkpoints below retain_from_serial; zero means no known safe eviction.
 * If capacity is exhausted, a discarded checkpoint must never be substituted
 * for a requested rollback. */
typedef struct {
    uint32_t publish_eligible, open_to_close;
    uint64_t last_drawn_serial, reserved;
    uint64_t confirmed_serial, rollback_serial, retain_from_serial;
} HyprimateWindowWorkerPublicationV3;

/* Snapshot at event admission, in logical desktop coordinates. Only rectangles
 * are exposed: no window identities or client pixels. Unused slots are zero. */
#define HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES 32
typedef struct {
    uint32_t count, reserved;
    double boxes[HYPRIMATE_WINDOW_WORKER_MAX_OBSTACLES][4];
} HyprimateWindowWorkerObstaclesV3;

#ifdef __cplusplus
static_assert(sizeof(HyprimateWindowWorkerPublicationV3) == 48, "worker publication size");
static_assert(offsetof(HyprimateWindowWorkerPublicationV3, last_drawn_serial) == 8, "worker publication serial offset");
static_assert(alignof(HyprimateWindowWorkerPublicationV3) == 8, "worker publication alignment");
static_assert(offsetof(HyprimateWindowWorkerPublicationV3, confirmed_serial) == 24, "worker publication extension offset");
static_assert(offsetof(HyprimateWindowWorkerPublicationV3, retain_from_serial) == 40, "worker publication retain offset");
static_assert(sizeof(HyprimateWindowWorkerObstaclesV3) == 1032, "worker obstacle size");
static_assert(alignof(HyprimateWindowWorkerObstaclesV3) == 8, "worker obstacle alignment");
static_assert(offsetof(HyprimateWindowWorkerObstaclesV3, boxes) == 8, "worker obstacle boxes offset");
#else
_Static_assert(sizeof(HyprimateWindowWorkerPublicationV3) == 48, "worker publication size");
_Static_assert(offsetof(HyprimateWindowWorkerPublicationV3, last_drawn_serial) == 8, "worker publication serial offset");
_Static_assert(_Alignof(HyprimateWindowWorkerPublicationV3) == 8, "worker publication alignment");
_Static_assert(offsetof(HyprimateWindowWorkerPublicationV3, confirmed_serial) == 24, "worker publication extension offset");
_Static_assert(offsetof(HyprimateWindowWorkerPublicationV3, retain_from_serial) == 40, "worker publication retain offset");
_Static_assert(sizeof(HyprimateWindowWorkerObstaclesV3) == 1032, "worker obstacle size");
_Static_assert(_Alignof(HyprimateWindowWorkerObstaclesV3) == 8, "worker obstacle alignment");
_Static_assert(offsetof(HyprimateWindowWorkerObstaclesV3, boxes) == 8, "worker obstacle boxes offset");
#endif

#if defined(__wasm32__)
#define HYPRIMATE_WORKER_V3_IMPORT(name) __attribute__((import_module("hyprimate_window_worker_v3"), import_name(name)))
int32_t hyprimate_worker_publication(HyprimateWindowWorkerPublicationV3 *publication) HYPRIMATE_WORKER_V3_IMPORT("publication");
/* Available only when the v3 worker manifest declares obstacles: true. */
int32_t hyprimate_worker_obstacles(HyprimateWindowWorkerObstaclesV3 *obstacles) HYPRIMATE_WORKER_V3_IMPORT("obstacles");
/* The handoff is bounded geometry/state only; it must not contain client pixels.
 * The host binds it to the same serial/tick as the successfully drawn POSE.
 * read_handoff returns 1 when no previous handoff exists and 0 on success;
 * invalid use traps. */
int32_t hyprimate_worker_stage_handoff(const void *bytes, uint32_t size) HYPRIMATE_WORKER_V3_IMPORT("stage_handoff");
int32_t hyprimate_worker_read_handoff(void *bytes, uint32_t size) HYPRIMATE_WORKER_V3_IMPORT("read_handoff");
/* Returns the most recently scene-composited serial acknowledged by the host. */
int32_t hyprimate_worker_scene_serial(uint64_t *serial) HYPRIMATE_WORKER_V3_IMPORT("scene_serial");
#undef HYPRIMATE_WORKER_V3_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
