// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginLoader.h"

#include <exception>
#include <mutex>
#include <new>
#include <optional>

#ifdef PLUGIN_ENABLE_UPDATE_CHECKER
#include <thread>
#endif

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <BackgroundRemoval/FilterContext.hpp>
#include <PluginGlobal/PluginVersion.hpp>
#include <PluginGlobal/UpdateConfig.hpp>
#include <PluginLocale/PluginLocale.hpp>
#include <UI/AboutDialogIntegration.hpp>
#include <plugin-support.h>

namespace
{

#ifdef PLUGIN_ENABLE_UPDATE_CHECKER

struct StartupThread
{
    std::thread thread_;

    StartupThread() : thread_([]() noexcept { PluginGlobal::fetchLatestRemoteVersion(); })
    {
    }

    StartupThread(const StartupThread &) = delete;
    StartupThread &operator=(const StartupThread &) = delete;

    ~StartupThread() noexcept
    {
        if (thread_.joinable())
        {
            thread_.join();
        }
    }
};

#else // PLUGIN_ENABLE_UPDATE_CHECKER

struct StartupThread
{
};

#endif // PLUGIN_ENABLE_UPDATE_CHECKER

constinit std::mutex g_startupThreadMutex;
constinit std::optional<StartupThread> g_startupThread;

// Waits for the fetch in progress, so that it does not outlive libobs.
void joinStartupThread() noexcept
{
    try
    {
        std::lock_guard lock(g_startupThreadMutex);
        g_startupThread.reset();
    }
    catch (const std::bad_alloc &)
    {
    }
    catch (const std::exception &exception)
    {
        obs_log_warning("Failed to join the startup thread: %s", exception.what());
    }
}

void showStartupDialogHandler(enum obs_frontend_event event, void *) noexcept;

bool setStartupCallbackRegistration(bool registered)
{
    static std::mutex mutex;
    static bool isRegistered = false;
    const std::lock_guard lock(mutex);

    if (isRegistered == registered)
    {
        return false;
    }

    if (registered)
    {
        obs_frontend_add_event_callback(showStartupDialogHandler, nullptr);
    }
    else
    {
        obs_frontend_remove_event_callback(showStartupDialogHandler, nullptr);
    }
    isRegistered = registered;
    return true;
}

// Runs once OBS has started and no modal dialog is open (docs/specs/SP-00018). The About dialog is shown only when
// NO_STARTUP_DIALOG.txt is absent and this is certainly the first startup after an install or an update, which has
// been committed to update.ini. Whenever the dialog is not shown, the remote latest version is fetched if update
// checks are enabled. When it is shown, the fetch waits until the user closes it, so that the user can turn update
// checks off before the first fetch. The outcome is logged, so that SP-02002 can check it.
void runStartupProcedure() noexcept
try
{
    const bool shown = !PluginGlobal::UpdateConfig::startupDialogDisabled() &&
                       PluginGlobal::UpdateConfig::commitPluginVersion(PLUGIN_VERSION) &&
                       AboutDialogIntegration::show();
    if (shown)
    {
        obs_log_info("The About dialog is shown on startup");
    }
    else
    {
        obs_log_info("The About dialog is not shown on startup");
        PluginGlobal::fetchRemoteLatestVersionAsync();
    }
}
catch (const std::bad_alloc &)
{
}
catch (const std::exception &exception)
{
    obs_log_warning("Failed to run the startup procedure: %s", exception.what());
}
catch (...)
{
    obs_log_warning("Failed to run the startup procedure: Unknown error");
}

// The OBS frontend calls this, so no exception may leave it.
void showStartupDialogHandler(enum obs_frontend_event event, void *) noexcept
{
    if (event != OBS_FRONTEND_EVENT_FINISHED_LOADING)
    {
        return;
    }

    try
    {
        // When the wait for modal dialogs cannot be set up, the startup procedure gives up, and only the fetch runs.
        if (setStartupCallbackRegistration(false) && !AboutDialogIntegration::runWhenNoModalDialog(runStartupProcedure))
        {
            PluginGlobal::fetchRemoteLatestVersionAsync();
        }
    }
    catch (const std::bad_alloc &)
    {
    }
    catch (const std::exception &exception)
    {
        obs_log_warning("Failed to schedule the startup procedure: %s", exception.what());
    }
    catch (...)
    {
        obs_log_warning("Failed to schedule the startup procedure: Unknown error");
    }
}

} // namespace

