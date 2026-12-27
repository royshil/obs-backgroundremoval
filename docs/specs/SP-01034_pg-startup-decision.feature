# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-01034
Feature: Startup decision
  The plugin decides from the files in its config directory whether a startup shows the About
  dialog, fetches the latest version or does nothing, by SP-00018.

  Background:
    Given a config directory of the plugin
    And "update.ini" and "NO_STARTUP_DIALOG.txt" mean the files of those names in it
    And "unchanged" means that the file has the same bytes as before the decision

  @SP-01034.1
  Scenario: An update sets a missing check_for_updates to true
    Given update.ini has only "version" 0.0.1 in its section "[update]"
    When the plugin decides the startup
    Then the dialog is to be shown
    And update.ini has "version" set to the plugin version and "check_for_updates" true

  @SP-01034.2
  Scenario Outline: A stored version that is not less declines
    Given update.ini has "version" <version> and "check_for_updates" true in its section "[update]"
    When the plugin decides the startup
    Then the latest version is to be fetched
    And update.ini is unchanged

    Examples:
      | version                |
      | the plugin version     |
      | 99.0.0                 |
      | not-a-semantic-version |

  @SP-01034.3
  Scenario Outline: An invalid update.ini declines
    Given update.ini is <invalid>
    When the plugin decides the startup
    Then nothing is to be done
    And update.ini is unchanged

    Examples:
      | invalid                               |
      | an empty file                         |
      | a file without the section "[update]" |
      | a directory                           |

  @SP-01034.4
  Scenario: A config directory that cannot be written gives up
    Given a file is in the place of the config directory of the plugin
    When the plugin decides the startup
    Then nothing is to be done
    And that file is unchanged

  @SP-01034.5
  Scenario Outline: NO_STARTUP_DIALOG.txt turns the dialog off
    Given NO_STARTUP_DIALOG.txt exists as <kind>
    And update.ini is missing
    When the plugin decides the startup
    Then nothing is to be done
    And update.ini is still missing

    Examples:
      | kind        |
      | a file      |
      | a directory |

  @SP-01034.6
  Scenario Outline: No fetch is made without check_for_updates true
    Given update.ini has "version" set to the plugin version and <check> in its section "[update]"
    When the plugin decides the startup
    Then nothing is to be done

    Examples:
      | check                     |
      | "check_for_updates" false |
      | no "check_for_updates"    |

  @SP-01034.7
  Scenario: Startup wait allocation failure suppresses fallback and logging
    When scheduling or advancing the wait fails with an allocation exception
    Then no fallback or log is issued
    When the wait fails with an ordinary exception
    Then the failure is logged and the fallback is called once
