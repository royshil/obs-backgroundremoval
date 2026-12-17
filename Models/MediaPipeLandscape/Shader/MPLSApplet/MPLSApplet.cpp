// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// An SDL3 app that evaluates MediaPipe Selfie Segmenter (landscape) on the frames of a camera and draws them with
// MPLSCompositor, the background removed, replaced or blurred as the plugin draws it, on the renderer OBS Studio runs
// on by default, as AppletGraphics runs them: MPLSOpsOpenGL on macOS and Linux, and MPLSOpsD3D11 on Windows.
// Each frame is shrunk to the model input as the plugin draws its target into it: one bilinear sample per model pixel,
// at its centre, over the whole frame, rounded to 8 bits as the plugin's input render target stores it. The
// experimental InferenceGate of SP-00022 decides from each frame whether the next one runs the network, in the closed
// loop the plugin would run it in; a frame that does not is composited with the probability of the last frame that did.
//
// Every setting is given on the command line; nothing is adjusted once it runs. The camera is read with the camera API
// of SDL in its native format, which the app converts to BGRA itself: with SDL, but for Motion JPEG on Linux, which
// libjpeg-turbo decodes, for SDL cannot decode the frames of UVC cameras, which leave out the Huffman tables.
// Everything runs on the main thread: the events, the clock of F, the network, the gate, the compositor and the window.
// The diagnostics are drawn over the video with the debug text of SDL and printed to the standard output.

#include "AppletGraphics.hpp"
#include "ModelInput.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/InferenceGate.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositor.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositorOps.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#if defined(__linux__)
#include <turbojpeg.h>
#endif

using BackgroundRemoval::AppletGraphics;
using BackgroundRemoval::InferenceGate;
using BackgroundRemoval::ModelInput;
using BackgroundRemoval::MPLSCompositor;
using BackgroundRemoval::MPLSCompositorOps;
using BackgroundRemoval::MPLSLayerError;
using BackgroundRemoval::MPLSOps;
using BackgroundRemoval::throwSDLError;

namespace
{

constexpr std::size_t kWidth = MPLSOps::kModelWidth;
constexpr std::size_t kHeight = MPLSOps::kModelHeight;

static_assert(InferenceGate::kWidth == kWidth && InferenceGate::kHeight == kHeight);
static_assert(ModelInput::kWidth == kWidth && ModelInput::kHeight == kHeight);

/// The interval, by the clock of the camera, over which the diagnostics sum up the frames, and at which they are shown.
constexpr double kStatusSeconds = 0.5;

/// The colour the removed background shows, in linear space.
constexpr std::array<float, 4> kBackgroundColor{0.2F, 0.2F, 0.2F, 1.0F};

/// W by default, the starting value of section 10 of SP-00022.
constexpr double kDefaultWindowSeconds = 2.0;

/// The highest frame rate the camera is run at by default.
constexpr double kMaxFrameRate = 60.0;

/// The longest the main loop waits for an event before it looks at the camera and the clock again.
constexpr std::int32_t kPollMilliseconds = 2;

/// The diagnostics: the columns and lines of the debug text of SDL, 8 x 8 pixels a character. The first line is the
/// state of the app, and the others the diagnostics of the last interval; the box keeps its size.
constexpr int kOverlayColumns = 120;
constexpr std::size_t kStatusLines = 6;
constexpr int kOverlayLines = 1 + static_cast<int>(kStatusLines);
constexpr int kOverlayLineHeight = 10;
constexpr int kOverlayMargin = 4;

/// The message of the exception being handled.
auto describeCurrentException() -> std::string
{
    try
    {
        throw;
    }
    catch (const MPLSLayerError &error)
    {
        return std::string(error.what()) + ": " + error.layerName();
    }
    catch (const std::exception &error)
    {
        return error.what();
    }
    catch (...)
    {
        return "Unknown error";
    }
}

/// Formats as std::snprintf does.
template <typename... Arguments> auto format(const char *pattern, Arguments... arguments) -> std::string
{
    const int length = std::snprintf(nullptr, 0, pattern, arguments...);
    if (length <= 0)
    {
        return {};
    }
    // Into a buffer of its own rather than a std::string, whose short buffer GCC takes for its size.
    std::vector<char> buffer(static_cast<std::size_t>(length) + 1);
    std::snprintf(buffer.data(), buffer.size(), pattern, arguments...);
    return std::string(buffer.data(), static_cast<std::size_t>(length));
}

// MARK: - The camera

/// The name of a pixel format without the prefix of SDL, such as NV12 or MJPG.
auto pixelFormatName(SDL_PixelFormat format) -> std::string
{
    std::string_view name = SDL_GetPixelFormatName(format);
    constexpr std::string_view kPrefix = "SDL_PIXELFORMAT_";
    if (name.starts_with(kPrefix))
    {
        name.remove_prefix(kPrefix.size());
    }
    return std::string(name);
}

/// The name of a colorspace that a camera reports.
auto colorspaceName(SDL_Colorspace colorspace) -> std::string
{
    switch (colorspace)
    {
    case SDL_COLORSPACE_SRGB:
        return "sRGB";
    case SDL_COLORSPACE_JPEG:
        return "JPEG";
    case SDL_COLORSPACE_BT601_LIMITED:
        return "BT.601 limited";
    case SDL_COLORSPACE_BT601_FULL:
        return "BT.601 full";
    case SDL_COLORSPACE_BT709_LIMITED:
        return "BT.709 limited";
    case SDL_COLORSPACE_BT709_FULL:
        return "BT.709 full";
    case SDL_COLORSPACE_BT2020_LIMITED:
        return "BT.2020 limited";
    case SDL_COLORSPACE_BT2020_FULL:
        return "BT.2020 full";
    default:
        return format("colorspace 0x%08x", static_cast<unsigned>(colorspace));
    }
}

/// The frame rate of a spec, in frames per second.
[[nodiscard]] auto frameRateOf(const SDL_CameraSpec &spec) noexcept -> double
{
    return spec.framerate_denominator == 0
               ? 0.0
               : static_cast<double>(spec.framerate_numerator) / static_cast<double>(spec.framerate_denominator);
}

/// A spec as --list shows it.
auto describe(const SDL_CameraSpec &spec) -> std::string
{
    return format("%s %dx%d %d/%d fps, %s", pixelFormatName(spec.format).c_str(), spec.width, spec.height,
                  spec.framerate_numerator, spec.framerate_denominator, colorspaceName(spec.colorspace).c_str());
}

/// A camera and the specs it supports without conversion, in the order SDL lists them.
struct Camera
{
    SDL_CameraID id = 0;
    std::string name;
    std::vector<SDL_CameraSpec> specs;
};

/// The cameras of the system, in the order SDL lists them.
auto enumerateCameras() -> std::vector<Camera>
{
    int count = 0;
    SDL_CameraID *const ids = SDL_GetCameras(&count);
    if (ids == nullptr)
    {
        throwSDLError("Cannot list the cameras");
    }
    std::vector<Camera> cameras;
    for (int index = 0; index < count; ++index)
    {
        Camera camera{.id = ids[index], .name = {}, .specs = {}};
        const char *const name = SDL_GetCameraName(ids[index]);
        camera.name = name != nullptr ? name : "?";
        int specCount = 0;
        SDL_CameraSpec **const specs = SDL_GetCameraSupportedFormats(ids[index], &specCount);
        if (specs != nullptr)
        {
            for (int spec = 0; spec < specCount; ++spec)
            {
                camera.specs.push_back(*specs[spec]);
            }
            SDL_free(specs);
        }
        cameras.push_back(std::move(camera));
    }
    SDL_free(ids);
    return cameras;
}

/// The spec run by default: the highest frame rate up to kMaxFrameRate, the largest frame of that rate, and of those,
/// one that is not MJPEG; the first of equals as SDL lists them. -1 when none is listed.
auto defaultSpec(const std::vector<SDL_CameraSpec> &specs) -> int
{
    int best = -1;
    double bestRate = 0.0;
    std::uint64_t bestArea = 0;
    for (std::size_t index = 0; index < specs.size(); ++index)
    {
        const SDL_CameraSpec &spec = specs[index];
        const double rate = frameRateOf(spec);
        // Within one frame per second of the limit, for rates such as 60.00024.
        if (rate > kMaxFrameRate + 1.0 || spec.width <= 0 || spec.height <= 0)
        {
            continue;
        }
        const std::uint64_t area = static_cast<std::uint64_t>(spec.width) * static_cast<std::uint64_t>(spec.height);
        const bool sameRate = std::abs(rate - bestRate) <= 0.5;
        const bool better =
            best < 0 || rate > bestRate + 0.5 || (sameRate && area > bestArea) ||
            (sameRate && area == bestArea && specs[static_cast<std::size_t>(best)].format == SDL_PIXELFORMAT_MJPG &&
             spec.format != SDL_PIXELFORMAT_MJPG);
        if (better)
        {
            best = static_cast<int>(index);
            bestRate = rate;
            bestArea = area;
        }
    }
    return best;
}

/// Prints the cameras and their specs, the spec run by default marked.
void listCameras(const std::vector<Camera> &cameras)
{
    if (cameras.empty())
    {
        std::printf("No camera.\n");
        return;
    }
    for (std::size_t camera = 0; camera < cameras.size(); ++camera)
    {
        std::printf("Camera %zu: %s\n", camera, cameras[camera].name.c_str());
        const int chosen = defaultSpec(cameras[camera].specs);
        if (cameras[camera].specs.empty())
        {
            std::printf("    (SDL lists no format before the camera is opened)\n");
        }
        for (std::size_t spec = 0; spec < cameras[camera].specs.size(); ++spec)
        {
            std::printf("    Format %zu: %s%s\n", spec, describe(cameras[camera].specs[spec]).c_str(),
                        static_cast<int>(spec) == chosen ? " (default)" : "");
        }
    }
}

#if defined(__linux__)
/// Decodes the frames of Motion JPEG to BGRA with libjpeg-turbo, which supplies the standard Huffman tables that UVC
/// cameras leave out of their frames, as JFIF states the colour: BT.601 over the full range.
class JpegDecoder final
{
  public:
    JpegDecoder() : handle_(tj3Init(TJINIT_DECOMPRESS))
    {
        if (handle_ == nullptr)
        {
            throw std::runtime_error("Cannot initialize libjpeg-turbo");
        }
    }
    ~JpegDecoder() noexcept
    {
        tj3Destroy(handle_);
    }
    JpegDecoder(const JpegDecoder &) = delete;
    auto operator=(const JpegDecoder &) -> JpegDecoder & = delete;
    JpegDecoder(JpegDecoder &&) = delete;
    auto operator=(JpegDecoder &&) -> JpegDecoder & = delete;

