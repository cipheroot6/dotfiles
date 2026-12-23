#include "GlesRuntimePrivate.hpp"


#include "compute/Compute.hpp"
#include "perf/WorkerReceiptMarker.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
#include <cstdio>
#include <cstdlib>
#include <ctime>
#endif

namespace hyprimate::shader {
    using namespace gles_detail;







    namespace {
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        double thread_cpu_ms() noexcept {
            timespec value{};
            if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &value) != 0) return 0;
            return double(value.tv_sec) * 1000.0 + double(value.tv_nsec) / 1'000'000.0;
        }
#endif





        GLint attachment(GLenum point, GLenum parameter) {
            GLint value = 0;
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, point, parameter, &value);
            return value;
        }

        bool valid_source_uv(const std::array<float, 4> &r) {
            // Permit float rounding at the far edge of a host-computed rect.
            constexpr float ONE = 1.000001F;
            return std::ranges::all_of(r, [](float f) { return std::isfinite(f); }) &&
                   r[0] >= 0 && r[1] >= 0 && r[2] > 0 && r[3] > 0 && r[0] + r[2] <= ONE &&
                   r[1] + r[3] <= ONE;
        }
        constexpr GLenum PRIMITIVES_GENERATED_QUERY = 0x8C87;
        bool supports_primitives_generated_query() {
            const auto major = integer(GL_MAJOR_VERSION);
            const auto minor = integer(GL_MINOR_VERSION);
            if (major > 3 || (major == 3 && minor >= 2)) return true;
            const auto count = integer(GL_NUM_EXTENSIONS);
            for (GLint i = 0; i < count; ++i) {
                const auto *name = glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
                if (!name) continue;
                const std::string_view extension(reinterpret_cast<const char *>(name));
                if (extension == "GL_EXT_geometry_shader" || extension == "GL_OES_geometry_shader")
                    return true;
            }
            return false;
        }
        bool window_rectangles_allow_compute(const Limits &limits) {
            constexpr GLenum mode = 0x8F13, count = 0x8F15; // EXT_window_rectangles
            constexpr GLint exclusive = 0x8F11;
            return !limits.window_rectangles ||
                (integer(mode) == exclusive && integer(count) == 0);
        }

        bool validate_depth_state(const Limits &limits, std::string &error) {
            constexpr GLenum origin = 0x935C, mode = 0x935D; // EXT_clip_control
            constexpr GLint lower_left = 0x8CA1, negative_one_to_one = 0x935E;
            constexpr GLenum clamp = 0x864F; // EXT_depth_clamp / NV_depth_clamp
            if (limits.clip_control &&
                (integer(origin) != lower_left || integer(mode) != negative_one_to_one))
                return fail(error, "depth package requires default EXT_clip_control state");
            if (limits.depth_clamp && glIsEnabled(clamp))
                return fail(error, "depth package cannot run with active depth clamp");
            return true;
        }

        // Depth state is confined to the draw and restored to the caller.
        struct DepthState {
            GLboolean mask = GL_TRUE;
            GLint function = integer(GL_DEPTH_FUNC);
            GLboolean current_mask = GL_TRUE;
            bool write = true;

            DepthState(DepthTest test, bool clears, bool depth_write)
                : write(depth_write) {
                glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
                current_mask = mask;
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(test == DepthTest::Less ? GL_LESS : GL_LEQUAL);
                set_mask(clears || write);
            }
            void set_mask(bool enabled) {
                const GLboolean next = enabled ? GL_TRUE : GL_FALSE;
                if (current_mask != next) {
                    glDepthMask(next);
                    current_mask = next;
                }
            }
            void drawing() { set_mask(write); }
            ~DepthState() {
                glDepthFunc(function);
                set_mask(mask == GL_TRUE);
                glDisable(GL_DEPTH_TEST);
            }
        };

        bool instance_budget_fits(std::uint64_t owned, std::uint64_t shared_assets,
            std::uint64_t ancillary) {
            if (owned > MAX_INSTANCE_BYTES || shared_assets > MAX_INSTANCE_BYTES - owned) return false;
            return ancillary <= MAX_INSTANCE_BYTES - owned - shared_assets;
        }

        // Resource validation needs only the draw framebuffer and texture unit zero.
        // In particular, do not bracket compute-only simulation with two DrawStates.
        struct ValidationState {
            GLint framebuffer = integer(GL_DRAW_FRAMEBUFFER_BINDING);
            GLint active_texture = integer(GL_ACTIVE_TEXTURE);
            GLint texture;

            ValidationState() {
                glActiveTexture(GL_TEXTURE0);
                texture = integer(GL_TEXTURE_BINDING_2D);
            }
            ~ValidationState() {
                glBindTexture(GL_TEXTURE_2D, texture);
                glActiveTexture(active_texture);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
            }
        };
        // Never attach private depth to the host's framebuffer. This temporary
        // FBO borrows only the already-validated color texture and drops that
        // reference before returning, including on failed draws.
        struct WindowDepthLease {
            GLuint framebuffer;
            GLint previous;
            WindowDepthLease(GLuint fbo, GLuint color, GLuint depth)
                : framebuffer(fbo), previous(integer(GL_DRAW_FRAMEBUFFER_BINDING)) {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
                glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
                constexpr GLenum slot = GL_COLOR_ATTACHMENT0;
                glDrawBuffers(1, &slot);
            }
            ~WindowDepthLease() {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous);
            }
        };



        void frame_uniforms(const CompiledPass &gpu, const Timing &time, const Source &source,
            Extent extent, const std::array<float, 4> &domain, unsigned iter, unsigned iterations,
            bool blur_mask, float window_rounding, float window_rounding_power) {
            const auto &u = gpu.uniforms;
            const auto &f = time.frame;
            // Skip optimized-out uniforms rather than issuing no-op driver calls.
            if (u[Progress] >= 0) glUniform1f(u[Progress], f.progress);
            if (u[Elapsed] >= 0) glUniform1f(u[Elapsed], f.elapsed);
            if (u[Delta] >= 0) glUniform1f(u[Delta], f.delta);
            if (u[Duration] >= 0) glUniform1f(u[Duration], f.duration);
            if (u[Scale] >= 0) glUniform1f(u[Scale], f.scale);
            if (u[SizeXY] >= 0) glUniform2f(u[SizeXY], f.width, f.height);
            if (u[TargetSize] >= 0) glUniform2f(u[TargetSize], static_cast<GLfloat>(extent.width),
                static_cast<GLfloat>(extent.height));
            if (u[Pointer] >= 0) glUniform2f(u[Pointer], f.pointer_x, f.pointer_y);
            if (u[Seed] >= 0) glUniform4fv(u[Seed], 1, time.seed.data());
            if (u[SourceUV] >= 0) glUniform4fv(u[SourceUV], 1, source.uv.data());
            if (u[Domain] >= 0) glUniform4fv(u[Domain], 1, domain.data());
            if (u[EventID] >= 0) glUniform1i(u[EventID], static_cast<GLint>(f.event));
            if (u[PointerValid] >= 0) glUniform1i(u[PointerValid], f.pointer_valid);
            if (u[Fullscreen] >= 0) glUniform1i(u[Fullscreen], f.fullscreen);
            if (u[Iteration] >= 0) glUniform1i(u[Iteration], static_cast<GLint>(iter));
            if (u[Iterations] >= 0) glUniform1i(u[Iterations], static_cast<GLint>(iterations));
            if (u[DestinationUV] >= 0) glUniform4fv(u[DestinationUV], 1, source.destination_uv.data());
            if (u[Geometry] >= 0) glUniform4fv(u[Geometry], 1, f.geometry.data());
            if (u[PreviousGeometry] >= 0) glUniform4fv(u[PreviousGeometry], 1, f.previous_geometry.data());
            if (u[Velocity] >= 0) glUniform4fv(u[Velocity], 1, f.velocity.data());
            if (u[Direction] >= 0) glUniform1f(u[Direction], f.direction);
            if (u[Held] >= 0) glUniform1i(u[Held], f.held);
            if (u[Settling] >= 0) glUniform1i(u[Settling], f.settling);
            if (u[BlurMask] >= 0) glUniform1i(u[BlurMask], blur_mask);
            if (u[WindowRounding] >= 0) glUniform1f(u[WindowRounding], window_rounding);
            if (u[WindowRoundingPower] >= 0) glUniform1f(u[WindowRoundingPower], window_rounding_power);
            if (u[WindowBody] >= 0) glUniform4fv(u[WindowBody], 1, f.window_body.data());
            if (u[WindowGoalBody] >= 0) glUniform4fv(u[WindowGoalBody], 1, f.window_goal_body.data());
            if (u[WindowCursor] >= 0) glUniform2fv(u[WindowCursor], 1, f.window_cursor.data());
            if (u[WindowCursorValid] >= 0) glUniform1i(u[WindowCursorValid], f.window_cursor_valid);
            if (u[DragVelocity] >= 0) glUniform2fv(u[DragVelocity], 1, f.drag_velocity.data());
            if (u[DragVelocityValid] >= 0) glUniform1i(u[DragVelocityValid], f.drag_velocity_valid);
            if (u[LowerSceneAvailable] >= 0) glUniform1i(u[LowerSceneAvailable], source.lower_scene != 0 && !blur_mask);
            if (u[LowerSceneUV] >= 0) glUniform4fv(u[LowerSceneUV], 1, source.lower_scene_uv.data());
            if (u[WorkspaceLiveMix] >= 0)
                glUniform2fv(u[WorkspaceLiveMix], 1, source.workspace_view_mix.data());
            if (u[WorkspaceSameWallpaper] >= 0)
                glUniform1i(u[WorkspaceSameWallpaper], source.workspace_same_wallpaper);
            if (source.workspace_scene) {
                const auto &scene = *source.workspace_scene;
                if (u[SceneProjection] >= 0) glUniformMatrix4fv(u[SceneProjection], 1, GL_FALSE, scene.projection.data());
                if (u[SceneInverse] >= 0) glUniformMatrix4fv(u[SceneInverse], 1, GL_FALSE, scene.inverse.data());
                if (u[SceneFrom] >= 0) glUniform4fv(u[SceneFrom], 1, scene.from.data());
                if (u[SceneTo] >= 0) glUniform4fv(u[SceneTo], 1, scene.to.data());
                if (u[SceneCamera] >= 0) glUniform4fv(u[SceneCamera], 1, scene.camera.data());
                if (u[SceneOrigin] >= 0) glUniform4fv(u[SceneOrigin], 1, scene.origin.data());
                if (u[SceneOptions] >= 0) glUniform4fv(u[SceneOptions], 1, scene.options.data());
            }
            if (source.snapshot_sampling) {
                const auto &snapshot = *source.snapshot_sampling;
                if (u[SnapshotBacking] >= 0) glUniform2iv(u[SnapshotBacking], 1, snapshot.backing_size.data());
                if (u[SnapshotCropOrigin] >= 0) glUniform2iv(u[SnapshotCropOrigin], 1, snapshot.crop_origin.data());
                if (u[SnapshotRect] >= 0) glUniform4fv(u[SnapshotRect], 1, snapshot.presentation.data());
            } else {
                if (u[SnapshotBacking] >= 0) glUniform2i(u[SnapshotBacking], 0, 0);
                if (u[SnapshotCropOrigin] >= 0) glUniform2i(u[SnapshotCropOrigin], 0, 0);
                if (u[SnapshotRect] >= 0) glUniform4f(u[SnapshotRect], 0, 0, 0, 0);
            }
            if (!gpu.uses_environment) return;
            const auto &env = source.environment;
            if (u[OutputSize] >= 0) glUniform2fv(u[OutputSize], 1, env.output_size.data());
            if (u[OutputOrigin] >= 0) glUniform2fv(u[OutputOrigin], 1, env.output_origin.data());
            if (u[OutputRect] >= 0) glUniform4fv(u[OutputRect], 1, env.output_rect.data());
            if (u[OriginalUV] >= 0) glUniform4fv(u[OriginalUV], 1, env.original_uv.data());
            if (u[OriginalAvailable] >= 0) glUniform1i(u[OriginalAvailable], env.original != 0);
            if (u[ProcessedAvailable] >= 0) glUniform1i(u[ProcessedAvailable], env.processed != 0);
            if (u[StateAvailable] >= 0) glUniform1i(u[StateAvailable], env.state != 0);
            if (u[DisturbancesAvailable] >= 0) glUniform1i(u[DisturbancesAvailable], env.disturbances != 0);
            if (u[InteractionCount] >= 0) glUniform1i(u[InteractionCount], static_cast<GLint>(env.interactions.size()));
        }


        compute::ParameterValue parameter_value(const Parameter &parameter, const Value &value) {
            compute::ParameterValue result;
            result.lanes = parameter.initial.type == ValueType::Vec2 ? 2U :
                parameter.initial.type == ValueType::Vec3 ? 3U :
                parameter.initial.type == ValueType::Vec4 ? 4U : 1U;
            if (parameter.initial.type == ValueType::Int || parameter.initial.type == ValueType::Bool) {
                std::array<std::int32_t, 4> numbers{};
                numbers[0] = value.type == ValueType::Bool ? (value.integer != 0) : value.integer;
                result.data = numbers;
            } else {
                result.data = value.numbers;
            }
            return result;
        }
    }  // namespace














    bool Instance::Impl::owns_texture(GLuint name) const {
            const auto owns_local = [name](const Impl &instance) {
                return std::ranges::any_of(instance.textures, [name](const TexturePair &pair) {
                    return pair.names[0] == name || pair.names[1] == name;
                });
            };
            const auto *peer = capture_parent ? capture_parent : capture_lane.get();
            return std::ranges::find(owner->assets, name) != owner->assets.end() ||
                   owns_local(*this) || (peer && owns_local(*peer)) ||
                   (owner->compute_device && owner->compute_device->owns_texture(name));
        }
    bool Instance::Impl::budget_fits(std::uint64_t owned, std::uint64_t assets,
        std::uint64_t ancillary) const noexcept {
            if (!instance_budget_fits(owned, assets, ancillary)) return false;
            auto remaining = MAX_INSTANCE_BYTES - owned - assets - ancillary;
            const auto *peer = capture_parent ? capture_parent : capture_lane.get();
            if (!peer) return true;
            const auto charge = [&](std::uint64_t amount) {
                if (amount > remaining) return false;
                remaining -= amount;
                return true;
            };
            auto peer_assets = peer->asset_budget_bytes;
            if (!capture_lane_role && capture_parent && peer->owner == owner)
                peer_assets -= owner->immutable_asset_bytes;
            if (!charge(peer->owned_budget_bytes()) || !charge(peer_assets) ||
                !charge(peer->ancillary_bytes)) return false;
            const auto *other_lane = peer->capture_lane.get();
            return !other_lane || other_lane == this ||
                (charge(other_lane->owned_budget_bytes()) &&
                 charge(other_lane->asset_budget_bytes) && charge(other_lane->ancillary_bytes));
        }
    bool Instance::Impl::validate_target(const Source &source, const Target &target, std::string &error) const {
            if (owner->requires_physical_placement &&
                (!target.physical_placement ||
                 !std::ranges::all_of(target.physical_placement->origin, [](float x) { return std::isfinite(x); }) ||
                 !std::ranges::all_of(target.physical_placement->source, [](float x) { return std::isfinite(x); }) ||
                 target.physical_placement->source[2] <= 0 || target.physical_placement->source[3] <= 0))
                return fail(error, "physical window coordinates require a finite positive target placement");

            if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                return fail(error, "borrowed output framebuffer is incomplete");
            }


            if (target.framebuffer == 0) {
                return true;
            }
            const auto type = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE);
            if (type == GL_NONE) {
                return fail(error, "borrowed output is missing color attachment zero");
            }
            const auto color = type == GL_TEXTURE ?
                static_cast<GLuint>(attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME)) : 0;
            const auto &env = source.environment;
            const auto aliases_environment = [&](GLuint name) {
                return owner->package.environment.used() &&
                    (name == env.original || name == env.processed || name == env.state || name == env.disturbances);
            };
            const auto aliases_workspace = [&](GLuint name) {
                if (!name) return false;
                if (std::ranges::find(source.workspace_views, name) != source.workspace_views.end()) return true;
                if (!source.workspace_scene) return false;
                for (const auto items : {source.workspace_scene->previews, source.workspace_scene->foreground})
                    for (const auto &item : items)
                        if (std::ranges::find(item.textures, name) != item.textures.end()) return true;
                return false;
            };
            if ((target.texture != 0 && target.texture != color) || (color && color == source.texture) ||
                (color && (color == source.destination_texture || color == source.lower_scene)) ||
                (color != 0 && (owns_texture(color) || aliases_environment(color) || aliases_workspace(color)))) {
                return fail(error, "borrowed framebuffer color attachment aliases an input or disagrees with its texture");
            }
            // Even disabled slots can alias sampled inputs or compute-owned storage.
            const bool samples_attachments = owner->samples_borrowed_target || owner->workspace_view_mask != 0;
            if (samples_attachments || owner->compute_device) {
                const auto aliases = [&](GLenum point) {
                    if (attachment(point, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_TEXTURE) {
                        return false;
                    }
                    const auto name = static_cast<GLuint>(attachment(point, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME));
                    if (samples_attachments)
                        return name == source.texture || name == source.destination_texture || name == source.lower_scene ||
                            owns_texture(name) || aliases_environment(name) || aliases_workspace(name);
                    return owner->compute_device->owns_texture(name);
                };
                for (GLint i = 1; i < owner->limits.color_attachments; ++i) {
                    if (aliases(GL_COLOR_ATTACHMENT0 + i)) {
                        return fail(error, "borrowed output attachments alias a shader input");
                    }
                }
                if (aliases(GL_DEPTH_ATTACHMENT) || aliases(GL_STENCIL_ATTACHMENT)) {
                    return fail(error, "borrowed depth/stencil attachments alias a shader input");
                }
            }
            const auto component = attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE);
            if (component == GL_INT || component == GL_UNSIGNED_INT) {
                return fail(error, "integer borrowed output is not a native color target");
            }
            const auto alpha_size = [] {
                return attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE);
            };
            const auto alpha_bits = owner->requires_final_alpha ? alpha_size() : 0;
            if (owner->requires_final_alpha && alpha_bits <= 0) {
                return fail(error, "window lifecycle destination_over requires a private color attachment with alpha");
            }
            if (component == GL_FLOAT && (owner->blends_final || target.composite) && !owner->limits.float_blend &&
                (attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE) == 32 ||
                 attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE) == 32 ||
                 attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE) == 32 ||
                 (owner->requires_final_alpha ? alpha_bits : alpha_size()) == 32)) {
                return fail(error, "borrowed 32-bit float target does not support blending");
            }
            return true;
        }
    bool Instance::Impl::dispatch_compute(std::size_t pass_index, unsigned iteration,
        const Timing &time, compute::Batch &batch, std::string &error) {
        const auto &pass = owner->package.passes[pass_index];
        const auto &gpu = owner->passes[pass_index];
        std::array<compute::Field *, MAX_TEXTURES> outputs{};
        for (std::size_t i = 0; i < pass.outputs.size(); ++i) outputs[i] = &field(pass.outputs[i]);
        const auto publish_outputs = [&] {
            for (const Ref output : pass.outputs)
                if (output.side == Side::Write) fields[output.index].read ^= 1U;
        };
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        if (benchmark_cpu) {
            benchmark_cpu->run(pass.phase == Phase::Initialize, time.seed[0], owner->values[0].numbers[0],
                time.frame.delta, {outputs.data(), pass.outputs.size()});
            publish_outputs();
            return true;
        }
#endif
        std::array<const compute::Field *, MAX_TEXTURES> inputs{};
        for (std::size_t i = 0; i < pass.inputs.size(); ++i) inputs[i] = &field(pass.inputs[i].resource);
        std::array<compute::ParameterValue, MAX_PARAMETERS + 6> parameters{};
        std::size_t count = 0;
#ifdef HYPRIMATE_ENABLE_WASM
        const auto &values = time.raster_values ? *time.raster_values :
            cpu ? cpu->values : owner->values;
#else
        const auto &values = owner->values;
#endif
        for (std::size_t i = 0; i < owner->package.parameters.size(); ++i)
            parameters[count++] = parameter_value(owner->package.parameters[i], values[i]);
        const auto push_float = [&](float value) {
            compute::ParameterValue v; v.data = std::array<float, 4>{value, 0, 0, 0}; parameters[count++] = v;
        };
        const auto push_int = [&](std::int32_t value) {
            compute::ParameterValue v; v.data = std::array<std::int32_t, 4>{value, 0, 0, 0}; parameters[count++] = v;
        };
        push_float(time.frame.delta);
        push_float(time.frame.elapsed);
        push_float(time.frame.progress);
        push_int(static_cast<std::int32_t>(iteration));
        push_int(static_cast<std::int32_t>(pass.iterations));
        compute::ParameterValue seed; seed.lanes = 4; seed.data = time.seed; parameters[count++] = seed;
        const auto before = owner->compute_device->statistics();
        const auto result = batch.dispatch(gpu.kernel->kernel, {inputs.data(), pass.inputs.size()},
            {outputs.data(), pass.outputs.size()}, {parameters.data(), count});
        const auto after = owner->compute_device->statistics();
        compute_stats.barriers += after.barriers - before.barriers;
        compute_stats.fetch_barriers += after.fetch_barriers - before.fetch_barriers;
        compute_stats.framebuffer_barriers += after.framebuffer_barriers - before.framebuffer_barriers;
        compute_stats.update_barriers += after.update_barriers - before.update_barriers;
        compute_stats.image_barriers += after.image_barriers - before.image_barriers;
        compute_stats.uniform_updates += after.uniform_updates - before.uniform_updates;
        if (!result) return fail(error, result.error());
        if (!gl_ok(error, "submitting shader compute pass")) return false;
        publish_outputs();
        if (gpu.kernel->kernel.backend() == compute::Backend::Native) ++compute_stats.native_dispatches;
        else ++compute_stats.slibs_dispatches;
        return true;
    }
    void Instance::Impl::submit_mesh(
        const Mesh *mesh, unsigned count, unsigned instances, bool instanced, unsigned first) {
        if (!mesh) {
            glDrawArrays(GL_TRIANGLES, static_cast<GLint>(first), static_cast<GLsizei>(count));
            return;
        }
        const auto primitive = draw_primitive(mesh->primitive);
        if (!mesh->indices.empty() || mesh->index_stream) {
            const auto type = mesh->index_stream && mesh->index_stream->format == IndexFormat::U16 ?
                GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
            const auto offset = reinterpret_cast<const void *>(std::uintptr_t{first} *
                (type == GL_UNSIGNED_SHORT ? sizeof(std::uint16_t) : sizeof(std::uint32_t)));
            if (instanced) {
                glDrawElementsInstanced(primitive, static_cast<GLsizei>(count),
                    type, offset, static_cast<GLsizei>(instances));
            } else {
                glDrawElements(primitive, static_cast<GLsizei>(count), type, offset);
            }
        } else if (instanced) {
            glDrawArraysInstanced(primitive, static_cast<GLint>(first), static_cast<GLsizei>(count),
                static_cast<GLsizei>(instances));
        } else {
            glDrawArrays(primitive, static_cast<GLint>(first), static_cast<GLsizei>(count));
        }
    }
    bool Instance::Impl::draw(std::size_t index, unsigned iteration, const Timing &time, const Source &source,
            const Target &target, unsigned &active_blocks, bool &clear_final, std::string &error) {
            constexpr std::array<float, 4> FULL_DOMAIN{0, 0, 1, 1};
            const auto &pass = owner->package.passes[index];
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            const auto &gpu = diagnostic_alternative && pass.phase == Phase::Render ?
                *diagnostic_alternative : owner->passes[index];
#else
            const auto &gpu = owner->passes[index];
#endif
            auto &fbo = framebuffers[index];
            const bool final = fbo.name == 0 && !pass.transform_feedback;
            const Mesh *mesh = pass_mesh(owner->package, pass);
            unsigned draw_count = mesh ? (mesh->index_stream ?
                vaos[static_cast<unsigned>(pass.mesh)].index_count : static_cast<unsigned>(
                    mesh->indices.empty() ? mesh->count : mesh->indices.size())) : 3U;
#ifdef HYPRIMATE_ENABLE_WASM
            if (mesh && mesh->index_stream && time.staged_index_counts)
                draw_count = (*time.staged_index_counts)[static_cast<unsigned>(pass.mesh)];
#endif
            unsigned draw_instances = mesh ? mesh->instances : 1U;
            bool instanced = mesh && mesh->instances != 1;
#ifdef HYPRIMATE_ENABLE_WASM
            const auto &draw_values = time.raster_values ? *time.raster_values :
                cpu ? cpu->values : owner->values;
#else
            const auto &draw_values = owner->values;
#endif
            if (mesh && (mesh->drawCountParameter >= 0 || mesh->drawInstancesParameter >= 0)) {
                if (mesh->drawCountParameter >= 0)
                    draw_count = static_cast<unsigned>(std::clamp(
                        draw_values[static_cast<std::size_t>(mesh->drawCountParameter)].integer,
                        0, static_cast<int>(draw_count)));
                if (mesh->drawInstancesParameter >= 0) {
                    draw_instances = static_cast<unsigned>(std::clamp(
                        draw_values[static_cast<std::size_t>(mesh->drawInstancesParameter)].integer,
                        0, static_cast<int>(mesh->instances)));
                    instanced = true;
                }
            }
            unsigned draw_first = 0;
            if (continuation && pass.phase == Phase::Render && final && mesh) {
                const auto &range = continuation_state->draws[continuation_state->selected];
                if (range.first > draw_count || range.count > draw_count - range.first)
                    return fail(error, "continuation draw range exceeds mesh capacity");
                const unsigned primitive_size = mesh->primitive == Primitive::Triangles ? 3 :
                    mesh->primitive == Primitive::Lines ? 2 : 1;
                if (range.first % primitive_size || range.count % primitive_size)
                    return fail(error, "continuation draw range splits a primitive");
                draw_first = range.first;
                draw_count = range.count;
            }
            if (continuation && pass.phase == Phase::Render && final && !mesh) {
                const auto &range = continuation_state->draws[continuation_state->selected];
                if (!continuation_state->selected_has_mesh_output && (range.first != 0 || range.count != 3))
                    return fail(error, "fullscreen continuation draw requires its complete triangle");
            }
            const bool has_draw = draw_count != 0 && draw_instances != 0;
            // An empty, non-clearing private raster pass has no observable GPU work.
            // Keep initialization, depth, feedback and field sampling on their normal paths.
            if (!has_draw && pass.phase == Phase::Render && !final && !pass.clear &&
                !pass.transform_feedback && pass.depth_test == DepthTest::Disabled &&
                pass.workspace_items == WorkspaceItems::None &&
                std::none_of(gpu.samplers.begin(), gpu.samplers.begin() + gpu.sampler_count,
                    [](const auto &ref) { return ref.kind == ResourceKind::Field; }) &&
                std::none_of(pass.outputs.begin(), pass.outputs.end(),
                    [](const auto &ref) { return ref.side == Side::Write; })) {
                if (!gl_ok(error, "executing native shader pass")) return false;
                ++stats.render_passes;
                return true;
            }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            const bool timed_composite = diagnostic_active && final && pass.phase == Phase::Render;
            std::chrono::steady_clock::time_point composite_start;
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            const bool live_composite = smoke_live.active && final && pass.phase == Phase::Render &&
                !pass.transform_feedback;
            std::chrono::steady_clock::time_point live_start;
            double live_cpu_start = 0;
            if (live_composite) {
                glFinish();
                live_start = std::chrono::steady_clock::now();
                live_cpu_start = smoke_thread_cpu_ms();
            }
#endif
            const auto size = final ? Extent{target.width, target.height} :
                pass.transform_feedback ? capture : fbo.size;
            const auto *viewport = final && target.final_viewport ? &*target.final_viewport : nullptr;
            const auto raster = viewport ? Extent{static_cast<unsigned>(viewport->width),
                static_cast<unsigned>(viewport->height)} : size;
            // Consecutive fullscreen raster iterations leave their program, VAO,
            // uniform buffers and fixed state intact. Fields must still be sampled
            // on every pass, so keep those passes on the general path.
            const bool repeated = iteration > 0 && !final && !pass.transform_feedback &&
                pass.mesh < 0 && pass.depth_test == DepthTest::Disabled &&
                pass.blend == BlendMode::None && pass.workspace_items == WorkspaceItems::None &&
                std::none_of(gpu.samplers.begin(), gpu.samplers.begin() + gpu.sampler_count,
                    [](const auto &ref) { return ref.kind == ResourceKind::Field; });
            // A window's final passes share one depth buffer: only the pass that clears the color
            // target also clears depth, so later passes (clear=false) depth-test against earlier ones.
            const bool depth_clear = pass.depth_test != DepthTest::Disabled &&
                (pass.depth_attachment ? pass.depth_attachment->clear :
                    (!final || pass.clear || clear_final));
            std::optional<DepthState> depth;
            if (pass.depth_test != DepthTest::Disabled)
                depth.emplace(pass.depth_test, depth_clear,
                    !pass.depth_attachment || pass.depth_attachment->write);
            if (final || pass.transform_feedback) {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.framebuffer);
            } else {
                attach_outputs(fbo, pass, textures);
            }
            if (!pass.transform_feedback) {
                const auto x = final ? target.origin_x : 0;
                const auto y = final ? target.origin_y : 0;
                if (!repeated) {
                    owner->color.viewport(viewport ? viewport->x : x, viewport ? viewport->y : y,
                        raster.width, raster.height);
                    owner->color.scissor_test(final);
                    if (final) owner->color.scissor_box(x, y, size.width, size.height);
                }
                if (depth_clear) {
                    constexpr GLfloat far_depth = 1.0F;
                    glClearBufferfv(GL_DEPTH, 0, &far_depth);
                    depth->drawing();
                }
                const bool composite = final && target.composite;
                if (!repeated)
                    owner->color.blend(static_cast<unsigned>(pass.outputs.size()),
                        composite || pass.blend != BlendMode::None);
                const bool clear = !composite && (pass.clear || (final && clear_final));
                if (final) clear_final = false;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                std::chrono::steady_clock::time_point clear_start;
                if (timed_composite) {
                    glFinish();
                    clear_start = std::chrono::steady_clock::now();
                }
#endif
                if (clear) {
                    for (std::size_t i = 0; i < pass.outputs.size(); ++i) {
                        glClearBufferfv(GL_COLOR, static_cast<GLint>(i), TRANSPARENT.data());
                    }
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                if (timed_composite) {
                    glFinish();
                    composite_start = std::chrono::steady_clock::now();
                    if (clear)
                        diagnostic_result.clear_wall_ms += std::chrono::duration<double, std::milli>(
                            composite_start - clear_start).count();
                }
#endif
                if (viewport) {
                    // A GL viewport does not explicitly bound raster coverage
                    // from wide points or lines. Restrict it after clearing.
                    GLint left = x, bottom = y, right = x + static_cast<GLint>(size.width),
                        top = y + static_cast<GLint>(size.height);
                    const auto intersect = [&](const Clip &clip) {
                        left = std::clamp(clip.x, left, right);
                        bottom = std::clamp(clip.y, bottom, top);
                        right = std::clamp(clip.x + clip.width, left, right);
                        top = std::clamp(clip.y + clip.height, bottom, top);
                    };
                    intersect(*viewport);
                    if (target.private_clip) intersect(*target.private_clip);
                    owner->color.scissor_box(left, bottom, right - left, top - bottom);
                } else if (final && target.private_clip) {
                    const auto &clip = *target.private_clip;
                    owner->color.scissor_box(clip.x, clip.y, clip.width, clip.height);
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                if (live_composite) {
                    GLint left = x, bottom = y, right = x + static_cast<GLint>(size.width),
                        top = y + static_cast<GLint>(size.height);
                    if (viewport) {
                        const auto intersect = [&](const Clip &clip) {
                            left = std::clamp(clip.x, left, right);
                            bottom = std::clamp(clip.y, bottom, top);
                            right = std::clamp(clip.x + clip.width, left, right);
                            top = std::clamp(clip.y + clip.height, bottom, top);
                        };
                        intersect(*viewport);
                        if (target.private_clip) intersect(*target.private_clip);
                    } else if (target.private_clip) {
                        left = target.private_clip->x; bottom = target.private_clip->y;
                        right = left + target.private_clip->width; top = bottom + target.private_clip->height;
                    }
                    std::fprintf(stderr,
                        "smoke-live-target framebuffer=%u texture=%u origin=%d,%d extent=%u,%u viewport=%d,%d,%u,%u scissor=%d,%d,%d,%d direct_clips=%zu\n",
                        target.framebuffer, target.texture, target.origin_x, target.origin_y,
                        target.width, target.height, viewport ? viewport->x : x, viewport ? viewport->y : y,
                        raster.width, raster.height, left, bottom, right - left, top - bottom, target.clips.size());
                    if (target.composite) for (const auto &clip : target.clips)
                        std::fprintf(stderr, "smoke-live-direct-scissor %d,%d,%d,%d\n",
                            clip.x, clip.y, clip.width, clip.height);
                }
#endif
            }
            // An empty final pass draws nothing: the clear above is its only
            // observable effect, so program/VAO/uniform/interaction setup that
            // only a draw could consume can be skipped. Sampler field fetches
            // and pass-end bookkeeping keep their normal paths.
            const bool skip_empty_setup = !has_draw && final && pass.phase == Phase::Render &&
                !pass.transform_feedback && !repeated;
            if (!repeated && !skip_empty_setup) {
                glUseProgram(gpu.program);
#ifdef HYPRIMATE_ENABLE_WASM
                for (const auto &[location, parameter] : gpu.cpu_parameters)
                    set_value(location, draw_values[parameter]);
#endif
                if (pass.mesh >= 0) {
                    configure_mesh(static_cast<unsigned>(pass.mesh), false);
                } else {
                    glBindVertexArray(empty_vao);
                }
            }
            for (unsigned i = 0; i < gpu.sampler_count; ++i) {
                const auto ref = gpu.samplers[i];
                glActiveTexture(GL_TEXTURE0 + i);
                const bool volume = (gpu.volume_units & (std::uint32_t{1} << i)) != 0;
                glBindTexture(volume ? GL_TEXTURE_3D : GL_TEXTURE_2D, texture(ref, source));
                if (!repeated) glBindSampler(i, linear_host_image(ref.kind) ? owner->source_sampler : 0);
                if (ref.kind == ResourceKind::Field) {
                    const auto before = owner->compute_device->statistics();
                    auto sampled = owner->compute_device->sample(field(ref));
                    const auto after = owner->compute_device->statistics();
                    compute_stats.barriers += after.barriers - before.barriers;
                    compute_stats.fetch_barriers += after.fetch_barriers - before.fetch_barriers;
                    if (!sampled) { error = sampled.error(); return false; }
                    ++compute_stats.samples;
                    glBindTexture(GL_TEXTURE_2D, sampled->texture);
                    glBindSampler(i, 0);
                    if (gpu.field_sizes && (*gpu.field_sizes)[i] >= 0)
                        glUniform3i((*gpu.field_sizes)[i], static_cast<GLint>(sampled->desc.domain.x),
                            static_cast<GLint>(sampled->desc.domain.y), static_cast<GLint>(sampled->desc.domain.z));
                    continue;
                }
            }
            if (!repeated && !skip_empty_setup) {
                for (unsigned i = 0; i < gpu.block_count; ++i) {
                    const auto &block = gpu.blocks[i];
                    glBindBufferRange(GL_UNIFORM_BUFFER, i, buffer(block.buffer), 0, block.bytes);
                }
                // A later TF destination may have been bound to a trailing slot by
                // an earlier pass. No stale UBO binding may outlive that pass.
                for (unsigned i = gpu.block_count; i < active_blocks; ++i) {
                    glBindBufferBase(GL_UNIFORM_BUFFER, i, 0);
                }
                active_blocks = gpu.block_count;
                frame_uniforms(gpu, time, source, raster, final ? target.domain : FULL_DOMAIN, iteration,
                    pass.iterations, target.blur_mask, target.window_rounding, target.window_rounding_power);
            } else if (!skip_empty_setup && gpu.uniforms[Iteration] >= 0) {
                glUniform1i(gpu.uniforms[Iteration], static_cast<GLint>(iteration));
            }
            if (!repeated && !skip_empty_setup && gpu.interactions >= 0) {
                const auto vectors = std::min(gpu.interaction_vectors,
                    static_cast<GLint>(source.environment.interactions.size() * 4));
                static_assert(sizeof(Interaction) == sizeof(float) * 16);
                // Linked programs are shared across instances. Overwrite the whole reflected
                // array so inactive slots cannot expose an earlier output's interactions.
                std::array<float, MAX_INTERACTIONS * 16> packed{};
                if (vectors > 0) {
                    std::memcpy(packed.data(), source.environment.interactions.data(),
                        static_cast<std::size_t>(vectors) * 4 * sizeof(float));
                }
                glUniform4fv(gpu.interactions, gpu.interaction_vectors, packed.data());
                stats.upload_bytes += static_cast<std::size_t>(gpu.interaction_vectors) * 4 * sizeof(float);
            }
            if (final && !skip_empty_setup) {
                if (gpu.uniforms[PhysicalOrigin] >= 0)
                    glUniform2fv(gpu.uniforms[PhysicalOrigin], 1, target.physical_placement->origin.data());
                if (gpu.uniforms[PhysicalSource] >= 0)
                    glUniform4fv(gpu.uniforms[PhysicalSource], 1, target.physical_placement->source.data());
            }
            if (continuation_state && mesh && draw_count && draw_instances) {
                for (const auto &attribute : mesh->attributes) {
                    const auto &prefix = continuation_state->instance_prefixes[attribute.buffer.index];
                    if (attribute.divisor && prefix &&
                        (std::uint64_t{draw_instances} + attribute.divisor - 1) / attribute.divisor > *prefix)
                        return fail(error, "continuation draw exceeds the uploaded instance prefix");
                }
            }
            std::uint64_t submitted_draws = 0;
            if (pass.transform_feedback) {
                const auto &feedback_mesh = *mesh;
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                glEnable(GL_RASTERIZER_DISCARD);
                glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, feedback);
                glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer(pass.feedback));
                glBeginTransformFeedback(draw_primitive(feedback_mesh.primitive));
                submit_mesh(mesh, draw_count, draw_instances, instanced);
                submitted_draws = 1;
                glEndTransformFeedback();
                // End does not detach the destination. Subsequent VAO and UBO
                // consumers must see sequential, not simultaneous, bindings.
                glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
                glDisable(GL_RASTERIZER_DISCARD);
            } else if (has_draw) {
                if (final && target.composite) {
                    if (!gl_ok(error, "preparing direct shader submission")) return false;
                    for (const auto &clip : target.clips) {
                        owner->color.scissor_box(clip.x, clip.y, clip.width, clip.height);
                        if (target.submitted) *target.submitted = true;
                        submit_mesh(mesh, draw_count, draw_instances, instanced);
                        ++submitted_draws;
                        if (!gl_ok(error, "executing direct shader submission")) return false;
                    }
                } else {
                    const auto attachments = static_cast<unsigned>(pass.outputs.size());
                    const bool private_blend = pass.blend >= BlendMode::Additive;
                    const bool maximum = pass.blend == BlendMode::Maximum;
                    if (maximum)
                        owner->color.blend_equations(attachments, GL_MAX);
                    else if (private_blend)
                        owner->color.blend_factors(attachments, pass.blend);
                    if (pass.workspace_items == WorkspaceItems::None) {
                        submit_mesh(mesh, draw_count, draw_instances, instanced, draw_first);
                        submitted_draws = 1;
                    } else {
                        const auto &scene = *source.workspace_scene;
                        const auto items = pass.workspace_items == WorkspaceItems::Previews ?
                            scene.previews : scene.foreground;
                        for (const auto &item : items) {
                            const auto &u = gpu.uniforms;
                            if (u[ItemTransform] >= 0) glUniformMatrix4fv(u[ItemTransform], 1, GL_FALSE, item.transform.data());
                            if (u[ItemGeometry] >= 0) glUniform4fv(u[ItemGeometry], 1, item.geometry.data());
                            if (u[ItemMaterial] >= 0) glUniform4fv(u[ItemMaterial], 1, item.material.data());
                            if (u[ItemTint] >= 0) glUniform4fv(u[ItemTint], 1, item.tint.data());
                            for (unsigned unit = 0; unit < gpu.sampler_count; ++unit) {
                                const auto ref = gpu.samplers[unit];
                                if (ref.kind != ResourceKind::WorkspaceItem) continue;
                                const GLuint name = item.textures[ref.index];
                                glActiveTexture(GL_TEXTURE0 + unit);
                                glBindTexture(GL_TEXTURE_2D, name);
                                glBindSampler(unit, item.mipmapped && name ? owner->workspace_mip_sampler : owner->source_sampler);
                            }
                            submit_mesh(mesh, draw_count, draw_instances, instanced);
                            ++submitted_draws;
                        }
                    }
                    if (maximum)
                        owner->color.blend_equations(attachments, GL_FUNC_ADD);
                    else if (private_blend)
                        owner->color.blend_factors(attachments, BlendMode::Premultiplied);
                    // Item passes may legitimately submit zero draws.
                }
            }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            if (live_composite) {
                glFinish();
                const auto wall = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - live_start).count();
                std::fprintf(stderr,
                    "smoke-live-composite intrusive_finish_wall_ms=%.9f thread_cpu_ms=%.9f draws=%llu\n",
                    wall, smoke_thread_cpu_ms() - live_cpu_start,
                    static_cast<unsigned long long>(submitted_draws));
            }
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            if (timed_composite) {
                glFinish();
                diagnostic_result.composite_wall_ms += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - composite_start).count();
            }
