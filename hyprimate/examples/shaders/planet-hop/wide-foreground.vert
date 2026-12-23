// Scene-stack foreground and independently anchored window charts; Apache-2.0 license.
out vec2 hypr_uv;
out vec2 vUV;
flat out float vHemisphere;
void main() {
 int kind=int(hypr_item_material.x+0.5), side=int(hypr_item_material.w+0.5);
 if(kind==2) {
  vec2 uv=vec2(float(gl_VertexID%65),float(gl_VertexID/65))/64.0;
  vUV=hypr_item_geometry.xy+uv*hypr_item_geometry.zw;
  vec4 clip=hypr_scene_projection*hypr_item_transform*vec4(uv.x-0.5,0.5-uv.y,0.0,1.0);
  clip.y=-clip.y;gl_Position=clip;hypr_uv=uv;vHemisphere=1.0;
 } else {
  int layer=kind==3?2:kind;
  PlanetVertex v=planet_geometry(gl_VertexID,side,layer);
  gl_Position=v.clip;hypr_uv=v.uv;vUV=v.uv;vHemisphere=v.hemisphere;
 }
}
