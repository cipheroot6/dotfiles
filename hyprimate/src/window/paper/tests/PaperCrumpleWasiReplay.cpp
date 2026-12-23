// Numerical witness only: this does not implement the Open window worker.
#include "wasm/WasmRuntime.hpp"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/tests/PaperCrumpleWasiFixture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <span>
#include <thread>
#include <string_view>
#include <vector>

namespace {
using namespace hyprimate;
using namespace hyprimate::wasm;
using namespace paper_wasi_fixture;
constexpr std::array<std::string_view, 8> Exports{
    "setup", "prepare_quantum", "finalize", "advance", "topology_trap",
    "stage_then_spin", "callback_budget", "math_budget"};
constexpr std::uint64_t TotalFuel = 6'000'000'000;
constexpr std::array<std::uint64_t, 3> Intervals{0, 10'000'000, 40'000'000};
constexpr std::size_t MaxPolls = 1'000'000;
using Clock = std::chrono::steady_clock;
struct Range { std::uint32_t offset{}, size{}; bool present{}; };
struct Host {
    HyprimateWindowObservationV1 observation{};
    std::array<Range, 3> ranges{};
    bool deny_stage{};
};
std::int32_t host(void *context, Operation op, std::uint32_t slot, std::uint32_t offset,
                  std::span<std::byte> bytes) {
    auto &h = *static_cast<Host *>(context);
    if (op == Operation::WindowObservation && bytes.size() == sizeof(h.observation)) {
        std::memcpy(bytes.data(), &h.observation, bytes.size());
        return 0;
    }
    if (op == Operation::WindowStageOutput && !h.deny_stage &&
        slot < h.ranges.size() && !h.ranges[slot].present) {
        h.ranges[slot] = {offset, static_cast<std::uint32_t>(bytes.size()), true};
        return 0;
    }
    return -1;
}
std::expected<void, std::string> copy_range(void *context, std::span<const std::byte> bytes) {
    std::memcpy(context, bytes.data(), bytes.size());
    return {};
}
bool borrow(Instance &instance, Range range, void *destination, std::size_t size) {
    if (!range.present || range.size != size) return false;
    if (!size) return true;
    const auto result = instance.with_read_range(range.offset, range.size, copy_range, destination);
    if (!result) std::cerr << "staged range: " << result.error() << '\n';
    return result.has_value();
}
enum class Invocation { Success, Failure };
std::expected<void, std::string> mark_read(void *context, std::span<const std::byte>) {
    *static_cast<bool *>(context) = true;
    return {};
}
Invocation invoke(Instance &instance, Host &h, std::size_t entry, Header &header,
                  std::vector<Point> &points, std::vector<Face> &faces, std::size_t &pending,
                  Clock::time_point deadline) {
    h.ranges = {};
    header = {};
    points.clear();
    faces.clear();
    const auto started = instance.start_paper_fiber(entry, host, &h);
    if (!started) { std::cerr << "start " << Exports[entry] << ": " << started.error() << '\n'; return Invocation::Failure; }
    for (std::size_t polls = 0;; ++polls) {
        if (polls >= MaxPolls || Clock::now() >= deadline) {
            (void)instance.cancel_paper_fiber();
            std::cerr << "Paper fiber scheduling bound exceeded\n";
            return Invocation::Failure;
        }
        const auto result = instance.poll_paper_fiber();
        if (Clock::now() >= deadline) {
            if (result && *result == Instance::FiberPoll::Pending) (void)instance.cancel_paper_fiber();
            std::cerr << "Paper fiber deadline exceeded\n";
            return Invocation::Failure;
        }
        if (!result) { std::cerr << Exports[entry] << ": " << result.error() << '\n'; return Invocation::Failure; }
        if (*result == Instance::FiberPoll::Pending) {
            ++pending;
            bool read_called = false;
            if (instance.with_read_range(0, 0, mark_read, &read_called) || read_called ||
                instance.paper_fuel_consumed() || instance.start_paper_fiber(entry, host, &h) ||
                instance.begin_tick()) {
                (void)instance.cancel_paper_fiber();
                std::cerr << "in-flight Store operation was accepted\n";
                return Invocation::Failure;
            }
            continue;
        }
        if (*result != Instance::FiberPoll::Returned) {
            std::cerr << Exports[entry] << ": total fuel exhausted\n";
            return Invocation::Failure;
        }
        break;
    }
    if (!borrow(instance, h.ranges[Metadata], &header, sizeof(header)) ||
        header.points > MaxPoints || header.faces > MaxFaces) return Invocation::Failure;
    points.resize(header.points); faces.resize(header.faces);
    if (header.state == Pending)
        return !header.points && !header.faces && !h.ranges[Points].present && !h.ranges[Faces].present
                   ? Invocation::Success : Invocation::Failure;
    return borrow(instance, h.ranges[Points], points.data(), points.size() * sizeof(Point)) &&
           borrow(instance, h.ranges[Faces], faces.data(), faces.size() * sizeof(Face))
               ? Invocation::Success : Invocation::Failure;
}
bool compare_pending(const Header &h, const PaperCrumple &native, unsigned remaining) {
    PaperSurface surface;
    native.frame(surface);
    return native.pending_open_steps() == remaining && !native.active() && !native.closed() &&
           surface.points.empty() && surface.faces.empty() && surface.opacity == 0 &&
           h.state == Pending && h.remaining == remaining && !h.points && !h.faces &&
           h.size[0] == surface.size.x && h.size[1] == surface.size.y &&
           h.opacity == surface.opacity && h.shading == surface.shading &&
           h.thickness == surface.thickness && h.shadow_strength == surface.shadow_strength &&
           h.interaction_mesh == surface.interaction_mesh;
}
bool close(double a, double b, double tolerance = 2e-4) {
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance;
}
bool compare(const Header &h, const std::vector<Point> &points, const std::vector<Face> &faces,
             const PaperCrumple &native, double &max_error, double &max_fold) {
    PaperSurface surface;
    native.frame(surface);
    if (h.state != (native.active() ? Pose : Complete) || h.remaining ||
        points.size() != surface.points.size() || faces.size() != surface.faces.size() ||
        !close(h.size[0], surface.size.x) || !close(h.size[1], surface.size.y) ||
        !close(h.opacity, surface.opacity) || !close(h.shading, surface.shading) ||
        !close(h.thickness, surface.thickness) || !close(h.shadow_strength, surface.shadow_strength) ||
        h.interaction_mesh != surface.interaction_mesh) {
        std::cerr << "header mismatch: state " << h.state << '/' << (native.active() ? Pose : Complete)
                  << " counts " << points.size() << '/' << surface.points.size()
                  << ' ' << faces.size() << '/' << surface.faces.size()
                  << " opacity " << h.opacity << '/' << surface.opacity << '\n';
        return false;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (!close(points[i].u, surface.points[i].uv.x) || !close(points[i].v, surface.points[i].uv.y)) {
            std::cerr << std::setprecision(17) << "point " << i << " UV guest=(" << points[i].u << ','
                      << points[i].v << ") native=(" << surface.points[i].uv.x << ','
                      << surface.points[i].uv.y << ")\n";
            return false;
        }
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto &a = points[i]; const auto &b = surface.points[i];
        const std::array lhs{a.x, a.y, a.z, a.u, a.v};
        const std::array rhs{b.position.x, b.position.y, b.position.z, b.uv.x, b.uv.y};
        constexpr std::array<std::string_view, 5> fields{"x", "y", "z", "u", "v"};
        for (std::size_t k = 0; k < lhs.size(); ++k) {
            if (!close(lhs[k], rhs[k])) {
                std::cerr << std::setprecision(17) << "point " << i << " field " << fields[k]
                          << " guest=" << lhs[k] << " native=" << rhs[k] << '\n';
                return false;
            }
            max_error = std::max(max_error, std::abs(lhs[k] - rhs[k]));
        }
        max_fold = std::max(max_fold, std::abs(a.z));
        if (a.contact != b.contact || a.reserved) {
            std::cerr << "point " << i << " contact guest=" << a.contact
                      << " native=" << b.contact << " reserved=" << a.reserved << '\n';
            return false;
        }
    }
    for (std::size_t i = 0; i < faces.size(); ++i)
        for (unsigned k = 0; k < 3; ++k)
            if (faces[i].vertex[k] != surface.faces[i].vertex[k] ||
                !close(faces[i].crease[k], surface.faces[i].crease[k])) {
                std::cerr << std::setprecision(17) << "face " << i << " edge " << k
                          << " vertex " << faces[i].vertex[k] << '/' << surface.faces[i].vertex[k]
                          << " crease " << faces[i].crease[k] << '/' << surface.faces[i].crease[k] << '\n';
                return false;
            }
    return true;
}
bool replay(const Module &module, unsigned scenario) {
    std::array<Host, 3> hosts;
    std::array<Instance, 3> instances;
    std::array<std::size_t, 3> pending{};
    for (std::size_t i = 0; i < instances.size(); ++i) {
        auto init = instances[i].initialize(module);
        if (!init) { std::cerr << "initialize: " << init.error() << '\n'; return false; }
        auto budget = instances[i].begin_paper_fiber_budget(TotalFuel, Intervals[i]);
        if (!budget) { std::cerr << "budget: " << budget.error() << '\n'; return false; }
    }
    auto &o = hosts[0].observation;
    o.event_seed = UINT64_C(0xfedcba9876543210) + scenario;
    o.requested_duration_s = 0.6;
    o.edge = scenario;
    o.capture[0] = 83; o.capture[1] = 119; o.capture[2] = scenario ? 960 : 640; o.capture[3] = 480;
    o.pointer[0] = o.capture[0] + o.capture[2] * 0.17;
    o.pointer[1] = o.capture[1] + o.capture[3] * 0.81;
    o.flags = HYPRIMATE_WINDOW_POINTER_VALID;
    const auto deadline = Clock::now() + std::chrono::minutes(20);
    std::array<Header, 3> headers{};
    std::array<std::vector<Point>, 3> points;
    std::array<std::vector<Face>, 3> faces;
    std::array<std::uint64_t, 3> previous_fuel{};
    std::array<std::uint64_t, 3> max_preparation_fuel{};
    const auto call_all = [&](std::size_t entry) {
        for (std::size_t i = 0; i < instances.size(); ++i) {
            if (i) hosts[i].observation = o;
            if (invoke(instances[i], hosts[i], entry, headers[i], points[i], faces[i], pending[i], deadline) !=
                Invocation::Success) return false;
            const auto consumed = instances[i].paper_fuel_consumed();
            if (!consumed || *consumed < previous_fuel[i]) return false;
            if (entry < max_preparation_fuel.size())
                max_preparation_fuel[entry] = std::max(max_preparation_fuel[entry], *consumed - previous_fuel[i]);
            previous_fuel[i] = *consumed;
            if (i && (std::memcmp(&headers[0], &headers[i], sizeof(Header)) != 0 ||
                points[0].size() != points[i].size() || faces[0].size() != faces[i].size() ||
                (!points[0].empty() && std::memcmp(points[0].data(), points[i].data(),
                                                   points[0].size() * sizeof(Point)) != 0) ||
                (!faces[0].empty() && std::memcmp(faces[0].data(), faces[i].data(),
                                                  faces[0].size() * sizeof(Face)) != 0))) {
                std::cerr << "yielded output differs from unyielded control at " << Exports[entry] << '\n';
                return false;
            }
        }
        return true;
    };
    PaperCrumple native;
    if (!native.setup_open(params(o), o.event_seed, {o.capture[2], o.capture[3]}, cursor(o)) ||
        !call_all(0) || !compare_pending(headers[0], native, 56)) return false;
    for (unsigned step = 0; step < 56; ++step) {
        if (!call_all(1)) { std::cerr << "packing step " << step + 1 << " failed\n"; return false; }
        native.resume_open(PrepStepsPerCall);
        if (!compare_pending(headers[0], native, 55 - step)) return false;
    }
    if (!native.finalize_open()) return false;
    double max_error = 0, max_fold = 0;
    if (!call_all(2) || !compare(headers[0], points[0], faces[0], native, max_error, max_fold) ||
        headers[0].opacity != 0) return false;
    bool visible = false;
    o.delta_s = 1.0 / 60;
    unsigned advances = 0;
    for (; advances < 1200 && native.active(); ++advances) {
        if (!call_all(3)) return false;
        native.advance(o.delta_s);
        // Freeze the native sparse trace at the refinement tie that used to
        // diverge. Bucketing rounding noise must not change this native choice.
        if (!scenario && advances == 17) {
            PaperSurface frozen;
            native.frame(frozen);
            if (frozen.points.size() <= 50 ||
                !close(frozen.points[50].uv.x, 11.0 / 14, 1e-14) ||
                !close(frozen.points[50].uv.y, 0.3, 1e-14)) {
                std::cerr << "native sparse refinement choice changed\n";
                return false;
            }
        }
        if (!compare(headers[0], points[0], faces[0], native, max_error, max_fold)) {
            std::cerr << "pose mismatch at advance " << advances << " max_error=" << max_error << '\n';
            return false;
        }
        visible |= headers[0].opacity > 0;
    }
    if (native.active() || native.closed() || headers[0].state != Complete || headers[0].opacity != 1 ||
        !visible || max_fold <= 1e-4 || !pending[1] || !pending[2] || pending[0]) {
        std::cerr << "Open did not reach visible folded and quiet-flat completion\n";
        return false;
    }
    for (const auto &p : points[0]) if (p.z != 0) return false;
    std::cout << (scenario ? "folded" : "sparse") << ": 56 steps, " << advances
              << " advances, total_fuel_cap=" << TotalFuel << " max_z=" << max_fold << " max_error=" << max_error;
    for (std::size_t entry = 0; entry < max_preparation_fuel.size(); ++entry)
        std::cout << " max_" << Exports[entry] << "_fuel=" << max_preparation_fuel[entry];
    for (std::size_t i = 0; i < instances.size(); ++i) {
        auto consumed = instances[i].paper_fuel_consumed();
        if (!consumed || *consumed >= TotalFuel) return false;
        std::cout << " interval=" << Intervals[i] << " fuel=" << *consumed << " pending=" << pending[i];
    }
    std::cout << '\n';
    return true;
}
bool fiber_guards(const Module &module) {
    // An output staged before a yield is private. Exhaustion and cancellation
    // both revoke it and permanently retire the affected Store.
    for (bool cancel : {false, true}) {
        Host h;
        Instance instance;
        if (!instance.initialize(module) || !instance.begin_paper_fiber_budget(1'000'000, 10'000) ||
            !instance.start_paper_fiber(5, host, &h)) return false;
        bool saw_staged_pending = false, terminal = false;
        for (unsigned i = 0; i < 1000; ++i) {
            auto result = instance.poll_paper_fiber();
            if (!result) { std::cerr << "guard poll: " << result.error() << '\n'; return false; }
            if (*result == Instance::FiberPoll::Pending) {
                bool read_called = false;
                if (instance.with_read_range(0, 0, mark_read, &read_called) || read_called ||
                    instance.paper_fuel_consumed() || instance.begin_paper_fiber_budget(10, 1) ||
                    instance.start_paper_fiber(5, host, &h)) return false;
                if (h.ranges[Metadata].present) {
                    saw_staged_pending = true;
                    if (cancel) {
                        bool poll_rejected = false, cancel_rejected = false;
                        std::thread other([&] {
                            poll_rejected = !instance.poll_paper_fiber();
                            cancel_rejected = !instance.cancel_paper_fiber();
                        });
                        other.join();
                        if (!poll_rejected || !cancel_rejected) return false;
                    }
                    const auto range = h.ranges[Metadata];
                    if (instance.with_read_range(range.offset, range.size, mark_read, &read_called) || read_called)
                        return false;
                    if (cancel) {
                        if (!instance.cancel_paper_fiber()) return false;
                        terminal = true;
                        break;
                    }
                }
            } else {
                terminal = *result == Instance::FiberPoll::FuelExhausted;
                break;
            }
        }
        bool read_called = false;
        const auto range = h.ranges[Metadata];
        if (!terminal || !saw_staged_pending ||
            instance.with_read_range(range.offset, range.size, mark_read, &read_called) || read_called ||
            instance.start_paper_fiber(5, host, &h) || instance.begin_paper_fiber_budget(1, 0))
            return false;
        if (!cancel) {
            const auto fuel = instance.paper_fuel_consumed();
            if (!fuel || *fuel > 1'000'000) return false;
        }
    }
    // A denied stage and an import-budget trap must not expose any output.
    for (bool deny : {true, false}) {
        Host h;
        Instance instance;
        h.deny_stage = deny;
        if (!instance.initialize(module) || !instance.begin_paper_fiber_budget(10'000'000, deny ? 0 : 10) ||
            !instance.start_paper_fiber(deny ? 5 : 6, host, &h)) return false;
        bool trapped = false;
        for (unsigned i = 0; i < 10000; ++i) {
            const auto result = instance.poll_paper_fiber();
            if (!result) {
                trapped = deny || result.error().find("Host call budget exceeded") != std::string::npos;
                break;
            }
            if (*result != Instance::FiberPoll::Pending) break;
        }
        if (!trapped) {
            (void)instance.cancel_paper_fiber();
            return false;
        }
        bool read_called = false;
        if (instance.with_read_range(0, 0, mark_read, &read_called) || read_called ||
            instance.start_paper_fiber(5, host, &h)) return false;
    }
    // Scalar math has an independent per-invocation cap in the private profile.
    {
        Host h;
        Instance instance;
        if (!instance.initialize(module) || !instance.begin_paper_fiber_budget(30'000'000, 0) ||
            !instance.start_paper_fiber(7, host, &h)) return false;
        const auto result = instance.poll_paper_fiber();
        if (result || result.error().find("Math call budget exceeded") == std::string::npos ||
            h.ranges[Metadata].present || instance.start_paper_fiber(7, host, &h)) return false;
    }
    // A range from an earlier successful call is invalid as soon as a new
    // future starts, even before that future's first poll.
    {
        Host h;
        Instance instance;
        if (!instance.initialize(module) || !instance.begin_paper_fiber_budget(100'000'000, 100'000) ||
            !instance.start_paper_fiber(5, host, &h)) return false;
        bool returned = false;
        for (unsigned i = 0; i < 2000; ++i) {
            const auto result = instance.poll_paper_fiber();
            if (!result) return false;
            if (*result == Instance::FiberPoll::Returned) { returned = true; break; }
            if (*result != Instance::FiberPoll::Pending) break;
        }
        if (!returned || !h.ranges[Metadata].present) {
            (void)instance.cancel_paper_fiber();
            return false;
        }
        const auto previous = h.ranges[Metadata];
        Header saved{};
        if (!borrow(instance, previous, &saved, sizeof(saved))) return false;
        h.ranges = {};
        if (!instance.start_paper_fiber(5, host, &h)) return false;
        bool read_called = false;
        if (instance.with_read_range(previous.offset, previous.size, mark_read, &read_called) || read_called)
            return false;
        if (!instance.cancel_paper_fiber()) return false;
    }
    return true;
}

bool topology_traps(const Module &module) {
    for (unsigned kind = 0; kind < 4; ++kind) {
        Instance instance;
        if (!instance.initialize(module) || !instance.begin_paper_fiber_budget(1'000'000, 0)) return false;
        Host h;
        h.observation.edge = kind;
        if (!instance.start_paper_fiber(4, host, &h)) return false;
        const auto result = instance.poll_paper_fiber();
        if (result || result.error().find("unreachable") == std::string::npos ||
            h.ranges[Metadata].present) {
            std::cerr << "topology failure did not trap for case " << kind << '\n';
            return false;
        }
    }
    return true;
}
}
int main(int argc, char **argv) {
    if (argc != 2) { std::cerr << "usage: paper-crumple-wasi-replay model.wasm\n"; return 2; }
    for (const char *name : {"CURVE", "HEADROOM", "DWELL", "PRESS_START", "LEAD"})
        if (std::getenv(name)) { std::cerr << "unset native tuning " << name << " for replay\n"; return 2; }
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<char> raw{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    if (raw.empty()) { std::cerr << "cannot read reactor\n"; return 2; }
    Module module;
    auto prepared = module.prepare(std::as_bytes(std::span(raw)), Exports, ImportProfile::PaperOpenFiberProbe);
    if (!prepared) { std::cerr << "probe admission: " << prepared.error() << '\n'; return 1; }
    const bool guards = fiber_guards(module);
    const bool sparse = replay(module, 0);
    const bool folded = replay(module, 1);
    const bool traps = topology_traps(module);
    return guards && sparse && folded && traps ? 0 : 1;
}
