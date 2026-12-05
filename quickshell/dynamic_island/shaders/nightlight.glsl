precision mediump float;
varying vec2 v_texcoord;
uniform sampler2D tex;

void main() {
    vec4 pixColor = texture2D(tex, v_texcoord);
    // Warm ~3800K night-light tint
    pixColor.r *= 1.0;
    pixColor.g *= 0.84;
    pixColor.b *= 0.64;
    gl_FragColor = pixColor;
}
