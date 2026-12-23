layout(location = 0) out vec4 color;

void main() {
    color = hypr_sample_source(hypr_window_uv());
}
