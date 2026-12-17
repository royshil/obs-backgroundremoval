// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01022: the background image pipeline, running in libobs.

#include <doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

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

auto imagePath(const std::string &path) -> std::string
{
    return R"({"v2_BackgroundImagePath": )" + jsonString(path) + "}";
}

auto backgroundImage(const std::string &path = kQuadrants) -> FilterSpec
{
    return {kBackgroundRemovalId, R"({"v2_PipelineId": 5321216, "v2_BackgroundImagePath": )" + jsonString(path) + "}"};
}

auto createdLine(std::uint32_t width, std::uint32_t height) -> std::string
{
    return "[obs-backgroundremoval] Creating the background image pipeline (" + std::to_string(width) + "x" +
           std::to_string(height) + ")";
}

auto loggedLoadFailure() -> bool
{
    const auto lines = logLines();
    return std::ranges::any_of(
        lines, [](const std::string &line) { return line.find("background image could not be loaded") != line.npos; });
}

/// Whether the pixel is opaque and within 2 of the color in each channel.
auto pixelIs(const Image &image, std::uint32_t x, std::uint32_t y, const std::array<int, 3> &color) -> bool
{
    const std::size_t offset = (static_cast<std::size_t>(y) * image.width + x) * 4;
    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        if (std::abs(image.rgba[offset + channel] - color[channel]) > 2)
        {
            return false;
        }
    }
    return image.rgba[offset + 3] == 255;
}

/// The pixel at the center of each quadrant has the color of that quadrant of the test images.
auto showsQuadrants(const Image &image) -> bool
{
    const std::uint32_t left = image.width / 4;
    const std::uint32_t right = image.width * 3 / 4;
    const std::uint32_t top = image.height / 4;
    const std::uint32_t bottom = image.height * 3 / 4;
    return image.width > 0 && image.height > 0 && pixelIs(image, left, top, {255, 0, 0}) &&
           pixelIs(image, right, top, {0, 255, 0}) && pixelIs(image, left, bottom, {0, 0, 255}) &&
           pixelIs(image, right, bottom, {255, 255, 255});
}

auto nothingDrawn(const Image &image) -> bool
{
    for (std::size_t index = 0; index < image.pixelCount(); ++index)
    {
        if (image.rgba[index * 4 + 3] != 0)
        {
            return false;
        }
    }
    return true;
}

auto opaque(const Image &image) -> bool
{
    for (std::size_t index = 0; index < image.pixelCount(); ++index)
    {
        if (image.rgba[index * 4 + 3] != 255)
        {
            return false;
        }
    }
    return image.pixelCount() > 0;
}

