---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00003: Published techniques, as published

## Principle

Image processing such as blurring and mask refinement uses published, well-known techniques in the
form they were published, without novel variations, except for the one variation that requirement 6
records with its grounds.

## Rationale

A published technique comes with prior art and known properties, and its behavior can be checked
against its description. A variation would need its own verification and has neither.

## Requirements

1. The blur is Dual filtering as presented by Marius Bjørge, "Bandwidth-Efficient Rendering",
   SIGGRAPH 2015. It uses the 5-tap downsample and 8-tap upsample with the weights and sample
   positions of the slides. halfpixel is half a texel of the lower resolution of each pass, as the
   slide figure shows. The two finest upsample passes are replaced as requirement 6 states.
2. Pyramid levels halve the size of the level above, rounded up, and are at least 1 x 1.
3. Varying the blur per pixel blends adjacent pyramid levels, as mipmap-based depth-of-field
   rendering does, except between the frame and level 2 as requirement 6 states.
4. Mask refinement, unless `v2_RefineMaskEnabled` turns it off (SP-03002), is one of two, chosen
   by `v2_MaskRefinementMethod` (SP-00011):
    - The 5 x 5 average, the default: it thresholds the probability and averages a 5 x 5 window
      without counting padding, as ONNX AveragePool with `count_include_pad = 0`. A pixel is in the
      foreground where the average, sampled bilinearly, is at least the mask threshold of SP-03002.
    - The guided filter of Kaiming He, Jian Sun and Xiaoou Tang, "Guided Image Filtering", TPAMI
      2013, in the fast form of Algorithm 2 of Kaiming He and Jian Sun, "Fast Guided Filter", 2015
      (<https://arxiv.org/abs/1505.00996>), which also states the guided filter it speeds up.
      The guide is the Rec. 709 luma of the frame as it is encoded, and the input is the probability
      thresholded at 0.5. The means are taken at a quarter of the frame size, rounded up, by a box
      filter of radius 4 texels that divides by the number of texels inside the image, with eps
      10^-4. The means of a and b are magnified bilinearly, and a pixel is in the foreground where
      the output, clamped to [0, 1], is at least the mask threshold of SP-03002. The outline of the
      probability is pulled to an edge of the frame up to 5 pixels away, a texel of the probability
      of a 1280 x 720 frame: the coarse mask already places the outline, and a wider window costs
      time on every frame.
5. Where a published description is ambiguous, the reading is settled by checking the result's
   properties (SP-01002) and recorded in the code.
6. The one variation: the upsampling stops at pyramid level 2, as SP-00004 requirement 7
   specifies. Each upsample pass writes a quarter of the pixels of the one above it, so the
   two finest are most of the upsampling. Measured on Apple silicon, skipping them saved about 38%
   of the compositor's GPU time at 3840 x 2160, and stopping deeper saved under 5% more. On the
   portrait test image the result differs from the full upsampling by at most 3 in the 99th
   percentile at strength 8 and above, and a light blur comes out lighter. The variation is
   checked through the cases of the blur, SP-03004 and SP-03005.

## Verified by

- SP-01002: Dual filter kernel
- SP-03002: Mask refinement
- SP-03004: Blur strength
- SP-03005: Blur focus ratio
