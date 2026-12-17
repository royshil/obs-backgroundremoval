// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(EsEsLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (Actualizado)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (¡Nueva versión disponible!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "Acerca de este plugin")
TR(tGeneral, "General")
TR(tPipeline, "Canalización")
TR(tAuto, "Automático")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - GPU predeterminada")
TR(tBackgroundImageOnly, "Solo imagen de fondo")
TR(tReplaceBackground, "Reemplazar fondo")
TR(tBackgroundImage, "Imagen de fondo")
TR(tBlurBackground, "Desenfocar fondo")
TR(tStrength, "Intensidad")
TR(tFocusRatio, "Proporción de enfoque")
TR(tRefineMask, "Refinamiento de la máscara")
TR(tMethod, "Método")
TR(tMaskRefinementAverage, "Estándar")
TR(tMaskRefinementGuidedFilter, "Filtro guiado")
TR(tMaskThreshold, "Umbral de la máscara")
TR(tLoadBudget, "Presupuesto")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "«Automático» selecciona la canalización recomendada. Selecciona una canalización concreta para usarla explícitamente.")
TR(tBackgroundImageDescription, "La imagen que se dibuja detrás de la persona en lugar del fondo.")
TR(tStrengthDescription, "Cuánto se desenfocan las partes más alejadas del punto de enfoque. 0 deja la imagen nítida. El valor predeterminado es 4.")
TR(tFocusRatioDescription, "Dónde se mantiene nítida la imagen: -100% mantiene nítida a la persona, 100% mantiene nítido el fondo y 0% equilibra ambos. El desenfoque aumenta con la distancia desde ahí. El valor predeterminado es -100%.")
TR(tMaskRefinementDescription, "Cómo se refina el contorno de la máscara. Estándar suaviza el contorno de la persona. Filtro guiado sigue los bordes de la imagen, como el cabello. El valor predeterminado es Estándar.")
TR(tMaskThresholdDescription, "El valor de la máscara a partir del cual un píxel se considera parte de la persona, de 0 a 1. Bájalo cuando se recorte el borde de la persona y súbelo cuando se vea el fondo alrededor de la persona. El valor predeterminado es 0,5.")
TR(tLoadBudgetDescription, "Con qué frecuencia se vuelve a calcular la máscara. Los valores bajos ahorran GPU mientras la escena está quieta; los altos siguen mejor el movimiento. Con 1 basta un cambio pequeño para recalcularla. El valor predeterminado es 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "Archivos de imagen (" ALL_IMAGE_EXT_LIST ");;Todos los archivos (*.*)")

END_LOCALE(EsEsLocale)
