// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Checks each pass of MaskCompositorOpsOpenGL against a reference on the CPU: the refinement against an exact count of
// the 5x5 window, Downsample and Upsample against BlurModel of the tests, which samples as the GPU does in double
// precision, and the draws against the frame. Every pass reads 8-bit inputs and writes 8-bit outputs, so the outputs
// are compared after rounding the reference, with a tolerance of one step.

#include "OpenGLContext.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <BackgroundRemoval/MaskCompositor/BlurLevels.hpp>
#include <BackgroundRemoval/MaskCompositor/MaskCompositorOpsOpenGL.hpp>

#include "BlurModel.hpp"

using BackgroundRemoval::MaskCompositorOps;
using BackgroundRemoval::MaskCompositorOpsOpenGL;
using BackgroundRemoval::OpenGLContext;
namespace BlurModel = BackgroundRemoval::BlurModel;

namespace
{

constexpr std::uint32_t kFrameWidth = 320;
constexpr std::uint32_t kFrameHeight = 180;
constexpr std::uint32_t kMaskWidth = 32;
constexpr std::uint32_t kMaskHeight = 18;

/// The format of a texture of the caller: R8 for a probability, sRGB RGBA8 for a frame or an output.
enum class TextureFormat
{
    kR8,
    kSRGB8Alpha8,
};

struct Context
{
    OpenGLContext gl;
    MaskCompositorOpsOpenGL ops;
    std::vector<GLuint> textures;

    Context() = default;
    Context(const Context &) = delete;
    auto operator=(const Context &) -> Context & = delete;
    Context(Context &&) = delete;
    auto operator=(Context &&) -> Context & = delete;

    ~Context() noexcept
    {
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
    }

