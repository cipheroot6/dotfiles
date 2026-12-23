flat in int panel;
layout(location = 0) out vec4 color;

void main() {
    color = panel == 0 ? vec4(0.9, 0.2, 0.1, 1.0) : vec4(0.1, 0.4, 0.9, 1.0);
}
