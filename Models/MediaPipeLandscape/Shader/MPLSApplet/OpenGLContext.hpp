// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#if defined(__APPLE__)
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#elif defined(__linux__)
// The functions of OpenGL core, which libOpenGL of libglvnd exports, and the tokens of GL_EXT_texture_sRGB_decode.
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#else
#error "The OpenGL context of the applet is made only on macOS and Linux."
#endif

#if defined(__APPLE__)
#include <OpenGL/OpenGL.h>
#else
#include <EGL/egl.h>
#endif

namespace BackgroundRemoval
{

/// An offscreen OpenGL 4.1 core context on the default GPU, made current on the thread that creates it, for the
/// OpenGL backends in the checks of MPLSApplet. They draw into framebuffers of their own and need no drawable.
/// The OpenGL renderer of OBS Studio on macOS runs on a context of the same profile. It is made with CGL on macOS
/// (OpenGLContext+CGL.cpp) and with EGL on Linux (OpenGLContext+EGL.cpp).
class OpenGLContext final
{
  public:
    /// Creates the context and makes it current.
    /// @throws std::runtime_error when it cannot be created.
    OpenGLContext();
    ~OpenGLContext() noexcept;

    OpenGLContext(const OpenGLContext &) = delete;
    auto operator=(const OpenGLContext &) -> OpenGLContext & = delete;
    OpenGLContext(OpenGLContext &&) = delete;
    auto operator=(OpenGLContext &&) -> OpenGLContext & = delete;

    /// Makes the context current on the calling thread.
    void makeCurrent() const noexcept;

    /// The renderer and the version, as glGetString() names them.
    [[nodiscard]] static auto description() -> std::string;

  private:
#if defined(__APPLE__)
    CGLContextObj context_ = nullptr;
#else
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
#endif
};

} // namespace BackgroundRemoval