    /// A texture of the caller.
    auto texture(std::uint32_t width, std::uint32_t height, TextureFormat format) -> MaskCompositorOpsOpenGL::GLImage
    {
        GLuint texture = 0;
        glGenTextures(1, &texture);
        textures.push_back(texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        const bool r8 = format == TextureFormat::kR8;
        glTexImage2D(GL_TEXTURE_2D, 0, r8 ? GL_R8 : GL_SRGB8_ALPHA8, static_cast<GLsizei>(width),
                     static_cast<GLsizei>(height), 0, r8 ? GL_RED : GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
        BackgroundRemoval::throwIfOpenGLError("Failed to create a texture");
        return MaskCompositorOpsOpenGL::wrap(texture, width, height);
    }

    /// Writes the texels, of one byte per channel, BGRA for colour, to a texture of the caller.
    static void upload(const MaskCompositorOpsOpenGL::GLImage &image, const std::vector<std::uint8_t> &texels)
    {
        const std::size_t channels = texels.size() / (std::size_t{image.width} * image.height);
        glBindTexture(GL_TEXTURE_2D, image.texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height),
                        channels == 1 ? GL_RED : GL_BGRA, GL_UNSIGNED_BYTE, texels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    /// Reads the texels, of one byte per channel, BGRA for colour, of any image as they are stored.
    static auto read(const MaskCompositorOps::Image &image, std::size_t channels) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> texels(std::size_t{image.width} * image.height * channels);
        glBindTexture(GL_TEXTURE_2D, static_cast<const MaskCompositorOpsOpenGL::GLImage &>(image).texture);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glGetTexImage(GL_TEXTURE_2D, 0, channels == 1 ? GL_RED : GL_BGRA, GL_UNSIGNED_BYTE, texels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        return texels;
    }

    /// Runs the passes run() draws, into output for the draws.
    template <typename Run> void encode(const MaskCompositorOps::Image *output, Run run)
    {
        if (output)
        {
            ops.begin(*output, {0.0F, 0.0F, 0.0F, 0.0F});
        }
        run();
        glFinish();
        BackgroundRemoval::throwIfOpenGLError("The GPU failed to run a pass");
    }
};

/// The first channel of BGRA texels as a model image in [0, 1].
auto toModel(const std::vector<std::uint8_t> &bgra, std::uint32_t width, std::uint32_t height) -> BlurModel::Image
{
    BlurModel::Image image(width, height);
    for (std::size_t i = 0; i < image.texels.size(); ++i)
    {
        image.texels[i] = bgra[i * 4] / 255.0;
    }
    return image;
}

/// A grey BGRA image, opaque, of a smooth pattern with sharp edges, so that every tap of the filters matters.
auto pattern(std::uint32_t width, std::uint32_t height) -> std::vector<std::uint8_t>
{
    std::vector<std::uint8_t> texels(std::size_t{width} * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            const double smooth = 0.5 + 0.4 * std::sin(x * 0.13) * std::cos(y * 0.07);
            const double value = ((x / 17 + y / 11) % 3 == 0) ? 1.0 - smooth : smooth;
            const auto byte = static_cast<std::uint8_t>(std::lround(value * 255.0));
            const std::size_t i = (std::size_t{y} * width + x) * 4;
            texels[i] = texels[i + 1] = texels[i + 2] = byte;
            texels[i + 3] = 255;
        }
    }
    return texels;
}

/// The largest difference, in steps of 8 bits, between the first channel of GPU texels and a model image.
auto largestDifference(const std::vector<std::uint8_t> &gpu, std::size_t channels, const BlurModel::Image &model) -> int
{
    int largest = 0;
    for (std::size_t i = 0; i < model.texels.size(); ++i)
    {
        const int expected = static_cast<int>(std::lround(std::clamp(model.texels[i], 0.0, 1.0) * 255.0));
        largest = std::max(largest, std::abs(int{gpu[i * channels]} - expected));
    }
    return largest;
}

int failures = 0;

void report(const std::string &name, int difference, int tolerance)
{
    const bool passed = difference <= tolerance;
    std::printf("%-44s largest difference %d of 255 (tolerance %d): %s\n", name.c_str(), difference, tolerance,
                passed ? "ok" : "FAILED");
    failures += passed ? 0 : 1;
}

/// The texels of the caller read back as they were written: no pass decodes or encodes sRGB on its own.
void checkReadBack(Context &context)
{
    const std::vector<std::uint8_t> texels = pattern(kFrameWidth, kFrameHeight);
    const auto frame = context.texture(kFrameWidth, kFrameHeight, TextureFormat::kSRGB8Alpha8);
    Context::upload(frame, texels);
    const auto read = Context::read(frame, 4);
    int largest = 0;
    for (std::size_t i = 0; i < texels.size(); ++i)
    {
        largest = std::max(largest, std::abs(int{read[i]} - int{texels[i]}));
    }
    report("Reading back an sRGB texture", largest, 0);
}

void checkRefineMask(Context &context)
{
    std::vector<std::uint8_t> probability(std::size_t{kMaskWidth} * kMaskHeight);
    for (std::size_t i = 0; i < probability.size(); ++i)
    {
        probability[i] = static_cast<std::uint8_t>((i * 37 + i / kMaskWidth * 11) % 256);
    }
    const auto input = context.texture(kMaskWidth, kMaskHeight, TextureFormat::kR8);
    Context::upload(input, probability);
    const auto refined = context.ops.createImage(kMaskWidth, kMaskHeight, MaskCompositorOps::Format::kMask);
    context.encode(nullptr, [&] {
        context.ops.run(MaskCompositorOps::RefineMaskOp{.probability = input, .target = *refined, .threshold = 0.5F});
    });
    const auto gpu = Context::read(*refined, 1);

    BlurModel::Image expected(kMaskWidth, kMaskHeight);
    for (int y = 0; y < static_cast<int>(kMaskHeight); ++y)
    {
        for (int x = 0; x < static_cast<int>(kMaskWidth); ++x)
        {
            int foreground = 0;
            int count = 0;
            for (int dy = -2; dy <= 2; ++dy)
            {
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const int tx = x + dx;
                    const int ty = y + dy;
                    if (tx < 0 || ty < 0 || tx >= static_cast<int>(kMaskWidth) || ty >= static_cast<int>(kMaskHeight))
                    {
                        continue;
                    }
                    ++count;
                    foreground += probability[std::size_t(ty) * kMaskWidth + std::size_t(tx)] / 255.0 >= 0.5 ? 1 : 0;
                }
            }
            expected.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y)) =
                static_cast<double>(foreground) / count;
        }
    }
    report("RefineMask against the 5x5 count", largestDifference(gpu, 1, expected), 1);
}

