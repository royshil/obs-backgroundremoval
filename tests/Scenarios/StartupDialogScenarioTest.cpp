// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-02002: the startup dialog, checked by starting OBS Studio with a prepared config directory and
// reading what it logs and what the plugin writes to update.ini. Linux only: OBS Studio takes its
// config directory from XDG_CONFIG_HOME there.

#include <doctest.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef OBS_EXECUTABLE
#error OBS_EXECUTABLE must be defined by the build system
#endif
#ifndef PLUGIN_FILE
#error PLUGIN_FILE must be defined by the build system
#endif
#ifndef PLUGIN_DATA_DIR
#error PLUGIN_DATA_DIR must be defined by the build system
#endif
#ifndef PLUGIN_VERSION
#error PLUGIN_VERSION must be defined by the build system
#endif

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace
{

constexpr const char *kShown = "[obs-backgroundremoval] The About dialog is shown on startup";
constexpr const char *kNotShown = "[obs-backgroundremoval] The About dialog is not shown on startup";
constexpr const char *kFetch = "[obs-backgroundremoval] Fetching the latest version";

auto readFile(const fs::path &path) -> std::optional<std::string>
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        return std::nullopt;
    }
    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

void writeFile(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

/// The keys of the section [update], as config_open reads them, without quotes or comments.
auto updateSection(const std::string &text) -> std::map<std::string, std::string>
{
    std::map<std::string, std::string> keys;
    std::istringstream lines(text);
    std::string line;
    bool inUpdate = false;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.starts_with('['))
        {
            inUpdate = line == "[update]";
        }
        else if (const auto equals = line.find('='); inUpdate && equals != std::string::npos)
        {
            keys[line.substr(0, equals)] = line.substr(equals + 1);
        }
    }
    return keys;
}

/// What a file of update.ini or NO_STARTUP_DIALOG.txt was: missing, a directory, or its bytes.
auto snapshot(const fs::path &path) -> std::string
{
    if (!fs::exists(path))
    {
        return "<missing>";
    }
    if (fs::is_directory(path))
    {
        return "<directory>";
    }
    return readFile(path).value_or("<unreadable>");
}

