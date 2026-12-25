# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-03002
Feature: Mask refinement
  With the 5 x 5 average, the default, the refined mask is the share of the
  foreground in the 5 x 5 window around each texel of the probability, counting
  only texels inside the mask. A texel is foreground when its probability is at
  least 0.5, the threshold the model is trained for; nothing adjusts it.
  With the guided filter, the refined mask is the output of the filter at the
  size of the frame, as SP-00003 requirement 4 defines it.
  A pixel is foreground where the refined mask, sampled bilinearly, is at least
  the mask threshold, v2_MaskThreshold (SP-00011), 0.5 by default. The blur
  follows it too: the refined mask is mapped linearly from [0, threshold] to
  [0, 0.5] and from [threshold, 1] to [0.5, 1] before the blur weighs it.
  When v2_RefineMaskEnabled (SP-00011) is false, the mask is the probability as
  it is: neither refinement nor the mask threshold applies, and a pixel is
  foreground where the probability, sampled bilinearly, is at least 0.5.

  @SP-03002.1 @qa @xvfb
  Scenario: Interior texel
    Given a probability mask where 13 of the 25 texels around an interior texel reach the threshold
    When the mask is refined
    Then the refined value of that texel is 13 / 25
    And the texel is foreground

  @SP-03002.2 @qa @xvfb
  Scenario: Corner texel
    Given a probability mask where 5 of the 9 texels around the top-left corner texel, inside the mask, reach the threshold
    When the mask is refined
    Then the refined value of the corner texel is 5 / 9
    And padding outside the mask is not counted

  @SP-03002.4 @qa @xvfb
  Scenario: Agreement with the reference
    Given the foreground probability of the portrait test image from ONNX Runtime
    When it is refined by the shader and by a NumPy reference of the same definition
    Then the foreground decisions agree on at least 99.5% of the frame's pixels after upscaling to 1280 x 720

  @SP-03002.5 @qa @xvfb
  Scenario: Threshold boundary
    Given a probability mask where 13 of the 25 texels around an interior texel have probability 128 / 255 and the other 12 have 127 / 255
    When the mask is refined
    Then the refined value of that texel is 13 / 25

  @SP-03002.6 @qa @xvfb
  Scenario: Guided filter agreement with the reference
    Given the portrait test image at 256 x 144 and its foreground probability from ONNX Runtime
    When the mask is refined by the guided filter on the GPU and by a C++ reference of the same definition
    Then the outputs differ by at most 2 / 255 on at least 99.5% of the pixels

  @SP-03002.7 @qa @xvfb
  Scenario: Guided filter follows the edges of the frame
    Given a frame that is dark on its left half and bright on its right half
    And a probability that reaches the threshold from 5 pixels left of the middle to the right edge
    When the mask is refined by the guided filter
    Then the output is at least 0.9 on the bright half and below 0.5 on the dark half
    And it is at most 0.1 on the dark quarter farthest from the middle

  @SP-03002.8 @qa @xvfb
  Scenario: Guided filter on a flat frame
    Given a frame of one color and a probability that reaches the threshold on its right half
    When the mask is refined by the guided filter
    Then the output does not decrease from left to right
    And it is about 0.5 at the middle, 0 on the left quarter and 1 on the right quarter

  @SP-03002.9 @qa @xvfb
  Scenario Outline: Mask threshold moves the outline
    Given a 128 x 128 frame and a 64 x 64 probability that reaches the threshold from column 32 to the right edge
    When the mask is refined by the 5 x 5 average and the background is removed at the mask threshold <threshold>
    Then on every row the kept pixels are those of the frame from column <first> to the right edge

    Examples:
      | threshold | first |
      | 0         | 0     |
      | 0.1       | 60    |
      | 0.3       | 62    |
      | 0.5       | 64    |
      | 0.7       | 66    |
      | 0.9       | 68    |
      | 1         | 69    |

  @SP-03002.10 @qa @xvfb
  Scenario: Without refinement the mask is the probability
    Given a probability mask whose texels take every value from 0 to 255
    When the mask is not refined
    Then the mask is the probability, texel for texel

  @SP-03002.11 @qa @xvfb
  Scenario Outline: Blur follows the mask threshold
    Given a frame of black and white squares, and a mask that is <probability> everywhere given to the compositor as the refined mask
    When the background is blurred with the person in focus at the mask threshold <threshold>
    Then the frame is blurred as with a mask of <mapped> at the mask threshold 0.5

    Examples:
      | probability | threshold | mapped |
      | 0.6         | 0.2       | 0.75   |
      | 0.6         | 0.9       | 1/3    |
