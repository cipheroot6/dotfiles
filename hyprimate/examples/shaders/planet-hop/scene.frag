// Focused Planet Hop camera equations adapted from Hyprimate native source; Apache-2.0 license.
layout(location = 0) out vec4 frame;
float quintic(float x) {
    x=clamp(x,0.0,1.0);
    return x*x*x*(x*(x*6.0-15.0)+10.0);
}
void main() {
    float p=clamp(hypr_progress,0.0,1.0);
    float a=max(hypr_size.x/hypr_size.y,0.001);
    float travel=p>=0.9?1.0:quintic((p-0.1)/0.8);
    float reveal=quintic((p-0.09)/0.23);
    float approach=quintic((1.0-p-0.09)/0.23);
    float focal=2.414213562373095;
    float fit=focal*0.65*4.0/a;
    float pullback=reveal*approach*(2.0+fit);
    float cameraZ=1.0+focal+pullback;
    float signDir=hypr_direction<0.0?-1.0:1.0;
    float aim=0.30+0.70*quintic((p-0.32)/0.36);
    float targetX=signDir*4.0*aim*(1.0-travel)*reveal;
    float nearZ=0.01+pullback*0.01;
    float farZ=max(100.0,4.0*(1.0+pullback+focal));
    float depthA=-(farZ+nearZ)/(farZ-nearZ);
    float depthB=-2.0*farZ*nearZ/(farZ-nearZ);
    vec3 back=normalize(vec3(-targetX,0.0,cameraZ));
    vec3 right=normalize(cross(vec3(0.0,1.0,0.0),back));
    float tx=-dot(right,vec3(0.0,0.0,cameraZ));
    float tz=-dot(back,vec3(0.0,0.0,cameraZ));
    int column = int(gl_FragCoord.x);
    if (column == 0) frame = vec4(focal/a*right.x,0.0,depthA*back.x,-back.x);
    else if (column == 1) frame = vec4(0.0,focal,0.0,0.0);
    else if (column == 2) frame = vec4(focal/a*right.z,0.0,depthA*back.z,-back.z);
    else frame = vec4(focal/a*tx,0.0,(depthA*tz)+depthB,-tz);
}
