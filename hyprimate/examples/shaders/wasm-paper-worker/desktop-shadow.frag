in vec2 material_uv;
in vec3 surface_position;
layout(std140) uniform PaperMaterial {
    vec4 light_right;
    vec4 light_up;
    vec4 light_direction;
    vec4 light_bounds;
    vec4 surface_depths;
    vec4 paper_values;
};
layout(location = 0) out vec4 color;

void main() {
    if (hypr_blur_mask) discard;
    vec2 uv = material_uv;
    float height = max(surface_position.z, 0.0);
    vec2 footprint = max(fwidth(material_uv), vec2(0.000001));
    vec2 edge = min(material_uv, 1.0 - material_uv) / footprint;
    float rim = smoothstep(0.0, 1.0, min(edge.x, edge.y));
    vec2 duv = fwidth(uv) * 0.5;
    float coverage = (hypr_sample_source(uv).a * 4.0 +
        hypr_sample_source(clamp(uv + vec2(duv.x, 0.0), vec2(0.0), vec2(1.0))).a +
        hypr_sample_source(clamp(uv - vec2(duv.x, 0.0), vec2(0.0), vec2(1.0))).a +
        hypr_sample_source(clamp(uv + vec2(0.0, duv.y), vec2(0.0), vec2(1.0))).a +
        hypr_sample_source(clamp(uv - vec2(0.0, duv.y), vec2(0.0), vec2(1.0))).a) / 8.0;
    float alpha = coverage * rim * paper_values.y * surface_depths.w *
        smoothstep(0.0, 0.025, height) * exp(-1.5 * height);
    if (alpha <= 0.00001) discard;
    color = vec4(0.0, 0.0, 0.0, alpha);
}
