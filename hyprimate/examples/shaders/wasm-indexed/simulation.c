#include "hyprimate_wasm_v1.h"

static uint32_t element_bytes;

int32_t update(void) HYPRIMATE_ENTRY("update");
int32_t update(void) {
    if (!element_bytes) {
        HyprimateOutputV1 info;
        if (hyprimate_output_info(0, &info) || info.kind != HYPRIMATE_INDEX_STREAM ||
            info.y < 3 || (info.type != 2 && info.type != 4))
            return 1;
        element_bytes = info.type;
    }
    HyprimateFrameV1 frame;
    if (hyprimate_frame(&frame)) return 1;
    if (frame.progress >= 2.F / 3.F) return hyprimate_upload_indices(0, 0, 0);

    const uint32_t start = frame.progress < 1.F / 3.F ? 0 : 3;
    if (element_bytes == 2) {
        _Alignas(4) const uint16_t indices[] = {start, start + 1, start + 2};
        return hyprimate_upload_indices(0, indices, sizeof indices);
    }
    const uint32_t indices[] = {start, start + 1, start + 2};
    return hyprimate_upload_indices(0, indices, sizeof indices);
}
