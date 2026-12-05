---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00017: Build options

## Principle

The plugin is built for users with no options set. Everything else, such as the tests, sanitizers,
the update check and the renderer that the tests use, is turned on by a build option that is off or
at its usual value by default, and CI sets the options for each kind of build.

## Rationale

A build that someone makes from the source without reading the CI files should give a plugin that
behaves like a release, without test executables and without sanitizers that change how it fails.
Unlike a release, which CI builds with the update check, it also makes no network access that the
person did not ask for. The options that CI needs are therefore
switched on explicitly, and their names say what they do.

## Requirements

1. The plugin's CMake project has these options:

    | Option                           | Default         | Effect when set                                                   |
    | -------------------------------- | --------------- | ----------------------------------------------------------------- |
    | `BUILD_TESTING`                  | OFF             | Builds the tests and registers them with CTest                    |
    | `ENABLE_UBSAN`                   | OFF             | Builds the plugin and the tests with UBSan, which aborts          |
    | `ENABLE_UPDATE_CHECKER`          | OFF             | Builds the latest-version check with libcurl (SP-00019)           |
    | `OBS_TEST_MACOS_GRAPHICS_MODULE` | `libobs-opengl` | On macOS, the renderer the tests run libobs on, or `libobs-metal` |

    `OBS_TEST_MACOS_GRAPHICS_MODULE` is a cache variable of `tests/CMakeLists.txt`, which exists
    only when `BUILD_TESTING` is set and the build is for macOS.

2. Without `ENABLE_UPDATE_CHECKER`, the plugin neither links libcurl nor fetches anything; the
   startup procedure and the About dialog behave the same otherwise.
3. UBSan is not available with MSVC, so `ENABLE_UBSAN` has no effect on Windows.
4. Every build of CI sets `ENABLE_UPDATE_CHECKER`. Beyond that:
    - The Linux jobs always build and run the tests. They use UBSan in pull requests, and not in
      the builds of `main`, which releases are made from.
    - The macOS job builds and runs the tests with UBSan, except in a release build, which has
      neither. Its tests run on `libobs-metal` (SP-00007, SP-03000).
    - The Windows job builds the plugin only, without the tests.
5. The deployment target of macOS defaults to 13.0. CI builds macOS universal, for arm64 and
   x86_64.

## Verified by

The options are checked by reading `CMakeLists.txt` and the workflows, and by the CI jobs that build
with them.
