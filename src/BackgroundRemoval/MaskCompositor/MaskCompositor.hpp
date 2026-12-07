// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "MaskCompositorOps.hpp"

namespace BackgroundRemoval
{

/// Draws a source frame with a foreground probability mask, with the passes of a backend (MaskCompositorOps).
///
/// The probability is first refined at its own size: each texel becomes the share of the
/// foreground (probability at least kForegroundThreshold) in the 5x5 window around it, counting
/// only the texels inside the mask. The refined mask is sampled bilinearly at the frame size, and
/// a pixel is in the foreground when the share is at least 0.5.
///
/// The background is either removed (made transparent), or the whole frame is drawn opaque with a
/// focal blur: Dual filtering (Bjorge, SIGGRAPH 2015) whose amount at each pixel grows with the
/// distance of the pixel from the focus point in mask space, up to the strength.
///
/// It decides which passes to run and with what parameters, and depends on no graphics API. Use it
/// as its backend requires, such as inside the OBS graphics context for MaskCompositorOpsEffect.
class MaskCompositor final
{
  public:
    using Image = MaskCompositorOps::Image;

    /// The largest blur strength.
    static constexpr float kMaxBlurStrength = 20.0F;

    /// The foreground probability threshold of the refinement, the one the model is trained for.
    static constexpr float kForegroundThreshold = 0.5F;

    /// Draws with the passes of ops, which it borrows.
    explicit MaskCompositor(MaskCompositorOps &ops) noexcept;
    ~MaskCompositor() noexcept;

    MaskCompositor(const MaskCompositor &) = delete;
    auto operator=(const MaskCompositor &) -> MaskCompositor & = delete;
    MaskCompositor(MaskCompositor &&) = delete;
    auto operator=(MaskCompositor &&) -> MaskCompositor & = delete;

    /// Blurs instead of removing the background; default false.
    void setBlurEnabled(bool value) noexcept;

    /// Sets the blur strength in [0, kMaxBlurStrength], default 4; zero leaves the frame sharp.
    /// Strength s blurs as much (by variance) as s iterations of the Kawase blur this replaces.
    void setBlurStrength(float value) noexcept;

    /// Sets where the frame is sharp in [0, 1], default 0: 0 focuses on the foreground and 1 on the
    /// background. The blur grows with the distance from it in mask space.
    void setBlurFocusPoint(float value) noexcept;

    /// Refines the probability mask (an image of any size, the probability in red), and blurs
    /// frame when blur is enabled, into images of the compositor. Call it every frame before
    /// draw(). With MaskCompositorOpsEffect, call it while the caller's render state is saved: it
    /// changes the render target, projection, viewport and blend state.
    /// @throws std::runtime_error when an image cannot be created.
    void prepare(const Image &frame, const Image &probability);

    /// Draws the composited frame, with the mask of the latest prepare(), to the output of the
    /// backend, in straight alpha. The frame is decoded from sRGB, so its alpha divides and the
    /// output blends in linear space, as OBS draws an sRGB-aware filter. frame is the one given to
    /// the latest prepare().
    void draw(const Image &frame) noexcept;

    /// The refined mask of the latest prepare(): the share of the foreground in one channel of 8
    /// bits, at the size of the probability mask, or null before the first. For tests and
    /// diagnostics.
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
    void ensurePyramid(std::uint32_t width, std::uint32_t height, std::size_t levels);

    MaskCompositorOps &ops_;

    bool blurEnabled_ = false;
    float blurStrength_ = 4.0F;
    float blurFocusPoint_ = 0.0F;

    /// The share of the foreground, at the size of the probability mask.
    std::unique_ptr<Image> refinedMask_;

    /// The blur pyramid, from level 0 (the frame size) down to the deepest level created so far.
    std::vector<BlurLevel> pyramid_;
    /// What draw() draws: the background removed, the frame as it is for a blur of strength 0, or
    /// the frame blended with pyramid level kBlurStopLevel.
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