// Called from the OBS frontend and from Qt, so no exception may leave it. A fetch that cannot be started is skipped.
void PluginGlobal::fetchRemoteLatestVersionAsync() noexcept
try
{
    if (!PluginGlobal::UpdateConfig::checkForUpdatesEnabled())
    {
        return;
    }

    std::lock_guard lock(g_startupThreadMutex);
    if (!g_startupThread)
    {
        g_startupThread.emplace();
#ifdef PLUGIN_ENABLE_UPDATE_CHECKER
        obs_log_info("Fetching the latest version");
#endif
    }
}
catch (const std::bad_alloc &)
{
}
catch (const std::exception &exception)
{
    obs_log_warning("Failed to start fetching the remote latest version: %s", exception.what());
}
catch (...)
{
    obs_log_warning("Failed to start fetching the remote latest version: Unknown error");
}

// The functions below are called from C, so no exception may leave them.

extern "C"
{

bool pluginloader_load(void) noexcept
{
    obs_source_info br{};
    br.id = "background_removal";
    br.type = OBS_SOURCE_TYPE_FILTER;
    br.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
    br.get_name = BackgroundRemoval::getName;
    br.create = BackgroundRemoval::create;
    br.destroy = BackgroundRemoval::destroy;
    br.get_defaults = BackgroundRemoval::getDefaults;
    br.get_properties = BackgroundRemoval::getProperties;
    br.update = BackgroundRemoval::update;
    br.video_tick = BackgroundRemoval::videoTick;
    br.video_render = BackgroundRemoval::videoRender;
    obs_register_source(&br);
    return true;
}

// The startup procedure waits for OBS_FRONTEND_EVENT_FINISHED_LOADING, which OBS sends after every module has
// been loaded, and then for any modal dialog of OBS to close.
void pluginloader_post_load(void) noexcept
try
{
    setStartupCallbackRegistration(true);
}
catch (const std::bad_alloc &)
{
}
catch (const std::exception &exception)
{
    obs_log_warning("Exception occurred in pluginloader_post_load: %s", exception.what());
}
catch (...)
{
    obs_log_warning("Unknown exception occurred in pluginloader_post_load");
}

// libobs is still running here, so the frontend callback is removed and the fetch is joined before libobs
// shuts down, not when static objects are destroyed at exit.
void pluginloader_unload(void) noexcept
{
    try
    {
        setStartupCallbackRegistration(false);
    }
    catch (const std::bad_alloc &)
    {
    }
    catch (const std::exception &exception)
    {
        obs_log_warning("Failed to remove the startup callback: %s", exception.what());
    }
    catch (...)
    {
        obs_log_warning("Failed to remove the startup callback: Unknown error");
    }

    AboutDialogIntegration::cancelRunWhenNoModalDialog();
    joinStartupThread();
    PluginGlobal::clearLatestRemoteVersion();
}

const char *pluginloader_get_name(void) noexcept
{
    return "Background Removal";
}

const char *pluginloader_get_description(void) noexcept
{
    return "A plugin for OBS Studio that allows you to replace the background in portrait images and video, as well as enhance low-light scenes";
}

const char *pluginloader_get_author(void) noexcept
{
    return "Roy Shilkrot";
}

void pluginloader_set_locale(const char *locale) noexcept
{
    // libobs can pass a null pointer, which a std::string_view cannot hold.
    PluginLocale::setCurrentLocaleName(locale != nullptr ? locale : "");
}

void pluginloader_free_locale(void) noexcept
{
    PluginLocale::setCurrentLocaleName("");
}

bool pluginloader_get_string(const char *, const char **) noexcept
{
    // The plugin looks its strings up by tag, not by text, and gives none to other modules (SP-00014).
    return false;
}
}
