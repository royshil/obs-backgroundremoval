// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// An AppKit app that evaluates MediaPipe Selfie Segmenter (landscape) on MPLSOpsOpenGL on the frames of a camera and
// draws them with MaskCompositor on MaskCompositorOpsOpenGL, the background removed or blurred as the plugin draws it.
// Each frame is shrunk to the model input as the plugin draws its target into it: one bilinear sample per model pixel,
// at its centre, over the whole frame, rounded to 8 bits as the plugin's input render target stores it. The
// experimental InferenceGate decides from each frame whether the next one runs the network, in the closed loop the
// plugin would run it in; a frame that does not is composited with the probability of the last frame that did.
//
// The network and the compositor run on one OpenGL context of their own, on the capture queue. Each frame is uploaded
// to an sRGB texture, and the compositor draws into a texture on an IOSurface, which the view shows as the contents of
// a layer.

#include "InferenceGate.hpp"
#include "OpenGLContext.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <IOSurface/IOSurface.h>
#import <OpenGL/CGLIOSurface.h>
#import <QuartzCore/QuartzCore.h>

#include <BackgroundRemoval/MaskCompositor/MaskCompositor.hpp>
#include <BackgroundRemoval/MaskCompositor/MaskCompositorOpsOpenGL.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOps.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsOpenGL.hpp>

using BackgroundRemoval::InferenceGate;
using BackgroundRemoval::MaskCompositor;
using BackgroundRemoval::MaskCompositorOps;
using BackgroundRemoval::MaskCompositorOpsOpenGL;
using BackgroundRemoval::MPLSLayerError;
using BackgroundRemoval::MPLSNetwork;
using BackgroundRemoval::MPLSOps;
using BackgroundRemoval::MPLSOpsOpenGL;
using BackgroundRemoval::OpenGLContext;

namespace
{

constexpr std::size_t kWidth = MPLSOps::kModelWidth;
constexpr std::size_t kHeight = MPLSOps::kModelHeight;

static_assert(InferenceGate::kWidth == kWidth && InferenceGate::kHeight == kHeight);

/// The interval, by the clock of the camera, over which the labels sum up the frames, and at which they are set.
/// Setting them on every frame took about a fifth of a core on the main thread at 60 fps. They show totals and means,
/// not the values of one frame, which would follow a pattern of the gate in step with the interval, such as running
/// the network on every other frame.
constexpr double kStatusSeconds = 0.5;

/// The colour the removed background shows, in linear space.
constexpr std::array<float, 4> kBackgroundColor{0.2F, 0.2F, 0.2F, 1.0F};

/// The IOSurfaces the compositor draws into in turn, so that it does not draw into the one the view shows.
constexpr std::size_t kSurfaceCount = 3;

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

/// The taps of a bilinear sample at the centre of each of outputSize pixels over inputSize pixels, as a sampler with
/// linear filtering and clamped addressing takes them.
struct Taps
{
    std::vector<std::size_t> first;
    std::vector<std::size_t> second;
    std::vector<float> weight;

    Taps(std::size_t inputSize, std::size_t outputSize)
    {
        const auto last = static_cast<std::ptrdiff_t>(inputSize) - 1;
        for (std::size_t i = 0; i < outputSize; ++i)
        {
            const double position =
                (static_cast<double>(i) + 0.5) * static_cast<double>(inputSize) / static_cast<double>(outputSize) - 0.5;
            const double base = std::floor(position);
            const auto index = static_cast<std::ptrdiff_t>(base);
            first.push_back(static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(index, 0, last)));
            second.push_back(static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(index + 1, 0, last)));
            weight.push_back(static_cast<float>(position - base));
        }
    }
};

/// The network, its OpenGL backend and the buffers of a frame. Used only on the capture queue, with the OpenGL context
/// current.
struct Inference
{
    MPLSOpsOpenGL ops;
    MPLSNetwork network{ops};
    std::vector<float> input = std::vector<float>(kWidth * kHeight * 4);
    std::vector<std::uint8_t> probability = std::vector<std::uint8_t>(kWidth * kHeight);
    /// The input rounded to 8 bits, in RGBA as the network reads it, and in BGRA as the plugin stores it in its model
    /// input texture, from which a gate in the plugin would read it back.
    std::vector<std::uint8_t> roundedInput = std::vector<std::uint8_t>(kWidth * kHeight * 4);
    std::vector<std::uint8_t> storedInput = std::vector<std::uint8_t>(kWidth * kHeight * 4);
    std::size_t frameWidth = 0;
    std::size_t frameHeight = 0;
    std::unique_ptr<Taps> columns;
    std::unique_ptr<Taps> rows;

