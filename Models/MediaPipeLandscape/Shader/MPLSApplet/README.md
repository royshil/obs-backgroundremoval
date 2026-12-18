<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

# MPLSApplet

An app and small tools that run MediaPipe Selfie Segmenter (landscape) and the mask compositor of the plugin outside
OBS: `MPLSNetwork` and `MPLSCompositor`, compiled from `src/BackgroundRemoval`, on the backends of the renderer OBS
Studio runs on by default: OpenGL on macOS and Linux, `MPLSOpsOpenGL`, and Direct3D 11 on Windows, `MPLSOpsD3D11`. Each
backend runs both the network and the compositor, as `MPLSOpsEffect` does in the plugin. They study the plugin outside
OBS, such as the parameters of an inference gate. The plugin does not build or ship them.

The backends are in the sources of the plugin, beside `MPLSOpsEffect`, whose passes they port, so that a change to those
passes meets them, but the plugin does not build them either. Each backend carries its own copy of what it needs of
OpenGL besides a context, or of Direct3D 11 besides a device. The context, `OpenGLContext`, and the device,
`D3D11Device`, are the tools'.

The backends draw the passes as the renderers of OBS Studio draw those of `MPLSOpsEffect`, without the rest of libobs,
whose own work would blur what the passes cost, so that the cost of a change to the passes here stands for its cost in
the plugin.

- **OpenGL.** The backends run on an OpenGL 4.1 core context, the profile OBS runs on macOS. `MPLSOpsOpenGL` generates
  one GLSL program per layer, per step of a ReduceMean pass and per gate drawn in one pass, from `MPLSCodeGLSL.hpp`,
  ported one to one from the pixel shaders of `MPLSCodeHLSL.hpp` and generated from the same X-macros with every shape a
  literal, reading texels with `texelFetch()` as libobs-opengl translates `Load()`; each pass draws a sprite over its
  target, bound to a framebuffer of its own. The input is in 8 bits per channel, the tensors in RGBA32F textures, the
  weights in RGBA16F textures read texel by texel, and the output in an R8 texture. It computes the same sums in the
  same order. The passes of the compositor draw one fragment per texel at its centre, sample bilinearly with clamped
  addressing, and keep colour in `GL_SRGB8_ALPHA8` textures, which the passes of the blur read and write as they are
  stored, the composite over a background image reads decoded and writes encoded, and the draws read decoded and blend into by the source alpha in linear space, with
  `GL_EXT_texture_sRGB_decode` and `GL_FRAMEBUFFER_SRGB`, as libobs-opengl draws an sRGB-aware filter.
- **Direct3D 11.** libobs-d3d11 compiles the HLSL of an effect after replacing a few tokens of it, such as `texture2d`
  and `TARGET`, so the backends take the HLSL functions of the effects as they are, declare the textures and parameters
  at registers of their own, and compile each pixel shader as libobs-d3d11 does, for `ps_4_0` at
  `D3DCOMPILE_OPTIMIZATION_LEVEL3`. Each pass draws a strip of four vertices over its target, as `gs_draw_sprite()`,
  from a vertex shader that makes the vertices and their uv as libobs does, without a vertex buffer. `MPLSOpsD3D11`
  generates one pixel shader per layer, per step of a ReduceMean pass and per gate drawn in one pass, from the X-macros
  of `MPLSLayers.hpp`, with every shape a literal, in the formats of the OpenGL backend. The passes of the compositor
  sample bilinearly with clamped addressing and keep colour in `B8G8R8A8_TYPELESS` textures, as libobs-d3d11 makes
  `GS_BGRA`: the passes of the blur read and write them through `B8G8R8A8_UNORM` views, as they are stored, the
  composite over a background image reads them through `B8G8R8A8_UNORM_SRGB` views and writes through a
  `B8G8R8A8_UNORM_SRGB` target without blending, and the draws read them through `B8G8R8A8_UNORM_SRGB` views and blend into the output by the source alpha through a
  `B8G8R8A8_UNORM_SRGB` target, in linear space, as libobs-d3d11 draws an sRGB-aware filter.

What each system needs of its own:

- **Context.** `OpenGLContext` is made with CGL on macOS (`OpenGLContext+CGL.cpp`) and with EGL on Linux
  (`OpenGLContext+EGL.cpp`), on the surfaceless platform of Mesa, which renders on the GPU of the render node with no
  window system. The backends ask for 4.1 core on both, for the GLSL 4.10 of `MPLSCodeGLSL.hpp`; Mesa gives the
  highest version it has. The backends and `OpenGLContext.hpp` declare the functions of OpenGL core from
  `GL/glcorearb.h` on Linux, which libOpenGL of libglvnd exports, so the tools need no loader.
