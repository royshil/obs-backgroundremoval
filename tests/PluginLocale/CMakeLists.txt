# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# Unit test cases of src/PluginLocale, docs/specs/SP-01023. PluginLocale runs on its own, so the test compiles only
# src/PluginLocale and depends on neither the plugin libraries, libobs nor Qt. Each CTest test runs one scenario by
# its tag. It takes the compile options of the plugin from plugin-support, which carries only compile flags such as
# /utf-8 for MSVC and links nothing.

add_executable(
    PluginLocaleUnitTest
    UnitTestMain.cpp
    PluginLocaleTest.cpp
    "${PLUGIN_SOURCE_DIR}/PluginLocale/ArSaLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/BnBdLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/EnUsLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/EsEsLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/FrFrLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/HiInLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/ItItLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/JaJpLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/KoKrLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/PtBrLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/RuRuLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/TaInLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/TrTrLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/ZhCnLocale.cpp"
    "${PLUGIN_SOURCE_DIR}/PluginLocale/PluginLocale.cpp"
)
target_link_libraries(PluginLocaleUnitTest PRIVATE plugin-support)
target_include_directories(PluginLocaleUnitTest PRIVATE "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/tests/vendor/doctest")
target_compile_features(PluginLocaleUnitTest PRIVATE cxx_std_20)
# The forward declarations of std types in doctest do not match the MSVC STL of Visual Studio 2026.
target_compile_definitions(PluginLocaleUnitTest PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
foreach(
    SPEC_CASE
    IN
    ITEMS SP-01023.1 SP-01023.4 SP-01023.5 SP-01023.6 SP-01023.7
)
    add_test(NAME "${SPEC_CASE}" COMMAND PluginLocaleUnitTest "--test-case=${SPEC_CASE} *")
endforeach()