#endif
            if (!gl_ok(error, "executing native shader pass")) {
                return false;
            }
            if (pass.transform_feedback && pass.feedback.side == Side::Write) {
                buffers[pass.feedback.index].read ^= 1U;
            }
            for (const Ref output : pass.outputs) {
                if (output.side == Side::Write) {
                    textures[output.index].read ^= 1U;
                }
            }
            stats.draws += submitted_draws;
            switch (pass.phase) {
                case Phase::Initialize: ++stats.initialize_passes; break;
                case Phase::Update: ++stats.update_passes; break;
                case Phase::Render: ++stats.render_passes; break;
            }
            return true;
        }
#ifdef HYPRIMATE_ENABLE_WASM
    bool Instance::Impl::cpu_phase_pass(std::size_t index, Phase phase,
        const Timing &frame, std::string &error) {
        const auto &pass = owner->package.passes[index];
        for (unsigned iteration = 0; iteration < pass.iterations; ++iteration) {
            if (!run_cpu(index, iteration, frame, error)) {
                faulted = true;
                return false;
            }
            if (phase == Phase::Initialize) ++stats.initialize_passes;
            else ++stats.update_passes;
        }
        return true;
    }
#endif

    bool Instance::Impl::phase(Phase phase, const Timing &frame, const Source &source, const Target &target,
            unsigned &active_blocks, bool &clear_final, std::string &error, std::size_t start_index) {
            const auto &passes = owner->package.passes;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            static const bool profile_render = [] {
                const auto *value = std::getenv("HYPRIMATE_RASTER_PASS_PROFILE");
                return value && std::string_view{value} == "1";
            }();
#endif
            std::size_t begin = continuation ? owner->package.continuations[*continuation].begin : 0U;
            std::size_t end_index = continuation ? owner->package.continuations[*continuation].end :
                owner->package.continuations.empty() ? passes.size() : owner->package.continuations.front().begin;
            if (continuation && phase == Phase::Render) {
                const auto &decl = owner->package.continuations[*continuation];
                const auto placement = continuation_state->draws[continuation_state->selected].placement;
                const auto found = std::find_if(decl.slices.begin(), decl.slices.end(), [&](const auto &slice) {
                    return static_cast<unsigned>(slice.placement) == placement;
                });
                if (found == decl.slices.end()) return fail(error, "undeclared continuation placement");
                begin = found->begin;
                end_index = found->end;
            }
            for (std::size_t i = std::max<std::size_t>(start_index, begin); i < end_index;) {
                if (passes[i].phase != phase) { ++i; continue; }
#ifdef HYPRIMATE_ENABLE_WASM
                if (!passes[i].cpu.empty()) {
                    if (capture_lane_role) { ++i; continue; }
                    if (!cpu_phase_pass(i, phase, frame, error)) return false;
                    ++i;
                    continue;
                }
#endif
                if (!passes[i].kernel.empty()) {
                    std::size_t end = i + 1;
                    while (end < end_index && passes[end].phase == phase && !passes[end].kernel.empty()) ++end;
                    compute::Batch batch;
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
                    if (!benchmark_cpu)
#endif
                    {
                        if (!gl_ok(error, "preparing shader compute batch")) {
                            faulted = phase != Phase::Render;
                            return false;
                        }
                        const auto offset = owner->passes[i].kernel->batch_offset;
                        auto begun = owner->compute_device->begin(std::span(owner->compute_kernels).subspan(offset, end - i));
                        if (!begun) {
                            faulted = true;
                            return fail(error, begun.error());
                        }
                        batch = std::move(*begun);
                        if (!gl_ok(error, "entering shader compute batch")) {
                            batch = {};
                            discard_errors();
                            faulted = phase != Phase::Render;
                            return false;
                        }
                    }
                    for (std::size_t pass_index = i; pass_index < end; ++pass_index) {
                        for (unsigned iteration = 0; iteration < passes[pass_index].iterations; ++iteration) {
                            if (!dispatch_compute(pass_index, iteration, frame, batch, error)) {
                                batch = {};
                                discard_errors();
                                faulted = phase != Phase::Render;
                                return false;
                            }
                            switch (phase) {
                                case Phase::Initialize: ++stats.initialize_passes; break;
                                case Phase::Update: ++stats.update_passes; break;
                                case Phase::Render: ++stats.render_passes; break;
                            }
                        }
                    }
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
                    if (!benchmark_cpu)
#endif
                    {
                        batch = {};
                        if (!gl_ok(error, "restoring caller state after shader compute batch")) {
                            faulted = phase != Phase::Render;
                            return false;
                        }
                    }
                    i = end;
                    continue;
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                const bool timed_solver = diagnostic_active && phase == Phase::Update;
                const bool timed_raster = profile_render && phase == Phase::Render;
                const bool pressure = passes[i].name == "pressure";
                std::chrono::steady_clock::time_point solver_start;
                double solver_cpu_start = 0;
                const auto solver_draws_before = stats.draws;
                if (timed_solver || timed_raster) {
                    glFinish();
                    solver_start = std::chrono::steady_clock::now();
                    solver_cpu_start = thread_cpu_ms();
                }
#endif
                for (unsigned iteration = 0; iteration < passes[i].iterations; ++iteration) {
                    if (!draw(i, iteration, frame, source, target, active_blocks, clear_final, error)) {
                        faulted = phase != Phase::Render;
                        return false;
                    }
                }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
                if (timed_solver || timed_raster) {
                    const double cpu = thread_cpu_ms() - solver_cpu_start;
                    glFinish();
                    const double wall = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - solver_start).count();
                    if (timed_raster) {
                        std::fprintf(stderr,
                            "shader-raster-pass name=%s wall_ms=%.9f cpu_ms=%.9f draws=%llu\n",
                            passes[i].name.c_str(), wall, cpu,
                            static_cast<unsigned long long>(stats.draws - solver_draws_before));
                    } else if (pressure) {
                        diagnostic_result.pressure_cpu_ms += cpu;
                        diagnostic_result.pressure_wall_ms += wall;
                        diagnostic_result.pressure_draws += stats.draws - solver_draws_before;
                    } else {
                        diagnostic_result.other_solver_cpu_ms += cpu;
                        diagnostic_result.other_solver_wall_ms += wall;
                        diagnostic_result.other_solver_draws += stats.draws - solver_draws_before;
                    }
                }
#endif
                ++i;
            }
            return true;
        }
    Instance::Instance() = default;
    Instance::~Instance() = default;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    void Instance::diagnostic_timing(bool enabled) noexcept {
        if (m_impl) m_impl->diagnostic_enabled = enabled;
    }
    DiagnosticTiming Instance::diagnostic_timing() const noexcept {
        return m_impl ? m_impl->diagnostic_result : DiagnosticTiming{};
    }
    DiagnosticTiming Instance::diagnostic_replay_timing() const noexcept {
        return m_impl ? m_impl->diagnostic_replay_result : DiagnosticTiming{};
    }
    bool Instance::diagnostic_committed_values(Values &out) const {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || m_impl->faulted || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->cpu->window->has_commit) return false;
        out = m_impl->cpu->window->committed_values;
        return true;
