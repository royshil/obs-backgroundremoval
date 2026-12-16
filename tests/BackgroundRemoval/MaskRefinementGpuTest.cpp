// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-03002: Mask refinement (the 5 x 5 average and the guided filter, on the GPU through libobs)

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>

#include <DoctestRunner.hpp>

#include "Pgm.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include <graphics/graphics.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositor.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOpsEffect.hpp>

#if defined(_WIN32) && !defined(OBS_TEST_BIN_DIR)
#error OBS_TEST_BIN_DIR must be defined by the build system
#endif
#if defined(__APPLE__) && !defined(OBS_MACOS_FRAMEWORKS_DIR)
#error OBS_MACOS_FRAMEWORKS_DIR must be defined by the build system
#endif

namespace
{

constexpr std::uint32_t kMaskSize = 16;

#ifdef _WIN32
constexpr const char *kGraphicsModule = OBS_TEST_BIN_DIR "/libobs-d3d11.dll";
#elif defined(__APPLE__)
// The backend of the installed OBS Studio, by its full path: os_dlopen() appends .so to a name
// without an extension.
constexpr const char *kGraphicsModule = OBS_MACOS_FRAMEWORKS_DIR "/libobs-opengl.dylib";
#else
// Renders through EGL on the X display in DISPLAY.
constexpr const char *kGraphicsModule = "libobs-opengl";
#endif

/// A libobs graphics context on the D3D11 backend on Windows and the OpenGL backend on macOS and
/// Linux, entered for its lifetime.
class GraphicsContext final
{
  public:
    GraphicsContext()
    {
        if (gs_create(&graphics_, kGraphicsModule, 0) != GS_SUCCESS)
        {
#if !defined(_WIN32) && !defined(__APPLE__)
            if (!std::getenv("DISPLAY"))
            {
                throw std::runtime_error("gs_create failed: DISPLAY is unset; run the tests under xvfb-run");
            }
#endif
            throw std::runtime_error("gs_create failed");
        }
        gs_enter_context(graphics_);
        // As the render loop of OBS does. The OpenGL backend flips the winding when it
        // renders into a texture, so the default GS_BACK would cull every sprite.
        gs_set_cull_mode(GS_NEITHER);
    }
    ~GraphicsContext()
    {
        gs_set_render_target(nullptr, nullptr);
        gs_leave_context();
        gs_destroy(graphics_);
    }
    GraphicsContext(const GraphicsContext &) = delete;
    auto operator=(const GraphicsContext &) -> GraphicsContext & = delete;

  private:
    graphics_t *graphics_ = nullptr;
};

/// Enters the graphics context, created on the first call and kept until the process exits, as OBS
/// keeps its own: the compositor's effect is compiled once per process and shared.
void enterGraphics()
{
    static GraphicsContext s_graphics;
}

using UniqueTexture = std::unique_ptr<gs_texture_t, decltype(&gs_texture_destroy)>;

auto makeTexture(std::uint32_t width, std::uint32_t height, gs_color_format format, const std::uint8_t *texels)
    -> UniqueTexture
{
    const std::uint8_t *data[] = {texels};
    UniqueTexture texture(gs_texture_create(width, height, format, 1, data, 0), gs_texture_destroy);
    REQUIRE(texture);
    return texture;
}

/// Reads an R8 texture of width x height back.
auto readR8(gs_texture_t *texture, std::uint32_t width = kMaskSize, std::uint32_t height = kMaskSize)
    -> std::vector<std::uint8_t>
{
    std::unique_ptr<gs_stagesurf_t, decltype(&gs_stagesurface_destroy)> stage(
        gs_stagesurface_create(width, height, GS_R8), gs_stagesurface_destroy);
    REQUIRE(stage);
    gs_stage_texture(stage.get(), texture);
    std::uint8_t *data = nullptr;
    std::uint32_t linesize = 0;
    REQUIRE(gs_stagesurface_map(stage.get(), &data, &linesize));
    std::vector<std::uint8_t> texels(static_cast<std::size_t>(width) * height);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            texels[y * width + x] = data[y * linesize + x];
        }
    }
    gs_stagesurface_unmap(stage.get());
    return texels;
}

