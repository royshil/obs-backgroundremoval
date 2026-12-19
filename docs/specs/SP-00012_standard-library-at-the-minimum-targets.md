---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00012: Standard library features available at the minimum targets

## Principle

The plugin uses a C++ standard library feature only when every supported toolchain provides it and,
where the library ships with the operating system, the minimum supported OS provides it at run time.
A feature that one platform lacks gets a fallback on that platform only.

## Rationale

The plugin is built with a different standard library on each platform: libc++ from Xcode on macOS,
libstdc++ from the distribution on Linux and the MSVC STL on Windows. Supporting C++20 on paper does
not mean that every library implements a feature, and on macOS a feature that the SDK implements in
`libc++.dylib` is available only on the macOS releases whose system libc++ has it. The SDK marks
those features with availability attributes, so building with the minimum deployment target turns
a use that the oldest supported macOS cannot run into a compile error.

## Requirements

1. macOS builds set `CMAKE_OSX_DEPLOYMENT_TARGET` to the minimum supported macOS, 13.0, so that the
   SDK rejects any libc++ feature newer than it.
2. Before relying on a standard library feature, check it on each platform against the table in
   Findings, and add the result there.
3. A feature that some supported toolchain lacks is not used when an older feature that every
   toolchain has does the job. Only when none does is it replaced where it is missing, behind a
   feature-test macro from `<version>` rather than a platform check.
4. The floating-point overloads of `std::from_chars` are not used.
5. Background work runs on a `std::thread` that the plugin joins when it is unloaded, while libobs
   still runs. Neither `std::jthread` nor `std::async` is used.

## Findings

### Verified minimum toolchains

The oldest toolchain of each platform on which the plugin is known to build is that of its CI
build. These are verified, not required: an older toolchain has not been checked.

| Platform | Toolchain                                                     | CI build             |
| -------- | ------------------------------------------------------------- | -------------------- |
| Linux    | GCC 13.3.0                                                    | DEB, on Ubuntu 24.04 |
| Windows  | MSVC 19.52 (Visual Studio 2026)                               | Windows              |
| macOS    | Apple clang 21.0.0 (Xcode 26.5), deployment target macOS 13.0 | macOS                |

### `std::from_chars`

| Standard library                           | Integer overloads                                                                       | Floating-point overloads                                                                                |
| ------------------------------------------ | --------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------- |
| libc++ (macOS 27.2 SDK, Xcode 27.2)        | Header-only, no availability attribute                                                  | `_LIBCPP_AVAILABILITY_FROM_CHARS_FLOATING_POINT`, introduced in LLVM 20, so not available at macOS 13.0 |
| libc++ 16.0.6 (macOS 14.2 SDK, Xcode 15.2) | Header-only (`inline _LIBCPP_HIDE_FROM_ABI` in `<charconv>`), no availability attribute | Not implemented                                                                                         |
| libstdc++                                  | Since GCC 8, header-only                                                                | Since GCC 11, in `libstdc++.so`                                                                         |
| MSVC STL                                   | Since Visual Studio 2017 15.7, header-only                                              | Since Visual Studio 2017 15.8                                                                           |

The integer overloads are templates in the headers of all three libraries, so a plugin that builds
also runs. Built for macOS 13.0 with Xcode 27.2 and with Xcode 15.2 (Apple clang 15.0.0), for arm64
and x86_64, code that used them imported no `from_chars`, `to_chars` or `itoa` symbol from the
system library, and ran on macOS 13.6 (22G120) on arm64. The x86_64 slice was not run, and the SDK
of Xcode 26.5, which CI builds with, was not checked.

The plugin needs no `std::from_chars` at all. `PluginGlobal::SemVer` in
`src/PluginGlobal/SemVer.hpp` accumulates each version number while it scans the digits, as a
`constexpr` parser, and a version number of at most 18 digits always fits in a `long long`
(SP-01021).

### `PluginGlobal::SemVer` as a constant expression

`src/PluginGlobal/PluginVersion.hpp` parses `PLUGIN_VERSION` and compares versions in
`static_assert`s, so every build of the plugin evaluates `SemVer` as a constant expression.
SP-01021.11 parses and compares every version of SP-01021.8 in a `static_assert`, which only the
builds with the tests evaluate. The compilers of the CI builds accept both wherever they compile
them:

| Compiler                        | Build                | `PluginVersion.hpp` | SP-01021.11 |
| ------------------------------- | -------------------- | ------------------- | ----------- |
| GCC 13.3.0                      | DEB, on Ubuntu 24.04 | Accepted            | Not built   |
| GCC 14.2.0                      | Debian 13            | Accepted            | Accepted    |
| GCC 15.2.0                      | Ubuntu 26.04         | Accepted            | Accepted    |
| GCC 16.2.1                      | Arch Linux           | Accepted            | Accepted    |
| GCC 16.2.1                      | RPM, on Fedora 44    | Accepted            | Not built   |
| MSVC 19.52 (Visual Studio 2026) | Windows              | Accepted            | Not built   |
| Apple clang 21.0.0              | macOS                | Accepted            | Accepted    |

### `std::jthread`

| Standard library                           | `std::jthread` and `<stop_token>`                                                                                                                                                            |
| ------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| libc++ 22.1 (macOS 27.2 SDK, Xcode 27.2)   | Available. A program built for macOS 13.0 imports only `std::thread`, `sleep_for` and the atomic wait functions from the system libc++, and it ran correctly on macOS 13.6 (22G120) on arm64 |
| libc++ 16.0.6 (macOS 14.2 SDK, Xcode 15.2) | Missing: there is no `<stop_token>`, and `std::jthread` does not compile                                                                                                                     |
| libc++ of Xcode 26.5, which CI uses        | Not checked                                                                                                                                                                                  |

Whether `std::jthread` exists depends on the toolchain, not on the macOS release. The fetch of the
latest version runs once per session on a `std::thread` in `src/PluginGlobal/PluginLoader.cpp`,
which `pluginloader_unload` joins (Requirement 5).

### `PluginLocale`

`src/PluginLocale` uses `std::atomic<const BaseLocale *>`, a `constexpr` table and
`std::string_view` comparisons, all of them header-only. It builds without a warning with
AppleClang for macOS 13.0 and with MSVC under `/W4 /WX`. Its imports from the system library have
not been checked.

## Rejected alternatives

- The floating-point overloads of `std::from_chars`: macOS 13.0 does not provide them at run time
  (Requirement 4).
- `std::jthread`, with a vendored implementation such as `josuttis::jthread` where the toolchain
  lacks it: the plugin only needs a thread that it joins, never `std::stop_token`, and
  `std::thread` with an explicit join does that on every toolchain without a copy to maintain.

## Verified by

- The macOS builds in CI compile with deployment target 13.0.
- SP-01021 covers the parsing of versions.