#else
        (void)out;
        return false;
#endif
    }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    bool Instance::diagnostic_replay(const Program &alternative, const Source &source,
        const Target &target, std::uint64_t tick, bool measure_timings, std::string &error) {
        error.clear();
        if (!m_impl || !alternative.m_impl || !m_impl->owner->armed || !alternative.m_impl->armed ||
            m_impl->faulted || m_impl->diagnostic_alternative)
            return fail(error, "unavailable diagnostic shader generation");
        auto &instance = *m_impl;
        const auto &original = *instance.owner;
        const auto &other = *alternative.m_impl;
        const auto &a = original.package;
        const auto &b = other.package;
        if (!a.window_lifecycle || a.window_lifecycle->worker_version ||
            a.version != b.version || a.wasm != b.wasm || a.events != b.events ||
            a.bounds != b.bounds || a.blur_mask != b.blur_mask || a.environment != b.environment ||
            a.parameters != b.parameters || a.textures != b.textures || a.fields != b.fields ||
            a.buffers != b.buffers || a.meshes != b.meshes || a.workspace_capture != b.workspace_capture ||
            a.window_lifecycle != b.window_lifecycle || a.continuations != b.continuations ||
            a.passes.size() != b.passes.size() || a.passes.empty() ||
            original.values != other.values || a.environment.used() || !a.fields.empty() ||
            !a.continuations.empty() || target.composite || target.blur_mask || !target.clips.empty())
            return fail(error, "incompatible diagnostic package");
        const std::size_t last = a.passes.size() - 1;
        for (std::size_t i = 0; i < a.passes.size(); ++i) {
            if (i == last) {
                auto pass = b.passes[i];
                pass.fragment = a.passes[i].fragment;
                if (pass != a.passes[i]) return fail(error, "incompatible diagnostic composite pass");
            } else if (a.passes[i] != b.passes[i] || a.passes[i].phase == Phase::Render) {
                return fail(error, "incompatible diagnostic simulation pass");
            }
        }
        const auto &pass = a.passes[last];
        const auto &gpu = other.passes[last];
        if (pass.phase != Phase::Render || pass.mesh >= 0 || pass.iterations != 1 ||
            pass.transform_feedback || pass.depth_test != DepthTest::Disabled ||
            pass.workspace_items != WorkspaceItems::None || pass.outputs.size() != 1 ||
            pass.outputs[0].kind != ResourceKind::Output || !pass.blocks.empty() ||
            gpu.sampler_count > original.sampler_count || gpu.block_count > original.block_count ||
            (gpu.volume_units & ~original.volume_units) ||
            original.uses_frag_coord != other.uses_frag_coord ||
            original.uses_destination != other.uses_destination ||
            original.samples_borrowed_target != other.samples_borrowed_target ||
            original.requires_final_alpha != other.requires_final_alpha ||
            original.source_free != other.source_free || original.final_depth != other.final_depth)
            return fail(error, "unsupported diagnostic composite layout");
        const auto saved_stats = instance.stats;
        const auto saved_timing = instance.diagnostic_result;
        const auto saved_phase_cpu = instance.diagnostic_phase_cpu_ms;
        instance.diagnostic_result = {};
        instance.diagnostic_phase_cpu_ms = 0;
        instance.diagnostic_active = measure_timings;
        instance.diagnostic_alternative = &gpu;
        const bool result = render_window(source, target, WindowDrawMode::Replay, tick, error);
        instance.diagnostic_alternative = nullptr;
        instance.diagnostic_active = false;
        instance.diagnostic_replay_result = instance.diagnostic_result;
        instance.diagnostic_result = saved_timing;
        instance.diagnostic_phase_cpu_ms = saved_phase_cpu;
        instance.stats = saved_stats;
        return result;
    }
