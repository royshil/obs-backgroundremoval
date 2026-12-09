<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

# MPLSMacApplet

Small tools that run MediaPipe Selfie Segmenter (landscape) and the mask compositor of the plugin outside OBS, on
macOS: `MPLSNetwork` and `MaskCompositor`, compiled from `src/BackgroundRemoval`, on their OpenGL backends,
`MPLSOpsOpenGL` and `MaskCompositorOpsOpenGL`. They are a first step toward tools that study the plugin outside OBS,
such as the parameters of an inference gate. The plugin does not build or ship them.

The backends are in the sources of the plugin, beside `MPLSOpsEffect` and `MaskCompositorOpsEffect`, whose passes they
port, so that a change to those passes meets them, but the plugin does not build them either. What they need of OpenGL
besides a context is in `src/BackgroundRemoval/OpenGL`; the context, `OpenGLContext`, is the applet's.

The backends draw the passes as the OpenGL renderer of OBS Studio draws those of `MPLSOpsEffect` and
`MaskCompositorOpsEffect`, without the rest of libobs, whose own work would blur what the passes cost, so that the
cost of a change to the passes here stands for its cost in the plugin. They run on an OpenGL 4.1 core context of their
own (`OpenGLContext`), the profile OBS runs on macOS, with no window.

`MPLSOpsOpenGL` generates one GLSL program per layer, per step of a ReduceMean pass and per gate drawn in one pass, from
`MPLSCodeGLSL.hpp`, ported one to one from the pixel shaders of `MPLSCodeHLSL.hpp` and generated from the same X-macros
with every shape a literal, reading texels with `texelFetch()` as libobs-opengl translates `Load()`; each pass draws a
sprite over its target, bound to a framebuffer of its own. The input is in 8 bits per channel, the tensors in RGBA32F
textures, the weights in RGBA16F textures read texel by texel, and the output in an R8 texture. It computes the same
sums in the same order. `MaskCompositorOpsOpenGL` draws one fragment per texel at its centre, samples bilinearly with
clamped addressing, and keeps colour in `GL_SRGB8_ALPHA8` textures, which the passes of the blur read and write as they
are stored and the draws read decoded and blend into by the source alpha in linear space, with
`GL_EXT_texture_sRGB_decode` and `GL_FRAMEBUFFER_SRGB`, as libobs-opengl draws an sRGB-aware filter.

- `MPLSMacApplet.app`, an AppKit app, evaluates the network on the frames of a camera and draws them with the
  compositor, the background removed or blurred, as the plugin draws its output. Each frame is shrunk to the input of
  the network as the plugin draws its target into it, with one bilinear sample at the centre of each input pixel over
  the whole frame, rounded to 8 bits as the plugin's input render target stores it. An experimental
  `InferenceGate` of the applet's own decides from each frame whether the next one runs the network. It shows the size of the frames, the
  frame rate, the time of shrinking a frame and evaluating the network, and the time of the composition. The network
  and the compositor share one OpenGL context on the queue of the camera frames; each frame is uploaded to an sRGB
  texture, and the compositor draws into a texture on an IOSurface, which the view shows as the contents of a layer.
- `MPLSOpenGLCheck`, a command, evaluates the network on an image, compares the probability with a reference, and
  reports the GPU time of each evaluation.
- `MaskCompositorOpenGLCheck`, a command, checks each pass of the compositor against a reference on the CPU: the
  refinement against an exact count, Downsample and Upsample against `tests/BackgroundRemoval/BlurModel.hpp`, and the
  draws against the frame, within one step of 8 bits. It also checks that the textures read back as they were written
  and that a translucent draw blends in linear space.

## Building

macOS 14 or later, Xcode, CMake 3.28 or later and Ninja:

```sh
cmake -S Models/MediaPipeLandscape/Shader/MPLSMacApplet -B build_mplsmacapplet -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build_mplsmacapplet
```

The app is signed ad hoc after it is built, so that macOS can ask for the camera.

## Running the app

```sh
open build_mplsmacapplet/MPLSMacApplet.app
```

macOS asks for the camera the first time. Choose the camera from the menu at the top of the window, and whether the
background is removed or blurred from the next one or from the Composition menu (Command-1 and Command-2). The sliders
set the strength and the focus point of the blur, as the settings of the filter do, and Mirror flips the output. The
removed background shows as grey.

The camera is run at its highest frame rate up to 60 fps, at the largest frame of that rate. The status line shows the
size and the rate the camera is set to, the rate the frames arrive at by the timestamps of the camera, and the frames
dropped because the previous one was still being processed, then the time the app spends on a frame, from its arrival to
its presentation, in which the composition includes the upload of the frame; a time well under the interval of the frames tells a slow camera from slow processing. The labels sum
up each half second by the clock of the camera and show its rate, totals and means, rather than the values of one frame,
which would follow any pattern of the gate in step with the half second; setting them on every frame took about a fifth
of a core on the main thread. The format is chosen after the session starts: starting it reconfigures the camera to
match the pixel buffers of the output, to a format of at most 30 fps, which a Logitech StreamCam runs at 24.

The inference gate is studied here, not in the plugin, by watching its output live; a gate that works out goes into
the plugin. It runs in the closed loop the plugin would run it in: the plugin can read a frame back only one frame late,
so the decision made from frame N applies to frame N + 1, and the first frame always runs the network. The gate sees the model
input rounded to 8 bits of BGRA, as the plugin stores it and the network reads it. A frame that does not run the network
is composited with the probability of the last frame that did. Inference gate, or Command-G in the Gate menu, turns it
on and off; while it is off every frame runs the network, and the gate still observes each frame. The
slider sets the threshold of the placeholder criterion, in steps of 1/255. The line under the controls shows how many
frames of the half second ran the network, and how far, on average, the frames that did not differed from the last frame
that did.

## Checking against a reference

```sh
build_mplsmacapplet/MPLSOpenGLCheck tests/data/portrait-umireon-256x144.png \
    --reference tests/data/portrait-umireon-256x144.probability.pgm --output probability.pgm --repeat 10
```

It prints the time of each evaluation, writes the foreground probability as an 8-bit PGM, and with `--reference`
prints the IoU of the foreground masks at threshold 0.5 and the largest difference, as SP-03003.2 compares
`MPLSOpsEffect` with ONNX Runtime. It exits with status 1 when the IoU is below 0.99. An image of 256 x 144 is given
to the network as it is; an image of another size is resampled by Core Graphics, which is not how the plugin scales its
target.

For each evaluation it prints the time on the CPU and the GPU time of its passes by a
`GL_TIME_ELAPSED` query, then the median GPU time. The OpenGL of macOS on Apple GPUs, which runs on Metal, times only
whole command buffers: `GL_TIMESTAMP` reads 0, and a query around a single pass reads 0 for most passes, even with the
passes flushed one by one, so it gives no time for each pass.

## Checking the compositor

```sh
build_mplsmacapplet/MaskCompositorOpenGLCheck
```

It prints the largest difference of each pass from its reference and exits with status 1 when one is beyond the
tolerance.
