# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01037
Feature: Inference stream
  The MediaPipe pipeline decides which render processes a frame, whether the network runs on it, and
  when a stream of the inference gate starts and ends, by SP-00023.

  Background:
    Given a new inference stream, a canvas of 30 frames per second and a tolerance of 4
    And "a tick" spans 1/30 s unless stated otherwise
    And "the stream continues" means that a tick passes the last frame to the gate that the stream had before

  @SP-01037.1
  Scenario: The first frame is due once and runs the network
    Then a frame is due and runs the network
    When the frame is processed
    Then no frame is due until the next tick

  @SP-01037.2
  Scenario: Each frame follows the answer of the gate
    When frames are processed while the gate answers hold, hold, run, run and hold
    Then the frames after the first are held, held, run, run and held
    And each tick tells the gate whether the network ran on the last frame

  @SP-01037.3
  Scenario Outline: Each condition of SP-00023 ends the stream
    Given the gate holds the next frame, which is processed
    When a tick comes for which <condition>
    Then the gate <passes>
    And the next frame runs the network
    And the gate of the new stream has seen no frame

    Examples:
      | condition                             | passes                   |
      | no frame has been processed           | is not passed the frame  |
      | the tick spans 2/30 s                 | is not passed the frame  |
      | the tick spans 0 s                    | is not passed the frame  |
      | the canvas has 60 frames per second   | is not passed the frame  |
      | the canvas has no frame rate          | is not passed the frame  |
      | the tolerance is 8                    | is not passed the frame  |
      | the gate does not record the frame    | is passed the frame      |

  @SP-01037.4
  Scenario: Values that are back by the tick do not end the stream
    Given the gate holds the next frame
    When the frame is processed with a canvas of 60 frames per second and a tolerance of 8
    And a tick comes with a canvas of 30 frames per second and a tolerance of 4
    Then the stream continues with its tolerance of 4 and its window of 60 frames

  @SP-01037.5
  Scenario: Every frame runs the network without a frame rate
    Given the canvas has no frame rate
    When 3 frames are processed
    Then the network runs on each and no gate is passed a frame
    When the canvas has 30 frames per second again
    Then the next frame runs the network and starts a stream that continues

  @SP-01037.6
  Scenario Outline: The stream takes the frame rate and the tolerance of its first frame
    When the first frame is processed with a canvas of <rate> frames per second and a tolerance of 2
    Then the stream continues with its tolerance of 2 and its window of <window> frames

    Examples:
      | rate       | window |
      | 30         | 60     |
      | 30000/1001 | 59     |
      | 60         | 120    |
      | 1/4        | 1      |

  @SP-01037.7
  Scenario: Every short sequence follows the model of SP-00023
    When every sequence of 6 events is applied to a new inference stream, each event being a render or a tick on which the gate answers run, the gate answers hold, or a condition ends the stream
    Then before each event the inference stream and the mCRL2 model of SP-00023 agree on whether a render processes a frame, and on whether the network runs on it
