// Private synthetic probe. No Hyprimate runtime or materials are linked.
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/ContinuationFence.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/PostWallpaperProbeABI.hpp>

#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
namespace Fence = Render::Continuation;
namespace Probe = Render::PostWallpaperProbe;

constexpr char VERTEX[] = R"GLSL(#version 300 es
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
constexpr char FRAGMENT[] = R"GLSL(#version 300 es
precision highp float;
uniform highp sampler2D sourceCrop;
uniform vec2 uvOrigin;
uniform vec2 uvStep;
out vec4 result;
void main() {
    vec2 uv = uvOrigin + gl_FragCoord.xy * uvStep;
    vec3 a = texture(sourceCrop, uv + vec2(0.25, -0.25) * uvStep).rgb;
    vec3 b = texture(sourceCrop, uv + vec2(1.25, 0.25) * uvStep).rgb;
    result = vec4(mix(a, b, 0.625).gbr, 1.0);
}
)GLSL";

struct Adapter {
    HANDLE plugin = nullptr;
    const Fence::SAPI* fence = nullptr;
    const Probe::SAPI* probe = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0, vao = 0, sampler = 0;
    GLint uvOrigin = -1, uvStep = -1;
    bool subscribed = false;

    bool current() const noexcept {
        return display != EGL_NO_DISPLAY && context != EGL_NO_CONTEXT &&
            eglGetCurrentDisplay() == display && eglGetCurrentContext() == context;
    }

    void release() noexcept {
        if (subscribed) fence->unsubscribe(plugin);
        if (Render::GL::g_pHyprOpenGL && Render::GL::g_pHyprOpenGL->m_eglDisplay == display &&
            Render::GL::g_pHyprOpenGL->m_eglContext == context) {
            Render::GL::g_pHyprOpenGL->makeEGLCurrent();
            if (current()) {
                glDeleteSamplers(1, &sampler);
                glDeleteVertexArrays(1, &vao);
                glDeleteProgram(program);
            }
        }
        *this = {};
    }
};
Adapter adapter;

GLuint shader(GLenum type, const char* text) {
    const GLuint object = glCreateShader(type);
    glShaderSource(object, 1, &text, nullptr);
    glCompileShader(object);
    GLint done = GL_FALSE;
    glGetShaderiv(object, GL_COMPILE_STATUS, &done);
    if (done == GL_TRUE) return object;
    char log[1024]{};
    glGetShaderInfoLog(object, sizeof(log), nullptr, log);
    glDeleteShader(object);
    std::fprintf(stderr, "post-wallpaper-guest material-error %s\n", log);
    return 0;
}