/// Refines a probability mask of width x height at the fixed foreground threshold, by the 5 x 5 average unless
/// refinement says otherwise, and returns the refined mask.
auto refine(const std::vector<std::uint8_t> &probability, std::uint32_t width = kMaskSize,
            std::uint32_t height = kMaskSize,
            BackgroundRemoval::MPLSCompositor::MaskRefinement refinement =
                BackgroundRemoval::MPLSCompositor::MaskRefinement::kAverage) -> std::vector<std::uint8_t>
{
    const std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * height * 4, 255);
    UniqueTexture imageTexture = makeTexture(width, height, GS_BGRA, image.data());
    UniqueTexture probabilityTexture = makeTexture(width, height, GS_R8, probability.data());
    using BackgroundRemoval::MPLSCompositorOpsEffect;
    MPLSCompositorOpsEffect ops;
    BackgroundRemoval::MPLSCompositor compositor{ops};
    compositor.setMaskRefinement(refinement);
    compositor.prepare(MPLSCompositorOpsEffect::wrap(imageTexture.get()),
                       MPLSCompositorOpsEffect::wrap(probabilityTexture.get()));
    // prepare() leaves its last target bound; unbind it, as the pipeline restores its own,
    // before the compositor destroys that texture.
    gs_set_render_target(nullptr, nullptr);
    return readR8(MPLSCompositorOpsEffect::textureOf(*compositor.refinedMask()), width, height);
}

/// Refines a probability with the guided filter, guided by frame, RGBA of width x height, and returns its output at
/// the size of the frame.
auto refineGuided(const std::vector<std::uint8_t> &frame, std::uint32_t width, std::uint32_t height,
                  const std::vector<std::uint8_t> &probability, std::uint32_t probabilityWidth,
                  std::uint32_t probabilityHeight) -> std::vector<std::uint8_t>
{
    UniqueTexture frameTexture = makeTexture(width, height, GS_RGBA, frame.data());
    UniqueTexture probabilityTexture = makeTexture(probabilityWidth, probabilityHeight, GS_R8, probability.data());
    using BackgroundRemoval::MPLSCompositor;
    using BackgroundRemoval::MPLSCompositorOpsEffect;
    MPLSCompositorOpsEffect ops;
    MPLSCompositor compositor{ops};
    compositor.setMaskRefinement(MPLSCompositor::MaskRefinement::kGuidedFilter);
    compositor.prepare(MPLSCompositorOpsEffect::wrap(frameTexture.get()),
                       MPLSCompositorOpsEffect::wrap(probabilityTexture.get()));
    gs_set_render_target(nullptr, nullptr);
    return readR8(MPLSCompositorOpsEffect::textureOf(*compositor.refinedMask()), width, height);
}

/// Draws what compositor prepared for image, RGBA of width x height, into a cleared render target with blending off,
/// and returns its RGBA texels.
auto drawComposite(BackgroundRemoval::MPLSCompositor &compositor, gs_texture_t *image, std::uint32_t width,
                   std::uint32_t height) -> std::vector<std::uint8_t>
{
    using BackgroundRemoval::MPLSCompositorOpsEffect;
    UniqueTexture target(gs_texture_create(width, height, GS_RGBA, 1, nullptr, GS_RENDER_TARGET), gs_texture_destroy);
    REQUIRE(target);
    gs_set_render_target(target.get(), nullptr);
    gs_set_viewport(0, 0, static_cast<int>(width), static_cast<int>(height));
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_matrix_push();
    gs_matrix_identity();
    vec4 transparent;
    vec4_zero(&transparent);
    gs_clear(GS_CLEAR_COLOR, &transparent, 0.0F, 0);
    gs_enable_blending(false);
    compositor.draw(MPLSCompositorOpsEffect::wrap(image));
    gs_enable_blending(true);
    gs_matrix_pop();
    gs_set_render_target(nullptr, nullptr);

    std::unique_ptr<gs_stagesurf_t, decltype(&gs_stagesurface_destroy)> stage(
        gs_stagesurface_create(width, height, GS_RGBA), gs_stagesurface_destroy);
    REQUIRE(stage);
    gs_stage_texture(stage.get(), target.get());
    std::uint8_t *data = nullptr;
    std::uint32_t linesize = 0;
    REQUIRE(gs_stagesurface_map(stage.get(), &data, &linesize));
    std::vector<std::uint8_t> texels(static_cast<std::size_t>(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        std::copy_n(data + static_cast<std::size_t>(y) * linesize, static_cast<std::size_t>(width) * 4,
                    texels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * width * 4));
    }
    gs_stagesurface_unmap(stage.get());
    return texels;
}

