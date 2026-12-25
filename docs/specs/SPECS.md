---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
---

# Index of specs

## Design principles

- [SP-00000: Design principles](SP-00000_design-principles.md)
- [SP-00001: Never disclose the unfiltered background](SP-00001_never-disclose-unfiltered-background.md)
- [SP-00002: Pipeline lifecycle](SP-00002_pipeline-lifecycle.md)
- [SP-00003: Published techniques, as published](SP-00003_published-techniques-as-published.md)
- [SP-00004: Focal blur model](SP-00004_focal-blur-model.md)
- [SP-00005: Effect parameters in the loop body](SP-00005_effect-parameters-in-loop-body.md)
- [SP-00006: Vendored files record their upstream](SP-00006_vendored-files-record-their-upstream.md)
- [SP-00007: Shader forms that every renderer translates alike](SP-00007_shader-forms-every-renderer-translates-alike.md)
- [SP-00008: Pipeline IDs are assigned by date](SP-00008_pipeline-ids-by-date.md)
- [SP-00009: The MediaPipe pipeline, which Auto selects](SP-00009_mediapipe-pipeline-and-auto.md)
- [SP-00010: The background image](SP-00010_background-image.md)
- [SP-00011: Settings keys start with v2_ and keep their meaning](SP-00011_settings-keys-v2.md)
- [SP-00012: Standard library features available at the minimum targets](SP-00012_standard-library-at-the-minimum-targets.md)
- [SP-00013: A C module over a C++ static library](SP-00013_c-module-over-cpp-static-library.md)
- [SP-00014: Module entry points and locale strings](SP-00014_module-entry-points-and-locale.md)
- [SP-00015: PluginGlobal governs the plugin module](SP-00015_plugin-global-governs-the-module.md)
- [SP-00016: Legal texts are carried byte for byte](SP-00016_legal-texts-byte-for-byte.md)
- [SP-00017: Build options](SP-00017_build-options.md)
- [SP-00018: The startup dialog is shown only when it is certain](SP-00018_startup-dialog-only-when-certain.md)
- [SP-00019: The latest version is checked, never installed](SP-00019_latest-version-check.md)
- [SP-00020: Exception handling](SP-00020_exception-handling.md)
- [SP-00021: Strings are fixed at compile time](SP-00021_strings-fixed-at-compile-time.md)
- [SP-00022: Inference gate](SP-00022_inference-gate.md)
- [SP-00023: The inference gate in the MediaPipe pipeline](SP-00023_inference-gate-in-the-mediapipe-pipeline.md)
- [SP-00024: GPU features available at the minimum targets](SP-00024_gpu-features-at-the-minimum-targets.md)
- [SP-00025: The pipeline None draws nothing](SP-00025_null-pipeline.md)
- [SP-00026: The filter context stays on the threads of OBS Studio](SP-00026_filter-context-on-obs-threads.md)
- [SP-00027: Where the production build takes libobs and Qt from](SP-00027_libobs-and-qt.md)
- [SP-00028: DEB and RPM package release ordering](SP-00028_package-release-ordering.md)
- [SP-00029: Versioning policy](SP-00029_versioning-policy.md)
- [SP-00030: Test execution labels](SP-00030_test-execution-labels.md)

## Plugin unit test cases

- [SP-01000: Plugin unit test cases](SP-01000_plugin-unit-test-cases.md)
- [SP-01002: Dual filter kernel](SP-01002_bgrm-dual-filter-kernel.feature)
- [SP-01003: Blur variance](SP-01003_bgrm-blur-variance.feature)
- [SP-01006: Output size](SP-01006_bgrm-output-size.feature)
- [SP-01007: Odd source size](SP-01007_bgrm-odd-source-size.feature)
- [SP-01008: Preceding scale filter](SP-01008_bgrm-preceding-scale-filter.feature)
- [SP-01009: Preceding crop filter](SP-01009_bgrm-preceding-crop-filter.feature)
- [SP-01010: Following filter](SP-01010_bgrm-following-filter.feature)
- [SP-01011: Target resized at runtime](SP-01011_bgrm-target-resized-at-runtime.feature)
- [SP-01012: Disabled filter](SP-01012_bgrm-disabled-filter.feature)
- [SP-01013: Shown outside the program output](SP-01013_bgrm-shown-outside-program.feature)
- [SP-01014: Unknown pipeline](SP-01014_bgrm-unknown-pipeline.feature)
- [SP-01021: Semantic version](SP-01021_pg-semver.feature)
- [SP-01022: Background image](SP-01022_bgrm-background-image.feature)
- [SP-01023: Compiled-in locale strings](SP-01023_pl-locale.feature)
- [SP-01024: Once per video frame](SP-01024_bgrm-once-per-video-frame.feature)
- [SP-01025: Inference gate](SP-01025_bgrm-inference-gate.feature)
- [SP-01026: Inference gate rule](SP-01026_bgrm-inference-gate-rule.feature)
- [SP-01027: Background replacement settings](SP-01027_bgrm-background-replacement-settings.feature)
- [SP-01028: Null pipeline](SP-01028_bgrm-null-pipeline.feature)
- [SP-01029: Pipeline creation failure](SP-01029_bgrm-pipeline-creation-failure.feature)
- [SP-01033: Source info](SP-01033_bgrm-source-info.feature)
- [SP-01034: Startup decision](SP-01034_pg-startup-decision.feature)
- [SP-01035: Pipeline selection and recreation](SP-01035_bgrm-pipeline-selection-and-recreation.feature)
- [SP-01036: Background image file](SP-01036_bgrm-background-image-file.feature)
- [SP-01037: Inference stream](SP-01037_bgrm-inference-stream.feature)

## Plugin user scenario cases

- [SP-02000: Plugin user scenario cases](SP-02000_plugin-user-scenario-cases.md)
- [SP-02001: Preview only](SP-02001_bgrm-preview-only.feature)
- [SP-02002: Startup dialog](SP-02002_pg-startup-dialog.feature)

## Plugin performance test cases

- [SP-03000: Plugin performance test cases](SP-03000_plugin-performance-test-cases.md)
- [SP-03001: Rendering does not stall](SP-03001_bgrm-rendering-does-not-stall.feature)
- [SP-03002: Mask refinement](SP-03002_bgrm-mask-refinement.feature)
- [SP-03003: MediaPipe Selfie Segmenter inference](SP-03003_bgrm-mpls-inference.feature)
- [SP-03004: Blur strength](SP-03004_bgrm-blur-strength.feature)
- [SP-03005: Blur focus ratio](SP-03005_bgrm-blur-focus-ratio.feature)
- [SP-03006: Kept pixels](SP-03006_bgrm-kept-pixels.feature)
- [SP-03007: Translucent source](SP-03007_bgrm-translucent-source.feature)
- [SP-03008: Background replacement](SP-03008_bgrm-background-replacement.feature)
