in vec3 tint;
flat in int face;
layout(location = 0) out vec4 color;

void main() {
    vec3 rgb = tint;
    if (face == 0) {
        rgb *= textureLod(sourceImage, hypr_uv, 0.0).rgb;
    } else if (face == 1) {
        rgb *= textureLod(destinationImage, hypr_uv, 0.0).rgb;
    } else if (face == 2) {
        vec2 p = hypr_uv * vec2(0.88, 0.83) + vec2(0.14, 0.19);
        float light = exp(-dot(p, p));
        rgb = mix(vec3(0.048, 0.060, 0.075), vec3(0.119, 0.147, 0.173), light);
    }
    color = vec4(rgb, 1.0);
}
