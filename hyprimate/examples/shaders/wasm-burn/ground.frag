in vec4 fieldChannels;
layout(location=0) out vec4 color;
void main() {
    if (hypr_blur_mask) discard;
    color = fieldChannels;
}
