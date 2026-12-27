// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01024: Once per video frame, with the shader pipeline running in libobs outside any filter, so
// that the test decides when a frame starts.

#include <doctest.h>

#include <algorithm>
#include <new>
#include <string>

#include "ObsHarness.hpp"
#include "PipelineHarness.hpp"

using namespace ObsHarness;

namespace
{

thread_local bool rejectPreparation = false;
thread_local bool rejectObservation = false;

const std::string kPortrait = testDataFile("portrait-umireon.jpg");
const std::string kQuadrants = testDataFile("quadrants-1280x720.png");

auto nothingDrawn(const Image &image) -> bool
{
    return std::ranges::all_of(image.rgba, [](std::uint8_t value) { return value == 0; });
}

} // namespace

// MARK: SP-01024 Once per video frame

TEST_CASE("SP-01024.1 Repeated renders process each frame once and reuse its output")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    REQUIRE(scene.width() == 1280);
    REQUIRE(scene.height() == 720);
    PipelineHarness pipeline(scene);

    pipeline.startFrame();
    const Image first = pipeline.render();
    CHECK(backgroundIsRemoved(first));
    for (int i = 1; i < 4; ++i)
    {
        CHECK(maxDifference(first, pipeline.render()) == 0);
    }
    CHECK(pipeline.processedFrames() == 1);

    pipeline.startFrame();
    for (int i = 0; i < 4; ++i)
    {
        pipeline.render();
    }
    CHECK(pipeline.processedFrames() == 2);
}

TEST_CASE("SP-01024.2 A new pipeline processes its first render")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    REQUIRE(scene.filter(0) != nullptr);
    PipelineHarness pipeline(scene);

    pipeline.render();
    pipeline.render();
    CHECK(pipeline.processedFrames() == 1);
}

TEST_CASE("SP-01024.3 A settings change invalidates the prepared output")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    auto settings = OBSDataAutoRelease{obs_data_create()};
    obs_data_set_bool(settings, BackgroundRemoval::kBlurBgKey, true);
    PipelineHarness pipeline(scene.filter(0), scene.width(), scene.height(), std::move(settings));

    CHECK(opaqueShare(pipeline.render()) == 1.0);
    pipeline.setDouble(BackgroundRemoval::kBlurBgFactorKey, 8.0);
    CHECK(nothingDrawn(pipeline.render()));
    CHECK(pipeline.processedFrames() == 1);

    pipeline.startFrame();
    CHECK(opaqueShare(pipeline.render()) == 1.0);
    CHECK(pipeline.processedFrames() == 2);
}

TEST_CASE("SP-01024.4 A partial final draw only writes protected pixels")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    auto settings = OBSDataAutoRelease{obs_data_create()};
    obs_data_set_bool(settings, BackgroundRemoval::kReplaceBgKey, true);
    obs_data_set_bool(settings, BackgroundRemoval::kBlurBgKey, true);
    PipelineHarness pipeline(scene.filter(0), scene.width(), scene.height(), std::move(settings), kQuadrants);
    const Image full = pipeline.render();
    REQUIRE(opaqueShare(full) == 1.0);

    const Image partial = pipeline.renderWith([&](auto draw) {
        const gs_rect clip{0, 0, static_cast<int>(full.width / 2), static_cast<int>(full.height)};
        gs_set_scissor_rect(&clip);
        draw();
        gs_set_scissor_rect(nullptr);
    });
    REQUIRE_FALSE(pipeline.failed());
    CHECK(opaqueShare(partial) == 0.5);
    for (std::uint32_t y = 0; y < partial.height; ++y)
    {
        const auto offset = static_cast<std::size_t>(y) * partial.width * 4;
        REQUIRE(std::equal(partial.rgba.begin() + offset, partial.rgba.begin() + offset + partial.width * 2,
                           full.rgba.begin() + offset));
        REQUIRE(std::all_of(partial.rgba.begin() + offset + partial.width * 2,
                            partial.rgba.begin() + offset + partial.width * 4,
                            [](std::uint8_t value) { return value == 0; }));
    }
    CHECK(pipeline.processedFrames() == 1);
}

