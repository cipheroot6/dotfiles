layout(location = 0) in vec2 quad;
layout(location = 1) in vec4 body;
layout(location = 2) in float cornerRadius;
flat out vec4 box;
flat out float corner;
out vec2 hypr_uv;
void main() {
    box = body;
    corner = cornerRadius;
    float k = max(layer_data.w, 0.5);
    vec2 p = body.xy + quad * (body.zw + vec2(8.0 * k));
    vec2 target = p / hypr_target_size;
    hypr_uv = target;
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
}