bool prepare(Adapter& state) {
    const GLuint vertex = shader(GL_VERTEX_SHADER, VERTEX);
    const GLuint fragment = shader(GL_FRAGMENT_SHADER, FRAGMENT);
    if (vertex && fragment) {
        state.program = glCreateProgram();
        glAttachShader(state.program, vertex);
        glAttachShader(state.program, fragment);
        glLinkProgram(state.program);
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    if (!state.program) return false;
    GLint linked = GL_FALSE;
    glGetProgramiv(state.program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) return false;
    state.uvOrigin = glGetUniformLocation(state.program, "uvOrigin");
    state.uvStep = glGetUniformLocation(state.program, "uvStep");
    if (state.uvOrigin < 0 || state.uvStep < 0 || glGetUniformLocation(state.program, "sourceCrop") < 0) return false;
    // sourceCrop is unit zero (GL's post-link uniform default).
    glGenVertexArrays(1, &state.vao);
    glGenSamplers(1, &state.sampler);
    glSamplerParameteri(state.sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(state.sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(state.sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(state.sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return state.vao && state.sampler && glGetError() == GL_NO_ERROR;
}

bool draw(void* user, const Probe::SLease& lease) noexcept {
    const auto& state = *static_cast<const Adapter*>(user);
    if (!state.current() || !lease.texture || lease.width != 96 || lease.height != 64 ||
        !(lease.du > 0.F && lease.dv > 0.F)) return false;
    // Reject an undersized padded crop; sampler clamping is not part of the material.
    constexpr float epsilon = 1e-6F;
    if (!(lease.u0 + 0.75F * lease.du >= lease.minU - epsilon &&
          lease.v0 + 0.25F * lease.dv >= lease.minV - epsilon &&
          lease.u0 + (float(lease.width) + 0.75F) * lease.du <= lease.maxU + epsilon &&
          lease.v0 + (float(lease.height) - 0.25F) * lease.dv <= lease.maxV + epsilon)) return false;
    // The native private pass owns the active unit, sampler, viewport, scissor,
    // blend and restoration. Never bind a framebuffer or touch a second unit.
    GLint unit = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    if (unit != GL_TEXTURE0) return false;
    glBindTexture(GL_TEXTURE_2D, lease.texture);
    glBindVertexArray(state.vao);
    glUseProgram(state.program);
    glUniform2f(state.uvOrigin, lease.u0, lease.v0);
    glUniform2f(state.uvStep, lease.du, lease.dv);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    return glGetError() == GL_NO_ERROR;
}

void observe(void* user, const Fence::SEvent& event) noexcept {
    const auto& state = *static_cast<const Adapter*>(user);
    if (event.kind != Fence::eEvent::ACQUIRED) return;
    if (event.fullRepair) {
        std::fprintf(stderr, "post-wallpaper-guest repair serial=%llu epoch=%llu admitted=%u\n",
            static_cast<unsigned long long>(event.submission.serial), static_cast<unsigned long long>(event.submission.epoch),
            unsigned(event.admitted));
    }
    if (event.admitted && event.context && !event.fullRepair && state.current())
        state.fence->requestFullDamage(state.plugin, *event.context, event.submission);
}

void invalidContextControl(Adapter& state) {
    const EGLSurface previousDraw = eglGetCurrentSurface(EGL_DRAW);
    const EGLSurface previousRead = eglGetCurrentSurface(EGL_READ);
    if (!eglMakeCurrent(state.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT))
        throw std::runtime_error("cannot clear the private EGL context");
    const bool contextAbsent = eglGetCurrentContext() == EGL_NO_CONTEXT;
    const bool pinDenied = !state.probe->pin(state.plugin, &state, draw, state.sampler);
    if (!eglMakeCurrent(state.display, previousDraw, previousRead, state.context) || !state.current())
        throw std::runtime_error("cannot restore the private EGL context");
    if (!contextAbsent || !pinDenied) throw std::runtime_error("native pin accepted the missing EGL context");
    std::fprintf(stderr, "post-wallpaper-guest invalid-context rejected=1\n");
}
} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() { return HYPRLAND_API_VERSION; }

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE plugin) {
    if (std::string_view(__hyprland_api_get_hash()) != __hyprland_api_get_client_hash())
        throw std::runtime_error("private Hyprland SDK hash mismatch");
    adapter.plugin = plugin;
    adapter.fence = hyprland_continuation_fence(HYPRLAND_CONTINUATION_FENCE_ABI, sizeof(Fence::SAPI));
    adapter.probe = hyprland_post_wallpaper_probe(Probe::VERSION, sizeof(Probe::SAPI));
    if (!adapter.fence || !adapter.probe ||
        hyprland_post_wallpaper_probe(Probe::VERSION + 1, sizeof(Probe::SAPI)) ||
        hyprland_post_wallpaper_probe(Probe::VERSION, sizeof(Probe::SAPI) - 1))
        throw std::runtime_error("private PostWallpaper/ABI2 contract unavailable");
    try {
        const auto& backend = Render::GL::g_pHyprOpenGL;
        if (!backend) throw std::runtime_error("private GLES backend missing");
        backend->makeEGLCurrent();
        adapter.display = backend->m_eglDisplay;
        adapter.context = backend->m_eglContext;
        if (!adapter.current()) throw std::runtime_error("private EGL ownership mismatch");
        const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        if (!version || !renderer || !std::string_view(version).starts_with("OpenGL ES 3.0 ") ||
            !std::string_view(renderer).contains("llvmpipe") || !prepare(adapter))
            throw std::runtime_error("pinned llvmpipe GLES 3.0 material preparation failed");
        adapter.subscribed = adapter.fence->subscribe(plugin, &adapter, observe);
        if (!adapter.subscribed) throw std::runtime_error("ABI2 observer registration failed");
        invalidContextControl(adapter);
        if (!HyprlandAPI::registerHyprCtlCommand(plugin, {
                .name = "post-wallpaper-lease:revoke-before-copy",
                .handler = [](const IPC::Socket1::SRequest&) -> IPC::Socket1::SResponse {
                    return adapter.probe->revokeBeforeCopy(adapter.plugin) ? "ok" : "late revoke refused";
                }})) throw std::runtime_error("cannot register private late-revoke control");
        if (!HyprlandAPI::registerHyprCtlCommand(plugin, {
                .name = "post-wallpaper-lease:disarm",
                .handler = [](const IPC::Socket1::SRequest&) -> IPC::Socket1::SResponse {
                    if (!adapter.subscribed) return "not subscribed";
                    adapter.fence->unsubscribe(adapter.plugin);
                    adapter.subscribed = false;
                    return "ok";
                }})) throw std::runtime_error("cannot register private disarm control");
        if (!adapter.probe->pin(plugin, &adapter, draw, adapter.sampler))
            throw std::runtime_error("native pin refused the prepared material");
        std::fprintf(stderr, "post-wallpaper-guest prepared renderer=llvmpipe gles=3.0\n");
    } catch (...) {
        adapter.release();
        throw;
    }
    return {"post-wallpaper-lease-probe", "Private pinned sampled evidence", "Hyprimate", "1"};
}

APICALL EXPORT void PLUGIN_EXIT() { adapter.release(); }
