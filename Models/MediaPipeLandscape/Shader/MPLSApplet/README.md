<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

# MPLSApplet

Small tools that run MediaPipe Selfie Segmenter (landscape) and the mask compositor of the plugin outside OBS:
`MPLSNetwork` and `MaskCompositor`, compiled from `src/BackgroundRemoval`, on the backends of the renderer OBS Studio
runs on by default: OpenGL on macOS, `MPLSOpsOpenGL` and `MaskCompositorOpsOpenGL`. They study the plugin outside OBS,
such as the parameters of an inference gate. The plugin does not build or ship them.

The backends are in the sources of the plugin, beside `MPLSOpsEffect` and `MaskCompositorOpsEffect`, whose passes they
port, so that a change to those passes meets them, but the plugin does not build them either. What they need of OpenGL
besides a context is in `src/BackgroundRemoval/OpenGL`; the context, `OpenGLContext`, is the tools'.

The backends draw the passes as the renderers of OBS Studio draw those of `MPLSOpsEffect` and
`MaskCompositorOpsEffect`, without the rest of libobs, whose own work would blur what the passes cost, so that the
cost of a change to the passes here stands for its cost in the plugin.

- **OpenGL.** The backends run on an OpenGL 4.1 core context, the profile OBS runs on macOS, made with CGL
  (`OpenGLContext+CGL.cpp`). `MPLSOpsOpenGL` generates one GLSL program per layer, per step of a ReduceMean pass and
  per gate drawn in one pass, from `MPLSCodeGLSL.hpp`, ported one to one from the pixel shaders of `MPLSCodeHLSL.hpp`
  and generated from the same X-macros with every shape a literal, reading texels with `texelFetch()` as libobs-opengl
  translates `Load()`; each pass draws a sprite over its target, bound to a framebuffer of its own. The input is in 8
  bits per channel, the tensors in RGBA32F textures, the weights in RGBA16F textures read texel by texel, and the
  output in an R8 texture. It computes the same sums in the same order. `MaskCompositorOpsOpenGL` draws one fragment
  per texel at its centre, samples bilinearly with clamped addressing, and keeps colour in `GL_SRGB8_ALPHA8` textures,
  which the passes of the blur read and write as they are stored and the draws read decoded and blend into by the
  source alpha in linear space, with `GL_EXT_texture_sRGB_decode` and `GL_FRAMEBUFFER_SRGB`, as libobs-opengl draws an
  sRGB-aware filter.

The commands:

- `MPLSOpenGLCheck` evaluates the network on an image, compares the probability with a reference, and reports the GPU
  time of each evaluation. The image is an 8-bit binary PPM of the size of the model input, which the network is
  given as it is, as the plugin gives it a target of that size.

## Building

macOS 14 or later, Xcode, CMake 3.28 or later and Ninja:

```sh
cmake -S Models/MediaPipeLandscape/Shader/MPLSApplet -B build_mplsapplet -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build_mplsapplet
```

## Checking against a reference

```sh
build_mplsapplet/MPLSOpenGLCheck tests/data/portrait-umireon-256x144.ppm \
    --reference tests/data/portrait-umireon-256x144.probability.pgm --output probability.pgm --repeat 10
```

It prints the time of each evaluation, writes the foreground probability as an 8-bit PGM, and with `--reference`
prints the IoU of the foreground masks at threshold 0.5 and the largest difference, as SP-03003.2 compares
`MPLSOpsEffect` with ONNX Runtime. It exits with status 1 when the IoU is below 0.99. The PPM is
`tests/data/portrait-umireon-256x144.png` without its PNG encoding; an image of another size is refused. The first
line names the renderer and the version of the context.

For each evaluation it prints the time on the CPU and the GPU time of its passes by a `GL_TIME_ELAPSED` query, then
the median GPU time. The OpenGL of macOS on Apple GPUs, which runs on Metal, times only whole command buffers:
`GL_TIMESTAMP` reads 0, and a query around a single pass reads 0 for most passes, even with the passes flushed one by
one, so it gives no time for each pass.
