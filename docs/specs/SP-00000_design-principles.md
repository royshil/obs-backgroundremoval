---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00000: Design principles

## Purpose

Design principles record decisions that hold across features and platforms, and the reasons for
them, so that later changes can be checked against them instead of rediscovering them.

## What to write

- One principle per document, as `SP-00xxx_topic-title.md`.
- The front matter gives its `kind`, `Design principle`, and the `platforms` it applies to.
- The principle itself, in a sentence or two.
- Why it holds: the user-facing reason or the platform constraint behind it.
- Concrete requirements that follow from it, specific enough to test.
- Under `## Verified by`, the cases (`SP-01xxx`, `SP-02xxx`, `SP-03xxx`) that verify it, and the
  checks made by reading the code or the build where no case does.
- Under `## Rejected alternatives`, when there are any, the choices that were considered and are
  not taken, each with why it is not used.
- Under `## Findings`, when there are any, the facts that back the requirements as they stand:
  what each platform provides, measurements, and how they were checked.
- Under `## Known limits`, when there are any, what the decision knowingly leaves open and what it
  costs the user.
- Under `## Example`, when the principle defines a format, an instance of it.

A spec records the decision, not how it came about. Dates, removed files and earlier states of the
code stay in the commit history, since a chronology says nothing about whether the decision holds
and only confuses the reader.

Keep implementation details out unless they are the constraint itself, such as an OBS API whose
behavior forces the design.