void checkBlur(Context &context)
{
    const auto frame = context.texture(kFrameWidth, kFrameHeight, TextureFormat::kSRGB8Alpha8);
    Context::upload(frame, pattern(kFrameWidth, kFrameHeight));

    // The pyramid, each level downsampled on the GPU from the level above it as the GPU stored it.
    constexpr std::size_t kLevels = 4;
    std::vector<std::unique_ptr<MaskCompositorOps::Image>> downs;
    const MaskCompositorOps::Image *above = &frame;
    for (std::size_t k = 1; k <= kLevels; ++k)
    {
        const std::uint32_t width = BackgroundRemoval::blurLevelSize(above->width);
        const std::uint32_t height = BackgroundRemoval::blurLevelSize(above->height);
        downs.push_back(context.ops.createImage(width, height, MaskCompositorOps::Format::kColor));
        MaskCompositorOps::Image &level = *downs.back();
        context.encode(nullptr, [&] {
            context.ops.run(MaskCompositorOps::DownsampleOp{
                .source = *above, .target = level, .halfPixel = {0.5F / width, 0.5F / height}});
        });
        const auto source = Context::read(*above, 4);
        const auto gpu = Context::read(level, 4);
        report("Downsample to level " + std::to_string(k) + " against BlurModel",
               largestDifference(gpu, 4,
                                 BlurModel::downsample(toModel(source, above->width, above->height), width, height)),
               1);
        above = &level;
    }

    // Each upsample from level k to k - 1, blended with level k - 1 by the weight of level k for a strength that
    // gives a fractional weight, over a mask of no foreground and focus point 0, so that the strength is uniform.
    const auto probability = context.texture(kMaskWidth, kMaskHeight, TextureFormat::kR8);
    Context::upload(probability, std::vector<std::uint8_t>(std::size_t{kMaskWidth} * kMaskHeight, 0));
    const auto mask = context.ops.createImage(kMaskWidth, kMaskHeight, MaskCompositorOps::Format::kMask);
    context.encode(nullptr, [&] {
        context.ops.run(
            MaskCompositorOps::RefineMaskOp{.probability = probability, .target = *mask, .threshold = 0.5F});
    });
    for (std::size_t k = kLevels; k >= 2; --k)
    {
        const MaskCompositorOps::Image &lower = *downs[k - 1];
        const MaskCompositorOps::Image &unblurred = *downs[k - 2];
        const double offset = BackgroundRemoval::blurLevelOffset(k);
        const double scale = BackgroundRemoval::blurLevelScale(k);
        // The strength whose t (2 t^2 + 1) is halfway through the level, so its weight is one half.
        double strength = 0.0;
        while ((strength * (2.0 * strength * strength + 1.0) - offset) * scale < 0.5)
        {
            strength += 1.0 / 4096.0;
        }
        const double weight = std::clamp((strength * (2.0 * strength * strength + 1.0) - offset) * scale, 0.0, 1.0);
        const auto target =
            context.ops.createImage(unblurred.width, unblurred.height, MaskCompositorOps::Format::kColor);
        context.encode(nullptr, [&] {
            context.ops.run(MaskCompositorOps::UpsampleOp{
                .lower = lower,
                .unblurred = unblurred,
                .mask = *mask,
                .target = *target,
                .halfPixel = {0.5F / static_cast<float>(lower.width), 0.5F / static_cast<float>(lower.height)},
                .strength = static_cast<float>(strength),
                .focusPoint = 0.0F,
                .levelOffset = static_cast<float>(offset),
                .levelScale = static_cast<float>(scale)});
        });
        const auto lowerTexels = Context::read(lower, 4);
        const auto unblurredTexels = Context::read(unblurred, 4);
        const BlurModel::Image unblurredModel = toModel(unblurredTexels, unblurred.width, unblurred.height);
        BlurModel::Image expected =
            BlurModel::upsample(toModel(lowerTexels, lower.width, lower.height), unblurred.width, unblurred.height);
        for (std::size_t i = 0; i < expected.texels.size(); ++i)
        {
            expected.texels[i] = unblurredModel.texels[i] + (expected.texels[i] - unblurredModel.texels[i]) * weight;
        }
        const auto gpu = Context::read(*target, 4);
        report("Upsample to level " + std::to_string(k - 1) + " at weight 1/2 against BlurModel",
               largestDifference(gpu, 4, expected), 1);
    }
}

