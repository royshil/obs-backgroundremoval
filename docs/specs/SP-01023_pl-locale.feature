# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01023
Feature: Compiled-in locale strings
  PluginLocale holds the locale strings compiled into the module, by SP-00014. Its
  current locale backs obs_module_set_locale and obs_module_free_locale, and tr gives
  the string of a tag in it. It needs neither libobs nor Qt. en-US is the only locale.
  SP-01023.2 and SP-01023.3 tested the lookup by key, which is gone, and are not reused.

  Background:
    Given the current locale has been reset

  @SP-01023.1
  Scenario Outline: A tag gives its English text
    Then tr of the tag of "<text>" gives "<text>"

    Examples:
      | text                                                                                   |
      | Background Removal                                                                     |
      | Auto                                                                                   |
      | Auto selects the recommended pipeline. Select a specific pipeline to use it explicitly. |

  @SP-01023.4
  Scenario Outline: A locale is selected by its exact name, or en-US
    When the locale <name> is selected
    Then the current locale is en-US
    And tr of the tag of "Strength" gives "Strength"

    Examples:
      | name    |
      | "en-US" |
      | "ja-JP" |
      | "en-us" |
      | "EN-US" |
      | ""      |

  @SP-01023.5
  Scenario: Resetting goes back to en-US
    Given the locale "en-US" has been selected
    When the current locale is reset
    Then the current locale is en-US
    And tr of the tag of "Strength" gives "Strength"
