// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// Runs InferenceGate over a recording of model inputs, in the closed loop the plugin would run it in, and reports what
// it decided frame by frame: whether each frame ran the network, whether a block exceeded the tolerance, and the peak
// ratio of the difference of a block from the last frame that ran the network to its floor. It runs no network and
// needs no GPU.
//
// The recording is a NumPy array of uint8 of shape (frames, 144, 256, 4), the model inputs in BGRA as the plugin
// stores them, such as the input.npy of a diagnostics recording, or, with --raw, frames of BGRA of any size, such as
// FFmpeg decodes a camera recording into, which are shrunk to the model input as the plugin shrinks its target. With
// --yuv422 it reads planar 4:2:2 YCbCr instead, as FFmpeg decodes MJPEG, and converts it to BGRA as libobs converts the
// frames of an asynchronous source, so that the gate sees what the plugin sees behind OBS.

#include "LibobsConversion.hpp"
#include "ModelInput.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/InferenceGate.hpp>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

using BackgroundRemoval::InferenceGate;
using BackgroundRemoval::ModelInput;
using BackgroundRemoval::Yuv422Conversion;

namespace
{

constexpr const char *kUsage =
    "Usage: InferenceGateCheck <input.npy> [options]\n"
    "       InferenceGateCheck --raw <width>x<height> <frames.bgra | -> [options]\n"
    "       InferenceGateCheck --yuv422 <width>x<height> <frames.yuv | -> [options]\n"
    "\n"
    "Runs the inference gate over a recording of model inputs, uint8 of shape (frames, 144, 256, 4) in BGRA.\n"
    "  --raw <w>x<h>    read frames of <w> x <h> BGRA pixels instead, from a file or from the standard input, and\n"
    "                   shrink each to the model input as the plugin does, such as from\n"
    "                   ffmpeg -i <recording> -f rawvideo -pix_fmt bgra -\n"
    "  --yuv422 <w>x<h> read frames of planar 4:2:2 YCbCr of 8 bits instead, such as from\n"
    "                   ffmpeg -i <recording> -f rawvideo -pix_fmt yuvj422p -\n"
    "                   and convert them to BGRA as libobs converts the frames of a source before shrinking them\n"
    "  --matrix <m>     the matrix libobs converts with, 709 or 601 (default 709, as for a color space of Default)\n"
    "  --range <r>      the range libobs assumes, partial or full (default partial, as for a range of Default)\n"
    "  --distinct       skip the frames identical to the one before them, as a camera delivers them, instead of\n"
    "                   giving every frame of the recording to the gate as OBS renders it\n"
    "  --tolerance <r>  T, how many times its floor a block may differ from the last frame that ran the network,\n"
    "                   at least 1 (default 4)\n"
    "  --window <s>     W, the seconds over which a floor is the smallest difference between frames, in whole\n"
    "                   milliseconds (default 2)\n"
    "  --fps <n>[/<d>]  F, the frames per second at which frames are given to the gate, as an integer or an exact\n"
    "                   ratio such as 30000/1001 (default 30); M = floor(W F) must be at least 1\n"
    "  --csv <file>     write the decision for each frame\n"
    "  --blocks         also write the difference of each block from the frame before, its difference from the last\n"
    "                   frame that ran the network, and its floor to the CSV\n";

constexpr std::size_t kFrameBytes = static_cast<std::size_t>(InferenceGate::kWidth) * InferenceGate::kHeight * 4;

struct UsageError
{
};

struct Options
{
    std::string input;
    bool distinct = false;
    double tolerance = InferenceGate::Parameters{}.tolerance;
    std::uint64_t windowMilliseconds = 2000;
    InferenceGate::FrameRate frameRate;
    std::optional<std::string> csv;
    bool blocks = false;
    /// The size of the frames with --raw or --yuv422.
    std::optional<std::pair<std::size_t, std::size_t>> raw;
    bool yuv422 = false;
    bool matrix601 = false;
    bool fullRange = false;
};

auto parseNumber(const std::string &text, double minimum, double maximum) -> double
{
    char *end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != '\0' || !(value >= minimum && value <= maximum))
    {
        throw UsageError{};
    }
    return value;
}

