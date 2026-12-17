// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(KoKrLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (최신 버전)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (새 버전이 있습니다!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "이 플러그인 정보")
TR(tGeneral, "일반")
TR(tPipeline, "파이프라인")
TR(tAuto, "자동")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - 기본 GPU")
TR(tBackgroundImageOnly, "배경 이미지만")
TR(tReplaceBackground, "배경 바꾸기")
TR(tBackgroundImage, "배경 이미지")
TR(tBlurBackground, "배경 흐리게")
TR(tStrength, "강도")
TR(tFocusRatio, "초점 비율")
TR(tRefineMask, "마스크 보정")
TR(tMethod, "방법")
TR(tMaskRefinementAverage, "표준")
TR(tMaskRefinementGuidedFilter, "가이디드 필터")
TR(tMaskThreshold, "마스크 임계값")
TR(tLoadBudget, "예산")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "'자동'은 권장 파이프라인을 선택합니다. 특정 파이프라인을 직접 사용하려면 해당 파이프라인을 선택하세요.")
TR(tBackgroundImageDescription, "배경 대신 사람 뒤에 그리는 이미지입니다.")
TR(tStrengthDescription, "초점 위치에서 가장 먼 부분을 얼마나 강하게 흐리게 할지 정합니다. 0이면 이미지가 선명하게 유지됩니다. 기본값은 4입니다.")
TR(tFocusRatioDescription, "이미지가 선명하게 유지되는 위치입니다. -100%는 인물을, 100%는 배경을 선명하게 하고, 0%는 둘 사이의 균형을 맞춥니다. 그 위치에서 멀어질수록 흐림이 강해집니다. 기본값은 -100%입니다.")
TR(tMaskRefinementDescription, "마스크 윤곽을 다듬는 방식입니다. 표준은 사람의 윤곽을 매끄럽게 합니다. 가이디드 필터는 머리카락 같은 이미지의 가장자리를 따라갑니다. 기본값은 표준입니다.")
TR(tMaskThresholdDescription, "마스크 값이 이 값 이상인 픽셀을 사람으로 봅니다. 범위는 0부터 1까지입니다. 사람의 가장자리가 잘리면 내리고, 사람 주위에 배경이 남으면 올리세요. 기본값은 0.5입니다.")
TR(tLoadBudgetDescription, "마스크를 얼마나 자주 다시 계산할지 정합니다. 낮을수록 장면이 멈춰 있을 때 GPU 사용을 줄이고, 높을수록 움직임을 더 잘 따라갑니다. 1이면 작은 변화에도 다시 계산합니다. 기본값은 0.5입니다.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "이미지 파일 (" ALL_IMAGE_EXT_LIST ");;모든 파일 (*.*)")

END_LOCALE(KoKrLocale)
