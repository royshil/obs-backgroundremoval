// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>

#include <obs.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MaskCompositor/MaskCompositor.hpp>
#include <BackgroundRemoval/MaskCompositor/MaskCompositorOpsEffect.hpp>

#include "MPLSNetwork.hpp"
#include "MPLSOpsEffect.hpp"

namespace BackgroundRemoval
{

/// Baseline background removal with MediaPipe Selfie Segmenter (landscape, 256x144).
///
/// The network (MPLSNetwork) is evaluated entirely by hand-written OBS pixel shaders (MPLSOpsEffect),
/// so it runs wherever OBS itself renders, with no inference runtime and no CPU readback. The source
/// frame is then drawn by MaskCompositor with the background removed or blurred. The pipeline is
/// the part that is a filter of OBS: it reads the settings and renders the filter's target.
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

    /// Requests that the next videoRender() processes the frame anew.
    void videoTick() noexcept override;

    /// Renders the filtered source frame to the current render target at the target's size. The first
    /// call after videoTick() renders the target, infers its mask and prepares the composite; later
    /// calls in the same frame draw that composite again. Draws nothing after a GPU failure, or while
    /// the target's size differs from the one the pipeline was created for.
    void videoRender() noexcept override;

    /// The foreground probability of the latest videoRender(), kModelWidth x kModelHeight in R8.
    /// For tests and diagnostics.
    auto probability() const noexcept -> gs_texture_t *
    {
        return ops_.probability();
    }

    /// Whether a videoRender() failed, after which the pipeline draws nothing. For tests and
    /// diagnostics; the failure itself is logged.
    auto failed() const noexcept -> bool
    {
        return failed_;
    }

    /// The number of frames processed so far: renders of the target whose network was evaluated to
    /// the end, at most one per frame. For tests and diagnostics: a test that checks failed() first
    /// checks that a frame was inferred at all.
    auto inferredFrames() const noexcept -> std::uint64_t
    {
        return inferredFrames_;
    }

    static constexpr std::uint32_t kModelWidth = MPLSOps::kModelWidth;
    static constexpr std::uint32_t kModelHeight = MPLSOps::kModelHeight;

  private:
    struct TextureDeleter
    {
        void operator()(gs_texture_t *texture) const noexcept
        {
            gs_texture_destroy(texture);
        }
    };

    obs_data_t *const settings_;
    obs_source_t *const source_;
    MPLSOpsEffect ops_;
    MPLSNetwork network_;
    MaskCompositorOpsEffect compositorOps_;
    MaskCompositor compositor_;
    const std::uint32_t sourceWidth_;
    const std::uint32_t sourceHeight_;
    /// The filter's target, rendered at its own size.
    std::unique_ptr<gs_texture_t, TextureDeleter> sourceTexture_;
    std::uint64_t inferredFrames_ = 0;
    bool failed_ = false;
    /// Set by videoTick() and on creation, cleared once videoRender() has processed the frame.
    bool frameRequested_ = true;
};

} // namespace BackgroundRemoval
