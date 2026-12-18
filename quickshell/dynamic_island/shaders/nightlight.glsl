#version 300 es
precision mediump float;

in vec2 v_texcoord;
uniform sampler2D tex;
layout(location = 0) out vec4 fragColor;

void main() {
    vec4 pixColor = texture(tex, v_texcoord);
    // Warm ~3800K night-light tint
    pixColor.r *= 1.0;
    pixColor.g *= 0.84;
    pixColor.b *= 0.64;
    fragColor = pixColor;
}
