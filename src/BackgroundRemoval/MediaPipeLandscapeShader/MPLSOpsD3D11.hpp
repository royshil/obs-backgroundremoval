// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#if defined(_WIN32)
#include <d3d11.h>
#include <wrl/client.h>
#else
#error "The Direct3D 11 backends are built only on Windows."
#endif

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOps.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

namespace BackgroundRemoval
{

/// The backend of MPLSNetwork and MPLSCompositor on Direct3D 11, for tools that run them outside OBS, such as
/// MPLSApplet. It is kept beside MPLSOpsEffect, whose passes it ports, so that a change to those passes meets it; the
/// plugin does not build it.
///
/// For the network, it draws the passes as the Direct3D 11 renderer of OBS Studio, the default on Windows, draws the
/// passes of MPLSOpsEffect, without the rest of libobs: one pixel shader per layer, per step of a ReduceMean pass and
/// per gate drawn in one pass, with the HLSL functions of MPLSOpsEffect as they are and its pixel shaders generated
/// from the same X-macros, with every shape a literal, compiled as libobs-d3d11 compiles them, for ps_4_0 at
/// optimization level 3; each pass a draw of a strip of four vertices over its target, as gs_draw_sprite(); the input
/// in R8G8B8A8_UNORM, the tensors in R32G32B32A32_FLOAT textures in the layout of MPLSOpsEffect, the weights and biases
/// in R16G16B16A16_FLOAT textures, and the output in an R8_UNORM texture.
///
/// For the compositor, it compiles the pixel shaders of MPLSCompositorCodeHLSL.hpp, which MPLSOpsEffect shares, as
/// libobs-d3d11 compiles them; each pass a strip of four vertices over its target, with one fragment per texel at its
/// centre; textures sampled bilinearly with clamped addressing. Colour images are B8G8R8A8_TYPELESS textures, as
/// libobs-d3d11 makes GS_BGRA: the passes of prepare() read and write them through B8G8R8A8_UNORM views, as they are
/// stored, except the composite over the background image, which reads them decoded and writes through a
/// B8G8R8A8_UNORM_SRGB target without blending, and the draws read them through B8G8R8A8_UNORM_SRGB views, decoded, and
/// blend into the output by the source alpha through an B8G8R8A8_UNORM_SRGB target, in linear space, as libobs-d3d11
/// draws an sRGB-aware filter.
///
/// It runs on the immediate context of the device it is given, on one thread at a time.
class MPLSOpsD3D11 final : public MPLSOps, public MPLSCompositorOps
{
  public:
    /// A texture as an image, with the views the passes read and write it through: one of R8_UNORM for a mask or a
    /// probability, or of R32G32B32A32_FLOAT or R16G16B16A16_FLOAT for the guided filter, whose views are the same
    /// either way, or of B8G8R8A8_TYPELESS or R8G8B8A8_TYPELESS for colour, whose views are UNORM as stored and
    /// UNORM_SRGB decoded. A view is null when the texture is not bound so.
    struct D3D11Image final : Image
    {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> decodingView;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> encodingTarget;
    };

    /// An image of a texture of the caller, of a format of D3D11Image, with views for what it is bound as.
    /// @throws std::runtime_error when the texture is of another format or a view cannot be created.
    static auto wrap(ID3D11Texture2D *texture) -> std::unique_ptr<D3D11Image>;

    /// Compiles the shaders and creates the textures of the weights, the input and the output.
    /// @throws std::runtime_error when a shader or a texture cannot be created.
    /// @throws MPLSLayerError when the weight textures of a layer cannot be created.
    explicit MPLSOpsD3D11(ID3D11Device *device);
    ~MPLSOpsD3D11() noexcept override;

    MPLSOpsD3D11(const MPLSOpsD3D11 &) = delete;
    auto operator=(const MPLSOpsD3D11 &) -> MPLSOpsD3D11 & = delete;
    MPLSOpsD3D11(MPLSOpsD3D11 &&) = delete;
    auto operator=(MPLSOpsD3D11 &&) -> MPLSOpsD3D11 & = delete;

    /// Sets the input of the network from kModelHeight rows of kModelWidth RGBA pixels of 8 bits, rowBytes apart, a
    /// multiple of 4, as values in [0, 1]. Call it before the network is evaluated.
    void setInput(const std::uint8_t *rgba, std::size_t rowBytes) noexcept;

    /// Waits until the GPU has run the passes drawn since beginFrame(), and reads their GPU time.
    /// @throws std::runtime_error when the device was removed.
    void finish();

    /// The GPU time of the last finished frame, between two timestamp queries around its passes, in milliseconds, or
    /// a negative value when the timestamps were disjoint.
    [[nodiscard]] auto frameMilliseconds() const noexcept -> double;

    /// Reads the output of the last finished frame, the foreground probability, into kModelHeight rows of kModelWidth
    /// bytes, rowBytes apart, as the R8 texture stores it.
    void readProbability(std::uint8_t *probability, std::size_t rowBytes) const noexcept;

    /// The R8_UNORM texture of the output, kModelWidth x kModelHeight, which holds the probability of the last frame
    /// that ran the network until the next one does, so that the compositor can read it as the plugin does.
    [[nodiscard]] auto probabilityTexture() const noexcept -> ID3D11Texture2D *;

    [[nodiscard]] auto input() const noexcept -> const Tensor & override;
    void beginFrame() noexcept override;
    auto run(const DenseOp &op) -> const Tensor & override;
    auto run(const DepthwiseOp &op) -> const Tensor & override;
    auto run(const GateOp &op) -> const Tensor & override;
    void run(const DeconvOp &op) override;

    /// Sets the output of the draws that follow, a colour image bound as a render target, which the first draw clears
    /// to clearColor, in linear space, before it blends.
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
    void createCompositorPasses(ID3D11Device *device);

    std::unique_ptr<Impl> impl_;
    std::unique_ptr<CompositorImpl> compositor_;
};

} // namespace BackgroundRemoval
