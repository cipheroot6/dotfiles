// Standalone numerical witness for the staged paper worker module.
// CMake integration: link `shader-wasm` and `hyprimate-core` (native
// PaperInteraction oracle), with `src` and `examples/shaders` include paths;
// pass staged `simulation.wasm` as the test executable's sole argument.
// This compares the fixed-sized mapping mesh and material block, not rendered
// lighting or nested compositor frames.
#include "wasm/WasmRuntime.hpp"
#include "window/paper/PaperBounds.hpp"
#include "window/paper/PaperInteraction.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "window/paper/PaperRenderMesh.hpp"
#include "window/paper/PaperRenderMeshMath.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <span>
#include <vector>

namespace {
using namespace hyprimate;
using namespace hyprimate::wasm;

constexpr std::size_t Side = 25;
constexpr std::size_t PointCount = Side * Side;
constexpr std::size_t FaceCount = 24 * 24 * 2;
constexpr std::size_t VertexBytes = PointCount * 6 * sizeof(float);
constexpr std::size_t MaterialBytes = 24 * sizeof(float);
constexpr double AdvanceSeconds = 1.0 / 60.0;
constexpr double PositionTolerance = 2.0e-5;
constexpr double MaterialTolerance = 2.0e-6;
constexpr double BoundsTolerance = 2.0e-4;
constexpr std::array OutputSpecs{
    WorkerOutputSpec{.bytes = VertexBytes}, WorkerOutputSpec{.bytes = MaterialBytes}};
constexpr std::array<std::string_view, 1> Exports{"simulate"};
int failures = 0;
void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::vector<std::byte> read_module(const char *path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::vector<char> chars((std::istreambuf_iterator<char>(file)), {});
    std::vector<std::byte> bytes(chars.size());
    if (!chars.empty()) std::memcpy(bytes.data(), chars.data(), chars.size());
    return bytes;
}

Box box(const double (&values)[4]) { return {values[0], values[1], values[2], values[3]}; }
void set_box(double (&values)[4], Box value) {
    values[0] = value.x; values[1] = value.y; values[2] = value.w; values[3] = value.h;
}

struct TraceSample {
    std::uint64_t serial;
    Box from_body;
    Box body;
    bool has_motion;
};

// Canonicalized trace.json input; the measured sample interval is kept
// independent of the fixed integration quantum, just as the package ABI does.
HyprimateWindowWorkerJobV1 make_job(const TraceSample &sample, Box capture, bool begin) {
    HyprimateWindowWorkerJobV1 job{};
    job.op = begin ? HYPRIMATE_WINDOW_WORKER_BEGIN : HYPRIMATE_WINDOW_WORKER_ADVANCE;
    job.serial = sample.serial;
    job.advance_s = begin ? 0.0 : AdvanceSeconds;
    auto &observation = job.observation;
    observation.tick = sample.serial;
    observation.acquisition_seed = 37;
    observation.event_seed = 41;
    observation.event = HYPRIMATE_MOVE;
    observation.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    observation.phase = HYPRIMATE_WINDOW_PROJECT;
    observation.scale = 1.0;
    set_box(observation.body, sample.body);
    set_box(observation.capture, capture);
    set_box(observation.goal_body, sample.body);
    set_box(observation.rest_capture, capture);
    set_box(observation.screen, {0, 0, 1920, 1080});
    set_box(observation.work_area, {0, 0, 1920, 1080});
    if (sample.has_motion) {
        observation.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
        observation.sample_s = AdvanceSeconds;
        set_box(observation.motion_from_body, sample.from_body);
        set_box(observation.motion_from_capture, capture);
        set_box(observation.motion_body, sample.body);
        set_box(observation.motion_capture, capture);
    }
    return job;
}

animation::Step native_step(const HyprimateWindowObservationV1 &observation, double elapsed) {
    animation::Step step{};
    step.elapsed = elapsed;
    step.stalled = (observation.flags & HYPRIMATE_WINDOW_STALLED) != 0;
    step.body = box(observation.body);
    step.capture = box(observation.capture);
    if (observation.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
        animation::Motion motion{};
        motion.from_body = box(observation.motion_from_body);
        motion.from_capture = box(observation.motion_from_capture);
        motion.body = box(observation.motion_body);
        motion.capture = box(observation.motion_capture);
        motion.translated = (observation.motion_flags & HYPRIMATE_WINDOW_TRANSLATED) != 0;
        motion.resized = (observation.motion_flags & HYPRIMATE_WINDOW_RESIZED) != 0;
        motion.capture_changed = (observation.motion_flags & HYPRIMATE_WINDOW_CAPTURE_CHANGED) != 0;
        motion.sample_seconds = observation.sample_s;
        step.motion = motion;
    }
    return step;
}

struct Projection {
    std::array<float, PointCount * 6> vertices{};
    std::array<float, 24> material{};
    Box bounds{};
};
Projection project_native(const PaperSurface &surface, Box capture) {
    Projection projection{};
    CPaperRenderMesh mesh;
    if (!mesh.build(surface)) {
        require(false, "native paper render mesh builds for the material witness");
        return projection;
    }
    std::array<bool, PointCount> seen{};
    const auto native_vertices = mesh.vertices();
    for (std::size_t face = 0; face < surface.faces.size(); ++face)
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto index = surface.faces[face].vertex[corner];
            const auto &vertex = native_vertices[face * 3 + corner];
            if (!seen[index]) {
                projection.vertices[index * 6] = vertex.x;
                projection.vertices[index * 6 + 1] = vertex.y;
                projection.vertices[index * 6 + 2] = vertex.z;
                projection.vertices[index * 6 + 3] = vertex.nx;
                projection.vertices[index * 6 + 4] = vertex.ny;
                projection.vertices[index * 6 + 5] = vertex.nz;
                seen[index] = true;
            } else {
                require(projection.vertices[index * 6 + 3] == vertex.nx &&
                    projection.vertices[index * 6 + 4] == vertex.ny &&
                    projection.vertices[index * 6 + 5] == vertex.nz,
                    "interaction mesh normals agree at all indexed corners");
            }
        }
    require(std::all_of(seen.begin(), seen.end(), [](bool value) { return value; }),
        "native indexed mesh covers every interaction point");

