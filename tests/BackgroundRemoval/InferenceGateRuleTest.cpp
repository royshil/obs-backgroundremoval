// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// SP-01026: Inference gate rule, scenarios 1 to 6. InferenceGate of the plugin reproduces the test vectors of SP-00022
// and keeps its rule in the closed loop that MPLSPipeline runs it in: a frame keeps the mask of the last frame s that
// ran the network only while every block stays within the tolerance of its floor, the floor follows the noise within
// its window of seconds at the frame rate it is given, and frames identical to the one before add nothing to the
// floors. The frames are synthetic model inputs, with no GPU.

#include <doctest.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/InferenceGate.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <vector>

using BackgroundRemoval::InferenceGate;

TEST_CASE("SP-01025.7 The budget maps to the tolerance")
{
    using BackgroundRemoval::toleranceFromBudget;
    CHECK(toleranceFromBudget(0.0) == 16.0);
    CHECK(toleranceFromBudget(0.125) == 12.0);
    CHECK(toleranceFromBudget(0.25) == 8.0);
    CHECK(toleranceFromBudget(0.5) == 4.0);
    CHECK(toleranceFromBudget(0.75) == 2.0);
    CHECK(toleranceFromBudget(1.0) == 1.0);
    CHECK(toleranceFromBudget(-1.0) == 16.0);
    CHECK(toleranceFromBudget(2.0) == 1.0);
}

namespace
{

constexpr std::size_t kRowBytes = static_cast<std::size_t>(InferenceGate::kWidth) * 4;

void expect(bool condition, const std::string &what)
{
    CHECK_MESSAGE(condition, what);
}

auto format(const char *pattern, double a, double b = 0.0, double c = 0.0) -> std::string
{
    char text[256];
    std::snprintf(text, sizeof(text), pattern, a, b, c);
    return text;
}

/// Model inputs of a gray scene with noise of sigma steps, independent between frames, and a level that may be raised
/// over a region.
class Scene final
{
  public:
    explicit Scene(unsigned seed) : random_(seed)
    {
    }

    double sigma = 2.0;
    /// Added to the pixels of the first block, at the top left below the dropped rows.
    double offset = 0.0;

    auto next() -> const std::vector<std::uint8_t> &
    {
        std::normal_distribution<double> normal(0.0, sigma);
        for (std::size_t y = 0; y < InferenceGate::kHeight; ++y)
        {
            for (std::size_t x = 0; x < InferenceGate::kWidth; ++x)
            {
                const bool inFirstBlock = y >= InferenceGate::kTop &&
                                          y < InferenceGate::kTop + InferenceGate::kBlockSize &&
                                          x < InferenceGate::kBlockSize;
                const double value = 128.0 + (inFirstBlock ? offset : 0.0) + normal(random_);
                const auto byte = static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
                std::uint8_t *const pixel = frame_.data() + y * kRowBytes + x * 4;
                pixel[0] = byte;
                pixel[1] = byte;
                pixel[2] = byte;
                pixel[3] = 255;
            }
        }
        return frame_;
    }

  private:
    std::mt19937_64 random_;
    std::vector<std::uint8_t> frame_ = std::vector<std::uint8_t>(kRowBytes * InferenceGate::kHeight);
};

/// Runs the gate in the closed loop: the first frame runs the network, and each decision applies to the next frame.
class Loop final
{
  public:
    explicit Loop(InferenceGate::Parameters parameters) : gate(parameters)
    {
    }

    InferenceGate gate;
    bool ranNetwork = false;

    void step(const std::vector<std::uint8_t> &frame)
    {
        ranNetwork = inferNext_;
        inferNext_ = gate.observe(frame.data(), kRowBytes, ranNetwork);
    }

