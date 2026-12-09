// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#include <BackgroundRemoval/OpenGL/OpenGLSupport.hpp>

#include <OpenGL/OpenGL.h>

namespace BackgroundRemoval
{

/// An offscreen OpenGL 4.1 core context on the default GPU, made current on the thread that creates it, for the
/// OpenGL backends in the checks of MPLSApplet. They draw into framebuffers of their own and need no drawable. The
/// OpenGL renderer of OBS Studio on macOS runs on a context of the same profile. It is made with CGL
/// (OpenGLContext+CGL.cpp).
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
    CGLContextObj context_ = nullptr;
};

} // namespace BackgroundRemoval
