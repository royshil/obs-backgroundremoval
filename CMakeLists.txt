# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28...3.30)

option(BUILD_TESTING "Whether to build testing" OFF)
option(ENABLE_UPDATE_CHECKER "Enable update checker" OFF)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Deployment target [macOS]")

project(obs-backgroundremoval VERSION 2.1.0 LANGUAGES C CXX)

if(NOT DEFINED PLUGIN_VERSION)
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PLUGIN_VERSION LIMIT_COUNT 1)
endif()
# PLUGIN_VERSION is a semantic version, maybe a pre-release of PROJECT_VERSION.
string(REPLACE "." "\\." project_version_pattern "${PROJECT_VERSION}")
if(NOT PLUGIN_VERSION MATCHES "^${project_version_pattern}([-+][0-9A-Za-z.-]+)*$")
    message(FATAL_ERROR "VERSION ${PLUGIN_VERSION} is not ${PROJECT_VERSION} or a pre-release of it")
endif()

set(PLUGIN_DISPLAY_NAME "OBS Background Removal")
set(PLUGIN_COPYRIGHT "Copyright (C) 2021-2026 Roy Shilkrot; Copyright (C) 2023-2026 Kaito Udagawa")
set(PLUGIN_AUTHOR "Roy Shilkrot")
set(PLUGIN_EMAIL "roy.shil@gmail.com")
set(PLUGIN_BUNDLE_ID "com.royshilkrot.obs-backgroundremoval")

if(NOT DEFINED PLUGIN_BUILD_NUMBER)
    if(DEFINED ENV{GITHUB_RUN_ID})
        set(PLUGIN_BUILD_NUMBER "$ENV{GITHUB_RUN_ID}")
    else()
        set(PLUGIN_BUILD_NUMBER "1")
    endif()
endif()

include(CTest)
include(FetchContent)
include(GNUInstallDirs)

# MARK: - Plugin dependencies

# MARK: OBS dependencies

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

find_package(Qt6 COMPONENTS Widgets REQUIRED)

# MARK: cURL dependency

# libcurl 7.84.0 or later, whose curl_global_init is thread-safe, so that the fetch thread can call it (SP-00019).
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
        src/resources.cpp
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

# Only the latest-version fetch needs the network and libcurl. Without the update checker, src/PluginGlobal/PluginLoader.cpp
# leaves the fetch out through PLUGIN_ENABLE_UPDATE_CHECKER, and src/PluginGlobal/PluginVersion+UpdateChecker.cpp is not
# built.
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

# MARK: Logo

# The About dialog shows docs/logo.svg from these bytes, embedded as the license texts are, so that the plugin installs no
# data file for it.
block()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS docs/logo.svg)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/docs/logo.svg" logo_content)
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/include/docs/logo.svg.inc" CONTENT "R\"AZBYCX(@logo_content@)AZBYCX\"" @ONLY)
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

# MARK: - Packaging

# MARK: Plugin installation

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
else()
    # OBS plugins SHOULD NOT have a `lib` prefix for their shared libraries
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES PREFIX "")

    # cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build && sudo cmake --install build
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-plugins")
    # The DEB package alone takes the copyright and changelog files that Debian asks for.
    if(CPACK_GENERATOR STREQUAL "DEB")
        install(
            FILES packaging/debian/copyright "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian.gz"
            DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/${CMAKE_PROJECT_NAME}"
        )
    elseif(CPACK_GENERATOR STREQUAL "RPM")
        # The RPM package alone takes the license texts, which Fedora keeps in /usr/share/licenses.
        install(FILES LICENSE NOTICE LICENSES/Apache-2.0.txt LICENSES/CC0-1.0.txt DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}")
    endif()

    # cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build && cmake --install build --prefix ~/.config/obs-studio/plugins/obs-backgroundremoval --component UserPlugin
    install(TARGETS "${CMAKE_PROJECT_NAME}" LIBRARY DESTINATION "bin/64bit" COMPONENT UserPlugin EXCLUDE_FROM_ALL)
endif()

# MARK: Packaging configuration