#endif
#endif
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
    bool Instance::diagnostic_solver_reset(const Instance &canonical, std::uint64_t tick,
        std::string &error) {
        error.clear();
        if (m_impl && m_impl != canonical.m_impl) {
            m_impl->solver_scratch = true;
            m_impl->solver_ready = false;
            m_impl->solver_sample = {};
        }
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !canonical.m_impl || m_impl == canonical.m_impl ||
            !m_impl->owner->armed || !canonical.m_impl->owner->armed ||
            canonical.m_impl->faulted || !m_impl->cpu || !canonical.m_impl->cpu ||
            !m_impl->cpu->window || !canonical.m_impl->cpu->window ||
            m_impl->capture_parent || m_impl->capture_lane_role || m_impl->capture_lane ||
            canonical.m_impl->capture_parent || canonical.m_impl->capture_lane_role ||
            canonical.m_impl->capture_lane || m_impl->continuation || canonical.m_impl->continuation)
            return fail(error, "unavailable diagnostic solver instances");
        auto &dst = *m_impl;
        const auto &src = *canonical.m_impl;
        const auto &a = dst.owner->package;
        const auto &b = src.owner->package;
        const auto &w = *src.cpu->window;
        if (!a.window_lifecycle || a.window_lifecycle->worker_version ||
            a.version != b.version || a.wasm != b.wasm || a.events != b.events ||
            a.bounds != b.bounds || a.blur_mask != b.blur_mask || a.environment != b.environment ||
            a.parameters != b.parameters || a.textures != b.textures || a.fields != b.fields ||
            a.buffers != b.buffers || a.meshes != b.meshes ||
            a.workspace_capture != b.workspace_capture || a.window_lifecycle != b.window_lifecycle ||
            a.continuations != b.continuations || a.environment.used() ||
            !a.fields.empty() || !a.buffers.empty() || !a.meshes.empty() ||
            !a.continuations.empty() ||
            dst.capture != src.capture || !w.has_commit || !w.has_stage ||
            !tick || w.staged.tick != tick || w.worker || dst.cpu->window->worker ||
            src.is_retired_window() || dst.is_retired_window())
            return fail(error, "incompatible diagnostic solver contract");
        const auto begin = a.window_lifecycle->raster_begin();
        if (a.passes.size() <= begin || b.passes.size() <= begin ||
            !std::equal(a.passes.begin(), a.passes.begin() + begin, b.passes.begin()))
            return fail(error, "incompatible diagnostic CPU declarations");
        const auto supported = [begin](const Package &p) {
            for (std::size_t i = begin; i < p.passes.size(); ++i) {
                const auto &pass = p.passes[i];
                if (!pass.cpu.empty() || !pass.kernel.empty() || pass.compute ||
                    pass.transform_feedback || pass.mesh >= 0 || !pass.blocks.empty() ||
                    pass.depth_test != DepthTest::Disabled || pass.workspace_items != WorkspaceItems::None)
                    return false;
                for (const auto &input : pass.inputs)
                    if (input.resource.kind != ResourceKind::Texture &&
                        input.resource.kind != ResourceKind::Source) return false;
                for (const auto output : pass.outputs)
                    if (output.kind != ResourceKind::Texture && output.kind != ResourceKind::Output) return false;
            }
            return true;
        };
        const auto &gpu = a.window_lifecycle->gpu_update;
        if (!supported(a) || !supported(b) ||
            (gpu && gpu->run_parameter && !w.staged_values[*gpu->run_parameter].integer))
            return fail(error, "unsupported or disabled diagnostic raster update");
        if (!gl_ok(error, "entering diagnostic solver reset")) return false;
        if (dst.first_owner.textures) {
            Extent extent{};
            for (std::size_t i = 0; i < a.textures.size(); ++i)
                if (dst.first_owner.textures & (std::uint32_t{1} << i)) {
                    if (!extent.width) extent = src.textures[i].size;
                    else if (extent != src.textures[i].size)
                        return fail(error, "incompatible first-owner diagnostic extents");
                }
            if (!dst.allocate_first_owner(extent, error)) return false;
        }
        if (!dst.diagnostic_copy_textures(src, error) ||
            !gl_ok(error, "restoring diagnostic solver reset state")) return false;
        auto &dw = *dst.cpu->window;
        dw.staged = w.staged;
        dw.staged_values = w.staged_values;
        dw.staged_capture_pixels = w.staged_capture_pixels;
        dw.has_stage = true;
        dst.solver_sample = {};
        dst.solver_sample.tick = tick;
        for (std::size_t i = 0; i < a.textures.size(); ++i)
            if (a.textures[i].image.empty()) {
                dst.solver_sample.grid_width = dst.textures[i].size.width;
                dst.solver_sample.grid_height = dst.textures[i].size.height;
                break;
            }
        dst.solver_canonical = canonical.m_impl;
        dst.faulted = false;
        dst.solver_ready = true;
        return true;
#else
        (void)canonical; (void)tick;
        return fail(error, "diagnostic solver requires WASM");
#endif
    }
    bool Instance::diagnostic_solver_sample(const Source &source, const Target &target,
        DiagnosticSolverSample &sample, std::string &error, bool measure_timings) {
        error.clear();
        if (!m_impl || !m_impl->solver_ready) return fail(error, "diagnostic solver requires reset");
        auto &self = *m_impl;
        self.solver_ready = false;
        const auto canonical = self.solver_canonical.lock();
        const auto *profile = std::getenv("HYPRIMATE_RASTER_PASS_PROFILE");
        if (!canonical || canonical->faulted || profile ||
            canonical->owns_texture(source.texture) || canonical->owns_texture(target.texture) ||
            source.destination_texture || source.lower_scene || source.environment.original ||
            source.environment.processed || source.environment.state || source.environment.disturbances ||
            !source.environment.interactions.empty() || !source.workspace_views.empty() ||
            source.workspace_scene || source.snapshot_sampling || target.composite || target.blur_mask ||
            !target.clips.empty()) {
            self.solver_sample = {};
            return fail(error, "unsupported or aliased diagnostic solver input");
        }
#ifdef HYPRIMATE_ENABLE_WASM
        if (!canonical->cpu || !canonical->cpu->window || !canonical->cpu->window->has_stage ||
            canonical->cpu->window->staged.tick != self.solver_sample.tick) {
            self.solver_sample = {};
            return fail(error, "diagnostic canonical stage changed");
        }
#endif
        if (target.framebuffer && glIsFramebuffer(target.framebuffer)) {
            const GLint previous = integer(GL_DRAW_FRAMEBUFFER_BINDING);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.framebuffer);
            bool aliased = false;
            const auto check_attachment = [&](GLenum point) {
                if (attachment(point, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_TEXTURE) return false;
                const auto name = static_cast<GLuint>(
                    attachment(point, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME));
                return name && (canonical->owns_texture(name) || self.owns_texture(name));
            };
            for (GLint i = 0; i < self.owner->limits.color_attachments; ++i)
                aliased |= check_attachment(GL_COLOR_ATTACHMENT0 + i);
            aliased |= check_attachment(GL_DEPTH_ATTACHMENT) || check_attachment(GL_STENCIL_ATTACHMENT);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous);
            if (!gl_ok(error, "validating diagnostic target attachments") || aliased) {
                self.solver_sample = {};
                if (error.empty()) error = "aliased diagnostic target attachment";
                return false;
            }
        }
        self.solver_measure = measure_timings;
        self.solver_sample.timing_measured = measure_timings;
        self.solver_running = true;
        const bool result = render_impl(source, target, false, error, true, WindowDrawMode::Replay,
            self.solver_sample.tick);
        self.solver_running = false;
        if (!result) { self.solver_sample = {}; return false; }
        sample = self.solver_sample;
        return true;
    }
    bool Instance::diagnostic_solver_read_texture(std::string_view name,
        DiagnosticTextureImage &image, std::string &error) const {
        error.clear();
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted ||
            (m_impl->solver_scratch && !m_impl->solver_ready && !m_impl->solver_sample.tick))
            return fail(error, "unavailable diagnostic texture");
        const auto &textures = m_impl->owner->package.textures;
        const auto found = std::ranges::find_if(textures, [&](const Texture &t) { return t.name == name; });
        if (found == textures.end()) return fail(error, "unknown diagnostic texture");
        if (!gl_ok(error, "entering diagnostic texture read")) return false;
        return m_impl->diagnostic_read_texture(static_cast<unsigned>(found - textures.begin()), image, error) &&
            gl_ok(error, "restoring diagnostic texture read state");
    }
#endif

    bool Instance::initialize(Program &program, unsigned width, unsigned height, std::string &error,
        std::size_t ancillary_bytes) {
        return initialize_profile(program, width, height, error, ancillary_bytes, std::nullopt);
    }
    bool Instance::initialize_continuation(Program &program, unsigned declaration,
        unsigned width, unsigned height, std::string &error, std::size_t ancillary_bytes) {
        if (m_impl) return fail(error, "continuation initialization requires a fresh instance");
        return initialize_profile(program, width, height, error, ancillary_bytes, declaration);
    }
    bool Instance::initialize_profile(Program &program, unsigned width, unsigned height, std::string &error,
        std::size_t ancillary_bytes, std::optional<unsigned> continuation) {
        error.clear();
        if (m_impl && m_impl->is_retired_window())
            return fail(error, "retired window instance cannot be reinitialized");
        if (!program.m_impl || !program.m_impl->armed) {
            return fail(error, "no prepared GLES shader program");
        }
        const auto &prepared = *program.m_impl;
        if (continuation && *continuation >= prepared.package.continuations.size())
            return fail(error, "unknown continuation declaration");
        const bool has_depth = std::ranges::any_of(prepared.package.passes, [](const Pass &pass) {
            return pass.depth_test != DepthTest::Disabled;
        });
        if ((prepared.compute_device || has_depth || prepared.has_custom_blend) &&
            !window_rectangles_allow_compute(prepared.limits)) {
            if (prepared.has_custom_blend)
                return fail(error,
                    "custom blend package cannot run with active EXT_window_rectangles state");
            return fail(error, prepared.compute_device ?
                "compute package cannot run with active EXT_window_rectangles state" :
                "depth package cannot run with active EXT_window_rectangles state");
        }
        if (has_depth && !validate_depth_state(prepared.limits, error)) return false;
        auto asset_budget_bytes = prepared.immutable_asset_bytes;
        if (continuation) asset_budget_bytes += sizeof(Impl::ContinuationState);
#ifdef HYPRIMATE_ENABLE_WASM
        if (prepared.cpu_module) {
            asset_budget_bytes += prepared.package.window_lifecycle &&
                prepared.package.window_lifecycle->capture_projection ?
                *prepared.cpu_module->declared_max_memory_bytes() : wasm::MemoryBytes;
            if (!continuation && prepared.package.window_lifecycle && prepared.package.window_lifecycle->worker_version)
                asset_budget_bytes += window_worker_staging_bytes() + wasm::WindowWorkerFiberStackBytes;
            if (!continuation && prepared.package.window_lifecycle && prepared.package.window_lifecycle->worker_version &&
                !prepared.package.continuations.empty()) {
                asset_budget_bytes += wasm::WindowWorkerContinuationMetadataBytes;
                for (const auto &declaration : prepared.package.continuations)
                    asset_budget_bytes += 4ULL * declaration.limits.packet_bytes;
            }
            if (!continuation && prepared.package.window_lifecycle && prepared.package.window_lifecycle->handoff_bytes) {
                // Reserve incoming, scratch, legacy receipts and presentation checkpoints.
                const auto &profile = *prepared.package.window_lifecycle;
                asset_budget_bytes += (6 + profile.presentation_checkpoints.value_or(0)) *
                    *profile.handoff_bytes;
            }
            // The shared portable field uploader may pad vec2/vec3 through a
            // reusable 1 MiB staging buffer. Reserve that capacity, not bytes/frame.
            if (prepared.compute_device) asset_budget_bytes += 1024 * 1024;
        }
#endif
        const Extent capture{width, height};
        if (m_impl && m_impl->owner == program.m_impl && m_impl->continuation == continuation &&
            m_impl->capture == capture && !m_impl->faulted) {
            if (!m_impl->budget_fits(m_impl->owned_budget_bytes(), asset_budget_bytes, ancillary_bytes)) {
                return fail(error, "shader instance exceeds its 128 MiB storage budget");
            }
            m_impl->asset_budget_bytes = asset_budget_bytes;
            m_impl->ancillary_bytes = ancillary_bytes;
            return true;
        }
        if (m_impl && m_impl->owner == program.m_impl && m_impl->continuation == continuation &&
            prepared.package.window_lifecycle)
            return fail(error, "window lifecycle storage cannot be resized");
        if (m_impl && m_impl->owner == program.m_impl && m_impl->continuation == continuation &&
            !m_impl->faulted && capture.bounded() &&
            m_impl->owner->limits.viewport_fits(width, height)) {
            const auto &textures = m_impl->owner->package.textures;
            bool same_storage = true;
            for (std::size_t i = 0; i < textures.size(); ++i) {
                if (textures[i].image.empty() &&
                    texture_extent(textures[i].size, capture) != m_impl->textures[i].size) {
                    same_storage = false;
                    break;
                }
            }
            for (std::size_t i = 0; i < m_impl->fields.size(); ++i) {
                const auto &desc = m_impl->owner->package.fields[i];
                auto domain = desc.domain.value_or(compute::Domain{});
                if (desc.scale) {
                    const auto resolved = texture_extent(Size{.scale = {*desc.scale, *desc.scale}}, capture);
                    domain = {resolved.width, resolved.height, 1};
                }
                same_storage &= m_impl->fields[i].descriptor == compute::FieldDesc{desc.type, domain};
            }
            if (same_storage) {
                if (!m_impl->budget_fits(m_impl->owned_budget_bytes(), asset_budget_bytes, ancillary_bytes)) {
                    return fail(error, "shader instance exceeds its 128 MiB storage budget");
                }
                m_impl->capture = capture;
                m_impl->asset_budget_bytes = asset_budget_bytes;
                m_impl->ancillary_bytes = ancillary_bytes;
                return true;
            }
        }
        if (!gl_ok(error, "entering instance preparation")) {
            return false;
        }
        // Allocating GL resources also mutates bindings that the caller's active TF may need.
        if (integer(GL_TRANSFORM_FEEDBACK_ACTIVE) && !integer(GL_TRANSFORM_FEEDBACK_PAUSED)) {
            return fail(error, "caller transform feedback is active and unpaused");
        }
        auto instance = std::make_shared<Impl>();
        instance->owner = program.m_impl;
        instance->continuation = continuation;
        if (continuation) instance->continuation_state = std::make_unique<Impl::ContinuationState>();
        instance->ancillary_bytes = ancillary_bytes;
        instance->asset_budget_bytes = asset_budget_bytes;
        if (m_impl && (m_impl->capture_lane ||
            (m_impl->owner->package.window_lifecycle &&
             m_impl->owner->package.window_lifecycle->capture_projection) ||
            (prepared.package.window_lifecycle && prepared.package.window_lifecycle->capture_projection)))
            instance->capture_parent = m_impl.get();
        if (!instance->budget_fits(0, asset_budget_bytes, ancillary_bytes))
            return fail(error, "shader instance exceeds its 128 MiB storage budget");
        instance->capture = capture;
#ifdef HYPRIMATE_ENABLE_WASM
        if (prepared.cpu_module && !instance->initialize_cpu(error)) return false;
#endif
        if (!instance->allocate(error)) {
            discard_errors();
            return false;
        }
        if (!gl_ok(error, "restoring caller state after instance preparation")) {
            return false;
        }
        instance->capture_parent = nullptr;
        // A changed resource set is a new, unprimed simulation transaction.
        // Carrying only matching field sides into it would run initialization
        // again on preserved data while the other resources start from scratch.
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
        if (instance->owner->benchmark_workload) {
            instance->benchmark_cpu = std::make_unique<compute::fixture::NestedCpuAdapter>(
                *instance->owner->benchmark_workload, instance->fields.front().descriptor.domain);
        }
#endif
        m_impl = std::move(instance);
        return true;
    }

    bool Instance::fits_ancillary(std::uint64_t retained, std::uint64_t additional) const noexcept {
        if (retained > MAX_INSTANCE_BYTES || additional > MAX_INSTANCE_BYTES - retained) return false;
        return !m_impl || m_impl->budget_fits(m_impl->owned_budget_bytes(),
            m_impl->asset_budget_bytes, retained + additional);
    }
    bool Instance::fits_window_output(unsigned width, unsigned height,
        std::uint64_t ancillary) const noexcept {
        if (!m_impl || !m_impl->owner->package.window_lifecycle) return false;
        const auto &instance = *m_impl;
        const Extent size{width, height};
        if (!size.bounded()) return false;
        auto owned = instance.owned_budget_bytes();
        if (instance.owner->final_depth) {
            owned -= Impl::WindowOutputDepth::bytes(instance.window_depth.size);
            owned += Impl::WindowOutputDepth::bytes(size);
        }
        return instance.budget_fits(instance.owned_budget_bytes(), instance.asset_budget_bytes, ancillary) &&
            instance.budget_fits(owned, instance.asset_budget_bytes, ancillary);
    }



    void Instance::advance(const Frame &frame) noexcept {
        if (!m_impl || m_impl->owner->package.window_lifecycle ||
            (m_impl->have_tick && frame.tick <= m_impl->pending_frame.frame.tick)) {
            return;
        }
        auto &instance = *m_impl;
        const auto delta = instance.pending ? instance.pending_frame.frame.delta : 0;
        if (frame.seed != instance.pending_frame.frame.seed) {
            instance.pending_frame.seed = seed_values(frame.seed);
        }
        instance.pending_frame.frame = frame;
        instance.pending_frame.frame.delta += delta;
        instance.have_tick = true;
        instance.pending = true;
    }

    GLuint Instance::exported_texture(Ref resource) const noexcept {
        if (!m_impl || !m_impl->primed || m_impl->faulted || !m_impl->owner->armed) return 0;
        const auto &env = m_impl->owner->package.environment;
        return env.state == resource || env.emit == resource ? m_impl->texture(resource, {}) : 0;
    }

    bool Instance::render(const Source &source, const Target &target, bool advance_simulation,
        std::string &error) {
        return render_impl(source, target, advance_simulation, error, false, WindowDrawMode::Replay, 0);
    }

    bool Instance::render_source_free(const Target &target, bool advance_simulation,
        std::string &error) {
        if (m_impl && m_impl->continuation)
            return fail(error, "continuation replay requires committed host layers");
        return render_impl({}, target, advance_simulation, error, false, WindowDrawMode::Replay, 0, true);
    }
    bool Instance::can_update_continuation_buffers() const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->armed || !m_impl->owner->armed || m_impl->faulted ||
            !m_impl->continuation || !m_impl->continuation_state || !m_impl->primed || !m_impl->cpu ||
            m_impl->continuation_state->candidate || m_impl->continuation_state->updating)
            return false;
        const auto &package = m_impl->owner->package;
        const auto &decl = package.continuations[*m_impl->continuation];
        bool update = false;
        for (std::size_t i = decl.begin; i < decl.end; ++i) {
            const auto &pass = package.passes[i];
            if (pass.phase == Phase::Render) continue;
            if (pass.cpu.empty() || !pass.kernel.empty() || pass.compute ||
                !std::ranges::all_of(pass.outputs,
                    [](Ref ref) { return ref.kind == ResourceKind::Buffer; }))
                return false;
            update |= pass.phase == Phase::Update;
        }
        return update;