/// A config directory of OBS Studio with a profile, without the first-run wizard, and with the
/// plugin installed as a user plugin, in a temporary directory of its own.
class ObsConfig final
{
  public:
    ObsConfig()
        : root_(fs::temp_directory_path() /
                ("obs-backgroundremoval-scenario-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        const fs::path obs = obsDirectory();
        // OBS Studio 31 and later read user.ini, and OBS Studio 30 reads global.ini.
        for (const char *const file : {"user.ini", "global.ini"})
        {
            writeFile(obs / file, "[General]\nFirstRun=true\nLanguage=en-US\nConfirmOnExit=false\n\n"
                                  "[Basic]\nProfile=Scenario\nProfileDir=Scenario\n");
        }
        writeFile(obs / "basic/profiles/Scenario/basic.ini",
                  "[General]\nName=Scenario\n\n[Video]\nBaseCX=1280\nBaseCY=720\nOutputCX=1280\nOutputCY=720\n"
                  "FPSType=0\nFPSCommon=30\n");
        const fs::path plugin = obs / "plugins/obs-backgroundremoval";
        fs::create_directories(plugin / "bin/64bit");
        fs::copy_file(PLUGIN_FILE, plugin / "bin/64bit/obs-backgroundremoval.so");
        fs::copy(PLUGIN_DATA_DIR, plugin / "data", fs::copy_options::recursive);
    }

    ~ObsConfig()
    {
        std::error_code error;
        fs::permissions(pluginConfig(), fs::perms::owner_all, fs::perm_options::add, error);
        fs::remove_all(root_, error);
    }

    ObsConfig(const ObsConfig &) = delete;
    auto operator=(const ObsConfig &) -> ObsConfig & = delete;

    [[nodiscard]] auto obsDirectory() const -> fs::path
    {
        return root_ / "config/obs-studio";
    }
    [[nodiscard]] auto pluginConfig() const -> fs::path
    {
        return obsDirectory() / "plugin_config/obs-backgroundremoval";
    }
    [[nodiscard]] auto updateIni() const -> fs::path
    {
        return pluginConfig() / "update.ini";
    }
    [[nodiscard]] auto noStartupDialog() const -> fs::path
    {
        return pluginConfig() / "NO_STARTUP_DIALOG.txt";
    }

    /// Starts OBS Studio, waits until the startup procedure of the plugin has ended and a fetch has
    /// had time to start, stops OBS Studio, and returns what it logged until then. What it logs while
    /// it quits is left out: quitting closes the About dialog, which starts a fetch of its own.
    auto runObs() -> std::string
    {
        const fs::path output = root_ / ("obs-" + std::to_string(runs_++) + ".log");
        // The log files of earlier runs in this config directory are left out.
        const std::set<fs::path> earlierLogs = filesOf(obsDirectory() / "logs");
        const auto runLog = [&] {
            std::string text = readFile(output).value_or("");
            for (const fs::path &file : filesOf(obsDirectory() / "logs"))
            {
                if (!earlierLogs.contains(file))
                {
                    text += readFile(file).value_or("");
                }
            }
            return text;
        };
        const pid_t pid = fork();
        REQUIRE(pid >= 0);
        if (pid == 0)
        {
            const int fd = open(output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0 || dup2(fd, STDERR_FILENO) < 0)
            {
                _exit(126);
            }
            setenv("XDG_CONFIG_HOME", (root_ / "config").c_str(), 1);
            setenv("LANG", "C.UTF-8", 1);
            execl(OBS_EXECUTABLE, OBS_EXECUTABLE, "--multi", "--disable-shutdown-check",
                  "--disable-missing-files-check", static_cast<char *>(nullptr));
            _exit(127);
        }

        const auto deadline = std::chrono::steady_clock::now() + 120s;
        std::optional<std::chrono::steady_clock::time_point> ended;
        bool exited = false;
        int status = 0;
        std::string log;
        while (std::chrono::steady_clock::now() < deadline)
        {
            log = runLog();
            if (!ended && (log.find(kShown) != std::string::npos || log.find(kNotShown) != std::string::npos))
            {
                ended = std::chrono::steady_clock::now();
            }
            // A fetch starts right after the procedure ends, so a few seconds show whether it does.
            if (ended && (log.find(kFetch) != std::string::npos || std::chrono::steady_clock::now() > *ended + 5s))
            {
                break;
            }
            if (waitpid(pid, &status, WNOHANG) == pid)
            {
                exited = true;
                log = runLog();
                break;
            }
            std::this_thread::sleep_for(100ms);
        }

        if (!exited)
        {
            kill(pid, SIGTERM);
            const auto stopDeadline = std::chrono::steady_clock::now() + 15s;
            while (waitpid(pid, &status, WNOHANG) != pid)
            {
                if (std::chrono::steady_clock::now() > stopDeadline)
                {
                    kill(pid, SIGKILL);
                    waitpid(pid, &status, 0);
                    break;
                }
                std::this_thread::sleep_for(100ms);
            }
        }

        INFO("OBS Studio ", std::string(exited ? "exited by itself" : "was stopped"), ", ",
             WIFSIGNALED(status) ? "by signal " + std::to_string(WTERMSIG(status))
                                 : "with status " + std::to_string(WEXITSTATUS(status)),
             ". Its output and logs until then:\n", log, "\nCrash reports:\n", crashReports(), "\nOutput:\n",
             readFile(output).value_or(""));
        REQUIRE((log.find(kShown) != std::string::npos || log.find(kNotShown) != std::string::npos));
        return log;
    }

  private:
    [[nodiscard]] auto crashReports() const -> std::string
    {
        std::string text;
        for (const fs::path &file : filesOf(obsDirectory() / "crashes"))
        {
            text += readFile(file).value_or("");
        }
        return text;
    }
    [[nodiscard]] static auto filesOf(const fs::path &directory) -> std::set<fs::path>
    {
        std::set<fs::path> files;
        std::error_code error;
        for (const auto &entry : fs::directory_iterator(directory, error))
        {
            files.insert(entry.path());
        }
        return files;
    }

    fs::path root_;
    int runs_ = 0;
};

auto contains(const std::string &log, const char *line) -> bool
{
    return log.find(line) != std::string::npos;
}

auto storedKeys(const ObsConfig &config) -> std::map<std::string, std::string>
{
    return updateSection(readFile(config.updateIni()).value_or(""));
}

} // namespace

// MARK: SP-02002 Startup dialog