    /// Shrinks a frame of BGRA pixels of 8 bits to the input of the network, as RGBA floats in [0, 1].
    void shrink(const std::uint8_t *bgra, std::size_t width, std::size_t height, std::size_t rowBytes)
    {
        if (width != frameWidth || height != frameHeight)
        {
            columns = std::make_unique<Taps>(width, kWidth);
            rows = std::make_unique<Taps>(height, kHeight);
            frameWidth = width;
            frameHeight = height;
        }
        for (std::size_t y = 0; y < kHeight; ++y)
        {
            const std::uint8_t *const top = bgra + rows->first[y] * rowBytes;
            const std::uint8_t *const bottom = bgra + rows->second[y] * rowBytes;
            const float wy = rows->weight[y];
            for (std::size_t x = 0; x < kWidth; ++x)
            {
                const std::size_t left = columns->first[x] * 4;
                const std::size_t right = columns->second[x] * 4;
                const float wx = columns->weight[x];
                float *const output = input.data() + (y * kWidth + x) * 4;
                // BGRA to RGBA.
                constexpr std::array<std::size_t, 4> kChannel{2, 1, 0, 3};
                for (std::size_t c = 0; c < 4; ++c)
                {
                    const std::size_t channel = kChannel[c];
                    const float upper = top[left + channel] + (top[right + channel] - top[left + channel]) * wx;
                    const float lower =
                        bottom[left + channel] + (bottom[right + channel] - bottom[left + channel]) * wx;
                    output[c] = (upper + (lower - upper) * wy) / 255.0F;
                }
            }
        }
    }

    /// Rounds the input to 8 bits, as a render target of BGRA8 stores it, into roundedInput and storedInput.
    void storeInput() noexcept
    {
        for (std::size_t pixel = 0; pixel < kWidth * kHeight; ++pixel)
        {
            const float *const rgba = input.data() + pixel * 4;
            std::uint8_t *const rounded = roundedInput.data() + pixel * 4;
            for (std::size_t c = 0; c < 4; ++c)
            {
                rounded[c] = static_cast<std::uint8_t>(std::lround(std::clamp(rgba[c], 0.0F, 1.0F) * 255.0F));
            }
            std::uint8_t *const bgra = storedInput.data() + pixel * 4;
            bgra[0] = rounded[2];
            bgra[1] = rounded[1];
            bgra[2] = rounded[0];
            bgra[3] = rounded[3];
        }
    }

    /// Runs the network on the input rounded by storeInput().
    void infer()
    {
        ops.setInput(roundedInput.data(), kWidth * 4);
        network.infer();
        ops.finish();
        ops.readProbability(probability.data(), kWidth);
    }
};

/// The inference gate in the closed loop the plugin would run it in: the decision made from frame N applies to
/// frame N + 1, and the first frame always runs the network. Used only on the capture queue.
struct Gate
{
    InferenceGate gate;
    bool inferNext = true;
};

/// The frames of one interval of the labels, summed up on the capture queue.
struct StatusInterval
{
    /// The timestamp of the camera that starts the interval.
    CMTime start = kCMTimeInvalid;
    int frames = 0;
    int inferred = 0;
    /// The differences the gate measured on the frames that did not run the network.
    double skippedDifference = 0.0;
    double frameMilliseconds = 0.0;
    double inferenceMilliseconds = 0.0;
    double compositionMilliseconds = 0.0;
};

/// Releases a Core Foundation object.
struct CFReleaser
{
    void operator()(CFTypeRef object) const noexcept
    {
        CFRelease(object);
    }
};

template <typename T> using CFPointer = std::unique_ptr<std::remove_pointer_t<T>, CFReleaser>;

/// The compositor on OpenGL, the texture of the camera frame, and the IOSurfaces it draws into. Used only on the
/// capture queue, with the OpenGL context current.
struct Renderer
{
    /// An IOSurface of BGRA in sRGB and a texture on it that the compositor draws into.
    struct Surface
    {
        CFPointer<IOSurfaceRef> surface;
        GLuint texture = 0;
    };

    MaskCompositorOpsOpenGL ops;
    MaskCompositor compositor{ops};
    /// The probability of the network, the R8 texture of MPLSOpsOpenGL, as the plugin keeps it.
    MaskCompositorOpsOpenGL::GLImage probability;
    /// The camera frame, in an sRGB texture of its size.
    std::unique_ptr<MaskCompositorOps::Image> frame;
    std::array<Surface, kSurfaceCount> surfaces;
    std::size_t nextSurface = 0;

    explicit Renderer(GLuint probabilityTexture)
        : probability(MaskCompositorOpsOpenGL::wrap(probabilityTexture, kWidth, kHeight))
    {
    }

    Renderer(const Renderer &) = delete;
    auto operator=(const Renderer &) -> Renderer & = delete;
    Renderer(Renderer &&) = delete;
    auto operator=(Renderer &&) -> Renderer & = delete;