    /// Decodes a frame of width x height into bgra; false when it is not one or cannot be decoded. TJPF_BGRA sets the
    /// alpha to 255. A warning, such as of data after the end of the image, keeps the frame.
    auto decode(const void *data, std::size_t size, int width, int height, std::uint8_t *bgra) noexcept -> bool
    {
        const auto *const bytes = static_cast<const unsigned char *>(data);
        if (tj3DecompressHeader(handle_, bytes, size) != 0 || tj3Get(handle_, TJPARAM_JPEGWIDTH) != width ||
            tj3Get(handle_, TJPARAM_JPEGHEIGHT) != height)
        {
            return false;
        }
        return tj3Decompress8(handle_, bytes, size, bgra, width * 4, TJPF_BGRA) == 0 ||
               tj3GetErrorCode(handle_) == TJERR_WARNING;
    }

  private:
    tjhandle handle_;
};
#endif

/// The directory of the logs of the gate, with a separator at its end: ~/Library/Logs/MPLSApplet on macOS,
/// %LOCALAPPDATA%\\MPLSApplet\\Logs on Windows, and $XDG_STATE_HOME/MPLSApplet/Logs, by default
/// ~/.local/state/MPLSApplet/Logs, elsewhere. In UTF-8, as SDL takes and gives paths.
auto logDirectory() -> std::string
{
    const char *const homeFolder = SDL_GetUserFolder(SDL_FOLDER_HOME);
    // With a separator at its end.
    const std::string home = homeFolder != nullptr ? homeFolder : "./";
#if defined(__APPLE__)
    return home + "Library/Logs/MPLSApplet/";
#elif defined(_WIN32)
    const char *const localAppData = SDL_getenv("LOCALAPPDATA");
    return (localAppData != nullptr ? std::string(localAppData) : home + "AppData\\Local") + "\\MPLSApplet\\Logs\\";
#else
    const char *const state = SDL_getenv("XDG_STATE_HOME");
    return (state != nullptr && state[0] == '/' ? std::string(state) : home + ".local/state") + "/MPLSApplet/Logs/";
#endif
}

// MARK: - The command line

/// The settings of a run, all given on the command line.
struct Options
{
    bool list = false;
    bool help = false;
    /// An index of the cameras as --list shows them.
    std::size_t camera = 0;
    /// A part of the name of the camera, which picks it instead of the index when not empty.
    std::string cameraName;
    /// An index of the formats of the camera as --list shows them, or the default.
    std::optional<std::size_t> format;
    bool refine = true;
    bool guidedFilter = false;
    /// The regularization eps of the guided filter.
    float eps = MPLSCompositor::kGuidedFilterEps;
    /// The radius of the box filter of the guided filter.
    int radius = MPLSCompositorOps::kGuidedFilterRadius;
    /// The mask threshold, from which a pixel is in the foreground.
    float threshold = MPLSCompositor::kForegroundThreshold;
    bool blur = false;
    float strength = 4.0F;
    float focus = 0.0F;
    /// A BMP file drawn behind the person in place of the background; empty for none.
    std::string background;
    bool mirror = true;
    bool gate = true;
    /// A file whose lines, appended while the app runs, press the keys they name; empty for none.
    std::string control;
    double tolerance = InferenceGate::Parameters{}.tolerance;
    /// W in whole milliseconds, so that M = floor(W F) is computed exactly.
    std::uint64_t windowMilliseconds = static_cast<std::uint64_t>(std::lround(kDefaultWindowSeconds * 1000.0));
};

constexpr char kUsage[] = R"(Usage: MPLSApplet [options]

