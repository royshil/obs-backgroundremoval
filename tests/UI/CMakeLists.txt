# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

add_executable(AboutDialogRunner AboutDialogRunner.cpp)
target_include_directories(AboutDialogRunner PRIVATE "${PLUGIN_SOURCE_DIR}")
target_link_libraries(AboutDialogRunner PRIVATE Qt6::Widgets)
target_compile_features(AboutDialogRunner PRIVATE cxx_std_20)

target_sources(AboutDialogRunner PRIVATE "${PLUGIN_SOURCE_DIR}/UI/AboutDialog.cpp" "${PLUGIN_SOURCE_DIR}/legal.cpp" "${PLUGIN_SOURCE_DIR}/resources.cpp")

target_include_directories(AboutDialogRunner PRIVATE "${PROJECT_BINARY_DIR}/include")
