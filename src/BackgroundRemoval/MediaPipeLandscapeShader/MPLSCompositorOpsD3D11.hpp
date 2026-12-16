// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>

#if defined(_WIN32)
#include <d3d11.h>
#include <wrl/client.h>
#else
#error "The Direct3D 11 backends are built only on Windows."
#endif

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOps.hpp>

namespace BackgroundRemoval
{

/// The passes of MPLSCompositor on Direct3D 11, for tools that run the compositor outside OBS, such as
/// MPLSApplet. It is kept beside MPLSCompositorOpsEffect, whose passes it ports, so that a change to those
/// passes meets it; the plugin does not build it.
///
/// It draws the passes as the Direct3D 11 renderer of OBS Studio draws those of MPLSCompositorOpsEffect, without the
/// rest of libobs: the pixel shaders of MPLSCompositorCodeHLSL.hpp, which MPLSCompositorOpsEffect shares, compiled as
/// libobs-d3d11 compiles them; each pass a strip of four vertices over its target, with one fragment per texel at its
/// centre; textures sampled bilinearly with clamped addressing. Colour images are B8G8R8A8_TYPELESS textures, as
/// libobs-d3d11 makes GS_BGRA: the passes of prepare() read and write them through B8G8R8A8_UNORM views, as they are
/// stored, and the draws read them through B8G8R8A8_UNORM_SRGB views, decoded, and blend into the output by the source
/// alpha through an B8G8R8A8_UNORM_SRGB target, in linear space, as libobs-d3d11 draws an sRGB-aware filter.
///
/// It runs on the immediate context of the device it is given, on one thread at a time.
class MPLSCompositorOpsD3D11 final : public MPLSCompositorOps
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

    /// Compiles the shaders.
    /// @throws std::runtime_error when they cannot be compiled.
    explicit MPLSCompositorOpsD3D11(ID3D11Device *device);
    ~MPLSCompositorOpsD3D11() noexcept override;

    MPLSCompositorOpsD3D11(const MPLSCompositorOpsD3D11 &) = delete;
    auto operator=(const MPLSCompositorOpsD3D11 &) -> MPLSCompositorOpsD3D11 & = delete;
    MPLSCompositorOpsD3D11(MPLSCompositorOpsD3D11 &&) = delete;
    auto operator=(MPLSCompositorOpsD3D11 &&) -> MPLSCompositorOpsD3D11 & = delete;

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
    void run(const RemoveBackgroundOp &op) noexcept override;
    void run(const DrawFrameOp &op) noexcept override;
    void run(const DrawBlurredOp &op) noexcept override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace BackgroundRemoval
