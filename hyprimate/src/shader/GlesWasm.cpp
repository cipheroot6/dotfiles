#include "GlesRuntimePrivate.hpp"

#include <bit>
#include <cmath>
#include <cstring>

#include "../../examples/shaders/hyprimate_wasm_v1.h"

namespace hyprimate::shader {
    using namespace gles_detail;

    namespace {
        static_assert(std::endian::native == std::endian::little);
        static_assert(sizeof(HyprimateFrameV1) == wasm::FrameBytes);
        static_assert(sizeof(HyprimateParameterV1) == wasm::ParameterBytes);
        static_assert(sizeof(HyprimateOutputV1) == wasm::OutputInfoBytes);
        static_assert(MAX_TEXTURES < 32);

        std::uint32_t event_code(Event event) {
            switch (event) {
                case Event::Open: return HYPRIMATE_OPEN;
                case Event::Close: return HYPRIMATE_CLOSE;
                case Event::Move: return HYPRIMATE_MOVE;
                case Event::Resize: return HYPRIMATE_RESIZE;
                case Event::Workspace: return HYPRIMATE_WORKSPACE;
                case Event::Wallpaper: return HYPRIMATE_WALLPAPER;
            }
            std::unreachable();
        }

        std::uint32_t type_code(ValueType type) {
            switch (type) {
                case ValueType::Float: return HYPRIMATE_FLOAT;
                case ValueType::Int: return HYPRIMATE_INT;
                case ValueType::Bool: return HYPRIMATE_BOOL;
                case ValueType::Vec2: return HYPRIMATE_VEC2;
                case ValueType::Vec3: return HYPRIMATE_VEC3;
                case ValueType::Vec4: return HYPRIMATE_VEC4;
            }
            std::unreachable();
        }

        std::uint32_t scalar_code(compute::Element type) {
            switch (type) {
                case compute::Element::Float: return HYPRIMATE_F32;
                case compute::Element::Int: return HYPRIMATE_I32;
                case compute::Element::Uint: return HYPRIMATE_U32;
            }
            std::unreachable();
        }

        unsigned lanes(ValueType type) {
            switch (type) {
                case ValueType::Vec2: return 2;
                case ValueType::Vec3: return 3;
                case ValueType::Vec4: return 4;
                default: return 1;
            }
        }

        HyprimateParameterV1 encode(const Value &value) {
            HyprimateParameterV1 wire{.type = type_code(value.type), .reserved = 0, .words = {}};
            if (value.type == ValueType::Int || value.type == ValueType::Bool)
                wire.words[0] = std::bit_cast<std::uint32_t>(value.integer);
            else
                for (unsigned i = 0; i < lanes(value.type); ++i)
                    wire.words[i] = std::bit_cast<std::uint32_t>(value.numbers[i]);
            return wire;
        }

        bool decode(const HyprimateParameterV1 &wire, const Parameter &parameter, Value &value) {
            const auto type = parameter.initial.type;
            if (wire.type != type_code(type) || wire.reserved != 0) return false;
            const auto n = lanes(type);
            for (unsigned i = n; i < 4; ++i)
                if (wire.words[i] != 0) return false;
            const auto in_range = [&](double x) {
                return std::isfinite(x) && x >= parameter.minimum && x <= parameter.maximum;
            };
            Value result{.type = type};
            if (type == ValueType::Int || type == ValueType::Bool) {
                result.integer = std::bit_cast<std::int32_t>(wire.words[0]);
                if (type == ValueType::Bool ? (result.integer != 0 && result.integer != 1) :
                        !in_range(result.integer)) return false;
            } else {
                for (unsigned i = 0; i < n; ++i) {
                    result.numbers[i] = std::bit_cast<float>(wire.words[i]);
                    if (!in_range(result.numbers[i])) return false;
                }
            }
            value = result;
            return true;
        }
    } // namespace
    HyprimateParameterV1 encode_window_parameter(const Value &value) { return encode(value); }
    bool decode_window_parameter(const HyprimateParameterV1 &wire, const Parameter &parameter, Value &value) {
        return decode(wire, parameter, value);
    }


