---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00023: The inference gate in the MediaPipe pipeline

## Principle

The MediaPipe pipeline (SP-00009) always uses the inference gate of SP-00022. After each frame the
gate decides whether the network runs on the next one; a frame on which it does not run is
composited with the mask of the last frame on which it ran. The user sets a load budget from
0 to 1, which the pipeline maps to the tolerance $T$. This spec is the profile of the pipeline
(section 11 of SP-00022), and states how the pipeline runs the gate in OBS Studio.

## Rationale

In a still scene the network computes almost the same mask again on every frame. The gate saves
that cost where it is largest, in the still and slowly moving scenes that are typical of a person at
a desk, and lets the network run on every frame while the person moves.

The gate is always on rather than a setting the user turns on. Within the domain of SP-00022, most
of the ways an input departs from its assumptions make the gate run the network more often, not
less (section 13 of SP-00022): a source without noise, a coding that copies unchanged parts of a
frame, or temporal noise reduction. A setting that turns it off would be one more choice whose
effect the user cannot judge, while the budget already reaches close to every frame.

The user sets a budget rather than $T$. $T$ is the allowed difference from the mask source in units
of the noise, which means nothing to a user; the budget is a felt dial, high on a strong PC and low
on a weak one. Only its direction matters, so the mapping to $T$ is a fixed, monotone one. It is
named for the load the user weighs, not for the inference that spends it, which the user does not
see.

The gate needs the image of each frame on the CPU, and OBS can read a texture back only through a
staging surface. Reading the 256 x 144 model input back one frame late lets the copy finish while
the next frame begins, and matches the closed loop in which MPLSApplet studies the gate: the
decision made from frame N applies to frame N + 1.

## Requirements

### Profile

1. **Image.** $Y$ is derived from the model input of the network: the target, scaled to 256 x 144
   pixels and stored as 8-bit BGRA (SP-00009 requirement 5). $Y = 0.2126 R + 0.7152 G + 0.0722 B$
   of the stored values, the Rec. 709 weights with which OBS converts a camera by default, in units
   of one step of the stored 8-bit values. The derivation uses that frame alone and is the same on
   every frame, so a frame that OBS repeats because the source delivered no new one has the same
   region as the frame it repeats.
2. **Region and blocks.** The rows below the top 16, which hold background above the head, form
   $K = 32$ blocks of $|B| = 32 \times 32$ pixels, 8 across and 4 down, numbered in rows from the
   top left.
3. **Frame rate.** $F$ is the output frame rate of the canvas, `fps_num / fps_den` of
   `obs_get_video_info()`, reduced. $W$ is 2000 ms, and $M = \lfloor 2 F \rfloor$ is computed in
   integers from it: 60 at 30 fps, 59 at 29.97 fps, 120 at 60 fps. This profile applies at canvas
   rates of 0.5 fps or higher, where $W \ge 1/F$ as required by section 10 of SP-00022. The
   pipeline does not check this lower bound. It applies to the canvas rate independently of
   whether the source delivers a new frame on a given tick. SP-00031 still applies at any rate.
4. **Arithmetic.** Luma in single precision, block differences in double precision, each the sum
   over the block divided once by $|B|$, a power of two.
5. **Parameters.** $W = 2$ s, which the user cannot set. $T$ follows from the setting
   `v2_LoadBudget`, a budget $b$ from 0 to 1 in steps of 0.05 with the default 0.5 (SP-00011),
   by linear interpolation between these points:

    |  $b$ | $T$ |
    | ---: | --: |
    |    0 |  16 |
    | 0.25 |   8 |
    |  0.5 |   4 |
    | 0.75 |   2 |
    |    1 |   1 |

    $T$ is computed in double precision. A budget outside 0 to 1 is taken at the nearer end.
6. **Streams.** A new pipeline has no stream. While it has none, the next frame it processes
   (requirement 8) starts one, and the pipeline runs the network on that frame. The stream takes
   the $F$ and $T$ of that moment and keeps them: they are the ones in effect for its frames
   (section 9.4 of SP-00022). A `video_tick` ends the stream when:
    - the pipeline has processed no frame since the previous `video_tick`, as while the parent is
      not showing, the filter is disabled, or the target's size differs from the pipeline's;
    - ticks were skipped: `round(seconds * F)` of its argument is not 1;
    - the $F$ of the canvas differs from that of the stream, or libobs has no video and so no $F$;
    - the $T$ of the last `update` differs from that of the stream; or
    - the gate does not record the frame, because the staging surface cannot be mapped or
      memory runs out. A failed observation does not crash the pipeline. Discard the old stream
      and infer again before drawing the next processed frame (SP-00031).

    Nothing else ends a stream while the pipeline lives. In particular, a change of $T$ that is
    undone before the next `video_tick` does not, and neither does a change of another setting. A
    new selection or a new size of the target creates a new pipeline (SP-00002), so the image is
    derived in one way throughout a stream.
7. **Input.** The pipeline uses the gate on every source, and cannot tell whether a source lies in
   the domain of section 1.2 of SP-00022. It passes a frame at every tick, as D5 and section 9.3
   require. It departs from section 9.5 in one point: it runs the network on every frame for which
   the gate requests it, including a duplicate whose predecessor ran (requirement 11).

### Operation

