layout(location=0) in vec4 instanceRect;
layout(location=1) in vec4 instanceValues;
layout(location=2) in vec4 instanceMovement;
layout(location=3) in vec4 instanceMisc;
flat out vec4 values;
flat out vec4 movementValues;
flat out vec4 misc;
out vec2 localUV;
out vec2 hypr_uv;
out float damage;
out float movementDamage;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    vec2 p = instanceRect.xy + corner * instanceRect.zw;
    gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
    localUV = corner;
    hypr_uv = p;
    values = instanceValues;
    movementValues = instanceMovement;
    misc = instanceMisc;
    damage = mix(mix(instanceValues.x, instanceValues.y, corner.x),
                 mix(instanceValues.z, instanceValues.w, corner.x), corner.y);
    movementDamage = mix(mix(instanceMovement.x, instanceMovement.y, corner.x),
                         mix(instanceMovement.z, instanceMovement.w, corner.x), corner.y);
}