    bool Instance::Impl::initialize_cpu(std::string &error) {
        auto prepared = std::make_unique<CpuState>();
        const bool worker = !continuation && owner->package.window_lifecycle &&
            owner->package.window_lifecycle->worker_version;
        if (!worker) {
            auto ready = continuation ? prepared->instance.initialize_continuation(*owner->cpu_module) :
                prepared->instance.initialize(*owner->cpu_module);
            if (!ready) return fail(error, "WASM instance: " + ready.error());
        }
        prepared->values = owner->values;
        if (owner->package.window_lifecycle && !continuation) {
            prepared->window = std::make_unique<WindowState>();
            if (worker) prepared->window->worker = std::make_unique<WorkerWindowState>();
            prepared->window->bank = owner->values;
            prepared->window->staged_values = owner->values;
            prepared->window->committed_values = owner->values;
        }
        cpu = std::move(prepared);
        return true;
    }

    bool Instance::Impl::run_cpu(std::size_t index, unsigned iteration, const Timing &time,
        std::string &error) {
        const auto &pass = owner->package.passes[index];
        struct Call {
            Impl &self;
            const Pass &pass;
            const Frame &frame;
            unsigned iteration;
            std::string &error;
            std::uint32_t uploaded = 0;
            wasm::Host fallback = nullptr;
        } call{*this, pass, time.frame, iteration, error};
        const auto callback = [](void *opaque, wasm::Operation op, std::uint32_t slot,
                                  std::span<std::byte> data) -> std::int32_t {
            auto &call = *static_cast<Call *>(opaque);
            auto &self = call.self;
            const auto reject = [&](const char *message) {
                call.error = message;
                return -1;
            };
            switch (op) {
                case wasm::Operation::Frame: {
                    const auto &f = call.frame;
                    std::uint32_t flags = 0;
                    if (f.pointer_valid) flags |= HYPRIMATE_POINTER_VALID;
                    if (f.fullscreen) flags |= HYPRIMATE_FULLSCREEN;
                    if (f.held) flags |= HYPRIMATE_HELD;
                    if (f.settling) flags |= HYPRIMATE_SETTLING;
                    HyprimateFrameV1 wire{f.tick, f.seed, event_code(f.event), flags,
                        call.pass.phase == Phase::Initialize ? HYPRIMATE_INITIALIZE : HYPRIMATE_UPDATE,
                        call.iteration, call.pass.iterations,
                        f.progress, f.elapsed, f.delta, f.duration, f.width, f.height, f.scale,
                        f.direction, f.pointer_x, f.pointer_y, {}, {}, {}, 0};
                    std::ranges::copy(f.geometry, wire.geometry);
                    std::ranges::copy(f.previous_geometry, wire.previous_geometry);
                    std::ranges::copy(f.velocity, wire.velocity);
                    std::memcpy(data.data(), &wire, sizeof wire);
                    return 0;
                }
                case wasm::Operation::Parameter: {
                    if (slot >= self.cpu->values.size()) return reject("parameter index out of range");
                    const auto wire = encode(self.cpu->values[slot]);
                    std::memcpy(data.data(), &wire, sizeof wire);
                    return 0;
                }
                case wasm::Operation::SetParameter: {
                    if (slot >= call.pass.cpu_parameters.size()) return reject("undeclared parameter write");
                    HyprimateParameterV1 wire{};
                    std::memcpy(&wire, data.data(), sizeof wire);
                    const auto i = call.pass.cpu_parameters[slot];
                    if (!decode(wire, self.owner->package.parameters[i], self.cpu->values[i]))
                        return reject("invalid typed parameter value");
                    return 0;
                }
                case wasm::Operation::OutputInfo:
                case wasm::Operation::Upload:
                case wasm::Operation::UploadIndices: break;
                default: return reject("operation unavailable to legacy WASM");
            }
            if (slot >= call.pass.outputs.size()) return reject("undeclared output slot");
            const auto ref = call.pass.outputs[slot];
            const bool is_field = ref.kind == ResourceKind::Field;
            const bool is_indices = ref.kind == ResourceKind::MeshIndices;
            const auto field_bytes = [&] { return self.field(ref).layout().logical_bytes; };
            const auto bytes = is_indices ? self.owner->package.meshes[ref.index].index_stream->bytes() :
                is_field ? field_bytes() : self.owner->package.buffers[ref.index].bytes;
            if (op == wasm::Operation::OutputInfo) {
                HyprimateOutputV1 wire{is_indices ? HYPRIMATE_INDEX_STREAM :
                        is_field ? HYPRIMATE_FIELD : HYPRIMATE_BUFFER,
                    static_cast<std::uint32_t>(bytes), 0, 0, 0, 0};
                if (is_field) {
                    const auto desc = self.field(ref).descriptor();
                    wire.x = desc.domain.x;
                    wire.y = desc.domain.y;
                    wire.z = desc.domain.z;
                    wire.type = scalar_code(desc.type.scalar) | (desc.type.lanes << 8);
                }
                if (is_indices) {
                    const auto &mesh = self.owner->package.meshes[ref.index];
                    wire.x = mesh.count;
                    wire.y = mesh.index_stream->capacity;
                    wire.type = mesh.index_stream->element_bytes();
                }
                std::memcpy(data.data(), &wire, sizeof wire);
                return 0;
            }
            const auto mask = std::uint32_t{1} << slot;
            if ((call.uploaded & mask) != 0) return reject("output must be uploaded exactly once");
            if (is_indices) {
                if (op != wasm::Operation::UploadIndices)
                    return reject("mesh indices require upload_indices");
                const auto &mesh = self.owner->package.meshes[ref.index];
                const auto width = mesh.index_stream->element_bytes();
                if (data.size() > bytes || data.size() % width != 0)
                    return reject("invalid mesh index stream byte length");
                const auto valid_indices = [&]<typename T>() {
                    for (std::size_t at = 0; at < data.size(); at += sizeof(T)) {
                        T value;
                        std::memcpy(&value, data.data() + at, sizeof value);
                        if (value >= mesh.count) return false;
                    }
                    return true;
                };
                if (!(width == 2 ? valid_indices.template operator()<std::uint16_t>() :
                                  valid_indices.template operator()<std::uint32_t>()))
                    return reject("mesh index exceeds vertex count");
                if (!data.empty()) {
                    const auto previous = static_cast<GLuint>(integer(GL_COPY_WRITE_BUFFER_BINDING));
                    glBindBuffer(GL_COPY_WRITE_BUFFER, self.vaos[ref.index].index_stream);
                    glBufferSubData(GL_COPY_WRITE_BUFFER, 0,
                        static_cast<GLsizeiptr>(data.size()), data.data());
                    glBindBuffer(GL_COPY_WRITE_BUFFER, previous);
                    if (!gl_ok(call.error, "uploading WASM mesh indices")) return -1;
                }
                self.vaos[ref.index].index_count = static_cast<unsigned>(data.size() / width);
                self.stats.upload_bytes += data.size();
                call.uploaded |= mask;
                return 0;
            }
            if (op != wasm::Operation::Upload)
                return reject("upload_indices requires a mesh index stream");
            // Only exclusively instanced buffers with a coherent stride may use
            // an instance prefix. Preserve the existing vertex-prefix behavior.
            std::size_t vertex_stride = 0, instance_stride = 0;
            bool has_vertex = false, has_instance = false, coherent_instances = true;
            if (!is_field && self.continuation_state && self.continuation_state->updating)
                for (const auto &mesh : self.owner->package.meshes)
                    for (const auto &attribute : mesh.attributes)
                        if (attribute.buffer.kind == ResourceKind::Buffer && attribute.buffer.index == ref.index) {
                            if (attribute.divisor) {
                                has_instance = true;
                                if (!instance_stride) instance_stride = attribute.stride;
                                if (!attribute.stride || instance_stride != attribute.stride)
                                    coherent_instances = false;
                            } else {
                                has_vertex = true;
                                if (attribute.buffer == ref) vertex_stride = attribute.stride;
                            }
                        }
            if (has_instance && has_vertex) vertex_stride = 0;
            const bool instance_prefix = has_instance && !has_vertex && coherent_instances && instance_stride;
            if (vertex_stride) {
                if (data.size() > bytes || data.size() % vertex_stride)
                    return reject("output prefix must be whole vertices within the buffer");
                self.continuation_state->prefix_vertices = data.size() / vertex_stride;
                self.continuation_state->prefix_uploaded = true;
            } else if (instance_prefix) {
                if (data.size() > bytes || (data.size() != bytes && data.size() % instance_stride))
                    return reject("output prefix must be whole instances within the buffer");
                auto &prefix = self.continuation_state->instance_prefixes[ref.index];
                if (data.size() == bytes) prefix.reset();
                else prefix = data.size() / instance_stride;
            } else if (data.size() != bytes) {
                return reject("output must be uploaded in full exactly once");
            }
            const auto uploaded_bytes = vertex_stride || instance_prefix ? data.size() : bytes;
            if (is_field) {
                auto &device = *self.owner->compute_device;
                const auto before = device.statistics();
                const auto result = device.upload(self.field(ref), data);
                if (!result) {
                    call.error = result.error();
                    return -1;
                }
                if (!gl_ok(call.error, "uploading WASM field")) return -1;
                const auto after = device.statistics();
                self.compute_stats.upload_bytes += after.upload_bytes - before.upload_bytes;
                self.compute_stats.update_barriers += after.update_barriers - before.update_barriers;
                self.compute_stats.barriers += after.barriers - before.barriers;
            } else {
                const auto previous = static_cast<GLuint>(integer(GL_COPY_WRITE_BUFFER_BINDING));
                glBindBuffer(GL_COPY_WRITE_BUFFER, self.buffer(ref));
                if (uploaded_bytes)
                    glBufferSubData(GL_COPY_WRITE_BUFFER, 0, static_cast<GLsizeiptr>(uploaded_bytes), data.data());
                glBindBuffer(GL_COPY_WRITE_BUFFER, previous);
                if (!gl_ok(call.error, "uploading WASM buffer")) return -1;
            }
            self.stats.upload_bytes += uploaded_bytes;
            call.uploaded |= mask;
            return 0;
        };
        call.fallback = callback;
        const auto consumer_callback = [](void *opaque, wasm::Operation op, std::uint32_t slot,
            std::uint32_t, std::span<std::byte> data) -> std::int32_t {
            auto &call = *static_cast<Call *>(opaque);
            auto &state = *call.self.continuation_state;
            const auto &decl = call.self.owner->package.continuations[*call.self.continuation];
            const auto reject = [&](const char *message) { call.error = message; return -1; };
            if (op == wasm::Operation::ContinuationScreen) {
                std::memcpy(data.data(), &state.screen, sizeof state.screen);
                return 0;
            }
            if (op == wasm::Operation::ContinuationOutput) {
                std::memcpy(data.data(), &state.output, sizeof state.output);
                return 0;
            }
            if (op == wasm::Operation::ContinuationRecordCount) return static_cast<std::int32_t>(state.records);
            if (op == wasm::Operation::ContinuationNoticeCount) {
                if (state.unread_records) return reject("notices precede unread records");
                return static_cast<std::int32_t>(state.notices.size());
            }
            if (op == wasm::Operation::ContinuationReadNotices) {
                if (state.unread_records) return reject("notices precede unread records");
                const auto requested = data.size() / sizeof(HyprimateContinuationNoticeV1);
                if (slot > state.notices.size() || requested > state.notices.size() - slot)
                    return reject("continuation notice range exceeds intake");
                std::memcpy(data.data(), state.notices.data() + slot, data.size());
                for (std::size_t i = slot; i < slot + requested; ++i)
                    if (!state.notice_read[i]) { state.notice_read[i] = true; --state.unread_notices; }
                return 0;
            }
            if (op == wasm::Operation::ContinuationReadRecords || op == wasm::Operation::ContinuationRecordInfo) {
                const auto stride = decl.limits.stride;
                const auto requested = op == wasm::Operation::ContinuationRecordInfo ?
                    data.size() / sizeof(HyprimateContinuationRecordInfoV1) : data.size() / stride;
                if (slot > state.records || requested > state.records - slot)
                    return reject("continuation record range exceeds intake");
                std::size_t first = slot, remaining = requested, destination = 0;
                for (const auto &input : state.inputs) {
                    const auto count = input.records.size() / stride;
                    if (first >= count) { first -= count; continue; }
                    const auto copied = std::min(remaining, count - first);
                    if (op == wasm::Operation::ContinuationRecordInfo) {
                        const HyprimateContinuationRecordInfoV1 info{input.producer_token,
                            input.progress, input.scope_tag, {0, 0}};
                        for (std::size_t i = 0; i < copied; ++i)
                            std::memcpy(data.data() + (destination + i) * sizeof info, &info, sizeof info);
                    } else {
                        std::memcpy(data.data() + destination * stride, input.records.data() + first * stride,
                            copied * stride);
                    }
                    destination += copied; remaining -= copied; first = 0;
                    if (!remaining) {
                        if (op == wasm::Operation::ContinuationReadRecords)
                            for (std::size_t i = slot; i < slot + requested; ++i)
                                if (!state.record_read[i]) { state.record_read[i] = true; --state.unread_records; }
                        return 0;
                    }
                }
                return reject("continuation record range is incomplete");
            }
            if (op == wasm::Operation::ContinuationFrameResult) {
                if (state.unread_records || state.unread_notices)
                    return reject("continuation result precedes intake");
                if (state.result_written || data.size() < sizeof(state.result))
                    return reject("duplicate or truncated continuation result");
                HyprimateContinuationFrameResultV1 result{};
                std::memcpy(&result, data.data(), sizeof result);
                if (result.version != 1 || result.reserved || result.status > HYPRIMATE_CONTINUATION_COMPLETE ||
                    result.draw_count > decl.max_draws || result.draw_count > state.draws.size() ||
                    data.size() != sizeof result + result.draw_count * sizeof(HyprimateContinuationDrawV1))
                    return reject("invalid continuation result header");
                const auto valid_rect = [](const float *r) {
                    return std::isfinite(r[0]) && std::isfinite(r[1]) &&
                        std::isfinite(r[2]) && std::isfinite(r[3]) && r[2] >= 0 && r[3] >= 0 &&
                        std::isfinite(r[0] + r[2]) && std::isfinite(r[1] + r[3]);
                };
                if (!valid_rect(result.footprint) ||
                    (result.draw_count && (result.footprint[2] <= 0 || result.footprint[3] <= 0)))
                    return reject("invalid continuation footprint");
                for (std::size_t i = 0; i < result.draw_count; ++i) {
                    HyprimateContinuationDrawV1 draw{};
                    std::memcpy(&draw, data.data() + sizeof result + i * sizeof draw, sizeof draw);
                    if (draw.reserved || draw.placement > HYPRIMATE_CONTINUATION_POST_WINDOWS ||
                        !(decl.limits.placements & (std::uint64_t{1} << draw.placement)) ||
                        !draw.count || std::uint64_t{draw.first} + draw.count > INT32_MAX ||
                        (draw.placement == HYPRIMATE_CONTINUATION_UNDER_OWNER ? !draw.producer_token : draw.producer_token != 0) ||
                        !valid_rect(draw.clip) || draw.clip[2] <= 0 || draw.clip[3] <= 0)
                        return reject("invalid continuation draw");
                    if (state.prefix_uploaded && std::uint64_t{draw.first} + draw.count > state.prefix_vertices)
                        return reject("continuation draw exceeds the uploaded vertex prefix");
                    state.draws[i] = draw;
                }
                state.prefix_uploaded = false;
                state.prefix_vertices = 0;
                state.result = result;
                state.result_written = true;
                return 0;
            }
            if (op == wasm::Operation::Frame) return reject("legacy frame unavailable to continuation");
            return call.fallback(opaque, op, slot, data);
        };
        std::expected<void, std::string> executed;
        if (continuation) {
            const auto stride = owner->package.continuations[*continuation].limits.stride;
            const wasm::ContinuationInvocation invocation{wasm::ContinuationPhase::ConsumerUpdate,
                std::span(&stride, 1), static_cast<std::uint16_t>(owner->package.continuations[*continuation].max_draws)};
            executed = pass.phase == Phase::Update ?
                cpu->instance.run_continuation(owner->passes[index].cpu_function, consumer_callback, &call,
                    invocation, wasm_profile ? &wasm_stats : nullptr) :
                cpu->instance.run_window(owner->passes[index].cpu_function, consumer_callback, &call,
                    wasm_profile ? &wasm_stats : nullptr);
        } else {
            executed = cpu->instance.run(owner->passes[index].cpu_function, callback, &call,
                wasm_profile ? &wasm_stats : nullptr);
        }
        if (!executed) {
            error = pass.name + ": " + (error.empty() ? executed.error() : error);
            return false;
        }
        if (call.uploaded != (std::uint32_t{1} << pass.outputs.size()) - 1)
            return fail(error, pass.name + ": missing WASM output upload");
        for (const auto ref : pass.outputs) {
            if (ref.side != Side::Write) continue;
            if (ref.kind == ResourceKind::Field) fields[ref.index].read ^= 1U;
            else buffers[ref.index].read ^= 1U;
        }
        return true;
    }
} // namespace hyprimate::shader
