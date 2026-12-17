// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// AppletGraphics on OpenGL, for macOS and Linux: MPLSOpsOpenGL on the OpenGL 4.1 core
// context of the window, which also draws the output into the window.

#include "AppletGraphics.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsOpenGL.hpp>

namespace BackgroundRemoval
{

namespace
{

/// Throws std::runtime_error naming what when OpenGL has recorded an error.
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

/// A strip of four vertices over the viewport, made from gl_VertexID without a vertex buffer, with the uv of the image:
/// its top row, row 0 of the texture, at the top.
constexpr char kVertexShader[] = R"GLSL(#version 410 core
uniform float mirror;
out vec2 v_uv;
void main()
{
    vec2 position = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    v_uv = vec2(mirror > 0.5 ? 1.0 - position.x : position.x, 1.0 - position.y);
    gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

/// The video, opaque.
constexpr char kVideoShader[] = R"GLSL(#version 410 core
uniform sampler2D image;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    o_color = vec4(texture(image, v_uv).rgb, 1.0);
}
)GLSL";

/// The diagnostics, blended over the video.
constexpr char kOverlayShader[] = R"GLSL(#version 410 core
uniform sampler2D image;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    o_color = texture(image, v_uv);
}
)GLSL";

auto compileShader(GLenum type, const char *source) -> GLuint
{
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE)
    {
        std::string log(1024, '\0');
        glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error("Cannot compile a shader of the window: " + log);
    }
    return shader;
}

auto linkProgram(const char *fragmentSource) -> GLuint
{
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, kVertexShader);
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint status = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (status != GL_TRUE)
    {
        glDeleteProgram(program);
        throw std::runtime_error("Cannot link a program of the window");
    }
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "image"), 0);
    glUseProgram(0);
    return program;
}

