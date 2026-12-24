# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01028
Feature: Null pipeline
  The pipeline None draws nothing of the source, whatever the other settings say, by SP-00025.

  @SP-01028.2
  Scenario: The Pipeline list holds None last
    Then the list "v2_PipelineId" has the values 0, 5318912 and 5325824, in this order
    And the item of the value 5325824 is named "None" in English

  Rule: The filter applies settings while rendering

    Background:
      Given libobs is started with the plugin and the OBS Studio filters loaded
      And a 1280 x 720 image source of the portrait test image
      And the source has the Background Removal filter only, with default settings
      And the source is shown in the program output, so it is active and showing
      And "the background is removed" means that more than 10% and less than 90% of the pixels have an alpha below 128

    @SP-01028.1 @xvfb
    Scenario: The null pipeline draws nothing
      When "v2_PipelineId" is set to 5325824
      Then the source size is 1280 x 720
      And the plugin logs "[obs-backgroundremoval] Creating the null pipeline (1280x720)" once
      And nothing of the source is drawn

    @SP-01028.3 @xvfb
    Scenario: The other settings have no effect
      When "v2_PipelineId" is set to 5325824, "v2_ReplaceBg" to true with "v2_BgImagePath" the 1280 x 720 quadrant test image, "v2_BlurBg" to true and "v2_BlurBg_Factor" to 20
      Then after 30 frames nothing of the source is drawn

    @SP-01028.4 @xvfb
    Scenario: Selecting Auto recovers
      Given "v2_PipelineId" is 5325824
      When "v2_PipelineId" is set to 0, Auto
      Then the background is removed
