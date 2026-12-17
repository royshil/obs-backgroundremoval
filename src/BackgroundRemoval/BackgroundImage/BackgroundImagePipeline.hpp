// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include <obs.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>

#include "BackgroundImage.hpp"

namespace BackgroundRemoval
{

/// Draws the background image in place of the whole frame, covering the target (SP-00010). It runs
/// no segmentation and keeps nothing of the source, so the cases of the filter's size and lifecycle
/// can run without a model.
///
/// Construct, render and destroy instances only inside the OBS graphics context.
class BackgroundImagePipeline final : public IRenderingPipeline
{
  public:
    /// Draws image, which it borrows, at width x height, the size of the target of source, the
    /// filter. While no image is loaded, or while the target has another size, it draws nothing
    /// (SP-00001).
    BackgroundImagePipeline(const BackgroundImage &image, obs_source_t *source, std::uint32_t width,
                            std::uint32_t height) noexcept;
    ~BackgroundImagePipeline() noexcept override = default;

    BackgroundImagePipeline(const BackgroundImagePipeline &) = delete;
    auto operator=(const BackgroundImagePipeline &) -> BackgroundImagePipeline & = delete;
    BackgroundImagePipeline(BackgroundImagePipeline &&) = delete;
    auto operator=(BackgroundImagePipeline &&) -> BackgroundImagePipeline & = delete;

    /// The blur settings have no effect, and the image is the filter's (SP-00010).
    [[nodiscard]] auto update() noexcept -> bool override;

    // The filter ticks the image.
    void videoTick(float) noexcept override
    {
    }

    void videoRender() noexcept override;

  private:
    const BackgroundImage &image_;
    obs_source_t *const source_;
    const std::uint32_t width_;
    const std::uint32_t height_;
};

} // namespace BackgroundRemoval
