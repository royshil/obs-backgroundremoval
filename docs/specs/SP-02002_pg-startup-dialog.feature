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
    And "update.ini" means the file of that name in the config directory of the plugin
    And "the dialog is shown" means that the plugin logs "[obs-backgroundremoval] The About dialog is shown on startup"
    And "the dialog is not shown" means that the plugin logs "[obs-backgroundremoval] The About dialog is not shown on startup"
    And "a fetch is made" means that the plugin logs "[obs-backgroundremoval] Fetching the latest version"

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

  @SP-02002.6 @xvfb
  Scenario: The next startup declines
    Given update.ini is missing
    When OBS Studio starts, and then starts again
    Then the dialog is shown on the first startup only
    And a fetch is made on the second startup
    And update.ini has "version" set to the plugin version