TEST_CASE("SP-02002.1 The first startup after an install shows the dialog")
{
    ObsConfig config;
    const std::string log = config.runObs();
    CHECK(contains(log, kShown));
    const auto keys = storedKeys(config);
    CHECK(keys.at("version") == PLUGIN_VERSION);
    CHECK(keys.at("check_for_updates") == "true");
    CHECK_FALSE(contains(log, kFetch));
}

TEST_CASE("SP-02002.2 The first startup after an update shows the dialog and keeps the other keys")
{
    ObsConfig config;
    writeFile(config.updateIni(), "[update]\nversion=0.0.1\ncheck_for_updates=false\nother=kept\n");
    const std::string log = config.runObs();
    CHECK(contains(log, kShown));
    const auto keys = storedKeys(config);
    CHECK(keys.at("version") == PLUGIN_VERSION);
    CHECK(keys.at("check_for_updates") == "false");
    CHECK(keys.at("other") == "kept");
}

TEST_CASE("SP-02002.3 An update sets a missing check_for_updates to true")
{
    ObsConfig config;
    writeFile(config.updateIni(), "[update]\nversion=0.0.1\n");
    const std::string log = config.runObs();
    CHECK(contains(log, kShown));
    const auto keys = storedKeys(config);
    CHECK(keys.at("version") == PLUGIN_VERSION);
    CHECK(keys.at("check_for_updates") == "true");
}

TEST_CASE("SP-02002.4 A stored version that is not less declines")
{
    for (const std::string &version :
         {std::string(PLUGIN_VERSION), std::string("99.0.0"), std::string("not-a-semantic-version")})
    {
        CAPTURE(version);
        ObsConfig config;
        writeFile(config.updateIni(), "[update]\nversion=" + version + "\ncheck_for_updates=true\n");
        const std::string before = snapshot(config.updateIni());
        const std::string log = config.runObs();
        CHECK(contains(log, kNotShown));
        CHECK(snapshot(config.updateIni()) == before);
        CHECK(contains(log, kFetch));
    }
}

TEST_CASE("SP-02002.5 An invalid update.ini declines")
{
    for (const std::string invalid : {"an empty file", "a file without the section [update]", "a directory"})
    {
        CAPTURE(invalid);
        ObsConfig config;
        if (invalid == "a directory")
        {
            fs::create_directories(config.updateIni());
        }
        else
        {
            writeFile(config.updateIni(), invalid == "an empty file" ? "" : "[other]\nversion=0.0.1\n");
        }
        const std::string before = snapshot(config.updateIni());
        const std::string log = config.runObs();
        CHECK(contains(log, kNotShown));
        CHECK(snapshot(config.updateIni()) == before);
        CHECK_FALSE(contains(log, kFetch));
    }
}

TEST_CASE("SP-02002.6 The next startup declines")
{
    ObsConfig config;
    CHECK(contains(config.runObs(), kShown));
    const std::string log = config.runObs();
    CHECK(contains(log, kNotShown));
    CHECK(storedKeys(config).at("version") == PLUGIN_VERSION);
}

TEST_CASE("SP-02002.7 A config directory that cannot be written gives up")
{
    if (geteuid() == 0)
    {
        MESSAGE("Not checked as root, which may write to any directory");
        return;
    }
    ObsConfig config;
    fs::create_directories(config.pluginConfig());
    fs::permissions(config.pluginConfig(), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    const std::string log = config.runObs();
    CHECK(contains(log, kNotShown));
    CHECK_FALSE(fs::exists(config.updateIni()));
}

TEST_CASE("SP-02002.8 NO_STARTUP_DIALOG.txt turns the dialog off")
{
    for (const bool directory : {false, true})
    {
        CAPTURE(directory);
        ObsConfig config;
        if (directory)
        {
            fs::create_directories(config.noStartupDialog());
        }
        else
        {
            writeFile(config.noStartupDialog(), "");
        }
        const std::string log = config.runObs();
        CHECK(contains(log, kNotShown));
        CHECK_FALSE(fs::exists(config.updateIni()));
    }
}

TEST_CASE("SP-02002.9 No fetch is made without check_for_updates true")
{
    for (const std::string &check : {std::string("check_for_updates=false\n"), std::string()})
    {
        CAPTURE(check);
        ObsConfig config;
        writeFile(config.updateIni(), std::string("[update]\nversion=") + PLUGIN_VERSION + "\n" + check);
        const std::string log = config.runObs();
        CHECK(contains(log, kNotShown));
        CHECK_FALSE(contains(log, kFetch));
    }
}
