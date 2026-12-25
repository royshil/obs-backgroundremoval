# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01030
Feature: Single-frame MediaPipe Landscape pipeline rendering
  Background:
    Given libobs has a graphics context and a private 1280 x 720 still image source
    And the test drives the MediaPipe Landscape pipeline directly
    And the pipeline runs the production inference and compositor shaders on Metal
    And the output under test is read back after exactly one render with the Scenario settings

  @SP-01030.1 @smoke @pipeline @metal
  Scenario: The pipeline removes the background
    Given the portrait test image and background removal settings
    Then the frame is 1280 x 720 and between 10% and 90% of its pixels have alpha below 128

  @SP-01030.2 @smoke @pipeline @metal
  Scenario: The pipeline blurs a sharp boundary
    Given the quadrant test image and blur at strength 20 with focus ratio 0
    Then the frame is opaque and red and green mix near the upper quadrant boundary

  @SP-01030.3 @smoke @pipeline @metal
  Scenario: The pipeline composites the replacement image
    Given the portrait test image and the quadrant test image as the replacement
    Then the frame is opaque and its upper corners show the red and green quadrants

  @SP-01030.4 @smoke @pipeline @metal
  Scenario: The pipeline blurs the replacement image
    Given the portrait test image and the quadrant test image as the replacement with blur at strength 20 and focus ratio 0
    Then the frame is opaque and its upper corners show the red and green quadrants
    And red and green mix near the upper quadrant boundary
