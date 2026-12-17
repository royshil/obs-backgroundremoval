// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(ArSaLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (محدّث)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (يتوفر إصدار جديد!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "حول هذه الإضافة")
TR(tGeneral, "عام")
TR(tPipeline, "خط المعالجة")
TR(tAuto, "تلقائي")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - وحدة GPU الافتراضية")
TR(tBackgroundImageOnly, "صورة الخلفية فقط")
TR(tReplaceBackground, "استبدال الخلفية")
TR(tBackgroundImage, "صورة الخلفية")
TR(tBlurBackground, "تمويه الخلفية")
TR(tStrength, "الشدة")
TR(tFocusRatio, "نسبة التركيز")
TR(tRefineMask, "تحسين القناع")
TR(tMethod, "الطريقة")
TR(tMaskRefinementAverage, "قياسي")
TR(tMaskRefinementGuidedFilter, "المرشّح الموجَّه")
TR(tMaskThreshold, "عتبة القناع")
TR(tLoadBudget, "الميزانية")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "يختار «تلقائي» خط المعالجة الموصى به. اختر خط معالجة محددًا لاستخدامه صراحةً.")
TR(tBackgroundImageDescription, "الصورة التي تُرسم خلف الشخص بدلًا من الخلفية.")
TR(tStrengthDescription, "مدى شدة تمويه الأجزاء الأبعد عن نقطة التركيز. القيمة 0 تُبقي الصورة واضحة. القيمة الافتراضية 4.")
TR(tFocusRatioDescription, "الموضع الذي تبقى فيه الصورة واضحة: \u200e-100% يُبقي الشخص واضحًا، و100% يُبقي الخلفية واضحة، و0% يوازن بينهما. يزداد التمويه مع الابتعاد عن ذلك الموضع. القيمة الافتراضية \u200e-100%.")
TR(tMaskRefinementDescription, "طريقة تحسين حواف القناع. يملّس الوضع القياسي حواف الشخص. يتبع المرشّح الموجَّه الحواف في الصورة، مثل الشعر. القيمة الافتراضية: قياسي.")
TR(tMaskThresholdDescription, "يُعدّ البكسل جزءًا من الشخص عندما تبلغ قيمة القناع هذه القيمة، من 0 إلى 1. اخفضها عندما تُقصّ حافة الشخص، وارفعها عندما تظهر الخلفية حول الشخص. القيمة الافتراضية 0.5.")
TR(tLoadBudgetDescription, "عدد مرات إعادة حساب القناع. القيم المنخفضة توفّر استهلاك وحدة معالجة الرسومات عندما يكون المشهد ثابتًا، والقيم المرتفعة تتبع الحركة بدقة أكبر. عند 1 تكفي التغييرات الصغيرة لإعادة حسابه. القيمة الافتراضية 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "ملفات الصور (" ALL_IMAGE_EXT_LIST ");;كل الملفات (*.*)")

END_LOCALE(ArSaLocale)