/// Refines a probability of probabilityWidth x probabilityHeight by the 5 x 5 average, draws a white frame of width x
/// height with the background removed at the mask threshold threshold, and returns whether each pixel is kept: its
/// alpha is at least 128.
auto keptAtThreshold(const std::vector<std::uint8_t> &probability, std::uint32_t probabilityWidth,
                     std::uint32_t probabilityHeight, std::uint32_t width, std::uint32_t height, float threshold)
    -> std::vector<bool>
{
    const std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * height * 4, 255);
    UniqueTexture imageTexture = makeTexture(width, height, GS_RGBA, image.data());
    UniqueTexture probabilityTexture = makeTexture(probabilityWidth, probabilityHeight, GS_R8, probability.data());
    using BackgroundRemoval::MPLSCompositor;
    using BackgroundRemoval::MPLSCompositorOpsEffect;
    MPLSCompositorOpsEffect ops;
    MPLSCompositor compositor{ops};
    compositor.setMaskThreshold(threshold);
    compositor.prepare(MPLSCompositorOpsEffect::wrap(imageTexture.get()),
                       MPLSCompositorOpsEffect::wrap(probabilityTexture.get()));
    const std::vector<std::uint8_t> texels = drawComposite(compositor, imageTexture.get(), width, height);
    std::vector<bool> kept(static_cast<std::size_t>(width) * height);
    for (std::size_t i = 0; i < kept.size(); ++i)
    {
        kept[i] = texels[i * 4 + 3] >= 128;
    }
    return kept;
}

/// Draws a frame of width x height in black and white squares of 8 pixels, blurred with the person in focus where the
/// mask, without refinement, is probability everywhere and the mask threshold is threshold, and returns its RGBA
/// texels.
auto blurredAtThreshold(std::uint8_t probability, float threshold, std::uint32_t width, std::uint32_t height)
    -> std::vector<std::uint8_t>
{
    std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            std::uint8_t *pixel = &image[(static_cast<std::size_t>(y) * width + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = ((x / 8 + y / 8) % 2 == 0) ? 255 : 0;
            pixel[3] = 255;
        }
    }
    UniqueTexture imageTexture = makeTexture(width, height, GS_RGBA, image.data());
    const std::vector<std::uint8_t> probabilities(static_cast<std::size_t>(kMaskSize) * kMaskSize, probability);
    UniqueTexture probabilityTexture = makeTexture(kMaskSize, kMaskSize, GS_R8, probabilities.data());
    using BackgroundRemoval::MPLSCompositor;
    using BackgroundRemoval::MPLSCompositorOpsEffect;
    MPLSCompositorOpsEffect ops;
    MPLSCompositor compositor{ops};
    compositor.setMaskRefinement(MPLSCompositor::MaskRefinement::kNone);
    compositor.setMaskThreshold(threshold);
    compositor.setBlurEnabled(true);
    compositor.setBlurStrength(8.0F);
    compositor.setBlurFocusPoint(0.0F);
    compositor.prepare(MPLSCompositorOpsEffect::wrap(imageTexture.get()),
                       MPLSCompositorOpsEffect::wrap(probabilityTexture.get()));
    return drawComposite(compositor, imageTexture.get(), width, height);
}

/// The largest difference between two images of the same size, channel by channel.
auto largestDifference(const std::vector<std::uint8_t> &a, const std::vector<std::uint8_t> &b) -> int
{
    REQUIRE(a.size() == b.size());
    int largest = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        largest = std::max(largest, std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])));
    }
    return largest;
}