    const auto light = paper_render_mesh_math::normalized({-.32, -.42, 1});
    const auto right = paper_render_mesh_math::normalized({light.z, 0, -light.x});
    const auto up = paper_render_mesh_math::cross(light, right);
    const double shape = std::sqrt(capture.w / capture.h) /
        std::sqrt(surface.size.x / surface.size.y);
    Vec3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::infinity()};
    Vec3 high{-low.x, -low.y, -low.z};
    for (const auto &vertex : native_vertices) {
        const Vec3 point{vertex.x * shape, vertex.y / shape, vertex.z};
        const Vec3 projected{paper_render_mesh_math::dot(right, point),
            paper_render_mesh_math::dot(up, point), paper_render_mesh_math::dot(light, point)};
        low.x = std::min(low.x, projected.x); low.y = std::min(low.y, projected.y);
        low.z = std::min(low.z, projected.z); high.x = std::max(high.x, projected.x);
        high.y = std::max(high.y, projected.y); high.z = std::max(high.z, projected.z);
    }
    const double pad = std::max(.01, static_cast<double>(surface.thickness) * 4);
    projection.material = {
        static_cast<float>(right.x), static_cast<float>(right.y), static_cast<float>(right.z), 0,
        static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z), 0,
        static_cast<float>(light.x), static_cast<float>(light.y), static_cast<float>(light.z), 0,
        static_cast<float>((low.x + high.x) * .5), static_cast<float>((low.y + high.y) * .5),
        static_cast<float>((high.x - low.x) * .5 + pad), static_cast<float>((high.y - low.y) * .5 + pad),
        static_cast<float>(low.z - pad), static_cast<float>(high.z + pad),
        std::max(.0001F, surface.thickness),
        static_cast<float>(std::clamp(surface.shadow_strength, 0.0, 1.0)) * .18F,
        std::clamp(surface.shading, 0.F, 1.F), std::clamp(surface.opacity, 0.F, 1.F),
        static_cast<float>(shape), static_cast<float>(1 / shape)};
    projection.bounds = paper_bounds(surface, capture);
    return projection;
}

