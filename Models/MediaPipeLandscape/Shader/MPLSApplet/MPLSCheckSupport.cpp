// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSCheckSupport.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

namespace BackgroundRemoval::MPLSCheck
{

namespace
{

constexpr std::size_t kWidth = MPLSOps::kModelWidth;
constexpr std::size_t kHeight = MPLSOps::kModelHeight;

/// Reads the samples of an 8-bit binary Netpbm image of the model's size: a PGM for P5, a PPM for P6.
auto readNetpbm(const std::string &path, std::string_view magic, std::size_t channels) -> std::vector<std::uint8_t>
{
    const std::string kind = magic == "P5" ? "PGM" : "PPM";
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("Cannot read the " + kind + ": " + path);
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    // The header: the magic, the width, the height and the maximum value, separated by whitespace, then one whitespace
    // byte.
    const auto isSpace = [](std::uint8_t byte) { return byte == 0x20 || (byte >= 0x09 && byte <= 0x0D); };
    std::vector<std::string> fields;
    std::size_t index = 0;
    while (fields.size() < 4 && index < bytes.size())
    {
        while (index < bytes.size() && isSpace(bytes[index]))
        {
            ++index;
        }
        std::string field;
        while (index < bytes.size() && !isSpace(bytes[index]))
        {
            field.push_back(static_cast<char>(bytes[index++]));
        }
        fields.push_back(std::move(field));
    }
    ++index;
    const std::string size = std::to_string(kWidth) + "x" + std::to_string(kHeight);
    if (fields.size() != 4 || fields[0] != magic || fields[3] != "255" || index > bytes.size())
    {
        throw std::runtime_error("Not an 8-bit binary " + kind + ": " + path);
    }
    if (fields[1] != std::to_string(kWidth) || fields[2] != std::to_string(kHeight) ||
        bytes.size() - index != kWidth * kHeight * channels)
    {
        throw std::runtime_error("The " + kind + " is not " + size + ": " + path);
    }
    return {bytes.begin() + static_cast<std::ptrdiff_t>(index), bytes.end()};
}

} // namespace

auto parseOptions(int argc, char **argv) -> Options
{
    Options options;
    bool hasImage = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument = argv[index];
        const auto value = [&]() -> std::string {
            if (++index >= argc)
            {
                throw UsageError{};
            }
            return argv[index];
        };
        if (argument == "--reference")
        {
            options.reference = value();
        }
        else if (argument == "--output")
        {
            options.output = value();
        }
        else if (argument == "--repeat")
        {
            const std::string count = value();
            char *end = nullptr;
            const long parsed = std::strtol(count.c_str(), &end, 10);
            if (count.empty() || *end != '\0' || parsed <= 0 || parsed > 1'000'000)
            {
                throw UsageError{};
            }
            options.repeatCount = static_cast<int>(parsed);
        }
        else if (hasImage || argument.starts_with("-"))
        {
            throw UsageError{};
        }
        else
        {
            options.image = argument;
            hasImage = true;
        }
    }
    if (!hasImage)
    {
        throw UsageError{};
    }
    return options;
}

auto readPGM(const std::string &path) -> std::vector<std::uint8_t>
{
    return readNetpbm(path, "P5", 1);
}

auto readPPM(const std::string &path) -> std::vector<std::uint8_t>
{
    const std::vector<std::uint8_t> rgb = readNetpbm(path, "P6", 3);
    std::vector<std::uint8_t> rgba(kWidth * kHeight * 4, 0xFF);
    for (std::size_t pixel = 0; pixel < kWidth * kHeight; ++pixel)
    {
        std::copy_n(rgb.begin() + static_cast<std::ptrdiff_t>(pixel * 3), 3,
                    rgba.begin() + static_cast<std::ptrdiff_t>(pixel * 4));
    }
    return rgba;
}

void writePGM(const std::vector<std::uint8_t> &values, const std::string &path)
{
    std::ofstream file(path, std::ios::binary);
    file << "P5\n" << kWidth << ' ' << kHeight << "\n255\n";
    file.write(reinterpret_cast<const char *>(values.data()), static_cast<std::streamsize>(values.size()));
    if (!file)
    {
        throw std::runtime_error("Cannot write the PGM: " + path);
    }
}

auto report(const Options &options, const std::vector<std::uint8_t> &probability) -> int
{
    if (options.output)
    {
        writePGM(probability, *options.output);
        std::printf("Wrote %s\n", options.output->c_str());
    }

    if (options.reference)
    {
        const std::vector<std::uint8_t> reference = readPGM(*options.reference);
        // The foreground masks at threshold 0.5, as SP-03003.2 compares them.
        std::size_t intersection = 0;
        std::size_t unionCount = 0;
        int maxDifference = 0;
        for (std::size_t i = 0; i < probability.size(); ++i)
        {
            const bool foreground = probability[i] >= 128;
            const bool expectedForeground = reference[i] >= 128;
            intersection += foreground && expectedForeground ? 1 : 0;
            unionCount += foreground || expectedForeground ? 1 : 0;
            maxDifference = std::max(maxDifference, std::abs(int{probability[i]} - int{reference[i]}));
        }
        const double iou = unionCount > 0 ? static_cast<double>(intersection) / static_cast<double>(unionCount) : 1.0;
        std::printf("IoU at threshold 0.5: %.4f\n", iou);
        std::printf("Largest difference: %d of 255\n", maxDifference);
        if (iou < 0.99)
        {
            std::fprintf(stderr, "The IoU is below 0.99\n");
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}

} // namespace BackgroundRemoval::MPLSCheck
