---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00014: Module entry points and locale strings

## Principle

The plugin module exports exactly the functions that libobs looks up, and nothing else. Its entry
points are written out in `src/plugin-main.c` against the libobs module ABI, without
`obs-module.h`. Its locale strings are compiled into the module, so that its signature covers
them, and no locale files are read.

## Rationale

libobs finds a module's functions by name with `os_dlsym`, so the symbols the module exports are its
whole interface to libobs. `obs-module.h` does not describe that interface consistently:

- Of the optional information functions, `obs_module_name` and `obs_module_description` are declared
  with `MODULE_EXPORT`, but `obs_module_author` is declared with it only inside the
  `OBS_MODULE_AUTHOR()` macro. A module that defines `obs_module_author` by hand under hidden
  visibility does not export it, and libobs never sees it.
- `OBS_DECLARE_MODULE()` and `OBS_MODULE_USE_DEFAULT_LOCALE()` define `obs_current_module`,
  `obs_module_text` and the variable `obs_module_lookup` with no visibility of their own. The last
  has no declaration at all. Whether they leak out of the module depends on the build passing
  `-fvisibility=hidden`, not on the header.
- The header pulls in all of `obs.h` to declare a handful of functions.

The ABI itself is very stable, so writing it out costs little. The names libobs looks up, the
macro bodies and every prototype the plugin needs are the same in the libobs headers vendored from
August 2024 (version 30.2.3) and in OBS Studio 33.0.3.

A `.ini` file under `data/locale` is outside the signature of the release binaries: Authenticode
covers only the `.dll`, and OBS Studio never verifies the resource seal of a macOS bundle.
Whoever can edit the file can change what the plugin shows, markup included, since Qt renders
rich text in `OBS_TEXT_INFO` labels, whose links it opens, and in tooltips from long
descriptions. Compiling the strings in was dropped once, on 2026-11-26, because it added a
generator and tables to keep in step with the files. Now the code replaces the files, written by
hand.

Each key is a named struct, and each locale a class with one pure virtual function per key, so the
compiler catches a mistyped key or a missing translation, which the `.ini` files showed silently
as the key or the English text. The text is a member of the struct, not a template argument, so
that mangled names stay well under the 4096 characters at which MSVC truncates them with warning
C4503. The strings stay under CC0-1.0, as the `.ini` files were.

## Requirements

### Exports

1. The module exports exactly these 11 functions, the names that `load_module_exports()` in
   libobs's `obs-module.c` resolves:

    | Function                 | libobs treats it as | Role                                                                                |
    | ------------------------ | ------------------- | ----------------------------------------------------------------------------------- |
    | `obs_module_load`        | Required            | Initializes the plugin and registers its sources. Returning `false` fails the load. |
    | `obs_module_set_pointer` | Required            | Receives the module's `obs_module_t *` right after the library is opened.           |
    | `obs_module_ver`         | Required            | Returns the libobs API version that the module targets.                             |
    | `obs_module_unload`      | Optional            | Called at shutdown, only if `obs_module_load` succeeded.                            |
    | `obs_module_post_load`   | Optional            | Called after every module has loaded.                                               |
    | `obs_module_set_locale`  | Optional            | Called with the UI locale right after `obs_module_set_pointer`.                     |
    | `obs_module_free_locale` | Optional            | Called at shutdown, before `obs_module_unload`.                                     |
    | `obs_module_get_string`  | Optional            | Looks up one of the module's strings for libobs.                                    |
    | `obs_module_name`        | Optional            | The display name.                                                                   |
    | `obs_module_description` | Optional            | A description of the plugin.                                                        |
    | `obs_module_author`      | Optional            | The author.                                                                         |

2. Each of them is defined with `PLUGIN_PUBLIC`, which is `__declspec(dllexport)` with MSVC and
   `__attribute__((visibility("default")))` with other compilers.
3. A function that other files of the module call, but that libobs does not look up, is defined
   with `PLUGIN_PRIVATE`, which is `__attribute__((visibility("hidden")))` with GCC and Clang and
   nothing with MSVC. The only one is `obs_current_module`, which the `obs_module_file()` and
   `obs_module_config_path()` macros of the C++ sources call. `obs_module_text` is not defined;
   the C++ sources take their strings from `PluginLocale::tr`.
4. Anything used only in its own file is `static` and carries no visibility attribute. GCC reports
   `'visibility' attribute ignored` for a `static` declaration, which `-Werror` turns into a build
   failure.
