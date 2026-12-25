// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>

namespace BackgroundRemoval
{

/// Map the load budget to the gate tolerance by linear interpolation (SP-00023).
/// Clamp budgets to [0, 1] and treat NaN as zero.
inline constexpr auto toleranceFromBudget(double budget) noexcept -> double
{
    constexpr std::array<double, 5> kTolerances{16.0, 8.0, 4.0, 2.0, 1.0};
    const double position = (budget >= 0.0 ? std::min(budget, 1.0) : 0.0) * 4.0;
    const auto segment = std::min(static_cast<std::size_t>(position), std::size_t{3});
    const double fraction = position - static_cast<double>(segment);
    return kTolerances[segment] + (kTolerances[segment + 1] - kTolerances[segment]) * fraction;
}

/// The inference gate: after each processed frame, it decides whether the network runs on the next frame. A frame on
/// which the network does not run is composited with the foreground probability of the last frame on which it ran.
/// SP-00022 states the method; SP-00023 its application in MPLSPipeline, and the profile in README.md of MPLSApplet its
/// application there. This comment documents the code. It uses nothing of libobs, so that MPLSApplet builds it too.
///
/// Use: call observe() once for every processed frame, in order, with the model input of the frame and whether the
/// network ran on it. The return value applies to the next frame, as in the plugin, which reads a frame
/// back only in the next video_tick. observe() returns true after every frame until one on which the network ran. One
/// gate observes one stream (section 9.4 of SP-00022): it is created with T and M and has no operation that changes
/// them, and a new stream needs a new InferenceGate.
///
/// Correspondence with SP-00022:
///
/// | Method                       | Implementation                                                        |
/// |------------------------------|-----------------------------------------------------------------------|
/// | Y_t                          | luma_, after observe() for frame t                                    |
/// | Y_s                          | reference_                                                            |
/// | D_b(t, t-1)                  | differences(), as of the last frame not identical to its predecessor |
/// | hat D_b                      | deviations()                                                          |
/// | hat mu_b                     | floors()                                                              |
/// | T, M                         | Parameters::tolerance, Parameters::windowFrames                       |
/// | M = floor(W F)               | windowFrames(windowMilliseconds, frameRate), in integers              |
/// | t                            | frames_ - 1, after observe() for frame t                              |
/// | the recorded differences     | samples_                                                              |
///
/// - Luma is 0.2126 R + 0.7152 G + 0.0722 B of the stored 8-bit values, in float. Luma, differences and floors are
///   in steps, units of the stored 8-bit values.
/// - The top kTop rows are left out. The remaining 256 x 128 pixels form kColumns x kRows blocks of kBlockSize x
///   kBlockSize, numbered in rows from the top left. Block means are double.
/// - A frame is identical to its predecessor when every block difference is exactly 0. It adds no sample.
/// - After each frame t, the window keeps the samples of frames t - M to t, and always the most recent one.
/// - deviations() is zero, and nothing is exceeded, until a frame that ran the network has been observed.
/// - peakRatio() divides by the floor. A floor of 0, which a clipped block gives, makes the ratio infinite for any
///   difference and 0 for none.
///
/// Cost per frame: one pass over 32768 pixels, and kBlocks times the number of samples in the window for the floors,
/// at most M + 1: 61 samples at 30 fps and 2 s. Uses no graphics API.
class InferenceGate final
{
  public:
    static constexpr std::uint32_t kWidth = 256;
    static constexpr std::uint32_t kHeight = 144;
    /// The rows at the top that the gate does not look at.
    static constexpr std::uint32_t kTop = 16;
    static constexpr std::uint32_t kBlockSize = 32;
    static constexpr std::uint32_t kColumns = kWidth / kBlockSize;
    static constexpr std::uint32_t kRows = (kHeight - kTop) / kBlockSize;
    static constexpr std::size_t kBlocks = static_cast<std::size_t>(kColumns) * kRows;
    static_assert(kColumns * kBlockSize == kWidth && kTop + kRows * kBlockSize == kHeight);

    using Blocks = std::array<double, kBlocks>;

    /// F as the exact rational rate numerator / denominator, such as 30000 / 1001 for 29.97 frames per second.
    struct FrameRate
    {
        std::uint64_t numerator = 30;
        std::uint64_t denominator = 1;
    };

    /// M = floor(W F), computed exactly (section 9.3 of SP-00022) from W in whole milliseconds and F as a rational.
    [[nodiscard]] static constexpr auto windowFrames(std::uint64_t windowMilliseconds, FrameRate frameRate) noexcept
        -> std::uint64_t
    {
        return windowMilliseconds * frameRate.numerator / (1000 * frameRate.denominator);
    }

    /// The parameters with which a gate is created: T = 4 and M for W = 2 s at 30 frames per second by default, the
    /// starting values of section 10 of SP-00022. T must be at least 1, and M at least 1.
    struct Parameters
    {
        /// T: how many times its floor a block of a held frame may differ from s.
        double tolerance = 4.0;
        /// M: the frame periods that the window spans.
        std::uint64_t windowFrames = InferenceGate::windowFrames(2000, {});
    };

    /// A gate with the parameters by default.
    InferenceGate() = default;

    explicit InferenceGate(const Parameters &parameters) noexcept : parameters_(parameters)
    {
    }

    [[nodiscard]] auto parameters() const noexcept -> const Parameters &
    {
        return parameters_;
    }

