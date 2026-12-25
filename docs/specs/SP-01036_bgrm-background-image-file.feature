# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01036
Feature: Background image file
  The filter decodes the file of the background image when it is chosen and when it changes, by
  SP-00010.

  @SP-01036.1
  Scenario Outline: An image that cannot be loaded is logged once and gives no image
    When "v2_ReplaceBg" is true and "v2_BgImagePath" is <path>
    Then the plugin logs once that the background image could not be loaded
    And there is no image

    Examples:
      | path                             |
      | an empty string                  |
      | a file that does not exist       |
      | a text file that is not an image |

  @SP-01036.2
  Scenario: A changed file is loaded again
    Given the image is a copy of the 1280 x 720 quadrant test image, and has been loaded
    When the copy is overwritten with the 640 x 640 quadrant test image, and its modification time is set 2 seconds later
    Then the file is loaded again once a second has passed since it was last checked
    And the image is 640 x 640
