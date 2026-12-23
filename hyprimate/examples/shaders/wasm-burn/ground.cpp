#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include "ground_model.hpp"
#include "hyprimate_continuation_v1.h"

namespace {
constexpr std::size_t MAX_RECORDS = 256;
constexpr std::size_t CELLS = CBurnGround::WIDTH * CBurnGround::HEIGHT;
struct BurnGroundVertex { float x, y, r, g, b, a; };
std::array<BurnGroundVertex, CELLS * 12> vertices{};
struct VisualInstance { std::array<float, 4> rect, values, movement, misc; };
constexpr std::size_t MAX_VISUAL = 2 * CELLS + CBurnGround::MAX_AREAS * CBurnGround::MAX_PARTICLES;
std::array<VisualInstance, MAX_VISUAL> visual_instances{};
std::array<std::array<std::uint8_t, 4>, CELLS> atlas{}, field{};
std::array<BurnGroundRecord, MAX_RECORDS> records{};
std::array<HyprimateContinuationRecordInfoV1, MAX_RECORDS> metadata{};
std::array<HyprimateContinuationNoticeV1, MAX_RECORDS> notices{};
// Reserve zero-fill linear memory, not a static initializer in the module's data section.
alignas(BurnGroundModel) std::byte model_storage[sizeof(BurnGroundModel)];
BurnGroundModel *ground_model = nullptr;
std::uint64_t stream_seed = 0;
std::uint8_t byte(float f) { return static_cast<std::uint8_t>(std::lround(std::clamp(f, 0.F, 1.F) * 255)); }
std::uint8_t visual_byte(float f) {
    if (!(f > 0)) return 0;
    if (f >= 1) return 255;
    const float scaled = f * 255;
    return static_cast<std::uint8_t>(static_cast<unsigned>(static_cast<double>(scaled) + .5));
}
float visual_hash(float x, float y) {
    float px, py;
    float pz = x * 0.0973F - std::floor(x * 0.0973F);
    px = x * 0.1031F - std::floor(x * 0.1031F);
    py = y * 0.1030F - std::floor(y * 0.1030F);
    const float dot = px * (py + 33.33F) + py * (pz + 33.33F) + pz * (px + 33.33F);
    px += dot; py += dot; pz += dot;
    const float value = (px + py) * pz;
    return value - std::floor(value);
}
float visual_grain(float x, float y) {
    const float cx = std::floor(x), cy = std::floor(y);
    const float fx = x - cx, fy = y - cy;
    const float tx = fx * fx * (3.F - 2.F * fx), ty = fy * fy * (3.F - 2.F * fy);
    const float a = visual_hash(cx, cy), b = visual_hash(cx + 1.F, cy);
    const float c = visual_hash(cx, cy + 1.F), d = visual_hash(cx + 1.F, cy + 1.F);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}
float sample_visual_field(float x, float y, unsigned channel) {
    x = std::clamp(x, 0.F, float(CBurnGround::WIDTH - 1));
    y = std::clamp(y, 0.F, float(CBurnGround::HEIGHT - 1));
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const int x1 = std::min(x0 + 1, int(CBurnGround::WIDTH) - 1);
    const int y1 = std::min(y0 + 1, int(CBurnGround::HEIGHT) - 1);
    const float fx = x - x0, fy = y - y0;
    const float a = field[std::size_t(y0) * CBurnGround::WIDTH + std::size_t(x0)][channel] / 255.F;
    const float b = field[std::size_t(y0) * CBurnGround::WIDTH + std::size_t(x1)][channel] / 255.F;
    const float c = field[std::size_t(y1) * CBurnGround::WIDTH + std::size_t(x0)][channel] / 255.F;
    const float d = field[std::size_t(y1) * CBurnGround::WIDTH + std::size_t(x1)][channel] / 255.F;
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
std::array<float, 2> warped_visual_field(float x, float y, float screen_x, float screen_y,
        float screen_w, float screen_h) {
    const float u = x / CBurnGround::WIDTH, v = y / CBurnGround::HEIGHT;
    const float px = screen_x + u * screen_w, py = screen_y + v * screen_h;
    const float dx = 2.F * visual_grain(px * 0.038F, py * 0.038F) - 1.F;
    const float dy = 2.F * visual_grain(px * 0.038F + 29.4F, py * 0.038F + 13.8F) - 1.F;
    const float sample_x = (u + dx * 12.F / screen_w) * CBurnGround::WIDTH - 0.5F;
    const float sample_y = (v + dy * 12.F / screen_h) * CBurnGround::HEIGHT - 0.5F;
    return {sample_visual_field(sample_x, sample_y, 0), sample_visual_field(sample_x, sample_y, 1)};
}
}
extern "C" HYPRIMATE_ENTRY("ground_begin") std::int32_t ground_begin() {
    if (ground_model) return -1;
    ground_model = ::new (static_cast<void *>(model_storage)) BurnGroundModel;
    return 0;
}
static std::int32_t update(bool visual) {
    if (!ground_model) return -1;
    auto &model = *ground_model;
    HyprimateContinuationScreenV1 clock{};
    HyprimateContinuationOutputV1 output{};
    if (hyprimate_continuation_screen(&clock) || hyprimate_continuation_output(&output)) return -1;
    if (!stream_seed) {
        if (!model.ground.initialize_stream(output.stream_seed)) return -1;
        stream_seed = output.stream_seed;
    } else if (stream_seed != output.stream_seed) return -1;
    using namespace hyprimate;
    using namespace hyprimate::animation;
    const Box box{output.logical[0], output.logical[1], output.logical[2], output.logical[3]};
    if (!is_usable(box) || !(output.scale > 0) || !std::isfinite(output.scale)) return -1;
    ScreenFacts screen{}; screen.monitor = 1; screen.enabled = true; screen.screen = box;
    screen.scale = output.scale; screen.workspace = output.regular_scope;
    screen.special_workspace = output.special_scope;
    screen.now = Clock::time_point{} + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(clock.elapsed_s));
    model.tick(screen);
    const int count = hyprimate_continuation_record_count();
    if (count < 0 || count > static_cast<int>(MAX_RECORDS)) return -1;
    if (count && (hyprimate_continuation_read_records(0, records.data(), count) ||
            hyprimate_continuation_record_info(0, metadata.data(), count))) return -1;
    for (int i = 0; i < count; ++i)
        if (!model.apply(records[i], metadata[i].producer_token, metadata[i].scope_tag, screen)) return -1;
    const int notice_count = hyprimate_continuation_notice_count();
    if (notice_count < 0 || notice_count > static_cast<int>(MAX_RECORDS)) return -1;
    if (notice_count && hyprimate_continuation_read_notices(0, notices.data(), notice_count)) return -1;
    for (int i = 0; i < notice_count; ++i)
        if (notices[i].kind == HYPRIMATE_CONTINUATION_INTERRUPTED)
            model.ground.release_routed(notices[i].event_seed, notices[i].producer_token);
    if (visual) {
        std::size_t visual_count = 0;
        float left = 1, top = 1, right = 0, bottom = 0;
        const auto append = [&](const VisualInstance &instance) {
            const auto &r = instance.rect;
            const float x0 = std::clamp(r[0], 0.F, 1.F), y0 = std::clamp(r[1], 0.F, 1.F);
            const float x1 = std::clamp(r[0] + r[2], 0.F, 1.F), y1 = std::clamp(r[1] + r[3], 0.F, 1.F);
            if (x1 <= x0 || y1 <= y0) return;
            visual_instances[visual_count++] = instance;
            left = std::min(left, x0); top = std::min(top, y0);
            right = std::max(right, x1); bottom = std::max(bottom, y1);
        };
        field.fill({});
        int min_x = int(CBurnGround::WIDTH), min_y = int(CBurnGround::HEIGHT), max_x = -1, max_y = -1;
        bool has_scorch = false, has_movement = false;
        for (const auto &area : model.ground.areas()) {
            if (area.monitor != 1 || (area.workspace && area.workspace != screen.workspace &&
                    area.workspace != screen.special_workspace)) continue;
#if defined(__wasm32__)
            for (std::size_t y = area.cell_top; y < area.cell_bottom; ++y)
                for (std::size_t x = area.cell_left; x < area.cell_right; ++x) {
                const std::size_t i = y * CBurnGround::WIDTH + x;
#else
            for (std::size_t i = 0; i < CELLS; ++i) {
#endif
                const auto &cell = area.cells[i];
                if (!cell.active()) continue;
                const float scorch = cell.severity > 0 ? cell.damage() : 0;
                const float movement = cell.movement_active() ? cell.movement_damage() : 0;
                if (scorch > 0) {
                    has_scorch = true;
                    field[i][0] = std::max(field[i][0], visual_byte(scorch));
                    field[i][1] = std::max(field[i][1], visual_byte(cell.heat()));
                }
                if (movement > 0) {
                    has_movement = true;
                    field[i][2] = std::max(field[i][2], visual_byte(movement));
                    field[i][3] = std::max(field[i][3], visual_byte(cell.movement_heat()));
                }
                if (scorch > 0 || movement > 0) {
                    const int x = int(i % CBurnGround::WIDTH), y = int(i / CBurnGround::WIDTH);
                    min_x = std::min(min_x, x); min_y = std::min(min_y, y);
                    max_x = std::max(max_x, x); max_y = std::max(max_y, y);
                }
            }
        }
        // Each lattice corner averages its four neighboring cell centers. Reuse
        // the corner rows and visit only cells affected by nonzero damage.
        if (max_x >= 0) {
            min_x = std::max(0, min_x - 1); min_y = std::max(0, min_y - 1);
            max_x = std::min(int(CBurnGround::WIDTH) - 1, max_x + 1);
            max_y = std::min(int(CBurnGround::HEIGHT) - 1, max_y + 1);
            using Corner = std::array<float, 6>;
            using Row = std::array<Corner, CBurnGround::WIDTH + 1>;
            const std::size_t field_start = visual_count;
            const auto make_row = [&](Row &row, int y, bool warp_scorch) {
                const int y0 = std::clamp(y - 1, 0, int(CBurnGround::HEIGHT) - 1);
                const int y1 = std::clamp(y, 0, int(CBurnGround::HEIGHT) - 1);
                for (int x = min_x; x <= max_x + 1; ++x) {
                    const int x0 = std::clamp(x - 1, 0, int(CBurnGround::WIDTH) - 1);
                    const int x1 = std::clamp(x, 0, int(CBurnGround::WIDTH) - 1);
                    const auto &a = field[std::size_t(y0) * CBurnGround::WIDTH + std::size_t(x0)];
                    const auto &b = field[std::size_t(y0) * CBurnGround::WIDTH + std::size_t(x1)];
                    const auto &c = field[std::size_t(y1) * CBurnGround::WIDTH + std::size_t(x0)];
                    const auto &d = field[std::size_t(y1) * CBurnGround::WIDTH + std::size_t(x1)];
                    auto &corner = row[std::size_t(x)];
                    corner = {};
                    for (unsigned channel = 0; channel < 4; ++channel)
                        corner[channel] = (a[channel] + b[channel] + c[channel] + d[channel]) / (4.F * 255.F);
                    if (warp_scorch) {
                        const auto warped = warped_visual_field(float(x), float(y), float(box.x), float(box.y),
                            float(box.w), float(box.h));
                        corner[4] = warped[0];
                        corner[5] = warped[1];
                    }
                }
            };
            const auto emit_field = [&](bool movement_pass) {
                Row rows[2];
                make_row(rows[0], min_y, !movement_pass && has_scorch);
                for (int y = min_y; y <= max_y; ++y) {
                    auto &upper = rows[(y - min_y) & 1], &lower = rows[(y - min_y + 1) & 1];
                    make_row(lower, y + 1, !movement_pass && has_scorch);
                    for (int x = min_x; x <= max_x; ++x) {
                        const auto &a = upper[std::size_t(x)], &b = upper[std::size_t(x + 1)];
                        const auto &c = lower[std::size_t(x)], &d = lower[std::size_t(x + 1)];
                        const std::array<float, 4> coarse{a[0], b[0], c[0], d[0]};
                        const std::array<float, 4> motion{a[2], b[2], c[2], d[2]};
                        const std::array<float, 4> warped{a[4], b[4], c[4], d[4]};
                        const std::array<float, 4> rect{float(x)/CBurnGround::WIDTH, float(y)/CBurnGround::HEIGHT,
                            1.F/CBurnGround::WIDTH, 1.F/CBurnGround::HEIGHT};
                        if (movement_pass) {
                            if (*std::max_element(motion.begin(), motion.end()) <= 0.02F) continue;
                            visual_instances[visual_count++] = {rect, motion, {},
                                {1, 0, std::max({a[3], b[3], c[3], d[3]}), 0}};
                        } else {
                            if (*std::max_element(coarse.begin(), coarse.end()) <= 0) continue;
                            const std::array<float, 4> heat{a[5], b[5], c[5], d[5]};
                            visual_instances[visual_count++] = {rect, heat, warped,
                                {0, 0, *std::max_element(coarse.begin(), coarse.end()), 0}};
                        }
                    }
                }
            };
            if (has_scorch) emit_field(false);
            if (has_movement) emit_field(true);
            if (visual_count != field_start) {
                left = std::min(left, float(min_x) / CBurnGround::WIDTH);
                top = std::min(top, float(min_y) / CBurnGround::HEIGHT);
                right = std::max(right, std::min(1.F, float(max_x) / CBurnGround::WIDTH + 1.F / CBurnGround::WIDTH));
                bottom = std::max(bottom, std::min(1.F, float(max_y) / CBurnGround::HEIGHT + 1.F / CBurnGround::HEIGHT));
            }
        }
        for (const auto &area : model.ground.areas()) {
            if (area.monitor != 1 || (area.workspace && area.workspace != screen.workspace &&
                    area.workspace != screen.special_workspace)) continue;
            for (std::size_t i = 0; i < area.particle_count; ++i) {
                const auto &p = area.particles[i];
                const float fade = static_cast<float>(std::clamp(1.0 - p.age / p.lifetime, 0.0, 1.0));
                append({{float((p.position.x-p.size-box.x)/box.w), float((p.position.y-p.size-box.y)/box.h),
                    float(2*p.size/box.w), float(2*p.size/box.h)},
                    {fade, float(p.angle), float(p.char_depth), float(p.shape)},
                    {0, 0, 0, 0}, {2.F + float(p.kind), 0, 0, 0}});
            }
        }
        const HyprimateParameterV1 visual_parameter{HYPRIMATE_INT, 0,
            {static_cast<std::uint32_t>(visual_count), 0, 0, 0}};
        const HyprimateParameterV1 logical_screen_parameter{HYPRIMATE_VEC4, 0,
            {std::bit_cast<std::uint32_t>(static_cast<float>(box.x)),
                std::bit_cast<std::uint32_t>(static_cast<float>(box.y)),
                std::bit_cast<std::uint32_t>(static_cast<float>(box.w)),
                std::bit_cast<std::uint32_t>(static_cast<float>(box.h))}};
        if (hyprimate_set_parameter(0, &visual_parameter) ||
                hyprimate_set_parameter(1, &logical_screen_parameter) ||
                hyprimate_upload(0, visual_instances.data(), visual_count * sizeof(VisualInstance))) return -1;
        struct Result { HyprimateContinuationFrameResultV1 header; HyprimateContinuationDrawV1 draw; } result{};
        result.header.version = 1;
        result.header.status = model.ground.active(1) ? HYPRIMATE_CONTINUATION_RUNNING : HYPRIMATE_CONTINUATION_COMPLETE;
        if (result.header.status == HYPRIMATE_CONTINUATION_RUNNING && visual_count) {
            const float pad_x = std::ceil(12.F * clock.width / float(box.w)) + 1.F;
            const float pad_y = std::ceil(12.F * clock.height / float(box.h)) + 1.F;
            const float x0 = std::max(0.F, std::floor(left * clock.width) - pad_x);
            const float y0 = std::max(0.F, std::floor(top * clock.height) - pad_y);
            const float x1 = std::min(float(clock.width), std::ceil(right * clock.width) + pad_x);
            const float y1 = std::min(float(clock.height), std::ceil(bottom * clock.height) + pad_y);
            result.header.draw_count = 1;
            result.draw.placement = HYPRIMATE_CONTINUATION_POST_WALLPAPER;
            result.draw.count = 4;
            result.header.footprint[0] = result.draw.clip[0] = x0;
            result.header.footprint[1] = result.draw.clip[1] = y0;
            result.header.footprint[2] = result.draw.clip[2] = x1 - x0;
            result.header.footprint[3] = result.draw.clip[3] = y1 - y0;
        }
        return hyprimate_continuation_frame_result(&result.header);
    }
    // Lossless diagnostic atlas: one little-endian float per RGBA8 pixel.
    atlas.fill({});
    std::size_t opening_count = 0, particle_count = 0, at = 1;
    const auto word = [&](float f) {
        const auto bits = std::bit_cast<std::uint32_t>(f);
        for (unsigned i = 0; i < 4; ++i) atlas[at][i] = static_cast<std::uint8_t>(bits >> (i * 8));
        ++at;
    };
    for (const auto &area : model.ground.areas()) {
        if (area.monitor != 1 || (area.workspace && area.workspace != screen.workspace &&
                area.workspace != screen.special_workspace)) continue;
        for (std::size_t i = 0; i < area.opening_count && opening_count < 32; ++i) {
            const auto &opening = area.openings[i]; const auto &b = opening.front.capture;
            word(static_cast<float>((b.x-box.x)/box.w)); word(static_cast<float>((b.y-box.y)/box.h));
            word(static_cast<float>(b.w/box.w)); word(static_cast<float>(b.h/box.h));
            word(static_cast<float>(opening.front.progress)); word(burn_phase(opening.front.seed));
            word(static_cast<float>(opening.width)); word(static_cast<float>(opening.variation));
            ++opening_count;
        }
    }
    at = 1 + 32 * 8;
    for (const auto &area : model.ground.areas()) {
        if (area.monitor != 1 || (area.workspace && area.workspace != screen.workspace &&
                area.workspace != screen.special_workspace)) continue;
        for (std::size_t i = 0; i < area.particle_count && particle_count < 384; ++i) {
            const auto &p = area.particles[i]; const double radius = p.size * 1.1 + 2;
            if (p.position.x+radius < box.x || p.position.y+radius < box.y ||
                p.position.x-radius > box.x+box.w || p.position.y-radius > box.y+box.h) continue;
            word(static_cast<float>(p.position.x-box.x)); word(static_cast<float>(p.position.y-box.y));
            word(static_cast<float>(p.size)); word(static_cast<float>(p.angle));
            const bool paper = p.kind == CBurnGround::Particle::Kind::Paper;
            word(paper ? static_cast<float>((p.source.x-box.x)/box.w) : 0);
            word(paper ? static_cast<float>((p.source.y-box.y)/box.h) : 0);
            word(static_cast<float>(std::clamp(p.fold,-1.0,1.0)));
            word(static_cast<float>(std::clamp(p.age/p.lifetime,0.0,1.0)));
            word(static_cast<float>(std::clamp(p.char_depth,0.0,1.0)));
            word(static_cast<float>(std::clamp(p.shape,0.0,1.0)));
            word(static_cast<float>(p.kind)); ++particle_count;
        }
    }
    atlas[0] = {static_cast<std::uint8_t>(opening_count), static_cast<std::uint8_t>(particle_count),
        static_cast<std::uint8_t>(particle_count >> 8), 0};
    field.fill({});
    for (const auto &area : model.ground.areas()) {
        if (area.monitor != 1 || (area.workspace && area.workspace != screen.workspace &&
                area.workspace != screen.special_workspace)) continue;
        for (std::size_t i = 0; i < CELLS; ++i) {
            const auto &cell = area.cells[i];
            const auto d = cell.damage(), m = cell.movement_damage();
            if (d > 0) { field[i][0] = std::max(field[i][0], byte(d)); field[i][1] = std::max(field[i][1], byte(cell.heat())); }
            if (m > 0) { field[i][2] = std::max(field[i][2], byte(m)); field[i][3] = std::max(field[i][3], byte(cell.movement_heat())); }
        }
    }
    constexpr std::array<std::array<float, 2>, 6> corners{{{0,0},{1,0},{1,1},{0,0},{1,1},{0,1}}};
    for (std::size_t i = 0; i < CELLS; ++i) for (std::size_t j = 0; j < 6; ++j) {
        const auto &c = corners[j]; const auto &p = field[i];
        vertices[i*6+j] = {(float(i % CBurnGround::WIDTH)+c[0])/CBurnGround::WIDTH,
            (float(i / CBurnGround::WIDTH)+c[1])/CBurnGround::HEIGHT,
            p[0]/255.F,p[1]/255.F,p[2]/255.F,p[3]/255.F};
    }
    for (std::size_t i = 0; i < CELLS; ++i) for (std::size_t j = 0; j < 6; ++j) {
        const auto &c = corners[j]; const auto &p = atlas[i];
        vertices[CELLS*6+i*6+j] = {(float(i % CBurnGround::WIDTH)+c[0])/CBurnGround::WIDTH,
            (float(i / CBurnGround::WIDTH)+c[1])/CBurnGround::HEIGHT,
            p[0]/255.F,p[1]/255.F,p[2]/255.F,p[3]/255.F};
    }
    if (hyprimate_upload(0, vertices.data(), sizeof vertices)) return -1;
    struct Result { HyprimateContinuationFrameResultV1 header; HyprimateContinuationDrawV1 draw[2]; } result{};
    result.header.version = 1;
    result.header.status = model.ground.active(1) ? HYPRIMATE_CONTINUATION_RUNNING : HYPRIMATE_CONTINUATION_COMPLETE;
    if (result.header.status == HYPRIMATE_CONTINUATION_RUNNING) {
        result.header.draw_count = 2; result.header.footprint[2] = clock.width; result.header.footprint[3] = clock.height;
        for (unsigned i = 0; i < 2; ++i) {
            result.draw[i].placement = HYPRIMATE_CONTINUATION_POST_WALLPAPER;
            result.draw[i].first = i * CELLS * 6;
            result.draw[i].count = CELLS * 6;
            result.draw[i].clip[2] = clock.width; result.draw[i].clip[3] = clock.height;
        }
    }
    return hyprimate_continuation_frame_result(&result.header);
}
extern "C" HYPRIMATE_ENTRY("ground_update") std::int32_t ground_update() { return update(false); }
extern "C" HYPRIMATE_ENTRY("visual_update") std::int32_t visual_update() { return update(true); }
