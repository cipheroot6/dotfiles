const float PAPER_PADDING = 32.0;

vec2 paper_source_size() { return hypr_size * hypr_scale; }
vec2 paper_center(vec2 source_size) { return source_size * 0.5 + vec2(PAPER_PADDING); }
float paper_unit(vec2 source_size) { return sqrt(source_size.x) * sqrt(source_size.y); }
vec2 paper_material_uv(int vertex_id) {
    return vec2(float(vertex_id % 25), float(vertex_id / 25)) / 24.0;
}
