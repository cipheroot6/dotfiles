#include "GlesRuntimePrivate.hpp"
#include "window/ContinuationBroker.hpp"
#ifdef HYPRIMATE_ENABLE_WASM

#include <atomic>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ranges>

namespace hyprimate::shader {
    using namespace gles_detail;
    bool motion_pose_current(std::uint64_t now,
        std::uint64_t tick,
        const std::array<double, 4> &capture,
        const double (&current)[4],
        bool resize) noexcept {
        if (tick > now || now - tick > 3) return false;
        if (!resize) return true;
        return (capture[0] == current[0] || capture[0] + capture[2] == current[0] + current[2]) &&
               (capture[1] == current[1] || capture[1] + capture[3] == current[1] + current[3]);
    }
    static_assert(MAX_FUEL_PER_QUANTUM == wasm::MaxWorkerFuelPerQuantum,
        "package and runtime must agree on the lifecycle fuel cap");
    namespace {
        void report_worker_overload() noexcept {
            using Clock = std::chrono::steady_clock;
            const auto stamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now().time_since_epoch())
                                   .count();
            static std::atomic<std::int64_t> next{};
            auto deadline = next.load(std::memory_order_relaxed);
            if (stamp >= deadline && next.compare_exchange_strong(deadline,
                                         stamp + 5'000'000'000LL,
                                         std::memory_order_relaxed,
                                         std::memory_order_relaxed))
                std::fprintf(
                    stderr, "[hyprimate] window worker overloaded; animation time is stretching\n");
        }
        bool box(const double (&v)[4], bool positive = false) {
            return std::ranges::all_of(v, [](double x) { return std::isfinite(x); }) &&
                   (!positive || (v[2] > 0 && v[3] > 0 && std::isfinite(v[0] + v[2]) &&
                                     std::isfinite(v[1] + v[3])));
        }
        bool zero_box(const double (&v)[4]) {
            return std::ranges::all_of(v, [](double x) { return x == 0; });
        }
        bool observation_ok(const HyprimateWindowObservationV1 &v, unsigned phase) {
            const auto finite = [](double x) { return std::isfinite(x); };
            return v.tick && v.event <= HYPRIMATE_RESIZE &&
                   (v.previous_event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT ||
                       v.previous_event <= HYPRIMATE_RESIZE) &&
                   v.phase == phase && !v.reserved && !(v.flags & ~0x1FFFU) &&
                   !(v.motion_flags & ~0xFFU) && v.edge <= HYPRIMATE_WINDOW_EDGE_RIGHT &&
                   v.opening_edge <= HYPRIMATE_WINDOW_EDGE_RIGHT && finite(v.delta_s) &&
                   v.delta_s >= 0 && finite(v.event_elapsed_s) && v.event_elapsed_s >= 0 &&
                   finite(v.sample_s) && finite(v.requested_duration_s) && finite(v.scale) &&
                   v.scale > 0 && box(v.body, true) && box(v.capture, true) &&
                   box(v.goal_body, true) && box(v.rest_capture, true) && box(v.screen, true) &&
                   box(v.work_area, true) && box(v.motion_from_body) &&
                   box(v.motion_from_capture) && box(v.motion_body) && box(v.motion_capture) &&
                   box(v.presented_body) && box(v.previous_presented_body) &&
                   std::ranges::all_of(v.pointer, finite) &&
                   std::ranges::all_of(v.edge_frame, finite) &&
                   ((v.flags & HYPRIMATE_WINDOW_POINTER_VALID) ||
                       (v.pointer[0] == 0 && v.pointer[1] == 0)) &&
                   (v.edge != HYPRIMATE_WINDOW_EDGE_NONE ||
                       std::ranges::all_of(v.edge_frame, [](double x) { return x == 0; })) &&
                   ((v.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) ||
                       (!(v.motion_flags & (HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED |
                                               HYPRIMATE_WINDOW_CAPTURE_CHANGED)) &&
                           zero_box(v.motion_from_body) && zero_box(v.motion_from_capture) &&
                           zero_box(v.motion_body) && zero_box(v.motion_capture))) &&
                   ((v.motion_flags & HYPRIMATE_WINDOW_PRESENTED_GEOMETRY) ||
                       (zero_box(v.presented_body) && zero_box(v.previous_presented_body)));
        }
        bool bank_ok(const Package &package, const Values &values) {
            if (values.size() != package.parameters.size()) return false;
            for (std::size_t i = 0; i < values.size(); ++i) {
                const auto &p = package.parameters[i];
                const auto &v = values[i];
                if (v.type != p.initial.type) return false;
                if (v.type == ValueType::Bool) {
                    if (v.integer != 0 && v.integer != 1) return false;
                } else if (v.type == ValueType::Int) {
                    if (v.integer < p.minimum || v.integer > p.maximum) return false;
                } else {
                    const unsigned n = v.type == ValueType::Vec2   ? 2
                                       : v.type == ValueType::Vec3 ? 3
                                       : v.type == ValueType::Vec4 ? 4
                                                                   : 1;
                    for (unsigned j = 0; j < n; ++j)
                        if (!std::isfinite(v.numbers[j]) || v.numbers[j] < p.minimum ||
                            v.numbers[j] > p.maximum)
                            return false;
                }
            }
            return true;
        }
        bool step_ok(const HyprimateWindowStepResultV1 &v, unsigned event, bool may_drive) {
            if (v.status > HYPRIMATE_WINDOW_COMPLETE || v.action > HYPRIMATE_WINDOW_RELEASE ||
                v.reserved[0] || v.reserved[1] || !box(v.body))
                return false;
            if (v.action == HYPRIMATE_WINDOW_DRIVE)
                return may_drive && event == HYPRIMATE_OPEN && v.status == HYPRIMATE_WINDOW_DRAW &&
                       box(v.body, true);
            if (v.action == HYPRIMATE_WINDOW_RELEASE && event == HYPRIMATE_CLOSE) return false;
            return std::ranges::all_of(v.body, [](double x) { return x == 0; });
        }
        bool pose_ok(const HyprimateWindowPoseResultV1 &v) {
            if ((v.flags & ~HYPRIMATE_WINDOW_CLIP_PRESENT) || !box(v.bounds, true) ||
                !box(v.clip) || !std::isfinite(v.progress))
                return false;
            if (!(v.flags & HYPRIMATE_WINDOW_CLIP_PRESENT))
                return std::ranges::all_of(v.clip, [](double x) { return x == 0; });
            return box(v.clip, true) && v.clip[0] >= v.bounds[0] && v.clip[1] >= v.bounds[1] &&
                   v.clip[0] + v.clip[2] <= v.bounds[0] + v.bounds[2] &&
                   v.clip[1] + v.clip[3] <= v.bounds[1] + v.bounds[3];
        }
        bool frame_ok(const Frame &f) {
            const auto finite = [](float x) { return std::isfinite(x); };
            return finite(f.progress) && finite(f.elapsed) && finite(f.delta) &&
                   finite(f.duration) && finite(f.width) && finite(f.height) && finite(f.scale) &&
                   f.width > 0 && f.height > 0 && f.scale > 0 && finite(f.pointer_x) &&
                   finite(f.pointer_y) && finite(f.direction) &&
                   std::ranges::all_of(f.geometry, finite) &&
                   std::ranges::all_of(f.previous_geometry, finite) &&
                   std::ranges::all_of(f.velocity, finite);
        }
        bool project_frame(
            Frame &frame, const HyprimateWindowObservationV1 &input, unsigned demand) {
            const auto fits = [](double value) { return std::abs(value) <= FLT_MAX; };
            std::ranges::copy(input.capture, frame.window_capture.begin());
            const auto demands = [demand](Uniform uniform) {
                return (demand & window_input_bit(uniform)) != 0;
            };
            if (demands(WindowBody)) {
                if (!std::ranges::all_of(input.body, fits)) return false;
                std::ranges::copy(input.body, frame.window_body.begin());
            }
            if (demands(WindowGoalBody)) {
                if (!std::ranges::all_of(input.goal_body, fits)) return false;
                std::ranges::copy(input.goal_body, frame.window_goal_body.begin());
            }
            double xy[2];
            if (demands(WindowCursor) || demands(WindowCursorValid)) {
                frame.window_cursor = {};
                frame.window_cursor_valid =
                    hyprimate_window_local_cursor(&input, xy) && fits(xy[0]) && fits(xy[1]);
                if (demands(WindowCursor) && frame.window_cursor_valid)
                    frame.window_cursor = {static_cast<float>(xy[0]), static_cast<float>(xy[1])};
            }
            if (demands(DragVelocity) || demands(DragVelocityValid)) {
                frame.drag_velocity = {};
                frame.drag_velocity_valid =
                    hyprimate_window_drag_velocity(&input, xy) && fits(xy[0]) && fits(xy[1]);
                if (demands(DragVelocity) && frame.drag_velocity_valid)
                    frame.drag_velocity = {static_cast<float>(xy[0]), static_cast<float>(xy[1])};
            }
            return true;
        }
        bool same_extent(const double (&a)[4], const double (&b)[4]) {
            return a[2] == b[2] && a[3] == b[3];
        }
        bool same_box(const double (&a)[4], const double (&b)[4]) {
            return std::equal(std::begin(a), std::end(a), std::begin(b));
        }
        bool output_layout_ok(const HyprimateWindowOutputLayoutV1 &layout) {
            if (layout.reserved || !layout.count || layout.count > HYPRIMATE_WINDOW_MAX_OUTPUTS ||
                !box(layout.owner, true))
                return false;
            bool has_owner = false;
            for (std::size_t i = 0; i < HYPRIMATE_WINDOW_MAX_OUTPUTS; ++i) {
                if (i < layout.count) {
                    if (!box(layout.boxes[i], true)) return false;
                    has_owner |= same_box(layout.owner, layout.boxes[i]);
                } else if (!zero_box(layout.boxes[i]))
                    return false;
            }
            return has_owner;
        }
        bool worker_key_ok(const HyprimateWindowObservationV1 &input,
            const HyprimateWindowObservationV1 &original,
            bool normalized,
            bool resizable,
            bool open_at_goal = false) {
            if (input.event == original.event &&
                (input.event == HYPRIMATE_OPEN || input.event == HYPRIMATE_CLOSE) &&
                (input.edge != original.edge ||
                    !std::ranges::equal(input.edge_frame, original.edge_frame)))
                return false;
            if (input.event == HYPRIMATE_CLOSE) {
                return resizable && (input.flags & HYPRIMATE_WINDOW_DYING) &&
                       !(input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) && input.sample_s >= 0 &&
                       input.acquisition_seed == original.acquisition_seed &&
                       input.scale == original.scale &&
                       same_extent(input.screen, original.screen) &&
                       same_box(input.work_area, original.work_area);
            }
            if (input.event == HYPRIMATE_OPEN) {
                return !normalized && input.sample_s >= 0 &&
                       (input.flags & HYPRIMATE_WINDOW_OPEN_ENABLED) &&
                       !(input.flags &
                           (HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING |
                               HYPRIMATE_WINDOW_WORKSPACE_BYPASS |
                               HYPRIMATE_WINDOW_WORKSPACE_MOVING | HYPRIMATE_WINDOW_RESIZE_HELD)) &&
                       !(input.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED) &&
                       input.previous_event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT &&
                       input.acquisition_seed == original.acquisition_seed &&
                       input.event_seed == original.event_seed && input.scale == original.scale &&
                       same_box(input.goal_body, original.goal_body) &&
                       same_box(input.screen, original.screen) &&
                       same_box(input.work_area, original.work_area) &&
                       (!open_at_goal || (same_box(input.body, original.goal_body) &&
                                             same_box(input.capture, input.rest_capture)));
            }
            if (input.event == HYPRIMATE_RESIZE && (normalized || resizable)) {
                if (input.sample_s < 0 || !(input.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) ||
                    (input.flags & (HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING |
                                       HYPRIMATE_WINDOW_WORKSPACE_BYPASS |
                                       HYPRIMATE_WINDOW_WORKSPACE_MOVING)) ||
                    (input.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED) ||
                    input.acquisition_seed != original.acquisition_seed ||
                    input.event_seed != original.event_seed || (normalized && input.scale != 1) ||
                    input.scale != original.scale || !same_box(input.screen, original.screen) ||
                    !same_box(input.work_area, original.work_area))
                    return false;
                if (input.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)
                    return box(input.motion_from_body, true) &&
                           box(input.motion_from_capture, true) && box(input.motion_body, true) &&
                           box(input.motion_capture, true);
                return true;
            }
            if (input.event != HYPRIMATE_MOVE || input.sample_s < 0 ||
                !(input.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) ||
                (input.flags &
                    (HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY | HYPRIMATE_WINDOW_DYING |
                        HYPRIMATE_WINDOW_WORKSPACE_BYPASS | HYPRIMATE_WINDOW_WORKSPACE_MOVING |
                        HYPRIMATE_WINDOW_RESIZE_HELD)) ||
                (input.motion_flags &
                    (HYPRIMATE_WINDOW_RESIZED | HYPRIMATE_WINDOW_WORKSPACE_SHIFTED)) ||
                input.acquisition_seed != original.acquisition_seed ||
                input.event_seed != original.event_seed || (normalized && input.scale != 1) ||
                input.scale != original.scale || !same_extent(input.body, original.body) ||
                !same_extent(input.capture, original.capture) ||
                !same_extent(input.goal_body, original.goal_body) ||
                !same_extent(input.rest_capture, original.rest_capture) ||
                !same_box(input.screen, original.screen) ||
                !same_box(input.work_area, original.work_area))
                return false;
            if (input.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
                return box(input.motion_from_body, true) && box(input.motion_from_capture, true) &&
                       box(input.motion_body, true) && box(input.motion_capture, true) &&
                       same_extent(input.motion_from_body, original.body) &&
                       same_extent(input.motion_body, original.body) &&
                       same_extent(input.motion_from_capture, original.capture) &&
                       same_extent(input.motion_capture, original.capture);
            }
            return true;
        }
    }  // namespace

    bool Instance::Impl::run_window_cpu(std::size_t index,
        const HyprimateWindowObservationV1 &observation,
        HyprimateWindowStepResultV1 *step,
        HyprimateWindowPoseResultV1 *pose,
        std::string &error,
        std::uint64_t required_parameters) {
        const auto &pass = owner->package.passes[index];
        struct Call {
            Impl &self;
            const Pass &pass;
            const HyprimateWindowObservationV1 &observation;
            HyprimateWindowStepResultV1 *step;
            HyprimateWindowPoseResultV1 *pose;
            std::string &error;
            std::uint32_t outputs = 0;
            std::uint64_t required, written = 0;
            bool result = false;
        } call{*this, pass, observation, step, pose, error, 0, required_parameters};
        const auto callback = [](void *opaque,
                                  wasm::Operation op,
                                  std::uint32_t slot,
                                  std::uint32_t offset,
                                  std::span<std::byte> data) -> std::int32_t {
            auto &c = *static_cast<Call *>(opaque);
            auto &cpu = *c.self.cpu;
            const auto reject = [&](const char *message) {
                c.error = message;
                return -1;
            };
            switch (op) {
                case wasm::Operation::WindowLastPromotedTick:
                    std::memcpy(data.data(),
                        &cpu.window->committed.tick,
                        sizeof cpu.window->committed.tick);
                    return 0;
                case wasm::Operation::WindowEdgeSides:
                    return static_cast<std::int32_t>(cpu.window->edge_sides);
                case wasm::Operation::WindowObservation:
                    std::memcpy(data.data(), &c.observation, sizeof c.observation);
                    return 0;
                case wasm::Operation::WindowOutputLayout: {
                    const auto *layout = cpu.window->output_layout;
                    if (!c.step || c.observation.phase != HYPRIMATE_WINDOW_OBSERVE ||
                        (c.observation.event != HYPRIMATE_MOVE &&
                            c.observation.event != HYPRIMATE_RESIZE) ||
                        (c.observation.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) ||
                        !c.self.owner->package.window_lifecycle->output_layout || !layout ||
                        !cpu.window->output_layout_valid)
                        return HYPRIMATE_WINDOW_OUTPUT_LAYOUT_UNAVAILABLE;
                    std::memcpy(data.data(), layout, sizeof *layout);
                    return HYPRIMATE_WINDOW_OUTPUT_LAYOUT_OK;
                }
                case wasm::Operation::ContinuationCanStage:
                    return cpu.window->continuation_ingress && (c.step || c.pose) && slot < 8 &&
                                   (cpu.window->continuation_ingress->reserved_declarations &
                                       (1U << slot)) &&
                                   slot < c.self.owner->package.continuations.size() &&
                                   c.self.owner->package.continuations[slot].ingress ==
                                       cpu.window->continuation_kind &&
                                   (!cpu.window->publication_receipts[slot] ||
                                       cpu.window->publication_receipts[slot]->ready())
                               ? 1
                               : 0;
                case wasm::Operation::ContinuationPublicationResult:
                case wasm::Operation::ContinuationPublicationResultV4: {
                    if (slot >= c.self.owner->package.continuations.size() || slot >= 8)
                        return reject("undeclared continuation publication result");
                    const auto &receipt = cpu.window->publication_receipts[slot];
                    const auto snapshot = !receipt ? animation::PublicationSnapshot{}
                                          : op == wasm::Operation::ContinuationPublicationResultV4
                                              ? receipt->fifo_snapshot()
                                              : receipt->snapshot();
                    const HyprimateContinuationPublicationV2 result{
                        snapshot.id, static_cast<std::uint32_t>(snapshot.result), 0};
                    std::memcpy(data.data(), &result, sizeof result);
                    return 0;
                }
                case wasm::Operation::ContinuationAcknowledgeV4: {
                    if (slot >= c.self.owner->package.continuations.size() || slot >= 8)
                        return reject("undeclared continuation acknowledgment");
                    std::uint64_t id{};
                    std::memcpy(&id, data.data(), sizeof id);
                    const auto &receipt = cpu.window->publication_receipts[slot];
                    return receipt && receipt->acknowledge(id) ? 0 : 1;
                }
                case wasm::Operation::ContinuationObserveGeometry: {
                    const auto *ingress = cpu.window->continuation_ingress;
                    if (!ingress || !ingress->observe_geometry ||
                        !((c.step && c.observation.phase == HYPRIMATE_WINDOW_OBSERVE &&
                              cpu.window->continuation_kind ==
                                  animation::PublicationKind::ApprovedPrepaintObservation) ||
                            (c.pose && c.observation.phase == HYPRIMATE_WINDOW_PROJECT &&
                                cpu.window->continuation_kind ==
                                    animation::PublicationKind::AcceptedOwnerDraw)))
                        return reject("translated continuation geometry unavailable");
                    const auto &geometry = *ingress->observe_geometry;
                    if (geometry.reserved ||
                        (geometry.flags & ~HYPRIMATE_CONTINUATION_HAS_MOTION) ||
                        !std::isfinite(geometry.presentation_offset[0]) ||
                        !std::isfinite(geometry.presentation_offset[1]) ||
                        !box(geometry.body, true) || !box(geometry.capture, true) ||
                        ((geometry.flags & HYPRIMATE_CONTINUATION_HAS_MOTION)
                                ? !box(geometry.from_capture, true)
                                : !zero_box(geometry.from_capture)))
                        return reject("invalid translated continuation geometry");
                    std::memcpy(data.data(), &geometry, sizeof geometry);
                    return 0;
                }
                case wasm::Operation::ContinuationStageRecords:
                case wasm::Operation::ContinuationStageRecordsV2:
                case wasm::Operation::ContinuationStageRecordsV4: {
                    auto *ingress = cpu.window->continuation_ingress;
                    const auto &declarations = c.self.owner->package.continuations;
                    if (slot >= declarations.size() || slot >= 8 ||
                        declarations[slot].ingress != cpu.window->continuation_kind)
                        return reject("undeclared continuation ingress");
                    if (!ingress || !(ingress->reserved_declarations & (1U << slot)) ||
                        ingress->count >= ingress->staged.size()) {
                        if (op == wasm::Operation::ContinuationStageRecordsV4) return 1;
                        return reject("undeclared continuation ingress");
                    }
                    std::uint64_t correlation = 0;
                    std::shared_ptr<animation::PublicationReceipt> receipt;
                    if (op == wasm::Operation::ContinuationStageRecordsV2 ||
                        op == wasm::Operation::ContinuationStageRecordsV4) {
                        const auto header = op == wasm::Operation::ContinuationStageRecordsV4
                                                ? sizeof(HyprimateContinuationBatchV3)
                                                : sizeof correlation;
                        if (data.size() < header) return reject("invalid continuation correlation");
                        std::memcpy(&correlation, data.data(), sizeof correlation);
                        if (op == wasm::Operation::ContinuationStageRecordsV4) {
                            std::uint64_t token{};
                            std::memcpy(&token, data.data() + sizeof correlation, sizeof token);
                            if (token) return 1;
                        }
                        data = data.subspan(header);
                        auto &cell = cpu.window->publication_receipts[slot];
                        if (!cell) cell = std::make_shared<animation::PublicationReceipt>();
                        receipt = cell;
                    }
                    const auto &decl = declarations[slot];
                    const auto count = data.size() / decl.limits.stride;
                    if (!valid_continuation_records(decl, static_cast<std::uint32_t>(count), data))
                        return reject("invalid continuation record packet");
                    for (std::size_t i = 0; i < ingress->count; ++i)
                        if (ingress->staged[i].declaration == slot)
                            return op == wasm::Operation::ContinuationStageRecordsV2 ||
                                           op == wasm::Operation::ContinuationStageRecordsV4
                                       ? 1
                                       : reject("duplicate continuation packet");
                    if (receipt && !(op == wasm::Operation::ContinuationStageRecordsV4
                                           ? receipt->begin_fifo(correlation)
                                           : receipt->begin(correlation)))
                        return 1;
                    auto staged = ingress->host.stage_records(ingress->handle,
                        ingress->producer,
                        static_cast<std::uint8_t>(slot),
                        ingress->revision,
                        ingress->sample,
                        static_cast<std::uint16_t>(count),
                        data,
                        ingress->window,
                        ingress->progress);
                    if (!staged) {
                        if (receipt)
                            receipt->finish(correlation, animation::PublicationResult::Rejected);
                        if (op == wasm::Operation::ContinuationStageRecordsV4) return 0;
                        return reject("continuation staging rejected");
                    }
                    if (receipt &&
                        !ingress->host.bind_publication_receipt(*staged, receipt, correlation)) {
                        ingress->host.discard_staged(*staged);
                        receipt->finish(correlation, animation::PublicationResult::Rejected);
                        if (op == wasm::Operation::ContinuationStageRecordsV4) return 0;
                        return reject("continuation receipt binding rejected");
                    }
                    ingress->staged[ingress->count++] = *staged;
                    return 0;
                }
                case wasm::Operation::WorkerStageHandoff: {
                    const auto size = c.self.owner->package.window_lifecycle->handoff_bytes;
                    auto &staged = cpu.window->staged_handoff;
                    if (!c.pose || !size || data.size() != *size || !staged.bytes.empty() ||
                        (c.observation.event != HYPRIMATE_MOVE &&
                            c.observation.event != HYPRIMATE_RESIZE))
                        return reject("unexpected or invalid window handoff");
                    staged.bytes.assign(data.begin(), data.end());
                    staged.serial = c.observation.tick;
                    return 0;
                }
                case wasm::Operation::WindowStepResult:
                    if (!c.step || c.result) return reject("unexpected or duplicate step result");
                    std::memcpy(c.step, data.data(), sizeof *c.step);
                    c.result = true;
                    return 0;
                case wasm::Operation::WindowPoseResult:
                    if (!c.pose || c.result) return reject("unexpected or duplicate pose result");
                    std::memcpy(c.pose, data.data(), sizeof *c.pose);
                    c.result = true;
                    return 0;
                case wasm::Operation::Parameter: {
                    if (slot >= cpu.values.size()) return reject("parameter index out of range");
                    const auto wire = encode_window_parameter(cpu.values[slot]);
                    std::memcpy(data.data(), &wire, sizeof wire);
                    return 0;
                }
                case wasm::Operation::SetParameter: {
                    const auto &capture =
                        c.self.owner->package.window_lifecycle->capture_projection;
                    if (slot >= c.pass.cpu_parameters.size())
                        return reject("undeclared parameter write");
                    const auto i = c.pass.cpu_parameters[slot];
                    if (!c.pose && !(c.step && capture &&
                                       std::ranges::find(capture->model_parameters, i) !=
                                           capture->model_parameters.end()))
                        return reject("undeclared parameter write");
                    HyprimateParameterV1 wire{};
                    std::memcpy(&wire, data.data(), sizeof wire);
                    if (!decode_window_parameter(
                            wire, c.self.owner->package.parameters[i], cpu.values[i]))
                        return reject("invalid typed parameter value");
                    if (c.required) c.written |= std::uint64_t{1} << i;
                    return 0;
                }
                case wasm::Operation::OutputInfo: {
                    if (slot >= c.pass.outputs.size()) return reject("undeclared output slot");
                    const auto ref = c.pass.outputs[slot];
                    const HyprimateOutputV1 wire{HYPRIMATE_BUFFER,
                        static_cast<std::uint32_t>(c.self.owner->package.buffers[ref.index].bytes),
                        0,
                        0,
                        0,
                        0};
                    std::memcpy(data.data(), &wire, sizeof wire);
                    return 0;
                }
                case wasm::Operation::WindowStageOutput: {
                    if (!c.pose || slot >= c.pass.outputs.size())
                        return reject("undeclared staged output");
                    const auto mask = std::uint32_t{1} << slot;
                    if (c.outputs & mask) return reject("duplicate staged output");
                    const auto ref = c.pass.outputs[slot];
                    if (data.size() > c.self.owner->package.buffers[ref.index].bytes)
                        return reject("staged output exceeds capacity");
                    cpu.window->ranges[slot] = {offset, static_cast<std::uint32_t>(data.size())};
                    c.outputs |= mask;
                    return 0;
                }
                default:
                    return reject("operation unavailable to window lifecycle");
            }
        };
        std::array<std::uint16_t, animation::ContinuationBroker::MAX_DECLARATIONS> strides{};
        const auto &declarations = owner->package.continuations;
        for (std::size_t i = 0; i < declarations.size(); ++i)
            strides[i] = declarations[i].limits.stride;
        const bool staging = !declarations.empty() && (step || pose);
        const wasm::ContinuationInvocation invocation{
            pose ? wasm::ContinuationPhase::ProducerProject
                 : wasm::ContinuationPhase::ProducerObserve,
            {strides.data(), declarations.size()}};
        const auto executed =
            staging ? cpu->instance.run_continuation(owner->passes[index].cpu_function,
                          callback,
                          &call,
                          invocation,
                          wasm_profile ? &wasm_stats : nullptr)
                    : cpu->instance.run_window(owner->passes[index].cpu_function,
                          callback,
                          &call,
                          wasm_profile ? &wasm_stats : nullptr);
        if (!executed)
            return fail(error, pass.name + ": " + (error.empty() ? executed.error() : error));
        if ((step || pose) && !call.result) return fail(error, pass.name + ": missing result");
        if (pose && call.outputs != (std::uint32_t{1} << pass.outputs.size()) - 1)
            return fail(error, pass.name + ": missing staged output");
        if ((call.written & call.required) != call.required)
            return fail(error, pass.name + ": missing required GPU update parameter write");
        return true;
    }

    bool Instance::set_window_obstacles(const HyprimateWindowWorkerObstaclesV3 &obstacles) {
        if (!m_impl || m_impl->faulted || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->worker_obstacles ||
            !wasm::valid_worker_obstacles(obstacles))
            return false;
        m_impl->cpu->window->obstacles = obstacles;
        return true;
    }

    bool Instance::observe_window(const HyprimateWindowObservationV1 &input,
        const Values &values,
        HyprimateWindowStepResultV1 &result,
        std::string &error,
        std::uint32_t edge_sides) {
        error.clear();
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu ||
            !m_impl->cpu->window)
            return fail(error, "no usable window lifecycle instance");
        auto &self = *m_impl;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        auto &live = self.smoke_live;
        const bool live_observe = input.event == HYPRIMATE_CLOSE && live.frames < 4 &&
                                  !self.capture_lane_role && smoke_live_timing_enabled();
        if (live_observe) {
            live.tick = input.tick;
            live.observe_wall = live.observe_cpu = live.project_wall = live.project_cpu = 0;
        }
