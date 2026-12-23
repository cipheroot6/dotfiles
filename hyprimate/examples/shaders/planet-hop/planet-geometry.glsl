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
PlanetVertex planet_geometry(int vertexID,int endpoint,int layer,highp sampler2D frame){
 PlanetVertex result;
 const int side=65,vertexCount=side*side;
 int hemisphere=vertexID/vertexCount,localID=vertexID-hemisphere*vertexCount;
 int x=localID%side,y=localID/side;
 vec2 uv=vec2(float(x),float(y))/64.0;
 vec2 guv=uv;
 if(sampling_quality==0)guv=floor(uv*24.0+0.5)/24.0;
 else if(sampling_quality==1)guv=floor(uv*40.0+0.5)/40.0;
 float p=clamp(hypr_progress,0.0,1.0),env=16.0*p*p*(1.0-p)*(1.0-p);
 float travel=p>=0.9?1.0:planet_quintic((p-0.1)/0.8),dir=hypr_direction<0.0?-1.0:1.0;
 float a=max(hypr_size.x/hypr_size.y,0.001),f=2.414213562373095;
 float pull=planet_quintic((p-0.09)/0.23)*planet_quintic((1.0-p-0.09)/0.23)*(2.0+f*0.65*4.0/a),cz=1.0+f+pull;
 float sx=-dir*4.0*travel,dx=dir*4.0*(1.0-travel);
 float bc=f/max(0.001,length(vec2(sx,cz))-1.0),bd=f/max(0.001,length(vec2(dx,cz))-1.0);
 float bend=endpoint==0?max(planet_quintic((1.0-bc)/0.18),planet_quintic(p/0.15)):max(planet_quintic((1.0-bd)/0.18),planet_quintic((1.0-p)/0.15));
 float curve=bend,hemi=hemisphere==0?1.0:-1.0;
 vec2 n=vec2(2.0*guv.x-1.0,1.0-2.0*guv.y),density=planet_coverage*vec2(min(1.0,a),min(1.0,1.0/a));
 vec2 q=n*(density+(1.0-density)*n*n),root=sqrt(max(vec2(0.0),1.0-0.5*q.yx*q.yx));
 float z=sqrt(max(0.0,(1.0-q.x*q.x)*(1.0-q.y*q.y)));
 vec3 sph=vec3(q*root,hemi*z),desktop=vec3(a*n.x,n.y,1.0);
 vec3 pos=vec3(mix(desktop.xy,sph.xy,curve),1.0-curve+curve*hemi*z);
 float angle=(rotation_enabled?rotation_limit:0.0)*env*dir*(endpoint==0?1.0:-1.0)*curve,co=cos(angle),si=sin(angle);
 pos=vec3(co*pos.x+si*pos.z,pos.y,-si*pos.x+co*pos.z);
 vec3 localNormal=normalize(sph);vec2 derivative=density+3.0*(1.0-density)*n*n;
 float xx=(1.0-curve)*a+curve*derivative.x*root.x;
 float xy=-curve*q.x*q.y*derivative.y/(2.0*max(root.x,0.000001));
 float yx=-curve*q.y*q.x*derivative.x/(2.0*max(root.y,0.000001));
 float yy=(1.0-curve)+curve*derivative.y*root.y;
 float zx=-hemi*curve*q.x*(1.0-q.y*q.y)*derivative.x;
 float zy=-hemi*curve*q.y*(1.0-q.x*q.x)*derivative.y;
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
  if(depth_enabled&&mask>0.0){
   float field=depth_png?textureLod(depth_image,clamp(guv,0.0,1.0),0.0).r:planet_noise3(localNormal*5.0+vec3(19,7,3));
   if(!depth_png&&sampling_quality>0)field=field*0.72+planet_noise3(localNormal*13.0)*0.28;
   if(!depth_png&&sampling_quality>1)field=field*0.88+planet_noise3(localNormal*29.0)*0.12;
   relief=(field-0.5)*depth_strength*mask;
  }
 }
 float layerElevation=layer<0?0.0:layer==0?0.003:layer==1?0.006:max(elevation,0.0)+0.01;
 pos+=normal*(layerElevation+relief)*bend;
 vec3 world=vec3((endpoint==0?sx:dx)+pos.x,pos.y,pos.z);
 vec4 c0=texelFetch(frame,ivec2(0,0),0),c1=texelFetch(frame,ivec2(1,0),0),c2=texelFetch(frame,ivec2(2,0),0),c3=texelFetch(frame,ivec2(3,0),0);
 vec4 clip=mat4(c0,c1,c2,c3)*vec4(world,1.0);
 clip.y=-clip.y;
 result.clip=clip;result.uv=guv;result.world=world;result.normal=normal;result.localNormal=localNormal;result.hemisphere=hemi;result.envelope=bend;
 return result;
}