  --list               List the cameras and their formats, and exit.
  --camera N           Run camera N of --list (default 0), or the first whose name contains N when N is not a number.
                       A name holds while macOS asks for the camera, when the order of the cameras can differ.
  --format N           Run format N of the camera in --list (default: the one marked).
  --guided-filter      Refine the mask with the guided filter instead of the 5 x 5 average.
  --eps E              The regularization eps of the guided filter, from 0.000001 to 1 (default 0.0001).
  --radius N           The radius of the box filter of the guided filter, in texels of its means, 1 to 8 (default 4).
  --no-refinement      Draw the probability as it is, with no refinement or mask threshold.
  --threshold T        The mask threshold, from which a pixel is in the foreground, 0 to 1 (default 0.5).
  --background FILE    Draw the image of the BMP file behind the person instead of removing the background.
  --blur               Blur the background, or the image behind the person, instead of removing it.
  --strength S         The strength of the blur (default 4).
  --focus P            The focus point of the blur (default 0).
  --no-mirror          Show the frames as the camera gives them, not mirrored.
  --no-gate            Run the network on every frame.
  --tolerance T        T of the inference gate (default %.2f).
  --window W           W of the inference gate, in seconds (default %.1f).
  --control FILE       Press the keys below whose names, G, R, Up, Down, ], [, Right or Left, are appended to FILE, one a
                       line, as a program that cannot type into the window does. Lines already in FILE are skipped.
  --help               Show this help, and exit.

Keys while it runs:
  G                    Switch between the guided filter and the 5 x 5 average.
  R                    Turn the refinement and the mask threshold off or on.
  Up, Down             Multiply or divide the eps of the guided filter by 10.
  ], [                 Widen or narrow the box filter of the guided filter by one texel.
  Right, Left          Raise or lower the mask threshold by 0.05.
)";

template <typename Number> auto parseNumber(std::string_view option, std::string_view text) -> Number
{
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size())
    {
        throw std::invalid_argument("Not a number for " + std::string(option) + ": " + std::string(text));
    }
    return value;
}

/// @throws std::invalid_argument on an option it does not know or a value out of range.
auto parseOptions(int argc, char **argv) -> Options
{
    Options options;
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view option = argv[index];
        const auto value = [&]() -> std::string_view {
            if (index + 1 >= argc)
            {
                throw std::invalid_argument("No value for " + std::string(option));
            }
            return argv[++index];
        };
        if (option == "--list")
        {
            options.list = true;
        }
        else if (option == "--help")
        {
            options.help = true;
        }
        else if (option == "--camera")
        {
            const std::string_view text = value();
            if (!text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; }))
            {
                options.camera = parseNumber<std::size_t>(option, text);
            }
            else
            {
                options.cameraName = text;
            }
        }
        else if (option == "--format")
        {
            options.format = parseNumber<std::size_t>(option, value());
        }
        else if (option == "--guided-filter")
        {
            options.guidedFilter = true;
        }
        else if (option == "--eps")
        {
            options.eps = parseNumber<float>(option, value());
            if (!(options.eps >= MPLSCompositor::kMinGuidedFilterEps &&
                  options.eps <= MPLSCompositor::kMaxGuidedFilterEps))
            {
                throw std::invalid_argument("--eps must be from 0.000001 to 1");
            }
        }
        else if (option == "--radius")
        {
            options.radius = parseNumber<int>(option, value());
            if (options.radius < 1 || options.radius > MPLSCompositorOps::kMaxGuidedFilterRadius)
            {
                throw std::invalid_argument("--radius must be from 1 to 8");
            }
        }
        else if (option == "--no-refinement")
        {
            options.refine = false;
        }
        else if (option == "--threshold")
        {
            options.threshold = parseNumber<float>(option, value());
            if (!(options.threshold >= 0.0F && options.threshold <= 1.0F))
            {
                throw std::invalid_argument("--threshold must be from 0 to 1");
            }
        }
        else if (option == "--background")
        {
            options.background = value();
        }
        else if (option == "--blur")
        {
            options.blur = true;
        }
        else if (option == "--strength")
        {
            options.strength = parseNumber<float>(option, value());
        }
        else if (option == "--focus")
        {
            options.focus = parseNumber<float>(option, value());
        }
        else if (option == "--control")
        {
            options.control = value();
        }
        else if (option == "--no-mirror")
        {
            options.mirror = false;
        }
        else if (option == "--no-gate")
        {
            options.gate = false;
        }
        else if (option == "--tolerance")
        {
            options.tolerance = parseNumber<double>(option, value());
            if (!(options.tolerance > 0.0))
            {
                throw std::invalid_argument("--tolerance must be positive");
            }
        }
        else if (option == "--window")
        {
            const double seconds = parseNumber<double>(option, value());
            if (!(seconds > 0.0 && seconds <= 3600.0))
            {
                throw std::invalid_argument("--window must be positive, in seconds");
            }
            options.windowMilliseconds = static_cast<std::uint64_t>(std::lround(seconds * 1000.0));
        }
        else
        {
            throw std::invalid_argument("Unknown option: " + std::string(option));
        }
    }
    return options;
}

// MARK: - The gate and the log

/// The inference gate of one stream (section 9.4 of SP-00022) in the closed loop the plugin would run it in: the
/// decision made from frame N applies to frame N + 1, and the first frame of the stream runs the network.
struct Gate
{
    explicit Gate(const InferenceGate::Parameters &parameters) noexcept : gate(parameters)
    {
    }

    InferenceGate gate;
    bool inferNext = true;
};