#else
        return false;
#endif
    }

    bool Instance::update_continuation_buffers(const HyprimateContinuationScreenV1 &screen,
        const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs,
        HyprimateContinuationFrameResultV1 &result, std::span<HyprimateContinuationDrawV1> draws,
        std::string &error, std::span<const HyprimateContinuationNoticeV1> notices) {
        error.clear();
        if (!can_update_continuation_buffers())
            return fail(error, "continuation buffer update is not eligible");
        // Context identity is a host precondition; GL names cannot prove it.
        if (!gl_ok(error, "entering continuation buffer update")) return false;
        if (!glGetString(GL_VERSION)) return fail(error, "continuation buffer update requires a current GLES context");
        const auto &self = *m_impl;
        const auto &package = self.owner->package;
        const auto &decl = package.continuations[*self.continuation];
        for (std::size_t i = decl.begin; i < decl.end; ++i) {
            const auto &pass = package.passes[i];
            if (pass.phase != Phase::Update) continue;
            for (const auto ref : pass.outputs)
                if (!glIsBuffer(self.buffer(ref)))
                    return fail(error, "continuation buffer storage is unavailable");
        }
        if (!gl_ok(error, "validating continuation buffer storage")) return false;
        return update_continuation_impl(screen, output, inputs, nullptr, result, draws, error, notices);
    }


    bool Instance::update_continuation(const HyprimateContinuationScreenV1 &screen,
        const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs, const Target &scratch,
        HyprimateContinuationFrameResultV1 &result, std::span<HyprimateContinuationDrawV1> draws,
        std::string &error, std::span<const HyprimateContinuationNoticeV1> notices) {
        return update_continuation_impl(screen, output, inputs, &scratch, result, draws, error, notices);
    }

    bool Instance::update_continuation_impl(const HyprimateContinuationScreenV1 &screen,
        const HyprimateContinuationOutputV1 &output, std::span<const ContinuationInput> inputs, const Target *scratch,
        HyprimateContinuationFrameResultV1 &result, std::span<HyprimateContinuationDrawV1> draws,
        std::string &error, std::span<const HyprimateContinuationNoticeV1> notices) {
        error.clear();
        if (!m_impl || !m_impl->continuation || !m_impl->continuation_state ||
            !m_impl->owner->armed || m_impl->faulted)
            return fail(error, "no usable continuation consumer");
        auto &self = *m_impl;
        auto &state = *self.continuation_state;
        const auto &decl = self.owner->package.continuations[*self.continuation];
        if (state.candidate || state.updating || !screen.tick ||
            (self.have_tick && screen.tick <= self.pending_frame.frame.tick) ||
            !std::isfinite(screen.elapsed_s) || !std::isfinite(screen.delta_s) ||
            screen.elapsed_s < 0 || (state.screen.tick && screen.elapsed_s < state.screen.elapsed_s) ||
            screen.elapsed_s > std::numeric_limits<float>::max() ||
            screen.delta_s < 0 || screen.delta_s > 0.25 || !screen.width || !screen.height ||
            screen.width != self.capture.width || screen.height != self.capture.height ||
            screen.reserved[0] || screen.reserved[1] || draws.size() < decl.max_draws)
            return fail(error, "invalid or duplicate continuation screen tick");
        if (!std::isfinite(output.logical[0]) || !std::isfinite(output.logical[1]) ||
            !std::isfinite(output.logical[2]) || !std::isfinite(output.logical[3]) ||
            output.logical[2] <= 0 || output.logical[3] <= 0 ||
            !std::isfinite(output.logical[0] + output.logical[2]) ||
            !std::isfinite(output.logical[1] + output.logical[3]) ||
            !std::isfinite(output.scale) || output.scale <= 0 ||
            (output.special_scope && output.special_scope == output.regular_scope) || !output.stream_seed ||
            (state.screen.tick && (state.output.stream_seed != output.stream_seed ||
                state.output.regular_scope != output.regular_scope ||
                state.output.special_scope != output.special_scope)))
            return fail(error, "invalid continuation output facts");
        std::size_t records = 0, bytes = 0;
        const auto valid_scope = [&](std::uint32_t tag) {
            if (!tag) return !output.regular_scope && !output.special_scope;
            return tag == output.regular_scope || tag == output.special_scope;
        };
        if (notices.size() > 768) return fail(error, "too many continuation notices");
        for (const auto &notice : notices) {
            if (!notice.producer_token || !valid_scope(notice.scope_tag) ||
                notice.kind > HYPRIMATE_CONTINUATION_OWNER_DETACHED || notice.reserved ||
                !std::isfinite(notice.progress) || notice.progress < 0 || notice.progress > 1)
                return fail(error, "invalid continuation notice");
        }
        for (const auto &input : inputs) {
            if (!input.producer_token || !valid_scope(input.scope_tag) ||
                !std::isfinite(input.progress) || input.progress < 0 ||
                input.progress > 1 || input.records.size() % decl.limits.stride)
                return fail(error, "invalid continuation intake metadata");
            const auto count = input.records.size() / decl.limits.stride;
            if (count > decl.limits.tick_records - records ||
                input.records.size() > decl.limits.tick_bytes - bytes ||
                !valid_continuation_records(decl, static_cast<std::uint32_t>(count), input.records))
                return fail(error, "invalid continuation intake packet");
            records += count;
            bytes += input.records.size();
        }
        if (records > 1024) return fail(error, "too many continuation records");
        state.screen = screen;
        state.output = output;
        state.inputs = inputs;
        state.records = static_cast<std::uint32_t>(records);
        state.notices = notices;
        state.record_read.fill(false);
        state.notice_read.fill(false);
        state.unread_records = records;
        state.unread_notices = notices.size();
        state.result = {};
        state.result_written = false;
        state.instance_prefixes.fill(std::nullopt);
        state.prefix_uploaded = false;
        state.prefix_vertices = 0;
        state.accounted.fill(false);
        state.updating = true;
        struct ClearInput {
            Impl::ContinuationState &state;
            ~ClearInput() { state.inputs = {}; state.notices = {}; state.updating = false; }
        } clear{state};
        Frame frame{};
        frame.tick = screen.tick;
        frame.elapsed = static_cast<float>(screen.elapsed_s);
        frame.delta = static_cast<float>(screen.delta_s);
        frame.width = static_cast<float>(screen.width);
        frame.height = static_cast<float>(screen.height);
        self.pending_frame.frame = frame;
        self.have_tick = self.pending = true;
        bool updated = false;
        if (scratch) {
            updated = render_impl({}, *scratch, true, error, false, WindowDrawMode::Replay, 0, true, true);
        } else {
#ifdef HYPRIMATE_ENABLE_WASM
            const auto fuel = self.owner->package.window_lifecycle->fuel_per_quantum.value_or(wasm::FuelPerTick);
            if (auto started = self.cpu->instance.begin_tick(fuel); !started) {
                error = "WASM tick: " + started.error();
            } else {
                updated = true;
                const auto &passes = self.owner->package.passes;
                for (std::size_t i = decl.begin; i < decl.end; ++i) {
                    if (passes[i].phase == Phase::Update &&
                        !self.cpu_phase_pass(i, Phase::Update, self.pending_frame, error)) {
                        updated = false;
                        break;
                    }
                }
                if (updated) updated = gl_ok(error, "restoring caller state after continuation update");
                if (updated) {
                    self.committed_frame = self.pending_frame;
                    self.pending = false;
                    self.primed = true;
                }
            }
#endif
        }
        if (!updated || !state.result_written) {
            self.faulted = true;
            state.instance_prefixes.fill(std::nullopt);
            if (error.empty()) error = "continuation update omitted frame result";
            return false;
        }
        state.candidate = true;
        result = state.result;
        std::copy_n(state.draws.begin(), result.draw_count, draws.begin());
        return true;
    }

    bool Instance::render_continuation(unsigned draw, const Target &target,
        const EnvironmentInputs *borrowed_environment, std::string &error) {
        error.clear();
        if (!m_impl || !m_impl->continuation_state || m_impl->faulted ||
            !m_impl->continuation_state->candidate || draw >= m_impl->continuation_state->result.draw_count ||
            m_impl->continuation_state->accounted[draw])
            return fail(error, "invalid continuation candidate draw");
        auto &state = *m_impl->continuation_state;
        state.selected = draw;
        const auto &decl = m_impl->owner->package.continuations[*m_impl->continuation];
        const auto slice = std::find_if(decl.slices.begin(), decl.slices.end(), [&](const auto &item) {
            return static_cast<unsigned>(item.placement) == state.draws[draw].placement;
        });
        if (slice == decl.slices.end()) {
            state.instance_prefixes.fill(std::nullopt);
            m_impl->faulted = true;
            return fail(error, "undeclared placement");
        }
        const auto &passes = m_impl->owner->package.passes;
        state.selected_has_mesh_output = std::any_of(passes.begin() + slice->begin, passes.begin() + slice->end,
            [](const Pass &item) {
                return item.mesh >= 0 && std::ranges::any_of(item.outputs,
                    [](Ref ref) { return ref.kind == ResourceKind::Output; });
            });
        const bool wallpaper = decl.wallpaper == ContinuationWallpaper::Original;
        if (!wallpaper && borrowed_environment)
            return fail(error, "continuation wallpaper input is not declared");
        Source source{};
        if (borrowed_environment) {
            const auto &env = *borrowed_environment;
            const auto finite = [](const auto &values) {
                return std::ranges::all_of(values, [](float value) { return std::isfinite(value); });
            };
            if (!env.original || env.processed || env.state || env.disturbances || !env.interactions.empty() ||
                env.original == target.texture || m_impl->owns_texture(env.original) || !glIsTexture(env.original) ||
                !finite(env.output_origin) ||
                !std::isfinite(env.output_origin[0] + env.output_size[0]) ||
                !std::isfinite(env.output_origin[1] + env.output_size[1]) ||
                !valid_source_uv(env.output_rect) || !valid_source_uv(env.original_uv))
                return fail(error, "invalid or aliased borrowed wallpaper input");
            source.environment = env;
        }
        if (!render_impl(source, target, false, error, false, WindowDrawMode::Replay, 0, true)) {
            m_impl->faulted = true;
            state.instance_prefixes.fill(std::nullopt);
            return false;
        }
        state.accounted[draw] = true;
        return true;
    }
    bool Instance::skip_continuation_draw(unsigned draw) noexcept {
        if (!m_impl || m_impl->faulted || !m_impl->continuation_state ||
            !m_impl->continuation_state->candidate || draw >= m_impl->continuation_state->result.draw_count ||
            m_impl->continuation_state->accounted[draw]) return false;
        m_impl->continuation_state->accounted[draw] = true;
        return true;
    }
    bool Instance::accept_continuation(std::uint64_t tick) noexcept {
        if (!m_impl || m_impl->faulted || !m_impl->continuation_state ||
            !m_impl->continuation_state->candidate || tick != m_impl->continuation_state->screen.tick)
            return false;
        auto &state = *m_impl->continuation_state;
        if (!std::all_of(state.accounted.begin(), state.accounted.begin() + state.result.draw_count,
                [](bool value) { return value; })) return false;
        state.candidate = false;
        state.instance_prefixes.fill(std::nullopt);
        return true;
    }
    void Instance::reject_continuation() noexcept {
        if (m_impl && m_impl->continuation_state && m_impl->continuation_state->candidate) {
            m_impl->continuation_state->instance_prefixes.fill(std::nullopt);
            m_impl->faulted = true;
        }
    }

    const WindowPose *Instance::retired_window_pose(std::uint64_t serial) const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && m_impl->armed && m_impl->owner->armed && !m_impl->faulted &&
            m_impl->retired_window && serial && m_impl->retired_window->serial == serial)
            return &m_impl->retired_window->pose;
#else
        (void)serial;
#endif
        return nullptr;
    }

    const WindowPose *Instance::window_pose(WindowPoseSelection selection) const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted || !m_impl->cpu || !m_impl->cpu->window)
            return nullptr;
        const auto &w = *m_impl->cpu->window;
        if (const auto &worker = w.worker;
            worker && (worker->completed || !worker->lease.live() || worker->lease.failed()))
            return nullptr;
        if (selection == WindowPoseSelection::Staged) return w.has_stage ? &w.staged : nullptr;
        if (selection == WindowPoseSelection::Committed) return w.has_commit ? &w.committed : nullptr;
#else
        (void)selection;
#endif
        return nullptr;
    }

    std::uint64_t Instance::window_worker_serial(bool staged) const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && m_impl->cpu && m_impl->cpu->window && m_impl->cpu->window->worker) {
            const auto &worker = *m_impl->cpu->window->worker;
            return staged && worker.pin ? worker.pin.serial() : worker.committed_serial;
        }
#else
        (void)staged;
#endif
        return 0;
    }
    bool Instance::set_window_handoff(std::span<const std::byte> bytes, std::uint64_t producer_serial) {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window || m_impl->faulted ||
            !m_impl->owner->package.window_lifecycle->handoff_bytes ||
            m_impl->owner->package.window_lifecycle->worker_version != 3 ||
            !(m_impl->owner->package.supports(Event::Close) ||
              m_impl->owner->package.supports(Event::Move) ||
              m_impl->owner->package.supports(Event::Resize)) ||
            m_impl->cpu->window->accepted_tick ||
            bytes.size() != *m_impl->owner->package.window_lifecycle->handoff_bytes || !producer_serial)
            return false;
        auto &incoming = m_impl->cpu->window->incoming_handoff;
        if (!incoming.bytes.empty()) return false;
        incoming.bytes.assign(bytes.begin(), bytes.end());
        incoming.serial = producer_serial;
        return true;
#else
        (void)bytes; (void)producer_serial;
        return false;
#endif
    }

    WindowHandoff Instance::take_window_handoff() noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && !m_impl->faulted && m_impl->cpu && m_impl->cpu->window) {
            auto &w = *m_impl->cpu->window;
            if (w.worker && (!w.worker->lease.live() || w.worker->lease.failed())) {
                w.scene_handoff = {};
                return {};
            }
            if (w.worker && m_impl->owner->package.window_lifecycle &&
                m_impl->owner->package.window_lifecycle->presentation_checkpoints) {
                const auto *selected = w.worker->presentation.select_continuation();
                if (!selected || selected->handoff.empty()) return {};
                try { return {.bytes = selected->handoff, .serial = selected->serial}; }
                catch (...) { return {}; }
            }
            if (w.worker) return std::exchange(w.scene_handoff, {});
            if (!w.has_commit) { w.committed_handoff = {}; return {}; }
            return std::exchange(w.committed_handoff, {});
        }
#endif
        return {};
    }


    bool Instance::render_window(const Source &source, const Target &target, WindowDrawMode mode,
        std::uint64_t expected_tick, std::string &error) {
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && mode == WindowDrawMode::Owner && !m_impl->diagnostic_enabled &&
            !m_impl->capture_lane_role && m_impl->cpu && m_impl->cpu->window &&
            m_impl->cpu->window->observation.event == HYPRIMATE_CLOSE &&
            m_impl->smoke_live.frames < 4 && smoke_live_timing_enabled()) {
            auto &instance = *m_impl;
            auto &live = instance.smoke_live;
            ++live.frames;
            live.active = true;
            std::fprintf(stderr,
                "smoke-live-frame number=%u observation_tick=%llu observe_wall_ms=%.9f observe_thread_cpu_ms=%.9f project_wall_ms=%.9f project_thread_cpu_ms=%.9f intrusive=1 watchdog_inference=invalid\n",
                live.frames, static_cast<unsigned long long>(live.tick), live.observe_wall,
                live.observe_cpu, live.project_wall, live.project_cpu);
            const bool result = render_impl(source, target, false, error, true, mode, expected_tick);
            live.active = false;
            for (unsigned i = 0; i < instance.owner->package.textures.size(); ++i) {
                if (!(live.first_owner_textures & (std::uint32_t{1} << i))) continue;
                const auto &desc = instance.owner->package.textures[i];
                std::fprintf(stderr,
                    "smoke-live-first-owner texture=%u extent=%u,%u internal_format=0x%x ping_pong=%u\n",
                    i, live.first_owner_extent.width, live.first_owner_extent.height,
                    pixel_format(desc.format).internal, desc.ping_pong ? 1U : 0U);
            }
            std::fprintf(stderr, "smoke-live-frame-result success=%u\n", result ? 1U : 0U);
            return result;
        }
#endif
        if (m_impl && m_impl->diagnostic_enabled && mode == WindowDrawMode::Owner) {
            auto &instance = *m_impl;
            instance.diagnostic_result = {};
            instance.diagnostic_phase_cpu_ms = 0;
            instance.diagnostic_active = true;
            const double start = thread_cpu_ms();
            const bool result = render_impl(source, target, false, error, true, mode, expected_tick);
            instance.diagnostic_result.bookkeeping_cpu_ms =
                std::max(0.0, thread_cpu_ms() - start - instance.diagnostic_phase_cpu_ms);
            instance.diagnostic_active = false;
            return result;
        }
