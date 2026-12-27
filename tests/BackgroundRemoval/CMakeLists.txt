# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# Each CTest test runs one Scenario by its ID.

# The properties callback, the pipeline lifecycle and the background image file use libobs without starting the OBS core.
# The module entry point supplies obs_current_module for the linked plugin code.
add_executable(
    FilterPropertiesTest
    ../HostlessTestMain.cpp
    BackgroundImageFileTest.cpp
    FilterPropertiesTest.cpp
    PipelineLifecycleTest.cpp
    "${PLUGIN_SOURCE_DIR}/plugin-main.c"
)
target_include_directories(FilterPropertiesTest PRIVATE "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/tests/vendor/doctest")
target_compile_definitions(FilterPropertiesTest PRIVATE TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
target_link_libraries(FilterPropertiesTest PRIVATE obs-backgroundremoval_pluginlibs)
add_spec_tests(
    FilterPropertiesTest
    ""
    SP-01027.1
    SP-01028.2
    SP-01033.1
    SP-01035.1
    SP-01035.2
    SP-01035.3
    SP-01035.4
    SP-01036.1
    SP-01036.2
)
if(WIN32)
    set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_TEST_BIN_DIR}")
elseif(APPLE)
    set_target_properties(FilterPropertiesTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
endif()

if(WIN32)
    set(DIRECT_GRAPHICS_BACKEND d3d11)
else()
    set(DIRECT_GRAPHICS_BACKEND opengl)
endif()

# MARK: On the GPU through libobs

# On Windows, libobs and its D3D11 backend from the OBS Studio release fetched in
# tests/CMakeLists.txt, linked through the vendored import library. On Linux, the system libobs and
# its OpenGL backend, rendering on the X display in DISPLAY. On macOS, libobs and its OpenGL backend
# from the installed OBS Studio found in tests/CMakeLists.txt. These tests create a graphics context
# without starting libobs, which the Metal backend cannot do.
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR APPLE)
    add_executable(BackgroundRemovalGpuTest MaskRefinementGpuTest.cpp)
    target_include_directories(
        BackgroundRemovalGpuTest
        PRIVATE "${PLUGIN_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/tests/vendor/doctest"
    )
    target_compile_definitions(BackgroundRemovalGpuTest PRIVATE TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
    target_link_libraries(BackgroundRemovalGpuTest PRIVATE obs-backgroundremoval_pluginlibs)
    target_compile_features(BackgroundRemovalGpuTest PRIVATE cxx_std_20)
    add_spec_tests(
        BackgroundRemovalGpuTest
        "${DIRECT_GRAPHICS_BACKEND}"
        SP-03002.1
        SP-03002.2
        SP-03002.4
        SP-03002.5
        SP-03002.6
        SP-03002.7
        SP-03002.8
        SP-03002.9
        SP-03002.10
        SP-03002.11
    )
    # Tests that render on the GPU share the lock gpu, so that ctest -j never runs two of them at once.
    set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES TIMEOUT 120 RESOURCE_LOCK gpu)
    if(WIN32)
        target_compile_definitions(BackgroundRemovalGpuTest PRIVATE OBS_TEST_BIN_DIR="${OBS_TEST_BIN_DIR}")
        set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_TEST_BIN_DIR}")
    elseif(APPLE)
        target_compile_definitions(BackgroundRemovalGpuTest PRIVATE OBS_MACOS_FRAMEWORKS_DIR="${OBS_MACOS_FRAMEWORKS_DIR}")
        set_target_properties(BackgroundRemovalGpuTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
    endif()
endif()

# MARK: The filter running in libobs

# libobs started headless, with its image source and filters and the built plugin loaded: from the
# OBS Studio release on Windows, from the installed OBS Studio on macOS, and from the system on
# Linux, rendering on the X display in DISPLAY. OBS Studio 33 moved its own modules on Linux from
# obs-plugins to obs-modules/core. On macOS each module is an application-bundle plugin, so both the
# modules and their data are looked for under Contents/PlugIns; see ObsHarness.cpp.
if(WIN32)
    set(OBS_TEST_MODULE_DIR "${OBS_TEST_ROOT}/obs-plugins/64bit")
    set(OBS_TEST_MODULE_DATA_DIR "${OBS_TEST_ROOT}/data/obs-plugins")
elseif(APPLE)
    set(OBS_TEST_MODULE_DIR "${OBS_MACOS_PLUGINS_DIR}")
    set(OBS_TEST_MODULE_DATA_DIR "${OBS_MACOS_PLUGINS_DIR}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Not cached, so that the modules are found again after OBS Studio is upgraded. The data is looked
    # for only in the prefix libobs is installed in, as lib or lib/<multiarch>, and in the layout the
    # modules were found in, so that both come from the same OBS Studio.
    get_target_property(LIBOBS_FILE OBS::libobs LOCATION)
    cmake_path(GET LIBOBS_FILE PARENT_PATH LIBOBS_DIR)
    unset(OBS_TEST_MODULE_DIR CACHE)
    unset(OBS_TEST_MODULE_DATA_DIR CACHE)
    find_path(OBS_TEST_MODULE_DIR NAMES image-source.so PATHS "${LIBOBS_DIR}/obs-modules/core" "${LIBOBS_DIR}/obs-plugins" NO_DEFAULT_PATH NO_CACHE)
    if(OBS_TEST_MODULE_DIR)
        if(OBS_TEST_MODULE_DIR MATCHES "/obs-modules/core/?$")
            set(OBS_TEST_MODULE_DATA_SUFFIX share/obs/obs-modules/core)
        else()
            set(OBS_TEST_MODULE_DATA_SUFFIX share/obs/obs-plugins)
        endif()
        find_path(
            OBS_TEST_MODULE_DATA_DIR
            NAMES image-source
            PATHS "${LIBOBS_DIR}/.." "${LIBOBS_DIR}/../.."
            PATH_SUFFIXES ${OBS_TEST_MODULE_DATA_SUFFIX}
            NO_DEFAULT_PATH
            NO_CACHE
        )
    endif()
    if(NOT OBS_TEST_MODULE_DIR OR NOT OBS_TEST_MODULE_DATA_DIR)
        message(
            WARNING
            "The modules of OBS Studio or their data were not found next to ${LIBOBS_FILE}, so the tests running the filter in libobs are not built."
        )
    endif()
endif()

if(OBS_TEST_MODULE_DIR AND OBS_TEST_MODULE_DATA_DIR)
    add_library(BackgroundRemovalObsHarness OBJECT ObsTestMain.cpp ObsHarness.cpp)
    target_include_directories(
        BackgroundRemovalObsHarness
        PUBLIC "${PLUGIN_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/tests/vendor/doctest"
    )
    target_compile_definitions(
        BackgroundRemovalObsHarness
        PUBLIC
            OBS_TEST_MODULE_DIR="${OBS_TEST_MODULE_DIR}"
            OBS_TEST_MODULE_DATA_DIR="${OBS_TEST_MODULE_DATA_DIR}"
            OBS_TEST_MODULE_SUFFIX="${CMAKE_SHARED_MODULE_SUFFIX}"
            PLUGIN_FILE="$<TARGET_FILE:obs-backgroundremoval>"
            PLUGIN_DATA_DIR="${PROJECT_SOURCE_DIR}/data"
            TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data"
    )
    if(APPLE)
        target_compile_definitions(BackgroundRemovalObsHarness PUBLIC OBS_MACOS_FRAMEWORKS_DIR="${OBS_MACOS_FRAMEWORKS_DIR}")
    elseif(WIN32)
        target_compile_definitions(BackgroundRemovalObsHarness PUBLIC OBS_TEST_ROOT="${OBS_TEST_ROOT}")
    endif()
    target_link_libraries(BackgroundRemovalObsHarness PUBLIC obs-backgroundremoval_pluginlibs)
    target_compile_features(BackgroundRemovalObsHarness PUBLIC cxx_std_20)

    set(smoke_sources "")
    if("opengl" IN_LIST SPEC_PLATFORM_BACKENDS)
        list(APPEND smoke_sources GlslKernelObsTest.cpp)
    endif()
    if("metal" IN_LIST SPEC_PLATFORM_BACKENDS)
        list(APPEND smoke_sources PipelineRenderObsTest.cpp)
    endif()
    if(smoke_sources)
        add_executable(BackgroundRemovalObsSmokeTest ${smoke_sources})
        target_link_libraries(BackgroundRemovalObsSmokeTest PRIVATE BackgroundRemovalObsHarness)
        add_dependencies(BackgroundRemovalObsSmokeTest obs-backgroundremoval)
        if(APPLE)
            set_target_properties(BackgroundRemovalObsSmokeTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
        endif()
        foreach(backend IN LISTS SPEC_PLATFORM_BACKENDS)
            add_spec_tests(
                BackgroundRemovalObsSmokeTest
                "${backend}"
                SP-01030.1
                SP-01030.2
                SP-01030.3
                SP-01030.4
                SP-01031.1
                SP-01031.2
            )
            set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES TIMEOUT 300 RESOURCE_LOCK gpu)
        endforeach()
    endif()

    # The direct filter callbacks in the path-change test link plugin code that needs obs_current_module.
    add_executable(
        BackgroundRemovalObsTest
        BackgroundImageObsTest.cpp
        BackgroundReplacementObsTest.cpp
        NullPipelineObsTest.cpp
        PipelineFailureObsTest.cpp
        FilterSizeObsTest.cpp
        FilterOutputObsTest.cpp
        FrameOnceObsTest.cpp
        FrameOnceBenchObsTest.cpp
        InferenceGateObsTest.cpp
        MPLSOpsEffectBenchObsTest.cpp
        InferenceObsTest.cpp
        PerformanceObsTest.cpp
        "${PLUGIN_SOURCE_DIR}/plugin-main.c"
    )
    target_link_libraries(BackgroundRemovalObsTest PRIVATE BackgroundRemovalObsHarness)
    add_dependencies(BackgroundRemovalObsTest obs-backgroundremoval)
    if(APPLE)
        set_target_properties(BackgroundRemovalObsTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
    endif()

    set(OBS_SPEC_CASES
        SP-01006.1
        SP-01007.1
        SP-01008.1
        SP-01009.1
        SP-01010.1
        SP-01011.1
        SP-01011.2
        SP-01012.1
        SP-01012.2
        SP-01012.3
        SP-01013.1
        SP-01013.2
        SP-01014.1
        SP-01014.2
        SP-01022.1
        SP-01022.2
        SP-01022.4
        SP-01024.1
        SP-01024.2
        SP-01024.3
        SP-01024.4
        SP-01024.5
        SP-01024.6
        SP-01024.7
        SP-01025.1
        SP-01025.3
        SP-01025.4
        SP-01025.5
        SP-01025.8
        SP-01025.9
        SP-01028.1
        SP-01028.3
        SP-02003.1
        SP-02003.2
        SP-02003.4
        SP-02003.5
        SP-02003.6
        SP-02003.7
        SP-02003.8
        SP-02003.9
        SP-02003.10
        SP-02003.11
        SP-02003.12
    )
    # QA reference comparisons, run by CI on the configured renderer.
    set(OBS_QUALITY_CASES
        SP-03003.2
        SP-03003.3
        SP-03004.1
        SP-03004.2
        SP-03004.3
        SP-03004.4
        SP-03005.1
        SP-03005.2
        SP-03005.3
        SP-03005.4
        SP-03006.1
        SP-03007.1
        SP-03007.2
        SP-03007.3
        SP-03008.1
        SP-03008.2
        SP-03008.3
        SP-03008.4
    )
    # QA speed cases require a hardware GPU.
    set(OBS_PERFORMANCE_CASES SP-03001.1 SP-03001.2)

    foreach(backend IN LISTS SPEC_PLATFORM_BACKENDS)
        set(cases ${OBS_SPEC_CASES} ${OBS_QUALITY_CASES} ${OBS_PERFORMANCE_CASES})
        # Metal aborts on the oversized texture descriptor in SP-01029. OpenGL and D3D11 report a failure.
        if(NOT backend STREQUAL "metal")
            list(APPEND cases SP-01029.1 SP-01029.2)
        endif()
        add_spec_tests(BackgroundRemovalObsTest "${backend}" ${cases})
        set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES TIMEOUT 300 RESOURCE_LOCK gpu)
    endforeach()

    if(WIN32)
        set_tests_properties(
            ${SPEC_REGISTERED_TEST_NAMES}
            PROPERTIES WORKING_DIRECTORY "${OBS_TEST_BIN_DIR}" ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_TEST_BIN_DIR}"
        )
    endif()
endif()

if(NOT TARGET BackgroundRemovalObsSmokeTest AND (WIN32 OR APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    add_executable(PluginLoadSmokeTest PluginLoadSmokeTest.c)
    target_link_libraries(PluginLoadSmokeTest PRIVATE OBS::libobs)
    add_dependencies(PluginLoadSmokeTest obs-backgroundremoval)
    target_compile_definitions(PluginLoadSmokeTest PRIVATE PLUGIN_FILE="$<TARGET_FILE:obs-backgroundremoval>" PLUGIN_DATA_DIR="${PROJECT_SOURCE_DIR}/data")
    add_spec_tests(PluginLoadSmokeTest "" SP-01032.1)
    set_tests_properties(${SPEC_REGISTERED_TEST_NAMES} PROPERTIES TIMEOUT 30)
    if(WIN32)
        set_tests_properties(
            ${SPEC_REGISTERED_TEST_NAMES}
            PROPERTIES WORKING_DIRECTORY "${OBS_TEST_BIN_DIR}" ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_TEST_BIN_DIR}"
        )
    elseif(APPLE)
        set_target_properties(PluginLoadSmokeTest PROPERTIES BUILD_RPATH "${OBS_MACOS_FRAMEWORKS_DIR}")
    endif()
endif()
