# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01029
Feature: Pipeline creation failure
  A pipeline whose constructor throws stops the filter for the rest of its life: the filter logs
  the failure, creates no pipeline again and draws nothing (SP-00002 Requirement 8, SP-00020).
  A target wider than any GPU texture makes the MediaPipe pipeline fail to create its textures,
  without changing the plugin.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a color source of 65536 x 16 pixels, wider than the textures of any renderer of OBS Studio
    And the source has the Background Removal filter only, with default settings
    And the source is shown in the program output, so it is active and showing
    And "nothing of the source is drawn" means that every channel of every pixel of the source rendered at its size, alpha included, is 0

  @SP-01029.1
  Scenario: A pipeline that cannot be created draws nothing
    When 2 frames have been rendered
    Then the plugin logs "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (65536x16)" once
    And the plugin logs "[obs-backgroundremoval] Failed to create the rendering pipeline: Failed to create the MediaPipeLandscape textures" once
    And nothing of the source rendered at 1280 x 16 is drawn

  @SP-01029.2
  Scenario: The filter creates no pipeline again
    Given the pipeline has failed to be created
    When the source is resized to 1280 x 720
    And "v2_PipelineId" is set to 5325824, the null pipeline, and then to 0, Auto
    Then the source size is 1280 x 720
    And the plugin logs no line that starts with "[obs-backgroundremoval] Creating the"
    And nothing of the source is drawn
