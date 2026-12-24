# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01027
Feature: Background replacement settings
  The background image is a setting of the filter beside the blur, by SP-00010.

  @SP-01027.1
  Scenario: The properties hold the image in the Replace Background group
    Then the properties of the filter have the checkable group "v2_ReplaceBg"
    And the group holds the path property "v2_BgImagePath"

  Rule: The filter applies settings while rendering

    Background:
      Given libobs is started with the plugin and the OBS Studio filters loaded
      And a 1280 x 720 image source of the portrait test image
      And the source has the Background Removal filter only, with default settings
      And the source is shown in the program output, so it is active and showing

    @SP-01027.2 @xvfb
    Scenario: The replacement and the image never recreate the pipeline
      Given the plugin has logged "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (1280x720)"
      When "v2_ReplaceBg" is set to true with "v2_BgImagePath" the 1280 x 720 quadrant test image
      And "v2_BgImagePath" is set to the 640 x 640 quadrant test image
      And "v2_ReplaceBg" is set to false
      Then the plugin does not log "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (1280x720)" again