8. The first `video_render` after a tick processes the frame (SP-00002 requirement 9). It renders
   the target and draws the model input. If the gate requested the network for this frame, or the
   frame is the first of its stream, it evaluates the network; otherwise it keeps the foreground
   probability of the last frame on which the network ran. It then prepares the composite from the
   target and that probability, and copies the model input to a staging surface of 256 x 144 BGRA.
9. The next `video_tick`, inside the graphics context, maps the staging surface, passes the image
   and whether the network ran to the gate, and keeps the request for the frame that the next
   `video_render` processes. Mapping waits for the copy if the GPU has not finished it. The copy
   follows the work of that frame, which has had a whole period of the canvas: while the GPU keeps
   up with the canvas it has finished, and the wait is short. A tick that ends the stream
   (requirement 6) discards the gate and its request, and passes the frame of the old stream to no
   later gate.
10. The probability that a held frame is composited with was computed in the same stream. The
    pipeline never composites a frame with a probability of an earlier stream or of another size.
11. A frame that the gate requested is an inference, even when it is a duplicate of its
    predecessor: the pipeline sees the frame only one tick later, so it cannot test before running
    the network whether the frame is a duplicate. The network then computes the same probability
    again, which costs time but changes no output.
12. Nothing but the model input is read back. The frame, the probability and the composite stay on
    the GPU.

## Verified by

- SP-01026: Inference gate rule, for requirements 1 to 4: the `InferenceGate` of the pipeline
  against the test vectors and the checks of SP-00022 section 16, with the image, the blocks and
  the arithmetic of this profile.
- SP-01024: Once per video frame, whose frames processed include the frames held by the gate.
- SP-01037: Inference stream, for requirements 3, 6, 8, 9 and 10: every condition that ends a stream,
  the $F$, $T$ and $M$ that a stream takes and keeps, and the model below, without libobs.
- SP-01024.7: A failed allocation during real frame observation ends the stream and the next
  processed frame runs a new inference.
- SP-01025: Inference gate, for requirements 5, 6, 8 and 11: a still source held after its first
  frame, a held frame drawn as the frame that ran the network, the ends of a stream, a change of $T$
  that is undone, a requested duplicate whose predecessor ran, and the mapping of the budget.
- SP-03001: Rendering does not stall.

Not tested: that the pipeline reads a change or lack of $F$ from libobs (requirement 6), which needs
libobs to reset or stop its video; the backend reporting a failed staging surface map; and the wait
of requirement 9 for a GPU that has not finished the copy. Review checks them.

The [mCRL2 model](SP-00023_inference-gate-in-the-mediapipe-pipeline.mcrl2) describes a stream
as a process of three states: the next frame runs the network, the next frame is held, or the frame
of this tick has been processed. The
[formulas](SP-00023_inference-gate-in-the-mediapipe-pipeline.mcf) check three things:

- the first frame of every stream runs the network (requirement 6), so no frame is held with a
  probability of an earlier stream (requirement 10);
- each tick processes at most one frame, and that frame follows the answer of the gate
  (requirement 8); and
- in every state a frame can be drawn and any tick can follow.

The check must print `true`. It then holds for every sequence of ticks and frames, however long.

The model does not compute the answer of the gate, which SP-00022 defines, and does not decide which
ticks are broken: `tick_broken` stands for a tick that ends the stream under any condition of
requirement 6 except the first, which the model derives from the frames processed. The formulas are
checked against the model, not against the C++ code. SP-01037.7 compares the C++ code with the model
over every short sequence of ticks and renders.

With the mCRL2 toolset installed, run the following command from the repository root.

```sh
mcrl22lps docs/specs/SP-00023_inference-gate-in-the-mediapipe-pipeline.mcrl2 |
    lps2pbes --formula=docs/specs/SP-00023_inference-gate-in-the-mediapipe-pipeline.mcf |
    pbessolve
```

## Rejected alternatives

- **No readback.** libobs decides on the CPU which passes to draw, so the gate must see the image
  on the CPU to skip the network. Without a readback the network has to run on every frame.
- **Reducing the blocks on the GPU and reading back only their differences.** It reads back 64
  values instead of the 144 KiB of the model input, but computes the luma and the block means at
  another precision and in another order than the gate that MPLSApplet was studied with. The
  readback of the model input is small next to the network's own passes.
- **Reading back the frame in the same tick.** It would let the pipeline test for a duplicate before
  running the network (requirement 11), but `gs_stagesurface_map` would wait every frame for the GPU
  to finish the frame just drawn, stalling the graphics thread.
- **Two staging surfaces used in turn.** Mapping the copy of two ticks before would never wait for
  the GPU, but the request made from frame N would then reach frame N + 2, while section 9.5 of
  SP-00022 has it concern the next frame, N + 1.
- **A setting that turns the gate on or off, or a separate pipeline ID for the pipeline with the
  gate.** The gate errs toward running the network on inputs that depart from its assumptions, and
  a budget of 1 runs it on any change beyond the noise. A switch or a second pipeline would ask the
  user a question whose answer they cannot judge.
- **Letting the user set $T$ or $W$.** $T$ is in units of the noise, which a user cannot judge, and
  SP-00022 section 10 advises against setting $W$, which describes the input rather than the output.
- **Knots evenly spaced in $T$.** In a slow motion the network runs about once every
  $T \hat\mu_b / v$ frames for a speed $v$, so halving $T$ at each quarter of the budget changes the
  inference rate by a like factor at each step of the dial, while evenly spaced values of $T$ would
  crowd its effect into the top of the dial.
