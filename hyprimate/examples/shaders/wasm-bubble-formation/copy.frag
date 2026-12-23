uniform highp sampler2D layer;
layout(location=0) out vec4 colour;
void main() { colour = texture(layer, hypr_uv); }
