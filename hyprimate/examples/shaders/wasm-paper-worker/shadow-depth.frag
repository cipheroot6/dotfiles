layout(std140) uniform PaperMaterial {
    vec4 light_right;
    vec4 light_up;
    vec4 light_direction;
    vec4 light_bounds;
    vec4 surface_depths;
    vec4 paper_values;
};
in vec2 material_uv;
layout(location = 0) out vec4 packed_depth;

void main() {
    vec4 texel = hypr_sample_source(material_uv);
    if (texel.a <= 0.001) discard;
    // Pack the same normalized light depth used by the private strict-LESS D24 test.
    float depth = gl_FragCoord.z;
    float value = floor(clamp(depth, 0.0, 1.0) * 16777215.0 + 0.5);
    float r = floor(value / 65536.0);
    value -= r * 65536.0;
    float g = floor(value / 256.0);
    float b = value - g * 256.0;
    packed_depth = vec4(r, g, b, 255.0) / 255.0;
}
