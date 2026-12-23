// Three ordered surface instances for each endpoint; Apache-2.0 license.
out vec2 hypr_uv;
out vec2 vUV;
out vec3 vNormal;
out vec3 vWorld;
flat out float vHemisphere;
flat out float vOpacity;
flat out int vLayer;
flat out int vSide;
uniform highp sampler2D frame;
void main(){
 int endpoint=gl_InstanceID/3;
 int layer=gl_InstanceID%3;
 float p=clamp(hypr_progress,0.0,1.0),width=clamp(fade,0.02,1.0);
 float distance=endpoint==0?p:1.0-p;
 float amount=clamp(distance/width,0.0,1.0);
 float fadeAmount=1.0-amount*amount*(3.0-2.0*amount);
 float opacity=layer==1?(window_fade?fadeAmount:1.0):(overlay_world?1.0:fadeAmount);
 if(opacity<=0.0){
  gl_Position=vec4(2.0,2.0,2.0,1.0);
  hypr_uv=vec2(0.0);vUV=vec2(0.0);vNormal=vec3(0.0);vWorld=vec3(0.0);
  vHemisphere=-1.0;vOpacity=0.0;vLayer=-1;vSide=endpoint;
  return;
 }
 PlanetVertex v=planet_geometry(gl_VertexID,endpoint,layer,frame);
 gl_Position=v.clip;hypr_uv=v.uv;vUV=v.uv;vNormal=v.normal;vWorld=v.world;
 vHemisphere=v.hemisphere;vOpacity=opacity;vLayer=layer;vSide=endpoint;
}
