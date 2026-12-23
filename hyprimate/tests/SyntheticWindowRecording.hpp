#pragma once

// Test-only synthetic input interchange. No compositor objects, pixels, or native structs
// are serialized. All coordinates are adjusted logical coordinates; transform is the
// Wayland output transform (0..7), and extent is the untransformed device extent.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "../examples/shaders/hyprimate_window_v1.h"

namespace hyprimate::test::recording {
using Json = nlohmann::json;
struct Frame {
    HyprimateWindowObservationV1 input{};
    std::array<unsigned, 2> output_extent{};
    unsigned output_transform = 0;
};
inline constexpr std::size_t MaxFrames = 4096, MaxBytes = 4 * 1024 * 1024;
// Device conversion applies output scale once, then the Wayland transform.
// Width and height refer to the untransformed physical extent.
inline std::array<double, 2> device_point(double x, double y, double scale,
    std::array<unsigned, 2> extent, unsigned transform) {
    x *= scale; y *= scale;
    const double w = extent[0], h = extent[1];
    switch (transform) {
        case 0: return {x, y};
        case 1: return {h - y, x};
        case 2: return {w - x, h - y};
        case 3: return {y, w - x};
        case 4: return {w - x, y};
        case 5: return {h - y, w - x};
        case 6: return {x, h - y};
        case 7: return {y, x};
        default: throw std::runtime_error("invalid output transform");
    }
}

inline bool valid(const Frame &f) {
    const auto &v = f.input;
    auto finite = [](double x) { return std::isfinite(x) && std::abs(x) <= 1e9; };
    auto box = [&](const double (&b)[4], bool positive) {
        return std::all_of(std::begin(b), std::end(b), finite) &&
            (!positive || (b[2] > 0 && b[3] > 0 && finite(b[0] + b[2]) && finite(b[1] + b[3])));
    };
    auto zero = [](const auto &a) { return std::all_of(std::begin(a), std::end(a), [](double x) { return x == 0; }); };
    return v.tick && v.phase == HYPRIMATE_WINDOW_OBSERVE && v.event <= 3 &&
        (v.previous_event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT || v.previous_event <= 3) &&
        !v.reserved && !(v.flags & ~0x1fffu) && !(v.motion_flags & ~0xffu) &&
        v.edge <= 4 && v.opening_edge <= 4 && finite(v.delta_s) && v.delta_s >= 0 &&
        finite(v.event_elapsed_s) && v.event_elapsed_s >= 0 && finite(v.sample_s) && v.sample_s >= 0 &&
        finite(v.requested_duration_s) && v.requested_duration_s >= 0 && finite(v.scale) && v.scale > 0 &&
        box(v.body, true) && box(v.capture, true) && box(v.goal_body, true) && box(v.rest_capture, true) &&
        box(v.screen, true) && box(v.work_area, true) && box(v.motion_from_body, false) &&
        box(v.motion_from_capture, false) && box(v.motion_body, false) && box(v.motion_capture, false) &&
        box(v.presented_body, false) && box(v.previous_presented_body, false) &&
        std::all_of(std::begin(v.pointer), std::end(v.pointer), finite) &&
        std::all_of(std::begin(v.edge_frame), std::end(v.edge_frame), finite) &&
        ((v.flags & HYPRIMATE_WINDOW_POINTER_VALID) || zero(v.pointer)) &&
        (v.edge || zero(v.edge_frame)) &&
        ((v.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) ||
            (!(v.motion_flags & (HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED | HYPRIMATE_WINDOW_CAPTURE_CHANGED)) &&
             !v.sample_s && zero(v.motion_from_body) && zero(v.motion_from_capture) && zero(v.motion_body) && zero(v.motion_capture))) &&
        ((v.motion_flags & HYPRIMATE_WINDOW_PRESENTED_GEOMETRY) ||
            (!(v.motion_flags & HYPRIMATE_WINDOW_SELECTED_MOTION_ACTIVE) && zero(v.presented_body) && zero(v.previous_presented_body))) &&
        f.output_extent[0] && f.output_extent[1] && f.output_extent[0] <= 8192 && f.output_extent[1] <= 8192 &&
        f.output_transform <= 7;
}

inline Json encode_frame(const Frame &f) {
    if (!valid(f)) throw std::runtime_error("invalid synthetic frame");
    const auto &v = f.input;
    Json j = {{"tick", v.tick}, {"acquisition_seed", v.acquisition_seed}, {"event_seed", v.event_seed},
        {"event", v.event}, {"previous_event", v.previous_event}, {"flags", v.flags},
        {"motion_flags", v.motion_flags}, {"edge", v.edge}, {"opening_edge", v.opening_edge},
        {"delta_s", v.delta_s}, {"event_elapsed_s", v.event_elapsed_s}, {"sample_s", v.sample_s},
        {"requested_duration_s", v.requested_duration_s}, {"scale", v.scale},
        {"output_extent", f.output_extent}, {"output_transform", f.output_transform}};
#define HYPR_RECORD_ARRAY(name) j[#name] = std::vector<double>(std::begin(v.name), std::end(v.name))
    HYPR_RECORD_ARRAY(body); HYPR_RECORD_ARRAY(capture); HYPR_RECORD_ARRAY(goal_body); HYPR_RECORD_ARRAY(rest_capture);
    HYPR_RECORD_ARRAY(screen); HYPR_RECORD_ARRAY(work_area); HYPR_RECORD_ARRAY(motion_from_body);
    HYPR_RECORD_ARRAY(motion_from_capture); HYPR_RECORD_ARRAY(motion_body); HYPR_RECORD_ARRAY(motion_capture);
    HYPR_RECORD_ARRAY(pointer); HYPR_RECORD_ARRAY(edge_frame); HYPR_RECORD_ARRAY(presented_body);
    HYPR_RECORD_ARRAY(previous_presented_body);
#undef HYPR_RECORD_ARRAY
    return j;
}
inline std::string encode(const std::vector<Frame> &frames) {
    if (frames.empty() || frames.size() > MaxFrames) throw std::runtime_error("invalid recording length");
    Json root = {{"version", 1}, {"kind", "synthetic-window-input"}, {"frames", Json::array()}};
    std::uint64_t previous = 0;
    for (const auto &frame : frames) {
        if (frame.input.tick <= previous) throw std::runtime_error("nonmonotonic recording tick");
        previous = frame.input.tick;
        root["frames"].push_back(encode_frame(frame));
    }
    auto text = root.dump();
    if (text.size() > MaxBytes) throw std::runtime_error("recording exceeds byte limit");
    return text;
}
inline std::vector<Frame> decode(std::string_view text) {
    if (text.size() > MaxBytes) throw std::runtime_error("recording exceeds byte limit");
    const auto root = Json::parse(text.begin(), text.end());
    if (!root.is_object() || root.size() != 3 || root.at("version") != 1 ||
        root.at("kind") != "synthetic-window-input" || !root.at("frames").is_array() ||
        root.at("frames").empty() || root.at("frames").size() > MaxFrames)
        throw std::runtime_error("invalid recording header");
    std::vector<Frame> result;
    result.reserve(root.at("frames").size());
    std::uint64_t previous = 0;
    double previous_elapsed = 0;
    unsigned previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    for (const auto &j : root.at("frames")) {
        if (!j.is_object() || j.size() != 30) throw std::runtime_error("invalid recording fields");
        Frame f{};
        auto &v = f.input;
        const auto unsigned_field = [&](const char *name, std::uint64_t maximum) {
            const auto &value = j.at(name);
            if (!value.is_number_unsigned() || value.get<std::uint64_t>() > maximum)
                throw std::runtime_error("invalid unsigned recording field");
        };
        for (const char *name : {"tick", "acquisition_seed", "event_seed"})
            unsigned_field(name, UINT64_MAX);
        for (const char *name : {"event", "previous_event", "flags", "motion_flags", "edge", "opening_edge", "output_transform"})
            unsigned_field(name, UINT32_MAX);
        const auto &extent = j.at("output_extent");
        if (!extent.is_array() || extent.size() != 2) throw std::runtime_error("invalid output extent");
        for (const auto &part : extent)
            if (!part.is_number_unsigned() || part.get<std::uint64_t>() > 8192)
                throw std::runtime_error("invalid output extent");
#define HYPR_RECORD_FIELD(name) j.at(#name).get_to(v.name)
        HYPR_RECORD_FIELD(tick); HYPR_RECORD_FIELD(acquisition_seed); HYPR_RECORD_FIELD(event_seed);
        HYPR_RECORD_FIELD(event); HYPR_RECORD_FIELD(previous_event); HYPR_RECORD_FIELD(flags);
        HYPR_RECORD_FIELD(motion_flags); HYPR_RECORD_FIELD(edge); HYPR_RECORD_FIELD(opening_edge);
        HYPR_RECORD_FIELD(delta_s); HYPR_RECORD_FIELD(event_elapsed_s); HYPR_RECORD_FIELD(sample_s);
        HYPR_RECORD_FIELD(requested_duration_s); HYPR_RECORD_FIELD(scale);
#undef HYPR_RECORD_FIELD
        v.phase = HYPRIMATE_WINDOW_OBSERVE;
        j.at("output_extent").get_to(f.output_extent);
        j.at("output_transform").get_to(f.output_transform);
#define HYPR_RECORD_ARRAY(name) do { const auto &a = j.at(#name); if (!a.is_array() || a.size() != std::size(v.name)) throw std::runtime_error("invalid array"); for (std::size_t i = 0; i < std::size(v.name); ++i) v.name[i] = a.at(i).get<double>(); } while (false)
        HYPR_RECORD_ARRAY(body); HYPR_RECORD_ARRAY(capture); HYPR_RECORD_ARRAY(goal_body); HYPR_RECORD_ARRAY(rest_capture);
        HYPR_RECORD_ARRAY(screen); HYPR_RECORD_ARRAY(work_area); HYPR_RECORD_ARRAY(motion_from_body);
        HYPR_RECORD_ARRAY(motion_from_capture); HYPR_RECORD_ARRAY(motion_body); HYPR_RECORD_ARRAY(motion_capture);
        HYPR_RECORD_ARRAY(pointer); HYPR_RECORD_ARRAY(edge_frame); HYPR_RECORD_ARRAY(presented_body);
        HYPR_RECORD_ARRAY(previous_presented_body);
#undef HYPR_RECORD_ARRAY
        if (!valid(f) || v.tick <= previous || (v.event == previous_event && v.event_elapsed_s < previous_elapsed))
            throw std::runtime_error("invalid recording timeline or frame");
        previous = v.tick; previous_elapsed = v.event_elapsed_s; previous_event = v.event;
        result.push_back(f);
    }
    return result;
}
} // namespace hyprimate::test::recording
