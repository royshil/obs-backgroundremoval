// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-02003 and SP-03008: settings and rendered output, running in libobs.

#include <doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include <obs.h>

#include <BackgroundRemoval/FilterContext.hpp>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");
const std::string kQuadrants = testDataFile("quadrants-1280x720.png");
const std::string kSquareQuadrants = testDataFile("quadrants-640x640.png");

/// A JSON string literal of the text.
auto jsonString(const std::string &text) -> std::string
{
    std::string json = "\"";
    for (const char character : text)
    {
        if (character == '"' || character == '\\')
        {
            json += '\\';
        }
        json += character;
    }
    return json + "\"";
}

auto replacement(const std::string &path, const std::string &more = "") -> std::string
{
    return R"({"v2_ReplaceBg": true, "v2_BgImagePath": )" + jsonString(path) + more + "}";
}

auto opaque(const Image &image) -> bool
{
    return image.pixelCount() > 0 && opaqueShare(image) == 1.0;
}

void checkFrameSize(const Image &image)
{
    REQUIRE(image.width == 1280);
    REQUIRE(image.height == 720);
}

void checkOpaqueFrame(const Image &image)
{
    checkFrameSize(image);
    CHECK(opaque(image));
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
    // The sample lies on the red side of the seam. Blur must mix green into it.
    const auto sample = (64 * image.width + 638) * 4;
    CHECK(image.rgba.at(sample) > 32);
    CHECK(image.rgba.at(sample + 1) > 32);
}

void checkSharpBoundary(const Image &image)
{
    const auto left = (64 * image.width + 638) * 4;
    const auto right = (64 * image.width + 641) * 4;
    CHECK(image.rgba.at(left) > 200);
    CHECK(image.rgba.at(left + 1) < 32);
    CHECK(image.rgba.at(right) < 32);
    CHECK(image.rgba.at(right + 1) > 200);
}

/// The color of the quadrant of the 1280 x 720 quadrant test image at the pixel.
auto quadrantColor(std::uint32_t x, std::uint32_t y) -> std::array<int, 3>
{
    constexpr std::array<std::array<int, 3>, 4> kColors{{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};
    return kColors[(y < 360 ? 0 : 2) + (x < 640 ? 0 : 1)];
}

/// The pixels within distance of the edges between the quadrants.
auto nearQuadrantEdges(std::uint32_t x, std::uint32_t y, std::uint32_t distance) -> bool
{
    return static_cast<std::uint32_t>(std::abs(static_cast<int>(x) - 640)) <= distance ||
           static_cast<std::uint32_t>(std::abs(static_cast<int>(y) - 360)) <= distance;
}

/// The person and the background, as the filter with default settings draws them opaque and transparent.
struct Reference
{
    Image unfiltered;
    Image removed;
    std::vector<bool> person;
    std::vector<bool> background;
};

auto makeReference() -> Reference
{
    Reference reference;
    reference.unfiltered = captureUnfiltered(kPortrait);
    const Scene scene(kPortrait, {{kBackgroundRemovalId, "{}"}});
    reference.removed = scene.capture();
    reference.person.resize(reference.removed.pixelCount());
    reference.background.resize(reference.removed.pixelCount());
    for (std::size_t i = 0; i < reference.removed.pixelCount(); ++i)
    {
        reference.person[i] = reference.removed.rgba[i * 4 + 3] == 255;
        reference.background[i] = reference.removed.rgba[i * 4 + 3] == 0;
    }
    return reference;
}

/// The output with the settings, once the image is loaded and the output is opaque.
auto outputWith(const std::string &settingsJson) -> Image
{
    const Scene scene(kPortrait, {{kBackgroundRemovalId, settingsJson}});
    Image image;
    CHECK(eventually([&] {
        image = scene.capture();
        return opaque(image);
    }));
    return image;
}

/// Checks that the output with the image shows the person over the quadrants (SP-03008.1).
void checkPersonOverQuadrants(const std::string &imagePath)
{
    const Reference reference = makeReference();
    const Image output = outputWith(replacement(imagePath));
    REQUIRE(output.pixelCount() == reference.removed.pixelCount());
    CHECK(opaque(output));

    std::size_t people = 0;
    std::size_t backgrounds = 0;
    int worstPerson = 0;
    int worstBackground = 0;
    for (std::uint32_t y = 0; y < output.height; ++y)
    {
        for (std::uint32_t x = 0; x < output.width; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * output.width + x;
            if (reference.person[i])
            {
                ++people;
                for (std::size_t c = 0; c < 3; ++c)
                {
                    worstPerson =
                        std::max(worstPerson, std::abs(static_cast<int>(output.rgba[i * 4 + c]) -
                                                       static_cast<int>(reference.unfiltered.rgba[i * 4 + c])));
                }
            }
            else if (reference.background[i] && !nearQuadrantEdges(x, y, 2))
            {
                ++backgrounds;
                const std::array<int, 3> color = quadrantColor(x, y);
                for (std::size_t c = 0; c < 3; ++c)
                {
                    worstBackground =
                        std::max(worstBackground, std::abs(static_cast<int>(output.rgba[i * 4 + c]) - color[c]));
                }
            }
        }
    }
    CHECK(people > output.pixelCount() / 10);
    CHECK(backgrounds > output.pixelCount() / 10);
    CHECK(worstPerson <= 2);
    CHECK(worstBackground <= 2);
}

} // namespace