void compare_pose(const WorkerPacket &packet, std::span<const std::byte> storage,
                  const Projection &expected, std::size_t step_index,
                  double &maximum_position_error, double &maximum_normal_error,
                  double &maximum_material_error, double &maximum_bounds_error,
                  double &maximum_abs_z) {
    require(packet.output_count == 2, "POSE publishes vertices and material outputs");
    if (packet.output_count != 2) return;
    const auto vertices_end = packet.outputs[0].end;
    const auto material_end = packet.outputs[1].end;
    require(vertices_end == VertexBytes, "POSE output is 625 indexed xyz/normal vertices");
    require(material_end == VertexBytes + MaterialBytes && material_end <= storage.size(),
        "POSE material output is six std140 vec4s");
    if (vertices_end != VertexBytes || material_end != VertexBytes + MaterialBytes ||
        material_end > storage.size()) return;
    std::array<float, PointCount * 6> actual_vertices{};
    std::array<float, 24> actual_material{};
    std::memcpy(actual_vertices.data(), storage.data(), VertexBytes);
    std::memcpy(actual_material.data(), storage.data() + vertices_end, MaterialBytes);
    require(std::all_of(actual_vertices.begin(), actual_vertices.end(),
                    [](float value) { return std::isfinite(value); }),
        "worker indexed xyz/normals are finite");
    require(std::all_of(actual_material.begin(), actual_material.end(),
                    [](float value) { return std::isfinite(value); }),
        "worker std140 material values are finite");
    for (std::size_t vertex = 0; vertex < PointCount; ++vertex) {
        for (std::size_t lane = 0; lane < 3; ++lane) {
            const double error = std::abs(static_cast<double>(actual_vertices[vertex * 6 + lane]) -
                expected.vertices[vertex * 6 + lane]);
            maximum_position_error = std::max(maximum_position_error, error);
            if (lane == 2)
                maximum_abs_z = std::max(maximum_abs_z,
                    std::abs(static_cast<double>(actual_vertices[vertex * 6 + lane])));
        }
        for (std::size_t lane = 3; lane < 6; ++lane) {
            const double error = std::abs(static_cast<double>(actual_vertices[vertex * 6 + lane]) -
                expected.vertices[vertex * 6 + lane]);
            maximum_normal_error = std::max(maximum_normal_error, error);
        }
    }
    if (maximum_position_error > PositionTolerance || maximum_normal_error > PositionTolerance) {
        std::cerr << "FAIL: step " << step_index << " native mesh xyz/normals exceed tolerance\n";
        ++failures;
    }
    for (std::size_t lane = 0; lane < actual_material.size(); ++lane)
        maximum_material_error = std::max(maximum_material_error,
            std::abs(static_cast<double>(actual_material[lane]) - expected.material[lane]));
    if (maximum_material_error > MaterialTolerance) {
        std::cerr << "FAIL: step " << step_index << " native six-vec4 material exceeds tolerance\n";
        ++failures;
    }
    const auto &pose = packet.pose;
    require(pose.flags == 0 && pose.clip[0] == 0 && pose.clip[1] == 0 &&
            pose.clip[2] == 0 && pose.clip[3] == 0,
            "unclipped trace returns no clip rectangle");
    require(pose.progress == 0.0F, "movement pose has canonical zero progress");
    const std::array actual_bounds{pose.bounds[0], pose.bounds[1], pose.bounds[2], pose.bounds[3]};
    const std::array expected_bounds{expected.bounds.x, expected.bounds.y,
                                     expected.bounds.w, expected.bounds.h};
    require(std::all_of(actual_bounds.begin(), actual_bounds.end(),
                    [](float value) { return std::isfinite(value); }) &&
            std::isfinite(expected.bounds.x) && std::isfinite(expected.bounds.y) &&
            std::isfinite(expected.bounds.w) && std::isfinite(expected.bounds.h),
        "worker pose and native conservative bounds are finite");
    bool bounds_mismatch = false;
    for (std::size_t lane = 0; lane < actual_bounds.size(); ++lane) {
        const double error = std::abs(actual_bounds[lane] - expected_bounds[lane]);
        maximum_bounds_error = std::max(maximum_bounds_error, error);
        bounds_mismatch |= !(error <= BoundsTolerance);
    }
    if (bounds_mismatch) {
        std::cerr << "FAIL: step " << step_index << " conservative bounds exceed tolerance "
                  << BoundsTolerance << '\n';
        ++failures;
    }
}

