// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImage.hpp"

#include <optional>

#include <plugin-support.h>

namespace BackgroundRemoval
{

BackgroundImage::~BackgroundImage() noexcept
{
    destroyTexture();
}

void BackgroundImage::setPath(const std::string &path) noexcept
{
    if (file_.setPath(path))
    {
        destroyTexture();
    }
}

void BackgroundImage::tick(float seconds) noexcept
{
    // The image that was loaded stays when the new one cannot be decoded.
    if (const std::optional<DecodedImage> image = file_.tick(seconds))
    {
        createTexture(*image);
    }
}

void BackgroundImage::createTexture(const DecodedImage &image) noexcept
{
    obs_enter_graphics();
    const std::uint8_t *levels[] = {image.data.get()};
    gs_texture_t *const texture = gs_texture_create(image.width, image.height, image.format, 1, levels, 0);
    if (texture)
    {
        gs_texture_destroy(texture_);
        texture_ = texture;
        width_ = image.width;
        height_ = image.height;
    }
    else
    {
        obs_log_warning("The background image could not be loaded: %s", file_.path().c_str());
    }
    obs_leave_graphics();
}

void BackgroundImage::destroyTexture() noexcept
{
    if (!texture_)
    {
        return;
    }
    obs_enter_graphics();
    gs_texture_destroy(texture_);
    obs_leave_graphics();
    texture_ = nullptr;
    width_ = 0;
    height_ = 0;
}

} // namespace BackgroundRemoval
