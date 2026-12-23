uniform sampler2D field;
layout(location = 0) out vec4 color;
float roundedBox(vec2 p, vec2 halfSize, float radius) {
    vec2 q = abs(p) - halfSize + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 activeSize = ivec2(layer_data.xy);
    int standingAt = int(layer_data.z);
    ivec2 local = p - ivec2(standingAt, 0);
    ivec2 fieldSize = textureSize(field, 0);
    float value = texelFetch(field, clamp(local, ivec2(0), fieldSize - 1), 0).r;
    float k = max(layer_data.w, 0.5);
    float d = -k * log(max(value, exp(-8.0)));
    vec2 halfSize = vec2(fieldSize) * 0.5;
    float r = min(corner_radius, min(halfSize.x, halfSize.y));
    float boundary = roundedBox(vec2(local) + 0.5 - halfSize, halfSize, r);
    d = max(d, boundary);
    float width = max(fwidth(d), 1.0);
    float a = 1.0 - smoothstep(-0.5 * width, 0.5 * width, d);
    // Evaluate derivatives on every lane, including backing pixels outside
    // the active height and both sides of the standing/walking split.
    color = p.y >= activeSize.y || p.x >= activeSize.x ? vec4(0.0) : vec4(a);
}
