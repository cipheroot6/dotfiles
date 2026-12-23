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
out vec3 surface_position;
out highp vec2 hypr_uv;

void main() {
    vec3 p = vec3(position.xy * paper_values.zw, position.z);
    float height = max(p.z, 0.0);
    vec2 projected = p.xy + vec2(0.32, 0.42) * height;
    vec2 pixel = paper_center(paper_source_size()) + projected * paper_unit(paper_source_size());
    vec2 clip = vec2(2.0 * pixel.x / hypr_target_size.x - 1.0,
        2.0 * pixel.y / hypr_target_size.y - 1.0);
    gl_Position = vec4(clip, -p.z / 3.0, 1.0);
    material_uv = paper_material_uv(gl_VertexID);
    surface_position = p;
    hypr_uv = vec2(0.0);
}