#endif
        auto &w = *self.cpu->window;
        const auto &package = self.owner->package;
        const auto &profile = *package.window_lifecycle;
        if (profile.worker_version) {
            if (input.tick <= w.accepted_tick)
                return fail(error, "duplicate or older worker window observation");
            const bool open = input.event == HYPRIMATE_OPEN;
            const bool closing = profile.worker_version == 3 && input.event == HYPRIMATE_CLOSE;
            const bool transition =
                closing && w.worker->closing_requested && w.observation.event == HYPRIMATE_OPEN;
            const auto &baseline = open && w.worker->lease ? w.worker->pending
                                   : w.accepted_tick       ? w.observation
                                                           : input;
            const auto &edge_rule = open ? profile.open_edge : profile.close_edge;
            const bool edge_required =
                (open || closing) && edge_rule && !edge_rule->preferred_parameter;
            const bool valid =
                observation_ok(input, HYPRIMATE_WINDOW_OBSERVE) &&
                std::ranges::find(package.events, static_cast<Event>(input.event)) !=
                    package.events.end() &&
                (!w.accepted_tick || input.event == w.observation.event || transition) &&
                (!w.worker->closing_requested || transition) && !edge_sides &&
                (!edge_required || input.edge != HYPRIMATE_WINDOW_EDGE_NONE) &&
                bank_ok(package, values) && (!w.have_bank || w.bank == values || transition) &&
                worker_key_ok(input,
                    baseline,
                    profile.normalized_worker(),
                    profile.worker_version == 3,
                    open && w.worker->lease) &&
                (!open || !w.worker->lease || same_box(input.capture, baseline.capture));
            if (!valid || w.worker->completed) {
                self.faulted = true;
                self.cancel_window_worker();
                return fail(error, "invalid or incompatible worker window observation");
            }
            if (!w.have_bank || transition) {
                w.bank = values;
                self.cpu->values = values;
                w.have_bank = true;
            }
            w.worker->pending_authorization = false;
            w.worker->authorized_tick = 0;
            w.has_stage = false;
            w.projected = false;
            w.accepted_tick = input.tick;
            w.observation = input;
            w.step = {};
            w.step.status = HYPRIMATE_WINDOW_DRAW;
            if (open && profile.drive_body && (input.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) &&
                !same_box(input.body, input.goal_body)) {
                w.step.action = HYPRIMATE_WINDOW_DRIVE;
                std::copy(std::begin(input.goal_body),
                    std::end(input.goal_body),
                    std::begin(w.step.body));
            }
            result = w.step;
            return true;
        }
        if (!observation_ok(input, HYPRIMATE_WINDOW_OBSERVE) ||
            std::ranges::find(self.owner->package.events, static_cast<Event>(input.event)) ==
                self.owner->package.events.end() ||
            input.tick <= w.accepted_tick)
            return fail(error, "invalid or duplicate window observation");
        constexpr std::uint32_t directions =
            (1U << HYPRIMATE_WINDOW_EDGE_TOP) | (1U << HYPRIMATE_WINDOW_EDGE_BOTTOM) |
            (1U << HYPRIMATE_WINDOW_EDGE_LEFT) | (1U << HYPRIMATE_WINDOW_EDGE_RIGHT);
        constexpr std::uint32_t allowed =
            HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE | directions | HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;
        const bool open_close = input.event == HYPRIMATE_OPEN || input.event == HYPRIMATE_CLOSE;
        const bool authorized = package.window_lifecycle->edge_sides && open_close &&
                                !(input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS);
        const auto directional = edge_sides & directions;
        if ((edge_sides & ~allowed) || (!authorized && edge_sides) ||
            ((edge_sides & HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE) == 0 && edge_sides) ||
            ((edge_sides & HYPRIMATE_WINDOW_EDGE_SIDES_ALONE) && directional))
            return fail(error, "invalid window edge-sides mask");
        if ((!w.have_bank || w.bank != values) && !bank_ok(self.owner->package, values))
            return fail(error, "invalid window parameter bank");
        const bool event_changed = w.accepted_tick && input.event != w.observation.event;
        if (!w.have_bank || w.bank != values || event_changed) {
            w.bank = values;
            self.cpu->values = values;
            w.have_bank = true;
        }
        w.has_stage = false;
        w.projected = false;
        if (event_changed && input.event == HYPRIMATE_CLOSE) w.has_commit = false;
        if (auto started =
                self.cpu->instance.begin_tick(profile.fuel_per_quantum.value_or(wasm::FuelPerTick));
            !started) {
            self.faulted = true;
            return fail(error, "WASM window tick: " + started.error());
        }
        w.edge_sides = edge_sides;
        auto wire = input;
        if (!w.initialized) {
            wire.phase = HYPRIMATE_WINDOW_INITIALIZE;
            if (!self.run_window_cpu(0, wire, nullptr, nullptr, error)) {
                self.faulted = true;
                return false;
            }
            w.initialized = true;
            ++self.stats.initialize_passes;
        }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        SmokeHostTimer observe_timer(live_observe ? &live.observe_wall : nullptr,
            live_observe ? &live.observe_cpu : nullptr);
