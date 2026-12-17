// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "MPLSCompositorOps.hpp"

namespace BackgroundRemoval
{

/// Draws a source frame with a foreground probability mask, with the passes of a backend (MPLSCompositorOps).
///
/// The probability is first refined, in one of two ways (MaskRefinement), or used as it is (kNone):
/// - kAverage, at the size of the probability: each texel becomes the share of the foreground
///   (probability at least kForegroundThreshold) in the 5x5 window around it, counting only the
///   texels inside the mask. The refined mask is sampled bilinearly at the frame size.
/// - kGuidedFilter, at the size of the frame: the fast guided filter (He and Sun, 2015) with the
///   luma of the frame as the guide (He, Sun and Tang, TPAMI 2013), applied to the probability
///   thresholded at kForegroundThreshold. The means are taken at a quarter of the size of the frame, in
///   a window of 2 kGuidedFilterRadius + 1 texels, 33 pixels of the frame. The output is at the size of the frame.
///
/// A pixel is in the foreground where the refined mask is at least the mask threshold (setMaskThreshold()), 0.5 by
/// default.
///
/// The background is removed (made transparent), or replaced with a background image (setBackground()): the frame is
/// composited over the image where it is the foreground, and the composite takes the place of the frame from then on.
/// Either the frame or that composite can then be drawn whole with a focal blur: Dual filtering (Bjorge, SIGGRAPH 2015)
/// whose amount at each pixel grows with the distance of the pixel from the focus point in mask space, up to the
/// strength.
///
/// It decides which passes to run and with what parameters, and depends on no graphics API. Use it
/// as its backend requires, such as inside the OBS graphics context for MPLSOpsEffect.
class MPLSCompositor final
{
  public:
    using Image = MPLSCompositorOps::Image;

    /// The largest blur strength.
    static constexpr float kMaxBlurStrength = 20.0F;

    /// The foreground probability threshold of the refinement, the one the model is trained for.
    static constexpr float kForegroundThreshold = 0.5F;

    /// The default regularization eps of the guided filter, for a guide in [0, 1].
    static constexpr float kGuidedFilterEps = 1.0e-4F;

    /// The smallest regularization eps of the guided filter. With a guide and an input in [0, 1], the coefficient a is
    /// at most 0.25 / sqrt(eps), 250 here, which the 16-bit floats of its means hold.
    static constexpr float kMinGuidedFilterEps = 1.0e-6F;

    /// The largest regularization eps of the guided filter.
    static constexpr float kMaxGuidedFilterEps = 1.0F;

    /// The subsampling ratio s of the fast guided filter: its means are taken at 1 / s of the frame size, rounded up.
    static constexpr std::uint32_t kGuidedFilterSubsampling = 4;

    /// How the probability is refined into the mask.
    enum class MaskRefinement
    {
        /// The share of the foreground in a 5x5 window, at the size of the probability.
        kAverage,
        /// The fast guided filter, at the size of the frame.
        kGuidedFilter,
        /// None: the probability as it is, at its size.
        kNone,
    };

    /// Draws with the passes of ops, which it borrows.
    explicit MPLSCompositor(MPLSCompositorOps &ops) noexcept;
    ~MPLSCompositor() noexcept;

    MPLSCompositor(const MPLSCompositor &) = delete;
    auto operator=(const MPLSCompositor &) -> MPLSCompositor & = delete;
    MPLSCompositor(MPLSCompositor &&) = delete;
    auto operator=(MPLSCompositor &&) -> MPLSCompositor & = delete;

    /// Sets how the probability is refined; default kAverage.
    void setMaskRefinement(MaskRefinement value) noexcept;

    /// Sets the threshold of the refined mask from which a pixel is in the foreground, in [0, 1], default
    /// kForegroundThreshold, which a value that is not finite sets. The blur follows it too: the mask is mapped
    /// linearly on each side of it, so that it counts as 0.5.
    void setMaskThreshold(float value) noexcept;

    /// Sets the regularization eps of the guided filter in [kMinGuidedFilterEps, kMaxGuidedFilterEps], default
    /// kGuidedFilterEps, which a value that is not above 0 or not finite sets: a larger one follows the edges of the
    /// frame less.
    void setGuidedFilterEps(float value) noexcept;

    /// Sets the radius of the box filter of the guided filter in [1, MPLSCompositorOps::kMaxGuidedFilterRadius] texels
    /// of its images, default MPLSCompositorOps::kGuidedFilterRadius.
    void setGuidedFilterRadius(int value) noexcept;

    /// Blurs instead of removing the background; default false.
    void setBlurEnabled(bool value) noexcept;

    /// Sets the blur strength in [0, kMaxBlurStrength], default 4; zero leaves the frame sharp.
    /// Strength s blurs as much (by variance) as s iterations of the Kawase blur this replaces.
    void setBlurStrength(float value) noexcept;

    /// Sets where the frame is sharp in [0, 1], default 0: 0 focuses on the foreground and 1 on the
    /// background. The blur grows with the distance from it in mask space.
    void setBlurFocusPoint(float value) noexcept;

    /// Sets the image drawn behind the foreground, which it borrows until the next call, or none, default, to remove
    /// the background. The image, of any size, covers the frame: it is scaled by the same factor in both directions
    /// until it fills the frame, centered, and what extends beyond the frame is cut off (coverRegion()).
    void setBackground(const Image *image) noexcept;

