// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#ifdef __cplusplus

extern "C" bool pluginloader_load(void) noexcept;
extern "C" void pluginloader_post_load(void) noexcept;
extern "C" void pluginloader_unload(void) noexcept;
extern "C" const char *pluginloader_get_name(void) noexcept;
extern "C" const char *pluginloader_get_description(void) noexcept;
extern "C" const char *pluginloader_get_author(void) noexcept;
extern "C" void pluginloader_set_locale(const char *locale) noexcept;
extern "C" void pluginloader_free_locale(void) noexcept;
extern "C" bool pluginloader_get_string(const char *lookup_string, const char **translated_string) noexcept;

namespace PluginGlobal
{

// Starts fetching the remote latest version once per session, unless the user has turned update checks off.
void fetchRemoteLatestVersionAsync() noexcept;

} // namespace PluginGlobal

#else // __cplusplus

#include <stdbool.h>

bool pluginloader_load(void);
void pluginloader_post_load(void);
void pluginloader_unload(void);
const char *pluginloader_get_name(void);
const char *pluginloader_get_description(void);
const char *pluginloader_get_author(void);
void pluginloader_set_locale(const char *locale);
void pluginloader_free_locale(void);
bool pluginloader_get_string(const char *lookup_string, const char **translated_string);

#endif // __cplusplus
