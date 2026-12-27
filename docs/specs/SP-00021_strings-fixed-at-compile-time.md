---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00021: Strings are fixed at compile time

## Principle

The plugin's product code builds no string at run time. A string is a string literal, literals
joined by the compiler, or one chosen from them by a pointer. Building one at run time is an
exception that is allowed only by `obs_log` or by a comment that says why.

## Rationale

Building a string at run time brings buffers, lengths, truncation, allocation and format
specifiers into code that otherwise has none of them. Each is a way to fail, and none of them can be
checked by the compiler. A string that is fixed at compile time can be searched for, reviewed and
translated as it is, and cannot fail when it is used. The few places that need a string built at run
time are marked, so that they can be found and kept few.

## Requirements

1. The code built into the OBS plugin does not build a string at run time: it neither formats
   one, as `snprintf`, `std::format` or `QString::arg` do, nor joins, appends or cuts one down.
   Choosing one of fixed strings by a pointer is not building one, and neither
   is taking a string as it is, such as copying a path or an error text that libobs returns. Tests
   and standalone model tools are outside this rule.
2. `obs_log` and the macros for each level in `src/plugin-support.h`, `obs_log_error`,
   `obs_log_warning`, `obs_log_info` and `obs_log_debug`, are allowed without a comment, because
   the logging API of OBS formats its message. Using them is the permission. Their format is a
   string literal.
3. Any other string built at run time is marked with a comment that starts with
   `// Dynamic string:` and says why. The comment is at the place that builds it, or at the top of
   a file to allow it in the whole file.
4. An exception carries no message built at run time. Its `what()` is a fixed string, and any detail
   is a field of the exception. The handler that logs it adds the detail through `obs_log`
   (Requirement 2, SP-00020).
5. An exception type expresses the error domain of one module and is declared in that module's
   header, such as `MPLSEffectError` in `MPLSOpsEffect.hpp`. No general-purpose error
   type, whose meaning is fixed by no module, is made. The standard exception types, such as
   `std::runtime_error` with a string literal, are not made by the plugin and may be thrown.
6. Strings whose content depends on a value known at compile time, such as the name of a technique
   for a fixed shape, are wired statically: declared once and referred to, not built from the value.

## Findings

The exceptions that carry a detail are `MPLSEffectError` and `MPLSLayerError`, and the version notice is three complete strings per locale, one of which is
chosen (SP-00014). These places are allowed by a comment:

- `makeEffectCode` in `src/BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.cpp`, which
  assembles the shader fragments into one libobs effect.
- `src/UI/AboutDialog.cpp`, as a whole, for the links and texts of the dialog.
- `parentOf` and the config directory in `src/PluginGlobal/UpdateConfig.cpp`, for paths given at
  run time.
- `RemoteSemverBuffer` in `src/PluginGlobal/PluginVersion+UpdateChecker.cpp`, which receives the
  latest version in pieces: receiving it is the feature itself.

The names of the ReduceMean techniques and of the gates drawn in one pass are wired statically
(Requirement 6): they are listed once in `kMeans` and `kGateMlpTechniques` of `MPLSOpsEffect` and
looked up when the backend is created.

## Rejected alternatives

- Exception messages built with `std::string` and `+`: they allocate and format where a failure is
  being handled, and cannot be searched for as they are.
- A version notice built from the link, the plugin name, the version and a translated trailer at
  run time: three complete strings per locale say the same and are fixed at compile time.
- Technique names built from the shape of a layer: the shapes are known at compile time, so the
  names are too.

## Verified by

- Search the plugin sources for `Dynamic string:` to find the exceptions under Requirement 3.
- Inspect formatting, concatenation, and truncation in the sources listed by the plugin's CMake
  targets. Check that any strings built at run time are covered by Requirement 2 or 3.
- Inspect the plugin's exception construction sites for messages built at run time.
