uniform sampler2D sheetColor;
layout(location = 0) out vec4 color;

void main() {
    vec2 size = vec2(textureSize(sheetColor, 0));
    vec2 p = hypr_window_uv() * paper_source_size() + (size - paper_source_size()) * 0.5;
    if (any(lessThan(p, vec2(0.0))) || any(greaterThanEqual(p, size))) {
        color = vec4(0.0);
        return;
    }
    color = texelFetch(sheetColor, ivec2(floor(p)), 0);
}