5. An `extern` declaration in `src/plugin-main.c` carries no visibility attribute. The definition
   decides whether a symbol is exported. `src/plugin-support.h`, which the C++ sources include
   together with the libobs headers, declares `blog` and `bcrash` as `util/base.h` of libobs does,
   with `__declspec(dllexport)` under MSVC, so that the two declarations agree.
6. `src/plugin-main.c` does not include `obs-module.h`. It declares the few libobs items it needs
   itself: the incomplete type `obs_module_t` and `blog`.
7. `obs_module_ver` returns a fixed version, `(30 << 24) | (2 << 16) | 3` for 30.2.3, rather than
   the `LIBOBS_API_VER` of whichever headers the build uses. libobs 33 compares only the major and
   minor versions, and refuses a module that targets a newer libobs than itself, so the value
   states the oldest libobs that the plugin supports.

### Lifecycle and module information

8. `obs_module_load`, `obs_module_post_load` and `obs_module_unload` delegate to
   `pluginloader_load`, `pluginloader_post_load` and `pluginloader_unload`, which the C++ part of
   the plugin implements. `obs_module_load` returns `false` when `pluginloader_load` does.
9. At `obs_module_unload`, libobs objects are still valid. The plugin releases the references it
   holds there, but it does not destroy objects that libobs may still call back into. OBS Studio
   33.0.3 documents this in `obs-module.h`.
10. `obs_module_name`, `obs_module_description` and `obs_module_author` return what
    `pluginloader_get_name`, `pluginloader_get_description` and `pluginloader_get_author` return,
    which `src/PluginGlobal/PluginLoader.cpp` implements with string literals of the display name,
    the long description and the author. The Plugin Manager of OBS Studio 33.0.3 shows
    `obs_module_name` for a module whose data directory has no `manifest.json` with a
    `display_name`. Nothing in OBS Studio 33.0.3 calls the other two.

### Locale strings

11. `src/PluginLocale/PluginLocale.hpp` declares each tag as an empty struct, such as `tAuto` for
    "Auto". `PluginLocale::BaseLocale` lists every tag once, with one pure virtual `tr(T)` for each.
    `PluginLocale::tr(tag)` gives the string of the tag in the current locale.
12. Each locale is a `final` class derived from `BaseLocale`, in a source file of its own, such as
    `src/PluginLocale/EnUsLocale.cpp`. It is written as `TR(tAuto, "Auto")` lines between
    `BEGIN_LOCALE(EnUsLocale)` and `END_LOCALE(EnUsLocale)` of `src/PluginLocale/LocaleHelpers.hpp`,
    which define `PluginLocale::getEnUsLocale()` returning a constant-initialized object. Only the
    source file of a locale includes `LocaleHelpers.hpp`.
13. The build fails for a locale that misses a tag, a translation of a tag that is not listed, a
    tag listed twice, a tag translated twice in a locale, and `PluginLocale::tr` with a tag that is
    not listed.
14. `obs_module_set_locale`, `obs_module_free_locale` and `obs_module_get_string` delegate to
    `pluginloader_set_locale`, `pluginloader_free_locale` and `pluginloader_get_string`
    (SP-00013 Requirement 3). A locale is selected by the exact, case-sensitive match of its name.
    The locale is `en-US` when no name matches, when the name is a null pointer, and after
    `obs_module_free_locale`. `obs_module_get_string` always returns `false`: the plugin looks its
    strings up by tag, and gives none to other modules or scripts.
15. A locale is added only when its translation is complete; until then its users see English. The
    locales are en-US, ar-SA, bn-BD, es-ES, fr-FR, hi-IN, it-IT, ja-JP, ko-KR, pt-BR, ru-RU, ta-IN,
    tr-TR and zh-CN, named as OBS Studio names its own locales, which are the names that
    `obs_module_set_locale` receives. The locale files removed on 2026-11-26 used ar-EG, bn-IN and
    es-SP, which OBS Studio never passes. The translations other than en-US and ja-JP have not been
    reviewed by native speakers.
16. The module reads no locale files, and the plugin installs none.
17. `src/PluginLocale/PluginLocale.hpp` and the source files of the locales are under CC0-1.0.
18. `src/PluginLocale/.clang-format` sets `BreakStringLiterals: false`, so that a long string stays
    one string literal that can be searched for.
