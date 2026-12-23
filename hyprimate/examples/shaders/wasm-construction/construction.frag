in vec2 material_uv;
flat in vec4 tint;
flat in int surface;
flat in int on_grid;
uniform sampler2D atlas;
layout(location = 0) out vec4 color;

vec4 client_pixel() {
    vec2 size = vec2(textureSize(hypr_source, 0));
    vec2 origin = hypr_source_uv.xy * size;
    vec2 first = origin + vec2(0.5);
    vec2 last = origin + hypr_size * hypr_scale - vec2(0.5);
    vec2 p = origin + material_uv * hypr_scale;
    if (on_grid != 0)
        return texelFetch(hypr_source, ivec2(clamp(floor(p), floor(first), floor(last))), 0);
    if (all(greaterThan(p, first + 1.0)) && all(lessThan(p, last - 1.0)))
        return textureLod(hypr_source, p / size, 0.0);
    vec2 sample_point = clamp(p, first, last) - 0.5;
    ivec2 lo = ivec2(floor(sample_point));
    ivec2 hi = min(lo + 1, ivec2(last));
    vec2 t = fract(sample_point);
    vec4 top = mix(texelFetch(hypr_source, lo, 0), texelFetch(hypr_source, ivec2(hi.x, lo.y), 0), t.x);
    vec4 bottom = mix(texelFetch(hypr_source, ivec2(lo.x, hi.y), 0), texelFetch(hypr_source, hi, 0), t.x);
    return mix(top, bottom, t.y);
}
void main() {
    if (hypr_blur_mask) {
        if (surface != 1) discard;
        vec4 sample_value = client_pixel();
        float coverage = sample_value.r;
        color = vec4(coverage);
        return;
    }
    if (surface == 1) color = client_pixel();
    else if (surface == 2) color = textureLod(atlas, material_uv, 0.0) * tint;
    else if (surface == 3) {
        vec2 delta = material_uv * 2.0 - 1.0;
        color = tint * (1.0 - smoothstep(0.18, 1.0, dot(delta, delta)));
    } else color = tint;
}