/// An RGBA frame of width x height whose pixel at x has the gray level of gray(x).
template <typename Gray>
auto grayFrame(std::uint32_t width, std::uint32_t height, Gray gray) -> std::vector<std::uint8_t>
{
    std::vector<std::uint8_t> frame(static_cast<std::size_t>(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            const std::uint8_t level = gray(x);
            std::uint8_t *pixel = &frame[(static_cast<std::size_t>(y) * width + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = level;
            pixel[3] = 255;
        }
    }
    return frame;
}

/// An image of floats with channels values per texel, sampled as a linear sampler with clamped addressing does.
struct Plane
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t channels = 1;
    std::vector<double> values;

    auto at(int x, int y, std::uint32_t c) const -> double
    {
        x = std::clamp(x, 0, static_cast<int>(width) - 1);
        y = std::clamp(y, 0, static_cast<int>(height) - 1);
        return values[(static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * channels + c];
    }

    auto sample(double u, double v, std::uint32_t c) const -> double
    {
        const double x = u * width - 0.5;
        const double y = v * height - 0.5;
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const double fx = x - x0;
        const double fy = y - y0;
        const double top = at(x0, y0, c) * (1.0 - fx) + at(x0 + 1, y0, c) * fx;
        const double bottom = at(x0, y0 + 1, c) * (1.0 - fx) + at(x0 + 1, y0 + 1, c) * fx;
        return top * (1.0 - fy) + bottom * fy;
    }
};

/// The mean of each channel over the window of radius r around each texel, counting only texels inside the plane.
auto boxMean(const Plane &plane, int r) -> Plane
{
    Plane result = plane;
    const int w = static_cast<int>(plane.width);
    const int h = static_cast<int>(plane.height);
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            for (std::uint32_t c = 0; c < plane.channels; ++c)
            {
                double sum = 0.0;
                int count = 0;
                for (int ty = std::max(0, y - r); ty <= std::min(h - 1, y + r); ++ty)
                {
                    for (int tx = std::max(0, x - r); tx <= std::min(w - 1, x + r); ++tx)
                    {
                        sum += plane.at(tx, ty, c);
                        ++count;
                    }
                }
                result.values[(static_cast<std::size_t>(y) * plane.width + x) * plane.channels + c] = sum / count;
            }
        }
    }
    return result;
}

/// The guided filter of SP-00003 requirement 4 in double precision, as the shaders define it: the opacity of each
/// pixel of frame, RGBA of width x height, in [0, 1].
auto guidedReference(const std::vector<std::uint8_t> &frame, std::uint32_t width, std::uint32_t height,
                     const std::vector<std::uint8_t> &probability, std::uint32_t probabilityWidth,
                     std::uint32_t probabilityHeight) -> std::vector<double>
{
    using BackgroundRemoval::MPLSCompositor;
    using BackgroundRemoval::MPLSCompositorOps;
    Plane luma{width, height, 1, std::vector<double>(static_cast<std::size_t>(width) * height)};
    for (std::size_t i = 0; i < luma.values.size(); ++i)
    {
        luma.values[i] = (0.2126 * frame[i * 4] + 0.7152 * frame[i * 4 + 1] + 0.0722 * frame[i * 4 + 2]) / 255.0;
    }
    Plane probabilityPlane{probabilityWidth, probabilityHeight, 1, {}};
    for (std::uint8_t value : probability)
    {
        probabilityPlane.values.push_back(value / 255.0);
    }

    const std::uint32_t s = MPLSCompositor::kGuidedFilterSubsampling;
    const std::uint32_t subWidth = (width + s - 1) / s;
    const std::uint32_t subHeight = (height + s - 1) / s;
    Plane inputs{subWidth, subHeight, 4, std::vector<double>(static_cast<std::size_t>(subWidth) * subHeight * 4)};
    for (std::uint32_t y = 0; y < subHeight; ++y)
    {
        for (std::uint32_t x = 0; x < subWidth; ++x)
        {
            const double u = (x + 0.5) / subWidth;
            const double v = (y + 0.5) / subHeight;
            const double guide = luma.sample(u, v, 0);
            const double input = probabilityPlane.sample(u, v, 0) >= MPLSCompositor::kForegroundThreshold ? 1.0 : 0.0;
            double *texel = &inputs.values[(static_cast<std::size_t>(y) * subWidth + x) * 4];
            texel[0] = guide;
            texel[1] = input;
            texel[2] = guide * input;
            texel[3] = guide * guide;
        }
    }
    const Plane means = boxMean(inputs, MPLSCompositorOps::kGuidedFilterRadius);
    Plane coefficients{subWidth, subHeight, 2, std::vector<double>(static_cast<std::size_t>(subWidth) * subHeight * 2)};
    for (std::size_t i = 0; i < static_cast<std::size_t>(subWidth) * subHeight; ++i)
    {
        const double *m = &means.values[i * 4];
        const double a = (m[2] - m[0] * m[1]) / (m[3] - m[0] * m[0] + MPLSCompositor::kGuidedFilterEps);
        coefficients.values[i * 2] = a;
        coefficients.values[i * 2 + 1] = m[1] - a * m[0];
    }
    const Plane meanCoefficients = boxMean(coefficients, MPLSCompositorOps::kGuidedFilterRadius);
    std::vector<double> output(static_cast<std::size_t>(width) * height);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            const double u = (x + 0.5) / width;
            const double v = (y + 0.5) / height;
            const double q = meanCoefficients.sample(u, v, 0) * luma.at(static_cast<int>(x), static_cast<int>(y), 0) +
                             meanCoefficients.sample(u, v, 1);
            output[static_cast<std::size_t>(y) * width + x] = std::clamp(q, 0.0, 1.0);
        }
    }
    return output;
}

