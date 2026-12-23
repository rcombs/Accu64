# How much of a VI horizontal window reaches the screen?

On one original NTSC N64, a 400-dot window at one source pixel per dot
showed **393 dots, from source X = 3 through 395**. Programming the same
window with half the X increment showed **386 dots**. The right edge
stayed in the same place. The left edge moved seven dots to the right.

Use zero-based coordinates and the half-open interval `[S, E)` from
`VI_H_VIDEO` (also called `VI_H_START`). One dot is one horizontal
output position. A source pixel can supply more than one dot.

[GLideN64 issue 1981](https://github.com/gonetz/GLideN64/issues/1981)
quotes angrylion's earlier report of a minimum width of 16.
[paraLLEl-RDP](https://github.com/Themaister/parallel-rdp/blob/master/parallel-rdp/video_interface.cpp#L232-L255)
trims eight dots on the left and seven on the right for an unclipped
window. The measurements below rule out a constant 15-dot loss for this
console and setup. The scale and phase dependence explains how a loss of
15 can occur. The cited excerpt does not give the exact settings.

## Reproduce the window experiments

Use the ordinary NTSC Accu64 ROM. In the results list highlight **2707**,
press **C-up** for Options, choose **Window 200-600** and press **A**.
Equivalently, send `RUN 2707 00000200` over USB. The chart appears for
about five seconds. Capture the final video output without cropping or
resizing. The [capture instructions](vi-output.md#reproducing-the-visual-experiments)
explain READY, the 300-field hold and how to save the matching `RAW 2707`
packet. Use one run per setting. The long holds are opt-in.

The [chart generator](../src/vi/vi_output_window.inc) uses S = 200,
E = 600, dx = 1024 and offset zero unless overridden. To check the format and AA controls, change
the row to 2700…2707 and use the same parameters. Use the selected ID
for RAW as well.

| Experiment | Parameter on 2707 | Settings in order |
|---|---|---|
| Wide controls | `00000205`, `00000206` | Black, then flat with an ID strip |
| Scale and offset controls | `00000207`…`0000020a` | dx 512, dx 513, offset 2048, offset 512 |
| X increment | `00000400`…`00000420` | 1024, 256, 300, 320, 341, 342, 384, 400, 448, 480, 500, 511, 512, 513, 514, 520, 540, 576, 600, 640, 682, 683, 700, 716, 768, 796, 800, 852, 896, 920, 960, 1000, 1023 |
| Initial X offset | `00000430`…`0000043b`, `00000440`…`0000044b`, `00000450`…`0000045b` | At dx 1024, 512, 768 respectively, use offsets 0, 1, 256, 511, 512, 513, 768, 1023, 1024, 1536, 2048, 3072 |
| Move S or E alone | `00000500`…`00000520`, `00000540`…`00000560` | S = 184…216, then E = 584…616 |
| Translate | `00000580`…`000005c0` | S = 168…232, E = S + 400 |
| Left aperture | `00000600`…`00000614` | S = 160, 140, then 120 down to 48 by 4 |
| Right aperture | `00000620`…`00000638` | E = 670, 700, 720, 732, then 740 through 820 by 4 |

Repeat the first setting after the increment and each offset sweep to
check for drift. The narrow pulse selectors are [below](#reproduce-the-pulses).
Parameters are hexadecimal, register values in the table are decimal.

For the [documented 693×224 path](#where-the-capture-clips), install NumPy and Pillow, then run
`python3 tools/measure_vi_window.py raw.bin still.png`. Inspect `lock`
and the decoded tag before comparing `L`, `R`, `width`, `xFirst` and
`xLast` with the table. A clipped edge has no crossing. A partial tag
provides weaker identification. Other capture chains need their own
pitch, origin, vertical alignment and pulse calibration.

To regenerate all three plots from the [original observations](screenshots/vi/window-observations.csv),
install NumPy, pandas and Matplotlib and run
`python3 tools/plot_vi_window.py figures`. The CSV preserves one row per
plotted capture, including the original acquisition group, file and
generation. Tags identify images within a recording and can differ
between the original batched experiments and these individual holds.

## Moving one edge at a time

The pilot used RGBA32 replicate, X increment 1024, zero initial X offset
and integral Y. Positions are 50% luma crossings in the original capture,
with column 0 at the center of the first sample. Widths use the scale
measured from the chart. Each entry averages three stills for display.

| Parameter | S | E | Left column | Right column | Width in dots | First…last source X |
|---|---:|---:|---:|---:|---:|---:|
| `00000200` | 200 | 600 | 93.16 | 529.11 | 392.98 | 3…395 |
| `00000202` | 201 | 600 | 94.27 | 529.12 | 391.98 | 3…394 |
| `00000203` | 200 | 601 | 93.15 | 530.24 | 394.00 | 3…396 |
| `00000204` | 232 | 632 | 128.58 | 564.55 | 392.99 | 3…395 |
| `00000201` | 140 | 676 | 26.55 | 613.42 | 529.02 | 3…531 |

Use `RUN 2707 00000200` for this image or `RUN 2707 00000207` to
move just the visible left edge seven dots to the right at half scale.

![Native 400-dot window with ID, luma references, markers, complementary Gray-code bands, steps and fine stripes](screenshots/vi/window-400.png)

Moving S through 184…216 at fixed E gave a left-edge slope of 0.9995
dots per step. Moving E through 584…616 at fixed S gave a right-edge
slope of 0.9998. The opposite edge spanned less than 0.033 capture
samples in each sweep. Translating both endpoints through −32…+32
moved both edges and the interior markers together.

All 426 stills from these three sweeps, including repeats and wide
controls, decoded X = 3 and X = W − 5 at the two ends, where W = E − S.
The width loss ranged from 6.914 to 7.103 dots. The same seven-dot loss
appeared in the unit-scale controls for all four AA modes in both
RGBA16 and RGBA32. Some of those settings exceed the [fetch model's
tested range](vi-line-buffer.md). A correct edge does not guarantee
that all color or coverage data arrived in time.

![Native edge positions, translation error and threshold sensitivity by parity](screenshots/vi/window-motion.png)

## A model for the visible interval

The observed widths fit a delay equal to the time for the X accumulator
to cross seven source-pixel boundaries. Let `dx` be the X increment in
1024ths and `f` the fractional part of the initial X offset, also in
1024ths. For a non-inverted window, before any fixed capture clipping,

```text
W = E - S
D = ceil((7 * 1024 - f) / dx)
visible_width = max(0, W - D)
```

A convenient coordinate system anchors the right boundary to E.
In that system the first visible dot is at S + D, and the last is at
E − 1 if W > D. The pilot gave the following conversion to native
columns on this path, including the unknown common horizontal delay.

```text
column(t) ≈ -136.50 + 1.10935 * t
left  ≈ column(S + D)
right ≈ column(E)
```

The right boundary stayed fixed as the increment changed. This is
measurably different from distributing the extra loss equally between
the two ends. There is no independent horizontal sync reference in a
source screenshot. **Three left and four right are source pixels
omitted at unit scale and zero offset.** Assigning those offsets to absolute beam
positions requires another timing reference.

| X increment | Initial fraction | D | Width for W = 400 | First nonempty W predicted |
|---:|---:|---:|---:|---:|
| 256 | 0 | 28 | 372 | 29 |
| 341 | 0 | 22 | 378 | 23 |
| 342 | 0 | 21 | 379 | 22 |
| 511 | 0 | 15 | 385 | 16 |
| 512 | 0 | 14 | 386 | 15 |
| 513 | 0 | 14 | 386 | 15 |
| 768 | 0 | 10 | 390 | 11 |
| 768 | 256 | 9 | 391 | 10 |
| 1023 | 0 | 8 | 392 | 9 |
| 1024 | 0 | 7 | 393 | 8 |

The zero-offset repeat used 33 distinct increments from 256 to 1024,
with 1024 repeated at the end. The worst width residual across 102 stills
was 0.080 dots. The steps at 341/342, 511/512 and 1023/1024 distinguish
the ceiling from rounding to nearest. The 512/513 pair has the same loss
despite the change in [fetch eligibility](vi-line-buffer.md#horizontal-selection).

### Which source pixels survive?

For aligned RGBA32 replicate, let `u` be the 12-bit X offset,
`n = u >> 10` and `f = u & 1023`. Number dots by `j` from the
programmed start in the right-anchored coordinates above. The following
empirical rule predicts the chart X for visible dots.

```text
D <= j < W
X(j) = n + 2 * floor(n / 2) + floor((f + j * dx) / 1024) - 4
```

At zero offset and unit scale, j = 7 selects X = 3. At half scale,
j = 14 also selects X = 3. For the integer offsets 0, 1, 2 and 3
the observed first X was 3, 4, 7 and 8 at unit scale. The extra two
pixels at offset 2 coincide with moving the first aligned eight-byte
fetch by one group. This fit describes the effect without establishing
how the hardware implements it.

The offset sweep tested 13 settings including a repeated zero at each
of increments 512, 768 and 1024. At 512, increasing f from 511 to 512
reduced D from 14 to 13. At 768, f = 256 already reduced D from 10 to 9.
At 1024 the entire fractional range tested gave D = 7.

During the phase sweep some requests returned a later image under host load. Each offset group
had 39 unique tags. Reading three positions per bit, requiring agreement
and matching tags in order within each USB generation identified 347 of
351 stills across three passes. Of these, 211 showed a different setting
than the request time suggested. Four unidentifiable frames were excluded.
Each setting had at least four identified stills. Together with the
102 increment-sweep stills, both end codes matched in all 449 images,
and all 30,696 measured interior transitions were within 0.17 dots
of the predicted positions.

These observations cover fully initialized, aligned rows with 736-pixel
pitch. There is no evidence here for extending the X rule to unaligned
origins, skipped or late reads, interlace, PAL, or arbitrary increments
outside the sweep.

![Scale and phase dependence, AA controls and narrow pulses](screenshots/vi/window-scale.png)

## How narrow can a pulse be?

The narrow experiment replaces the position codes with a bright flat
field. The ID strip disappears in a short window. Each case sits between
identified wide controls and has its own USB marker. Starts 320 and 448
use ascending widths 3…24, and 321 and 449 use descending widths. This
tests both parities. All-black controls establish the noise floor.

The area measurement subtracts the local dark level and integrates a
32-sample strip around the expected pulse over 178 lines. One unit is
the area of a dot at the wide field's luma. Blur can hide a one-dot
pulse at a fixed threshold. Ringing and black clipping can also raise
its integrated area.

At unit scale **the first clear signal was at W = 8 at all four
positions**. The absolute area in black controls stayed below 0.0063
dot equivalents. All 60 observations at widths 3…7 were within 0.0055
of zero. The 12 observations at width 8 gave 1.069…1.146, and those
at width 9 gave 2.042…2.050. No light above that noise floor was
detected below 8. One wide control lost its first still. Its two
remaining stills both had the correct ID.

### Reproduce the pulses

Use `RUN 2707 00000308` for the one-dot image below. Compare with
`RUN 2707 00000307` for a dark picture with the same initial fetch.
Bracket each narrow hold with `RUN 2707 00000206` and confirm the flat
chart and tag on both sides. Use `RUN 2707 00000205` to measure the
black level. The narrow image cannot display its own ID. The measurement
script reports `needs bracket` and the integrated `pulse` value.

For widths 3…24, add the width to hexadecimal base `300`, `320`,
`340` or `360` for S = 320, 321, 448 or 449 respectively. For widths
13…17, use bases `700`, `720` or `740` for dx = 511, 512 or 513
respectively. S is 321 at dx = 512 and 320 otherwise. The middle
range `0000072d`…`00000731` is also available on 2701 (S = 320)
and 2702 (S = 321) for the RGBA16 controls. For example, compare
`RUN 2707 0000072e` with `RUN 2707 0000072f` at dx = 512.

![One-dot pulse in the native capture at S = 320 and W = 8. The gap near the top is the ID strip.](screenshots/vi/window-8.png)

The ROM cleared and verified both banks before each narrow scanout.
After **every one of the 88 unit-scale narrow holds**, including the
dark ones, the [diagnostic port](vi-replicate.md) showed all 32 bright
`0xc8c8c8ff` words in the upper bank. The lower bank still held zeros.
A missing initial block in the stopped image cannot explain the dark
cases. This check observes the last field only. It cannot establish
which word was available on each dot of an earlier field. The
[fetch model's](vi-line-buffer.md#horizontal-selection) `W + 2` term
answers a different question about eligibility of additional reads.

At S = 320 or 321, widths 13…17 gave an independent test of the
predicted step in RGBA32 replicate. Increment 511 first produced light
at 16. Both 512 and 513 first produced light at 15. All three cases
again had the initial block in the upper bank, including the dark
settings. Additional RGBA16 controls with AA modes 1 and 2 and
increment 512 were dark at 14 and bright at 15. Later RGBA16 requests
crossed holds, so the pulse plot uses only the RGBA32 series.

## Where the capture clips

We used the following capture chain with **line doubling disabled**
on the RetroTINK-2X.

**N64 S-Video output → analog D/A → RetroTINK-2X → Cam Link 4K**

We measured only the final picture. No intermediate signal was captured.
The columns below refer to the native 693×224 stills on this path.

With E fixed at 600, S = 120 put the rising edge at column 4.41.
At S = 116 it had left the frame. The chart kept moving by about 4.44
samples per four-dot step down to S = 100. The falling edge remained
near 529. At S = 96 the flat band dimmed. At S = 92 the opposite edge
varied by 9–10 samples across 12 lines.

With S fixed at 200, the falling edge reached column 688.76 at E = 744
and left the picture at E = 748. The rising edge stayed near 93.15
through E = 768, then shifted to 91.67 at 772. At E = 776…820 the
chart was too distorted for a reliable fit. Returning to `[200, 600)`
restored the chart after both sweeps.

![Edge positions, clipped boundaries and regions with unreliable captures](screenshots/vi/window-aperture.png)

The moving chart distinguishes window motion from a fixed horizontal
cutoff in the captured picture. We cannot assign any part of that cutoff
to a particular stage of the chain. A clipped crossing gives only a bound.
The more extreme cases with lost contrast or unstable geometry give no
reliable width. Use an interior window such as `RUN 2707 00000200` to
compare VI behavior across setups before exploring their outer limits.

## Measurement details

The original measurements used an experimental version of the
[output fixture](vi-output.md) on an NTSC console with Expansion Pak and
direct boot. The same charts now run as options of 2700–2707. A USB
screenshot of the framebuffer would bypass the effect, so the host
measured physical video output.

* Fixed VI settings were H_SYNC 3093, LEAP `0x0c150c15`, V_SYNC 525,
  BURST `0x03e52239`, V_BURST `0x000e0204`, V_VIDEO `0x002501ff` and
  Y_SCALE 1024. CTRL was `0x3303` for the main sweep. Gamma, gamma
  dither, divot and the dedither filter were off.
* The chart used pitch 736, an eight-byte-aligned origin and four guard
  rows above and below. The source stayed fixed apart from a separate ID
  strip. The ROM checked source words, VI programming, field progression
  and restoration. Scanout started with empty windows. Changes took
  place with VI stopped or the vertical window empty between visible
  fields. The ROM sent a USB marker after two fields per setting.
* The input reported 720×240. Native source stills were 693×224 with no
  host resize. The signal was progressive. The three requests per hold
  are ordered samples, with no field numbers from the converter. The
  visible tag identifies each wide case within its USB group. The
  archive separates incomplete
  reports, transitions during lock acquisition and late screenshots from
  the identified measurements.
* Compute luma as `0.299R + 0.587G + 0.114B`. The source has flat 200,
  black and 104 reference bands. Fit the two half-height crossings on
  the mean of 12 bright lines. Within one still the crossings on those
  lines spanned at most 0.101 samples. Across three stills at one
  setting the width loss varied by at most 0.015 dots in the interior
  sweep.
* Encode `X XOR (X >> 1)` from low to high bit, seven rows per bit and
  seven for its inverse, starting at source row 68. Average the middle
  three rows of each and subtract the inverse. Fit interior zero
  crossings of bits 2…9 using the higher bits to identify each boundary.
  The pilot gave 1.10935 capture samples per dot. The interior sweep
  gave 1.10933…1.10938. Broad markers independently placed the source
  origin within 0.033 capture samples of the Gray-code fit. Decode
  all ten signs half a dot inside each measured edge independently of
  the predicted X. Even the weakest
  end bit in that sweep retained over 31% of the reference contrast.
* Compare rising and falling steps at X = 64 and 128 in both polarities.
  Using 25% and 75% crossings directly gave losses from 6.10 to 7.85
  dots. Subtracting the corresponding interior step shifts for each
  polarity reduced the combined range across 25%, 50% and 75% to
  6.68…7.33. These observed spreads on one path cannot set tolerances
  for a ROM test.