- **Window.** The app draws into its window with the renderer of its backends, as `AppletGraphics` declares it: on the
  OpenGL 4.1 core context of the window on macOS and Linux (`AppletGraphics+OpenGL.cpp`), and on a flip-model swap
  chain of the window on the device of `D3D11Device` on Windows (`AppletGraphics+D3D11.cpp`).

The app and the commands:

- `MPLSApplet`, an SDL3 app, evaluates the network on the frames of a camera and draws them with the
  compositor, the background removed, replaced with an image or blurred, as the plugin draws its output. Each frame is shrunk to the input of
  the network as the plugin draws its target into it, with one bilinear sample at the centre of each input pixel over
  the whole frame, rounded to 8 bits as the plugin's input render target stores it. `InferenceGate`, the gate of
  [SP-00022](../../../../docs/specs/SP-00022_inference-gate.md) that the plugin uses, decides from each frame whether
  the next one runs the network.
- `MPLSOpenGLCheck` and `MPLSD3D11Check` evaluate the network on an image, compare the probability with a reference,
  and report the GPU time of each evaluation. The image is an 8-bit binary PPM of the size of the model input, which
  the network is given as it is, as the plugin gives it a target of that size.
- `InferenceGateCheck` runs the inference gate over a recording of model inputs and reports what it decided frame by
  frame. It runs no network and needs no GPU.

The gate itself is tested with the plugin, by SP-01026 against SP-00022 and by SP-01025 in the pipeline.

`MPLSOpenGLCheck` is built on macOS and Linux, `MPLSD3D11Check` on Windows, and `InferenceGateCheck` and the app on
all three.

## Building

CMake 3.28 or later, Ninja and a C++20 compiler:

- **macOS.** macOS 14 or later and Xcode. The app needs SDL 3.4 or later, the package `sdl3` of Homebrew; without it,
  only the commands are built. The app is built as `MPLSApplet.app` and signed ad hoc, which macOS asks for the camera
  again after each build; `-DMPLSAPPLET_CODESIGN_IDENTITY=` names an identity of `security find-identity -p codesigning`
  to sign it with instead, whose permission lasts.
- **Linux.** Mesa and libglvnd and their headers, and pkg-config. On Arch Linux they are the packages `mesa`,
  `libglvnd`, `pkgconf`, `cmake`, `ninja` and `gcc`, and on Fedora `mesa-dri-drivers`, `libglvnd-devel`, `cmake`,
  `ninja-build` and `gcc-c++`. The app needs SDL 3.4 or later and
  libjpeg-turbo 3.0 or later besides, the packages `sdl3` and `libjpeg-turbo` on Arch Linux and `SDL3-devel` and
  `turbojpeg-devel` on Fedora; without SDL, only the commands are built.
- **Windows.** Windows 10 or later and Visual Studio 2022 or later with the C++ tools and a Windows SDK, in a Developer
  PowerShell for x64. The app needs SDL 3.4 or later, the development package for Visual C++ of the releases of SDL,
  `SDL3-devel-<version>-VC.zip`, whose `cmake` directory `-DSDL3_DIR=` gives to CMake; the build copies `SDL3.dll`
  beside the app. Without it, only the commands are built.

```sh
cmake -S Models/MediaPipeLandscape/Shader/MPLSApplet -B build_mplsapplet -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build_mplsapplet
```

## Running the app

```sh
build_mplsapplet/MPLSApplet --list
build_mplsapplet/MPLSApplet --camera 0 --blur
```

On macOS the app is `build_mplsapplet/MPLSApplet.app`, opened with `open build_mplsapplet/MPLSApplet.app --args` and the
options, and `--stdout` and `--stderr` of `open` keep what it prints.

