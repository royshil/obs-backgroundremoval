# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# MPLSApplet: an SDL3 app and small tools that evaluate MediaPipe Selfie Segmenter (landscape) and the mask compositor
# outside OBS. A project of its own; the plugin does not build it. The checks run on the renderer OBS Studio runs on
# by default: OpenGL on macOS and Linux, Direct3D 11 on Windows, and so does the app, which needs SDL 3.4 or later
# installed on the system, such as the sdl3 package of Homebrew; without it, only the checks are built. On Linux the app
# needs libjpeg-turbo besides. See README.md.

cmake_minimum_required(VERSION 3.28)

project(MPLSApplet LANGUAGES CXX)

set(PLUGIN_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../src")
set(MPLS_SOURCE_DIR "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/MediaPipeLandscapeShader")
set(COMPOSITOR_SOURCE_DIR "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/MaskCompositor")

# The network and the weights, compiled from the sources of the plugin.
add_library(MPLSModel STATIC "${MPLS_SOURCE_DIR}/MPLSNetwork.cpp" "${MPLS_SOURCE_DIR}/generated/MPLSWeights.generated.cpp")
target_include_directories(MPLSModel PUBLIC "${PLUGIN_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")

# What the check of the network needs besides the backend: the command line, the PPM and the PGMs, and the comparison
# with a reference.
add_library(MPLSCheckSupport STATIC MPLSCheckSupport.cpp)
target_link_libraries(MPLSCheckSupport PUBLIC MPLSModel)

set(TARGETS MPLSModel MPLSCheckSupport)

if(WIN32)
    # The Direct3D 11 backends of the network and the compositor, kept in the sources of the plugin beside the backends
    # they port, and the device that runs them without libobs.
    add_library(MPLSD3D11 STATIC D3D11Device.cpp "${MPLS_SOURCE_DIR}/MPLSOpsD3D11.cpp" "${COMPOSITOR_SOURCE_DIR}/MaskCompositorOpsD3D11.cpp")
    target_link_libraries(MPLSD3D11 PUBLIC MPLSModel d3d11 dxgi d3dcompiler)

    # MPLSD3D11Check: evaluates the network on an image and compares the probability with a reference.
    add_executable(MPLSD3D11Check MPLSD3D11Check.cpp)
    target_link_libraries(MPLSD3D11Check PRIVATE MPLSD3D11 MPLSCheckSupport)

    list(APPEND TARGETS MPLSD3D11 MPLSD3D11Check)
else()
    # The OpenGL backends of the network and the compositor, kept in the sources of the plugin beside the backends they
    # port, and the offscreen OpenGL 4.1 core context that runs them without libobs: CGL on macOS, EGL on Linux.
    add_library(MPLSOpenGL STATIC "${MPLS_SOURCE_DIR}/MPLSOpsOpenGL.cpp" "${COMPOSITOR_SOURCE_DIR}/MaskCompositorOpsOpenGL.cpp")

    if(APPLE)
        target_sources(MPLSOpenGL PRIVATE OpenGLContext+CGL.cpp)
        target_link_libraries(MPLSOpenGL PUBLIC MPLSModel "-framework OpenGL")
    else()
        find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
        target_sources(MPLSOpenGL PRIVATE OpenGLContext+EGL.cpp)
        target_link_libraries(MPLSOpenGL PUBLIC MPLSModel OpenGL::OpenGL OpenGL::EGL)
    endif()

    # MPLSOpenGLCheck: evaluates the network on an image and compares the probability with a reference.
    add_executable(MPLSOpenGLCheck MPLSOpenGLCheck.cpp)
    target_link_libraries(MPLSOpenGLCheck PRIVATE MPLSOpenGL MPLSCheckSupport)

    list(APPEND TARGETS MPLSOpenGL MPLSOpenGLCheck)
endif()

# InferenceGateCheck runs the inference gate over a recording of model inputs, with no GPU. The tests of the gate itself
# are those of the plugin, SP-01026.
add_executable(InferenceGateCheck InferenceGateCheck.cpp)
# InferenceGate.hpp is the gate of the plugin.
target_include_directories(InferenceGateCheck PRIVATE "${PLUGIN_SOURCE_DIR}")
list(APPEND TARGETS InferenceGateCheck)

# MPLSApplet: an SDL3 app that evaluates the network on the frames of a camera and draws them with the compositor.
find_package(SDL3 3.4 CONFIG)
if(SDL3_FOUND)
    add_executable(MPLSApplet MPLSApplet.cpp "${COMPOSITOR_SOURCE_DIR}/MaskCompositor.cpp")
    target_link_libraries(MPLSApplet PRIVATE SDL3::SDL3)
    if(WIN32)
        target_sources(MPLSApplet PRIVATE AppletGraphics+D3D11.cpp)
        target_link_libraries(MPLSApplet PRIVATE MPLSD3D11)
        # The DLL of SDL beside the app, which Windows looks for there.
        add_custom_command(
            TARGET MPLSApplet
            POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:MPLSApplet> $<TARGET_FILE_DIR:MPLSApplet>
            COMMAND_EXPAND_LISTS
        )
    else()
        target_sources(MPLSApplet PRIVATE AppletGraphics+OpenGL.cpp)
        target_link_libraries(MPLSApplet PRIVATE MPLSOpenGL)
        if(APPLE)
            # An app of its own, so that macOS asks for the camera on its behalf and it can be driven as an app.
            set_target_properties(
                MPLSApplet
                PROPERTIES
                    MACOSX_BUNDLE TRUE
                    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/MPLSApplet.Info.plist.in"
                    MACOSX_BUNDLE_GUI_IDENTIFIER "com.royshilkrot.obs-backgroundremoval.MPLSApplet"
                    MACOSX_BUNDLE_BUNDLE_NAME "MPLSApplet"
            )
            # The linker signs the executable alone; the bundle is signed with its Info.plist, ad hoc unless an identity
            # is given. macOS keeps the permission of the camera across builds only for an identity.
            set(MPLSAPPLET_CODESIGN_IDENTITY "-" CACHE STRING "The identity codesign signs MPLSApplet.app with")
            add_custom_command(
                TARGET MPLSApplet
                POST_BUILD
                COMMAND codesign --force --sign "${MPLSAPPLET_CODESIGN_IDENTITY}" $<TARGET_BUNDLE_DIR:MPLSApplet>
            )
        else()
            # SDL cannot decode the Motion JPEG of UVC cameras, which leave out the Huffman tables. Found by pkg-config,
            # for not every distribution ships the CMake package of libjpeg-turbo.
            find_package(PkgConfig REQUIRED)
            pkg_check_modules(TurboJPEG REQUIRED IMPORTED_TARGET libturbojpeg>=3.0)
            target_link_libraries(MPLSApplet PRIVATE PkgConfig::TurboJPEG)
        endif()
    endif()
    list(APPEND TARGETS MPLSApplet)
else()
    message(STATUS "SDL 3 is not found: MPLSApplet is not built")
endif()

foreach(target IN LISTS TARGETS)
    set_target_properties(
        ${target}
        PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    )
    if(MSVC)
        target_compile_options(
            ${target}
            PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor
        )
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    if(WIN32)
        # The checks use std::fopen() and std::getenv() of the standard library, which the CRT of MSVC deprecates.
        target_compile_definitions(
            ${target}
            PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
        )
    endif()
endforeach()
