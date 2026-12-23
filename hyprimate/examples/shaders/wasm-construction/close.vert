layout(location = 0) in vec3 position;
layout(location = 1) in vec2 source;
out vec2 hypr_uv;
out vec2 material_uv;
flat out vec4 tint;
flat out int surface;
flat out int on_grid;

void main() {
    float w = 1.0 - position.z * geometry.z;
    vec2 pivot = geometry.xy / hypr_size;
    vec2 base = ((pivot - hypr_domain.xy) / hypr_domain.zw) * 2.0 - 1.0;
    vec2 offset = (position.xy - geometry.xy) / hypr_size * 2.0 / hypr_domain.zw;
    material_uv = source;
    tint = vec4(1);
    surface = 1;
    on_grid = identity;
    hypr_uv = vec2(0);
    gl_Position = vec4(base * w + offset, 0, w);
}
