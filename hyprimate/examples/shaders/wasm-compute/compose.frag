uniform highp sampler2D result;
in float generated_value;
layout(location = 0) out vec4 color;

void main() {
    float value = hc_read_result(0);
    vec4 source = hypr_sample_source(hypr_window_uv());
    vec3 rgb = vec3(value * 0.25, source.g, generated_value * 2.0 + gain * 0.5);
    color = vec4(clamp(rgb, 0.0, 1.0) * source.a, source.a);
}
