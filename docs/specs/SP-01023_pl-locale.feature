# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01023
Feature: Compiled-in locale strings
  PluginLocale holds the locale strings compiled into the module, by SP-00014. Its
  current locale and its lookup by key back obs_module_set_locale,
  obs_module_free_locale and obs_module_get_string, which any module or script can
  call. It needs neither libobs nor Qt. en-US is the only locale.

  Background:
    Given the current locale has been reset

  @SP-01023.1
  Scenario Outline: A key gives its English text
    When "<key>" is looked up
    Then the lookup succeeds with "<key>"
    And tr of the tag of "<key>" gives "<key>"

    Examples:
      | key                                                                                    |
      | Background Removal                                                                     |
      | Auto                                                                                   |
      | Auto selects the recommended pipeline. Select a specific pipeline to use it explicitly. |

  @SP-01023.2
  Scenario Outline: A string that is not a key is not found
    Given the result holds "unchanged"
    When "<string>" is looked up
    Then the lookup fails and the result still holds "unchanged"

    Examples:
      | string             |
      | Nope               |
      | auto               |
      | Auto selects       |
      | background removal |
      |                    |

  @SP-01023.3
  Scenario: A null pointer is not looked up
    Given the result holds "unchanged"
    When a null pointer is looked up
    Then the lookup fails and the result still holds "unchanged"
    And looking "Auto" up with a null pointer for the result fails

  @SP-01023.4
  Scenario Outline: A locale is selected by its exact name, or en-US
    When the locale <name> is selected
    Then the current locale is en-US
    And "Strength" is looked up as "Strength"

    Examples:
      | name           |
      | "en-US"        |
      | "ja-JP"        |
      | "en-us"        |
      | "EN-US"        |
      | ""             |
      | a null pointer |

  @SP-01023.5
  Scenario: Resetting goes back to en-US
    Given the locale "en-US" has been selected
    When the current locale is reset
    Then the current locale is en-US
    And "Strength" is looked up as "Strength"
