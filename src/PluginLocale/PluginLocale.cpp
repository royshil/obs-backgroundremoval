// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "PluginLocale.hpp"

#include <atomic>
#include <cstring>

namespace PluginLocale
{

namespace
{

struct NamedLocale
{
    const char *name;
    const BaseLocale &(*locale)() noexcept;
};

// The locales by the names that obs_module_set_locale passes. Add a locale only when it is complete (SP-00014).
constinit const NamedLocale kLocales[] = {
    {"en-US", &getEnUsLocale},
};

// The selected locale, or a null pointer for en-US.
constinit std::atomic<const BaseLocale *> g_currentLocale{nullptr};

} // namespace

const BaseLocale &currentLocale() noexcept
{
    const BaseLocale *const locale = g_currentLocale.load(std::memory_order_acquire);
    return locale ? *locale : getEnUsLocale();
}

void setLocale(const char *name) noexcept
{
    const BaseLocale *selected = nullptr;
    if (name)
    {
        for (const NamedLocale &entry : kLocales)
        {
            if (std::strcmp(entry.name, name) == 0)
            {
                selected = &entry.locale();
                break;
            }
        }
    }
    g_currentLocale.store(selected, std::memory_order_release);
}

void resetLocale() noexcept
{
    g_currentLocale.store(nullptr, std::memory_order_release);
}

} // namespace PluginLocale