    /// The region of an image of imageWidth x imageHeight that covers a frame of frameWidth x frameHeight, in the uv of
    /// the image: the uv of the frame times (r[0], r[1]) plus (r[2], r[3]). A size of 0 gives the whole image.
    static constexpr auto coverRegion(std::uint32_t frameWidth, std::uint32_t frameHeight, std::uint32_t imageWidth,
                                      std::uint32_t imageHeight) noexcept -> std::array<float, 4>
    {
        if (frameWidth == 0 || frameHeight == 0 || imageWidth == 0 || imageHeight == 0)
        {
            return {1.0F, 1.0F, 0.0F, 0.0F};
        }
        // The image is scaled by the larger of the two factors, so the frame shows all of it in one direction and the
        // share of the aspect ratios in the other.
        const double frameAspect = static_cast<double>(frameWidth) / static_cast<double>(frameHeight);
        const double imageAspect = static_cast<double>(imageWidth) / static_cast<double>(imageHeight);
        const double shownWidth = frameAspect < imageAspect ? frameAspect / imageAspect : 1.0;
        const double shownHeight = frameAspect < imageAspect ? 1.0 : imageAspect / frameAspect;
        return {static_cast<float>(shownWidth), static_cast<float>(shownHeight),
                static_cast<float>((1.0 - shownWidth) / 2.0), static_cast<float>((1.0 - shownHeight) / 2.0)};
    }

    /// Refines the probability mask (an image of any size, the probability in red), composites
    /// frame over the background image when one is set, and blurs the frame or that composite
    /// when blur is enabled, into images of the compositor. Call it every frame before
    /// draw(). With MPLSOpsEffect, call it while the caller's render state is saved: it
    /// changes the render target, projection, viewport and blend state.
    /// @throws std::runtime_error when an image cannot be created.
    void prepare(const Image &frame, const Image &probability);

    /// Draws the composited frame, with the mask of the latest prepare(), or the frame over the
    /// background image that it composited, to the output of the backend, in straight alpha. The frame is decoded from
    /// sRGB, so its alpha divides and the output blends in linear space, as OBS draws an sRGB-aware filter. frame is
    /// the one given to the latest prepare().
    void draw(const Image &frame) noexcept;

    /// The refined mask of the latest prepare() in one channel of 8 bits, or null before the first:
    /// the share of the foreground at the size of the probability mask with kAverage, the output
    /// of the guided filter at the size of the frame with kGuidedFilter, or a copy of the probability
    /// with kNone. draw() compares it with the mask threshold. For tests and diagnostics.
    [[nodiscard]] auto refinedMask() const noexcept -> const Image *
    {
        return refinedMask_.get();
    }

  private:
    /// One level of the blur pyramid: the downsampled level and the upsampled, blended level.
    /// Level 0 stands for the frame and has no images: the final draw blends the frame with
    /// level kBlurStopLevel.
    struct BlurLevel
    {
        std::unique_ptr<Image> down;
        std::unique_ptr<Image> up;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    void ensureRefinedMask(std::uint32_t width, std::uint32_t height);
    void ensureGuidedFilter(std::uint32_t width, std::uint32_t height);
    void runGuidedFilter(const Image &frame, const Image &probability);
    void ensurePyramid(std::uint32_t width, std::uint32_t height, std::size_t levels);
    void ensureComposite(std::uint32_t width, std::uint32_t height);

    MPLSCompositorOps &ops_;

    MaskRefinement maskRefinement_ = MaskRefinement::kAverage;
    bool blurEnabled_ = false;
    float blurStrength_ = 4.0F;
    float blurFocusPoint_ = 0.0F;
    float maskThreshold_ = kForegroundThreshold;
    float guidedFilterEps_ = kGuidedFilterEps;
    int guidedFilterRadius_ = MPLSCompositorOps::kGuidedFilterRadius;

    /// The refined mask; see refinedMask().
    std::unique_ptr<Image> refinedMask_;

    /// The background image of setBackground(), or null.
    const Image *background_ = nullptr;
    /// The frame composited over the background image, at the size of the frame (kColor).
    std::unique_ptr<Image> composite_;
    /// Whether the latest prepare() composited the frame into composite_, which draw() then draws in place of it.
    bool composited_ = false;

    /// The images of the guided filter, at 1 / kGuidedFilterSubsampling of the frame size: the inputs and then the
    /// coefficients (kFloat), the horizontal pass of a box filter (kFloat), the means of the inputs (kFloat), and the
    /// means of the coefficients (kHalf).
    std::unique_ptr<Image> guidedInputs_;
    std::unique_ptr<Image> guidedHorizontal_;
    std::unique_ptr<Image> guidedMeans_;
    std::unique_ptr<Image> guidedCoefficients_;

    /// The blur pyramid, from level 0 (the frame size) down to the deepest level created so far.
    std::vector<BlurLevel> pyramid_;
    /// What draw() draws: the background removed, the frame as it is for a blur of strength 0 or
    /// over the background image, or the frame blended with pyramid level kBlurStopLevel.
    enum class Draw
    {
        kRemoveBackground,
        kFrame,
        kBlurred,
    };
    Draw draw_ = Draw::kRemoveBackground;
    /// The level the upsampling of the latest prepare() stopped at, for Draw::kBlurred: the
    /// upsampled image of level kBlurStopLevel, or its downsampled one when no level below it was
    /// needed.
    const Image *blurred_ = nullptr;
};

} // namespace BackgroundRemoval
