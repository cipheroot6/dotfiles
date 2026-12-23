layout(location = 0) out vec4 color;

void main() {
    color = lavaMaterial(gl_FragCoord.xy, 1, sourceImage, destinationImage,
                         sourceBottom, sourceWindows, destinationBottom, destinationWindows);
}
