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

## Requirements

### Selection

1. The pipeline is selected by `v2_PipelineId` set to 5321216 (SP-00008), and is listed in the
   Pipeline property as "Background Image Only". Auto never selects it.
2. The image is the file in the setting `v2_BackgroundImagePath`, empty by default, chosen with a
   path property that accepts the image formats of the OBS Studio image source.
3. Changing the image recreates the pipeline, as changing the pipeline selection or the target's
   size does (SP-00002).

### Loading

4. The pipeline decodes the image with `gs_create_texture_file_data2()` and the alpha mode
   `GS_IMAGE_ALPHA_PREMULTIPLY` when it is created, and creates its texture from the decoded data
   inside the graphics context. It destroys the texture inside the graphics context when it is
   destroyed. The `gs_image_file4` functions are not used: OBS Studio 33 does not export them.
5. An animated image shows its first frame only.
6. When the setting is empty or the image cannot be loaded, the pipeline is still created and
   draws nothing (SP-00001). It logs a warning and does not try again until the image, the pipeline
   selection or the target's size changes. A missing image is the user's to fix, not a failure of
   the pipeline, so it throws no exception (SP-00002).

### Drawing

7. The output has the size of the target (SP-00002).
8. The image covers the output: it is scaled by the same factor in both directions until it fills
   the output, centered, and what extends beyond the output is cut off.
9. The image is drawn as the OBS Studio image source draws it, sampled linearly and with sRGB
   decoding and encoding, so that its colors match the image source. Its alpha is kept.
10. The blur settings are accepted and have no effect.

## Known limits

- The image is decoded on the graphics thread when the pipeline is created, so a large image can
  delay a few frames.
- A change of the file on disk is not picked up until the setting changes or the pipeline is
  recreated for another reason.

## Open questions

- Whether "Background Image Only" is the name to show.
- Whether the image should cover the output, as here, or be stretched or fitted inside it.

## Verified by

- SP-01022: Background image pipeline
