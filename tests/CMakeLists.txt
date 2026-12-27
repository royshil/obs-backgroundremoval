# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

if(MSVC)
    # The doctest forward declarations do not match the Visual Studio 2026 STL.
    add_compile_definitions(DOCTEST_CONFIG_USE_STD_HEADERS)
endif()

# The OBS Studio release that the vendored headers and import libraries are taken from. Tests that run
# libobs load obs.dll and its dependencies from OBS_TEST_BIN_DIR.
if(WIN32)
    FetchContent_Declare(
        obs-studio-windows
        URL https://github.com/obsproject/obs-studio/releases/download/30.2.3/OBS-Studio-30.2.3-Windows.zip
        URL_HASH SHA256=c5bf721258f6d8b2342ed39f04e65cdd3a07a9d1300654471d4be91d87fee65b
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(obs-studio-windows)
    set(OBS_TEST_ROOT "${obs-studio-windows_SOURCE_DIR}")
    set(OBS_TEST_BIN_DIR "${OBS_TEST_ROOT}/bin/64bit")
endif()

# On macOS the plugin only links libobs as a stub library, so the tests load libobs, the renderer in
# TESTING_GS_BACKEND at runtime and the OBS Studio modules from an installed OBS Studio. The tests
# are linked with OBS_MACOS_FRAMEWORKS_DIR as a run path, so that the install names of libobs,
# obs-frontend-api and Qt resolve without DYLD_FRAMEWORK_PATH.
if(APPLE)
    # OBS Studio can be installed after the test binaries are built.
    set(OBS_MACOS_FRAMEWORKS_DIR "/Applications/OBS.app/Contents/Frameworks")
    set(OBS_MACOS_PLUGINS_DIR "/Applications/OBS.app/Contents/PlugIns")
endif()

# Apply the plugin's compile and link options without inheriting its link libraries.
function(target_use_plugin_options TARGET_NAME)
    target_link_libraries("${TARGET_NAME}" PRIVATE $<COMPILE_ONLY:obs-backgroundremoval_pluginlibs>)
    target_link_options("${TARGET_NAME}" PRIVATE $<TARGET_PROPERTY:obs-backgroundremoval_pluginlibs,INTERFACE_LINK_OPTIONS>)
endfunction()

include(SpecTests.cmake)

add_custom_target(smoke-tests)

add_executable(
    HostlessSmokeTest
    HostlessTestMain.cpp
    BackgroundRemoval/DualFilterKernelTest.cpp
    BackgroundRemoval/BlurVarianceTest.cpp
    BackgroundRemoval/InferenceGateRuleTest.cpp
    BackgroundRemoval/InferenceGateDistributionTest.cpp
    BackgroundRemoval/InferenceStreamTest.cpp
    PluginGlobal/SemVerTest.cpp
    PluginLocale/PluginLocaleTest.cpp
)
target_include_directories(HostlessSmokeTest PRIVATE "${PLUGIN_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/doctest")
target_use_plugin_options(HostlessSmokeTest)
target_compile_features(HostlessSmokeTest PRIVATE cxx_std_20)
# Reuse compiled locale objects without inheriting the archive target's libobs and Qt libraries.
target_link_libraries(HostlessSmokeTest PRIVATE plugin-support "$<TARGET_FILE:obs-backgroundremoval_pluginlibs>")
add_dependencies(HostlessSmokeTest obs-backgroundremoval_pluginlibs)
add_spec_tests(
    HostlessSmokeTest
    ""
    SP-01002.1
    SP-01002.2
    SP-01002.3
    SP-01003.1
    SP-01003.2
    SP-01003.3
    SP-01003.4
    SP-01021.1
    SP-01021.2
    SP-01021.3
    SP-01021.4
    SP-01021.5
    SP-01021.6
    SP-01021.7
    SP-01021.8
    SP-01021.9
    SP-01021.10
    SP-01021.11
    SP-01023.1
    SP-01023.4
    SP-01023.5
    SP-01023.6
    SP-01023.7
    SP-01025.7
    SP-01026.1
    SP-01026.2
    SP-01026.3
    SP-01026.4
    SP-01026.5
    SP-01026.6
    SP-01026.7
    SP-01026.8
    SP-01026.9
    SP-01037.1
    SP-01037.2
    SP-01037.3
    SP-01037.4
    SP-01037.5
    SP-01037.6
    SP-01037.7
)

# The startup decision reads and writes files through the utilities of libobs, without starting the OBS core.
add_executable(StartupDecisionTest HostlessTestMain.cpp PluginGlobal/StartupDecisionTest.cpp)
target_include_directories(StartupDecisionTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/doctest")
target_link_libraries(StartupDecisionTest PRIVATE obs-backgroundremoval_pluginlibs)
add_spec_tests(
    StartupDecisionTest
    ""
    SP-01034.1
    SP-01034.2
    SP-01034.3
    SP-01034.4
    SP-01034.5
    SP-01034.6
    SP-01034.7
)
if(WIN32)
    set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_TEST_BIN_DIR}")
elseif(APPLE)
    set_target_properties(StartupDecisionTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
endif()

add_subdirectory(BackgroundRemoval)
add_subdirectory(Scenarios)
add_subdirectory(UI)

get_property(registered_smoke GLOBAL PROPERTY SPEC_REGISTERED_SMOKE_CASES)
foreach(case_id IN LISTS SPEC_SMOKE_CASES)
    set(backend "${SPEC_SMOKE_BACKEND_${case_id}}")
    if(backend)
        if(TARGET BackgroundRemovalObsTest AND backend IN_LIST SPEC_PLATFORM_BACKENDS AND NOT "${case_id}.${backend}" IN_LIST registered_smoke)
            message(FATAL_ERROR "${case_id} has no CTest smoke test for ${backend}")
        endif()
    elseif(NOT case_id IN_LIST registered_smoke)
        message(FATAL_ERROR "${case_id} is tagged @smoke but has no CTest test in this build")
    endif()
endforeach()
