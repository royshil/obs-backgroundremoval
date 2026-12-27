// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01034: the startup decision, on a config directory of the plugin without the OBS core.

#include <doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <stdexcept>
#include <string>

#include <obs-module.h>
#include <util/base.h>
#include <util/bmem.h>

#include <PluginGlobal/StartupWait.hpp>
#include <PluginGlobal/UpdateConfig.hpp>
#include <plugin-support.h>

namespace fs = std::filesystem;
using PluginGlobal::UpdateConfig::decideStartup;
using PluginGlobal::UpdateConfig::StartupAction;

namespace
{

/// The config directory that obs_module_get_config_path() below gives the plugin.
fs::path configDirectory;

/// A config directory of the plugin in the temporary folder that is removed with it.
class PluginConfig final
{
  public:
    PluginConfig()
    {
        configDirectory =
            fs::temp_directory_path() / ("obs-backgroundremoval-startup-" +
                                         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(configDirectory);
    }

    ~PluginConfig()
    {
        std::error_code error;
        fs::remove_all(configDirectory, error);
    }

    PluginConfig(const PluginConfig &) = delete;
    auto operator=(const PluginConfig &) -> PluginConfig & = delete;

    [[nodiscard]] auto updateIni() const -> fs::path
    {
        return configDirectory / "update.ini";
    }

    [[nodiscard]] auto noStartupDialog() const -> fs::path
    {
        return configDirectory / "NO_STARTUP_DIALOG.txt";
    }
};

void writeFile(const fs::path &path, const std::string &text)
{
    std::ofstream(path, std::ios::binary) << text;
}

auto readFile(const fs::path &path) -> std::string
{
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

} // namespace

// These take the place of the functions of libobs and of plugin-main.c, which need a loaded module.

obs_module_t *obs_current_module(void)
{
    return nullptr;
}

char *obs_module_get_config_path(obs_module_t *, const char *file)
{
    return bstrdup((configDirectory / file).string().c_str());
}

// MARK: SP-01034 Startup decision

TEST_CASE("SP-01034.1 An update sets a missing check_for_updates to true")
{
    const PluginConfig config;
    writeFile(config.updateIni(), "[update]\nversion=0.0.1\n");
    CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::ShowDialog);
    const std::string text = readFile(config.updateIni());
    CAPTURE(text);
    CHECK(text.find("version=" PLUGIN_VERSION) != std::string::npos);
    CHECK(text.find("check_for_updates=true") != std::string::npos);
}

TEST_CASE("SP-01034.2 A stored version that is not less declines")
{
    for (const std::string version : {PLUGIN_VERSION, "99.0.0", "not-a-semantic-version"})
    {
        CAPTURE(version);
        const PluginConfig config;
        const std::string text = "[update]\nversion=" + version + "\ncheck_for_updates=true\n";
        writeFile(config.updateIni(), text);
        CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::FetchLatestVersion);
        CHECK(readFile(config.updateIni()) == text);
    }
}

TEST_CASE("SP-01034.3 An invalid update.ini declines")
{
    for (const std::string text : {"", "[other]\nversion=0.0.1\n"})
    {
        CAPTURE(text);
        const PluginConfig config;
        writeFile(config.updateIni(), text);
        CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::None);
        CHECK(fs::exists(config.updateIni()));
        CHECK(readFile(config.updateIni()) == text);
    }

    const PluginConfig config;
    fs::create_directory(config.updateIni());
    CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::None);
    CHECK(fs::is_directory(config.updateIni()));
}

TEST_CASE("SP-01034.4 A config directory that cannot be written gives up")
{
    // A file in its place fails for every user, while root may write to a directory of any mode.
    const PluginConfig config;
    fs::remove(configDirectory);
    writeFile(configDirectory, "kept");
    CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::None);
    CHECK(readFile(configDirectory) == "kept");
}

TEST_CASE("SP-01034.5 NO_STARTUP_DIALOG.txt turns the dialog off")
{
    for (const bool directory : {false, true})
    {
        CAPTURE(directory);
        const PluginConfig config;
        if (directory)
        {
            fs::create_directory(config.noStartupDialog());
        }
        else
        {
            writeFile(config.noStartupDialog(), "");
        }
        CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::None);
        CHECK_FALSE(fs::exists(config.updateIni()));
    }
}

TEST_CASE("SP-01034.6 No fetch is made without check_for_updates true")
{
    for (const std::string check : {"check_for_updates=false\n", ""})
    {
        CAPTURE(check);
        const PluginConfig config;
        writeFile(config.updateIni(), "[update]\nversion=" PLUGIN_VERSION "\n" + check);
        CHECK(decideStartup(PLUGIN_VERSION) == StartupAction::None);
    }
}

TEST_CASE("SP-01034.7 Startup wait allocation failure suppresses fallback and logging")
{
    int logs = 0;
    int fallbacks = 0;
    base_set_log_handler([](int, const char *, va_list, void *data) { ++*static_cast<int *>(data); }, &logs);

    const auto fallback = [&]() noexcept { ++fallbacks; };
    PluginGlobal::runStartupWait("Wait failed", []() -> bool { throw std::bad_alloc(); }, fallback);
    const int allocationFailureLogs = logs;
    const int allocationFailureFallbacks = fallbacks;
    PluginGlobal::runStartupWait("Wait failed", []() -> bool { throw std::runtime_error("Failed"); }, fallback);
    base_set_log_handler(nullptr, nullptr);

    CHECK(allocationFailureLogs == 0);
    CHECK(allocationFailureFallbacks == 0);
    CHECK(logs == 1);
    CHECK(fallbacks == 1);
}
