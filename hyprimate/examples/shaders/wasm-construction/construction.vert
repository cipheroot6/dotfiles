layout(location = 0) in vec4 origin_surface;
layout(location = 1) in vec4 axis_u;
layout(location = 2) in vec4 axis_v;
layout(location = 3) in vec4 source_rect;
layout(location = 4) in vec4 instance_tint;
out vec2 hypr_uv;
out vec2 material_uv;
flat out vec4 tint;
flat out int surface;
flat out int on_grid;

const vec2 corners[4] = vec2[4](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1));
void main() {
    vec2 corner = corners[gl_VertexID];
    surface = int(origin_surface.w);
    tint = instance_tint;
    on_grid = 0;
    if (surface == 1) {
        vec2 first = max(-source_rect.xy / source_rect.zw, vec2(0));
        vec2 last = min((hypr_size - source_rect.xy) / source_rect.zw, vec2(1));
        if (any(lessThanEqual(source_rect.zw, vec2(0))) || any(lessThanEqual(last, first))) {
            material_uv = vec2(0); hypr_uv = vec2(0);
            gl_Position = vec4(2, 2, 0, 1); return;
        }
        corner = mix(first, last, corner);
        if (all(equal(origin_surface.xyz, vec3(source_rect.xy, 0))) &&
            all(equal(axis_u.xyz, vec3(source_rect.z, 0, 0))) &&
            all(equal(axis_v.xyz, vec3(0, source_rect.w, 0)))) on_grid = 1;
    }
    material_uv = source_rect.xy + corner * source_rect.zw;
    vec3 p = origin_surface.xyz + corner.x * axis_u.xyz + corner.y * axis_v.xyz;
    float w = 1.0 - p.z * geometry.z;
    vec2 pivot = geometry.xy / hypr_size;
    vec2 base = ((pivot - hypr_domain.xy) / hypr_domain.zw) * 2.0 - 1.0;
    vec2 offset = (p.xy - geometry.xy) / hypr_size * 2.0 / hypr_domain.zw;
    hypr_uv = vec2(0);
    gl_Position = vec4(base * w + offset, 0, w);
}
