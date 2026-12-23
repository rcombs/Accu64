# How much of a VI horizontal window reaches the screen?

On one original NTSC N64, a 400-dot window at one source pixel per dot
showed **393 dots, from source X = 3 through 395**. Programming the same
window with half the X increment showed **386 dots**. The right edge
stayed in the same place. The left edge moved seven dots to the right.

Use zero-based coordinates and the half-open interval `[S, E)` from
`VI_H_VIDEO` (also called `VI_H_START`). One dot is one horizontal
output position. A source pixel can supply more than one dot.
The [Gray-code chart](#reading-the-gray-code-chart) lets us read the
source X at a given capture column directly from the picture.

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
| Left fine steps | `00000615`…`00000617` | S = 107, 106, 105 with E = 600 |
| Right aperture | `00000620`…`00000638` | E = 670, 700, 720, 732, then 740 through 820 by 4 |
| Right fine steps | `00000639`…`0000063b` | E = 757, 758, 759 with S = 200 |
| Both edges | `0000020b`, `0000020c`, `0000020d` | [108,748), [105,759), [104,760) |

Repeat the first setting after the increment and each offset sweep to
check for drift. The narrow pulse selectors are [below](#reproduce-the-pulses).
Parameters are hexadecimal, register values in the table are decimal.

For the [720×240 input](#where-the-capture-clips), install NumPy and Pillow, then run
`python3 tools/measure_vi_window.py raw.bin still.png`. Inspect `lock`
and the decoded tag before comparing `L`, `R`, `width`, `xFirst` and
`xLast` with the table. A clipped edge has no crossing. A partial tag
provides weaker identification. Other capture chains need their own
pitch, origin, vertical alignment and pulse calibration.

To regenerate both plots from the [measurements](screenshots/vi/window-full.csv),
install NumPy, pandas and Matplotlib and run
`python3 tools/plot_vi_window.py figures`. Each row identifies the run,
USB generation, hexadecimal parameter and still. Check `lock` before
using a measurement. The data include weak signals, tag mismatches
and narrow pulses that require separate identification.

## Reading the Gray-code chart

A bright rectangle tells us how wide the picture is. If seven dots
are missing, how many came off each end? The striped part of the
chart labels every source column with its X coordinate. Read **down**
one column of the capture to find which source pixel reached it.
The separate strip at the top identifies the test setting.

![Native 400-dot window with ID, luma references, markers, complementary Gray-code bands, steps and fine stripes](screenshots/vi/window-400.png)

Use `RUN 2707 00000200` for this image. The [chart generator](../src/vi/vi_output_window.inc)
encodes each X as a ten-bit Gray code, `G = X XOR (X >> 1)`.
**Adjacent X values differ in just one Gray bit.** For example,
going from 7 to 8 in ordinary binary changes all four low bits,
`0111 → 1000`. If analog blur puts a sample between those columns,
the four bands might change at slightly different positions and give
a spurious X far from either one. In Gray code the same step is
`0100 → 1100`. If only those two columns mix, just one bit is
ambiguous and either reading gives a neighboring X.

1. Start at source row 68 (row 69 in this PNG). Each bit occupies two
   seven-row bands, starting with bit 0. The second band in each pair
   is the inverse of the first.
2. At the chosen capture column, average the middle three rows of each
   band. A brighter upper band means 1, a brighter lower band means 0.
   Comparing the pair cancels a common brightness offset. A small
   difference means that bit is uncertain.
3. Write the ten bits with the most significant bit first. To convert
   Gray to binary, copy the first bit, then XOR each successive Gray
   bit with the **previous binary bit**. For example, the low four
   Gray bits `1100` at column 112 give `1`, then `1 XOR 1 = 0`, then
   two more zeros. That gives binary `1000`, or X = 8.

These are actual samples from the PNG above, counting columns from zero.

| Capture column | Gray bits 9…0 | Binary X | Source X |
|---:|---|---|---:|
| 107 | `0000000010` | `0000000011` | 3 |
| 108 | `0000000110` | `0000000100` | 4 |
| 111 | `0000000100` | `0000000111` | 7 |
| 112 | `0000001100` | `0000001000` | 8 |

The [measurement script](../tools/measure_vi_window.py) reads all ten
bits half a dot inside each measured edge. It finds X = 3 and 395,
so the missing pixels are **0…2 on the left and 396…399 on the right**.
This check needs no prediction of the first X. Even when the window
extends past the capture, we can still [read the border samples](#where-the-capture-clips).

## Moving one edge at a time

These charts use RGBA32 replicate, X increment 1024, zero initial X offset
and integral Y. Positions are mean 50% luma crossings, with column 0 at
the center of the first sample. Divide their separation by 1.10935
samples per dot to get the width.

| Parameter | S | E | Left column | Right column | Width in dots | First…last source X |
|---|---:|---:|---:|---:|---:|---:|
| `00000200` | 200 | 600 | 106.15 | 542.12 | 392.99 | 3…395 |
| `00000202` | 201 | 600 | 107.27 | 542.11 | 391.98 | 3…394 |
| `00000203` | 200 | 601 | 106.15 | 543.24 | 394.01 | 3…396 |
| `00000204` | 232 | 632 | 141.58 | 577.55 | 393.00 | 3…395 |
| `00000201` | 140 | 676 | 39.55 | 626.43 | 529.02 | 3…531 |

Compare `RUN 2707 00000200` with `RUN 2707 00000207` to
move just the visible left edge seven dots to the right at half scale.

Advancing S by one moved the left crossing about 1.12 samples and
removed the last source pixel. Advancing E instead moved the right
crossing about 1.13 samples and added one pixel. Moving both by 32
translated the picture without changing which source pixels survived.
At unit scale and zero offset the first X was 3 and the last was
W − 5 for all five windows. Visible edges alone cannot tell us whether
all the color or coverage data [arrived in time](vi-line-buffer.md).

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
E − 1 if W > D. On this capture path the unknown common horizontal delay
is included in the intercept.

```text
column(t) ≈ -123.50 + 1.10935 * t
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

The steps at 341/342, 511/512 and 1023/1024 distinguish the ceiling
from rounding to nearest. The 512/513 pair has the same loss despite
the change in [fetch eligibility](vi-line-buffer.md#horizontal-selection).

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

At dx = 512, increasing f from 511 to 512 reduced D from 14 to 13.
At 768, f = 256 already reduced D from 10 to 9. At unit scale D
stays at seven throughout the fractional range. The integer part
can still change the selected source pixels.

All 31 identified scale and offset stills in the
[measurements](screenshots/vi/window-full.csv) matched the predicted
first and last X. The largest absolute width error was under 0.080
dots. The right crossing stayed between columns 542.09 and 542.13.

These observations cover fully initialized, aligned rows with 736-pixel
pitch. There is no evidence here for extending the X rule to unaligned
origins, skipped or late reads, interlace, PAL, or arbitrary increments
outside the sweep.

![Width loss, motion of the two edges, fractional offset and narrow pulses](screenshots/vi/window-scale.png)

## How narrow can a pulse be?

The narrow experiment replaces the position codes with a bright flat
field. A short window hides the ID strip. Use identified wide controls
on both sides of each hold and match each USB marker.

The area measurement subtracts the local dark level and integrates a
32-sample strip around the expected pulse over 178 lines. One unit is
the area of a dot at the wide field's luma. Blur can hide a one-dot
pulse at a fixed threshold. Ringing and black clipping can also raise
its integrated area.

At S = 320 and unit scale, **the first clear signal was at W = 8**.
The black controls stayed within 0.0053 dot equivalents of zero.
The three width-7 samples were within 0.0037 of zero. The two width-8
samples gave 1.146 and 1.147. The three width-9 samples gave
2.046…2.048. The observed onset agrees with the seven-dot loss
measured on wide charts.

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

![One-dot pulse at S = 320 and W = 8. The gap near the top is the ID strip.](screenshots/vi/window-8.png)

The ROM cleared and verified both banks before each narrow scanout.
After each of the width-7, width-8 and width-9 holds, including the
dark case, the [diagnostic port](vi-replicate.md) showed all 32 bright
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
increment 512 were dark at 14 and bright at 15.

## Where the capture clips

We used the following capture chain with **line doubling disabled**
on the RetroTINK-2X.

**N64 S-Video output → analog D/A → RetroTINK-2X → Cam Link 4K**

We recorded the 720×240 progressive input with limited-range Rec. 601
decoding. Both edges of the usual **`[108,748)` window** fit inside it.

![Unscaled 720×240 chart showing both edges of the 108–748 window](screenshots/vi/window-108-748.png)

To reproduce this frame, choose **Window 108-748** on 2707 or send
`RUN 2707 0000020b` and [capture the physical output](#reproduce-the-window-experiments).
Use an unfiltered source, with no resize or deinterlacing. The image has
non-square pixels. Across six stills the bright band rose at column **4.09** and fell at
**706.31** on average. Dividing the difference by the measured pitch gives
633.00 dots, source X = 3…635.

For each [aperture sweep](#reproduce-the-window-experiments), start and
finish with `00000200`. Include black, flat and half-scale controls, plus
`00000202` and `00000203` for a one-dot move of S or E. Take three PNGs
inside each 300-field hold. Read `L` and `R` at half the measured
black-to-bright step. If the band remains bright at column 0 or 719,
the missing crossing gives only a bound. In this case `xLeftBorder` or
`xRightBorder` identifies the sample at the boundary. An unseen part
of the chart could continue beyond it.

The last measurable half-height crossings were **S = 105** on
the left and **E = 759** on the right. The table gives the mean column
from three stills per setting in the fine sweep. S decreases and E
increases toward the boundary. The other endpoint stays fixed.

| S (E = 600) | Left crossing | E (S = 200) | Right crossing |
|---:|---:|---:|---:|
| 108 | 4.10 | 756 | 715.19 |
| 107 | 2.93 | 757 | 716.29 |
| 106 | 1.78 | 758 | 717.38 |
| **105** | **0.69** | **759** | **718.46** |
| 104 | Before 0 | 760 | Beyond 719 |

With both edges set together, `RUN 2707 0000020c` (`[105,759)`)
showed X = 3…649. Extending the window by one dot at each end with
`RUN 2707 0000020d` (`[104,760)`) filled all 720 columns. Both
crossings disappeared, but **all 649 predicted source pixels from
X = 3 through 651 were present**. [Decoding the Gray code](#reading-the-gray-code-chart)
at each column gave 648 forward steps and 71 repeats, without a skip or
backward step, in each of three frames. Near a transition the weakest
bit can be almost zero, so individual repeated positions can vary.

![Full-width chart from 2707 parameter 0000020d, with both edges just outside the picture](screenshots/vi/window-104-760.png)

![Half-height crossings near each border and signal strength over both sweeps](screenshots/vi/window-margins.png)

With only one edge extended, the first sample at S = 104 decoded
to X = 3 and the last sample at E = 760 decoded to X = 555.
The opposite edge stayed near 542.13 on the left sweep through
S = 100 and near 106.15 on the right through E = 768.

More extreme settings disturbed the signal.
At S = 96 the bright band fell from about 161 to 147. At 92 it fell
to 113 and the opposite crossing moved by 7.3…9.7 samples across 12
lines. At E = 772 the left edge shifted to 104.67 despite a readable
tag. From 776 through 820 the chart was too weak to use. Neither
low contrast nor a shifted reference edge measures VI blanking.
Returning to `[200,600)` restored the geometry after each extreme.
These are observations at the end of the chain. We have no intermediate
signal that locates the remaining cutoff or distortion.

## Measurement details

The [output fixture](vi-output.md) ran on an NTSC console with Expansion
Pak and direct boot. A USB framebuffer export would bypass the effect,
so the host measured physical video output.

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
* Stills are ordered samples. The converter supplies no field numbers.
  The visible tag identifies a wide case within its USB group. See
  [the console record](qualification/vi-output.md#ntsc-horizontal-windows)
  for capture counts and exclusions.
* Compute luma as `0.299R + 0.587G + 0.114B`. The source has flat 200,
  black and 104 reference bands. Fit the two half-height crossings on
  the mean of 12 bright lines. Compare each crossing
  across those lines to detect distortion.
* The [Gray-code bands](#reading-the-gray-code-chart) also give the
  horizontal scale. Where the brightness difference in a pair changes
  sign, interpolate its zero crossing between capture samples. The bit
  that changed and the higher bits identify the source boundary.
  Fit capture column against source X using interior transitions of
  bits 2…9. The slope gives samples per source pixel. Across 87 stable
  unit-scale charts in the coarse sweep, the median pitch was 1.10935
  samples per dot. Fitting the visible crossings against S + 7 and E independently
  of the interior codes gave a slope of 1.10932 and intercept −123.48.
* The script also reports width losses at 25%, 50%
  and 75% of the reference step. The adjusted values subtract the
  corresponding rise and fall shifts measured inside the chart at X = 64
  and 128. These estimates depend on the analog path and sampling phase.
