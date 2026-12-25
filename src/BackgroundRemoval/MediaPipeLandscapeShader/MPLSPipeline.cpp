// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSPipeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <new>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>

#include <graphics/vec4.h>

#include <plugin-support.h>

namespace BackgroundRemoval
{

namespace
{

auto toInt(std::uint32_t value) noexcept -> int
{
    return static_cast<int>(value);
}

/// F, the output frame rate of the canvas, reduced; none while libobs has no video (SP-00023).
auto canvasFrameRate() noexcept -> std::optional<InferenceGate::FrameRate>
{
    obs_video_info info{};
    if (!obs_get_video_info(&info) || info.fps_num == 0 || info.fps_den == 0)
    {
        return std::nullopt;
    }
    const std::uint32_t divisor = std::gcd(info.fps_num, info.fps_den);
    return InferenceGate::FrameRate{.numerator = info.fps_num / divisor, .denominator = info.fps_den / divisor};
}

auto sameFrameRate(InferenceGate::FrameRate a, InferenceGate::FrameRate b) noexcept -> bool
{
    return a.numerator == b.numerator && a.denominator == b.denominator;
}

/// The ticks of the canvas that the seconds of video_tick span: 1, unless libobs skipped frames.
auto ticksIn(float seconds, InferenceGate::FrameRate rate) noexcept -> long long
{
    return std::llround(static_cast<double>(seconds) * static_cast<double>(rate.numerator) /
                        static_cast<double>(rate.denominator));
}

/// Saves the render state that the pipeline changes and restores it on destruction. Framebuffer
/// sRGB is turned off meanwhile, so that the passes store values as they compute them, whatever the
/// caller left enabled.
class RenderStateGuard final
{
  public:
    RenderStateGuard() noexcept
        : renderTarget_(gs_get_render_target()), zstencil_(gs_get_zstencil_target()), colorSpace_(gs_get_color_space()),
          framebufferSrgb_(gs_framebuffer_srgb_enabled())
    {
        gs_blend_state_push();
        gs_matrix_push();
        gs_projection_push();
        gs_viewport_push();
        gs_enable_framebuffer_srgb(false);
    }

    ~RenderStateGuard() noexcept
    {
        gs_enable_framebuffer_srgb(framebufferSrgb_);
        gs_viewport_pop();
        gs_projection_pop();
        gs_matrix_pop();
        gs_blend_state_pop();
        gs_set_render_target_with_color_space(renderTarget_, zstencil_, colorSpace_);
    }

    RenderStateGuard(const RenderStateGuard &) = delete;
    auto operator=(const RenderStateGuard &) -> RenderStateGuard & = delete;
    RenderStateGuard(RenderStateGuard &&) = delete;
    auto operator=(RenderStateGuard &&) -> RenderStateGuard & = delete;

