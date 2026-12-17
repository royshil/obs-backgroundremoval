// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#pragma once

#include <string_view>

namespace PluginLocale {

// MARK: - Translation tags

// A translation is plain text, except the version notices: VERSION_NOTICE_MSG of LocaleHelpers.hpp joins their link,
// the plugin name and the version number at compile time.

struct tBackgroundRemoval {};

struct tVersionNotice {};
struct tVersionNoticeUpToDate {};
struct tVersionNoticeNewVersion {};

struct tAboutThisPlugin {};
struct tGeneral {};
struct tPipeline {};
struct tAuto {};
struct tMediaPipeLandscapeDefaultGPU {};
struct tBackgroundImageOnly {};
struct tReplaceBackground {};
struct tBackgroundImage {};
struct tBlurBackground {};
struct tStrength {};
struct tFocusRatio {};
struct tRefineMask {};
struct tMethod {};
struct tMaskRefinementAverage {};
struct tMaskRefinementGuidedFilter {};
struct tMaskThreshold {};
struct tLoadBudget {};

struct tPipelineDescription {};
struct tBackgroundImageDescription {};
struct tStrengthDescription {};
struct tFocusRatioDescription {};
struct tMaskRefinementDescription {};
struct tMaskThresholdDescription {};
struct tLoadBudgetDescription {};

struct tBackgroundImageFilter {};

// MARK: - BaseLocale

struct BaseLocale {
    virtual const char *tr(struct tBackgroundRemoval) const noexcept = 0;

    virtual const char *tr(struct tVersionNotice) const noexcept = 0;
    virtual const char *tr(struct tVersionNoticeUpToDate) const noexcept = 0;
    virtual const char *tr(struct tVersionNoticeNewVersion) const noexcept = 0;

    virtual const char *tr(struct tAboutThisPlugin) const noexcept = 0;
    virtual const char *tr(struct tGeneral) const noexcept = 0;
    virtual const char *tr(struct tPipeline) const noexcept = 0;
    virtual const char *tr(struct tAuto) const noexcept = 0;
    virtual const char *tr(struct tMediaPipeLandscapeDefaultGPU) const noexcept = 0;
    virtual const char *tr(struct tBackgroundImageOnly) const noexcept = 0;
    virtual const char *tr(struct tReplaceBackground) const noexcept = 0;
    virtual const char *tr(struct tBackgroundImage) const noexcept = 0;
    virtual const char *tr(struct tBlurBackground) const noexcept = 0;
    virtual const char *tr(struct tStrength) const noexcept = 0;
    virtual const char *tr(struct tFocusRatio) const noexcept = 0;
    virtual const char *tr(struct tRefineMask) const noexcept = 0;
    virtual const char *tr(struct tMethod) const noexcept = 0;
    virtual const char *tr(struct tMaskRefinementAverage) const noexcept = 0;
    virtual const char *tr(struct tMaskRefinementGuidedFilter) const noexcept = 0;
    virtual const char *tr(struct tMaskThreshold) const noexcept = 0;
    virtual const char *tr(struct tLoadBudget) const noexcept = 0;

    virtual const char *tr(struct tPipelineDescription) const noexcept = 0;
    virtual const char *tr(struct tBackgroundImageDescription) const noexcept = 0;
    virtual const char *tr(struct tStrengthDescription) const noexcept = 0;
    virtual const char *tr(struct tFocusRatioDescription) const noexcept = 0;
    virtual const char *tr(struct tMaskRefinementDescription) const noexcept = 0;
    virtual const char *tr(struct tMaskThresholdDescription) const noexcept = 0;
    virtual const char *tr(struct tLoadBudgetDescription) const noexcept = 0;

    virtual const char *tr(struct tBackgroundImageFilter) const noexcept = 0;
};

// The locales, one in each source file, such as getEnUsLocale() in EnUsLocale.cpp.
const BaseLocale &getArSaLocale() noexcept;
const BaseLocale &getBnBdLocale() noexcept;
const BaseLocale &getEnUsLocale() noexcept;
const BaseLocale &getEsEsLocale() noexcept;
const BaseLocale &getFrFrLocale() noexcept;
const BaseLocale &getHiInLocale() noexcept;
const BaseLocale &getItItLocale() noexcept;
const BaseLocale &getJaJpLocale() noexcept;
const BaseLocale &getKoKrLocale() noexcept;
const BaseLocale &getPtBrLocale() noexcept;
const BaseLocale &getRuRuLocale() noexcept;
const BaseLocale &getTaInLocale() noexcept;
const BaseLocale &getTrTrLocale() noexcept;
const BaseLocale &getZhCnLocale() noexcept;

void setCurrentLocaleName(std::string_view name) noexcept;
const BaseLocale &current() noexcept;

template <class T> const char *tr(T tag = {}) noexcept {
    return current().tr(tag);
}

} // namespace PluginLocale
