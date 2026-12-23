in vec2 material_uv;
in vec3 surface_normal;
in vec3 surface_position;
uniform sampler2D lightDepthPacked;
layout(std140) uniform PaperMaterial {
    vec4 light_right;
    vec4 light_up;
    vec4 light_direction;
    vec4 light_bounds;
    vec4 surface_depths;
    vec4 paper_values;
};
layout(location = 0) out vec4 color;

float paper_shadow(vec3 p, vec3 n) {
    vec2 shadow_size = vec2(textureSize(lightDepthPacked, 0));
    vec2 light_xy = vec2(dot(light_right.xyz, p), dot(light_up.xyz, p));
    vec2 coord = (light_xy - light_bounds.xy) / light_bounds.zw * 0.5 + 0.5;
    float receiver = dot(light_direction.xyz, p);
    vec2 texel_world = 2.0 * light_bounds.zw / shadow_size;
    float facing = dot(n, light_direction.xyz);
    vec2 slope = vec2(dot(n, light_right.xyz), dot(n, light_up.xyz)) /
        max(abs(facing), 0.08) * sign(facing);
    float result = 0.0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        vec2 offset = vec2(float(x), float(y));
        vec2 q = coord + offset / shadow_size;
        if (any(lessThan(q, vec2(0.0))) || any(greaterThan(q, vec2(1.0)))) continue;
        ivec2 sample_pixel = ivec2(clamp(floor(q * shadow_size), vec2(0.0), shadow_size - 1.0));
        vec4 stored_depth = texelFetch(lightDepthPacked, sample_pixel, 0);
        if (stored_depth.a == 0.0) continue;
        float depth = dot(floor(stored_depth.rgb * 255.0 + 0.5), vec3(65536.0, 256.0, 1.0)) /
            16777215.0;
        float blocker = mix(surface_depths.y, surface_depths.x, depth);
        vec2 actual_offset = vec2(sample_pixel) + 0.5 - coord * shadow_size;
        float gap = blocker - receiver + dot(slope, actual_offset * texel_world);
        float bias = max(surface_depths.z * 0.45, 0.00008);
        float coverage = smoothstep(bias, bias * 2.5, gap);
        result += coverage * (0.48 + 0.16 * exp(-max(gap, 0.0) / max(surface_depths.z * 12.0, 0.008)));
    }
    return result / 9.0;
}

void main() {
    if (hypr_blur_mask) {
        float coverage = hypr_sample_source(clamp(material_uv, vec2(0.0), vec2(1.0))).r * paper_values.y;
        color = vec4(coverage);
        return;
    }
    vec4 texel = hypr_sample_source(material_uv);
    if (texel.a <= 0.001) discard;
    vec3 n = normalize(surface_normal);
    vec3 view = normalize(vec3(0.0, 0.0, 3.0) - surface_position);
    if (dot(n, view) < 0.0) n = -n;
    float diffuse = dot(n, light_direction.xyz);
    float light = clamp(1.0 + 0.62 * (diffuse - light_direction.z), 0.42, 1.08);
    vec3 geometric_normal = normalize(cross(dFdx(surface_position), dFdy(surface_position)));
    float occlusion = paper_shadow(surface_position, geometric_normal);
    float bent = smoothstep(0.001, 0.15, length(n.xy));
    vec2 grain_uv = material_uv * vec2(2300.0, 1700.0);
    float footprint = max(length(dFdx(grain_uv)), length(dFdy(grain_uv)));
    float grain = sin(grain_uv.x + sin(grain_uv.y * 0.7)) * sin(grain_uv.y * 1.13);
    float fibre = grain * 0.012 * (1.0 - smoothstep(0.5, 2.0, footprint)) * bent;
    vec2 coarse_uv = material_uv * vec2(95.0, 140.0);
    float coarse_footprint = max(length(dFdx(coarse_uv)), length(dFdy(coarse_uv)));
    float coarse_grain = sin(coarse_uv.x + 0.5 * sin(coarse_uv.y)) * sin(coarse_uv.y * 0.93);
    float roughness = 0.72 + 0.1 * coarse_grain * (1.0 - smoothstep(0.5, 2.0, coarse_footprint));
    light *= 1.0 - 0.12 * roughness * bent * (1.0 - max(diffuse, 0.0));
    float grazing = 1.0 - clamp(dot(n, view), 0.0, 1.0);
    float thickness_response = surface_depths.z / (surface_depths.z + 0.004);
    float edge = 0.18 * grazing * grazing * bent * thickness_response;
    float shade = mix(1.0, light * (1.0 - occlusion) * (1.0 - edge) + fibre,
        clamp(paper_values.x, 0.0, 1.0));
    color = vec4(min(texel.rgb * shade, vec3(texel.a)), texel.a) * paper_values.y;
}