#endif
        wire.phase = HYPRIMATE_WINDOW_OBSERVE;
        HyprimateWindowStepResultV1 step{};
        std::uint64_t required_model = 0;
        if (profile.capture_projection)
            for (const auto index : profile.capture_projection->model_parameters)
                required_model |= std::uint64_t{1} << index;
        const auto before_observe = profile.capture_projection ? self.cpu->values : Values{};
        if (!self.run_window_cpu(1, wire, &step, nullptr, error, required_model) ||
            (profile.capture_projection && !error.empty()) ||
            !step_ok(step, input.event, self.owner->package.window_lifecycle->drive_body)) {
            if (profile.capture_projection) self.cpu->values = before_observe;
            self.faulted = true;
            if (error.empty()) error = "invalid window step result";
            return false;
        }
        if (profile.capture_projection) {
            w.capture_model_values = w.bank;
            for (const auto index : profile.capture_projection->model_parameters)
                w.capture_model_values[index] = self.cpu->values[index];
            w.capture_model_observation = input;
        }
        ++self.stats.update_passes;
        w.accepted_tick = input.tick;
        w.observation = input;
        w.step = step;
        if (step.status != HYPRIMATE_WINDOW_DRAW ||
            (input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS))
            w.has_commit = false;
        result = step;
        return true;
    }

    bool Instance::observe_window_with_output_layout(const HyprimateWindowObservationV1 &input,
        const Values &values,
        HyprimateWindowStepResultV1 &result,
        std::string &error,
        const HyprimateWindowOutputLayoutV1 &layout,
        std::uint32_t edge_sides) {
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window)
            return fail(error, "no usable window lifecycle instance");
        auto retained = m_impl;
        auto &window = *retained->cpu->window;
        if (window.output_layout) return fail(error, "reentrant output layout observation");
        window.output_layout = &layout;
        window.output_layout_valid =
            retained->owner->package.window_lifecycle &&
            retained->owner->package.window_lifecycle->output_layout &&
            !retained->owner->package.window_lifecycle->worker_version &&
            input.phase == HYPRIMATE_WINDOW_OBSERVE &&
            (input.event == HYPRIMATE_MOVE || input.event == HYPRIMATE_RESIZE) &&
            !(input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) && output_layout_ok(layout);
        struct Guard {
            WindowState &window;
            ~Guard() {
                window.output_layout = nullptr;
                window.output_layout_valid = false;
            }
        } guard{window};
        return observe_window(input, values, result, error, edge_sides);
    }

    bool Instance::project_window(
        const HyprimateWindowObservationV1 &input, const Frame &frame, std::string &error) {
        error.clear();
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu ||
            !m_impl->cpu->window)
            return fail(error, "no usable window lifecycle instance");
        auto &self = *m_impl;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        auto &live = self.smoke_live;
        const bool live_project = input.event == HYPRIMATE_CLOSE && live.frames < 4 &&
                                  live.tick == input.tick && !self.capture_lane_role &&
                                  smoke_live_timing_enabled();
        SmokeHostTimer project_timer(live_project ? &live.project_wall : nullptr,
            live_project ? &live.project_cpu : nullptr);
