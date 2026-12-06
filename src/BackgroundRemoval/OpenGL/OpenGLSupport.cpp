// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "OpenGLSupport.hpp"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace BackgroundRemoval
{

auto hasOpenGLExtension(const char *name) noexcept -> bool
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint index = 0; index < count; ++index)
    {
        const auto *const extension =
            reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index)));
        if (extension && std::strcmp(extension, name) == 0)
        {
            return true;
        }
    }
    return false;
}

void throwIfOpenGLError(const char *what)
{
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR)
    {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%04X", error);
        throw std::runtime_error(std::string(what) + ": OpenGL error " + code);
    }
}

} // namespace BackgroundRemoval
