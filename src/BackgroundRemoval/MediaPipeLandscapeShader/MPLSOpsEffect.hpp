// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <vector>

#include <graphics/graphics.h>

#include "MPLSOps.hpp"

namespace BackgroundRemoval
{

/// The effect that evaluates the network lacks a parameter or a technique, which only a broken build causes. The
/// message is fixed and the name of what is missing is kept apart (SP-00021). The name is a string literal: the name of
/// a parameter, of a layer, or of a technique, all of static storage.
class MPLSEffectError final : public std::exception
{
  public:
    enum class Missing
    {
        kParameter,
        kTechnique,
    };

    MPLSEffectError(const Missing missing, const char *const name) noexcept : missing_{missing}, name_{name}
    {
    }

    [[nodiscard]] auto what() const noexcept -> const char * override
    {
        return missing_ == Missing::kParameter ? "MediaPipeLandscape effect parameter is missing"
                                               : "MediaPipeLandscape effect technique is missing";
    }

    [[nodiscard]] auto missing() const noexcept -> Missing
    {
        return missing_;
    }

    [[nodiscard]] auto name() const noexcept -> const char *
    {
        return name_;
    }

  private:
    Missing missing_;
    const char *name_;
};

/// The effect that evaluates the network, and its texture parameters.
struct MPLSEffect final
{
    /// @throws MPLSEffectError when the effect lacks a parameter or the Draw technique.
    explicit MPLSEffect(gs_effect_t *effect);

    MPLSEffect(const MPLSEffect &) = delete;
    auto operator=(const MPLSEffect &) -> MPLSEffect & = delete;
    MPLSEffect(MPLSEffect &&) = delete;
    auto operator=(MPLSEffect &&) -> MPLSEffect & = delete;

    gs_effect_t *const effect;
    gs_eparam_t *const epTensor;
    gs_eparam_t *const epScale;
    gs_eparam_t *const epTensorB;
    gs_eparam_t *const epScaleB;
    gs_eparam_t *const epTensorR;
    gs_eparam_t *const epWeights;
    gs_eparam_t *const epBias;
    /// The weights and bias of a second layer, expand of a gate drawn in one pass.
    gs_eparam_t *const epWeightsE;
    gs_eparam_t *const epBiasE;
    gs_eparam_t *const epImage;
};

/// The effect that evaluates the network, compiled on the first call inside the graphics context
/// and shared by every pipeline; libobs keeps it until the graphics subsystem is destroyed.
/// @throws std::runtime_error with the compiler's messages when the effect cannot be created.
/// @throws MPLSEffectError when it lacks a parameter or the Draw technique.
const MPLSEffect &makeMPLSEffect();

/// The backend of MPLSNetwork on OBS pixel shaders: each layer is drawn by a technique of its own in the effect of
/// makeMPLSEffect(), and tensors, weights and the output are textures (SP-00009).
///
/// Passes draw with the render state that the caller sets up and saves: blending off, and framebuffer sRGB off, so
/// that the passes store values as they compute them. Construct, use and destroy instances only inside the OBS
/// graphics context.
class MPLSOpsEffect final : public MPLSOps
{
  public:
    /// Creates the weight and bias textures of every layer, the input and the output, with the effect shared by all
    /// pipelines (makeMPLSEffect()).
    /// @throws std::runtime_error when the effect or a texture cannot be created.
    /// @throws MPLSEffectError when the effect lacks a technique or a parameter, and MPLSLayerError when the weight
    /// textures of a layer cannot be created.
    MPLSOpsEffect();
    ~MPLSOpsEffect() noexcept override;

    MPLSOpsEffect(const MPLSOpsEffect &) = delete;
    auto operator=(const MPLSOpsEffect &) -> MPLSOpsEffect & = delete;
    MPLSOpsEffect(MPLSOpsEffect &&) = delete;
    auto operator=(MPLSOpsEffect &&) -> MPLSOpsEffect & = delete;

    /// Draws image, of any size, scaled to the input of the network.
    void drawInput(gs_texture_t *image) noexcept;

