// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

// What MPLSApplet runs on the GPU: the window, the network, the compositor and the drawing into the window, on the
// renderer OBS Studio runs on by default: OpenGL on macOS and Linux, in AppletGraphics+OpenGL.cpp, and Direct3D 11 on
// Windows, in AppletGraphics+D3D11.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositor.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOps.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

#include <SDL3/SDL.h>

namespace BackgroundRemoval
{

/// The window of the app and what it draws: the network, the compositor, and the output of the compositor shown in the
/// window with the diagnostics over it. Used on the main thread only.
class AppletGraphics
{
  public:
    struct Settings
    {
        /// Whether the mask is refined and expanded; false draws the probability as it is.
        bool refine = true;
        bool guidedFilter = false;
        /// The regularization eps of the guided filter.
        float eps = BackgroundRemoval::MPLSCompositor::kGuidedFilterEps;
        /// The radius of the box filter of the guided filter, in texels of its images.
        int radius = BackgroundRemoval::MPLSCompositorOps::kGuidedFilterRadius;
        /// The mask threshold, from which a pixel is in the foreground.
        float threshold = BackgroundRemoval::MPLSCompositor::kForegroundThreshold;
        bool blur = false;
        float strength = 4.0F;
        float focus = 0.0F;
        /// The colour the removed background shows, in linear space.
        std::array<float, 4> backgroundColor{};
    };

    /// Creates the window, with the title given, and what draws into it.
    /// @throws std::runtime_error when either cannot be created.
    static auto create(const char *title, const Settings &settings) -> std::unique_ptr<AppletGraphics>;

    virtual ~AppletGraphics() noexcept = default;

    AppletGraphics(const AppletGraphics &) = delete;
    auto operator=(const AppletGraphics &) -> AppletGraphics & = delete;
    AppletGraphics(AppletGraphics &&) = delete;
    auto operator=(AppletGraphics &&) -> AppletGraphics & = delete;

    [[nodiscard]] virtual auto window() const noexcept -> SDL_Window * = 0;

    /// The GPU and the renderer, as the app prints them.
    [[nodiscard]] virtual auto description() const -> std::string = 0;

    /// Runs the network on kModelHeight rows of kModelWidth RGBA pixels of 8 bits, packed, and waits until the GPU has
    /// run it. Its output stays on the GPU, as the probability the compositor reads until the next run.
    virtual void infer(const std::uint8_t *rgba) = 0;

    /// Uploads a frame of width x height BGRA pixels, top row first, its rows packed, which the compositor draws.
    virtual void upload(const std::uint8_t *bgra, std::size_t width, std::size_t height) = 0;

    /// Uploads an image of width x height BGRA pixels, premultiplied, top row first, its rows packed, which the
    /// compositor draws behind the foreground in place of the background colour, as Replace Background of the filter
    /// does.
    virtual void setBackground(const std::uint8_t *bgra, std::size_t width, std::size_t height) = 0;

    /// Composites the frame last uploaded with the probability of the last run of the network into the output, and
    /// waits until the GPU has drawn it.
    virtual void composite() = 0;

    /// Applies the settings of the mask and the blur from the next composition on; the background colour stays.
    virtual void setSettings(const Settings &settings) = 0;

    /// Sets the diagnostics drawn over the video: a surface of SDL_PIXELFORMAT_RGBA32.
    virtual void setOverlay(const SDL_Surface &overlay) = 0;

    /// Shows the output, or black before the first composite, in the window: fitted with the aspect of the frame,
    /// centred and mirrored or not, as its sRGB-encoded values are stored, with the diagnostics over its top left, at
    /// the scale given. A frame is shown without waiting for the display.
    virtual void present(bool mirror, int scale) = 0;