/// R8 stores a share s as round(s * 255); allow one step for the conversion.
auto matchesShare(std::uint8_t texel, double share) -> bool
{
    return std::abs(static_cast<double>(texel) - share * 255.0) <= 1.0;
}

} // namespace

TEST_CASE("SP-03002.1 Interior texel")
{
    enterGraphics();
    constexpr std::uint32_t cx = 8;
    constexpr std::uint32_t cy = 8;
    std::vector<std::uint8_t> probability(kMaskSize * kMaskSize, 0);
    int set = 0;
    for (std::uint32_t y = cy - 2; y <= cy + 2 && set < 13; ++y)
    {
        for (std::uint32_t x = cx - 2; x <= cx + 2 && set < 13; ++x)
        {
            probability[y * kMaskSize + x] = 255;
            ++set;
        }
    }
    const std::vector<std::uint8_t> refined = refine(probability);
    const std::uint8_t texel = refined[cy * kMaskSize + cx];
    CAPTURE(static_cast<int>(texel));
    CHECK(matchesShare(texel, 13.0 / 25.0));
    CHECK(texel >= 128);
}

TEST_CASE("SP-03002.2 Corner texel")
{
    enterGraphics();
    std::vector<std::uint8_t> probability(kMaskSize * kMaskSize, 0);
    const std::pair<std::uint32_t, std::uint32_t> foreground[] = {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {1, 1}};
    for (const auto &[x, y] : foreground)
    {
        probability[y * kMaskSize + x] = 255;
    }
    const std::vector<std::uint8_t> refined = refine(probability);
    const std::uint8_t texel = refined[0];
    CAPTURE(static_cast<int>(texel));
    // 5 of the 9 texels inside the mask; counting the 16 outside it would give 5 / 25.
    CHECK(matchesShare(texel, 5.0 / 9.0));
    CHECK_FALSE(matchesShare(texel, 5.0 / 25.0));
}

TEST_CASE("SP-03002.4 Agreement with the reference")
{
    enterGraphics();
    const TestPgm::Gray probability = TestPgm::read(TEST_DATA_DIR "/portrait-umireon-256x144.probability.pgm");
    const TestPgm::Gray reference = TestPgm::read(TEST_DATA_DIR "/portrait-umireon-256x144.refined.pgm");
    REQUIRE(probability.width == reference.width);
    REQUIRE(probability.height == reference.height);

    const std::vector<std::uint8_t> refined = refine(probability.values, probability.width, probability.height);
    const std::vector<bool> shader =
        TestPgm::upscaledForeground(TestPgm::toUnit(refined), probability.width, probability.height, 1280, 720);
    const std::vector<bool> numpy =
        TestPgm::upscaledForeground(TestPgm::toUnit(reference.values), reference.width, reference.height, 1280, 720);
    std::size_t agree = 0;
    for (std::size_t i = 0; i < shader.size(); ++i)
    {
        agree += shader[i] == numpy[i] ? 1 : 0;
    }
    const double agreement = static_cast<double>(agree) / static_cast<double>(shader.size());
    CAPTURE(agreement);
    CHECK(agreement >= 0.995);
}

