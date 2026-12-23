#ifndef HYPRIMATE_WASM_V1_H
#define HYPRIMATE_WASM_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ABI 1 is wasm32: little-endian integers and IEEE-754 binary32, never native
 * pointers. Import offsets are 4-byte aligned (including FrameV1); record sizes
 * are fixed. Host reads/writes are synchronous and retain no guest address.
 * All imports return zero on success; invalid use traps even if ignored.
 * Exports are () -> i32; nonzero status or a trap retires the effect instance.
 * Existing layouts, enum values and import signatures must not be repurposed;
 * incompatible changes require a new ABI namespace and manifest ABI version.
 * See docs/wasm-effects.md for per-import bounds, ownership and lifetimes. */

enum HyprimateEventV1 {
    HYPRIMATE_OPEN, HYPRIMATE_CLOSE, HYPRIMATE_MOVE, HYPRIMATE_RESIZE,
    HYPRIMATE_WORKSPACE, HYPRIMATE_WALLPAPER
};
enum HyprimateFrameFlagsV1 {
    HYPRIMATE_POINTER_VALID = 1, HYPRIMATE_FULLSCREEN = 2,
    HYPRIMATE_HELD = 4, HYPRIMATE_SETTLING = 8
};
enum HyprimatePhaseV1 { HYPRIMATE_INITIALIZE, HYPRIMATE_UPDATE };
enum HyprimateParameterTypeV1 {
    HYPRIMATE_FLOAT, HYPRIMATE_INT, HYPRIMATE_BOOL,
    HYPRIMATE_VEC2, HYPRIMATE_VEC3, HYPRIMATE_VEC4
};
enum HyprimateOutputKindV1 { HYPRIMATE_BUFFER, HYPRIMATE_FIELD, HYPRIMATE_INDEX_STREAM };
enum HyprimateFieldScalarV1 { HYPRIMATE_F32, HYPRIMATE_I32, HYPRIMATE_U32 };

typedef struct {
    uint64_t tick, seed;
    uint32_t event, flags, phase, iteration, iterations;
    float progress, elapsed, delta, duration;
    float width, height, scale, direction, pointer_x, pointer_y;
    float geometry[4], previous_geometry[4], velocity[4];
    uint32_t reserved;
} HyprimateFrameV1;

typedef struct {
    uint32_t type, reserved;
    uint32_t words[4];
} HyprimateParameterV1;

typedef struct {
    uint32_t kind, bytes;
    uint32_t x, y, z;
    // Fields: x/y/z are dimensions; type has scalar in bits 0–7 and lane count in bits 8–15.
    // Index streams: bytes is maximum storage, x is vertex count, y is index capacity,
    // z is zero, and type is the index element width in bytes (2 or 4).
    // Buffers have zero type.
    uint32_t type;
} HyprimateOutputV1;

#ifdef __cplusplus
#define HYPRIMATE_WIRE_ASSERT(c, m) static_assert(c, m)
#else
#define HYPRIMATE_WIRE_ASSERT(c, m) _Static_assert(c, m)
#endif
HYPRIMATE_WIRE_ASSERT(sizeof(HyprimateFrameV1) == 128, "frame wire size");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateFrameV1, event) == 16, "frame event offset");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateFrameV1, progress) == 36, "frame progress offset");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateFrameV1, geometry) == 76, "frame geometry offset");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateFrameV1, reserved) == 124, "frame reserved offset");
HYPRIMATE_WIRE_ASSERT(sizeof(HyprimateParameterV1) == 24, "parameter wire size");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateParameterV1, words) == 8, "parameter payload offset");
HYPRIMATE_WIRE_ASSERT(sizeof(HyprimateOutputV1) == 24, "output wire size");
HYPRIMATE_WIRE_ASSERT(offsetof(HyprimateOutputV1, type) == 20, "output type offset");
#undef HYPRIMATE_WIRE_ASSERT

#if defined(__wasm32__)
#define HYPRIMATE_IMPORT(name) __attribute__((import_module("hyprimate_v1"), import_name(name)))
#define HYPRIMATE_ENTRY(name) __attribute__((export_name(name)))
int32_t hyprimate_frame(HyprimateFrameV1 *frame) HYPRIMATE_IMPORT("frame");
int32_t hyprimate_parameter(uint32_t index, HyprimateParameterV1 *value) HYPRIMATE_IMPORT("parameter");
int32_t hyprimate_set_parameter(uint32_t slot, const HyprimateParameterV1 *value) HYPRIMATE_IMPORT("set_parameter");
// Publish consecutive slots in order. Each value has the same validation and
// staging behavior as set_parameter; the batch counts as one host call.
int32_t hyprimate_set_parameters(uint32_t first_slot, const HyprimateParameterV1 *values,
                                 uint32_t count) HYPRIMATE_IMPORT("set_parameters");
int32_t hyprimate_output_info(uint32_t slot, HyprimateOutputV1 *info) HYPRIMATE_IMPORT("output_info");
int32_t hyprimate_upload(uint32_t slot, const void *data, uint32_t bytes) HYPRIMATE_IMPORT("upload");
// data must be 4-byte aligned; bytes may be zero and must be a multiple of the index element width.
int32_t hyprimate_upload_indices(uint32_t slot, const void *data, uint32_t bytes) HYPRIMATE_IMPORT("upload_indices");
#undef HYPRIMATE_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
