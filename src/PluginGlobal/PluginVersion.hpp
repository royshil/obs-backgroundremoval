// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <compare>

#include <plugin-support.h>

#include "SemVer.hpp"

namespace PluginGlobal
{

constexpr SemVer currentVersion() noexcept
{
    return SemVer{PLUGIN_VERSION};
}

// SemVer parses and compares as a constant expression on every compiler that builds the plugin, MSVC,
// GCC and Clang alike, so a PLUGIN_VERSION that is not a semantic version fails the build (SP-01021).
static_assert(currentVersion().isValid(), "PLUGIN_VERSION is not a semantic version");
static_assert(currentVersion() == currentVersion());
static_assert((currentVersion() <=> SemVer{}) == std::partial_ordering::unordered);
static_assert(SemVer{"1.0.0-alpha"} < SemVer{"1.0.0-alpha.1"} && SemVer{"1.0.0-rc.1"} < SemVer{"1.0.0"});

#ifdef PLUGIN_ENABLE_UPDATE_CHECKER

// Fetches the latest version from PLUGIN_LATEST_VERSION_URL and stores it. Blocks until the request ends, so it is
// called off the graphics and UI threads. Returns false, and keeps the stored version, when the fetch fails.
bool fetchLatestRemoteVersion() noexcept;

// The version that the last successful fetch stored, or a version that is not valid until one has.
SemVer latestRemoteVersion() noexcept;

// Forgets the stored version, so that none is kept after pluginloader_unload (SP-00015).
void clearLatestRemoteVersion() noexcept;

#else // PLUGIN_ENABLE_UPDATE_CHECKER

inline bool fetchLatestRemoteVersion() noexcept
{
    // No-op when update checker is disabled
    return true;
}

inline SemVer latestRemoteVersion() noexcept
{
    return SemVer{};
}

inline void clearLatestRemoteVersion() noexcept
{
    // No-op when update checker is disabled
}

#endif // PLUGIN_ENABLE_UPDATE_CHECKER

} // namespace PluginGlobal
