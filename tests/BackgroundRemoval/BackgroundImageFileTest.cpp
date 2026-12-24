// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01036: the file of the background image, decoded by libobs without the OBS core.

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <util/base.h>

#include <BackgroundRemoval/BackgroundImage/BackgroundImageFile.hpp>
#include <BackgroundRemoval/FilterContext.hpp>

#ifndef TEST_DATA_DIR
#error TEST_DATA_DIR must be defined by the build system
#endif

namespace fs = std::filesystem;
using BackgroundRemoval::BackgroundImageFile;
using BackgroundRemoval::DecodedImage;

namespace
{

/// Collects what is logged while it lives.
class LogCapture final
{
  public:
    LogCapture()
    {
        base_set_log_handler(&LogCapture::handle, this);
    }

    ~LogCapture()
    {
        // Restores the default handler of libobs.
        base_set_log_handler(nullptr, nullptr);
    }

    LogCapture(const LogCapture &) = delete;
    auto operator=(const LogCapture &) -> LogCapture & = delete;

    [[nodiscard]] auto loadFailures() const -> std::ptrdiff_t
    {
        return std::count_if(lines_.begin(), lines_.end(), [](const std::string &line) {
            return line.starts_with("[obs-backgroundremoval] The background image could not be loaded");
        });
    }

  private:
    static void handle(int, const char *format, va_list arguments, void *param)
    {
        char line[4096];
        std::vsnprintf(line, sizeof(line), format, arguments);
        static_cast<LogCapture *>(param)->lines_.emplace_back(line);
    }

    std::vector<std::string> lines_;
};

/// A path in the temporary folder whose file is removed with it.
class TemporaryFile final
{
  public:
    TemporaryFile()
        : path_(fs::temp_directory_path() /
                ("obs-backgroundremoval-image-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".png"))
    {
    }

    ~TemporaryFile()
    {
        std::error_code error;
        fs::remove(path_, error);
    }

    TemporaryFile(const TemporaryFile &) = delete;
    auto operator=(const TemporaryFile &) -> TemporaryFile & = delete;

    [[nodiscard]] auto path() const -> const fs::path &
    {
        return path_;
    }

  private:
    fs::path path_;
};

} // namespace

// MARK: SP-01036 Background image file

TEST_CASE("SP-01036.1 An image that cannot be loaded is logged once and gives no image")
{
    SUBCASE("no image is chosen")
    {
        const std::unique_ptr<obs_data_t, decltype(&obs_data_release)> settings(
            obs_data_create_from_json(R"({"v2_ReplaceBg": true, "v2_BgImagePath": ""})"), obs_data_release);
        REQUIRE(settings != nullptr);
        const LogCapture log;
        void *const filter = BackgroundRemoval::create(settings.get(), nullptr);
        REQUIRE(filter != nullptr);
        BackgroundRemoval::destroy(filter);
        CHECK(log.loadFailures() == 1);
    }

    SUBCASE("the file cannot be decoded")
    {
        const TemporaryFile text;
        const TemporaryFile missing;
        std::ofstream(text.path()) << "This is not an image.\n";
        for (const fs::path &path : {missing.path(), text.path()})
        {
            CAPTURE(path.string());
            const LogCapture log;
            BackgroundImageFile file;
            REQUIRE(file.setPath(path.string()));
            CHECK_FALSE(file.tick(0.0F).has_value());
            CHECK_FALSE(file.tick(1.0F).has_value());
            CHECK(log.loadFailures() == 1);
        }
    }
}

TEST_CASE("SP-01036.2 A changed file is loaded again")
{
    const TemporaryFile copy;
    fs::copy_file(TEST_DATA_DIR "/quadrants-1280x720.png", copy.path());
    BackgroundImageFile file;
    REQUIRE(file.setPath(copy.path().string()));
    const std::optional<DecodedImage> first = file.tick(0.0F);
    REQUIRE(first.has_value());
    CHECK(first->width == 1280);
    CHECK(first->height == 720);
    CHECK_FALSE(file.tick(1.0F).has_value());

    // The modification time is compared in whole seconds (SP-00010).
    const auto modified = fs::last_write_time(copy.path());
    fs::copy_file(TEST_DATA_DIR "/quadrants-640x640.png", copy.path(), fs::copy_options::overwrite_existing);
    fs::last_write_time(copy.path(), modified + std::chrono::seconds(2));
    CHECK_FALSE(file.tick(0.5F).has_value());
    const std::optional<DecodedImage> second = file.tick(0.5F);
    REQUIRE(second.has_value());
    CHECK(second->width == 640);
    CHECK(second->height == 640);
    CHECK_FALSE(file.tick(1.0F).has_value());
}
