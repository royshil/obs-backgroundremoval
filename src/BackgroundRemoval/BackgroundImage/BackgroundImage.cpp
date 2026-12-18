// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundImage.hpp"

#include <exception>
#include <system_error>
#include <utility>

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
    joinDecoding();
    bfree(decoded_.data);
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

    if (decoder_.joinable())
    {
        // The decoding of the former path finishes on its own; tick() drops its result and starts this one.
        decodingStale_ = true;
        return;
    }
    startDecoding();
}

void BackgroundImage::tick(float seconds) noexcept
{
    if (decoder_.joinable())
    {
        if (!decodedReady_.load(std::memory_order_acquire))
        {
            return;
        }
        joinDecoding();
        Decoded decoded = std::exchange(decoded_, Decoded{});
        if (std::exchange(decodingStale_, false))
        {
            bfree(decoded.data);
            startDecoding();
            return;
        }
        createTexture(decoded);
        return;
    }

    if (path_.empty() || !modified_)
    {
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
        // The image that was loaded stays until the new one is decoded.
        startDecoding();
    }
}

void BackgroundImage::startDecoding() noexcept
{
    // An empty path draws no image; FilterContext warns when the replacement is on with no image chosen.
    if (path_.empty())
    {
        return;
    }

    modified_ = modificationTimeOf(path_);
    sinceCheck_ = 0.0F;
    decodedReady_.store(false, std::memory_order_relaxed);
    try
    {
        decoder_ = std::thread([this, path = path_]() noexcept {
#if defined(_WIN32)
            // libobs decodes a JPEG XR image with WIC, which needs COM on the calling thread.
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
            // Decoded as the OBS Studio image source decodes it, with premultiplied alpha; an animated image gives its
            // first frame. gs_create_texture_file_data2() is exported by OBS Studio 30 to 33, while the gs_image_file4
            // functions are not exported by OBS Studio 33.
            Decoded decoded;
            decoded.data = gs_create_texture_file_data2(path.c_str(), GS_IMAGE_ALPHA_PREMULTIPLY, &decoded.format,
                                                        &decoded.width, &decoded.height);
            if (!decoded.data || decoded.format == GS_UNKNOWN || decoded.width == 0 || decoded.height == 0)
            {
                bfree(decoded.data);
                decoded = Decoded{};
                obs_log_warning("The background image could not be loaded: %s", path.c_str());
            }
#if defined(_WIN32)
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
#endif
            decoded_ = decoded;
            decodedReady_.store(true, std::memory_order_release);
        });
    }
    catch (const std::system_error &error)
    {
        obs_log_warning("The background image could not be loaded: %s", error.what());
    }
}

void BackgroundImage::joinDecoding() noexcept
{
    if (decoder_.joinable())
    {
        decoder_.join();
    }
}

void BackgroundImage::createTexture(Decoded &decoded) noexcept
{
    // A decoding or a texture that failed keeps the image that was loaded, if any: a new path has dropped it already,
    // so only a reload of the same file keeps one.
    if (decoded.data)
    {
        obs_enter_graphics();
        const std::uint8_t *levels[] = {decoded.data};
        gs_texture_t *const texture = gs_texture_create(decoded.width, decoded.height, decoded.format, 1, levels, 0);
        if (texture)
        {
            gs_texture_destroy(texture_);
            texture_ = texture;
            width_ = decoded.width;
            height_ = decoded.height;
        }
        else
        {
            obs_log_warning("The background image could not be loaded: %s", path_.c_str());
        }
        obs_leave_graphics();
    }
    bfree(decoded.data);
    decoded.data = nullptr;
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
