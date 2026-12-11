# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0

# Included by CPack for each generator. For DEB, it runs dpkg-shlibdeps itself, as CPACK_DEBIAN_PACKAGE_SHLIBDEPS would,
# and lets each Qt package that Ubuntu 24.04 names with t64 also be satisfied by the package of the same library that
# later releases name without it, such as libqt6gui6t64 (>= 6.4.0) | libqt6gui6 (>= 6.4.0). The packages carry the
# same library, and the version lower bounds that dpkg-shlibdeps finds still apply to both names.

if(NOT CPACK_GENERATOR STREQUAL "DEB")
    return()
endif()

set(_shlibdeps_dir "${CPACK_PACKAGE_DIRECTORY}/_shlibdeps")
file(REMOVE_RECURSE "${_shlibdeps_dir}")
file(MAKE_DIRECTORY "${_shlibdeps_dir}/debian")
# dpkg-shlibdeps reads debian/control from its working directory.
file(TOUCH "${_shlibdeps_dir}/debian/control")
execute_process(
    COMMAND dpkg-shlibdeps -O "${CPACK_PLUGIN_BINARY}"
    WORKING_DIRECTORY "${_shlibdeps_dir}"
    OUTPUT_VARIABLE _shlibdeps
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
string(REGEX REPLACE "^shlibs:Depends=" "" _depends "${_shlibdeps}")
string(REGEX REPLACE "(libqt6(gui|widgets)6)t64( \\([^)]*\\))?" "\\1t64\\3 | \\1\\3" _depends "${_depends}")
message(STATUS "Depends: ${_depends}")

set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "${_depends}")
