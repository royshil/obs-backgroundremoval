# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-03003
Feature: MediaPipe Selfie Segmenter inference
  The shader pipeline evaluates MediaPipe Selfie Segmenter (landscape, 256 x 144)
  as ONNX Runtime does.

  Background:
    Given the pinned model onnx-community/mediapipe_selfie_segmentation_landscape
    And the portrait test image scaled to 256 x 144

  @SP-03003.2 @qa @xvfb
  Scenario: The foreground mask matches ONNX Runtime
    When the shader pipeline infers the foreground probability
    And ONNX Runtime infers it from the same input
    Then the foreground masks at threshold 0.5 have an IoU of at least 0.99

  @SP-03003.3 @qa @xvfb
  Scenario: Every layer reads tensors of the shapes it is defined for
    When the shader pipeline infers the foreground probability
    Then every layer reads a tensor of its input shape
    And every layer reads exactly the optional inputs its operator takes, of the shapes it takes
    And the pipeline has inferred the frame to the end without failing
