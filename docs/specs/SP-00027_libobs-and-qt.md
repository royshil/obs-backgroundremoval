---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00027: Where the production build takes libobs and Qt from

## Principle

This is the policy of the production build: the plugin module that users install, as CI releases
it or as a distribution or Nix packages it. The tests are not governed by it.

On Windows the plugin is built against the libobs, obs-frontend-api and Qt of the oldest supported
OBS Studio, which the repository carries. On macOS it is built against them too, unless the system
provides its own as CMake packages, as Nix does, which then take precedence. On Linux it is built
against those of the system only. Use libobs and Qt from the same dependency set. Each platform has a
recommended lower bound for their versions, which the build does not check: a build against older
ones is at the risk of whoever makes it.

## Rationale

A plugin runs inside OBS Studio and shares its libobs and Qt. The releases of OBS Studio for Windows
and macOS ship no development packages, so the plugin is built there against the oldest supported
OBS Studio, and one build then runs on that release and every newer one. Nix provides OBS Studio and
its CMake packages also on macOS, and a plugin for it has to be built against them; on Windows no
such system exists. Linux distributions ship OBS Studio with its development packages, and a plugin
has to fit the OBS Studio of the distribution. Qt cannot be mixed: a process that loads two copies
of Qt breaks, so libobs and Qt are never taken from different places. A build against the packages
of the system also needs no network, which a sandboxed build such as Nix does not have. The lower
bounds are only recommended because the person who builds for a system knows which OBS Studio
loads the plugin there; a check would turn away builds that may well work. The build takes no option
to choose among these: it looks them up as CMake naturally does, so that the setup OBS Studio
expects on each platform is chosen by default, and whatever the lookup finds is taken as the
builder's intent.

## Requirements

1. libobs, obs-frontend-api and Qt Widgets come from these places:

    | Platform | libobs and obs-frontend-api                                                                                                                         | Qt                                                                                       |
    | -------- | --------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------- |
    | Windows  | Headers of `vendor/obsproject/obs-studio` and import libraries of `vendor/obs-deps/lib/x64-windows`                                                 | obs-deps 2024-05-08, downloaded by the build                                             |
    | macOS    | The CMake packages of the system when found; otherwise headers of `vendor/obsproject/obs-studio` and stubs of `vendor/obs-deps/lib/universal-macos` | The system's with found packages; otherwise obs-deps 2026-07-15, downloaded by the build |
    | Linux    | The CMake packages of the system                                                                                                                    | The system's                                                                             |

2. The recommended lower bounds are those of the oldest OBS Studio supported on each platform:

    | Platform | OBS Studio | Qt                        |
    | -------- | ---------- | ------------------------- |
    | Windows  | 30.2.3     | That of OBS Studio 30.2.3 |
    | macOS    | 32.2.2     | That of OBS Studio 32.2.2 |
    | Linux    | 30.0.2     | 6.4                       |

    The repository carries exactly these on Windows and macOS. On Linux they are those of Ubuntu
    24.04, the oldest distribution supported, which the DEB package also depends on. `obs_module_ver`
    states the OBS Studio of this table (SP-00014).
3. The build checks none of these versions. It builds against older libobs or Qt as it does against
   newer ones; whether the plugin then works is at the risk of whoever builds it.
4. On macOS, the build looks up `libobs` and `obs-frontend-api` with `find_package`. When both are
   found, it uses them; when neither is found, it uses those of the repository; when only one of
   them is found, the configuration fails. On Windows, the build looks up neither.
5. On Linux, the configuration fails when `libobs` or `obs-frontend-api` is not found.
6. The configuration reports where libobs and obs-frontend-api come from, in words that tell it
   apart from the output of `find_package`: `Using system <package> <version>: <location>` for each
   package found on macOS, or `Using vendored libobs and obs-frontend-api`.
7. The build searches the Qt of obs-deps when it uses the libobs of the repository. With system
   libobs, Qt is found through the normal package search. The builder must supply a matching
   libobs and Qt when using system packages or overriding CMake's package locations.
8. On Windows, the update check links the libcurl of obs-deps (SP-00019).

## Rejected alternatives

- Looking up the packages of the system on Windows too: no system provides them there, and a
  package found by chance, such as an OBS Studio built by the developer, would make a plugin for an
  OBS Studio other than the oldest supported.
- The libobs of the repository on macOS always: Nix provides its own OBS Studio on macOS, and a
  plugin built for another one does not fit it.
- The libobs of the repository on Linux: each distribution builds OBS Studio with its own Qt and
  libraries, and the plugin has to fit them.
- Refusing libobs or Qt older than the lower bounds: it would turn away builds for systems whose
  OBS Studio the person who builds knows better.
- The Qt of obs-deps with the packages of the system: OBS Studio would load two copies of Qt, and a
  sandboxed build cannot download.

## Verified by

The lookup is checked by reading `CMakeLists.txt`. The Windows and macOS jobs of CI build against
the libobs and Qt of the repository and obs-deps. The Ubuntu, Debian, Arch Linux, DEB and RPM jobs
build against the libobs and Qt of their distribution.
