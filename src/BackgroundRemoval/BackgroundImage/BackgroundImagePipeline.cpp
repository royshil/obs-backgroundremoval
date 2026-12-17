// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImagePipeline.hpp"

#include <algorithm>
#include <cmath>

namespace BackgroundRemoval
{

BackgroundImagePipeline::BackgroundImagePipeline(const BackgroundImage &image, obs_source_t *source,
                                                 std::uint32_t width, std::uint32_t height) noexcept
    : image_{image}, source_{source}, width_{width}, height_{height}
{
}

auto BackgroundImagePipeline::update() noexcept -> bool
{
    return true;
}

// Covers the output: the largest centered region of the image with the shape of the output is
// scaled to the output, and the rest of the image is cut off. The image is drawn as the OBS Studio
// image source draws it, with sRGB decoding and encoding and premultiplied alpha.
void BackgroundImagePipeline::videoRender() noexcept
{
    // The filter context recreates the pipeline when the target's size changes; until then, draw nothing rather
    // than the image at the old size (SP-00001).
    gs_texture_t *const texture = image_.texture();
    obs_source_t *const target = obs_filter_get_target(source_);
    if (!texture || !target || obs_source_get_base_width(target) != width_ ||
        obs_source_get_base_height(target) != height_)
    {
        return;
    }

    const std::uint32_t imageWidth = image_.width();
    const std::uint32_t imageHeight = image_.height();
    const double scale = std::max(static_cast<double>(width_) / imageWidth, static_cast<double>(height_) / imageHeight);
    const auto regionWidth =
        std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(width_ / scale)), 1, imageWidth);
    const auto regionHeight =
        std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(height_ / scale)), 1, imageHeight);
    const std::uint32_t regionX = (imageWidth - regionWidth) / 2;
    const std::uint32_t regionY = (imageHeight - regionHeight) / 2;

    gs_effect_t *const effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);

    const bool previous = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    gs_blend_state_push();
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

    gs_eparam_t *const imageParam = gs_effect_get_param_by_name(effect, "image");

    gs_matrix_push();
    gs_matrix_scale3f(static_cast<float>(width_) / static_cast<float>(regionWidth),
                      static_cast<float>(height_) / static_cast<float>(regionHeight), 1.0f);
    // The parameter is set in the loop body, right before the draw (SP-00005).
    while (gs_effect_loop(effect, "Draw"))
    {
        gs_effect_set_texture_srgb(imageParam, texture);
        gs_draw_sprite_subregion(texture, 0, regionX, regionY, regionWidth, regionHeight);
    }
    gs_matrix_pop();

    gs_blend_state_pop();
    gs_enable_framebuffer_srgb(previous);
}

} // namespace BackgroundRemoval
