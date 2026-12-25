# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

@SP-02002
Feature: Startup dialog
  OBS Studio, started with the plugin and a prepared config directory, shows the About dialog on
  startup only on the first startup after an install or an update, and stores the version in
  update.ini first, by SP-00018.

  Background:
    Given a config directory of OBS Studio with a profile and without the first-run wizard
    And the plugin is installed in it as a user plugin
    And "update.ini" and "NO_STARTUP_DIALOG.txt" mean the files of those names in the config directory of the plugin
    And "the dialog is shown" means that the plugin logs "[obs-backgroundremoval] The About dialog is shown on startup"
    And "the dialog is not shown" means that the plugin logs "[obs-backgroundremoval] The About dialog is not shown on startup"
    And "a fetch is made" means that the plugin logs "[obs-backgroundremoval] Fetching the latest version"
    And "unchanged" means that the file has the same bytes as before OBS Studio started, or is still missing

  @SP-02002.1 @xvfb
  Scenario: The first startup after an install shows the dialog
    Given update.ini is missing
    When OBS Studio starts
    Then the dialog is shown
    And update.ini has "version" set to the plugin version and "check_for_updates" true in its section "[update]"
    And no fetch is made

  @SP-02002.2 @xvfb
  Scenario: The first startup after an update shows the dialog and keeps the other keys
    Given update.ini has "version" 0.0.1, "check_for_updates" false and "other" "kept" in its section "[update]"
    When OBS Studio starts
    Then the dialog is shown
    And update.ini has "version" set to the plugin version, "check_for_updates" false and "other" "kept"

  @SP-02002.3 @xvfb
  Scenario: An update sets a missing check_for_updates to true
    Given update.ini has only "version" 0.0.1 in its section "[update]"
    When OBS Studio starts
    Then the dialog is shown
    And update.ini has "version" set to the plugin version and "check_for_updates" true

  @SP-02002.4 @xvfb
  Scenario Outline: A stored version that is not less declines
    Given update.ini has "version" <version> and "check_for_updates" true in its section "[update]"
    When OBS Studio starts
    Then the dialog is not shown
    And update.ini is unchanged
    And a fetch is made

    Examples:
      | version                |
      | the plugin version     |
      | 99.0.0                 |
      | not-a-semantic-version |

  @SP-02002.5 @xvfb
  Scenario Outline: An invalid update.ini declines
    Given update.ini is <invalid>
    When OBS Studio starts
    Then the dialog is not shown
    And update.ini is unchanged
    And no fetch is made

    Examples:
      | invalid                                    |
      | an empty file                              |
      | a file without the section "[update]"      |
      | a directory                                |

  @SP-02002.6 @xvfb
  Scenario: The next startup declines
    Given update.ini is missing
    When OBS Studio starts, and then starts again
    Then the dialog is shown on the first startup only
    And update.ini has "version" set to the plugin version

  @SP-02002.7 @xvfb
  Scenario: A config directory that cannot be written gives up
    Given update.ini is missing
    And the config directory of the plugin exists and cannot be written
    When OBS Studio starts
    Then the dialog is not shown
    And update.ini is still missing

  @SP-02002.8 @xvfb
  Scenario Outline: NO_STARTUP_DIALOG.txt turns the dialog off
    Given NO_STARTUP_DIALOG.txt exists as <kind>
    And update.ini is missing
    When OBS Studio starts
    Then the dialog is not shown
    And update.ini is still missing

    Examples:
      | kind        |
      | a file      |
      | a directory |

  @SP-02002.9 @xvfb
  Scenario Outline: No fetch is made without check_for_updates true
    Given update.ini has "version" set to the plugin version and <check> in its section "[update]"
    When OBS Studio starts
    Then the dialog is not shown
    And no fetch is made

    Examples:
      | check                        |
      | "check_for_updates" false    |
      | no "check_for_updates"       |
