// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// Runs the checks of section 16.3 of SP-00022: the rule of SP-00022 and its recommended mutations of section
// 16.1, in the closed loop of section 9.5, on inputs drawn from the distributions stated there, counting the inferences
// per second. It checks that the required mutations that the domain makes systematic keep the mask on frames for which
// the rule, on the same history, requests the network. It then runs InferenceGate on the same distributions, laid out
// on its own blocks, and checks that it makes the decisions of the rule on every frame. The frames are synthetic, with
// no GPU.

#include <BackgroundRemoval/MediaPipeLandscapeShader/InferenceGate.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <numbers>
#include <random>
#include <string>
#include <vector>

using BackgroundRemoval::InferenceGate;

namespace
{

int failures = 0;

void expect(bool condition, const std::string &what)
{
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what.c_str());
    failures += condition ? 0 : 1;
}

enum class Mutation
{
    None,
    GreaterOrEqual,
    SmallestFloor,
    Rounded,
    DuplicateNotSource,
};

/// The rule and its recommended mutations, measured by their rates.
constexpr std::array kRecommended = {Mutation::None, Mutation::GreaterOrEqual, Mutation::SmallestFloor};

/// The required mutations that the domain makes systematic, checked frame by frame.
constexpr std::array kSystematic = {Mutation::Rounded, Mutation::DuplicateNotSource};

auto name(Mutation mutation) -> const char *
{
    switch (mutation)
    {
    case Mutation::None:
        return "Rule";
    case Mutation::GreaterOrEqual:
        return ">=";
    case Mutation::SmallestFloor:
        return "Smallest floor";
    case Mutation::Rounded:
        return "Rounded";
    case Mutation::DuplicateNotSource:
        return "Dup. not source";
    }
    return "";
}

/// Frames of luma, block by block: the pixels of block b are those from b * pixels, each block in rows.
using Frame = std::vector<float>;

/// The rule of section 8, written from SP-00022 for any number of blocks, with one mutation of section 16.1 at most.
/// The sums of a block run in the order of its pixels, as in InferenceGate.
class Rule final
{
  public:
    Rule(std::size_t blocks, std::size_t pixels, double tolerance, std::uint64_t window, Mutation mutation)
        : blocks_(blocks), pixels_(pixels), tolerance_(tolerance), window_(window), mutation_(mutation)
    {
    }

    auto observe(const Frame &frame, bool ran) -> bool
    {
        const std::uint64_t t = frames_++;
        std::vector<double> consecutive(blocks_);
        std::vector<double> fromSource(blocks_);
        bool duplicate = t > 0;
        for (std::size_t block = 0; block < blocks_; ++block)
        {
            double sum = 0.0;
            double sumFromSource = 0.0;
            for (std::size_t pixel = block * pixels_; pixel < (block + 1) * pixels_; ++pixel)
            {
                if (t > 0)
                {
                    sum += std::abs(frame[pixel] - previous_[pixel]);
                }
                if (!source_.empty())
                {
                    sumFromSource += std::abs(frame[pixel] - source_[pixel]);
                }
            }
            duplicate = duplicate && sum == 0.0;
            consecutive[block] = round(sum / static_cast<double>(pixels_));
            fromSource[block] = round(sumFromSource / static_cast<double>(pixels_));
        }
        previous_ = frame;
        // Steps 1 and 2.
        if (t > 0 && !duplicate)
        {
            record_.push_back({t, consecutive});
        }
        while (record_.size() > 1 && t - record_.front().first > window_)
        {
            record_.pop_front();
        }
        if (ran && !(mutation_ == Mutation::DuplicateNotSource && duplicate && !source_.empty()))
        {
            source_ = frame;
        }
        // Step 3.
        ranAny_ = ranAny_ || ran;
        if (!ranAny_)
        {
            return true;
        }
        // Steps 4 to 6.
        std::vector<double> floors(blocks_, 0.0);
        if (!record_.empty())
        {
            floors = record_.front().second;
            for (const auto &[index, differences] : record_)
            {
                for (std::size_t block = 0; block < blocks_; ++block)
                {
                    floors[block] = std::min(floors[block], differences[block]);
                }
            }
        }
        if (mutation_ == Mutation::SmallestFloor)
        {
            std::ranges::fill(floors, *std::ranges::min_element(floors));
        }
        const std::vector<double> latest = record_.empty() ? std::vector<double>(blocks_, 0.0) : record_.back().second;
        const std::vector<double> &prediction = ran ? latest : fromSource;
        for (std::size_t block = 0; block < blocks_; ++block)
        {
            const double bound = tolerance_ * floors[block];
            if (mutation_ == Mutation::GreaterOrEqual ? prediction[block] >= bound : prediction[block] > bound)
            {
                return true;
            }
        }
        return false;
    }

