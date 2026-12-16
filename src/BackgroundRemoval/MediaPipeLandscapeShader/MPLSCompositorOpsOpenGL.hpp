// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>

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

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOps.hpp>

namespace BackgroundRemoval
{

/// The passes of MPLSCompositor on OpenGL 4.1 core, for tools that run the compositor outside OBS, such as
/// MPLSApplet. It is kept beside MPLSCompositorOpsEffect, whose passes it ports, so that a change to those passes
/// meets it; the plugin does not build it.
///
/// It draws the passes as the OpenGL renderer of OBS Studio draws those of MPLSCompositorOpsEffect, without the rest
/// of libobs: each pass covers its target with one fragment per texel at its centre; textures are sampled bilinearly
/// with clamped addressing; colour images are GL_SRGB8_ALPHA8 textures, which the passes of prepare() read without
/// decoding (GL_SKIP_DECODE_EXT) and write without encoding, and which the draws read decoded from sRGB and blend into
/// the output by the source alpha, in linear space, with GL_FRAMEBUFFER_SRGB, as libobs-opengl draws an sRGB-aware
/// filter.
///
/// It needs a current OpenGL 4.1 core context, made by the tool that runs it, with GL_EXT_texture_sRGB_decode while it
/// is created, used and destroyed, and while its images are destroyed. Use an instance on one thread at a time.
class MPLSCompositorOpsOpenGL final : public MPLSCompositorOps
{
  public:
    /// A texture as an image: GL_R8 for a mask or a probability, GL_SRGB8_ALPHA8 for colour, GL_RGBA32F or GL_RGBA16F
    /// for the guided filter.
    struct GLImage final : Image
    {
        GLuint texture = 0;
        /// GL_TEXTURE_2D, or GL_TEXTURE_RECTANGLE for an output that is only drawn into, such as one on an IOSurface.
        GLenum target = GL_TEXTURE_2D;
        /// Whether the image deletes the texture: one of createImage(), not of wrap().
        bool owned = false;

        GLImage(GLuint texture, GLenum target, std::uint32_t width, std::uint32_t height, bool owned) noexcept;
        ~GLImage() noexcept override;

        GLImage(const GLImage &) = delete;
        auto operator=(const GLImage &) -> GLImage & = delete;
        GLImage(GLImage &&) = delete;
        auto operator=(GLImage &&) -> GLImage & = delete;
    };

    /// An image of a texture of the caller, of width x height: GL_R8, or for a frame or an output GL_SRGB8_ALPHA8. The
    /// passes sample textures of GL_TEXTURE_2D only; an output may be of GL_TEXTURE_RECTANGLE.
    static auto wrap(GLuint texture, std::uint32_t width, std::uint32_t height, GLenum target = GL_TEXTURE_2D) noexcept
        -> GLImage;

    /// Compiles the programs.
    /// @throws std::runtime_error when they cannot be compiled, or the context has no GL_EXT_texture_sRGB_decode.
    MPLSCompositorOpsOpenGL();
    ~MPLSCompositorOpsOpenGL() noexcept override;

    MPLSCompositorOpsOpenGL(const MPLSCompositorOpsOpenGL &) = delete;
    auto operator=(const MPLSCompositorOpsOpenGL &) -> MPLSCompositorOpsOpenGL & = delete;
    MPLSCompositorOpsOpenGL(MPLSCompositorOpsOpenGL &&) = delete;
    auto operator=(MPLSCompositorOpsOpenGL &&) -> MPLSCompositorOpsOpenGL & = delete;

    /// Sets the output of the draws that follow, a colour image, which the first draw clears to clearColor, in linear
    /// space, before it blends.
    void begin(const Image &output, std::array<float, 4> clearColor) noexcept;

    auto createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image> override;
    void run(const RefineMaskOp &op) noexcept override;
    void run(const CopyMaskOp &op) noexcept override;
    void run(const GuideOp &op) noexcept override;
    void run(const BoxFilterOp &op) noexcept override;
    void run(const GuidedCoefficientsOp &op) noexcept override;
    void run(const GuidedFinalizeOp &op) noexcept override;
    void run(const DownsampleOp &op) noexcept override;
    void run(const UpsampleOp &op) noexcept override;
    void run(const RemoveBackgroundOp &op) noexcept override;
    void run(const DrawFrameOp &op) noexcept override;
    void run(const DrawBlurredOp &op) noexcept override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace BackgroundRemoval
