---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00022: Inference gate

This spec specifies the method of the inference gate: the decision rule, the model of the input
from which it is derived, what an application must fix to use it, and how it behaves. It refers to
no particular camera or image size, and names OBS Studio only as an example. SP-00023 is the
profile with which the MediaPipe pipeline of the plugin uses the gate.

## 1. Introduction

### 1.1 Problem

A segmentation network computes a foreground mask for each video frame. When consecutive frames
differ little, the mask of an earlier frame can be used instead, which saves the cost of the
network. For each frame, the gate decides between two outcomes: the network runs on the frame, or
the frame is composited with the mask of the last frame on which the network ran.

The decision should meet three aims:

- keep each composited frame close to the frame its mask was computed from;
- rarely run the network because of camera noise alone; and
- use no threshold set per camera, per room or per person within the input domain (section 1.2).

### 1.2 Scope

This spec specifies how the gate decides, given for each frame an image and whether the network ran
on it, and given the length of its window in frames. It does not specify how the image is derived
from the camera's frame, which part of the image is examined, the network, or how a mask is
composited. An application fixes these in a profile (section 11).

The gate judges how far the input has changed since the mask was computed. It does not judge the
quality of the mask.

Each decision applies to the next frame (section 9.5). A pipeline in which the mask of a frame
becomes available only after later frames have been composited is outside the scope of this spec.

**Input domain.** The method is built for video of one kind, which is its premise. The model of
section 3, property P1 of section 12 and the failure modes of section 13 are claimed only within it.
Properties P3 and the first paragraph of P4 follow from the rule alone and hold for any input on
which the application follows the requests. P2 and P5 hold for any input. The elements of the domain
are named so that those sections can say which element an input varies:

- **D1. Subject.** One person seated at a desk, framed from about the chest up. The person talks,
  gestures and moves the head and hands, and pauses between movements.
- **D2. Background.** An indoor room that is mostly still. It may contain things that move or change
  by themselves, such as a monitor, a desk fan or a curtain in a draught.
- **D3. Camera.** A webcam on a fixed mount, delivering compressed or uncompressed frames, with
  automatic exposure, white balance and focus. In low light it may lower its frame rate, strengthen
  temporal noise reduction, or stop delivering frames.
- **D4. Lighting.** Daylight through windows and electric lights, which may flicker at twice the
  mains frequency.
- **D5. Pipeline.** Within a stream (section 9.4), the application calls the gate once at every tick
  of a fixed clock of rate $F$, such as the output frame rate of the OBS canvas, at which OBS ticks
  every source once. The ticks are exactly $1/F$ seconds apart. At a tick at which the camera
  delivered no new frame, the pipeline repeats the previous frame bit for bit, so that its region
  equals that of its predecessor. In OBS this holds because the texture of a camera is updated only
  when a new frame arrives.

A moving or handheld camera, cuts between scenes, outdoor scenes and several people are outside the
domain. This spec does not describe them as failures: it makes no claim about them. The rule stays
defined for any input, and conformance (section 1.4) does not depend on D1 to D4. D5 is a property
of the pipeline rather than of the video, and sections 9.3 and 11 also require it of the
application.

### 1.3 Conventions

The key words "MUST", "MUST NOT", "SHOULD", "SHOULD NOT" and "MAY" are to be interpreted as
described in BCP 14 (RFC 2119, RFC 8174) when, and only when, they appear in all capitals.

Sections 1.3, 1.4, 2, 7, 8, 9, 10, 11 and 16, and section 5 up to its informative part, are
normative, except for paragraphs marked _Informative_ and sections 9.1, 11.1, 16.1 and 16.3, which
are informative as a whole. The other sections are informative, and the key words above appear only
in normative text. Section 1.2 defines the input domain, with its elements D1 to D5, and sections 3
and 4 and the rest of section 5 define the model and the quantities $c$, $N_\text{eff}$ and $\beta$.
They place no requirement on an implementation. Normative text cites them, the elements of the
domain and the assumptions A1 to A4, to state or justify a requirement; the citation adds no
requirement of its own.

### 1.4 Conformance

This spec places requirements on three things:

- **The gate** conforms if, for every frame it observes, it makes the request that section 8
  defines, and it reproduces the test vectors of section 16.2. The definitions of sections 2, 5, 7
  and 8 bind it, and so do the requirements of this section and of sections 9.2 and 9.4 whose
  subject is the gate. A gate is created with $T$, $M$ and the region and its $K$ blocks, takes for
  each frame the image and whether the network ran on it, and outputs the request. It has no other
  operation (section 9.4).
- **The application**, which passes frames to the gate and runs the network, conforms if it meets
  the requirements of sections 9.3, 9.4 and 9.5 whose subject is the application, and those of
  section 10.
- **The profile**, the document in which an application fixes what this spec leaves open, conforms
  if it states every item of section 11, the values it states meet section 10, and the choices it
  states meet the requirements of sections 9.2, 9.3 and 11 whose subject is the profile.

A gate that computes in floating point (section 9.2) conforms if its decisions differ from those of
exact arithmetic only on frames where, for some block, $\hat D_b$ and $T \hat\mu_b$ differ by no
more than the rounding error of their computation. The window is counted in frames (section 9.2,
step 2 of section 8), so it involves no rounding. The gate's test for a duplicate MUST be exact: it
MUST find a frame a duplicate if and only if its region equals that of its predecessor, as section 2
defines, whatever the precision of the block differences (section 9.2). The vectors are applied open
loop (section 16.2), so a decision that differs by rounding does not change the inputs of later
frames.

## 2. Terms

- **Frame index.** Frames are numbered $t = 0, 1, 2, \ldots$ in the order in which the gate observes
  them. Frame 0 is the _first frame_ the gate observes (section 9.4).
- **Frame rate.** $F > 0$ is the rate of the ticks at which the application calls the gate (D5),
  which the profile states (section 9.3). An application that meets section 9.3 therefore passes
  frames, duplicates included, $1/F$ seconds apart.
- **Time.** $\theta_t = t / F$ is the time of frame $t$ in seconds, measured from the first frame.
- **Window length.** $M = \lfloor W F \rfloor$ is the number of frame periods in $W$ seconds; a
  window holds $M + 1$ frames (section 5).
- **Image.** $Y_t(x)$ is the value of pixel $x$ of the image of frame $t$. The profile defines how
  the image is derived from the camera's frame. The value is called the _luma_ of the pixel,
  whatever its derivation.
- **Blocks.** The profile selects a region of the image and divides it into $K \ge 1$ disjoint
  blocks $b$. Every block has the same number $|B| \ge 1$ of pixels, a single symbol, so that one
  expression of the spread (section 4) serves every block of a camera. The rest of the image is not
  used.
- **Block difference.** For frames $t$ and $u$ and block $b$,

    $$D_b(t, u) = \frac{1}{|B|} \sum_{x \in b} \lvert Y_t(x) - Y_u(x) \rvert.$$

- **Duplicate.** Frame $t$ is a duplicate if $t > 0$ and $D_b(t, t-1) = 0$ for every block $b$, that
  is, if its region equals that of its predecessor. A pipeline produces duplicates when it outputs
  frames at a higher rate than the camera delivers them (D5), and so does a camera that stops
  delivering frames (D3) or a region clipped to a constant.
- **Ran, held.** The network _ran_ on a frame if the application tells the gate so. It does so when
  the frame's mask was computed from that frame, and in the one other case that section 9.5 allows.
  Otherwise the frame is _held_. A frame whose mask was computed from that frame is an _inference_.
- **Mask source.** $s_t$ is the last frame at or before $t$ on which the network ran.
- **Last recorded frame.** $p_t$ is the last frame at or before $t$, other than frame 0, that is not
  a duplicate.
- **Request.** The output of the gate after frame $t$: whether the network should run on frame
  $t+1$.
- **Lag.** The decision made after observing frame $t$ concerns frame $t+1$. The gate does not
  observe frame $t+1$ before deciding for it.
- **Inference rate.** Over an interval of frames, the share of them that are inferences.
- **Run, hold.** A _run_ is a maximal sequence of consecutive frames on which the network ran. A
  _hold_ is a maximal sequence of consecutive held frames.
