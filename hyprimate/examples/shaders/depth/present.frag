uniform sampler2D panelsImage;
layout(location = 0) out vec4 color;

void main() {
    vec4 panels = texture(panelsImage, hypr_uv);
    vec4 source = hypr_sample_source(hypr_window_uv());
    float blend = 1.0 - abs(2.0 * hypr_progress - 1.0);
    color = mix(source, panels + source * (1.0 - panels.a), blend);
}
