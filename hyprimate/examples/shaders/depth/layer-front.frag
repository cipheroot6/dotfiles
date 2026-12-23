layout(location = 0) out vec4 color;

void main() {
    if (hypr_uv.x < 0.40 || hypr_uv.x > 0.47 || abs(hypr_uv.y - 0.5) > 0.07)
        discard;
    gl_FragDepth = 0.35;
    color = vec4(0.96, 0.18, 0.54, 1.0);
}
