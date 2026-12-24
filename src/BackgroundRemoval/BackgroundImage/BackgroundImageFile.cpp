// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImageFile.hpp"

#include <sys/stat.h>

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

auto BackgroundImageFile::setPath(const std::string &path) noexcept -> bool
{
    if (path == path_)
    {
        return false;
    }
    path_ = path;
    modified_.reset();
    sinceCheck_ = 0.0F;
    return true;
}

auto BackgroundImageFile::tick(float seconds) noexcept -> std::optional<DecodedImage>
{
    // An empty path draws no image; FilterContext warns when the replacement is on with no image chosen.
    if (path_.empty())
    {
        return std::nullopt;
    }
    if (!modified_)
    {
        return decode();
    }
    sinceCheck_ += seconds;
    if (sinceCheck_ < kCheckInterval)
    {
        return std::nullopt;
    }
    sinceCheck_ = 0.0F;
    if (modificationTimeOf(path_) == *modified_)
    {
        return std::nullopt;
    }
    return decode();
}

auto BackgroundImageFile::decode() noexcept -> std::optional<DecodedImage>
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
    DecodedImage image;
    image.data.reset(gs_create_texture_file_data2(path_.c_str(), GS_IMAGE_ALPHA_PREMULTIPLY, &image.format,
                                                  &image.width, &image.height));
#if defined(_WIN32)
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
#endif

    if (!image.data || image.format == GS_UNKNOWN || image.width == 0 || image.height == 0)
    {
        obs_log_warning("The background image could not be loaded: %s", path_.c_str());
        return std::nullopt;
    }
    return image;
}

} // namespace BackgroundRemoval
