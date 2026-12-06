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
network on every frame as OBS pixel shaders and draws the frame with the background removed or
blurred, all on the GPU through libobs.

## Rationale

A pipeline that runs as OBS shaders works wherever OBS Studio renders, with no inference runtime to
ship or to match to the platform, and without reading frames back to the CPU. MediaPipe Selfie
Segmenter (landscape) is small enough to run this way on every frame at the frame rate of a
software renderer, and its output is good enough for a person in front of a camera.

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
5. On each frame the pipeline renders the filter's target, scales it to the 256 x 144 input of the
   network, and evaluates the network into a 256 x 144 foreground probability.

### Drawing

6. The probability is refined at its own size, sampled at the size of the target, and decides
   whether each pixel is in the foreground, as `MaskCompositor` does (SP-00003).
7. With `v2_BlurBg` false, the background is transparent and the foreground is drawn as it is. With
   `v2_BlurBg` true, the whole frame is drawn with the focal blur of SP-00004, its transparency
   blurred along with it, so that an opaque source stays opaque (SP-00004 requirement 4).
8. Nothing is read back to the CPU. After a failure of the GPU, or while the target's size differs
   from the one the pipeline was created for, the pipeline draws nothing (SP-00001).

## Verified by

- SP-01006: Output size
- SP-01014: Unknown pipeline
- SP-03002: Mask refinement
- SP-03003: MediaPipe Selfie Segmenter inference
- SP-03004: Blur strength
- SP-03005: Blur focus ratio
