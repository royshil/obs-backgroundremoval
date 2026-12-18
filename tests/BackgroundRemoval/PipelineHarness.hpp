// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// A MediaPipe pipeline running in libobs outside any filter, so that a test decides when a frame
// starts: SP-01024 and SP-01025.

#pragma once

#include <doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>

#include "ObsHarness.hpp"

namespace ObsHarness
{

/// A MediaPipe pipeline for the image source of the scene, created and destroyed in the graphics
/// context. The pipeline renders the target of the filter at handleIndex; that filter serves only as
/// the handle and is not rendered, while the filters below it are.
class PipelineHarness final
{
  public:
    explicit PipelineHarness(const Scene &scene, std::size_t handleIndex = 0)
        : width_(scene.width()), height_(scene.height())
    {
        // The default the filter gives v2_LoadBudget, so that the gate runs as users get it.
        obs_data_set_default_double(settings_, BackgroundRemoval::kLoadBudgetKey,
                                    BackgroundRemoval::MPLSPipeline::kDefaultLoadBudget);
        obs_enter_graphics();
        pipeline_ = std::make_unique<BackgroundRemoval::MPLSPipeline>(settings_, noBackgroundImage_,
                                                                      scene.filter(handleIndex), width_, height_);
        obs_leave_graphics();
    }

    ~PipelineHarness()
    {
        obs_enter_graphics();
        pipeline_.reset();
        obs_leave_graphics();
        obs_data_release(settings_);
    }

    PipelineHarness(const PipelineHarness &) = delete;
    auto operator=(const PipelineHarness &) -> PipelineHarness & = delete;

    /// Starts a frame, as video_tick does, after `ticks` periods of the canvas.
    void startFrame(int ticks = 1)
    {
        obs_video_info info{};
        REQUIRE(obs_get_video_info(&info));
        pipeline_->videoTick(static_cast<float>(ticks * static_cast<double>(info.fps_den) / info.fps_num));
    }

    /// Sets a setting and reads the settings again, as update does.
    void setDouble(const char *key, double value)
    {
        obs_data_set_double(settings_, key, value);
        REQUIRE(pipeline_->update());
    }

    /// Renders to a cleared target of the pipeline's size and reads it back.
    auto render() -> Image
    {
        Image image{width_, height_, std::vector<std::uint8_t>(static_cast<std::size_t>(width_) * height_ * 4)};
        obs_enter_graphics();
        gs_texrender_t *texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        if (gs_texrender_begin(texrender, width_, height_))
        {
            vec4 clearColor;
            vec4_zero(&clearColor);
            gs_clear(GS_CLEAR_COLOR, &clearColor, 0.0F, 0);
            gs_ortho(0.0F, static_cast<float>(width_), 0.0F, static_cast<float>(height_), -100.0F, 100.0F);
            gs_blend_state_push();
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            pipeline_->videoRender();
            gs_blend_state_pop();
            gs_texrender_end(texrender);

            gs_stagesurf_t *stage = gs_stagesurface_create(width_, height_, GS_RGBA);
            gs_stage_texture(stage, gs_texrender_get_texture(texrender));
            std::uint8_t *data = nullptr;
            std::uint32_t linesize = 0;
            if (gs_stagesurface_map(stage, &data, &linesize))
            {
                for (std::uint32_t y = 0; y < height_; ++y)
                {
                    std::copy_n(data + static_cast<std::size_t>(y) * linesize, width_ * 4,
                                image.rgba.begin() + static_cast<std::ptrdiff_t>(y) * width_ * 4);
                }
                gs_stagesurface_unmap(stage);
            }
            gs_stagesurface_destroy(stage);
        }
        gs_texrender_destroy(texrender);
        obs_leave_graphics();
        return image;
    }

    [[nodiscard]] auto processedFrames() const -> std::uint64_t
    {
        return pipeline_->processedFrames();
    }

    [[nodiscard]] auto inferences() const -> std::uint64_t
    {
        return pipeline_->inferences();
    }

  private:
    /// Settings with no blur and the default load budget. The pipeline borrows them, so they
    /// outlive it.
    obs_data_t *const settings_ = obs_data_create();
    /// No background image, which the pipeline borrows.
    const BackgroundRemoval::BackgroundImage noBackgroundImage_;
    const std::uint32_t width_;
    const std::uint32_t height_;
    std::unique_ptr<BackgroundRemoval::MPLSPipeline> pipeline_;
};

} // namespace ObsHarness