  private:
    auto round(double difference) const -> double
    {
        switch (mutation_)
        {
        case Mutation::Rounded:
            return std::floor(difference + 0.5);
        default:
            return difference;
        }
    }

    std::size_t blocks_;
    std::size_t pixels_;
    double tolerance_;
    std::uint64_t window_;
    Mutation mutation_;
    std::uint64_t frames_ = 0;
    Frame previous_;
    Frame source_;
    std::deque<std::pair<std::uint64_t, std::vector<double>>> record_;
    bool ranAny_ = false;
};

/// The inputs of section 16.3.
enum class Input
{
    NoiseHalf,
    NoiseOne,
    NoiseTwo,
    NoiseDiffers,
    Clipped,
    RepeatsInMotion,
};

constexpr std::array kInputs = {Input::NoiseHalf,    Input::NoiseOne, Input::NoiseTwo,
                                Input::NoiseDiffers, Input::Clipped,  Input::RepeatsInMotion};

auto name(Input input) -> const char *
{
    switch (input)
    {
    case Input::NoiseHalf:
        return "Noise, sigma 0.5";
    case Input::NoiseOne:
        return "Noise, sigma 1";
    case Input::NoiseTwo:
        return "Noise, sigma 2";
    case Input::NoiseDiffers:
        return "Noise that differs";
    case Input::Clipped:
        return "A clipped block";
    case Input::RepeatsInMotion:
        return "Repeats in motion";
    }
    return "";
}

constexpr double kFrameRate = 30.0;
constexpr double kSeconds = 20.0;
constexpr double kTolerance = 4.0;
constexpr std::uint64_t kWindowFrames = BackgroundRemoval::InferenceGate::windowFrames(2000, {.numerator = 30});
constexpr int kFrames = static_cast<int>(kFrameRate * kSeconds);

/// Draws the frames of an input on blocks of the given number of pixels, columns pixels wide.
auto draw(Input input, std::size_t blocks, std::size_t pixels, std::size_t columns, unsigned seed) -> std::vector<Frame>
{
    constexpr std::array kSpreads = {0.5, 0.5, 1.0, 1.0, 2.0, 2.0, 4.0, 4.0};
    std::mt19937 random(seed);
    std::normal_distribution<double> normal;
    std::vector<Frame> frames;
    for (int t = 0; t < kFrames; ++t)
    {
        if (input == Input::RepeatsInMotion && t % 2 == 1)
        {
            frames.push_back(frames.back());
            continue;
        }
        Frame frame(blocks * pixels);
        const double seconds = t / kFrameRate;
        for (std::size_t block = 0; block < blocks; ++block)
        {
            double sigma = 1.0;
            switch (input)
            {
            case Input::NoiseHalf:
                sigma = 0.5;
                break;
            case Input::NoiseTwo:
                sigma = 2.0;
                break;
            case Input::NoiseDiffers:
                sigma = kSpreads[block % kSpreads.size()];
                break;
            default:
                break;
            }
            for (std::size_t pixel = 0; pixel < pixels; ++pixel)
            {
                double value = 100.0 + sigma * normal(random);
                if (input == Input::RepeatsInMotion && block == 0 && seconds >= 5.0 && seconds < 15.0)
                {
                    const double x = static_cast<double>(pixel % columns);
                    value += 30.0 * std::sin(1.4 * std::numbers::pi * t / kFrameRate + x / 8.0);
                }
                if (input == Input::Clipped && block == blocks - 1)
                {
                    value = 255.0;
                }
                const auto byte = static_cast<std::uint8_t>(std::clamp(std::round(value), 0.0, 255.0));
                // The luma that InferenceGate computes from a gray pixel of this value.
                frame[block * pixels + pixel] = 0.0722F * byte + 0.7152F * byte + 0.2126F * byte;
            }
        }
        frames.push_back(std::move(frame));
    }
    return frames;
}

/// Runs the closed loop of section 9.5 and returns the inferences per second: the network runs on the first
/// frame and on every frame that requests it, except that a requested duplicate of a frame on which the network ran is
/// composited with that frame's mask and is not counted.
auto inferencesPerSecond(const std::vector<Frame> &frames, Rule rule) -> double
{
    int inferences = 0;
    bool request = true;
    bool previousRan = false;
    for (std::size_t t = 0; t < frames.size(); ++t)
    {
        const bool duplicate = t > 0 && frames[t] == frames[t - 1];
        const bool ran = request;
        inferences += ran && !(duplicate && previousRan) ? 1 : 0;
        request = rule.observe(frames[t], ran);
        previousRan = ran;
    }
    return inferences / kSeconds;
}

