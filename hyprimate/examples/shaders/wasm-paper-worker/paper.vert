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
out vec3 surface_normal;
out vec3 surface_position;
out highp vec2 hypr_uv;

void main() {
    vec2 shape_scale = paper_values.zw;
    vec3 p = vec3(position.xy * shape_scale, position.z);
    vec2 source_size = paper_source_size();
    float w = 3.0 - p.z;
    vec2 pixel = paper_center(source_size) * w + p.xy * (3.0 * paper_unit(source_size));
    // Scratch row zero is the top; retain w for perspective-correct material interpolation.
    vec2 clip = vec2(2.0 * pixel.x / hypr_target_size.x - w,
        2.0 * pixel.y / hypr_target_size.y - w);
    float z = (30.25 / 29.75) * w - (15.0 / 29.75);
    gl_Position = vec4(clip, z, w);
    hypr_uv = vec2(0.0);
    material_uv = paper_material_uv(gl_VertexID);
    surface_normal = vec3(normal.xy / shape_scale, normal.z);
    surface_position = p;
}