  private:
    gs_texture_t *const renderTarget_;
    gs_zstencil_t *const zstencil_;
    const gs_color_space colorSpace_;
    const bool framebufferSrgb_;
};

} // namespace

MPLSPipeline::MPLSPipeline(obs_data_t *settings, const BackgroundImage &backgroundImage, obs_source_t *source,
                           std::uint32_t sourceWidth, std::uint32_t sourceHeight)
    : settings_(settings), backgroundImage_(backgroundImage), source_(source), network_(ops_), compositor_(ops_),
      sourceWidth_(sourceWidth), sourceHeight_(sourceHeight)
{
    if (!settings_ || !source_ || sourceWidth_ == 0 || sourceHeight_ == 0)
    {
        throw std::invalid_argument("MPLSPipeline requires settings, a source and a frame size");
    }

    // D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, the upper bound across D3D11 feature levels.
    constexpr std::uint32_t kD3d11MaxTextureDimension = 16384;
    if (gs_get_device_type() == GS_DEVICE_DIRECT3D_11 &&
        (sourceWidth_ > kD3d11MaxTextureDimension || sourceHeight_ > kD3d11MaxTextureDimension))
    {
        throw std::invalid_argument("The source dimensions exceed the Direct3D 11 texture limit");
    }

    sourceTexture_.reset(gs_texture_create(sourceWidth_, sourceHeight_, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    inputStage_.reset(gs_stagesurface_create(kModelWidth, kModelHeight, GS_BGRA));
    if (!sourceTexture_ || !inputStage_)
    {
        throw std::runtime_error("Failed to create the MediaPipeLandscape textures");
    }

    static_cast<void>(update());
}

MPLSPipeline::~MPLSPipeline() noexcept = default;

auto MPLSPipeline::update() noexcept -> bool
{
    // Without refinement the probability is drawn as it is, compared with 0.5.
    const bool refineMask = obs_data_get_bool(settings_, kRefineMaskEnabledKey);
    compositor_.setMaskRefinement(!refineMask ? MPLSCompositor::MaskRefinement::kNone
                                  : obs_data_get_int(settings_, kMaskRefinementMethodKey) == kMaskRefinementGuidedFilter
                                      ? MPLSCompositor::MaskRefinement::kGuidedFilter
                                      : MPLSCompositor::MaskRefinement::kAverage);
    compositor_.setMaskThreshold(refineMask ? static_cast<float>(obs_data_get_double(settings_, kMaskThresholdKey))
                                            : MPLSCompositor::kForegroundThreshold);
    replaceBackground_ = obs_data_get_bool(settings_, kReplaceBgKey);
    compositor_.setBlurEnabled(obs_data_get_bool(settings_, kBlurBgKey));
    compositor_.setBlurStrength(static_cast<float>(obs_data_get_double(settings_, kBlurBgFactorKey)));
    // An int setting, a percentage (SP-00011).
    const long long percent = obs_data_get_int(settings_, kBlurBgFocusRatioKey);
    const auto ratio = static_cast<double>(std::clamp(percent, -100LL, 100LL));
    compositor_.setBlurFocusPoint(static_cast<float>(focusPointFromRatio(ratio)));
    // A new tolerance ends the stream at the next tick (SP-00023).
    tolerance_ = toleranceFromBudget(obs_data_get_double(settings_, kLoadBudgetKey));
    return true;
}

// MARK: - Rendering

void MPLSPipeline::videoTick(float seconds) noexcept
{
    frameRequested_ = true;
    const bool staged = std::exchange(staged_, false);
    if (!gate_)
    {
        return;
    }

    // The stream ends, and the staged frame goes to no gate, when this tick follows no processed
    // frame or skipped ones, or when F or T changed (SP-00023 requirement 6).
    const std::optional<InferenceGate::FrameRate> rate = canvasFrameRate();
    if (!staged || !rate || !sameFrameRate(*rate, streamFrameRate_) || ticksIn(seconds, *rate) != 1 ||
        tolerance_ != gate_->parameters().tolerance)
    {
        endStream();
        return;
    }
    observeStagedFrame();
}

void MPLSPipeline::observeStagedFrame() noexcept
{
    bool observed = false;
    obs_enter_graphics();
    std::uint8_t *data = nullptr;
    std::uint32_t linesize = 0;
    // Waits for the copy if the GPU has not finished it.
    if (gs_stagesurface_map(inputStage_.get(), &data, &linesize))
    {
        try
        {
            networkRequested_ = gate_->observe(data, linesize, ranNetwork_);
            observed = true;
        }
        catch (const std::bad_alloc &)
        {
        }
        catch (const std::exception &exception)
        {
            obs_log(LOG_ERROR, "MPLSPipeline failed to observe a frame: %s", exception.what());
        }
        catch (...)
        {
            obs_log(LOG_ERROR, "MPLSPipeline failed to observe a frame: Unknown error");
        }
        gs_stagesurface_unmap(inputStage_.get());
    }
    obs_leave_graphics();

    // A gate that did not record the frame no longer follows the stream.
    if (!observed)
    {
        endStream();
    }
}

void MPLSPipeline::endStream() noexcept
{
    gate_.reset();
    networkRequested_ = true;
}

void MPLSPipeline::videoRender() noexcept
{
    // The filter context recreates the pipeline when the target's size changes; until then, and
    // after a failure, draw nothing rather than the unfiltered background.
    obs_source_t *const target = obs_filter_get_target(source_);
    if (failed_ || !target || obs_source_get_base_width(target) != sourceWidth_ ||
        obs_source_get_base_height(target) != sourceHeight_)
    {
        return;
    }
    const std::uint32_t width = sourceWidth_;
    const std::uint32_t height = sourceHeight_;

    // OBS renders a source once for every view that shows it, so a frame is drawn several times;
    // process it on the first, and draw the same composite again on the others.
    if (!frameRequested_)
    {
        compositor_.draw(MPLSOpsEffect::wrap(sourceTexture_.get()));
        return;
    }

    try
    {
        RenderStateGuard guard;
        vec4 zero;
        vec4_zero(&zero);

        gs_matrix_identity();

        // Render the filter target the same way as obs_source_process_filter_begin().
        gs_set_render_target_with_color_space(sourceTexture_.get(), nullptr, GS_CS_SRGB);
        gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
        gs_set_viewport(0, 0, toInt(width), toInt(height));
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0F, 0);
        gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        obs_source_t *const parent = obs_filter_get_parent(source_);
        const std::uint32_t parentFlags = parent ? obs_source_get_output_flags(parent) : 0;
        if (target == parent && (parentFlags & (OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_ASYNC)) == 0)
        {
            obs_source_default_render(target);
        }
        else
        {
            obs_source_video_render(target);
        }

        gs_enable_blending(false);
        ops_.drawInput(sourceTexture_.get());

        // The first frame of a stream runs the network, and so does every frame the gate requests;
        // the others keep the probability of the last frame that ran it, in the same stream
        // (SP-00023).
        const bool startsStream = !gate_;
        const bool runNetwork = startsStream || networkRequested_;
        if (runNetwork)
        {
            network_.infer();
            ++inferences_;
        }
        // Until the background image is loaded, and when it cannot be, the background is removed (SP-00001).
        background_ = MPLSOpsEffect::wrap(replaceBackground_ ? backgroundImage_.texture() : nullptr);
        compositor_.setBackground(background_.texture ? &background_ : nullptr);
        compositor_.prepare(MPLSOpsEffect::wrap(sourceTexture_.get()), MPLSOpsEffect::wrap(ops_.probability()));
        gs_stage_texture(inputStage_.get(), ops_.inputTexture());
        ++processedFrames_;

        // The gate of a new stream is created once its first frame has run the network. While
        // libobs has no video there is no F, and every frame starts a stream.
        if (startsStream)
        {
            if (const std::optional<InferenceGate::FrameRate> rate = canvasFrameRate())
            {
                streamFrameRate_ = *rate;
                gate_.emplace(InferenceGate::Parameters{
                    .tolerance = tolerance_,
                    .windowFrames = std::max<std::uint64_t>(InferenceGate::windowFrames(kWindowMilliseconds, *rate), 1),
                });
            }
        }
        ranNetwork_ = runNetwork;
        staged_ = gate_.has_value();
        frameRequested_ = false;
    }
    catch (const std::bad_alloc &)
    {
        return;
    }
    catch (const MPLSEffectError &error)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s: %s", error.what(), error.name());
        failed_ = true;
        return;
    }
    catch (const MPLSLayerError &error)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s: %s", error.what(), error.layerName());
        failed_ = true;
        return;
    }
    catch (const std::exception &exception)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s", exception.what());
        failed_ = true;
        return;
    }

    compositor_.draw(MPLSOpsEffect::wrap(sourceTexture_.get()));
}

} // namespace BackgroundRemoval
