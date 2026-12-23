layout(location = 0) out vec4 color;

void main() {
    if (abs(hypr_uv.x - 0.5) > 0.18 || abs(hypr_uv.y - 0.5) > 0.20)
        discard;
    gl_FragDepth = 0.42;
    color = vec4(0.08, 0.43, 0.95, 1.0);
}
