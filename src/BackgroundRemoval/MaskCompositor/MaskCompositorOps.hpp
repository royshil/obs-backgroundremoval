// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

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
    };

    /// Refines the probability (in red) into target, of its size: each texel becomes the share of the foreground, a
    /// probability at least threshold, in the 5x5 window around it, counting only the texels inside the probability.
    struct RefineMaskOp
    {
        const Image &probability;
        Image &target;
        float threshold;
    };

    /// The downsample filter of Dual filtering, from source into target; halfPixel is half a texel of target in uv.
    struct DownsampleOp
    {
        const Image &source;
        Image &target;
        std::array<float, 2> halfPixel;
    };

    /// The upsample filter of Dual filtering from lower into target, blended with unblurred, the level of target
    /// before the blur, by the weight of the level for each fragment; halfPixel is half a texel of lower in uv.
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
    };

    /// Draws frame with the background, where mask is below 0.5, removed.
    struct RemoveBackgroundOp
    {
        const Image &frame;
        const Image &mask;
    };

    /// Draws frame as it is.
    struct DrawFrameOp
    {
        const Image &frame;
    };

    /// Draws frame blended with blurred, a level of the blur pyramid magnified, by the weight of the levels down to it
    /// for each fragment.
    struct DrawBlurredOp
    {
        const Image &frame;
        const Image &blurred;
        const Image &mask;
        float strength;
        float focusPoint;
        float levelOffset;
        float levelScale;
    };

    virtual ~MaskCompositorOps() = default;

    /// @throws std::runtime_error when the image cannot be created.
    virtual auto createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image> = 0;

    virtual void run(const RefineMaskOp &op) noexcept = 0;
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