  protected:
    AppletGraphics() = default;
};

/// What the backends share: the network and the compositor on the ops of the backend, and the camera frame and the
/// output, made again when the size of the frame changes.
template <typename OpsBackend> class AppletPipeline final
{
  public:
    /// Makes the ops of the backend from the device given, if any.
    template <typename... Device>
    explicit AppletPipeline(const AppletGraphics::Settings &settings, Device... device)
        : ops(device...), backgroundColor_(settings.backgroundColor)
    {
        apply(settings);
    }

    OpsBackend ops;

    /// Applies the settings of the mask and the blur to the compositor.
    void apply(const AppletGraphics::Settings &settings) noexcept
    {
        compositor_.setMaskRefinement(!settings.refine        ? MPLSCompositor::MaskRefinement::kNone
                                      : settings.guidedFilter ? MPLSCompositor::MaskRefinement::kGuidedFilter
                                                              : MPLSCompositor::MaskRefinement::kAverage);
        compositor_.setMaskThreshold(settings.refine ? settings.threshold
                                                     : BackgroundRemoval::MPLSCompositor::kForegroundThreshold);
        compositor_.setGuidedFilterEps(settings.eps);
        compositor_.setGuidedFilterRadius(settings.radius);
        compositor_.setBlurEnabled(settings.blur);
        compositor_.setBlurStrength(settings.strength);
        compositor_.setBlurFocusPoint(settings.focus);
    }

    /// Runs the network, and waits until the GPU has run it.
    void infer(const std::uint8_t *rgba)
    {
        ops.setInput(rgba, MPLSOps::kModelWidth * 4);
        network_.infer();
        ops.finish();
    }

    /// The frame to upload a camera frame of width x height to, made again with the output when the size changes.
    auto frame(std::size_t width, std::size_t height) -> const MPLSCompositorOps::Image &
    {
        if (!frame_ || frame_->width != width || frame_->height != height)
        {
            const auto createColor = [&] {
                return ops.createImage(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                                       MPLSCompositorOps::Format::kColor);
            };
            frame_ = createColor();
            output_ = createColor();
            composited_ = false;
        }
        return *frame_;
    }

    /// The image the compositor draws behind the foreground, made of width x height, to upload an image to.
    auto background(std::size_t width, std::size_t height) -> const MPLSCompositorOps::Image &
    {
        background_ = ops.createImage(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                                      MPLSCompositorOps::Format::kColor);
        compositor_.setBackground(background_.get());
        return *background_;
    }

    /// Draws the frame with the probability given into the output, without waiting for the GPU.
    void composite(const MPLSCompositorOps::Image &probability)
    {
        ops.begin(*output_, backgroundColor_);
        compositor_.prepare(*frame_, probability);
        compositor_.draw(*frame_);
        composited_ = true;
    }

    /// The output, or null until a frame of its size has been composited.
    [[nodiscard]] auto output() const noexcept -> const MPLSCompositorOps::Image *
    {
        return composited_ ? output_.get() : nullptr;
    }

  private:
    MPLSNetwork network_{ops};
    MPLSCompositor compositor_{ops};
    std::array<float, 4> backgroundColor_;
    /// The camera frame, and what the compositor draws, in sRGB textures of the size of the frame.
    std::unique_ptr<MPLSCompositorOps::Image> frame_;
    std::unique_ptr<MPLSCompositorOps::Image> output_;
    /// The image behind the foreground, or null.
    std::unique_ptr<MPLSCompositorOps::Image> background_;
    bool composited_ = false;
};

/// Throws std::runtime_error with the error of SDL.
[[noreturn]] inline void throwSDLError(const std::string &what)
{
    throw std::runtime_error(what + ": " + SDL_GetError());
}

/// A rectangle of a drawable in pixels, centred, so that it is the same from the top or the bottom.
struct CentredRectangle
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

/// The rectangle a frame of width x height fills in a drawable, fitted with its aspect and centred.
[[nodiscard]] inline auto fitFrame(std::size_t width, std::size_t height, int drawableWidth,
                                   int drawableHeight) noexcept -> CentredRectangle
{
    const double fit = std::min(static_cast<double>(drawableWidth) / static_cast<double>(width),
                                static_cast<double>(drawableHeight) / static_cast<double>(height));
    const auto fittedWidth = static_cast<int>(std::lround(static_cast<double>(width) * fit));
    const auto fittedHeight = static_cast<int>(std::lround(static_cast<double>(height) * fit));
    return {.x = (drawableWidth - fittedWidth) / 2,
            .y = (drawableHeight - fittedHeight) / 2,
            .width = fittedWidth,
            .height = fittedHeight};
}

} // namespace BackgroundRemoval
