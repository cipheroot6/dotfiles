layout(location = 0) out vec4 color;

void main() {
    if (hypr_blur_mask) {
        color = vec4(0.0);
        return;
    }
    color = vec4(meniscus_color.rgb * meniscus_color.a, meniscus_color.a);
}
