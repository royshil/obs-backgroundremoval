// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImagePipeline.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <util/bmem.h>

namespace BackgroundRemoval
{

BackgroundImagePipeline::BackgroundImagePipeline(const std::string &imagePath, std::uint32_t width,
                                                 std::uint32_t height)
    : width_{width}, height_{height}
{
    if (imagePath.empty())
    {
        throw std::runtime_error("The background image could not be loaded: no image is chosen");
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
        throw std::runtime_error("The background image could not be loaded: " + imagePath);
    }
}

BackgroundImagePipeline::~BackgroundImagePipeline() noexcept
{
    gs_texture_destroy(texture_);
}

// Covers the output: the largest centered region of the image with the shape of the output is
// scaled to the output, and the rest of the image is cut off. The image is drawn as the OBS Studio
// image source draws it, with sRGB decoding and encoding and premultiplied alpha.
void BackgroundImagePipeline::videoRender() noexcept
{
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
