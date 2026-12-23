#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <nlohmann/json.hpp>

#include "GlHarness.hpp"
#include "../../../../examples/shaders/hyprimate_window_v1.h"
#include "shader/GlesRuntime.hpp"
#include "window/swarm/Swarm.hpp"
#include "window/swarm/SwarmGeometry.hpp"
#include "window/swarm/SwarmSprite.hpp"
#include "window/swarm/SwarmAtlas.hpp"
#include "SwarmRasterParity.hpp"
#include "SwarmAcceptanceFixture.hpp"
#include "SwarmAcceptanceStats.hpp"
#include "../../../../tests/GlesOffscreenDevice.hpp"

namespace upload_probe {
    struct UploadedPrefix {
        GLuint buffer = 0;
        std::vector<std::byte> bytes;
    };

    bool capturing = false;
    std::vector<UploadedPrefix> prefixes;
    std::vector<GLsizei> field_instances;
    struct PieceDraw { GLsizei instances; std::array<float, 2> inverse; };
    std::vector<PieceDraw> piece_inverse_sizes;
}

extern "C" void GL_APIENTRY __real_glBufferSubData(
    GLenum target, GLintptr offset, GLsizeiptr size, const void *data);

extern "C" void GL_APIENTRY __wrap_glBufferSubData(
    GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
    if (upload_probe::capturing && target == GL_COPY_WRITE_BUFFER && size > 0) {
        GLint buffer = 0;
        glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &buffer);
        upload_probe::UploadedPrefix prefix{static_cast<GLuint>(buffer),
            std::vector<std::byte>(static_cast<std::size_t>(size))};
        std::memcpy(prefix.bytes.data(), data, prefix.bytes.size());
        upload_probe::prefixes.push_back(std::move(prefix));
    }
    __real_glBufferSubData(target, offset, size, data);
}

extern "C" void GL_APIENTRY __real_glDrawArraysInstanced(
    GLenum mode, GLint first, GLsizei count, GLsizei instances);
extern "C" void GL_APIENTRY __wrap_glDrawArraysInstanced(
    GLenum mode, GLint first, GLsizei count, GLsizei instances) {
    if (upload_probe::capturing && mode == GL_TRIANGLE_STRIP && first == 0 && count == 4) {
        GLint size1 = 0, stride1 = 0, divisor1 = 0, enabled1 = 0;
        GLint size2 = 0, stride2 = 0, divisor2 = 0, enabled2 = 0;
        glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled1);
        glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size1);
        glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride1);
        glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_DIVISOR, &divisor1);
        glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled2);
        glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size2);
        glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride2);
        glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_DIVISOR, &divisor2);
        if (enabled1 && size1 == 4 && stride1 == 20 && divisor1 == 1 &&
            enabled2 && size2 == 1 && stride2 == 20 && divisor2 == 1)
            upload_probe::field_instances.push_back(instances);
        if (enabled1 && size1 == 4 && stride1 == 48 && divisor1 == 1 &&
            enabled2 && size2 == 4 && stride2 == 48 && divisor2 == 1) {
            GLint program = 0;
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            const GLint location = glGetUniformLocation(static_cast<GLuint>(program), "output_inverse_size");
            std::array<float, 2> inverse{-1.0F, -1.0F};
            if (location >= 0) glGetUniformfv(static_cast<GLuint>(program), location, inverse.data());
            upload_probe::piece_inverse_sizes.push_back({instances, inverse});
        }
    }
    __real_glDrawArraysInstanced(mode, first, count, instances);
}

namespace {
    namespace s = hyprimate::shader;
    using hyprimate::Box;
    using namespace swarm_acceptance_fixture;
    using hyprimate::Edge;
    using hyprimate::EdgeSet;
    using hyprimate::SpriteFrame;
    using hyprimate::Swarm;
    using hyprimate::SwarmParams;
    using hyprimate::SwarmPlacement;
    using hyprimate::Transition;
    using upload_probe::UploadedPrefix;

    constexpr unsigned CANVAS_WIDTH = 440;
    constexpr unsigned CANVAS_HEIGHT = 300;
    constexpr unsigned PUBLISHED_TICKS = 96;
    constexpr float PREFIX_TOLERANCE = 2.0e-4F;
    // A sub-millipixel bound allows native/WASM arithmetic to differ without
    // hiding a placement or padding regression in the device-space receipt.
    constexpr double BOUNDS_TOLERANCE = 2.0e-4;
    constexpr std::array<std::string_view, 6> PROJECT_OUTPUT_NAMES{
        "mask_vertices", "cut_vertices", "creature_vertices", "content_vertices",
        "piece_vertices", "body_vertices"};
    bool expanded_control = false;
    bool population_open_control = false;
    constexpr std::array<std::uint64_t, 3> OPEN_RASTER_TICKS{48, 84, 94};
    constexpr std::array<std::uint64_t, 5> MOVE_RASTER_TICKS{10, 40, 41, 80, 120};
    std::filesystem::path evidence_directory;
    nlohmann::json evidence = nlohmann::json::array();
    double evidence_scale = 1.0;
    [[noreturn]] void fail(std::string message);
    void require(bool condition, std::string message);

    std::filesystem::path prefix_record_path;
    std::filesystem::path prefix_compare_path;
    std::ofstream prefix_record;
    std::ifstream prefix_compare;
    std::uint64_t prefix_sequence = 0;

    template <typename T>
    void write_u64(T &stream, std::uint64_t value) {
        std::array<unsigned char, 8> bytes{};
        for (unsigned i = 0; i < bytes.size(); ++i)
            bytes[i] = static_cast<unsigned char>(value >> (8 * i));
        stream.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        require(static_cast<bool>(stream), "cannot write prefix record");
    }

    std::uint64_t read_u64(std::ifstream &stream, std::string_view what) {
        std::array<unsigned char, 8> bytes{};
        stream.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
        require(stream.gcount() == static_cast<std::streamsize>(bytes.size()),
            "truncated prefix comparison " + std::string(what));
        std::uint64_t value = 0;
        for (unsigned i = 0; i < bytes.size(); ++i)
            value |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
        return value;
    }

