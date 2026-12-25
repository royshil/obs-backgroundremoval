// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// SP-01037: when a stream of the inference gate starts and ends, and which frames run the network, without libobs.

#include <doctest.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/InferenceStream.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using BackgroundRemoval::InferenceGate;
using BackgroundRemoval::InferenceStream;

namespace
{

using FrameRate = InferenceGate::FrameRate;

constexpr FrameRate k30Fps{.numerator = 30, .denominator = 1};
constexpr FrameRate k60Fps{.numerator = 60, .denominator = 1};
constexpr double kTolerance = 4.0;

/// The arguments of a tick, and the answer of the gate to it.
struct Tick
{
    float seconds = 1.0F / 30.0F;
    std::optional<FrameRate> rate = k30Fps;
    double tolerance = kTolerance;
    std::optional<bool> answer = false;
};

/// What a tick passed to the gate; nothing if the tick ended the stream without it.
struct Passed
{
    bool ranNetwork;
    /// Whether the gate had been passed this same image before.
    bool duplicate;
    InferenceGate::Parameters parameters;
};

auto tick(InferenceStream &stream, const Tick &tick = {}) -> std::optional<Passed>
{
    static const std::vector<std::uint8_t> kImage(std::size_t{4} * InferenceGate::kWidth * InferenceGate::kHeight, 128);
    std::optional<Passed> passed;
    stream.tick(tick.seconds, tick.rate, tick.tolerance, [&](InferenceGate &gate, bool ranNetwork) {
        gate.observe(kImage.data(), std::size_t{4} * InferenceGate::kWidth, ranNetwork);
        passed = Passed{ranNetwork, gate.duplicate(), gate.parameters()};
        return tick.answer;
    });
    return passed;
}

void process(InferenceStream &stream)
{
    REQUIRE(stream.frameDue());
    stream.frameProcessed(k30Fps, kTolerance);
}

/// The states of the mCRL2 model of SP-00023: the next frame runs the network, the next frame is held, or the frame of
/// this tick has been processed.
enum class Model
{
    Infer,
    Hold,
    Processed,
};

enum class Event
{
    Render,
    TickRun,
    TickHold,
    TickBroken,
};

auto nextState(Model state, Event event) -> Model
{
    if (event == Event::Render)
    {
        return Model::Processed;
    }
    // Only a tick after a processed frame lets the gate answer.
    return state == Model::Processed && event == Event::TickHold ? Model::Hold : Model::Infer;
}

} // namespace

// MARK: SP-01037 Inference stream

TEST_CASE("SP-01037.1 The first frame is due once and runs the network")
{
    InferenceStream stream;
    CHECK(stream.frameDue());
    CHECK(stream.networkDue());
    process(stream);
    CHECK_FALSE(stream.frameDue());
    tick(stream);
    CHECK(stream.frameDue());
}

TEST_CASE("SP-01037.2 Each frame follows the answer of the gate")
{
    InferenceStream stream;
    process(stream);
    bool ranNetwork = true;
    for (const bool answer : {false, false, true, true, false})
    {
        const std::optional<Passed> passed = tick(stream, {.answer = answer});
        REQUIRE(passed.has_value());
        CHECK(passed->ranNetwork == ranNetwork);
        CHECK(stream.networkDue() == answer);
        process(stream);
        ranNetwork = answer;
    }
}

TEST_CASE("SP-01037.3 Each condition of SP-00023 ends the stream")
{
    struct Condition
    {
        std::string name;
        Tick tick;
        bool processed = true;
        bool passes = false;
    };
    const std::vector<Condition> conditions{
        {.name = "no frame processed", .tick = {}, .processed = false},
        {.name = "two periods", .tick = {.seconds = 2.0F / 30.0F}},
        {.name = "no time", .tick = {.seconds = 0.0F}},
        {.name = "another frame rate", .tick = {.seconds = 1.0F / 60.0F, .rate = k60Fps}},
        {.name = "no frame rate", .tick = {.rate = std::nullopt}},
        {.name = "another tolerance", .tick = {.tolerance = 8.0}},
        {.name = "frame not recorded", .tick = {.answer = std::nullopt}, .passes = true},
    };
    for (const Condition &condition : conditions)
    {
        CAPTURE(condition.name);
        InferenceStream stream;
        process(stream);
        tick(stream);
        REQUIRE_FALSE(stream.networkDue());
        if (condition.processed)
        {
            process(stream);
        }

        CHECK(tick(stream, condition.tick).has_value() == condition.passes);
        CHECK(stream.frameDue());
        CHECK(stream.networkDue());

        process(stream);
        const std::optional<Passed> passed = tick(stream);
        REQUIRE(passed.has_value());
        CHECK(passed->ranNetwork);
        CHECK_FALSE(passed->duplicate);
    }
}

