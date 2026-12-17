// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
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
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

namespace BackgroundRemoval
{

/// The backend of MPLSNetwork and MPLSCompositor on OpenGL 4.1 core, for tools that run them outside OBS, such as
/// MPLSApplet. It is kept beside MPLSOpsEffect, whose passes it ports, so that a change to those passes meets it; the
/// plugin does not build it.
///
/// For the network, it draws the passes as the OpenGL renderer of OBS Studio draws the passes of MPLSOpsEffect, without
/// the rest of libobs: one program per layer, per step of a ReduceMean pass and per gate drawn in one pass, ported one
/// to one from the pixel shaders of MPLSOpsEffect and generated from the same X-macros, with every shape a literal,
/// reading texels with texelFetch(), as libobs-opengl translates Load(); each pass a draw of a strip of four vertices
/// over its target, bound to a framebuffer of its own; the input in RGBA8, the tensors in RGBA32F textures in the
/// layout of MPLSOpsEffect, the weights and biases in RGBA16F textures, and the output in an R8 texture.
///
/// For the compositor, each pass covers its target with one fragment per texel at its centre; textures are sampled
/// bilinearly with clamped addressing; colour images are GL_SRGB8_ALPHA8 textures, which the passes of prepare() read
/// without decoding (GL_SKIP_DECODE_EXT) and write without encoding, except the composite over the background image,
/// which reads them decoded and writes them encoded with GL_FRAMEBUFFER_SRGB, without blending, and which the draws
/// read decoded from sRGB and blend into the output by the source alpha, in linear space, with GL_FRAMEBUFFER_SRGB, as
/// libobs-opengl draws an sRGB-aware filter.
///
/// It needs a current OpenGL 4.1 core context, made by the tool that runs it, with GL_EXT_texture_sRGB_decode while it
/// is created, used and destroyed, and while its images are destroyed. Use an instance on one thread at a time.
class MPLSOpsOpenGL final : public MPLSOps, public MPLSCompositorOps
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

    /// Compiles the programs and creates the textures of the weights, the input and the output.
    /// @throws std::runtime_error when a program or a texture cannot be created, or the context has no
    /// GL_EXT_texture_sRGB_decode.
    /// @throws MPLSLayerError when the weight textures of a layer cannot be created.
    MPLSOpsOpenGL();
    ~MPLSOpsOpenGL() noexcept override;

    MPLSOpsOpenGL(const MPLSOpsOpenGL &) = delete;
    auto operator=(const MPLSOpsOpenGL &) -> MPLSOpsOpenGL & = delete;
    MPLSOpsOpenGL(MPLSOpsOpenGL &&) = delete;
    auto operator=(MPLSOpsOpenGL &&) -> MPLSOpsOpenGL & = delete;

    /// Sets the input of the network from kModelHeight rows of kModelWidth RGBA pixels of 8 bits, rowBytes apart, a
    /// multiple of 4, as values in [0, 1]. Call it before the network is evaluated.
    void setInput(const std::uint8_t *rgba, std::size_t rowBytes) noexcept;

    /// Waits until the GPU has run the passes drawn since beginFrame().
    /// @throws std::runtime_error when OpenGL has recorded an error.
    void finish();

    /// The GPU time of the last finished frame, by a GL_TIME_ELAPSED query around its passes, in milliseconds. The
    /// OpenGL of macOS on Apple GPUs does not time single passes: GL_TIMESTAMP reads 0, and a query around one pass
    /// reads 0 for most passes.
    [[nodiscard]] auto frameMilliseconds() const noexcept -> double;

    /// Reads the output of the last finished frame, the foreground probability, into kModelHeight rows of kModelWidth
    /// bytes, rowBytes apart, as the R8 texture stores it.
    void readProbability(std::uint8_t *probability, std::size_t rowBytes) const noexcept;

    /// The R8 texture of the output, kModelWidth x kModelHeight, which holds the probability of the last frame that
    /// ran the network until the next one does, so that the compositor can read it as the plugin does.
    [[nodiscard]] auto probabilityTexture() const noexcept -> GLuint;

    [[nodiscard]] auto input() const noexcept -> const Tensor & override;
    void beginFrame() noexcept override;
    auto run(const DenseOp &op) -> const Tensor & override;
    auto run(const DepthwiseOp &op) -> const Tensor & override;
    auto run(const GateOp &op) -> const Tensor & override;
    void run(const DeconvOp &op) override;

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
    void run(const ReplaceBackgroundOp &op) noexcept override;
    void run(const RemoveBackgroundOp &op) noexcept override;
    void run(const DrawFrameOp &op) noexcept override;
    void run(const DrawBlurredOp &op) noexcept override;

  private:
    struct Impl;
    struct CompositorImpl;

    /// Creates the passes of the compositor, at the end of the constructor.
    void createCompositorPasses();

    std::unique_ptr<Impl> impl_;
    std::unique_ptr<CompositorImpl> compositor_;
};

} // namespace BackgroundRemoval
