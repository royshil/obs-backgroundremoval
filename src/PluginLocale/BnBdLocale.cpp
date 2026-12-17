// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(BnBdLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (হালনাগাদকৃত)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (নতুন সংস্করণ উপলব্ধ!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "এই প্লাগইন সম্পর্কে")
TR(tGeneral, "সাধারণ")
TR(tPipeline, "পাইপলাইন")
TR(tAuto, "স্বয়ংক্রিয়")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - পূর্ব-নির্ধারিত GPU")
TR(tBackgroundImageOnly, "শুধু পটভূমির ছবি")
TR(tReplaceBackground, "পটভূমি প্রতিস্থাপন করুন")
TR(tBackgroundImage, "পটভূমির ছবি")
TR(tBlurBackground, "পটভূমি ঝাপসা করুন")
TR(tStrength, "তীব্রতা")
TR(tFocusRatio, "ফোকাস অনুপাত")
TR(tRefineMask, "মাস্ক পরিমার্জন")
TR(tMethod, "পদ্ধতি")
TR(tMaskRefinementAverage, "সাধারণ")
TR(tMaskRefinementGuidedFilter, "গাইডেড ফিল্টার")
TR(tMaskThreshold, "মাস্ক থ্রেশহোল্ড")
TR(tLoadBudget, "বাজেট")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "\"স্বয়ংক্রিয়\" প্রস্তাবিত পাইপলাইন বেছে নেয়। কোনো নির্দিষ্ট পাইপলাইন সরাসরি ব্যবহার করতে সেটি বেছে নিন।")
TR(tBackgroundImageDescription, "পটভূমির বদলে ব্যক্তির পেছনে যে ছবি আঁকা হয়।")
TR(tStrengthDescription, "ফোকাস বিন্দু থেকে সবচেয়ে দূরের অংশগুলো কতটা ঝাপসা হবে। 0 হলে ছবি স্পষ্ট থাকে। পূর্ব-নির্ধারিত মান 4।")
TR(tFocusRatioDescription, "যেখানে ছবি স্পষ্ট থাকে: -100% ব্যক্তিকে স্পষ্ট রাখে, 100% পটভূমিকে স্পষ্ট রাখে এবং 0% দুটির মধ্যে ভারসাম্য রাখে। সেখান থেকে দূরত্বের সাথে ঝাপসাভাব বাড়ে। পূর্ব-নির্ধারিত মান -100%।")
TR(tMaskRefinementDescription, "মাস্কের রূপরেখা কীভাবে পরিমার্জন করা হবে। সাধারণ বিকল্প ব্যক্তির রূপরেখা মসৃণ করে। গাইডেড ফিল্টার ছবির প্রান্ত, যেমন চুল, অনুসরণ করে। পূর্ব-নির্ধারিত মান সাধারণ।")
TR(tMaskThresholdDescription, "মাস্কের মান এর সমান বা বেশি হলে পিক্সেলটিকে ব্যক্তি ধরা হয়, 0 থেকে 1 পর্যন্ত। ব্যক্তির প্রান্ত কেটে গেলে কমান, আর ব্যক্তির চারপাশে পটভূমি দেখা গেলে বাড়ান। পূর্ব-নির্ধারিত মান 0.5।")
TR(tLoadBudgetDescription, "মাস্ক কত ঘন ঘন নতুন করে গণনা করা হবে। কম মান দৃশ্য স্থির থাকলে GPU বাঁচায়; বেশি মান নড়াচড়া আরও ঘনিষ্ঠভাবে অনুসরণ করে। 1 হলে ছোট পরিবর্তনেও আবার গণনা হয়। পূর্ব-নির্ধারিত মান 0.5।")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "চিত্র ফাইল (" ALL_IMAGE_EXT_LIST ");;সকল ফাইল (*.*)")

END_LOCALE(BnBdLocale)