// MARK: SP-02003 Still output for background removal settings

TEST_CASE("SP-02003.1 Auto removes the background when replacement is off")
{
    const std::string settings =
        R"({"v2_PipelineId": 0, "v2_ReplaceBg": false, "v2_BgImagePath": )" + jsonString(kQuadrants) + "}";
    const Scene scene(kPortrait, {{kBackgroundRemovalId, settings}});
    const Image output = scene.capture();
    checkFrameSize(output);
    CHECK(backgroundIsRemoved(output));
}

TEST_CASE("SP-02003.2 MediaPipe Landscape removes the background")
{
    const Scene scene(kPortrait, {{kBackgroundRemovalId, R"({"v2_PipelineId": 5318912})"}});
    const Image output = scene.capture();
    checkFrameSize(output);
    CHECK(backgroundIsRemoved(output));
}

TEST_CASE("SP-02003.4 A missing replacement image stops drawing until recreation")
{
    constexpr auto zeroBlur = R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 0)";
    Scene scene(kPortrait, {{kBackgroundRemovalId, replacement(testDataFile("does-not-exist.png"), zeroBlur)}});
    const auto creation = pipelineCreatedLine(1280, 720);
    REQUIRE(countLogLines(creation) == 1);
    const Image output = scene.capture();
    checkFrameSize(output);
    CHECK(std::ranges::all_of(output.rgba, [](std::uint8_t value) { return value == 0; }));
    const auto missing = testDataFile("does-not-exist.png");
    for (const auto blur : {R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 8)", zeroBlur})
    {
        scene.update(scene.backgroundRemoval(), replacement(missing, blur));
        CHECK(std::ranges::all_of(scene.capture().rgba, [](std::uint8_t value) { return value == 0; }));
    }
    CHECK(countLogLines(creation) == 1);

    clearLog();
    scene.update(scene.backgroundRemoval(), replacement(kQuadrants, zeroBlur));
    CHECK(countLogLines(creation) == 1);
    const Image recovered = scene.capture();
    checkOpaqueFrame(recovered);
    checkUpperQuadrants(recovered);
}

TEST_CASE("SP-02003.11 A replacement path changed after tick recovers on the next tick")
{
    constexpr auto zeroBlur = R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 0)";
    Scene scene(kPortrait, {{kBackgroundRemovalId, replacement(kSquareQuadrants, zeroBlur)}});
    REQUIRE(opaque(scene.capture()));
    clearLog();

    auto *const filter = scene.backgroundRemoval();
    const OBSDataAutoRelease settings = obs_data_create_from_json(replacement(kQuadrants, zeroBlur).c_str());
    REQUIRE(settings.Get() != nullptr);
    auto *const context = obs_obj_get_data(filter);
    REQUIRE(context != nullptr);
    const Image stopped = capture(scene.source(), [&] {
        // Start a frame even if OBS already drew the source in its main render. Then call
        // update directly so libobs does not defer it to the next tick.
        BackgroundRemoval::videoTick(context, 1.0f / 30.0f);
        BackgroundRemoval::update(context, settings);
    });
    checkFrameSize(stopped);
    CHECK(std::ranges::all_of(stopped.rgba, [](std::uint8_t value) { return value == 0; }));

    const Image recovered = scene.capture();
    CHECK(countLogLines(pipelineCreatedLine(1280, 720)) == 1);
    checkOpaqueFrame(recovered);
    checkUpperQuadrants(recovered);
}

TEST_CASE("SP-02003.12 A pipeline selection changed after tick suppresses the old output")
{
    constexpr auto unprocessed = R"({"v2_PipelineId": 0, "v2_BlurBg": true, "v2_BlurBg_Factor": 0})";
    Scene scene(kPortrait, {{kBackgroundRemovalId, unprocessed}});
    REQUIRE(opaque(scene.capture()));
    clearLog();

    const OBSDataAutoRelease settings = obs_data_create_from_json(R"({"v2_PipelineId": 5318912, "v2_BlurBg": false})");
    REQUIRE(settings.Get() != nullptr);
    auto *const context = obs_obj_get_data(scene.backgroundRemoval());
    REQUIRE(context != nullptr);
    const Image stopped = capture(scene.source(), [&] {
        // Start a frame and apply the setting before the next draw, without libobs deferring it.
        BackgroundRemoval::videoTick(context, 1.0f / 30.0f);
        BackgroundRemoval::update(context, settings);
    });
    checkFrameSize(stopped);
    CHECK(std::ranges::all_of(stopped.rgba, [](std::uint8_t value) { return value == 0; }));

    const Image recovered = scene.capture();
    CHECK(countLogLines(pipelineCreatedLine(1280, 720)) == 1);
    checkFrameSize(recovered);
    CHECK(backgroundIsRemoved(recovered));
}

