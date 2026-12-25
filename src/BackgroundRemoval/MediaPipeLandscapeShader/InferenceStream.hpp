// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "InferenceGate.hpp"

namespace BackgroundRemoval
{

/// Decides which video_render processes the frame and whether the network runs on it, and starts and ends the streams
/// of the inference gate (SP-00023 requirements 6, 8 and 9). It holds the gate of the current stream, and needs neither
/// libobs nor a graphics context.
class InferenceStream final
{
  public:
    using FrameRate = InferenceGate::FrameRate;

    /// The window W of the gate, 2 s, in milliseconds.
    static constexpr std::uint64_t kWindowMilliseconds = 2000;

    /// Whether the frame of this tick has yet to be processed.
    [[nodiscard]] auto frameDue() const noexcept -> bool
    {
        return frameDue_;
    }

    /// Whether the network runs on the frame that is due: on the first frame of a stream, and on every frame that the
    /// gate requests.
    [[nodiscard]] auto networkDue() const noexcept -> bool
    {
        return !gate_ || networkRequested_;
    }

    /// Records that the frame that was due has been processed, with the network run if networkDue(). The first frame
    /// starts a stream with F of the canvas, reduced, and T. Without F there is no gate, and every frame starts a
    /// stream.
    /// @throws std::bad_alloc when the gate cannot be created. The frame is then still due.
    void frameProcessed(std::optional<FrameRate> canvasRate, double tolerance)
    {
        const bool ranNetwork = networkDue();
        if (!gate_ && canvasRate)
        {
            gate_.emplace(InferenceGate::Parameters{
                .tolerance = tolerance,
                .windowFrames =
                    std::max<std::uint64_t>(InferenceGate::windowFrames(kWindowMilliseconds, *canvasRate), 1),
            });
            rate_ = *canvasRate;
        }
        ranNetwork_ = ranNetwork;
        frameDue_ = false;
    }

    /// Starts the frame of a tick, seconds after the last one. Ends the stream, or calls observe with its gate and
    /// whether the network ran on the last frame. observe passes that frame to the gate and returns whether the gate
    /// requests the network for the next one, or nothing if the gate did not record the frame, which ends the stream.
    /// observe must not throw.
    template <typename Observe>
    void tick(float seconds, std::optional<FrameRate> canvasRate, double tolerance, Observe &&observe) noexcept
    {
        const bool processed = !std::exchange(frameDue_, true);
        std::optional<bool> request;
        if (gate_ && processed && canvasRate && sameRate(*canvasRate, rate_) && ticksIn(seconds, rate_) == 1 &&
            tolerance == gate_->parameters().tolerance)
        {
            request = std::forward<Observe>(observe)(*gate_, ranNetwork_);
        }
        if (request)
        {
            networkRequested_ = *request;
        }
        else
        {
            // Nothing of the gate reaches the next stream (SP-00022 section 9.4).
            gate_.reset();
        }
    }

  private:
    static auto sameRate(FrameRate a, FrameRate b) noexcept -> bool
    {
        return a.numerator == b.numerator && a.denominator == b.denominator;
    }

    /// The ticks of the canvas that the seconds of video_tick span: 1, unless libobs skipped frames.
    static auto ticksIn(float seconds, FrameRate rate) noexcept -> long long
    {
        return std::llround(static_cast<double>(seconds) * static_cast<double>(rate.numerator) /
                            static_cast<double>(rate.denominator));
    }

    /// The gate of the current stream, with its T; empty while there is no stream.
    std::optional<InferenceGate> gate_;
    /// F of the current stream.
    FrameRate rate_{};
    /// Set on creation and by every tick, cleared once the frame has been processed.
    bool frameDue_ = true;
    /// Whether the network ran on the last processed frame.
    bool ranNetwork_ = false;
    /// The request of the gate for the next frame of the stream, as of the last tick that did not end it.
    bool networkRequested_ = false;
};

} // namespace BackgroundRemoval
