out vec2 hypr_uv;
flat out vec2 rotation_source_cos_sin;
flat out vec2 rotation_destination_cos_sin;

void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    hypr_uv = p;
    float width = hypr_target_size.x;
    float radius = 2.0 * width;
    float step = 2.0 * atan(width / (2.0 * radius));
    float sign_direction = hypr_direction < 0.0 ? -1.0 : 1.0;
    float source_angle = -sign_direction * step * hypr_progress;
    float destination_angle = sign_direction * step * (1.0 - hypr_progress);
    rotation_source_cos_sin = vec2(cos(source_angle), sin(source_angle));
    rotation_destination_cos_sin = vec2(cos(destination_angle), sin(destination_angle));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