- **Delivered frame rate.** $f$ is the number of frames per second that are not duplicates, averaged
  over a window. It varies when the camera changes its rate (D3).

## 3. Observation model

The model describes the frames that the camera delivered. A duplicate repeats the image of its
predecessor, noise included, and is not a separate observation. In this section and the next, $t$
and $u$ denote frames that are not duplicates. Where a later section uses a duplicate, such as a
mask source $s_t$ that is a duplicate, its image is that of the frame it repeats.

The model is

$$Y_t(x) = L_t(x) + n_t(x),$$

where $L_t$ is the scene without noise and $n_t$ is noise with zero mean. The method assumes:

- **A1. Temporal independence.** $n_t$ and $n_u$ are independent for $t \ne u$.
- **A2. Stationarity.** Within a block, the distribution of $n_t$ does not change over a window of
  $W$ seconds.
- **A3. A pair without change in every window.** Within any window of $M + 1$ frames, about $W$
  seconds, each block contains at least one pair of consecutive frames with $L_t = L_{t-1}$ on that
  block.
- **A4. Differences that are not zero.** Between consecutive frames, $D_b(t, t-1)$ is rarely exactly
  0: in every block, the chance that a window of $W$ seconds contains a zero difference is small. A
  block clipped to a constant, noise smaller than the quantization of $Y$, or a coding that copies
  unchanged parts of a frame violate A4.

A1 carries over from the camera's noise to the noise of the image under any derivation that computes
each frame's image from that frame alone, the same way for every frame. A temporal filter does not.
Any image can be written as a mean plus noise of zero mean. What a nonlinear derivation, or shot
noise, changes is that the noise then depends on the brightness, so A2 holds only while the scene
does not change, which is the case that the floor estimates.

**The assumptions in the domain.** A3 fails on any change of $L$ in a block that lasts longer than
$W$, whatever its cause: the person moving without a pause (D1), something in the background that
keeps changing (D2), automatic exposure, white balance or focus (D3), or flicker of the lighting
(D4). In the domain it is expected to hold in the background, which is mostly still, and in the
blocks covering the person while the person pauses. Its failure while the person moves without a
pause is the risk that section 13 accepts. A1 and A2 depend on the camera (D3) and on how the
profile derives the image, and A2 also fails briefly where the person enters or leaves a block,
changing its brightness (D1, D2). A4 depends on the camera and the profile, and on the scene where a
block is clipped to black or white, for example by a bright window or a dark object (D2, D4).

The rule uses no property of the noise distribution beyond these. Sections 4, 5, 10 and 12 use a
normal approximation to quantify how much a block difference varies. Section 13 describes what
happens when an assumption fails, and section 11.1 how to check an input.

## 4. The block difference without change

Suppose the scene does not change on block $b$ between frames $u$ and $t$, and
$\lvert \theta_t - \theta_u \rvert \le W$. Then $Y_t - Y_u = n_t - n_u$ on $b$, and by A1 and A2 its
distribution does not depend on $t - u$. Hence

$$\mathbb{E}\, D_b(t, u) = \mu_b,$$

with one value $\mu_b$ per block, the _noise level_ of the block. The difference between consecutive
frames therefore measures the same noise level as the difference from a mask source many frames
earlier.

A hold can last longer than $W$. If the noise changes during it, $D_b(t, s_t)$ mixes the noise of
two levels. When the noise rises, the floor follows only after $W$ (section 5), and $D_b(t, s_t)$
grows at once. When it falls, the floor falls at once, and $D_b(t, s_t)$ keeps the higher noise of
$s_t$. Either way the gate requests the network sooner, not later.

**Spread.** $c$ is the coefficient of variation of $D_b$ without change. If the $|B|$ pixel
differences were independent and identically distributed normal values, it would be

$$c = \frac{\sqrt{\pi/2 - 1}}{\sqrt{|B|}}.$$

The noise of neighbouring pixels may be correlated, for example after demosaicing, compression or
resampling. $N_\text{eff}$ is defined by $c = \sqrt{\pi/2 - 1} / \sqrt{N_\text{eff}}$, and measures
this correlation.

## 5. Noise floor

The gate estimates $\mu_b$ by the _noise floor_

$$\hat\mu_b(t) = \min_{\tau \in R_t} D_b(\tau, \tau - 1),$$

where the _record_ $R_t$ is the set of frames $\tau \le t$, other than frame 0, that are not
duplicates and satisfy $t - \tau \le M$. If no such frame exists, $R_t$ holds $p_t$ alone. If $p_t$
does not exist either, $R_t$ is empty, and $\hat\mu_b(t) = 0$ for every block.

The rest of this section is informative.

**Why the minimum.** By A3, once the record spans the whole window, it contains a consecutive pair
without change on each block. Before that, during the first $M$ frames of a stream, or during the
$M$ frames that begin at the first frame that is not a duplicate after $M$ or more duplicates in a
row, it may not (section 13). A pair without change has a difference of expectation $\mu_b$, and a
change makes $D_b$ larger in expectation. Duplicates are left out because $D_b = 0$ between a
duplicate and its predecessor says nothing about the noise. The window includes its boundary,
$t - \tau = M$, so it spans $M + 1$ frames, duplicates included.

**Empty record.** Until a frame other than frame 0 has been recorded, every frame since frame 0 has
the same region as frame 0, and there is no evidence of noise. With floors and predictions of 0, the
gate keeps the mask, as it does for a block whose floor and difference are both 0 (section 8).

**Bias.** The minimum of $n$ independent values with coefficient of variation $c$ is lower than
their mean by about $z_n c$, where $z_n$ is the magnitude of the expected minimum of $n$ standard
normal values. For example, $z_{61} = 2.33$ and $z_{31} = 2.06$. So the bias
$\beta = \mathbb{E}\,\hat\mu_b / \mu_b$ is approximately $1 - z_n c$, where
$n \approx f (M + 1) / F$, about $f W + f / F$, is the number of frames in $R_t$. Consecutive
differences share a frame and are not independent. The effective $n$ is therefore smaller, and this
approximation overstates the bias. It holds while $z_n c$ is small, say below 0.3. Like $c$, $\beta$
is a value per block; its subscript is left out.

**Tracking.** A fall of the noise lowers $\hat\mu_b$ at once. A rise is followed only after $M$
frames, that is, after $M / F \le W$ seconds at the rate $F$. Because $M$ is derived from $W$ and
$F$, this delay does not depend on the frame rate, as long as frames are passed at the rate $F$
(section 9.3).

## 6. Objective

When the network does not run on frame $t+1$, the gate aims at

$$D_b(t+1, s_t) \le T \mu_b \quad \text{for every block } b.$$

The tolerance $T$ is therefore the largest allowed difference between a composited frame and its
mask source, in units of the difference that noise alone produces. Because the rule tests against
$\hat\mu_b \approx \beta \mu_b$, the tolerance in effect is $T\beta$.

## 7. Prediction under the lag

Frame $t+1$ is not observed when the decision for it is made. The gate therefore predicts the
difference that matters for frame $t+1$ by its most recent observation, $\hat D_b(t)$:

- **If the network did not run on $t$**, frame $t+1$ will be composited with the mask of $s_t$, and

    $$\hat D_b(t) = D_b(t, s_t).$$

- **If the network ran on $t$**, then $s_t = t$, the difference that matters is $D_b(t+1, t)$, a
  difference between consecutive frames, and

    $$\hat D_b(t) = D_b(p_t, p_t - 1),$$

    or 0 if $p_t$ does not exist.

_Informative._ The first case cannot serve when the network ran on $t$: it would give
$D_b(t, t) = 0$ and never request the network on two consecutive frames (section 14.2). In the
second case, $p_t$ skips duplicates, whose difference of 0 would predict no motion.

## 8. Decision rule

For each frame $t$, in order, the gate takes $Y_t$ and whether the network ran on $t$, and:

1. If $t > 0$ and $t$ is not a duplicate, records $D_b(t, t-1)$ for every block, with $t$.
2. Discards every recorded frame $\tau$ with $t - \tau > M$, except the most recent recorded frame.
   What remains is $R_t$ (section 5).
3. If the network has run on no frame from 0 to $t$, requests the network for frame $t+1$, and
   stops.
4. Computes $\hat\mu_b(t)$ for every block (section 5).
5. Computes $\hat D_b(t)$ for every block (section 7).
6. Requests the network for frame $t+1$ if and only if $\hat D_b(t) > T \hat\mu_b(t)$ for some block
   $b$.

The comparison of step 6 is strict. A block with $\hat D_b(t) = T \hat\mu_b(t)$ does not request the
network. In particular, a block with $\hat\mu_b = 0$ requests the network if and only if
$\hat D_b > 0$.

_Informative._ Step 3 covers the start: before the network has run there is no mask to keep. If the
network ran on frame 0, the floors and predictions of frame 0 are 0, and the gate does not request
the network on frame 1. On a source whose every later frame is a duplicate, the gate keeps the mask
of the last frame on which the network ran, because every difference from it is 0. The frames that
step 2 keeps are those of $R_t$ as section 5 defines it, and the most recent recorded frame is
$p_t$.

_Informative._ If the network ran on $t$, $\hat D_b(t)$ is the difference of $p_t$, which step 2
always keeps in $R_t$, so $\hat D_b(t) \ge \hat\mu_b(t)$, whether or not $t$ is a duplicate. While
$R_t$ holds only that difference, as on frame 1, the two are equal, and because $T \ge 1$ (section
10) the gate does not request the network.

## 9. Operation

### 9.1 State

_Informative._ Between frames a gate needs at least:

- $Y_t$ of the region, for the difference to the next frame;
- $Y_{s_t}$ of the region, if the network has run;
- the frames of $R_t$, each with its index and its $K$ differences, the most recent of which are
  those of $p_t$;
- whether the network has run on any frame so far; and
- the index $t$ of the current frame, or the frames since each recorded frame.

### 9.2 Arithmetic

The rule is defined in exact arithmetic on the values of $Y$. An implementation MAY compute in
floating point, within the limits of section 1.4. The window is counted in frames: the gate compares
the integers $t - \tau$ and $M$, as step 2 states, and involves no time. The profile MUST state the
precision of the luma and of the block differences. The gate MUST NOT round a block difference
beyond the rounding of the arithmetic it computes in, for example to an integer.

### 9.3 Frame rate

The profile MUST state $F$ and $M$. $M$ MUST equal $\lfloor W F \rfloor$ computed exactly, with $F$
as the exact rational rate, such as $30000/1001$ for 29.97 frames per second.

Within a stream, the application MUST pass to the gate one frame at every tick of $1/F$ seconds of
its output, including a tick at which the camera delivered no new frame, at which it passes the
repeated frame, with the same region as the frame it repeats.

_Informative._ $M$ is stated, rather than left to be computed, so that no rounding of $W F$ can
change it. For example, $W = 2$ s at $F = 30000/1001$ gives $M = 59$, not 60. At the rate $F$, the
$M + 1$ frames of a window span $M / F$ seconds, at most $W$, and exactly $W$ when $W F$ is an
integer. The gate reads no time stamps. It counts frames, and $F$ converts the window from seconds
to frames. In OBS, $F$ is the output frame rate of the canvas, and the per-frame tick of a filter,
which OBS calls once for every source at each frame, drives the gate. Only the render callback can
produce the image, and OBS calls it once for each place the source is drawn, which can be none or
several in one frame. The first render after each tick therefore derives the image and keeps it
where the next tick passes it to the gate; later renders in the same frame reuse it. OBS calls both
on its graphics thread, ticks before renders, so the two share it without a lock. If no render
follows a tick, the next tick has no frame to pass, and section 9.4 ends the stream. Under load OBS
skips ticks: the argument of the tick, the seconds since the previous tick, is then $k / F$ with
$k > 1$, and rounding it times $F$ to an integer gives $k$. The $k - 1$ skipped ticks pass no frame,
so the stream ends there too. The image held at that tick was composited before the skipped ticks,
so it does not go to the new gate (section 9.4), and the new stream begins with the image of the
first render after the tick. A camera that delivers fewer frames, or stops, shows as duplicates (D3,
D5), which the record leaves out. A repeat is a duplicate by the test of section 2 only because its
region is identical to that of its predecessor, which D5 assumes; the test needs no threshold. The
frame index never decreases, so the gate needs no clock and no guard against time that goes back.

An application that passes only the frames a camera delivers does not conform to this section. Item
7 of its profile records the departure; it does not excuse it.

_Informative._ Such an application can use the camera's nominal rate in place of $F$. When the
camera lowers its frame rate (D3), $F$ stays as stated, and the stream goes on. The window then
holds as many frames as before but spans more than $W$ seconds, so the floor follows a rise of the
noise later, and the gate requests the network more often, not less.

### 9.4 Streams

A gate observes one _stream_: frames from one source, with images derived in one way, under one
stated rate $F$. A gate MUST start with no state and MUST keep its state for the life of the stream.
It has no operation that discards its state or changes $T$ or $M$.

The application MUST end the stream, and start a new gate for the frames that follow, before passing
a frame:

- from another source than the previous frame;
- whose image is derived differently from that of the previous frame, for example at another size or
  with another region; or
- under another stated rate $F$ (section 9.3), or with another $T$ or $W$, than the previous frame.
  The $F$, $T$ and $W$ of a frame are those in effect when the application composited it.

A frame belongs to the stream in which the application composited it. If the application ends a
stream after it has composited a frame that it has not yet passed to the gate, it MUST NOT pass that
frame to the new gate, and MAY pass it to the gate of the stream that ends or drop it. The new
stream begins with the first frame composited after the end.

If the application passes no frame at some tick, for example while the source is not shown or the
filter is disabled, it MUST end the stream before it passes a frame composited after that tick. The
application MAY end the stream at any other time. The new gate has the $T$ and $W$ in effect, and
the $M$ that the profile states for its $F$.

When a stream ends, the application MUST discard the last request of its gate, and MUST NOT
composite a frame of the next stream with a mask computed in an earlier one. It SHOULD run the
network on the first frame of the new stream, for which the gate makes no request. A frame of a
stream composited before the network has run in that stream has no mask, and the application MUST
output it fully transparent, as it outputs any frame for which its state gives no valid mask.

_Informative._ Each of these events changes what the application computes as a whole: the source,
the image, the rate or a parameter. For a new source, image or rate the application restarts its
processing anyway, and that is cheap compared with the network. A change of $T$ or $W$ touches only
the gate, but is rare, and ending the stream keeps the gate without an operation that changes its
state. The gate therefore needs no reset of its own: a new gate is part of the new stream, and an
old mask cannot survive into it.

### 9.5 Frames and requests

The application MUST pass to the gate, in order, every frame that it composites or on which the
network runs, except the frames that section 9.4 allows it to drop, and MUST treat each request as
concerning the next frame it passes. It SHOULD use the gate only on input within the domain of
section 1.2.

The application SHOULD run the network on every frame for which the gate requests it, and MAY run it
on other frames. The application SHOULD test, exactly as section 2 does, whether a requested frame
is a duplicate of its predecessor and the network ran on that predecessor. If so, it SHOULD
composite the frame with the mask of the predecessor instead of running the network, and if it does,
it MUST report the frame as one on which the network ran. Instead of the test of section 2, the
application MAY use its own knowledge that no new camera frame arrived at the tick. The gate
observes whether the network ran, so the rule stays defined for any sequence of runs. Properties P1,
P3 and P4 assume that requests were followed: that the network ran on every frame for which the gate
requested it, where a duplicate composited with the mask of its predecessor and reported as one on
which the network ran counts as such.

_Informative._ Under D5 the two tests agree, except where A4 fails in every block at once: a region
clipped to a constant (D2, D3, D4), noise smaller than the quantization of $Y$, or a coding that
copies unchanged parts of a frame (D3). The region of a new frame may then equal that of its
predecessor while the rest of the frame differs, and with the test of section 2 the mask of the
predecessor is substituted for it. The gate itself treats such a frame as a duplicate in any case.

