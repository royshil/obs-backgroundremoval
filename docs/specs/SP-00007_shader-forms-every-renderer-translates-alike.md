---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00007: Shader forms that every renderer translates alike

## Principle

The effects are written only in forms that every graphics backend of OBS Studio translates to the
same program. A form that one backend is known to translate wrongly is replaced by one that means
the same on every backend, and the reason is written next to it.

## Rationale

OBS Studio translates each effect into the shading language of its backend: HLSL for Direct3D 11,
GLSL for OpenGL and MSL for Metal. A form that one translator gets wrong still compiles and runs,
and only computes something else, so no compiler error and no test of another backend reveals it.
Rules written down here keep a later change to a shader from bringing such a form back.

The replacements mean the same in the effect language, so they stay correct after OBS Studio fixes
its translator, and the plugin does not depend on which version fixes it.

## Requirements

1. The arguments of `int3()` hold no function calls. The Metal renderer of OBS Studio 33.0.3 splits
   them at every comma, also the commas inside a call. A value that needs a call is computed into a
   variable first.
2. A shader function either reads textures itself or calls functions that read textures, never both.
   The Metal renderer of OBS Studio 33.0.3 passes the textures of such a function in a different
   order where it is defined and where it is called. A function that needs both reads its own
   textures through helper functions too. A pixel shader entry point, such as `PS_Upsample` of
   `MaskCompositor`, is not called by another shader function, so it may do both; the quality
   cases that run on Metal (SP-03004, SP-03005) cover such entry points.
3. Each replacement has a comment that names the backend and what it gets wrong.
4. CI runs the quality cases, which compare the output with reference values, on OpenGL and on
   Metal (SP-03000), so that a form that one of them translates wrongly fails there. Direct3D 11 is
   checked on Windows machines outside CI.

## Known limits

- The Metal renderer of OBS Studio 33.0.3 cannot read back a texture of 128 bits per texel, and it
  needs libobs to have been started, so SP-03002, which creates a graphics context on its own, is
  not run on Metal.

## Verified by

- SP-01022: Background image pipeline
- SP-03003: MediaPipe Selfie Segmenter inference
- SP-03004: Blur strength
- SP-03005: Blur focus ratio
- SP-03006: Kept pixels
- SP-03007: Translucent source