set(CPACK_PACKAGE_NAME "${CMAKE_PROJECT_NAME}")
# A pre-release follows a tilde, so that Debian and RPM order 2.0.0~beta.0 before 2.0.0.
string(REGEX REPLACE "^([0-9]+\\.[0-9]+\\.[0-9]+)-" "\\1~" PLUGIN_PACKAGE_VERSION "${PLUGIN_VERSION}")
set(CPACK_PACKAGE_VERSION "${PLUGIN_PACKAGE_VERSION}")
set(CPACK_PACKAGE_CONTACT "${PLUGIN_AUTHOR} <${PLUGIN_EMAIL}>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Portrait background removal for OBS Studio")
# Debian wants the lines of a description to fit in 80 columns.
set(CPACK_PACKAGE_DESCRIPTION "A plugin for OBS Studio that allows you to replace the background in portrait\nimages and video.")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/royshil/obs-backgroundremoval")

set(CPACK_ARCHIVE_THREADS 0)
if(NOT WIN32)
    # The WIX generator does not support DESTDIR.
    set(CPACK_SET_DESTDIR TRUE)
endif()
set(CPACK_VERBATIM_VARIABLES TRUE)

set(CPACK_DEBIAN_COMPRESSION_TYPE xz)
set(CPACK_DEBIAN_PACKAGE_SECTION video)
# The Debian revision. The package is rebuilt only for a new version of the plugin, so the revision stays 1.
set(CPACK_DEBIAN_PACKAGE_RELEASE 1)
set(CPACK_DEBIAN_DEBUGINFO_PACKAGE TRUE)
# The dependencies of the DEB package, written out rather than found by dpkg-shlibdeps, so that one package installs on
# Ubuntu 24.04 and later and on Debian Stable. The lower bounds are the versions in Ubuntu 24.04, the oldest release
# supported, on which the package is built: OBS Studio 30.0.2 and Qt 6.4. Ubuntu 24.04 names the Qt GUI and Widgets
# packages with t64, and later releases without it. The C and C++ runtimes take the versions of Ubuntu 24.04 too, which
# every supported release has or newer.
set(PLUGIN_DEBIAN_DEPENDS
    "libc6 (>= 2.39)"
    "libgcc-s1 (>= 14)"
    "libstdc++6 (>= 14)"
    "libobs0t64 (>= 30.0.2)"
    "libqt6core6t64 (>= 6.4.0)"
    "libqt6gui6t64 (>= 6.4.0) | libqt6gui6 (>= 6.4.0)"
    "libqt6widgets6t64 (>= 6.4.0) | libqt6widgets6 (>= 6.4.0)"
)
if(ENABLE_UPDATE_CHECKER)
    list(APPEND PLUGIN_DEBIAN_DEPENDS "libcurl4t64 (>= 7.84.0)")
endif()
list(JOIN PLUGIN_DEBIAN_DEPENDS ", " CPACK_DEBIAN_PACKAGE_DEPENDS)
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT" CACHE STRING "DEB package file name")
if(CPACK_GENERATOR STREQUAL "DEB")
    # Debian requires changelog.Debian.gz, compressed with gzip -9n.
    string(TIMESTAMP PLUGIN_DEBIAN_CHANGELOG_DATE "%a, %d %b %Y %H:%M:%S +0000" UTC)
    configure_file(packaging/debian/changelog.in "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian" @ONLY)
    execute_process(
        COMMAND gzip -9nc "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian"
        OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/changelog.Debian.gz"
        COMMAND_ERROR_IS_FATAL ANY
    )
endif()

