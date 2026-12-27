# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28...3.30)

option(BUILD_TESTING "Whether to build testing" OFF)
option(ENABLE_UPDATE_CHECKER "Enable update checker" OFF)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Deployment target [macOS]")
set(PLUGIN_BUILD_NUMBER "1" CACHE STRING "Build number for the macOS plugin bundle")
set(PLUGIN_VERSION_SUFFIX "" CACHE STRING "SemVer suffix including its leading separator, e.g. -rc.1+ci.42")

set(PLUGIN_DISPLAY_NAME "obs-backgroundremoval")
set(PLUGIN_COPYRIGHT "Copyright (C) 2021-2026 Roy Shilkrot; Copyright (C) 2023-2026 Kaito Udagawa")
set(PLUGIN_AUTHOR "Roy Shilkrot")
set(PLUGIN_EMAIL "roy.shil@gmail.com")
set(PLUGIN_BUNDLE_ID "com.royshilkrot.obs-backgroundremoval")
set(PLUGIN_WIX_UPGRADE_GUID "A72CD086-483D-4B66-AED8-6198B6BA103B")

project(obs-backgroundremoval VERSION 2.1.1 LANGUAGES C CXX)

include(CTest)
include(FetchContent)
include(GNUInstallDirs)

set(PLUGIN_VERSION "${PROJECT_VERSION}${PLUGIN_VERSION_SUFFIX}")

if(DEFINED GITHUB_OUTPUT AND NOT GITHUB_OUTPUT STREQUAL "")
    file(APPEND "${GITHUB_OUTPUT}" "PLUGIN_VERSION=${PLUGIN_VERSION}\n" "PLUGIN_BUILD_NUMBER=${PLUGIN_BUILD_NUMBER}\n" "PLUGIN_BUNDLE_ID=${PLUGIN_BUNDLE_ID}\n")
endif()

# MARK: - Plugin dependencies

