// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// What the OpenGL backends of MPLSNetwork and MaskCompositor (MPLSOpsOpenGL and MaskCompositorOpsOpenGL) need of
// OpenGL besides a current context: the declarations of OpenGL 4.1 core and two checks. Making a context is left to the
// tool that runs them, such as MPLSMacApplet. The plugin does not build them.

#if defined(__APPLE__)
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#else
#error "The OpenGL backends are built only on macOS."
#endif

namespace BackgroundRemoval
{

/// Whether the current context has the extension.
[[nodiscard]] auto hasOpenGLExtension(const char *name) noexcept -> bool;

/// Throws std::runtime_error naming what when OpenGL has recorded an error.
void throwIfOpenGLError(const char *what);

} // namespace BackgroundRemoval
