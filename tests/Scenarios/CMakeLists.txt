# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# Plugin user scenario cases, docs/specs/SP-02xxx, that start OBS Studio with a prepared config
# directory. Linux only, where OBS Studio takes its config directory from XDG_CONFIG_HOME, and only
# when OBS Studio is installed; it renders on the X display in DISPLAY.

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(OBS_EXECUTABLE obs)
    if(OBS_EXECUTABLE)
        add_executable(ScenarioTest ScenarioTestMain.cpp StartupDialogScenarioTest.cpp)
        target_include_directories(ScenarioTest PRIVATE "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/tests/vendor/doctest")
        target_compile_features(ScenarioTest PRIVATE cxx_std_20)
        target_compile_definitions(
            ScenarioTest
            PRIVATE
                OBS_EXECUTABLE="${OBS_EXECUTABLE}"
                PLUGIN_FILE="$<TARGET_FILE:obs-backgroundremoval>"
                PLUGIN_DATA_DIR="${PROJECT_SOURCE_DIR}/data"
                PLUGIN_VERSION="${PLUGIN_VERSION}"
        )
        add_dependencies(ScenarioTest obs-backgroundremoval)
        set(SCENARIO_CASES
            SP-02002.1
            SP-02002.2
            SP-02002.3
            SP-02002.4
            SP-02002.5
            SP-02002.6
            SP-02002.7
            SP-02002.8
            SP-02002.9
        )
        foreach(SPEC_CASE IN LISTS SCENARIO_CASES)
            add_test(NAME "${SPEC_CASE}" COMMAND ScenarioTest "--test-case=${SPEC_CASE} *")
        endforeach()
        set_tests_properties(
            ${SCENARIO_CASES}
            PROPERTIES TIMEOUT 600 LABELS scenario RESOURCE_LOCK gpu
        )
    else()
        message(STATUS "OBS Studio was not found, so the scenario cases of SP-02xxx are not built.")
    endif()
endif()
