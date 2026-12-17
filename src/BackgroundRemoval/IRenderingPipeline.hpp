// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <obs.h>

namespace BackgroundRemoval
{

// MARK: - Settings keys (SP-00011)

/// Blurs the background instead of making it transparent; default false.
inline constexpr const char *kBlurBgKey = "v2_BlurBg";

/// The blur strength in [0, 20], default 4; zero leaves the frame sharp. The strength is a quantity
/// of this filter, not a physical aperture: the blur farthest from the focus point.
inline constexpr const char *kBlurBgFactorKey = "v2_BlurBg_Factor";

/// Where the frame is sharp as a percentage in [-100, 100], default -100: -100 focuses on the
/// person, 100 on the background, and 0 is the point where the two balance. A position in mask
/// space, not a physical distance. Each pipeline places it on its own mask, since where the person,
/// the background and the balance between them lie there depends on the model.
inline constexpr const char *kBlurBgFocusRatioKey = "v2_BlurBg_FocusRatio";

/// Whether the mask is refined, default true: false draws the probability as it is, compared with 0.5, and
/// kMaskRefinementMethodKey and kMaskThresholdKey do not apply.
inline constexpr const char *kRefineMaskEnabledKey = "v2_RefineMaskEnabled";

/// How the mask is refined, default kMaskRefinementAverage: kMaskRefinementGuidedFilter for the guided filter, and any
/// other value for the 5 x 5 average.
inline constexpr const char *kMaskRefinementMethodKey = "v2_MaskRefinementMethod";
inline constexpr long long kMaskRefinementAverage = 0;
inline constexpr long long kMaskRefinementGuidedFilter = 1;

/// The value of the refined mask from which a pixel is in the foreground, in [0, 1], default 0.5.
inline constexpr const char *kMaskThresholdKey = "v2_MaskThreshold";

/// Draws the background behind the person with the image of kBgImagePathKey instead of making it transparent;
/// default false. With kBlurBgKey, the blur applies to the image behind the person.
inline constexpr const char *kReplaceBgKey = "v2_ReplaceBg";

/// The image of the background, drawn when kReplaceBgKey is set, and by the background image pipeline.
inline constexpr const char *kBgImagePathKey = "v2_BgImagePath";

/// How much of the time the network may run, in [0, 1], default 0.5: 1 runs it on any change beyond the noise, 0 as
/// seldom as the inference gate allows. A felt dial, not a share: the MediaPipe pipeline maps it to the tolerance of
/// the gate (SP-00023).
inline constexpr const char *kLoadBudgetKey = "v2_LoadBudget";

/// A background-removal pipeline owned by a filter instance.
///
/// A pipeline is created with the settings of its filter, which it borrows: the filter keeps the
/// same obs_data_t for its whole life and destroys the pipeline first. The pipeline reads the
/// settings it needs when it is created and on update(), and keeps no pointer into them, such as a
/// string, across an update.
///
/// Every member is called on the OBS graphics thread. The constructor, the destructor and
/// videoRender() are called inside the graphics context; update() and videoTick() are called outside
/// it, and videoTick() enters it if it needs to.
///
/// A constructor throws only on a failure that cannot be recovered from, such as an effect that
/// does not compile; the filter then stops creating pipelines. A failure that the user can fix, such
/// as a background image that cannot be loaded, is logged, and the pipeline draws without it.
class IRenderingPipeline
{
  public:
    virtual ~IRenderingPipeline() noexcept = default;

    // MARK: - OBS lifecycle handlers

    /// Reads the settings again after the filter's settings changed.
    /// @return false when the pipeline cannot follow the new settings and has to be recreated.
    [[nodiscard]] virtual auto update() noexcept -> bool = 0;

    /// Starts a video frame. Called once per frame from video_tick, before every videoRender() of
    /// that frame, with the seconds since the previous video_tick that libobs passes: the frame
    /// period times the ticks it spans, more than one when libobs skipped frames. libobs keeps the
    /// period in whole nanoseconds and passes a float, so round the ticks rather than compare.
    virtual void videoTick(float seconds) noexcept = 0;

    /// Renders the filtered source frame to the current render target at the size the pipeline was
    /// created for, or draws nothing when it cannot, so that the unfiltered background is never
    /// shown.
    virtual void videoRender() noexcept = 0;
};

} // namespace BackgroundRemoval
