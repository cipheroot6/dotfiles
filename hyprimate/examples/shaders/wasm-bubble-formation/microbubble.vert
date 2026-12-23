// hypr_geometry carries the expanded canvas in native window-normalized coordinates.
layout(location=0) in vec4 shape;
layout(location=1) in vec4 neck;
layout(location=2) in vec4 filmInfo;
layout(location=3) in vec4 outline;
out vec2 hypr_uv;
out vec2 pixel, centre, anchor, squash;
out vec4 params;
out vec4 filmData;
void main() {
    vec4 domain = expanded_canvas ? hypr_geometry : vec4(0.0, 0.0, 1.0, 1.0);
    vec2 sourceSize = hypr_target_size / domain.zw;
    vec2 scale = sourceSize / hypr_size;
    vec2 canvasCentre = (.5 - domain.xy) * sourceSize;
    centre = canvasCentre + shape.xy * scale;
    anchor = canvasCentre + neck.xy * scale;
    float r = shape.z * max(scale.x, scale.y);
    float pad = r * (1.4 + abs(outline.x) + abs(outline.y)) + 3.0;
    vec2 lo = min(centre, anchor) - pad, hi = max(centre, anchor) + pad;
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    pixel = mix(lo, hi, corner);
    hypr_uv = pixel / hypr_target_size;
    gl_Position = vec4(pixel / hypr_target_size * 2.0 - 1.0, 0, 1);
    params = vec4(r, shape.w, neck.z, neck.w);
    filmData = filmInfo;
    squash = outline.xy;
}
