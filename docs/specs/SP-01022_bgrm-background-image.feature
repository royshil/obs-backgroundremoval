# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01022
Feature: Background image
  The filter loads the background image apart from the pipeline and draws it behind the person,
  covering the target, by SP-00010.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1280 x 720 image source of the portrait test image
    And the source has the Background Removal filter only, with "v2_ReplaceBg" true and "v2_BgImagePath" the 1280 x 720 quadrant test image, whose four quadrants are opaque red, green, blue and white
    And the source is shown in the program output, so it is active and showing
    And "the background" is the pixels that the filter with default settings, over the same filters, draws transparent
    And "the output shows the quadrants" means that every background pixel more than 2 pixels away from the edges between the quadrants is opaque
    And the color is within 2 of its quadrant color in each channel for every such pixel that has no non-background pixel in its 1-pixel neighborhood, including diagonals
    And the background pixels checked for color cover more than a tenth of the output
    And "eventually" means after OBS processes a later video tick while the source is rendered

  @SP-01022.1 @xvfb
  Scenario: The image is drawn behind the person at the size of the target
    Then the source size is 1280 x 720
    And the plugin logs "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (1280x720)"
    And eventually the output shows the quadrants

  @SP-01022.2 @xvfb
  Scenario: The image follows a preceding scale filter
    Given a Scaling/Aspect Ratio filter set to 640 x 360 precedes the Background Removal filter
    Then the source size is 640 x 360
    And the plugin logs "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (640x360)"
    And eventually the output shows the quadrants

  @SP-01022.3 @xvfb
  Scenario Outline: An image that cannot be loaded leaves the background removed
    Given the source has the Background Removal filter with default settings
    When "v2_ReplaceBg" is set to true and "v2_BgImagePath" to <path>
    Then the source size is 1280 x 720
    And eventually the plugin logs that the background image could not be loaded
    And the output differs by at most 1 from that of the filter with default settings

    Examples:
      | path                              |
      | an empty string                   |
      | a file that does not exist        |
      | a text file that is not an image  |

  @SP-01022.4 @xvfb
  Scenario: Changing the image does not recreate the pipeline
    Given eventually the output shows the quadrants
    When "v2_BgImagePath" is set to the portrait test image
    Then eventually the output does not show the quadrants and is opaque
    And the plugin does not log "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (1280x720)" again

  @SP-01022.5 @xvfb
  Scenario: A changed file is loaded again
    Given "v2_BgImagePath" is a copy of the 1280 x 720 quadrant test image in a temporary folder
    And eventually the output shows the quadrants
    When the copy is overwritten with the portrait test image, and its modification time is set 2 seconds later
    Then eventually the output does not show the quadrants and is opaque
