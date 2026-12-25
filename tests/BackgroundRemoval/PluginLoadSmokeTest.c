// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <obs.h>

#include <stdio.h>
#include <string.h>

static bool load_plugin(void)
{
    obs_module_t *module = NULL;
    const int result = obs_open_module(&module, PLUGIN_FILE, PLUGIN_DATA_DIR);
    if (result != MODULE_SUCCESS)
    {
        fprintf(stderr, "obs_open_module failed for %s (%d)\n", PLUGIN_FILE, result);
        return false;
    }
    if (!obs_init_module(module))
    {
        fprintf(stderr, "obs_init_module failed for %s\n", PLUGIN_FILE);
        return false;
    }

    const char *id = NULL;
    for (size_t index = 0; obs_enum_filter_types(index, &id); ++index)
    {
        if (strcmp(id, "background_removal") == 0)
            return true;
    }
    fputs("The background_removal filter was not registered\n", stderr);
    return false;
}

int main(void)
{
    if (!obs_startup("en-US", NULL, NULL))
    {
        fputs("obs_startup failed\n", stderr);
        return 1;
    }

    const bool loaded = load_plugin();
    obs_shutdown();
    return loaded ? 0 : 1;
}
