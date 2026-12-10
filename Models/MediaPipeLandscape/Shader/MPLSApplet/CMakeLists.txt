# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# MPLSApplet: small tools that evaluate MediaPipe Selfie Segmenter (landscape) and the mask compositor outside OBS. A
# project of its own; the plugin does not build it. The checks run on the renderer OBS Studio runs on by default:
# OpenGL on macOS and Linux. See README.md.

cmake_minimum_required(VERSION 3.28)

project(MPLSApplet LANGUAGES CXX)

if(NOT APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "MPLSApplet runs only on macOS and Linux for now.")
endif()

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

# The OpenGL backends of the network and the compositor, kept in the sources of the plugin beside the backends they
# port, and the offscreen OpenGL 4.1 core context that runs them without libobs: CGL on macOS, EGL on Linux.
add_library(
    MPLSOpenGL
    STATIC
    "${PLUGIN_SOURCE_DIR}/BackgroundRemoval/OpenGL/OpenGLSupport.cpp"
    "${MPLS_SOURCE_DIR}/MPLSOpsOpenGL.cpp"
    "${COMPOSITOR_SOURCE_DIR}/MaskCompositorOpsOpenGL.cpp"
)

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

foreach(target IN ITEMS MPLSModel MPLSCheckSupport MPLSOpenGL MPLSOpenGLCheck)
    set_target_properties(
        ${target}
        PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()
