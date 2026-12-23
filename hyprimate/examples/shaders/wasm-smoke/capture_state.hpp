// Included inside the simulation's private namespace.
using CaptureVectors = std::array<std::array<float, 4>, 15>;

template <std::size_t N>
int write_vectors(unsigned first, const std::array<std::array<float, 4>, N> &vectors) {
    std::array<HyprimateParameterV1, N> values{};
    for (std::size_t i = 0; i < N; ++i) {
        values[i].type = HYPRIMATE_VEC4;
        for (unsigned j = 0; j < 4; ++j)
            values[i].words[j] = std::bit_cast<std::uint32_t>(vectors[i][j]);
    }
    return hyprimate_set_parameters(first, values.data(), values.size());
}

template <std::size_t N>
bool read_vectors(unsigned first, std::array<std::array<float, 4>, N> &vectors) {
    for (std::size_t i = 0; i < N; ++i) {
        HyprimateParameterV1 value{};
        if (!parameter(first + i, HYPRIMATE_VEC4, value)) return false;
        for (unsigned j = 0; j < 4; ++j) {
            vectors[i][j] = std::bit_cast<float>(value.words[j]);
            if (!std::isfinite(vectors[i][j])) return false;
        }
    }
    return true;
}

int publish_model(const SmokeFrame &f) {
    const auto b = f.close_source_body.value_or(SmokeBody{});
    const float hi = float(f.time), lo = float(f.time - double(hi));
    const CaptureVectors v{{
        {float(f.velocity.x),float(f.velocity.y),float(f.lag.x),float(f.lag.y)},
        {float(f.carry.x),float(f.carry.y),float(f.position.x),float(f.position.y)},
        {float(f.offset.x),float(f.offset.y),float(f.head.x),float(f.head.y)},
        {float(f.head_velocity.x),float(f.head_velocity.y),float(f.head_lag.x),float(f.head_lag.y)},
        {float(f.head_half.x),float(f.head_half.y),float(f.origin_uv.x),float(f.origin_uv.y)},
        {float(f.edge_point.x),float(f.edge_point.y),float(f.edge_dir.x),float(f.edge_dir.y)},
        {hi,lo,float(f.seed),float(f.smoke)},
        {float(f.presence),float(f.turbulence),float(f.trail),float(f.life)},
        {float(f.trail_length),float(f.trail_thickness),float(f.gather),float(f.cohesion)},
        {float(f.dispersal),float(f.fade),float(f.mass),float(f.drag_follow)},
        {float(f.contraction),float(f.settle),float(f.mass_size),float(f.mass_roundness)},
        {float(f.transit),float(f.head_radius),float(f.order),float(f.attract)},
        {float(f.wind),float(f.density),float(f.variation),f.close_source_body ? 1.f : 0.f},
        {float(b.half.x),float(b.half.y),float(b.radius),float(b.offset.x)},
        {float(b.offset.y),float(b.stretch.x),float(b.stretch.y),0.f}
    }};
    return write_vectors(WRITE_OBSERVE_CAPTURE_MODEL_00, v) ||
        put_int(WRITE_OBSERVE_CAPTURE_MODEL_COLOR, f.color);
}

bool read_model(SmokeFrame &f) {
    CaptureVectors v{};
    HyprimateParameterV1 color_value{};
    if (!read_vectors(PARAM_CAPTURE_MODEL_00, v) ||
        !parameter(PARAM_CAPTURE_MODEL_COLOR, HYPRIMATE_INT, color_value)) return false;
    f.velocity={v[0][0],v[0][1]}; f.lag={v[0][2],v[0][3]};
    f.carry={v[1][0],v[1][1]}; f.position={v[1][2],v[1][3]};
    f.offset={v[2][0],v[2][1]}; f.head={v[2][2],v[2][3]};
    f.head_velocity={v[3][0],v[3][1]}; f.head_lag={v[3][2],v[3][3]};
    f.head_half={v[4][0],v[4][1]}; f.origin_uv={v[4][2],v[4][3]};
    f.edge_point={v[5][0],v[5][1]}; f.edge_dir={v[5][2],v[5][3]};
    f.time=double(v[6][0])+double(v[6][1]); f.seed=v[6][2]; f.smoke=v[6][3];
    f.presence=v[7][0]; f.turbulence=v[7][1]; f.trail=v[7][2]; f.life=v[7][3];
    f.trail_length=v[8][0]; f.trail_thickness=v[8][1]; f.gather=v[8][2]; f.cohesion=v[8][3];
    f.dispersal=v[9][0]; f.fade=v[9][1]; f.mass=v[9][2]; f.drag_follow=v[9][3];
    f.contraction=v[10][0]; f.settle=v[10][1]; f.mass_size=v[10][2]; f.mass_roundness=v[10][3];
    f.transit=v[11][0]; f.head_radius=v[11][1]; f.order=v[11][2]; f.attract=v[11][3];
    f.wind=v[12][0]; f.density=v[12][1]; f.variation=v[12][2]; f.color=color_value.words[0];
    if (v[12][3] != 0.f) {
        f.close_source_body=SmokeBody{{v[13][0],v[13][1]},v[13][2],
            {v[13][3],v[14][0]},{v[14][1],v[14][2]}};
    }
    return true;
}

int publish_history(const FluidHistory &h) {
    const float hi=float(h.frame.time), lo=float(h.frame.time-double(hi));
    const std::array<std::array<float, 4>, 4> v{{
        {float(h.frame.size.x),float(h.frame.size.y),float(h.frame.position.x),float(h.frame.position.y)},
        {float(h.domain.x),float(h.domain.y),float(h.centre.x),float(h.centre.y)},
        {float(h.resize_rate.x),float(h.resize_rate.y),float(h.frame.smoke),h.primed ? 1.f : 0.f},
        {hi,lo,float(h.width),float(h.height)}
    }};
    return write_vectors(WRITE_CAPTURE_CAPTURE_HISTORY_00, v);
}

bool read_history(FluidHistory &h) {
    std::array<std::array<float, 4>, 4> v{};
    if (!read_vectors(PARAM_CAPTURE_HISTORY_00, v)) return false;
    h.frame.size={v[0][0],v[0][1]}; h.frame.position={v[0][2],v[0][3]};
    h.domain={v[1][0],v[1][1]}; h.centre={v[1][2],v[1][3]};
    h.resize_rate={v[2][0],v[2][1]}; h.frame.smoke=v[2][2]; h.primed=v[2][3] != 0.f;
    h.frame.time=double(v[3][0])+double(v[3][1]);
    h.width=static_cast<std::uint32_t>(v[3][2]); h.height=static_cast<std::uint32_t>(v[3][3]);
    return true;
}
