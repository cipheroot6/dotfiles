#include "hyprimate_wasm_v1.h"

static uint32_t instance_counter;

HYPRIMATE_ENTRY("counter")
int32_t counter(void) {
    HyprimateParameterV1 value = {0};
    value.words[0] = ++instance_counter;
    return hyprimate_set_parameter(0, &value);
}

HYPRIMATE_ENTRY("bad_range")
int32_t bad_range(void) {
    return hyprimate_frame((HyprimateFrameV1 *)(uintptr_t)0x7ffffff0u);
}

HYPRIMATE_ENTRY("bad_alignment")
int32_t bad_alignment(void) {
    return hyprimate_frame((HyprimateFrameV1 *)(uintptr_t)1u);
}

HYPRIMATE_ENTRY("trap")
int32_t trap(void) {
    __builtin_trap();
}

HYPRIMATE_ENTRY("fuel")
int32_t fuel(void) {
    volatile uint32_t value = 0;
    for (;;) value++;
}

HYPRIMATE_ENTRY("grow_memory")
int32_t grow_memory(void) {
    return __builtin_wasm_memory_grow(0, 1024) == (uint32_t)-1 ? 0 : 1;
}

HYPRIMATE_ENTRY("call_budget")
int32_t call_budget(void) {
    HyprimateFrameV1 frame = {0};
    for (uint32_t i = 0; i < 65; ++i) hyprimate_frame(&frame);
    return 0;
}

HYPRIMATE_ENTRY("healthy")
int32_t healthy(void) {
    HyprimateParameterV1 value = {0};
    value.words[0] = 0x51a7u;
    return hyprimate_set_parameter(1, &value);
}

HYPRIMATE_ENTRY("wrong_signature")
int64_t wrong_signature(void) {
    return 0;
}

typedef uint32_t SimdBits __attribute__((vector_size(16)));
HYPRIMATE_ENTRY("simd_signature")
SimdBits simd_signature(void) {
    return (SimdBits){1, 2, 3, 4};
}

HYPRIMATE_ENTRY("transfer_budget")
int32_t transfer_budget(void) {
    if (__builtin_wasm_memory_grow(0, 128) == (uint32_t)-1) return -1;
    const void *data = (const void *)(uintptr_t)65536;
    hyprimate_upload_indices(0, data, 8 * 1024 * 1024);
    hyprimate_upload(0, data, 4);
    return 0;
}

HYPRIMATE_ENTRY("index_upload")
int32_t index_upload(void) {
    _Alignas(4) const uint16_t indices[] = {9, 127, 65535};
    if (hyprimate_upload_indices(2, indices, sizeof indices)) return 1;
    return hyprimate_upload_indices(2, 0, 0);
}

HYPRIMATE_ENTRY("index_unaligned")
int32_t index_unaligned(void) {
    _Alignas(4) const uint16_t indices[] = {9, 127, 65535};
    return hyprimate_upload_indices(2, indices + 1, 2);
}

HYPRIMATE_ENTRY("index_odd")
int32_t index_odd(void) {
    _Alignas(4) const uint16_t indices[] = {9, 127, 65535};
    return hyprimate_upload_indices(2, indices, 5);
}

HYPRIMATE_ENTRY("wide_indices")
int32_t wide_indices(void) {
    HyprimateFrameV1 frame;
    if (hyprimate_frame(&frame)) return 1;
    const uint32_t indices[] = {0, 1, frame.progress < .5F ? 65536 : 65537};
    return hyprimate_upload_indices(0, indices, sizeof indices);
}

HYPRIMATE_ENTRY("parameter_batch")
int32_t parameter_batch(void) {
    const HyprimateParameterV1 values[] = {
        {HYPRIMATE_VEC4, 0, {11, 12, 13, 14}},
        {HYPRIMATE_INT, 0, {21, 0, 0, 0}},
        {HYPRIMATE_BOOL, 0, {1, 0, 0, 0}},
    };
    return hyprimate_set_parameters(3, values, 3);
}

HYPRIMATE_ENTRY("parameter_batch_bad_range")
int32_t parameter_batch_bad_range(void) {
    return hyprimate_set_parameters(0, (const HyprimateParameterV1 *)(uintptr_t)0x7ffffff0u, 3);
}

HYPRIMATE_ENTRY("parameter_batch_overflow")
int32_t parameter_batch_overflow(void) {
    const HyprimateParameterV1 values[2] = {0};
    return hyprimate_set_parameters(UINT32_MAX, values, 2);
}

HYPRIMATE_ENTRY("direct_oob")
int32_t direct_oob(void) {
    return *(volatile int32_t *)(uintptr_t)0x7ffffff0u;
}