TEST_CASE("SP-03002.5 Threshold boundary")
{
    enterGraphics();
    constexpr std::uint32_t cx = 8;
    constexpr std::uint32_t cy = 8;
    std::vector<std::uint8_t> probability(kMaskSize * kMaskSize, 0);
    int set = 0;
    for (std::uint32_t y = cy - 2; y <= cy + 2; ++y)
    {
        for (std::uint32_t x = cx - 2; x <= cx + 2; ++x)
        {
            // 128 / 255 reaches the threshold 0.5 and 127 / 255 falls short of it.
            probability[y * kMaskSize + x] = set < 13 ? 128 : 127;
            ++set;
        }
    }
    const std::vector<std::uint8_t> refined = refine(probability);
    const std::uint8_t texel = refined[cy * kMaskSize + cx];
    CAPTURE(static_cast<int>(texel));
    CHECK(matchesShare(texel, 13.0 / 25.0));
}

TEST_CASE("SP-03002.6 Guided filter agreement with the reference")
{
    enterGraphics();
    const TestPgm::Rgb rgb = TestPgm::readRgb(TEST_DATA_DIR "/portrait-umireon-256x144.ppm");
    const TestPgm::Gray probability = TestPgm::read(TEST_DATA_DIR "/portrait-umireon-256x144.probability.pgm");
    std::vector<std::uint8_t> frame(static_cast<std::size_t>(rgb.width) * rgb.height * 4, 255);
    for (std::size_t i = 0; i < static_cast<std::size_t>(rgb.width) * rgb.height; ++i)
    {
        for (std::size_t c = 0; c < 3; ++c)
        {
            frame[i * 4 + c] = rgb.values[i * 3 + c];
        }
    }

    const std::vector<std::uint8_t> shader =
        refineGuided(frame, rgb.width, rgb.height, probability.values, probability.width, probability.height);
    const std::vector<double> reference =
        guidedReference(frame, rgb.width, rgb.height, probability.values, probability.width, probability.height);
    std::size_t agree = 0;
    double worst = 0.0;
    for (std::size_t i = 0; i < shader.size(); ++i)
    {
        const double difference = std::abs(static_cast<double>(shader[i]) - reference[i] * 255.0);
        worst = std::max(worst, difference);
        agree += difference <= 2.0 ? 1 : 0;
    }
    const double agreement = static_cast<double>(agree) / static_cast<double>(shader.size());
    CAPTURE(agreement);
    CAPTURE(worst);
    CHECK(agreement >= 0.995);
}

TEST_CASE("SP-03002.7 Guided filter follows the edges of the frame")
{
    enterGraphics();
    constexpr std::uint32_t width = 256;
    constexpr std::uint32_t height = 64;
    constexpr std::uint32_t middle = width / 2;
    const std::vector<std::uint8_t> frame =
        grayFrame(width, height, [](std::uint32_t x) -> std::uint8_t { return x < middle ? 51 : 204; });
    std::vector<std::uint8_t> probability(static_cast<std::size_t>(width) * height, 0);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = middle - 5; x < width; ++x)
        {
            probability[static_cast<std::size_t>(y) * width + x] = 255;
        }
    }
    const std::vector<std::uint8_t> output = refineGuided(frame, width, height, probability, width, height);
    const std::uint32_t y = height / 2;
    for (std::uint32_t x = 0; x < width; ++x)
    {
        const int value = output[static_cast<std::size_t>(y) * width + x];
        CAPTURE(x);
        CAPTURE(value);
        if (x >= middle)
        {
            CHECK(value >= 230);
        }
        else
        {
            CHECK(value < 128);
        }
        if (x < width / 4)
        {
            CHECK(value <= 25);
        }
    }
}

