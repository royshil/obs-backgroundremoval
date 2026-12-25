---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
---

# SP-03000: Plugin performance test cases

## Purpose

Performance test cases pin down how well the plugin does its work, in two kinds:

- **Speed** cases pin down how fast the plugin must render for OBS Studio to keep its frame rate:
  that changing settings or adding filters does not stall the video thread of libobs, and other
  limits on real elapsed time. Tests of frame cadence or rendering continuity belong here.
- **Quality** cases pin down how good the output of the filter is: the mask, the inference and the
  blur, checked pixel by pixel against references, models and tolerances.

Behavior that a program can check without regard to speed or quality, such as settings, filter
chains, sizes, and log lines, belongs to the unit test cases of SP-01000, not here. Those cases run
on every platform, so that each build shows the plugin working in libobs there.

## How they are tested

The cases are tested with doctest, the same way as the unit test cases: libobs is started headless,
and the plugin and the OBS Studio modules the cases use are loaded. A test names the case it
implements by its tag, such as `SP-03001.1`, so that each scenario maps to a test case.

CTest labels the speed and quality cases `qa`, following [SP-00030](SP-00030_test-execution-labels.md).

The speed cases need a hardware GPU. CI runners render in software and cannot maintain the frame
rate, so the speed cases also carry `no-ci` and run manually on a machine with a hardware GPU.

The quality of the output depends on the shaders and on the graphics backend of libobs, not on the
platform, so CI checks it once for each backend that it can run:

- OpenGL in a job of its own on the GitHub-hosted `ubuntu-26.04` runner, directly on the runner and
  not in a container, with libobs and OBS Studio from Ubuntu.
- Metal in the macOS package workflow for builds that enable tests. SP-03002 is not run
  there: its tests create a graphics context without starting libobs, which the Metal backend
  cannot do.

The other jobs of CI leave the quality cases out.

## What to write

- Cases as Gherkin, as `SP-03xxx_case-title.feature`, one feature per unit or topic.
- Start the case title in the file name with an abbreviation of what the case covers, such as
  `bgrm` for the Background Removal filter (`SP-03001_bgrm-rendering-does-not-stall.feature`). The
  abbreviations are used in spec file names only.
- Tag the feature with its number (`@SP-03xxx`) and each scenario with a sub-number
  (`@SP-03xxx.1`).
- Limits stated exactly, such as a number of skipped frames or a tolerance on pixel values, so that
  a doctest assertion can check them. Settings are named by their keys, such as `"v2_PipelineId"`.
- The design principle a case verifies, if any.

The speed cases hold on all platforms with a hardware GPU. The quality cases hold on all platforms,
though CI checks them only where described above; platform-specific ways to run them belong to the
tests, not here.
