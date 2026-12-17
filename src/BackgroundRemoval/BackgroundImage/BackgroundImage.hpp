// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <thread>

#include <obs.h>

namespace BackgroundRemoval
{

/// The background image of a filter, the file of v2_BackgroundImagePath (SP-00010).
///
/// The file is decoded on a thread of its own, so that a large image never holds up the graphics
/// thread, and its texture is created by the next tick() inside the graphics context. Until then the
/// image that was loaded before stays. tick() also checks once a second whether the file was
/// modified, and loads it again if it was, as the OBS Studio image source does.
///
/// Every member is called on the OBS graphics thread, outside the graphics context; the destructor
/// may be called on any thread, and enters the graphics context itself.
class BackgroundImage final
{
  public:
    BackgroundImage() noexcept = default;
    /// Waits for a decoding in progress, and destroys the texture inside the graphics context.
    ~BackgroundImage() noexcept;

    BackgroundImage(const BackgroundImage &) = delete;
    auto operator=(const BackgroundImage &) -> BackgroundImage & = delete;
    BackgroundImage(BackgroundImage &&) = delete;
    auto operator=(BackgroundImage &&) -> BackgroundImage & = delete;

    /// Chooses the file to show. A path other than the current one drops the image at once and
    /// starts decoding the new one; an empty path loads none. An empty path or a file that cannot be
    /// decoded is logged as a warning.
    void setPath(const std::string &path) noexcept;

    /// Creates the texture of a decoding that has finished, inside the graphics context, and starts
    /// decoding the file again when its modification time changed since it was last decoded. Call it
    /// once per frame with the seconds since the previous call.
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
    /// The decoded pixels, which bfree() frees, or null when the file could not be decoded.
    struct Decoded
    {
        std::uint8_t *data = nullptr;
        gs_color_format format = GS_UNKNOWN;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    /// Starts decoding path_ on a new thread. A decoding in progress must have been joined.
    void startDecoding() noexcept;
    /// Joins the decoding thread, whether or not it has finished.
    void joinDecoding() noexcept;
    /// Replaces the texture with the decoded pixels, and frees them.
    void createTexture(Decoded &decoded) noexcept;
    /// Destroys the texture inside the graphics context.
    void destroyTexture() noexcept;

    std::string path_;
    /// The modification time of path_ when its decoding started, or none when no decoding has started.
    std::optional<std::time_t> modified_;
    /// The seconds since the modification time was last checked.
    float sinceCheck_ = 0.0F;

    /// The thread that decodes path_, joinable from its start until tick() or setPath() joins it.
    std::thread decoder_;
    /// Set by the decoding thread when decoded_ holds its result.
    std::atomic<bool> decodedReady_ = false;
    /// The result of the decoding thread, written by it before decodedReady_ is set.
    Decoded decoded_;
    /// Set when path_ changed while a decoding of another path was in progress: its result is
    /// dropped, and path_ is decoded after it.
    bool decodingStale_ = false;

    gs_texture_t *texture_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

} // namespace BackgroundRemoval
