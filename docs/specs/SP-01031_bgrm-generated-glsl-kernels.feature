# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01031
Feature: Kernel arithmetic in the GLSL generated from the production effect
  Background:
    Given libobs converts the production MediaPipe Landscape effect to GLSL
    And a representative kernel runs on fixed packed inputs, weights and bias
    And only one representative output fragment per channel slice is read back

  @SP-01031.1 @smoke @glsl @opengl @xvfb
  Scenario: The Dense kernel uses the packed inputs, weights and bias
    When the conv2_1 technique draws four fragments
    Then the fragments match the CPU calculation of the pointwise convolution with ReLU

  @SP-01031.2 @smoke @glsl @opengl @xvfb
  Scenario: The Depthwise kernel applies the stride and taps per channel
    When the conv2_2 technique draws four fragments
    Then the fragments match the CPU calculation for the strided taps with channel-specific weights
