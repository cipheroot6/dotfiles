layout(location = 0) out vec4 color;

void main() {
    float edge = mix(0.06, 0.19, hypr_progress);
    float mask = 1.0 - smoothstep(edge, edge + 0.015, abs(hypr_uv.y - 0.5));
    color = vec4(mask);
}
