# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01025
Feature: Inference gate
  The MediaPipe pipeline runs the network on the frames that the inference gate requests, and keeps
  the mask on the others, by SP-00023.

  @SP-01025.7
  Scenario Outline: The budget maps to the tolerance
    Then the tolerance of the budget <budget> is <tolerance>

    Examples:
      | budget | tolerance |
      |      0 |        16 |
      |  0.125 |        12 |
      |   0.25 |         8 |
      |    0.5 |         4 |
      |   0.75 |         2 |
      |      1 |         1 |
      |     -1 |        16 |
      |      2 |         1 |

  Rule: The pipeline uses the inference gate while rendering

    Background:
      Given libobs is started with the plugin and the OBS Studio filters loaded, with a canvas of 30 frames per second
      And a 1280 x 720 image source of the portrait test image, whose frames are all alike
      And the source is shown in the program output, so it is active and showing
      And two Color Correction filters on the source, the first with default settings
      And a MediaPipe pipeline is created for the target of the second filter at 1280 x 720, outside any filter, with no settings but the default load budget of 0.5
      And "a frame" means that the pipeline starts a frame with a tick of 1/30 s and renders once
      And "the frames processed" is the number of times the pipeline has rendered the target and prepared its composite, with the mask inferred or kept by the inference gate
      And "the inferences" is the number of frames on which the pipeline ran the network
      And "the background is removed" means that more than 10% and less than 90% of the pixels have an alpha below 128

    @SP-01025.1 @xvfb
    Scenario: A still source runs inference once and reuses the mask
      When the pipeline renders a frame and then another
      Then the frames processed is 2
      And the inferences is 1
      And the two outputs are equal in every channel of every pixel
      And the background of the second output is removed
      When the pipeline renders 2 more frames
      Then the frames processed is 4
      And the inferences is 1

    @SP-01025.3 @xvfb
    Scenario: Skipped ticks end the stream
      When the pipeline renders 2 frames
      And the pipeline starts a frame with a tick of 2/30 s and renders once
      Then the inferences is 2

    @SP-01025.4 @xvfb
    Scenario: A tick without a render ends the stream
      When the pipeline renders 2 frames
      And the pipeline starts a frame with a tick of 1/30 s and does not render
      And the pipeline renders a frame
      Then the inferences is 2

    @SP-01025.5 @xvfb
    Scenario: Only the budget change ends the stream
      When the pipeline renders 2 frames
      And "v2_BlurBg_Factor" is set to 8 and the pipeline is updated
      And the pipeline renders a frame
      Then the inferences is 1
      When "v2_LoadBudget" is set to 1 and the pipeline is updated
      And the pipeline renders a frame
      Then the inferences is 2

    @SP-01025.8 @xvfb
    Scenario: A change beyond the noise runs the network on the next frame
      When the pipeline renders a frame
      And the brightness of the first filter is set to 0.01 and the pipeline renders a frame
      And the brightness of the first filter is set to 0 and the pipeline renders a frame
      And the brightness of the first filter is set to 0.2 and the pipeline renders a frame
      Then the inferences is 1
      When the pipeline renders a frame
      Then the inferences is 2
      # This frame repeats a frame on which the network ran.
      When the pipeline renders a frame
      Then the inferences is 3

    @SP-01025.9 @xvfb
    Scenario: A budget change undone before the next tick keeps the stream
      When the pipeline renders 2 frames
      And the pipeline starts a frame with a tick of 1/30 s
      And "v2_LoadBudget" is set to 1 and the pipeline is updated
      And the pipeline renders once
      And "v2_LoadBudget" is set to 0.5 and the pipeline is updated
      And the pipeline renders a frame
      Then the frames processed is 4
      And the inferences is 1
