---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00001: Never disclose the unfiltered background

## Principle

Whenever the filter cannot produce the output requested by its settings, it draws nothing.
With replacement disabled, blur at strength 0 intentionally leaves the input sharp (SP-00004).

## Rationale

Users add the filter to hide what is behind them. Falling back to the unfiltered frame, as OBS
filters usually do with `obs_source_skip_video_filter()`, would show exactly what the user meant to
hide, at the moment they are least likely to notice.

## Requirements

1. The filter draws nothing while its parent source is not showing.
2. The filter draws nothing while it has no rendering pipeline, for example before the first one
   is created, after a creation failure (SP-00002 Requirement 8), or while the selected pipeline
   is unknown.
3. A rendering pipeline draws nothing while it is `crashed` (SP-00002 Requirement 10), including
   when replacement is enabled and it requires an image that the filter does not hold
   (SP-00010). It also draws nothing while the size of the filter's target differs from the size
   it was created for.
4. When the filter is disabled, OBS bypasses it; this principle does not apply.

## Verified by

- SP-01011.2: A pipeline draws nothing at the wrong target size
- SP-01012: Disabled filter
- SP-01013: Shown outside the program output
- SP-01014: Unknown pipeline
- SP-01028: Null pipeline
- SP-01029: Pipeline creation failure
- SP-02003.4: A missing replacement image stops drawing until recreation
- SP-03008.2: Nothing is drawn while there is no replacement image

Not tested under Requirement 3: a frame after the pipeline crashes from a GPU failure.
SP-01011.2 renders the old pipeline directly after a size change. SP-01011.1 checks the
filter output after recreation.
