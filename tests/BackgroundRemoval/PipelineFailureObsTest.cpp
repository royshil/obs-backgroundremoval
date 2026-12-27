// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01029: a pipeline that fails to be created, running in libobs.

#include <doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <obs.h>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

const SourceSpec kTooWide{"color_source_v3", R"({"width": 65536, "height": 16})"};

const std::string kCreating = "[obs-backgroundremoval] Creating the";
const std::string kCreated = "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (65536x16)";
const std::string kFailed = "[obs-backgroundremoval] Failed to create the rendering pipeline:";

auto nothingDrawn(const Image &image) -> bool
{
    return std::all_of(image.rgba.begin(), image.rgba.end(), [](std::uint8_t value) { return value == 0; });
}

auto countLogLinesStartingWith(const std::string &prefix) -> std::size_t
{
    const std::vector<std::string> lines = logLines();
    return static_cast<std::size_t>(std::count_if(
        lines.begin(), lines.end(), [&prefix](const std::string &line) { return line.starts_with(prefix); }));
}

} // namespace

// MARK: SP-01029 Pipeline creation failure

TEST_CASE("SP-01029.1 A pipeline that cannot be created draws nothing")
{
    Scene scene(kTooWide, {{kBackgroundRemovalId, "{}"}});
    REQUIRE(waitFrames(2));
    CHECK(countLogLines(kCreated) == 1);
    CHECK(countLogLinesStartingWith(kFailed) == 1);
    CHECK(nothingDrawn(capture(scene.source(), 1280, 16)));

    clearLog();
    scene.update(scene.backgroundRemoval(), R"({"v2_PipelineId": 5325824})");
    REQUIRE(waitFrames(2));
    CHECK(countLogLinesStartingWith(kCreating) == 0);
}

TEST_CASE("SP-01029.2 Failed recreation keeps a crashed filter blank")
{
    const SourceSpec small{"color_source_v3", R"({"width": 1280, "height": 16})"};
    const std::string missingImage = R"({"v2_ReplaceBg": true, "v2_BlurBg": true, "v2_BlurBg_Factor": 0})";
    Scene scene(small, {{kBackgroundRemovalId, R"({"v2_BlurBg": true, "v2_BlurBg_Factor": 0})"}});
    REQUIRE(opaqueShare(scene.capture()) == 1.0);
    scene.update(scene.backgroundRemoval(), missingImage);
    REQUIRE(countLogLines(pipelineCreatedLine(1280, 16)) == 1);
    REQUIRE(nothingDrawn(scene.capture()));

    clearLog();
    scene.update(scene.source(), kTooWide.settingsJson);
    CHECK(countLogLines(kCreated) == 1);
    CHECK(countLogLinesStartingWith(kFailed) == 1);
    CHECK(nothingDrawn(capture(scene.source(), 1280, 16)));

    clearLog();
    scene.update(scene.source(), small.settingsJson);
    scene.update(scene.backgroundRemoval(), R"({"v2_ReplaceBg": false, "v2_PipelineId": 5325824})");
    CHECK(countLogLinesStartingWith(kCreating) == 0);
    CHECK(nothingDrawn(scene.capture()));
}
