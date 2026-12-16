// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wnarrowing"
#endif

#if defined(__has_embed)
#define has_embed(x) __has_embed(x)
#else
#define has_embed(x) 0
#endif

// The SVG of docs/logo.svg, as a NUL-terminated string with the bytes of the file, embedded as src/legal.cpp embeds the
// license texts.
extern "C" const char kAboutLogoSvg[] =
#if has_embed("../docs/logo.svg")
    {
#embed "../docs/logo.svg"
        , 0}
#elif __has_include(<docs/logo.svg.inc>)
#include <docs/logo.svg.inc>
#else
#error "No docs/logo.svg"
#endif
;
