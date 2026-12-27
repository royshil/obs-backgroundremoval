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
image itself, apart from any pipeline, on the graphics thread as the OBS Studio image source does,
and loads it again when the file changes. The image covers the output.

## Rationale

A background image is a way of drawing the background, as the blur is, not a model: it applies to
whatever pipeline finds the person. So it is a setting of its own beside the blur, and the image
belongs to the filter rather than to a pipeline. A new image then changes what the pipeline draws
without recreating the network, and a new size of the target or a new pipeline does not decode the
image again. A pipeline that crashed because it had no usable replacement image is recreated
after an image becomes available or replacement is turned off (SP-00002).

Decoding a photograph takes longer than a frame, and on the graphics thread it holds up every
source of OBS Studio for that time. It happens only when the user chooses an image or the file
changes, and the OBS Studio image source decodes on the same thread for the same reason, so the
filter accepts that pause rather than run a thread of its own: the filter context stays on the
threads of OBS Studio (SP-00026). Users edit the image while they stream, so the filter follows the
file as the image source does, by its modification time.

An image rarely has the shape of the output, and a camera frame has no margin to leave empty: the
image covers the output, as the virtual backgrounds of video calls do. A user who wants another
framing prepares the image to the shape of the output.

## Requirements

### Settings

1. `v2_ReplaceBg`, false by default, replaces the background with the image. It is the checkbox of
   the checkable group "Replace Background", which holds the path property of the image.
2. The image is the file in `v2_BgImagePath`, empty by default, chosen with a path property
   that accepts the image formats of the OBS Studio image source.
3. The filter loads the image only while `v2_ReplaceBg` is true. Otherwise it holds no image.
4. A change of the image or of `v2_ReplaceBg` leaves a working pipeline in place (SP-00002).

### Loading

5. The image is decoded in `video_tick`, on the graphics thread, with
   `gs_create_texture_file_data2()` and the alpha mode `GS_IMAGE_ALPHA_PREMULTIPLY`, with COM
   initialized around it on Windows, where libobs decodes JPEG XR with WIC. The `gs_image_file4`
   functions are not used: OBS Studio 33 does not export them. No thread of the plugin decodes it
   (SP-00026).
6. The texture is created right after the decoding, inside the graphics context, and is destroyed
   inside the graphics context.
7. A new path drops the image that was loaded at once, and the next `video_tick` loads the new one.
8. Once a second, `video_tick` compares the modification time of the file with the one it had when
   it was last loaded, and loads the file again when they differ. The image that was loaded
   stays until the new one is loaded, and stays when the new one cannot be decoded.
9. An animated image shows its first frame only.
10. When `v2_ReplaceBg` is true and the path is empty, the file cannot be decoded, or its texture
    cannot be created, the filter logs a warning. It retains any usable texture from an earlier
    load of the same path. It retries the load when the path or the modification time changes.
    A missing image does not cause a constructor exception (SP-00002).

### Drawing

11. The image covers the output: it is scaled by the same factor in both directions until it fills
    the output, centered, and what extends beyond the output is cut off.
12. The image is sampled linearly and decoded from sRGB, as the OBS Studio image source draws it, so
    that its colors match the image source. Its alpha is kept.
13. While replacement is enabled and the filter holds no usable image, a MediaPipe pipeline is
    `crashed` and draws nothing at any blur strength (SP-00031, SP-00002). When a usable texture
    becomes available or replacement is turned off, the filter recreates that pipeline before
    drawing again. The None pipeline draws nothing regardless of the image (SP-00025).

## Known limits

- Decoding holds up the graphics thread, and so every source of OBS Studio, for the time it takes,
  when an image is chosen and when its file changes. A large photograph can take several frames.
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
- A pipeline that draws the image alone, in place of the whole frame, for the cases that check the
  filter without a model: it hides the person, and the cases check the image where users see it,
  behind the person.
- Loading the image in the pipeline and recreating the pipeline for a new image: it recreates the
  network for each image, and decodes the image again for each new size of the target.
- Decoding the image on a `std::thread` of its own, or on a worker shared by the filters: it gives
  the filter context to a thread that OBS Studio does not manage (SP-00026), to avoid a pause that
  comes only when the image is chosen or its file changes.

## Verified by

- SP-01022: Background image
- SP-01027: Background replacement settings
- SP-01035: Pipeline selection and recreation
- SP-01036: Background image file
- SP-02003.4: A missing replacement image stops drawing until recreation
- SP-03008: Background replacement
