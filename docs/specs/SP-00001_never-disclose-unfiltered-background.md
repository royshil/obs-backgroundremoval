---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00001: Never disclose the unfiltered background

## Principle

The filter never draws its input unprocessed. Whenever it cannot produce a filtered frame, it draws
nothing.

## Rationale

Users add the filter to hide what is behind them. Falling back to the unfiltered frame, as OBS
filters usually do with `obs_source_skip_video_filter()`, would show exactly what the user meant to
hide, at the moment they are least likely to notice.

## Requirements

1. The filter draws nothing while its parent source is not showing.
2. The filter draws nothing while it has no rendering pipeline, for example before the first one
   is created, after creation failed, or while the selected pipeline is unknown.
3. A rendering pipeline draws nothing after a GPU failure, and while the size of the filter's target
   differs from the size it was created for.
4. When the filter is disabled, OBS bypasses it; this principle does not apply.

## Verified by

- SP-01013: Shown outside the program output
- SP-01014: Unknown pipeline
- SP-01022: Background image pipeline, whose case 7 checks the frame in which the target's size
  changes (Requirement 3)

Not tested: the rest of Requirement 3. No case checks that frame for the MediaPipe pipeline, or a
frame after a GPU failure; SP-01011 checks the output only after the pipeline is recreated. Review
checks it.