    void process_prefix_capture() {
        if (prefix_record_path.empty() && prefix_compare_path.empty()) return;
        const auto sequence = prefix_sequence++;
        const auto &prefixes = upload_probe::prefixes;
        const auto &instances = upload_probe::field_instances;
        const auto emit_or_check = [&](std::uint64_t value, std::string_view what) {
            if (!prefix_record_path.empty()) write_u64(prefix_record, value);
            if (!prefix_compare_path.empty())
                require(read_u64(prefix_compare, what) == value,
                    "prefix comparison mismatch at record " + std::to_string(sequence) +
                    " (" + std::string(what) + ")");
        };
        emit_or_check(sequence, "record sequence");
        emit_or_check(prefixes.size(), "prefix count");
        for (std::size_t i = 0; i < prefixes.size(); ++i) {
            const auto &bytes = prefixes[i].bytes;
            emit_or_check(bytes.size(), "prefix byte size");
            if (!prefix_record_path.empty()) {
                prefix_record.write(reinterpret_cast<const char *>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
                require(static_cast<bool>(prefix_record), "cannot write prefix payload");
            }
            if (!prefix_compare_path.empty()) {
                std::array<char, 4096> chunk{};
                std::size_t offset = 0;
                while (offset < bytes.size()) {
                    const auto amount = std::min(chunk.size(), bytes.size() - offset);
                    prefix_compare.read(chunk.data(), static_cast<std::streamsize>(amount));
                    require(prefix_compare.gcount() == static_cast<std::streamsize>(amount),
                        "truncated prefix comparison payload at record " + std::to_string(sequence));
                    require(std::memcmp(chunk.data(), bytes.data() + offset, amount) == 0,
                        "prefix comparison payload mismatch at record " + std::to_string(sequence));
                    offset += amount;
                }
            }
        }
        emit_or_check(instances.size(), "field instance count");
        for (const auto value : instances)
            emit_or_check(static_cast<std::uint32_t>(value), "field instance value");
    }

    void finish_prefix_comparison() {
        if (prefix_compare_path.empty()) return;
        require(prefix_compare.peek() == std::char_traits<char>::eof(),
            "prefix comparison has extra or reordered trailing records");
        require(prefix_compare.eof(), "cannot validate prefix comparison EOF");
    }

    void save_prefix_record() {
        if (!prefix_record_path.empty()) {
            prefix_record.flush();
            require(static_cast<bool>(prefix_record), "cannot finish prefix record");
        }
    }

    void save_evidence(const std::vector<std::uint8_t> &native,
        const std::vector<std::uint8_t> &package, unsigned width, unsigned height,
        std::uint64_t tick, const char *scenario, const swarm_acceptance::PixelStats &stats) {
        if (evidence_directory.empty()) return;
        const auto stem = std::to_string(evidence.size());
        const auto write_ppm = [&](const std::vector<std::uint8_t> &pixels, const std::string &name) {
            std::ofstream out(evidence_directory / name, std::ios::binary);
            if (!out) throw std::runtime_error("cannot create evidence image " + name);
            out << "P6\n" << width << " " << height << "\n255\n";
            for (unsigned y = height; y-- > 0;)
                for (unsigned x = 0; x < width; ++x) {
                    const auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
                    out.write(reinterpret_cast<const char *>(pixels.data() + offset), 3);
                }
            if (!out) throw std::runtime_error("cannot write evidence image " + name);
        };
        const auto native_name = stem + "-native.ppm", package_name = stem + "-package.ppm";
        write_ppm(native, native_name);
        write_ppm(package, package_name);
        evidence.push_back({{"scenario", scenario}, {"tick", tick}, {"scale", evidence_scale},
            {"width", width}, {"height", height}, {"native", native_name}, {"package", package_name},
            {"max", stats.max}, {"mean", stats.mean}, {"fraction_over_5", stats.over5}});
        std::ofstream manifest(evidence_directory / "observations.json");
        manifest << evidence.dump(2) << '\n';
        if (!manifest) throw std::runtime_error("cannot write evidence observations");
    }

    using Vertex = swarm_replay_test::Vertex;
    using NativeRaster = swarm_replay_test::NativeRaster;
    using RasterMeshes = swarm_replay_test::Meshes;
    static_assert(sizeof(hyprimate::SwarmSurfaceBody) == 5 * sizeof(float));
    static_assert(DURATION_SECONDS == FRAME_SECONDS * PUBLISHED_TICKS);

    struct NativeAtlas {
        double core_share = 0.0;
        std::array<SpriteFrame, 8> frames{};
    };


    [[noreturn]] void fail(std::string message) {
        throw std::runtime_error(std::move(message));
    }

    void require(bool condition, std::string message) {
        if (!condition) fail(std::move(message));
    }


    class CaptureUploads {
      public:
        CaptureUploads() {
            require(!upload_probe::capturing, "nested GLES upload capture");
            upload_probe::prefixes.clear();
            upload_probe::field_instances.clear();
            upload_probe::piece_inverse_sizes.clear();
            upload_probe::capturing = true;
        }
        ~CaptureUploads() { upload_probe::capturing = false; }
        CaptureUploads(const CaptureUploads &) = delete;
        CaptureUploads &operator=(const CaptureUploads &) = delete;
    };

    NativeAtlas load_native_atlas(const std::string &path) {
        std::ifstream input(path);
        require(static_cast<bool>(input), "cannot open native atlas frame metadata: " + path);
        nlohmann::json json;
        try {
            input >> json;
        } catch (const std::exception &error) {
            fail("invalid native atlas frame metadata: " + std::string(error.what()));
        }
        require(json.is_object(), "native atlas frame metadata must be an object");
        require(json.contains("core_share") && json["core_share"].is_number(),
            "native atlas metadata is missing numeric core_share");
        require(json.contains("frames") && json["frames"].is_array() && json["frames"].size() == 8,
            "native atlas metadata must contain exactly eight measured frames");

        NativeAtlas atlas;
        atlas.core_share = json["core_share"].get<double>();
        require(std::isfinite(atlas.core_share) && atlas.core_share >= 0.0 && atlas.core_share <= 1.0,
            "native atlas core_share is not finite or outside [0, 1]");
        for (std::size_t i = 0; i < atlas.frames.size(); ++i) {
            const auto &entry = json["frames"][i];
            require(entry.is_object() && entry.contains("centre") && entry["centre"].is_array() &&
                    entry["centre"].size() == 2 && entry.contains("core") && entry["core"].is_number() &&
                    entry.contains("reach") && entry["reach"].is_number(),
                "native atlas frame " + std::to_string(i) + " has an invalid shape");
            auto &frame = atlas.frames[i];
            frame.centre = {entry["centre"][0].get<double>(), entry["centre"][1].get<double>()};
            frame.core = entry["core"].get<double>();
            frame.reach = entry["reach"].get<double>();
            require(std::isfinite(frame.centre.x) && std::isfinite(frame.centre.y) &&
                    std::isfinite(frame.core) && frame.core >= 0.0 &&
                    std::isfinite(frame.reach) && frame.reach >= 0.0,
                "native atlas frame " + std::to_string(i) + " contains invalid measurements");
        }
        return atlas;
    }
    bool same_f64(double left, double right) {
        return std::bit_cast<std::uint64_t>(left) == std::bit_cast<std::uint64_t>(right);
    }

    void compare_native_metadata(const NativeAtlas &staged,
        const hyprimate::SwarmSpriteSheet &native) {
        require(native.frames.size() == staged.frames.size(),
            "native Swarm atlas did not produce eight measured frames");
        require(same_f64(staged.core_share, native.core_share),
            "staged atlas core_share does not preserve native f64 measurement");
        for (std::size_t i = 0; i < staged.frames.size(); ++i) {
            const auto &got = staged.frames[i];
            const auto &expected = native.frames[i];
            require(same_f64(got.centre.x, expected.centre.x) &&
                    same_f64(got.centre.y, expected.centre.y) &&
                    same_f64(got.core, expected.core) &&
                    same_f64(got.reach, expected.reach),
                "staged atlas frame " + std::to_string(i) +
                    " does not preserve native f64 measurements");
        }
    }

    void require_wire_parameter(const s::Package &package, std::size_t slot,
        std::string_view name, s::ValueType type) {
        require(slot < package.parameters.size() && parameter_index(package, name) == slot,
            "Swarm parameter slot " + std::to_string(slot) + " is not " + std::string(name));
        require(package.parameters[slot].initial.type == type,
            "Swarm parameter " + std::string(name) + " has the wrong wire type");
    }

    void require_compact_wire_layout(const s::Package &package) {
        constexpr std::array<std::string_view, 17> fixed_names{
            "body_count", "cohesion", "content_count", "corner_radius", "count",
            "creature_count", "cut_count", "layer_data", "lone_window_sides",
            "mask_count", "output_inverse_size", "piece_count", "responsiveness",
            "separation", "settling", "smoothing_present", "speed"};
        constexpr std::array<s::ValueType, 17> fixed_types{
            s::ValueType::Int, s::ValueType::Float, s::ValueType::Int, s::ValueType::Float,
            s::ValueType::Int, s::ValueType::Int, s::ValueType::Int, s::ValueType::Vec4,
            s::ValueType::Int, s::ValueType::Int, s::ValueType::Vec2, s::ValueType::Int,
            s::ValueType::Float, s::ValueType::Float, s::ValueType::Float, s::ValueType::Int,
            s::ValueType::Float};
        constexpr std::array<std::string_view, 4> frame_fields{
            "centre_x", "centre_y", "core", "reach"};
        constexpr std::array<std::string_view, 4> trailing_names{
            "stagger", "standing_present", "variation", "wander"};
        constexpr std::array<s::ValueType, 4> trailing_types{
            s::ValueType::Float, s::ValueType::Int, s::ValueType::Float, s::ValueType::Float};
        require(package.parameters.size() == 54,
            "compact Swarm manifest must contain exactly 54 parameters");
        for (std::size_t slot = 0; slot < fixed_names.size(); ++slot)
            require_wire_parameter(package, slot, fixed_names[slot], fixed_types[slot]);
        require_wire_parameter(package, 17, "sprite_core_share", s::ValueType::Vec4);
        for (std::size_t frame = 0; frame < 8; ++frame) {
            for (std::size_t field = 0; field < frame_fields.size(); ++field) {
                const auto name = "sprite_frame_" + std::to_string(frame) + "_" +
                    std::string(frame_fields[field]);
                require_wire_parameter(package, 18 + frame * 4 + field, name, s::ValueType::Vec4);
            }
        }
        for (std::size_t i = 0; i < trailing_names.size(); ++i)
            require_wire_parameter(package, 50 + i, trailing_names[i], trailing_types[i]);
    }


    void require_swarm_package(const s::Package &package) {
        require(package.window_lifecycle.has_value() && package.supports(s::Event::Open) &&
                package.supports(s::Event::Close) && package.supports(s::Event::Move),
            "staged effect does not support Open, Close, and Move window lifecycles");
        const auto project = package.window_lifecycle->project_pass();
        require(project < package.passes.size() && package.passes[project].outputs.size() ==
                PROJECT_OUTPUT_NAMES.size(), "Swarm project pass does not publish six mesh prefixes");
        const auto &outputs = package.passes[project].outputs;
        for (std::size_t slot = 0; slot < outputs.size(); ++slot) {
            const auto &ref = outputs[slot];
            require(ref.kind == s::ResourceKind::Buffer && ref.index < package.buffers.size() &&
                    package.buffers[ref.index].name == PROJECT_OUTPUT_NAMES[slot],
                "Swarm project output slot " + std::to_string(slot) + " is not " +
                    std::string(PROJECT_OUTPUT_NAMES[slot]));
        }
        constexpr std::array<std::string_view, 11> parameter_names{
            "body_count", "content_count", "creature_count", "cut_count", "corner_radius",
            "layer_data", "mask_count", "piece_count", "standing_present", "smoothing_present",
            "output_inverse_size"};
        const auto &parameters = package.passes[project].cpu_parameters;
        require(parameters.size() == (expanded_control ? 10U : parameter_names.size()),
            "Swarm project parameter count is incorrect");
        for (std::size_t slot = 0; slot < parameters.size(); ++slot) {
            const auto index = parameters[slot];
            require(index < package.parameters.size() && package.parameters[index].name == parameter_names[slot],
                "Swarm project parameter slot " + std::to_string(slot) + " is incorrect");
        }
        if (!expanded_control) {
            require_compact_wire_layout(package);
            require(package.parameters[parameters.back()].initial.type == s::ValueType::Vec2,
                "Swarm output_inverse_size must be a vec2");
        }
        constexpr unsigned cell = hyprimate::swarm_geometry::CELL_PX;
        const auto atlas = std::ranges::find(package.textures, std::string_view{"atlas"}, &s::Texture::name);
        require(atlas != package.textures.end() && atlas->image_width == 10 * cell &&
                atlas->image_height == cell && atlas->image.size() ==
                    static_cast<std::size_t>(10 * cell) * cell * 4,
            "staged package atlas is not the native eight-frame atlas with two shape cells");
    }


    double compare_box(const double (&actual)[4], const Box &expected,
        std::string_view what, std::uint64_t tick) {
        const std::array values{expected.x, expected.y, expected.w, expected.h};
        double worst = 0;
        for (std::size_t i = 0; i < values.size(); ++i) {
            const double difference = std::abs(actual[i] - values[i]);
            if (!std::isfinite(difference) || difference > BOUNDS_TOLERANCE)
                fail("tick " + std::to_string(tick) + " " + std::string(what) + " component " +
                    std::to_string(i) + ": package=" + std::to_string(actual[i]) +
                    " native=" + std::to_string(values[i]));
            worst = std::max(worst, difference);
        }
        return worst;
    }


    template <typename T>
    void compare_prefix(const std::vector<T> &expected, const UploadedPrefix &uploaded,
        std::string_view name, std::uint64_t tick) {
        const std::size_t expected_bytes = expected.size() * sizeof(T);
        require(uploaded.bytes.size() == expected_bytes,
            "tick " + std::to_string(tick) + " " + std::string(name) + " upload length differs");
        for (std::size_t lane = 0; lane < expected_bytes / sizeof(float); ++lane) {
            float expected_value = 0.0F, actual_value = 0.0F;
            std::memcpy(&expected_value,
                reinterpret_cast<const std::byte *>(expected.data()) + lane * sizeof(float), sizeof(float));
            std::memcpy(&actual_value, uploaded.bytes.data() + lane * sizeof(float), sizeof(float));
            require(std::isfinite(expected_value) && std::isfinite(actual_value) &&
                    std::abs(expected_value - actual_value) <= PREFIX_TOLERANCE,
                "tick " + std::to_string(tick) + " " + std::string(name) +
                    " differs at float lane " + std::to_string(lane));
        }
    }

    void check_packet(const UploadedPrefix &upload, std::size_t slot, std::uint64_t tick) {
        const std::array<std::size_t, 6> strides = expanded_control
            ? std::array<std::size_t, 6>{16, 16, 16, 16, 16, 20}
            : std::array<std::size_t, 6>{80, 32, 80, 16, 48, 20};
        const std::array<std::size_t, 6> limits = expanded_control
            ? std::array<std::size_t, 6>{7200, 9600, 7200, 12, 2406, 400}
            : std::array<std::size_t, 6>{400, 1600, 400, 12, 401, 400};
        const auto bytes = upload.bytes.size();
        const auto name = std::string(PROJECT_OUTPUT_NAMES[slot]);
        require(bytes && bytes % strides[slot] == 0 && bytes / strides[slot] <= limits[slot],
            "tick " + std::to_string(tick) + " invalid packet size for " + name);
        for (std::size_t offset = 0; offset < bytes; offset += sizeof(float)) {
            float value;
            std::memcpy(&value, upload.bytes.data() + offset, sizeof(value));
            require(std::isfinite(value), "tick " + std::to_string(tick) +
                " nonfinite packet lane in " + name);
        }
    }

    void compare_mesh_uploads(const hyprimate::SwarmMeshes<Vertex> &meshes,
        const Swarm &native, const NativeAtlas &atlas, double width, double height,
        std::array<GLuint, PROJECT_OUTPUT_NAMES.size()> &buffers, std::uint64_t tick) {
        const auto size = native.size();
        const double scale_x = width / size.x, scale_y = height / size.y;
        const double unit = std::min(scale_x, scale_y);
        std::array<std::size_t, 6> counts{0, meshes.walking_cut.size() / 6, 0,
            meshes.content.size(), meshes.pieces.size() / 6, meshes.bodies.size()};
        for (const auto &agent : native.agents()) {
            if (expanded_control) break;
            if (!agent.visible) continue;
            const bool stands = hyprimate::swarm_geometry::standing(agent);
            if (agent.lock >= 1.0) {
                ++counts[0];
                continue;
            }
            const auto frame = hyprimate::walk_frame(agent.walk, 2.0 * agent.fit,
                static_cast<int>(atlas.frames.size()));
            const double side = hyprimate::sprite_size(atlas.frames[static_cast<std::size_t>(frame)],
                hyprimate::SpriteFit{agent.fit * unit},
                hyprimate::SpriteCover{agent.reach * std::max(scale_x, scale_y)},
                hyprimate::SpriteLock{stands ? 0.0 : agent.lock});
            if (side > 0.0) ++counts[stands ? 2 : 0];
        }
        if (expanded_control) {
            counts = {meshes.mask.size(), meshes.walking_cut.size(), meshes.creatures.size(),
                meshes.content.size(), meshes.pieces.size(), meshes.bodies.size()};
        }
        const std::array<std::size_t, 6> strides = expanded_control
            ? std::array<std::size_t, 6>{16, 16, 16, 16, 16, 20}
            : std::array<std::size_t, 6>{80, 32, 80, 16, 48, 20};
        std::size_t next = 0;
        for (std::size_t slot = 0; slot < counts.size(); ++slot) {
            if (!counts[slot]) continue;
            require(next < upload_probe::prefixes.size(),
                "tick " + std::to_string(tick) + " omitted staged mesh upload " +
                    std::string(PROJECT_OUTPUT_NAMES[slot]));
            const auto &upload = upload_probe::prefixes[next++];
            require(upload.buffer != 0, "captured mesh prefix has no bound buffer object");
            if (buffers[slot] == 0) buffers[slot] = upload.buffer;
            require(buffers[slot] == upload.buffer,
                "tick " + std::to_string(tick) + " uploaded " + std::string(PROJECT_OUTPUT_NAMES[slot]) +
                    " to a different package buffer");
            check_packet(upload, slot, tick);
            require(upload.bytes.size() == counts[slot] * strides[slot],
                "tick " + std::to_string(tick) + " packet count differs for " +
                    std::string(PROJECT_OUTPUT_NAMES[slot]));
            if (slot == 3) compare_prefix(meshes.content, upload, PROJECT_OUTPUT_NAMES[slot], tick);
            if (slot == 5) compare_prefix(meshes.bodies, upload, PROJECT_OUTPUT_NAMES[slot], tick);
        }
        require(next == upload_probe::prefixes.size(),
            "tick " + std::to_string(tick) + " made an unaccounted window-buffer upload");
        const auto &draws = upload_probe::field_instances;
        require(meshes.bodies.size() <= 400 &&
                (meshes.bodies.empty() ? (draws.empty() || (draws.size() == 1 && draws[0] == 0)) :
                    (draws.size() == 1 && draws[0] == static_cast<GLsizei>(meshes.bodies.size()))),
            "tick " + std::to_string(tick) + " field draw instance count differs from projected bodies");
        if (!expanded_control) {
            const auto &sizes = upload_probe::piece_inverse_sizes;
            require(counts[4] == 0 ? (sizes.empty() || (sizes.size() == 1 && sizes[0].instances == 0)) :
                    (sizes.size() == 1 && sizes[0].instances == static_cast<GLsizei>(counts[4])),
                "tick " + std::to_string(tick) + " unexpected piece draw count");
            for (const auto &draw : sizes) {
                if (draw.instances == 0) continue;
                const auto &inverse = draw.inverse;
                require(std::isfinite(inverse[0]) && std::isfinite(inverse[1]) &&
                        inverse[0] > 0 && inverse[1] > 0 &&
                        std::abs(inverse[0] - 1.0F / width) < 1.0e-7F &&
                        std::abs(inverse[1] - 1.0F / height) < 1.0e-7F,
                    "tick " + std::to_string(tick) + " invalid output_inverse_size");
            }
        }
        process_prefix_capture();

    }

    std::vector<std::uint8_t> read_rgba(GLuint framebuffer, unsigned width, unsigned height) {
        GLint previous_framebuffer = 0, previous_read_buffer = 0;
        GLint previous_pack_alignment = 4, previous_pack_buffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_framebuffer);
        glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &previous_pack_alignment);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous_pack_buffer);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
        glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height),
            GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const GLenum error = glGetError();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previous_framebuffer));
        glReadBuffer(static_cast<GLenum>(previous_read_buffer));
        glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(previous_pack_buffer));
        glPixelStorei(GL_PACK_ALIGNMENT, previous_pack_alignment);
        require(error == GL_NO_ERROR, "cannot read Swarm package RGBA output");
        return pixels;
    }

    void compare_native_atlas(NativeRaster &native_raster, const s::Package &package,
        const std::vector<std::uint8_t> &baked_argb) {
        const auto atlas = std::ranges::find(package.textures, std::string_view{"atlas"},
            &s::Texture::name);
        require(atlas != package.textures.end() &&
                atlas->image_width == native_raster.atlas_width() &&
                atlas->image_height == native_raster.atlas_height(),
            "staged Swarm atlas dimensions differ from the selected native sprite atlas");
        const auto raster_rgba = native_raster.atlas_pixels();
        require(raster_rgba.size() == atlas->image.size() &&
                std::equal(raster_rgba.begin(), raster_rgba.end(), atlas->image.begin()),
            "staged Swarm atlas pixels differ from the selected native sprite raster");
        require(baked_argb.size() == raster_rgba.size(),
            "selected native Swarm atlas has an unexpected byte size");
        for (std::size_t offset = 0; offset < baked_argb.size(); offset += 4) {
            std::uint32_t argb = 0;
            std::memcpy(&argb, baked_argb.data() + offset, sizeof(argb));
            require(raster_rgba[offset] == static_cast<std::uint8_t>(argb >> 16) &&
                    raster_rgba[offset + 1] == static_cast<std::uint8_t>(argb >> 8) &&
                    raster_rgba[offset + 2] == static_cast<std::uint8_t>(argb) &&
                    raster_rgba[offset + 3] == static_cast<std::uint8_t>(argb >> 24),
                "selected NativeRaster differs from the production Cairo atlas");
        }
    }

    bool contains_sprite_art(const RasterMeshes &meshes) {
        const auto frame_uv = [](const Vertex &vertex) { return vertex.u < 0.82F; };
        return std::ranges::any_of(meshes.creatures, frame_uv) ||
            std::ranges::any_of(meshes.mask, frame_uv);
    }

    // Fractional device extents leave a few isolated antialiased fringe pixels on which the CPU
    // reference and GL disagree, with no pattern in tick or position (Open is exact; integral
    // Move stays within two steps). Measured on NVIDIA and llvmpipe across every Move step: at most
    // 3 pixels over 5/255 and a worst single pixel of 88/255, all other pixels within 1/255. Accept
    // a handful of such pixels, but keep the perceptual mean and coverage limits, so a misplaced
    // creature or a wrong crop still fails.
    constexpr std::size_t FRINGE_MAX_PIXELS = 6;
    constexpr unsigned FRINGE_MAX_ERROR = 128;

    bool fringe_gate(const swarm_acceptance::PixelStats &stats) {
        const auto over8 = static_cast<std::size_t>(std::llround(stats.over8 * static_cast<double>(stats.pixels)));
        return stats.max <= FRINGE_MAX_ERROR && over8 <= FRINGE_MAX_PIXELS && stats.mean <= 0.25 &&
            stats.over5 <= 0.001 && (!stats.native_empty || stats.max == 0);
    }

    bool compare_raster_frame(NativeRaster &native_raster,
        const RasterMeshes &meshes,
        const s::Source &source,
        const s::Target &target,
        std::uint64_t tick,
        const char *scenario,
        bool bounded_fringe = false) {
        const auto native_pixels = native_raster.render(source.texture, source.width, source.height,
            static_cast<unsigned>(std::ceil(static_cast<double>(source.uv[2]) * source.width)),
            static_cast<unsigned>(std::ceil(static_cast<double>(source.uv[3]) * source.height)), meshes);
        const auto package_pixels = read_rgba(target.framebuffer, target.width, target.height);
        const auto stats = swarm_acceptance::compare_rgba(native_pixels, package_pixels);
        save_evidence(native_pixels, package_pixels, target.width, target.height, tick, scenario, stats);
        std::printf("raster scenario=%s tick=%llu max_channel_error=%u mean_pixel_max=%.9g fraction_over_5=%.9g\n",
            scenario, static_cast<unsigned long long>(tick), stats.max, stats.mean, stats.over5);
        const bool within_gate = bounded_fringe ? fringe_gate(stats) : swarm_acceptance::perceptual_gate(stats);
        require(within_gate,
            std::string(scenario) + " tick " + std::to_string(tick) +
                " native/package raster exceeds " + (bounded_fringe ? "bounded fringe gate" : "perceptual gate"));
        bool transparent = false, translucent = false, colored = false;
        for (std::size_t i = 0; i < native_pixels.size(); i += 4) {
            const auto alpha = native_pixels[i + 3];
            transparent |= alpha == 0;
            translucent |= alpha > 0 && alpha < 255;
            colored |= native_pixels[i] != 0 || native_pixels[i + 1] != 0 || native_pixels[i + 2] != 0;
        }
        return transparent && translucent && colored && contains_sprite_art(meshes);
    }

    class ReplayTargets {
      public:
        ReplayTargets(unsigned width = CANVAS_WIDTH, unsigned height = CANVAS_HEIGHT,
            bool fractional_source = false)
            : m_width(width), m_height(height), m_fractional_source(fractional_source) {
            glGenTextures(1, &m_source);
            glBindTexture(GL_TEXTURE_2D, m_source);
            configure_texture();
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
            std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
            for (unsigned y = 0; y < height; ++y) {
                for (unsigned x = 0; x < width; ++x) {
                    const bool transparent =
                        (x < width / 4 && y < height / 5) ||
                        (x > 3 * width / 4 && y > 4 * height / 5);
                    const unsigned alpha = transparent ? 0U :
                        ((x + 3 * y) % 7 == 0 ? 255U : 64U + ((17 * x + 29 * y) % 191));
                    const unsigned red = 31U + ((13 * x + 7 * y) % 224);
                    const unsigned green = 19U + ((5 * x + 23 * y) % 232);
                    const unsigned blue = 37U + ((19 * x + 11 * y) % 218);
                    const std::size_t pixel = (static_cast<std::size_t>(y) * width + x) * 4;
                    auto *rgba = pixels.data() + pixel;
                    rgba[0] = static_cast<std::uint8_t>((red * alpha + 127) / 255);
                    rgba[1] = static_cast<std::uint8_t>((green * alpha + 127) / 255);
                    rgba[2] = static_cast<std::uint8_t>((blue * alpha + 127) / 255);
                    rgba[3] = static_cast<std::uint8_t>(alpha);
                    if (m_fractional_source && x == 400 && y <= 275) {
                        rgba[0] = 32; rgba[1] = 220; rgba[2] = 250; rgba[3] = 255;
                    }
                    if (m_fractional_source && y == 275 && x <= 400) {
                        rgba[0] = 250; rgba[1] = 120; rgba[2] = 20; rgba[3] = 255;
                    }
                    if (m_fractional_source && (x == 401 || y == 276)) {
                        rgba[0] = 255; rgba[1] = 0; rgba[2] = 255; rgba[3] = 255;
                    }
                }
            }
            const auto alpha_at = [&](unsigned x, unsigned y) {
                return pixels[(static_cast<std::size_t>(y) * width + x) * 4 + 3];
            };
            if (m_fractional_source) {
                const std::size_t partial = (static_cast<std::size_t>(275) * width + 400) * 4;
                const std::size_t right_sentinel = (static_cast<std::size_t>(275) * width + 401) * 4;
                const std::size_t bottom_sentinel = (static_cast<std::size_t>(276) * width + 400) * 4;
                require(width == 402 && height == 277 && pixels[partial + 3] == 255 &&
                        pixels[right_sentinel] == 255 && pixels[right_sentinel + 1] == 0 &&
                        pixels[bottom_sentinel + 2] == 255,
                    "fractional source fixture lost partial-edge texels or backing-only sentinels");
            } else {
                require(alpha_at(0, 0) == 0 && alpha_at(width - 1, 0) != 0 &&
                        alpha_at(0, height - 1) != 0 && alpha_at(width - 1, height - 1) == 0,
                    "Swarm replay client fixture lost its asymmetric transparent corners");
            }
            require(pixels[(static_cast<std::size_t>(height / 3) * width + width / 5) * 4] !=
                    pixels[(static_cast<std::size_t>(height / 3) * width + 4 * width / 5) * 4],
                "Swarm replay client fixture lost its asymmetric color pattern");
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height,
                GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

            glGenTextures(1, &m_output);
            glBindTexture(GL_TEXTURE_2D, m_output);
            configure_texture();
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
            glGenFramebuffers(1, &m_framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_output, 0);
            require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "cannot create Swarm replay output framebuffer");
        }

        ~ReplayTargets() {
            if (m_framebuffer) glDeleteFramebuffers(1, &m_framebuffer);
            if (m_output) glDeleteTextures(1, &m_output);
            if (m_source) glDeleteTextures(1, &m_source);
        }

        ReplayTargets(const ReplayTargets &) = delete;
        ReplayTargets &operator=(const ReplayTargets &) = delete;

        s::Source source() const { return {m_source, m_width, m_height}; }
        s::Source source(double crop_width, double crop_height) const {
            auto result = source();
            result.uv = {0, 0, static_cast<float>(crop_width / m_width),
                static_cast<float>(crop_height / m_height)};
            return result;
        }
        s::Target target() const {
            return {.framebuffer = m_framebuffer, .texture = m_output,
                .width = m_width, .height = m_height, .clear_before_render = true};
        }

      private:
        static void configure_texture() {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        unsigned m_width, m_height;
        bool m_fractional_source = false;
        GLuint m_source = 0, m_output = 0, m_framebuffer = 0;
    };


    void compare_body_action(const HyprimateWindowStepResultV1 &result,
        const Box &goal, bool entry, std::uint64_t tick) {
        if (entry) {
            require(result.action == HYPRIMATE_WINDOW_DRIVE,
                "tick " + std::to_string(tick) + " did not drive the first Open body to its goal");
            compare_box(result.body, goal, "entry body", tick);
        } else {
            require(result.action == HYPRIMATE_WINDOW_ACTION_NONE &&
                    std::ranges::all_of(result.body, [](double value) { return value == 0.0; }),
                "tick " + std::to_string(tick) + " unexpectedly changed the stationary window body");
        }
    }

    void replay_move(s::Program &program, const s::Values &values, const SwarmParams &native_params,
        const NativeAtlas &atlas, NativeRaster &native_raster,
        const s::Source &source, const s::Target &target, double scale, bool catchup = false);
    void replay_close(s::Program &program, std::size_t variation_index, const s::Values &values,
        const SwarmParams &native_params, const NativeAtlas &atlas, NativeRaster &native_raster,
        const s::Source &source, const s::Target &target, double scale);
    void replay_fractional_origins(s::Program &program, const s::Values &values,
        const SwarmParams &native_params, const NativeAtlas &atlas, NativeRaster &native_raster);

    void run_replay(const std::string &effect_path, const std::string &metadata_path,
        bool require_es30, std::string_view required_renderer, std::string_view required_pci,
        std::string_view native_sprite) {
        gl_harness::CContext context(CANVAS_WIDTH, CANVAS_HEIGHT);
        if (!context.valid()) fail("SKIP: no GLES context");
        const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        require(renderer != nullptr, "cannot query GL renderer");
        const std::string_view actual_renderer{renderer};
        offscreen_device::require_renderer(actual_renderer, required_renderer);
        offscreen_device::require_owned_pci(required_pci);
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (require_es30 && (major != 3 || minor != 0)) fail("SKIP: test requires an actual GLES 3.0 context");
        std::fprintf(stderr, "%s | %s\n", glGetString(GL_VERSION), renderer);
        std::fprintf(stderr, "replay mode: %s%s\n", expanded_control ? "expanded control" : "compact",
            population_open_control ? " population 400 Open only" : "");
        NativeRaster native_raster(native_sprite);

        const NativeAtlas atlas = load_native_atlas(metadata_path);
        hyprimate::SwarmSpriteSheet native_sheet;
        std::vector<std::uint8_t> native_baked_pixels;
        const auto bake_status = hyprimate::bake_swarm_atlas(std::string(native_sprite),
            SWARM_TEST_SPRITE_DIR, false, native_sheet, native_baked_pixels);
        require(bake_status == CAIRO_STATUS_SUCCESS,
            "cannot bake selected native Swarm atlas: " +
                std::string(cairo_status_to_string(bake_status)));
        compare_native_metadata(atlas, native_sheet);
        auto loaded = s::load_package(effect_path);
        require(static_cast<bool>(loaded), loaded ? "" : loaded.error());
        auto defaults = s::parameter_values(*loaded);
        require(static_cast<bool>(defaults), defaults ? "" : defaults.error());
        if (!expanded_control) {
            const auto encoded = [&](const std::string &name, double expected) {
                const auto &value = (*defaults)[parameter_index(*loaded, name)];
                require(value.type == s::ValueType::Vec4, name + " is not a vec4");
                const auto bits = std::bit_cast<std::uint64_t>(expected);
                for (unsigned lane = 0; lane < 4; ++lane)
                    require(value.numbers[lane] == static_cast<float>((bits >> (16 * lane)) & 65535),
                        name + " does not preserve atlas metadata bits");
            };
            encoded("sprite_core_share", atlas.core_share);
            for (std::size_t i = 0; i < atlas.frames.size(); ++i) {
                const auto prefix = "sprite_frame_" + std::to_string(i) + "_";
                const auto &frame = atlas.frames[i];
                encoded(prefix + "centre_x", frame.centre.x);
                encoded(prefix + "centre_y", frame.centre.y);
                encoded(prefix + "core", frame.core);
                encoded(prefix + "reach", frame.reach);
            }
        }
        const auto native_params = matched_default_parameters(*loaded, *defaults);
        const auto close_variation_index = parameter_index(*loaded, "variation");
        const auto count_index = parameter_index(*loaded, "count");
        require_swarm_package(*loaded);
        compare_native_atlas(native_raster, *loaded, native_baked_pixels);

        s::Program program;
        std::string error;
        if (!program.initialize_window(std::move(*loaded), *defaults, error, eglGetProcAddress))
            fail("cannot prepare staged Swarm package: " + error);
        ReplayTargets targets;
        ReplayTargets grown_targets(520, 356);
        struct OpenFixture { double scale; int population; bool grown; };
        constexpr std::array fixtures{
            OpenFixture{1.0, 0, false}, OpenFixture{1.25, 0, false},
            OpenFixture{0.75, 0, false}, OpenFixture{1.5, 0, false},
            OpenFixture{1.0, 1, false}, OpenFixture{1.0, 17, false},
            OpenFixture{1.0, 400, false}, OpenFixture{1.0, 0, true}};
        for (const auto &[scale, population, grown] : fixtures) {
        if (population_open_control && population != 400) continue;
        const auto source = grown ? grown_targets.source() : targets.source();
        const auto target = grown ? grown_targets.target() : targets.target();
        evidence_scale = scale;
        auto fixture_values = *defaults;
        auto fixture_params = native_params;
        if (population) {
            fixture_values[count_index].integer = population;
            fixture_params.count = population;
        }
        std::size_t min_bodies = 400, max_bodies = 0, zero_body_frames = 0;
        s::Instance instance;
        require(instance.initialize(program, source.width, source.height, error),
            "cannot initialize staged Swarm instance: " + error);
        const Box goal{300.0 / scale, 210.0 / scale,
            source.width / scale, source.height / scale};
        constexpr Box screen{0.0, 0.0, 1280.0, 960.0};
        constexpr std::array all_edges{Edge::Top, Edge::Bottom, Edge::Left, Edge::Right};
        EdgeSet sides;
        for (const Edge edge : all_edges) sides.add(edge);

        Swarm native;
        native.begin(Transition::Open, fixture_params, EVENT_SEED,
            SwarmPlacement{.capture = goal, .body = goal, .screen = screen}, sides,
            DURATION_SECONDS * 1000.0);
        require(native.opening() && native.active(), "native Swarm rejected the fixed Open fixture");

        std::array<GLuint, PROJECT_OUTPUT_NAMES.size()> upload_buffers{};
        unsigned projected_ticks = 0;
        unsigned completed_tick = 0;
        double max_bounds_error = 0;
        bool saw_open_raster = false;
        const std::uint32_t edge_sides = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE |
            HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;

        for (std::uint64_t tick = 1; tick <= PUBLISHED_TICKS; ++tick) {
            const double elapsed = static_cast<double>(tick) * FRAME_SECONDS;
            auto wire = observation(tick, elapsed, goal, screen);
            wire.scale = scale;

            // This is one published observation, not one raw solver step. Swarm::advance owns the
            // internal 1/120-second accumulator; the package and native model receive the same delta.
            const bool native_active = native.advance(FRAME_SECONDS);
            HyprimateWindowStepResultV1 result{};
            if (!instance.observe_window(wire, fixture_values, result, error, edge_sides))
                fail("observe tick " + std::to_string(tick) + ": " + error);
            const auto native_status = native_active ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
            require(result.status == native_status,
                "published Draw/Complete status differs at tick " + std::to_string(tick));
            compare_body_action(result, goal, tick == 1 && native_active, tick);

            if (!native_active) {
                completed_tick = static_cast<unsigned>(tick);
                require(tick == PUBLISHED_TICKS && elapsed == DURATION_SECONDS &&
                        !native.active() && !native.closed(),
                    "native Open did not complete at the exact fixed duration");
                break;
            }

            wire.phase = HYPRIMATE_WINDOW_PROJECT;
            wire.delta_s = 0.0;
            s::Frame frame{};
            frame.tick = tick;
            frame.seed = ACQUISITION_SEED;
            frame.event = s::Event::Open;
            frame.elapsed = static_cast<float>(elapsed);
            frame.delta = static_cast<float>(FRAME_SECONDS);
            frame.duration = static_cast<float>(DURATION_SECONDS);
            frame.width = static_cast<float>(goal.w);
            frame.height = static_cast<float>(goal.h);
            frame.scale = static_cast<float>(scale);
            frame.geometry = {static_cast<float>(goal.x), static_cast<float>(goal.y),
                static_cast<float>(goal.w), static_cast<float>(goal.h)};
            frame.previous_geometry = frame.geometry;
            if (!instance.project_window(wire, frame, error))
                fail("project tick " + std::to_string(tick) + ": " + error);

            const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->tick == tick,
                "projected Swarm pose does not belong to published tick " + std::to_string(tick));
            max_bounds_error = std::max(max_bounds_error,
                compare_box(staged->pose.bounds, padded_native_bounds(native), "padded native bounds", tick));

            hyprimate::SwarmMeshes<Vertex> meshes;
            const hyprimate::swarm_geometry::Box source_box{0.0, 0.0,
                static_cast<double>(source.width), static_cast<double>(source.height)};
            hyprimate::swarm_geometry::fill(native, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                atlas.core_share, source_box, source_box, {0.0, 0.0},
                {static_cast<double>(source.width), static_cast<double>(source.height)}, meshes);

            upload_probe::prefixes.clear();
            {
                CaptureUploads capture;
                require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                    "owner render tick " + std::to_string(tick) + ": " + error);
            }
            compare_mesh_uploads(meshes, native, atlas, source.width, source.height, upload_buffers, tick);
            const auto drawn_bodies = upload_probe::field_instances.empty() ? 0U :
                static_cast<unsigned>(upload_probe::field_instances.front());
            min_bodies = std::min(min_bodies, static_cast<std::size_t>(drawn_bodies));
            max_bodies = std::max(max_bodies, static_cast<std::size_t>(drawn_bodies));
            zero_body_frames += drawn_bodies == 0;
            if (std::ranges::find(OPEN_RASTER_TICKS, tick) != OPEN_RASTER_TICKS.end()) {
                saw_open_raster |= compare_raster_frame(native_raster, meshes, source, target, tick,
                    grown ? "resized fresh Open" : "Open");
            }
            ++projected_ticks;
            const auto committed_bytes = instance.statistics().upload_bytes;
            const auto committed = instance.window_pose(s::WindowPoseSelection::Committed);
            require(committed && committed->tick == tick,
                "owner upload did not commit tick " + std::to_string(tick));

            upload_probe::prefixes.clear();
            {
                CaptureUploads capture;
                require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                    "repeated owner render tick " + std::to_string(tick) + ": " + error);
            }
            require(upload_probe::prefixes.empty() && instance.statistics().upload_bytes == committed_bytes,
                "same-tick owner redraw uploaded already committed Swarm buffers");

            upload_probe::prefixes.clear();
            {
                CaptureUploads capture;
                require(instance.render_window(source, target, s::WindowDrawMode::Replay, tick, error),
                    "capture/replay render tick " + std::to_string(tick) + ": " + error);
            }
            require(upload_probe::prefixes.empty() && instance.statistics().upload_bytes == committed_bytes,
                "read-only capture/replay uploaded staged Swarm buffers");
        }
        require(completed_tick == PUBLISHED_TICKS && projected_ticks == PUBLISHED_TICKS - 1,
            "Swarm replay did not cover all Draw ticks and the exact terminal Complete tick");
        if (!population) require(saw_open_raster, "Open samples did not exercise mixed sprite raster");
        if (population) {
            require(max_bodies > 0 && max_bodies <= static_cast<std::size_t>(population) && zero_body_frames,
                "population fixture did not exercise both empty and active field draws");
            std::printf("population=%d field_instances_min=%zu field_instances_max=%zu zero_body_frames=%zu\n",
                population, min_bodies, max_bodies, zero_body_frames);
        }
        if (population == 400 && !population_open_control)
            replay_move(program, fixture_values, fixture_params, atlas, native_raster, source, target, scale, true);
        require(glGetError() == GL_NO_ERROR, "GLES error after Swarm package replay");
        if (!population && !grown) {
            replay_move(program, *defaults, native_params, atlas, native_raster, source, target, scale);
            replay_close(program, close_variation_index, *defaults, native_params, atlas, native_raster,
                source, target, scale);
        }
        std::printf("scale=%.2f size=%ux%u published_ticks=%u projected=%u complete_tick=%u duration=%.17g max_bounds_error=%.9g\n",
            scale, source.width, source.height, PUBLISHED_TICKS, projected_ticks, completed_tick, DURATION_SECONDS, max_bounds_error);
        }
        if (!population_open_control)
            replay_fractional_origins(program, *defaults, native_params, atlas, native_raster);
    }

    void replay_fractional_origins(s::Program &program, const s::Values &values,
        const SwarmParams &native_params, const NativeAtlas &atlas, NativeRaster &native_raster) {
        double scale = 1.25;
        constexpr Box screen{0, 0, 1280, 960};
        constexpr std::uint32_t all_edges = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE |
            HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;
        constexpr std::uint32_t close_edges = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE |
            HYPRIMATE_WINDOW_EDGE_SIDES_TOP | HYPRIMATE_WINDOW_EDGE_SIDES_LEFT;
        constexpr std::uint64_t close_seed = 0x27c8328a6cb31455ULL;
        ReplayTargets targets(402, 277, true);
        evidence_scale = scale;
        EdgeSet sides, closing_sides;
        for (const auto edge : {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right}) sides.add(edge);
        closing_sides.add(Edge::Top);
        closing_sides.add(Edge::Left);
        for (const unsigned variant : {0U, 1U, 2U}) {
            const bool moving = variant != 0;
            scale = 1.25;
            Box capture{45.0, 90.0, 320.25, 220.25};
            Swarm native;
            s::Instance instance;
            std::string error;
            const auto initial_source = targets.source(capture.w * scale, capture.h * scale);
            require(instance.initialize(program, initial_source.width, initial_source.height, error),
                "cannot initialize fractional-origin fixture: " + error);
            if (moving)
                native.begin_movement(native_params, ACQUISITION_SEED,
                    {.capture = capture, .body = capture, .screen = screen});
            else
                native.begin(Transition::Open, native_params, EVENT_SEED,
                    {.capture = capture, .body = capture, .screen = screen}, sides,
                    DURATION_SECONDS * 1000.0);
            std::array<GLuint, PROJECT_OUTPUT_NAMES.size()> buffers{};
            std::uint64_t tick = 0;
            const char *scenario = variant == 2 ? "fractional extent fixed-scale Move-to-Close" :
                (moving ? "fractional Move-to-Close" : "fractional Open-to-Close");
            const auto project = [&](HyprimateWindowObservationV1 wire, s::Event event, bool sample) {
                wire.phase = HYPRIMATE_WINDOW_PROJECT;
                wire.delta_s = 0;
                const double source_width = capture.w * scale;
                const double source_height = capture.h * scale;
                const auto source = targets.source(source_width, source_height);
                const auto target = targets.target();
                require(source.uv[2] < 1.F && source.uv[3] < 1.F,
                    "fractional source fixture no longer leaves backing-only edge texels");
                evidence_scale = scale;
                s::Frame frame{};
                frame.tick = wire.tick;
                frame.seed = ACQUISITION_SEED;
                frame.event = event;
                frame.elapsed = static_cast<float>(wire.event_elapsed_s);
                frame.delta = static_cast<float>(FRAME_SECONDS);
                frame.duration = static_cast<float>(DURATION_SECONDS);
                frame.width = capture.w; frame.height = capture.h; frame.scale = scale;
                frame.geometry = {float(capture.x), float(capture.y), float(capture.w), float(capture.h)};
                frame.previous_geometry = frame.geometry;
                require(instance.project_window(wire, frame, error),
                    std::string(scenario) + " Project: " + error);
                const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
                require(staged && staged->tick == wire.tick, std::string(scenario) + " missing staged pose");
                compare_box(staged->pose.bounds, padded_native_bounds(native), scenario, wire.tick);
                hyprimate::SwarmMeshes<Vertex> meshes, native_meshes;
                const hyprimate::swarm_geometry::Box box{0, 0, source_width, source_height};
                hyprimate::swarm_geometry::fill(native, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                    atlas.core_share, box, box, {0, 0}, {source_width, source_height}, meshes);
                hyprimate::swarm_geometry::fill(native, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                    atlas.core_share, box, box, {0, 0}, {source.width, source.height}, native_meshes);
                {
                    CaptureUploads uploads;
                    require(instance.render_window(source, target, s::WindowDrawMode::Owner, wire.tick, error),
                        std::string(scenario) + " render: " + error);
                }
                compare_mesh_uploads(meshes, native, atlas, source_width, source_height, buffers, wire.tick);
                const auto *committed = instance.window_pose(s::WindowPoseSelection::Committed);
                require(committed && committed->tick == wire.tick, std::string(scenario) + " missing committed pose");
                if (sample) compare_raster_frame(native_raster, native_meshes, source, target, wire.tick, scenario,
                    moving);
            };
            for (unsigned step = 1; step <= 24; ++step) {
                ++tick;
                const Box previous = capture;
                if (moving) {
                    capture.x += 12.0;
                    capture.y += 12.0;
                    if (step == 12) {
                        capture.w = 320.5;
                        capture.h = 220.5;
                    }
                    if (step == 20 && variant == 1) scale = 1.0;
                    native.update_movement({.capture = capture, .body = capture, .screen = screen});
                    native.set_movement_params(native_params);
                }
                auto wire = moving ? move_observation(tick, capture, &previous, true, screen) :
                    observation(tick, step * FRAME_SECONDS, capture, screen);
                if (moving && (step == 12 || (step == 20 && variant == 1)))
                    wire.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
                wire.scale = scale;
                const bool active = native.advance(FRAME_SECONDS, moving);
                HyprimateWindowStepResultV1 result{};
                require(instance.observe_window(wire, values, result, error, moving ? 0 : all_edges) &&
                        active && result.status == HYPRIMATE_WINDOW_DRAW,
                    std::string(scenario) + " Observe prelude: " + error);
                if (moving) require(result.action == HYPRIMATE_WINDOW_ACTION_NONE,
                    "fractional Move unexpectedly drove the body");
                else compare_body_action(result, capture, step == 1, tick);
                project(wire, moving ? s::Event::Move : s::Event::Open,
                    moving || step == 10 || step == 12 || step == 20);
            }
            native.begin(Transition::Close, native_params, close_seed,
                {.capture = capture, .body = capture, .screen = screen}, closing_sides,
                DURATION_SECONDS * 1000.0);
            if (variant == 2) {
                require(scale == 1.25 && std::floor(capture.w * scale) != capture.w * scale &&
                        std::floor(capture.h * scale) != capture.h * scale,
                    "fixed-scale Close fixture must retain fractional device extents");
            }
            for (unsigned step = 0; step <= 48; ++step) {
                ++tick;
                auto wire = observation(tick, step * FRAME_SECONDS, capture, screen);
                wire.scale = scale;
                wire.event = HYPRIMATE_CLOSE;
                wire.previous_event = moving ? HYPRIMATE_MOVE : HYPRIMATE_OPEN;
                wire.event_seed = close_seed;
                wire.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
                if (step == 0) wire.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
                wire.delta_s = step == 0 ? 0 : FRAME_SECONDS;
                const bool active = native.advance(wire.delta_s);
                HyprimateWindowStepResultV1 result{};
                require(instance.observe_window(wire, values, result, error, close_edges) && active &&
                        result.status == HYPRIMATE_WINDOW_DRAW && result.action == HYPRIMATE_WINDOW_ACTION_NONE,
                    std::string(scenario) + " Observe Close: " + error);
                project(wire, s::Event::Close, step == 0 || step == 24 || step == 48);
            }
        }
    }

    // The same held translation, release and natural regrouping on the native model and the
    // package checks status, padded bounds, compact packet validity, and field draw coverage.
    void replay_move(s::Program &program, const s::Values &values, const SwarmParams &native_params,
        const NativeAtlas &atlas, NativeRaster &native_raster,
        const s::Source &source, const s::Target &target, double scale, bool catchup) {
        s::Instance instance;
        std::string error;
        require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
            "cannot initialize staged Swarm Move instance: " + error);
        if (catchup) instance.profile_wasm(true);
        constexpr Box screen{0.0, 0.0, 1280.0, 960.0};
        const unsigned held_ticks = catchup ? 4 : 40;
        constexpr unsigned MAX_TICKS = 1200;
        Box capture{300.0 / scale, 210.0 / scale,
            CANVAS_WIDTH / scale, CANVAS_HEIGHT / scale};
        Swarm native;
        std::array<GLuint, PROJECT_OUTPUT_NAMES.size()> upload_buffers{};
        unsigned projected_ticks = 0, completed_tick = 0;
        double max_bounds_error = 0;
        bool saw_move_raster = false;
        double elapsed = 0.0;
        std::uint64_t max_math_calls = 0;

        for (std::uint64_t tick = 1; tick <= MAX_TICKS; ++tick) {
            const auto math_before = instance.wasm_statistics().math_calls;
            const bool held = tick <= held_ticks;
            const double delta = catchup ? (tick % 2 ? 0.125 : 0.25) : FRAME_SECONDS;
            elapsed += delta;
            const Box previous = capture;
            if (held) {
                capture.x = (std::round(capture.x * scale) + (tick % 3 == 0 ? 15.0 : 30.0)) / scale;
                capture.y = (std::round(capture.y * scale) + (tick % 4 == 0 ? -15.0 : 15.0)) / scale;
            }
            auto wire = move_observation(tick, capture, held ? &previous : nullptr, held, screen);
            wire.delta_s = delta;
            wire.event_elapsed_s = elapsed;
            if (held) wire.sample_s = delta;
            wire.scale = scale;
            if (tick == 1) {
                native.begin_movement(native_params, ACQUISITION_SEED,
                    SwarmPlacement{.capture = previous, .body = previous, .screen = screen});
                require(native.moving() && native.active(), "native Swarm rejected the Move fixture");
            }
            if (held) {
                native.update_movement(SwarmPlacement{.capture = capture, .body = capture, .screen = screen});
            }
            native.set_movement_params(native_params);
            const bool native_active = native.advance(delta, held);

            HyprimateWindowStepResultV1 result{};
            if (!instance.observe_window(wire, values, result, error))
                fail("observe Move tick " + std::to_string(tick) + " math_calls=" +
                    std::to_string(instance.wasm_statistics().math_calls - math_before) + ": " + error);
            const auto record_math = [&] {
                max_math_calls = std::max(max_math_calls, instance.wasm_statistics().math_calls - math_before);
            };
            require(result.status == (native_active ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE),
                "Move Draw/Complete status differs at tick " + std::to_string(tick));
            require(result.action == HYPRIMATE_WINDOW_ACTION_NONE,
                "Move tick " + std::to_string(tick) + " unexpectedly drove or released the body");
            if (!native_active) {
                if (catchup) record_math();
                completed_tick = static_cast<unsigned>(tick);
                break;
            }

            wire.phase = HYPRIMATE_WINDOW_PROJECT;
            wire.delta_s = 0.0;
            s::Frame frame{};
            frame.tick = tick;
            frame.seed = ACQUISITION_SEED;
            frame.event = s::Event::Move;
            frame.elapsed = static_cast<float>(wire.event_elapsed_s);
            frame.delta = static_cast<float>(delta);
            frame.duration = static_cast<float>(DURATION_SECONDS);
            frame.width = static_cast<float>(capture.w);
            frame.height = static_cast<float>(capture.h);
            frame.scale = static_cast<float>(scale);
            frame.geometry = {static_cast<float>(capture.x), static_cast<float>(capture.y),
                static_cast<float>(capture.w), static_cast<float>(capture.h)};
            frame.previous_geometry = {static_cast<float>(previous.x), static_cast<float>(previous.y),
                static_cast<float>(previous.w), static_cast<float>(previous.h)};
            if (!instance.project_window(wire, frame, error))
                fail("project Move tick " + std::to_string(tick) + " math_calls=" +
                    std::to_string(instance.wasm_statistics().math_calls - math_before) + ": " + error);
            if (catchup) record_math();
            const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->tick == tick,
                "projected Swarm Move pose does not belong to tick " + std::to_string(tick));
            max_bounds_error = std::max(max_bounds_error,
                compare_box(staged->pose.bounds, padded_native_bounds(native), "padded native Move bounds", tick));

            hyprimate::SwarmMeshes<Vertex> meshes;
            const hyprimate::swarm_geometry::Box source_box{0.0, 0.0,
                static_cast<double>(CANVAS_WIDTH), static_cast<double>(CANVAS_HEIGHT)};
            hyprimate::swarm_geometry::fill(native, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                atlas.core_share, source_box, source_box, {0.0, 0.0},
                {static_cast<double>(CANVAS_WIDTH), static_cast<double>(CANVAS_HEIGHT)}, meshes);
            upload_probe::prefixes.clear();
            {
                CaptureUploads capture_uploads;
                require(instance.render_window(source, target, s::WindowDrawMode::Owner, tick, error),
                    "owner render Move tick " + std::to_string(tick) + ": " + error);
            }
            compare_mesh_uploads(meshes, native, atlas, CANVAS_WIDTH, CANVAS_HEIGHT, upload_buffers, tick);
            if ((!catchup && std::ranges::find(MOVE_RASTER_TICKS, tick) != MOVE_RASTER_TICKS.end()) ||
                (catchup && (tick == 3 || tick == 5))) {
                saw_move_raster |= compare_raster_frame(native_raster, meshes, source, target, tick, "translated Move");
            }
            ++projected_ticks;
        }
        require(completed_tick > held_ticks && projected_ticks + 1 == completed_tick,
            "native Swarm Move never regrouped, or the package did not complete with it");
        require(saw_move_raster, "Move samples did not exercise mixed sprite raster");
        require(glGetError() == GL_NO_ERROR, "GLES error after Swarm Move replay");
        std::printf("move_projected=%u move_complete_tick=%u held_ticks=%u catchup=%d max_math_calls=%llu move_max_bounds_error=%.9g\n",
            projected_ticks, completed_tick, held_ticks, catchup,
            static_cast<unsigned long long>(max_math_calls), max_bounds_error);
    }

    // Exercise a new Close and Close retained from each supported in-flight route.
    void replay_close(s::Program &program, std::size_t variation_index, const s::Values &values,
        const SwarmParams &native_params, const NativeAtlas &atlas, NativeRaster &native_raster,
        const s::Source &source, const s::Target &target, double scale) {
        constexpr Box screen{0.0, 0.0, 1280.0, 960.0};
        constexpr std::uint64_t close_seed = 0x27c8328a6cb31455ULL;
        constexpr std::uint32_t close_edges = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE |
            HYPRIMATE_WINDOW_EDGE_SIDES_TOP | HYPRIMATE_WINDOW_EDGE_SIDES_LEFT;
        constexpr std::uint32_t all_edges = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE |
            HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;
        EdgeSet native_close_edges;
        native_close_edges.add(Edge::Top);
        native_close_edges.add(Edge::Left);
        EdgeSet native_all_edges;
        for (auto edge : {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right}) native_all_edges.add(edge);
        auto close_values = values;
        close_values[variation_index].numbers[0] = 0.2F;
        auto close_params = native_params;
        close_params.variation = close_values[variation_index].numbers[0];
        ReplayTargets resized_targets(400, 270);
        ReplayTargets grown_targets(520, 356);

        {
            const Box goal{300.0 / scale, 210.0 / scale, CANVAS_WIDTH / scale, CANVAS_HEIGHT / scale};
            Box away = goal;
            away.x = 315.0 / scale;
            s::Instance instance;
            std::string error;
            require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                "cannot initialize entry-motion recovery fixture: " + error);
            auto wire = observation(1, FRAME_SECONDS, goal, screen);
            wire.scale = scale;
            wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
            put_box(wire.motion_from_body, goal);
            put_box(wire.motion_from_capture, goal);
            put_box(wire.motion_body, away);
            put_box(wire.motion_capture, away);
            wire.sample_s = FRAME_SECONDS;
            HyprimateWindowStepResultV1 result{};
            require(instance.observe_window(wire, values, result, error, all_edges) &&
                    result.status == HYPRIMATE_WINDOW_DRAW,
                "cannot establish entry-motion recovery fixture: " + error);
            wire.tick = 2;
            wire.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
            put_box(wire.motion_from_body, away);
            put_box(wire.motion_from_capture, away);
            put_box(wire.motion_body, goal);
            put_box(wire.motion_capture, goal);
            require(instance.observe_window(wire, values, result, error, all_edges) &&
                    result.status == HYPRIMATE_WINDOW_DRAW,
                "cannot restore entry-motion solver placement: " + error);
            wire = observation(3, 0, goal, screen);
            wire.scale = scale;
            wire.event = HYPRIMATE_CLOSE;
            wire.previous_event = HYPRIMATE_OPEN;
            wire.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_EVENT_ENTRY |
                HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            wire.delta_s = 0;
            require(instance.observe_window(wire, close_values, result, error, close_edges) &&
                    result.status == HYPRIMATE_WINDOW_DRAW,
                "restored entry-motion placement did not retain Close: " + error);
        }

        if (scale == 1.25) {
            const Box aligned{300.0, 208.0, CANVAS_WIDTH / scale, CANVAS_HEIGHT / scale};
            for (unsigned event : {HYPRIMATE_OPEN, HYPRIMATE_MOVE, HYPRIMATE_CLOSE}) {
                for (unsigned component = 2; component != 4; ++component) {
                    s::Instance instance;
                    std::string error;
                    require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                        "cannot initialize scaled geometry denial fixture: " + error);
                    auto wire = event == HYPRIMATE_MOVE
                        ? move_observation(1, aligned, &aligned, true, screen)
                        : observation(1, 0, aligned, screen);
                    wire.scale = scale;
                    wire.event = event;
                    if (event == HYPRIMATE_CLOSE)
                        wire.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING;
                    double *capture = event == HYPRIMATE_OPEN ? wire.rest_capture : wire.capture;
                    capture[component] += 0.4;
                    HyprimateWindowStepResultV1 result{};
                    const bool accepted = instance.observe_window(wire, values, result, error,
                        event == HYPRIMATE_MOVE ? 0 : all_edges);
                    require(expanded_control ? !accepted : accepted && result.status == HYPRIMATE_WINDOW_DRAW,
                        "fractional scaled capture was rejected for event " + std::to_string(event) +
                            " component " + std::to_string(component) + ": " + error);
                }
                for (unsigned component = 0; component != 2; ++component) {
                    s::Instance instance;
                    std::string error;
                    require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                        "cannot initialize nonfinite geometry denial fixture: " + error);
                    auto wire = event == HYPRIMATE_MOVE
                        ? move_observation(1, aligned, &aligned, true, screen)
                        : observation(1, 0, aligned, screen);
                    wire.scale = scale;
                    wire.event = event;
                    if (event == HYPRIMATE_CLOSE)
                        wire.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING;
                    double *capture = event == HYPRIMATE_OPEN ? wire.rest_capture : wire.capture;
                    capture[component] = std::numeric_limits<double>::quiet_NaN();
                    HyprimateWindowStepResultV1 result{};
                    require(!instance.observe_window(wire, values, result, error,
                                event == HYPRIMATE_MOVE ? 0 : all_edges),
                        "nonfinite scaled capture origin was accepted");
                }
            }
            for (bool retained : {false, true}) {
                s::Instance instance;
                std::string error;
                require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                    "cannot initialize mixed-scale denial fixture: " + error);
                auto wire = observation(1, FRAME_SECONDS, aligned, screen);
                wire.scale = scale;
                HyprimateWindowStepResultV1 result{};
                require(instance.observe_window(wire, values, result, error, all_edges) &&
                        result.status == HYPRIMATE_WINDOW_DRAW,
                    "cannot establish mixed-scale Open fixture: " + error);
                wire.tick = 2;
                wire.scale = 1.0;
                wire.flags = HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
                if (retained) {
                    wire.event = HYPRIMATE_CLOSE;
                    wire.previous_event = HYPRIMATE_OPEN;
                    wire.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
                }
                const bool accepted = instance.observe_window(wire, values, result, error, all_edges);
                require(expanded_control ? !accepted : accepted && result.status == HYPRIMATE_WINDOW_DRAW,
                    "active scale transition was rejected: " + error);
            }
            if (!expanded_control) {
                s::Instance instance;
                std::string error;
                require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                    "cannot initialize active scale continuity fixture: " + error);
                Swarm native;
                native.begin(Transition::Open, native_params, EVENT_SEED,
                    {.capture = aligned, .body = aligned, .screen = screen}, native_all_edges,
                    DURATION_SECONDS * 1000.0);
                for (std::uint64_t tick = 1; tick <= 40; ++tick) {
                    auto wire = observation(tick, tick * FRAME_SECONDS, aligned, screen);
                    wire.scale = tick <= 20 ? 1.25 : 1.0;
                    const bool active = native.advance(FRAME_SECONDS);
                    HyprimateWindowStepResultV1 result{};
                    require(instance.observe_window(wire, values, result, error, all_edges) && active &&
                        result.status == HYPRIMATE_WINDOW_DRAW,
                        "active scale continuity Observe: " + error);
                    wire.phase = HYPRIMATE_WINDOW_PROJECT;
                    wire.delta_s = 0;
                    s::Frame frame{};
                    frame.tick = tick;
                    frame.seed = ACQUISITION_SEED;
                    frame.event = s::Event::Open;
                    frame.elapsed = static_cast<float>(wire.event_elapsed_s);
                    frame.delta = static_cast<float>(FRAME_SECONDS);
                    frame.duration = static_cast<float>(DURATION_SECONDS);
                    frame.width = static_cast<float>(aligned.w);
                    frame.height = static_cast<float>(aligned.h);
                    frame.scale = static_cast<float>(wire.scale);
                    require(instance.project_window(wire, frame, error),
                        "active scale continuity Project: " + error);
                    const auto *pose = instance.window_pose(s::WindowPoseSelection::Staged);
                    require(pose && pose->tick == tick, "scale transition lost staged pose");
                    if (tick >= 9) compare_box(pose->pose.bounds, padded_native_bounds(native),
                        "scale transition retained model", tick);
                }
            }
            if (!expanded_control) {
                s::Instance instance;
                std::string error;
                require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                    "cannot initialize live Move tuning fixture: " + error);
                auto bank = values;
                auto params = native_params;
                const auto speed = parameter_index(program.package(), "speed");
                const auto count = parameter_index(program.package(), "count");
                Box capture = aligned;
                Swarm native;
                native.begin_movement(params, ACQUISITION_SEED,
                    {.capture = capture, .body = capture, .screen = screen});
                for (std::uint64_t tick = 1; tick <= 40; ++tick) {
                    const Box previous = capture;
                    capture.x += 8;
                    auto wire = move_observation(tick, capture, &previous, true, screen);
                    wire.scale = 1.25;
                    if (tick == 10) {
                        bank[speed].numbers[0] = 3500.0F;
                        bank[count].integer = 1;
                        params.speed = 3500.0;
                        params.count = 1;
                    }
                    native.update_movement({.capture = capture, .body = capture, .screen = screen});
                    native.set_movement_params(params);
                    const bool active = native.advance(FRAME_SECONDS, true);
                    HyprimateWindowStepResultV1 result{};
                    require(instance.observe_window(wire, bank, result, error) && active &&
                        result.status == HYPRIMATE_WINDOW_DRAW, "live Move tuning Observe: " + error);
                    wire.phase = HYPRIMATE_WINDOW_PROJECT;
                    wire.delta_s = 0;
                    s::Frame frame{};
                    frame.tick = tick;
                    frame.seed = ACQUISITION_SEED;
                    frame.event = s::Event::Move;
                    frame.elapsed = static_cast<float>(wire.event_elapsed_s);
                    frame.delta = static_cast<float>(FRAME_SECONDS);
                    frame.duration = static_cast<float>(DURATION_SECONDS);
                    frame.width = static_cast<float>(capture.w);
                    frame.height = static_cast<float>(capture.h);
                    frame.scale = 1.25F;
                    require(instance.project_window(wire, frame, error), "live Move tuning Project: " + error);
                    const auto *pose = instance.window_pose(s::WindowPoseSelection::Staged);
                    require(pose && pose->tick == tick, "live Move tuning lost staged pose");
                    compare_box(pose->pose.bounds, padded_native_bounds(native), "live Move tuning", tick);
                }
            }
            if (!expanded_control) {
                for (const auto event : {HYPRIMATE_OPEN, HYPRIMATE_CLOSE}) {
                    for (const double duration : {-0.001, 0.0}) {
                        s::Instance instance;
                        std::string error;
                        require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                            "cannot initialize natural duration fixture: " + error);
                        auto wire = observation(1, FRAME_SECONDS, aligned, screen);
                        wire.scale = 1.25;
                        wire.event = event;
                        wire.requested_duration_s = duration;
                        if (event == HYPRIMATE_CLOSE)
                            wire.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING;
                        HyprimateWindowStepResultV1 result{};
                        const bool accepted = instance.observe_window(wire, values, result, error, all_edges);
                        require(duration == 0.0 ? !accepted : accepted && result.status == HYPRIMATE_WINDOW_DRAW,
                            "incorrect natural/disabled duration admission: " + error);
                    }
                }
            }
        }
        struct CloseFixture { std::uint32_t previous; unsigned prelude; bool grown; };
        constexpr std::array cases{
            CloseFixture{HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT, 0, false},
            CloseFixture{HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT, 0, true},
            CloseFixture{HYPRIMATE_OPEN, 48, false},
            CloseFixture{HYPRIMATE_OPEN, 56, false},
            CloseFixture{HYPRIMATE_MOVE, 20, false},
            CloseFixture{HYPRIMATE_OPEN, 64, false}};
        for (const auto &[previous, prelude, grown] : cases) {
            if (grown && scale != 1.0) continue;
            if (scale == 1.0 && previous == HYPRIMATE_OPEN && prelude == 56) continue;
            const char *scenario = previous == HYPRIMATE_OPEN ? "Open-to-Close" :
                previous == HYPRIMATE_MOVE ? "Move-to-Close" : grown ? "resized fresh Close" : "fresh Close";
            s::Instance instance;
            std::string error;
            const bool starts_small = previous == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT && !grown;
            require(instance.initialize(program, grown ? 520 : starts_small ? 400 : CANVAS_WIDTH,
                        grown ? 356 : starts_small ? 270 : CANVAS_HEIGHT, error),
                std::string("cannot initialize ") + scenario + ": " + error);
            Swarm native;
            Swarm rebuilt_control;
            bool distinguished_rebuild = false;
            Box capture{300.0 / scale, 210.0 / scale,
                CANVAS_WIDTH / scale, CANVAS_HEIGHT / scale};
            // Preserve the original long scaled fixture's seeded trajectory.
            if (scale == 1.25 && previous == HYPRIMATE_OPEN && prelude == 64) {
                capture.x = 300.8;
                capture.y = 208.8;
            }
            if (starts_small) {
                capture.w = 400.0 / scale;
                capture.h = 270.0 / scale;
            }
            if (grown) {
                capture.w = 520.0 / scale;
                capture.h = 356.0 / scale;
            }
            std::array<GLuint, PROJECT_OUTPUT_NAMES.size()> buffers{};
            std::uint64_t tick = 0;
            bool saw_close_sprite = false;

            enum class RasterSample { None, Mixed, LateClose };
            const auto project = [&](HyprimateWindowObservationV1 wire, s::Event event,
                                     RasterSample material) {
                const double physical_width = capture.w * scale;
                const auto current_source = physical_width > 480 ? grown_targets.source() :
                    physical_width < 420 ? resized_targets.source() : source;
                const auto current_target = physical_width > 480 ? grown_targets.target() :
                    physical_width < 420 ? resized_targets.target() : target;
                wire.phase = HYPRIMATE_WINDOW_PROJECT;
                wire.delta_s = 0;
                s::Frame frame{};
                frame.tick = wire.tick;
                frame.seed = ACQUISITION_SEED;
                frame.event = event;
                frame.elapsed = static_cast<float>(wire.event_elapsed_s);
                frame.delta = static_cast<float>(FRAME_SECONDS);
                frame.duration = static_cast<float>(DURATION_SECONDS);
                frame.width = static_cast<float>(capture.w);
                frame.height = static_cast<float>(capture.h);
                frame.scale = static_cast<float>(scale);
                frame.geometry = {static_cast<float>(capture.x), static_cast<float>(capture.y),
                    static_cast<float>(capture.w), static_cast<float>(capture.h)};
                frame.previous_geometry = frame.geometry;
                require(instance.project_window(wire, frame, error),
                    std::string(scenario) + " project tick " + std::to_string(wire.tick) + ": " + error);
                const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
                require(staged && staged->tick == wire.tick && staged->pose.flags == 0 &&
                        staged->pose.progress == 0 &&
                        std::ranges::all_of(staged->pose.clip, [](double v) { return v == 0; }),
                    std::string(scenario) + " staged receipt is not exact");
                compare_box(staged->pose.bounds, padded_native_bounds(native), "Close replay bounds", wire.tick);
                const auto staged_bounds = std::to_array(staged->pose.bounds);
                hyprimate::SwarmMeshes<Vertex> meshes;
                const hyprimate::swarm_geometry::Box source_box{0, 0,
                    static_cast<double>(current_source.width), static_cast<double>(current_source.height)};
                hyprimate::swarm_geometry::fill(native, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                    atlas.core_share, source_box, source_box, {0, 0},
                    {static_cast<double>(current_source.width), static_cast<double>(current_source.height)}, meshes);
                if (prelude == 48 && event == s::Event::Close && !distinguished_rebuild) {
                    hyprimate::SwarmMeshes<Vertex> rebuilt;
                    hyprimate::swarm_geometry::fill(rebuilt_control, atlas.frames, -0.5 * std::numbers::pi, 1.0,
                        atlas.core_share, source_box, source_box, {0, 0},
                        {static_cast<double>(current_source.width), static_cast<double>(current_source.height)}, rebuilt);
                    const auto differs = [](const auto &a, const auto &b) {
                        if (a.size() != b.size()) return true;
                        for (std::size_t i = 0; i < a.size() * sizeof(a[0]); i += sizeof(float)) {
                            float x, y;
                            std::memcpy(&x, reinterpret_cast<const std::byte *>(a.data()) + i, sizeof x);
                            std::memcpy(&y, reinterpret_cast<const std::byte *>(b.data()) + i, sizeof y);
                            if (std::abs(x - y) > PREFIX_TOLERANCE) return true;
                        }
                        return false;
                    };
                    distinguished_rebuild = differs(meshes.mask, rebuilt.mask) ||
                        differs(meshes.walking_cut, rebuilt.walking_cut) ||
                        differs(meshes.creatures, rebuilt.creatures) ||
                        differs(meshes.content, rebuilt.content) ||
                        differs(meshes.pieces, rebuilt.pieces) || differs(meshes.bodies, rebuilt.bodies);
                }
                upload_probe::prefixes.clear();
                {
                    CaptureUploads uploads;
                    require(instance.render_window(current_source, current_target, s::WindowDrawMode::Owner, wire.tick, error),
                        std::string(scenario) + " owner render: " + error);
                }
                compare_mesh_uploads(meshes, native, atlas, current_source.width, current_source.height, buffers, wire.tick);
                if (material != RasterSample::None) {
                    const bool mixed_sprite = compare_raster_frame(
                        native_raster, meshes, current_source, current_target, wire.tick, scenario);
                    if (event == s::Event::Close && material == RasterSample::Mixed)
                        saw_close_sprite |= mixed_sprite;
                }
                const auto *committed = instance.window_pose(s::WindowPoseSelection::Committed);
                require(committed && committed->tick == wire.tick && committed->pose.flags == 0 &&
                        committed->pose.progress == 0 &&
                        std::ranges::all_of(committed->pose.clip, [](double v) { return v == 0; }),
                    std::string(scenario) + " owner did not commit the exact receipt");
                require(std::ranges::equal(committed->pose.bounds, staged_bounds),
                    std::string(scenario) + " owner committed different bounds from the staged receipt");
                const auto bytes = instance.statistics().upload_bytes;
                upload_probe::prefixes.clear();
                {
                    CaptureUploads uploads;
                    require(instance.render_window(current_source, current_target, s::WindowDrawMode::Owner, wire.tick, error) &&
                            instance.render_window(current_source, current_target, s::WindowDrawMode::Replay, wire.tick, error),
                        std::string(scenario) + " repeated receipt render: " + error);
                }
                require(upload_probe::prefixes.empty() && instance.statistics().upload_bytes == bytes,
                    std::string(scenario) + " repeated receipt uploaded again");
            };

            // Cover both Open interruption phases, including the long scaled case.
            if (previous == HYPRIMATE_OPEN) {
                native.begin(Transition::Open, native_params, EVENT_SEED,
                    {.capture = capture, .body = capture, .screen = screen}, native_all_edges,
                    DURATION_SECONDS * 1000.0);
            }
            for (unsigned step = 1; step <= prelude; ++step) {
                ++tick;
                HyprimateWindowObservationV1 wire{};
                if (previous == HYPRIMATE_MOVE) {
                    const auto from = capture;
                    if (step != 15) {
                        capture.x = (std::round(capture.x * scale) + 15.0) / scale;
                        capture.y = (std::round(capture.y * scale) + 15.0) / scale;
                    }
                    if (step == 10 || step == 15) {
                        capture.w = (step == 10 ? 520.0 : 400.0) / scale;
                        capture.h = (step == 10 ? 356.0 : 270.0) / scale;
                    }
                    wire = move_observation(tick, capture, &from, true, screen);
                    if (step == 10 || step == 15)
                        wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_RESIZED |
                            (step == 10 ? HYPRIMATE_WINDOW_TRANSLATED : 0);
                    if (step == 1) native.begin_movement(native_params, ACQUISITION_SEED,
                        {.capture = from, .body = from, .screen = screen});
                    native.update_movement({.capture = capture, .body = capture, .screen = screen});
                    native.set_movement_params(native_params);
                } else {
                    const Box before_motion = capture;
                    if (prelude == 48 && (step == 6 || step == 10)) {
                        capture.x = (std::round(capture.x * scale) + 15.0) / scale;
                        capture.y = (std::round(capture.y * scale) + 15.0) / scale;
                        if (step == 10) {
                            capture.w = 520.0 / scale;
                            capture.h = 356.0 / scale;
                        }
                    }
                    wire = observation(tick, step * FRAME_SECONDS, capture, screen);
                    if (step <= 2) {
                        // Host motion can end at the driven goal on entry or after DRIVE.
                        // Native applies these samples, but their target placement is unchanged.
                        Box before = capture;
                        before.x = (std::round(capture.x * scale) - (step == 1 ? 30 : 15)) / scale;
                        const Box after = capture;
                        wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
                        put_box(wire.motion_from_body, before);
                        put_box(wire.motion_from_capture, before);
                        put_box(wire.motion_body, after);
                        put_box(wire.motion_capture, after);
                        wire.sample_s = FRAME_SECONDS;
                    }
                    if (prelude == 48 && (step == 6 || step == 10)) {
                        wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED |
                            (step == 10 ? HYPRIMATE_WINDOW_RESIZED : 0);
                        put_box(wire.motion_from_body, before_motion);
                        put_box(wire.motion_from_capture, before_motion);
                        put_box(wire.motion_body, capture);
                        put_box(wire.motion_capture, capture);
                        wire.sample_s = FRAME_SECONDS;
                    }
                    if (step == 2 || step == 3) {
                        // The host can recompute rest after DRIVE without a solver move.
                        wire.rest_capture[0] += 8 / scale;
                    }
                    if (wire.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)
                        native.update_movement({.capture = capture, .body = capture, .screen = screen});
                }
                wire.scale = scale;
                require(native.advance(FRAME_SECONDS, previous == HYPRIMATE_MOVE),
                    std::string(scenario) + " prelude completed before interruption");
                HyprimateWindowStepResultV1 result{};
                require(instance.observe_window(wire, values, result, error,
                            previous == HYPRIMATE_OPEN ? all_edges : 0) &&
                        result.status == HYPRIMATE_WINDOW_DRAW,
                    std::string(scenario) + " prelude observe: " + error);
                if (previous == HYPRIMATE_OPEN) {
                    compare_body_action(result, capture, step == 1, tick);
                    // The host applies DRIVE and rereads the actual placement before project.
                    put_box(wire.body, capture);
                    put_box(wire.capture, capture);
                    if (step == 1) wire.rest_capture[0] += 8 / scale;
                }
                const auto sample = prelude == 48 && step == 10 ? RasterSample::LateClose :
                    previous == HYPRIMATE_MOVE && (step == 10 || step == 15) ? RasterSample::Mixed :
                    RasterSample::None;
                project(wire, previous == HYPRIMATE_OPEN ? s::Event::Open : s::Event::Move, sample);
            }

            native.begin(Transition::Close, close_params, close_seed,
                {.capture = capture, .body = capture, .screen = screen}, native_close_edges,
                DURATION_SECONDS * 1000.0);
            require(native.active(), std::string(scenario) + " native Close rejected");
            if (prelude == 48)
                rebuilt_control.begin(Transition::Close, close_params, close_seed,
                    {.capture = capture, .body = capture, .screen = screen}, native_close_edges,
                    DURATION_SECONDS * 1000.0);
            for (unsigned step = 0; step <= PUBLISHED_TICKS; ++step) {
                ++tick;
                auto wire = observation(tick, step * FRAME_SECONDS, capture, screen);
                wire.scale = scale;
                wire.event = HYPRIMATE_CLOSE;
                wire.previous_event = previous;
                wire.event_seed = close_seed;
                wire.flags = HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
                if (step == 0) {
                    wire.flags |= HYPRIMATE_WINDOW_EVENT_ENTRY;
                    if (prelude) wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
                }
                wire.delta_s = step == 0 ? 0 : FRAME_SECONDS;
                const bool active = native.advance(wire.delta_s);
                if (prelude == 48) rebuilt_control.advance(wire.delta_s);
                HyprimateWindowStepResultV1 result{};
                require(instance.observe_window(wire, close_values, result, error, close_edges),
                    std::string(scenario) + " observe: " + error);
                require(result.status == (active ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE) &&
                        result.action == HYPRIMATE_WINDOW_ACTION_NONE &&
                        std::ranges::all_of(result.body, [](double v) { return v == 0; }),
                    std::string(scenario) + " status or body receipt differs");
                if (step == 0 && prelude)
                    require(!instance.window_pose(s::WindowPoseSelection::Committed),
                        std::string(scenario) + " retained the old event's receipt");
                if (!active) {
                    require(step == PUBLISHED_TICKS && native.closed() &&
                            !instance.window_pose(s::WindowPoseSelection::Committed) &&
                            !instance.window_pose(s::WindowPoseSelection::Staged),
                        std::string(scenario) + " terminal Close or receipt is not exact");
                    break;
                }
                require(step < PUBLISHED_TICKS, std::string(scenario) + " missed terminal Close");
                const auto sample = step == 0 && prelude == 48 ? RasterSample::LateClose :
                    step == 0 || step == 24 || step == 48 ? RasterSample::Mixed :
                    step == 80 ? RasterSample::LateClose : RasterSample::None;
                project(wire, s::Event::Close, sample);
            }
            require(saw_close_sprite, std::string(scenario) + " material samples contained no sprite art");
            if (prelude == 48)
                require(distinguished_rebuild, "retained Open motion was indistinguishable from rebuilding Close");
        }
        // Each rejected observation gets its own instance because a guest error faults it.
        if (scale != 1.0) return;
        constexpr std::array rejection_cases{
            std::pair{3, -18}, std::pair{4, -12},
            std::pair{5, -12}, std::pair{6, -17}, std::pair{7, -10}, std::pair{8, -11},
            std::pair{9, -13}, std::pair{10, -14}, std::pair{11, -12}, std::pair{12, -12},
            std::pair{13, -12}, std::pair{14, -12}, std::pair{15, -12}};
        for (const auto &[invalid, status] : rejection_cases) {
            s::Instance instance;
            std::string error;
            require(instance.initialize(program, CANVAS_WIDTH, CANVAS_HEIGHT, error),
                "cannot initialize Close denial fixture: " + error);
            constexpr Box goal{300.0, 210.0, static_cast<double>(CANVAS_WIDTH), static_cast<double>(CANVAS_HEIGHT)};
            auto wire = observation(1, 0, goal, screen);
            wire.event = HYPRIMATE_CLOSE;
            wire.flags = HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING;
            wire.delta_s = 0;
            auto sides = close_edges;
            if (invalid == 3) sides = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE;
            if (invalid == 6) sides = 0;
            if (invalid == 7) wire.flags = HYPRIMATE_WINDOW_DYING;
            if (invalid == 8) wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            if (invalid == 4 || invalid == 9 || invalid == 10 || (invalid >= 12 && invalid <= 14)) {
                auto opening = observation(1, FRAME_SECONDS, goal, screen);
                if (invalid == 14) wire.capture[1] = std::nextafter(goal.y, goal.y + 1);
                HyprimateWindowStepResultV1 opening_result{};
                require(instance.observe_window(opening, values, opening_result, error, all_edges) &&
                        opening_result.status == HYPRIMATE_WINDOW_DRAW,
                    "cannot establish retained Open denial fixture: " + error);
                wire.tick = 2;
                wire.previous_event = HYPRIMATE_OPEN;
                wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
                if (invalid == 4) wire.capture[2] += 2;
                if (invalid == 9) wire.body[0] += 2;
                if (invalid == 10) wire.screen[0] += 2;
                if (invalid == 12) wire.capture[3] = std::nextafter(goal.h, goal.h + 1);
                if (invalid == 13) wire.capture[0] = std::nextafter(goal.x, goal.x + 1);
            }
            if (invalid == 5 || invalid == 11) {
                auto opening = observation(1, FRAME_SECONDS, goal, screen);
                HyprimateWindowStepResultV1 opening_result{};
                require(instance.observe_window(opening, values, opening_result, error, all_edges) &&
                        opening_result.status == HYPRIMATE_WINDOW_DRAW,
                    "cannot establish moving Open denial fixture: " + error);
                auto moved = observation(2, 2 * FRAME_SECONDS, goal, screen);
                Box away = goal;
                away.x += 10;
                moved.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE |
                    (invalid == 5 ? HYPRIMATE_WINDOW_TRANSLATED : HYPRIMATE_WINDOW_RESIZED);
                put_box(moved.motion_from_body, goal);
                put_box(moved.motion_from_capture, goal);
                put_box(moved.motion_body, away);
                put_box(moved.motion_capture, away);
                moved.sample_s = FRAME_SECONDS;
                require(instance.observe_window(moved, values, opening_result, error, all_edges) &&
                        opening_result.status == HYPRIMATE_WINDOW_DRAW,
                    "cannot observe moving Open denial fixture: " + error);
                wire.tick = 3;
                wire.previous_event = HYPRIMATE_OPEN;
                wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            }
            if (invalid == 15) {
                auto opening = observation(1, FRAME_SECONDS, goal, screen);
                Box away = goal;
                away.x += 10;
                opening.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
                put_box(opening.motion_from_body, goal);
                put_box(opening.motion_from_capture, goal);
                put_box(opening.motion_body, away);
                put_box(opening.motion_capture, away);
                opening.sample_s = FRAME_SECONDS;
                HyprimateWindowStepResultV1 opening_result{};
                require(instance.observe_window(opening, values, opening_result, error, all_edges) &&
                        opening_result.status == HYPRIMATE_WINDOW_DRAW,
                    "cannot establish entry-motion Open denial fixture: " + error);
                wire.tick = 2;
                wire.previous_event = HYPRIMATE_OPEN;
                wire.flags |= HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY;
            }
            HyprimateWindowStepResultV1 result{};
            require(!instance.observe_window(wire, close_values, result, error, sides),
                "incompatible Close fixture was accepted: " + std::to_string(invalid));
            require(error.find("status " + std::to_string(status)) != std::string::npos,
                "incorrect Close rejection status for fixture " + std::to_string(invalid) + ": " + error);
        }
    }

}  // namespace

