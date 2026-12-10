// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace BackgroundRemoval
{

/// The model input of a frame, made as the plugin draws its target into it: one bilinear sample per model pixel, at its
/// centre, over the whole frame, rounded to 8 bits as the plugin's input render target stores it. For the tools of
/// MPLSApplet, which take frames from a camera or a recording instead of from OBS.
///
/// Uses no graphics API.
class ModelInput final
{
  public:
    static constexpr std::size_t kWidth = 256;
    static constexpr std::size_t kHeight = 144;

    /// The input as RGBA floats in [0, 1], before it is rounded.
    std::vector<float> input = std::vector<float>(kWidth * kHeight * 4);
    /// The input rounded to 8 bits, in RGBA as the network reads it.
    std::vector<std::uint8_t> roundedInput = std::vector<std::uint8_t>(kWidth * kHeight * 4);
    /// The same in BGRA, as the plugin stores it in its model input texture, from which a gate in the plugin would read
    /// it back.
    std::vector<std::uint8_t> storedInput = std::vector<std::uint8_t>(kWidth * kHeight * 4);

    /// Shrinks a frame of BGRA pixels of 8 bits to input.
    void shrink(const std::uint8_t *bgra, std::size_t width, std::size_t height, std::size_t rowBytes)
    {
        if (width != frameWidth_ || height != frameHeight_)
        {
            columns_ = std::make_unique<Taps>(width, kWidth);
            rows_ = std::make_unique<Taps>(height, kHeight);
            frameWidth_ = width;
            frameHeight_ = height;
        }
        for (std::size_t y = 0; y < kHeight; ++y)
        {
            const std::uint8_t *const top = bgra + rows_->first[y] * rowBytes;
            const std::uint8_t *const bottom = bgra + rows_->second[y] * rowBytes;
            const float wy = rows_->weight[y];
            for (std::size_t x = 0; x < kWidth; ++x)
            {
                const std::size_t left = columns_->first[x] * 4;
                const std::size_t right = columns_->second[x] * 4;
                const float wx = columns_->weight[x];
                float *const output = input.data() + (y * kWidth + x) * 4;
                // BGRA to RGBA.
                constexpr std::array<std::size_t, 4> kChannel{2, 1, 0, 3};
                for (std::size_t c = 0; c < 4; ++c)
                {
                    const std::size_t channel = kChannel[c];
                    const float upper = top[left + channel] + (top[right + channel] - top[left + channel]) * wx;
                    const float lower =
                        bottom[left + channel] + (bottom[right + channel] - bottom[left + channel]) * wx;
                    output[c] = (upper + (lower - upper) * wy) / 255.0F;
                }
            }
        }
    }

    /// Rounds input to 8 bits, as a render target of BGRA8 stores it, into roundedInput and storedInput.
    void store() noexcept
    {
        for (std::size_t pixel = 0; pixel < kWidth * kHeight; ++pixel)
        {
            const float *const rgba = input.data() + pixel * 4;
            std::uint8_t *const rounded = roundedInput.data() + pixel * 4;
            for (std::size_t c = 0; c < 4; ++c)
            {
                rounded[c] = static_cast<std::uint8_t>(std::lround(std::clamp(rgba[c], 0.0F, 1.0F) * 255.0F));
            }
            std::uint8_t *const bgra = storedInput.data() + pixel * 4;
            bgra[0] = rounded[2];
            bgra[1] = rounded[1];
            bgra[2] = rounded[0];
            bgra[3] = rounded[3];
        }
    }

  private:
    /// The taps of a bilinear sample at the centre of each of outputSize pixels over inputSize pixels, as a sampler
    /// with linear filtering and clamped addressing takes them.
    struct Taps
    {
        std::vector<std::size_t> first;
        std::vector<std::size_t> second;
        std::vector<float> weight;

        Taps(std::size_t inputSize, std::size_t outputSize)
        {
            const auto last = static_cast<std::ptrdiff_t>(inputSize) - 1;
            for (std::size_t i = 0; i < outputSize; ++i)
            {
                const double position =
                    (static_cast<double>(i) + 0.5) * static_cast<double>(inputSize) / static_cast<double>(outputSize) -
                    0.5;
                const double base = std::floor(position);
                const auto index = static_cast<std::ptrdiff_t>(base);
                first.push_back(static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(index, 0, last)));
                second.push_back(static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(index + 1, 0, last)));
                weight.push_back(static_cast<float>(position - base));
            }
        }
    };

    std::size_t frameWidth_ = 0;
    std::size_t frameHeight_ = 0;
    std::unique_ptr<Taps> columns_;
    std::unique_ptr<Taps> rows_;
};

} // namespace BackgroundRemoval
