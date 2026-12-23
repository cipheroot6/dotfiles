in float shade_coord;
in float cloth_alpha;
layout(location = 0) out vec4 color;
vec4 ramp(float texel) {
    float shade = (texel - 128.0) / 127.0;
    float light = floor(max(shade, 0.0) * 114.75 + 0.5) / 255.0;
    float shadow = floor(max(-shade, 0.0) * 153.0 + 0.5) / 255.0;
    return vec4(vec3(light), light + shadow);
}
void main() {
    if (hypr_blur_mask) {
        float coverage = hypr_sample_source(clamp(hypr_uv, vec2(0.0), vec2(1.0))).r * cloth_alpha;
        color = vec4(coverage);
        return;
    }
    float texel = 128.0 + shade_coord * 127.0;
    float lower = floor(texel);
    vec4 shade = mix(ramp(lower), ramp(lower + 1.0), fract(texel));
    // Raster interpolation can round a boundary UV just outside the sheet. Native texture
    // sampling clamps that edge; avoid treating the rounded value as an exterior sample.
    vec4 window_color = hypr_sample_source(clamp(hypr_uv, vec2(0.0), vec2(1.0))) * cloth_alpha;
    color = vec4(shade.rgb * window_color.a + window_color.rgb * (1.0 - shade.a), window_color.a);
}