    ~Renderer() noexcept
    {
        for (const Surface &surface : surfaces)
        {
            glDeleteTextures(1, &surface.texture);
        }
    }

    /// Creates the frame texture and the IOSurfaces for frames of width x height, when the size changes.
    void resize(std::size_t width, std::size_t height)
    {
        if (frame && frame->width == width && frame->height == height)
        {
            return;
        }
        frame = ops.createImage(
            static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), MaskCompositorOps::Format::kColor);
        const CFPointer<CGColorSpaceRef> colorSpace(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
        const CFPointer<CFPropertyListRef> colorSpaceProperties(CGColorSpaceCopyPropertyList(colorSpace.get()));
        NSDictionary *const properties = @{
            (id)kIOSurfaceWidth : @(width),
            (id)kIOSurfaceHeight : @(height),
            (id)kIOSurfaceBytesPerElement : @4,
            (id)kIOSurfacePixelFormat : @(kCVPixelFormatType_32BGRA),
        };
        for (Surface &surface : surfaces)
        {
            surface.surface.reset(IOSurfaceCreate((__bridge CFDictionaryRef)properties));
            if (!surface.surface)
            {
                throw std::runtime_error("Failed to create an IOSurface of the output");
            }
            IOSurfaceSetValue(surface.surface.get(), kIOSurfaceColorSpace, colorSpaceProperties.get());
            if (!surface.texture)
            {
                glGenTextures(1, &surface.texture);
            }
            glBindTexture(GL_TEXTURE_RECTANGLE, surface.texture);
            const CGLError error = CGLTexImageIOSurface2D(CGLGetCurrentContext(), GL_TEXTURE_RECTANGLE, GL_SRGB8_ALPHA8,
                static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV,
                surface.surface.get(), 0);
            glBindTexture(GL_TEXTURE_RECTANGLE, 0);
            if (error != kCGLNoError)
            {
                throw std::runtime_error("Failed to draw into an IOSurface with OpenGL");
            }
        }
    }

    /// Uploads a locked camera frame of BGRA to the frame texture.
    void upload(CVPixelBufferRef pixels) noexcept
    {
        glBindTexture(GL_TEXTURE_2D, static_cast<const MaskCompositorOpsOpenGL::GLImage &>(*frame).texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(CVPixelBufferGetBytesPerRow(pixels) / 4));
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(frame->width), static_cast<GLsizei>(frame->height),
            GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, CVPixelBufferGetBaseAddress(pixels));
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    /// Composites the frame into the next IOSurface and waits until the GPU has drawn it.
    /// @returns the IOSurface.
    auto draw() -> IOSurfaceRef
    {
        const Surface &surface = surfaces[nextSurface];
        nextSurface = (nextSurface + 1) % surfaces.size();
        const MaskCompositorOpsOpenGL::GLImage output =
            MaskCompositorOpsOpenGL::wrap(surface.texture, frame->width, frame->height, GL_TEXTURE_RECTANGLE);
        ops.begin(output, kBackgroundColor);
        compositor.prepare(*frame, probability);
        compositor.draw(*frame);
        glFinish();
        BackgroundRemoval::throwIfOpenGLError("OpenGL failed to draw a frame");
        return surface.surface.get();
    }
};

/// The highest frame rate the camera is run at.
constexpr double kMaxFrameRate = 60.0;

/// Runs the camera at its highest frame rate up to kMaxFrameRate, at the largest frame of that rate. A camera starts in
/// a format of its own choice, such as 24 fps, so the format is chosen here; the frame duration is taken from the
/// range itself, as a camera of discrete rates offers such as 60.00024 fps.
void useFastestFormat(AVCaptureDevice *camera)
{
    AVCaptureDeviceFormat *bestFormat = nil;
    AVFrameRateRange *bestRange = nil;
    double bestRate = 0.0;
    std::int64_t bestArea = 0;
    for (AVCaptureDeviceFormat *format in camera.formats)
    {
        const CMVideoDimensions dimensions = CMVideoFormatDescriptionGetDimensions(format.formatDescription);
        const std::int64_t area = std::int64_t{dimensions.width} * dimensions.height;
        for (AVFrameRateRange *range in format.videoSupportedFrameRateRanges)
        {
            // Within one frame per second of the limit, for rates such as 60.00024.
            if (range.maxFrameRate > kMaxFrameRate + 1.0)
            {
                continue;
            }
            const double rate = range.maxFrameRate;
            if (rate > bestRate + 0.5 || (std::abs(rate - bestRate) <= 0.5 && area > bestArea))
            {
                bestFormat = format;
                bestRange = range;
                bestRate = rate;
                bestArea = area;
            }
        }
    }
    if (!bestFormat || ![camera lockForConfiguration:nil])
    {
        return;
    }
    camera.activeFormat = bestFormat;
    camera.activeVideoMinFrameDuration = bestRange.minFrameDuration;
    camera.activeVideoMaxFrameDuration = bestRange.minFrameDuration;
    [camera unlockForConfiguration];
}

} // namespace

