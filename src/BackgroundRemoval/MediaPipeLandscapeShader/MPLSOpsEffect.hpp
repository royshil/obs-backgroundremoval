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

#include "MPLSCompositorOps.hpp"
#include "MPLSOps.hpp"

namespace BackgroundRemoval
{

/// The effect failed to compile or lacks a parameter or technique. The fixed message and the
/// compiler diagnostic or missing name are kept apart (SP-00021).
class MPLSEffectError final : public std::exception
{
  public:
    enum class Reason
    {
        kParameter,
        kTechnique,
        kCompilation,
    };

    MPLSEffectError(Reason reason, const char *detail) noexcept : reason_{reason}, detail_{detail}
    {
    }

    [[nodiscard]] auto what() const noexcept -> const char * override
    {
        switch (reason_)
        {
        case Reason::kParameter:
            return "MediaPipeLandscape effect parameter is missing";
        case Reason::kTechnique:
            return "MediaPipeLandscape effect technique is missing";
        case Reason::kCompilation:
            return "MediaPipeLandscape effect compilation failed";
        }
        return "MediaPipeLandscape effect failed";
    }

    [[nodiscard]] auto detail() const noexcept -> const char *
    {
        return detail_;
    }

  private:
    Reason reason_;
    const char *detail_;
};

/// The effect that evaluates the network and composites the frame with its output, and its parameters.
struct MPLSEffect final
{
    /// @throws MPLSEffectError when the effect lacks a parameter, the Draw technique or a technique of the compositor.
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
    /// The frame, read by both the network and the compositor.
    gs_eparam_t *const epImage;

    // The parameters of the compositor.
    gs_eparam_t *const epBlurred;
    gs_eparam_t *const epMask;
    gs_eparam_t *const epProbability;
    gs_eparam_t *const epThreshold;
    gs_eparam_t *const epMaskWidth;
    gs_eparam_t *const epMaskHeight;
    gs_eparam_t *const epHalfPixel;
    gs_eparam_t *const epStrength;
    gs_eparam_t *const epFocusPoint;
    gs_eparam_t *const epLevelOffset;
    gs_eparam_t *const epLevelScale;
    gs_eparam_t *const epGuide;
    gs_eparam_t *const epEps;
    gs_eparam_t *const epBoxRadius;
    gs_eparam_t *const epBackground;
    gs_eparam_t *const epBackgroundRegion;
};

/// The effect of MPLSOpsEffect, compiled on the first call inside the graphics context and shared by every pipeline;
/// libobs keeps it until the graphics subsystem is destroyed.
/// @throws std::runtime_error with the compiler's messages when the effect cannot be created.
/// @throws MPLSEffectError when it lacks a parameter, the Draw technique or a technique of the compositor.
const MPLSEffect &makeMPLSEffect();

/// The backend of MPLSNetwork and MPLSCompositor on OBS pixel shaders, in the effect of makeMPLSEffect().
///
/// For the network, each layer is drawn by a technique of its own, and tensors, weights and the output are textures
/// (SP-00009). Its passes draw with the render state that the caller sets up and saves: blending off, and framebuffer
/// sRGB off, so that the passes store values as they compute them.
///
/// For the compositor, the passes of prepare() draw without blending into their targets, and the draws use the
/// current render target, projection and blend state of the caller.
///
/// Construct, use and destroy instances only inside the OBS graphics context.
class MPLSOpsEffect final : public MPLSOps, public MPLSCompositorOps
{
  public:
    struct TextureDeleter
    {
        void operator()(gs_texture_t *texture) const noexcept
        {
            gs_texture_destroy(texture);
        }
    };

    using Texture = std::unique_ptr<gs_texture_t, TextureDeleter>;

    /// A texture as an image of the compositor: owned when the backend created it, borrowed when it wraps one of the
    /// caller.
    struct EffectImage final : Image
    {
        gs_texture_t *texture = nullptr;
        Texture owned;
    };

    /// An image of a texture the caller owns and keeps alive while the image is used, such as the frame or the
    /// probability.
    static auto wrap(gs_texture_t *texture) noexcept -> EffectImage;

    /// The texture of an image of this backend.
    static auto textureOf(const Image &image) noexcept -> gs_texture_t *;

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

    void resetPassFailure() noexcept
    {
        failedTechnique_ = nullptr;
    }

    [[nodiscard]] auto failedTechnique() const noexcept -> const char *
    {
        return failedTechnique_;
    }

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
    auto beginPass(const char *technique) noexcept -> bool;

    const MPLSEffect &effect_;
    const char *failedTechnique_ = nullptr;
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
