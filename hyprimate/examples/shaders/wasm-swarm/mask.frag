in vec2 tex_uv;
uniform sampler2D atlas;
layout(location = 0) out vec4 color;
void main() {
    color = texture(atlas, tex_uv);
}
