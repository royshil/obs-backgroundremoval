// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(RuRuLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (Последняя версия)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (Доступна новая версия!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "Об этом плагине")
TR(tGeneral, "Общие")
TR(tPipeline, "Конвейер")
TR(tAuto, "Авто")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - GPU по умолчанию")
TR(tBackgroundImageOnly, "Только фоновое изображение")
TR(tReplaceBackground, "Замена фона")
TR(tBackgroundImage, "Фоновое изображение")
TR(tBlurBackground, "Размытие фона")
TR(tStrength, "Сила")
TR(tFocusRatio, "Положение фокуса")
TR(tRefineMask, "Уточнение маски")
TR(tMethod, "Метод")
TR(tMaskRefinementAverage, "Стандартное")
TR(tMaskRefinementGuidedFilter, "Направленный фильтр")
TR(tMaskThreshold, "Порог маски")
TR(tLoadBudget, "Бюджет")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "«Авто» выбирает рекомендуемый конвейер. Чтобы задать конвейер вручную, выберите его в списке.")
TR(tBackgroundImageDescription, "Изображение, которое выводится за человеком вместо фона.")
TR(tStrengthDescription, "Насколько сильно размываются области изображения, наиболее удалённые от точки фокуса. При 0 изображение остаётся чётким. По умолчанию: 4.")
TR(tFocusRatioDescription, "Где изображение остаётся чётким: при -100% — человек, при 100% — фон, при 0% — баланс между ними. Размытие усиливается по мере удаления от этой точки. По умолчанию: -100%.")
TR(tMaskRefinementDescription, "Как уточняется контур маски. Стандартное сглаживает контур человека. Направленный фильтр следует краям изображения, например волосам. По умолчанию: Стандартное.")
TR(tMaskThresholdDescription, "Значение маски, начиная с которого пиксель считается частью человека, от 0 до 1. Уменьшите, если край человека обрезается, и увеличьте, если вокруг человека виден фон. По умолчанию: 0,5.")
TR(tLoadBudgetDescription, "Как часто маска вычисляется заново. Низкие значения экономят ресурсы GPU, пока сцена неподвижна; высокие точнее следуют за движением. При 1 маска пересчитывается даже при небольших изменениях. По умолчанию: 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "Файлы изображений (" ALL_IMAGE_EXT_LIST ");;Все файлы (*.*)")

END_LOCALE(RuRuLocale)
