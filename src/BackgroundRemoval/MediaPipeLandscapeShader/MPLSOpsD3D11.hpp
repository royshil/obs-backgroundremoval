// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#if defined(_WIN32)
#include <d3d11.h>
#include <wrl/client.h>
#else
#error "The Direct3D 11 backends are built only on Windows."
#endif

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

namespace BackgroundRemoval
{

/// The backend of MPLSNetwork on Direct3D 11, for tools that run the network outside OBS, such as MPLSApplet.
/// It is kept beside MPLSOpsEffect, whose passes it ports, so that a change to those passes meets it; the plugin does
/// not build it.
///
/// It draws the passes as the Direct3D 11 renderer of OBS Studio, the default on Windows, draws the passes of
/// MPLSOpsEffect, without the rest of libobs: one pixel shader per layer, per step of a ReduceMean pass and per gate
/// drawn in one pass, with the HLSL functions of MPLSOpsEffect as they are and its pixel shaders generated from the
/// same X-macros, with every shape a literal, compiled as libobs-d3d11 compiles them, for ps_4_0 at optimization level
/// 3; each pass a draw of a strip of four vertices over its target, as gs_draw_sprite(); the input in R8G8B8A8_UNORM,
/// the tensors in R32G32B32A32_FLOAT textures in the layout of MPLSOpsEffect, the weights and biases in
/// R16G16B16A16_FLOAT textures, and the output in an R8_UNORM texture.
///
/// It runs on the immediate context of the device it is given, on one thread at a time.
class MPLSOpsD3D11 final : public MPLSOps
{
  public:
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

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace BackgroundRemoval
