flat in vec4 box;
flat in float corner;
layout(location = 0) out vec4 color;
void main() {
    float k = max(layer_data.w, 0.5);
    vec2 q = abs(gl_FragCoord.xy - box.xy) - box.zw + corner;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
    float value = max(exp(min(-d / k, 4.0)) - exp(-8.0), 0.0);
    color = vec4(value, 0.0, 0.0, 0.0);
}
