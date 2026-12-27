# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01029
Feature: Pipeline creation failure
  A pipeline whose constructor throws stops the filter for the rest of its life: the filter logs
  the failure, creates no pipeline again and draws nothing (SP-00002 Requirement 8, SP-00031).
  A target wider than the renderer's texture limit prevents the MediaPipe pipeline from being created.

  Background:
    Given libobs is started with the plugin and the OBS Studio filters loaded
    And a color source of 65536 x 16 pixels, wider than the textures of any renderer of OBS Studio
    And the source has the Background Removal filter only, with default settings
    And the source is shown in the program output, so it is active and showing
    And "nothing of the source is drawn" means that every channel of every pixel of the source as rendered, alpha included, is 0

  @SP-01029.1 @xvfb
  Scenario: A pipeline that cannot be created draws nothing
    When 2 frames have been rendered
    Then the plugin logs "[obs-backgroundremoval] Creating the MediaPipe (Landscape) shader pipeline (65536x16)" once
    And the plugin logs exactly one line that starts with "[obs-backgroundremoval] Failed to create the rendering pipeline:"
    And nothing of the source rendered at 1280 x 16 is drawn
    When "v2_PipelineId" is set to 5325824, the null pipeline
    Then the plugin logs no line that starts with "[obs-backgroundremoval] Creating the"

  @SP-01029.2 @xvfb
  Scenario: Failed recreation keeps a crashed filter blank
    Given a 1280 x 16 color source whose pipeline has crashed for lack of a replacement image
    When the target is resized to 65536 x 16
    Then recreation fails once and nothing is drawn
    When a supported size is restored and pipeline None is selected
    Then the filter does not attempt another creation and draws nothing