void checkDraws(Context &context)
{
    const std::vector<std::uint8_t> texels = pattern(kFrameWidth, kFrameHeight);
    const auto frame = context.texture(kFrameWidth, kFrameHeight, TextureFormat::kSRGB8Alpha8);
    Context::upload(frame, texels);
    const auto output = context.texture(kFrameWidth, kFrameHeight, TextureFormat::kSRGB8Alpha8);
    const auto frameModel = toModel(texels, kFrameWidth, kFrameHeight);

    context.encode(&output, [&] { context.ops.run(MaskCompositorOps::DrawFrameOp{.frame = frame}); });
    report("DrawFrame keeps an opaque frame", largestDifference(Context::read(output, 4), 4, frameModel), 0);

    // The background removed where the mask is 0 and kept where it is 1: the left half of the mask is foreground.
    const auto probability = context.texture(kMaskWidth, kMaskHeight, TextureFormat::kR8);
    std::vector<std::uint8_t> halves(std::size_t{kMaskWidth} * kMaskHeight);
    for (std::size_t i = 0; i < halves.size(); ++i)
    {
        halves[i] = i % kMaskWidth < kMaskWidth / 2 ? 255 : 0;
    }
    Context::upload(probability, halves);
    const auto mask = context.ops.createImage(kMaskWidth, kMaskHeight, MaskCompositorOps::Format::kMask);
    context.encode(nullptr, [&] {
        context.ops.run(
            MaskCompositorOps::RefineMaskOp{.probability = probability, .target = *mask, .threshold = 0.5F});
    });
    context.encode(&output,
                   [&] { context.ops.run(MaskCompositorOps::RemoveBackgroundOp{.frame = frame, .mask = *mask}); });
    const auto removed = Context::read(output, 4);
    // Far from the edge of the halves: the left quarter is the frame and the right quarter is cleared.
    int keptDifference = 0;
    int removedAlpha = 0;
    for (std::uint32_t y = 0; y < kFrameHeight; ++y)
    {
        for (std::uint32_t x = 0; x < kFrameWidth; ++x)
        {
            const std::size_t i = (std::size_t{y} * kFrameWidth + x) * 4;
            if (x < kFrameWidth / 4)
            {
                keptDifference = std::max(keptDifference, std::abs(int{removed[i]} - int{texels[i]}));
            }
            else if (x >= kFrameWidth * 3 / 4)
            {
                removedAlpha = std::max(removedAlpha, int{removed[i + 3]});
            }
        }
    }
    report("RemoveBackground keeps the foreground", keptDifference, 0);
    report("RemoveBackground clears the background (alpha)", removedAlpha, 0);

    // A black frame of alpha 128 over an output cleared to white blends in linear space, so the colour is the sRGB
    // encoding of 1 - alpha, not 1 - alpha itself, and the alpha a^2 + (1 - a).
    const auto translucent = context.texture(kFrameWidth, kFrameHeight, TextureFormat::kSRGB8Alpha8);
    std::vector<std::uint8_t> black(std::size_t{kFrameWidth} * kFrameHeight * 4, 0);
    for (std::size_t i = 3; i < black.size(); i += 4)
    {
        black[i] = 128;
    }
    Context::upload(translucent, black);
    context.ops.begin(output, {1.0F, 1.0F, 1.0F, 1.0F});
    context.encode(nullptr, [&] { context.ops.run(MaskCompositorOps::DrawFrameOp{.frame = translucent}); });
    const double alpha = 128.0 / 255.0;
    const double linear = 1.0 - alpha;
    const double encoded = linear <= 0.0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
    const int expectedColor = static_cast<int>(std::lround(encoded * 255.0));
    const int expectedAlpha = static_cast<int>(std::lround((alpha * alpha + (1.0 - alpha)) * 255.0));
    const auto blended = Context::read(output, 4);
    int colorDifference = 0;
    int alphaDifference = 0;
    for (std::size_t i = 0; i < blended.size(); i += 4)
    {
        colorDifference = std::max(colorDifference, std::abs(int{blended[i]} - expectedColor));
        alphaDifference = std::max(alphaDifference, std::abs(int{blended[i + 3]} - expectedAlpha));
    }
    report("DrawFrame blends in linear space (colour)", colorDifference, 1);
    report("DrawFrame blends in linear space (alpha)", alphaDifference, 1);
}

} // namespace

auto main() -> int
{
    try
    {
        Context context;
        std::printf("%s\n", OpenGLContext::description().c_str());
        checkReadBack(context);
        checkRefineMask(context);
        checkBlur(context);
        checkDraws(context);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return EXIT_FAILURE;
    }
    if (failures > 0)
    {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
