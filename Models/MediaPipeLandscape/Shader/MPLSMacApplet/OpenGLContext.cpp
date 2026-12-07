// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "OpenGLContext.hpp"

#include <stdexcept>
#include <string>

namespace BackgroundRemoval
{

OpenGLContext::OpenGLContext()
{
    const CGLPixelFormatAttribute attributes[] = {
        kCGLPFAOpenGLProfile,
        static_cast<CGLPixelFormatAttribute>(kCGLOGLPVersion_GL4_Core),
        kCGLPFAAccelerated,
        kCGLPFAAllowOfflineRenderers,
        static_cast<CGLPixelFormatAttribute>(0),
    };
    CGLPixelFormatObj pixelFormat = nullptr;
    GLint count = 0;
    if (CGLChoosePixelFormat(attributes, &pixelFormat, &count) != kCGLNoError || !pixelFormat)
    {
        throw std::runtime_error("No OpenGL 4.1 core pixel format is available");
    }
    const CGLError error = CGLCreateContext(pixelFormat, nullptr, &context_);
    CGLReleasePixelFormat(pixelFormat);
    if (error != kCGLNoError || !context_)
    {
        throw std::runtime_error("Failed to create an OpenGL context");
    }
    makeCurrent();
}

OpenGLContext::~OpenGLContext() noexcept
{
    if (CGLGetCurrentContext() == context_)
    {
        CGLSetCurrentContext(nullptr);
    }
    CGLReleaseContext(context_);
}

void OpenGLContext::makeCurrent() const noexcept
{
    CGLSetCurrentContext(context_);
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
