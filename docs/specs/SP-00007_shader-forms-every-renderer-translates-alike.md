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
   textures through helper functions too. A pixel shader entry point may do both only when a quality
   case that runs on Metal covers it, as SP-03004 and SP-03005 cover `PS_Upsample` of
   `MPLSCompositor`: the same renderer binds the frame in place of the probability in an entry point
   of the guided filter that read the probability itself and the frame through a function. An
   entry point that no such case covers reads every texture itself or every texture through
   functions.
3. No name in a shader of an effect, of a variable, a parameter or a function, is the name of a
   uniform of the same effect. The effect parser of OBS Studio declares every uniform whose name a
   shader mentions, so a texture that the shader does not read is declared in it as well, and
   Direct3D 11, which binds the textures of a shader by their order, then binds the others one
   register off.
4. Each replacement has a comment that names the backend and what it gets wrong.
5. CI runs the quality cases, which compare the output with reference values, on OpenGL and on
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
- SP-03008: Background replacement
