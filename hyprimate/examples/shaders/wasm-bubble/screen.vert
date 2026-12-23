layout(location=0) in vec4 position;
layout(location=1) in vec4 data0;
layout(location=2) in vec4 data1;
layout(location=3) in vec4 data2;
layout(location=4) in vec4 data3;
out vec2 screenPixel;
out vec2 hypr_uv;
out vec4 screenData0, screenData1, screenData2, screenData3;
flat out int screenKind;
void main() {
    screenPixel=position.xy;
    screenData0=data0; screenData1=data1; screenData2=data2; screenData3=data3;
    screenKind=int(position.z);
    vec2 p=position.xy/hypr_target_size;
    hypr_uv=vec2(p.x,1.0-p.y);
    gl_Position=vec4(p.x*2.0-1.0,1.0-p.y*2.0,0.0,1.0);
}