19. A translation is plain text, except the three version notices. Each locale writes them with
    `VERSION_NOTICE_MSG` of `LocaleHelpers.hpp`, which joins the link, the plugin name and
    `PLUGIN_VERSION` to the translated trailer at compile time, so that the code that shows a
    notice only chooses one of them (SP-00021).

## Findings

Checked on 2026-11-25.

### What libobs looks up

`load_module_exports()` resolves the same 11 names, requiring the first 3, in the libobs vendored
in `vendor/obsproject/obs-studio` (commit 144599f, API 30.2.3) and in OBS Studio 33.0.3 (commit
f2aa9ce). The prototypes of these functions, `obs_module_load_locale`, `text_lookup_getstr`,
`text_lookup_destroy` and `blog` are also the same in both. Of the bodies of `OBS_DECLARE_MODULE()`,
`OBS_MODULE_USE_DEFAULT_LOCALE()` and `OBS_MODULE_AUTHOR()`, only the line breaks differ, apart from
a longer comment on `obs_module_unload` in 33.0.3.

In the vendored libobs, `obs_module_ver` is required but never called. In 33.0.3,
`obs_open_module()` calls it and rejects the module with `MODULE_INCOMPATIBLE_VER` when
`obs_module_ver() & 0xFFFF0000` is greater than its own `LIBOBS_API_VER`.

### What a module built with `obs-module.h` exports

A `plugin-main.c` that used `OBS_DECLARE_MODULE()`, `OBS_MODULE_USE_DEFAULT_LOCALE()` and its own
definitions of the other functions was built as a macOS bundle with Apple clang, C17:

- With `-fvisibility=hidden`, it exported 10 functions. `obs_module_author`, defined by hand, was
  hidden. Replacing it with `OBS_MODULE_AUTHOR()` gave the 11.
- Without `-fvisibility=hidden`, it exported 17 symbols: the 11, plus `obs_current_module`,
  `obs_module_text`, `obs_module_lookup` and three functions of the plugin.

### The locale files and the signature

Checked on 2026-12-01 in the vendored libobs. `obs_module_load_locale()` reads
`locale/<name>.ini` with `text_lookup_create()`, and `obs_open_module()` opens the module with
`os_dlopen()`; neither checks a signature. In `UI/properties-view.cpp`, an `OBS_TEXT_INFO`
property becomes a `QLabel` with `setOpenExternalLinks(true)`, and most widgets get `setToolTip()`
with the long description; both render rich text. The parser in `util/text-lookup.c` also had
rules of its own, which the files had to follow: only `#` starts a comment, and an unquoted key
ends at the first space.

### Exports and loading, checked by hand

These checks were made before 2026-11-26, while the locale strings were still compiled in from
`src/locale.c`, which `src/plugin-main.c` was linked with. The set of exported functions does not
depend on how the strings are looked up. The two files were linked into a module with stand-ins for the C++ part,
which were compiled with hidden visibility as the C++ sources are. On macOS and Linux, the two
files were built both without and with `-fvisibility=hidden`, and the results were the same.

The export tables:

| Platform                            | Toolchain and link                                                                                                                     | Exports                                            | External references                             |
| ----------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------- | ----------------------------------------------- |
| macOS, universal (arm64 and x86_64) | Apple clang, `-mmacosx-version-min=13.0`, linked with `vendor/sdk/obs-29.1.3-macos/lib/libobs.tbd`                                     | The 11 functions in each slice (`nm -gU`)          | `blog` from `@rpath/libobs.framework`, and libc |
| Linux                               | GCC 16.2.0 (Debian forky), `-shared`                                                                                                   | The 11 functions (`nm -D --defined-only`)          | `blog`, and libc                                |
| Windows x64                         | MSVC 19.51 (Visual Studio 2026) with `/std:c17 /utf-8 /Zc:preprocessor /W4 /WX`, linked with `vendor/obs-deps/lib/x64-windows/obs.lib` | The 11 functions, undecorated (`dumpbin /exports`) | `blog` from `obs.dll`                           |

