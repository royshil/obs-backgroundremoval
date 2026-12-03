// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// SP-01023: Compiled-in locale strings

#include <doctest.h>

#include <string_view>

#include <PluginLocale/PluginLocale.hpp>

using namespace PluginLocale;

namespace
{

void checkEnUs()
{
    CHECK(&current() == &getEnUsLocale());
    CHECK(std::string_view(tr(tStrength{})) == "Strength");
}

} // namespace

TEST_CASE("SP-01023.1 A tag gives its English text")
{
    setCurrentLocaleName("");
    CHECK(std::string_view(tr(tBackgroundRemoval{})) == "Background Removal");
    CHECK(std::string_view(tr(tAuto{})) == "Auto");
    CHECK(std::string_view(tr(tPipelineDescription{})) ==
          "Auto selects the recommended pipeline. Select a specific pipeline to use it explicitly.");
}

TEST_CASE("SP-01023.4 A locale is selected by its exact name, or en-US")
{
    setCurrentLocaleName("ja-JP");
    CHECK(&current() == &getJaJpLocale());
    CHECK(std::string_view(tr(tStrength{})) == "強さ");

    for (const char *name : {"en-US", "ja-jp", "JA-JP", "ja", "ja-JP ", ""})
    {
        CAPTURE(name);
        setCurrentLocaleName("ja-JP");
        setCurrentLocaleName(name);
        checkEnUs();
    }
}

TEST_CASE("SP-01023.5 Resetting goes back to en-US")
{
    setCurrentLocaleName("en-US");
    setCurrentLocaleName("");
    checkEnUs();
}

TEST_CASE("SP-01023.6 Each locale is selected by the name that OBS Studio passes")
{
    const struct
    {
        const char *name;
        const BaseLocale &locale;
    } locales[] = {
        {"ar-SA", getArSaLocale()}, {"bn-BD", getBnBdLocale()}, {"en-US", getEnUsLocale()}, {"es-ES", getEsEsLocale()},
        {"fr-FR", getFrFrLocale()}, {"hi-IN", getHiInLocale()}, {"it-IT", getItItLocale()}, {"ja-JP", getJaJpLocale()},
        {"ko-KR", getKoKrLocale()}, {"pt-BR", getPtBrLocale()}, {"ru-RU", getRuRuLocale()}, {"ta-IN", getTaInLocale()},
        {"tr-TR", getTrTrLocale()}, {"zh-CN", getZhCnLocale()},
    };
    for (const auto &[name, locale] : locales)
    {
        CAPTURE(name);
        setCurrentLocaleName(name);
        CHECK(&current() == &locale);
        CHECK(std::string_view(tr(tBackgroundRemoval{})) == "Background Removal");
    }
    setCurrentLocaleName("");
}

TEST_CASE("SP-01023.7 A version notice is complete at compile time")
{
    setCurrentLocaleName("");
    CHECK(std::string_view(tr(tVersionNoticeUpToDate{})) ==
          "<a href=\"https://github.com/royshil/obs-backgroundremoval/releases\">Background Removal " PLUGIN_VERSION
          " (Up to Date)</a>");
}
