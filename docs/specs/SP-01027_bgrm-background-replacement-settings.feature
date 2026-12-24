# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01027
Feature: Background replacement settings
  The background image is a setting of the filter beside the blur, by SP-00010.

  @SP-01027.1
  Scenario: The properties hold the image in the Replace Background group
    Then the properties of the filter have the checkable group "v2_ReplaceBg"
    And the group holds the path property "v2_BgImagePath"
