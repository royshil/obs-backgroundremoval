// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(TaInLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (புதுப்பித்த நிலையில் உள்ளது)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (புதிய பதிப்பு கிடைக்கிறது!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "இந்தச் செருகுநிரல் பற்றி")
TR(tGeneral, "பொதுவானவை")
TR(tPipeline, "பைப்லைன்")
TR(tAuto, "தானியங்கு")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - இயல்புநிலை GPU")
TR(tBackgroundImageOnly, "பின்னணிப் படம் மட்டும்")
TR(tReplaceBackground, "பின்னணியை மாற்று")
TR(tBackgroundImage, "பின்னணிப் படம்")
TR(tBlurBackground, "பின்னணியை மங்கலாக்கு")
TR(tStrength, "வலிமை")
TR(tFocusRatio, "குவிய விகிதம்")
TR(tRefineMask, "முகமூடி செம்மைப்படுத்தல்")
TR(tMethod, "முறை")
TR(tMaskRefinementAverage, "நிலையானது")
TR(tMaskRefinementGuidedFilter, "வழிகாட்டப்பட்ட வடிகட்டி")
TR(tMaskThreshold, "முகமூடி வரம்பு")
TR(tLoadBudget, "பட்ஜெட்")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "\"தானியங்கு\" பரிந்துரைக்கப்பட்ட பைப்லைனைத் தேர்ந்தெடுக்கும். ஒரு குறிப்பிட்ட பைப்லைனை வெளிப்படையாகப் பயன்படுத்த அதைத் தேர்ந்தெடுக்கவும்.")
TR(tBackgroundImageDescription, "பின்னணிக்குப் பதிலாக நபரின் பின்னால் வரையப்படும் படம்.")
TR(tStrengthDescription, "குவியப் புள்ளியிலிருந்து மிகத் தொலைவில் உள்ள பகுதிகள் எவ்வளவு மங்கலாக்கப்படும் என்பது. 0 படத்தைத் தெளிவாக விடும். இயல்புநிலை 4.")
TR(tFocusRatioDescription, "படம் தெளிவாக இருக்கும் இடம்: -100% நபரைத் தெளிவாக வைக்கும், 100% பின்னணியைத் தெளிவாக வைக்கும், 0% இரண்டையும் சமநிலைப்படுத்தும். அங்கிருந்து தொலைவு கூடக் கூட மங்கல் அதிகரிக்கும். இயல்புநிலை -100%.")
TR(tMaskRefinementDescription, "முகமூடியின் வெளிக்கோடு எவ்வாறு செம்மைப்படுத்தப்படும் என்பது. நிலையானது நபரின் வெளிக்கோட்டை மென்மையாக்கும். வழிகாட்டப்பட்ட வடிகட்டி முடி போன்ற படத்தின் விளிம்புகளைப் பின்தொடரும். இயல்புநிலை நிலையானது.")
TR(tMaskThresholdDescription, "முகமூடியின் மதிப்பு இதற்குச் சமமாகவோ அதிகமாகவோ இருக்கும் பிக்சல் நபராகக் கருதப்படும், 0 முதல் 1 வரை. நபரின் விளிம்பு வெட்டப்பட்டால் குறையுங்கள், நபரைச் சுற்றி பின்னணி தெரிந்தால் உயர்த்துங்கள். இயல்புநிலை 0.5.")
TR(tLoadBudgetDescription, "முகமூடி எவ்வளவு அடிக்கடி மீண்டும் கணக்கிடப்படும் என்பது. குறைந்த மதிப்புகள் காட்சி அசையாமல் இருக்கும்போது GPU-வைச் சேமிக்கும்; அதிக மதிப்புகள் அசைவை நெருக்கமாகப் பின்தொடரும். 1 இல் சிறிய மாற்றத்திலும் மீண்டும் கணக்கிடப்படும். இயல்புநிலை 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "புகைப்பட கோப்புகள் (" ALL_IMAGE_EXT_LIST ");;அனைத்து கோப்புகள் (*.*)")

END_LOCALE(TaInLocale)
