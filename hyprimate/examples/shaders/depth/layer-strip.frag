layout(location = 0) out vec4 color;

void main() {
    if (abs(hypr_uv.x - 0.5) > 0.30 || abs(hypr_uv.y - 0.5) > 0.13)
        discard;
    gl_FragDepth = hypr_uv.x < 0.5 ? 0.2 : 0.65;
    color = vec4(0.04, 0.72, 0.17, 0.8);
}