_Informative._ A requested duplicate whose predecessor ran, reported as held, would end a run: its
prediction $D_b(t, s_t)$ is 0, so the gate would not request the network for the next frame, which
may be the next frame of the camera. With a camera at 30 frames per second on a canvas at 60, every
other camera frame would then keep the mask during fast motion (P3).

_Informative._ Under D5, a camera at a fraction of $F$ repeats every frame it delivers, so without
that test every run during motion would also run the network on each repeat, on an image it has
already seen. During the first $M$ frames of a stream, and during the $M$ frames that begin at the
first frame that is not a duplicate after $M$ or more duplicates in a row, the record spans less
than $W$, and the gate can miss a change (section 13). The application can run the network on such
frames without a request, as the paragraph above allows.

## 10. Parameters

The rule has two parameters, the tolerance $T$ and the window $W$ in seconds. The gate applies $W$
as the window length $M = \lfloor W F \rfloor$ in frames (section 2).

- $T$ MUST be at least 1. If $T < 1$, a frame on which the network ran always requests it again when
  its floor is above 0, because $\hat D_b(t) \ge \hat\mu_b(t) > T \hat\mu_b(t)$ (section 8), and
  while requests are followed and the floors are above 0, the network runs on every frame. $T$
  SHOULD be at least 2.
- $F$ MUST be greater than 0, and $W$ MUST be at least $1/F$, so that $M \ge 1$. With $M = 0$ the
  record would hold only $p_t$, the floor of a frame on which the network ran would equal its
  prediction, and the gate would never request the network after it: runs would last one frame, and
  P3 would not hold.

_Informative._ Below $T = 1/\beta$, noise alone exceeds the tolerance in a large share of frames. At
$T = 2$, by P1 (section 12), noise alone rarely exceeds the tolerance in a block with $c \le 0.1$,
that is, $N_\text{eff} \ge 57.1$. "Rarely" depends on $n$: with $c = 0.1$, the tail probability of
P1 is about $4 \times 10^{-8}$ per block and frame at $n = 61$, which is $W = 2$ s at 30 frames per
second, and about $6 \times 10^{-7}$ at $n = 121$, $W = 2$ s at 60 frames per second, which with
$K = 64$ blocks is an inference caused by noise about every 7 minutes. Above $T = 2$, $T$ trades the
inference rate against the difference of composited frames from their mask source, and the trade is
judged by viewing the output.

_Informative._ $W$ is chosen between two limits. A longer window makes A3 more likely to hold: in
the domain, it should be long enough that a block covering a seated person usually contains a pause
(D1). A shorter window follows a rise of the noise sooner (section 5). Holding at least 10 frames at
the lowest delivered frame rate keeps the minimum from resting on a few values. Whether a block
covering the person contains a pause cannot be checked on a still recording (section 11.1), so, like
$T$, $W$ is in the end chosen by viewing the output.

_Informative._ This spec derives no single value of either parameter. $T = 4$ and $W = 2$ s are
starting values for viewing the output, not results of the model.

_Informative._ $\beta$ depends on the number of frames in $R_t$, the frames among the $M + 1$ of the
window that are not duplicates, and so on the delivered frame rate. Between two rates the tolerance
in effect differs by about $(z_{n_1} - z_{n_2})\, c\, T$. With $W = 2$ s, halving the rate from 30
to 15 per second raises $\beta$ by about $0.27\,c$, whatever $F$ is, because $n$ depends on $f$. In
the domain this happens when a webcam lowers its frame rate in a dim room (D3).

$T$ is the only parameter whose meaning concerns the output, the allowed difference from the mask
source. An application MAY let the user set $T$. A change of $T$ begins a new stream (section 9.4),
and so costs one inference if the application runs the network on the first frame of the new stream,
as section 9.4 recommends, and otherwise outputs transparent frames until the network runs; while
the window fills again the gate is less sensitive (section 13), unless the application runs the
network on those frames (section 9.5). $W$ describes the statistics of the input, and SHOULD NOT be
set by the user. $F$ is a property of the application's output, not a choice.

## 11. Application profile

The profile of an application that uses the gate MUST specify:

1. **Image.** How $Y$ is derived from the camera's frame, and the unit of its values. The derivation
   SHOULD be the same on every frame (section 3), and MUST give a repeated frame the same region as
   the frame it repeats (D5).
2. **Region and blocks.** The region of the image examined, and its division into $K$ blocks of
   $|B|$ pixels each.
3. **Frame rate.** $F$, how the application obtains it, and $M$ (section 9.3). A profile that allows
   several rates states $M$ for each.
4. **Arithmetic.** The precision of the luma and of the block differences (section 9.2).
5. **Parameters.** The values of $T$ and $W$, and the range of $T$ if the user can set it (section
   10).
6. **Streams.** The events on which it ends a stream and starts a new gate, including those of
   section 9.4.
7. **Input.** Whether its input lies within the domain of section 1.2, and any element of the domain
   it departs from. A departure from D5 within a stream makes the application non-conforming
   (section 9.3); the profile records it.

The image, the blocks and the arithmetic SHOULD be chosen so that A4 holds: a block large enough,
and values fine enough, that a difference between consecutive frames is rarely exactly 0.

_Informative._ The method does not derive the region or the size of the blocks. A larger block
lowers $c$; a smaller block resolves a smaller moving region. In the domain, the motions that
matter, of the lips, the fingers or the edge of a hand, often cover a small share of a block, and
the mean of the block dilutes them. The size of the blocks is therefore traded between $c$ and the
size of the person's features at the usual framing (D1).

_Informative._ Choosing the blocks so that $c$ is small enough (section 11.1) is a choice made once
for an input format, not a threshold on the scene. It is still a choice per kind of camera, and so
stands in some tension with the third aim of section 1.1 when cameras differ widely in how their
noise is correlated.

### 11.1 Checking an input

_Informative._ Whether a camera and a profile meet the assumptions can be checked on a recording,
several times $W$ long and taken through the derivation of the profile, of the room under its usual
lighting with the person seated still. Such a recording shows the flicker of the room (D4) and the
noise reduction of the camera in that light (D3). Over the frames that are not duplicates:

1. **Spread.** For each block, estimate $c$ as $1.4826\,\mathrm{MAD} / \mathrm{median}$ of
   $D_b(t, t-1)$, where MAD is the median absolute deviation, and derive $N_\text{eff}$. Unlike the
   standard deviation, this estimate resists the frames that contain small movements. If any block
   has $c > 0.1$, larger blocks are needed for $T = 2$ to hold back noise (section 10). The
   criterion is set for $T = 2$ and is conservative at the starting value $T = 4$.
2. **A1.** Number the frames that are not duplicates $j = 0, 1, 2, \ldots$. For each block, compare
   the mean of the block difference between frames $j$ and $j - k$ of that numbering, for lags $k$
   up to $f W$, with the mean at $k = 1$. Under A1 the ratio stays near 1. A ratio that grows with
   $k$ in most blocks indicates temporal noise reduction or inter-frame coding, which makes the gate
   run the network more often (section 13). A mean that rises and falls periodically with $k$
   indicates flicker of the lighting, which is a change of $L$ and counts against A3, not A1.
3. **A4.** Count the zero values of $D_b(t, t-1)$ per block. Under A4 they are far fewer than one
   per $f W$ frames.

4. **A3 from the camera and the lighting.** With the person still, the floors and the mean luma of
   every block stay nearly constant over the recording. Floors that are higher with the electric
   light on than with it off indicate flicker that beats fast with the frame rate (D4). A mean luma
   that rises and falls with a period longer than $W$ indicates flicker that beats slowly, which
   runs the network periodically (section 13). A mean luma or a floor that steps indicates exposure,
   white balance or focus changing (D3).

Things in the room that change by themselves, such as a fan or a monitor (D2), show in a still
recording as well. The parts of A3 that come from the person (D1) cannot be checked on it, and are
judged by viewing the output.

## 12. Properties

### P1. Inferences caused by noise alone

