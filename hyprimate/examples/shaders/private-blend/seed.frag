layout(location = 0) out vec4 color;

void main() {
    float d = length(hypr_uv - vec2(0.38, 0.5));
    color = vec4(0.5 * (1.0 - smoothstep(0.20, 0.22, d)));
}
