# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01024
Feature: Once per video frame
  The MediaPipe pipeline processes each video frame once, however many times OBS renders the filter
  in it, by SP-00002.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a 1280 x 720 image source of the portrait test image
    And the source is shown in the program output, so it is active and showing
    And a MediaPipe pipeline is created for the source at 1280 x 720, outside any filter
    And "the pipeline renders" means that it draws to a 1280 x 720 render target
    And "the frames processed" is the number of times the pipeline has rendered the target and prepared its composite, with the mask inferred or kept by the inference gate
    And "the background is removed" means that more than 10% and less than 90% of the pixels have an alpha below 128

  @SP-01024.1 @xvfb
  Scenario: Repeated renders process each frame once and reuse its output
    When the pipeline starts a frame and renders 4 times
    Then the frames processed is 1
    And the outputs are equal in every channel of every pixel
    And the background is removed in the first output
    When the pipeline starts a frame and renders 4 times
    Then the frames processed is 2

  @SP-01024.2 @xvfb
  Scenario: A new pipeline processes its first render
    When the pipeline renders twice without starting a frame
    Then the frames processed is 1

  @SP-01024.3 @xvfb
  Scenario: A settings change invalidates the prepared output
    Given the pipeline has prepared a frame with sharp blur
    When the blur strength changes and another view renders before the next tick
    Then nothing is drawn and the frame is not processed again
    When the next frame starts
    Then the pipeline prepares and draws it

  @SP-01024.4 @xvfb
  Scenario: A partial final draw only writes protected pixels
    Given the pipeline has drawn a frame with a replacement image and blur at strength 0
    When a second view clips the final draw to half the output in the same frame
    Then the drawn half matches the prepared output and the rest stays transparent
    And the frames processed is 1

  @SP-01024.5 @xvfb
  Scenario: Failed allocation cannot publish an older frame
    Given the pipeline has drawn a frame and a separate source has been captured
    When compositor preparation reports an allocation failure in the next frame
    Then the pipeline is crashed and draws nothing, including in subsequent views and ticks
    And the caller's graphics state and the separate source's output are preserved
    And the pipeline does not log the allocation failure

  @SP-01024.6 @xvfb
  Scenario: A rejected final pass leaves the output untouched
    Given the pipeline has prepared and drawn a frame
    When libobs rejects the final effect pass of another view in the same frame
    Then nothing is drawn and the pipeline is crashed
    And the caller's active effect is preserved

  @SP-01024.7 @xvfb
  Scenario: Failed gate allocation starts a new stream
    Given the gate has held the previous frame
    When an allocation fails while recording the gate's observation
    Then the pipeline does not crash or log the allocation failure
    And the next processed frame runs a new inference
