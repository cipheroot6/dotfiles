#pragma once

#include <array>
#include <cstdio>

#include <GLES3/gl3.h>

namespace hyprimate::gl {
    using ProgramDiagnostic = void (*)(
        const char *label, const char *stage, const char *message) noexcept;

    // Requires the owning GLES context current. Publishes only a linked program; caller owns it.
    [[nodiscard]] GLuint build_program(const GLchar *vertex,
        const GLchar *fragment,
        const char *label,
        ProgramDiagnostic report = nullptr) noexcept;
}  // namespace hyprimate::gl
