// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "PluginLocale.hpp"

#include <atomic>
#include <string_view>

namespace PluginLocale {

namespace {

struct NamedLocale {
    std::string_view name;
    const BaseLocale &(*locale)() noexcept;
};

// The locales by the names that OBS Studio passes to obs_module_set_locale (SP-00014).
constexpr NamedLocale kLocales[] = {
    {"ar-SA", &getArSaLocale}, {"bn-BD", &getBnBdLocale}, {"en-US", &getEnUsLocale}, {"es-ES", &getEsEsLocale}, {"fr-FR", &getFrFrLocale}, {"hi-IN", &getHiInLocale}, {"it-IT", &getItItLocale}, {"ja-JP", &getJaJpLocale}, {"ko-KR", &getKoKrLocale}, {"pt-BR", &getPtBrLocale}, {"ru-RU", &getRuRuLocale}, {"ta-IN", &getTaInLocale}, {"tr-TR", &getTrTrLocale}, {"zh-CN", &getZhCnLocale},
};

std::atomic<const BaseLocale *> g_current;

} // namespace

void setCurrentLocaleName(std::string_view name) noexcept {
    const BaseLocale *selected = nullptr;
    for (const NamedLocale &entry : kLocales) {
        if (entry.name == name) {
            selected = &entry.locale();
            break;
        }
    }
    g_current.store(selected, std::memory_order_release);
}

const BaseLocale &current() noexcept {
    // One load: a second one could see the null pointer that another thread stored in between.
    const BaseLocale *const locale = g_current.load(std::memory_order_acquire);
    return locale != nullptr ? *locale : getEnUsLocale();
}

} // namespace PluginLocale