TEST_CASE("SP-01024.5 Failed allocation cannot publish an older frame")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    const Scene other(kQuadrants, {}, Visibility::ShowingOnly);
    const Image otherBefore = other.capture();
    auto settings = OBSDataAutoRelease{obs_data_create()};
    obs_data_set_bool(settings, BackgroundRemoval::kBlurBgKey, true);
    PipelineHarness pipeline(scene.filter(0), scene.width(), scene.height(), std::move(settings), {},
                             {.prepare = [](auto &compositor, const auto &frame, const auto &probability) {
                                 compositor.prepare(frame, probability);
                                 if (rejectPreparation)
                                 {
                                     rejectPreparation = false;
                                     throw std::bad_alloc();
                                 }
                             }});
    REQUIRE(opaqueShare(pipeline.render()) == 1.0);
    // The next preparation must allocate the blur pyramid.
    pipeline.setDouble(BackgroundRemoval::kBlurBgFactorKey, 8.0);
    pipeline.startFrame();

    clearLog();
    bool allocationFailed = false;
    bool stateRestored = false;
    const Image rejected = pipeline.renderWith([&](auto draw) {
        const auto target = gs_get_render_target();
        const bool srgb = gs_framebuffer_srgb_enabled();
        rejectPreparation = true;
        draw();
        allocationFailed = !rejectPreparation;
        rejectPreparation = false;
        stateRestored = gs_get_render_target() == target && gs_framebuffer_srgb_enabled() == srgb;
    });
    CHECK(allocationFailed);
    CHECK(stateRestored);
    CHECK_FALSE(std::ranges::any_of(
        logLines(), [](const std::string &line) { return line.find("MPLSPipeline failed") != std::string::npos; }));
    CHECK(pipeline.failed());
    CHECK(nothingDrawn(rejected));
    CHECK(nothingDrawn(pipeline.renderWith([](auto draw) { draw(); })));
    pipeline.startFrame();
    CHECK(nothingDrawn(pipeline.renderWith([](auto draw) { draw(); })));
    CHECK(pipeline.processedFrames() == 1);
    CHECK(maxDifference(otherBefore, other.capture()) == 0);
}

TEST_CASE("SP-01024.6 A rejected final pass leaves the output untouched")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    PipelineHarness pipeline(scene);
    REQUIRE(backgroundIsRemoved(pipeline.render()));

    bool rejected = false;
    const Image output = pipeline.renderWith([&](auto draw) {
        gs_effect_t *const effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
        while (gs_effect_loop(effect, "Draw"))
        {
            draw();
            rejected = gs_get_effect() == effect;
        }
    });
    CHECK(rejected);
    CHECK(pipeline.failed());
    CHECK(nothingDrawn(output));
    CHECK(nothingDrawn(pipeline.renderWith([](auto draw) { draw(); })));
    CHECK(pipeline.processedFrames() == 1);
}

TEST_CASE("SP-01024.7 Failed gate allocation starts a new stream")
{
    const Scene scene(kPortrait, {{"color_filter_v2", "{}"}});
    PipelineHarness pipeline(scene.filter(0), scene.width(), scene.height(), obs_data_create(), {},
                             {.observe = [](auto &gate, const std::uint8_t *data, std::size_t stride, bool ranNetwork) {
                                 if (rejectObservation)
                                 {
                                     rejectObservation = false;
                                     throw std::bad_alloc();
                                 }
                                 return gate.observe(data, stride, ranNetwork);
                             }});
    pipeline.render();
    pipeline.startFrame();
    pipeline.render();
    REQUIRE(pipeline.inferences() == 1);
    clearLog();

    rejectObservation = true;
    pipeline.startFrame();
    REQUIRE_FALSE(rejectObservation);
    CHECK_FALSE(pipeline.failed());
    CHECK_FALSE(std::ranges::any_of(logLines(), [](const std::string &line) {
        return line.find("failed to observe a frame") != std::string::npos;
    }));
    const auto before = pipeline.inferences();
    pipeline.render();
    CHECK(pipeline.inferences() == before + 1);
}
