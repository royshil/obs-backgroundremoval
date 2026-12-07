// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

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
#include <type_traits>
#include <utility>
#include <vector>

#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

namespace BackgroundRemoval::MPLSCheck
{

namespace
{

constexpr std::size_t kWidth = MPLSOps::kModelWidth;
constexpr std::size_t kHeight = MPLSOps::kModelHeight;

/// Releases a Core Foundation object.
struct CFReleaser
{
    void operator()(CFTypeRef object) const noexcept
    {
        CFRelease(object);
    }
};

template <typename T> using CFPointer = std::unique_ptr<std::remove_pointer_t<T>, CFReleaser>;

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

auto loadRGBA(const std::string &path) -> std::vector<std::uint8_t>
{
    const CFPointer<CFURLRef> url(CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8 *>(path.c_str()), static_cast<CFIndex>(path.size()), false));
    const CFPointer<CGImageSourceRef> source(url ? CGImageSourceCreateWithURL(url.get(), nullptr) : nullptr);
    const CFPointer<CGImageRef> image(source ? CGImageSourceCreateImageAtIndex(source.get(), 0, nullptr) : nullptr);
    if (!image)
    {
        throw std::runtime_error("Cannot read the image: " + path);
    }
    const std::size_t imageWidth = CGImageGetWidth(image.get());
    const std::size_t imageHeight = CGImageGetHeight(image.get());
    if (imageWidth != kWidth || imageHeight != kHeight)
    {
        std::fprintf(stderr, "Resampling %zux%zu to %zux%zu with Core Graphics\n", imageWidth, imageHeight, kWidth,
                     kHeight);
    }

    std::vector<std::uint8_t> pixels(kWidth * kHeight * 4);
    const CFPointer<CGColorSpaceRef> colorSpace(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    const CFPointer<CGContextRef> context(colorSpace
                                              ? CGBitmapContextCreate(pixels.data(), kWidth, kHeight, 8, kWidth * 4,
                                                                      colorSpace.get(), kCGImageAlphaPremultipliedLast)
                                              : nullptr);
    if (!context)
    {
        throw std::runtime_error("Cannot draw the image: " + path);
    }
    CGContextSetInterpolationQuality(context.get(), kCGInterpolationHigh);
    CGContextDrawImage(context.get(), CGRectMake(0, 0, kWidth, kHeight), image.get());
    return pixels;
}

auto readPGM(const std::string &path) -> std::vector<std::uint8_t>
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("Cannot read the PGM: " + path);
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    // The header: P5, the width, the height and the maximum value, separated by whitespace, then one whitespace byte.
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
    if (fields.size() != 4 || fields[0] != "P5" || fields[3] != "255" || index > bytes.size())
    {
        throw std::runtime_error("Not an 8-bit binary PGM: " + path);
    }
    if (fields[1] != std::to_string(kWidth) || fields[2] != std::to_string(kHeight) ||
        bytes.size() - index != kWidth * kHeight)
    {
        throw std::runtime_error("The PGM is not " + size + ": " + path);
    }
    return {bytes.begin() + static_cast<std::ptrdiff_t>(index), bytes.end()};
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
