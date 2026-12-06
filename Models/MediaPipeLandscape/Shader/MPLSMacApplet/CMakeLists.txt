# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# MPLSMacApplet: small tools that evaluate MediaPipe Selfie Segmenter (landscape) and the mask compositor outside OBS,
# on OpenGL. A project of its own on macOS; the plugin does not build it. See README.md.

cmake_minimum_required(VERSION 3.28)

# -[NSApplication activate] is available from macOS 14.
set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "The oldest macOS that MPLSMacApplet runs on")

project(MPLSMacApplet LANGUAGES CXX OBJCXX)

if(NOT APPLE)
    message(FATAL_ERROR "MPLSMacApplet runs only on macOS.")
endif()

set(PLUGIN_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../src")
set(MPLS_SOURCE_DIR "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/MediaPipeLandscapeShader")

# The network and the weights, compiled from the sources of the plugin.
add_library(MPLSModel STATIC "${MPLS_SOURCE_DIR}/MPLSNetwork.cpp" "${MPLS_SOURCE_DIR}/generated/MPLSWeights.generated.cpp")
target_include_directories(MPLSModel PUBLIC "${PLUGIN_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")

# The OpenGL backends of the network and the compositor, kept in the sources of the plugin beside the backends they
# port, and the OpenGL 4.1 core context of the applet that runs them without libobs.
add_library(
    MPLSOpenGL
    STATIC
    OpenGLContext.cpp
    "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/OpenGL/OpenGLSupport.cpp"
    "${MPLS_SOURCE_DIR}/MPLSOpsOpenGL.cpp"
    "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/MaskCompositor/MaskCompositorOpsOpenGL.cpp"
)
target_link_libraries(MPLSOpenGL PUBLIC MPLSModel "-framework OpenGL")

# What the check of the network needs besides the backend: the command line, the image, the PGMs and the comparison
# with a reference.
add_library(MPLSCheckSupport STATIC MPLSCheckSupport.cpp)
target_link_libraries(
    MPLSCheckSupport
    PUBLIC
        MPLSModel
        "-framework CoreFoundation"
        "-framework CoreGraphics"
        "-framework ImageIO"
)

# MPLSOpenGLCheck: evaluates the network on an image and compares the probability with a reference.
add_executable(MPLSOpenGLCheck MPLSOpenGLCheck.cpp)
target_link_libraries(MPLSOpenGLCheck PRIVATE MPLSOpenGL MPLSCheckSupport)

# MPLSMacApplet: an AppKit app that evaluates the network on the frames of a camera. The camera needs an app bundle
# with NSCameraUsageDescription, signed; it is signed ad hoc for running locally.
add_executable(
    MPLSMacApplet
    MACOSX_BUNDLE
    MPLSMacApplet.mm
    "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/MaskCompositor/MaskCompositor.cpp"
)
set_target_properties(
    MPLSMacApplet
    PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.royshilkrot.obs-backgroundremoval.MPLSMacApplet"
)
target_link_libraries(
    MPLSMacApplet
    PRIVATE
        MPLSOpenGL
        "-framework AppKit"
        "-framework AVFoundation"
        "-framework CoreMedia"
        "-framework CoreVideo"
        "-framework IOSurface"
        "-framework QuartzCore"
)
add_custom_command(
    TARGET MPLSMacApplet
    POST_BUILD
    COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:MPLSMacApplet>"
    VERBATIM
)

# MaskCompositorOpenGLCheck: checks each pass of MaskCompositorOpsOpenGL against the CPU model of the blur of the tests.
add_executable(MaskCompositorOpenGLCheck MaskCompositorOpenGLCheck.cpp)
target_include_directories(MaskCompositorOpenGLCheck PRIVATE "${PLUGIN_SOURCE_DIR}/../tests/BackgroundRemoval")
target_link_libraries(MaskCompositorOpenGLCheck PRIVATE MPLSOpenGL)

foreach(
    target
    IN
    ITEMS
        MPLSModel
        MPLSOpenGL
        MPLSCheckSupport
        MPLSOpenGLCheck
        MPLSMacApplet
        MaskCompositorOpenGLCheck
)
    set_target_properties(
        ${target}
        PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
            OBJCXX_STANDARD 20
            OBJCXX_STANDARD_REQUIRED ON
            OBJCXX_EXTENSIONS OFF
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
endforeach()
