// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#define PLUGIN_LOCALE_DEFINE_TR
#include "PluginLocale.hpp"

BEGIN_LOCALE(EnUsLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tUpToDate, "Up to Date")
TR(tNewVersionAvailable, "New Version Available!")

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "About this plugin")
TR(tGeneral, "General")
TR(tPipeline, "Pipeline")
TR(tAuto, "Auto")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - Default GPU")
TR(tBackgroundImageOnly, "Background Image Only")
TR(tBackgroundImage, "Background Image")
TR(tBlurBackground, "Blur Background")
TR(tStrength, "Strength")
TR(tFocusRatio, "Focus Ratio")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "Auto selects the recommended pipeline. Select a specific pipeline to use it explicitly.")
TR(tBackgroundImageDescription, "The image that the Background Image Only pipeline draws.")
TR(tStrengthDescription,
   "How strongly the parts farthest from the focus point are blurred. 0 leaves the image sharp. The default is 4.")
TR(tFocusRatioDescription,
   "Where the image stays sharp: -100% keeps the person sharp, 100% keeps the background sharp, and 0% balances the two. The blur grows with the distance from there. The default is -100%.")

END_LOCALE(EnUsLocale)
