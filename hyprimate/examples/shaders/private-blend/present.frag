uniform sampler2D paint;
layout(location = 0) out vec4 color;

void main() {
    vec4 layer = texture(paint, hypr_uv);
    // Use progress in the ordinary presentation shader as well, handing the
    // fully open endpoint back to the live client without a flash.
    layer *= 1.0 - smoothstep(0.78, 1.0, hypr_progress);
    color = layer + (1.0 - layer.a) * hypr_sample_source(hypr_window_uv());
}
