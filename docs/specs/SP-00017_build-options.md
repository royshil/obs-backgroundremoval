---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00017: Build options

## Principle

The plugin is built for users with no options set. Everything else, such as the tests, the update
check, is turned on by a build option that is off by default, and CI sets the options for each
kind of build.

## Rationale

A build that someone makes from the source without reading the CI files should give a plugin that
behaves like a release, without test executables. Unlike a release, which CI builds with the update
check, it also makes no network access that the person did not ask for. The options that CI needs
are therefore switched on explicitly, and their names say what they do.

## Requirements

1. The plugin's CMake project has these options:

    | Option                  | Default | Effect when set                                         |
    | ----------------------- | ------- | ------------------------------------------------------- |
    | `BUILD_TESTING`         | OFF     | Builds the tests and registers them with CTest          |
    | `ENABLE_UPDATE_CHECKER` | OFF     | Builds the latest-version check with libcurl (SP-00019) |

    On macOS, the graphics tests use the OBS Studio installation at `/Applications/OBS.app`.
    CTest sets the `TESTING_GS_BACKEND` environment variable to `libobs-opengl` or
    `libobs-metal` for each renderer-backed test. When invoked directly, the libobs test
    executable defaults to `libobs-opengl`.

2. Without `ENABLE_UPDATE_CHECKER`, the plugin neither links libcurl nor fetches anything. The
   About dialog leaves out the setting of update notifications, which would have no effect, and
   writes nothing to `update.ini` when it is closed. The startup procedure and the rest of the
   About dialog behave the same.
3. Every build of CI sets `ENABLE_UPDATE_CHECKER`. Beyond that:
    - The Ubuntu, Debian, Fedora and Arch Linux jobs build and run the tests, and the quality job runs the
      quality cases (SP-03000). The DEB and RPM jobs build the packages only, without the tests.
    - The macOS build job runs graphics smoke on OpenGL and Metal. The verify job runs Metal
      regression tests and includes QA on push events (SP-00030).
      The macOS and Windows package jobs build with tests disabled.
    - The Windows build job runs smoke tests. The verify job runs Direct3D 11 regression tests
      and includes QA on push events (SP-00030).
4. The deployment target of macOS defaults to 13.0. CI build and verify jobs use arm64.
   The macOS package job builds a universal binary for arm64 and x86_64.

## Rejected alternatives

- Building the plugin and the tests with UBSan: it causes trouble and finds nothing. OBS Studio on
  macOS cannot load a plugin built with it, because the platform refuses to load the sanitizer
  runtime into the process, and on Linux the plugin then depends on `libubsan`.

## Verified by

The options are checked by reading `CMakeLists.txt` and the workflows, and by the CI jobs that build
with them.
