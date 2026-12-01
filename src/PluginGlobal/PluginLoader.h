// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

bool pluginloader_load(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

void pluginloader_post_load(void)
#ifdef __cplusplus
    noexcept
#endif
    ;
void pluginloader_unload(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

const char *pluginloader_get_name(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

const char *pluginloader_get_description(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

const char *pluginloader_get_author(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

void pluginloader_set_locale(const char *locale)
#ifdef __cplusplus
    noexcept
#endif
    ;

void pluginloader_free_locale(void)
#ifdef __cplusplus
    noexcept
#endif
    ;

bool pluginloader_get_string(const char *lookup_string, const char **translated_string)
#ifdef __cplusplus
    noexcept
#endif
    ;

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus

#include <optional>

#include <PluginGlobal/SemVer.hpp>

// Starts fetching the remote latest version once per session, unless the user has turned update checks off.
void PluginLoaderFetchRemoteLatestVersionAsync() noexcept;

// The remote latest version, or nothing until it has been fetched.
std::optional<PluginGlobal::SemVer> PluginLoaderGetRemoteLatestVersion() noexcept;

#endif
