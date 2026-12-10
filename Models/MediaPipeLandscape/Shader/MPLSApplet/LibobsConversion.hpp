// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace BackgroundRemoval
{

/// Converts planar 4:2:2 YCbCr of 8 bits to BGRA as libobs converts the frames of an asynchronous source: the
/// I422_Reverse technique of format_conversion.effect, with the matrix and the range of video-matrices.c. Chroma is
/// sited left, so that an even pixel takes its own sample and an odd one the mean of the samples on its sides. The
/// components are clamped to the range, multiplied by the matrix, and stored in 8 bits.
class Yuv422Conversion final
{
  public:
    Yuv422Conversion(bool matrix601, bool fullRange) noexcept
    {
        const float kb = matrix601 ? 0.114F : 0.0722F;
        const float kr = matrix601 ? 0.299F : 0.2126F;
        const float kg = 1.0F - kb - kr;
        const float lumaScale = 255.0F / (fullRange ? 255.0F : 219.0F);
        const float chromaScale = 255.0F / (fullRange ? 127.5F : 112.0F);
        black_ = fullRange ? 0.0F : 16.0F / 255.0F;
        lumaMinimum_ = black_;
        lumaMaximum_ = fullRange ? 1.0F : 235.0F / 255.0F;
        chromaMinimum_ = fullRange ? 0.0F : 16.0F / 255.0F;
        chromaMaximum_ = fullRange ? 1.0F : 240.0F / 255.0F;
        lumaScale_ = lumaScale;
        redCr_ = chromaScale * (1.0F - kr);
        greenCb_ = chromaScale * (kb - 1.0F) * kb / kg;
        greenCr_ = chromaScale * (kr - 1.0F) * kr / kg;
        blueCb_ = chromaScale * (1.0F - kb);
    }

    /// Converts a frame of width x height, its planes one after another, to BGRA.
    void convert(const std::uint8_t *planes, std::size_t width, std::size_t height, std::uint8_t *bgra) const noexcept
    {
        const std::size_t chromaWidth = width / 2;
        const std::uint8_t *const lumaPlane = planes;
        const std::uint8_t *const cbPlane = planes + width * height;
        const std::uint8_t *const crPlane = cbPlane + chromaWidth * height;
        for (std::size_t y = 0; y < height; ++y)
        {
            const std::uint8_t *const luma = lumaPlane + y * width;
            const std::uint8_t *const cb = cbPlane + y * chromaWidth;
            const std::uint8_t *const cr = crPlane + y * chromaWidth;
            std::uint8_t *const out = bgra + y * width * 4;
            for (std::size_t x = 0; x < width; ++x)
            {
                const std::size_t left = x / 2;
                const std::size_t right = (x % 2 == 0) ? left : std::min(left + 1, chromaWidth - 1);
                const float sampleCb = (static_cast<float>(cb[left]) + static_cast<float>(cb[right])) / 510.0F;
                const float sampleCr = (static_cast<float>(cr[left]) + static_cast<float>(cr[right])) / 510.0F;
                const float l = std::clamp(static_cast<float>(luma[x]) / 255.0F, lumaMinimum_, lumaMaximum_);
                const float u = std::clamp(sampleCb, chromaMinimum_, chromaMaximum_) - kChromaMiddle;
                const float v = std::clamp(sampleCr, chromaMinimum_, chromaMaximum_) - kChromaMiddle;
                const float base = lumaScale_ * (l - black_);
                out[x * 4 + 0] = store(base + blueCb_ * u);
                out[x * 4 + 1] = store(base + greenCb_ * u + greenCr_ * v);
                out[x * 4 + 2] = store(base + redCr_ * v);
                out[x * 4 + 3] = 255;
            }
        }
    }

  private:
    static constexpr float kChromaMiddle = 128.0F / 255.0F;

    static auto store(float value) noexcept -> std::uint8_t
    {
        return static_cast<std::uint8_t>(std::clamp(value, 0.0F, 1.0F) * 255.0F + 0.5F);
    }

    float black_ = 0.0F;
    float lumaMinimum_ = 0.0F;
    float lumaMaximum_ = 1.0F;
    float chromaMinimum_ = 0.0F;
    float chromaMaximum_ = 1.0F;
    float lumaScale_ = 1.0F;
    float redCr_ = 0.0F;
    float greenCb_ = 0.0F;
    float greenCr_ = 0.0F;
    float blueCb_ = 0.0F;
};

} // namespace BackgroundRemoval