In the domain, many blocks show only the still background (D2), how many depending on the region of
the profile and the framing, so the rate of P1 is the base rate of inferences; the rest come from
the blocks covering the person (D1).

Without change, $\hat D_b / \hat\mu_b$ is about $1/\beta$, with coefficient of variation about $c$.
In the normal approximation, the expected rate of inferences caused by noise alone is approximately
bounded, by the union bound, by

$$r \lesssim K f\, Q\!\left(\frac{T\beta - 1}{c}\right),$$

where $Q$ is the upper tail of the standard normal distribution. The approximation ignores the
variance of $\hat\mu_b$. Real tails are heavier than normal, and the blocks with the largest $c$
dominate $r$. For example, with $c = 0.1$ and $n = 61$,
$\beta \approx 1 - 2.326 \times 0.1 = 0.7674$. At $T = 2$ the argument of $Q$ is then
$(2 \times 0.7674 - 1)/0.1 = 5.35$, and $Q(5.35) \approx 4 \times 10^{-8}$ per block and frame.

### P2. Difference of a composited frame from its mask source

Per pixel,
$\lvert Y_{t+1} - Y_{s_t} \rvert \le \lvert Y_{t+1} - Y_t \rvert + \lvert Y_t - Y_{s_t} \rvert$, and
so for the block means

$$D_b(t+1, s_t) \le D_b(t, s_t) + D_b(t+1, t).$$

Suppose the network ran neither on $t$ nor on $t+1$, and the gate did not request it for $t+1$. Then
frame $t+1$ is composited with the mask of $s_t$, $D_b(t, s_t) \le T \hat\mu_b(t)$, and therefore

$$D_b(t+1, s_t) \le T \hat\mu_b(t) + D_b(t+1, t).$$

The rule does not bound the second term. If the network ran on $t$, so that $s_t = t$, the rule
bounds only the prediction $D_b(p_t, p_t - 1)$, not $D_b(t+1, t)$ (P3).

### P3. Consecutive frames that each move by more than the tolerance

Suppose the network ran on a frame $t > 0$ that is not a duplicate, and
$D_b(t, t-1) > T \hat\mu_b(t)$ in some block. Then the gate requests the network for $t+1$. A run
therefore continues while every frame that is not a duplicate differs from its predecessor by more
than the tolerance in some block. A duplicate on which the network ran (section 9.5) is judged by
the same $D_b(p_t, p_t - 1)$ as its predecessor, so it continues the run if its predecessor did,
unless a floor has risen in between. The run ends after the first frame whose prediction is within
the tolerance in every block.

The frame after that keeps the mask, unless the application runs the network on it without a request
(section 9.5). Its difference from the mask source is not bounded by the rule. The error of the
prediction is $D_b(t+1, t) - D_b(p_t, p_t - 1)$, the change of the consecutive difference between
two frames.

### P4. Runs caused by a slow drift last one frame

Suppose the scene drifts so slowly that $D_b(t, t-1) \le T \hat\mu_b(t)$ in every block, while
$D_b(t, s_t)$ grows. When $D_b(t, s_t)$ exceeds $T \hat\mu_b(t)$, the gate requests the network for
the next frame. That frame differs from its predecessor by no more than the tolerance, so the run
lasts one frame. The interval between runs grows with $T$.

_Within the domain._ A drift that lasts longer than $W$ violates A3, because no consecutive pair is
then without change. $\hat\mu_b$ is nevertheless nearly unaffected while the drift per frame is
small compared with the noise.

### P5. A held repeated frame adds nothing

Let frame $t$ be a duplicate. Step 1 records nothing for it, and its region equals that of $t - 1$.
For any later frame $u$, therefore, $D_b(u, t) = D_b(u, t - 1)$, and $p_u$ and every recorded
difference are the same as if frame $t$ were absent, except that the window has advanced by one
frame. If the network ran neither on $t$ nor on $t - 1$, the prediction of $t$, $D_b(t, s_t)$,
equals that of $t - 1$, while its floor can only have risen, because step 2 only removes frames. If
the network ran on $t - 1$ and not on $t$, then $s_t = t - 1$, the prediction of $t$ is
$D_b(t, t - 1) = 0$, and $t$ requests nothing. If the network has run on no frame yet, step 3
requests on both. A held duplicate therefore requests the network only if its predecessor did. A
duplicate on which the network ran becomes the mask source, which changes what later frames are
compared with. The test of a duplicate is exact equality, so P5 needs no threshold. A repeat whose
region is not identical is not a duplicate, and P5 says nothing about it; D5 assumes there is none.

## 13. Failure modes

Within the domain of section 1.2, each assumption fails under some variation of an element of the
domain. This section lists those variations. The failure is _safe_ if the gate then runs the network
more often than needed, and _unsafe_ if it keeps masks longer than the objective of section 6
allows. Inputs outside the domain are not listed: this spec makes no claim about them.

