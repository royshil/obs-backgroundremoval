# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-02003
Feature: Still output for background removal settings
  Background:
    Given a 1280 x 720 source with the Background Removal filter in the program output
    And the portrait test image is the source unless the Scenario specifies the quadrant test image
    And the quadrant test image has red, green and blue quadrants at the upper left, upper right and lower left
    And each Scenario checks captured 1280 x 720 output after applying its settings

  @SP-02003.1 @xvfb
  Scenario: Auto removes the background when replacement is off
    When Pipeline is Auto and Replace Background is off with a replacement image path set
    Then the person remains visible and the background is transparent

  @SP-02003.2 @xvfb
  Scenario: MediaPipe Landscape removes the background
    When Pipeline is MediaPipe Landscape with the default background settings
    Then the person remains visible and the background is transparent

  @SP-02003.4 @xvfb
  Scenario: A missing replacement image stops drawing until recreation
    When Replace Background is on, the image file does not exist, and Blur Background is on at strength 0
    Then the pipeline is created once and every channel of every captured pixel is 0
    When the blur strength changes to 8 and back to 0 while the image is missing
    Then every channel of every captured pixel is still 0 and there is no recreation
    When the replacement image path is changed to the quadrant test image
    Then the pipeline is recreated once
    And the output is opaque and the upper corners show the red and green quadrants

  @SP-02003.5 @xvfb
  Scenario: The replacement image is visible
    When Replace Background uses the quadrant test image
    Then the output is opaque and the upper corners show the red and green quadrants

  @SP-02003.6 @xvfb
  Scenario: Zero blur strength keeps a sharp boundary
    Given the quadrant test image as the source
    When Blur Background is on at strength 0
    Then the output is opaque and the upper boundary between red and green remains sharp

  @SP-02003.7 @xvfb
  Scenario: Positive blur strength softens a sharp boundary
    Given the quadrant test image as the source
    When Blur Background is on at strength 20 with Focus ratio 0
    Then the output is opaque and red and green mix near the upper boundary

  @SP-02003.8 @xvfb
  Scenario: Balanced focus softens the replacement image
    When Replace Background uses the quadrant test image and blur is on at strength 20 with Focus ratio 0
    Then the output is opaque and the upper corners show the red and green quadrants
    And red and green mix near the upper boundary

  @SP-02003.9 @xvfb
  Scenario: Foreground focus blurs the replacement image
    When Replace Background uses the quadrant test image and blur is on at strength 20 with Focus ratio -100
    Then the output is opaque and red and blue mix near the left boundary

  @SP-02003.10 @xvfb
  Scenario: Background focus keeps the replacement image sharp
    When Replace Background uses the quadrant test image and blur is on at strength 20 with Focus ratio 100
    Then the output is opaque and the left boundary between red and blue remains sharp

  @SP-02003.11 @xvfb
  Scenario: A replacement path changed after tick recovers on the next tick
    Given Replace Background is on and draws a usable image at blur strength 0
    When the replacement path changes after tick and before drawing
    Then the filter draws nothing in that frame
    And the next tick loads the new image and recreates the pipeline before drawing resumes

  @SP-02003.12 @xvfb
  Scenario: A pipeline selection changed after tick suppresses the old output
    Given Auto draws an opaque frame with blur enabled at strength 0
    When the selection changes to MediaPipe Landscape and blur is disabled after tick and before drawing
    Then the filter draws nothing in that frame
    And drawing resumes with the background removed after the pipeline is recreated
