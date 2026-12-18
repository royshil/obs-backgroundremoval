// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01028: the null pipeline, running in libobs.

#include <doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include <obs.h>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");
const std::string kQuadrants = testDataFile("quadrants-1280x720.png");

const std::string kNullCreated = "[obs-backgroundremoval] Creating the null pipeline (1280x720)";

auto nothingDrawn(const Scene &scene) -> bool
{
    return maxDifference(capture(scene.source(), 1280, 720),
                         Image{1280, 720, std::vector<std::uint8_t>(1280 * 720 * 4)}) == 0;
}

} // namespace

// MARK: SP-01028 Null pipeline

TEST_CASE("SP-01028.1 The null pipeline draws nothing")
{
    Scene scene(kPortrait, {{kBackgroundRemovalId, "{}"}});
    clearLog();
    scene.update(scene.backgroundRemoval(), R"({"v2_PipelineId": 5325824})");
    CHECK(scene.width() == 1280);
    CHECK(scene.height() == 720);
    REQUIRE(waitFrames(2));
    CHECK(countLogLines(kNullCreated) == 1);
    CHECK(nothingDrawn(scene));
}

TEST_CASE("SP-01028.2 The Pipeline list holds None last")
{
    const Scene scene(kPortrait, {{kBackgroundRemovalId, "{}"}});
    obs_properties_t *const properties = obs_source_properties(scene.backgroundRemoval());
    REQUIRE(properties != nullptr);
    obs_property_t *const pipeline = obs_properties_get(properties, "v2_PipelineId");
    REQUIRE(pipeline != nullptr);
    REQUIRE(obs_property_list_item_count(pipeline) == 3);
    CHECK(obs_property_list_item_int(pipeline, 0) == 0);
    CHECK(obs_property_list_item_int(pipeline, 1) == 5318912);
    CHECK(obs_property_list_item_int(pipeline, 2) == 5325824);
    CHECK(std::string(obs_property_list_item_name(pipeline, 2)) == "None");
    obs_properties_destroy(properties);
}

TEST_CASE("SP-01028.3 The other settings have no effect")
{
    Scene scene(kPortrait, {{kBackgroundRemovalId, "{}"}});
    const std::string settings = R"({"v2_PipelineId": 5325824, "v2_ReplaceBg": true, "v2_BgImagePath": ")" +
                                 kQuadrants + R"(", "v2_BlurBg": true, "v2_BlurBg_Factor": 20})";
    scene.update(scene.backgroundRemoval(), settings);
    REQUIRE(waitFrames(30));
    CHECK(nothingDrawn(scene));
}

TEST_CASE("SP-01028.4 Selecting Auto recovers")
{
    Scene scene(kPortrait, {{kBackgroundRemovalId, R"({"v2_PipelineId": 5325824})"}});
    REQUIRE(nothingDrawn(scene));
    scene.update(scene.backgroundRemoval(), R"({"v2_PipelineId": 0})");
    CHECK(backgroundIsRemoved(scene.capture()));
}