TEST_CASE("SP-02003.5 The replacement image is visible")
{
    const Scene scene(kPortrait, {{kBackgroundRemovalId, replacement(kQuadrants)}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    checkUpperQuadrants(output);
}

TEST_CASE("SP-02003.6 Zero blur strength keeps a sharp boundary")
{
    const Scene scene(kQuadrants, {{kBackgroundRemovalId, R"({"v2_BlurBg": true, "v2_BlurBg_Factor": 0})"}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    checkSharpBoundary(output);
}

TEST_CASE("SP-02003.7 Positive blur strength softens a sharp boundary")
{
    const Scene scene(kQuadrants, {{kBackgroundRemovalId,
                                    R"({"v2_BlurBg": true, "v2_BlurBg_Factor": 20, "v2_BlurBg_FocusRatio": 0})"}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    checkBlurredBoundary(output);
}

TEST_CASE("SP-02003.8 Balanced focus softens the replacement image")
{
    const Scene scene(
        kPortrait,
        {{kBackgroundRemovalId,
          replacement(kQuadrants, R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 20, "v2_BlurBg_FocusRatio": 0)")}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    checkUpperQuadrants(output);
    checkBlurredBoundary(output);
}

TEST_CASE("SP-02003.9 Foreground focus blurs the replacement image")
{
    const Scene scene(
        kPortrait,
        {{kBackgroundRemovalId,
          replacement(kQuadrants, R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 20, "v2_BlurBg_FocusRatio": -100)")}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    // Sample the background away from the centered portrait.
    const auto sample = (358 * output.width + 64) * 4;
    CHECK(output.rgba.at(sample) > 32);
    CHECK(output.rgba.at(sample + 2) > 32);
}

TEST_CASE("SP-02003.10 Background focus keeps the replacement image sharp")
{
    const Scene scene(
        kPortrait,
        {{kBackgroundRemovalId,
          replacement(kQuadrants, R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 20, "v2_BlurBg_FocusRatio": 100)")}});
    const Image output = scene.capture();
    checkOpaqueFrame(output);
    const auto upper = (358 * output.width + 64) * 4;
    const auto lower = (361 * output.width + 64) * 4;
    CHECK(output.rgba.at(upper) > 200);
    CHECK(output.rgba.at(upper + 2) < 32);
    CHECK(output.rgba.at(lower) < 32);
    CHECK(output.rgba.at(lower + 2) > 200);
}

// MARK: SP-03008 Background replacement

TEST_CASE("SP-03008.1 The person is drawn over the image")
{
    checkPersonOverQuadrants(kQuadrants);
}

TEST_CASE("SP-03008.4 An image of another shape covers the output")
{
    // The 640 x 640 image is scaled by 2 and its center 640 x 360 shown, so the edges of its
    // quadrants meet at the center of the output, as those of the 1280 x 720 image do.
    checkPersonOverQuadrants(kSquareQuadrants);
}

TEST_CASE("SP-03008.2 Nothing is drawn while there is no replacement image")
{
    Scene scene(kPortrait, {{kBackgroundRemovalId, replacement(kQuadrants)}});
    clearLog();
    scene.update(scene.backgroundRemoval(), replacement(testDataFile("does-not-exist.png")));
    REQUIRE(eventually([] {
        const auto lines = logLines();
        return std::ranges::any_of(lines, [](const std::string &line) {
            return line.find("background image could not be loaded") != line.npos;
        });
    }));
    const Image output = scene.capture();
    checkFrameSize(output);
    CHECK(std::ranges::all_of(output.rgba, [](std::uint8_t value) { return value == 0; }));
}

TEST_CASE("SP-03008.3 The blur blurs the image behind the person")
{
    const Reference reference = makeReference();
    const Image sharp = outputWith(replacement(kQuadrants));
    const Image blurred = outputWith(replacement(kQuadrants, R"(, "v2_BlurBg": true, "v2_BlurBg_Factor": 8)"));
    REQUIRE(blurred.pixelCount() == sharp.pixelCount());
    CHECK(opaque(blurred));

    std::vector<bool> edges(sharp.pixelCount());
    for (std::uint32_t y = 0; y < sharp.height; ++y)
    {
        for (std::uint32_t x = 0; x < sharp.width; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * sharp.width + x;
            edges[i] = reference.background[i] && nearQuadrantEdges(x, y, 8);
        }
    }
    const double edgeChange = meanChange(blurred, sharp, edges);
    const double personChange = meanChange(blurred, sharp, reference.person);
    MESSAGE("background near the edges: " << edgeChange << ", person: " << personChange);
    CHECK(edgeChange > 20.0);
    CHECK(personChange < 2.0);
}
