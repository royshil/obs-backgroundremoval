# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01025
Feature: Inference gate
  The MediaPipe pipeline runs the network on the frames that the inference gate requests, and keeps
  the mask on the others, by SP-00023.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded, with a canvas of 30 frames per second
    And a 1280 x 720 image source of the portrait test image, whose frames are all alike
    And the source is shown in the program output, so it is active and showing
    And a MediaPipe pipeline is created for the source at 1280 x 720, outside any filter, with empty settings
    And "a frame" means that the pipeline starts a frame with a tick of 1/30 s and renders once
    And "the inferences" is the number of frames on which the pipeline ran the network

  @SP-01025.1
  Scenario: A still source runs the network on its first frame only
    When the pipeline renders 4 frames
    Then the frames processed is 4
    And the inferences is 1

  @SP-01025.2
  Scenario: A frame that keeps the mask draws the frame that ran the network
    When the pipeline renders a frame and then another
    Then the inferences is 1
    And the two outputs are equal in every channel of every pixel

  @SP-01025.3
  Scenario: Skipped ticks end the stream
    When the pipeline renders 2 frames
    And the pipeline starts a frame with a tick of 2/30 s and renders once
    Then the inferences is 2

  @SP-01025.4
  Scenario: A tick without a render ends the stream
    When the pipeline renders 2 frames
    And the pipeline starts a frame with a tick of 1/30 s and does not render
    And the pipeline renders a frame
    Then the inferences is 2

  @SP-01025.5
  Scenario: A new budget ends the stream
    When the pipeline renders 2 frames
    And "v2_InferenceBudget" is set to 1 and the pipeline is updated
    And the pipeline renders a frame
    Then the inferences is 2

  @SP-01025.6
  Scenario: Another setting does not end the stream
    When the pipeline renders 2 frames
    And "v2_BlurBg_Factor" is set to 8 and the pipeline is updated
    And the pipeline renders a frame
    Then the inferences is 1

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