/// A log of the gate, a line of CSV for each frame. Each launch writes a new file.
class GateLog final
{
  public:
    /// Opens a new file in the directory given, named by the local time; on failure the log writes nothing.
    explicit GateLog(const std::string &directory)
    {
        SDL_Time now = 0;
        SDL_DateTime local{};
        if (!SDL_CreateDirectory(directory.c_str()) || !SDL_GetCurrentTime(&now) ||
            !SDL_TimeToDateTime(now, &local, true))
        {
            return;
        }
        const std::string candidate = directory + format("gate-%04d%02d%02d-%02d%02d%02d.csv", local.year, local.month,
                                                         local.day, local.hour, local.minute, local.second);
        file_ = SDL_IOFromFile(candidate.c_str(), "w");
        if (file_ == nullptr)
        {
            return;
        }
        path = candidate;
        std::string header = "seconds,unix_seconds,camera,stream,gate_enabled,tolerance,window_frames,ran_network,"
                             "exceeded,duplicate,peak_ratio,peak_block,frame_ms,inference_ms";
        for (const char *const column : {"difference", "deviation", "floor"})
        {
            for (std::size_t block = 0; block < InferenceGate::kBlocks; ++block)
            {
                header += format(",%s_%zu", column, block);
            }
        }
        writeLine(header);
    }

    GateLog(const GateLog &) = delete;
    auto operator=(const GateLog &) -> GateLog & = delete;
    GateLog(GateLog &&) = delete;
    auto operator=(GateLog &&) -> GateLog & = delete;

    ~GateLog() noexcept
    {
        if (file_ != nullptr)
        {
            SDL_CloseIO(file_);
        }
    }

    /// The file, or empty.
    std::string path;

    struct Frame
    {
        double seconds;
        const char *camera;
        std::uint64_t stream;
        bool gateEnabled;
        bool ranNetwork;
        double frameMilliseconds;
        double inferenceMilliseconds;
    };

    void write(const Frame &frame, const InferenceGate &gate)
    {
        if (file_ == nullptr)
        {
            return;
        }
        const InferenceGate::Parameters &parameters = gate.parameters();
        const double unixSeconds =
            std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::string line =
            format("%.6f,%.3f,\"%s\",%llu,%d,%.3f,%llu,%d,%d,%d,%.4f,%zu,%.3f,%.3f", frame.seconds, unixSeconds,
                   frame.camera, static_cast<unsigned long long>(frame.stream), frame.gateEnabled ? 1 : 0,
                   parameters.tolerance, static_cast<unsigned long long>(parameters.windowFrames),
                   frame.ranNetwork ? 1 : 0, gate.exceeded() ? 1 : 0, gate.duplicate() ? 1 : 0, gate.peakRatio(),
                   gate.peakBlock(), frame.frameMilliseconds, frame.inferenceMilliseconds);
        for (const auto *const values : {&gate.differences(), &gate.deviations(), &gate.floors()})
        {
            for (const double value : *values)
            {
                line += format(",%.4f", value);
            }
        }
        writeLine(line);
    }

    void flush() noexcept
    {
        if (file_ != nullptr)
        {
            SDL_FlushIO(file_);
        }
    }

  private:
    /// Writes a line at once, for SDL writes a file on Windows without a buffer.
    void writeLine(std::string line)
    {
        line += '\n';
        SDL_WriteIO(file_, line.data(), line.size());
    }

    SDL_IOStream *file_ = nullptr;
};

/// The frames of one interval of the diagnostics.
struct StatusInterval
{
    /// The time of the tick that starts the interval, in seconds of the clock, when started.
    bool started = false;
    double start = 0.0;
    /// The frames, one at each tick, and those that repeated the frame before because no new frame had arrived.
    int frames = 0;
    int repeated = 0;
    int inferred = 0;
    /// The frames on which a block exceeded the tolerance.
    int exceeded = 0;
    /// The peak ratios the gate measured on the frames that did not run the network.
    double skippedPeakRatio = 0.0;
    /// The frames that ran the network and exceeded the tolerance again, so that the next ran it too, the sum of their
    /// finite peak ratios, and how often each block held the peak among them: what keeps a motion running the network.
    int runFrames = 0;
    double runPeakRatio = 0.0;
    std::array<int, InferenceGate::kBlocks> runPeakBlocks{};
    double frameMilliseconds = 0.0;
    double inferenceMilliseconds = 0.0;
    double compositionMilliseconds = 0.0;
    /// The frames of the camera converted to BGRA, and how long that took, outside the time of a frame.
    int converted = 0;
    double conversionMilliseconds = 0.0;
};

// MARK: - The diagnostics

/// The diagnostics drawn with the debug text of SDL into a surface, which AppletGraphics draws over the video.
class Overlay final
{
  public:
    Overlay()
        : surface_(SDL_CreateSurface(kOverlayColumns * 8 + kOverlayMargin * 2,
                                     kOverlayLines * kOverlayLineHeight + kOverlayMargin * 2, SDL_PIXELFORMAT_RGBA32))
    {
        if (surface_ == nullptr)
        {
            throwSDLError("Cannot create the surface of the diagnostics");
        }
        renderer_ = SDL_CreateSoftwareRenderer(surface_);
        if (renderer_ == nullptr)
        {
            SDL_DestroySurface(surface_);
            throwSDLError("Cannot create the renderer of the diagnostics");
        }
    }

    Overlay(const Overlay &) = delete;
    auto operator=(const Overlay &) -> Overlay & = delete;
    Overlay(Overlay &&) = delete;
    auto operator=(Overlay &&) -> Overlay & = delete;

    ~Overlay() noexcept
    {
        SDL_DestroyRenderer(renderer_);
        SDL_DestroySurface(surface_);
    }

    /// Draws the lines into the surface, in a box of kOverlayLines of kOverlayColumns characters whatever the lines
    /// are: those beyond it are not drawn, and those longer are cut.
    auto draw(const std::vector<std::string> &lines) -> const SDL_Surface &
    {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 176);
        SDL_RenderClear(renderer_);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
        const int count = std::min(static_cast<int>(lines.size()), kOverlayLines);
        for (int line = 0; line < count; ++line)
        {
            const std::string text =
                lines[static_cast<std::size_t>(line)].substr(0, static_cast<std::size_t>(kOverlayColumns));
            SDL_RenderDebugText(renderer_, static_cast<float>(kOverlayMargin),
                                static_cast<float>(kOverlayMargin + line * kOverlayLineHeight), text.c_str());
        }
        SDL_FlushRenderer(renderer_);
        return *surface_;
    }

  private:
    SDL_Surface *surface_;
    SDL_Renderer *renderer_ = nullptr;
};

// MARK: - The app

