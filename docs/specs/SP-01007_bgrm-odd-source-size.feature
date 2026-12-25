# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01007
Feature: Odd source size
  An odd size is kept as it is.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1281 x 721 image source of the portrait test image
    And the source has the Background Removal filter only, with default settings
    And the source is shown in the program output, so it is active and showing
    And "the background is removed" means that more than 10% and less than 90% of the pixels have an alpha below 128

  @SP-01007.1 @xvfb
  Scenario: The output keeps the odd size
    Then the source size is 1281 x 721
    And the plugin logs "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (1281x721)"
    And the background is removed
