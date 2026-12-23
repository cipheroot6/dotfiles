uniform sampler2D sceneColor;
layout(location = 0) out vec4 color;

void main() {
    vec4 scene = texture(sceneColor, hypr_uv) * (1.0 - smoothstep(0.78, 1.0, hypr_progress));
    color = scene + (1.0 - scene.a) * hypr_sample_source(hypr_window_uv());
}
