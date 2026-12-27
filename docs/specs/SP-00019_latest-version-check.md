---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00019: The latest version is checked, never installed

## Principle

When update checks are enabled, the plugin fetches the version number of its latest release once per
session and tells the user in the filter's properties whether a newer version exists. It never
downloads or installs anything. The check runs off the OBS startup path. On unload the plugin
waits for any running check before releasing its resources.

## Rationale

Users install the plugin by hand and do not see releases otherwise, so a quiet notice in the place
they already look helps them stay current. Fetching anything more than a version number, or acting
on it, would make the plugin a software updater, with the security and trust that comes with it.

## Requirements

### When

1. The plugin fetches only when it is built with `ENABLE_UPDATE_CHECKER` (SP-00017) and `update.ini`
   is valid with `check_for_updates` true (SP-00018), and at most once per session, at the times
   SP-00018 gives.
2. The fetch runs on a thread of its own. Starting it never throws; a fetch that cannot be started
   is skipped and logged, except on `std::bad_alloc`, which is not logged (SP-00031).

### How

3. The plugin requests `https://royshil.github.io/obs-backgroundremoval/metadata/latest-version.txt`
   with the user agent `obs-backgroundremoval/<version>`, follows redirects, and gives up after 10
   seconds.
4. The response counts only with an HTTP status of 2xx and a body of at most 1024 bytes. Spaces,
   tabs, carriage returns and line feeds at its end are ignored, and the rest is parsed whole as a
   semantic version (SP-01021).
5. On any failure the plugin logs a warning and keeps no version. It does not try again in the
   session, including when starting the fetch thread fails. A `std::bad_alloc` is not logged
   (SP-00031).
6. The fetched version is kept in memory only, never in `update.ini`.
7. The fetch thread calls `curl_global_init` and `curl_global_cleanup` itself, while OBS runs
   other threads. libcurl allows that only where `curl_global_init` is thread-safe: from 7.84.0,
   in a libcurl built with atomics or SRWLOCK, which `curl_version_info` reports as the
   `threadsafe` feature. Builds must use a libcurl with this feature. The build checks the
   libcurl version where CMake discovers the dependency, and the DEB package depends on
   libcurl 7.84.0 or later. The plugin relies on the supplied libcurl build for thread safety.

### What the user sees

8. The header of the filter's properties shows the name and the version of the plugin, linked to the
   releases page. Once a version has been fetched, it adds "New Version Available!" when the
   version of the plugin is a semantic version lower than the fetched one by the precedence of
   SP-01021, and "Up to Date" when it is equal or higher. While the two cannot be ordered, as
   before a version has been fetched, it adds nothing.
9. The plugin logs `Fetching the latest version` when it starts a fetch.

## Findings

### libcurl of the supported platforms

Each of them provides libcurl 7.84.0 or later. libcurl adds the `threadsafe` feature when
`GLOBAL_INIT_IS_THREADSAFE` is defined, which it is with C11 atomics, as GCC provides on every
supported Linux, or with SRWLOCK on Windows. The versions are:

| Platform                       | libcurl                                       |
| ------------------------------ | --------------------------------------------- |
| Ubuntu 24.04                   | 8.5.0 (`libcurl4t64` 8.5.0-2ubuntu10.16)      |
| Ubuntu 26.04                   | 8.18.0 (`libcurl4t64` 8.18.0-1ubuntu2.8)      |
| Debian 13                      | 8.14.1 (`libcurl4t64` 8.14.1-2+deb13u7)       |
| Fedora 44                      | 8.18.0 (`libcurl` 8.18.0-17.fc44)             |
| Arch Linux                     | 8.24.0 (`curl` 8.24.0-1)                      |
| Flatpak, freedesktop SDK 24.08 | 8.15.0                                        |
| Flatpak, freedesktop SDK 25.08 | 8.24.0                                        |
| Windows, obs-deps of OBS 30.2  | 8.7.1 (`vendor/obs-deps/update-obs-deps.ps1`) |

The libcurl of macOS is not listed: its run-time version on macOS 13 has not been checked.

## Verified by

- SP-01021: Semantic version
- SP-01034: Startup decision, for when a fetch is made
- SP-02002: Startup dialog, for a fetch that OBS Studio starts

The request, the notice and the libcurl of Requirement 7 are checked by reading the code: the
build refuses a libcurl older than 7.84.0 in `find_package` and with an `#error`.
