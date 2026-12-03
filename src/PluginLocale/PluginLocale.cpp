// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "PluginLocale.hpp"

#include <atomic>

namespace PluginLocale {

namespace {
std::atomic<const BaseLocale *> g_current;
} // namespace

void setCurrentLocaleName(std::string_view name) noexcept {
    if (name == "en-US") {
        g_current.store(&getEnUsLocale(), std::memory_order_release);
    } else {
        g_current.store(nullptr, std::memory_order_release);
    }
}

const BaseLocale &current() noexcept {
    // One load: a second one could see the null pointer that another thread stored in between.
    const BaseLocale *const locale = g_current.load(std::memory_order_acquire);
    return locale != nullptr ? *locale : getEnUsLocale();
}

} // namespace PluginLocale