#endif
        return render_impl(source, target, false, error, true, mode, expected_tick);
    }

    bool Instance::render_capture(const Source &source, const Target &target, std::string &error) {
#ifdef HYPRIMATE_ENABLE_WASM
        error.clear();
        if (!m_impl || !m_impl->capture_lane || !m_impl->capture_lane->cpu ||
            !m_impl->capture_lane->cpu->window || !m_impl->capture_lane->cpu->window->has_stage) {
            discard_capture();
            return fail(error, "no staged capture projection");
        }
        struct CaptureGuard {
            Instance &parent;
            bool committed = false;
            ~CaptureGuard() { if (!committed) parent.discard_capture(); }
        } capture_guard{*this};
        auto &lane = *m_impl->capture_lane;
        if (!lane.capture_storage_allocated) {
            const auto &pixels = lane.cpu->window->staged_capture_pixels;
            const double width = std::ceil(pixels[0]), height = std::ceil(pixels[1]);
            if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || height < 1 ||
                width > MAX_EXTENT || height > MAX_EXTENT) {
                return fail(error, "capture dimensions exceed the GLES/bounded extent");
            }
            lane.capture = {static_cast<unsigned>(width), static_cast<unsigned>(height)};
            if (!gl_ok(error, "entering capture instance preparation") ||
                (integer(GL_TRANSFORM_FEEDBACK_ACTIVE) && !integer(GL_TRANSFORM_FEEDBACK_PAUSED))) {
                if (error.empty()) error = "caller transform feedback is active and unpaused";
                return false;
            }
            if (!lane.allocate(error) || !gl_ok(error, "restoring caller state after capture preparation")) {
                discard_errors();
                return false;
            }
            lane.capture_storage_allocated = true;
        }
        Instance draw;
        draw.m_impl = std::shared_ptr<Impl>(m_impl, &lane);
        const bool result = draw.render_impl(source, target, false, error, true, WindowDrawMode::Replay, 0);
        draw.m_impl.reset();
        capture_guard.committed = result;
        return result;
#else
        (void)source; (void)target;
        return fail(error, "this build does not enable the WASM effect runtime");
#endif
    }

    bool Instance::render_window_pair(const Source &source, const Target &color, WindowDrawMode mode,
        std::uint64_t expected_tick, const WindowMatteTarget *matte, std::string &error) {
        if (color.blur_mask) return fail(error, "window pair requires a color target");
        if (!matte) return render_window(source, color, mode, expected_tick, error);

        const auto *staged = mode == WindowDrawMode::Owner ? window_pose(WindowPoseSelection::Staged) : nullptr;
        const auto *pose = staged ? staged : window_pose(WindowPoseSelection::Committed);
        if (!pose) return fail(error, "window pair has no selected pose");
        const auto &package = m_impl->owner->package;
        const auto &profile = *package.window_lifecycle;
        if (pose->tick != expected_tick &&
                (staged || mode != WindowDrawMode::Owner || !profile.normalized_worker()))
            return fail(error, "window pair has no exact selected pose");
        const bool closing = pose->frame.event == Event::Close;
        if (!package.blur_mask ||
                (closing && profile.close_blur.value_or(WindowCloseBlur::Posed) != WindowCloseBlur::Posed))
            return fail(error, "selected window pose does not support a posed matte");
        const bool shape = closing || profile.blur_source.value_or(WindowBlurSource::Shape) == WindowBlurSource::Shape;
        if ((closing && source.snapshot_sampling) || shape != (matte->shape != nullptr) ||
                !matte->framebuffer || !matte->texture ||
                matte->framebuffer == color.framebuffer || matte->texture == color.texture ||
                matte->texture == source.texture ||
                (matte->shape && (matte->shape->texture == color.texture ||
                    matte->shape->texture == source.texture ||
                    matte->shape->width != source.width || matte->shape->height != source.height ||
                    matte->shape->uv != source.uv ||
                    matte->shape->snapshot_sampling != source.snapshot_sampling)))
            return fail(error, "invalid private window matte lease");

        auto mask = color;
        mask.framebuffer = matte->framebuffer;
        mask.texture = matte->texture;
        mask.blur_mask = true;
        mask.submitted = nullptr;
        struct PairTransactionGuard {
            Impl &instance;
            ~PairTransactionGuard() {
                instance.pair_replay_active = false;
                instance.pair_replay_staged = false;
                instance.defer_pair_promotion = false;
                instance.pair_stateful_update = false;
            }
        } transaction{*m_impl};
        m_impl->defer_pair_promotion = mode == WindowDrawMode::Owner;
        m_impl->pair_stateful_update = false;
        const auto uploaded_before = m_impl->stats.upload_bytes;
        if (!render_window(source, color, mode, expected_tick, error)) return false;
        auto mask_source = source;
        mask_source.lower_scene = 0;
        m_impl->pair_replay_active = true;
        m_impl->pair_replay_staged = staged != nullptr;
        if (shape) {
            // Change only the primary sampler to the host pre-approved shape.
            // Do not lend the lower-scene image to the matte.
            mask_source.texture = matte->shape->texture;
            mask_source.snapshot_sampling = matte->shape->snapshot_sampling;
        }
        const bool matte_rendered = render_window(mask_source, mask, WindowDrawMode::Replay, expected_tick, error);
        m_impl->pair_replay_active = false;
        m_impl->pair_replay_staged = false;
        if (!matte_rendered) {
            // Staged uploads reuse the committed buffers; they cannot be exposed
            // as the old pose after a failed matte. Fault rather than copy them.
            if (mode == WindowDrawMode::Owner && (m_impl->pair_stateful_update ||
                    m_impl->stats.upload_bytes != uploaded_before)) {
                m_impl->faulted = true;
#ifdef HYPRIMATE_ENABLE_WASM
                m_impl->cancel_window_worker();
#endif
            }
            return false;
        }
        if (mode == WindowDrawMode::Owner) {
            m_impl->promote_window_owner();
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
            if (profile.worker_version)
                perf::worker_receipt::stage(static_cast<std::uint32_t>(pose->frame.event),
                    window_worker_serial(false), expected_tick);
#endif
        }
        return true;
    }
    bool Instance::render_retired_window(const Source &source, const Target &target,
        std::uint64_t serial, unsigned width, unsigned height, std::string &error) {
        if (!retired_window_pose(serial)) return fail(error, "invalid retired window serial");
        if (!width || !height) return fail(error, "invalid retired presentation extent");
        return render_impl(source, target, false, error, true, WindowDrawMode::Replay, serial,
            false, false, width, height);
    }


    void Instance::revoke_window_worker() noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && m_impl->cpu && m_impl->cpu->window && m_impl->cpu->window->worker) {
            m_impl->faulted = true;
            m_impl->cancel_window_worker();
        }
#endif
    }
    void Instance::note_owner_frame(std::uint64_t monitor, std::uint64_t frame) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->presentation_checkpoints) return;
        auto *worker = m_impl->cpu->window->worker.get();
        if (!worker || !worker->lease.live() || !worker->presentation.advance_owner_frame(monitor, frame)) return;
        const auto *confirmed = worker->presentation.select_continuation();
        const auto floor = worker->presentation.retain_from_serial();
        worker->lease.set_presentation_serials(confirmed ? confirmed->serial : 0, 0,
            floor ? floor : worker->committed_serial);
#else
        (void)monitor; (void)frame;
#endif
    }
    bool Instance::note_owner_draw(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle) return false;
        auto &window = *m_impl->cpu->window;
        const auto &profile = *m_impl->owner->package.window_lifecycle;
        if (!profile.presentation_checkpoints || !window.worker ||
            serial != window.worker->committed_serial || !window.worker->lease.live()) return false;
        const bool motion = window.committed.frame.event == Event::Move ||
            window.committed.frame.event == Event::Resize;
        if (profile.handoff_bytes && (motion || !window.committed_handoff.bytes.empty()) &&
            (window.committed_handoff.serial != serial ||
                window.committed_handoff.bytes.size() != *profile.handoff_bytes)) return false;
        try {
            auto &worker = *window.worker;
            const bool noted = worker.presentation.note_owner_draw(serial, monitor, frame,
                window.committed_handoff.bytes, *profile.presentation_checkpoints);
            const auto *confirmed = worker.presentation.select_continuation();
            worker.lease.set_presentation_serials(confirmed ? confirmed->serial : 0, 0,
                worker.presentation.retain_from_serial());
            return noted;
        } catch (...) { return false; }
#else
        (void)serial; (void)monitor; (void)frame;
        return false;
#endif
    }
    bool Instance::confirm_presented(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
        PresentationProvenance provenance) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->presentation_checkpoints) return false;
        auto *worker = m_impl->cpu->window->worker.get();
        if (!worker || !worker->lease.live() ||
            !worker->presentation.confirm_presented(serial, monitor, frame, provenance)) return false;
        const auto *selected = worker->presentation.select_continuation();
        worker->lease.set_presentation_serials(selected ? selected->serial : 0, 0,
            worker->presentation.retain_from_serial());
        return true;
#else
        (void)serial; (void)monitor; (void)frame; (void)provenance;
        return false;
#endif
    }
    void Instance::discard_pending_presentation(std::uint64_t serial, std::uint64_t monitor,
        std::uint64_t frame) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && m_impl->cpu && m_impl->cpu->window && m_impl->cpu->window->worker)
            m_impl->cpu->window->worker->presentation.discard_pending(serial, monitor, frame);
#else
        (void)serial; (void)monitor; (void)frame;
#endif
    }
    std::uint64_t Instance::select_continuation() const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->presentation_checkpoints) return 0;
        const auto *worker = m_impl->cpu->window->worker.get();
        const auto *selected = worker ? worker->presentation.select_continuation() : nullptr;
        if (!selected) return 0;
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        if (perf::worker_receipt::enabled())
            std::fprintf(stderr, "[hyprimate] window worker continuation provenance=%s serial=%llu monitor=%llu frame=%llu\n",
                selected->provenance == PresentationProvenance::Exact ? "exact" : "best-effort",
                static_cast<unsigned long long>(selected->serial),
                static_cast<unsigned long long>(selected->monitor),
                static_cast<unsigned long long>(selected->frame));
#endif
        return selected->serial;
#else
        return 0;
#endif
    }
    std::uint64_t Instance::pending_drawn_serial() const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle ||
            !m_impl->owner->package.window_lifecycle->presentation_checkpoints) return 0;
        const auto *worker = m_impl->cpu->window->worker.get();
        const auto *pending = worker ? worker->presentation.newest_pending() : nullptr;
        return pending ? pending->serial : 0;
#else
        return 0;
#endif
    }


    bool Instance::accept_window_worker_raster(std::uint64_t serial) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!serial || !m_impl || m_impl->faulted || !m_impl->owner->armed ||
            !m_impl->cpu || !m_impl->cpu->window) return false;
        auto &window = *m_impl->cpu->window;
        auto *worker = window.worker.get();
        if (!worker || !window.has_commit || worker->completed || worker->closing_requested ||
            !worker->lease.live() || worker->lease.failed() ||
            serial > worker->committed_serial || serial <= worker->accepted_serial)
            return false;
        const auto matches = [&](const WindowHandoff &handoff) {
            return handoff.serial == serial && !handoff.bytes.empty();
        };
        const WindowHandoff *checkpoint = matches(window.committed_handoff) ? &window.committed_handoff : nullptr;
        for (const auto &receipt : window.handoff_receipts)
            if (!checkpoint && matches(receipt.handoff)) checkpoint = &receipt.handoff;
        const bool motion_checkpoint = window.committed.frame.event == Event::Move ||
            window.committed.frame.event == Event::Resize;
        if (motion_checkpoint && m_impl->owner->package.window_lifecycle->handoff_bytes && !checkpoint)
            return false;
        WindowHandoff accepted;
        if (checkpoint) {
            try { accepted = *checkpoint; }
            catch (...) { return false; }
        }
        worker->lease.acknowledge_scene(serial);
        worker->accepted_serial = serial;
        if (checkpoint) window.scene_handoff = std::move(accepted);
        return true;
#else
        (void)serial;
        return false;
#endif
    }

#ifdef HYPRIMATE_ENABLE_WASM
    static void suspend_open_worker_for_close(WindowState &window) noexcept {
        auto &worker = *window.worker;
        worker.pending_authorization = false;
        worker.authorized_tick = 0;
        worker.pin = {};
        worker.closing_requested = true;
        worker.lease.suspend_for_close();
        window.has_stage = false;
    }
#endif

    bool Instance::suspend_window_worker_for_close() noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!m_impl || m_impl->faulted || !m_impl->cpu || !m_impl->cpu->window ||
            !m_impl->owner->package.window_lifecycle->continue_open_to_close)
            return false;
        auto &w = *m_impl->cpu->window;
        if (!w.worker || !w.worker->lease.live() || w.worker->lease.failed() ||
            !w.worker->committed_serial || w.worker->accepted_serial != w.worker->committed_serial ||
            w.observation.event != HYPRIMATE_OPEN)
            return false;
        suspend_open_worker_for_close(w);
        return true;
#else
        return false;
#endif
    }

    bool Instance::suspend_window_worker_for_drawn_close(std::uint64_t serial) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!serial || !m_impl || !m_impl->armed || m_impl->faulted || !m_impl->owner->armed ||
            !m_impl->cpu || !m_impl->cpu->window) return false;
        const auto &profile = m_impl->owner->package.window_lifecycle;
        if (!profile || !profile->continue_open_to_close) return false;
        auto &window = *m_impl->cpu->window;
        auto *worker = window.worker.get();
        if (!worker || !window.has_commit || window.committed.frame.event != Event::Open ||
            window.observation.event != HYPRIMATE_OPEN ||
            worker->completed || worker->closing_requested || !worker->lease.live() || worker->lease.failed())
            return false;
        if (profile->presentation_checkpoints) {
            const auto *checkpoint = worker->presentation.select_continuation();
            if (!checkpoint || checkpoint->serial != serial) return false;
            worker->accepted_serial = serial;
            worker->lease.set_presentation_serials(serial, serial, worker->presentation.retain_from_serial());
        } else if (worker->committed_serial != serial) return false;
        suspend_open_worker_for_close(window);
        return true;
#else
        (void)serial;
        return false;
#endif
    }

    std::shared_ptr<wasm::WindowWorkerPool> make_window_worker_pool() {
#ifdef HYPRIMATE_ENABLE_WASM
        return std::make_shared<wasm::WindowWorkerPool>();
#else
        return {};
#endif
    }

#ifndef HYPRIMATE_ENABLE_WASM
    bool Instance::observe_window(const HyprimateWindowObservationV1 &, const Values &,
        HyprimateWindowStepResultV1 &, std::string &error, std::uint32_t) {
        return fail(error, "this build does not enable the WASM effect runtime");
    }
    bool Instance::project_window(const HyprimateWindowObservationV1 &, const Frame &, std::string &error) {
        return fail(error, "this build does not enable the WASM effect runtime");
    }
    WindowProjectStatus Instance::project_worker_window(const HyprimateWindowObservationV1 &, const Frame &,
        std::string &error) {
        error = "this build does not enable the WASM effect runtime";
        return WindowProjectStatus::Error;
    }
    bool Instance::authorize_worker_window(std::uint64_t, wasm::WindowWorkerPool &, std::string &error,
        std::uint64_t, std::uint8_t, bool *) {
        return fail(error, "this build does not enable the WASM effect runtime");
    }
