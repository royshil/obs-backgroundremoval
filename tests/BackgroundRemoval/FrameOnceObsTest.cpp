// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01024: Once per video frame, with the shader pipeline running in libobs outside any filter, so
// that the test decides when a frame starts.

#include <doctest.h>

#include <string>

#include "ObsHarness.hpp"
#include "PipelineHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");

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
