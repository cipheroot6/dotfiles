out vec2 hypr_uv;
layout(location = 0) in vec2 position;
void main() { gl_Position = vec4(position, 0.0, 1.0); hypr_uv = position; }
