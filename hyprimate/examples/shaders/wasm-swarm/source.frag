in vec2 tex_uv;
layout(location = 0) out vec4 color;
void main() {
    color = hypr_sample_source(tex_uv);
}
