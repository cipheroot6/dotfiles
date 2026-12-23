layout(location = 0) out vec4 color;

void main() {
    vec2 uv = hypr_window_uv();
    ivec2 limit = hc_size_mask.xy - ivec2(1);
    ivec2 cell = clamp(ivec2(uv * vec2(hc_size_mask.xy)), ivec2(0), limit);
    float coverage = float(hc_read_mask(ivec3(cell, 0)).x) / 255.0;
    color = hypr_sample_source(uv) * coverage;
}
