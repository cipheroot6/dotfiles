uniform sampler2D composedLayer;
in vec2 layer_px;
layout(location = 0) out vec4 color;
void main() {
    // Clamp after interpolation so linear filtering cannot reach the inactive backing row.
    vec2 sample_px = clamp(layer_px, vec2(0.5), layer_data.xy - 0.5);
    color = texture(composedLayer, sample_px / vec2(textureSize(composedLayer, 0)));
}
