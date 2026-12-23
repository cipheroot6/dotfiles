// Peel each capture against its own backdrop before mixing capture generations.
// Accumulated RGB includes that backdrop, but alpha describes only the foreground.
vec4 peel(vec4 accumulated, vec4 backdrop) {
    return vec4(max(accumulated.rgb-backdrop.rgb*(1.0-accumulated.a),vec3(0.0)),accumulated.a);
}
