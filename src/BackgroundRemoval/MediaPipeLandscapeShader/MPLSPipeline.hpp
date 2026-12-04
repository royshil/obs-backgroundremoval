// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <vector>

#include <obs.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MaskCompositor/MaskCompositor.hpp>

#include "MPLSEffect.hpp"
#include "MPLSOps.hpp"

namespace BackgroundRemoval
{

/// The weight or bias texture of a layer of the network cannot be created, or the pipeline wires a layer to tensors
/// other than those it is defined for, or to a ReduceMean of a shape that MPLS_MEANS does not list, which only a
/// broken build causes. The message is fixed and the name of the
/// layer, of static storage, is kept apart (SP-00021). Weights that do not fit their layer, and layers whose shapes do
/// not fit their operators, do not compile (MPLSLayers.hpp).
class MPLSLayerError final : public std::exception
{
  public:
    enum class Reason
    {
        kWeightTexturesNotCreated,
        kWiredToOtherInputs,
        kNoMeanPassOfShape,
    };

    MPLSLayerError(const Reason reason, const char *const layerName) noexcept : reason_{reason}, layerName_{layerName}
    {
    }

    [[nodiscard]] auto what() const noexcept -> const char * override
    {
        switch (reason_)
        {
        case Reason::kWeightTexturesNotCreated:
            return "Failed to create the weight textures of a MediaPipeLandscape layer";
        case Reason::kWiredToOtherInputs:
            return "A MediaPipeLandscape layer is wired to inputs other than those it is defined for";
        case Reason::kNoMeanPassOfShape:
            return "A MediaPipeLandscape layer reads a ReduceMean of a shape that has no pass";
        }
        return "MediaPipeLandscape layer error";
    }

    [[nodiscard]] auto reason() const noexcept -> Reason
    {
        return reason_;
    }

    [[nodiscard]] auto layerName() const noexcept -> const char *
    {
        return layerName_;
    }

  private:
    Reason reason_;
    const char *layerName_;
};

/// Baseline background removal with MediaPipe Selfie Segmenter (landscape, 256x144).
///
/// The network is evaluated entirely by hand-written OBS pixel shaders, so it runs wherever
/// OBS itself renders, with no inference runtime and no CPU readback. The source frame is then
/// drawn by MaskCompositor with the background removed or blurred.
///
/// Construct, render and destroy instances only inside the OBS graphics context.
class MPLSPipeline final : public IRenderingPipeline
{
  public:
    /// Processes and draws frames of sourceWidth x sourceHeight, the size of the filter's target,
    /// with the blur settings in settings, which it borrows (IRenderingPipeline). Evaluates the
    /// network and draws with effects shared by all pipelines (makeMPLSEffect() and
    /// makeMaskCompositorEffect()).
    /// @throws std::runtime_error when an effect cannot be created or a texture cannot be created.
    /// @throws MPLSEffectError or MaskCompositorEffectError when an effect lacks a technique or a
    /// parameter, and MPLSLayerError when the weight textures of a layer cannot be created.
    MPLSPipeline(obs_data_t *settings, obs_source_t *source, std::uint32_t sourceWidth, std::uint32_t sourceHeight);
    ~MPLSPipeline() noexcept override;

    MPLSPipeline(const MPLSPipeline &) = delete;
    auto operator=(const MPLSPipeline &) -> MPLSPipeline & = delete;
    MPLSPipeline(MPLSPipeline &&) = delete;
    auto operator=(MPLSPipeline &&) -> MPLSPipeline & = delete;

    /// Reads the blur settings, and places the focus ratio at focusPointFromRatio(). Always
    /// follows the new settings.
    [[nodiscard]] auto update() noexcept -> bool override;

    /// The focus point at focus ratio 0%, where the two blur modes balance for the distribution of
    /// this model's output.
    static constexpr double kBalanceFocusPoint = 0.5;