auto parseInteger(const std::string &text) -> std::uint64_t
{
    char *end = nullptr;
    const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
    if (text.empty() || text.front() == '-' || *end != '\0' || value == 0 || value > 1'000'000'000)
    {
        throw UsageError{};
    }
    return value;
}

/// F as an integer or as an exact ratio of integers, such as 30000/1001.
auto parseFrameRate(const std::string &text) -> InferenceGate::FrameRate
{
    const std::size_t slash = text.find('/');
    if (slash == std::string::npos)
    {
        return {.numerator = parseInteger(text), .denominator = 1};
    }
    return {.numerator = parseInteger(text.substr(0, slash)), .denominator = parseInteger(text.substr(slash + 1))};
}

/// W in whole milliseconds.
auto parseMilliseconds(const std::string &text) -> std::uint64_t
{
    const double milliseconds = parseNumber(text, 0.0, 3600.0) * 1000.0;
    const double rounded = std::round(milliseconds);
    if (std::abs(milliseconds - rounded) > 1e-6)
    {
        throw UsageError{};
    }
    return static_cast<std::uint64_t>(rounded);
}

auto parseOptions(int argc, char **argv) -> Options
{
    Options options;
    bool hasInput = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument = argv[index];
        const auto value = [&]() -> std::string {
            if (++index >= argc)
            {
                throw UsageError{};
            }
            return argv[index];
        };
        if (argument == "--distinct")
        {
            options.distinct = true;
        }
        else if (argument == "--tolerance")
        {
            options.tolerance = parseNumber(value(), 1.0, 1000.0);
        }
        else if (argument == "--window")
        {
            options.windowMilliseconds = parseMilliseconds(value());
        }
        else if (argument == "--fps")
        {
            options.frameRate = parseFrameRate(value());
        }
        else if (argument == "--matrix")
        {
            const std::string matrix = value();
            if (matrix != "709" && matrix != "601")
            {
                throw UsageError{};
            }
            options.matrix601 = matrix == "601";
        }
        else if (argument == "--range")
        {
            const std::string range = value();
            if (range != "partial" && range != "full")
            {
                throw UsageError{};
            }
            options.fullRange = range == "full";
        }
        else if (argument == "--raw" || argument == "--yuv422")
        {
            if (options.raw)
            {
                throw UsageError{};
            }
            options.yuv422 = argument == "--yuv422";
            const std::string size = value();
            const std::size_t times = size.find('x');
            if (times == std::string::npos)
            {
                throw UsageError{};
            }
            const auto width = static_cast<std::size_t>(parseNumber(size.substr(0, times), 1.0, 16384.0));
            const auto height = static_cast<std::size_t>(parseNumber(size.substr(times + 1), 1.0, 16384.0));
            options.raw = {width, height};
        }
        else if (argument == "--blocks")
        {
            options.blocks = true;
        }
        else if (argument == "--csv")
        {
            options.csv = value();
        }
        else if (hasInput || (argument.starts_with("-") && argument != "-"))
        {
            throw UsageError{};
        }
        else
        {
            options.input = argument;
            hasInput = true;
        }
    }
    if (!hasInput || (options.blocks && !options.csv) || (options.yuv422 && options.raw->first % 2 != 0) ||
        InferenceGate::windowFrames(options.windowMilliseconds, options.frameRate) < 1)
    {
        throw UsageError{};
    }
    return options;
}

