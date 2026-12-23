in vec2 source_uv;
layout(location = 0) out vec4 color;

void main() {
    if (hypr_blur_mask) {
        vec4 s = hypr_sample_source(source_uv);
        color = vec4(s.r);
        return;
    }
    color = hypr_sample_source(source_uv);
}
