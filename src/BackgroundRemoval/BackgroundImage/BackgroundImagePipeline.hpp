// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>

#include <obs.h>

#include <BackgroundRemoval/IRenderingPipeline.hpp>

namespace BackgroundRemoval
{

/// Draws the image the user chooses in place of the whole frame, covering the target (SP-00010).
/// It runs no segmentation and keeps nothing of the source, so the cases of the filter's size and
/// lifecycle can run without a model.
///
/// Construct, render and destroy instances only inside the OBS graphics context.
class BackgroundImagePipeline final : public IRenderingPipeline
{
  public:
    /// Loads the image at imagePath and draws it at width x height, the size of the filter's target.
    /// @throws std::runtime_error when imagePath is empty or the image cannot be loaded.
    BackgroundImagePipeline(const std::string &imagePath, std::uint32_t width, std::uint32_t height);
    ~BackgroundImagePipeline() noexcept override;

    BackgroundImagePipeline(const BackgroundImagePipeline &) = delete;
    auto operator=(const BackgroundImagePipeline &) -> BackgroundImagePipeline & = delete;
    BackgroundImagePipeline(BackgroundImagePipeline &&) = delete;
    auto operator=(BackgroundImagePipeline &&) -> BackgroundImagePipeline & = delete;

    auto pipelineId() const noexcept -> std::int64_t override
    {
        return kBackgroundImagePipelineId;
    }
    auto width() const noexcept -> std::uint32_t override
    {
        return width_;
    }
    auto height() const noexcept -> std::uint32_t override
    {
        return height_;
    }

    // The blur settings are accepted and have no effect.
    void setBlurBgEnabled(bool) noexcept override
    {
    }
    void setBlurBgStrength(double) noexcept override
    {
    }
    void setBlurBgFocusRatio(double) noexcept override
    {
    }

    void videoRender() noexcept override;

  private:
    const std::uint32_t width_;
    const std::uint32_t height_;
    std::uint32_t imageWidth_ = 0;
    std::uint32_t imageHeight_ = 0;
    gs_texture_t *texture_ = nullptr;
};

} // namespace BackgroundRemoval
