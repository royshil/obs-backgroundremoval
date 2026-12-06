// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSPipeline.hpp"

#include <algorithm>
#include <cstdint>
#include <new>
#include <stdexcept>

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

MPLSPipeline::MPLSPipeline(obs_data_t *settings, obs_source_t *source, std::uint32_t sourceWidth,
                           std::uint32_t sourceHeight)
    : settings_(settings), source_(source), network_(ops_), compositor_(compositorOps_), sourceWidth_(sourceWidth),
      sourceHeight_(sourceHeight)
{
    if (!settings_ || !source_ || sourceWidth_ == 0 || sourceHeight_ == 0)
    {
        throw std::invalid_argument("MPLSPipeline requires settings, a source and a frame size");
    }

    sourceTexture_.reset(gs_texture_create(sourceWidth_, sourceHeight_, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    if (!sourceTexture_)
    {
        throw std::runtime_error("Failed to create the MediaPipeLandscape textures");
    }

    static_cast<void>(update());
}

MPLSPipeline::~MPLSPipeline() noexcept = default;

auto MPLSPipeline::update() noexcept -> bool
{
    compositor_.setBlurEnabled(obs_data_get_bool(settings_, kBlurBgKey));
    compositor_.setBlurStrength(static_cast<float>(obs_data_get_double(settings_, kBlurBgFactorKey)));
    // An int setting, a percentage (SP-00011).
    const long long percent = obs_data_get_int(settings_, kBlurBgFocusRatioKey);
    const auto ratio = static_cast<double>(std::clamp(percent, -100LL, 100LL));
    compositor_.setBlurFocusPoint(static_cast<float>(focusPointFromRatio(ratio)));
    return true;
}

// MARK: - Rendering

void MPLSPipeline::videoTick() noexcept
{
    frameRequested_ = true;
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
        compositor_.draw(MaskCompositorOpsEffect::wrap(sourceTexture_.get()));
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

        network_.infer();
        ++inferredFrames_;
        compositor_.prepare(MaskCompositorOpsEffect::wrap(sourceTexture_.get()),
                            MaskCompositorOpsEffect::wrap(ops_.probability()));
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

    compositor_.draw(MaskCompositorOpsEffect::wrap(sourceTexture_.get()));
}

} // namespace BackgroundRemoval
