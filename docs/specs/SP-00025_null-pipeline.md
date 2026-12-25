---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00025: The pipeline None draws nothing

## Principle

The null pipeline, listed as "None", draws nothing of the source, whatever the other settings say.
It runs no model. It is a way to hide the source with the filter and its settings still in place.

## Rationale

Disabling the filter shows the source with its background, which is what the filter exists to
prevent (SP-00001). A user who wants the camera gone for a moment, without losing the settings of
the filter, needs a selection that keeps the background hidden. Drawing nothing is the one result
that never discloses the background and needs nothing to be ready.

## Requirements

1. `v2_PipelineId` 5325824 (SP-00008) selects the null pipeline. It is listed last in the Pipeline
   property as "None". Auto never selects it.
2. The plugin logs `Creating the null pipeline (<width>x<height>)` with the target's size each time
   it creates the pipeline (SP-00002).
3. The null pipeline draws nothing of the source. `v2_ReplaceBg`, the image, the blur and the mask
   settings have no effect on what it draws.
4. Selecting another pipeline recreates the pipeline, as any change of the selection does
   (SP-00002).

## Rejected alternatives

- A null pipeline that draws the source as it is: it discloses the background, which disabling the
  filter already does.
- A null pipeline that treats the whole frame as background, drawing it transparent, blurred or as
  the image: with no setting on it hides the person anyway, and with one on it shows a background
  with nobody in it, which no user asks for.
- Selecting it only by its ID: users who want the source hidden could not choose it.

## Verified by

- SP-01028: Null pipeline
- SP-01035: Pipeline selection and recreation
