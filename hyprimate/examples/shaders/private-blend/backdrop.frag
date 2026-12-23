layout(location = 0) out vec4 color;

void main() {
    vec2 tile = floor(hypr_uv * vec2(18.0, 12.0));
    float checker = mod(tile.x + tile.y, 2.0);
    color = vec4(mix(vec3(0.02), vec3(0.07), checker), 0.84);
}
