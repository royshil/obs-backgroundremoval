// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImagePipeline.hpp"

#include <algorithm>
#include <cmath>

#include <util/bmem.h>

#include <plugin-support.h>

namespace BackgroundRemoval
{

namespace
{

auto imagePathOf(obs_data_t *settings) noexcept -> const char *
{
    const char *const path = obs_data_get_string(settings, kBackgroundImagePathKey);
    return path ? path : "";
}

} // namespace

BackgroundImagePipeline::BackgroundImagePipeline(obs_data_t *settings, obs_source_t *source, std::uint32_t width,
                                                 std::uint32_t height)
    : settings_{settings}, source_{source}, imagePath_{imagePathOf(settings)}, width_{width}, height_{height}
{
    // A missing or broken image is the user's to fix, not a failure of the pipeline: it is logged,
    // and the pipeline draws nothing until the setting changes (SP-00010).
    const std::string &imagePath = imagePath_;
    if (imagePath.empty())
    {
        obs_log_warning("The background image could not be loaded: no image is chosen");
        return;
    }

    // Decoded as the OBS Studio image source decodes it, with premultiplied alpha; an animated image
    // gives its first frame. gs_create_texture_file_data2() is exported by OBS Studio 30 to 33, while
    // the gs_image_file4 functions are not exported by OBS Studio 33.
    gs_color_format format = GS_UNKNOWN;
    std::uint8_t *data = gs_create_texture_file_data2(imagePath.c_str(), GS_IMAGE_ALPHA_PREMULTIPLY, &format,
                                                      &imageWidth_, &imageHeight_);
    if (data && format != GS_UNKNOWN && imageWidth_ > 0 && imageHeight_ > 0)
    {
        const std::uint8_t *levels[] = {data};
        texture_ = gs_texture_create(imageWidth_, imageHeight_, format, 1, levels, 0);
    }
    bfree(data);
    if (!texture_)
    {
        obs_log_warning("The background image could not be loaded: %s", imagePath.c_str());
    }
}

BackgroundImagePipeline::~BackgroundImagePipeline() noexcept
{
    gs_texture_destroy(texture_);
}

auto BackgroundImagePipeline::update() noexcept -> bool
{
    return imagePath_ == imagePathOf(settings_);
}

// Covers the output: the largest centered region of the image with the shape of the output is
// scaled to the output, and the rest of the image is cut off. The image is drawn as the OBS Studio
// image source draws it, with sRGB decoding and encoding and premultiplied alpha.
void BackgroundImagePipeline::videoRender() noexcept
{
    // The filter context recreates the pipeline when the target's size changes; until then, draw nothing rather
    // than the image at the old size (SP-00001).
    obs_source_t *const target = obs_filter_get_target(source_);
    if (!texture_ || !target || obs_source_get_base_width(target) != width_ ||
        obs_source_get_base_height(target) != height_)
    {
        return;
    }

    const double scale =
        std::max(static_cast<double>(width_) / imageWidth_, static_cast<double>(height_) / imageHeight_);
    const auto regionWidth =
        std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(width_ / scale)), 1, imageWidth_);
    const auto regionHeight =
        std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(height_ / scale)), 1, imageHeight_);
    const std::uint32_t regionX = (imageWidth_ - regionWidth) / 2;
    const std::uint32_t regionY = (imageHeight_ - regionHeight) / 2;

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
        gs_effect_set_texture_srgb(imageParam, texture_);
        gs_draw_sprite_subregion(texture_, 0, regionX, regionY, regionWidth, regionHeight);
    }
    gs_matrix_pop();

    gs_blend_state_pop();
    gs_enable_framebuffer_srgb(previous);
}

} // namespace BackgroundRemoval
