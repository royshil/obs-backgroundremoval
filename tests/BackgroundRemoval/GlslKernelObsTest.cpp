// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <doctest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.hpp>

#include "ObsHarness.hpp"

namespace
{

using Pixel = std::array<float, 4>;
using Result = std::array<Pixel, 4>;
constexpr std::uint32_t kSlices = 4;
constexpr std::uint32_t kInputWidth = 128;
constexpr std::uint32_t kInputHeight = 72;

auto makeTexture(std::uint32_t width, std::uint32_t height, const Pixel *pixels)
    -> BackgroundRemoval::MPLSOpsEffect::Texture
{
    const auto *data = reinterpret_cast<const std::uint8_t *>(pixels);
    return BackgroundRemoval::MPLSOpsEffect::Texture(gs_texture_create(width, height, GS_RGBA32F, 1, &data, 0));
}

// Four output fragments sample the center of each packed slice. The technique, shader functions
// and GLSL conversion are the production ones; only the input, weights and output viewport differ.
auto evaluate(const char *technique, std::uint32_t weightWidth, const std::vector<Pixel> &weights, const Result &bias)
    -> Result
{
    const ObsHarness::GraphicsScope graphics;
    std::vector<Pixel> input(kInputWidth * kInputHeight * kSlices);
    for (std::uint32_t y = 0; y < kInputHeight; ++y)
    {
        for (std::uint32_t slice = 0; slice < kSlices; ++slice)
        {
            for (std::uint32_t x = 0; x < kInputWidth; ++x)
            {
                const auto index = (y * kSlices + slice) * kInputWidth + x;
                for (std::uint32_t channel = 0; channel < 4; ++channel)
                {
                    input[index][channel] = static_cast<float>(1 + 4 * slice + channel + x + 2 * y);
                }
            }
        }
    }
    const auto inputTexture = makeTexture(kInputWidth * kSlices, kInputHeight, input.data());
    const auto weightTexture = makeTexture(weightWidth, kSlices, weights.data());
    const auto biasTexture = makeTexture(kSlices, 1, bias.data());
    REQUIRE(inputTexture);
    REQUIRE(weightTexture);
    REQUIRE(biasTexture);
    const std::unique_ptr<gs_texrender_t, decltype(&gs_texrender_destroy)> target(
        gs_texrender_create(GS_RGBA32F, GS_ZS_NONE), &gs_texrender_destroy);
    const std::unique_ptr<gs_stagesurf_t, decltype(&gs_stagesurface_destroy)> stage(
        gs_stagesurface_create(kSlices, 1, GS_RGBA32F), &gs_stagesurface_destroy);
    REQUIRE(target);
    REQUIRE(stage);
    const auto &effect = BackgroundRemoval::makeMPLSEffect();
    REQUIRE(gs_texrender_begin(target.get(), kSlices, 1));
    gs_ortho(0.0F, 4.0F, 0.0F, 1.0F, -100.0F, 100.0F);
    gs_blend_state_push();
    gs_enable_blending(false);
    int passes = 0;
    while (gs_effect_loop(effect.effect, technique))
    {
        gs_effect_set_texture(effect.epTensor, inputTexture.get());
        gs_effect_set_texture(effect.epWeights, weightTexture.get());
        gs_effect_set_texture(effect.epBias, biasTexture.get());
        gs_draw_sprite(nullptr, 0, kSlices, 1);
        ++passes;
    }
    gs_blend_state_pop();
    gs_texrender_end(target.get());
    REQUIRE(passes == 1);
    gs_stage_texture(stage.get(), gs_texrender_get_texture(target.get()));
    std::uint8_t *data = nullptr;
    std::uint32_t stride = 0;
    REQUIRE(gs_stagesurface_map(stage.get(), &data, &stride));
    Result result{};
    if (stride >= sizeof(result))
    {
        std::memcpy(result.data(), data, sizeof(result));
    }
    gs_stagesurface_unmap(stage.get());
    REQUIRE(stride >= sizeof(result));
    return result;
}

} // namespace

TEST_CASE("SP-01031.1 Generated Dense GLSL uses the packed inputs, weights and bias")
{
    constexpr std::uint32_t channels = 16;
    std::vector<Pixel> weights(channels * kSlices);
    Result bias{};
    for (std::uint32_t slice = 0; slice < kSlices; ++slice)
    {
        const auto row = slice * channels;
        for (std::uint32_t channel = 0; channel < 4; ++channel)
        {
            weights[row + slice * 4 + (3 - channel)][channel] = 2.0F;
            bias[slice][channel] = channel == 3 ? -1000.0F : static_cast<float>(slice + channel);
        }
    }
    const Result output = evaluate("conv2_1", channels, weights, bias);
    for (std::uint32_t slice = 0; slice < kSlices; ++slice)
    {
        for (std::uint32_t channel = 0; channel < 4; ++channel)
        {
            CAPTURE(slice);
            CAPTURE(channel);
            const float expected =
                channel == 3 ? 0.0F
                             : 2.0F * static_cast<float>(4 + 4 * slice - channel + 64 + 2 * 36) + bias[slice][channel];
            CHECK(output[slice][channel] == doctest::Approx(expected));
        }
    }
}

TEST_CASE("SP-01031.2 Generated Depthwise GLSL applies the stride and taps per channel")
{
    constexpr std::uint32_t taps = 9;
    std::vector<Pixel> weights(taps * kSlices);
    Result bias{};
    for (std::uint32_t slice = 0; slice < kSlices; ++slice)
    {
        weights[slice * taps] = {1.0F, 2.0F, 3.0F, 4.0F};
        weights[slice * taps + 8] = {4.0F, 3.0F, 2.0F, 1.0F};
        bias[slice].fill(static_cast<float>(slice));
    }
    const Result output = evaluate("conv2_2", taps, weights, bias);
    for (std::uint32_t slice = 0; slice < kSlices; ++slice)
    {
        for (std::uint32_t channel = 0; channel < 4; ++channel)
        {
            CAPTURE(slice);
            CAPTURE(channel);
            const auto first = static_cast<float>(1 + 4 * slice + channel + 64 + 2 * 36);
            const auto last = first + 6.0F;
            CHECK(output[slice][channel] ==
                  doctest::Approx(first * static_cast<float>(channel + 1) + last * static_cast<float>(4 - channel) +
                                  bias[slice][channel]));
        }
    }
}
