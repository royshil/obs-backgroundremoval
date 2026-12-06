// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Experimental: what the passes of MPLSOpsEffect cost on the GPU, and how much the time of a frame varies, in libobs.
// It evaluates the network on MPLSOpsEffect alone, without a scene, and times it with the GPU timers of libobs: each
// frame as a whole, and each pass with a timestamp before and after it. It also times frames on the CPU, one by one
// and in batches, to show the spread that a measurement of the whole filter in OBS has to see through. Not a spec
// case; run it with --test-case="BENCH MPLSOpsEffect*".

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <graphics/graphics.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.hpp>

#include "ObsHarness.hpp"

using BackgroundRemoval::MPLSOps;
using BackgroundRemoval::MPLSOpsEffect;

namespace
{

using Clock = std::chrono::steady_clock;

auto milliseconds(Clock::duration duration) -> double
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

/// The value at quantile q of values, or NaN when there are none.
auto quantile(std::vector<double> values, double q) -> double
{
    if (values.empty())
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(q * static_cast<double>(values.size() - 1) + 0.5);
    return values[index];
}

void printSpread(const char *what, const std::vector<double> &values)
{
    // The GPU timers can give no sample, when they are unavailable or every frame is disjoint.
    if (values.empty())
    {
        std::printf("BENCH %-34s no samples\n", what);
        return;
    }
    std::printf("BENCH %-34s min %7.3f  p10 %7.3f  median %7.3f  p90 %7.3f  max %7.3f ms\n", what,
                quantile(values, 0.0), quantile(values, 0.1), quantile(values, 0.5), quantile(values, 0.9),
                quantile(values, 1.0));
}

/// Forwards every pass to MPLSOpsEffect, and when timing is on, puts a GPU timer around it.
class TimedOps final : public MPLSOps
{
  public:
    explicit TimedOps(MPLSOpsEffect &ops) : ops_(ops)
    {
    }

    ~TimedOps() noexcept override
    {
        for (gs_timer_t *const timer : timers_)
        {
            gs_timer_destroy(timer);
        }
    }

    TimedOps(const TimedOps &) = delete;
    auto operator=(const TimedOps &) -> TimedOps & = delete;
    TimedOps(TimedOps &&) = delete;
    auto operator=(TimedOps &&) -> TimedOps & = delete;

    bool timing = false;

    [[nodiscard]] auto input() const noexcept -> const Tensor & override
    {
        return ops_.input();
    }

    void beginFrame() noexcept override
    {
        used_ = 0;
        names_.clear();
        ops_.beginFrame();
    }

    auto run(const DenseOp &op) -> const Tensor & override
    {
        return timed(op.layer.name, [&]() -> const Tensor & { return ops_.run(op); });
    }

    auto run(const DepthwiseOp &op) -> const Tensor & override
    {
        return timed(op.layer.name, [&]() -> const Tensor & { return ops_.run(op); });
    }

    auto run(const GateOp &op) -> const Tensor & override
    {
        return timed(op.expand.name, [&]() -> const Tensor & { return ops_.run(op); });
    }

    void run(const DeconvOp &op) override
    {
        timed(op.layer.name, [&]() -> int {
            ops_.run(op);
            return 0;
        });
    }

    /// The GPU time of each pass of the last frame, in ticks, by the name of its layer, in the order they ran. Waits
    /// for the GPU.
    [[nodiscard]] auto read() -> std::vector<std::pair<std::string, std::uint64_t>>
    {
        std::vector<std::pair<std::string, std::uint64_t>> passes;
        for (std::size_t index = 0; index < used_; ++index)
        {
            std::uint64_t ticks = 0;
            if (gs_timer_get_data(timers_[index], &ticks))
            {
                passes.emplace_back(names_[index], ticks);
            }
        }
        return passes;
    }

  private:
    template <typename Pass> auto timed(const char *name, Pass pass) -> decltype(pass())
    {
        if (!timing)
        {
            return pass();
        }
        if (used_ == timers_.size())
        {
            timers_.push_back(gs_timer_create());
        }
        gs_timer_t *const timer = timers_[used_++];
        names_.emplace_back(name);
        gs_timer_begin(timer);
        decltype(auto) result = pass();
        gs_timer_end(timer);
        return result;
    }

    MPLSOpsEffect &ops_;
    std::vector<gs_timer_t *> timers_;
    std::vector<std::string> names_;
    std::size_t used_ = 0;
};

/// Waits until the GPU has finished everything submitted so far.
void finishGpu(gs_texture_t *texture, gs_stagesurf_t *stage)
{
    gs_stage_texture(stage, texture);
    std::uint8_t *data = nullptr;
    std::uint32_t linesize = 0;
    if (gs_stagesurface_map(stage, &data, &linesize))
    {
        gs_stagesurface_unmap(stage);
    }
}

} // namespace

