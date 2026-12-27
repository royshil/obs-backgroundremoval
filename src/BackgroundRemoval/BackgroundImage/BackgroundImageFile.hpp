// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <graphics/graphics.h>
#include <util/bmem.h>

namespace BackgroundRemoval
{

/// The pixels of a decoded image, with premultiplied alpha.
struct DecodedImage
{
    struct Deleter
    {
        void operator()(std::uint8_t *data) const noexcept
        {
            bfree(data);
        }
    };

    std::unique_ptr<std::uint8_t, Deleter> data;
    gs_color_format format = GS_UNKNOWN;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

/// The file of a background image: when it is to be decoded, and its decoding (SP-00010). It needs
/// neither the OBS core nor a graphics context.
class BackgroundImageFile final
{
  public:
    /// Chooses the file, which the next tick() decodes; an empty path chooses none.
    /// @return Whether the path is another one than before.
    auto setPath(std::string_view path) -> bool;

    /// Decodes the file of a new path, and checks once a second whether its modification time changed
    /// since it was last decoded, and decodes it again if it did. A file that cannot be decoded is
    /// logged as a warning, and not decoded again until one of them changes.
    /// @return The image when this call decoded one.
    [[nodiscard]] auto tick(float seconds) noexcept -> std::optional<DecodedImage>;

    [[nodiscard]] auto path() const noexcept -> const std::string &
    {
        return path_;
    }

  private:
    [[nodiscard]] auto decode() noexcept -> std::optional<DecodedImage>;

    std::string path_;
    /// The modification time of path_ when it was last decoded, or none while it is to be decoded by
    /// the next tick().
    std::optional<std::time_t> modified_;
    /// The seconds since the modification time was last checked.
    float sinceCheck_ = 0.0F;
};

} // namespace BackgroundRemoval