int main(int argc, char **argv) try {
    bool require_es30 = false;
    std::string_view required_renderer;
    std::string_view required_pci;
    std::string native_sprite{"spider"};
    bool sprite_specified = false;
    for (int i = 3; i < argc; ++i) {
        const std::string_view option{argv[i]};
        if (option == "--require-es30" && !require_es30) require_es30 = true;
        else if (option == "--expanded-control" && !expanded_control) expanded_control = true;
        else if (option == "--population-open-control" && !population_open_control) population_open_control = true;
        else if (option == "--require-renderer" && required_renderer.empty() && i + 1 < argc) {
            required_renderer = argv[++i];
            if (required_renderer.empty()) {
                std::fprintf(stderr, "--require-renderer requires a nonempty name\n");
                return 2;
            }
        }
        else if (option == "--require-pci" && required_pci.empty() && i + 1 < argc) {
            required_pci = argv[++i];
            if (required_pci.empty()) {
                std::fprintf(stderr, "--require-pci requires a nonempty address\n");
                return 2;
            }
        }
        else if (option == "--sprite" && !sprite_specified && i + 1 < argc) {
            native_sprite = argv[++i];
            if (native_sprite.empty()) {
                std::fprintf(stderr, "--sprite requires a nonempty preset name or PNG path\n");
                return 2;
            }
            sprite_specified = true;
        }
        else if ((option == "--prefix-record" || option == "--prefix-compare") && i + 1 < argc) {
            if (!prefix_record_path.empty() || !prefix_compare_path.empty()) {
                std::fprintf(stderr, "prefix record and compare options are mutually exclusive and may appear once\n");
                return 2;
            }
            const auto path = std::filesystem::path(argv[++i]);
            if (option == "--prefix-record") prefix_record_path = path;
            else prefix_compare_path = path;
        }
        else if (option == "--output" && evidence_directory.empty() && i + 1 < argc) {
            evidence_directory = argv[++i];
            std::filesystem::create_directories(evidence_directory);
        }
        else {
            std::fprintf(stderr, "unknown or repeated option: %s\n", argv[i]);
            return 2;
        }
    }
    if (expanded_control && (!prefix_record_path.empty() || !prefix_compare_path.empty())) {
        std::fprintf(stderr, "--expanded-control cannot record or compare compact prefix tapes\n");
        return 2;
    }
    if (!prefix_record_path.empty()) {
        prefix_record.open(prefix_record_path, std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(prefix_record), "cannot create prefix record " + prefix_record_path.string());
        write_u64(prefix_record, 0x3754454b43415053ULL);
    }
    if (!prefix_compare_path.empty()) {
        prefix_compare.open(prefix_compare_path, std::ios::binary);
        require(static_cast<bool>(prefix_compare), "cannot open prefix comparison " + prefix_compare_path.string());
        require(read_u64(prefix_compare, "layout version") == 0x3754454b43415053ULL,
            "prefix comparison uses an incompatible packet layout");
    }
    if (argc < 3) {
        std::fprintf(stderr,
            "usage: %s <staged-effect.json> <atlas-frame-metadata.json> [--sprite PRESET_OR_PNG] [--require-es30] [--require-renderer NAME] [--require-pci PCI] [--expanded-control] [--population-open-control] [--output DIR] [--prefix-record PATH | --prefix-compare PATH]\n",
            argv[0]);
        return 2;
    }
    try {
        run_replay(argv[1], argv[2], require_es30, required_renderer, required_pci, native_sprite);
        finish_prefix_comparison();
        save_prefix_record();
    } catch (const std::runtime_error &error) {
        if (std::string_view(error.what()).starts_with("SKIP:")) {
            std::fprintf(stderr, "%s\n", error.what());
            return 77;
        }
        throw;
    }
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr, "Swarm package replay: %s\n", error.what());
    return 1;
}
