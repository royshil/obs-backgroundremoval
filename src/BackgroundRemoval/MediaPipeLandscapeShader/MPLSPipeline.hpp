// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include <obs.h>

#include <BackgroundRemoval/BackgroundImage/BackgroundImage.hpp>
#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositor.hpp>

#include "InferenceGate.hpp"
#include "InferenceStream.hpp"
#include "MPLSNetwork.hpp"
#include "MPLSOpsEffect.hpp"

namespace BackgroundRemoval
{

/// Baseline background removal with MediaPipe Selfie Segmenter (landscape, 256x144).
///
/// The network (MPLSNetwork) is evaluated entirely by hand-written OBS pixel shaders (MPLSOpsEffect),
/// so it runs wherever OBS itself renders, with no inference runtime. The inference gate
/// (InferenceGate, SP-00023) decides from each frame whether the network runs on the next one, in the
/// streams that InferenceStream starts and ends; the pipeline
/// reads back the model input one tick late, and a frame on which the network does not run keeps the
/// probability of the last one on which it ran. The source frame is then drawn by MPLSCompositor with
/// the background removed or replaced with the background image, and blurred. The pipeline is the part that is a filter
/// of OBS: it reads the settings and renders the filter's target.
///
/// Construct, render and destroy instances only inside the OBS graphics context.
class MPLSPipeline final : public IRenderingPipeline
{
  public:
    struct FrameOperations
    {
        void (*prepare)(MPLSCompositor &, const MPLSCompositorOps::Image &, const MPLSCompositorOps::Image &) =
            [](MPLSCompositor &compositor, const auto &frame, const auto &probability) {
                compositor.prepare(frame, probability);
            };
        bool (*observe)(InferenceGate &, const std::uint8_t *, std::size_t,
                        bool) = [](InferenceGate &gate, const std::uint8_t *data, std::size_t stride, bool ranNetwork) {
            return gate.observe(data, stride, ranNetwork);
        };
    };

    /// Processes and draws frames of sourceWidth x sourceHeight, the size of the filter's target,
    /// with the settings in settings and the background image, both of which it borrows
    /// (IRenderingPipeline). Evaluates the network and draws with the effect shared by all pipelines
    /// (makeMPLSEffect()).
    /// @throws std::runtime_error when an effect cannot be created or a texture cannot be created.
    /// @throws MPLSEffectError when the effect lacks a technique or a parameter, and MPLSLayerError when the weight
    /// textures of a layer cannot be created.
    MPLSPipeline(obs_data_t *settings, const BackgroundImage &backgroundImage, obs_source_t *source,
                 std::uint32_t sourceWidth, std::uint32_t sourceHeight);
    /// Supplies alternate frame operations for exercising failures at the real rendering and observation boundaries.
    MPLSPipeline(obs_data_t *settings, const BackgroundImage &backgroundImage, obs_source_t *source,
                 std::uint32_t sourceWidth, std::uint32_t sourceHeight, FrameOperations frameOperations);
    ~MPLSPipeline() noexcept override;

    MPLSPipeline(const MPLSPipeline &) = delete;
    auto operator=(const MPLSPipeline &) -> MPLSPipeline & = delete;
    MPLSPipeline(MPLSPipeline &&) = delete;
    auto operator=(MPLSPipeline &&) -> MPLSPipeline & = delete;

    /// Reads the settings of the mask, the background and the blur, and places the focus ratio at
    /// focusPointFromRatio(), and the tolerance of the gate at toleranceFromBudget(). A new tolerance takes effect with
    /// the next stream of the gate. Always follows the new settings.
    [[nodiscard]] auto update() noexcept -> bool override;

    /// The default of v2_LoadBudget (SP-00011).
    static constexpr double kDefaultLoadBudget = 0.5;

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

    /// Requests that the next videoRender() processes the frame anew. Passes the frame that the last
    /// videoRender() processed to the gate, inside the graphics context, and keeps its request for the
    /// next frame. Ends the stream of the gate instead when no frame was processed since the last tick,
    /// when ticks were skipped, or when the frame rate of the canvas or the tolerance changed.
    void videoTick(float seconds) noexcept override;

    /// Renders the filtered source frame to the current render target at the target's size. The first
    /// call after videoTick() renders the target, infers its mask or keeps the last one as the gate
    /// requested, prepares the composite, and copies the model input for the gate; later calls in the
    /// same frame draw that composite again. The first frame of a stream always infers its mask. Draws
    /// nothing after a GPU failure, or while the target's size differs from the one the pipeline was
    /// created for.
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

    /// The number of frames processed so far: renders of the target whose composite was prepared, at
    /// most one per frame, whether the network ran on them or the gate kept the mask. For tests and
    /// diagnostics: a test that checks failed() first checks that a frame was processed at all.
    auto processedFrames() const noexcept -> std::uint64_t
    {
        return processedFrames_;
    }

    /// The number of processed frames on which the network ran. For tests and diagnostics.
    auto inferences() const noexcept -> std::uint64_t
    {
        return inferences_;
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

    struct StageSurfaceDeleter
    {
        void operator()(gs_stagesurf_t *surface) const noexcept
        {
            gs_stagesurface_destroy(surface);
        }
    };

    /// Passes the frame in inputStage_ to the gate inside the graphics context. Returns whether the gate requests
    /// the network for the next frame, or nothing if the staging surface cannot be mapped or the gate cannot record
    /// the frame.
    auto observeStagedFrame(InferenceGate &gate, bool ranNetwork) noexcept -> std::optional<bool>;
    void drawPreparedFrame() noexcept;

    obs_data_t *const settings_;
    const BackgroundImage &backgroundImage_;
    obs_source_t *const source_;
    const FrameOperations frameOperations_;
    MPLSOpsEffect ops_;
    MPLSNetwork network_;
    MPLSCompositor compositor_;
    const std::uint32_t sourceWidth_;
    const std::uint32_t sourceHeight_;
    /// The filter's target, rendered at its own size.
    std::unique_ptr<gs_texture_t, TextureDeleter> sourceTexture_;
    /// The model input of the last processed frame, for the gate.
    std::unique_ptr<gs_stagesurf_t, StageSurfaceDeleter> inputStage_;
    /// Decides which videoRender() processes the frame and whether the network runs on it.
    InferenceStream stream_;
    /// Whether the background is replaced with backgroundImage_, as of the last update().
    bool replaceBackground_ = false;
    /// The texture of backgroundImage_ as the compositor's background, as of the last processed frame.
    MPLSOpsEffect::EffectImage background_;
    /// T from the load budget, as of the last update().
    double tolerance_ = toleranceFromBudget(kDefaultLoadBudget);
    std::uint64_t processedFrames_ = 0;
    std::uint64_t inferences_ = 0;
    bool failed_ = false;
    bool settingsChangedAfterPreparation_ = false;
};

} // namespace BackgroundRemoval
