---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00031: Failure safety

## Principle

Within the execution contracts of libobs, its callbacks and the GPU, plugin failures must
neither expose an untreated background unintentionally nor crash OBS. If the filter cannot
produce the output requested by its settings, it draws nothing.

## Rationale

Falling back to an untreated frame shows the background when a user expects it to be hidden.
An exception escaping a callback or a thread entry point, or passing through an unsound
`noexcept` boundary, can terminate OBS and stop unrelated sources, streams and recordings.

## Requirements

1. Observe the contracts for arguments, ownership, callback sequencing, render state and
   resource lifetimes. Handle failures those contracts allow and report. Use ordinary guards
   such as null checks. Do not add GPU synchronization or readback to verify backend behavior.
2. Draw nothing when the parent is hidden or missing, the target is missing or has the wrong
   size, or a usable pipeline is absent or crashed. SP-00002 defines creation failure, the
   lifetime of a crashed instance, and recreation. SP-00010 defines when a replacement image is
   usable, including retention of a usable texture after an unsuccessful reload of the same path.
3. Establish background protection before drawing into the caller's output. Every fragment
   written by a final pass must already have the treatment requested by the settings, even when
   only part of the pass executes. Never put an untreated frame in the output and rely on a later
   pass to hide it. Replacement off with blur strength zero explicitly requests a sharp frame
   (SP-00004). OBS bypasses a disabled filter.
4. Publish prepared output only when all required preparation has succeeded. A missing effect
   pass invalidates the result. Repeated draws may reuse only a successfully prepared result for
   the same frame, settings, and pipeline. A failed frame does not publish an older or partially
   updated result. The same-stream prediction reuse allowed by SP-00023 still requires successful
   preparation of the current frame. Restore the caller's graphics state on every exit.
5. Reported failures of required rendering operations stop the current draw and crash the
   instance. Losing an observation of the inference gate ends the stream instead (SP-00023).
   The next stream starts with a new inference. Neither the old prediction nor the old request
   is eligible for reuse across streams. A failed settings update blocks drawing until a
   successful update permits recreation, under the normal creation rules of SP-00002.
6. C-linkage entry points implemented in C++, OBS and Qt callbacks, and plugin thread entry
   points must contain exceptions. Declare them `noexcept` and catch every exception that can
   reach them. Internal operations may propagate errors to an appropriate handler without
   crossing a `noexcept` boundary. Catch `std::bad_alloc` before `std::exception`; log other
   exceptions with the operation and available details (SP-00021), and handle unknown exceptions.
7. On `std::bad_alloc`, abandon the operation with no logging, allocation, immediate retry or
   ordinary fallback. Perform only non-allocating cleanup and record failure. When the operation's
   live owner has a crashed state, its member boundary must mark it crashed before returning.
   A handler may assign its own scalar state without allocation. A static callback must report
   failure or delegate to the owner. A constructor or destructor function-try-block must never
   access the object's members. A failed constructor is handled by the caller under SP-00002.
   Gate observation allocation failures follow Requirement 5 rather than crashing the pipeline.

## Known limits

When a draw API does not report completion, the plugin can ensure its inputs and shaders
already protect the background when the draw is issued. It cannot observe which fragments a
backend actually wrote. The guarantee concerns the filter's writes, not other sources in the
scene or the accuracy of the selected segmentation and blur.

## Verified by

- SP-01011.2: A pipeline draws nothing at the wrong target size.
- SP-01012, SP-01013, SP-01014 and SP-01028: bypass, visibility, unknown selection and None.
- SP-01024: repeated drawing, settings invalidation, partial final output, allocation failure
  during preparation or observation, rejected final draw and preservation of graphics state.
- SP-01029 and SP-01035.4: pipeline creation failure and the prohibition on retry.
- SP-01034.7: allocation failure suppresses startup fallback and logging.
- SP-01037: a missing gate observation ends the stream and the next frame runs inference.
- SP-02003.4 and SP-03008.2: missing replacement image, suppression with zero blur and recovery.
- Audit callback boundaries, allocation-failure handlers and final shader inputs against the
  requirements above. The product does not read back frames to perform these checks.
