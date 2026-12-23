layout(location = 0) out vec4 color;

void main() {
    color = lavaMaterial(gl_FragCoord.xy, 0, sourceImage, destinationImage,
                         sourceImage, sourceImage, destinationImage, destinationImage);
}
