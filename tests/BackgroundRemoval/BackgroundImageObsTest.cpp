// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01022: the background image, drawn behind the person by Replace Background, running in libobs.

#include <doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "ObsHarness.hpp"

using namespace ObsHarness;

namespace
{

const std::string kPortrait = testDataFile("portrait-umireon.jpg");
const std::string kQuadrants = testDataFile("quadrants-1280x720.png");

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

auto replacement(const std::string &path) -> std::string
{
    return R"({"v2_ReplaceBg": true, "v2_BgImagePath": )" + jsonString(path) + "}";
}

auto replaced(const std::string &path = kQuadrants) -> FilterSpec
{
    return {kBackgroundRemovalId, replacement(path)};
}

auto loggedLoadFailure() -> bool
{
    const auto lines = logLines();
    return std::ranges::any_of(
        lines, [](const std::string &line) { return line.find("background image could not be loaded") != line.npos; });
}

/// The filter with default settings over the same chain: it removes the background, and its transparent pixels are
/// the background behind which the image is drawn.
struct Reference
{
    Image removed;
    std::vector<bool> background;
    std::vector<bool> interiorBackground;
};

auto isInteriorBackground(const Reference &reference, std::uint32_t x, std::uint32_t y) -> bool
{
    const auto width = reference.removed.width;
    const auto height = reference.removed.height;
    for (auto row = y == 0 ? 0 : y - 1; row <= std::min(y + 1, height - 1); ++row)
    {
        for (auto column = x == 0 ? 0 : x - 1; column <= std::min(x + 1, width - 1); ++column)
        {
            if (!reference.background[static_cast<std::size_t>(row) * width + column])
            {
                return false;
            }
        }
    }
    return true;
}

auto makeReference(const std::vector<FilterSpec> &preceding = {}) -> Reference
{
    std::vector<FilterSpec> filters = preceding;
    filters.push_back({kBackgroundRemovalId, "{}"});
    const Scene scene(kPortrait, filters);
    Reference reference;
    reference.removed = scene.capture();
    reference.background.resize(reference.removed.pixelCount());
    for (std::size_t i = 0; i < reference.removed.pixelCount(); ++i)
    {
        reference.background[i] = reference.removed.rgba[i * 4 + 3] == 0;
    }
    reference.interiorBackground.resize(reference.background.size());
    for (std::uint32_t y = 0; y < reference.removed.height; ++y)
    {
        for (std::uint32_t x = 0; x < reference.removed.width; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * reference.removed.width + x;
            reference.interiorBackground[i] = reference.background[i] && isInteriorBackground(reference, x, y);
        }
    }
    return reference;
}

/// The background is opaque away from quadrant seams. Check color only in the interior so that
/// backend-dependent blending at the subject boundary does not affect the color comparison.
auto showsQuadrants(const Image &image, const Reference &reference) -> bool
{
    if (image.pixelCount() == 0 || image.width != reference.removed.width || image.height != reference.removed.height)
    {
        return false;
    }
    constexpr std::array<std::array<int, 3>, 4> kColors{{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};
    const std::uint32_t middleX = image.width / 2;
    const std::uint32_t middleY = image.height / 2;
    std::size_t backgrounds = 0;
    for (std::uint32_t y = 0; y < image.height; ++y)
    {
        for (std::uint32_t x = 0; x < image.width; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * image.width + x;
            if (!reference.background[i] || std::abs(static_cast<int>(x) - static_cast<int>(middleX)) <= 2 ||
                std::abs(static_cast<int>(y) - static_cast<int>(middleY)) <= 2)
            {
                continue;
            }
            if (image.rgba[i * 4 + 3] != 255)
            {
                return false;
            }
            if (!reference.interiorBackground[i])
            {
                continue;
            }
            ++backgrounds;
            const std::array<int, 3> &color = kColors[(y < middleY ? 0 : 2) + (x < middleX ? 0 : 1)];
            for (std::size_t c = 0; c < 3; ++c)
            {
                if (std::abs(image.rgba[i * 4 + c] - color[c]) > 2)
                {
                    return false;
                }
            }
        }
    }
    return backgrounds > image.pixelCount() / 10;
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

// MARK: SP-01022 Background image

TEST_CASE("SP-01022.1 The image is drawn behind the person at the size of the target")
{
    const Reference reference = makeReference();
    const Scene scene(kPortrait, {replaced()});
    CHECK(scene.width() == 1280);
    CHECK(scene.height() == 720);
    CHECK(countLogLines(pipelineCreatedLine(1280, 720)) >= 1);
    CHECK(eventually([&] { return showsQuadrants(scene.capture(), reference); }));
}

TEST_CASE("SP-01022.2 The image follows a preceding scale filter")
{
    const FilterSpec scale{"scale_filter", R"({"resolution": "640x360"})"};
    const Reference reference = makeReference({scale});
    const Scene scene(kPortrait, {scale, replaced()});
    CHECK(scene.width() == 640);
    CHECK(scene.height() == 360);
    CHECK(countLogLines(pipelineCreatedLine(640, 360)) >= 1);
    CHECK(eventually([&] { return showsQuadrants(scene.capture(), reference); }));
}

TEST_CASE("SP-01022.3 An image that cannot be loaded leaves the background removed")
{
    const Reference reference = makeReference();
    const TemporaryFile textFile(".png");
    std::ofstream(textFile.path()) << "This is not an image.\n";

    for (const std::string &path : {std::string(), testDataFile("does-not-exist.png"), textFile.path().string()})
    {
        CAPTURE(path);
        Scene scene(kPortrait, {{kBackgroundRemovalId, "{}"}});
        clearLog();
        scene.update(scene.backgroundRemoval(), replacement(path));
        CHECK(scene.width() == 1280);
        CHECK(scene.height() == 720);
        CHECK(eventually(loggedLoadFailure));
        CHECK(maxDifference(scene.capture(), reference.removed) <= 1);
    }
}

TEST_CASE("SP-01022.4 Changing the image does not recreate the pipeline")
{
    const Reference reference = makeReference();
    Scene scene(kPortrait, {replaced()});
    REQUIRE(eventually([&] { return showsQuadrants(scene.capture(), reference); }));
    clearLog();
    scene.update(scene.backgroundRemoval(), replacement(kPortrait));
    CHECK(eventually([&] {
        const Image image = scene.capture();
        return !showsQuadrants(image, reference) && opaque(image);
    }));
    CHECK(countLogLines(pipelineCreatedLine(1280, 720)) == 0);
}

TEST_CASE("SP-01022.5 A changed file is loaded again")
{
    const Reference reference = makeReference();
    const TemporaryFile copy(".png");
    std::filesystem::copy_file(kQuadrants, copy.path());
    Scene scene(kPortrait, {replaced(copy.path().string())});
    REQUIRE(eventually([&] { return showsQuadrants(scene.capture(), reference); }));

    // The modification time is compared in whole seconds (SP-00010), so it is moved past the one the
    // filter saw rather than waited for.
    const auto modified = std::filesystem::last_write_time(copy.path());
    std::filesystem::copy_file(kPortrait, copy.path(), std::filesystem::copy_options::overwrite_existing);
    std::filesystem::last_write_time(copy.path(), modified + std::chrono::seconds(2));
    CHECK(eventually([&] {
        const Image image = scene.capture();
        return !showsQuadrants(image, reference) && opaque(image);
    }));
}
