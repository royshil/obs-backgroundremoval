// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01025: Inference gate, with the shader pipeline running in libobs outside any filter, so that
// the test decides when a frame starts and how long a tick is.

#include <doctest.h>

#include <string>
#include <vector>

#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>

#include "ObsHarness.hpp"
#include "PipelineHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");

/// Two Color Correction filters: the pipeline renders the first, which a test may change, and the
/// second is its handle.
const std::vector<FilterSpec> kFilters{{"color_filter_v2", "{}"}, {"color_filter_v2", "{}"}};

/// Starts a frame with a tick of one period and renders it once.
void renderFrames(PipelineHarness &pipeline, int frames)
{
    for (int i = 0; i < frames; ++i)
    {
        pipeline.startFrame();
        pipeline.render();
    }
}

} // namespace

// MARK: SP-01025 Inference gate

TEST_CASE("SP-01025.1 A still source runs the network on its first frame only")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    REQUIRE(scene.width() == 1280);
    REQUIRE(scene.height() == 720);
    PipelineHarness pipeline(scene, 1);

    renderFrames(pipeline, 4);
    CHECK(pipeline.processedFrames() == 4);
    CHECK(pipeline.inferences() == 1);
}

TEST_CASE("SP-01025.2 A frame that keeps the mask draws the frame that ran the network")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    pipeline.startFrame();
    const Image first = pipeline.render();
    pipeline.startFrame();
    const Image second = pipeline.render();
    REQUIRE(pipeline.processedFrames() == 2);
    CHECK(pipeline.inferences() == 1);
    CHECK(maxDifference(first, second) == 0);
    CHECK(backgroundIsRemoved(second));
}

TEST_CASE("SP-01025.3 Skipped ticks end the stream")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    renderFrames(pipeline, 2);
    REQUIRE(pipeline.inferences() == 1);
    pipeline.startFrame(2);
    pipeline.render();
    CHECK(pipeline.inferences() == 2);
}

TEST_CASE("SP-01025.4 A tick without a render ends the stream")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    renderFrames(pipeline, 2);
    REQUIRE(pipeline.inferences() == 1);
    pipeline.startFrame();
    renderFrames(pipeline, 1);
    CHECK(pipeline.inferences() == 2);
}

TEST_CASE("SP-01025.5 A new budget ends the stream")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    renderFrames(pipeline, 2);
    REQUIRE(pipeline.inferences() == 1);
    pipeline.setDouble(BackgroundRemoval::kInferenceBudgetKey, 1.0);
    renderFrames(pipeline, 1);
    CHECK(pipeline.inferences() == 2);
}

TEST_CASE("SP-01025.6 Another setting does not end the stream")
{
    const Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    renderFrames(pipeline, 2);
    REQUIRE(pipeline.inferences() == 1);
    pipeline.setDouble(BackgroundRemoval::kBlurBgFactorKey, 8.0);
    renderFrames(pipeline, 1);
    CHECK(pipeline.inferences() == 1);
}

TEST_CASE("SP-01025.7 The budget maps to the tolerance")
{
    using BackgroundRemoval::MPLSPipeline;
    CHECK(MPLSPipeline::toleranceFromBudget(0.0) == 16.0);
    CHECK(MPLSPipeline::toleranceFromBudget(0.125) == 12.0);
    CHECK(MPLSPipeline::toleranceFromBudget(0.25) == 8.0);
    CHECK(MPLSPipeline::toleranceFromBudget(0.5) == 4.0);
    CHECK(MPLSPipeline::toleranceFromBudget(0.75) == 2.0);
    CHECK(MPLSPipeline::toleranceFromBudget(1.0) == 1.0);
    CHECK(MPLSPipeline::toleranceFromBudget(-1.0) == 16.0);
    CHECK(MPLSPipeline::toleranceFromBudget(2.0) == 1.0);
}

TEST_CASE("SP-01025.8 A change beyond the noise runs the network on the next frame")
{
    Scene scene(kPortrait, kFilters);
    REQUIRE(scene.filter(1) != nullptr);
    PipelineHarness pipeline(scene, 1);

    // The first frame runs the network. A small change and its undoing give every block a floor of
    // that change, without moving away from the frame that ran the network.
    renderFrames(pipeline, 1);
    scene.update(scene.filter(0), R"({"brightness": 0.01})");
    renderFrames(pipeline, 1);
    scene.update(scene.filter(0), R"({"brightness": 0.0})");
    renderFrames(pipeline, 1);
    // A change of about 20 times the floor keeps the mask on its own frame, which the gate reads
    // back only in the next tick, and runs the network on the next.
    scene.update(scene.filter(0), R"({"brightness": 0.2})");
    renderFrames(pipeline, 1);
    CHECK(pipeline.inferences() == 1);
    renderFrames(pipeline, 1);
    CHECK(pipeline.inferences() == 2);
}
