---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00009: The MediaPipe pipeline, which Auto selects

## Principle

Auto, the default pipeline, selects the MediaPipe Selfie Segmenter (landscape) pipeline. It runs the
network as OBS pixel shaders on the frames that the inference gate requests (SP-00023), and draws
every frame with the background removed, replaced with an image or blurred, on the GPU through
libobs. Only the model input is read back to the CPU, for the gate.

## Rationale

A pipeline that runs as OBS shaders works wherever OBS Studio renders, with no inference runtime to
ship or to match to the platform. MediaPipe Selfie Segmenter (landscape) is small enough to run this
way on every frame at the frame rate of a software renderer, which it must while the person moves,
and its output is good enough for a person in front of a camera. The gate saves the network on the
frames that barely change; it reads back only the small model input, one frame late, so that the
copy does not hold up the frame being drawn.

## Requirements

### Selection

1. `v2_PipelineId` 0, Auto, and the pipeline ID 5318912 (SP-00008) select this pipeline. It is
   listed in the Pipeline property as "MediaPipe (Landscape) - Default GPU". A later release may
   make Auto select another pipeline; a scene that needs this one selects it by its ID.
2. The plugin logs `Creating the MediaPipe (Landscape) shader pipeline (<width>x<height>)` with the
   target's size each time it creates the pipeline (SP-00002).

### Network

3. The network is `onnx-community/mediapipe_selfie_segmentation_landscape` at the revision pinned in
   `Models/MediaPipeLandscape/Shader/README.md`. Its weights are generated from that model, kept
   exactly as IEEE half floats, and stored in one RGBA16F texture per layer.
4. Each layer is a technique of its own, written by hand in the effect, so that the network needs no
   code that interprets a model at run time. The two 1x1 layers of a channel gate whose means have at
   most 24 slices are one technique together, and so are the column sums and the row means of a
   ReduceMean over at most 144 texels per slice, because every pass costs a fixed time of its own.
5. On each frame the pipeline renders the filter's target and scales it to the 256 x 144 input of
   the network, stored as 8-bit BGRA. On the frames that the gate requests, and on the first frame
   of each stream of the gate, it evaluates the network into a 256 x 144 foreground probability;
   on the others it keeps the probability of the last frame on which the network ran (SP-00023).

### Drawing

6. The probability is refined at its own size, sampled at the size of the target, and decides
   whether each pixel is in the foreground, as `MPLSCompositor` does (SP-00003).
7. With `v2_ReplaceBg` true and an image loaded (SP-00010), the frame is composited over the image
   where it is the foreground, premultiplied and in linear space, and the composite takes the place
   of the frame in what follows.
8. With `v2_BlurBg` false, the background of the frame is transparent and the foreground is drawn
   as it is, or the composite is drawn as it is. With `v2_BlurBg` true, the whole frame or composite
   is drawn with the focal blur of SP-00004, its transparency blurred along with it, so that an
   opaque source stays opaque (SP-00004 requirement 4).
9. Only the model input is read back to the CPU, through a staging surface mapped in the next
   `video_tick`, for the gate (SP-00023). The frame, the probability and the composite are not.
   After a failure of the GPU, or while the target's size differs from the one the pipeline was
   created for, the pipeline draws nothing (SP-00001).

## Verified by

- SP-01006: Output size
- SP-01014: Unknown pipeline
- SP-03002: Mask refinement
- SP-03003: MediaPipe Selfie Segmenter inference
- SP-03004: Blur strength
- SP-03005: Blur focus ratio
- SP-03008: Background replacement
