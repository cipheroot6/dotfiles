layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(std140) uniform PaperMaterial {
    vec4 light_right;
    vec4 light_up;
    vec4 light_direction;
    vec4 light_bounds;
    vec4 surface_depths;
    vec4 paper_values;
};
out vec2 material_uv;
out vec2 hypr_uv;

void main() {
    vec3 p = vec3(position.xy * paper_values.zw, position.z);
    vec2 light_xy = vec2(dot(light_right.xyz, p), dot(light_up.xyz, p));
    float depth = (surface_depths.y - dot(light_direction.xyz, p)) /
        (surface_depths.y - surface_depths.x);
    vec2 clip = (light_xy - light_bounds.xy) / light_bounds.zw;
    gl_Position = vec4(clip, 2.0 * depth - 1.0, 1.0);
    material_uv = paper_material_uv(gl_VertexID);
    hypr_uv = vec2(0.0);
}
