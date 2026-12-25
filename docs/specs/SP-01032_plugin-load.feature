# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01032
Feature: Plugin loading from the build tree

  @SP-01032.1 @smoke @load
  Scenario: libobs initializes the built plugin without a graphics context
    Given libobs starts without OBS Studio or a graphics context
    When libobs opens and initializes the built plugin
    Then libobs lists the background_removal filter