#endif
        auto &w = *self.cpu->window;
        if (self.owner->package.window_lifecycle->worker_version)
            return fail(error, "worker profile requires worker projection");
        if (!observation_ok(input, HYPRIMATE_WINDOW_PROJECT) || input.delta_s != 0 ||
            input.tick != w.accepted_tick || input.event != w.observation.event ||
            input.acquisition_seed != w.observation.acquisition_seed ||
            input.event_seed != w.observation.event_seed ||
            input.previous_event != w.observation.previous_event ||
            input.event_elapsed_s != w.observation.event_elapsed_s ||
            input.requested_duration_s != w.observation.requested_duration_s ||
            input.scale != w.observation.scale || w.projected ||
            w.step.status != HYPRIMATE_WINDOW_DRAW ||
            ((input.flags | w.observation.flags) & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) ||
            frame.tick != input.tick || static_cast<std::uint32_t>(frame.event) != input.event ||
            !frame_ok(frame))
            return fail(error, "invalid or duplicate window projection");
        auto projected_frame = frame;
        if (!project_frame(projected_frame, input, self.owner->window_input_demand))
            return fail(error, "window bounds exceed GLSL range");
        w.has_stage = false;
        w.projected = true;
        w.staged_handoff.bytes.clear();
        w.staged_handoff.serial = 0;
        HyprimateWindowPoseResultV1 pose{};
        const auto &gpu = self.owner->package.window_lifecycle->gpu_update;
        std::uint64_t required_parameter_writes = 0;
        if (gpu) {
            if (self.first_owner.textures && gpu->extent_parameters) {
                for (const auto index : *gpu->extent_parameters)
                    required_parameter_writes |= std::uint64_t{1} << index;
            }
            if (gpu->run_parameter)
                required_parameter_writes |= std::uint64_t{1} << *gpu->run_parameter;
        }
        if (!self.run_window_cpu(2, input, nullptr, &pose, error, required_parameter_writes) ||
            !pose_ok(pose)) {
            self.faulted = true;
            if (error.empty()) error = "invalid window pose result";
            return false;
        }
        if (self.owner->package.window_lifecycle->handoff_bytes &&
            (input.event == HYPRIMATE_MOVE || input.event == HYPRIMATE_RESIZE) &&
            w.staged_handoff.bytes.empty()) {
            self.faulted = true;
            return fail(error, "missing window handoff");
        }
        return self.stage_window_pose(input, projected_frame, pose, error);
    }

    const HyprimateWindowObservationV1 *Instance::capture_model_observation() const noexcept {
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window) return nullptr;
        const auto &snapshot = m_impl->cpu->window->capture_model_observation;
        return snapshot ? &*snapshot : nullptr;
    }
    const WindowPose *Instance::capture_pose() const noexcept {
        if (!m_impl || !m_impl->capture_lane || !m_impl->capture_lane->cpu ||
            !m_impl->capture_lane->cpu->window || !m_impl->capture_lane->cpu->window->has_stage)
            return nullptr;
        return &m_impl->capture_lane->cpu->window->staged;
    }
    void Instance::discard_capture() noexcept {
        if (m_impl) m_impl->capture_lane.reset();
    }
    bool Instance::project_capture(
        const HyprimateWindowObservationV1 &input, const Frame &frame, std::string &error) {
        error.clear();
        const auto reject = [&](const char *message) {
            discard_capture();
            return fail(error, message);
        };
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu ||
            !m_impl->cpu->window || !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->capture_projection ||
            !m_impl->owner->capture_export_index)
            return reject("no usable capture projection");
        auto &parent = *m_impl;
        auto &source = *parent.cpu->window;
        const auto &profile = *parent.owner->package.window_lifecycle;
        const auto &capture = *profile.capture_projection;
        if (!source.capture_model_observation) return reject("capture model unavailable");
        const auto &model = *source.capture_model_observation;
        if (!observation_ok(input, HYPRIMATE_WINDOW_PROJECT) || input.delta_s != 0 ||
            input.tick != model.tick || input.event != model.event ||
            input.acquisition_seed != model.acquisition_seed ||
            input.event_seed != model.event_seed || input.previous_event != model.previous_event ||
            input.event_elapsed_s != model.event_elapsed_s ||
            input.requested_duration_s != model.requested_duration_s ||
            input.scale != model.scale || (input.flags & HYPRIMATE_WINDOW_WORKSPACE_BYPASS) ||
            frame.tick != input.tick || static_cast<std::uint32_t>(frame.event) != input.event ||
            !frame_ok(frame))
            return reject("invalid capture projection");
        auto projected_frame = frame;
        if (!project_frame(projected_frame, input, parent.owner->window_input_demand))
            return reject("capture bounds exceed GLSL range");
        if (parent.capture_lane && parent.capture_lane->cpu->window->has_stage)
            return reject("capture projection already staged");
        if (!parent.capture_lane) {
            auto lane = std::make_unique<Impl>();
            lane->owner = parent.owner;
            lane->capture_parent = &parent;
            lane->capture_lane_role = true;
            const auto maximum = parent.owner->cpu_module->declared_max_memory_bytes();
            if (!maximum || *maximum > 16ULL * 1024 * 1024)
                return reject("capture module memory is not bounded to 16 MiB");
            lane->asset_budget_bytes = *maximum;
            if (!lane->budget_fits(0, lane->asset_budget_bytes, 0))
                return reject("shader instance exceeds its 128 MiB storage budget");
            if (!lane->initialize_cpu(error)) return false;
            for (const auto index : capture.history_parameters)
                lane->cpu->values[index] = parent.owner->package.parameters[index].initial;
            parent.capture_lane = std::move(lane);
        }
        auto &lane = *parent.capture_lane;
        auto &cpu = *lane.cpu;
        for (std::size_t i = 0; i < cpu.values.size(); ++i)
            if (std::ranges::find(capture.history_parameters, i) ==
                capture.history_parameters.end())
                cpu.values[i] = source.capture_model_values[i];
        if (auto started =
                cpu.instance.begin_tick(profile.fuel_per_quantum.value_or(wasm::FuelPerTick));
            !started) {
            error = "WASM capture tick: " + started.error();
            discard_capture();
            return false;
        }
        struct Call {
            Impl &lane;
            const HyprimateWindowObservationV1 &input;
            const WindowCaptureProjection &capture;
            HyprimateWindowPoseResultV1 pose{};
            std::string &error;
            std::uint64_t written = 0;
            bool result = false, rejected = false;
        } call{lane, input, capture, {}, error};
        const auto callback = [](void *opaque,
                                  wasm::Operation op,
                                  std::uint32_t slot,
                                  std::uint32_t,
                                  std::span<std::byte> data) -> std::int32_t {
            auto &c = *static_cast<Call *>(opaque);
            auto &values = c.lane.cpu->values;
            const auto reject = [&](const char *message) {
                c.rejected = true;
                c.error = message;
                return -1;
            };
            switch (op) {
                case wasm::Operation::WindowObservation:
                    std::memcpy(data.data(), &c.input, sizeof c.input);
                    return 0;
                case wasm::Operation::Parameter: {
                    if (slot >= values.size())
                        return reject("capture parameter index out of range");
                    const auto wire = encode_window_parameter(values[slot]);
                    std::memcpy(data.data(), &wire, sizeof wire);
                    return 0;
                }
                case wasm::Operation::SetParameter: {
                    const auto &outputs =
                        c.lane.owner->package
                            .passes[c.lane.owner->package.window_lifecycle->project_pass()]
                            .cpu_parameters;
                    const auto history_slot = slot >= outputs.size() ? slot - outputs.size() : 0;
                    if (slot >= outputs.size() &&
                        history_slot >= c.capture.history_parameters.size())
                        return reject("undeclared capture parameter write");
                    const auto i = slot < outputs.size()
                                       ? outputs[slot]
                                       : c.capture.history_parameters[history_slot];
                    HyprimateParameterV1 wire{};
                    std::memcpy(&wire, data.data(), sizeof wire);
                    if (!decode_window_parameter(
                            wire, c.lane.owner->package.parameters[i], values[i]))
                        return reject("invalid capture parameter value");
                    c.written |= std::uint64_t{1} << i;
                    return 0;
                }
                case wasm::Operation::WindowPoseResult:
                    if (c.result) return reject("duplicate capture pose");
                    std::memcpy(&c.pose, data.data(), sizeof c.pose);
                    c.result = true;
                    return 0;
                default:
                    return reject("operation unavailable to capture projection");
            }
        };
        const auto executed = cpu.instance.run_window(*parent.owner->capture_export_index,
            callback,
            &call,
            lane.wasm_profile ? &lane.wasm_stats : nullptr);
        std::uint64_t required = 0;
        if (profile.gpu_update) {
            if (!lane.capture_storage_allocated && profile.gpu_update->extent_parameters &&
                std::ranges::any_of(parent.owner->package.textures,
                    [](const Texture &texture) { return texture.first_owner_extent; }))
                for (const auto index : *profile.gpu_update->extent_parameters)
                    required |= std::uint64_t{1} << index;
            if (profile.gpu_update->run_parameter)
                required |= std::uint64_t{1} << *profile.gpu_update->run_parameter;
        }
        if (!executed || call.rejected || !call.result || !pose_ok(call.pose) ||
            (call.written & required) != required) {
            if (error.empty())
                error = executed ? "invalid capture projection result" : executed.error();
            discard_capture();
            return false;
        }
        if (!lane.stage_window_pose(input, projected_frame, call.pose, error)) {
            discard_capture();
            return false;
        }
        return true;
    }
    namespace {
        template <class Call>
        bool with_continuation_ingress(WindowState &window,
            ContinuationIngress &ingress,
            animation::PublicationKind kind,
            Call &&call,
            std::string &error) {
            if (window.continuation_ingress || ingress.count || !ingress.window ||
                !ingress.revision.value || !ingress.sample.model_frame ||
                !std::isfinite(ingress.progress) || ingress.progress < 0 || ingress.progress > 1)
                return fail(error, "invalid or reentrant continuation ingress");
            window.continuation_ingress = &ingress;
            window.continuation_kind = kind;
            struct Guard {
                WindowState &window;
                ContinuationIngress &ingress;
                bool success = false;
                ~Guard() {
                    window.continuation_ingress = nullptr;
                    if (!success)
                        while (ingress.count)
                            ingress.host.discard_staged(ingress.staged[--ingress.count]);
                }
            } guard{window, ingress};
            guard.success = call();
            return guard.success;
        }
    }  // namespace
    bool Instance::observe_window_with_continuations(const HyprimateWindowObservationV1 &input,
        const Values &values,
        HyprimateWindowStepResultV1 &result,
        ContinuationIngress &ingress,
        std::string &error,
        std::uint32_t edge_sides,
        const HyprimateWindowOutputLayoutV1 *layout) {
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            m_impl->owner->package.continuations.empty() ||
            m_impl->owner->package.window_lifecycle->worker_version)
            return fail(error, "no synchronous continuation producer");
        if (ingress.event_seed != input.event_seed)
            return fail(error, "continuation observation seed mismatch");
        const auto retained = m_impl;
        return with_continuation_ingress(
            *retained->cpu->window,
            ingress,
            animation::PublicationKind::ApprovedPrepaintObservation,
            [&] {
                return (layout ? observe_window_with_output_layout(
                                     input, values, result, error, *layout, edge_sides)
                               : observe_window(input, values, result, error, edge_sides)) &&
                       m_impl == retained && retained->owner->armed && !retained->faulted;
            },
            error);
    }
    bool Instance::project_window_with_continuations(const HyprimateWindowObservationV1 &input,
        const Frame &frame,
        ContinuationIngress &ingress,
        std::string &error) {
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            m_impl->owner->package.continuations.empty() ||
            m_impl->owner->package.window_lifecycle->worker_version)
            return fail(error, "no synchronous continuation producer");
        if (ingress.event_seed != input.event_seed)
            return fail(error, "continuation projection seed mismatch");
        const auto retained = m_impl;
        return with_continuation_ingress(
            *retained->cpu->window,
            ingress,
            animation::PublicationKind::AcceptedOwnerDraw,
            [&] {
                return project_window(input, frame, error) && m_impl == retained &&
                       retained->owner->armed && !retained->faulted;
            },
            error);
    }

    WindowProjectStatus Instance::project_worker_window(
        const HyprimateWindowObservationV1 &input, const Frame &frame, std::string &error) {
        error.clear();
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu ||
            !m_impl->cpu->window || !m_impl->owner->package.window_lifecycle->worker_version) {
            fail(error, "no usable worker window lifecycle instance");
            return WindowProjectStatus::Error;
        }
        auto &self = *m_impl;
        auto &w = *self.cpu->window;
        auto &worker = *w.worker;
        const auto reject = [&](const char *message) {
            self.faulted = true;
            self.cancel_window_worker();
            fail(error, message);
            return WindowProjectStatus::Error;
        };
        if (input.tick < w.accepted_tick || (w.projected && input.tick == w.accepted_tick)) {
            fail(error, "duplicate or older worker window projection");
            return WindowProjectStatus::Error;
        }
        auto observed = w.observation;
        observed.phase = HYPRIMATE_WINDOW_PROJECT;
        observed.delta_s = 0;
        std::copy(std::begin(input.body), std::end(input.body), std::begin(observed.body));
        std::copy(std::begin(input.capture), std::end(input.capture), std::begin(observed.capture));
        std::copy(
            std::begin(input.goal_body), std::end(input.goal_body), std::begin(observed.goal_body));
        std::copy(std::begin(input.rest_capture),
            std::end(input.rest_capture),
            std::begin(observed.rest_capture));
        std::copy(std::begin(input.screen), std::end(input.screen), std::begin(observed.screen));
        std::copy(
            std::begin(input.work_area), std::end(input.work_area), std::begin(observed.work_area));
        std::copy(std::begin(input.presented_body),
            std::end(input.presented_body),
            std::begin(observed.presented_body));
        std::copy(std::begin(input.previous_presented_body),
            std::end(input.previous_presented_body),
            std::begin(observed.previous_presented_body));
        if (!observation_ok(input, HYPRIMATE_WINDOW_PROJECT) || input.delta_s != 0 ||
            !w.accepted_tick || w.projected || std::memcmp(&input, &observed, sizeof input) != 0 ||
            !worker_key_ok(input,
                w.observation,
                self.owner->package.window_lifecycle->normalized_worker(),
                self.owner->package.window_lifecycle->worker_version == 3,
                input.event == HYPRIMATE_OPEN) ||
            (input.event == HYPRIMATE_OPEN &&
                (!same_box(input.capture, w.observation.rest_capture) ||
                    (worker.lease && !same_box(input.capture, worker.pending.capture)))) ||
            frame.tick != input.tick || static_cast<std::uint32_t>(frame.event) != input.event ||
            !frame_ok(frame) || frame.width != static_cast<float>(input.capture[2]) ||
            frame.height != static_cast<float>(input.capture[3]) ||
            frame.scale != static_cast<float>(input.scale))
            return reject("invalid or incompatible worker window projection");
        auto projected_frame = frame;
        if (!project_frame(projected_frame, input, self.owner->window_input_demand))
            return reject("window bounds exceed GLSL range");
        if (worker.lease && (!worker.lease.live() || worker.lease.failed()))
            return reject("worker window lease was revoked or execution failed");
        if ((input.event == HYPRIMATE_OPEN || input.event == HYPRIMATE_CLOSE) &&
            WorkerAdvanceBacklog::timed_out(input.event_elapsed_s, input.requested_duration_s)) {
            ++self.stats.worker_stretch_timeouts;
            std::fprintf(stderr,
                "[hyprimate] window worker reached stretch ceiling; completing %s\n",
                input.event == HYPRIMATE_OPEN ? "Open" : "Close");
            worker.completed = true;
            worker.pending_authorization = false;
            worker.motion_backlog.clear();
            w.has_commit = false;
            worker.pin = {};
            worker.lease.cancel();
            return WindowProjectStatus::Complete;
        }
        w.projected = true;
        w.has_stage = false;
        worker.pending = input;
        worker.frame = projected_frame;
        worker.pending_authorization = true;
        // A new Close snapshot may only texture the old Open geometry at the
        // same capture extent. The guest's drawn checkpoint remains valid even
        // when there is no compatible old geometry to raster while Close waits.
        if (worker.closing_requested && w.has_commit &&
            (frame.width != w.committed.frame.width || frame.height != w.committed.frame.height ||
                frame.scale != w.committed.frame.scale))
            w.has_commit = false;
        const auto cutoff = worker.lease ? worker.lease.sample_ready() : 0;
        auto selected = worker.lease && !worker.closing_requested ? worker.lease.select(cutoff)
                                                                  : wasm::WindowWorkerPool::Pin{};
        if (selected) {
            const auto serial = selected.serial();
            const auto &receipt = worker.receipts[serial % worker.receipts.size()];
            if (receipt.serial != serial) return reject("worker result has no authorized frame");
            if (serial > worker.seen_serial) {
                worker.seen_serial = serial;
                worker.progress = std::chrono::steady_clock::now();
            }
            if (selected.status() == wasm::WorkerStatus::Complete) {
                worker.completed = true;
                worker.pending_authorization = false;
                worker.motion_backlog.clear();
                w.has_commit = false;
                worker.pin = {};
                worker.lease.cancel();
                return WindowProjectStatus::Complete;
            }
            const bool motion = input.event == HYPRIMATE_MOVE || input.event == HYPRIMATE_RESIZE;
            if (motion && !self.owner->package.window_lifecycle->normalized_worker() &&
                !motion_pose_current(input.tick,
                    receipt.frame.tick,
                    receipt.frame.window_capture,
                    input.capture,
                    input.event == HYPRIMATE_RESIZE))
                return w.has_commit ? WindowProjectStatus::Committed
                                    : WindowProjectStatus::Awaiting;
            if (input.event == HYPRIMATE_OPEN) {
                if (selected.packet().pose.progress == 0) return WindowProjectStatus::Awaiting;
                worker.open_ready = true;
            }
            // Empty indexed Open packets represent transparent preparation, not
            // a visible pose. Keep authorizing work without promoting them.
            if (input.event == HYPRIMATE_OPEN && !w.has_commit) {
                const auto &outputs =
                    self.owner->package.passes[self.owner->package.window_lifecycle->project_pass()]
                        .outputs;
                bool indexed = false, empty = true;
                for (std::size_t slot = 0; slot < outputs.size(); ++slot) {
                    if (outputs[slot].kind == ResourceKind::MeshIndices) {
                        indexed = true;
                        empty &= selected.output(slot).empty();
                    }
                }
                if (indexed && empty) return WindowProjectStatus::Awaiting;
            }
            if (serial != worker.committed_serial) {
                worker.pin = std::move(selected);
                if (!self.stage_window_pose(
                        input, receipt.frame, worker.pin.packet().pose, error)) {
                    self.cancel_window_worker();
                    return WindowProjectStatus::Error;
                }
                return WindowProjectStatus::Staged;
            }
        }
        // Pose bounds, clip, and vertex streams share the same capture-local
        // coordinates. The independently authorized current source places them.
        if (w.has_commit) return WindowProjectStatus::Committed;
        return WindowProjectStatus::Awaiting;
    }

    bool Instance::authorize_worker_window(std::uint64_t expected_tick,
        wasm::WindowWorkerPool &pool,
        std::string &error,
        std::uint64_t source_token,
        std::uint8_t source_declarations,
        bool *source_queued) {
        error.clear();
        if (source_queued) *source_queued = false;
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu ||
            !m_impl->cpu->window || !m_impl->owner->package.window_lifecycle->worker_version)
            return fail(error, "no usable worker window lifecycle instance");
        auto &self = *m_impl;
        auto &w = *self.cpu->window;
        auto &worker = *w.worker;
        const auto reject = [&](const char *message) {
            self.faulted = true;
            self.cancel_window_worker();
            return fail(error, message);
        };
        if (expected_tick && worker.authorized_tick == expected_tick)
            return fail(error, "worker tick already authorized");
        if (!worker.pending_authorization || expected_tick != w.accepted_tick ||
            expected_tick != worker.pending.tick || worker.completed)
            return reject("stale worker authorization");
        if (worker.lease && !worker.lease.live()) return reject("worker lease revoked");
        worker.pending_authorization = false;
        const auto now = std::chrono::steady_clock::now();
        if (worker.lease &&
            (worker.lease.failed() || (!worker.closing_requested &&
                                          now - worker.progress > std::chrono::milliseconds(250))))
            return reject("worker window made no progress or failed");
        const auto &profile = *self.owner->package.window_lifecycle;
        if (profile.normalized_worker() && w.observation.delta_s > 0.05)
            return reject("worker ADVANCE exceeds maximum delta");
        if (!worker.lease) {
            std::array<HyprimateParameterV1, wasm::WindowWorkerMaxParameters> parameters{};
            if (w.bank.size() > parameters.size())
                return reject("worker parameter bank exceeds limit");
            for (std::size_t i = 0; i < w.bank.size(); ++i)
                parameters[i] = encode_window_parameter(w.bank[i]);
            const auto &outputs = self.owner->package.passes[profile.project_pass()].outputs;
            std::array<wasm::WorkerOutputSpec, wasm::WorkerMaxOutputs> specs{};
            for (std::size_t i = 0; i < outputs.size(); ++i) {
                const auto ref = outputs[i];
                if (ref.kind == ResourceKind::MeshIndices) {
                    const auto &mesh = self.owner->package.meshes[ref.index];
                    const auto &stream = *mesh.index_stream;
                    specs[i] = {stream.format == IndexFormat::U16 ? wasm::WorkerOutputFormat::U16
                                                                  : wasm::WorkerOutputFormat::U32,
                        static_cast<std::uint32_t>(stream.bytes()),
                        mesh.count};
                } else {
                    specs[i] = {wasm::WorkerOutputFormat::F32,
                        static_cast<std::uint32_t>(self.owner->package.buffers[ref.index].bytes),
                        0};
                }
            }
            std::array<wasm::WorkerContinuationSpec, wasm::WorkerMaxContinuations>
                continuation_specs{};
            const auto &continuations = self.owner->package.continuations;
            for (std::size_t i = 0; i < continuations.size(); ++i) {
                const auto &limits = continuations[i].limits;
                continuation_specs[i] = {limits.stride, limits.packet_records, limits.packet_bytes};
            }
            auto lease = pool.admit(self.owner->cpu_module,
                {parameters.data(), w.bank.size()},
                {specs.data(), outputs.size()},
                profile.worker_fuel_per_quantum.value_or(
                    profile.fuel_per_quantum.value_or(wasm::FuelPerTick)),
                profile.handoff_bytes.value_or(0),
                w.incoming_handoff.bytes,
                profile.continue_open_to_close,
                w.incoming_handoff.serial,
                w.observation.event == HYPRIMATE_MOVE || w.observation.event == HYPRIMATE_RESIZE ||
                    (profile.presentation_checkpoints && profile.handoff_bytes),
                profile.worker_obstacles ? &w.obstacles : nullptr,
                {continuation_specs.data(), continuations.size()});
            if (!lease) {
                self.faulted = true;
                return fail(error, "worker admission: " + std::string(lease.error()));
            }
            worker.lease = std::move(*lease);
            if (profile.presentation_checkpoints) worker.lease.set_presentation_serials(0, 0, 0);
            w.incoming_handoff = {};
            worker.progress = now;
            HyprimateWindowWorkerJobV1 begin{};
            begin.op = HYPRIMATE_WINDOW_WORKER_BEGIN;
            begin.serial = ++worker.serial;
            begin.observation = worker.pending;
            if (profile.worker_version == 3) begin.observation.delta_s = 0;
            if (begin.observation.event == HYPRIMATE_MOVE &&
                (begin.observation.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)) {
                std::copy(std::begin(begin.observation.motion_from_body),
                    std::end(begin.observation.motion_from_body),
                    std::begin(begin.observation.body));
                std::copy(std::begin(begin.observation.motion_from_capture),
                    std::end(begin.observation.motion_from_capture),
                    std::begin(begin.observation.capture));
            }
            const auto offered = worker.lease.offer(begin);
            if (offered != wasm::WindowWorkerPool::Offer::Accepted)
                return reject("worker BEGIN offer failed");
            if (profile.worker_version == 2 && std::getenv("HYPRIMATE_CLOTH_RESIZE_TRACE"))
                std::fprintf(stderr,
                    "[hyprimate] cloth resize offer BEGIN tick=%llu serial=%llu\n",
                    static_cast<unsigned long long>(expected_tick),
                    static_cast<unsigned long long>(begin.serial));
            worker.receipts[begin.serial % worker.receipts.size()] = {begin.serial, worker.frame};
        }
        if (worker.closing_requested) {
            std::array<HyprimateParameterV1, wasm::WindowWorkerMaxParameters> parameters{};
            if (w.bank.size() > parameters.size())
                return reject("worker parameter bank exceeds limit");
            for (std::size_t i = 0; i < w.bank.size(); ++i)
                parameters[i] = encode_window_parameter(w.bank[i]);
            HyprimateWindowWorkerJobV1 close{};
            close.op = HYPRIMATE_WINDOW_WORKER_ADVANCE;
            close.serial = ++worker.serial;
            close.observation = worker.pending;
            if (profile.worker_version == 3) close.observation.delta_s = 0;
            if (!worker.lease.continue_close(close,
                    {parameters.data(), w.bank.size()},
                    worker.accepted_serial,
                    profile.worker_obstacles ? &w.obstacles : nullptr))
                return reject("worker Open continuation failed");
            worker.receipts[close.serial % worker.receipts.size()] = {close.serial, worker.frame};
            worker.closing_requested = false;
            worker.open_preparation.reset();
            // The transition invocation is necessarily zero-delta. Keep this
            // Close observation's elapsed time for the following offers.
            worker.open_backlog = {};
            (void)worker.open_backlog.observe(w.observation.delta_s);
            worker.progress = now;
            worker.authorized_tick = expected_tick;
            return true;
        }
        const bool bounded_motion =
            profile.worker_version == 3 && profile.normalized_worker() &&
            self.owner->package.continuations.empty() &&
            (worker.pending.event == HYPRIMATE_MOVE || worker.pending.event == HYPRIMATE_RESIZE);
        if (bounded_motion) {
            // Match the lane's additional Resize identity check before a
            // superseded observation can be dropped without reaching the lane.
            const bool valid_resize_previous =
                worker.pending.event != HYPRIMATE_RESIZE ||
                worker.pending.previous_event == HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT ||
                worker.pending.previous_event == HYPRIMATE_RESIZE;
            if (worker.motion_backlog.count && !valid_resize_previous)
                return reject("invalid worker Resize previous event");

            using Offer = wasm::WindowWorkerPool::Offer;
            auto &backlog = worker.motion_backlog;
            const auto held =
                worker.pending.flags & (HYPRIMATE_WINDOW_MOVE_HELD | HYPRIMATE_WINDOW_RESIZE_HELD);
            const bool edge = held != backlog.held;
            const bool sample = worker.pending.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE;
            constexpr double DEFERRED_SLICE = 1.0 / 60.0;
            const auto defer = [&](WorkerWindowState::MotionAdvance &record) {
                record = {worker.pending,
                    worker.frame,
                    std::min(w.observation.delta_s, DEFERRED_SLICE),
                    edge};
            };
            const bool waiting = backlog.count != 0;
            bool retain_current = true;
            if (waiting && !edge) {
                auto &last = backlog.at(backlog.count - 1);
                if (!sample) {
                    // Stationary ticks must not erase an undelivered endpoint.
                    retain_current = false;
                } else if (!last.held_edge) {
                    defer(last);
                    retain_current = false;
                }
            }

            const auto *next = waiting ? &backlog.at(0) : nullptr;
            HyprimateWindowWorkerJobV1 advance{
                .op = HYPRIMATE_WINDOW_WORKER_ADVANCE,
                .reserved = 0,
                .serial = worker.serial + 1,
                .advance_s = next ? next->advance_s : w.observation.delta_s,
                .observation = next ? next->observation : worker.pending,
            };
            if (profile.worker_version == 3) advance.observation.delta_s = 0;
            const auto offered = worker.lease.offer(advance);
            if (offered == Offer::Retired && !worker.lease.failed()) {
                // COMPLETE may have been published after project sampled its cutoff.
                backlog.clear();
                worker.authorized_tick = expected_tick;
                return true;
            }
            if (offered == Offer::Accepted) {
                worker.serial = advance.serial;
                worker.receipts[advance.serial % worker.receipts.size()] = {
                    advance.serial, next ? next->frame : worker.frame};
                if (next)
                    backlog.pop();
                else
                    retain_current = false;
            } else if (offered != Offer::Full && offered != Offer::AdvanceLimit) {
                return reject("worker ADVANCE offer failed or exceeded queued motion limit");
            } else if (!valid_resize_previous) {
                return reject("invalid worker Resize previous event");
            }
            if (retain_current) {
                if (backlog.count == backlog.records.size())
                    return reject("worker motion backlog cannot preserve gesture order");
                defer(backlog.at(backlog.count++));
            }
            backlog.held = held;
            worker.authorized_tick = expected_tick;
            return true;
        }
        HyprimateWindowWorkerJobV1 advance{};
        advance.op = HYPRIMATE_WINDOW_WORKER_ADVANCE;
        advance.observation = worker.pending;
        if (profile.worker_version == 3) advance.observation.delta_s = 0;
        const bool open = worker.pending.event == HYPRIMATE_OPEN;
        const bool close = worker.pending.event == HYPRIMATE_CLOSE;
        if (open || close) {
            // Account each observation once, including while an offer is retried.
            const double dropped = worker.open_backlog.observe(w.observation.delta_s);
            if (dropped > 0) {
                self.stats.worker_dropped_seconds += dropped;
                ++self.stats.worker_overload_events;
                if (!worker.overload_reported) {
                    report_worker_overload();
                    worker.overload_reported = true;
                }
            }
        }
        if ((close || (open && worker.open_ready)) && !worker.open_preparation) {
            constexpr double OPEN_SLICE = WorkerAdvanceBacklog::Slice;
            std::array<HyprimateWindowWorkerJobV1, 12> batch;
            std::size_t count = 0;
            double remaining = worker.open_backlog.seconds;
            do {
                advance.serial = worker.serial + count + 1;
                advance.advance_s = std::min(remaining, OPEN_SLICE);
                batch[count++] = advance;
                remaining = std::max(0.0, remaining - advance.advance_s);
                if (remaining < 1e-12) remaining = 0;
            } while (remaining > 0 && count < batch.size());
            const auto offered = worker.lease.offer_batch(
                {batch.data(), count}, {source_token, source_declarations});
            if (source_queued && source_token && offered.accepted) *source_queued = true;
            if (offered.result == wasm::WindowWorkerPool::Offer::Retired &&
                !worker.lease.failed()) {
                worker.authorized_tick = expected_tick;
                return true;
            }
            if (offered.result != wasm::WindowWorkerPool::Offer::Accepted &&
                offered.result != wasm::WindowWorkerPool::Offer::Full &&
                offered.result != wasm::WindowWorkerPool::Offer::AdvanceLimit)
                return reject("worker Open batch offer failed");
            for (std::size_t i = 0; i < offered.accepted; ++i) {
                worker.serial = batch[i].serial;
                worker.receipts[worker.serial % worker.receipts.size()] = {
                    worker.serial, worker.frame};
                worker.open_backlog.accepted(batch[i].advance_s);
            }
            if (worker.open_backlog.seconds < 1e-12) worker.open_backlog.seconds = 0;
            static const bool trace_timing =
                std::getenv("HYPRIMATE_WORKER_TIMING_TRACE") != nullptr;
            if (trace_timing) {
                double accepted = 0;
                for (std::size_t i = 0; i < offered.accepted; ++i) accepted += batch[i].advance_s;
                std::fprintf(stderr,
                    "[hyprimate] worker-advance tick=%llu elapsed=%.9g accepted=%.9g debt=%.9g "
                    "jobs=%zu requested=%zu result=%u source=%llu\n",
                    static_cast<unsigned long long>(expected_tick),
                    w.observation.delta_s,
                    accepted,
                    worker.open_backlog.seconds,
                    offered.accepted,
                    count,
                    static_cast<unsigned>(offered.result),
                    static_cast<unsigned long long>(source_token));
            }
        } else {
            advance.serial = worker.serial + 1;
            if (open && !worker.open_preparation)
                worker.open_preparation.emplace(worker.pending,
                    worker.frame,
                    std::min(worker.open_backlog.seconds, WorkerAdvanceBacklog::PreparationSlice));
            if (worker.open_preparation) {
                advance.observation = worker.open_preparation->observation;
                advance.advance_s = worker.open_preparation->advance_s;
            } else {
                advance.advance_s = std::min(w.observation.delta_s, 0.05);
            }
            const bool same_sample =
                !worker.open_preparation ||
                worker.open_preparation->observation.tick == worker.pending.tick;
            const auto offered = worker.lease.offer(advance,
                true,
                same_sample ? wasm::WorkerSourceReservation{source_token, source_declarations}
                            : wasm::WorkerSourceReservation{});
            if (source_queued && source_token && same_sample &&
                offered == wasm::WindowWorkerPool::Offer::Accepted)
                *source_queued = true;
            if (offered == wasm::WindowWorkerPool::Offer::Retired && !worker.lease.failed()) {
                worker.authorized_tick = expected_tick;
                return true;
            }
            if ((open || close) && (offered == wasm::WindowWorkerPool::Offer::Full ||
                                       offered == wasm::WindowWorkerPool::Offer::AdvanceLimit)) {
                worker.authorized_tick = expected_tick;
                return true;
            }
            if (offered != wasm::WindowWorkerPool::Offer::Accepted)
                return reject("worker ADVANCE offer failed or exceeded queued motion limit");
            worker.serial = advance.serial;
            if (worker.open_preparation) {
                worker.receipts[advance.serial % worker.receipts.size()] = {
                    advance.serial, worker.open_preparation->frame};
                worker.open_backlog.accepted(advance.advance_s);
                worker.open_preparation.reset();
            } else {
                worker.receipts[advance.serial % worker.receipts.size()] = {
                    advance.serial, worker.frame};
            }
        }
        worker.authorized_tick = expected_tick;
        return true;
    }

    bool Instance::Impl::window_worker_owner_authorized(
        std::uint64_t expected_tick) const noexcept {
        if (!owner->package.window_lifecycle->worker_version) return true;
        const auto &w = *cpu->window;
        return w.worker && w.worker->authorized_tick == expected_tick &&
               w.accepted_tick == expected_tick && w.worker->lease.live() &&
               !w.worker->lease.failed();
    }
    bool Instance::stage_worker_continuations(ContinuationIngress &ingress, std::string &error) {
        error.clear();
        if (!m_impl || m_impl->faulted || !m_impl->owner->armed || !m_impl->cpu ||
            !m_impl->cpu->window || !m_impl->cpu->window->worker ||
            m_impl->owner->package.continuations.empty() || ingress.count || !ingress.window ||
            !ingress.sample.model_frame || !std::isfinite(ingress.progress) ||
            ingress.progress < 0 || ingress.progress > 1)
            return fail(error, "invalid worker continuation ingress");
        const auto retained = m_impl;
        auto &self = *retained;
        auto &window = *self.cpu->window;
        auto &worker = *window.worker;
        if (!window.has_stage || !worker.pin ||
            !self.window_worker_owner_authorized(window.accepted_tick))
            return fail(error, "worker continuation has no live selected authorization");
        const auto token = worker.pin.packet().source_token;
        const auto claim =
            token ? ingress.host.take_worker_sample(ingress.handle, token, ingress.sample)
                  : std::nullopt;
        if (claim) {
            ingress.producer = claim->reservation.producer;
            ingress.revision = claim->reservation.revision;
            ingress.sample = claim->sample;
            ingress.window = claim->window;
            ingress.progress = claim->progress;
            ingress.event_seed = claim->event_seed;
            ingress.reserved_declarations = claim->reservation.declarations;
            ingress.source_token = token;
        } else {
            ingress.reserved_declarations = 0;
        }
        struct Adoption {
            ContinuationIngress &ingress;
            std::uint8_t declaration;
            std::shared_ptr<animation::PublicationReceipt> receipt;
            std::uint64_t correlation;
            bool reserved;
        };
        const auto adopt = [](void *opaque,
                               std::uint16_t count,
                               animation::ReservedBlock &&input,
                               animation::ReservedBlock &recycled) noexcept {
            auto &call = *static_cast<Adoption *>(opaque);
            auto &ingress = call.ingress;
            if (!call.reserved) {
                recycled = std::move(input);
                call.receipt->finish(call.correlation, animation::PublicationResult::Rejected);
                return true;
            }
            auto staged = ingress.host.adopt_staged(ingress.handle,
                ingress.producer,
                call.declaration,
                ingress.revision,
                ingress.sample,
                count,
                std::move(input),
                recycled,
                ingress.window,
                ingress.progress,
                ingress.source_token);
            if (!staged) {
                if (!call.correlation) return false;
                call.receipt->finish(call.correlation, animation::PublicationResult::Rejected);
                return true;
            }
            if (call.correlation &&
                !ingress.host.bind_publication_receipt(*staged, call.receipt, call.correlation)) {
                ingress.host.discard_staged(*staged);
                call.receipt->finish(call.correlation, animation::PublicationResult::Rejected);
                return true;
            }
            ingress.staged[ingress.count++] = *staged;
            return true;
        };
        for (std::size_t i = 0; i < self.owner->package.continuations.size(); ++i) {
            if (!worker.pin.packet().continuations[i].bytes) continue;
            if ((i >= 8 || !(ingress.reserved_declarations & (1U << i))) &&
                !worker.pin.packet().continuations[i].correlation)
                continue;
            if (ingress.count >= ingress.staged.size()) {
                error = "worker continuation result capacity exceeded";
                break;
            }
            Adoption call{ingress,
                static_cast<std::uint8_t>(i),
                worker.lease.publication_receipt(i),
                worker.pin.packet().continuations[i].correlation,
                i < 8 && bool(ingress.reserved_declarations & (1U << i))};
            if (!worker.lease.exchange_continuation(worker.pin, i, adopt, &call) ||
                m_impl != retained || !self.owner->armed || self.faulted) {
                error = "worker continuation exchange rejected";
                break;
            }
        }
        if (token) ingress.host.cancel_worker_sample(ingress.handle, token);
        if (!error.empty()) {
            while (ingress.count) ingress.host.discard_staged(ingress.staged[--ingress.count]);
            self.faulted = true;
            self.cancel_window_worker();
            return false;
        }
        return true;
    }

    void Instance::Impl::commit_window_worker() noexcept {
        // This consumes the selected packet after a private scratch raster.
        // Scene acceptance is a separate, explicit serial gate.
        if (!owner->package.window_lifecycle->worker_version) return;
        auto &worker = *cpu->window->worker;
        if (!worker.pin) return;
        worker.committed_serial = worker.pin.serial();
        if (owner->package.window_lifecycle->presentation_checkpoints) {
            // A private owner raster may never qualify for a presentation
            // receipt. Keep every still-selectable checkpoint, but allow the
            // guest to discard older scratch-only draws even before the host
            // admits this draw to the presentation tracker.
            const auto *confirmed = worker.presentation.select_continuation();
            const auto floor = worker.presentation.retain_from_serial();
            worker.lease.set_presentation_serials(confirmed ? confirmed->serial : 0,
                0,
                floor ? std::min(floor, worker.committed_serial) : worker.committed_serial);
        }
        worker.pin = {};
        worker.lease.acknowledge(worker.committed_serial);
    }

    void Instance::Impl::cancel_window_worker() noexcept {
        if (!cpu || !cpu->window || !owner->package.window_lifecycle->worker_version) return;
        cpu->window->staged_handoff = {};
        cpu->window->committed_handoff = {};
        cpu->window->scene_handoff = {};
        cpu->window->incoming_handoff = {};
        cpu->window->handoff_receipts = {};
        auto &worker = *cpu->window->worker;
        worker.pending_authorization = false;
        worker.authorized_tick = 0;
        worker.motion_backlog.clear();
        worker.pin = {};
        worker.lease.cancel();
    }

    WindowHandoff Instance::retire_window_worker_for_close(std::uint64_t accepted_serial) noexcept {
        // A retained Impl can be executing a host continuation callback with
        // live borrows into the CPU state that retirement would destroy.
        if (!accepted_serial || !m_impl || m_impl.use_count() != 1 || !m_impl->armed ||
            !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu || !m_impl->cpu->window)
            return {};
        auto &instance = *m_impl;
        const auto &program = *instance.owner;
        const auto &package = program.package;
        const auto &profile = *package.window_lifecycle;
        auto &window = *instance.cpu->window;
        const auto &worker = window.worker;
        const auto event = window.committed.frame.event;
        if (profile.worker_version != 3 || !profile.handoff_bytes || !window.has_commit ||
            (event != Event::Move && event != Event::Resize) || !worker || worker->completed ||
            worker->closing_requested || !worker->lease.live() || worker->lease.failed() ||
            worker->committed_serial != accepted_serial ||
            worker->accepted_serial != accepted_serial ||
            window.committed_handoff.serial != accepted_serial ||
            window.committed_handoff.bytes.size() != *profile.handoff_bytes)
            return {};

        // No prior source pixels may survive in this instance. A single native
        // pass to the borrowed target leaves only CPU-authored mesh/block data
        // and immutable package assets; no private color/depth or compute state.
        const auto raster = profile.raster_begin();
        if (package.passes.size() != raster + 1 || program.compute_device || program.has_feedback ||
            program.uses_destination ||
            std::ranges::any_of(
                package.textures, [](const Texture &texture) { return texture.image.empty(); }))
            return {};
        const auto &pass = package.passes[raster];
        if (pass.phase != Phase::Render || !pass.cpu.empty() || pass.compute ||
            !pass.kernel.empty() || pass.transform_feedback || pass.iterations != 1 ||
            pass.depth_test != DepthTest::Disabled ||
            pass.workspace_items != WorkspaceItems::None || pass.outputs.size() != 1 ||
            pass.outputs.front().kind != ResourceKind::Output)
            return {};

        auto handoff = std::move(window.committed_handoff);
        instance.cancel_window_worker();
        instance.retired_window.emplace(Impl::RetiredWindowRaster{
            accepted_serial, window.committed, std::move(window.committed_values)});
        instance.cpu.reset();
        return handoff;
    }

    bool Instance::Impl::stage_window_pose(const HyprimateWindowObservationV1 &input,
        const Frame &frame,
        const HyprimateWindowPoseResultV1 &pose,
        std::string &error) {
        auto &self = *this;
        auto &w = *cpu->window;
        const auto &package = owner->package;
        const auto &profile = *package.window_lifecycle;
        const auto &outputs = package.passes[profile.project_pass()].outputs;
        if (profile.normalized_worker() && pose.flags) {
            self.faulted = true;
            return fail(error, "normalized worker cannot clip its pose");
        }
        const bool worker = profile.worker_version.has_value();
        if (!pose_ok(pose) ||
            (worker && (!w.worker->pin || w.worker->pin.packet().output_count != outputs.size()))) {
            self.faulted = true;
            return fail(error, "invalid window pose result");
        }
        if (worker && (pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT))
            ++self.stats.worker_clipped_poses;
        std::array<std::uint64_t, MAX_BUFFERS> required{};
        std::array<bool, MAX_BUFFERS> indexed_worker_vertices{};
        std::array<unsigned, MAX_MESHES> index_counts{};
        std::array<std::uint32_t, MAX_MESHES> max_indices{};
        if (worker) {
            const auto &packet = w.worker->pin.packet();
            for (std::size_t slot = 0; slot < outputs.size(); ++slot) {
                const auto ref = outputs[slot];
                if (ref.kind != ResourceKind::MeshIndices) continue;
                const auto &mesh = package.meshes[ref.index];
                const auto bytes = w.worker->pin.output(slot).size();
                const auto width = mesh.index_stream->element_bytes();
                if (bytes > mesh.index_stream->bytes() || bytes % width ||
                    (bytes && packet.outputs[slot].max_index >= mesh.count)) {
                    self.faulted = true;
                    return fail(error, "invalid staged mesh index output");
                }
                index_counts[ref.index] = static_cast<unsigned>(bytes / width);
                max_indices[ref.index] = packet.outputs[slot].max_index;
            }
        }
        for (std::size_t i = profile.raster_begin(); i < package.passes.size(); ++i) {
            const auto &pass = package.passes[i];
            if (pass.phase != Phase::Render) continue;
            const auto &compiled = self.owner->passes[i];
            if (const auto *mesh = pass_mesh(package, pass)) {
                const auto capacity = mesh->index_stream ? mesh->index_stream->capacity
                                      : mesh->indices.empty()
                                          ? mesh->count
                                          : static_cast<unsigned>(mesh->indices.size());
                const auto count =
                    mesh->index_stream && worker ? index_counts[pass.mesh]
                    : mesh->drawCountParameter < 0
                        ? capacity
                        : static_cast<unsigned>(self.cpu->values[mesh->drawCountParameter].integer);
                const auto instances =
                    mesh->drawInstancesParameter < 0
                        ? mesh->instances
                        : static_cast<unsigned>(
                              self.cpu->values[mesh->drawInstancesParameter].integer);
                if (count > capacity || instances > mesh->instances ||
                    (mesh->drawCountParameter >= 0 && count &&
                        (mesh->indices.empty()
                                ? mesh->primitive != Primitive::Triangles || count % 3 != 0
                                : count != capacity && (mesh->primitive != Primitive::Triangles ||
                                                           count % 3 != 0)))) {
                    self.faulted = true;
                    return fail(error, "invalid window mesh draw count");
                }
                const bool has_draw = count && instances;
                const bool v3_indexed =
                    profile.worker_version == 3 && mesh->index_stream.has_value();
                if (!has_draw && !v3_indexed) continue;
                for (const auto &attr : mesh->attributes) {
                    if (!(compiled.active_attributes & (std::uint32_t{1} << attr.location)))
                        continue;
                    if (v3_indexed && !attr.divisor)
                        indexed_worker_vertices[attr.buffer.index] = true;
                    if (!has_draw) continue;
                    const auto last = attr.divisor ? (instances - 1) / attr.divisor
                                      : mesh->index_stream && worker ? max_indices[pass.mesh]
                                      : mesh->indices.empty()        ? count - 1
                                      : mesh->drawCountParameter >= 0
                                          ? self.owner->prefix_max_indices[pass.mesh][count - 1]
                                          : self.owner->max_indices[pass.mesh];
                    const auto end = std::uint64_t{attr.offset} +
                                     std::uint64_t{last} * attr.stride +
                                     std::uint64_t{attr.components} * sizeof(float);
                    auto &bytes = required[attr.buffer.index];
                    bytes = std::max(bytes, end);
                }
                if (!has_draw) continue;  // No vertex or uniform-block reads.
            }
            // Reflected std140 block sizes include padding, all of which must be
            // staged as finite float lanes before this render can read the buffer.
            for (unsigned j = 0; j < compiled.block_count; ++j) {
                const auto &block = compiled.blocks[j];
                auto &bytes = required[block.buffer.index];
                bytes = std::max(bytes, static_cast<std::uint64_t>(block.bytes));
            }
        }
        const auto finite =
            [](void *, std::span<const std::byte> bytes) -> std::expected<void, std::string> {
            for (std::size_t at = 0; at < bytes.size(); at += sizeof(float)) {
                float value;
                std::memcpy(&value, bytes.data() + at, sizeof value);
                if (!std::isfinite(value)) return std::unexpected("nonfinite staged float data");
            }
            return {};
        };
        for (std::size_t slot = 0; slot < outputs.size(); ++slot) {
            if (outputs[slot].kind == ResourceKind::MeshIndices) continue;
            const auto range = w.ranges[slot];
            const auto bytes = worker ? w.worker->pin.output(slot) : std::span<const std::byte>{};
            const auto size = worker ? bytes.size() : range.bytes;
            const bool excess_coverage =
                profile.normalized_worker() || indexed_worker_vertices[outputs[slot].index];
            if ((excess_coverage ? size < required[outputs[slot].index]
                                 : required[outputs[slot].index] != size) ||
                (!worker && !range.bytes && range.offset)) {
                self.faulted = true;
                return fail(error, "staged output does not match active mesh and block coverage");
            }
            if (!worker) {
                if (const auto checked = self.cpu->instance.with_read_range(
                        range.offset, range.bytes, finite, nullptr);
                    !checked) {
                    self.faulted = true;
                    return fail(error, "invalid staged output: " + checked.error());
                }
            }
        }
        if (worker) w.staged_index_counts = index_counts;
        w.staged_capture_pixels = {input.capture[2] * input.scale, input.capture[3] * input.scale};
        w.staged = {input.tick, pose, frame};
        w.staged.frame.progress = pose.progress;
        w.staged_values = self.cpu->values;
        w.has_stage = true;
        ++self.stats.update_passes;
        return true;
    }

    bool Instance::Impl::upload_window(std::string &error) {
        auto &w = *cpu->window;
        const auto &profile = *owner->package.window_lifecycle;
        const auto &outputs = owner->package.passes[profile.project_pass()].outputs;
        struct Upload {
            Impl &self;
            GLuint buffer;
            std::string &error;
        };
        const auto upload =
            [](void *opaque, std::span<const std::byte> bytes) -> std::expected<void, std::string> {
            auto &c = *static_cast<Upload *>(opaque);
            const auto previous = static_cast<GLuint>(integer(GL_COPY_WRITE_BUFFER_BINDING));
            glBindBuffer(GL_COPY_WRITE_BUFFER, c.buffer);
            glBufferSubData(
                GL_COPY_WRITE_BUFFER, 0, static_cast<GLsizeiptr>(bytes.size()), bytes.data());
            glBindBuffer(GL_COPY_WRITE_BUFFER, previous);
            if (!gl_ok(c.error, "uploading staged window buffer")) return std::unexpected(c.error);
            c.self.stats.upload_bytes += bytes.size();
            return {};
        };
        for (std::size_t slot = 0; slot < outputs.size(); ++slot) {
            const auto ref = outputs[slot];
            Upload call{*this,
                ref.kind == ResourceKind::MeshIndices ? vaos[ref.index].index_stream : buffer(ref),
                error};
            if (profile.worker_version) {
                const auto bytes = w.worker->pin.output(slot);
                if (!bytes.empty()) {
                    if (auto done = upload(&call, bytes); !done)
                        return fail(error, "window buffer upload: " + done.error());
                }
            } else {
                const auto range = w.ranges[slot];
                if (!range.bytes) continue;
                if (auto done =
                        cpu->instance.with_read_range(range.offset, range.bytes, upload, &call);
                    !done)
                    return fail(error, "window buffer upload: " + done.error());
            }
        }
        return true;
    }
}  // namespace hyprimate::shader
#else
namespace hyprimate::shader {
    const HyprimateWindowObservationV1 *Instance::capture_model_observation() const noexcept {
        return nullptr;
    }
    const WindowPose *Instance::capture_pose() const noexcept {
        return nullptr;
    }
    void Instance::discard_capture() noexcept {
        if (m_impl) m_impl->capture_lane.reset();
    }
    bool Instance::project_capture(
        const HyprimateWindowObservationV1 &, const Frame &, std::string &error) {
        error = "this build does not enable the WASM effect runtime";
        return false;
    }
    WindowHandoff Instance::retire_window_worker_for_close(std::uint64_t) noexcept {
        return {};
    }
    bool Instance::set_window_obstacles(const HyprimateWindowWorkerObstaclesV3 &) {
        return false;
    }
    bool Instance::observe_window_with_output_layout(const HyprimateWindowObservationV1 &,
        const Values &,
        HyprimateWindowStepResultV1 &,
        std::string &error,
        const HyprimateWindowOutputLayoutV1 &,
        std::uint32_t) {
        error = "this build does not enable the WASM effect runtime";
        return false;
    }
    bool Instance::observe_window_with_continuations(const HyprimateWindowObservationV1 &,
        const Values &,
        HyprimateWindowStepResultV1 &,
        ContinuationIngress &,
        std::string &error,
        std::uint32_t,
        const HyprimateWindowOutputLayoutV1 *) {
        error = "this build does not enable the WASM effect runtime";
        return false;
    }
    bool Instance::project_window_with_continuations(const HyprimateWindowObservationV1 &,
        const Frame &,
        ContinuationIngress &,
        std::string &error) {
        error = "this build does not enable the WASM effect runtime";
        return false;
    }
    bool Instance::stage_worker_continuations(ContinuationIngress &, std::string &error) {
        error = "this build does not enable the WASM effect runtime";
        return false;
    }
}  // namespace hyprimate::shader
#endif