bool execute_and_compare(Instance &instance, PaperInteraction &interaction, PaperSurface &surface,
                         const PaperInteractionParams &params,
                         std::span<const HyprimateParameterV1> worker_parameters,
                         const TraceSample &sample, Box capture, bool begin,
                         std::span<std::byte> storage, WorkerPacket &packet,
                         std::size_t step_index, double &maximum_position_error,
                         double &maximum_normal_error, double &maximum_material_error,
                         double &maximum_bounds_error, double &maximum_abs_z) {
    const auto job = make_job(sample, capture, begin);
    bool native_active = true;
    if (begin) {
        auto initial = native_step(job.observation, 0.0);
        initial.motion.reset();
        (void)interaction.advance(surface, params, initial);
    } else {
        native_active = interaction.advance(surface, params, native_step(job.observation, job.advance_s));
    }
    WorkerExchange exchange{};
    exchange.handoff_bytes = paper_interaction_handoff::Bytes;
    const auto result = instance.run_worker(job, worker_parameters, OutputSpecs, packet, storage,
        nullptr, FuelPerTick, &exchange);
    require(result.has_value(), "worker accepts canonical ordered trace packet");
    if (!result) return native_active;
    require(*result == (native_active ? WorkerStatus::Pose : WorkerStatus::Complete),
            "worker status agrees with native PaperInteraction completion");
    if (native_active) {
        const auto offset = packet.outputs[packet.output_count - 1].end;
        require(packet.handoff_end == offset + paper_interaction_handoff::Bytes &&
            packet.handoff_end <= storage.size(), "worker publishes bounded handoff");
        if (packet.handoff_end <= storage.size() && packet.handoff_end >= offset) {
            PaperSurface transferred;
            const auto payload = std::span<const std::byte>(storage).subspan(offset, packet.handoff_end - offset);
            require(paper_interaction_handoff::decode(payload, job.serial, transferred),
                "worker handoff decodes at the published serial");
            if (transferred.points.size() == surface.points.size())
                for (std::size_t i = 0; i < surface.points.size(); ++i) {
                    const auto a = transferred.points[i].position, b = surface.points[i].position;
                    require(std::abs(a.x-b.x) <= PositionTolerance && std::abs(a.y-b.y) <= PositionTolerance &&
                        std::abs(a.z-b.z) <= PositionTolerance, "handoff preserves interaction position");
                }
        }
        const auto expected = project_native(surface, capture);
        compare_pose(packet, storage, expected, step_index, maximum_position_error,
                     maximum_normal_error, maximum_material_error, maximum_bounds_error,
                     maximum_abs_z);
    } else {
        require(packet.output_count == 0, "COMPLETE publishes no stale pose output");
    }
    return native_active;
}

