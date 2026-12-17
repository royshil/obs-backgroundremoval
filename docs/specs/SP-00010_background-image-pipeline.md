---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00010: The background image pipeline

## Principle

The background image pipeline draws an image that the user chooses in place of the whole frame, at
the size of the filter's target. It runs no segmentation and keeps nothing of the source.

It is the first step toward replacing the background with an image, where a later pipeline will
keep the person from the source and draw the image behind them. Until then it also lets the cases
that check the filter itself, such as its size and its lifecycle, run without a model. Of those
cases, only SP-01022 uses it so far; SP-01006 to SP-01015 and SP-03001 still run the MediaPipe
pipeline.

## Rationale

The cases of the filter's size and lifecycle need a pipeline, but not segmentation. With the
MediaPipe pipeline they wait for inference on every frame and fail with it: on a slow or
virtualized GPU they take minutes, and a fault of one graphics backend in the model fails cases
that are not about the model. A pipeline that only draws an image is fast and draws the same on
every backend.

The pipeline ships with the plugin rather than only with the tests, so that the cases go through
the same module and the same pipeline selection as users do. Loading, fitting and drawing the
image is also the part of background replacement that does not depend on the mask.

The filter loads the image itself, apart from the pipeline, so that a new image does not recreate
the pipeline, and a new size of the target or a new pipeline does not decode the image again.
Decoding a photograph takes far longer than a frame. On the graphics thread it would stop every
source of OBS Studio for that time, so it runs on a thread of its own, and only the texture is
created on the graphics thread, which is quick. Users edit the image while they stream, so the
filter follows the file as the OBS Studio image source does, by its modification time.

## Requirements

### Selection

1. The pipeline is selected by `v2_PipelineId` set to 5321216 (SP-00008), and is listed in the
   Pipeline property as "Background Image Only". Auto never selects it.
2. The image is the file in the setting `v2_BackgroundImagePath`, empty by default, chosen with a
   path property that accepts the image formats of the OBS Studio image source.
3. The filter loads the image only while the pipeline is selected. A change of the image never
   recreates the pipeline (SP-00002).

### Loading

4. The image is decoded with `gs_create_texture_file_data2()` and the alpha mode
   `GS_IMAGE_ALPHA_PREMULTIPLY` on a `std::thread` of its own (SP-00012), which initializes COM on
   Windows, where libobs decodes JPEG XR with WIC. The `gs_image_file4` functions are not used: OBS
   Studio 33 does not export them.
5. The first `video_tick` after the decoding has finished creates the texture inside the graphics
   context, and the texture is destroyed inside the graphics context.
6. A new path drops the image that was loaded at once, and nothing is drawn until the new one is
   loaded. A path that changes while a decoding is in progress lets that decoding finish, drops its
   result, and decodes the new path after it.
7. Once a second, `video_tick` compares the modification time of the file with the one it had when
   its decoding started, and decodes the file again when they differ. The image that was loaded
   stays until the new one is loaded, and stays when the new one cannot be decoded.
8. An animated image shows its first frame only.
9. When the setting is empty or the image of a new path cannot be loaded, the pipeline is still created and
   draws nothing (SP-00001). The filter logs a warning and does not try again until the path or the
   modification time of the file changes. A missing image is the user's to fix, not a failure of
   the pipeline, so it throws no exception (SP-00002).
10. Destroying the filter waits for a decoding in progress.

### Drawing

11. The output has the size of the target (SP-00002).
12. The image covers the output: it is scaled by the same factor in both directions until it fills
    the output, centered, and what extends beyond the output is cut off.
13. The image is drawn as the OBS Studio image source draws it, sampled linearly and with sRGB
    decoding and encoding, so that its colors match the image source. Its alpha is kept.
14. The blur settings are accepted and have no effect.

## Known limits

- The modification time is compared in whole seconds, so a change in the same second as the
  decoding before it is not picked up until the file changes again.

## Open questions

- Whether "Background Image Only" is the name to show.
- Whether the image should cover the output, as here, or be stretched or fitted inside it.

## Rejected alternatives

- Loading the image in the pipeline and recreating the pipeline for a new image: it decodes the
  image again for each new size of the target.
- Decoding the image on the graphics thread: a large image holds up every source for several
  frames.

## Verified by

- SP-01022: Background image pipeline
