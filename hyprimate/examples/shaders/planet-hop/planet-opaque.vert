// One native double-hemisphere mesh instance per endpoint; Apache-2.0 license.
out vec2 hypr_uv;
out vec2 vUV;
out vec3 vNormal;
out vec3 vWorld;
out vec3 vLocalNormal;
flat out float vHemisphere;
flat out float vEnvelope;
flat out int vLayer;
flat out int vSide;
flat out vec4 vFrameParams;
flat out vec3 vLightDir;
uniform highp sampler2D frame;
void main(){
 int endpoint=gl_InstanceID;
 PlanetVertex v=planet_geometry(gl_VertexID,endpoint,-1,frame);
 float p=clamp(hypr_progress,0.0,1.0),envelope=clamp(v.envelope,0.0,1.0);
 float focal=2.414213562373095,a=max(hypr_size.x/hypr_size.y,0.001);
 float pull=planet_quintic((p-0.09)/0.23)*planet_quintic((1.0-p-0.09)/0.23)*(2.0+focal*0.65*4.0/a);
 float cameraZ=1.0+focal+pull,travel=p>=0.9?1.0:planet_quintic((p-0.1)/0.8);
 float direction=hypr_direction<0.0?-1.0:1.0;
 float centerX=endpoint==0?-direction*4.0*travel:direction*4.0*(1.0-travel);
 float spin=(rotation_enabled?rotation_limit:0.0)*(16.0*p*p*(1.0-p)*(1.0-p))*direction*(endpoint==0?1.0:-1.0)*envelope;
 vec3 lightInput=light_direction;
 vFrameParams=vec4(cameraZ,centerX,cos(spin),sin(spin));
 vLightDir=length(lightInput)>0.0001?normalize(lightInput):vec3(0.0,0.0,1.0);
 gl_Position=v.clip;hypr_uv=v.uv;vUV=v.uv;vNormal=v.normal;vWorld=v.world;vLocalNormal=v.localNormal;
 vHemisphere=v.hemisphere;vEnvelope=v.envelope;vLayer=-1;vSide=endpoint;
}
