// Recover premultiplied scene contributions against their own capture backdrop; Apache-2.0 license.
layout(location=0) out vec4 color;
in vec2 vUV;
flat in float vHemisphere;
void main(){
 if(vHemisphere<0.0)discard;
 float amount=hypr_item_material.y;
 vec4 c;
 if(amount<=0.0)c=peel(texture(oldImage,vUV),texture(oldBackdrop,vUV));
 else {
  c=peel(texture(image,vUV),texture(backdrop,vUV));
  if(amount<1.0)c=mix(peel(texture(oldImage,vUV),texture(oldBackdrop,vUV)),c,amount);
 }
 color=c*hypr_item_material.z;
}
