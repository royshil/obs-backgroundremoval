# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01035
Feature: Pipeline selection and recreation
  The filter decides from its settings, the size of its target and earlier failures which pipeline
  to create and when, by SP-00002 and SP-00008.

  @SP-01035.1
  Scenario Outline: An ID selects its pipeline
    When "v2_PipelineId" is <id>
    Then the filter selects <pipeline>

    Examples:
      | id      | pipeline                                                |
      | 0       | the MediaPipe pipeline, by Auto                         |
      | 5318912 | the MediaPipe pipeline                                  |
      | 5325824 | the null pipeline                                       |
      | 5321216 | no pipeline, as the removed background image pipeline   |
      | 9999    | no pipeline                                             |

  Rule: The pipeline is recreated only when it has to be

    Background:
      Given the filter has default settings and its parent is showing
      And the pipeline has been created for a target of 1280 x 720

    @SP-01035.2
    Scenario: Each change of the selection recreates the pipeline once
      When "v2_PipelineId" is changed 10 times, alternating between 5318912 and 0
      Then the pipeline is to be recreated once after each change

    @SP-01035.3
    Scenario: Changing the replacement settings does not recreate a working pipeline
      When "v2_ReplaceBg" is set to true with an image in "v2_BgImagePath"
      And "v2_BgImagePath" is set to another image
      And "v2_ReplaceBg" is set to false
      Then the pipeline is not to be recreated after any of them

    @SP-01035.4
    Scenario: No pipeline is created again after a failure
      Given creating a pipeline has failed
      When the target is resized
      And "v2_PipelineId" is set to 5325824, the null pipeline, and then to 0, Auto
      Then no pipeline is to be created after any of them
