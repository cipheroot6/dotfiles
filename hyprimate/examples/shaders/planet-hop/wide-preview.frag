#define PLANET_PREVIEW
// Planet Hop default parametric material adapted from Hyprimate; Apache-2.0 license.
layout(location=0) out vec4 color;
in vec2 vUV;
in vec3 vNormal;
in vec3 vLocalNormal;
in vec3 vWorld;
flat in float vHemisphere;
flat in float vEnvelope;
flat in int vSide;
vec4 generation(highp sampler2D now,highp sampler2D old,vec2 uv,float amount){
 if(amount<=0.0)return textureLod(old,uv,0.0);
 vec4 current=textureLod(now,uv,0.0);if(amount>=1.0)return current;
 return mix(textureLod(old,uv,0.0),current,clamp(amount,0.0,1.0));
}
float clouds(vec3 n){
 float t=hypr_progress*hypr_duration*cloud_speed;
 vec2 xz=mat2(cos(t),-sin(t),sin(t),cos(t))*n.xz;
 vec3 p=vec3(xz.x,n.y,xz.y)*6.0;
 float f=planet_noise3(p)*0.64+planet_noise3(p*2.03+7.0)*0.36;
 if(sampling_quality>0)f=f*0.85+planet_noise3(p*4.07+13.0)*0.15;
 if(sampling_quality>1)f=f*0.93+planet_noise3(p*8.13+23.0)*0.07;
 float threshold=mix(0.85,0.2,clamp(cloud_coverage,0.0,1.0));
 return smoothstep(threshold-0.07,threshold+0.07,f);
}
void main(){
 float p=clamp(hypr_progress,0.0,1.0),envelope=clamp(vEnvelope,0.0,1.0);
 bool preview=vSide==2;
 float a=preview?hypr_item_material.x:max(hypr_size.x/hypr_size.y,0.001);
 float radius=preview?hypr_item_geometry.w:hypr_scene_options.x;
 float direction=hypr_direction<0.0?-1.0:1.0;
 vec3 camera=hypr_scene_camera.xyz;
 vec3 center=preview?hypr_item_geometry.xyz:(vSide==0?hypr_scene_from.xyz:hypr_scene_to.xyz);
 if(vHemisphere<0.0&&dot(vNormal,camera-vWorld)<=0.0)discard;
 float live=preview?hypr_item_material.z:(vSide==0?hypr_workspace_live_mix.x:hypr_workspace_live_mix.y);
 vec4 c;
 #ifdef PLANET_PREVIEW
 int flags=int(hypr_item_tint.w+0.5);
 vec4 neutral=vec4(72.0/255.0,78.0/255.0,86.0/255.0,1.0);
 vec4 current=(flags&1)!=0?texture(image,vUV):neutral;
 vec4 previous=(flags&2)!=0?texture(oldImage,vUV):neutral;
 c=mix(previous,current,live);
 #else
 c=vSide==0?generation(sw,spw,vUV,live):generation(dw,dpw,vUV,live);
 #endif
 c.a=1.0;
 if(vHemisphere<0.0)c=vec4(0.008,0.012,0.023,1.0);
 c.rgb*=vec3(1.0)+hypr_item_tint.rgb;
 if(envelope==0.0){color=c;return;}
 vec3 n=normalize(vNormal);
 vec3 facet=cross(dFdx(vWorld),dFdy(vWorld));
 float facetLength=length(facet);
 if(facetLength>0.000001){facet/=facetLength;if(dot(facet,n)<0.0)facet=-facet;n=normalize(mix(n,facet,0.35*envelope));}
 vec3 lightInput=light_direction;
 vec3 light=length(lightInput)>0.0001?normalize(lightInput):vec3(0.0,0.0,1.0);
 float day=smoothstep(-0.24,0.5,dot(n,light)),indirect=clamp(indirect_brightness,0.0,1.0);
 float ambient=clamp(night_brightness+indirect*0.25,0.0,1.0);
 if(lighting_enabled){
  c.rgb*=mix(1.0,mix(ambient,1.0,day),envelope);
  c.rgb+=vec3(0.025,0.035,0.055)*indirect*(1.0-day)*envelope*c.a;
 }
 vec3 cameraToSurface=vWorld-camera;
 float surfaceDistance=length(cameraToSurface),rayLength=max(surfaceDistance,0.000001);
 vec3 ray=cameraToSurface/rayLength,origin=camera-center;
 float spin=(preview?hypr_item_material.y:hypr_scene_options.z*(16.0*p*p*(1.0-p)*(1.0-p))*direction*(vSide==0?1.0:-1.0))*envelope;
 float co=cos(spin),si=sin(spin);
 mat3 shellRotation=mat3(co,0.0,-si,0.0,1.0,0.0,si,0.0,co);
 vec3 shellCenter=vec3(0.0,0.0,radius*(1.0-envelope));
 vec3 shellAxes=vec3(mix(a,radius,envelope),mix(1.0,radius,envelope),radius*envelope)+0.035*radius*envelope;
 vec3 localOrigin=transpose(shellRotation)*origin-shellCenter;
 vec3 localRay=transpose(shellRotation)*ray;
 vec3 q=localOrigin/shellAxes,d=localRay/shellAxes;
 float aa=dot(d,d),b=dot(q,d),cc=dot(q,q)-1.0;
 float discriminant=b*b-aa*cc;
 if(clouds_enabled&&cloud_opacity>0.0&&discriminant>0.0){
  float root=sqrt(discriminant),farRoot=-b+(b<0.0?root:-root);
  float t0=farRoot/aa,t1=abs(farRoot)>0.000001?cc/farRoot:t0;
  float hit=min(t0,t1);if(hit<0.0)hit=max(t0,t1);
  if(hit>0.0&&hit<=surfaceDistance+0.001){
   vec3 localCloudNormal=normalize(q+d*hit);
   vec3 shellNormal=shellRotation*normalize(localCloudNormal/shellAxes);
   float density=clouds(localCloudNormal);
   float viewFacing=max(abs(dot(shellNormal,-ray)),0.2);
   float cloudAlpha=(1.0-exp(-cloud_opacity*density/viewFacing))*envelope;
   vec3 cloudLight=vec3(0.72,0.80,0.92);
   if(lighting_enabled){
    float shellDay=smoothstep(-0.24,0.5,dot(shellNormal,light));
    cloudLight*=mix(ambient,1.0,shellDay);
    cloudLight+=vec3(0.025,0.035,0.055)*indirect*(1.0-shellDay);
    cloudLight+=vec3(0.10,0.085,0.065)*pow(max(dot(-ray,light),0.0),8.0)*shellDay;
   }
   c.rgb=mix(c.rgb,cloudLight*c.a,clamp(cloudAlpha,0.0,1.0));
  }
 }
 vec3 view=normalize(camera-vWorld);
 float facing=clamp(abs(dot(n,view)),0.0,1.0);
 if(atmosphere_enabled&&atmosphere_intensity>0.0){
  float limb=pow(1.0-facing,mix(12.0,2.0,clamp(atmosphere_thickness*8.0,0.0,1.0)));
  c.rgb+=vec3(0.12,0.36,0.68)*limb*atmosphere_intensity*envelope*c.a;
 }
 color=vec4(c.rgb,1.0);
}
