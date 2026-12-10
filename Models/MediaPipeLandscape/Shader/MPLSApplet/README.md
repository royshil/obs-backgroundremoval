<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

# MPLSApplet

Small tools that run MediaPipe Selfie Segmenter (landscape) and the mask compositor of the plugin outside
OBS: `MPLSNetwork` and `MaskCompositor`, compiled from `src/BackgroundRemoval`, on the backends of the renderer OBS
Studio runs on by default: OpenGL on macOS and Linux, `MPLSOpsOpenGL` and `MaskCompositorOpsOpenGL`, and Direct3D 11
on Windows, `MPLSOpsD3D11` and `MaskCompositorOpsD3D11`. They study the plugin outside OBS, such as the parameters of
an inference gate. The plugin does not build or ship them.

The backends are in the sources of the plugin, beside `MPLSOpsEffect` and `MaskCompositorOpsEffect`, whose passes they
port, so that a change to those passes meets them, but the plugin does not build them either. What they need of OpenGL
besides a context is in `src/BackgroundRemoval/OpenGL`, and of Direct3D 11 besides a device in
`src/BackgroundRemoval/D3D11`; the context, `OpenGLContext`, and the device, `D3D11Device`, are the tools'.

The backends draw the passes as the renderers of OBS Studio draw those of `MPLSOpsEffect` and
`MaskCompositorOpsEffect`, without the rest of libobs, whose own work would blur what the passes cost, so that the
cost of a change to the passes here stands for its cost in the plugin.

- **OpenGL.** The backends run on an OpenGL 4.1 core context, the profile OBS runs on macOS. `MPLSOpsOpenGL` generates
  one GLSL program per layer, per step of a ReduceMean pass and per gate drawn in one pass, from `MPLSCodeGLSL.hpp`,
  ported one to one from the pixel shaders of `MPLSCodeHLSL.hpp` and generated from the same X-macros with every shape
  a literal, reading texels with `texelFetch()` as libobs-opengl translates `Load()`; each pass draws a sprite over
  its target, bound to a framebuffer of its own. The input is in 8 bits per channel, the tensors in RGBA32F textures,
  the weights in RGBA16F textures read texel by texel, and the output in an R8 texture. It computes the same sums in
  the same order. `MaskCompositorOpsOpenGL` draws one fragment per texel at its centre, samples bilinearly with
  clamped addressing, and keeps colour in `GL_SRGB8_ALPHA8` textures, which the passes of the blur read and write as
  they are stored and the draws read decoded and blend into by the source alpha in linear space, with
  `GL_EXT_texture_sRGB_decode` and `GL_FRAMEBUFFER_SRGB`, as libobs-opengl draws an sRGB-aware filter.
- **Direct3D 11.** libobs-d3d11 compiles the HLSL of an effect after replacing a few tokens of it, such as
  `texture2d` and `TARGET`, so the backends take the HLSL functions of the effects as they are, declare the textures
  and parameters at registers of their own, and compile each pixel shader as libobs-d3d11 does, for `ps_4_0` at
  `D3DCOMPILE_OPTIMIZATION_LEVEL3`. Each pass draws a strip of four vertices over its target, as `gs_draw_sprite()`,
  from a vertex shader that makes the vertices and their uv as libobs does, without a vertex buffer. `MPLSOpsD3D11`
  generates one pixel shader per layer, per step of a ReduceMean pass and per gate drawn in one pass, from the X-macros
  of `MPLSLayers.hpp`, with every shape a literal, in the formats of the OpenGL backend. `MaskCompositorOpsD3D11`
  samples bilinearly with clamped addressing and keeps colour in `B8G8R8A8_TYPELESS` textures, as libobs-d3d11 makes
  `GS_BGRA`: the passes of the blur read and write them through `B8G8R8A8_UNORM` views, as they are stored, and the
  draws read them through `B8G8R8A8_UNORM_SRGB` views and blend into the output by the source alpha through a
  `B8G8R8A8_UNORM_SRGB` target, in linear space, as libobs-d3d11 draws an sRGB-aware filter.

What each system needs of its own:

- **Context.** `OpenGLContext` is made with CGL on macOS (`OpenGLContext+CGL.cpp`) and with EGL on Linux
  (`OpenGLContext+EGL.cpp`), on the surfaceless platform of Mesa, which renders on the GPU of the render node with no
  window system. The backends ask for 4.1 core on both, for the GLSL 4.10 of `MPLSCodeGLSL.hpp`; Mesa gives the
  highest version it has. `OpenGLSupport.hpp` declares the functions of OpenGL core from `GL/glcorearb.h` on Linux,
  which libOpenGL of libglvnd exports, so the tools need no loader.

The commands:

- `MPLSOpenGLCheck` and `MPLSD3D11Check` evaluate the network on an image, compare the probability with a reference,
  and report the GPU time of each evaluation. The image is an 8-bit binary PPM of the size of the model input, which
  the network is given as it is, as the plugin gives it a target of that size.

`MPLSOpenGLCheck` is built on macOS and Linux, and `MPLSD3D11Check` on Windows.

## Building

CMake 3.28 or later, Ninja and a C++20 compiler:

- **macOS.** macOS 14 or later and Xcode.
- **Linux.** Mesa and libglvnd and their headers. On Arch Linux they are the packages `mesa`, `libglvnd`, `cmake`,
  `ninja` and `gcc`.
- **Windows.** Windows 10 or later and Visual Studio 2022 or later with the C++ tools and a Windows SDK, in a Developer
  PowerShell for x64.

```sh
cmake -S Models/MediaPipeLandscape/Shader/MPLSApplet -B build_mplsapplet -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build_mplsapplet
```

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

With `MPLS_D3D11_DEBUG` set in the environment, the Direct3D 11 command creates the device with the debug layer of
Direct3D 11, which needs the Graphics Tools optional feature of Windows, and prints the warnings and errors it
recorded, such as a texture bound as a target and read at once, to the standard error when it exits:

```powershell
$env:MPLS_D3D11_DEBUG = '1'
build_mplsapplet\MPLSD3D11Check.exe tests\data\portrait-umireon-256x144.ppm
```
