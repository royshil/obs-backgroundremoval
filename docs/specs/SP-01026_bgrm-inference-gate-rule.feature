# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01026
Feature: Inference gate rule
  InferenceGate, the gate that the MediaPipe pipeline runs, decides as SP-00022 states, with the
  image, the blocks and the arithmetic of SP-00023. The cases give it synthetic 256 x 144 model
  inputs of gray BGRA pixels and need no GPU and no libobs.

  Background:
    Given "the closed loop" means that the network runs on the first frame and on every frame that the gate requested after the frame before it, as in MPLSPipeline
    And "noise of sigma s" means independent normal noise of spread s steps on a gray of 128 in every pixel, rounded to 8 bits

  @SP-01026.1 @smoke
  Scenario: The gate reproduces the test vectors of SP-00022
    Given the vectors of SP-00022 section 16.2, with T = 2 and M = 4, its two blocks laid on the first two blocks and every other block at gray 10
    When the gate observes the rows in order, open loop, starting a new gate where a row says so
    Then every request is the one the table gives

  @SP-01026.2
  Scenario: Still noise runs the network on few frames
    When the gate runs in the closed loop with T = 1.5 on 300 frames of noise of sigma 2
    Then the network runs on at most 3 frames

  @SP-01026.3
  Scenario: A slow drift runs the network on one frame at a time
    When the gate runs in the closed loop with T = 1.5 on 600 frames of noise of sigma 2, the first block brightening by 0.05 steps a frame from frame 60
    Then the network runs at least 10 times after frame 60
    And no frame keeps the mask after a frame that exceeded the tolerance
    And the network never runs on two frames in a row after frame 60

  @SP-01026.4
  Scenario Outline: The floor follows a rise of the noise after the window
    When the gate runs in the closed loop with T = 1.5 and W = 2 s at <rate> frames per second, on noise of sigma 2 that becomes sigma 4 at 5 s
    Then the floor of the first block reaches 1.8 times its level for sigma 2 between 2 s and 2 s plus one frame after the rise

    Examples:
      | rate |
      |   15 |
      |   30 |
      |   60 |

  @SP-01026.5
  Scenario: Identical frames add nothing to the floors
    When the gate runs in the closed loop with T = 1.5 on 60 frames of noise of sigma 2, and then on one frame repeated 121 times
    Then the last frame is a duplicate
    And the lowest floor stays above half the lowest floor before the repeats

  @SP-01026.6
  Scenario: A motion runs the network on every frame
    When the gate runs in the closed loop with T = 1.5 on noise of sigma 2, the first block brightening and darkening by 4 steps a frame from frame 60 to frame 104
    Then no frame from 62 to 104 keeps the mask
    And frame 106 keeps the mask, one frame after the first still frame

  @SP-01026.7
  Scenario: The gate makes the decisions of the rule on the inputs of SP-00022
    Given the inputs of SP-00022 section 16.3, laid on the 32 blocks of the gate, with T = 4, W = 2 s and F = 30
    And the rule of SP-00022 section 8, written again in the test
    When the gate and the rule run in the closed loop of the rule
    Then they request the network on the same frames of every input

  @SP-01026.8
  Scenario: The rule keeps the mask on still noise
    Given the inputs of SP-00022 section 16.3 on 8 blocks of 8 x 8 pixels
    When the rule runs in the closed loop on each input but the repeats in motion
    Then the network runs at most 0.1 times a second

  @SP-01026.9
  Scenario: The mutations of SP-00022 depart from the rule
    Given the inputs of SP-00022 section 16.3 on 8 blocks of 8 x 8 pixels
    When the rule and each mutation of SP-00022 section 16.1 run in the closed loop
    Then each recommended mutation runs the network at least twice as often as the rule on some input
    And each required mutation that the domain makes systematic keeps the mask on some frame of the repeats in motion for which the rule requests the network
