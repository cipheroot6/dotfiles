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
void main(){
 int endpoint=gl_InstanceID;
 PlanetVertex v=planet_geometry(gl_VertexID,endpoint,-1);
 gl_Position=v.clip;hypr_uv=v.uv;vUV=v.uv;vNormal=v.normal;vWorld=v.world;vLocalNormal=v.localNormal;
 vHemisphere=v.hemisphere;vEnvelope=v.envelope;vLayer=-1;vSide=endpoint;
}
