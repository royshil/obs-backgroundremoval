// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// A MediaPipe pipeline running in libobs outside any filter, so that a test decides when a frame
// starts: SP-01024, SP-01025 and SP-01030.

#pragma once

#include <doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>

#include "ObsHarness.hpp"

namespace ObsHarness
{

/// A MediaPipe pipeline created and destroyed in the graphics context. The supplied filter is
/// only a handle to the target source; the pipeline renders its target directly.
class PipelineHarness final
{
  public:
    explicit PipelineHarness(const Scene &scene, std::size_t handleIndex = 0)
        : PipelineHarness(scene.filter(handleIndex), scene.width(), scene.height(), obs_data_create())
    {
    }

    PipelineHarness(obs_source_t *handle, std::uint32_t width, std::uint32_t height, OBSDataAutoRelease settings,
                    const std::string &backgroundPath = {},
                    BackgroundRemoval::MPLSPipeline::FrameOperations frameOperations = {})
        : settings_(std::move(settings)), width_(width), height_(height)
    {
        REQUIRE(settings_ != nullptr);
        backgroundImage_.setPath(backgroundPath);
        backgroundImage_.tick(0.0F);
        REQUIRE((backgroundPath.empty() || backgroundImage_.texture() != nullptr));
        // The default the filter gives v2_LoadBudget, so that the gate runs as users get it.
        obs_data_set_default_double(settings_, BackgroundRemoval::kLoadBudgetKey,
                                    BackgroundRemoval::MPLSPipeline::kDefaultLoadBudget);
        const GraphicsScope graphics;
        pipeline_ = std::make_unique<BackgroundRemoval::MPLSPipeline>(settings_, backgroundImage_, handle, width_,
                                                                      height_, frameOperations);
    }

    ~PipelineHarness()
    {
        obs_enter_graphics();
        pipeline_.reset();
        obs_leave_graphics();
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
        Image image = renderWith([](auto draw) { draw(); });
        REQUIRE_FALSE(failed());
        return image;
    }

    /// Lets a test control the graphics state around a draw to the cleared target.
    template <typename AroundDraw> auto renderWith(AroundDraw &&aroundDraw) -> Image
    {
        Image image{width_, height_, std::vector<std::uint8_t>(static_cast<std::size_t>(width_) * height_ * 4)};
        obs_enter_graphics();
        gs_texrender_t *texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        bool readBack = false;
        if (texrender && gs_texrender_begin(texrender, width_, height_))
        {
            vec4 clearColor;
            vec4_zero(&clearColor);
            gs_clear(GS_CLEAR_COLOR, &clearColor, 0.0F, 0);
            gs_ortho(0.0F, static_cast<float>(width_), 0.0F, static_cast<float>(height_), -100.0F, 100.0F);
            gs_blend_state_push();
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            std::forward<AroundDraw>(aroundDraw)([this] { pipeline_->videoRender(); });
            gs_blend_state_pop();
            gs_texrender_end(texrender);

            gs_stagesurf_t *stage = gs_stagesurface_create(width_, height_, GS_RGBA);
            if (stage)
            {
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
                    readBack = true;
                }
                gs_stagesurface_destroy(stage);
            }
        }
        gs_texrender_destroy(texrender);
        obs_leave_graphics();
        REQUIRE(readBack);
        return image;
    }

    [[nodiscard]] auto failed() const noexcept -> bool
    {
        return pipeline_->failed();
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
    /// The settings and background image outlive the pipeline that borrows them.
    const OBSDataAutoRelease settings_;
    BackgroundRemoval::BackgroundImage backgroundImage_;
    const std::uint32_t width_;
    const std::uint32_t height_;
    std::unique_ptr<BackgroundRemoval::MPLSPipeline> pipeline_;
};

} // namespace ObsHarness
