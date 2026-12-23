#pragma once

#include <memory>
#include <string>

#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>

#include "shader/GlesRuntime.hpp"

namespace hyprimate::shader {
    class SceneProgram;
    std::shared_ptr<SceneProgram> prepare_scene_program(
        Event event, const std::string &path, const std::string &parameters, std::string &error);

    const Environment &scene_environment(const SceneProgram &program) noexcept;
    const WorkspaceCaptureOptions &scene_workspace_capture(const SceneProgram &program) noexcept;
    // The caller owns and revalidates the provenance of both endpoint leases.
    // A wallpaper has no endpoint leases; it receives only transparent black.
    class SceneShader {
      public:
        explicit SceneShader(std::shared_ptr<SceneProgram> program);
        ~SceneShader();
        SceneShader(SceneShader &&) = delete;
        SceneShader &operator=(SceneShader &&) = delete;
        SceneShader(const SceneShader &) = delete;
        SceneShader &operator=(const SceneShader &) = delete;
        void advance(const Frame &frame) noexcept;
        GLuint environment_state() const noexcept;
        const SP<Render::IFramebuffer> &published_wallpaper() const noexcept;
        bool draw(Render::CRenderContext &ctx,
            const SP<Render::IFramebuffer> &source,
            const SP<Render::IFramebuffer> &destination,
            std::string &error,
            bool authoritative = true,
            const EnvironmentInputs &environment = {});
        // Leases are synchronous and come from the current workspace turn's
        // capture slots. The caller owns capture provenance and final display.
        bool render_workspace(Render::CRenderContext &ctx, std::span<const GLuint> views,
            const SP<Render::IFramebuffer> &presentation, std::string &error,
            std::array<float, 2> view_mix = {1.F, 1.F}, bool same_wallpaper = false,
            const WorkspaceSceneInputs *scene = nullptr);

      private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}  // namespace hyprimate::shader