/// Shows what the compositor draws, fitted to the view with the aspect of the frame.
@interface MPLSVideoView : NSView
@property(nonatomic, readonly) CALayer *videoLayer;
@property(nonatomic) CGSize videoSize;
@property(nonatomic) BOOL mirrored;
@end

@implementation MPLSVideoView

- (instancetype)initWithFrame:(NSRect)frameRect
{
    self = [super initWithFrame:frameRect];
    if (self)
    {
        // A layer-hosting view: the layer is set before wantsLayer, and its sublayers are managed here.
        self.layer = [CALayer layer];
        self.wantsLayer = YES;
        self.layer.backgroundColor = NSColor.blackColor.CGColor;
        // Shows the IOSurfaces of the compositor, without animating from one to the next.
        _videoLayer = [CALayer layer];
        _videoLayer.contentsGravity = kCAGravityResize;
        _videoLayer.actions = @{@"contents" : NSNull.null};
        [self.layer addSublayer:_videoLayer];
        _videoSize = CGSizeMake(16, 9);
        _mirrored = YES;
    }
    return self;
}

- (void)setVideoSize:(CGSize)videoSize
{
    _videoSize = videoSize;
    self.needsLayout = YES;
}

- (void)setMirrored:(BOOL)mirrored
{
    _mirrored = mirrored;
    self.needsLayout = YES;
}

- (void)layout
{
    [super layout];
    const CGSize bounds = self.bounds.size;
    const CGFloat scale = std::min(bounds.width / _videoSize.width, bounds.height / _videoSize.height);
    const CGSize size = CGSizeMake(_videoSize.width * scale, _videoSize.height * scale);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _videoLayer.affineTransform = CGAffineTransformIdentity;
    _videoLayer.frame =
        CGRectMake((bounds.width - size.width) / 2, (bounds.height - size.height) / 2, size.width, size.height);
    _videoLayer.affineTransform = _mirrored ? CGAffineTransformMakeScale(-1, 1) : CGAffineTransformIdentity;
    [CATransaction commit];
}

@end

@interface MPLSAppletController : NSObject <NSApplicationDelegate, AVCaptureVideoDataOutputSampleBufferDelegate>
@end

@implementation MPLSAppletController
{
    NSWindow *_window;
    MPLSVideoView *_videoView;
    NSPopUpButton *_cameraButton;
    NSPopUpButton *_modeButton;
    NSSlider *_strengthSlider;
    NSTextField *_strengthLabel;
    NSSlider *_focusSlider;
    NSTextField *_focusLabel;
    NSButton *_mirrorButton;
    NSButton *_gateButton;
    NSTextField *_thresholdLabel;
    NSSlider *_thresholdSlider;
    NSMenuItem *_gateMenuItem;
    NSTextField *_statusLabel;
    NSTextField *_gateLabel;

    NSArray<AVCaptureDevice *> *_cameras;
    AVCaptureSession *_session;
    AVCaptureDeviceInput *_cameraInput;
    dispatch_queue_t _sessionQueue;
    dispatch_queue_t _captureQueue;

    // The settings of the compositor, set on the main queue and read on the capture queue.
    std::atomic<bool> _blurEnabled;
    std::atomic<float> _blurStrength;
    std::atomic<float> _blurFocusPoint;
    // The settings of the inference gate, set on the main queue and read on the capture queue.
    std::atomic<bool> _gateEnabled;
    std::atomic<double> _gateThreshold;

    // Used only on the capture queue, but for their creation. The context is declared first so that it is destroyed
    // last.
    std::unique_ptr<OpenGLContext> _gl;
    std::unique_ptr<Inference> _inference;
    std::unique_ptr<Renderer> _renderer;
    std::unique_ptr<Gate> _gate;
    bool _failed;

    // Used only on the main queue.
    double _cameraFrameRate;

    // Counted on the capture queue and read on the main queue.
    std::atomic<int> _droppedFrames;

    // Used only on the capture queue.
    StatusInterval _status;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    _blurStrength = 4.0F;
    _gateEnabled = true;
    _gateThreshold = InferenceGate::kDefaultThreshold;
    [self buildMenu];
    [self buildWindow];
    _sessionQueue = dispatch_queue_create("MPLSMacApplet.session", DISPATCH_QUEUE_SERIAL);
    _captureQueue = dispatch_queue_create("MPLSMacApplet.capture", DISPATCH_QUEUE_SERIAL);

    try
    {
        _gl = std::make_unique<OpenGLContext>();
        _inference = std::make_unique<Inference>();
        _renderer = std::make_unique<Renderer>(_inference->ops.probabilityTexture());
        _gate = std::make_unique<Gate>();
        // From here on the context is current only on the capture queue.
        CGLSetCurrentContext(nullptr);
    }
    catch (...)
    {
        CGLSetCurrentContext(nullptr);
        [self showError:[NSString stringWithFormat:@"Cannot create the OpenGL backends: %s",
                            describeCurrentException().c_str()]];
        return;
    }

    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo])
    {
    case AVAuthorizationStatusAuthorized:
        [self startCapture];
        break;
    case AVAuthorizationStatusNotDetermined: {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL granted) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (granted)
                {
                    [self startCapture];
                }
                else
                {
                    [self showError:@"The camera is not allowed."];
                }
            });
        }];
        break;
    }
    default:
        [self showError:@"The camera is not allowed. Allow it in System Settings > Privacy & Security > Camera."];
        break;
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender
{
    return YES;
}