The settings are given on the command line, and `--help` lists the options. `--list` lists the cameras and the formats
each offers, with their numbers, which `--camera` and `--format` take, and marks the format the app runs by default;
`--camera` takes a part of the name of a camera as well, which holds while macOS asks for the camera, when the order of
the cameras can differ. macOS asks for the camera the first time, for the app when it is opened as an app, and for the
terminal when it is launched from one. On Linux the camera is opened from `/dev/video*`, which needs the user to have
access to it, as the session of a seat grants or the group `video` does. On Windows the app needs the desktop of a
signed-in user to draw on, which a session of SSH has not. The removed background shows as grey. `--background` draws
the image of a BMP file behind the person instead, covering the frame, as Replace Background of the filter does.
`--blur` blurs the background, or that image behind the person, and `--strength` and `--focus` set the strength and the focus point of the blur, as the settings of the filter
do. `--guided-filter` refines the mask with the guided filter, as the method Guided Filter under Refine Mask of the
filter does, `--eps` and `--radius` set its regularization eps and the radius of its box filter, `--threshold` sets the
mask threshold as Mask Threshold does, and `--no-refinement` draws the probability as it is, as Refine Mask turned off
does. While it runs, the keys `--help` lists change these, so that they can be compared on the same scene, and so do
their names appended to the file `--control` gives, for a program that drives the app without typing into its window.
`--no-mirror` shows the frames as the camera gives them.

By default the camera is run at its highest frame rate up to 60 fps, at the largest frame of that rate; of formats of
the same rate and size, one that is not MJPEG. The camera is read with the camera API of SDL in the format it gives, and
the app converts each frame to BGRA with SDL, by the colour space that SDL states for the format, Rec. 709 over the
limited range for NV12 on macOS and for YUY2 on Linux, and Rec. 601 over the full range for NV12 on Windows. On Linux
libjpeg-turbo decodes the frames of Motion JPEG, as JFIF states their colour, Rec. 601 over the full range: SDL decodes
them with stb_image, which cannot decode the frames of UVC cameras, which leave out the Huffman tables. On Windows,
which offers NV12 at the sizes and rates of the Motion JPEG of a camera, the app runs NV12 by default. Everything runs
on the main thread.

A clock of the frame rate of the format, $F$, started at the first frame of the camera, drives the processing, as the
canvas of OBS ticks every source (D5 of SP-00022): at each tick the app processes the latest frame of the camera if
one arrived since the tick before, and otherwise repeats the frame before, bit for bit, keeping its model input and
skipping its upload. A frame that a newer one replaces before a tick is never processed, as OBS never shows it. Tick
$k$ is at $k / F$ from the start of the clock, computed from $k$ so that the clock does not drift. When the processing
of a tick ends past the time of the tick after the next, the ticks in between are skipped, as OBS skips the ticks of a
canvas under load; a tick that is late by less is processed at once.

The diagnostics are drawn over the top left of the video and printed to the standard output each half second: the
state of the app, then six lines.

1. The size, the format and $F$, the rate of the new frames of the camera, the frames of the half second that repeated
   the frame before, and, since the launch, the skipped ticks, the frames replaced before a tick and the frames that
   could not be converted.
2. The time the app spends on a frame, from its tick to its presentation, the time of shrinking the frame and
   evaluating the network and the gate, and of the composition, which includes the upload of the frame, and the time
   of the conversion of the new frames. A time well under the interval of the ticks tells a slow camera from slow
   processing.
3. How many frames of the half second ran the network and exceeded the tolerance.
4. The mean peak ratio of a block to its floor in the frames that did not run the network.
5. Of the frames that ran the network and exceeded the tolerance again, the mean peak ratio and the block that most
   often held it: what keeps a motion running the network.
6. The settings.

The inference gate is studied here, not in the plugin, by watching its output live; a gate that works out goes into
the plugin. It runs in the closed loop the plugin would run it in: the plugin can read a frame back only one frame
late, so the decision made from frame N applies to frame N + 1, and the first frame of a stream always runs the
network. The gate sees the model input rounded to 8 bits of BGRA, as the plugin stores it and the network reads it. A
frame that does not run the network is composited with the probability of the last frame that did. A repeated frame
for which the gate requests the network, after a frame on which it ran in the same stream, keeps the mask of that
frame, the network's output for the same input, and counts as one on which the network ran (section 9.5 of SP-00022).
`--no-gate` runs the network on every frame, while the gate still observes each frame.

The network runs on the next frame when a block of the current frame differs from the frame its mask came from by more
than $T$ times the noise floor of the block. A frame on which the network ran is judged by its difference from the
frame before it. The floor is the smallest difference between consecutive frames over the last $W$ seconds.
[SP-00022](../../../../docs/specs/SP-00022_inference-gate.md) states the method, with its model and properties, and
the profile below its application in this app. `InferenceGate.hpp` of the plugin documents the code. `--tolerance` sets $T$, from 1
to 8, and `--window` sets $W$, from 0.5 s to 10 s in steps of 0.1 s; SP-00022 advises against letting a user set
$W$, which the app allows for the study.

