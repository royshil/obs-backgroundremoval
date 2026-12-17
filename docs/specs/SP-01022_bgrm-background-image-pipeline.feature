# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01022
Feature: Background image pipeline
  The background image pipeline draws the background image in place of the whole frame, at the
  size of the filter's target, and the filter loads the image apart from the pipeline, by SP-00010.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1280 x 720 image source of the portrait test image
    And the source has the Background Removal filter only, with "v2_PipelineId" set to 5321216, the background image pipeline
    And "v2_BackgroundImagePath" is the 1280 x 720 quadrant test image, whose four quadrants are opaque red, green, blue and white
    And the source is shown in the program output, so it is active and showing
    And "the output shows the quadrants" means that the pixel at the center of each quadrant of the output is opaque and within 2 of the color of that quadrant, in each channel
    And "eventually" means within 10 seconds while the source is rendered, since the image is decoded on a thread of its own

  @SP-01022.1
  Scenario: The image is drawn at the size of the target
    Then the source size is 1280 x 720
    And the plugin logs "[obs-backgroundremoval] Creating the background image pipeline (1280x720)"
    And eventually the output shows the quadrants

  @SP-01022.2
  Scenario: An image of another shape covers the output
    When "v2_BackgroundImagePath" is set to the 640 x 640 quadrant test image
    Then the source size is 1280 x 720
    And eventually the output shows the quadrants
    And the pixels at the four corners of the output are opaque

  @SP-01022.3
  Scenario: The image follows a preceding scale filter
    Given a Scaling/Aspect Ratio filter set to 640 x 360 precedes the Background Removal filter
    Then the source size is 640 x 360
    And the plugin logs "[obs-backgroundremoval] Creating the background image pipeline (640x360)"
    And eventually the output shows the quadrants

  @SP-01022.4
  Scenario Outline: An image that cannot be loaded draws nothing
    When "v2_BackgroundImagePath" is set to <path>
    Then the source size is 1280 x 720
    And nothing of the source is drawn
    And eventually the plugin logs that the background image could not be loaded

    Examples:
      | path                              |
      | an empty string                   |
      | a file that does not exist        |
      | a text file that is not an image  |

  @SP-01022.5
  Scenario: Changing the image does not recreate the pipeline
    Given eventually the output shows the quadrants
    When "v2_BackgroundImagePath" is set to the portrait test image
    Then eventually the output does not show the quadrants and is opaque
    And the plugin does not log "[obs-backgroundremoval] Creating the background image pipeline (1280x720)" again

  @SP-01022.6
  Scenario: The blur settings have no effect
    When "v2_BlurBg" is set to true and "v2_BlurBg_Factor" to 20
    Then eventually the output shows the quadrants

  @SP-01022.7
  Scenario: The frame in which the target is resized draws nothing
    Given the source is showing but not active, so that only the test renders it
    And a Scaling/Aspect Ratio filter set to 640 x 360 precedes the Background Removal filter
    And eventually the output at 640 x 360 shows the quadrants
    When the Scaling/Aspect Ratio filter is set to 1280 x 720
    Then the source size is 1280 x 720
    And nothing of the source is drawn in the first rendering at 1280 x 720
    And the plugin logs "[obs-backgroundremoval] Creating the background image pipeline (1280x720)" only after that rendering
    And the output at 1280 x 720 shows the quadrants

  @SP-01022.8
  Scenario: A changed file is loaded again
    Given "v2_BackgroundImagePath" is a copy of the 1280 x 720 quadrant test image in a temporary folder
    And eventually the output shows the quadrants
    When the copy is overwritten with the portrait test image, and its modification time is set 2 seconds later
    Then eventually the output does not show the quadrants and is opaque