/// A file in the temporary folder that is removed with it.
class TemporaryFile final
{
  public:
    explicit TemporaryFile(const std::string &extension)
        : path_(std::filesystem::temp_directory_path() /
                ("obs-backgroundremoval-test-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + extension))
    {
    }

    ~TemporaryFile()
    {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    TemporaryFile(const TemporaryFile &) = delete;
    auto operator=(const TemporaryFile &) -> TemporaryFile & = delete;
    TemporaryFile(TemporaryFile &&) = delete;
    auto operator=(TemporaryFile &&) -> TemporaryFile & = delete;

    [[nodiscard]] auto path() const -> const std::filesystem::path &
    {
        return path_;
    }

  private:
    std::filesystem::path path_;
};

} // namespace

// MARK: SP-01022 Background image pipeline

TEST_CASE("SP-01022.1 The image is drawn at the size of the target")
{
    const Scene scene(kPortrait, {backgroundImage()});
    CHECK(scene.width() == 1280);
    CHECK(scene.height() == 720);
    CHECK(countLogLines(createdLine(1280, 720)) >= 1);
    CHECK(eventually([&] { return showsQuadrants(scene.capture()); }));
}

TEST_CASE("SP-01022.2 An image of another shape covers the output")
{
    Scene scene(kPortrait, {backgroundImage()});
    scene.update(scene.backgroundRemoval(), imagePath(kSquareQuadrants));
    CHECK(scene.width() == 1280);
    CHECK(scene.height() == 720);
    Image image;
    CHECK(eventually([&] {
        image = scene.capture();
        return showsQuadrants(image);
    }));
    CHECK(image.alpha(0, 0) == 255);
    CHECK(image.alpha(image.width - 1, 0) == 255);
    CHECK(image.alpha(0, image.height - 1) == 255);
    CHECK(image.alpha(image.width - 1, image.height - 1) == 255);
}

TEST_CASE("SP-01022.3 The image follows a preceding scale filter")
{
    const Scene scene(kPortrait, {{"scale_filter", R"({"resolution": "640x360"})"}, backgroundImage()});
    CHECK(scene.width() == 640);
    CHECK(scene.height() == 360);
    CHECK(countLogLines(createdLine(640, 360)) >= 1);
    CHECK(eventually([&] { return showsQuadrants(scene.capture()); }));
}

TEST_CASE("SP-01022.4 An image that cannot be loaded draws nothing")
{
    const TemporaryFile textFile(".png");
    std::ofstream(textFile.path()) << "This is not an image.\n";

    for (const std::string &path : {std::string(), testDataFile("does-not-exist.png"), textFile.path().string()})
    {
        CAPTURE(path);
        Scene scene(kPortrait, {backgroundImage()});
        clearLog();
        scene.update(scene.backgroundRemoval(), imagePath(path));
        CHECK(scene.width() == 1280);
        CHECK(scene.height() == 720);
        CHECK(nothingDrawn(capture(scene.source(), 1280, 720)));
        CHECK(eventually(loggedLoadFailure));
        CHECK(nothingDrawn(capture(scene.source(), 1280, 720)));
    }
}

TEST_CASE("SP-01022.5 Changing the image does not recreate the pipeline")
{
    Scene scene(kPortrait, {backgroundImage()});
    REQUIRE(eventually([&] { return showsQuadrants(scene.capture()); }));
    clearLog();
    scene.update(scene.backgroundRemoval(), imagePath(kPortrait));
    CHECK(eventually([&] {
        const Image image = scene.capture();
        return !showsQuadrants(image) && opaque(image);
    }));
    CHECK(countLogLines(createdLine(1280, 720)) == 0);
}

TEST_CASE("SP-01022.6 The blur settings have no effect")
{
    Scene scene(kPortrait, {backgroundImage()});
    scene.update(scene.backgroundRemoval(), R"({"v2_BlurBg": true, "v2_BlurBg_Factor": 20})");
    CHECK(eventually([&] { return showsQuadrants(scene.capture()); }));
}

TEST_CASE("SP-01022.7 The frame in which the target is resized draws nothing")
{
    // Showing but not active, so that nothing renders the source but the test: the filter learns
    // the size of its target by rendering, and the next tick recreates the pipeline (SP-00002).
    Scene scene(kPortrait, {{"scale_filter", R"({"resolution": "640x360"})"}, backgroundImage()},
                Visibility::ShowingOnly);
    static_cast<void>(capture(scene.source(), 640, 360));
    REQUIRE(waitFrames(2));
    REQUIRE(eventually([&] { return showsQuadrants(capture(scene.source(), 640, 360)); }));

    clearLog();
    scene.update(scene.filter(0), R"({"resolution": "1280x720"})");
    CHECK(scene.width() == 1280);
    CHECK(scene.height() == 720);
    // Nothing has rendered the source at 1280 x 720 yet, so the pipeline is still that of 640 x 360.
    // It is checked before the rendering below: that rendering lets the next tick recreate the
    // pipeline, and a tick may come before any check after it.
    CHECK(countLogLines(createdLine(1280, 720)) == 0);
    // The pipeline of 640 x 360 draws nothing rather than the image at that size (SP-00001).
    CHECK(nothingDrawn(capture(scene.source(), 1280, 720)));

    REQUIRE(waitFrames(2));
    CHECK(countLogLines(createdLine(1280, 720)) == 1);
    // The filter holds the image, so the new pipeline draws it at once.
    CHECK(showsQuadrants(capture(scene.source(), 1280, 720)));
}

TEST_CASE("SP-01022.8 A changed file is loaded again")
{
    const TemporaryFile copy(".png");
    std::filesystem::copy_file(kQuadrants, copy.path());
    Scene scene(kPortrait, {backgroundImage(copy.path().string())});
    REQUIRE(eventually([&] { return showsQuadrants(scene.capture()); }));

    // The modification time is compared in whole seconds (SP-00010), so it is moved past the one the
    // filter saw rather than waited for.
    const auto modified = std::filesystem::last_write_time(copy.path());
    std::filesystem::copy_file(kPortrait, copy.path(), std::filesystem::copy_options::overwrite_existing);
    std::filesystem::last_write_time(copy.path(), modified + std::chrono::seconds(2));
    CHECK(eventually([&] {
        const Image image = scene.capture();
        return !showsQuadrants(image) && opaque(image);
    }));
}
