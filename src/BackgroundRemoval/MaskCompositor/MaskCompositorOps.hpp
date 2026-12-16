// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>

namespace BackgroundRemoval
{

/// The passes MaskCompositor draws with, on a backend: the effect of OBS in the plugin (MaskCompositorOpsEffect), or
/// another one outside OBS. MaskCompositor decides which passes to run and with what parameters; a backend only runs
/// them.
///
/// Images are sampled at the centre of each texel, bilinearly with clamped addressing, as OBS samples a texture with a
/// linear sampler. A colour image holds the frame premultiplied, with 8 bits per channel as it is encoded; the draws
/// decode it from sRGB, as OBS draws an sRGB-aware filter (MaskCompositor::draw()).
class MaskCompositorOps
{
  public:
    /// The default radius of the box filter of the guided filter, in texels of its images; the window is 2 r + 1 texels
    /// wide.
    static constexpr int kGuidedFilterRadius = 4;

    /// The largest radius of BoxFilterOp.
    static constexpr int kMaxGuidedFilterRadius = 8;

    /// An image of the backend. Each backend derives its own, and takes only its own.
    struct Image
    {
        virtual ~Image() = default;

        std::uint32_t width = 0;
        std::uint32_t height = 0;

      protected:
        Image() = default;
        Image(const Image &) = default;
        auto operator=(const Image &) -> Image & = default;
        Image(Image &&) = default;
        auto operator=(Image &&) -> Image & = default;
    };

    enum class Format
    {
        /// One channel of 8 bits: a refined mask.
        kMask,
        /// RGBA of 8 bits, as the frame: a level of the blur pyramid.
        kColor,
        /// RGBA of 32-bit floats, read texel by texel and never sampled bilinearly: the sums of the guided filter.
        kFloat,
        /// RGBA of 16-bit floats, which every renderer can sample bilinearly: the coefficients of the guided filter.
        kHalf,
    };

    /// Refines the probability (in red) into target, of its size: each texel becomes the share of the foreground, a
    /// probability at least threshold, in the 5x5 window around it, counting only the texels inside the probability.
    struct RefineMaskOp
    {
        const Image &probability;
        Image &target;
        float threshold;
    };

    /// Copies the probability (in red) into target, of its size, unrefined.
    struct CopyMaskOp
    {
        const Image &probability;
        Image &target;
    };

    /// The inputs of the guided filter at the size of target, a kFloat image: the guide I, the Rec. 709 luma of frame
    /// as it is encoded, in red; the input p, 1 where probability (in red) reaches threshold and 0 elsewhere, in green;
    /// I p in blue and I I in alpha. frame and probability are sampled bilinearly at the uv of the texel.
    struct GuideOp
    {
        const Image &frame;
        const Image &probability;
        Image &target;
        float threshold;
    };

    /// The mean of each channel of source, a float image, over the radius texels on each side of the texel in one
    /// direction, counting only the texels inside source, into target of its size; radius is in [1,
    /// kMaxGuidedFilterRadius].
    struct BoxFilterOp
    {
        const Image &source;
        Image &target;
        bool vertical;
        int radius = kGuidedFilterRadius;
    };

    /// The coefficients of the guided filter from means, the box means of the channels of GuideOp: a = cov(I, p) /
    /// (var(I) + eps) in red and b = mean(p) - a mean(I) in green, into target of its size.
    struct GuidedCoefficientsOp
    {
        const Image &means;
        Image &target;
        float eps;
    };

    /// The output of the guided filter, q = mean(a) I + mean(b) clamped to [0, 1], into target, a kMask image of the
    /// size of frame. I is the luma of frame as GuideOp takes it, and coefficients, the box means of a and b in red and
    /// green, are sampled bilinearly.
    struct GuidedFinalizeOp
    {
        const Image &frame;
        const Image &coefficients;
        Image &target;
    };

    /// The downsample filter of Dual filtering, from source into target; halfPixel is half a texel of target in uv.
    struct DownsampleOp
    {
        const Image &source;
        Image &target;
        std::array<float, 2> halfPixel;
    };

    /// The upsample filter of Dual filtering from lower into target, blended with unblurred, the level of target
    /// before the blur, by the weight of the level for each fragment; halfPixel is half a texel of lower in uv. The
    /// weight follows mask mapped linearly on each side of threshold, so that threshold counts as 0.5.
    struct UpsampleOp
    {
        const Image &lower;
        const Image &unblurred;
        const Image &mask;
        Image &target;
        std::array<float, 2> halfPixel;
        float strength;
        float focusPoint;
        float levelOffset;
        float levelScale;
        float threshold;
    };

    /// Draws frame with the background removed: where mask is below threshold.
    struct RemoveBackgroundOp
    {
        const Image &frame;
        const Image &mask;
        float threshold;
    };

    /// Draws frame as it is.
    struct DrawFrameOp
    {
        const Image &frame;
    };

    /// Draws frame blended with blurred, a level of the blur pyramid magnified, by the weight of the levels down to it
    /// for each fragment, which follows mask as UpsampleOp does.
    struct DrawBlurredOp
    {
        const Image &frame;
        const Image &blurred;
        const Image &mask;
        float strength;
        float focusPoint;
        float levelOffset;
        float levelScale;
        float threshold;
    };

    virtual ~MaskCompositorOps() = default;

    /// @throws std::runtime_error when the image cannot be created.
    virtual auto createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image> = 0;

    virtual void run(const RefineMaskOp &op) noexcept = 0;
    virtual void run(const CopyMaskOp &op) noexcept = 0;
    virtual void run(const GuideOp &op) noexcept = 0;
    virtual void run(const BoxFilterOp &op) noexcept = 0;
    virtual void run(const GuidedCoefficientsOp &op) noexcept = 0;
    virtual void run(const GuidedFinalizeOp &op) noexcept = 0;
    virtual void run(const DownsampleOp &op) noexcept = 0;
    virtual void run(const UpsampleOp &op) noexcept = 0;

    /// The draws write the frame, at its size, to the output of the backend, in straight alpha.
    virtual void run(const RemoveBackgroundOp &op) noexcept = 0;
    virtual void run(const DrawFrameOp &op) noexcept = 0;
    virtual void run(const DrawBlurredOp &op) noexcept = 0;

  protected:
    MaskCompositorOps() = default;
    MaskCompositorOps(const MaskCompositorOps &) = default;
    auto operator=(const MaskCompositorOps &) -> MaskCompositorOps & = default;
    MaskCompositorOps(MaskCompositorOps &&) = default;
    auto operator=(MaskCompositorOps &&) -> MaskCompositorOps & = default;
};

} // namespace BackgroundRemoval