- (void)applicationWillTerminate:(NSNotification *)notification
{
    AVCaptureSession *const session = _session;
    if (session && _sessionQueue)
    {
        dispatch_sync(_sessionQueue, ^{
            [session stopRunning];
        });
    }
    if (_captureQueue)
    {
        // Let the frame being drawn finish before the network and the compositor are destroyed.
        dispatch_sync(_captureQueue, ^{});
    }
}

- (void)buildMenu
{
    NSMenu *const mainMenu = [[NSMenu alloc] init];
    NSMenuItem *const appItem = [[NSMenuItem alloc] init];
    NSMenu *const appMenu = [[NSMenu alloc] init];
    [appMenu addItemWithTitle:@"Quit MPLSMacApplet" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;
    [mainMenu addItem:appItem];

    NSMenuItem *const compositionItem = [[NSMenuItem alloc] init];
    NSMenu *const compositionMenu = [[NSMenu alloc] initWithTitle:@"Composition"];
    NSArray<NSString *> *const modes = @[ @"Remove Background", @"Blur Background" ];
    for (NSUInteger index = 0; index < modes.count; ++index)
    {
        NSString *const key = [NSString stringWithFormat:@"%lu", index + 1];
        NSMenuItem *const item =
            [compositionMenu addItemWithTitle:modes[index] action:@selector(modeChosen:) keyEquivalent:key];
        item.target = self;
        item.tag = static_cast<NSInteger>(index);
    }
    compositionItem.submenu = compositionMenu;
    [mainMenu addItem:compositionItem];

    NSMenuItem *const gateItem = [[NSMenuItem alloc] init];
    NSMenu *const gateMenu = [[NSMenu alloc] initWithTitle:@"Gate"];
    _gateMenuItem = [gateMenu addItemWithTitle:@"Inference Gate" action:@selector(gateToggled:) keyEquivalent:@"g"];
    _gateMenuItem.target = self;
    gateItem.submenu = gateMenu;
    [mainMenu addItem:gateItem];
    NSApp.mainMenu = mainMenu;
}

- (void)gateToggled:(NSMenuItem *)sender
{
    _gateButton.state = _gateButton.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
    [self settingsChanged:sender];
}

- (void)modeChosen:(NSMenuItem *)sender
{
    [_modeButton selectItemAtIndex:sender.tag];
    [self settingsChanged:sender];
}

- (NSSlider *)sliderFrom:(double)minimum to:(double)maximum value:(double)value
{
    NSSlider *const slider = [NSSlider sliderWithValue:value minValue:minimum maxValue:maximum target:self
                                                action:@selector(settingsChanged:)];
    slider.continuous = YES;
    [slider.widthAnchor constraintEqualToConstant:140].active = YES;
    return slider;
}

- (void)buildWindow
{
    _cameraButton = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _cameraButton.target = self;
    _cameraButton.action = @selector(cameraChanged:);
    _modeButton = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_modeButton addItemsWithTitles:@[ @"Remove background", @"Blur background" ]];
    _modeButton.target = self;
    _modeButton.action = @selector(settingsChanged:);
    _strengthSlider = [self sliderFrom:0.0 to:MaskCompositor::kMaxBlurStrength value:4.0];
    _strengthLabel = [NSTextField labelWithString:@""];
    _focusSlider = [self sliderFrom:0.0 to:1.0 value:0.0];
    _focusLabel = [NSTextField labelWithString:@""];
    for (NSTextField *label in @[ _strengthLabel, _focusLabel ])
    {
        label.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular];
    }
    _mirrorButton = [NSButton checkboxWithTitle:@"Mirror" target:self action:@selector(mirrorChanged:)];
    _mirrorButton.state = NSControlStateValueOn;
    _gateButton = [NSButton checkboxWithTitle:@"Inference gate" target:self action:@selector(settingsChanged:)];
    _gateButton.state = NSControlStateValueOn;
    _thresholdLabel = [NSTextField labelWithString:@""];
    _thresholdLabel.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular];
    _thresholdSlider = [self sliderFrom:0.0 to:10.0 value:InferenceGate::kDefaultThreshold];
    _gateLabel = [NSTextField labelWithString:@""];
    _gateLabel.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular];
    _statusLabel = [NSTextField labelWithString:@"Starting the camera"];
    _statusLabel.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular];
    _statusLabel.lineBreakMode = NSLineBreakByTruncatingTail;

    NSStackView *const controls = [NSStackView stackViewWithViews:@[
        _cameraButton, _modeButton, _strengthLabel, _strengthSlider, _focusLabel, _focusSlider, _mirrorButton
    ]];
    NSStackView *const gateControls =
        [NSStackView stackViewWithViews:@[ _gateButton, _thresholdLabel, _thresholdSlider, _gateLabel ]];
    NSStackView *const top = [NSStackView stackViewWithViews:@[ controls, gateControls, _statusLabel ]];
    top.orientation = NSUserInterfaceLayoutOrientationVertical;
    top.alignment = NSLayoutAttributeLeading;
    top.edgeInsets = NSEdgeInsetsMake(8, 12, 8, 12);
    _videoView = [[MPLSVideoView alloc] initWithFrame:NSZeroRect];

    // The controls along the top and the video in the rest of the window.
    NSView *const content = [[NSView alloc] initWithFrame:NSZeroRect];
    top.translatesAutoresizingMaskIntoConstraints = NO;
    _videoView.translatesAutoresizingMaskIntoConstraints = NO;
    [content addSubview:top];
    [content addSubview:_videoView];
    [NSLayoutConstraint activateConstraints:@[
        [top.topAnchor constraintEqualToAnchor:content.topAnchor],
        [top.leadingAnchor constraintEqualToAnchor:content.leadingAnchor],
        [top.trailingAnchor constraintLessThanOrEqualToAnchor:content.trailingAnchor],
        [_videoView.topAnchor constraintEqualToAnchor:top.bottomAnchor],
        [_videoView.leadingAnchor constraintEqualToAnchor:content.leadingAnchor],
        [_videoView.trailingAnchor constraintEqualToAnchor:content.trailingAnchor],
        [_videoView.bottomAnchor constraintEqualToAnchor:content.bottomAnchor],
    ]];

    const NSWindowStyleMask styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1040, 680) styleMask:styleMask
                                            backing:NSBackingStoreBuffered defer:NO];
    _window.title = @"MPLSMacApplet";
    _window.contentView = content;
    _window.contentMinSize = NSMakeSize(880, 400);
    [self settingsChanged:nil];
    [_window center];
    [_window makeKeyAndOrderFront:nil];
    [NSApp activate];
}

