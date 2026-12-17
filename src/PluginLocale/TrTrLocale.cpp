// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: CC0-1.0

#include "LocaleHelpers.hpp"

BEGIN_LOCALE(TrTrLocale)

// MARK: Filter names - Do not translate them.

TR(tBackgroundRemoval, "Background Removal")

// MARK: Update messages on plugin properties - Keep them informative.

TR(tVersionNotice, VERSION_NOTICE_MSG(""))
TR(tVersionNoticeUpToDate, VERSION_NOTICE_MSG(" (Güncel)"))
TR(tVersionNoticeNewVersion, VERSION_NOTICE_MSG(" (Yeni sürüm mevcut!)"))

// MARK: Plugin properties - Keep them short.

TR(tAboutThisPlugin, "Bu eklenti hakkında")
TR(tGeneral, "Genel")
TR(tPipeline, "İşlem hattı")
TR(tAuto, "Otomatik")
TR(tMediaPipeLandscapeDefaultGPU, "MediaPipe (Landscape) - Varsayılan GPU")
TR(tBackgroundImageOnly, "Yalnızca arka plan görüntüsü")
TR(tReplaceBackground, "Arka planı değiştir")
TR(tBackgroundImage, "Arka plan görüntüsü")
TR(tBlurBackground, "Arka planı bulanıklaştır")
TR(tStrength, "Güç")
TR(tFocusRatio, "Odak oranı")
TR(tRefineMask, "Maske İyileştirme")
TR(tMethod, "Yöntem")
TR(tMaskRefinementAverage, "Standart")
TR(tMaskRefinementGuidedFilter, "Yönlendirilmiş Filtre")
TR(tMaskThreshold, "Maske Eşiği")
TR(tLoadBudget, "Bütçe")

// MARK: Descriptions for plugin properties - Keep them clear and concise.

TR(tPipelineDescription, "“Otomatik”, önerilen işlem hattını seçer. Belirli bir işlem hattını açıkça kullanmak için onu seçin.")
TR(tBackgroundImageDescription, "Arka plan yerine kişinin arkasına çizilen görüntü.")
TR(tStrengthDescription, "Odak noktasından en uzak kısımların ne kadar güçlü bulanıklaştırılacağını belirler. 0 görüntüyü net bırakır. Varsayılan değer 4'tür.")
TR(tFocusRatioDescription, "Görüntünün net kaldığı yer: -%100 kişiyi net tutar, %100 arka planı net tutar ve %0 ikisini dengeler. Bulanıklık bu noktadan uzaklaştıkça artar. Varsayılan değer -%100'dür.")
TR(tMaskRefinementDescription, "Maskenin dış hattının nasıl iyileştirileceğini belirler. Standart, kişinin dış hattını yumuşatır. Yönlendirilmiş Filtre, saç gibi görüntüdeki kenarları izler. Varsayılan değer Standart'tır.")
TR(tMaskThresholdDescription, "Bir pikselin kişi sayıldığı maske değeri, 0 ile 1 arasında. Kişinin kenarı kesiliyorsa azaltın, kişinin çevresinde arka plan görünüyorsa artırın. Varsayılan değer 0,5'tir.")
TR(tLoadBudgetDescription, "Maskenin ne sıklıkla yeniden hesaplanacağını belirler. Düşük değerler sahne hareketsizken GPU'dan tasarruf eder; yüksek değerler hareketi daha yakından izler. 1 değerinde küçük değişiklikler bile maskeyi yeniden hesaplatır. Varsayılan değer 0.5'tir.")

// MARK: File filters - Keep the patterns in parentheses and the ";;" between filters as they are.

TR(tBackgroundImageFilter, "Resim Dosyaları (" ALL_IMAGE_EXT_LIST ");;Tüm Dosyalar (*.*)")

END_LOCALE(TrTrLocale)