    /// Observes the model input of a processed frame, kHeight rows of kWidth BGRA pixels, rowBytes apart, as the plugin
    /// stores it. ranNetwork tells whether the frame ran the network, so that it becomes s. Returns whether the next
    /// frame runs the network.
    auto observe(const std::uint8_t *input, std::size_t rowBytes, bool ranNetwork) -> bool
    {
        Blocks consecutive{};
        Blocks fromReference{};
        for (std::uint32_t y = kTop; y < kHeight; ++y)
        {
            const std::uint8_t *const row = input + y * rowBytes;
            const std::size_t offset = static_cast<std::size_t>(y - kTop) * kWidth;
            float *const lumaRow = luma_.data() + offset;
            float *const referenceRow = reference_.data() + offset;
            const std::size_t firstBlock = static_cast<std::size_t>((y - kTop) / kBlockSize) * kColumns;
            for (std::uint32_t x = 0; x < kWidth; ++x)
            {
                const std::uint8_t *const pixel = row + static_cast<std::size_t>(x) * 4;
                const float luma = 0.0722F * pixel[0] + 0.7152F * pixel[1] + 0.2126F * pixel[2];
                const std::size_t block = firstBlock + x / kBlockSize;
                consecutive[block] += std::abs(luma - lumaRow[x]);
                fromReference[block] += std::abs(luma - referenceRow[x]);
                lumaRow[x] = luma;
                if (ranNetwork)
                {
                    referenceRow[x] = luma;
                }
            }
        }
        constexpr double kPixelsPerBlock = static_cast<double>(kBlockSize) * kBlockSize;
        for (std::size_t block = 0; block < kBlocks; ++block)
        {
            consecutive[block] /= kPixelsPerBlock;
            fromReference[block] /= kPixelsPerBlock;
        }

        exceeded_ = false;
        peakRatio_ = 0.0;
        peakBlock_ = 0;
        duplicate_ = false;
        const bool first = !hasLuma_;
        hasLuma_ = true;
        const std::uint64_t frame = frames_++;
        hasReference_ = hasReference_ || ranNetwork;
        if (!first)
        {
            duplicate_ = std::ranges::all_of(consecutive, [](double difference) { return difference == 0.0; });
            if (!duplicate_)
            {
                differences_ = consecutive;
                samples_.push_back({.frame = frame, .differences = consecutive});
            }
        }
        while (samples_.size() > 1 && samples_.front().frame + parameters_.windowFrames < frame)
        {
            samples_.pop_front();
        }
        // Until a difference is recorded, the floors are 0, and so are the differences, so that only a difference
        // from s requests the network.
        floors_ = samples_.empty() ? Blocks{} : samples_.front().differences;
        for (const Sample &sample : samples_)
        {
            for (std::size_t block = 0; block < kBlocks; ++block)
            {
                floors_[block] = std::min(floors_[block], sample.differences[block]);
            }
        }

        if (!hasReference_)
        {
            deviations_ = Blocks{};
            return true;
        }
        // A frame that ran the network is judged by how far it moved from the frame before it.
        deviations_ = ranNetwork ? differences_ : fromReference;
        for (std::size_t block = 0; block < kBlocks; ++block)
        {
            const double deviation = deviations_[block];
            const double floor = floors_[block];
            const double ratio =
                floor > 0.0 ? deviation / floor : (deviation > 0.0 ? std::numeric_limits<double>::infinity() : 0.0);
            if (ratio > peakRatio_)
            {
                peakRatio_ = ratio;
                peakBlock_ = block;
            }
            exceeded_ = exceeded_ || deviation > parameters_.tolerance * floor;
        }
        return exceeded_;
    }

    /// Whether a block of the last observed frame differed from the s it was judged against by more than the
    /// tolerance allows, so that the next frame runs the network.
    [[nodiscard]] auto exceeded() const noexcept -> bool
    {
        return exceeded_;
    }

    /// Whether the last observed frame was identical to the one before it.
    [[nodiscard]] auto duplicate() const noexcept -> bool
    {
        return duplicate_;
    }

    /// The largest ratio of the difference of a block from s to its floor in the last observed frame: infinite for a
    /// difference over a floor of 0, and 0 when there was nothing to compare.
    [[nodiscard]] auto peakRatio() const noexcept -> double
    {
        return peakRatio_;
    }

    /// The block of peakRatio(), counted in rows from the top left.
    [[nodiscard]] auto peakBlock() const noexcept -> std::size_t
    {
        return peakBlock_;
    }

    /// The mean absolute difference of the luma of each block from the frame before, in steps, as of the last
    /// frame that was not identical to the one before it.
    [[nodiscard]] auto differences() const noexcept -> const Blocks &
    {
        return differences_;
    }

    /// The mean absolute difference of the luma of each block of the last observed frame from what it was judged
    /// against, in steps: from s for a frame that kept the mask, from the frame before for one that ran the
    /// network.
    [[nodiscard]] auto deviations() const noexcept -> const Blocks &
    {
        return deviations_;
    }

    /// The noise floor of each block, in steps.
    [[nodiscard]] auto floors() const noexcept -> const Blocks &
    {
        return floors_;
    }

  private:
    struct Sample
    {
        std::uint64_t frame;
        Blocks differences;
    };

    Parameters parameters_;
    /// The luma of the rows below kTop of the last frame and of s.
    std::array<float, static_cast<std::size_t>(kWidth) * (kHeight - kTop)> luma_{};
    std::array<float, static_cast<std::size_t>(kWidth) * (kHeight - kTop)> reference_{};
    /// The differences between consecutive frames that are not identical, over the window.
    std::deque<Sample> samples_;
    Blocks differences_{};
    Blocks deviations_{};
    Blocks floors_{};
    /// The frames observed so far.
    std::uint64_t frames_ = 0;
    bool hasLuma_ = false;
    bool hasReference_ = false;
    bool exceeded_ = false;
    bool duplicate_ = false;
    double peakRatio_ = 0.0;
    std::size_t peakBlock_ = 0;
};

} // namespace BackgroundRemoval