/// Opens a NumPy array of uint8 of shape (frames, 144, 256, 4) in C order, leaves the stream at its data, and returns
/// the number of frames.
auto openRecording(std::ifstream &stream, const std::string &path) -> std::size_t
{
    stream.open(path, std::ios::binary);
    if (!stream)
    {
        throw std::runtime_error("Cannot open " + path);
    }
    char magic[8] = {};
    stream.read(magic, sizeof(magic));
    if (!stream || std::memcmp(magic, "\x93NUMPY", 6) != 0)
    {
        throw std::runtime_error(path + " is not a NumPy array");
    }
    const auto major = static_cast<unsigned char>(magic[6]);
    std::size_t headerLength = 0;
    if (major == 1)
    {
        unsigned char length[2] = {};
        stream.read(reinterpret_cast<char *>(length), sizeof(length));
        headerLength = length[0] | (std::size_t{length[1]} << 8);
    }
    else if (major == 2 || major == 3)
    {
        unsigned char length[4] = {};
        stream.read(reinterpret_cast<char *>(length), sizeof(length));
        headerLength =
            length[0] | (std::size_t{length[1]} << 8) | (std::size_t{length[2]} << 16) | (std::size_t{length[3]} << 24);
    }
    else
    {
        throw std::runtime_error(path + " is of an unknown version of the NumPy format");
    }
    std::string header(headerLength, '\0');
    stream.read(header.data(), static_cast<std::streamsize>(headerLength));
    if (!stream)
    {
        throw std::runtime_error(path + " ends in its header");
    }
    const auto removeSpaces = [](std::string text) {
        std::erase_if(text, [](char c) { return c == ' ' || c == '\n'; });
        return text;
    };
    const std::string compact = removeSpaces(header);
    const std::string shapeKey = "'shape':(";
    const std::size_t shape = compact.find(shapeKey);
    if (compact.find("'descr':'|u1'") == std::string::npos ||
        compact.find("'fortran_order':False") == std::string::npos || shape == std::string::npos)
    {
        throw std::runtime_error(path + " is not a C-ordered array of uint8");
    }
    const std::size_t numberStart = shape + shapeKey.size();
    const std::size_t comma = compact.find(',', numberStart);
    const std::size_t close = comma == std::string::npos ? std::string::npos : compact.find(')', comma);
    if (close == std::string::npos || compact.substr(comma, close - comma) != ",144,256,4")
    {
        throw std::runtime_error(path + " is not of shape (frames, 144, 256, 4)");
    }
    return static_cast<std::size_t>(std::stoull(compact.substr(numberStart, comma - numberStart)));
}

/// Reads the frames of BGRA pixels, or of planar 4:2:2 YCbCr converted to BGRA, of a size from a file or from the
/// standard input and shrinks each to the model input.
class RawFrames final
{
  public:
    RawFrames(const std::string &path, std::size_t width, std::size_t height,
              std::optional<Yuv422Conversion> conversion)
        : file_(path == "-" ? stdin : std::fopen(path.c_str(), "rb")), width_(width), height_(height),
          conversion_(conversion), frame_(width * height * (conversion ? 2 : 4)), bgra_(width * height * 4)
    {
        if (file_ == nullptr)
        {
            throw std::runtime_error("Cannot open " + path);
        }
#if defined(_WIN32)
        // The standard input of Windows is opened in text mode, which would turn the bytes of the frames.
        if (file_ == stdin)
        {
            _setmode(_fileno(stdin), _O_BINARY);
        }
#endif
    }

    RawFrames(const RawFrames &) = delete;
    auto operator=(const RawFrames &) -> RawFrames & = delete;
    RawFrames(RawFrames &&) = delete;
    auto operator=(RawFrames &&) -> RawFrames & = delete;

    ~RawFrames() noexcept
    {
        if (file_ != stdin)
        {
            std::fclose(file_);
        }
    }

    /// Reads the next frame into input as the plugin stores the model input. Returns false at the end.
    auto read(std::vector<std::uint8_t> &input) -> bool
    {
        const std::size_t count = std::fread(frame_.data(), 1, frame_.size(), file_);
        if (count == 0 && std::feof(file_))
        {
            return false;
        }
        if (count != frame_.size())
        {
            throw std::runtime_error("The frames end within a frame");
        }
        const std::uint8_t *bgra = frame_.data();
        if (conversion_)
        {
            conversion_->convert(frame_.data(), width_, height_, bgra_.data());
            bgra = bgra_.data();
        }
        modelInput_.shrink(bgra, width_, height_, width_ * 4);
        modelInput_.store();
        input = modelInput_.storedInput;
        return true;
    }

  private:
    std::FILE *file_;
    std::size_t width_;
    std::size_t height_;
    std::optional<Yuv422Conversion> conversion_;
    std::vector<std::uint8_t> frame_;
    std::vector<std::uint8_t> bgra_;
    ModelInput modelInput_;
};