TEST_CASE("SP-01037.4 Values that are back by the tick do not end the stream")
{
    InferenceStream stream;
    process(stream);
    tick(stream);
    stream.frameProcessed(k60Fps, 8.0);
    const std::optional<Passed> passed = tick(stream);
    REQUIRE(passed.has_value());
    CHECK(passed->duplicate);
    CHECK(passed->parameters.tolerance == kTolerance);
    CHECK(passed->parameters.windowFrames == 60);
    CHECK_FALSE(stream.networkDue());
}

TEST_CASE("SP-01037.5 Every frame runs the network without a frame rate")
{
    InferenceStream stream;
    for (int frame = 0; frame < 3; ++frame)
    {
        CHECK(stream.networkDue());
        stream.frameProcessed(std::nullopt, kTolerance);
        CHECK_FALSE(tick(stream, {.rate = std::nullopt}).has_value());
    }
    CHECK(stream.networkDue());
    process(stream);
    CHECK(tick(stream).has_value());
    CHECK_FALSE(stream.networkDue());
}

TEST_CASE("SP-01037.6 The stream takes the frame rate and the tolerance of its first frame")
{
    struct Example
    {
        FrameRate rate;
        std::uint64_t windowFrames;
    };
    for (const Example &example : {Example{k30Fps, 60}, Example{{.numerator = 30000, .denominator = 1001}, 59},
                                   Example{k60Fps, 120}, Example{{.numerator = 1, .denominator = 4}, 1}})
    {
        CAPTURE(example.windowFrames);
        InferenceStream stream;
        stream.frameProcessed(example.rate, 2.0);
        const float period = static_cast<float>(example.rate.denominator) / static_cast<float>(example.rate.numerator);
        const std::optional<Passed> passed = tick(stream, {.seconds = period, .rate = example.rate, .tolerance = 2.0});
        REQUIRE(passed.has_value());
        CHECK(passed->parameters.tolerance == 2.0);
        CHECK(passed->parameters.windowFrames == example.windowFrames);
    }
}

TEST_CASE("SP-01037.7 Every short sequence follows the model of SP-00023")
{
    constexpr std::array kEvents{Event::Render, Event::TickRun, Event::TickHold, Event::TickBroken};
    constexpr int kLength = 6;
    int sequences = 0;
    const std::function<void(const InferenceStream &, Model, int)> explore = [&](const InferenceStream &before,
                                                                                 Model state, int length) {
        REQUIRE(before.frameDue() == (state != Model::Processed));
        if (state != Model::Processed)
        {
            REQUIRE(before.networkDue() == (state == Model::Infer));
        }
        if (length == kLength)
        {
            ++sequences;
            return;
        }
        for (const Event event : kEvents)
        {
            // On the heap, because a stream holds the images of its gate.
            const auto next = std::make_unique<InferenceStream>(before);
            InferenceStream &stream = *next;
            if (event == Event::Render)
            {
                if (stream.frameDue())
                {
                    stream.frameProcessed(k30Fps, kTolerance);
                }
            }
            else
            {
                stream.tick(event == Event::TickBroken ? 2.0F / 30.0F : 1.0F / 30.0F, k30Fps, kTolerance,
                            [event](InferenceGate &, bool) { return std::optional<bool>(event == Event::TickRun); });
            }
            explore(stream, nextState(state, event), length + 1);
        }
    };
    explore(*std::make_unique<InferenceStream>(), Model::Infer, 0);
    CHECK(sequences == 4096);
}
