vec2 paper_source_size() { return hypr_size * hypr_scale; }
vec2 paper_center(vec2 source_size) { return hypr_target_size * 0.5; }
float paper_unit(vec2 source_size) { return sqrt(source_size.x) * sqrt(source_size.y); }
