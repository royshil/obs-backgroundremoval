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

constexpr const char *kUnchanged = "unchanged";

void checkEnUs()
{
    CHECK(&currentLocale() == &getEnUsLocale());
    const char *result = kUnchanged;
    REQUIRE(currentLocale().getString("Strength", &result));
    CHECK(std::string_view(result) == "Strength");
}

void checkNotFound(const char *string)
{
    const char *result = kUnchanged;
    CHECK_FALSE(currentLocale().getString(string, &result));
    CHECK(result == kUnchanged);
}

template <class Tag> void checkKey()
{
    CAPTURE(Tag::value);
    const char *result = kUnchanged;
    REQUIRE(currentLocale().getString(Tag::value, &result));
    CHECK(std::string_view(result) == Tag::value);
    CHECK(std::string_view(tr(Tag{})) == Tag::value);
}

} // namespace

TEST_CASE("SP-01023.1 A key gives its English text")
{
    resetLocale();
    checkKey<tBackgroundRemoval>();
    checkKey<tAuto>();
    checkKey<tPipelineDescription>();
}

TEST_CASE("SP-01023.2 A string that is not a key is not found")
{
    resetLocale();
    for (const char *string : {"Nope", "auto", "Auto selects", "background removal", ""})
    {
        CAPTURE(string);
        checkNotFound(string);
    }
}

TEST_CASE("SP-01023.3 A null pointer is not looked up")
{
    resetLocale();
    checkNotFound(nullptr);
    CHECK_FALSE(currentLocale().getString("Auto", nullptr));
}

TEST_CASE("SP-01023.4 A locale is selected by its exact name, or en-US")
{
    for (const char *name : {"en-US", "ja-JP", "en-us", "EN-US", "", static_cast<const char *>(nullptr)})
    {
        CAPTURE(name ? name : "(null)");
        resetLocale();
        setLocale(name);
        checkEnUs();
    }
}

TEST_CASE("SP-01023.5 Resetting goes back to en-US")
{
    resetLocale();
    setLocale("en-US");
    resetLocale();
    checkEnUs();
}