    /// The focus point of a focus ratio in [-100, 100]. The refined mask puts the person at
    /// background share 0 and the background at 1, so -100% is focus point 0, 0% is
    /// kBalanceFocusPoint and 100% is 1, linear on each side.
    static constexpr auto focusPointFromRatio(double ratio) noexcept -> double
    {
        return ratio < 0.0 ? kBalanceFocusPoint * (1.0 + ratio / 100.0)
                           : kBalanceFocusPoint + (1.0 - kBalanceFocusPoint) * ratio / 100.0;
    }

    /// Renders the filtered source frame to the current render target at the target's size. Draws
    /// nothing after a GPU failure, or while the target's size differs from the one the pipeline
    /// was created for.
    void videoRender() noexcept override;

    /// The foreground probability of the latest videoRender(), kModelWidth x kModelHeight in R8.
    /// For tests and diagnostics.
    auto probability() const noexcept -> gs_texture_t *
    {
        return probability_.get();
    }

    /// Whether a videoRender() failed, after which the pipeline draws nothing. For tests and
    /// diagnostics; the failure itself is logged.
    auto failed() const noexcept -> bool
    {
        return failed_;
    }

    /// The number of videoRender() calls that evaluated the network to the end. For tests and
    /// diagnostics: a test that checks failed() first checks that a frame was inferred at all.
    auto inferredFrames() const noexcept -> std::uint64_t
    {
        return inferredFrames_;
    }

    static constexpr std::uint32_t kModelWidth = 256;
    static constexpr std::uint32_t kModelHeight = 144;

  private:
    using Tensor = MPLSOps::Tensor;
    using Layer = MPLSOps::Layer;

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
        gs_texture_t *image = nullptr;
    };

    void infer();

    auto allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const Tensor &;
    /// A ReduceMean pass over A of width x height x slices, or over A + B: the names of the
    /// techniques of its column sums and of its row means, of static storage and checked once.
    struct MeanPass
    {
        const char *columnSum;
        const char *rowMean;
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t slices;
        bool addsB;
    };

    /// The ReduceMean pass over A, or over A + B, for the layer that reads it.
    /// @throws MPLSLayerError when the network has none of that shape.
    auto meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &;
    void draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
              const PassTextures &textures) noexcept;
    void drawPass(const char *technique, const Tensor &output, const PassTextures &textures) noexcept;

    // Draws an operator, and returns its output, a tensor of the pipeline valid until the next frame.
    auto run(const MPLSOps::DenseOp &op) -> const Tensor &;
    auto run(const MPLSOps::DepthwiseOp &op) -> const Tensor &;
    auto run(const MPLSOps::MeanOp &op) -> const Tensor &;
    auto run(const MPLSOps::SqueezeExcitationOp &op) -> const Tensor &;
    auto run(const MPLSOps::DecoderBlockOp &op) -> const Tensor &;
    void run(const MPLSOps::DeconvOp &op);

    obs_data_t *const settings_;
    obs_source_t *const source_;
    const MPLSEffect &effect_;
    MaskCompositor compositor_;
    /// The weight and bias textures of the layers, and the layers indexed as MPLSLayers::kLayers
    /// (MPLSPipeline.cpp), created once.
    std::vector<std::unique_ptr<gs_texture_t, MPLSOps::TextureDeleter>> layerTextures_;
    std::vector<Layer> layers_;
    std::vector<MeanPass> meanPasses_;
    const std::uint32_t sourceWidth_;
    const std::uint32_t sourceHeight_;
    /// The filter's target, rendered at its own size.
    std::unique_ptr<gs_texture_t, MPLSOps::TextureDeleter> sourceTexture_;
    Tensor modelInput_;
    std::unique_ptr<gs_texture_t, MPLSOps::TextureDeleter> probability_;
    /// Intermediate tensors in program order. The program is fixed, so the same sequence of
    /// allocations repeats every frame; the textures are created on the first frame.
    std::deque<Tensor> tensors_;
    std::size_t nextTensor_ = 0;
    std::uint64_t inferredFrames_ = 0;
    bool failed_ = false;
};

} // namespace BackgroundRemoval
