layout(location = 0) in vec2 position;
out highp vec2 hypr_uv;
void main() {
    hypr_uv = position * 0.5 + 0.5;
    gl_Position = vec4(position, 0.0, 1.0);
}
