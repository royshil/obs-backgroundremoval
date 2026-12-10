// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(ItItLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (Aggiornato)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (Nuova versione disponibile!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "Informazioni su questo plugin")
TR(tGeneral, "Generale")
TR(tPipeline, "Pipeline")
TR(tAuto, "Automatico")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - GPU predefinita")
TR(tBackgroundImageOnly, "Solo immagine di sfondo")
TR(tBackgroundImage, "Immagine di sfondo")
TR(tBlurBackground, "Sfoca sfondo")
TR(tStrength, "Intensità")
TR(tFocusRatio, "Rapporto di messa a fuoco")
TR(tInferenceBudget, "Budget di inferenza")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "«Automatico» seleziona la pipeline consigliata. Seleziona una pipeline specifica per usarla esplicitamente.")
TR(tBackgroundImageDescription, "L'immagine disegnata dalla pipeline «Solo immagine di sfondo».")
TR(tStrengthDescription, "Quanto vengono sfocate le parti più lontane dal punto di messa a fuoco. 0 lascia l'immagine nitida. Il valore predefinito è 4.")
TR(tFocusRatioDescription, "Dove l'immagine resta nitida: -100% mantiene nitida la persona, 100% mantiene nitido lo sfondo e 0% bilancia i due. La sfocatura aumenta con la distanza da quel punto. Il valore predefinito è -100%.")
TR(tInferenceBudgetDescription, "Quanto spesso la maschera viene ricalcolata. Valori bassi risparmiano la GPU quando la scena è ferma; valori alti seguono meglio il movimento. Con 1 basta un piccolo cambiamento per ricalcolarla. Il valore predefinito è 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "File di immagini (" ALL_IMAGE_EXT_LIST ");;Tutti i file (*.*)")

END_LOCALE(ItItLocale)
