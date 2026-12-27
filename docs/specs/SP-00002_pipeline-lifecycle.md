---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00002: Pipeline lifecycle

## Principle

A rendering pipeline is created for one fixed combination of the selected pipeline and the size of
the filter's target, and is recreated whenever either of them changes. The filter does not change
the size: its output always has the size of the target.

## Rationale

Fixing the sizes at creation keeps every GPU resource of a pipeline the right size for its whole
life. A filter that keeps the size has no size of its own to report: libobs reports the size of a
filter without `get_width` and `get_height` by following its target. Reporting a size of its own
would make the filter's size depend on a pipeline that exists only after the filter is drawn, while
a scene does not draw a source whose size is 0.

## Requirements

1. The filter decides in `video_tick` whether to recreate the pipeline, and creates or destroys it
   inside the graphics context.
2. The pipeline is recreated when the pipeline selection or the target's size changes, a
   successful settings update follows a failed settings update (SP-00031), or when
   a pipeline that crashed for lack of a replacement image can resume with an image or with
   replacement turned off (Requirement 10, SP-00010). Changing the image or replacement
   settings does not recreate a working pipeline. A selection that yields no pipeline, such as
   an unknown pipeline ID, is not tried again until the selection or size changes. A pipeline
   whose constructor throws stops the filter (Requirement 8).
3. The target's size is its base size, `obs_source_get_base_width/height(target)`. It reflects
   any size-changing filter before this one. `obs_source_get_width/height` of the parent source
   would return the size of its first filter, possibly this filter, under the parent's filter
   mutex. The filter reads the size in `video_render` while its parent is showing, and the next
   `video_tick` creates the pipeline for it. The first frame after the filter is created draws
   nothing. The frame in which the size changes is still passed to the pipeline of the old size,
   which draws nothing for it (SP-00031), a transient state that is kept for simpler control.
4. The filter implements neither `get_width` nor `get_height`, so that libobs reports the size of
   its target, with or without a pipeline. Without a pipeline the filter draws nothing at that size
   (SP-00031).
5. The filter creates no pipeline while its parent is not showing. A disabled filter keeps its
   pipeline as a hot standby and keeps it current. Enabling a filter with a working pipeline must
   draw at once without recreating anything. libobs does not render a disabled filter, so it
   keeps the pipeline current with the selection and the settings, and follows a size change once
   it is rendered again.
6. Effects are compiled once and shared by all pipelines and filters. `gs_effect_create` with a
   name never frees the effect and never reuses one, so a pipeline does not create its own.
7. The frame is processed and drawn at the target's size. There is no setting that makes the
   output smaller: a source shown small is scaled by OBS after the filter.
8. A pipeline throws from its constructor only on an unrecoverable creation failure, such as
   an effect that does not compile. The filter logs it and creates no pipeline again for the rest of
   its life, so it draws nothing (SP-00031). `std::bad_alloc` stops it the same way but is
   not logged. A failure that the user can fix, such as an unknown pipeline ID or a background
   image that cannot be loaded, throws nothing.
9. A frame is processed once. OBS calls `video_render` once for every view that shows the source,
   so the program output and each preview draw the same frame again. The filter starts each frame
   at the top of `video_tick`, before the checks of Requirements 1 and 5, so also while its parent
   is not showing: the parent may become shown in its own `video_tick` later in the same frame. A
   pipeline created in `video_tick` starts with its frame started. The MediaPipe pipeline
   processes the frame in the first `video_render` after the start: it renders the target, infers
   the mask or keeps the last one as the inference gate decides (SP-00023), and prepares the
   composite, and every later `video_render` of that frame draws the
   same composite. A `video_render` that draws nothing because the target's size differs
   (Requirement 3) leaves the frame unprocessed. The null pipeline has nothing to process per
   frame.
10. A pipeline that was created successfully becomes `crashed` if it encounters an unrecoverable
    failure while rendering, such as an unrecoverable GPU failure, or if it requires a replacement
    image and the filter holds none (SP-00010). The crashed instance draws
    nothing for the rest of its life (SP-00031). The filter resumes drawing only after it
    successfully creates a replacement under the recreation rules of Requirement 2 and that
    replacement can draw. If the replacement's constructor throws, Requirement 8 applies.

## Verified by

- SP-01006: Output size
- SP-01007: Odd source size
- SP-01008: Preceding scale filter
- SP-01009: Preceding crop filter
- SP-01010: Following filter
- SP-01011: Target resized at runtime
- SP-01012: Disabled filter
- SP-01013: Shown outside the program output
- SP-01022: Background image
- SP-01024: Once per video frame
- SP-01027: Background replacement settings
- SP-01028: Null pipeline
- SP-01029: Pipeline creation failure
- SP-01035: Pipeline selection and recreation
- SP-02001: Preview only
- SP-02003.4: A missing replacement image stops drawing until recreation
- SP-03001: Rendering does not stall

SP-01029 checks Requirement 8 through a target wider than any GPU texture, whose texture the
MediaPipe pipeline fails to create, a `std::exception`. It runs on OpenGL in CI and on Direct3D 11
on Windows machines outside CI (SP-00007), and not on Metal, which aborts the process in its
validation of the texture descriptor. An effect that does not compile, a layer that is wired wrongly
and `std::bad_alloc` stop the filter the same way, but only a broken build or an exhausted system
causes them, which no test can bring about without changing the code under test. Review checks them.