    /// The input of the network as drawInput() drew it, kModelWidth x kModelHeight in 8-bit BGRA, which the inference
    /// gate reads back (SP-00023).
    [[nodiscard]] auto inputTexture() const noexcept -> gs_texture_t *
    {
        return input_.texture.get();
    }

    /// The output of the network, the foreground probability, kModelWidth x kModelHeight in R8.
    [[nodiscard]] auto probability() const noexcept -> gs_texture_t *
    {
        return probability_.get();
    }

    [[nodiscard]] auto input() const noexcept -> const Tensor & override;
    void beginFrame() noexcept override;
    auto run(const DenseOp &op) -> const Tensor & override;
    auto run(const DepthwiseOp &op) -> const Tensor & override;
    auto run(const GateOp &op) -> const Tensor & override;
    void run(const DeconvOp &op) override;

  private:
    struct TextureDeleter
    {
        void operator()(gs_texture_t *texture) const noexcept
        {
            gs_texture_destroy(texture);
        }
    };

    using Texture = std::unique_ptr<gs_texture_t, TextureDeleter>;

    /// A packed tensor in an RGBA32F texture, its slices side by side; see MPLSOpsEffect.cpp for the layout.
    struct EffectTensor final : Tensor
    {
        Texture texture;
    };

    /// The weight and bias textures of a layer.
    struct LayerTextures
    {
        Texture weights;
        Texture bias;
    };

    /// The textures of one pass, one per texture parameter; null for the ones it does not read.
    struct PassTextures
    {
        /// The input of every pass (A), and its per-channel scale.
        gs_texture_t *tensor = nullptr;
        gs_texture_t *scale = nullptr;
        /// A second input (B), and its per-channel scale.
        gs_texture_t *tensorB = nullptr;
        gs_texture_t *scaleB = nullptr;
        /// A residual added to the output (R).
        gs_texture_t *tensorR = nullptr;
        gs_texture_t *weights = nullptr;
        gs_texture_t *bias = nullptr;
        /// The weights and bias of expand of a gate drawn in one pass.
        gs_texture_t *weightsE = nullptr;
        gs_texture_t *biasE = nullptr;
        gs_texture_t *image = nullptr;
    };

    /// A ReduceMean pass over A of width x height x slices, or over A + B: the names of the techniques of its steps,
    /// of static storage and checked once. mean draws it in one pass; otherwise it is null, and columnSum and then
    /// rowMean draw it.
    struct MeanPass
    {
        const char *mean;
        const char *columnSum;
        const char *rowMean;
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t slices;
        bool addsB;
    };

    /// The texture of a tensor that this backend returned, or null for none. MPLSNetwork gives the passes only the
    /// tensors that the backend returned.
    static auto textureOf(const Tensor *tensor) noexcept -> gs_texture_t *;

    auto allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const EffectTensor &;
    /// The ReduceMean pass over A, or over A + B, for the layer that reads it.
    /// @throws MPLSLayerError when the effect has none of that shape.
    auto meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &;
    /// Draws the means of the slices of A, or of A + B, into a 1x1 tensor, for the layer that reads them.
    auto mean(const Layer &reader, const Tensor &a, const Tensor *b) -> const EffectTensor &;
    void draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
              const PassTextures &textures) noexcept;
    void drawPass(const char *technique, const EffectTensor &output, const PassTextures &textures) noexcept;

    const MPLSEffect &effect_;
    /// The weight and bias textures of the layers, indexed as MPLSLayers::kLayers, created once.
    std::vector<LayerTextures> layerTextures_;
    std::vector<MeanPass> meanPasses_;
    /// The technique of the gate drawn in one pass whose expand is the layer, indexed as MPLSLayers::kLayers, or null
    /// for a layer that is not expand of such a gate.
    std::vector<const char *> gateMlpTechniques_;
    EffectTensor input_;
    Texture probability_;
    /// Intermediate tensors in program order. The program is fixed, so the same sequence of allocations repeats every
    /// frame; the textures are created on the first frame.
    std::deque<EffectTensor> tensors_;
    std::size_t nextTensor_ = 0;
};

} // namespace BackgroundRemoval
