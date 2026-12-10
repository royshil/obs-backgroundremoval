// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// A small inference test of MediaPipe Selfie Segmenter (landscape) on MPLSOpsD3D11: evaluates the network on an image,
// writes the foreground probability as a PGM, compares it with a reference probability, as SP-03003.2 compares
// MPLSOpsEffect with ONNX Runtime, and reports the GPU time of each frame: MPLSOpenGLCheck on Direct3D 11.

#include "D3D11Device.hpp"
#include "MPLSCheckSupport.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string_view>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsD3D11.hpp>

using BackgroundRemoval::D3D11Device;
using BackgroundRemoval::MPLSLayerError;
using BackgroundRemoval::MPLSNetwork;
using BackgroundRemoval::MPLSOps;
using BackgroundRemoval::MPLSOpsD3D11;
namespace MPLSCheck = BackgroundRemoval::MPLSCheck;

namespace
{

constexpr const char *kUsage =
    "Usage: MPLSD3D11Check <ppm> [--reference <pgm>] [--output <pgm>] [--repeat <count>]\n"
    "\n"
    "Evaluates MediaPipe Selfie Segmenter (landscape) with the Direct3D 11 backend on <ppm>, an 8-bit binary PPM\n"
    "of 256x144, such as tests/data/portrait-umireon-256x144.ppm.\n"
    "  --reference <pgm>  compare the probability with a reference, such as\n"
    "                     tests/data/portrait-umireon-256x144.probability.pgm\n"
    "  --output <pgm>     write the probability, 8 bits per pixel\n"
    "  --repeat <count>   evaluate the network <count> times and report the time of each, on the CPU and on\n"
    "                     the GPU, and the median GPU time (default 1)\n"
    "Set MPLS_D3D11_DEBUG to create the device with the debug layer.\n";

constexpr std::size_t kWidth = MPLSOps::kModelWidth;
constexpr std::size_t kHeight = MPLSOps::kModelHeight;

auto median(std::vector<double> values) -> double
{
    if (values.empty())
    {
        return 0.0;
    }
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

auto run(const MPLSCheck::Options &options) -> int
{
    const std::vector<std::uint8_t> rgba = MPLSCheck::readPPM(options.image);

    const D3D11Device device;
    std::printf("%s\n", device.description().c_str());
    MPLSOpsD3D11 ops{device.device()};
    MPLSNetwork network{ops};

    std::vector<std::uint8_t> probability(kWidth * kHeight);
    std::vector<double> frameTimes;
    for (int run = 1; run <= options.repeatCount; ++run)
    {
        const auto start = std::chrono::steady_clock::now();
        ops.setInput(rgba.data(), kWidth * 4);
        network.infer();
        ops.finish();
        ops.readProbability(probability.data(), kWidth);
        const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
        std::printf("Run %d: %.2f ms, GPU %.3f ms\n", run, elapsed.count(), ops.frameMilliseconds());
        if (ops.frameMilliseconds() >= 0.0)
        {
            frameTimes.push_back(ops.frameMilliseconds());
        }
    }
    std::printf("Median GPU time of a frame: %.3f ms over %zu runs\n", median(frameTimes), frameTimes.size());

    return MPLSCheck::report(options, probability);
}

} // namespace

auto main(int argc, char **argv) -> int
{
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument = argv[index];
        if (argument == "-h" || argument == "--help")
        {
            std::fputs(kUsage, stdout);
            return EXIT_SUCCESS;
        }
    }
    try
    {
        return run(MPLSCheck::parseOptions(argc, argv));
    }
    catch (const MPLSCheck::UsageError &)
    {
        std::fputs(kUsage, stderr);
    }
    catch (const MPLSLayerError &error)
    {
        std::fprintf(stderr, "%s: %s\n", error.what(), error.layerName());
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return EXIT_FAILURE;
}