| Element       | Variation                                                                                                                                                         | Assumption                                                                                                                  | Consequence                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             | Direction                                                                                                                                                                                                      |
| ------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| D1 Subject    | Talking or gesturing without a pause for longer than $W$                                                                                                          | A3 in the blocks covering the person                                                                                        | The floors of those blocks rise to the motion, and the mask can be kept for the whole motion (below)                                                                                                                                                                                                                                                                                                                                                                                                    | Unsafe, while the motion lasts                                                                                                                                                                                 |
| D2 Background | A monitor, a fan or a curtain that keeps changing                                                                                                                 | A3 in its blocks                                                                                                            | The floors of those blocks stay at the size of the change; it matters only where the person's outline enters those blocks                                                                                                                                                                                                                                                                                                                                                                               | Unsafe, for as long as it lasts                                                                                                                                                                                |
| D2 Background | The light of a monitor changing on the person's face or hands                                                                                                     | A3 in the blocks covering the person                                                                                        | The floors of those blocks stay at the size of the change of light                                                                                                                                                                                                                                                                                                                                                                                                                                      | Unsafe, for as long as it lasts                                                                                                                                                                                |
| D3 Camera     | Temporal noise reduction; inter-frame coding such as H.264                                                                                                        | A1                                                                                                                          | Consecutive differences understate the differences over longer lags                                                                                                                                                                                                                                                                                                                                                                                                                                     | Safe: more inferences                                                                                                                                                                                          |
| D3 Camera     | Automatic exposure or white balance changing over longer than $W$, often in response to the person leaning in or raising a hand                                   | A3 in every block                                                                                                           | While the change of each frame is not small compared with the noise, every floor rises to it; a slower change is a slow drift, which leaves the floors nearly unaffected (P4)                                                                                                                                                                                                                                                                                                                           | Unsafe, while it lasts                                                                                                                                                                                         |
| D3 Camera     | Autofocus hunting                                                                                                                                                 | A3 in every block whose image it changes                                                                                    | As for automatic exposure: those floors rise to the change of each frame                                                                                                                                                                                                                                                                                                                                                                                                                                | Unsafe, while it lasts                                                                                                                                                                                         |
| D3 Camera     | Gain raised after a change of exposure                                                                                                                            | A2, rising noise                                                                                                            | The floor follows only after $W$; until then the noise exceeds the tolerance more often                                                                                                                                                                                                                                                                                                                                                                                                                 | Safe: more inferences                                                                                                                                                                                          |
| D1, D2        | The person enters or leaves a block, changing its brightness and with it the noise                                                                                | A2                                                                                                                          | As for a change of gain: a rise is followed after $W$, a fall at once (section 4)                                                                                                                                                                                                                                                                                                                                                                                                                       | Safe: more inferences                                                                                                                                                                                          |
| D3 Camera     | Gain lowered after a change of exposure                                                                                                                           | A2, falling noise                                                                                                           | The floor follows at once, and a held frame keeps the higher noise of its mask source (section 4)                                                                                                                                                                                                                                                                                                                                                                                                       | Safe: more inferences during a hold                                                                                                                                                                            |
| D3 Camera     | Low light: a lower frame rate and stronger noise reduction at once                                                                                                | A1, A4; the lower rate makes A3 slightly less likely in the person's blocks, because a pause must span two delivered frames | The noise reduction and any zero differences act as in their rows, and the saving may largely disappear in a dim room. With frames passed at $F$, the lower rate leaves fewer differences in the window, which raises $\beta$: at half the rate, from 30 to 15 per second with $W = 2$ s, the tolerance in effect rises by about $0.27\,c\,T$ (section 10)                                                                                                                                              | Safe from the noise reduction and A4; slightly less sensitive from the rate                                                                                                                                    |
| D3 Camera     | The camera stops delivering frames, and the pipeline repeats the last one                                                                                         | None                                                                                                                        | Every frame is a duplicate, and the mask is kept while nothing changes; when frames resume after more than $W$, see the next row                                                                                                                                                                                                                                                                                                                                                                        | Neither                                                                                                                                                                                                        |
| D3 Camera     | Frames resume after the camera stopped for about $W$ or longer: $M$ or more duplicates in a row (section 5)                                                       | A3: for $M$ frames, the record spans less than $W$                                                                          | The first new frame is the only frame in the record, and its difference from the frame before the stop sets the floor. If the mask source is the last frame before the stop or a repeat of it, for example because the network ran on that frame, the difference also equals the prediction; with an older mask source the prediction rarely exceeds $T$ times this single difference either. The gate therefore does not, or rarely does, request the network for the next frame, however much changed | Unsafe, for one camera frame and its repeats; then, if the person keeps moving, as when a stream starts while the person moves. Running the network on the first new frame avoids the first part (section 9.5) |
| D1 Subject    | The stream starts while the person moves                                                                                                                          | A3: the record spans less than $W$                                                                                          | The floors rise to the motion as in the first row                                                                                                                                                                                                                                                                                                                                                                                                                                                       | Unsafe, for at most $W$                                                                                                                                                                                        |
| D5 Pipeline   | The stream ends because ticks were skipped under load, or because the application passed no frame at a tick (section 9.4)                                         | A3: the record of the new stream spans less than $W$                                                                        | Each end costs the inference on the first frame of the new stream, if the application follows section 9.4, and the new stream starts as in the previous row; under sustained load the window may rarely fill, and the added inferences add to the load                                                                                                                                                                                                                                                  | Unsafe if the person moves, for at most $W$ after each end                                                                                                                                                     |
| D2, D3, D4    | A block clipped to black or white; noise below the quantization of $Y$; coding that copies unchanged parts of a frame                                             | A4                                                                                                                          | A single zero difference sets $\hat\mu_b = 0$ for at least $M + 1$ frames, and for as long as no later frame is recorded, and any nonzero difference in that block then requests the network                                                                                                                                                                                                                                                                                                            | Safe: more inferences, up to every frame                                                                                                                                                                       |
| D4 Lighting   | Flicker at twice the mains frequency beating with the frame rate at a period shorter than $W$, in every block or in rolling bands, for as long as the light is on | A3 in every block                                                                                                           | Every floor stays at the size of the flicker, and the whole frame is less sensitive                                                                                                                                                                                                                                                                                                                                                                                                                     | Unsafe, for as long as it lasts                                                                                                                                                                                |
| D4 Lighting   | Flicker beating with the frame rate at a period longer than $W$, such as light at 120 Hz filmed at 29.97 fps; rolling bands that move slowly                      | A3, as a slow drift                                                                                                         | As in P4: the floors are nearly unaffected, and runs of one frame recur with the beat                                                                                                                                                                                                                                                                                                                                                                                                                   | Safe: more inferences                                                                                                                                                                                          |

**Motion longer than W.** Under a motion longer than $W$, the record of a block holds only
differences of the motion. The premise of P3 is then rarely met: a held frame requests the network
only once its difference from the mask source exceeds $T$ times the smallest of those differences,
$m$. How soon that happens depends on how the difference grows with the number of held frames:

- **Differences that add up.** In a uniform change of brightness, such as a change of exposure, or a
  slow motion of smooth content, such as skin or a wall, the $k$-th held frame after an inference
  differs from its mask source by about $k m$. Because the comparison is strict, the request follows
  the $(\lfloor T \rfloor + 1)$-th held frame. The network then runs on about one frame in
  $\lfloor T \rfloor + 2$ instead of on every frame, and composited frames trail the motion by up to
  $\lfloor T \rfloor + 1$ frames: one in 6 and up to 5 frames at $T = 4$. These counts are in frames
  that are not duplicates. When the camera delivers at a fraction of $F$, the request after the
  frame that exceeded can fall on its repeat, so the network runs one camera frame sooner: one in 5
  camera frames at $T = 4$ with a camera at half of $F$.
- **Differences that saturate.** Hair, patterned clothing and hands are textured (D1). When textured
  content moves by more than a few pixels per frame, a frame no longer resembles the frame before
  it, and the difference from the mask source stops growing at about the same level as $m$. If that
  level is at most $T m$, no held frame requests the network, and the mask is kept for as long as
  the motion lasts. In the domain this is the expected form of the risk: a person who talks or
  gestures without a pause for longer than $W$. In background removal it shows as a mask that lags
  the hands or the face, cutting into them or leaving background beside them, while the inference
  rate falls during the motion instead of rising.

Once the motion stops, the floor falls at once, and the next difference from the mask source
requests the network.

**No limit on a hold.** The rule keeps a mask for as long as the input stays within the tolerance.
On a still scene, a mask is kept indefinitely, including a poor one, because the gate does not judge
masks (section 1.2). The rule has no maximum length of a hold and no upper limit on the floor.
Either would bound the unsafe failures of A3, at the cost of a parameter with no meaning in the
model (section 14.1). An application that needs such a bound can run the network on frames the gate
did not request, for example at a fixed interval, as section 9.5 allows. The rule stays defined.

## 14. Design principles and alternatives

### 14.1 Principles

- **One rule for every input of the domain.** The rule has no threshold in units of luma and no case
  that depends on the camera, the room, the person or the frame rate. The domain itself is the
  premise (section 1.2). This is the third aim of section 1.1.
- **One meaning per parameter.** $T$ is the allowed difference from the mask source in units of the
  noise level. $W$ is the time over which the noise is taken to be stationary.
- **No state beyond the model.** The state is what sections 5 and 7 need. A change in behaviour is
  made through $T$, not through a further state or parameter.

### 14.2 Comparing a frame on which the network ran with itself

This is the first case of section 7 applied when the network ran on $t$. It gives $D_b(t, t) = 0$,
so the network never runs on two consecutive frames. When every frame moves by more than the
tolerance, the network then runs on every other frame, and every other composited frame has a
difference from its mask source that the rule does not bound.

### 14.3 Comparing a frame on which the network ran with the previous mask source

This replaces the prediction of the second case of section 7 with $D_b(t, s_{t-1})$.

- **Within a run of frames that are not duplicates** the two coincide, because $s_{t-1} = t - 1$.
- **After a drift**, $D_b(t, s_{t-1})$ contains the drift that triggered the run. It usually still
  exceeds the tolerance, so the network runs on the next frame as well, and runs caused by a drift
  last two frames instead of one (P4). The extra frame is a cost with no benefit to the objective.
- **On a duplicate on which the network ran** (section 9.5), $s_{t-1} = t - 1$, so
  $D_b(t, s_{t-1}) = 0$. A run then ends at the first repeated frame while the frames still move,
  which breaks P3.

### 14.4 Hysteresis

A second tolerance $R T$ with $R < 1$ can apply to frames on which the network ran during a run. The
run then ends only when a frame differs from its predecessor by no more than $R T \hat\mu_b$. By P3,
a run already continues while the frames move by more than the tolerance. A lower $R$ only lengthens
runs, which a lower $T$ also does, and it adds a parameter and a state.

### 14.5 One formula for both cases of section 7

Judging every frame by $D_b(t, s_t) + D_b(p_t, p_t - 1)$ removes the case distinction of section 7,
because the first term is 0 when the network ran on $t$. In a held frame without change, however,
the formula counts the noise twice: its value is about $2/\beta$ times the floor rather than
$1/\beta$. $T$ then no longer equals the allowed difference from the mask source, which breaks the
second principle. The formula is rejected for that reason alone, not for its behaviour on any input.