The app logs the gate to `~/Library/Logs/MPLSApplet/gate-<time>.csv` on macOS, to
`%LOCALAPPDATA%\MPLSApplet\Logs\gate-<time>.csv` on Windows, and to `$XDG_STATE_HOME/MPLSApplet/Logs/gate-<time>.csv`,
by default under `~/.local/state`, on Linux, a new file at each launch, shown in the title:
a line for each frame with the time of its tick in seconds from the start of the clock, the number of the stream, the
parameters, the decision, and the difference, the deviation from s and the floor of every block.

## Profile of SP-00022

The app uses the gate of [SP-00022](../../../../docs/specs/SP-00022_inference-gate.md) in the closed loop that the
background removal filter of OBS Studio runs it in. This is the profile of the app (section 11 of SP-00022); the
filter's own profile is [SP-00023](../../../../docs/specs/SP-00023_inference-gate-in-the-mediapipe-pipeline.md), which
takes $T$ from the load budget and fixes $W$ at 2 s.

1. **Image.** The model input of the filter, 256 x 144 pixels of 8-bit BGRA as the plugin stores it, after the frame
   is shrunk as the plugin shrinks its target. $Y = 0.2126 R + 0.7152 G + 0.0722 B$ of the stored values, the Rec. 709
   weights with which OBS converts a camera by default, in units of one step of the stored 8-bit values. The
   derivation is the same on every frame and uses that frame alone, so a repeated frame has the same region as the
   frame it repeats.
2. **Region and blocks.** The rows below the top 16, which hold background above the head, form $K = 32$ blocks of
   $|B| = 32 \times 32$ pixels, 8 across and 4 down. For independent normal pixel differences, $c = 0.024$.
3. **Frame rate.** $F$ is the nominal rate of the format the app runs, taken exactly as the numerator over the
   denominator of its frame rate, reduced. $M = \lfloor W F \rfloor$ is computed in integers from $W$ in whole
   milliseconds, 60 at 30 fps and $W = 2$ s. `InferenceGateCheck` takes $F$ from `--fps`.
4. **Arithmetic.** Luma in single precision, block differences in double precision, each the sum over the block
   divided once by $|B|$, a power of two.
5. **Parameters.** $T = 4$ and $W = 2$ s by default. The user can set $T$ from 1 to 8 and $W$ from 0.5 s to 10 s.
6. **Streams.** The app ends the stream and starts a new gate before a frame when a tick of the clock was skipped. A
   frame that a newer one replaces before a tick, which OBS never shows either, does not end it. It runs the network on
   the first frame of every stream. With `--no-gate` the network runs on every frame, which section 9.5 of SP-00022
   allows, and the gate still observes each frame.
7. **Input.** Meant for the domain of section 1.2 of SP-00022, with no departure from D5: within a stream the app
   passes the gate one frame at every tick of a clock of rate $F$, repeating the frame before when the camera
   delivered no new one. When the camera slows in the dark, it repeats more frames, and the window still spans $W$
   seconds. `InferenceGateCheck` without `--distinct`, given a recording repeated to a constant rate, follows D5 as
   the app does.

## Checking against a reference

```sh
build_mplsapplet/MPLSOpenGLCheck tests/data/portrait-umireon-256x144.ppm \
    --reference tests/data/portrait-umireon-256x144.probability.pgm --output probability.pgm --repeat 10
```

On Windows the command is `MPLSD3D11Check.exe`. It prints the time of each evaluation, writes the foreground
probability as an 8-bit PGM, and with `--reference` prints the IoU of the foreground masks at threshold 0.5 and the
largest difference, as SP-03003.2 compares `MPLSOpsEffect` with ONNX Runtime. It exits with status 1 when the IoU is
below 0.99. The PPM is `tests/data/portrait-umireon-256x144.png` without its PNG encoding; an image of another size
is refused. The first line names the renderer and the version of the context.

For each evaluation it prints the time on the CPU and the GPU time of its passes, then the median GPU time:

- **OpenGL.** By a `GL_TIME_ELAPSED` query. The OpenGL of macOS on Apple GPUs, which runs on Metal, times only whole
  command buffers: `GL_TIMESTAMP` reads 0, and a query around a single pass reads 0 for most passes, even with the
  passes flushed one by one, so it gives no time for each pass. Mesa times the passes as the GPU runs them.
