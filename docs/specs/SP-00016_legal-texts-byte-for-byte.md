---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00016: Legal texts are carried byte for byte

## Principle

The plugin binary carries the license texts that the plugin is distributed under, exactly as they
are in the repository, and the About dialog shows them. No license text is retyped, reformatted or
generated.

## Rationale

The licenses of the plugin and of what it includes require that their texts go with the binary. A
text that is copied by hand or reflowed drifts from the original without anyone noticing, and the
binary then carries a text that is not the license. Embedding the files of the repository leaves one
copy of each text to maintain.

## Requirements

1. The binary carries `LICENSE`, `NOTICE` and every license text in `LICENSES` that the plugin is
   distributed under, as NUL-terminated strings with the bytes of the files.
2. The texts are embedded at compile time, with `#embed` where the compiler supports it, and
   otherwise through a raw string literal that the build generates from the file. A change to a
   file makes the next build embed its new bytes, without a manual reconfigure.
3. The About dialog shows the texts in one list, each under a heading with its file or license
   name, in the order of `kLegalAll`.
4. `LICENSE`, `NOTICE` and the texts in `LICENSES` are checked out with LF line ends on every
   platform, so that the embedded bytes do not depend on where the plugin is built.
5. A license text that the plugin starts or stops being distributed under is added to or removed
   from the list of embedded files, the list of `kLegalAll`, and `LICENSES` together.

## Known limits

- The generated raw string literal is configured with `@ONLY` substitution, so a text that held a
  word between `@` signs would be changed. None of the texts does.

## Verified by

The texts are checked by reading the code and by opening the About dialog.
