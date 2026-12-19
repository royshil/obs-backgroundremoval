// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>

#include <obs.h>

namespace BackgroundRemoval
{

/// The background image of a filter, the file of v2_BgImagePath (SP-00010).
///
/// The file is decoded by the next tick() on the OBS graphics thread, as the OBS Studio image source
/// decodes it, and its texture is created inside the graphics context. tick() also checks once a
/// second whether the file was modified, and loads it again if it was, as the image source does.
///
/// Every member is called on a thread that OBS Studio manages, inside the callbacks of the filter
/// (SP-00026); the destructor enters the graphics context itself.
class BackgroundImage final
{
  public:
    BackgroundImage() noexcept = default;
    /// Destroys the texture inside the graphics context.
    ~BackgroundImage() noexcept;

    BackgroundImage(const BackgroundImage &) = delete;
    auto operator=(const BackgroundImage &) -> BackgroundImage & = delete;
    BackgroundImage(BackgroundImage &&) = delete;
    auto operator=(BackgroundImage &&) -> BackgroundImage & = delete;

    /// Chooses the file to show. A path other than the current one drops the image at once, and the
    /// next tick() loads the new one; an empty path loads none. An empty path or a file that cannot
    /// be decoded is logged as a warning.
    void setPath(const std::string &path) noexcept;

    /// Loads the file of a new path, and loads the file again when its modification time changed
    /// since it was last loaded. Call it once per frame with the seconds since the previous call.
    void tick(float seconds) noexcept;

    /// The image, with premultiplied alpha, or null while none is loaded. It stays valid until the
    /// next setPath() or tick().
    [[nodiscard]] auto texture() const noexcept -> gs_texture_t *
    {
        return texture_;
    }

    [[nodiscard]] auto width() const noexcept -> std::uint32_t
    {
        return width_;
    }

    [[nodiscard]] auto height() const noexcept -> std::uint32_t
    {
        return height_;
    }

  private:
    /// Decodes path_ and replaces the texture with it. The image that was loaded stays when the file
    /// cannot be decoded.
    void load() noexcept;
    /// Destroys the texture inside the graphics context.
    void destroyTexture() noexcept;

    std::string path_;
    /// The modification time of path_ when it was last loaded, or none while it is to be loaded by
    /// the next tick().
    std::optional<std::time_t> modified_;
    /// The seconds since the modification time was last checked.
    float sinceCheck_ = 0.0F;

    gs_texture_t *texture_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

} // namespace BackgroundRemoval