- **Direct3D 11.** Between two `D3D11_QUERY_TIMESTAMP` queries within a `D3D11_QUERY_TIMESTAMP_DISJOINT` query. The
  first evaluation includes the work the driver defers to the first draw of each shader.

## The debug layer of Direct3D 11

With `MPLS_D3D11_DEBUG` set in the environment, the Direct3D 11 command and the app create the device with the debug
layer of Direct3D 11, which needs the Graphics Tools optional feature of Windows, and print the warnings and errors it
recorded, such as a texture bound as a target and read at once, to the standard error when they exit:

```powershell
$env:MPLS_D3D11_DEBUG = '1'
build_mplsapplet\MPLSD3D11Check.exe tests\data\portrait-umireon-256x144.ppm
```

## Running the gate over a recording

```sh
build_mplsapplet/InferenceGateCheck input.npy --distinct --csv gate.csv --blocks
```

The recording is a NumPy array of uint8 of shape (frames, 144, 256, 4), the model inputs in BGRA as the plugin stores
them, such as the `input.npy` of a diagnostics recording. The gate runs in the closed loop of the app. It prints how
many frames ran the network and how many exceeded the tolerance; `--csv` writes the decision, the peak ratio and its
block for each frame, and with `--blocks` the difference of every block from the frame before and from the last frame
that ran the network, and its floor. `--distinct` skips the frames identical to the one before them, as a camera
delivers them; without it every frame is given to the gate, as OBS renders a camera of a lower frame rate than the
output. `--tolerance` and `--window` set $T$ and $W$, and `--fps` the rate $F$ at which the frames are given to the
gate, as an integer or an exact ratio such as `30000/1001`, so that the window spans $M = \lfloor W F \rfloor$ frames,
computed exactly.

A recording of a camera in any format FFmpeg reads, such as Motion JPEG recorded from a UVC camera as it sends it, is
given as frames of BGRA, which the command shrinks to the model input as the app does:

```sh
ffmpeg -i mjpeg1080-still.mkv -fps_mode passthrough -f rawvideo -pix_fmt bgra - |
    build_mplsapplet/InferenceGateCheck --raw 1920x1080 - --csv gate.csv --blocks
```

`-fps_mode passthrough` keeps FFmpeg from repeating frames to a constant rate.

FFmpeg converts Motion JPEG to BGRA as its tags say, BT.601 in full range, but OBS Studio does not read them. Video
Capture Device on Windows and on Linux converts with the matrix and the range of its settings, which by default are
BT.709 and the partial range, so the full range of the camera is clipped to 16–235 and dark parts of a frame turn black.
To see what the plugin sees behind OBS, give the frames as planar 4:2:2 YCbCr; the command converts them as libobs
does, with `--matrix 709` and `--range partial` unless they are given:

```sh
ffmpeg -i mjpeg1080-dark.mkv -fps_mode cfr -r 30 -f rawvideo -pix_fmt yuvj422p - |
    build_mplsapplet/InferenceGateCheck --yuv422 1920x1080 - --fps 30 --csv gate.csv --blocks
```

A camera in a dark room may slow to 15 fps. `-fps_mode cfr -r 30` repeats its frames to 30 fps, as OBS renders it on
a canvas of 30 fps, so that the window spans its seconds. With `-fps_mode passthrough` and `--fps 30`, the nominal rate
of the camera, the window spans twice as long, as it does in the app.

With `--matrix 601 --range full` it converts as FFmpeg does, within the rounding of each.

## License

MPLSApplet is not distributed, but it is meant to be reused by anyone. Everything of this repository that it compiles
is Apache-2.0: its own sources and what it takes from `src/BackgroundRemoval`, the network, the compositor, their
OpenGL and Direct3D 11 backends and the weights. It links only libraries under permissive licenses: SDL3 (zlib),
libjpeg-turbo on Linux (IJG, BSD-3-Clause and zlib), OpenGL, and Direct3D 11 of Windows.

Whoever redistributes it, as source or built, must:

- include the text of Apache-2.0, `LICENSES/Apache-2.0.txt`;
- keep the notice of the model the weights are converted from, as `NOTICE` gives it: MediaPipe Selfie Segmentation
  (landscape), Copyright (C) 2021 Google LLC, Apache-2.0;
- include the licenses of SDL3 and libjpeg-turbo when they are bundled; libjpeg-turbo also asks to state that the
  software is based in part on the work of the Independent JPEG Group.

The PPM and the PGMs of `tests/data` that the checks read are CC-BY-4.0, by Kaito Udagawa.
