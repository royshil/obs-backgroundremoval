---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00024: GPU features available at the minimum targets

## Principle

The plugin uses a GPU feature only when every graphics backend of OBS Studio provides it at the
minimum target of that backend: Direct3D 11 at feature level 10.1, OpenGL 3.3 and Metal on the GPU
family Apple7. A feature that some minimum target only may provide is not used.

## Rationale

A feature that a GPU lacks rarely fails where it is used: a texture of a format that the GPU cannot
filter is still created and sampled, and the samples are only undefined. Neither a compiler nor a
test on the GPUs at hand reveals it, so the plugin draws a wrong outline on the GPUs of some users
with no error. Writing the minimum targets down lets each shader and each texture format be checked
against them when it is written.

The minimum targets are those that OBS Studio states or requires. Its system requirements for
Windows ask for a DirectX 10.1 compatible GPU, which is feature level 10.1. libobs-opengl refuses an
OpenGL context older than 3.3. libobs-metal supports only Apple silicon, whose first GPUs are of the
family Apple7.

## Requirements

1. The shaders of the Direct3D 11 backends are compiled for `vs_4_0` and `ps_4_0`, as libobs-d3d11
   compiles the shaders of an effect.
2. A texture is sampled through a filter only in a format that every minimum target filters: the
   8-bit normalized formats and the 16-bit floating-point formats. A texture of 32-bit floats is
   read texel by texel with `Load`.
3. A GPU at feature level 10.0 is not supported. The plugin neither checks for one nor works around
   one.

## Verified by

- Reading the backends: `MPLSCompositorOpsD3D11`, `MPLSOpsD3D11` and MPLSApplet compile every shader
  for `vs_4_0` or `ps_4_0`.
- Reading the shaders: `MPLSCompositorCodeHLSL.hpp` samples through a filter only the frame, the
  probability and the masks (8 bits), the levels of the blur pyramid (8 bits) and the coefficients
  of the guided filter (16-bit floats, `MPLSCompositorOps::Format::kHalf`). The tensors of the
  network and the means of the guided filter, of 32-bit floats, are read with `Load`.
  `MPLSOpsEffect` samples through a filter only the frame, and the OpenGL backends sample what
  their HLSL counterparts do.

## Rejected alternatives

- Feature level 10.0 as the minimum: libobs-d3d11 still creates a device at it, but GPUs that stop
  at it are not at hand to test on, and they may leave filtering of 32-bit floats out. Supporting
  them would cost a second path for each such texture that no one could verify, which is not worth
  the few users it could reach.
- The coefficients of the guided filter in 32-bit floats, `RG32F`: the GPU families Apple7 and
  Apple8 may leave their filtering out. 16-bit floats keep the output of the filter within about
  0.016 where its coefficients are largest, about 25 where the luma is nearly flat.
- Filtering 32-bit floats in the shader from four `Load`s: it reads three more texels for each pixel
  of the frame, about 1.3 ms on Intel UHD Graphics 630 at 1920 x 1080, for precision that 16-bit
  floats already give.

## Findings

### Direct3D 11

Linear filtering, "Shader sample (any filter)" in the format support tables of Microsoft:

| Format                                            | Feature level 10.0 | 10.1     | 11.0     |
| ------------------------------------------------- | ------------------ | -------- | -------- |
| `R32G32B32A32_FLOAT`, `R32G32_FLOAT`, `R32_FLOAT` | Optional           | Required | Required |
| `R16G16B16A16_FLOAT`, `R16G16_FLOAT`, `R16_FLOAT` | Required           | Required | Required |

Rendering to these formats and reading them with `Load` are required at every level, and shader
model 4.0 runs at every level. libobs-d3d11 asks for feature levels 11.0, 10.1 and 10.0 in this
order.

### Metal

In the Metal feature set tables of Apple, `R32Float`, `RG32Float` and `RGBA32Float` have no Filter
capability in the families Apple7 and Apple8 and have every capability from Apple9 on. A footnote
says that some GPUs of Apple7 and Apple8 filter them, which `MTLDevice.supports32BitFloatFiltering`
tells at run time; Apple M1 Max reports true. `R8Unorm`, `RGBA8Unorm`, `BGRA8Unorm`, `R16Float`,
`RG16Float` and `RGBA16Float` have every capability in every family.

### OpenGL

libobs-opengl stops with "obs-studio requires OpenGL version 3.3 or higher" when the context lacks
OpenGL 3.3. OpenGL 3.3 filters the 8-bit normalized and 16-bit floating-point formats.
