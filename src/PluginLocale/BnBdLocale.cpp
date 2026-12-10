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
TR(tBackgroundImage, "পটভূমির ছবি")
TR(tBlurBackground, "পটভূমি ঝাপসা করুন")
TR(tStrength, "তীব্রতা")
TR(tFocusRatio, "ফোকাস অনুপাত")
TR(tInferenceBudget, "অনুমান বাজেট")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "\"স্বয়ংক্রিয়\" প্রস্তাবিত পাইপলাইন বেছে নেয়। কোনো নির্দিষ্ট পাইপলাইন সরাসরি ব্যবহার করতে সেটি বেছে নিন।")
TR(tBackgroundImageDescription, "\"শুধু পটভূমির ছবি\" পাইপলাইন যে ছবি আঁকে।")
TR(tStrengthDescription, "ফোকাস বিন্দু থেকে সবচেয়ে দূরের অংশগুলো কতটা ঝাপসা হবে। 0 হলে ছবি স্পষ্ট থাকে। পূর্ব-নির্ধারিত মান 4।")
TR(tFocusRatioDescription, "যেখানে ছবি স্পষ্ট থাকে: -100% ব্যক্তিকে স্পষ্ট রাখে, 100% পটভূমিকে স্পষ্ট রাখে এবং 0% দুটির মধ্যে ভারসাম্য রাখে। সেখান থেকে দূরত্বের সাথে ঝাপসাভাব বাড়ে। পূর্ব-নির্ধারিত মান -100%।")
TR(tInferenceBudgetDescription, "মাস্ক কত ঘন ঘন নতুন করে গণনা করা হবে। কম মান দৃশ্য স্থির থাকলে GPU বাঁচায়; বেশি মান নড়াচড়া আরও ঘনিষ্ঠভাবে অনুসরণ করে। 1 হলে প্রায় প্রতিটি ফ্রেমে গণনা হয়। পূর্ব-নির্ধারিত মান 0.5।")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "চিত্র ফাইল (" ALL_IMAGE_EXT_LIST ");;সকল ফাইল (*.*)")

END_LOCALE(BnBdLocale)