- (void)showError:(NSString *)message
{
    _statusLabel.stringValue = message;
    _statusLabel.textColor = NSColor.systemRedColor;
}

- (void)startCapture
{
    NSArray<AVCaptureDeviceType> *const types = @[
        AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeExternal, AVCaptureDeviceTypeContinuityCamera
    ];
    AVCaptureDeviceDiscoverySession *const discovery =
        [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types mediaType:AVMediaTypeVideo
                                                                position:AVCaptureDevicePositionUnspecified];
    _cameras = discovery.devices;
    if (_cameras.count == 0)
    {
        [self showError:@"No camera is found."];
        return;
    }
    [_cameraButton removeAllItems];
    for (AVCaptureDevice *camera in _cameras)
    {
        [_cameraButton addItemWithTitle:camera.localizedName];
    }
    AVCaptureDevice *const preferred = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    const NSUInteger index = preferred ? [_cameras indexOfObject:preferred] : NSNotFound;
    [_cameraButton selectItemAtIndex:index == NSNotFound ? 0 : static_cast<NSInteger>(index)];

    _session = [[AVCaptureSession alloc] init];
    AVCaptureVideoDataOutput *const output = [[AVCaptureVideoDataOutput alloc] init];
    output.videoSettings = @{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
    output.alwaysDiscardsLateVideoFrames = YES;
    [output setSampleBufferDelegate:self queue:_captureQueue];
    if (![_session canAddOutput:output])
    {
        [self showError:@"Cannot receive the frames of the camera."];
        return;
    }
    [_session addOutput:output];
    [self useCamera:_cameras[static_cast<NSUInteger>(_cameraButton.indexOfSelectedItem)]];

    AVCaptureSession *const session = _session;
    dispatch_async(_sessionQueue, ^{
        [session startRunning];
        [self useFastestFormatOfSession];
    });
}

- (void)useCamera:(AVCaptureDevice *)camera
{
    NSError *error = nil;
    AVCaptureDeviceInput *const input = [AVCaptureDeviceInput deviceInputWithDevice:camera error:&error];
    if (!input)
    {
        [self showError:[NSString
                            stringWithFormat:@"Cannot open %@: %@", camera.localizedName, error.localizedDescription]];
        return;
    }
    AVCaptureSession *const session = _session;
    AVCaptureDeviceInput *const previous = _cameraInput;
    _cameraInput = input;
    dispatch_async(_sessionQueue, ^{
        [session beginConfiguration];
        if (previous)
        {
            [session removeInput:previous];
        }
        if ([session canAddInput:input])
        {
            [session addInput:input];
        }
        [session commitConfiguration];
        if (session.running)
        {
            [self useFastestFormatOfSession];
        }
    });
}

/// Chooses the format of the camera of the running session, on the session queue. When the session starts it
/// reconfigures the camera to match the pixel buffers of the output, to a format of at most 30 fps that it runs at 24,
/// so the format is chosen after the start, and after a camera is added to the running session.
- (void)useFastestFormatOfSession
{
    AVCaptureDeviceInput *const input = (AVCaptureDeviceInput *)_session.inputs.firstObject;
    if (!input)
    {
        return;
    }
    AVCaptureDevice *const camera = input.device;
    useFastestFormat(camera);
    const double cameraRate = 1.0 / CMTimeGetSeconds(camera.activeVideoMinFrameDuration);
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_cameraFrameRate = cameraRate;
    });
}

