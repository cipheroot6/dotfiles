layout(location = 0) out vec4 color;
void main() {
    vec2 uv = hypr_window_uv();
    if (any(lessThan(uv, vec2(0))) || any(greaterThanEqual(uv, vec2(1)))) {
        // Exercise host clipping of the color and matte from the padded canvas.
        color = hypr_blur_mask ? vec4(1) : vec4(1, 1, 0, 1);
        return;
    }
    vec4 source = hypr_sample_source(uv);
    if (hypr_blur_mask) {
        // In the mask pass the source's red channel is the supplied shape.
        color = vec4(source.r);
    } else if (hypr_lower_scene_available) {
        // A red marker is a failure: Close never receives a lower-scene input.
        color = vec4(1.0, 0.0, 0.0, 1.0);
    } else if (uv.x < 0.2 && uv.y < 0.2) {
        color = vec4(1.0, 0.0, 1.0, 1.0);
    } else {
        // Premultiplied translucent color leaves the underlying blur visible.
        color = vec4(0.02, 0.18, 0.18, 0.35);
    }
}
