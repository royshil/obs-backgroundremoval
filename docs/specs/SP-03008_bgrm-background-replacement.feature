# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-03008
Feature: Background replacement
  The filter keeps the person and draws the background image behind them, by SP-00009 and
  SP-00010.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1280 x 720 image source of the portrait test image
    And the source has the Background Removal filter only, with "v2_ReplaceBg" true and "v2_BgImagePath" the 1280 x 720 quadrant test image, whose four quadrants are opaque red, green, blue and white
    And the source is shown in the program output, so it is active and showing
    And "the person" are the pixels that the filter with default settings draws opaque, and "the background" those that it draws transparent
    And the output is captured once the image is loaded, within 10 seconds

  @SP-03008.1 @qa @xvfb
  Scenario: The person is drawn over the image
    Then every pixel of the output is opaque
    And every pixel of the person has the color of the unfiltered image, within 2
    And every pixel of the background farther than 2 pixels from the edges of the quadrants has the color of its quadrant, within 2

  @SP-03008.2 @qa @xvfb
  Scenario: The background is removed while there is no image
    When "v2_BgImagePath" is set to a file that does not exist
    Then the output is that of the filter with default settings, within 1

  @SP-03008.3 @qa @xvfb
  Scenario: The blur blurs the image behind the person
    When "v2_BlurBg" is set to true and "v2_BlurBg_Factor" to 8
    Then every pixel of the output is opaque
    And the background within 8 pixels of the edges of the quadrants changes by more than 20 on average from the output without the blur
    And the person changes by less than 2 on average from the output without the blur

  @SP-03008.4 @qa @xvfb
  Scenario: An image of another shape covers the output
    When "v2_BgImagePath" is set to the 640 x 640 quadrant test image
    Then every pixel of the output is opaque
    And every pixel of the person has the color of the unfiltered image, within 2
    And every pixel of the background farther than 2 pixels from the edges of the quadrants has the color of its quadrant, within 2
