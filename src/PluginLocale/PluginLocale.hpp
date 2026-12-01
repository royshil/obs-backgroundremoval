// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#pragma once

#include <cstddef>
#include <cstring>
#include <string_view>

// A locale file defines PLUGIN_LOCALE_DEFINE_TR before including this header, and writes its
// translations as TR(tag, "text") between BEGIN_LOCALE(ClassName) and END_LOCALE(ClassName).
// END_LOCALE defines PluginLocale::getClassName(), which returns the locale.
//
// PLUGIN_LOCALE_DEFINE_TR is defined only in the source file of a locale, such as EnUsLocale.cpp,
// never in a header, so that BEGIN_LOCALE, TR and END_LOCALE exist only in that translation unit.
// GCC and Clang check that this header is then included directly from the source file.
#ifdef PLUGIN_LOCALE_DEFINE_TR
#if defined(__INCLUDE_LEVEL__) && __INCLUDE_LEVEL__ != 1
#error                                                                                                                 \
    "PLUGIN_LOCALE_DEFINE_TR must be defined only in the source file of a locale, which includes PluginLocale.hpp directly"
#endif
#define BEGIN_LOCALE(CLASS_NAME)                                                                                       \
    namespace PluginLocale                                                                                             \
    {                                                                                                                  \
    namespace                                                                                                          \
    {                                                                                                                  \
    struct CLASS_NAME final : public BaseLocale                                                                        \
    {
#define TR(TAG, TEXT)                                                                                                  \
    const char *tr(TAG) const noexcept override                                                                        \
    {                                                                                                                  \
        return TEXT;                                                                                                   \
    }
#define END_LOCALE(CLASS_NAME)                                                                                         \
    }                                                                                                                  \
    ;                                                                                                                  \
    }                                                                                                                  \
    const BaseLocale &get##CLASS_NAME() noexcept                                                                       \
    {                                                                                                                  \
        constexpr static CLASS_NAME s_locale;                                                                          \
        return s_locale;                                                                                               \
    }                                                                                                                  \
    }
#endif

namespace PluginLocale
{

// MARK: - Locale tags

// Each key is a struct of its own, whose value is the key: the English text itself (SP-00014).
// The text is not part of the type, so the names of the types stay short.

// MARK: Filter names - Do not translate them.

struct tBackgroundRemoval
{
    static constexpr const char *value = "Background Removal";
};

// MARK: Update messages on plugin properties - Keep them informative.

struct tUpToDate
{
    static constexpr const char *value = "Up to Date";
};

struct tNewVersionAvailable
{
    static constexpr const char *value = "New Version Available!";
};

// MARK: Plugin properties - Keep them short.

struct tAboutThisPlugin
{
    static constexpr const char *value = "About this plugin";
};

struct tGeneral
{
    static constexpr const char *value = "General";
};

struct tPipeline
{
    static constexpr const char *value = "Pipeline";
};

struct tAuto
{
    static constexpr const char *value = "Auto";
};

struct tMediaPipeLandscapeDefaultGPU
{
    static constexpr const char *value = "MediaPipe (Landscape) - Default GPU";
};

struct tBackgroundImageOnly
{
    static constexpr const char *value = "Background Image Only";
};

struct tBackgroundImage
{
    static constexpr const char *value = "Background Image";
};

struct tBlurBackground
{
    static constexpr const char *value = "Blur Background";
};

struct tStrength
{
    static constexpr const char *value = "Strength";
};

struct tFocusRatio
{
    static constexpr const char *value = "Focus Ratio";
};

// MARK: Descriptions for plugin properties - Keep them clear and concise.

struct tPipelineDescription
{
    static constexpr const char *value =
        "Auto selects the recommended pipeline. Select a specific pipeline to use it explicitly.";
};

struct tBackgroundImageDescription
{
    static constexpr const char *value = "The image that the Background Image Only pipeline draws.";
};

struct tStrengthDescription
{
    static constexpr const char *value =
        "How strongly the parts farthest from the focus point are blurred. 0 leaves the image sharp. The default is 4.";
};

struct tFocusRatioDescription
{
    static constexpr const char *value =
        "Where the image stays sharp: -100% keeps the person sharp, 100% keeps the background sharp, and 0% balances the two. The blur grows with the distance from there. The default is -100%.";
};

// MARK: - BaseLocale

// The string of one tag in a locale. LocaleOf derives from one Entry for each tag.
template <class T> class Entry
{
  public:
    virtual ~Entry() noexcept = default;

    virtual const char *tr(T) const noexcept = 0;
};

// The strings of a locale, with one pure virtual function for each tag. A locale that misses a tag
// cannot be instantiated, one that adds a tag has nothing to override, a tag listed twice is a
// duplicate base, and two tags with the same key fail the static assertion, so each fails the build
// (SP-00014).
template <class... Tags> class LocaleOf : public Entry<Tags>...
{
    static consteval bool hasDistinctKeys() noexcept
    {
        const std::string_view keys[] = {Tags::value...};
        for (std::size_t i = 0; i < sizeof...(Tags); i++)
        {
            for (std::size_t j = i + 1; j < sizeof...(Tags); j++)
            {
                if (keys[i] == keys[j])
                {
                    return false;
                }
            }
        }
        return true;
    }

    static_assert(hasDistinctKeys(), "Two tags have the same key");

  public:
    using Entry<Tags>::tr...;

    // Looks a key up as obs_module_get_string does. Any other string, and a null pointer, gives
    // false and leaves translatedString alone.
    bool getString(const char *lookupString, const char **const translatedString) const noexcept
    {
        if (lookupString == nullptr || translatedString == nullptr)
        {
            return false;
        }

        return ((std::strcmp(lookupString, Tags::value) == 0 && (*translatedString = this->tr(Tags{}), true)) || ...);
    }
};

// Every tag that a locale translates. This is the only list of them. Markup never goes in here.
using BaseLocale = LocaleOf<
    // MARK: Filter names - Do not translate them.
    tBackgroundRemoval,

    // MARK: Update messages on plugin properties - Keep them informative.
    tUpToDate, tNewVersionAvailable,

    // MARK: Plugin properties - Keep them short.
    tAboutThisPlugin, tGeneral, tPipeline, tAuto, tMediaPipeLandscapeDefaultGPU, tBackgroundImageOnly, tBackgroundImage,
    tBlurBackground, tStrength, tFocusRatio,

    // MARK: Descriptions for plugin properties - Keep them clear and concise.
    tPipelineDescription, tBackgroundImageDescription, tStrengthDescription, tFocusRatioDescription>;

// MARK: - Locales

// The en-US locale, in EnUsLocale.cpp.
const BaseLocale &getEnUsLocale() noexcept;

// MARK: - Current locale

// The locale that obs_module_set_locale selected, or en-US.
const BaseLocale &currentLocale() noexcept;

// Selects the locale named exactly as given, or en-US when there is none.
void setLocale(const char *name) noexcept;

// Goes back to en-US.
void resetLocale() noexcept;

// The string for a tag in the current locale. A tag that BaseLocale does not list fails the build.
template <class T> const char *tr(T tag) noexcept
{
    return currentLocale().tr(tag);
}

} // namespace PluginLocale
