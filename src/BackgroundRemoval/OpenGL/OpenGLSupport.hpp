// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

// What the OpenGL backends of MPLSNetwork and MaskCompositor (MPLSOpsOpenGL and MaskCompositorOpsOpenGL) need of
// OpenGL besides a current context: the declarations of OpenGL 4.1 core and two checks. Making a context is left to the
// tool that runs them, such as MPLSApplet. The plugin does not build them.

#if defined(__APPLE__)
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#elif defined(__linux__)
// The functions of OpenGL core, which libOpenGL of libglvnd exports, and the tokens of GL_EXT_texture_sRGB_decode.
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#else
#error "The OpenGL backends are built only on macOS and Linux."
#endif

namespace BackgroundRemoval
{

/// Whether the current context has the extension.
[[nodiscard]] auto hasOpenGLExtension(const char *name) noexcept -> bool;

/// Throws std::runtime_error naming what when OpenGL has recorded an error.
void throwIfOpenGLError(const char *what);

} // namespace BackgroundRemoval
