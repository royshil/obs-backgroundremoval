---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
---

# SP-01000: Plugin unit test cases

## Purpose

Unit test cases pin down the behavior of the plugin that a program can check without the OBS
Studio frontend: computations, data conversions, and the filter itself running in libobs, with
sources, filter chains, settings, and sizes. These cases run on every platform, so that each build
shows the plugin working in libobs there.

How good the output of the filter is, pixel by pixel, belongs to the quality cases of SP-03000,
not here.

When checking a change, observe the event or state that shows the change took effect and then
check the output. Use a timeout to bound the wait. A fixed sequence of simulated ticks can
serve as input to a functional test. Checks of real elapsed time or continuity during
rendering belong to QA under [SP-00030](SP-00030_test-execution-labels.md).

Linking libobs does not make a case anything other than a unit test case. The plugin cannot be
separated from OBS, so a category of cases without libobs would carry no meaning.

## How they are tested

The cases are tested with doctest. Cases that need libobs start it headless and load the plugin and
the OBS Studio modules they use. A test names the case it implements by its tag, such as
`SP-01006.1`, so that each scenario maps to a test case.

## Smoke tests

[SP-00030](SP-00030_test-execution-labels.md) defines smoke tests and the labels used to
select them. Unit test cases tagged `@smoke` are also part of the regular test suite.

## What to write

- Cases as Gherkin, as `SP-01xxx_case-title.feature`, one feature per unit or topic.
- Start the case title in the file name with an abbreviation of what the case covers, such as
  `bgrm` for the Background Removal filter (`SP-01006_bgrm-output-size.feature`). The
  abbreviations are used in spec file names only.
- Tag the feature with its number (`@SP-01xxx`) and each scenario with a sub-number
  (`@SP-01xxx.1`).
- Inputs and expected outputs stated exactly, with tolerances where values are numeric, so that a
  doctest assertion can check them. Settings are named by their keys, such as
  `"v2_BlurBg_FocusRatio"`, and log lines are quoted in full.
- The design principle a case verifies, if any.

The cases hold on all platforms; platform-specific ways to run them belong to the tests, not here.