## 15. Cost

Per frame, the gate makes one pass over the pixels of the region, computing at most two absolute
differences per pixel, and, for each of the $K$ blocks, the minimum over the frames of $R_t$, at
most $M + 1$ frames. It keeps two images of the region and $K$ differences for each frame of $R_t$.
Where the image is in GPU memory, it is read back for the gate.

## 16. Tests

_Informative._ The gate serves the quality of the output as a viewer judges it, which has few hard
failures. Its tests therefore fix only the decisions that this quality depends on, against three
criteria:

- **C1 Safety.** The gate does not keep a mask on a frame for which the rule requests the network:
  runs continue while the frames move (P3), the prediction of a frame after which the mask is kept
  stays within $T \hat\mu_b$ (P2), and no mask crosses into another stream (section 9.4).
- **C2 Economy.** Noise alone rarely requests the network (P1), and a held repeated frame adds
  nothing (P5).
- **C3 Agreement.** Gates that follow this spec independently make the same decisions.

### 16.1 Mutations

A _mutation_ is a departure from the rule that a reading of this spec can produce: a misreading of a
definition or of a step, or an alternative that section 14 rejects. Each is classed by the side to
which it departs, frame by frame: against the rule on the same frames and the same runs of the
network, for any history of runs that section 9.5 allows.

- **Required.** It keeps the mask on some frame for which the rule requests the network, other than
  at a tie or within the rounding error that section 1.4 allows, and so breaks C1. The vectors of
  section 16.2 reject every required mutation of the table below.
- **Recommended.** It requests the network only more often than the rule, or departs only at a tie
  or within that rounding error. It costs inferences or agreement, not safety. The checks of section
  16.3 measure the ones that the domain makes systematic.

A mutation that the domain makes rare or harmless is not tested, and neither is an alternative of
section 14 that only requests more often (sections 14.4 and 14.5). A held duplicate predicted by
$D_b(p_t, p_t - 1)$ is required but not tested: it keeps the mask where the rule requests only after
a request that was not followed, which an application that follows the requests makes rare.

| Required mutation                                                                                         | Section | Rejected by rows         |
| --------------------------------------------------------------------------------------------------------- | ------- | ------------------------ |
| The sum of the predictions compared with $T$ times the sum of the floors, or the largest with the largest | 8       | 22                       |
| One floor for every block, the largest                                                                    | 5       | 22                       |
| The block difference taken as the largest difference of a pixel                                           | 2       | 29                       |
| The block difference taken as the absolute difference of the means of the block                           | 2       | 28, 29                   |
| A block with a floor of 0 left out of the comparison                                                      | 8       | 17                       |
| The differences of duplicates recorded, so that $p_t$ can be a duplicate                                  | 5, 8    | 3, 7, 10 to 14, 30       |
| The window one frame shorter                                                                              | 8       | 5                        |
| The floor taken before the difference of the frame is recorded                                            | 8       | 1, 19, 27                |
| Differences recorded only after the first run                                                             | 8       | 25                       |
| No step 3, with $\hat D_b = 0$ while no mask source exists                                                | 8       | 23, 24                   |
| A held frame predicted by $D_b(t, t - 1)$                                                                 | 7       | 15, 21, 29               |
| A frame on which the network ran predicted by $D_b(t, t - 1)$                                             | 7       | 10                       |
| A frame on which the network ran compared with itself                                                     | 14.2    | 9, 10, 25                |
| A frame on which the network ran compared with the previous mask source                                   | 14.3    | 10, 16, 30               |
| A duplicate on which the network ran not made the mask source                                             | 7       | 31                       |
| Block differences rounded or truncated to integers                                                        | 9.2     | 30, 31, 34               |
| The state kept across streams                                                                             | 9.4     | 18 to 21, 23, 26, 27, 32 |

| Recommended mutation                    | Section | Input of section 16.3 that shows it                    |
| --------------------------------------- | ------- | ------------------------------------------------------ |
| The strict comparison made $\ge$        | 8       | A block clipped to a constant                          |
| One floor for every block, the smallest | 5       | Noise that differs between the blocks; a clipped block |

### 16.2 Vectors

These vectors fix the decisions of a conforming gate. They use $K = 2$ blocks, $T = 2$, $W = 1$ s
and $F = 4$, so that $M = 4$. Every pixel of a block has the same value, so $D_b$ is the absolute
difference of the values given, except in rows 26 to 34, where a block has two pixels and a cell
gives both values. The first value of a cell is that of the same pixel in every row, and the second
that of the other. A cell with a single value gives that value to both pixels. A gate with larger
blocks, of an even number of pixels, gives the first value to the same half of the pixels of a block
in every row, and the second to the other half. A gate whose application's profile fixes $K$, $|B|$,
$T$, $W$, $F$ or $M$ is tested by configuring its decision logic as here.

The vectors are applied open loop: the column Ran gives whether the network ran on each row,
whatever the gate requested before. The application here does not always follow the requests, which
section 9.5 allows: the network ran without a request on rows 1, 19, 27 and 30, and did not run when
requested on rows 24 and 31. It also did not run on row 23, the first frame of a stream, for which
the gate makes no request, against the recommendation of section 9.4.

The inputs are the values of blocks 1 and 2, whether the network ran, and whether the application
started a new gate, beginning a new stream, before the row (column New gate). Rows 0, 18, 23, 26 and
32 begin streams. The column $t$ gives the frame index of section 2, which starts at 0 in each
stream. The outputs are whether the row is a duplicate, the floors $\hat\mu$ and predictions
$\hat D$ of blocks 1 and 2, and the request. The request is normative. The duplicate flag, the
floors, the predictions and the column Case are informative: the gate does not output the first
three (section 1.4), and they help to find a difference. A gate under test is given the values of
the table as luma, in the unit of the table, and MUST reproduce every request; the allowance of
section 1.4 for floating point does not apply to the vectors. A blank cell means no. A dash means
not computed, because step 3 stopped. The rows are numbered in the order observed.

The values are small integers and halves, which binary floating point represents exactly. A gate in
floating point that sums the absolute differences of a block and divides the sum once by $|B|$, or
whose $|B|$ is a power of two, therefore reproduces every decision, including the ties. A gate that
divides each term by $|B|$ before summing may not, and then does not conform. Block 2 is constant
within each stream except at row 17 and in rows 19 to 22 and 27, so its floor is 0 and its
comparison is $0 > 0$, a tie, on every other row on which step 6 runs. This violates A4 on purpose:
the vectors also fix the behaviour outside the assumptions.

Rows 0 to 17 follow one stream through recording, the window, the two cases of the prediction, ties
and a drift. Rows 18 to 22 give the blocks floors that differ, so that only a comparison made block
by block reproduces them. Rows 23 to 25 test step 3 and a difference recorded before the first run,
rows 26 to 29 the mean of the absolute differences of the pixels (section 2), rows 30 and 31 a
duplicate on which the network ran becoming the mask source, and rows 32 to 34 block differences
that are not integers.