/// The window, its context, the camera and the loop of the clock of F.
class Applet final
{
  public:
    Applet(const Options &options, const Camera &camera, const SDL_CameraSpec &requested)
        : options_(options), cameraName_(camera.name)
    {
        graphicsSettings_ = {.refine = options.refine,
                             .guidedFilter = options.guidedFilter,
                             .eps = options.eps,
                             .radius = options.radius,
                             .threshold = options.threshold,
                             .blur = options.blur,
                             .strength = options.strength,
                             .focus = options.focus,
                             .backgroundColor = kBackgroundColor};
        graphics_ = AppletGraphics::create("MPLSApplet", graphicsSettings_);
        std::printf("Graphics: %s\n", graphics_->description().c_str());
        if (!options.background.empty())
        {
            loadBackground(options.background);
        }

        gateLog_ = std::make_unique<GateLog>(logDirectory());
        const std::string title = gateLog_->path.empty() ? "MPLSApplet - Cannot write the log of the gate"
                                                         : "MPLSApplet - Logging the gate to " + gateLog_->path;
        SDL_SetWindowTitle(graphics_->window(), title.c_str());
        std::printf("%s\n", title.c_str());

        camera_ = SDL_OpenCamera(camera.id, &requested);
        if (camera_ == nullptr)
        {
            throwSDLError("Cannot open " + cameraName_);
        }
        cameraId_ = camera.id;
        std::printf("Camera: %s, requested %s\n", cameraName_.c_str(), describe(requested).c_str());
        describeSettings();
        std::printf("Settings: %s\n", settings_.c_str());
        // macOS asks the user, on behalf of the app that launched this one, such as a terminal; until they answer, or
        // when they denied it before, no frame arrives.
        const SDL_CameraPermissionState permission = SDL_GetCameraPermissionState(camera_);
        std::printf("Permission of the camera: %s\n", permission == SDL_CAMERA_PERMISSION_STATE_APPROVED ? "approved"
                                                      : permission == SDL_CAMERA_PERMISSION_STATE_DENIED ? "denied"
                                                                                                         : "pending");
        std::fflush(stdout);
        statusLines_.back() = settings_;
        setState("Waiting for the permission of the camera: " + cameraName_);
    }

    Applet(const Applet &) = delete;
    auto operator=(const Applet &) -> Applet & = delete;
    Applet(Applet &&) = delete;
    auto operator=(Applet &&) -> Applet & = delete;

    ~Applet() noexcept
    {
        if (camera_ != nullptr)
        {
            SDL_CloseCamera(camera_);
        }
        if (gateLog_)
        {
            gateLog_->flush();
        }
        graphics_.reset();
    }

