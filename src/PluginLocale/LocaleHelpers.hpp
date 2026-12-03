// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#pragma once

#include "PluginLocale.hpp"

#include <plugin-support.h>

#define BEGIN_LOCALE(CLASS_NAME)                  \
    namespace PluginLocale {                      \
    namespace {                                   \
    struct CLASS_NAME final : public BaseLocale {

#define TR(TAG, TEXT)                             \
    const char *tr(TAG) const noexcept override { \
        return TEXT;                              \
    }

#define END_LOCALE(CLASS_NAME)                     \
    }                                              \
    ;                                              \
    }                                              \
    const BaseLocale &get##CLASS_NAME() noexcept { \
        constexpr static CLASS_NAME s_locale;      \
        return s_locale;                           \
    }                                              \
    }

// The version notice at the top of the plugin properties: the plugin name and the version, linked to the releases.
// TRAILER follows the version, such as the status of the version in parentheses, and is the only part translated.
#define VERSION_NOTICE_URL "https://github.com/royshil/obs-backgroundremoval/releases"
#define VERSION_NOTICE_MSG(TRAILER) "<a href=\"" VERSION_NOTICE_URL "\">Background Removal " PLUGIN_VERSION TRAILER "</a>"

// The image formats of the OBS Studio image source, for file filters. JPEG XR is read only on Windows.
#ifdef _WIN32
#define ALL_IMAGE_EXT_LIST "*.bmp *.tga *.png *.jpeg *.jpg *.jxr *.gif *.psd *.webp"
#else
#define ALL_IMAGE_EXT_LIST "*.bmp *.tga *.png *.jpeg *.jpg *.gif *.psd *.webp"
#endif