TEST_CASE("BENCH MPLSOpsEffect passes")
{
    constexpr int kWarmUp = 20;
    constexpr int kFrames = 200;
    constexpr int kBatches = 20;
    constexpr int kBatchFrames = 50;
    constexpr std::uint32_t kWidth = MPLSOps::kModelWidth;
    constexpr std::uint32_t kHeight = MPLSOps::kModelHeight;

    // The network costs the same on any input; a fixed pattern stands for a frame.
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kWidth) * kHeight * 4);
    std::uint32_t seed = 1;
    for (std::uint8_t &value : pixels)
    {
        seed = seed * 1664525U + 1013904223U;
        value = static_cast<std::uint8_t>(seed >> 24);
    }

    obs_enter_graphics();
    {
        std::printf("BENCH renderer: %s\n", gs_get_device_type() == GS_DEVICE_DIRECT3D_11 ? "Direct3D 11" : "OpenGL");
        const std::uint8_t *planes[] = {pixels.data()};
        gs_texture_t *const image = gs_texture_create(kWidth, kHeight, GS_BGRA, 1, planes, 0);
        gs_stagesurf_t *const stage = gs_stagesurface_create(kWidth, kHeight, GS_R8);
        gs_timer_range_t *const range = gs_timer_range_create();
        gs_timer_t *const frameTimer = gs_timer_create();
        REQUIRE(image != nullptr);
        REQUIRE(range != nullptr);
        REQUIRE(frameTimer != nullptr);

        auto ops = std::make_unique<MPLSOpsEffect>();
        TimedOps timed(*ops);
        BackgroundRemoval::MPLSNetwork network(timed);

        auto drawFrame = [&]() {
            gs_blend_state_push();
            gs_viewport_push();
            gs_projection_push();
            gs_matrix_push();
            gs_matrix_identity();
            gs_enable_framebuffer_srgb(false);
            gs_enable_blending(false);
            ops->drawInput(image);
            network.infer();
            gs_matrix_pop();
            gs_projection_pop();
            gs_viewport_pop();
            gs_blend_state_pop();
        };

        for (int frame = 0; frame < kWarmUp; ++frame)
        {
            drawFrame();
        }
        finishGpu(ops->probability(), stage);

        // Frames one by one: the GPU time of the frame by timestamps, and the time on the CPU until the GPU finished.
        std::vector<double> gpuFrame;
        std::vector<double> gpuFrameTimed;
        std::vector<double> cpuFrame;
        std::map<std::string, std::vector<double>> passTimes;
        std::vector<std::string> passOrder;
        int disjointFrames = 0;
        for (int frame = 0; frame < 2 * kFrames; ++frame)
        {
            const bool timing = frame % 2 == 1;
            timed.timing = timing;
            const Clock::time_point start = Clock::now();
            gs_timer_range_begin(range);
            gs_timer_begin(frameTimer);
            drawFrame();
            gs_timer_end(frameTimer);
            gs_timer_range_end(range);
            finishGpu(ops->probability(), stage);
            const Clock::time_point finished = Clock::now();

            bool disjoint = true;
            std::uint64_t frequency = 0;
            std::uint64_t ticks = 0;
            if (!gs_timer_range_get_data(range, &disjoint, &frequency) || disjoint || frequency == 0 ||
                !gs_timer_get_data(frameTimer, &ticks))
            {
                ++disjointFrames;
                continue;
            }
            const double msPerTick = 1000.0 / static_cast<double>(frequency);
            (timing ? gpuFrameTimed : gpuFrame).push_back(static_cast<double>(ticks) * msPerTick);
            if (!timing)
            {
                cpuFrame.push_back(milliseconds(finished - start));
                continue;
            }
            for (const auto &[name, passTicks] : timed.read())
            {
                auto [entry, inserted] = passTimes.try_emplace(name);
                if (inserted)
                {
                    passOrder.push_back(name);
                }
                entry->second.push_back(static_cast<double>(passTicks) * msPerTick);
            }
        }
        timed.timing = false;

        // Frames in batches, as OBS issues them, with the GPU waited for once per batch.
        std::vector<double> batch;
        std::vector<double> gpuBatch;
        for (int round = 0; round < kBatches; ++round)
        {
            finishGpu(ops->probability(), stage);
            const Clock::time_point start = Clock::now();
            gs_timer_range_begin(range);
            gs_timer_begin(frameTimer);
            for (int frame = 0; frame < kBatchFrames; ++frame)
            {
                drawFrame();
                gs_flush();
            }
            gs_timer_end(frameTimer);
            gs_timer_range_end(range);
            finishGpu(ops->probability(), stage);
            batch.push_back(milliseconds(Clock::now() - start) / kBatchFrames);
            bool disjoint = true;
            std::uint64_t frequency = 0;
            std::uint64_t ticks = 0;
            if (gs_timer_range_get_data(range, &disjoint, &frequency) && !disjoint && frequency != 0 &&
                gs_timer_get_data(frameTimer, &ticks))
            {
                gpuBatch.push_back(static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency) / kBatchFrames);
            }
        }

        std::printf("BENCH %d frames one by one, %d batches of %d frames, %d disjoint frames dropped\n", kFrames,
                    kBatches, kBatchFrames, disjointFrames);
        printSpread("GPU frame", gpuFrame);
        printSpread("GPU frame with pass timers", gpuFrameTimed);
        printSpread("CPU frame until GPU finished", cpuFrame);
        printSpread("CPU frame in batches", batch);
        printSpread("GPU frame in batches", gpuBatch);

        std::printf("BENCH passes in order: median ms, p90 ms, share of the sum of medians\n");
        double sum = 0.0;
        for (const std::string &name : passOrder)
        {
            sum += quantile(passTimes[name], 0.5);
        }
        for (const std::string &name : passOrder)
        {
            const double median = quantile(passTimes[name], 0.5);
            std::printf("BENCH pass %-40s %7.4f %7.4f %5.1f%%\n", name.c_str(), median, quantile(passTimes[name], 0.9),
                        100.0 * median / sum);
        }
        std::printf("BENCH sum of pass medians %.3f ms over %zu passes\n", sum, passOrder.size());

        ops.reset();
        gs_timer_destroy(frameTimer);
        gs_timer_range_destroy(range);
        gs_stagesurface_destroy(stage);
        gs_texture_destroy(image);
    }
    obs_leave_graphics();
    CHECK(true);
}
