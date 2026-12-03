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
    for (const char *name : {"en-US", "ja-JP", "en-us", "EN-US", ""})
    {
        CAPTURE(name);
        setCurrentLocaleName("");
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
