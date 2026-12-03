# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0


@SP-01023
Feature: Compiled-in locale strings
  PluginLocale holds the locale strings compiled into the module, by SP-00014. Its
  current locale backs obs_module_set_locale and obs_module_free_locale, and tr gives
  the string of a tag in it. It needs neither libobs nor Qt. The locales are en-US and
  the 13 others of SP-00014.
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
  Scenario: A locale is selected by its exact name, or en-US
    When the locale "ja-JP" is selected
    Then the current locale is ja-JP
    And tr of the tag of "Strength" gives "強さ"

  Scenario Outline: A name that is not exactly a locale's selects en-US
    Given the locale "ja-JP" has been selected
    When the locale <name> is selected
    Then the current locale is en-US
    And tr of the tag of "Strength" gives "Strength"

    Examples:
      | name     |
      | "en-US"  |
      | "ja-jp"  |
      | "JA-JP"  |
      | "ja"     |
      | "ja-JP " |
      | ""       |

  @SP-01023.5
  Scenario: Resetting goes back to en-US
    Given the locale "en-US" has been selected
    When the current locale is reset
    Then the current locale is en-US
    And tr of the tag of "Strength" gives "Strength"

  @SP-01023.6
  Scenario Outline: Each locale is selected by the name that OBS Studio passes
    When the locale "<name>" is selected
    Then the current locale is <name>
    And tr of the tag of "Background Removal" gives "Background Removal"

    Examples:
      | name  |
      | ar-SA |
      | bn-BD |
      | en-US |
      | es-ES |
      | fr-FR |
      | hi-IN |
      | it-IT |
      | ja-JP |
      | ko-KR |
      | pt-BR |
      | ru-RU |
      | ta-IN |
      | tr-TR |
      | zh-CN |

  @SP-01023.7
  Scenario: A version notice is complete at compile time
    Then tr of the tag of the version notice that is up to date gives
      """
      <a href="https://github.com/royshil/obs-backgroundremoval/releases">Background Removal PLUGIN_VERSION (Up to Date)</a>
      """
    And PLUGIN_VERSION stands for the version of the plugin
