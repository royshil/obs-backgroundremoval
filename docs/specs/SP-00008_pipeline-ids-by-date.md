---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00008: Pipeline IDs are assigned by date

## Principle

The value of `v2_PipelineId` that selects a pipeline is assigned once, from the day it is first
written in the source and a sequence number within that day, and never changes:

```text
ID = floor(UNIX time in ms / 1000 / 86400) * 256 + sequence
```

The day is counted in UTC. The sequence number is 0 for the first ID assigned on a day, and one more
than the last ID of that day for each further one, up to 255. 0 is Auto, which selects the
recommended pipeline.

| Pipeline                       | Day (UTC)  | Sequence |      ID | Hexadecimal |
| ------------------------------ | ---------- | -------: | ------: | ----------- |
| Auto                           |            |          |       0 | `0x0`       |
| MediaPipe (Landscape)          | 2026-11-20 |        0 | 5318912 | `0x512900`  |
| Removed: Background Image Only | 2026-11-29 |        0 | 5321216 | `0x513200`  |
| None                           | 2026-12-17 |        0 | 5325824 | `0x514400`  |

A removed pipeline keeps its row, so that its ID is not assigned again. The filter treats it as
unknown (SP-00031).

The table records allocation dates. Allocation can precede the commit that first records it in
Git, and the commit date does not change the assigned ID.

## Rationale

The ID is stored in the settings of every scene that has the filter, so it must keep its meaning
across releases. Names of pipelines and classes change, so the ID is a number of its own.

A sequential number invites code that relies on its order, and makes two branches that each add a
pipeline pick the same next value. A random number avoids both, but says nothing when it is read in
a scene file or a log. A date says when the pipeline was added, and two branches collide only when
they assign an ID on the same day, which the sequence number settles when they meet.

The values stay within the positive range of a 32-bit integer until the year 24937, so they fit any
integer that OBS Studio uses for list properties.

## Requirements

1. A new pipeline gets its ID from the day, in UTC, on which the ID is first written in the source,
   and the next unused sequence number of that day.
2. An ID never changes once it is written. An ID that has been released is never reused, even
   after its pipeline is removed.
3. The value of an ID has no meaning to the code. No code compares IDs by order or derives anything
   from their day or sequence number.
4. The specs and the tests write the IDs as numbers, so that a change of an ID fails them.
5. 0 is Auto and is never assigned to a pipeline.

## Verified by

- SP-01012: Disabled filter
- SP-01014: Unknown pipeline
- SP-01028: Null pipeline
- SP-01035: Pipeline selection and recreation
