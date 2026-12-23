uniform sampler2D atlas;
in highp vec2 tex_uv;
flat in highp vec4 sprite_bounds;
layout(location = 0) out vec4 color;
void main() {
    if (any(lessThan(tex_uv, sprite_bounds.xy)) || any(greaterThan(tex_uv, sprite_bounds.zw))) discard;
    color = texture(atlas, tex_uv);
}
