#include "hyprimate_wasm_v1.h"

static int32_t upload_offsets(float progress) {
    const float y = (progress - 0.5F) * 0.1F;
    const float offsets[3][2] = {{-0.6F, y}, {0.0F, y}, {0.6F, y}};
    return hyprimate_upload(0, offsets, sizeof(offsets));
}

static int32_t set_int(uint32_t slot, uint32_t value) {
    const HyprimateParameterV1 parameter = {HYPRIMATE_INT, 0, {value, 0, 0, 0}};
    return hyprimate_set_parameter(slot, &parameter);
}

HYPRIMATE_ENTRY("initialize") int32_t initialize(void) {
    return upload_offsets(0.0F);
}

HYPRIMATE_ENTRY("update") int32_t update(void) {
    HyprimateFrameV1 frame;
    if (hyprimate_frame(&frame) != 0) return -1;

    const float p = frame.progress;
    const uint32_t cards = p < 0.375F ? 1 : p < 0.75F ? 2 : p < 0.99F ? 3 : 0;
    const uint32_t indices = p < 0.75F ? 6 : 3;
    return upload_offsets(p) || set_int(0, indices) || set_int(1, cards);
}