- (void)cameraChanged:(id)sender
{
    const NSInteger index = _cameraButton.indexOfSelectedItem;
    if (_session && index >= 0 && static_cast<NSUInteger>(index) < _cameras.count)
    {
        [self useCamera:_cameras[static_cast<NSUInteger>(index)]];
    }
}

- (void)settingsChanged:(id)sender
{
    const bool blur = _modeButton.indexOfSelectedItem == 1;
    _blurEnabled = blur;
    _blurStrength = _strengthSlider.floatValue;
    _blurFocusPoint = _focusSlider.floatValue;
    _strengthSlider.enabled = blur;
    _focusSlider.enabled = blur;
    _strengthLabel.stringValue = [NSString stringWithFormat:@"Strength %5.2f", _strengthSlider.doubleValue];
    _focusLabel.stringValue = [NSString stringWithFormat:@"Focus %4.2f", _focusSlider.doubleValue];

    const bool gate = _gateButton.state == NSControlStateValueOn;
    _gateEnabled = gate;
    _gateThreshold = _thresholdSlider.doubleValue;
    _gateMenuItem.state = gate ? NSControlStateValueOn : NSControlStateValueOff;
    _thresholdSlider.enabled = gate;
    _thresholdLabel.stringValue = [NSString stringWithFormat:@"Threshold %4.1f / 255", _thresholdSlider.doubleValue];
}

- (void)mirrorChanged:(id)sender
{
    _videoView.mirrored = _mirrorButton.state == NSControlStateValueOn;
}

// On the capture queue: a frame the output dropped, because the previous one was still being processed.
- (void)captureOutput:(AVCaptureOutput *)output
    didDropSampleBuffer:(CMSampleBufferRef)sampleBuffer
    fromConnection:(AVCaptureConnection *)connection
{
    ++_droppedFrames;
}

