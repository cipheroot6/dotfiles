layout(location = 0) out vec4 color;

void main() {
    vec3 pigment = mix(vec3(1.0, 0.28, 0.12), vec3(0.12, 0.78, 1.0), hypr_uv.x);
    color = vec4(pigment, 1.0);
}
