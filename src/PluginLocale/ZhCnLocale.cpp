// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(ZhCnLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (已是最新版本)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (有新版本可用！)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "关于此插件")
TR(tGeneral, "常规")
TR(tPipeline, "管线")
TR(tAuto, "自动")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - 默认 GPU")
TR(tBackgroundImageOnly, "仅背景图像")
TR(tReplaceBackground, "替换背景")
TR(tBackgroundImage, "背景图像")
TR(tBlurBackground, "模糊背景")
TR(tStrength, "强度")
TR(tFocusRatio, "对焦比例")
TR(tRefineMask, "遮罩优化")
TR(tMethod, "方法")
TR(tMaskRefinementAverage, "标准")
TR(tMaskRefinementGuidedFilter, "引导滤波")
TR(tMaskThreshold, "遮罩阈值")
TR(tLoadBudget, "预算")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "“自动”会选择推荐的管线。选择特定的管线即可明确使用它。")
TR(tBackgroundImageDescription, "代替背景绘制在人物后面的图像。")
TR(tStrengthDescription, "离对焦点最远的部分被模糊的强度。0 表示图像保持清晰。默认值为 4。")
TR(tFocusRatioDescription, "图像保持清晰的位置：-100% 使人物清晰，100% 使背景清晰，0% 在两者之间取得平衡。离该位置越远，模糊越强。默认值为 -100%。")
TR(tMaskRefinementDescription, "遮罩轮廓的优化方式。标准会使人物轮廓平滑。引导滤波会贴合图像中的边缘（如头发）。默认值为标准。")
TR(tMaskThresholdDescription, "遮罩值达到此值的像素视为人物，范围为 0 到 1。人物边缘被裁掉时调低，人物周围露出背景时调高。默认值为 0.5。")
TR(tLoadBudgetDescription, "重新计算遮罩的频率。数值越低，画面静止时越节省 GPU；数值越高，越能紧跟动作。设为 1 时，细微的变化也会重新计算。默认值为 0.5。")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "图像文件 (" ALL_IMAGE_EXT_LIST ");;所有文件 (*.*)")

END_LOCALE(ZhCnLocale)