int run(const char *module_path) {
    const auto bytes = read_module(module_path);
    require(!bytes.empty(), "staged simulation.wasm is readable");
    if (bytes.empty()) return 2;

    Module module;
    const auto prepared = module.prepare(bytes, Exports, ImportProfile::WindowWorkerV3);
    require(prepared.has_value(), "strict worker admission accepts simulation.wasm without WASI imports");
    if (!prepared) {
        std::cerr << "admission: " << prepared.error() << '\n';
        return 1;
    }
    struct Scenario {
        const char *name;
        float corner, edge, friction, shadow;
        std::uint32_t style;
    };
    constexpr std::array scenarios{
        Scenario{"flutter-default", .25F, .3F, .6F, .2F, 0},
        Scenario{"glide-default", .25F, .3F, .6F, .2F, 1},
        Scenario{"glide-corner", 0.F, .3F, .6F, .2F, 1},
        Scenario{"glide-edge", .25F, 0.F, .6F, .2F, 1},
        Scenario{"glide-friction", .25F, .3F, 0.F, .2F, 1},
        Scenario{"glide-shadow", .25F, .3F, .6F, 0.F, 1},
        Scenario{"glide-custom", .8F, .75F, .15F, .9F, 1},
    };

    constexpr Box capture{0, 0, 800, 600};
    constexpr std::array trace{
        TraceSample{1, {100, 100, 800, 600}, {100, 100, 800, 600}, false},
        TraceSample{2, {100, 100, 800, 600}, {112, 104, 800, 600}, true},
        TraceSample{3, {112, 104, 800, 600}, {132, 112, 800, 600}, true},
        TraceSample{4, {132, 112, 800, 600}, {146, 118, 800, 600}, true},
        TraceSample{5, {146, 118, 800, 600}, {134, 112, 800, 600}, true},
        TraceSample{6, {134, 112, 800, 600}, {114, 103, 800, 600}, true},
        TraceSample{7, {114, 103, 800, 600}, {114, 103, 800, 600}, false},
    };
    const auto floating = [](float value) {
        return HyprimateParameterV1{HYPRIMATE_FLOAT, 0, {std::bit_cast<std::uint32_t>(value), 0, 0, 0}};
    };
    Projection default_glide{};
    for (const auto &scenario : scenarios) {
        auto reservation = StoreReservation::try_acquire();
        require(static_cast<bool>(reservation), "worker store reservation is available");
        if (!reservation) return 1;
        Instance instance;
        const auto initialized = instance.initialize_worker(module, std::move(reservation));
        require(initialized.has_value(), "worker instance initializes");
        if (!initialized) return 1;
        const std::array worker_parameters{
            floating(scenario.corner), floating(scenario.edge), floating(scenario.friction),
            floating(scenario.shadow), HyprimateParameterV1{HYPRIMATE_INT, 0, {scenario.style, 0, 0, 0}},
            floating(.7F)};
        PaperInteraction interaction;
        PaperSurface surface, initial;
        PaperInteractionParams params{};
        params.stiffness = .75F;
        params.inertia = .45F;
        params.settle_damping = .8F;
        params.flutter = {.air_resistance = .65F, .intensity = .5F,
            .frequency = 1.2F, .lift = .3F, .torsion = .4F};
        params.style = scenario.style ? PaperMoveStyle::Glide : PaperMoveStyle::Flutter;
        params.glide = {.friction = scenario.friction, .corner_lift = scenario.corner,
            .edge_curl = scenario.edge, .shadow_separation = scenario.shadow};
        std::array<std::byte, VertexBytes + MaterialBytes + paper_interaction_handoff::Bytes> storage{};
        WorkerPacket packet{};
        double maximum_position_error = 0;
        double maximum_normal_error = 0;
        double maximum_material_error = 0;
        double maximum_bounds_error = 0;
        double maximum_abs_z = 0;
        std::size_t pose_steps = 0;
        for (std::size_t i = 0; i < trace.size(); ++i) {
            const bool active = execute_and_compare(instance, interaction, surface, params,
                worker_parameters, trace[i], capture, i == 0, storage, packet, i,
                maximum_position_error, maximum_normal_error, maximum_material_error,
                maximum_bounds_error, maximum_abs_z);
            if (i == 0) initial = surface;
            if (i == 4 && scenario.style) {
                const auto sample = project_native(surface, capture);
                if (&scenario == &scenarios[1]) {
                    default_glide = sample;
                    require(sample.material[19] > 0, "default Glide exercises desktop shadow");
                } else if (&scenario == &scenarios[5]) {
                    require(sample.material[19] != default_glide.material[19],
                        "Glide shadow separation changes the material shadow");
                } else if (&scenario != &scenarios[6]) {
                    require(sample.vertices != default_glide.vertices,
                        "Glide tuning changes the translated mesh");
                }
            }
            if (active) ++pose_steps;
        }
        // Idle quanta drive the native solver to its real COMPLETE boundary.
        bool completed = false;
        for (std::uint64_t serial = 8; serial < 1000 && !completed; ++serial) {
            const TraceSample idle{serial, {114, 103, 800, 600}, {114, 103, 800, 600}, false};
            completed = !execute_and_compare(instance, interaction, surface, params, worker_parameters,
                idle, capture, false, storage, packet, static_cast<std::size_t>(serial - 1),
                maximum_position_error, maximum_normal_error, maximum_material_error,
                maximum_bounds_error, maximum_abs_z);
            if (!completed) ++pose_steps;
        }
        require(maximum_abs_z > PositionTolerance, "trace exercises a non-flat paper mapping");
        require(completed, "released paper settles and returns to native completion");
        require(surface.shadow_strength == 0 && surface.points.size() == initial.points.size(),
            "settled paper has no desktop shadow and retains its seed mesh");
        if (surface.points.size() == initial.points.size()) {
            for (std::size_t i = 0; i < surface.points.size(); ++i) {
                const auto &a = surface.points[i].position;
                const auto &b = initial.points[i].position;
                require(a.x == b.x && a.y == b.y && a.z == b.z,
                    "settled paper exactly matches the seed mesh");
            }
        }
        std::cout << scenario.name << ": poses=" << pose_steps
                  << " vertices-per-pose=" << PointCount
                  << " max_xyz_error=" << maximum_position_error
                  << " max_normal_error=" << maximum_normal_error
                  << " max_material_error=" << maximum_material_error
                  << " max_bounds_error=" << maximum_bounds_error
                  << " max_abs_z=" << maximum_abs_z
                  << " bounds_tolerance=" << BoundsTolerance
                  << " completion=" << (completed ? "native" : "not-reached") << '\n';
    }

    // A wrong capture size must be rejected terminally without a stale packet.
    auto invalid_reservation = StoreReservation::try_acquire();
    require(static_cast<bool>(invalid_reservation), "invalid-case worker reservation is available");
    if (invalid_reservation) {
        Instance invalid_instance;
        require(invalid_instance.initialize_worker(module, std::move(invalid_reservation)).has_value(),
                "invalid-case worker initializes");
        WorkerPacket invalid_packet{};
        std::array<std::byte, VertexBytes + MaterialBytes + paper_interaction_handoff::Bytes> invalid_storage{};
        const std::array worker_parameters{floating(.25F), floating(.3F), floating(.6F),
            floating(.2F), HyprimateParameterV1{HYPRIMATE_INT, 0, {1, 0, 0, 0}}, floating(.7F)};
        WorkerExchange exchange{};
        exchange.handoff_bytes = paper_interaction_handoff::Bytes;
        auto begin_job = make_job(trace[0], capture, true);
        const auto begin_result = invalid_instance.run_worker(begin_job, worker_parameters,
            OutputSpecs, invalid_packet, invalid_storage, nullptr, FuelPerTick, &exchange);
        require(begin_result.has_value() && *begin_result == WorkerStatus::Pose,
                "invalid-case worker produces initial pose");
        auto resized = make_job(trace[1], capture, false);
        resized.observation.capture[2] += 1.0;
        const auto invalid_result = invalid_instance.run_worker(resized, worker_parameters,
            OutputSpecs, invalid_packet, invalid_storage, nullptr, FuelPerTick, &exchange);
        require(!invalid_result && invalid_packet.output_count == 0,
                "capture resize is rejected and clears the would-be stale packet");
    }

    return failures == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: paper-worker-comparison simulation.wasm\n";
        return 2;
    }
    return run(argv[1]);
}