| Row | $t$ | Block 1   | Block 2 | Ran | New gate | Duplicate | $\hat\mu$ | $\hat D$ | Request | Case                                                                                                                                                                     |
| --- | --- | --------- | ------- | --- | -------- | --------- | --------- | -------- | ------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| 0   | 0   | 10        | 10      | yes | yes      |           | 0, 0      | 0, 0     | no      | First frame: empty record, floors of 0                                                                                                                                   |
| 1   | 1   | 11        | 10      | yes |          |           | 1, 0      | 1, 0     | no      | Second frame: $\hat D$ is the only recorded difference                                                                                                                   |
| 2   | 2   | 9         | 10      | no  |          |           | 1, 0      | 2, 0     | no      | Tie: $2 = T \cdot 1$ keeps the mask                                                                                                                                      |
| 3   | 3   | 9         | 10      | no  |          | yes       | 1, 0      | 2, 0     | no      | Held duplicate: nothing recorded                                                                                                                                         |
| 4   | 4   | 11        | 10      | no  |          |           | 1, 0      | 0, 0     | no      | Back to the mask source                                                                                                                                                  |
| 5   | 5   | 8         | 10      | no  |          |           | 1, 0      | 3, 0     | yes     | Frame 1, at $t - M$, stays in $R_t$; without it $\hat\mu = 2$ in block 1 and no request                                                                                  |
| 6   | 6   | 8         | 10      | yes |          | yes       | 2, 0      | 3, 0     | no      | Duplicate that ran: judged by the difference of frame 5                                                                                                                  |
| 7   | 7   | 10        | 10      | no  |          |           | 2, 0      | 2, 0     | no      | Held                                                                                                                                                                     |
| 8   | 8   | 16        | 10      | no  |          |           | 2, 0      | 8, 0     | yes     | Motion                                                                                                                                                                   |
| 9   | 9   | 22        | 10      | yes |          |           | 2, 0      | 6, 0     | yes     | The run continues (P3)                                                                                                                                                   |
| 10  | 10  | 22        | 10      | yes |          | yes       | 2, 0      | 6, 0     | yes     | Duplicate that ran continues the run                                                                                                                                     |
| 11  | 11  | 23        | 10      | yes |          |           | 1, 0      | 1, 0     | no      | The run ends                                                                                                                                                             |
| 12  | 12  | 24        | 10      | no  |          |           | 1, 0      | 1, 0     | no      | Drift                                                                                                                                                                    |
| 13  | 13  | 22        | 10      | no  |          |           | 1, 0      | 1, 0     | no      | Drift                                                                                                                                                                    |
| 14  | 14  | 21        | 10      | no  |          |           | 1, 0      | 2, 0     | no      | Drift, tie at the tolerance                                                                                                                                              |
| 15  | 15  | 20        | 10      | no  |          |           | 1, 0      | 3, 0     | yes     | Drift beyond the tolerance                                                                                                                                               |
| 16  | 16  | 19        | 10      | yes |          |           | 1, 0      | 1, 0     | no      | The drift's run lasts one frame (P4)                                                                                                                                     |
| 17  | 17  | 19        | 11      | no  |          |           | 0, 0      | 0, 1     | yes     | Floor of 0 in block 2: any difference requests                                                                                                                           |
| 18  | 0   | 10        | 10      | yes | yes      |           | 0, 0      | 0, 0     | no      | New stream                                                                                                                                                               |
| 19  | 1   | 11        | 14      | yes |          |           | 1, 4      | 1, 4     | no      | Floors that differ between the blocks                                                                                                                                    |
| 20  | 2   | 10        | 10      | no  |          |           | 1, 4      | 1, 4     | no      | Held                                                                                                                                                                     |
| 21  | 3   | 11        | 21      | no  |          |           | 1, 4      | 0, 7     | no      | A large difference in the block with the large floor: no request; the smaller floor shared by both blocks would request                                                  |
| 22  | 4   | 14        | 17      | no  |          |           | 1, 4      | 3, 3     | yes     | Only block 1 exceeds: comparing the sum of $\hat D$ with $T$ times the sum of $\hat\mu$, or the largest $\hat D$ with $T$ times the largest $\hat\mu$, would not request |
| 23  | 0   | 10        | 10      | no  | yes      |           | —         | —        | yes     | New stream; the network did not run on frame 0                                                                                                                           |
| 24  | 1   | 11        | 10      | no  |          |           | —         | —        | yes     | Recorded, although the network has not run in this stream                                                                                                                |
| 25  | 2   | 14        | 10      | yes |          |           | 1, 0      | 3, 0     | yes     | First run: frame 1, recorded before it, sets the floor of 1; without it the floor would be 3 and no request                                                              |
| 26  | 0   | 10        | 10      | yes | yes      |           | 0, 0      | 0, 0     | no      | New stream; blocks of two pixels                                                                                                                                         |
| 27  | 1   | 11 and 9  | 11      | yes |          |           | 1, 1      | 1, 1     | no      | Block 1 changes by $+1$ and $-1$: the mean of the absolute differences is 1, the absolute difference of the means 0                                                      |
| 28  | 2   | 11        | 11      | no  |          |           | 1, 0      | 1, 0     | no      | Held; with the difference of the means, block 1 would have a floor of 0 and request                                                                                      |
| 29  | 3   | 14 and 9  | 11      | no  |          |           | 1, 0      | 3/2, 0   | no      | $\hat D = (3 + 0)/2$; with the largest difference of a pixel, $\hat D = 3$ would request                                                                                 |
| 30  | 4   | 14 and 9  | 11      | yes |          | yes       | 1, 0      | 5/2, 0   | yes     | Duplicate that ran: judged by the difference of frame 3, $5/2 > T \cdot 1$; it becomes the mask source                                                                   |
| 31  | 5   | 11        | 11      | no  |          |           | 1, 0      | 5/2, 0   | yes     | Judged against frame 4, the mask source; against frame 1, the mask source of row 27, $\hat D = 1$ and no request                                                         |
| 32  | 0   | 10        | 10      | yes | yes      |           | 0, 0      | 0, 0     | no      | New stream; blocks of two pixels                                                                                                                                         |
| 33  | 1   | 11 and 12 | 10      | no  |          |           | 3/2, 0    | 3/2, 0   | no      | Held; a difference of 3/2                                                                                                                                                |
| 34  | 2   | 13 and 14 | 10      | no  |          |           | 3/2, 0    | 7/2, 0   | yes     | $7/2 > T \cdot 3/2$; with differences rounded to integers, $4 > T \cdot 2$ fails and no request                                                                          |

### 16.3 Checks on inputs drawn from a distribution

These checks run a gate in the closed loop of section 9.5, with the network run on the first frame,
as section 9.4 recommends, and on every frame for which it is requested, and count the inferences
per second. A requested duplicate of a frame on which the network ran is composited with that
frame's mask and is not counted. Each input is drawn from a stated distribution, so that a check
shows how a departure behaves on the kind of input the domain produces, not on one chosen frame.

The inputs have $K = 8$ blocks of $|B| = 8 \times 8 = 64$ pixels, $F = 30$, $W = 2$ s and $T = 4$,
and last 20 s. The luma of a pixel is 100 plus independent normal noise of spread $\sigma$, rounded
to an integer and limited to 0 to 255. They are:

- **Noise of several levels.** $\sigma$ of 0.5, 1 and 2 in every block.
- **Noise that differs between the blocks.** $\sigma$ of 0.5, 0.5, 1, 1, 2, 2, 4 and 4.
- **A clipped block.** $\sigma = 1$, with one block at 255.
- **Repeated frames during motion.** $\sigma = 1$; the camera delivers every other frame, which the
  pipeline repeats (D5), and from 5 s to 15 s the luma of the pixels of block 1 changes by
  $30 \sin(1.4 \pi\, t / F + x / 8)$, where $x$ is the column of the pixel in its block.

The rule and the recommended mutations of section 16.1 give about these rates, in inferences per
second; 0.05 is the inference on the first frame alone:

| Input                                 | Rule | $\ge$ | Smallest floor |
| ------------------------------------- | ---- | ----- | -------------- |
| Noise, $\sigma = 0.5$                 | 0.05 | 0.1   | 0.05           |
| Noise, $\sigma = 1$                   | 0.05 | 0.1   | 0.05           |
| Noise, $\sigma = 2$                   | 0.05 | 0.1   | 0.05           |
| Noise that differs between the blocks | 0.05 | 0.1   | 30             |
| A clipped block                       | 0.05 | 30    | 30             |
| Repeated frames during motion         | 3.7  | 3.8   | 7.0            |

A gate that follows this spec gives rates close to those of the rule on every input. Each
recommended mutation raises the rate at least twofold on some input, to an inference on nearly every
frame. The exact values depend on the draw of the noise.

The input "Repeated frames during motion" also makes two required mutations of section 16.1
systematic: block differences rounded to integers, and a duplicate on which the network ran not
made the mask source. On that input, in the closed loop driven by the mutation, each keeps the mask
on some frame for which the rule requests the network.
