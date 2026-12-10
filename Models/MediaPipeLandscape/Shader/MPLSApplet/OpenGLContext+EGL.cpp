// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// OpenGLContext on Linux, by EGL: a context on the surfaceless platform of Mesa, which renders on the
// GPU of the render node without a window system.

#include "OpenGLContext.hpp"

#include <stdexcept>
#include <string>

#include <EGL/eglext.h>

namespace BackgroundRemoval
{

OpenGLContext::OpenGLContext()
{
    display_ = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (display_ == EGL_NO_DISPLAY || eglInitialize(display_, nullptr, nullptr) != EGL_TRUE)
    {
        throw std::runtime_error("No EGL display on the surfaceless platform is available");
    }
    if (eglBindAPI(EGL_OPENGL_API) != EGL_TRUE)
    {
        throw std::runtime_error("EGL cannot bind OpenGL");
    }
    // clang-format off
    const EGLint configAttributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_NONE,
    };
    // clang-format on
    EGLConfig config = nullptr;
    EGLint count = 0;
    if (eglChooseConfig(display_, configAttributes, &config, 1, &count) != EGL_TRUE || count < 1)
    {
        throw std::runtime_error("No EGL config of OpenGL is available");
    }
    // clang-format off
    const EGLint contextAttributes[] = {
        EGL_CONTEXT_MAJOR_VERSION, 4,
        EGL_CONTEXT_MINOR_VERSION, 1,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE,
    };
    // clang-format on
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, contextAttributes);
    if (context_ == EGL_NO_CONTEXT)
    {
        throw std::runtime_error("Failed to create an OpenGL 4.1 core context");
    }
    makeCurrent();
}

OpenGLContext::~OpenGLContext() noexcept
{
    if (eglGetCurrentContext() == context_)
    {
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    // The display is shared by every context on the platform, so it is not terminated.
    eglDestroyContext(display_, context_);
}

void OpenGLContext::makeCurrent() const noexcept
{
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, context_);
}

auto OpenGLContext::description() -> std::string
{
    const auto string = [](GLenum name) {
        const auto *const value = reinterpret_cast<const char *>(glGetString(name));
        return std::string(value ? value : "?");
    };
    return string(GL_RENDERER) + ", OpenGL " + string(GL_VERSION);
}

} // namespace BackgroundRemoval