TEST_CASE("SP-03002.8 Guided filter on a flat frame")
{
    enterGraphics();
    constexpr std::uint32_t width = 256;
    constexpr std::uint32_t height = 64;
    constexpr std::uint32_t middle = width / 2;
    const std::vector<std::uint8_t> frame = grayFrame(width, height, [](std::uint32_t) -> std::uint8_t { return 128; });
    std::vector<std::uint8_t> probability(static_cast<std::size_t>(width) * height, 0);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = middle; x < width; ++x)
        {
            probability[static_cast<std::size_t>(y) * width + x] = 255;
        }
    }
    const std::vector<std::uint8_t> output = refineGuided(frame, width, height, probability, width, height);
    const std::uint32_t y = height / 2;
    const std::uint8_t *row = &output[static_cast<std::size_t>(y) * width];
    for (std::uint32_t x = 1; x < width; ++x)
    {
        CAPTURE(x);
        CHECK(row[x] + 1 >= row[x - 1]);
    }
    for (std::uint32_t x = 0; x < width / 4; ++x)
    {
        CAPTURE(x);
        CHECK(row[x] <= 1);
        CHECK(row[width - 1 - x] >= 254);
    }
    CAPTURE(static_cast<int>(row[middle - 1]));
    CAPTURE(static_cast<int>(row[middle]));
    CHECK(std::abs(row[middle - 1] + row[middle] - 255) <= 26);
}

TEST_CASE("SP-03002.9 Mask threshold moves the outline")
{
    enterGraphics();
    constexpr std::uint32_t probabilitySize = 64;
    constexpr std::uint32_t size = 128;
    std::vector<std::uint8_t> probability(static_cast<std::size_t>(probabilitySize) * probabilitySize, 0);
    for (std::uint32_t y = 0; y < probabilitySize; ++y)
    {
        for (std::uint32_t x = 32; x < probabilitySize; ++x)
        {
            probability[static_cast<std::size_t>(y) * probabilitySize + x] = 255;
        }
    }
    // The share of the foreground rises by 1/5 a texel from texel 29 to texel 34, which the frame samples at
    // column X as texel X / 2 - 1/4, so it reaches t at column 58.5 + 10 t.
    for (const auto &[threshold, first] :
         {std::pair{0.0F, 0U}, std::pair{0.1F, 60U}, std::pair{0.3F, 62U}, std::pair{0.5F, 64U}, std::pair{0.7F, 66U},
          std::pair{0.9F, 68U}, std::pair{1.0F, 69U}})
    {
        CAPTURE(threshold);
        const std::vector<bool> kept =
            keptAtThreshold(probability, probabilitySize, probabilitySize, size, size, threshold);
        int wrong = 0;
        for (std::uint32_t y = 0; y < size; ++y)
        {
            for (std::uint32_t x = 0; x < size; ++x)
            {
                wrong += kept[static_cast<std::size_t>(y) * size + x] != (x >= first) ? 1 : 0;
            }
        }
        CHECK(wrong == 0);
    }
}

TEST_CASE("SP-03002.10 Without refinement the mask is the probability")
{
    enterGraphics();
    std::vector<std::uint8_t> probability(kMaskSize * kMaskSize);
    for (std::size_t i = 0; i < probability.size(); ++i)
    {
        probability[i] = static_cast<std::uint8_t>((i * 37) % 256);
    }
    const std::vector<std::uint8_t> mask =
        refine(probability, kMaskSize, kMaskSize, BackgroundRemoval::MPLSCompositor::MaskRefinement::kNone);
    CHECK(mask == probability);
}

TEST_CASE("SP-03002.11 Blur follows the mask threshold")
{
    enterGraphics();
    constexpr std::uint32_t size = 128;
    // 153 / 255 = 0.6. At threshold 0.2 it counts as 0.5 + 0.5 (0.6 - 0.2) / 0.8 = 0.75, 191 / 255 at 0.5; at threshold
    // 0.9 as 0.5 x 0.6 / 0.9 = 1 / 3, 85 / 255 at 0.5.
    const std::vector<std::uint8_t> atHalf = blurredAtThreshold(153, 0.5F, size, size);
    const std::vector<std::uint8_t> atLow = blurredAtThreshold(153, 0.2F, size, size);
    const std::vector<std::uint8_t> atHigh = blurredAtThreshold(153, 0.9F, size, size);
    CHECK(largestDifference(atLow, blurredAtThreshold(191, 0.5F, size, size)) <= 2);
    CHECK(largestDifference(atHigh, blurredAtThreshold(85, 0.5F, size, size)) <= 2);
    CHECK(largestDifference(atLow, atHalf) > 8);
    CHECK(largestDifference(atHigh, atHalf) > 8);
}

int main(int argc, char **argv)
{
    doctest::Context context(argc, argv);
    return TestHelpers::runTests(context);
}
