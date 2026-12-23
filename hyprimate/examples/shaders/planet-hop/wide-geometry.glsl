// Shared native-density chart, projection and relief; Apache-2.0 license.
// Hash without Sine by David Hoskins, Copyright (c) 2014; MIT. See THIRD_PARTY_NOTICES.md.
struct PlanetVertex {
    vec4 clip;
    vec2 uv;
    vec3 world;
    vec3 normal;
    vec3 localNormal;
    float hemisphere;
    float envelope;
};
uniform highp sampler2D depth_image;
float planet_hash31(vec3 p){p=fract(p*0.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
float planet_noise3(vec3 p){
 vec3 i=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);
 return mix(mix(mix(planet_hash31(i),planet_hash31(i+vec3(1,0,0)),f.x),mix(planet_hash31(i+vec3(0,1,0)),planet_hash31(i+vec3(1,1,0)),f.x),f.y),mix(mix(planet_hash31(i+vec3(0,0,1)),planet_hash31(i+vec3(1,0,1)),f.x),mix(planet_hash31(i+vec3(0,1,1)),planet_hash31(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float planet_quintic(float x){x=clamp(x,0.0,1.0);return x*x*x*(x*(x*6.0-15.0)+10.0);}
PlanetVertex planet_geometry(int vertexID,int endpoint,int layer){
 PlanetVertex result;
 const int side=65,vertexCount=side*side;
 int hemisphere=vertexID/vertexCount,localID=vertexID-hemisphere*vertexCount;
 int x=localID%side,y=localID/side;
 vec2 uv=vec2(float(x),float(y))/64.0;
 vec2 guv=uv;
 if(sampling_quality==0)guv=floor(uv*24.0+0.5)/24.0;
 else if(sampling_quality==1)guv=floor(uv*40.0+0.5)/40.0;
 float p=clamp(hypr_progress,0.0,1.0),env=16.0*p*p*(1.0-p)*(1.0-p);
 float dir=hypr_direction<0.0?-1.0:1.0;
 bool preview=endpoint==2;
 vec4 placement=preview?hypr_item_geometry:(endpoint==0?hypr_scene_from:hypr_scene_to);
 float radius=preview?placement.w:hypr_scene_options.x;
 float bend=preview?1.0:placement.w;
 float a=preview?hypr_item_material.x:max(hypr_size.x/hypr_size.y,0.001);
 float curve=bend,hemi=hemisphere==0?1.0:-1.0;
 vec2 n=vec2(2.0*guv.x-1.0,1.0-2.0*guv.y),density=hypr_scene_options.y*vec2(min(1.0,a),min(1.0,1.0/a));
 vec2 q=n*(density+(1.0-density)*n*n),root=sqrt(max(vec2(0.0),1.0-0.5*q.yx*q.yx));
 float z=sqrt(max(0.0,(1.0-q.x*q.x)*(1.0-q.y*q.y)));
 vec3 sph=vec3(q*root,hemi*z),desktop=vec3(a*n.x,n.y,radius);
 vec3 pos=vec3(mix(desktop.xy,radius*sph.xy,curve),radius*(1.0-curve+curve*hemi*z));
 float angle=(preview?hypr_item_material.y:hypr_scene_options.z*env*dir*(endpoint==0?1.0:-1.0))*curve,co=cos(angle),si=sin(angle);
 pos=vec3(co*pos.x+si*pos.z,pos.y,-si*pos.x+co*pos.z);
 vec3 localNormal=normalize(sph);vec2 derivative=density+3.0*(1.0-density)*n*n;
 float xx=(1.0-curve)*a+curve*radius*derivative.x*root.x;
 float xy=-curve*radius*q.x*q.y*derivative.y/(2.0*max(root.x,0.000001));
 float yx=-curve*radius*q.y*q.x*derivative.x/(2.0*max(root.y,0.000001));
 float yy=(1.0-curve)+curve*radius*derivative.y*root.y;
 float zx=-hemi*curve*radius*q.x*(1.0-q.y*q.y)*derivative.x;
 float zy=-hemi*curve*radius*q.y*(1.0-q.x*q.x)*derivative.y;
 vec3 crossed=hemi*vec3(yx*zy-zx*yy,zx*xy-xx*zy,(xx*yy-yx*xy)*z);
 vec3 surfaceNormal=curve==0.0?vec3(0.0,0.0,hemi):(length(crossed)>0.000001?normalize(crossed):localNormal);
 vec3 normal=normalize(vec3(co*surfaceNormal.x+si*surfaceNormal.z,surfaceNormal.y,-si*surfaceNormal.x+co*surfaceNormal.z));
 float relief=0.0;
 if(bend>0.0){
  float chart=min(1.0,3.0*sqrt(bend));vec2 edge=min(guv,1.0-guv);
  vec2 boundary=smoothstep(vec2(0.0),vec2(max(0.000001,0.16*chart)),edge);
  float radial=1.0-smoothstep(mix(1.5,0.62,chart),mix(1.75,1.05,chart),length((guv-0.5)*2.0));
  float horizon=mix(-1.05,0.0,chart);
  float mask=boundary.x*boundary.y*radial*smoothstep(horizon,horizon+0.06,localNormal.z);
  float field=depth_png?textureLod(depth_image,clamp(guv,0.0,1.0),0.0).r:planet_noise3(localNormal*5.0+vec3(19,7,3));
  if(!depth_png&&sampling_quality>0)field=field*0.72+planet_noise3(localNormal*13.0)*0.28;
  if(!depth_png&&sampling_quality>1)field=field*0.88+planet_noise3(localNormal*29.0)*0.12;
  relief=depth_enabled?(field-0.5)*depth_strength*mask:0.0;
 }
 float elevation=layer<0?0.0:layer==0?0.003:layer==1?0.006:hypr_scene_options.w+0.01;
 pos+=normal*(elevation+relief)*bend;
 vec3 world=placement.xyz+pos;
 vec4 clip=hypr_scene_projection*vec4(world,1.0);
 if(layer<0)clip.z+=clip.w*(8.0/16777216.0)*(1.0-bend);
 clip.y=-clip.y;
 result.clip=clip;result.uv=guv;result.world=world;result.normal=normal;result.localNormal=localNormal;result.hemisphere=hemi;result.envelope=bend;
 return result;
}
