// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Experimental: what processing each video frame once saves when OBS renders the filter in several
// views per frame. "before" starts a frame before every render, as every render processed the frame
// before SP-01024; "after" starts it once per frame. Not a spec case; run it with
// --test-case="BENCH*".

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <graphics/graphics.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

using Clock = std::chrono::steady_clock;

auto milliseconds(Clock::duration duration) -> double
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

auto median(std::vector<double> values) -> double
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

/// Waits until the GPU has finished everything submitted so far.
void finishGpu(BackgroundRemoval::MPLSPipeline &pipeline, gs_stagesurf_t *stage)
{
    gs_stage_texture(stage, pipeline.probability());
    std::uint8_t *data = nullptr;
    std::uint32_t linesize = 0;
    if (gs_stagesurface_map(stage, &data, &linesize))
    {
        gs_stagesurface_unmap(stage);
    }
}

} // namespace

TEST_CASE("BENCH once per video frame")
{
    constexpr int kRounds = 7;
    constexpr int kFrames = 100;
    const int viewCounts[] = {1, 2, 4};

    const Scene scene(testDataFile("portrait-umireon.jpg"), {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    REQUIRE(waitFrames(30));
    const std::uint32_t width = scene.width();
    const std::uint32_t height = scene.height();

    // Empty settings turn the blur off.
    obs_data_t *const settings = obs_data_create();
    obs_enter_graphics();
    {
        const BackgroundRemoval::BackgroundImage noBackgroundImage;
        BackgroundRemoval::MPLSPipeline pipeline(settings, noBackgroundImage, scene.filter(0), width, height);
        gs_texrender_t *texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        gs_stagesurf_t *stage = gs_stagesurface_create(BackgroundRemoval::MPLSPipeline::kModelWidth,
                                                       BackgroundRemoval::MPLSPipeline::kModelHeight, GS_R8);

        auto renderOnce = [&]() {
            gs_texrender_reset(texrender);
            if (gs_texrender_begin(texrender, width, height))
            {
                gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
                pipeline.videoRender();
                gs_texrender_end(texrender);
            }
        };

        // One batch of frames, each rendered in `views` views. Returns ms per frame: until issued, and
        // until the GPU finished.
        auto runBatch = [&](int views, bool once) -> std::pair<double, double> {
            finishGpu(pipeline, stage);
            const Clock::time_point start = Clock::now();
            for (int frame = 0; frame < kFrames; ++frame)
            {
                // A tick of 0 s ends the stream of the inference gate, so that every frame runs the
                // network, as this bench measures it.
                pipeline.videoTick(0.0F);
                for (int view = 0; view < views; ++view)
                {
                    if (!once && view > 0)
                    {
                        pipeline.videoTick(0.0F);
                    }
                    renderOnce();
                }
                gs_flush();
            }
            const Clock::time_point issued = Clock::now();
            finishGpu(pipeline, stage);
            const Clock::time_point finished = Clock::now();
            return {milliseconds(issued - start) / kFrames, milliseconds(finished - start) / kFrames};
        };

        runBatch(1, true); // warm up

        std::printf("BENCH %ux%u, %d rounds of %d frames, median ms per frame (issue / total)\n", width, height,
                    kRounds, kFrames);
        for (const int views : viewCounts)
        {
            std::vector<double> issue[2];
            std::vector<double> total[2];
            for (int round = 0; round < kRounds; ++round)
            {
                for (int mode = 0; mode < 2; ++mode)
                {
                    const auto [i, t] = runBatch(views, mode == 1);
                    issue[mode].push_back(i);
                    total[mode].push_back(t);
                }
            }
            std::printf("BENCH views %d  before %.3f / %.3f  after %.3f / %.3f\n", views, median(issue[0]),
                        median(total[0]), median(issue[1]), median(total[1]));
        }

        gs_stagesurface_destroy(stage);
        gs_texrender_destroy(texrender);
    }
    obs_leave_graphics();
    obs_data_release(settings);
    CHECK(true);
}