auto run(const Options &options) -> int
{
    std::ifstream stream;
    std::unique_ptr<RawFrames> rawFrames;
    std::size_t frames = 0;
    if (options.raw)
    {
        std::optional<Yuv422Conversion> conversion;
        if (options.yuv422)
        {
            conversion.emplace(options.matrix601, options.fullRange);
        }
        rawFrames = std::make_unique<RawFrames>(options.input, options.raw->first, options.raw->second, conversion);
    }
    else
    {
        frames = openRecording(stream, options.input);
    }
    // Reads the next model input. Returns false at the end.
    const auto readFrame = [&](std::size_t index, std::vector<std::uint8_t> &frame) -> bool {
        if (rawFrames)
        {
            return rawFrames->read(frame);
        }
        if (index >= frames)
        {
            return false;
        }
        stream.read(reinterpret_cast<char *>(frame.data()), static_cast<std::streamsize>(kFrameBytes));
        if (!stream)
        {
            throw std::runtime_error(options.input + " ends at frame " + std::to_string(index));
        }
        return true;
    };

    std::FILE *csv = nullptr;
    if (options.csv)
    {
        csv = std::fopen(options.csv->c_str(), "w");
        if (csv == nullptr)
        {
            throw std::runtime_error("Cannot write " + *options.csv);
        }
        std::fputs("frame,seconds,ran_network,exceeded,duplicate,peak_ratio,peak_block", csv);
        for (const char *const name : {"difference", "deviation", "floor"})
        {
            for (std::size_t block = 0; options.blocks && block < InferenceGate::kBlocks; ++block)
            {
                std::fprintf(csv, ",%s_%zu", name, block);
            }
        }
        std::fputs("\n", csv);
    }

    InferenceGate gate({.tolerance = options.tolerance,
                        .windowFrames = InferenceGate::windowFrames(options.windowMilliseconds, options.frameRate)});
    bool inferNext = true;
    std::vector<std::uint8_t> frame(kFrameBytes);
    std::vector<std::uint8_t> previous(kFrameBytes);
    std::size_t given = 0;
    std::size_t inferred = 0;
    std::size_t exceeded = 0;
    std::size_t duplicates = 0;
    std::size_t index = 0;
    for (; readFrame(index, frame); ++index)
    {
        if (options.distinct && index > 0 && frame == previous)
        {
            continue;
        }
        previous.swap(frame);
        const std::vector<std::uint8_t> &input = previous;

        const double seconds = static_cast<double>(given) * static_cast<double>(options.frameRate.denominator) /
                               static_cast<double>(options.frameRate.numerator);
        const bool ranNetwork = inferNext;
        inferNext = gate.observe(input.data(), static_cast<std::size_t>(InferenceGate::kWidth) * 4, ranNetwork);
        ++given;
        inferred += ranNetwork ? 1 : 0;
        exceeded += gate.exceeded() ? 1 : 0;
        duplicates += gate.duplicate() ? 1 : 0;
        if (csv != nullptr)
        {
            std::fprintf(csv, "%zu,%.6f,%d,%d,%d,%.4f,%zu", index, seconds, ranNetwork ? 1 : 0, gate.exceeded() ? 1 : 0,
                         gate.duplicate() ? 1 : 0, gate.peakRatio(), gate.peakBlock());
            for (const auto *const values : {&gate.differences(), &gate.deviations(), &gate.floors()})
            {
                for (std::size_t block = 0; options.blocks && block < InferenceGate::kBlocks; ++block)
                {
                    std::fprintf(csv, ",%.4f", (*values)[block]);
                }
            }
            std::fputs("\n", csv);
        }
    }
    if (csv != nullptr && std::fclose(csv) != 0)
    {
        throw std::runtime_error("Cannot write " + *options.csv);
    }

    const InferenceGate::Parameters &parameters = gate.parameters();
    std::printf("Tolerance %.2f, window %.3f s, %llu/%llu frames per second, M = %llu frames\n", parameters.tolerance,
                static_cast<double>(options.windowMilliseconds) / 1000.0,
                static_cast<unsigned long long>(options.frameRate.numerator),
                static_cast<unsigned long long>(options.frameRate.denominator),
                static_cast<unsigned long long>(parameters.windowFrames));
    std::printf("%zu frames of %zu given to the gate, %zu identical to the one before\n", given, index, duplicates);
    std::printf("Ran the network on %zu frames (%.1f%%), exceeded the tolerance on %zu\n", inferred,
                given > 0 ? 100.0 * static_cast<double>(inferred) / static_cast<double>(given) : 0.0, exceeded);
    return EXIT_SUCCESS;
}

} // namespace

auto main(int argc, char **argv) -> int
{
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument = argv[index];
        if (argument == "-h" || argument == "--help")
        {
            std::fputs(kUsage, stdout);
            return EXIT_SUCCESS;
        }
    }
    try
    {
        return run(parseOptions(argc, argv));
    }
    catch (const UsageError &)
    {
        std::fputs(kUsage, stderr);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return EXIT_FAILURE;
}