# The RPM package is built on the oldest Fedora still supported, Fedora 44, so that one package installs on it and on the
# later releases: Qt marks a binary with the version of Qt it was built with, and rpmbuild makes that the lower bound.
# rpmbuild finds the dependencies from the libraries the plugin links, as it does for the packages of Fedora, and the
# plugin provides no library to other packages. Like the files that only the RPM package installs, these settings apply
# when the build is configured for the RPM generator.
if(CPACK_GENERATOR STREQUAL "RPM")
    set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later AND Apache-2.0 AND CC0-1.0")
    set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}")
    set(CPACK_RPM_PACKAGE_VENDOR "${PLUGIN_AUTHOR}")
    # The package is rebuilt only for a new version of the plugin, so the release stays 1, followed by the Fedora
    # version.
    set(CPACK_RPM_PACKAGE_RELEASE 1)
    set(CPACK_RPM_PACKAGE_RELEASE_DIST ON)
    set(CPACK_RPM_PACKAGE_AUTOREQ yes)
    set(CPACK_RPM_PACKAGE_AUTOPROV no)
    set(CPACK_RPM_FILE_NAME "RPM-DEFAULT")
    # The package installs to the paths it was built for, as CPACK_SET_DESTDIR makes it.
    set(CPACK_PACKAGE_RELOCATABLE OFF)

    # debugedit rewrites the source paths in the debug info in place, so the path of the sources in the debuginfo
    # package must be no longer than the path of the source directory. The workspace of GitHub Actions is long enough;
    # a shorter checkout gets no debuginfo package rather than a failure. The build directory holds no source to keep.
    set(CPACK_RPM_BUILD_SOURCE_DIRS_PREFIX "/usr/src/debug/${CMAKE_PROJECT_NAME}")
    set(CPACK_BUILD_SOURCE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}")
    string(LENGTH "${CMAKE_CURRENT_SOURCE_DIR}" PLUGIN_RPM_SOURCE_DIR_LENGTH)
    string(LENGTH "${CPACK_RPM_BUILD_SOURCE_DIRS_PREFIX}/src_0" PLUGIN_RPM_DEBUG_SOURCE_DIR_LENGTH)
    if(PLUGIN_RPM_SOURCE_DIR_LENGTH LESS PLUGIN_RPM_DEBUG_SOURCE_DIR_LENGTH)
        message(STATUS "No debuginfo RPM: the source directory needs a path of ${PLUGIN_RPM_DEBUG_SOURCE_DIR_LENGTH} characters or more")
    else()
        set(CPACK_RPM_DEBUGINFO_PACKAGE ON)
    endif()

    # obs-studio-libs owns the directory of the plugins, and filesystem that of the licenses.
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION "${CMAKE_INSTALL_FULL_LIBDIR}/obs-plugins" "${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses")
    set(PLUGIN_RPM_LICENSE_DIR "${CMAKE_INSTALL_FULL_DATAROOTDIR}/licenses/${CMAKE_PROJECT_NAME}")
    set(CPACK_RPM_USER_FILELIST
        "%license ${PLUGIN_RPM_LICENSE_DIR}/LICENSE"
        "%license ${PLUGIN_RPM_LICENSE_DIR}/NOTICE"
        "%license ${PLUGIN_RPM_LICENSE_DIR}/Apache-2.0.txt"
        "%license ${PLUGIN_RPM_LICENSE_DIR}/CC0-1.0.txt"
    )

    string(TIMESTAMP PLUGIN_RPM_CHANGELOG_DATE "%a %b %d %Y" UTC)
    configure_file(packaging/rpm/changelog.in "${CMAKE_CURRENT_BINARY_DIR}/rpm-changelog" @ONLY)
    set(CPACK_RPM_CHANGELOG_FILE "${CMAKE_CURRENT_BINARY_DIR}/rpm-changelog")
endif()

if(APPLE)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/packaging/pkg/Distribution.xml.in" "${CMAKE_CURRENT_BINARY_DIR}/Distribution" @ONLY)
elseif(WIN32)
    # cpack -G WIX --config build/CPackConfig.cmake -C RelWithDebInfo, with the wix .NET tool of WiX Toolset v7 and its
    # WixToolset.UI.wixext extension. WiX Toolset v7 builds only once its Open Source Maintenance Fee EULA is accepted.
    set(CPACK_WIX_VERSION 4)
    set(CPACK_WIX_BUILD_EXTRA_FLAGS -acceptEula wix7)
    set(CPACK_PACKAGE_NAME "${PLUGIN_DISPLAY_NAME}")
    set(CPACK_PACKAGE_VENDOR "${PLUGIN_AUTHOR}")
    set(CPACK_PACKAGE_FILE_NAME "${CMAKE_PROJECT_NAME}-${PLUGIN_VERSION}-windows-x64")
    # An MSI version has only three numbers, so every pre-release of a version is that version. The same version may
    # replace itself, so a later pre-release, or the release, still upgrades an earlier pre-release.
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_WIX_UPGRADE_GUID "A72CD086-483D-4B66-AED8-6198B6BA103B")
    # The plugin directory of the installation above: C:\ProgramData\obs-studio\plugins\obs-backgroundremoval.
    set(CPACK_WIX_INSTALL_SCOPE perMachine)
    set(CPACK_WIX_ROOT_FOLDER_ID CommonAppDataFolder)
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "obs-studio/plugins")
    set(CPACK_WIX_UI_REF WixUI_Minimal)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt" COPYONLY)
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt")
    # Every pre-release DLL has the same file version, so files of an earlier ZIP installation would otherwise be kept.
    set(CPACK_WIX_PROPERTY_REINSTALLMODE amus)
endif()

include(CPack)
