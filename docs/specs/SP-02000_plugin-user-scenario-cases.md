---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
---

# SP-02000: Plugin user scenario cases

## Purpose

User scenario cases describe what a user does with the plugin in the OBS Studio frontend and what
they must see there: the properties dialog, the previews, and other parts of the interface.

Internal behavior such as filter chains and sizes belongs to SP-01000. A user scenario may
check the visible result of a setting from a single rendered output. Detailed image-quality
comparisons and timing measurements belong to SP-03000.

## How they are tested

The cases are tested by driving OBS Studio through the platform's accessibility API, as a user
would: finding and operating windows, dialogs, and controls by their accessible names and roles.
A case that only needs OBS Studio to start can instead be tested by starting it with a prepared
config directory, and reading what it logs and writes there. A case that only checks a setting's
visible output can apply the same setting in libobs and capture a frame without opening the
frontend. A test names the case it implements by its tag, such as `SP-02001.1`.
SP-02001 has no test yet.

## What to write

- Cases as Gherkin, as `SP-02xxx_case-title.feature`, one feature per user-facing topic.
- Start the case title in the file name with an abbreviation of what the case covers, such as
  `bgrm` for the Background Removal filter (`SP-02001_bgrm-preview-only.feature`). The
  abbreviations are used in spec file names only.
- Tag the feature with its number (`@SP-02xxx`) and each scenario with a sub-number
  (`@SP-02xxx.1`).
- The scene and source setup in `Background`, the user's actions in `When`, and observable results
  in `Then`: what is shown, its size, and what OBS logs.
- Actions as a user performs them in the OBS Studio interface, through the names they see, such as
  the Focus ratio setting, so that the test can find them through the accessibility API.
- Results that a test can check without judgment, such as sizes, pixel agreement with a threshold,
  or exact log lines.

The cases hold on all platforms; platform-specific ways to run them belong to the tests, not here.
