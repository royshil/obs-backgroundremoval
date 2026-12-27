---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00011: Settings keys start with v2_ and keep their meaning

## Principle

The Background Removal filter, `background_removal`, stores its settings in the scene under keys
that start with `v2_` and abbreviate background as `Bg`. A key keeps its name, its type and its
meaning for as long as the filter reads it. A setting whose meaning changes gets a new key. The keys
of release 1.x are not read.

## Rationale

The settings are saved in every scene collection that uses the filter, and they outlive the release
that wrote them. When a key is renamed or changes its type, OBS Studio silently falls back to the
default for scenes saved before, so the user's setting is lost without a message.

The keys of release 1.x, such as `blur_background`, `threshold` and `useGPU`, belong to the ONNX
Runtime pipelines and mean things the shader pipelines cannot honor. Reading them would carry over
settings whose effect the shader pipelines do not have. The `v2_` prefix keeps the two sets apart,
and the filter starts from its defaults on scenes saved with 1.x. This break is deliberate and has
no migration.

## Requirements

### Identity

1. The source ID of the filter is `background_removal`, as in release 1.x, so that scenes that
   have the filter keep it. It never changes.

### Settings

2. The filter reads exactly these settings, sets their defaults in `get_defaults`, and offers each
   in its properties under the same key:

    | Key                       | Type   | Default | Values                                                                       | Specified by |
    | ------------------------- | ------ | ------: | ---------------------------------------------------------------------------- | ------------ |
    | `v2_PipelineId`           | int    |       0 | 0 for Auto, or a pipeline ID                                                 | SP-00008     |
    | `v2_BlurBg`               | bool   |   false | true blurs the background instead of removing it                             | SP-00004     |
    | `v2_BlurBg_Factor`        | double |       4 | 0 to 20, in steps of 0.1                                                     | SP-00004     |
    | `v2_BlurBg_FocusRatio`    | int    |    -100 | -100 to 100, as a percentage                                                 | SP-00004     |
    | `v2_ReplaceBg`            | bool   |   false | true replaces the background with the image of `v2_BgImagePath`              | SP-00010     |
    | `v2_BgImagePath`          | string |   empty | The path of an image file                                                    | SP-00010     |
    | `v2_LoadBudget`           | double |     0.5 | 0 to 1, in steps of 0.05                                                     | SP-00023     |
    | `v2_RefineMaskEnabled`    | bool   |    true | false uses the unrefined probability and a fixed foreground threshold of 0.5 | SP-00003     |
    | `v2_MaskRefinementMethod` | int    |       0 | 0 for the 5 x 5 average, 1 for the guided filter                             | SP-00003     |
    | `v2_MaskThreshold`        | double |     0.5 | the refined mask from which a pixel is foreground, 0 to 1, in steps of 0.01  | SP-03002     |

3. The filter reads its settings when it is created and in `update`, and never writes them. A value
   it does not know, such as a pipeline ID that no pipeline has, stays in the scene as it is, and
   the filter behaves as specified for it (SP-01014).
4. A key is added to this table, with its type, default and values, before it is first written in a
   release. A key that has been released is never removed from the scene, renamed, or given another
   type or meaning. A setting that needs one of those changes gets a new key, and the old key is no
   longer read. A key is released once a stable release writes it: the keys of a pre-release, such
   as a beta, may still change before the first stable release that writes them.
5. The keys of release 1.x are not read, written or removed. Scenes keep them as they are.

### Properties that are not settings

6. The properties of the filter also use these keys, which hold no setting and are not read:

    | Key                | Property                                              |
    | ------------------ | ----------------------------------------------------- |
    | `v2_VersionNotice` | The version of the plugin and the notice of an update |
    | `v2_GeneralGroup`  | The group of the general settings                     |
    | `v2_AboutButton`   | The button that opens the About dialog                |

    `v2_BlurBg` is both the setting above and the checkable group that holds the blur settings,
    `v2_ReplaceBg` the checkable group that holds `v2_BgImagePath`, and `v2_RefineMaskEnabled` the
    checkable group that holds `v2_MaskRefinementMethod` and `v2_MaskThreshold`.

7. These keys start with `v2_` as well, so that no key of the properties can collide with a key of
   release 1.x or with a setting added later.

### Names

8. A key names the background `Bg`, never `Background`, as in `v2_BlurBg`, `v2_ReplaceBg` and
   `v2_BgImagePath`, so that every key of the background reads the same way.

## Verified by

- SP-01012: Disabled filter
- SP-01014: Unknown pipeline
- SP-01022: Background image
- SP-01027: Background replacement settings
- SP-01035: Pipeline selection and recreation
- SP-03004: Blur strength
- SP-03005: Blur focus ratio
- SP-03008: Background replacement