    /// Runs until the window is closed.
    void run()
    {
        bool running = true;
        while (running)
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                running = handle(event) && running;
            }
            if (!running)
            {
                break;
            }
            readControl();
            if (approved_ && !failed_)
            {
                try
                {
                    step();
                }
                catch (...)
                {
                    fail("Failed: " + describeCurrentException());
                }
            }
            if (needsPresent_)
            {
                present();
            }
            SDL_WaitEventTimeout(nullptr, waitMilliseconds());
        }
    }

  private:
    /// Sets settings_ from the options and graphicsSettings_.
    /// Draws the image of the BMP file behind the person, covering the frame as Replace Background of the filter does.
    void loadBackground(const std::string &path)
    {
        SDL_Surface *const loaded = SDL_LoadBMP(path.c_str());
        if (loaded == nullptr)
        {
            throwSDLError("Cannot load the background " + path);
        }
        // SDL_PIXELFORMAT_BGRA32: the bytes B, G, R and A in this order, as the camera frames are uploaded. An image
        // with alpha is premultiplied, as the filter decodes an image.
        SDL_Surface *const converted = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_BGRA32);
        SDL_DestroySurface(loaded);
        if (converted == nullptr || !SDL_PremultiplySurfaceAlpha(converted, false))
        {
            SDL_DestroySurface(converted);
            throwSDLError("Cannot convert the background " + path);
        }
        const auto width = static_cast<std::size_t>(converted->w);
        const auto height = static_cast<std::size_t>(converted->h);
        std::vector<std::uint8_t> bgra(width * height * 4);
        for (std::size_t row = 0; row < height; ++row)
        {
            std::memcpy(bgra.data() + row * width * 4,
                        static_cast<const std::uint8_t *>(converted->pixels) +
                            row * static_cast<std::size_t>(converted->pitch),
                        width * 4);
        }
        SDL_DestroySurface(converted);
        graphics_->setBackground(bgra.data(), width, height);
        std::printf("Background: %s, %zu x %zu\n", path.c_str(), width, height);
    }

    void describeSettings()
    {
        const AppletGraphics::Settings &s = graphicsSettings_;
        settings_ = format("%s%s, threshold %.2f, %s, mirror %s, gate %s, tolerance %.2f, window %.3f s",
                           !s.refine        ? "no refinement"
                           : s.guidedFilter ? "guided filter"
                                            : "5 x 5 average",
                           s.refine && s.guidedFilter ? format(" eps %g radius %d", s.eps, s.radius).c_str() : "",
                           static_cast<double>(s.refine ? s.threshold : MPLSCompositor::kForegroundThreshold),
                           s.blur ? format("%sblur %.2f at %.2f", options_.background.empty() ? "" : "background, ",
                                           s.strength, s.focus)
                                        .c_str()
                           : options_.background.empty() ? "remove background"
                                                         : "background",
                           options_.mirror ? "on" : "off", options_.gate ? "on" : "off", options_.tolerance,
                           static_cast<double>(options_.windowMilliseconds) / 1000.0);
    }

    /// Changes a setting of the mask by a key, as kUsage lists them, and applies it from the next composition on.
    void keyPressed(SDL_Keycode key)
    {
        AppletGraphics::Settings &s = graphicsSettings_;
        switch (key)
        {
        case SDLK_G:
            s.guidedFilter = !s.guidedFilter;
            break;
        case SDLK_R:
            s.refine = !s.refine;
            break;
        case SDLK_UP:
            s.eps = std::min(s.eps * 10.0F, MPLSCompositor::kMaxGuidedFilterEps);
            break;
        case SDLK_DOWN:
            s.eps = std::max(s.eps / 10.0F, MPLSCompositor::kMinGuidedFilterEps);
            break;
        case SDLK_RIGHTBRACKET:
            s.radius = std::min(s.radius + 1, MPLSCompositorOps::kMaxGuidedFilterRadius);
            break;
        case SDLK_LEFTBRACKET:
            s.radius = std::max(s.radius - 1, 1);
            break;
        case SDLK_RIGHT:
            s.threshold = std::min(std::round(s.threshold * 20.0F + 1.0F) / 20.0F, 1.0F);
            break;
        case SDLK_LEFT:
            s.threshold = std::max(std::round(s.threshold * 20.0F - 1.0F) / 20.0F, 0.0F);
            break;
        default:
            return;
        }
        graphics_->setSettings(s);
        describeSettings();
        statusLines_.back() = settings_;
        updateOverlay();
        std::printf("Settings: %s\n", settings_.c_str());
        std::fflush(stdout);
    }

    /// Presses the keys named by the whole lines appended to options_.control since it was last read.
    void readControl()
    {
        if (options_.control.empty())
        {
            return;
        }
        std::ifstream file(options_.control, std::ios::binary);
        if (!file)
        {
            return;
        }
        file.seekg(0, std::ios::end);
        const auto size = static_cast<std::uint64_t>(std::max<std::streamoff>(file.tellg(), 0));
        if (!controlOffset_)
        {
            // Skips what the file held when the app started.
            controlOffset_ = size;
            return;
        }
        if (size < *controlOffset_)
        {
            controlOffset_ = size;
            return;
        }
        file.seekg(static_cast<std::streamoff>(*controlOffset_));
        std::string text(static_cast<std::size_t>(size - *controlOffset_), '\0');
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        const std::size_t end = text.rfind('\n');
        if (end == std::string::npos)
        {
            return;
        }
        *controlOffset_ += end + 1;
        std::size_t start = 0;
        while (start <= end)
        {
            const std::size_t newline = text.find('\n', start);
            std::string_view name(text.data() + start, newline - start);
            while (!name.empty() && (name.back() == '\r' || name.back() == ' '))
            {
                name.remove_suffix(1);
            }
            start = newline + 1;
            if (name.empty())
            {
                continue;
            }
            const SDL_Keycode key = name == "G"       ? SDLK_G
                                    : name == "R"     ? SDLK_R
                                    : name == "Up"    ? SDLK_UP
                                    : name == "Down"  ? SDLK_DOWN
                                    : name == "]"     ? SDLK_RIGHTBRACKET
                                    : name == "["     ? SDLK_LEFTBRACKET
                                    : name == "Right" ? SDLK_RIGHT
                                    : name == "Left"  ? SDLK_LEFT
                                                      : SDLK_UNKNOWN;
            if (key == SDLK_UNKNOWN)
            {
                std::printf("Unknown key in %s: %.*s\n", options_.control.c_str(), static_cast<int>(name.size()),
                            name.data());
                std::fflush(stdout);
                continue;
            }
            keyPressed(key);
        }
    }

    /// @returns false to quit.
    auto handle(const SDL_Event &event) -> bool
    {
        switch (event.type)
        {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            needsPresent_ = true;
            return true;
        case SDL_EVENT_KEY_DOWN:
            if (!event.key.repeat)
            {
                keyPressed(event.key.key);
            }
            return true;
        case SDL_EVENT_CAMERA_DEVICE_APPROVED:
            if (event.cdevice.which == cameraId_)
            {
                cameraApproved();
            }
            return true;
        case SDL_EVENT_CAMERA_DEVICE_DENIED:
            if (event.cdevice.which == cameraId_)
            {
                fail("The use of the camera was denied");
            }
            return true;
        case SDL_EVENT_CAMERA_DEVICE_REMOVED:
            if (event.cdevice.which == cameraId_)
            {
                fail("The camera was removed");
            }
            return true;
        default:
            return true;
        }
    }

    /// The camera may run: F is the nominal rate of the spec it runs, exactly.
    void cameraApproved()
    {
        SDL_CameraSpec spec{};
        if (!SDL_GetCameraFormat(camera_, &spec))
        {
            fail(std::string("Cannot get the format of the camera: ") + SDL_GetError());
            return;
        }
        if (spec.framerate_numerator <= 0 || spec.framerate_denominator <= 0 || spec.width <= 0 || spec.height <= 0)
        {
            fail("The camera runs a format without a frame rate or a size: " + describe(spec));
            return;
        }
        spec_ = spec;
        const auto numerator = static_cast<std::uint64_t>(spec.framerate_numerator);
        const auto denominator = static_cast<std::uint64_t>(spec.framerate_denominator);
        const std::uint64_t divisor = std::gcd(numerator, denominator);
        frameRate_ = InferenceGate::FrameRate{.numerator = numerator / divisor, .denominator = denominator / divisor};
        width_ = static_cast<std::size_t>(spec.width);
        height_ = static_cast<std::size_t>(spec.height);
        bgra_.resize(width_ * height_ * 4);
        approved_ = true;
        std::printf("Running: %s\n", describe(spec).c_str());
        setState("Waiting for the first frame of " + cameraName_);
    }

    void fail(const std::string &message)
    {
        failed_ = true;
        std::fprintf(stderr, "%s\n", message.c_str());
        setState(message);
    }

    /// Shows the state of the app on the first line of the diagnostics.
    void setState(const std::string &state)
    {
        state_ = state;
        updateOverlay();
    }

    void updateOverlay()
    {
        std::vector<std::string> lines{state_};
        lines.insert(lines.end(), statusLines_.begin(), statusLines_.end());
        graphics_->setOverlay(overlay_.draw(lines));
        needsPresent_ = true;
    }

    /// How long to wait for an event before the next step.
    [[nodiscard]] auto waitMilliseconds() const -> std::int32_t
    {
        if (!approved_ || failed_)
        {
            return 50;
        }
        if (!clockStarted_)
        {
            return kPollMilliseconds;
        }
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(tickTime(tick_) - std::chrono::steady_clock::now());
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(remaining.count(), 0, kPollMilliseconds));
    }

    /// Runs a clock of rate F, as the canvas of OBS ticks every source (D5 of SP-00022): at each tick it processes the
    /// latest frame of the camera if one arrived since the tick before, and otherwise repeats the frame before, bit for
    /// bit, so that the gate is passed one frame at every tick (section 9.3). The clock starts at the first frame of
    /// the camera. A tick that the processing of the ticks before it overran by a whole interval is skipped, as OBS
    /// skips the ticks of a canvas under load, and ends the stream (section 9.4).
    void step()
    {
        if (!clockStarted_)
        {
            if (!takeLatestFrame())
            {
                return;
            }
            clockStart_ = std::chrono::steady_clock::now();
            clockStarted_ = true;
            tick_ = 0;
            process(true);
        }
        else
        {
            if (std::chrono::steady_clock::now() < tickTime(tick_))
            {
                return;
            }
            process(takeLatestFrame());
        }
        // The tick the clock has reached: the next one if it has not passed it, or else the one it is in, which is late
        // but not skipped. The ticks in between are skipped.
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - clockStart_).count();
        const auto reached = static_cast<std::uint64_t>(std::floor(elapsed * static_cast<double>(frameRate_.numerator) /
                                                                   static_cast<double>(frameRate_.denominator)));
        const std::uint64_t next = std::max(tick_ + 1, reached);
        if (next > tick_ + 1)
        {
            skippedTicks_ += static_cast<int>(next - tick_ - 1);
            endStream_ = true;
        }
        tick_ = next;
    }

    /// The time of a tick of the clock, k / F after its start.
    [[nodiscard]] auto tickTime(std::uint64_t tick) const -> std::chrono::steady_clock::time_point
    {
        return clockStart_ +
               std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(
                   static_cast<double>(tick) * static_cast<double>(frameRate_.denominator) /
                   static_cast<double>(frameRate_.numerator)));
    }

    /// Takes the frames SDL holds, keeps the latest converted to BGRA in bgra_, and counts the others as replaced.
    /// @returns whether a frame arrived.
    auto takeLatestFrame() -> bool
    {
        SDL_Surface *latest = nullptr;
        int taken = 0;
        while (SDL_Surface *const frame = SDL_AcquireCameraFrame(camera_, nullptr))
        {
            if (latest != nullptr)
            {
                SDL_ReleaseCameraFrame(camera_, latest);
            }
            latest = frame;
            ++taken;
        }
        if (latest == nullptr)
        {
            return false;
        }
        replacedFrames_ += taken - 1;
        const auto start = std::chrono::steady_clock::now();
        bool converted = false;
        if (latest->w == static_cast<int>(width_) && latest->h == static_cast<int>(height_))
        {
#if defined(__linux__)
            // The pitch of a frame of Motion JPEG is the size of its data.
            if (latest->format == SDL_PIXELFORMAT_MJPG)
            {
                converted =
                    latest->pitch > 0 && jpegDecoder_.decode(latest->pixels, static_cast<std::size_t>(latest->pitch),
                                                             latest->w, latest->h, bgra_.data());
            }
            else
#endif
            {
                converted = SDL_ConvertPixelsAndColorspace(
                    latest->w, latest->h, latest->format, spec_.colorspace, 0, latest->pixels, latest->pitch,
                    SDL_PIXELFORMAT_BGRA32, SDL_COLORSPACE_SRGB, 0, bgra_.data(), static_cast<int>(width_ * 4));
            }
        }
        SDL_ReleaseCameraFrame(camera_, latest);
        if (!converted)
        {
            ++droppedFrames_;
            return false;
        }
        ++status_.converted;
        status_.conversionMilliseconds +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return true;
    }

    /// Processes the frame of tick_: the camera's frame in bgra_ that arrived since the tick before, or, when none
    /// arrived, a repeat of the frame of the tick before.
    void process(bool arrived)
    {
        if (!arrived && !hasImage_)
        {
            return;
        }
        const auto entered = std::chrono::steady_clock::now();
        const bool repeated = !arrived;
        // The time of the tick from the start of the clock, as the gate counts frames.
        const double seconds = static_cast<double>(tick_) * static_cast<double>(frameRate_.denominator) /
                               static_cast<double>(frameRate_.numerator);

        const auto start = std::chrono::steady_clock::now();
        if (!repeated)
        {
            modelInput_.shrink(bgra_.data(), width_, height_, width_ * 4);
            // The input as the plugin stores it, which the network reads, and which a gate in the plugin would read
            // back in the next video_tick to decide for the frame after it. A repeated frame keeps it, so that its
            // region is that of the frame it repeats.
            modelInput_.store();
            hasImage_ = true;
        }
        if (!gate_ || endStream_)
        {
            // The first frame, or a skipped tick, ends the stream (section 9.4 of SP-00022): a new gate, on whose
            // first frame the network runs, so that no mask crosses into it. F, T, W and the size do not change.
            gate_ = std::make_unique<Gate>(InferenceGate::Parameters{
                .tolerance = options_.tolerance,
                .windowFrames = InferenceGate::windowFrames(options_.windowMilliseconds, frameRate_)});
            endStream_ = false;
            ranBefore_ = false;
            ++stream_;
        }
        Gate &gate = *gate_;
        const bool ranNetwork = gate.inferNext || !options_.gate;
        // A requested repeat of a frame on which the network ran in this stream keeps its mask, which is the network's
        // output for the same input, and is reported as one on which it ran (section 9.5).
        if (ranNetwork && !(repeated && ranBefore_))
        {
            graphics_->infer(modelInput_.roundedInput.data());
        }
        ranBefore_ = ranNetwork;
        const bool inferNext = gate.gate.observe(modelInput_.storedInput.data(), kWidth * 4, ranNetwork);
        gate.inferNext = inferNext || !options_.gate;
        const bool exceeded = gate.gate.exceeded();
        const double peakRatio = gate.gate.peakRatio();
        const std::size_t peakBlock = gate.gate.peakBlock();
        const auto inferred = std::chrono::steady_clock::now();

        if (!repeated)
        {
            graphics_->upload(bgra_.data(), width_, height_);
        }
        graphics_->composite();
        needsPresent_ = true;
        const auto composed = std::chrono::steady_clock::now();
        const double inferenceMilliseconds = std::chrono::duration<double, std::milli>(inferred - start).count();
        const double compositionMilliseconds = std::chrono::duration<double, std::milli>(composed - inferred).count();
        const double frameMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - entered).count();
        gateLog_->write({.seconds = seconds,
                         .camera = cameraName_.c_str(),
                         .stream = stream_,
                         .gateEnabled = options_.gate,
                         .ranNetwork = ranNetwork,
                         .frameMilliseconds = frameMilliseconds,
                         .inferenceMilliseconds = inferenceMilliseconds},
                        gate.gate);

        // The first frame starts the first interval.
        StatusInterval &status = status_;
        if (!status.started)
        {
            status = StatusInterval{.started = true, .start = seconds};
            return;
        }
        ++status.frames;
        status.repeated += repeated ? 1 : 0;
        status.inferred += ranNetwork ? 1 : 0;
        status.exceeded += exceeded ? 1 : 0;
        status.skippedPeakRatio += ranNetwork ? 0.0 : peakRatio;
        if (ranNetwork && exceeded)
        {
            ++status.runFrames;
            status.runPeakRatio += std::isfinite(peakRatio) ? peakRatio : 0.0;
            ++status.runPeakBlocks[peakBlock];
        }
        status.frameMilliseconds += frameMilliseconds;
        status.inferenceMilliseconds += inferenceMilliseconds;
        status.compositionMilliseconds += compositionMilliseconds;
        const double interval = seconds - status.start;
        if (interval < kStatusSeconds)
        {
            return;
        }
        gateLog_->flush();
        showStatus(status, interval);
        status = StatusInterval{.started = true, .start = seconds};
    }

    /// Shows the diagnostics of an interval over the video and prints them, each line cut to fit the debug text.
    void showStatus(const StatusInterval &status, double interval)
    {
        const double frames = status.frames;
        std::vector<std::string> lines;
        lines.reserve(kStatusLines);
        lines.push_back(format("%zu x %zu %s at %.0f fps: %.1f new fps, %d repeated, %d ticks skipped, %d replaced, "
                               "%d dropped",
                               width_, height_, pixelFormatName(spec_.format).c_str(), frameRateOf(spec_),
                               (frames - status.repeated) / interval, status.repeated, skippedTicks_, replacedFrames_,
                               droppedFrames_));
        lines.push_back(format("Per frame %.2f ms (shrink, inference and gate %.2f ms, composition %.2f ms); "
                               "conversion %.2f ms",
                               status.frameMilliseconds / frames, status.inferenceMilliseconds / frames,
                               status.compositionMilliseconds / frames,
                               status.converted > 0 ? status.conversionMilliseconds / status.converted : 0.0));
        lines.push_back(format("Inferred %d of %d frames (%3.0f%%), exceeded %d", status.inferred, status.frames,
                               100.0 * status.inferred / frames, status.exceeded));
        const int skipped = status.frames - status.inferred;
        lines.push_back(skipped > 0
                            ? format("Peak ratio of skipped frames %.2f on average", status.skippedPeakRatio / skipped)
                            : std::string("No frame skipped"));
        if (status.runFrames == 0)
        {
            lines.emplace_back("No inferred frame went on");
        }
        else
        {
            const auto block =
                static_cast<std::size_t>(std::ranges::max_element(status.runPeakBlocks) - status.runPeakBlocks.begin());
            lines.push_back(format("%d inferred frames went on at a peak ratio of %.2f on average, most often in block "
                                   "%zu (row %zu, column %zu)",
                                   status.runFrames, status.runPeakRatio / status.runFrames, block,
                                   block / InferenceGate::kColumns, block % InferenceGate::kColumns));
        }
        lines.push_back(settings_);
        statusLines_ = lines;
        if (!failed_)
        {
            state_ = "Running: " + cameraName_;
        }
        updateOverlay();
        for (const std::string &line : lines)
        {
            std::printf("%s%s", line.c_str(), &line == &lines.back() ? "\n" : " | ");
        }
        std::fflush(stdout);
    }

    void present()
    {
        const int scale = std::max(1, static_cast<int>(std::lround(SDL_GetWindowPixelDensity(graphics_->window()))));
        graphics_->present(options_.mirror, scale);
        needsPresent_ = false;
    }

    const Options &options_;
    AppletGraphics::Settings graphicsSettings_;
    /// How much of options_.control has been read; empty until it is first read.
    std::optional<std::uint64_t> controlOffset_;
    std::string cameraName_;
    std::string settings_;
    Overlay overlay_;
    std::unique_ptr<AppletGraphics> graphics_;
    /// The model input of the frame last taken, which a repeat keeps.
    ModelInput modelInput_;
    std::unique_ptr<GateLog> gateLog_;
    SDL_Camera *camera_ = nullptr;
    SDL_CameraID cameraId_ = 0;
    /// The first line of the diagnostics, and the others.
    std::string state_;
    std::vector<std::string> statusLines_ = std::vector<std::string>(kStatusLines);
    bool needsPresent_ = true;

    /// Whether the system let the camera run, and the spec it runs.
    bool approved_ = false;
    SDL_CameraSpec spec_{};
    std::size_t width_ = 0;
    std::size_t height_ = 0;
    /// The frame of the camera last taken, converted, which a repeat keeps.
    std::vector<std::uint8_t> bgra_;
