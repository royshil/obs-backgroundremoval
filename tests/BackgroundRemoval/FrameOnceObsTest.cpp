// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01024: Once per video frame, with the shader pipeline running in libobs outside any filter, so
// that the test decides when a frame starts.

#include <doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");

/// A MediaPipe pipeline for the image source of the scene, created and destroyed in the graphics
/// context. The pipeline renders the target of the filter it is given; a Color Correction filter
/// with default settings serves only as that handle and is not rendered.
class Pipeline final
{
  public:
    explicit Pipeline(const Scene &scene) : width_(scene.width()), height_(scene.height())
    {
        obs_enter_graphics();
        pipeline_ = std::make_unique<BackgroundRemoval::MPLSPipeline>(settings_, scene.filter(0), width_, height_);
        obs_leave_graphics();
    }

    ~Pipeline()
    {
        obs_enter_graphics();
        pipeline_.reset();
        obs_leave_graphics();
        obs_data_release(settings_);
    }

    Pipeline(const Pipeline &) = delete;
    auto operator=(const Pipeline &) -> Pipeline & = delete;

    /// Starts a frame, as video_tick does.
    void startFrame()
    {
        pipeline_->videoTick();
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

    [[nodiscard]] auto inferredFrames() const -> std::uint64_t
    {
        return pipeline_->inferredFrames();
    }

  private:
    /// Empty settings turn the blur off. The pipeline borrows them, so they outlive it.
    obs_data_t *const settings_ = obs_data_create();
    const std::uint32_t width_;
    const std::uint32_t height_;
    std::unique_ptr<BackgroundRemoval::MPLSPipeline> pipeline_;
};

} // namespace

// MARK: SP-01024 Once per video frame

TEST_CASE("SP-01024.1 Renders in one frame process it once")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    REQUIRE(scene.width() == 1280);
    REQUIRE(scene.height() == 720);
    Pipeline pipeline(scene);

    pipeline.startFrame();
    for (int i = 0; i < 4; ++i)
    {
        pipeline.render();
    }
    CHECK(pipeline.inferredFrames() == 1);

    pipeline.startFrame();
    for (int i = 0; i < 4; ++i)
    {
        pipeline.render();
    }
    CHECK(pipeline.inferredFrames() == 2);
}

TEST_CASE("SP-01024.2 A new pipeline processes its first render")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    Pipeline pipeline(scene);

    pipeline.render();
    pipeline.render();
    CHECK(pipeline.inferredFrames() == 1);
}

TEST_CASE("SP-01024.3 Every render of a frame draws the same image")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    Pipeline pipeline(scene);

    pipeline.startFrame();
    const Image first = pipeline.render();
    const Image second = pipeline.render();
    REQUIRE(pipeline.inferredFrames() == 1);
    CHECK(maxDifference(first, second) == 0);
    CHECK(backgroundIsRemoved(first));
    CHECK(backgroundIsRemoved(second));
}
