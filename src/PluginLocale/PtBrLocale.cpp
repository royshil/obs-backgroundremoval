// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(PtBrLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (Atualizado)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (Nova versão disponível!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "Sobre este plugin")
TR(tGeneral, "Geral")
TR(tPipeline, "Pipeline")
TR(tAuto, "Automático")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - GPU padrão")
TR(tBackgroundImageOnly, "Somente imagem de fundo")
TR(tReplaceBackground, "Substituir fundo")
TR(tBackgroundImage, "Imagem de fundo")
TR(tBlurBackground, "Desfocar fundo")
TR(tStrength, "Intensidade")
TR(tFocusRatio, "Proporção de foco")
TR(tRefineMask, "Refinamento da máscara")
TR(tMethod, "Método")
TR(tMaskRefinementAverage, "Padrão")
TR(tMaskRefinementGuidedFilter, "Filtro guiado")
TR(tMaskThreshold, "Limiar da máscara")
TR(tLoadBudget, "Orçamento")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "“Automático” seleciona o pipeline recomendado. Selecione um pipeline específico para usá-lo explicitamente.")
TR(tBackgroundImageDescription, "A imagem desenhada atrás da pessoa no lugar do fundo.")
TR(tStrengthDescription, "A intensidade do desfoque nas partes mais distantes do ponto de foco. 0 deixa a imagem nítida. O padrão é 4.")
TR(tFocusRatioDescription, "Onde a imagem permanece nítida: -100% mantém a pessoa nítida, 100% mantém o fundo nítido e 0% equilibra os dois. O desfoque aumenta com a distância a partir daí. O padrão é -100%.")
TR(tMaskRefinementDescription, "Como o contorno da máscara é refinado. Padrão suaviza o contorno da pessoa. Filtro guiado segue as bordas da imagem, como os cabelos. O padrão é Padrão.")
TR(tMaskThresholdDescription, "O valor da máscara a partir do qual um pixel é considerado parte da pessoa, de 0 a 1. Diminua quando a borda da pessoa for cortada e aumente quando o fundo aparecer ao redor da pessoa. O padrão é 0,5.")
TR(tLoadBudgetDescription, "Com que frequência a máscara é recalculada. Valores baixos economizam GPU quando a cena está parada; valores altos acompanham melhor o movimento. Em 1, até pequenas mudanças fazem recalculá-la. O padrão é 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "Arquivos de imagem (" ALL_IMAGE_EXT_LIST ");;Todos os arquivos (*.*)")

END_LOCALE(PtBrLocale)
