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
    /// Loads the image of the v2_BackgroundImagePath setting in settings, which it borrows
    /// (IRenderingPipeline), and draws it at width x height, the size of the target of source, the
    /// filter. When the setting is empty or the image cannot be loaded, it logs a warning and draws
    /// nothing. While the target has another size, it draws nothing (SP-00001).
    BackgroundImagePipeline(obs_data_t *settings, obs_source_t *source, std::uint32_t width, std::uint32_t height);
    ~BackgroundImagePipeline() noexcept override;

    BackgroundImagePipeline(const BackgroundImagePipeline &) = delete;
    auto operator=(const BackgroundImagePipeline &) -> BackgroundImagePipeline & = delete;
    BackgroundImagePipeline(BackgroundImagePipeline &&) = delete;
    auto operator=(BackgroundImagePipeline &&) -> BackgroundImagePipeline & = delete;

    /// The blur settings have no effect. A new image cannot be followed: the pipeline is recreated
    /// for it (SP-00010).
    [[nodiscard]] auto update() noexcept -> bool override;

    // The image is the same in every frame.
    void videoTick(float) noexcept override
    {
    }

    void videoRender() noexcept override;

  private:
    obs_data_t *const settings_;
    obs_source_t *const source_;
    /// The image that was loaded, compared with the setting on update().
    const std::string imagePath_;
    const std::uint32_t width_;
    const std::uint32_t height_;
    std::uint32_t imageWidth_ = 0;
    std::uint32_t imageHeight_ = 0;
    /// The image, or null when it could not be loaded.
    gs_texture_t *texture_ = nullptr;
};

} // namespace BackgroundRemoval
