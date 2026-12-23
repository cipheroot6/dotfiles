layout(location=0) in vec2 position;
layout(location=1) in vec4 channels;
out vec4 fieldChannels;
out vec2 hypr_uv;
void main() {
    gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);
    hypr_uv = position;
    fieldChannels = channels;
}