/// Runs the closed loop of section 9.5 driven by a mutation, and the rule on the same frames and runs, and returns the
/// frames for which the rule requests the network and the mutation does not.
auto missedRequests(const std::vector<Frame> &frames, std::size_t blocks, std::size_t pixels, Mutation mutation) -> int
{
    Rule mutant(blocks, pixels, kTolerance, kWindowFrames, mutation);
    Rule rule(blocks, pixels, kTolerance, kWindowFrames, Mutation::None);
    int missed = 0;
    bool request = true;
    for (const Frame &frame : frames)
    {
        const bool ran = request;
        request = mutant.observe(frame, ran);
        missed += rule.observe(frame, ran) && !request ? 1 : 0;
    }
    return missed;
}

/// Runs InferenceGate and the rule, on its blocks, in the closed loop of the rule, and returns the frames on which
/// their requests differ.
auto disagreements(Input input, unsigned seed) -> int
{
    constexpr std::size_t kSide = InferenceGate::kBlockSize;
    constexpr std::size_t kPixels = kSide * kSide;
    const std::vector<Frame> frames = draw(input, InferenceGate::kBlocks, kPixels, kSide, seed);
    InferenceGate gate({.tolerance = kTolerance, .windowFrames = kWindowFrames});
    Rule rule(InferenceGate::kBlocks, kPixels, kTolerance, kWindowFrames, Mutation::None);
    constexpr std::size_t kRowBytes = static_cast<std::size_t>(InferenceGate::kWidth) * 4;
    std::vector<std::uint8_t> image(kRowBytes * InferenceGate::kHeight, 0);
    int differing = 0;
    bool request = true;
    for (const Frame &frame : frames)
    {
        for (std::size_t block = 0; block < InferenceGate::kBlocks; ++block)
        {
            const std::size_t left = (block % InferenceGate::kColumns) * kSide;
            const std::size_t top = InferenceGate::kTop + (block / InferenceGate::kColumns) * kSide;
            for (std::size_t pixel = 0; pixel < kPixels; ++pixel)
            {
                // Recovers the byte from the luma of a gray pixel, which is within rounding of it.
                const auto byte = static_cast<std::uint8_t>(std::lround(frame[block * kPixels + pixel]));
                std::uint8_t *const bgra =
                    image.data() + (top + pixel / kSide) * kRowBytes + (left + pixel % kSide) * 4;
                bgra[0] = bgra[1] = bgra[2] = byte;
                bgra[3] = 255;
            }
        }
        const bool ran = request;
        const bool gateRequest = gate.observe(image.data(), kRowBytes, ran);
        request = rule.observe(frame, ran);
        differing += gateRequest != request ? 1 : 0;
    }
    return differing;
}

} // namespace

auto main() -> int
{
    constexpr unsigned kSeed = 1;
    constexpr std::size_t kBlocks = 8;
    constexpr std::size_t kSide = 8;
    std::printf("Inferences per second, K = %zu blocks of %zu pixels, F = %.0f, W = 2 s, T = %.0f, %.0f s\n", kBlocks,
                kSide * kSide, kFrameRate, kTolerance, kSeconds);
    std::printf("%-20s", "Input");
    for (const Mutation mutation : kRecommended)
    {
        std::printf("%16s", name(mutation));
    }
    std::printf("\n");
    std::array<double, kRecommended.size()> largestRatio{};
    for (const Input input : kInputs)
    {
        const std::vector<Frame> frames = draw(input, kBlocks, kSide * kSide, kSide, kSeed);
        std::printf("%-20s", name(input));
        double rule = 0.0;
        for (std::size_t index = 0; index < kRecommended.size(); ++index)
        {
            const double rate = inferencesPerSecond(
                frames, Rule(kBlocks, kSide * kSide, kTolerance, kWindowFrames, kRecommended[index]));
            rule = index == 0 ? rate : rule;
            largestRatio[index] = std::max(largestRatio[index], rate / rule);
            std::printf("%16.2f", rate);
        }
        std::printf("\n");
        if (input != Input::RepeatsInMotion)
        {
            expect(rule <= 0.1, std::string("the rule keeps the mask on still noise: ") + name(input));
        }
    }
    for (std::size_t index = 1; index < kRecommended.size(); ++index)
    {
        expect(largestRatio[index] >= 2.0,
               std::string("at least twice the rate of the rule on some input: ") + name(kRecommended[index]));
    }
    const std::vector<Frame> motion = draw(Input::RepeatsInMotion, kBlocks, kSide * kSide, kSide, kSeed);
    for (const Mutation mutation : kSystematic)
    {
        const int missed = missedRequests(motion, kBlocks, kSide * kSide, mutation);
        expect(missed > 0, std::string("keeps the mask where the rule requests, on repeats in motion: ") +
                               name(mutation) + ", " + std::to_string(missed) + " frames");
    }
    for (const Input input : kInputs)
    {
        const int differing = disagreements(input, kSeed);
        expect(differing == 0, std::string("InferenceGate makes the decisions of the rule: ") + name(input) + ", " +
                                   std::to_string(differing) + " frames differ");
    }
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