A loader that, like libobs, finds the functions by name (`dlopen` and `dlsym`, or `LoadLibrary`
and `GetProcAddress`) found all 11, and none of 18 internal names: `obs_current_module`,
`obs_module_text`, `obs_module_lookup`, `compare_lookup_key`, the three `pluginloader_*`
functions, the `g_plugin_*` strings, the tables and counts of
`src/locale.c`, and the two `static` variables of `src/plugin-main.c`. It then called each
function: `obs_module_ver` returned `0x1e020003` (30.2.3), `obs_module_get_string` returned `true`
for a key and `false` for an unknown string after `obs_module_set_locale("ja-JP")`, and
`obs_module_load`, `obs_module_post_load`, `obs_module_free_locale` and `obs_module_unload`
ran. It used the `blog` of the libobs installed with OBS Studio on macOS arm64 and of the
`obs.dll` installed with OBS Studio on Windows. On Linux, the loader defined `blog` itself.

A second loader went through libobs itself: `obs_startup("ja-JP", NULL, NULL)`,
`obs_open_module`, `obs_init_module`, the module information and locale getters, and
`obs_shutdown`. libobs thereby did its own lookup of the 11 names, the required-export check, the
version check of 33.0, `obs_module_set_locale`, `obs_module_load`, `obs_module_free_locale` and
`obs_module_unload`. With OBS Studio 33.0.3 on a macOS 15.8.3 x86_64 Mac and on a macOS 27.2.1
arm64 Mac, for both builds:

- `obs_open_module` returned `MODULE_SUCCESS`, and `obs_init_module` returned `true`.
- `obs_get_module_name`, `obs_get_module_author` and `obs_get_module_description` returned the
  module's strings.
- `obs_module_get_locale_string("Background Removal")` returned `true`.
- `obs_shutdown` returned normally.

The plugin built by `CMakeLists.txt`, with `src/PluginLoader.cpp` defining the
`pluginloader_*` functions and the `g_plugin_*` strings, was then checked on macOS. Both slices of
`obs-backgroundremoval.plugin` export exactly the 11 functions, all 42 tests pass, and loading it
through libobs 33.0.3 on arm64 returned `MODULE_SUCCESS`, the version 1.5.1 in its log, its name,
author and description, and the string for `Background Removal`.

On 2026-11-26, the `g_plugin_*` strings were replaced with the functions `pluginloader_get_name`,
`pluginloader_get_description` and `pluginloader_get_author`, so that the module and the static
library meet at functions only. The arm64 build on macOS still exported exactly the 11 functions,
and none of the three.

### The module with libobs's locale handling

From 2026-11-26 to 2026-12-01, `src/plugin-main.c` used libobs's `text_lookup`. The plugin built
by `CMakeLists.txt` on macOS then exported exactly the 11 functions in both slices, and imported
`blog`, `obs_module_load_locale`, `text_lookup_getstr` and `text_lookup_destroy` from libobs.

### The module with compiled-in locales

Checked on 2026-12-01 and 2026-12-02 with the arm64 plugin built on macOS. It exported exactly the
11 functions, imported no locale function from libobs, had no `locale` directory, kept every
symbol of `PluginLocale` local, and passed the 54 tests of `ctest -LE performance`. Through
`dlopen`, `obs_module_get_string` returned the English text for a key with `en-US`, `ja-JP`, an
unknown locale and after `obs_module_free_locale`, and `false` for an unknown string, a key in
other case and a null result pointer. With Apple clang, each case of Requirement 13, a `TR`
written twice and `PLUGIN_LOCALE_DEFINE_TR` defined in a header failed the build. The longest
symbol was 4137 characters with the text as a template argument, and 421 with it as a member.

On 2026-12-01, CI built the plugin on Arch Linux, Debian forky and Ubuntu resolute (amd64 and
arm64), macOS and Windows x64, MSVC with `/W4 /WX` among them, and passed SP-01023 everywhere but
Windows, where CI does not run the tests.

On 2026-12-03, the locales were reworked into the classes of Requirements 11 and 12, written with
`TR` of `src/PluginLocale/LocaleHelpers.hpp` in place of `PLUGIN_LOCALE_DEFINE_TR`, and
`obs_module_get_string` began to return `false` for every string (Requirement 14). The `dlopen`
results above for `obs_module_get_string` predate this.

Not checked: the exports of this build on Linux and Windows, and the module loaded through libobs
on Linux and Windows.

## Verified by

- The build checks the tags as Requirement 13 lists.
- SP-01023 tests `tr` and the selection of the locale of Requirement 14.
- The built module imports no locale function from libobs, and the installed plugin has no
  `locale` directory.
- The exported symbols of the built module are exactly the 11 functions of Requirement 1 on every
  platform.