/// The window and its OpenGL 4.1 core context, which go last.
class Window final
{
  public:
    explicit Window(const char *title)
    {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window_ = SDL_CreateWindow(title, 1280, 720,
                                   SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (window_ == nullptr)
        {
            throwSDLError("Cannot create the window");
        }
        context_ = SDL_GL_CreateContext(window_);
        if (context_ == nullptr)
        {
            SDL_DestroyWindow(window_);
            throwSDLError("Cannot create an OpenGL 4.1 core context");
        }
        // The clock of F paces the frames; a swap does not wait for the display.
        SDL_GL_SetSwapInterval(0);
    }

    Window(const Window &) = delete;
    auto operator=(const Window &) -> Window & = delete;
    Window(Window &&) = delete;
    auto operator=(Window &&) -> Window & = delete;

    ~Window() noexcept
    {
        SDL_GL_DestroyContext(context_);
        SDL_DestroyWindow(window_);
    }

    [[nodiscard]] auto get() const noexcept -> SDL_Window *
    {
        return window_;
    }

  private:
    SDL_Window *window_ = nullptr;
    SDL_GLContext context_ = nullptr;
};

class AppletGraphicsOpenGL final : public AppletGraphics
{
  public:
    AppletGraphicsOpenGL(const char *title, const Settings &settings)
        : window_(title), pipeline_(settings),
          probability_(
              MPLSOpsOpenGL::wrap(pipeline_.ops.probabilityTexture(), MPLSOps::kModelWidth, MPLSOps::kModelHeight))
    {
        videoProgram_ = linkProgram(kVideoShader);
        overlayProgram_ = linkProgram(kOverlayShader);
        mirrorLocation_ = glGetUniformLocation(videoProgram_, "mirror");
        glGenVertexArrays(1, &vertexArray_);
        // The output is read as it is stored, without decoding sRGB, whatever its own parameters are.
        glGenSamplers(1, &sampler_);
        glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);
        glGenTextures(1, &overlayTexture_);
        glBindTexture(GL_TEXTURE_2D, overlayTexture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    AppletGraphicsOpenGL(const AppletGraphicsOpenGL &) = delete;
    auto operator=(const AppletGraphicsOpenGL &) -> AppletGraphicsOpenGL & = delete;
    AppletGraphicsOpenGL(AppletGraphicsOpenGL &&) = delete;
    auto operator=(AppletGraphicsOpenGL &&) -> AppletGraphicsOpenGL & = delete;

    ~AppletGraphicsOpenGL() noexcept override
    {
        glDeleteTextures(1, &overlayTexture_);
        glDeleteSamplers(1, &sampler_);
        glDeleteVertexArrays(1, &vertexArray_);
        glDeleteProgram(overlayProgram_);
        glDeleteProgram(videoProgram_);
    }

    [[nodiscard]] auto window() const noexcept -> SDL_Window * override
    {
        return window_.get();
    }

    [[nodiscard]] auto description() const -> std::string override
    {
        const auto *const renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        const auto *const version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
        return std::string(renderer != nullptr ? renderer : "?") + ", OpenGL " + (version != nullptr ? version : "?");
    }

    void infer(const std::uint8_t *rgba) override
    {
        pipeline_.infer(rgba);
    }

    void upload(const std::uint8_t *bgra, std::size_t width, std::size_t height) override
    {
        glBindTexture(GL_TEXTURE_2D, textureOf(pipeline_.frame(width, height)));
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_BGRA,
                        GL_UNSIGNED_INT_8_8_8_8_REV, bgra);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void setBackground(const std::uint8_t *bgra, std::size_t width, std::size_t height) override
    {
        glBindTexture(GL_TEXTURE_2D, textureOf(pipeline_.background(width, height)));
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_BGRA,
                        GL_UNSIGNED_INT_8_8_8_8_REV, bgra);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void composite() override
    {
        pipeline_.composite(probability_);
        glFinish();
        throwIfOpenGLError("OpenGL failed to draw a frame");
    }

    void setSettings(const Settings &settings) override
    {
        pipeline_.apply(settings);
    }

    void setOverlay(const SDL_Surface &overlay) override
    {
        glBindTexture(GL_TEXTURE_2D, overlayTexture_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, overlay.pitch / 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, overlay.w, overlay.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, overlay.pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        overlayWidth_ = overlay.w;
        overlayHeight_ = overlay.h;
    }

    void present(bool mirror, int scale) override
    {
        int drawableWidth = 0;
        int drawableHeight = 0;
        SDL_GetWindowSizeInPixels(window_.get(), &drawableWidth, &drawableHeight);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, drawableWidth, drawableHeight);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_BLEND);
        glClearColor(0.0F, 0.0F, 0.0F, 1.0F);
        glClear(GL_COLOR_BUFFER_BIT);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(vertexArray_);
        if (const MPLSCompositorOps::Image *const output = pipeline_.output())
        {
            const CentredRectangle video = fitFrame(output->width, output->height, drawableWidth, drawableHeight);
            glViewport(video.x, video.y, video.width, video.height);
            glUseProgram(videoProgram_);
            glUniform1f(mirrorLocation_, mirror ? 1.0F : 0.0F);
            glBindTexture(GL_TEXTURE_2D, textureOf(*output));
            glBindSampler(0, sampler_);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindSampler(0, 0);
        }
        if (overlayWidth_ > 0)
        {
            const int overlayWidth = overlayWidth_ * scale;
            const int overlayHeight = overlayHeight_ * scale;
            glViewport(0, drawableHeight - overlayHeight, overlayWidth, overlayHeight);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(overlayProgram_);
            glBindTexture(GL_TEXTURE_2D, overlayTexture_);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glDisable(GL_BLEND);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindVertexArray(0);
        glUseProgram(0);
        SDL_GL_SwapWindow(window_.get());
    }

  private:
    [[nodiscard]] static auto textureOf(const MPLSCompositorOps::Image &image) noexcept -> GLuint
    {
        return static_cast<const MPLSOpsOpenGL::GLImage &>(image).texture;
    }

    // The window and its context first, so that they go after every object of OpenGL.
    Window window_;
    AppletPipeline<MPLSOpsOpenGL> pipeline_;
    /// The probability of the network, the R8 texture of MPLSOpsOpenGL, as the plugin keeps it.
    MPLSOpsOpenGL::GLImage probability_;

    GLuint videoProgram_ = 0;
    GLuint overlayProgram_ = 0;
    GLint mirrorLocation_ = -1;
    GLuint vertexArray_ = 0;
    GLuint sampler_ = 0;
    GLuint overlayTexture_ = 0;
    int overlayWidth_ = 0;
    int overlayHeight_ = 0;
};

} // namespace

auto AppletGraphics::create(const char *title, const Settings &settings) -> std::unique_ptr<AppletGraphics>
{
    return std::make_unique<AppletGraphicsOpenGL>(title, settings);
}

} // namespace BackgroundRemoval
