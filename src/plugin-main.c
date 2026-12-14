/*
 * SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PLUGIN_NAME
#define PLUGIN_NAME "obs-backgroundremoval"
#endif

#ifndef PLUGIN_VERSION
#define PLUGIN_VERSION "0.0.0"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef PLUGIN_PRIVATE
#ifdef _MSC_VER
#define PLUGIN_PRIVATE
#else
#define PLUGIN_PRIVATE __attribute__((visibility("hidden")))
#endif
#endif

#ifndef PLUGIN_PUBLIC
#ifdef _MSC_VER
#define PLUGIN_PUBLIC __declspec(dllexport)
#else
#define PLUGIN_PUBLIC __attribute__((visibility("default")))
#endif
#endif

typedef struct obs_module obs_module_t;

extern void blog(int log_level, const char *format, ...);

#define obs_log_info(log_level, format, ...) blog(300, "[" PLUGIN_NAME "] " format, ##__VA_ARGS__)

// MARK: - Plugin

bool pluginloader_load(void);
void pluginloader_post_load(void);
void pluginloader_unload(void);
const char *pluginloader_get_name(void);
const char *pluginloader_get_description(void);
const char *pluginloader_get_author(void);
void pluginloader_set_locale(const char *locale);
void pluginloader_free_locale(void);
bool pluginloader_get_string(const char *lookup_string, const char **translated_string);

// MARK: - Module globals

static obs_module_t *g_obs_module_pointer = NULL;

// MARK: - Module

PLUGIN_PUBLIC void obs_module_set_pointer(obs_module_t *module)
{
    g_obs_module_pointer = module;
}

PLUGIN_PRIVATE obs_module_t *obs_current_module(void)
{
    return g_obs_module_pointer;
}

PLUGIN_PUBLIC uint32_t obs_module_ver(void)
{
#if defined(__APPLE__)
    return (32u << 24) | (2u << 16) | 2u; /* 32.2.2 */
#elif defined(_WIN32)
    return (30u << 24) | (2u << 16) | 3u; /* 30.2.3 */
#else
    return (30u << 24) | (0u << 16) | 2u; /* 30.0.2 */
#endif
}

// MARK: - Lifecycle

PLUGIN_PUBLIC bool obs_module_load(void)
{
    if (pluginloader_load())
    {
        obs_log_info(LOG_INFO, "plugin loaded successfully (version " PLUGIN_VERSION ")");
        return true;
    }
    else
    {
        return false;
    }
}

PLUGIN_PUBLIC void obs_module_post_load(void)
{
    pluginloader_post_load();
}

PLUGIN_PUBLIC void obs_module_unload(void)
{
    pluginloader_unload();
}

// MARK: - Module information

PLUGIN_PUBLIC const char *obs_module_name(void)
{
    return pluginloader_get_name();
}

PLUGIN_PUBLIC const char *obs_module_description(void)
{
    return pluginloader_get_description();
}

PLUGIN_PUBLIC const char *obs_module_author(void)
{
    return pluginloader_get_author();
}

// MARK: Locale

PLUGIN_PUBLIC void obs_module_set_locale(const char *locale)
{
    pluginloader_set_locale(locale);
}

PLUGIN_PUBLIC void obs_module_free_locale(void)
{
    pluginloader_free_locale();
}

PLUGIN_PUBLIC bool obs_module_get_string(const char *lookup_string, const char **translated_string)
{
    return pluginloader_get_string(lookup_string, translated_string);
}
