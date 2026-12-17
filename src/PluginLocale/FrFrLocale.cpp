// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(FrFrLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (À jour)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (Nouvelle version disponible !)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "À propos de ce plugin")
TR(tGeneral, "Général")
TR(tPipeline, "Pipeline")
TR(tAuto, "Automatique")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - GPU par défaut")
TR(tBackgroundImageOnly, "Image d'arrière-plan uniquement")
TR(tReplaceBackground, "Remplacer l'arrière-plan")
TR(tBackgroundImage, "Image d'arrière-plan")
TR(tBlurBackground, "Flouter l'arrière-plan")
TR(tStrength, "Intensité")
TR(tFocusRatio, "Ratio de mise au point")
TR(tRefineMask, "Affinage du masque")
TR(tMethod, "Méthode")
TR(tMaskRefinementAverage, "Standard")
TR(tMaskRefinementGuidedFilter, "Filtre guidé")
TR(tMaskThreshold, "Seuil du masque")
TR(tLoadBudget, "Budget")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "« Automatique » sélectionne le pipeline recommandé. Sélectionnez un pipeline précis pour l'imposer.")
TR(tBackgroundImageDescription, "L'image affichée derrière la personne à la place de l'arrière-plan.")
TR(tStrengthDescription, "L'intensité du flou appliqué aux zones les plus éloignées de la mise au point. 0 laisse l'image nette. La valeur par défaut est 4.")
TR(tFocusRatioDescription, "L'endroit où l'image reste nette : -100 % garde la personne nette, 100 % garde l'arrière-plan net et 0 % équilibre les deux. Le flou augmente à mesure qu'on s'en éloigne. La valeur par défaut est -100 %.")
TR(tMaskRefinementDescription, "La façon dont le contour du masque est affiné. Standard lisse le contour de la personne. Filtre guidé suit les bords de l’image, comme les cheveux. La valeur par défaut est Standard.")
TR(tMaskThresholdDescription, "La valeur du masque à partir de laquelle un pixel est considéré comme faisant partie de la personne, de 0 à 1. Diminuez-la quand le bord de la personne est coupé, et augmentez-la quand le fond apparaît autour de la personne. La valeur par défaut est 0,5.")
TR(tLoadBudgetDescription, "La fréquence à laquelle le masque est recalculé. Les valeurs basses économisent le GPU quand la scène est immobile ; les valeurs hautes suivent mieux le mouvement. À 1, un petit changement suffit à le recalculer. La valeur par défaut est 0.5.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "Fichiers image (" ALL_IMAGE_EXT_LIST ");;Tous les fichiers (*.*)")

END_LOCALE(FrFrLocale)
