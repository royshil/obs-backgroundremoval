# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01024
Feature: Once per video frame
  The MediaPipe pipeline processes each video frame once, however many times OBS renders the filter
  in it, by SP-00002.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1280 x 720 image source of the portrait test image
    And the source is shown in the program output, so it is active and showing
    And a MediaPipe pipeline is created for the source at 1280 x 720, outside any filter
    And "the pipeline renders" means that it draws to a 1280 x 720 render target
    And "the frames processed" is the number of times the pipeline has rendered the target and prepared its composite, with the mask inferred or kept by the inference gate
    And "the background is removed" means that more than 10% and less than 90% of the pixels have an alpha below 128

  @SP-01024.1
  Scenario: Renders in one frame process it once
    When the pipeline starts a frame and renders 4 times
    Then the frames processed is 1
    When the pipeline starts a frame and renders 4 times
    Then the frames processed is 2

  @SP-01024.2
  Scenario: A new pipeline processes its first render
    When the pipeline renders twice without starting a frame
    Then the frames processed is 1

  @SP-01024.3
  Scenario: Every render of a frame draws the same image
    When the pipeline starts a frame and renders twice
    Then the two outputs are equal in every channel of every pixel
    And the background is removed in both
