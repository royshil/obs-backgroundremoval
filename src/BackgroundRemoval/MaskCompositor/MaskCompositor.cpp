// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MaskCompositor.hpp"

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

MaskCompositor::MaskCompositor(MaskCompositorOps &ops) noexcept : ops_(ops)
{
}

MaskCompositor::~MaskCompositor() noexcept = default;

void MaskCompositor::setMaskRefinement(MaskRefinement value) noexcept
{
    maskRefinement_ = value;
}

void MaskCompositor::setMaskThreshold(float value) noexcept
{
    maskThreshold_ = finiteClamp(value, 0.0F, 1.0F, kForegroundThreshold);
}

void MaskCompositor::setGuidedFilterEps(float value) noexcept
{
    guidedFilterEps_ = value > 0.0F ? finiteClamp(value, kMinGuidedFilterEps, kMaxGuidedFilterEps, kGuidedFilterEps)
                                    : kGuidedFilterEps;
}

void MaskCompositor::setGuidedFilterRadius(int value) noexcept
{
    guidedFilterRadius_ = std::clamp(value, 1, MaskCompositorOps::kMaxGuidedFilterRadius);
}

void MaskCompositor::setBlurEnabled(bool value) noexcept
{
    blurEnabled_ = value;
}

void MaskCompositor::setBlurStrength(float value) noexcept
{
    blurStrength_ = finiteClamp(value, 0.0F, kMaxBlurStrength, 4.0F);
}

void MaskCompositor::setBlurFocusPoint(float value) noexcept
{
    blurFocusPoint_ = finiteClamp(value, 0.0F, 1.0F, 0.0F);
}

void MaskCompositor::prepare(const Image &frame, const Image &probability)
{
    draw_ = Draw::kRemoveBackground;
    if (maskRefinement_ == MaskRefinement::kGuidedFilter)
    {
        runGuidedFilter(frame, probability);
    }
    else if (maskRefinement_ == MaskRefinement::kNone)
    {
        ensureRefinedMask(probability.width, probability.height);
        ops_.run(MaskCompositorOps::CopyMaskOp{.probability = probability, .target = *refinedMask_});
    }
    else
    {
        ensureRefinedMask(probability.width, probability.height);
        ops_.run(MaskCompositorOps::RefineMaskOp{
            .probability = probability, .target = *refinedMask_, .threshold = kForegroundThreshold});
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
    ensurePyramid(frame.width, frame.height, levels);

    // Downsample: level k from level k - 1, halfPixel of level k.
    for (std::size_t k = 1; k <= levels; ++k)
    {
        BlurLevel &level = pyramid_[k];
        const Image &above = k == 1 ? frame : *pyramid_[k - 1].down;
        ops_.run(MaskCompositorOps::DownsampleOp{
            .source = above, .target = *level.down, .halfPixel = halfPixelOf(level.width, level.height)});
    }

    // Upsample: level k - 1 from level k, halfPixel of level k, blended with level k - 1 before the
    // blur by the weight of level k, down to the final level.
    const Image *lower = pyramid_[levels].down.get();
    for (std::size_t k = levels; k > kBlurStopLevel; --k)
    {
        const BlurLevel &source = pyramid_[k];
        BlurLevel &target = pyramid_[k - 1];
        ops_.run(MaskCompositorOps::UpsampleOp{.lower = *lower,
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

void MaskCompositor::draw(const Image &frame) noexcept
{
    if (!refinedMask_)
    {
        return;
    }
    switch (draw_)
    {
    case Draw::kRemoveBackground:
        ops_.run(
            MaskCompositorOps::RemoveBackgroundOp{.frame = frame, .mask = *refinedMask_, .threshold = maskThreshold_});
        break;
    case Draw::kFrame:
        ops_.run(MaskCompositorOps::DrawFrameOp{.frame = frame});
        break;
    case Draw::kBlurred:
        ops_.run(MaskCompositorOps::DrawBlurredOp{.frame = frame,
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

void MaskCompositor::ensureRefinedMask(std::uint32_t width, std::uint32_t height)
{
    if (refinedMask_ && refinedMask_->width == width && refinedMask_->height == height)
    {
        return;
    }
    refinedMask_ = ops_.createImage(width, height, MaskCompositorOps::Format::kMask);
}

void MaskCompositor::ensureGuidedFilter(std::uint32_t width, std::uint32_t height)
{
    const std::uint32_t subWidth = (width + kGuidedFilterSubsampling - 1) / kGuidedFilterSubsampling;
    const std::uint32_t subHeight = (height + kGuidedFilterSubsampling - 1) / kGuidedFilterSubsampling;
    if (guidedInputs_ && guidedInputs_->width == subWidth && guidedInputs_->height == subHeight)
    {
        return;
    }
    guidedInputs_.reset();
    guidedInputs_ = ops_.createImage(subWidth, subHeight, MaskCompositorOps::Format::kFloat);
    guidedHorizontal_ = ops_.createImage(subWidth, subHeight, MaskCompositorOps::Format::kFloat);
    guidedMeans_ = ops_.createImage(subWidth, subHeight, MaskCompositorOps::Format::kFloat);
    guidedCoefficients_ = ops_.createImage(subWidth, subHeight, MaskCompositorOps::Format::kHalf);
}

// Algorithm 2 of He and Sun, "Fast Guided Filter" (2015), with a gray-scale guide: the guide and the input are
// subsampled by s, the means of I, p, I p and I I give a and b, their means are upsampled bilinearly, and q = mean(a) I
// + mean(b) at the full size. The box filter fmean is separable, and each pass counts only the texels inside the image,
// as the boxfilter of the paper's code divides by N.
void MaskCompositor::runGuidedFilter(const Image &frame, const Image &probability)
{
    ensureRefinedMask(frame.width, frame.height);
    ensureGuidedFilter(frame.width, frame.height);
    ops_.run(MaskCompositorOps::GuideOp{
        .frame = frame, .probability = probability, .target = *guidedInputs_, .threshold = kForegroundThreshold});
    ops_.run(MaskCompositorOps::BoxFilterOp{
        .source = *guidedInputs_, .target = *guidedHorizontal_, .vertical = false, .radius = guidedFilterRadius_});
    ops_.run(MaskCompositorOps::BoxFilterOp{
        .source = *guidedHorizontal_, .target = *guidedMeans_, .vertical = true, .radius = guidedFilterRadius_});
    // The inputs are no longer needed, so the coefficients take their image.
    ops_.run(MaskCompositorOps::GuidedCoefficientsOp{
        .means = *guidedMeans_, .target = *guidedInputs_, .eps = guidedFilterEps_});
    ops_.run(MaskCompositorOps::BoxFilterOp{
        .source = *guidedInputs_, .target = *guidedHorizontal_, .vertical = false, .radius = guidedFilterRadius_});
    ops_.run(MaskCompositorOps::BoxFilterOp{
        .source = *guidedHorizontal_, .target = *guidedCoefficients_, .vertical = true, .radius = guidedFilterRadius_});
    ops_.run(MaskCompositorOps::GuidedFinalizeOp{
        .frame = frame, .coefficients = *guidedCoefficients_, .target = *refinedMask_});
}

void MaskCompositor::ensurePyramid(std::uint32_t width, std::uint32_t height, std::size_t levels)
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
        level.down = ops_.createImage(level.width, level.height, MaskCompositorOps::Format::kColor);
        level.up = ops_.createImage(level.width, level.height, MaskCompositorOps::Format::kColor);
        pyramid_.push_back(std::move(level));
    }
}

} // namespace BackgroundRemoval