if(WIN32)
    FetchContent_Declare(
        obs-deps-qt6
        URL https://github.com/obsproject/obs-deps/releases/download/2024-05-08/windows-deps-qt6-2024-05-08-x64.zip
        URL_HASH SHA256=8f459af5115ce081ae24b108712327e113893f250e14a902b1bd188b43873ed1
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
elseif(APPLE)
    FetchContent_Declare(
        obs-deps-qt6
        URL https://github.com/obsproject/obs-deps/releases/download/2026-07-15/macos-deps-qt6-2026-07-15-universal.tar.xz
        URL_HASH SHA256=d4b8058612a7067e44b2205fe7925ee24e9ec6b15ac8c29d3e6230c70030b102
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
endif()

if(WIN32 OR APPLE)
    if(APPLE)
        find_package(libobs QUIET)
        find_package(obs-frontend-api QUIET)
        if(libobs_FOUND)
            message(STATUS "Using system libobs ${libobs_VERSION}: ${libobs_DIR}")
        endif()
        if(obs-frontend-api_FOUND)
            message(STATUS "Using system obs-frontend-api ${obs-frontend-api_VERSION}: ${obs-frontend-api_DIR}")
        endif()
    endif()

    if(NOT libobs_FOUND AND NOT obs-frontend-api_FOUND)
        message(STATUS "Using vendored libobs and obs-frontend-api")
        add_library(OBS::libobs INTERFACE IMPORTED)
        target_include_directories(OBS::libobs INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obsproject/obs-studio/libobs")
        add_library(OBS::obs-frontend-api INTERFACE IMPORTED)
        target_include_directories(OBS::obs-frontend-api INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obsproject/obs-studio/UI/obs-frontend-api")
        target_link_libraries(OBS::obs-frontend-api INTERFACE OBS::libobs)

        if(WIN32)
            target_link_libraries(OBS::libobs INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obs-deps/lib/x64-windows/obs.lib")
            target_link_libraries(OBS::obs-frontend-api INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obs-deps/lib/x64-windows/obs-frontend-api.lib")
        endif()

        if(WIN32 AND ENABLE_UPDATE_CHECKER)
            add_library(CURL::libcurl INTERFACE IMPORTED)
            target_include_directories(CURL::libcurl INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/curl/curl/include")
            target_link_libraries(CURL::libcurl INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obs-deps/lib/x64-windows/libcurl_imp.lib")
        endif()

        if(APPLE)
            target_link_libraries(OBS::libobs INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obs-deps/lib/universal-macos/libobs.tbd")
            target_link_libraries(OBS::obs-frontend-api INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/obs-deps/lib/universal-macos/obs-frontend-api.tbd")
        endif()

        FetchContent_MakeAvailable(obs-deps-qt6)
        list(PREPEND CMAKE_PREFIX_PATH "${obs-deps-qt6_SOURCE_DIR}")
        find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets PATHS "${obs-deps-qt6_SOURCE_DIR}" NO_DEFAULT_PATH)

        set(libobs_FOUND TRUE)
        set(obs-frontend-api_FOUND TRUE)
    endif()

    if(NOT libobs_FOUND)
        message(FATAL_ERROR "libobs not found, and vendor setup failed.")
    endif()

    if(NOT obs-frontend-api_FOUND)
        message(FATAL_ERROR "obs-frontend-api not found, and vendor setup failed.")
    endif()
else()
    find_package(libobs REQUIRED)
    find_package(obs-frontend-api REQUIRED)
endif()

if(NOT TARGET Qt6::Widgets)
    find_package(Qt6 COMPONENTS Widgets REQUIRED)
endif()

if(ENABLE_UPDATE_CHECKER AND NOT TARGET CURL::libcurl)
    find_package(CURL 7.84.0 REQUIRED)
endif()

# MARK: - Plugin main

# MARK: Plugin support

add_library(plugin-support INTERFACE)
target_compile_definitions(plugin-support INTERFACE PLUGIN_VERSION="${PLUGIN_VERSION}")
if(ENABLE_UPDATE_CHECKER)
    target_compile_definitions(plugin-support INTERFACE PLUGIN_ENABLE_UPDATE_CHECKER)
endif()
target_include_directories(plugin-support INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")

if(MSVC)
    target_compile_options(
        plugin-support
        INTERFACE /utf-8 /Zc:preprocessor $<$<COMPILE_LANGUAGE:CXX>:/permissive-> $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus> /W4 /WX
    )
else()
    target_compile_options(
        plugin-support
        INTERFACE -fno-omit-frame-pointer -fstack-protector-strong -Wall -Wextra -Werror
    )
endif()

# MARK: Plugin pluginlibs

add_library(${CMAKE_PROJECT_NAME}_pluginlibs STATIC)
target_compile_features(${CMAKE_PROJECT_NAME}_pluginlibs PUBLIC c_std_17 cxx_std_20)
target_include_directories(${CMAKE_PROJECT_NAME}_pluginlibs PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/include" src)
target_sources(
    ${CMAKE_PROJECT_NAME}_pluginlibs
    PRIVATE
        src/BackgroundRemoval/BackgroundImage/BackgroundImage.cpp
        src/BackgroundRemoval/BackgroundImage/BackgroundImageFile.cpp
        src/BackgroundRemoval/FilterContext.cpp
        src/BackgroundRemoval/MediaPipeLandscapeShader/MPLSCompositor.cpp
        src/BackgroundRemoval/MediaPipeLandscapeShader/MPLSNetwork.cpp
        src/BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.cpp
        src/BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.cpp
        src/BackgroundRemoval/MediaPipeLandscapeShader/generated/MPLSWeights.generated.cpp
        src/PluginGlobal/PluginLoader.cpp
        src/PluginGlobal/UpdateConfig.cpp
        src/PluginLocale/ArSaLocale.cpp
        src/PluginLocale/BnBdLocale.cpp
        src/PluginLocale/EnUsLocale.cpp
        src/PluginLocale/EsEsLocale.cpp
        src/PluginLocale/FrFrLocale.cpp
        src/PluginLocale/HiInLocale.cpp
        src/PluginLocale/ItItLocale.cpp
        src/PluginLocale/JaJpLocale.cpp
        src/PluginLocale/KoKrLocale.cpp
        src/PluginLocale/PtBrLocale.cpp
        src/PluginLocale/RuRuLocale.cpp
        src/PluginLocale/TaInLocale.cpp
        src/PluginLocale/TrTrLocale.cpp
        src/PluginLocale/ZhCnLocale.cpp
        src/PluginLocale/PluginLocale.cpp
        src/UI/AboutDialog.cpp
        src/UI/AboutDialogIntegration.cpp
        src/legal.cpp
)
target_link_libraries(${CMAKE_PROJECT_NAME}_pluginlibs PUBLIC Qt6::Widgets OBS::libobs OBS::obs-frontend-api plugin-support)
set_target_properties(
    ${CMAKE_PROJECT_NAME}_pluginlibs
    PROPERTIES
        C_EXTENSIONS OFF
        CXX_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
)

if(ENABLE_UPDATE_CHECKER)
    target_sources(${CMAKE_PROJECT_NAME}_pluginlibs PRIVATE src/PluginGlobal/PluginVersion+UpdateChecker.cpp)
    target_link_libraries(${CMAKE_PROJECT_NAME}_pluginlibs PUBLIC CURL::libcurl)
endif()

# MARK: License files

set(LICENSE_FILES
    LICENSE
    NOTICE
    LICENSES/Apache-2.0.txt
    LICENSES/CC-BY-4.0.txt
    LICENSES/CC0-1.0.txt
    LICENSES/curl.txt
    LICENSES/GPL-2.0-or-later.txt
    LICENSES/GPL-3.0-or-later.txt
    LICENSES/MIT.txt
)

block()
    foreach(license_file IN LISTS LICENSE_FILES)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${license_file}")
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${license_file}" license_content)
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/include/${license_file}.inc" CONTENT "R\"AZBYCX(@license_content@)AZBYCX\"" @ONLY)
    endforeach()
endblock()

# MARK: Plugin main module

add_library(${CMAKE_PROJECT_NAME} MODULE src/plugin-main.c)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_PROJECT_NAME}_pluginlibs)

if(NOT WIN32 AND NOT APPLE)
    # Hides STL symbols with libstdc++. See SP-00013.
    target_link_options(${CMAKE_PROJECT_NAME} PRIVATE LINKER:--exclude-libs,ALL)
    # Full RELRO: the dynamic linker binds every symbol when it loads the plugin, as OBS Studio asks with RTLD_NOW, and
    # then makes the whole GOT read-only.
    target_link_options(${CMAKE_PROJECT_NAME} PRIVATE LINKER:-z,relro LINKER:-z,now)
endif()

set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES
        C_EXTENSIONS OFF
        CXX_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
)

# MARK: Testing

if(BUILD_TESTING)
    enable_testing()
    set(PLUGIN_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_subdirectory(tests)
endif()

# MARK: - Plugin installation

if(WIN32)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/data/obs-module.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.rc" @ONLY)
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.rc")

    # cmake -B build && cmake --build build --config RelWithDebInfo && cmake --install build --config RelWithDebInfo --prefix "C:\ProgramData\obs-studio\plugins"
    # The same DLL goes to both plugin layouts. OBS Studio 33 and later load <name>/<name>.dll and skip the legacy
    # <name>/bin/64bit/<name>.dll once a module of that name is loaded, without opening it; OBS Studio 32 and earlier
    # load only the legacy one, which OBS Studio 34 is to stop loading.
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "${CMAKE_PROJECT_NAME}")
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "${CMAKE_PROJECT_NAME}/bin/64bit")
elseif(APPLE)
    set_target_properties(
        ${CMAKE_PROJECT_NAME}
        PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION "plugin"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/data/Info.plist.in"
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${PLUGIN_BUNDLE_ID}"
    )

    # cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build --config RelWithDebInfo && cmake --install build --config RelWithDebInfo --prefix ~ && codesign -f -s - -o runtime ~/"Library/Application Support/obs-studio/plugins/obs-backgroundremoval.plugin"
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "Library/Application Support/obs-studio/plugins")
    file(
        CONFIGURE
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Distribution"
        CONTENT
            [=[
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>@PLUGIN_DISPLAY_NAME@</title>
    <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="false" enable_currentUserHome="true" enable_anywhere="false"/>
    <license file="LICENSE" mime-type="text/plain"/>
    <choices-outline>
        <line choice="default"/>
    </choices-outline>
    <choice id="default" title="@CMAKE_PROJECT_NAME@" visible="false">
        <pkg-ref id="@PLUGIN_BUNDLE_ID@"/>
    </choice>
    <pkg-ref id="@PLUGIN_BUNDLE_ID@" version="@PLUGIN_VERSION@" onConclusion="none" auth="none">component.pkg</pkg-ref>
</installer-gui-script>
]=]
        @ONLY
    )
else()
    # OBS plugins SHOULD NOT have a `lib` prefix for their shared libraries
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES PREFIX "")

    # cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && sudo cmake --install build
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-plugins")

    # cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build && cmake --install build --prefix ~/.config/obs-studio/plugins/obs-backgroundremoval --component UserPlugin
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "bin/64bit" COMPONENT UserPlugin EXCLUDE_FROM_ALL)
endif()

# MARK: - Packaging configuration

set(CPACK_VERBATIM_VARIABLES ON)
set(CPACK_PACKAGE_RELOCATABLE OFF)
if(NOT WIN32)
    set(CPACK_SET_DESTDIR ON)
endif()

set(CPACK_PACKAGE_NAME "${CMAKE_PROJECT_NAME}")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "${PLUGIN_AUTHOR}")
set(CPACK_PACKAGE_CONTACT "${PLUGIN_AUTHOR} <${PLUGIN_EMAIL}>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Background removal plugin for OBS Studio")
set(CPACK_PACKAGE_DESCRIPTION
    "An OBS plugin for removing background in portrait images (video),\nmaking it easy to replace the background when recording or streaming."
)
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/royshil/obs-backgroundremoval")

set(CPACK_DEBIAN_COMPRESSION_TYPE xz)
set(CPACK_DEBIAN_PACKAGE_SECTION video)
set(CPACK_DEBIAN_PACKAGE_RELEASE "0~a0" CACHE STRING "DEB package release")
set(CPACK_DEBIAN_DEBUGINFO_PACKAGE ON)

# Ubuntu 26.04 | Ubuntu 24.04 | Debian 13 | Debian 14
string(
    JOIN ", "
    CPACK_DEBIAN_PACKAGE_DEPENDS
    "libc6 (>= 2.39)"
    "libgcc-s1 (>= 14)"
    "libstdc++6 (>= 14)"
    "libobs0t64 (>= 30.0.2)"
    "libqt6core6t64 (>= 6.4.0)"
    "libqt6gui6t64 (>= 6.4.0) | libqt6gui6 (>= 6.4.0)"
    "libqt6widgets6t64 (>= 6.4.0) | libqt6widgets6 (>= 6.4.0)"
    "libcurl4t64 (>= 7.84.0)"
)

set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")

string(TIMESTAMP PLUGIN_DEBIAN_CHANGELOG_DATE "%a, %d %b %Y %H:%M:%S +0000" UTC)
file(
    WRITE "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian"
    "${CPACK_PACKAGE_NAME} (${CPACK_PACKAGE_VERSION}-${CPACK_DEBIAN_PACKAGE_RELEASE}) unstable; urgency=medium\n"
    "\n"
    "  * New upstream release.\n"
    "\n"
    " -- ${CPACK_PACKAGE_CONTACT}  ${PLUGIN_DEBIAN_CHANGELOG_DATE}\n"
)

set(CPACK_WIX_VERSION 4)
set(CPACK_WIX_BUILD_EXTRA_FLAGS -acceptEula wix7)

set(CPACK_WIX_UPGRADE_GUID "${PLUGIN_WIX_UPGRADE_GUID}")

set(CPACK_WIX_INSTALL_SCOPE perMachine)
set(CPACK_WIX_ROOT_FOLDER_ID CommonAppDataFolder)
set(CPACK_PACKAGE_INSTALL_DIRECTORY "obs-studio/plugins")

set(CPACK_WIX_UI_REF WixUI_Minimal)
set(CPACK_WIX_PRODUCT_ICON "${CMAKE_CURRENT_SOURCE_DIR}/docs/favicon.ico")
set(CPACK_WIX_PROPERTY_REINSTALLMODE amus)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt" COPYONLY)
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt")

set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later AND Apache-2.0 AND CC0-1.0")
set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}")
set(CPACK_RPM_PACKAGE_RELEASE "0~a0" CACHE STRING "RPM package release")
set(CPACK_RPM_PACKAGE_AUTOPROV no)
set(CPACK_RPM_FILE_NAME "RPM-DEFAULT")

set(CPACK_BUILD_SOURCE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}")
set(CPACK_RPM_DEBUGINFO_PACKAGE ON)

# obs-studio-libs owns the directory of the plugins, and filesystem that of the licenses.
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION "${CMAKE_INSTALL_FULL_LIBDIR}/obs-plugins" "${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses")
set(CPACK_RPM_USER_FILELIST
    "%license ${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}/LICENSE"
    "%license ${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}/NOTICE"
    "%license ${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}/Apache-2.0.txt"
    "%license ${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}/CC0-1.0.txt"
)

string(TIMESTAMP PLUGIN_RPM_CHANGELOG_DATE "%a %b %d %Y" UTC)
set(CPACK_RPM_CHANGELOG_FILE "${CMAKE_CURRENT_BINARY_DIR}/rpm-changelog")
string(
    CONFIGURE
        [=[
* @PLUGIN_RPM_CHANGELOG_DATE@ @CPACK_PACKAGE_CONTACT@ - @CPACK_PACKAGE_VERSION@-@CPACK_RPM_PACKAGE_RELEASE@
- New upstream release.
]=]
    PLUGIN_RPM_CHANGELOG
    @ONLY
)
file(WRITE "${CPACK_RPM_CHANGELOG_FILE}" "${PLUGIN_RPM_CHANGELOG}")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    execute_process(
        COMMAND gzip -9nc "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian"
        OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian.gz"
        COMMAND_ERROR_IS_FATAL ANY
    )
    install(FILES NOTICE DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/${CMAKE_PROJECT_NAME}" RENAME copyright)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian.gz" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/${CMAKE_PROJECT_NAME}")
    install(FILES LICENSE NOTICE LICENSES/Apache-2.0.txt LICENSES/CC0-1.0.txt DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}")
endif()

include(CPack)
