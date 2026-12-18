// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImage.hpp"

#include <sys/stat.h>

#include <util/bmem.h>
#include <util/platform.h>

#if defined(_WIN32)
#include <objbase.h>
#endif

#include <plugin-support.h>

namespace BackgroundRemoval
{

namespace
{

/// How often tick() checks the modification time of the file, in seconds, as the OBS Studio image source does.
constexpr float kCheckInterval = 1.0F;

/// The modification time of the file, or -1 when it cannot be read, as the OBS Studio image source takes it.
auto modificationTimeOf(const std::string &path) noexcept -> std::time_t
{
    struct stat stats{};
    if (os_stat(path.c_str(), &stats) != 0)
    {
        return -1;
    }
    return stats.st_mtime;
}

} // namespace

BackgroundImage::~BackgroundImage() noexcept
{
    destroyTexture();
}

void BackgroundImage::setPath(const std::string &path) noexcept
{
    if (path == path_)
    {
        return;
    }
    path_ = path;
    modified_.reset();
    sinceCheck_ = 0.0F;
    destroyTexture();
}

void BackgroundImage::tick(float seconds) noexcept
{
    // An empty path draws no image; FilterContext warns when the replacement is on with no image chosen.
    if (path_.empty())
    {
        return;
    }
    if (!modified_)
    {
        load();
        return;
    }
    sinceCheck_ += seconds;
    if (sinceCheck_ < kCheckInterval)
    {
        return;
    }
    sinceCheck_ = 0.0F;
    if (modificationTimeOf(path_) != *modified_)
    {
        // The image that was loaded stays when the new one cannot be decoded.
        load();
    }
}

void BackgroundImage::load() noexcept
{
    modified_ = modificationTimeOf(path_);
    sinceCheck_ = 0.0F;

#if defined(_WIN32)
    // libobs decodes a JPEG XR image with WIC, which needs COM on the calling thread.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    // Decoded as the OBS Studio image source decodes it, with premultiplied alpha; an animated image gives its first
    // frame. gs_create_texture_file_data2() is exported by OBS Studio 30 to 33, while the gs_image_file4 functions are
    // not exported by OBS Studio 33.
    gs_color_format format = GS_UNKNOWN;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint8_t *const data =
        gs_create_texture_file_data2(path_.c_str(), GS_IMAGE_ALPHA_PREMULTIPLY, &format, &width, &height);
#if defined(_WIN32)
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
#endif

    if (!data || format == GS_UNKNOWN || width == 0 || height == 0)
    {
        bfree(data);
        obs_log_warning("The background image could not be loaded: %s", path_.c_str());
        return;
    }

    obs_enter_graphics();
    const std::uint8_t *levels[] = {data};
    gs_texture_t *const texture = gs_texture_create(width, height, format, 1, levels, 0);
    if (texture)
    {
        gs_texture_destroy(texture_);
        texture_ = texture;
        width_ = width;
        height_ = height;
    }
    else
    {
        obs_log_warning("The background image could not be loaded: %s", path_.c_str());
    }
    obs_leave_graphics();
    bfree(data);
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
