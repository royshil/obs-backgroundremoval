---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00010: The background image

## Principle

The filter can replace the background with an image that the user chooses. The MediaPipe pipeline
keeps the person from the source and draws the image behind them (SP-00009). The filter loads the
image itself, apart from any pipeline, on a thread of its own, and loads it again when the file
changes. The image covers the output.

The background image pipeline draws the same image alone, in place of the whole frame, with no
segmentation. It serves the cases that check the filter itself, such as its size and its lifecycle,
without a model, and is listed in the Pipeline property as "Background Image Only".

## Rationale

A background image is a way of drawing the background, as the blur is, not a model: it applies to
whatever pipeline finds the person. So it is a setting of its own beside the blur, and the image
belongs to the filter rather than to a pipeline. A new image then changes what the pipeline draws
without recreating the network, and a new size of the target or a new pipeline does not decode the
image again.

Decoding a photograph takes far longer than a frame. On the graphics thread it would stop every
source of OBS Studio for that time, so it runs on a thread of its own, and only the texture is
created on the graphics thread, which is quick. Users edit the image while they stream, so the
filter follows the file as the OBS Studio image source does, by its modification time.

An image rarely has the shape of the output, and a camera frame has no margin to leave empty: the
image covers the output, as the virtual backgrounds of video calls do. A user who wants another
framing prepares the image to the shape of the output.

The background image pipeline draws no person. It ships with the plugin rather than only with the
tests, so that the cases go through the same module and the same pipeline selection as users do,
and so that scenes that select it keep working. With it, the cases of the filter's size
and lifecycle run fast and draw the same on every backend: with the MediaPipe pipeline they wait
for inference on every frame, take minutes on a slow or virtualized GPU, and fail with a fault of
the model on one backend. Of those cases, only SP-01022 uses it so far; SP-01006 to SP-01015 and
SP-03001 still run the MediaPipe pipeline.

## Requirements

### Settings

1. `v2_ReplaceBg`, false by default, replaces the background with the image. It is the checkbox of
   the checkable group "Replace Background", which holds the path property of the image.
2. The image is the file in `v2_BgImagePath`, empty by default, chosen with a path property
   that accepts the image formats of the OBS Studio image source.
3. The filter loads the image only while something draws it: while `v2_ReplaceBg` is true, or while
   the background image pipeline is selected. Otherwise it holds no image.
4. A change of the image or of `v2_ReplaceBg` never recreates the pipeline (SP-00002).

### Loading

5. The image is decoded with `gs_create_texture_file_data2()` and the alpha mode
   `GS_IMAGE_ALPHA_PREMULTIPLY` on a `std::thread` of its own (SP-00012), which initializes COM on
   Windows, where libobs decodes JPEG XR with WIC. The `gs_image_file4` functions are not used: OBS
   Studio 33 does not export them.
6. The first `video_tick` after the decoding has finished creates the texture inside the graphics
   context, and the texture is destroyed inside the graphics context.
7. A new path drops the image that was loaded at once, and nothing is drawn as the image until the
   new one is loaded. A path that changes while a decoding is in progress lets that decoding finish,
   drops its result, and decodes the new path after it.
8. Once a second, `video_tick` compares the modification time of the file with the one it had when
   its decoding started, and decodes the file again when they differ. The image that was loaded
   stays until the new one is loaded, and stays when the new one cannot be decoded.
9. An animated image shows its first frame only.
10. When the image is drawn with an empty path, or the file of a new path cannot be decoded, the
    filter logs a warning and holds no image. It does not try again until the path or the modification time of the file changes. A
    missing image is the user's to fix, not a failure of the pipeline, so it throws no exception
    (SP-00002).
11. Destroying the filter waits for a decoding in progress.

### Drawing

12. The image covers the output: it is scaled by the same factor in both directions until it fills
    the output, centered, and what extends beyond the output is cut off.
13. The image is sampled linearly and decoded from sRGB, as the OBS Studio image source draws it, so
    that its colors match the image source. Its alpha is kept.
14. While the filter holds no image, nothing is drawn as the image: the MediaPipe pipeline removes
    the background (SP-00001), and the background image pipeline draws nothing.

### The background image pipeline

15. The pipeline is selected by `v2_PipelineId` set to 5321216 (SP-00008), and is listed in the
    Pipeline property as "Background Image Only". Auto never selects it.
16. The plugin logs `Creating the background image pipeline (<width>x<height>)` with the target's
    size each time it creates the pipeline (SP-00002).
17. It draws the image at the size of the target and nothing of the source. The blur settings and
    `v2_ReplaceBg` have no effect on it.

## Known limits

- The modification time is compared in whole seconds, so a change in the same second as the
  decoding before it is not picked up until the file changes again.
- The modification time is read on the graphics thread, in `video_tick`, as the OBS Studio image
  source reads it, so a file on a share that does not answer holds up the frame while it is read.
- An image much larger than the output is sampled bilinearly, without mipmaps, so its fine detail
  can alias.

## Rejected alternatives

- A setting to fit the image inside the output or to stretch it: fitting leaves margins that a
  camera frame cannot show, stretching distorts the image, and both add a choice that preparing the
  image settles.
- Replacing the background whenever a path is chosen, with no setting of its own: the replacement
  could not be turned off without losing the path.
- A pipeline ID of its own for the replacement: it would be a copy of the MediaPipe pipeline for
  each way of drawing the background.
- Loading the image in the pipeline and recreating the pipeline for a new image: it recreates the
  network for each image, and decodes the image again for each new size of the target.
- Decoding the image on the graphics thread: a large image holds up every source for several
  frames.

## Verified by

- SP-01022: Background image pipeline
- SP-01027: Background replacement settings
- SP-03008: Background replacement
