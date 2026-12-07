// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace BackgroundRemoval
{

/// Experimental, for MPLSMacApplet: decides, from each processed frame, whether the next frame runs the network. A
/// frame that does not run it is composited with the foreground probability of the last frame that did. The plugin
/// does not have it; a gate that works out goes into the plugin.
///
/// The applet runs it in the closed loop that the plugin would: the plugin can read a frame back only one frame late,
/// in the next video_tick, so that the read-back does not wait for the GPU in video_render, and the decision for frame
/// N therefore rests on frame N - 1. The criterion is a placeholder, to be replaced by experiment: the next frame runs
/// the network when the model input differs from the input of the last frame that ran it by more than threshold() on
/// average. It uses no state but that input, and keeps the probability only for the criteria that will replace it.
///
/// Uses no graphics API.
class InferenceGate final
{
  public:
    static constexpr std::uint32_t kWidth = 256;
    static constexpr std::uint32_t kHeight = 144;
    static constexpr std::size_t kPixels = static_cast<std::size_t>(kWidth) * kHeight;

    /// The default of the placeholder criterion: the mean absolute difference of the B, G and R
    /// values of a pixel, in steps of 1/255, above which the next frame runs the network. Camera
    /// noise between frames is about 1 step.
    static constexpr double kDefaultThreshold = 2.0;

    /// The threshold of the placeholder criterion, in steps of 1/255. For experiments.
    [[nodiscard]] auto threshold() const noexcept -> double
    {
        return threshold_;
    }

    void setThreshold(double threshold) noexcept
    {
        threshold_ = threshold;
    }

    /// Observes a processed frame: its model input, kHeight rows of kWidth BGRA pixels, inputRowBytes
    /// apart, and its foreground probability, kHeight rows of kWidth bytes, probabilityRowBytes apart,
    /// or null when the frame did not run the network. Returns whether the next frame runs it.
    auto observe(const std::uint8_t *input, std::size_t inputRowBytes, const std::uint8_t *probability,
                 std::size_t probabilityRowBytes) noexcept -> bool
    {
        if (probability != nullptr)
        {
            for (std::uint32_t y = 0; y < kHeight; ++y)
            {
                const std::uint8_t *const inputRow = input + y * inputRowBytes;
                const std::uint8_t *const probabilityRow = probability + y * probabilityRowBytes;
                for (std::uint32_t x = 0; x < kWidth; ++x)
                {
                    const std::size_t pixel = static_cast<std::size_t>(y) * kWidth + x;
                    for (std::size_t channel = 0; channel < 3; ++channel)
                    {
                        reference_[pixel * 3 + channel] = inputRow[x * 4 + channel];
                    }
                    probability_[pixel] = probabilityRow[x];
                }
            }
            hasReference_ = true;
            difference_ = 0.0;
            return false;
        }

        if (!hasReference_)
        {
            return true;
        }

        std::uint64_t sum = 0;
        for (std::uint32_t y = 0; y < kHeight; ++y)
        {
            const std::uint8_t *const inputRow = input + y * inputRowBytes;
            for (std::uint32_t x = 0; x < kWidth; ++x)
            {
                const std::size_t pixel = static_cast<std::size_t>(y) * kWidth + x;
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    sum += static_cast<std::uint64_t>(
                        std::abs(static_cast<int>(inputRow[x * 4 + channel]) - reference_[pixel * 3 + channel]));
                }
            }
        }
        difference_ = static_cast<double>(sum) / static_cast<double>(kPixels * 3);
        return difference_ > threshold_;
    }

    /// The difference of the last observed frame from the reference, in steps of 1/255; 0 for a
    /// frame that ran the network. For experiments.
    [[nodiscard]] auto difference() const noexcept -> double
    {
        return difference_;
    }

    /// The foreground probability of the last frame that ran the network, kWidth x kHeight. For the
    /// criteria that will replace the placeholder.
    [[nodiscard]] auto probability() const noexcept -> const std::array<std::uint8_t, kPixels> &
    {
        return probability_;
    }

  private:
    /// The B, G and R values of the model input of the last frame that ran the network.
    std::array<std::uint8_t, kPixels * 3> reference_{};
    std::array<std::uint8_t, kPixels> probability_{};
    bool hasReference_ = false;
    double difference_ = 0.0;
    double threshold_ = kDefaultThreshold;
};

} // namespace BackgroundRemoval