#endif

    void Instance::Impl::promote_window_owner() {
#ifdef HYPRIMATE_ENABLE_WASM
        if (!cpu || !cpu->window || !cpu->window->has_stage) return;
        auto &w = *cpu->window;
        if (w.worker) {
            for (std::size_t i = 0; i < owner->package.meshes.size(); ++i)
                if (owner->package.meshes[i].index_stream) vaos[i].index_count = w.staged_index_counts[i];
        }
        w.committed = w.staged;
        w.committed_values = w.staged_values;
        w.has_commit = true;
        w.has_stage = false;
        if (w.worker && w.worker->pin) {
            const auto handoff = w.worker->pin.handoff();
            try {
                if (w.committed_handoff.serial > w.worker->accepted_serial) {
                    w.handoff_receipts[w.next_handoff_receipt].handoff = std::move(w.committed_handoff);
                    w.next_handoff_receipt = (w.next_handoff_receipt + 1) % w.handoff_receipts.size();
                } else w.committed_handoff = {};
                w.committed_handoff.bytes.assign(handoff.begin(), handoff.end());
                w.committed_handoff.serial = handoff.empty() ? 0 : w.worker->pin.serial();
            } catch (...) { w.committed_handoff = {}; }
        } else {
            std::swap(w.committed_handoff, w.staged_handoff);
        }
        commit_window_worker();
#endif
    }

    bool Instance::render_impl(const Source &source, const Target &target, bool advance_simulation,
        std::string &error, bool window, WindowDrawMode mode, std::uint64_t expected_tick,
        bool source_free, bool update_only, unsigned retired_width, unsigned retired_height) {
        error.clear();
        if (!m_impl || !m_impl->owner->armed || m_impl->faulted) {
            return fail(error, "no usable shader instance");
        }
        auto &instance = *m_impl;
        const auto &program = *instance.owner;
        const bool retired = retired_width != 0 && retired_height != 0;
        if (window && program.package.environment.original &&
            std::ranges::any_of(program.package.continuations, [](const ContinuationDeclaration &decl) {
                return decl.wallpaper == ContinuationWallpaper::Original;
            }) && (source.environment.original || source.environment.processed || source.environment.state ||
                source.environment.disturbances || !source.environment.interactions.empty()))
            return fail(error, "window lifecycle cannot borrow continuation wallpaper environment inputs");
        if (instance.is_retired_window() != retired)
            return fail(error, "retired window requires its dedicated draw route");
        if (instance.continuation ? (window || !source_free) : program.package.window_lifecycle.has_value() != window)
            return fail(error, "incompatible shader render route");
        if (source_free && ((!instance.continuation && !program.source_free) || !target.framebuffer || !target.texture ||
                target.composite || target.blur_mask || !target.clips.empty()))
            return fail(error, "source-free rendering requires an eligible package and private color target");
        if (!window && target.private_clip)
            return fail(error, "private clip requires window lifecycle rendering");
        if (window && target.blur_mask &&
                (!program.package.blur_mask || mode != WindowDrawMode::Replay ||
                    ((program.package.window_lifecycle->normalized_worker() || source.snapshot_sampling) &&
                        !instance.pair_replay_active)))
            return fail(error, "window blur mask requires a declared, read-only private replay");
#ifdef HYPRIMATE_ENABLE_WASM
        WindowState *window_state = window && instance.cpu ? instance.cpu->window.get() : nullptr;
        bool promote = false;
        bool step_window_update = false;
        if (retired) {
            const auto &saved = *instance.retired_window;
            const auto &receipt = saved.pose;
            if (!window || expected_tick != saved.serial || !Extent{retired_width, retired_height}.bounded() ||
                (!program.package.window_lifecycle->normalized_worker() &&
                    (receipt.frame.scale != 1.F || receipt.frame.width != static_cast<float>(retired_width) ||
                     receipt.frame.height != static_cast<float>(retired_height))) ||
                target.blur_mask || !target.window_scratch || !target.clear_before_render ||
                target.window_scratch->ancillary_bytes <
                    std::uint64_t{target.window_scratch->width} * target.window_scratch->height * 4 ||
                std::uint64_t{target.origin_x < 0 ? 0U : static_cast<unsigned>(target.origin_x)} +
                    target.width > target.window_scratch->width ||
                std::uint64_t{target.origin_y < 0 ? 0U : static_cast<unsigned>(target.origin_y)} +
                    target.height > target.window_scratch->height ||
                !fits_window_output(target.window_scratch->width, target.window_scratch->height,
                    target.window_scratch->ancillary_bytes) ||
                source.destination_texture || source.environment.original || source.environment.processed ||
                source.environment.state || source.environment.disturbances ||
                !source.environment.interactions.empty() || !source.workspace_views.empty() ||
                source.workspace_scene)
                return fail(error, "invalid retired window presentation or scratch lease");
            if (target.private_clip.has_value() !=
                ((receipt.pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT) != 0))
                return fail(error, "retired window target clip does not match its receipt");
        }
        const bool capture_intent = instance.capture_lane_role;
        bool uses_staged_pose = capture_intent || instance.pair_replay_staged;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
        const bool solver_execution = window && instance.solver_running;
        uses_staged_pose |= solver_execution;
        if (solver_execution) {
            if (!window_state || !window_state->has_stage ||
                window_state->staged.tick != expected_tick || target.blur_mask ||
                target.private_clip.has_value() !=
                    ((window_state->staged.pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT) != 0))
                return fail(error, "invalid diagnostic staged draw");
            step_window_update = true;
        } else
#endif
        if (window && capture_intent) {
            if (!window_state || !window_state->has_stage || target.blur_mask)
                return fail(error, "invalid staged capture draw");
            const auto &receipt = window_state->staged;
            if (target.private_clip.has_value() !=
                ((receipt.pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT) != 0))
                return fail(error, "window target clip does not match its capture pose");
            const auto &gpu = program.package.window_lifecycle->gpu_update;
            step_window_update = !gpu || !gpu->run_parameter ||
                window_state->staged_values[*gpu->run_parameter].integer != 0;
        } else if (window && !retired) {
            if (!window_state || !expected_tick || (mode != WindowDrawMode::Owner && mode != WindowDrawMode::Replay))
                return fail(error, "invalid window draw mode or receipt");
            const bool normalized = program.package.window_lifecycle->normalized_worker();
            if (normalized && ((mode != WindowDrawMode::Owner && !instance.pair_replay_active) ||
                    !instance.window_worker_owner_authorized(expected_tick)))
                return fail(error, "normalized worker requires a current owner authorization");
            if (const auto &worker = window_state->worker;
                worker && (worker->completed || worker->closing_requested ||
                    !worker->lease.live() || worker->lease.failed() ||
                    (window_state->observation.event == HYPRIMATE_CLOSE &&
                        !instance.window_worker_owner_authorized(window_state->accepted_tick))))
                return fail(error, "worker window render lease is not authorized");
            if ((mode == WindowDrawMode::Owner || instance.pair_replay_staged) && window_state->has_stage &&
                window_state->staged.tick == expected_tick) {
                if (mode == WindowDrawMode::Owner && !instance.window_worker_owner_authorized(expected_tick))
                    return fail(error, "worker window owner receipt has not been authorized");
                promote = mode == WindowDrawMode::Owner;
            } else if (!window_state->has_commit ||
                (!normalized && window_state->committed.tick != expected_tick) ||
                (mode == WindowDrawMode::Owner && window_state->has_stage && !instance.pair_replay_staged)) {
                return fail(error, "window draw receipt is stale");
            }
            const auto &receipt = (promote || instance.pair_replay_staged)
                ? window_state->staged : window_state->committed;
            if (target.blur_mask && receipt.frame.event == Event::Close &&
                program.package.window_lifecycle->close_blur == WindowCloseBlur::NativeUnwarped)
                return fail(error, "native unwarped close does not replay a posed blur mask");
            if (target.private_clip.has_value() !=
                ((receipt.pose.flags & HYPRIMATE_WINDOW_CLIP_PRESENT) != 0))
                return fail(error, "window target clip does not match its receipt");
            if (promote) {
                const auto &profile = *program.package.window_lifecycle;
                const auto &gpu = profile.gpu_update;
                step_window_update = !profile.worker_version &&
                    (!gpu || !gpu->run_parameter || window_state->staged_values[*gpu->run_parameter].integer != 0);
            }
        }
        const bool step_window_compute = step_window_update && !program.compute_kernels.empty();
#else
        (void)mode;
        (void)expected_tick;
#endif
        const auto profile = program.package.workspace_capture.profile;
        const bool workspace = profile != WorkspaceCaptureProfile::Legacy;
        const bool needs_scene = program.package.workspace_capture.scene == WorkspaceScene::PlanetHop;
        if (needs_scene != (source.workspace_scene != nullptr))
            return fail(error, "workspace scene inputs do not match package");
        if (needs_scene) {
            const auto &scene = *source.workspace_scene;
            const auto finite = [](const auto &values) {
                return std::ranges::all_of(values, [](float value) { return std::isfinite(value); });
            };
            if (!finite(scene.projection) || !finite(scene.inverse) || !finite(scene.from) ||
                !finite(scene.to) || !finite(scene.camera) || !finite(scene.origin) ||
                !finite(scene.options) || scene.previews.size() > 4096 || scene.foreground.size() > 4096)
                return fail(error, "invalid or excessive workspace scene data");
            for (const auto items : {scene.previews, scene.foreground}) {
                for (const auto &item : items) {
                    if (!finite(item.transform) || !finite(item.geometry) || !finite(item.material) || !finite(item.tint))
                        return fail(error, "nonfinite workspace scene item");
                    for (const auto name : item.textures)
                        if (name && (name == target.texture || instance.owns_texture(name) || !glIsTexture(name)))
                            return fail(error, "invalid or aliased workspace item texture");
                }
            }
        }
        if (!workspace && !source.workspace_views.empty())
            return fail(error, "legacy packages cannot borrow workspace views");
        if (workspace) {
            if (source.workspace_views.size() != WORKSPACE_VIEW_COUNT)
                return fail(error, "workspace capture requires all view slots");
            const bool scene_stack = profile == WorkspaceCaptureProfile::SceneStack;
            if (!scene_stack && (source.workspace_view_mix != std::array{1.F, 1.F} || source.workspace_same_wallpaper))
                return fail(error, "workspace history metadata requires scene_stack");
            const auto &active = advance_simulation && (!instance.primed || instance.pending)
                ? instance.pending_frame : instance.committed_frame;
            if (active.frame.event != Event::Workspace)
                return fail(error, "workspace views require an active workspace event");
            std::uint32_t populated = 0;
            for (std::size_t i = 0; i < WORKSPACE_VIEW_COUNT; ++i) {
                const auto name = source.workspace_views[i];
                if (!name) {
                    if (!scene_stack && (program.workspace_view_mask & (1U << i)))
                        return fail(error, "required workspace view is missing");
                    continue;
                }
                // Existing lease callers may provide unused legacy current
                // planes. Only scene_stack can provide wallpaper or history.
                if (scene_stack ? !workspace_view_allowed(profile, i) :
                        i >= WORKSPACE_CURRENT_VIEW_COUNT || i % WORKSPACE_VIEW_PLANES ==
                            static_cast<std::size_t>(WorkspaceView::Wallpaper))
                    return fail(error, "workspace view does not match capture profile");
                populated |= std::uint32_t{1} << i;
                if (name == target.texture || instance.owns_texture(name) || !glIsTexture(name))
                    return fail(error, "invalid or aliased workspace view");
                for (std::size_t j = 0; j < i; ++j)
                    if (source.workspace_views[j] == name)
                        return fail(error, "workspace views must not alias");
            }
            if (scene_stack) {
                constexpr auto PLANES = (std::uint32_t{1} << WORKSPACE_VIEW_PLANES) - 2U; // No composite slot.
                for (unsigned role = 0; role < 2; ++role) {
                    const auto shift = role * WORKSPACE_VIEW_PLANES;
                    if (((populated >> shift) & PLANES) != PLANES)
                        return fail(error, "scene stack has an incomplete current generation");
                    const auto previous = (populated >> (shift + WORKSPACE_CURRENT_VIEW_COUNT)) & PLANES;
                    const auto mix = source.workspace_view_mix[role];
                    if (!std::isfinite(mix) || mix < 0.F || mix > 1.F ||
                        (previous != PLANES && (previous != 0 || mix != 1.F)))
                        return fail(error, "scene stack has incomplete or invalid capture history");
                }
            }
        }
        if ((window || source_free || program.compute_device || instance.depth_count != 0 || program.has_custom_blend) &&
            !window_rectangles_allow_compute(program.limits)) {
            if (window)
                return fail(error, "window lifecycle cannot run with active EXT_window_rectangles state");
            if (source_free)
                return fail(error, "source-free rendering cannot run with active EXT_window_rectangles state");
            if (program.has_custom_blend)
                return fail(error,
                    "custom blend package cannot run with active EXT_window_rectangles state");
            return fail(error, program.compute_device ?
                "compute package cannot run with active EXT_window_rectangles state" :
                "depth package cannot run with active EXT_window_rectangles state");
        }
        if ((instance.depth_count != 0 || (window && program.final_depth)) &&
            !validate_depth_state(program.limits, error)) return false;
        if (!window && !advance_simulation && !instance.primed) {
            return fail(error, "read-only shader draw requires a live initialization");
        }
        if (advance_simulation && !instance.primed && !instance.pending && instance.index_stream_needs_tick)
            return fail(error, "mesh index stream requires an initial update tick");
        const Extent extent{target.width, target.height};
        constexpr auto MAX_COORDINATE = std::numeric_limits<GLint>::max();
        if (!extent.bounded() || !program.limits.viewport_fits(extent.width, extent.height) ||
            target.origin_x < 0 || target.origin_y < 0 ||
            std::int64_t{target.origin_x} + extent.width > MAX_COORDINATE ||
            std::int64_t{target.origin_y} + extent.height > MAX_COORDINATE ||
            !std::ranges::all_of(target.domain, [](float f) { return std::isfinite(f); }) ||
            target.domain[2] <= 0 || target.domain[3] <= 0) {
            return fail(error, "invalid borrowed shader target dimensions or domain");
        }
        if (const auto &view = target.final_viewport; view &&
                ((!window && !instance.continuation) || view->width <= 0 || view->height <= 0 ||
                    !Extent{static_cast<unsigned>(view->width), static_cast<unsigned>(view->height)}.bounded() ||
                    !program.limits.viewport_fits(view->width, view->height) ||
                    std::int64_t{view->x} + view->width > MAX_COORDINATE ||
                    std::int64_t{view->y} + view->height > MAX_COORDINATE))
            return fail(error, "invalid window receipt viewport");
        if (window && (!target.framebuffer || !target.texture || target.composite ||
                !target.clips.empty() || (target.private_clip &&
                    (target.private_clip->x < target.origin_x || target.private_clip->y < target.origin_y ||
                     target.private_clip->width < (target.final_viewport ? 0 : 1) ||
                     target.private_clip->height < (target.final_viewport ? 0 : 1) ||
                     std::int64_t{target.private_clip->x} + target.private_clip->width >
                         std::int64_t{target.origin_x} + extent.width ||
                     std::int64_t{target.private_clip->y} + target.private_clip->height >
                         std::int64_t{target.origin_y} + extent.height))))
            return fail(error, "window lifecycle requires a valid private target and clip");
        if (target.window_scratch && !window)
            return fail(error, "window scratch lease requires lifecycle rendering");
        if (window && program.final_depth) {
            if (!target.window_scratch || !target.clear_before_render ||
                target.window_scratch->ancillary_bytes <
                    std::uint64_t{target.window_scratch->width} * target.window_scratch->height * 4 ||
                static_cast<std::uint64_t>(target.origin_x) + target.width > target.window_scratch->width ||
                static_cast<std::uint64_t>(target.origin_y) + target.height > target.window_scratch->height ||
                !fits_window_output(target.window_scratch->width, target.window_scratch->height,
                    target.window_scratch->ancillary_bytes))
                return fail(error, "window output depth requires a bounded private scratch lease within budget");
        }
        if (source.snapshot_sampling) {
            const auto &snapshot = *source.snapshot_sampling;
            const auto &backing = snapshot.backing_size;
            const auto &origin = snapshot.crop_origin;
            const auto &rect = snapshot.presentation;
            if (!window || backing[0] <= 0 || backing[1] <= 0 ||
                backing[0] > program.limits.texture || backing[1] > program.limits.texture ||
                origin[0] < 0 || origin[1] < 0 ||
                std::int64_t{origin[0]} + source.width > backing[0] ||
                std::int64_t{origin[1]} + source.height > backing[1] ||
                !std::ranges::all_of(rect, [](float value) { return std::isfinite(value); }) ||
                rect[2] <= 0 || rect[3] <= 0 ||
                !std::isfinite(rect[0] + rect[2]) || !std::isfinite(rect[1] + rect[3]))
                return fail(error, "invalid isolated snapshot sampling");
        }
        if (target.composite &&
            (!program.direct() || target.clear_before_render ||
                !std::ranges::all_of(target.clips, [&](const Clip &clip) {
                    return clip.x >= target.origin_x && clip.y >= target.origin_y &&
                        clip.width > 0 && clip.height > 0 &&
                        std::int64_t{clip.x} + clip.width <= std::int64_t{target.origin_x} + extent.width &&
                        std::int64_t{clip.y} + clip.height <= std::int64_t{target.origin_y} + extent.height;
                }))) {
            return fail(error, "incompatible in-place shader presentation");
        }
        if (workspace && (target.framebuffer == 0 || target.blur_mask))
            return fail(error, "workspace capture requires a private framebuffer without a blur mask");
        if ((!source_free && ((!workspace && (source.texture == 0 || source.texture == target.texture ||
                 instance.owns_texture(source.texture) || !valid_source_uv(source.uv) ||
                 !glIsTexture(source.texture))) ||
                 source.width == 0 || source.height == 0 ||
                 source.width > static_cast<unsigned>(program.limits.texture) ||
                 source.height > static_cast<unsigned>(program.limits.texture))) ||
            (target.framebuffer == 0 && target.texture != 0) ||
            (target.framebuffer != 0 && !glIsFramebuffer(target.framebuffer))) {
            return fail(error, "invalid or aliased borrowed shader texture/framebuffer");
        }
        if (!std::isfinite(target.window_rounding) || target.window_rounding < 0 ||
            !std::isfinite(target.window_rounding_power) || target.window_rounding_power <= 0)
            return fail(error, "invalid native window rounding metadata");
        if (!instance.continuation && program.uses_destination &&
            (!source.destination_texture || source.destination_texture == target.texture ||
                instance.owns_texture(source.destination_texture) ||
                !valid_source_uv(source.destination_uv) || !glIsTexture(source.destination_texture))) {
            return fail(error, "invalid or aliased borrowed destination texture");
        }
        if (source.lower_scene && (!window || target.blur_mask || source.lower_scene == target.texture ||
                source.lower_scene == source.texture || instance.owns_texture(source.lower_scene) ||
                !glIsTexture(source.lower_scene) || !valid_source_uv(source.lower_scene_uv)))
            return fail(error, "invalid or aliased lower-scene crop");
        if (program.package.environment.used() && source.environment.interactions.size() > MAX_INTERACTIONS)
            return fail(error, "environment interaction batch exceeds the per-step limit");
        if (!gl_ok(error, "entering native shader draw")) {
            return false;
        }
        const auto current = integer(GL_CURRENT_PROGRAM);
        if (!can_use_program(current, error)) {
            return false;
        }
        const bool use_feedback = program.has_feedback &&
            ((advance_simulation && (!instance.primed || instance.pending))
#ifdef HYPRIMATE_ENABLE_WASM
                || (capture_intent && (!instance.primed || step_window_update))
#endif
            );
        bool check_feedback_query = use_feedback;
#ifdef HYPRIMATE_ENABLE_WASM
        if (step_window_compute || (capture_intent && !instance.primed && !program.compute_kernels.empty())) {
            // Device::begin also checks these, but must not discover a disallowed
            // caller state after the owner has allocated or uploaded storage.
            constexpr GLenum pipeline_binding = 0x825A; // GLES 3.1 GL_PROGRAM_PIPELINE_BINDING
            const auto &caps = program.compute_device->capabilities();
            if ((caps.major > 3 || (caps.major == 3 && caps.minor >= 1)) && integer(pipeline_binding))
                return fail(error, "compute cannot borrow a context with a bound program pipeline");
            check_feedback_query = true;
        }
#endif
        for (const GLenum type : {GL_ANY_SAMPLES_PASSED, GL_ANY_SAMPLES_PASSED_CONSERVATIVE,
                 GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN}) {
            if (type == GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN && !check_feedback_query) {
                continue;
            }
            GLint query = 0;
            glGetQueryiv(type, GL_CURRENT_QUERY, &query);
            if (query != 0) {
                return fail(error, "native draw would contaminate a caller visibility/feedback query");
            }
        }
        if (supports_primitives_generated_query()) {
            GLint query = 0;
            glGetQueryiv(PRIMITIVES_GENERATED_QUERY, GL_CURRENT_QUERY, &query);
            if (query != 0) {
                return fail(error, "native draw would contaminate a caller primitives-generated query");
            }
        }
        const bool separate_simulation = program.compute_only_simulation && advance_simulation &&
            (!instance.primed || instance.pending);
        {
            ValidationState validation;
            TargetScope scoped_target(target, instance.saved_draw_buffers);
            scoped_target.select();
            if (!instance.validate_target(source, target, error)) {
                return false;
            }
            if (window && program.final_depth &&
                (attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_TEXTURE ||
                 attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL) != 0 ||
                 attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE) != 0 ||
                 attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER) != 0))
                return fail(error, "window output depth requires a level-zero 2D color attachment");
            if (source_free && attachment(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE) <= 0)
                return fail(error, "source-free rendering requires a color attachment with alpha");
            if (program.source_sampler != 0 || (program.package.environment.used() && program.sampler_count)) {
                // A non-2D texture can pass glIsTexture; catch that before simulation.
                if (!workspace) glBindTexture(GL_TEXTURE_2D, source.texture);
                if (workspace) {
                    for (const auto name : source.workspace_views)
                        if (name) glBindTexture(GL_TEXTURE_2D, name);
                }
                if (source.workspace_scene)
                    for (const auto items : {source.workspace_scene->previews, source.workspace_scene->foreground})
                        for (const auto &item : items)
                            for (const auto name : item.textures)
                                if (name) glBindTexture(GL_TEXTURE_2D, name);
                if (!instance.continuation && program.uses_destination) glBindTexture(GL_TEXTURE_2D, source.destination_texture);
                if (source.lower_scene) glBindTexture(GL_TEXTURE_2D, source.lower_scene);
                if (program.package.environment.used()) {
                    for (auto texture : {source.environment.original, source.environment.processed,
                             source.environment.state, source.environment.disturbances}) {
                        if (!texture) continue;
                        if (instance.owns_texture(texture) || !glIsTexture(texture))
                            return fail(error, "invalid or aliased borrowed environmental image");
                        glBindTexture(GL_TEXTURE_2D, texture);
                    }
                }
            }
            if (!gl_ok(error, "validating borrowed shader resources")) {
                return false;
            }
        }
