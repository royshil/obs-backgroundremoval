// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSCompositor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "BlurLevels.hpp"

namespace BackgroundRemoval
{

namespace
{

auto finiteClamp(float value, float low, float high, float fallback) noexcept -> float
{
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

/// Half a texel of an image of width x height, in uv.
auto halfPixelOf(std::uint32_t width, std::uint32_t height) noexcept -> std::array<float, 2>
{
    return {0.5F / static_cast<float>(width), 0.5F / static_cast<float>(height)};
}

} // namespace

MPLSCompositor::MPLSCompositor(MPLSCompositorOps &ops) noexcept : ops_(ops)
{
}

MPLSCompositor::~MPLSCompositor() noexcept = default;

void MPLSCompositor::setMaskRefinement(MaskRefinement value) noexcept
{
    maskRefinement_ = value;
}

void MPLSCompositor::setMaskThreshold(float value) noexcept
{
    maskThreshold_ = finiteClamp(value, 0.0F, 1.0F, kForegroundThreshold);
}

void MPLSCompositor::setGuidedFilterEps(float value) noexcept
{
    guidedFilterEps_ = value > 0.0F ? finiteClamp(value, kMinGuidedFilterEps, kMaxGuidedFilterEps, kGuidedFilterEps)
                                    : kGuidedFilterEps;
}

void MPLSCompositor::setGuidedFilterRadius(int value) noexcept
{
    guidedFilterRadius_ = std::clamp(value, 1, MPLSCompositorOps::kMaxGuidedFilterRadius);
}

void MPLSCompositor::setBlurEnabled(bool value) noexcept
{
    blurEnabled_ = value;
}

void MPLSCompositor::setBlurStrength(float value) noexcept
{
    blurStrength_ = finiteClamp(value, 0.0F, kMaxBlurStrength, 4.0F);
}

void MPLSCompositor::setBlurFocusPoint(float value) noexcept
{
    blurFocusPoint_ = finiteClamp(value, 0.0F, 1.0F, 0.0F);
}

void MPLSCompositor::setBackground(const Image *image) noexcept
{
    background_ = image;
}

void MPLSCompositor::prepare(const Image &frame, const Image &probability)
{
    draw_ = Draw::kRemoveBackground;
    composited_ = false;
    if (maskRefinement_ == MaskRefinement::kGuidedFilter)
    {
        runGuidedFilter(frame, probability);
    }
    else if (maskRefinement_ == MaskRefinement::kNone)
    {
        ensureRefinedMask(probability.width, probability.height);
        ops_.run(MPLSCompositorOps::CopyMaskOp{.probability = probability, .target = *refinedMask_});
    }
    else
    {
        ensureRefinedMask(probability.width, probability.height);
        ops_.run(MPLSCompositorOps::RefineMaskOp{
            .probability = probability, .target = *refinedMask_, .threshold = kForegroundThreshold});
    }

    // The frame over the background image takes the place of the frame from here on: it is drawn, and blurred, whole.
    const Image *shown = &frame;
    if (background_)
    {
        ensureComposite(frame.width, frame.height);
        ops_.run(MPLSCompositorOps::ReplaceBackgroundOp{
            .frame = frame,
            .mask = *refinedMask_,
            .background = *background_,
            .target = *composite_,
            .threshold = maskThreshold_,
            .region = coverRegion(frame.width, frame.height, background_->width, background_->height)});
        shown = composite_.get();
        composited_ = true;
        draw_ = Draw::kFrame;
    }

    if (!blurEnabled_)
    {
        return;
    }
    const std::size_t neededLevels = blurLevels(blurStrength_);
    if (neededLevels == 0)
    {
        draw_ = Draw::kFrame;
        return;
    }
    // The upsampling stops at kBlurStopLevel, and draw() blends the frame with that level in linear
    // space. The pyramid reaches it even when the strength needs fewer levels; the extra levels take
    // weight 0.
    const std::size_t levels = std::max(neededLevels, kBlurStopLevel);
    ensurePyramid(shown->width, shown->height, levels);

    // Downsample: level k from level k - 1, halfPixel of level k.
    for (std::size_t k = 1; k <= levels; ++k)
    {
        BlurLevel &level = pyramid_[k];
        const Image &above = k == 1 ? *shown : *pyramid_[k - 1].down;
        ops_.run(MPLSCompositorOps::DownsampleOp{
            .source = above, .target = *level.down, .halfPixel = halfPixelOf(level.width, level.height)});
    }

    // Upsample: level k - 1 from level k, halfPixel of level k, blended with level k - 1 before the
    // blur by the weight of level k, down to the final level.
    const Image *lower = pyramid_[levels].down.get();
    for (std::size_t k = levels; k > kBlurStopLevel; --k)
    {
        const BlurLevel &source = pyramid_[k];
        BlurLevel &target = pyramid_[k - 1];
        ops_.run(MPLSCompositorOps::UpsampleOp{.lower = *lower,
                                               .unblurred = *target.down,
                                               .mask = *refinedMask_,
                                               .target = *target.up,
                                               .halfPixel = halfPixelOf(source.width, source.height),
                                               .strength = blurStrength_,
                                               .focusPoint = blurFocusPoint_,
                                               .levelOffset = static_cast<float>(blurLevelOffset(k)),
                                               .levelScale = static_cast<float>(blurLevelScale(k)),
                                               .threshold = maskThreshold_});
        lower = target.up.get();
    }
    blurred_ = lower;
    draw_ = Draw::kBlurred;
}

void MPLSCompositor::draw(const Image &given) noexcept
{
    if (!refinedMask_)
    {
        return;
    }
    const Image &frame = composited_ ? *composite_ : given;
    switch (draw_)
    {
    case Draw::kRemoveBackground:
        ops_.run(
            MPLSCompositorOps::RemoveBackgroundOp{.frame = frame, .mask = *refinedMask_, .threshold = maskThreshold_});
        break;
    case Draw::kFrame:
        ops_.run(MPLSCompositorOps::DrawFrameOp{.frame = frame});
        break;
    case Draw::kBlurred:
        ops_.run(MPLSCompositorOps::DrawBlurredOp{.frame = frame,
                                                  .blurred = *blurred_,
                                                  .mask = *refinedMask_,
                                                  .strength = blurStrength_,
                                                  .focusPoint = blurFocusPoint_,
                                                  .levelOffset = 0.0F,
                                                  .levelScale = static_cast<float>(blurStopScale(kBlurStopLevel)),
                                                  .threshold = maskThreshold_});
        break;
    }
}

void MPLSCompositor::ensureRefinedMask(std::uint32_t width, std::uint32_t height)
{
    if (refinedMask_ && refinedMask_->width == width && refinedMask_->height == height)
    {
        return;
    }
    refinedMask_ = ops_.createImage(width, height, MPLSCompositorOps::Format::kMask);
}

void MPLSCompositor::ensureComposite(std::uint32_t width, std::uint32_t height)
{
    if (composite_ && composite_->width == width && composite_->height == height)
    {
        return;
    }
    composite_ = ops_.createImage(width, height, MPLSCompositorOps::Format::kColor);
}

void MPLSCompositor::ensureGuidedFilter(std::uint32_t width, std::uint32_t height)
{
    const std::uint32_t subWidth = (width + kGuidedFilterSubsampling - 1) / kGuidedFilterSubsampling;
    const std::uint32_t subHeight = (height + kGuidedFilterSubsampling - 1) / kGuidedFilterSubsampling;
    if (guidedInputs_ && guidedInputs_->width == subWidth && guidedInputs_->height == subHeight)
    {
        return;
    }
    guidedInputs_.reset();
    guidedInputs_ = ops_.createImage(subWidth, subHeight, MPLSCompositorOps::Format::kFloat);
    guidedHorizontal_ = ops_.createImage(subWidth, subHeight, MPLSCompositorOps::Format::kFloat);
    guidedMeans_ = ops_.createImage(subWidth, subHeight, MPLSCompositorOps::Format::kFloat);
    guidedCoefficients_ = ops_.createImage(subWidth, subHeight, MPLSCompositorOps::Format::kHalf);
}

// Algorithm 2 of He and Sun, "Fast Guided Filter" (2015), with a gray-scale guide: the guide and the input are
// subsampled by s, the means of I, p, I p and I I give a and b, their means are upsampled bilinearly, and q = mean(a) I
// + mean(b) at the full size. The box filter fmean is separable, and each pass counts only the texels inside the image,
// as the boxfilter of the paper's code divides by N.
void MPLSCompositor::runGuidedFilter(const Image &frame, const Image &probability)
{
    ensureRefinedMask(frame.width, frame.height);
    ensureGuidedFilter(frame.width, frame.height);
    ops_.run(MPLSCompositorOps::GuideOp{
        .frame = frame, .probability = probability, .target = *guidedInputs_, .threshold = kForegroundThreshold});
    ops_.run(MPLSCompositorOps::BoxFilterOp{
        .source = *guidedInputs_, .target = *guidedHorizontal_, .vertical = false, .radius = guidedFilterRadius_});
    ops_.run(MPLSCompositorOps::BoxFilterOp{
        .source = *guidedHorizontal_, .target = *guidedMeans_, .vertical = true, .radius = guidedFilterRadius_});
    // The inputs are no longer needed, so the coefficients take their image.
    ops_.run(MPLSCompositorOps::GuidedCoefficientsOp{
        .means = *guidedMeans_, .target = *guidedInputs_, .eps = guidedFilterEps_});
    ops_.run(MPLSCompositorOps::BoxFilterOp{
        .source = *guidedInputs_, .target = *guidedHorizontal_, .vertical = false, .radius = guidedFilterRadius_});
    ops_.run(MPLSCompositorOps::BoxFilterOp{
        .source = *guidedHorizontal_, .target = *guidedCoefficients_, .vertical = true, .radius = guidedFilterRadius_});
    ops_.run(MPLSCompositorOps::GuidedFinalizeOp{
        .frame = frame, .coefficients = *guidedCoefficients_, .target = *refinedMask_});
}

void MPLSCompositor::ensurePyramid(std::uint32_t width, std::uint32_t height, std::size_t levels)
{
    if (pyramid_.empty() || pyramid_[0].width != width || pyramid_[0].height != height)
    {
        pyramid_.clear();
        BlurLevel top;
        top.width = width;
        top.height = height;
        pyramid_.push_back(std::move(top));
    }
    while (pyramid_.size() <= levels)
    {
        const BlurLevel &above = pyramid_.back();
        BlurLevel level;
        level.width = blurLevelSize(above.width);
        level.height = blurLevelSize(above.height);
        level.down = ops_.createImage(level.width, level.height, MPLSCompositorOps::Format::kColor);
        level.up = ops_.createImage(level.width, level.height, MPLSCompositorOps::Format::kColor);
        pyramid_.push_back(std::move(level));
    }
}

} // namespace BackgroundRemoval
