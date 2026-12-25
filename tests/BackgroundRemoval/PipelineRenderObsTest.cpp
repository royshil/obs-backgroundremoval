// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <doctest.h>

#include <cstdint>
#include <string>
#include <utility>

#include "ObsHarness.hpp"
#include "PipelineHarness.hpp"

using namespace ObsHarness;

namespace
{

constexpr std::uint32_t kWidth = 1280;
constexpr std::uint32_t kHeight = 720;
const std::string kPortrait = testDataFile("portrait-umireon.jpg");
const std::string kQuadrants = testDataFile("quadrants-1280x720.png");

auto renderFrame(const std::string &file, bool blur = false, const std::string &background = {}) -> Image
{
    const OBSDataAutoRelease imageSettings = obs_data_create();
    obs_data_set_string(imageSettings, "file", file.c_str());
    obs_data_set_bool(imageSettings, "unload", false);
    const OBSSourceAutoRelease source = obs_source_create_private("image_source", "Still input", imageSettings);
    const OBSSourceAutoRelease handle = obs_source_create_private("color_filter_v2", "Pipeline handle", nullptr);
    REQUIRE(source != nullptr);
    REQUIRE(handle != nullptr);
    obs_source_filter_add(source, handle);
    REQUIRE(obs_filter_get_target(handle) == source);
    REQUIRE(obs_source_get_base_width(source) == kWidth);
    REQUIRE(obs_source_get_base_height(source) == kHeight);

    using namespace BackgroundRemoval;
    OBSDataAutoRelease settings = obs_data_create();
    obs_data_set_bool(settings, kRefineMaskEnabledKey, true);
    obs_data_set_double(settings, kMaskThresholdKey, 0.5);
    obs_data_set_bool(settings, kReplaceBgKey, !background.empty());
    obs_data_set_bool(settings, kBlurBgKey, blur);
    obs_data_set_double(settings, kBlurBgFactorKey, 20.0);
    obs_data_set_int(settings, kBlurBgFocusRatioKey, 0);
    PipelineHarness pipeline(handle, kWidth, kHeight, std::move(settings), background);
    pipeline.startFrame();
    Image output = pipeline.render();
    REQUIRE(pipeline.processedFrames() == 1);
    REQUIRE(pipeline.inferences() == 1);
    CHECK(output.width == kWidth);
    CHECK(output.height == kHeight);
    return output;
}

void checkUpperQuadrants(const Image &image)
{
    const auto left = (64 * image.width + 64) * 4;
    const auto right = (64 * image.width + 1216) * 4;
    CHECK(image.rgba.at(left) > 200);
    CHECK(image.rgba.at(left + 1) < 32);
    CHECK(image.rgba.at(right) < 32);
    CHECK(image.rgba.at(right + 1) > 200);
}

void checkBlurredBoundary(const Image &image)
{
    const auto sample = (64 * image.width + 638) * 4;
    CHECK(image.rgba.at(sample) > 32);
    CHECK(image.rgba.at(sample + 1) > 32);
}

} // namespace

TEST_CASE("SP-01030.1 The pipeline removes the background")
{
    const Image output = renderFrame(kPortrait);
    CHECK(backgroundIsRemoved(output));
}

TEST_CASE("SP-01030.2 The pipeline blurs a sharp boundary")
{
    const Image output = renderFrame(kQuadrants, true);
    CHECK(opaqueShare(output) == 1.0);
    checkBlurredBoundary(output);
}

TEST_CASE("SP-01030.3 The pipeline composites the replacement image")
{
    const Image output = renderFrame(kPortrait, false, kQuadrants);
    CHECK(opaqueShare(output) == 1.0);
    checkUpperQuadrants(output);
}

TEST_CASE("SP-01030.4 The pipeline blurs the replacement image")
{
    const Image output = renderFrame(kPortrait, true, kQuadrants);
    CHECK(opaqueShare(output) == 1.0);
    checkUpperQuadrants(output);
    checkBlurredBoundary(output);
}