#ifdef HYPRIMATE_ENABLE_WASM
        std::optional<Target> depth_target;
        std::optional<WindowDepthLease> window_depth_lease;
        if ((promote || capture_intent) && !program.package.window_lifecycle->worker_version) {
            const double width = std::ceil(window_state->staged_capture_pixels[0]);
            const double height = std::ceil(window_state->staged_capture_pixels[1]);
            if (!std::isfinite(width) || !std::isfinite(height) ||
                width < 1 || height < 1 || width > MAX_EXTENT || height > MAX_EXTENT)
                return fail(error, "capture dimensions exceed the GLES/bounded extent");
            const auto *scratch = program.final_depth ? &*target.window_scratch : nullptr;
            if (!instance.resize_window_raster(
                    {static_cast<unsigned>(width), static_cast<unsigned>(height)}, error,
                    scratch ? scratch->ancillary_bytes : 0,
                    scratch ? Extent{scratch->width, scratch->height} : Extent{}))
                return false;
        }
        if (window && program.final_depth) {
            const Extent size{target.window_scratch->width, target.window_scratch->height};
            if (!instance.prepare_window_depth(size, error)) return false;
            window_depth_lease.emplace(instance.window_depth.framebuffer, target.texture,
                instance.window_depth.renderbuffer);
            const auto status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
            if (!gl_ok(error, "preparing private window output framebuffer")) return false;
            if (status != GL_FRAMEBUFFER_COMPLETE)
                return fail(error, "incompatible window output color/depth attachments");
            depth_target.emplace(target).framebuffer = instance.window_depth.framebuffer;
        }
        if ((step_window_compute || ((promote || capture_intent) && instance.first_owner.textures)) &&
            !gl_ok(error, "restoring caller state after resource validation")) {
            instance.faulted = true;
            return false;
        }
        if ((promote || capture_intent) && instance.first_owner.textures) {
            const auto indices = *program.package.window_lifecycle->gpu_update->extent_parameters;
            const auto width = window_state->staged_values[indices[0]].integer;
            const auto height = window_state->staged_values[indices[1]].integer;
            if (width <= 0 || height <= 0 ||
                !instance.allocate_first_owner({static_cast<unsigned>(width), static_cast<unsigned>(height)}, error)) {
                instance.faulted = true;
                discard_errors();
                if (error.empty()) error = "invalid first-owner texture dimensions";
                return false;
            }
        }
#endif
        std::optional<DrawState> guard;
        std::optional<TargetScope> scoped_target;
        if (!separate_simulation) {
            guard.emplace(current, program.sampler_count, program.block_count, program.volume_units,
                use_feedback, program.color, program.max_outputs);
            scoped_target.emplace(target, instance.saved_draw_buffers);
            scoped_target->select();
        }

        unsigned active_blocks = 0;
        bool clear_final = window || source_free || target.clear_before_render;
        const bool advance_pending = advance_simulation && (!instance.primed || instance.pending);
        const bool pending_source_free = source_free && advance_pending;
        const auto commit_frame = [&] {
            instance.committed_frame = instance.pending_frame;
            instance.pending = false;
            instance.primed = true;
        };
#ifdef HYPRIMATE_ENABLE_WASM
        const bool live_cpu_update = instance.cpu && advance_pending;
#endif
        if (advance_simulation) {
#ifdef HYPRIMATE_ENABLE_WASM
            if (live_cpu_update) {
                const auto fuel = instance.continuation ?
                    program.package.window_lifecycle->fuel_per_quantum.value_or(wasm::FuelPerTick) : wasm::FuelPerTick;
                if (auto started = instance.cpu->instance.begin_tick(fuel); !started) {
                    instance.faulted = true;
                    return fail(error, "WASM tick: " + started.error());
                }
            }
#endif
            if (!instance.primed &&
                !instance.phase(Phase::Initialize, instance.pending_frame, source, target,
                    active_blocks, clear_final, error)) {
                if (pending_source_free) instance.faulted = true;
                return false;
            }
            if (instance.pending &&
                !instance.phase(Phase::Update, instance.pending_frame, source, target,
                    active_blocks, clear_final, error)) {
                if (pending_source_free) instance.faulted = true;
                return false;
            }
            if (advance_pending) {
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
                if (instance.benchmark_cpu) {
                    const auto before = program.compute_device->statistics().upload_bytes;
                    auto published = instance.benchmark_cpu->publish(*program.compute_device);
                    if (!published) {
                        instance.faulted = true;
                        return fail(error, published.error());
                    }
                    instance.compute_stats.upload_bytes += program.compute_device->statistics().upload_bytes - before;
                }
#endif
                if (!source_free) commit_frame();
            }
        }
        if (update_only) {
            scoped_target.reset();
            guard.reset();
            if (!gl_ok(error, "restoring caller state after continuation update")) {
                instance.faulted = true;
                return false;
            }
            if (pending_source_free) commit_frame();
            return true;
        }
        if (!guard) {
            guard.emplace(current, program.sampler_count, program.block_count, program.volume_units,
                false, program.color, program.max_outputs);
            scoped_target.emplace(target, instance.saved_draw_buffers);
            scoped_target->select();
        }
#ifdef HYPRIMATE_ENABLE_WASM
        if (window && retired) {
            const auto &saved = *instance.retired_window;
            Timing timing{saved.pose.frame, seed_values(saved.pose.frame.seed)};
            timing.raster_values = &saved.values;
            if (program.package.window_lifecycle->normalized_worker()) {
                timing.frame.width = static_cast<float>(retired_width);
                timing.frame.height = static_cast<float>(retired_height);
                timing.frame.scale = 1.F;
            }
            const bool drawn = instance.draw(program.package.window_lifecycle->raster_begin(), 0,
                timing, source, target, active_blocks, clear_final, error);
            scoped_target.reset();
            guard.reset();
            return drawn && gl_ok(error, "restoring caller state after retired window draw");
        }
        if (window) {
            auto &w = *window_state;
            if ((step_window_compute && !gl_ok(error, "preparing window compute update")) ||
                (promote && !instance.upload_window(error))) {
                instance.faulted = true;
                instance.cancel_window_worker();
                return false;
            }
            const auto &pose = (promote || uses_staged_pose) ? w.staged : w.committed;
            Timing timing{pose.frame, seed_values(pose.frame.seed)};
            timing.raster_values = (promote || uses_staged_pose) ?
                &w.staged_values : &w.committed_values;
            if (program.package.window_lifecycle->normalized_worker()) {
                timing.frame.width = w.worker->frame.width;
                timing.frame.height = w.worker->frame.height;
            }
            if ((promote || instance.pair_replay_staged) && w.worker)
                timing.staged_index_counts = &w.staged_index_counts;
            const auto raster_begin = program.package.window_lifecycle->raster_begin();
            if (capture_intent && !instance.primed &&
                !instance.phase(Phase::Initialize, timing, source, target,
                    active_blocks, clear_final, error)) return false;
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            const auto timed_phase = [&](Phase phase, double &wall, std::uint64_t &draws) {
                if (solver_execution) {
                    const auto before = instance.stats.draws;
                    const auto run = [&] {
                        return instance.phase(phase, timing, source,
                            phase == Phase::Update ? target : (depth_target ? *depth_target : target),
                            active_blocks, clear_final, error, raster_begin);
                    };
                    bool result;
                    double wall_time = 0, cpu_time = 0;
                    if (instance.solver_measure) {
                        glFinish();
                        const auto start = std::chrono::steady_clock::now();
                        const double cpu_start = thread_cpu_ms();
                        result = run();
                        cpu_time = thread_cpu_ms() - cpu_start;
                        glFinish();
                        wall_time = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - start).count();
                    } else {
                        result = run();
                    }
                    auto &sample = instance.solver_sample;
                    if (phase == Phase::Update) {
                        sample.update_draws = instance.stats.draws - before;
                        sample.update_finish_wall_ms = wall_time;
                        sample.update_submit_cpu_ms = cpu_time;
                    } else {
                        sample.composite_draws = instance.stats.draws - before;
                        sample.composite_finish_wall_ms = wall_time;
                        sample.composite_submit_cpu_ms = cpu_time;
                    }
                    return result;
                }
                if (!instance.diagnostic_active)
                    return instance.phase(phase, timing, source, phase == Phase::Update ? target :
                        (depth_target ? *depth_target : target), active_blocks, clear_final, error, raster_begin);
                const double cpu_start = thread_cpu_ms();
                if (phase == Phase::Update) glFinish();
                const auto start = std::chrono::steady_clock::now();
                const auto before = instance.stats.draws;
                const bool result = instance.phase(phase, timing, source,
                    phase == Phase::Update ? target : (depth_target ? *depth_target : target),
                    active_blocks, clear_final, error, raster_begin);
                if (phase == Phase::Update) {
                    glFinish();
                    wall = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - start).count();
                }
                draws = instance.stats.draws - before;
                instance.diagnostic_phase_cpu_ms += thread_cpu_ms() - cpu_start;
                return result;
            };
            const auto live_update = [&] {
                if (!instance.smoke_live.active)
                    return timed_phase(Phase::Update, instance.diagnostic_result.solver_wall_ms,
                        instance.diagnostic_result.solver_draws);
                glFinish();
                const auto start = std::chrono::steady_clock::now();
                const double cpu_start = smoke_thread_cpu_ms();
                const auto before = instance.stats.draws;
                const bool result = timed_phase(Phase::Update, instance.diagnostic_result.solver_wall_ms,
                    instance.diagnostic_result.solver_draws);
                glFinish();
                const auto wall = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
                std::fprintf(stderr,
                    "smoke-live-update ran=1 primed=%u intrusive_finish_wall_ms=%.9f thread_cpu_ms=%.9f draws=%llu success=%u\n",
                    instance.primed ? 1U : 0U, wall, smoke_thread_cpu_ms() - cpu_start,
                    static_cast<unsigned long long>(instance.stats.draws - before), result ? 1U : 0U);
                return result;
            };
            if (instance.smoke_live.active && !step_window_update)
                std::fprintf(stderr, "smoke-live-update ran=0 primed=%u draws=0 reason=no_update\n",
                    instance.primed ? 1U : 0U);
            if (step_window_update && instance.defer_pair_promotion &&
                std::ranges::any_of(program.package.passes,
                    [](const Pass &pass) { return pass.phase == Phase::Update && pass.cpu.empty() && !pass.outputs.empty(); }))
                instance.pair_stateful_update = true;
            if (step_window_update && !live_update()) {
#else
            if (step_window_update && instance.defer_pair_promotion &&
                std::ranges::any_of(program.package.passes,
                    [](const Pass &pass) { return pass.phase == Phase::Update && pass.cpu.empty() && !pass.outputs.empty(); }))
                instance.pair_stateful_update = true;
            if (step_window_update && !instance.phase(Phase::Update, timing, source, target,
                    active_blocks, clear_final, error, raster_begin)) {
#endif
                instance.faulted = true;
                instance.cancel_window_worker();
                return false;
            }
#ifdef HYPRIMATE_SMOKE_DIAGNOSTICS
            const bool drawn = timed_phase(Phase::Render, instance.diagnostic_result.composite_wall_ms,
                instance.diagnostic_result.composite_draws);
#else
            const bool drawn = instance.phase(Phase::Render, timing, source,
                depth_target ? *depth_target : target,
                active_blocks, clear_final, error, raster_begin);
#endif
            scoped_target.reset();
            guard.reset();
            if (capture_intent) window_depth_lease.reset();
            if (!drawn || !gl_ok(error, "restoring caller state after window draw")) {
                if (mode == WindowDrawMode::Owner) {
                    instance.faulted = true;
                    instance.cancel_window_worker();
                }
                return false;
            }
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
            if (mode == WindowDrawMode::Owner && w.worker && !instance.defer_pair_promotion) {
                const auto serial = promote && w.worker->pin ? w.worker->pin.serial() : w.worker->committed_serial;
                perf::worker_receipt::stage(static_cast<std::uint32_t>(pose.frame.event), serial, expected_tick);
            }
#endif
            if (capture_intent) {
                w.committed = w.staged;
                w.committed_values = w.staged_values;
                w.has_commit = true;
                w.has_stage = false;
                instance.primed = true;
            }
            if (promote && !instance.defer_pair_promotion) {
                instance.promote_window_owner();
            }
            return true;
        }
#endif
        const auto &timing = pending_source_free ? instance.pending_frame : instance.committed_frame;
        const bool drawn = instance.phase(Phase::Render, timing, source, target, active_blocks, clear_final, error);
        if (source_free) {
            scoped_target.reset();
            guard.reset();
            if (!drawn || !gl_ok(error, "restoring caller state after source-free draw")) {
                // A failed live draw has no rollback for guest or GPU writes.
                if (pending_source_free) instance.faulted = true;
                return false;
            }
            if (pending_source_free) commit_frame();
            return true;
        }
#ifdef HYPRIMATE_ENABLE_WASM
        // There is no second copy of guest or GPU state; never replay a tick
        // whose simulation advanced but whose render failed.
        if (!drawn && live_cpu_update) instance.faulted = true;
#endif
        return drawn;
    }

    void Instance::release() noexcept { m_impl.reset(); }

    void Instance::abandon() noexcept {
        if (!m_impl) return;
        auto &instance = *m_impl;
        instance.armed = false;
        if (instance.capture_lane) {
            auto &lane = *instance.capture_lane;
            lane.armed = false;
            for (auto &pair : lane.fields)
                for (auto &field : pair.sides) field.abandon();
            lane.fields.clear();
            instance.capture_lane.reset();
        }
        auto owner = instance.owner;
        // Individual fields defer retirement through the shared device; this
        // instance must not invalidate sibling instances on that device.
        for (auto &pair : instance.fields)
            for (auto &field : pair.sides) field.abandon();
        instance.fields.clear();
        if (owner && owner.use_count() == 2) owner->armed = false;
        m_impl.reset();
    }

    const Statistics &Instance::statistics() const noexcept { return m_impl ? m_impl->stats : EMPTY_STATS; }
    void Instance::profile_wasm(bool enabled) noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        if (m_impl && m_impl->cpu) m_impl->wasm_profile = enabled;
#else
        (void)enabled;
#endif
    }
    wasm::ExecutionStatistics Instance::wasm_statistics() const noexcept {
#ifdef HYPRIMATE_ENABLE_WASM
        return m_impl && m_impl->cpu ? m_impl->wasm_stats : wasm::ExecutionStatistics{};
#else
        return {};
#endif
    }
    compute::Statistics Instance::compute_statistics() const noexcept {
        return m_impl ? m_impl->compute_stats : compute::Statistics{};
    }
#ifdef HYPRIMATE_COMPUTE_BENCH_ADAPTER
    std::uint64_t Instance::benchmark_cpu_dispatches() const noexcept {
        return m_impl && m_impl->benchmark_cpu ? m_impl->benchmark_cpu->iterations() : 0;
    }
#endif
}  // namespace hyprimate::shader
