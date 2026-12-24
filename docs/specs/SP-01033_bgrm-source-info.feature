# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01033
Feature: Source info
  The plugin registers the Background Removal filter with the source info that describes it to libobs.

  @SP-01033.1
  Scenario: The source info has every callback of the filter
    Then the source info of the filter has a non-null id
    And its callbacks get_name, create, destroy, get_defaults, get_properties, update, video_tick and video_render are non-null
