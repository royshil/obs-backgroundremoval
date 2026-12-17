// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(JaJpLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (最新版)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (新しいバージョンがあります！)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "このプラグインについて")
TR(tGeneral, "一般")
TR(tPipeline, "パイプライン")
TR(tAuto, "自動")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - 既定の GPU")
TR(tBackgroundImageOnly, "背景画像のみ")
TR(tReplaceBackground, "背景を置き換える")
TR(tBackgroundImage, "背景画像")
TR(tBlurBackground, "背景をぼかす")
TR(tStrength, "強さ")
TR(tFocusRatio, "ピント位置")
TR(tRefineMask, "マスクの補正")
TR(tMethod, "方法")
TR(tMaskRefinementAverage, "標準")
TR(tMaskRefinementGuidedFilter, "ガイデッドフィルター")
TR(tMaskThreshold, "マスクのしきい値")
TR(tLoadBudget, "予算")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "「自動」は推奨のパイプラインを選びます。特定のパイプラインを使うにはそのパイプラインを選んでください。")
TR(tBackgroundImageDescription, "背景の代わりに人物の後ろに描く画像です。")
TR(tStrengthDescription, "ピント位置から最も遠い部分をどれだけ強くぼかすかです。0 ではぼかしません。既定値は 4 です。")
TR(tFocusRatioDescription, "画像がくっきり見える位置です。-100% で人物が、100% で背景がくっきりし、0% で両者の釣り合いをとります。そこから離れるほどぼかしが強くなります。既定値は -100% です。")
TR(tMaskRefinementDescription, "マスクの輪郭の整え方です。標準は人物の輪郭をなめらかにします。ガイデッドフィルターは髪の毛などの画像の境目に沿わせます。既定値は標準です。")
TR(tMaskThresholdDescription, "マスクの値がこれ以上の画素を人物とみなします。範囲は 0 から 1 です。人物の縁が欠けるときは下げ、人物のまわりに背景が残るときは上げてください。既定値は 0.5 です。")
TR(tLoadBudgetDescription, "マスクをどれだけ頻繁に計算し直すかです。低いほど静止した場面で GPU の負荷を減らし、高いほど動きによく追従します。1 では小さな変化でも計算し直します。既定値は 0.5 です。")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "画像ファイル (" ALL_IMAGE_EXT_LIST ");;すべてのファイル (*.*)")

END_LOCALE(JaJpLocale)
