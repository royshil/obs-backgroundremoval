// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(HiInLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (अद्यतित)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (नया संस्करण उपलब्ध है!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "इस प्लगइन के बारे में")
TR(tGeneral, "सामान्य")
TR(tPipeline, "पाइपलाइन")
TR(tAuto, "स्वचालित")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - आरंभिक GPU")
TR(tBackgroundImageOnly, "केवल पृष्ठभूमि छवि")
TR(tBackgroundImage, "पृष्ठभूमि छवि")
TR(tBlurBackground, "पृष्ठभूमि धुंधली करें")
TR(tStrength, "तीव्रता")
TR(tFocusRatio, "फ़ोकस अनुपात")
TR(tInferenceBudget, "अनुमान बजट")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "\"स्वचालित\" अनुशंसित पाइपलाइन चुनता है। किसी विशेष पाइपलाइन का स्पष्ट रूप से उपयोग करने के लिए उसे चुनें।")
TR(tBackgroundImageDescription, "वह छवि जिसे \"केवल पृष्ठभूमि छवि\" पाइपलाइन बनाती है।")
TR(tStrengthDescription, "फ़ोकस बिंदु से सबसे दूर के हिस्से कितने धुंधले हों। 0 पर छवि स्पष्ट रहती है। आरंभिक मान 4 है।")
TR(tFocusRatioDescription, "जहाँ छवि स्पष्ट रहती है: -100% व्यक्ति को स्पष्ट रखता है, 100% पृष्ठभूमि को स्पष्ट रखता है, और 0% दोनों में संतुलन रखता है। वहाँ से दूरी के साथ धुंधलापन बढ़ता है। आरंभिक मान -100% है।")
TR(tInferenceBudgetDescription, "मास्क की गणना कितनी बार दोबारा की जाए। कम मान दृश्य स्थिर रहने पर GPU बचाते हैं; अधिक मान गति का अधिक बारीकी से अनुसरण करते हैं। 1 पर छोटे बदलाव पर भी दोबारा गणना होती है। आरंभिक मान 0.5 है।")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "इमेज फ़ाइलें (" ALL_IMAGE_EXT_LIST ");;सभी फ़ाइलें (*.*)")

END_LOCALE(HiInLocale)