// On the capture queue.
- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
    fromConnection:(AVCaptureConnection *)connection
{
    if (_failed)
    {
        return;
    }
    CVImageBufferRef const pixels = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!pixels || CVPixelBufferGetPixelFormatType(pixels) != kCVPixelFormatType_32BGRA)
    {
        return;
    }
    const std::size_t width = CVPixelBufferGetWidth(pixels);
    const std::size_t height = CVPixelBufferGetHeight(pixels);
    const auto entered = std::chrono::steady_clock::now();
    // By the clock of the camera: when it took the frames, however late they arrive.
    const CMTime timestamp = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);

    std::string error;
    double inferenceMilliseconds = 0.0;
    double compositionMilliseconds = 0.0;
    bool ranNetwork = false;
    double difference = 0.0;
    try
    {
        @autoreleasepool
        {
            _gl->makeCurrent();
            const auto start = std::chrono::steady_clock::now();
            Inference &inference = *_inference;
            CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
            const std::unique_ptr<__CVBuffer, void (*)(CVPixelBufferRef)> unlock(pixels,
                [](CVPixelBufferRef locked) { CVPixelBufferUnlockBaseAddress(locked, kCVPixelBufferLock_ReadOnly); });
            inference.shrink(static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(pixels)), width, height,
                CVPixelBufferGetBytesPerRow(pixels));
            // The input as the plugin stores it, which the network reads, and which a gate in the plugin would read
            // back in the next video_tick to decide for the frame after it.
            inference.storeInput();
            Gate &gate = *_gate;
            const bool gateEnabled = _gateEnabled;
            ranNetwork = gate.inferNext || !gateEnabled;
            if (ranNetwork)
            {
                inference.infer();
            }
            gate.gate.setThreshold(_gateThreshold);
            const std::uint8_t *const probability = ranNetwork ? inference.probability.data() : nullptr;
            const bool inferNext = gate.gate.observe(inference.storedInput.data(), kWidth * 4, probability, kWidth);
            gate.inferNext = inferNext || !gateEnabled;
            difference = gate.gate.difference();
            const auto inferred = std::chrono::steady_clock::now();

            Renderer &renderer = *_renderer;
            renderer.resize(width, height);
            renderer.upload(pixels);
            renderer.compositor.setBlurEnabled(_blurEnabled);
            renderer.compositor.setBlurStrength(_blurStrength);
            renderer.compositor.setBlurFocusPoint(_blurFocusPoint);
            // The block keeps the IOSurface alive until the layer holds it.
            id const surface = (__bridge id)renderer.draw();
            CALayer *const videoLayer = _videoView.videoLayer;
            dispatch_async(dispatch_get_main_queue(), ^{
                videoLayer.contents = surface;
            });
            const auto composed = std::chrono::steady_clock::now();
            inferenceMilliseconds = std::chrono::duration<double, std::milli>(inferred - start).count();
            compositionMilliseconds = std::chrono::duration<double, std::milli>(composed - inferred).count();
        }
    }
    catch (...)
    {
        error = describeCurrentException();
        _failed = true;
    }

    if (!error.empty())
    {
        NSString *const message = [NSString stringWithFormat:@"Failed: %s", error.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
            [self showError:message];
        });
        return;
    }
    const double frameMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - entered).count();

    // The first frame starts the first interval, and shows its size at once.
    StatusInterval &status = _status;
    if (!CMTIME_IS_VALID(status.start))
    {
        status.start = timestamp;
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_videoView.videoSize = CGSizeMake(width, height);
        });
        return;
    }
    ++status.frames;
    status.inferred += ranNetwork ? 1 : 0;
    status.skippedDifference += ranNetwork ? 0.0 : difference;
    status.frameMilliseconds += frameMilliseconds;
    status.inferenceMilliseconds += inferenceMilliseconds;
    status.compositionMilliseconds += compositionMilliseconds;
    const double seconds = CMTimeGetSeconds(CMTimeSubtract(timestamp, status.start));
    if (seconds < kStatusSeconds)
    {
        return;
    }
    const StatusInterval summed = status;
    status = StatusInterval{.start = timestamp};
    dispatch_async(dispatch_get_main_queue(), ^{
        [self showStatus:summed seconds:seconds width:width height:height];
    });
}

- (void)showStatus:(const StatusInterval &)status
    seconds:(double)seconds
    width:(std::size_t)width
    height:(std::size_t)height
{
    const CGSize videoSize = CGSizeMake(width, height);
    if (!CGSizeEqualToSize(videoSize, _videoView.videoSize))
    {
        _videoView.videoSize = videoSize;
    }
    const double frames = status.frames;
    _statusLabel.textColor = NSColor.labelColor;
    NSString *const format =
        @"%zu x %zu at %.0f fps: %.1f fps, %d dropped, per frame %.2f ms (shrink, inference and gate %.2f ms, "
        @"composition %.2f ms)";
    _statusLabel.stringValue = [NSString stringWithFormat:format, width, height, _cameraFrameRate, frames / seconds,
        _droppedFrames.load(), status.frameMilliseconds / frames, status.inferenceMilliseconds / frames,
        status.compositionMilliseconds / frames];
    const int skipped = status.frames - status.inferred;
    NSString *difference = @"no frame skipped";
    if (skipped > 0)
    {
        difference = [NSString stringWithFormat:@"skipped frames differ by %.2f / 255 on average",
            status.skippedDifference / skipped];
    }
    _gateLabel.stringValue = [NSString stringWithFormat:@"Inferred %d of %d frames (%3.0f%%), %@", status.inferred,
        status.frames, 100.0 * status.inferred / frames, difference];
}

@end

auto main(int argc, const char **argv) -> int
{
    (void)argc;
    (void)argv;
    @autoreleasepool
    {
        NSApplication *const application = NSApplication.sharedApplication;
        MPLSAppletController *const controller = [[MPLSAppletController alloc] init];
        application.delegate = controller;
        application.activationPolicy = NSApplicationActivationPolicyRegular;
        [application run];
    }
    return 0;
}