#if defined(__linux__)
    JpegDecoder jpegDecoder_;
#endif
    /// F, the nominal frame rate of the camera as an exact rational, at which the gate counts frames.
    InferenceGate::FrameRate frameRate_;
    /// Whether the stream ends before the next frame, because a tick was skipped.
    bool endStream_ = true;
    /// The clock of the ticks, started at the first frame of the camera, and the tick to process next.
    bool clockStarted_ = false;
    std::chrono::steady_clock::time_point clockStart_;
    std::uint64_t tick_ = 0;
    /// Whether a frame of the camera has been processed, which a tick without a new frame repeats.
    bool hasImage_ = false;
    /// Whether the network ran on the frame before in this stream.
    bool ranBefore_ = false;
    std::uint64_t stream_ = 0;
    std::unique_ptr<Gate> gate_;
    /// Since the launch: the ticks skipped, the frames of the camera replaced by a newer one before a tick, and those
    /// that could not be converted.
    int skippedTicks_ = 0;
    int replacedFrames_ = 0;
    int droppedFrames_ = 0;
    StatusInterval status_;
    bool failed_ = false;
};

/// Runs the app.
/// @returns the exit status.
auto runApplet(const Options &options) -> int
{
    const std::vector<Camera> cameras = enumerateCameras();
    if (options.list)
    {
        listCameras(cameras);
        return 0;
    }
    std::size_t index = options.camera;
    if (!options.cameraName.empty())
    {
        const auto found = std::ranges::find_if(
            cameras, [&](const Camera &c) { return c.name.find(options.cameraName) != std::string::npos; });
        if (found == cameras.end())
        {
            std::fprintf(stderr, "No camera named %s; --list shows the cameras.\n", options.cameraName.c_str());
            return 2;
        }
        index = static_cast<std::size_t>(found - cameras.begin());
    }
    if (index >= cameras.size())
    {
        std::fprintf(stderr, "No camera %zu; --list shows the cameras.\n", index);
        return 2;
    }
    const Camera &camera = cameras[index];
    const int chosen = options.format ? static_cast<int>(*options.format) : defaultSpec(camera.specs);
    if (chosen < 0 || static_cast<std::size_t>(chosen) >= camera.specs.size())
    {
        std::fprintf(stderr, "No format %d of camera %zu; --list shows the formats.\n", chosen, index);
        return 2;
    }
    Applet applet(options, camera, camera.specs[static_cast<std::size_t>(chosen)]);
    applet.run();
    return 0;
}

} // namespace

auto main(int argc, char *argv[]) -> int
{
    Options options;
    try
    {
        options = parseOptions(argc, argv);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n\n", error.what());
        std::fprintf(stderr, kUsage, InferenceGate::Parameters{}.tolerance, kDefaultWindowSeconds);
        return 2;
    }
    if (options.help)
    {
        std::printf(kUsage, InferenceGate::Parameters{}.tolerance, kDefaultWindowSeconds);
        return 0;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_CAMERA))
    {
        std::fprintf(stderr, "Cannot initialize SDL: %s\n", SDL_GetError());
        return 1;
    }
    int status = 1;
    try
    {
        status = runApplet(options);
    }
    catch (...)
    {
        std::fprintf(stderr, "Failed: %s\n", describeCurrentException().c_str());
    }
    SDL_Quit();
    return status;
}
