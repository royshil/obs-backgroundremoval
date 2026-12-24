// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string_view>

// Reads and writes update.ini in the config directory of the plugin, as docs/specs/SP-00018 requires: the version
// that the startup procedure last committed, and whether update checks are enabled.
namespace PluginGlobal::UpdateConfig
{

// What the startup procedure does next.
enum class StartupAction
{
    ShowDialog,
    FetchLatestVersion,
    None,
};

// Decides the startup of version. The dialog is shown only when NO_STARTUP_DIALOG.txt is absent and this is certainly
// the first startup after an install or an update, which has been committed to update.ini. Otherwise the latest version
// is fetched if update checks are enabled.
[[nodiscard]] StartupAction decideStartup(std::string_view version) noexcept;

// Commits the setting of update checks, keeping the stored version. Returns false when it was not committed.
[[nodiscard]] bool setCheckForUpdates(bool enabled) noexcept;

// Whether update.ini opens and states check_for_updates as true.
[[nodiscard]] bool checkForUpdatesEnabled() noexcept;

} // namespace PluginGlobal::UpdateConfig
