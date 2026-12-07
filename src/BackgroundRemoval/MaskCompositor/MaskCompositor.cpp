// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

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
    ensureRefinedMask(probability.width, probability.height);
    ops_.run(MaskCompositorOps::RefineMaskOp{
        .probability = probability, .target = *refinedMask_, .threshold = kForegroundThreshold});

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
                                               .levelScale = static_cast<float>(blurLevelScale(k))});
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
        ops_.run(MaskCompositorOps::RemoveBackgroundOp{.frame = frame, .mask = *refinedMask_});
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
                                                  .levelScale = static_cast<float>(blurStopScale(kBlurStopLevel))});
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