  private:
    bool inferNext_ = true;
};

/// With noise alone, a frame differs from s about as much as from the frame before, so the floors hold it and the
/// network runs on few frames after the first.
void checkStillSceneHolds()
{
    Scene scene(1);
    Loop loop({.tolerance = 1.5});
    int inferred = 0;
    constexpr int kFrames = 300;
    for (int frame = 0; frame < kFrames; ++frame)
    {
        loop.step(scene.next());
        inferred += loop.ranNetwork ? 1 : 0;
    }
    expect(inferred <= 3, format("still noise: the network ran on %.0f of %.0f frames", inferred, kFrames));
}

/// A slow drift accumulates against s, which a comparison of consecutive frames never sees. A frame keeps the mask of s
/// only when the frame before it was within the tolerance, the one frame of lag of the closed loop, and the drift makes
/// the network run again and again, on one frame each time: the frame that ran it moved no more than noise from the one
/// before, so the next keeps its mask.
void checkDriftIsBounded()
{
    Scene scene(2);
    constexpr double kTolerance = 1.5;
    Loop loop({.tolerance = kTolerance});
    constexpr double kStep = 0.05;
    int inferred = 0;
    int heldAfterExceeding = 0;
    int run = 0;
    int longestRun = 0;
    bool previousExceeded = false;
    double worstExcess = 0.0;
    for (int frame = 0; frame < 600; ++frame)
    {
        scene.offset = frame >= 60 ? (frame - 60) * kStep : 0.0;
        loop.step(scene.next());
        heldAfterExceeding += !loop.ranNetwork && previousExceeded ? 1 : 0;
        previousExceeded = loop.gate.exceeded();
        if (frame < 60)
        {
            continue;
        }
        inferred += loop.ranNetwork ? 1 : 0;
        run = loop.ranNetwork ? run + 1 : 0;
        longestRun = std::max(longestRun, run);
        if (!loop.ranNetwork)
        {
            const double bound = kTolerance * loop.gate.floors()[0];
            worstExcess = std::max(worstExcess, loop.gate.deviations()[0] - bound);
        }
    }
    expect(inferred >= 10, format("drift of %.2f a frame: the network ran %.0f times", kStep, inferred));
    expect(heldAfterExceeding == 0, "no frame kept the mask after a frame that exceeded the tolerance");
    expect(longestRun == 1, format("in the drift the network ran on at most %.0f frames in a row", longestRun));
    MESSAGE(
        format("a held frame exceeded the tolerance by at most %.3f, one frame of drift is %.2f", worstExcess, kStep));
}

/// The floor follows a rise of the noise once the window has passed it, in seconds, at any frame rate.
void checkFloorFollowsInSeconds()
{
    for (const std::uint64_t rate : {15, 30, 60})
    {
        const auto fps = static_cast<double>(rate);
        Scene scene(3);
        Loop loop({.tolerance = 1.5, .windowFrames = InferenceGate::windowFrames(2000, {.numerator = rate})});
        double settled = -1.0;
        constexpr double kRise = 5.0;
        for (int frame = 0; frame < static_cast<int>(10 * fps); ++frame)
        {
            const double seconds = frame / fps;
            scene.sigma = seconds >= kRise ? 4.0 : 2.0;
            loop.step(scene.next());
            // The floor of noise of sigma 4 is about twice that of sigma 2; take it as followed at 1.8 times.
            if (seconds >= kRise && settled < 0.0 &&
                loop.gate.floors()[0] > 1.8 * 2.0 * 2.0 / std::sqrt(std::numbers::pi) * 0.97)
            {
                settled = seconds - kRise;
            }
        }
        expect(settled >= 2.0 - 1e-9 && settled <= 2.0 + 1.0 / fps + 1e-9,
               format("%.0f fps: the floor followed doubled noise after %.3f s, window 2 s", fps, settled));
    }
}

/// A frame identical to the one before it adds nothing to the floors, which would otherwise fall to 0.
void checkDuplicatesAddNothing()
{
    Scene scene(4);
    Loop loop({.tolerance = 1.5});
    for (int frame = 0; frame < 60; ++frame)
    {
        loop.step(scene.next());
    }
    const InferenceGate::Blocks before = loop.gate.floors();
    const std::vector<std::uint8_t> held = scene.next();
    loop.step(held);
    // Longer than the window, so that every frame of noise but the last has left it.
    for (int frame = 0; frame < 120; ++frame)
    {
        loop.step(held);
    }
    const double lowest = *std::ranges::min_element(loop.gate.floors());
    expect(loop.gate.duplicate() && lowest > 0.5 * *std::ranges::min_element(before),
           format("after 4 s of identical frames the lowest floor is %.3f, before them %.3f", lowest,
                  *std::ranges::min_element(before)));
}

/// A motion runs the network on every frame while it lasts, not on every other one, and once it stops the gate keeps
/// the mask again within a few frames. The motion is shorter than the window: a block that moves for longer than the
/// window has only its motion left in the window, so its floor rises to it and the network stops running, which this
/// floor does not yet prevent.
void checkMotionRunsTheNetwork()
{
    Scene scene(5);
    Loop loop({.tolerance = 1.5});
    int heldInMotion = 0;
    int stillFramesToHold = -1;
    double step = 4.0;
    for (int frame = 0; frame < 300; ++frame)
    {
        // From 2 s to 3.5 s the first block brightens and darkens by 4 steps a frame, twice the noise of 2 steps,
        // turning within 60 steps of gray so that it never clips.
        const bool moving = frame >= 60 && frame < 105;
        if (moving)
        {
            step = std::abs(scene.offset + step) > 60.0 ? -step : step;
            scene.offset += step;
        }
        loop.step(scene.next());
        // The frame after the one that starts the motion is the first the loop can run the network on.
        heldInMotion += frame >= 62 && frame < 105 && !loop.ranNetwork ? 1 : 0;
        if (frame >= 105 && stillFramesToHold < 0 && !loop.ranNetwork)
        {
            stillFramesToHold = frame - 105;
        }
    }
    expect(heldInMotion == 0, format("in motion, %.0f frames kept the mask", heldInMotion));
    // The first still frame still runs the network, since the frame before it moved, and the frame after it keeps the
    // mask once the first still frame stays within the tolerance of the one before.
    expect(stillFramesToHold == 1,
           format("after the motion stopped, a frame kept the mask again %.0f frames later", stillFramesToHold));
}

/// The test vectors of section 16.2 of SP-00022. Its two blocks are the first two blocks here, and every other
/// block stays at gray 10. A block takes its first gray in the left half of its columns and its second in the right
/// half, so that a block of two pixels becomes two halves. Every gray used converts to luma exactly. W = 1 s at F = 4
/// frames per second spans 4 frames.
void checkTestVectors()
{
    struct Vector
    {
        std::uint8_t first[2];
        std::uint8_t second[2];
        bool ranNetwork;
        bool newGate;
        bool request;
        double tolerance;
    };
    constexpr Vector kVectors[] = {
        {{10, 10}, {10, 10}, true, true, false, 2.0},   {{11, 11}, {10, 10}, true, false, false, 2.0},
        {{9, 9}, {10, 10}, false, false, false, 2.0},   {{9, 9}, {10, 10}, false, false, false, 2.0},
        {{11, 11}, {10, 10}, false, false, false, 2.0}, {{8, 8}, {10, 10}, false, false, true, 2.0},
        {{8, 8}, {10, 10}, true, false, false, 2.0},    {{10, 10}, {10, 10}, false, false, false, 2.0},
        {{16, 16}, {10, 10}, false, false, true, 2.0},  {{22, 22}, {10, 10}, true, false, true, 2.0},
        {{22, 22}, {10, 10}, true, false, true, 2.0},   {{23, 23}, {10, 10}, true, false, false, 2.0},
        {{24, 24}, {10, 10}, false, false, false, 2.0}, {{22, 22}, {10, 10}, false, false, false, 2.0},
        {{21, 21}, {10, 10}, false, false, false, 2.0}, {{20, 20}, {10, 10}, false, false, true, 2.0},
        {{19, 19}, {10, 10}, true, false, false, 2.0},  {{19, 19}, {11, 11}, false, false, true, 2.0},
        {{10, 10}, {10, 10}, true, true, false, 2.0},   {{11, 11}, {14, 14}, true, false, false, 2.0},
        {{10, 10}, {10, 10}, false, false, false, 2.0}, {{11, 11}, {21, 21}, false, false, false, 2.0},
        {{14, 14}, {17, 17}, false, false, true, 2.0},  {{10, 10}, {10, 10}, false, true, true, 2.0},
        {{11, 11}, {10, 10}, false, false, true, 2.0},  {{14, 14}, {10, 10}, true, false, true, 2.0},
        {{10, 10}, {10, 10}, true, true, false, 2.0},   {{11, 9}, {11, 11}, true, false, false, 2.0},
        {{11, 11}, {11, 11}, false, false, false, 2.0}, {{14, 9}, {11, 11}, false, false, false, 2.0},
        {{14, 9}, {11, 11}, true, false, true, 2.0},    {{11, 11}, {11, 11}, false, false, true, 2.0},
        {{10, 10}, {10, 10}, true, true, false, 2.0},   {{11, 12}, {10, 10}, false, false, false, 2.0},
        {{13, 14}, {10, 10}, false, false, true, 2.0},
    };
    std::vector<std::uint8_t> frame(kRowBytes * InferenceGate::kHeight);
    std::unique_ptr<InferenceGate> gate;
    int mismatches = 0;
    for (std::size_t index = 0; index < std::size(kVectors); ++index)
    {
        const Vector &vector = kVectors[index];
        if (vector.newGate)
        {
            gate = std::make_unique<InferenceGate>(InferenceGate::Parameters{
                .tolerance = vector.tolerance, .windowFrames = InferenceGate::windowFrames(1000, {.numerator = 4})});
        }
        for (std::size_t y = 0; y < InferenceGate::kHeight; ++y)
        {
            for (std::size_t x = 0; x < InferenceGate::kWidth; ++x)
            {
                const bool firstRow = y >= InferenceGate::kTop && y < InferenceGate::kTop + InferenceGate::kBlockSize;
                const std::size_t block = x / InferenceGate::kBlockSize;
                const std::size_t half = (x % InferenceGate::kBlockSize) < InferenceGate::kBlockSize / 2 ? 0 : 1;
                const std::uint8_t gray =
                    firstRow && block == 0 ? vector.first[half] : (firstRow && block == 1 ? vector.second[half] : 10);
                std::uint8_t *const pixel = frame.data() + y * kRowBytes + x * 4;
                pixel[0] = gray;
                pixel[1] = gray;
                pixel[2] = gray;
                pixel[3] = 255;
            }
        }
        const bool request = gate->observe(frame.data(), kRowBytes, vector.ranNetwork);
        if (request != vector.request)
        {
            MESSAGE(format("vector %.0f: requested %.0f, expected %.0f", static_cast<double>(index),
                           request ? 1.0 : 0.0, vector.request ? 1.0 : 0.0));
            ++mismatches;
        }
    }
    expect(mismatches == 0, format("%.0f of the test vectors gave another decision", mismatches));
}

} // namespace

// MARK: SP-01026 Inference gate rule

TEST_CASE("SP-01026.1 The gate reproduces the test vectors of SP-00022")
{
    checkTestVectors();
}

TEST_CASE("SP-01026.2 Still noise runs the network on few frames")
{
    checkStillSceneHolds();
}

TEST_CASE("SP-01026.3 A slow drift runs the network on one frame at a time")
{
    checkDriftIsBounded();
}

TEST_CASE("SP-01026.4 The floor follows a rise of the noise after the window")
{
    checkFloorFollowsInSeconds();
}

TEST_CASE("SP-01026.5 Identical frames add nothing to the floors")
{
    checkDuplicatesAddNothing();
}

TEST_CASE("SP-01026.6 A motion runs the network on every frame")
{
    checkMotionRunsTheNetwork();
}
