// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace BackgroundRemoval::MPLSCheck
{

/// The command line of MPLSOpenGLCheck.
struct Options
{
    std::string image;
    std::optional<std::string> reference;
    std::optional<std::string> output;
    int repeatCount = 1;
};

/// A wrong command line; main() prints the usage.
struct UsageError
{
};

/// Parses the command line.
/// @throws UsageError when it is wrong.
auto parseOptions(int argc, char **argv) -> Options;

/// Draws the image at the model's size as RGBA of 8 bits in sRGB. An image of another size is resampled by Core
/// Graphics, not as the plugin scales the target, so only an image of the model's size gives the input the plugin
/// gives the network.
/// @throws std::runtime_error when it cannot be read.
auto loadRGBA(const std::string &path) -> std::vector<std::uint8_t>;

/// Reads an 8-bit binary PGM of the model's size.
/// @throws std::runtime_error when it cannot be read or is not one.
auto readPGM(const std::string &path) -> std::vector<std::uint8_t>;

/// Writes an 8-bit binary PGM of the model's size.
/// @throws std::runtime_error when it cannot be written.
void writePGM(const std::vector<std::uint8_t> &values, const std::string &path);

/// Writes the probability with --output and compares it with --reference, as SP-03003.2 compares MPLSOpsEffect with
/// ONNX Runtime: the IoU of the foreground masks at threshold 0.5, and the largest difference.
/// @returns EXIT_FAILURE when the IoU is below 0.99, else EXIT_SUCCESS.
auto report(const Options &options, const std::vector<std::uint8_t> &probability) -> int;

} // namespace BackgroundRemoval::MPLSCheck
