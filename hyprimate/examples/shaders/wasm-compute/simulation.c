#include "hyprimate_wasm_v1.h"

#include <stddef.h>
#include <stdint.h>

static float state;

static float from_bits(uint32_t bits) {
    union { uint32_t bits; float value; } convert = {bits};
    return convert.value;
}

static uint32_t to_bits(float value) {
    union { float value; uint32_t bits; } convert = {value};
    return convert.bits;
}

static int upload_float(uint32_t slot, float value) {
    return hyprimate_upload(slot, &value, sizeof(value));
}

static int upload_vertices(uint32_t slot, float shift) {
    const float vertices[3] = {shift, shift, shift};
    return hyprimate_upload(slot, vertices, sizeof(vertices));
}

static int effective_gain(float *gain) {
    HyprimateParameterV1 parameter = {0};
    if (hyprimate_parameter(0, &parameter) != 0 ||
        parameter.type != HYPRIMATE_FLOAT || parameter.reserved != 0 ||
        parameter.words[1] != 0 || parameter.words[2] != 0 || parameter.words[3] != 0)
        return -1;
    *gain = from_bits(parameter.words[0]);
    return 0;
}

HYPRIMATE_ENTRY("initialize") int32_t initialize(void) {
    HyprimateFrameV1 frame = {0};
    HyprimateOutputV1 field = {0}, vertices = {0};
    float gain = 0.0F;
    if (hyprimate_frame(&frame) != 0 || frame.phase != HYPRIMATE_INITIALIZE ||
        hyprimate_output_info(0, &field) != 0 || field.kind != HYPRIMATE_FIELD ||
        field.bytes != sizeof(float) || field.type != (HYPRIMATE_F32 | (1u << 8)) ||
        hyprimate_output_info(1, &vertices) != 0 || vertices.kind != HYPRIMATE_BUFFER ||
        vertices.bytes != 3 * sizeof(float) || effective_gain(&gain) != 0)
        return -1;

    state = 1;
    if (upload_float(0, (float)state + gain) != 0 || upload_vertices(1, 0.0F) != 0)
        return -1;
    return 0;
}

HYPRIMATE_ENTRY("update") int32_t update(void) {
    HyprimateFrameV1 frame = {0};
    HyprimateParameterV1 parameter = {0};
    HyprimateOutputV1 field = {0}, vertices = {0};
    float gain = 0.0F;
    if (hyprimate_frame(&frame) != 0 || frame.phase != HYPRIMATE_UPDATE ||
        hyprimate_output_info(0, &field) != 0 || field.kind != HYPRIMATE_FIELD ||
        field.bytes != sizeof(float) || field.type != (HYPRIMATE_F32 | (1u << 8)) ||
        hyprimate_output_info(1, &vertices) != 0 || vertices.kind != HYPRIMATE_BUFFER ||
        vertices.bytes != 3 * sizeof(float) || effective_gain(&gain) != 0)
        return -1;

    const float step = frame.delta > 0.0F ? frame.delta * 10.0F : 0.0F;
    const float next_gain = gain + step * 0.125F;
    parameter.type = HYPRIMATE_FLOAT;
    parameter.words[0] = to_bits(next_gain < 1.0F ? next_gain : 1.0F);
    if (hyprimate_set_parameter(0, &parameter) != 0)
        return -1;
    state += step;
    if (state > 3.5F) state = 3.5F;
    if (upload_float(0, state + gain) != 0 ||
        upload_vertices(1, 0.125F * (state - 1.0F)) != 0)
        return -1;
    return 0;
}
