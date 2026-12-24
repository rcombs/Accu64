# What reaches the screen from the VI line buffer?

On this NTSC N64, **the CPU can draw a moving bar through the VI
diagnostic port while scanout runs**. With TEST_MODE set, even changing
the selected address can switch the visible colors. Repeated reads of
the address and data registers had no visible effect in matched runs.
With TEST_MODE clear, [inhibiting writes](#reading-frozen-banks) makes
both banks repeat. [Memory pressure](#a-shift-partway-through-a-line)
produces a different effect, a shift that begins partway through a line.
[Pixel type 1](#what-does-pixel-type-1-do) blanks the picture while
the line interrupt continues to work.

## Try the moving bar

Use the standard Accu64 ROM on NTSC. Highlight **2703** in the results
list, press **C-up** for Options, choose **CPU moving bar** and press **A**.
Over USB send `RUN 2703 00000b40`. The picture runs for about five seconds.
The still shows one position of the bar.

![CPU drawing an inverted bar in both banks](screenshots/vi/port-moving.png)

For all examples below, choose the specified row and parameter the same
way. USB takes the row ID in decimal and eight hexadecimal digits.
Wait for the matching `ACCU64/1 VOSREADY`, record the display during the
300-field hold, then wait for the result and `END`. Save `RAW 2703`
(substitute the row ID) before the next run. A USB framebuffer export
cannot show this effect. See [capture instructions](vi-output.md#reproducing-the-visual-experiments)
and the [console record](qualification/vi-output.md#bank-and-timing-captures).

All coordinates below are zero based. These are [native 720×240
stills](vi-output-blanking.md#where-the-capture-clips) with non-square
pixels. The aperture includes the whole capture chain. Use
`RUN 2707 00000200` to check framing and `RUN 2703 00000113` to check
directly painted bars before a batch, and repeat the framing control
afterward. Keep the order and USB markers because some probes take
over the entire visible picture.

## Leaving the diagnostic port alone

The [uninterrupted experiment](../src/vi/vi_output_raster.inc) seeds the
banks once with the VI stopped, selects address 24, then runs continuously
at `VI_CTRL = 0x3382` (RGBA16 replicate, TEST_MODE alone). H is [127,735),
V is [37,163), pitch 160, X increment 256, Y increment and both offsets
zero. Gamma, gamma dither and divot are off. RDRAM holds a different
pattern throughout. No CTRL writes, diagnostic mode transitions, bank
dumps or reseeding occur between fields. The ROM records the entire
map only after stopping. All arms still poll CURRENT and read CTRL
to fence the action.

| No port access during display | Read both registers on each line of the probe |
|---|---|
| `RUN 2703 00000b20` | `RUN 2703 00000b23` |
| ![No live access](screenshots/vi/port-idle.png) | ![Live address and data reads](screenshots/vi/port-reads.png) |

Each arm visits CURRENT 60, 62, …, 138 in every field. At each of
12,000 opportunities, `b21` reads only VI_TEST_ADDR, `b22` only
VI_STAGED_DATA and `b23` both, address first. Every requested address
read returned 24 and every requested data read returned `08430843`.
All four final maps were identical. We compared each read
arm with the untouched control on the same boot, pairing all in-hold
stills. Over rows 1…63, mean absolute luma differences ranged from
0.55 to 0.69 on a 0–255 scale. No band
changed polarity. This comparison bounds large repeatable changes at
these times. It cannot rule out a short disturbance between samples.

**Writing the address has a visible effect.** In the left image below
the CPU only selects address 24 or 8. On the right it writes two
complete groups with opposite colors. Both produce bright center bands
at native rows 20…27 and 36…43. The outer regions change in the opposite
direction.

| Change the address only | Write both groups |
|---|---|
| `RUN 2703 00000b24` | `RUN 2703 00000b2c` |
| ![Address selection](screenshots/vi/port-select.png) | ![Two live commits per line](screenshots/vi/port-write.png) |

A model consistent with these captures is that TEST_MODE selects the
group within **each** bank using the diagnostic address. The normal
scan still switches banks. At address 24 the upper group at 88 is bright,
the lower group at 24 dark. Address 8 selects the opposite pair.
The center spans roughly columns 319…603, matching 64 RGBA16 pixels
at four dots per pixel. Changing only the lower group brightens the
center while the outer regions stay bright. This does not determine
every address bit or how four different pixels within a group would
be serialized.

To reproduce the [action matrix](../src/vi/vi_output_raster.S), start
at `b00`, `b10`, `b20` or `b30` for CTRL `3302`, `3b02`, `3382` or
`3b82` respectively. Add the following hex offsets.

| Action | No reads | Read address | Read data | Read both |
|---|---|---|---|---|
| Leave port writes idle | 0 | 1 | 2 | 3 |
| Select 24 or 8 | 4 | 5 | 6 | 7 |
| Commit at 24 | 8 | 9 | a | b |
| Commit at 88 then 24 | c | d | e | f |

Reads follow the selected action. Lanes 0…3 are written in order, so
after a full write the address reads as 27 and data as zero. The
two-group action ended within 101 Count ticks without reads and 125
with both reads in the measured fixed-band runs. The samples include
the CTRL fence. A line takes about 2,979 Count ticks. This establishes
room for the two updates tested here. It gives no maximum write rate.

The moving version (`b40`, or `b41` with both reads) uses the same pair
of commits at CURRENT 60, 70, …, 450 and V [37,511). Four adjacent
steps invert for 20 lines. The bar advances five lines every four fields.
The three b40 stills showed the 20-line bar starting at rows 147, 12 and 127. The visible
pattern comes from CPU writes with no corresponding framebuffer redraw.
The fixture keeps a valid padded source in RAM. Neither this demonstration
nor the stored data establishes that VI memory traffic stopped.

## Changing the last active line

[2720](vi-replicate.md#staged-writes-with-vi-stopped-and-running) checks
staging and records storage. To see when the new value reaches the
display, use **2703** with the following parameters. These use the
same short window as the fixed bands. The first pair in each row
leaves the diagnostic address at its incoming value (zero here).
The other arms explicitly select 24 before display.

| CTRL | Prepaint dark / light | Dark sham | Address only | Lanes 0…2 | Full | Light sham |
|---|---|---|---|---|---|---|
| 3302 | 820 / 824 | a00 | a01 | a02 | a03 | a10 |
| 3b02 | 821 / 825 | a04 | a05 | a06 | a07 | a11 |
| 3382 | 822 / 826 | a08 | a09 | a0a | a0b | a12 |
| 3b82 | 823 / 827 | a0c | a0d | a0e | a0f | a13 |

With TEST_MODE clear, prepainting group 24 changes a narrow stripe at
columns 426…443. With TEST_MODE set and address zero, the target
disappears into a flat dark picture. Selecting 24 reveals the broad
center region. This is why a test that writes VI_TEST_ADDR to inspect
storage can change the very output under study.

`RUN 2703 00000a0b` lights the center **only on the last active line**
(native row 63). Open the native still to see the one-line bridge.

![One live CPU commit joining the two bright areas](screenshots/vi/port-commit.png)

The [worker](../src/vi/vi_output_write.S) waits 320 Count ticks after
observing CURRENT 162. The full sequence writes `f7bdf7bd` twice,
`000000ff` and zero in place of two `08430843` words with the same
auxiliary lanes. Only the full transaction with TEST_MODE set produced
the bridge and retained the new words. KILL_WE was unnecessary.
Address-only stays within group 6. It never selects the contrasting
group used in `b24`.

The [timing probe](../src/vi/vi_output_commit.inc) records Count before
the first store and lane 3 and after the ordered CTRL read. It waits
until CURRENT 184 before inspecting and reseeding in vertical blank.
Thus it shows the effect on the current line without assuming persistence
into the next field. For a delay sweep use `a20…a2f` (3382), `a30…a3f`
(3302) or `a40…a4f` (3b82). The low digit indexes 320, 768, 1152, 1408,
1536, 1600, 1664, 1728, 1792, 1856, 1920, 1984, 2048, 2176, 2304, 2560.
These pictures lack a field number. Compare each with the timing range
of the hold.

### Where the live commit takes effect

The **same held word can produce a full, partial or absent bright
stripe on the current line**. Open the native pictures and compare
the bottom row of the short window (row 63). The start of the white
line moves right as the CPU waits longer. The center of the last
picture is still dark even though the buffer already contains the
new words when inspected in blank.

| 1,536 Count | 1,984 Count | 2,560 Count |
|---|---|---|
| `RUN 2703 00000a24` | `RUN 2703 00000a2b` | `RUN 2703 00000a2f` |
| ![Starts at native column 355](screenshots/vi/port-split-1536.png) | ![Starts at native column 488](screenshots/vi/port-split-1984.png) | ![No visible change to center](screenshots/vi/port-split-2560.png) |

For each 3382 hold we measured the last still completed inside the
hold. Early requests sometimes returned the preceding picture. The
table gives the first column above 100 luma within [323,601), inside
the center band. “Full” means the two bright portions joined. Two
holds at 1536 gave different starts.

| Delay | First bright | Delay | First bright |
|---:|---|---:|---|
| 320 | Full | 1792 | 435 |
| 768 | Full | 1856 | 448 |
| 1152 | Full | 1920 | 470 |
| 1408 | 324 | 1984 | 488 |
| 1536 | 355, 359 | 2048 | 510 |
| 1600 | 377 | 2176 | 546 |
| 1664 | 395 | 2304 | 581 |
| 1728 | 417 | 2560 | None |

For this worker and aperture, estimate the column as
`0.288 × requested Count − 84`, clipped to the center. The slope
comes from 1.10935 samples per dot, four VI clocks per dot and the
nominal VI/Count ratio. The intercept is fitted. It includes the CPU
sequence before lane 3 and any delay to the sampled output. Each
interior transition from a24 through a2e was within five native
samples of this estimate. The four-sample spacing at 1536 is close
to one source pixel at dx 256. It does not identify the phase of an individual field.

In the stopped maps, three ordinary controls (a34, a38, a3b) kept
the dark seed. TEST_MODE with KILL_WE (a48, a4d) retained the new
words, just as TEST_MODE alone did.

### Comparing the two pixel formats

**The live change tracks source pixels across formats.** At 1,984
Count ticks the first new bright sample was column 488 in both
pictures. Open them at native size and compare rows 62 and 63. The
new portion on row 63 runs from 488 through 603. In RGBA32 it is pink
because the same store now supplies two `f7bdf7bd` pixels.

| RGBA16, four pixels per group | RGBA32, two pixels per group |
|---|---|
| `RUN 2703 00000a2b` | `RUN 2707 00000a2b` |
| ![White suffix from column 488](screenshots/vi/commit-16-dx256.png) | ![Pink suffix from column 488](screenshots/vi/commit-32-dx256.png) |

Select **2703** or **2707** and a parameter below. All eight sweeps
use TEST_MODE alone (`3382` or `3383`), the same [16 delays](#changing-the-last-active-line)
and the same stores. For example the low digit `b` selects 1,984.
Each window spans 608 dots, V is [37,163), dy and offsets are zero.
Pitch is 160 at dx ≤ 256, 320 at dx 512 and 640 at dx 1024.

| Parameter | H start | dx | Dots per source pixel | Test address |
|---|---:|---:|---:|---|
| `a20…a2f` | 127 | 256 | 4 | 24, lower |
| `a50…a5f` | 140 | 256 | 4 | 24, lower |
| `a60…a6f` | 140 | 512 | 2 | 24, lower |
| `a70…a7f` | 140 | 64 | 16 | 88, upper |
| `a80…a8f` | 140 | 32 | 32 | 88, upper |
| `a90…a9f` | 140 | 256 | 4 | 88, upper |
| `aa0…aaf` | 140 | 1024 | 1 | 88, upper |
| `ab0…abf` | 140 | 1024 | 1 | 24, lower |

**Compare where both formats show the target.** The lower bank
covers X = 64…127 in RGBA16 and X = 32…63 and 96…127 in RGBA32
at dx 256. If a write lands during the gap between the two RGBA32
runs, the next run lights from the start. Its left edge then tells
us only that the write was early enough. Likewise, a late write can
leave the whole line unchanged. The ROM checks the committed group
in all 300 per-field maps even when the screen shows no change.

| Requested Count | First column, 16 / 32 | Estimated X, 16 / 32 |
|---:|---:|---:|
| 1920 | 466 / 470 | 97 / 98 |
| 1984 | 488 / 488 | 102 / 102 |
| 2048 | 506 / 506 | 106 / 106 |
| 2176 | 546 / 546 | 115 / 115 |
| 2304 | 581 / 581 | 123 / 123 |

These are the interior pairs from the first `a20…a2f` pass. Repeating
`a2d` gave 546 / 541. A single column is not a fixed deadline.
At X = 115 the change falls **inside an eight-byte group in both
formats**. A model that takes one immutable snapshot of the entire
aligned group for display cannot explain that split.

#### Where the delay occurs

Widening the pixels magnifies any difference. At dx 64 a two-pixel
difference would span 32 dots, about 35.5 native samples or 123 Count
ticks. Changing to the upper group keeps both formats on the same
bank for X = 3…31. With a delay of 1,984 the split moves to column
529 (X = 24) in both pictures.

| `RUN 2703 00000a7b` | `RUN 2707 00000a7b` |
|---|---|
| ![Upper bank changes at 529 in RGBA16](screenshots/vi/commit-16-dx64.png) | ![Upper bank changes at 529 in RGBA32](screenshots/vi/commit-32-dx64.png) |

Now leave the bank, window and delay alone and double the pixel
width again. Both transitions move 71 samples to the right, to column
600 (X = 12). That is 64 dots of additional delay. The timestamp
brackets before lane 3 overlap in all four holds (2,019…2,049 or
2,019…2,051 Count after the line edge).

| `RUN 2703 00000a8b` | `RUN 2707 00000a8b` |
|---|---|
| ![White suffix at 600](screenshots/vi/commit-16-dx32.png) | ![Pink suffix at 600](screenshots/vi/commit-32-dx32.png) |

At **one dot per pixel** (`dx = 0x400`) the same delay gave
column 477 in both formats. That corresponds to X ≈ 397, inside
an eight-byte group in either format. The upper and lower settings
let us follow the split as it crosses the alternating banks.

| `RUN 2703 00000aab` | `RUN 2707 00000aab` |
|---|---|
| ![Unit scale, white from column 477](screenshots/vi/commit-16-dx1024.png) | ![Unit scale, pink from column 477](screenshots/vi/commit-32-dx1024.png) |

Use `python3 tools/measure_vi_scanout.py raw.bin still.png` after
each hold. `newly_bright` gives half-open intervals that crossed
luma 100 from row 62 to 63. `interior_splits` requires three newly
bright samples and three preceding dark samples on both rows, away
from the window opening. Check the bank pattern and the color before
pairing frames. There is no per-field optical timestamp.

For a first bright column `c`, convert the midpoint between samples to
the [right-anchored dot coordinates](vi-output-blanking.md#a-model-for-the-visible-interval).
The X estimate uses the four-pixel offset. The timing comparison
below uses the column directly, so it is independent of that offset.

```text
s = 1024 / dx
t = (c - 0.5 + 123.50) / 1.10935
X ≈ round((t - H_start) / s - 4)
B = t - requested_Count * 48681818 / (4 * 46875000)
```

The [paired sweep](screenshots/vi/commit-splits.csv) and
[unit-scale follow-up](screenshots/vi/commit-unit.csv) give the following
range of `B` in dots over the usable interior transitions. A pair counts
only when both formats have an interior split in the same run at the
same setting.

| Dots per pixel | B (dots) | Splits | Pairs | Largest difference in X |
|---:|---:|---:|---:|---:|
| 1 | 23.07…28.53 | 26 | 5 | 3 |
| 2 | 27.39…30.09 | 5 | 1 | 1 |
| 4 | 32.27…38.99 | 47 | 18 | 1 |
| 16 | 68.32…80.40 | 27 | 12 | 0 |
| 32 | 117.53…140.76 | 20 | 9 | 0 |

In the original three runs all 21 comparable pairs at the two wider scales
agreed to the native sample. The [capture record](qualification/vi-output.md#live-write-deadlines-and-retained-bands)
describes the exclusions and the independent replay.

A compact fit is a fixed term of about 22 dots, then **three source
pixel times plus up to one pixel of rounding**. Equivalently, advance
the estimated write time (requested delay in dots plus 22) to the
next source-pixel boundary on the grid starting at H,
then add three pixel periods. Allow a few dots of uncertainty in the
fixed term. It includes the worker, the CURRENT reference and the
choice of horizontal origin. Even a 500 ppm clock error over 2,560
Count changes the conversion by only 0.34 dot. The 32 Count spread
of the store brackets alone spans about 8.3 dots.

This puts the **last opportunity to change a pixel before most of
the observed delay**. A decision at the very end of the four-pixel
delay would leave only pixel rounding as scale changed. It cannot
explain the 64-dot movement above. The two formats agree because the
decision appears to happen per pixel. That agreement alone would
not tell us which side of the read the delay is on. TEST_MODE could
also forward a new write to a previously read group. These captures
cannot distinguish that path from reading the selected group again,
or establish ordinary framebuffer fetch timing.

### Measuring the fixed delay

At one dot per pixel the proposed **2.8 pixels plus 2.8 dots**
predicts a lead of at least **5.6 dots** if we round up to the next
pixel. We see a gap closer to **three or four dots** when we use a
live change to the window as the reference. Where we start the clock
matters here. The CPU timestamp leaves room for the extra delay.

The 22-dot term above starts at a software delay request. To remove
the common overhead we used **two different writes at the same line
phase**. A write to VI_H_VIDEO can extend the current line before
the old end. Once the window closed we never saw it reopen on that
line. A write to lane 3 of VI_STAGED_DATA commits two packed words.
How far past the last end that missed extension do we see the new
pixel?

Select **End race up** or **End race down** on 2703 or 2707. Each
setting runs 300 fields. The low two bits select the delay to the
first gate, 2390, 2398, 2406 or 2414 Count ticks from the upper
stamp of the CURRENT 42 bracket. The last line uses the same pixel
words and control flags as the single-write sweep.

| X scale | Dots/pixel | Increasing ends | Decreasing ends | H start | Address |
|---|---:|---|---|---:|---:|
| `0x400` | 1 | `ae0…ae3` | `af0…af3` | 140 | 24 |
| `0x200` | 2 | `ae4…ae7` | `af4…af7` | 140 | 24 |
| `0x100` | 4 | `ae8…aeb` | `af8…afb` | 140 | 24 |
| `0x040` | 16 | `aec…aef` | `afc…aff` | 172 | 88 |

V is [37,235). On native rows 3, 9, …, 93 the CPU attempts to
extend the right edge to 748. Successive original ends differ by one dot.
The smallest is `floor(gate × 4641 / 17875) + 4`. The wider lines
show which attempts succeeded. Rows 94…97 encode the field identity
in their right edges. Row 98 shows the unmodified bank pattern and
**row 99 shows the commit**. For example, capture the native 720×240
image during `RUN 2703 00000ae1`, save `RAW 2703` after END and run
`python3 tools/measure_vi_scanout.py raw.bin still*.png`. Supply only
images taken during that hold. Use `RAW 2707` for the 32-bit version.

| `RUN 2703 00000ae1` · field 190 | `RUN 2707 00000ae1` · field 213 |
|---|---|
| ![RGBA16 with white suffix at 578](screenshots/vi/deadline-16.png) | ![RGBA32 with pink suffix at 578](screenshots/vi/deadline-32.png) |

Zoom in on the right edge. In both fields the attempts at 626,
627 and 628 missed. The first long line corresponds to 629.
Column 578 on the last active line is the first new bright sample.
After correcting for the recorded store times, the gaps are
3.04…4.59 and 3.30…3.81 dots respectively.

#### Matching each field to its store times

The [worker](../src/vi/vi_output_deadline.S) stages lanes 0…2 and
selects lane 3 before any timed store. Every offer uses the same
store instruction. [Six nominal NTSC lines](vi-fetch-timing.md)
are 4,641 dots or almost exactly 17,875
[Count ticks](https://hack64.net/docs/VR43XX.pdf#page=164).
All gates derive from a single epoch.
The ROM checks each gate, the ordered read, the line and register
readbacks, and both banks in blank. The analog result is observational.

**No screenshot arrival time enters the estimate.** Each tag row
ends at `430 + 8 × digit`. The first two base-32 digits encode the
field number (0…299) and bit 9 distinguishes RGBA32. The third is
the low five parameter bits. All four XOR to 31. Match the tag to
the packet from the same hold and count repeated field IDs once.
The tag repeats if the same option is run again. A tag cannot
authenticate the boot or detect every possible mixture of fields.

For each reference line, translate its end E to the phase of the
actual lane 3 store. Use unsigned Count differences across wrap.
The measured dots per Count come from 299 field intervals in the
same hold. This corrects average clock offset and the issue-time
differences recorded for that field.

```text
r = 299 × 263 × 3094 / (4 × (hi[299] − hi[0]))
adjusted_E[i] = E[i] + (offer[16] − offer[i]) × r − (16 − i) × 4641
lo = largest adjusted_E that missed
hi = smallest adjusted_E that extended the line
lead_dots = [t − hi, t − lo]
```

Here `t` uses the half-height crossing on row 99 in the same dot
coordinates as the earlier sweep. These endpoints bracket the
comparison between registers. They do not include errors from
analog edge placement, Count quantization, or register-specific
synchronization inside the VI.

For a second comparison, start the clock at the Count stamp immediately
before the CPU store. Assume the line origin falls in the interval
from the start of the last CURRENT 40 read to the end of the first
CURRENT 42 read. For each endpoint `u` the tool computes
`t + 16 × 4641 − (offer[16] − u) × r`. The resulting
`offer_lead_dots` keeps the path from CPU issue to the VI. The
CURRENT bracket alone spans about eight dots. Its alignment to the
horizontal coordinate system is an assumption.

#### Testing a constant term

These are the ranges of the bracket **midpoints** in dots. They
include both sweep directions. We compare the proposed formula
against each full bracket below.

| Dots/pixel | RGBA16 fields | RGBA32 fields | Midpoints | 2.8 × s + 2.8 |
|---:|---:|---:|---:|---:|
| 1 | 31 | 43 | 2.48…4.68 | 5.6 |
| 2 | 31 | 30 | 6.28…7.83 | 8.4 |
| 4 | 48 | 37 | 12.19…16.63 | 14.0 |
| 16 | 26 | 29 | 48.49…57.74 | 47.6 |

At unit scale all 74 upper endpoints fall below 5.6 dots. They
range from 3.09 to 5.33. Using the 16 short edges **in each picture**
to set the horizontal origin moves the largest upper endpoint to
5.44. Allowing another Count tick of uncertainty then leaves 70
of 74 still below 5.6.

To reproduce the comparison, let `s = 1024 / dx`. Suppose the
decision precedes the picture by `a × s + b` dots, with up to one
more pixel period for the next visible boundary. A field with
bracket `[L, U]` permits `L − (a + 1) × s ≤ b ≤ U − a × s`.
Take the largest lower and smallest upper endpoint over the
[tagged fields](screenshots/vi/deadline-fields.csv). This checks
consistency with the model. It does not give statistical confidence
limits. Even one Count tick represents about 0.26 dot.

* **Relative to H_VIDEO**, three pixels and about zero extra dots
  fit well. With `a = 3`, the raw intersection is 0.04…0.09 dot.
  Allowing one Count tick on each side gives −0.22…+0.35 dot.
  With `a = 2.8`, even that allowance puts the upper limit at
  0.55 dot. An extra 2.8 dots is too large for this comparison.
* **From the CPU stamp**, fixing `a = 2.8` gives
  `b = 2.32…5.79` dots before allowing for measurement error.
  The proposed 2.8-dot term remains possible on that definition.
  We cannot confirm its value.

Both stores pass through the CPU and VI. The window comparator
may itself act several dots ahead of output. The data cannot
locate an internal latch or tell when the electrical signal reaches
the connector. See the [capture and packet checks](qualification/vi-output.md#unit-scale-and-tagged-deadlines).

### Timing a commit from the VI interrupt

We can narrow the eight-dot CURRENT bracket by polling the CPU's
interrupt input directly. Measured from that edge, **three source
pixels plus about 3.4 dots** fits the deadline on this console.
This includes time spent delivering the interrupt.
It measures a different interval from the live H_VIDEO comparison.

On an NTSC build pick **IRQ deadline up** or **IRQ deadline down**
on 2703 (RGBA16) or 2707 (RGBA32). These keep the same TEST_MODE
settings, target groups, H starts and V window as the end race.
The right edge stays at 748 except for the four tag rows. Capture
the 720×240 output during the hold, save the matching RAW packet
after END and run `python3 tools/measure_vi_scanout.py raw.bin still*.png`.
The four [tag digits](#matching-each-field-to-its-store-times) now
XOR to zero. The decoder rejects pictures from the other experiment.

| Dots/pixel | X scale | Forward schedule | Reverse schedule |
|---:|---|---|---|
| 1 | `0x400` | `ac0…ac3` | `ad0…ad3` |
| 2 | `0x200` | `ac4…ac7` | `ad4…ad7` |
| 4 | `0x100` | `ac8…acb` | `ad8…adb` |
| 16 | `0x040` | `acc…acf` | `adc…adf` |

| `RUN 2707 00000ac1` · field 230 | `RUN 2703 00000ad5` · field 191 |
|---|---|
| ![Pink suffix begins at 577](screenshots/vi/irq-32.png) | ![White suffix begins at 587](screenshots/vi/irq-16.png) |

In both images the last active line carries the split. For example,
in the left picture the last low and first high interrupt samples put
the offer 4,810…4,811 CPU clocks after the rising edge. Column 577
places the change at dot 630.89. At about 0.12982 dot per CPU clock
this gives a lead of **6.34…6.47 dots**.

#### Three stores per field

The [worker](../src/vi/vi_output_irq.S) samples bit 10 of CP0 Cause
(IP2), with only VI enabled in MI and CPU interrupt delivery disabled.
Every timed store uses the same instruction and writes zero. Each
offer time is the Count read one instruction before the store.

1. At CURRENT 42, catch IP2 rising, then acknowledge through VI_CURRENT
   well into the line. Watch IP2 fall. This measures the path through
   the store, VI, MI and the CPU interrupt input together.
2. Aim another acknowledgement at the next programmed compare,
   CURRENT 54. An early write leaves the new interrupt pending.
   A late one clears it. Check both MI_INTR and Cause after settling.
3. At CURRENT 234, catch IP2 rising again. This time commit lane 3 of
   VI_STAGED_DATA. The interrupt remains pending through the write.
   Compare this field's Count stamps to the edge on row 99.

For zero-based field `f`, let `p` be `f` going forward and `299 − f`
going back. The first and third delays are
`2384 + 8 × (parameter & 3) + (13 × p mod 32)` Count ticks from
their respective opening stamps. The second gate is 17,875 ticks
from the first opening plus `(p mod 64) − 40`. Slots 0 and 63 use
−128 and +128 instead as unambiguous controls.

#### What the fixed term includes

Apply the [same bracket test](#testing-a-constant-term) to the
247 tagged fields from both boots. Here the lead is measured from
the pre-store stamp, taking the observed rise of IP2 as dot zero.
The last two columns give the allowed fixed term in dots for each
choice of pixel coefficient.

| Dots/pixel | RGBA16 fields | RGBA32 fields | Three pixels | 2.8 pixels |
|---:|---:|---:|---:|---:|
| 1 | 46 | 35 | 3.331…3.436 | 3.531…3.636 |
| 2 | 32 | 24 | 3.316…3.766 | 3.716…4.166 |
| 4 | 25 | 25 | 3.308…3.860 | 4.108…4.660 |
| 16 | 29 | 31 | 2.075…3.716 | 5.275…6.916 |

Fixing the slope at **three pixels** leaves 3.33…3.44 dots in common. The two boots
separately give 3.33…3.45 and 3.27…3.44. A slope of **2.8 pixels** needs at
least 5.27 extra dots at the slowest scale and at most 3.64 at
unit scale. A constant correction to the interrupt time cannot
reconcile those requirements.

Allowing both terms to vary gives 2.96…3.03 pixels. Allowing
another Count tick (±0.26 dot) on every field gives 2.87…3.06
pixels, or 3.07…3.70 dots with the slope fixed at three. These
are consistency checks under the one-pixel rounding model. The
last decimal places help reproduce the intersection. They exceed
our absolute accuracy. For example, snapping each measured crossing
to the nearest source pixel boundary shifts the three-pixel result
to 3.50…3.53 dots.

The two interrupt controls let us test how much of this lead could
come from the measurement itself. Acknowledging a pending interrupt
took 19…21 CPU clocks (2.47…2.73 dots) from the pre-store stamp
to IP2 going low, depending on CPU phase. Racing the next compare
put the cutoff about 18…20 clocks before the predicted IP2 rise.
Some of these races produced an interrupt pulse just one CPU sample
wide even though the settled interrupt was clear.

Subtracting a round trip assumes that the start of a line and the
VI compare coincide, both stores take equally long to reach their
destinations, and rising and falling interrupts propagate identically.
Under those assumptions, subtracting the first acknowledgement's
delay for the pixel store's phase leaves **0.60…0.95 dot** beyond
three pixels. This subtraction also removes the time the store
itself takes to reach the VI.

To compare with an absolute CPU estimate, let `d` be the delay in
dots from horizontal zero to the CPU seeing IP2. Starting the clock
that much later makes the apparent lead **larger** by `d`. A fixed
term of 2.8 dots alongside three pixels would need about 0.6 dot of
delay. Neither acknowledgement isolates `d`. Even the pre-store stamp
is one CPU clock (0.13 dot) earlier than SW itself.

The [field measurements](screenshots/vi/irq-fields.csv) and
[qualification record](qualification/vi-output.md#interrupt-referenced-live-writes)
include the phase and calibration details. The optical measurements
remain observations. The ROM checks the register state, interrupt
behavior, schedule and retained data independently.

## What does pixel type 1 do?

On this NTSC console, **type 1 displays black while the line
counter and interrupts keep running**. We saw no sign of indexed
scanout. **When the type changes matters.** Select type 1
before the vertical window opens and both banks keep their seeds.
Switch from active RGBA32 to type 1 and the upper bank can still
receive fresh framebuffer data.

The [SDK register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)
reserve type 1. The type field occupies bits 1…0. Bit 2
(`0x04`) enables gamma dither, so `0x3304` selects type 0 with
gamma dither. There is no type 4 in that field.

Nintendo did document an
[8-bit indexed framebuffer](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=300).
The [ci8fb demo](https://ultra64.ca/files/documentation/online-manuals/functions_reference_manual_2.0i/demoinfo/ci8fb.html)
renders indices into an 8-bit buffer, then expands them through
the RDP palette into RGBA16 before the VI displays the picture.

### What still fetches while the screen is black?

Select **2721** on NTSC or send `RUN 2721`. This Default row needs
no camera. Save `RAW 2721` before the next test and run
`python3 tools/check_vi_output.py raw.bin --check` to inspect the
[bursts](vi-output.md#raw-packets). It uses V [101,511), H
[160,720), pitch 320, X increment 512 and Y increment zero.

| Field | CURRENT at burst start | VI_CTRL | Slow reads after the line head |
|---|---|---|---:|
| First | 64 | Type 1 before V opens | 0 |
| First | 116, 168, 220, 272, 324 | Type 1, AA modes 0, 1, 3, 3, 2 | 0 |
| First | 376 | Type 1 with TEST_MODE | 0 |
| First | 428, 480 | RGBA32 with TEST_MODE | 0 |
| Second | 64 | Same RGBA32 before V opens | 0 |
| Second | 116, 168, 220, 272 | Alternating RGBA32 and type 1 with TEST_MODE | 8, 0, 8, 0 |
| Second | 324, 376 | Type 1 with TEST_MODE clear | 0 |

The late switch to RGBA32 in the first field produces no train of
delayed reads. Leave that exact control word in place across the
field boundary and the train appears in the next active window.
Now changing just the type switches those eight stalls off and on.

**Zero stalls in this window does not imply zero reads from RAM.**
After the burst at 324 the CPU inverts the levels in the first
two 128-byte source blocks. It leaves type 1 selected through
the end of the field. All 32 data words of the upper bank match
the **new** first block. The lower bank keeps its seed. No reads
of the diagnostic port intervene. This rules out data left over
from the earlier RGBA32 lines.

A model consistent with these results has a fetch enable that
depends on how the active field started and a separate live
type check for the later requests. Block zero fits a line-head
read. Its exact timing and the instant the enable is sampled
remain open. The ROM scores the bank data, beam, interrupt and
contention pattern. Only the capture below establishes black output.

### See the switch within one field

On a standard NTSC build select **2707**, press **C-up**, select
**Type 3-1-3** and press **A**. Over USB use `RUN 2707 00000c09`.
For the control choose **Type 3-3-3** (`00000c0b`). Capture the
uncropped 720×240 output during the 300 fields following VOSREADY.
Save `RAW 2707` after the result and before the next run.
See [capture instructions](vi-output.md#reproducing-the-visual-experiments).

| RGBA32 throughout, `c0b` | RGBA32 with type 1 in the middle, `c09` |
|---|---|
| ![Uninterrupted vertical bars](screenshots/vi/type-c0b.png) | ![Black stripe between matching RGBA32 bars](screenshots/vi/type-c09.png) |

| RGBA16 with type 1, `c0c` | RGBA32 with type 1, TEST_MODE throughout, `c0a` |
|---|---|
| ![Black stripe between colored RGBA16 bars](screenshots/vi/type-c0c.png) | ![Black stripe between dim diagnostic bands](screenshots/vi/type-c0a.png) |

The [worker](../src/vi/vi_output_type.S) changes only the low two
VI_CTRL bits at CURRENT 160 and restores them at 320. On the
progressive timing used here CURRENT advances by two per scanline.
All three switches to type 1 blanked precisely the predicted **80
rows**, starting at capture row 62 and ending before 142. The
control writes the same type at both points. Its bars continue
through the middle. This comparison keeps visible references
above and below the blank area in one picture, avoiding ambiguity
between black output and a capture device losing the signal.

The CPU clears MI.VI on entry. The interrupt is clear at CURRENT
232 and pending at 248 for a compare of 240, inside the black band.
This also works with TEST_MODE set. The ROM checks both interrupt
states and both control readbacks in every field.

### Separate video timing, memory traffic and stored data

The remaining **2707** settings use a five-second CPU timer.
VOSREADY ends in zero because the test can finish even if the
VI counter stops. The [fixture](../src/vi/vi_output_type.inc)
starts each run in RGBA32 with the vertical window closed. It selects
the requested type before opening V. It uses pitch 320, horizontal
window [160,720), vertical window [37,511), X increment 512 and
Y increment zero. The same bytes therefore repeat on each line.

| Parameter | Condition | Counter and IRQ | Stopped banks | Slow reads after the line head |
|---|---|---|---|---:|
| `c00` | Type 0 | Stopped, clear | Seed | No line edge |
| `c01` | Type 1 | Running, pending | Seed | 0 |
| `c02` | RGBA16 | Running, pending | Blocks 3 and 4 | 4 |
| `c03` | RGBA32 | Running, pending | Blocks 7 and 8 | 8 |
| `c04`, `c05` | Type 1, swap seed banks or invert source levels | Running, pending | Seed | 0 |
| `c06` | Type 1 with TEST_MODE | Running, pending | Seed | 0 |
| `c07` | RGBA32 with TEST_MODE | Running, pending | Seed | 8 |
| `c08` | RGBA32, V [37,37) | Running, pending | Seed | 0 |
| `c0d`…`c0f` | Type 1, AA modes 0, 1 and 2 respectively | Running, pending | Seed | 0 |

After the display hold the ROM times 64 bursts of 320 uncached CPU
reads. For a running beam these start at CURRENT 64, 70, …, 442.
The ROM checks each burst independently using the same
[second-line window](vi-fetch-timing.md#full-fetch-train-profile)
as 2717 and 2721. It counts intervals of at least 25 Count ticks
ending strictly between +3150 and +5900 ticks from the starting
edge. This excludes the line head where refresh can also stall the
CPU. The final bank map follows these reads. The band settings
sample only the **outer** type here, eight stalls for `c09`…`c0b`
and four for `c0c`.

The RGBA32 TEST_MODE control shows why the bank check alone
is insufficient. The seeds survive even when the memory probe
sees the full RGBA32 contention pattern. Type 1 lacks that
pattern in every tested AA mode. These measurements cannot
exclude small or overlapping transfers, identify internal
bus grants or determine the electrical sync waveform.
See the [qualification record](qualification/vi-output.md#reserved-pixel-type).

## Reading frozen banks

**Both banks can supply a repeating picture.** In RGBA32 replicate
mode with KILL_WE set, the captured sequence starts in the upper
bank, then reads the lower bank and wraps every 64 source pixels.
This held across every visible line of the full-height captures.
It does not establish how much memory bandwidth the VI uses.

| Ordinary fetch | Same RAM, frozen writes | Same RAM, frozen writes, exchanged banks |
|---|---|---|
| `RUN 2707 00000808` | `RUN 2707 00000809` | `RUN 2707 0000080d` |
| ![RDRAM pattern](screenshots/vi/banks-source.png) | ![Repeated upper and lower banks](screenshots/vi/banks-frozen.png) | ![Exchanged banks](screenshots/vi/banks-swapped.png) |

The [generator](../src/vi/vi_output_banks.inc) starts with a single
progressive line, V [161,163), matching the [2841 storage
control](qualification/vi-replicate.md#vkw1-write-enable-and-cpu-service).
The full-height arm changes only V to [37,511). In both, H is [108,748),
pitch 320, X increment 512, Y increment zero, offsets zero. There is
no CPU latency probe during display. CTRL is `0x3303` for ordinary
replicate or `0x3b03` for KILL_WE. TEST_MODE stays clear.

| Image height | Source A | Source B | Source A, banks swapped | Source B, banks swapped |
|---|---|---|---|---|
| Single line | `800` / `801` | `802` / `803` | `804` / `805` | `806` / `807` |
| Full height | `808` / `809` | `80a` / `80b` | `80c` / `80d` | `80e` / `80f` |

Each cell gives the last three hex digits of the parameter with KILL_WE
off / on. Source B reverses the source intensities. With ordinary
fetches the line followed the source regardless of seed. The stopped
lower bank held words 288…319 relative to VI_ORIGIN and the upper bank
held words 320…351. With writes inhibited the stopped slots matched
the initial seed. Changing RDRAM alone left the visible pattern intact.
Exchanging the seeds moved it by 32 source pixels.

Read each bank as eight four-word cells, dark = 0 and light = 1.
The unswapped upper bank contains `00110100` and the lower contains
`01001011`, in increasing diagnostic address order. For source X,
take cell `(X // 4) % 16` in this concatenation. At dx = 512 the
period is 128 output dots, about 142 samples on this path. X = 0
denotes the source origin. The first visible pixel is X = 3. The single
line lands at native row 63. The first visible cell can be partial.

On all 237 active lines of each picture, the best correlation among
the RAM pattern and 64 bank phases picked RAM for ordinary fetch and
bank offset 32 for both frozen cases. The minimum correlation exceeded
0.993. Thresholding the 309 sampled positions per line gave three
disagreements for RAM and zero for either frozen picture.

The [memory-service control](qualification/vi-replicate.md#vkw1-write-enable-and-cpu-service)
found peak read times of 34–37 Count ticks at H start 140 with either
KILL_WE setting, versus 17–22 with an empty vertical window.
Frozen contents alone cannot tell us whether
a fetch was requested, whether it finished or where the data went.

## A shift partway through a line

The [2717 contention experiment](vi-fetch-timing.md#contended-stopped-line-scope)
found a 32-byte lag in the final contents of both banks. On the actual
video output, **the beginning of the line stays in place and the tail
shifts right by eight source pixels**. The first visible difference can fall in either of
[two neighboring blocks](#what-replaces-a-missing-block).

Use row **2704**, RGBA32 always AA (`3003`), H [108,748), V [161,163),
pitch 320, dx 896, dy 0, zero offsets. Zoom into row 63 of the native
stills to see the line. The leftmost code differs intentionally.

| Register wait | 16 uncached CPU reads |
|---|---|
| `RUN 2704 00000908` | `RUN 2704 00000909` |
| ![Quiet line, field 233](screenshots/vi/pressure-quiet.png) | ![Displaced tail, field 256](screenshots/vi/pressure-loaded.png) |

The [source](../src/vi/vi_output_pressure.inc) tags each physical
word once across overlapping AA footprints. Its brightness changes
in eight-word blocks. Source pixels 16…143 encode 16 bits, low bit
first, eight pixels per bit. The word is
`0x8000 | ((parameter & 31) << 9) | field`. Use it with the USB marker
to associate a still with its field (0…299). The loaded still above
reads `9300`, field 256. Its opening was 3,993…4,023 Count ticks after
CURRENT 160. All 48 updated data words in that field were 32 bytes
behind the quiet schedule, including the previous and next row taps.
Each field has its own map taken in blank. Only the last is also
read after stopping.

In the pictured pair, the first and last absolute differences above
15 luma units in columns [199,700) are at 336 and 699. A least-squares
fit on a 0.2-sample grid puts the split at 336 and the shift at 10.2
samples. RMS error drops from 47.77 for an unchanged line to 1.53 for
the fitted trace on a 0–255 scale. Eight source pixels predict
`8 × 1024 / 896` = 9.14 output dots, or 10.14 capture samples.
There is no visible recovery before the right edge of the fit.
At the earlier `900` / `901` opening the best fit had zero displacement
and RMS below one. These probes have only one active line per field.

### What replaces a missing block?

Number eight-pixel cells from source X = 0. The first visible difference
under load at H start 108 appeared at column **336 or 346**, corresponding
to cell **33 or 34**. Both appeared in the same 909 hold. The 90b hold
at the other CPU/RCP phase showed cell 34. In both cases the tail settles
one cell behind and the final lag is 32 bytes. Moving H start to 76 and
using the 3840 opening (914 / 915) gave the same two choices at 301 and
311. A visible difference locates a changed sample, without timing the
internal request.

Consider this example for the later split. Numbers in the body are
brightness codes from dark (0) to light (3).

| Output cell | 31 | 32 | 33 | 34 | 35 | 36 | 37 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Quiet | 2 | 2 | 3 | 3 | 3 | 0 | 1 |
| Repeat the preceding cell at 34 | 2 | 2 | 3 | 3 | 3 | 3 | 0 |
| Observed at the later split | 2 | 2 | 3 | **2** | 3 | 3 | 0 |

The 2 at cell 34 matches cell **32**, the previous use of that
bank in an alternating reader. This suggests a simple rule. Keep a
cursor on the next source block. Normally show it and advance. At a
miss show the block two behind the cursor and leave the cursor in
place. For a miss at cell 33 the two candidates, 31 and 32, have the
same brightness. That makes a miss there look like a simple shift.
This models the emitted brightness sequence.
We cannot observe the internal read address directly.

The long burst is a stronger test. Compare these native stills at row
63, or pass a matched pair to the [analysis tool](#analyze-a-capture).

| Phase 5 wait | 320 reads, phase 5 |
|---|---|
| `RUN 2704 00000912` | `RUN 2704 00000913` |
| ![Uninterrupted source sequence](screenshots/vi/pressure-long-quiet.png) | ![Several stale blocks in the pressure trace](screenshots/vi/pressure-long-loaded.png) |

With dx 896 the lag builds during the line. A single translated tail
leaves an RMS error above 52 even at the best shift and split in the
search. For 911 and 913, compare five samples at the center of each
cell from 24 through 68 against the corresponding quiet trace. Allow
15 luma units per cell. Keep every cursor position consistent with the
observations, starting at 24. Repeating the preceding block fails at
cell 34. The two-block rule fits all 45 cells in all 40 pairings with
the quiet references at the same phase.

The pictures alone allow seven or eight missed advances through cell
68. If we place all eight implied by the final 256-byte lag inside
this interval, the six compatible schedules per picture have these
positions.

| Miss | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Cell | 34 | 42…44 | 47 | 52 | 56 | 59 or 60 | 64 | 68 |

The second and sixth positions are ambiguous because consecutive source
codes coincide. The fitted positions describe these fields. They do not predict the next
arbitration outcome from CPU load count alone. With dx 512 even
the 320-read arm matched the quiet trace within one luma unit RMS.

One other change appears in the long-burst maps. The 256-byte lag
covers the 48 ordinary data slots. On some visits a further pair
of words appeared at diagnostic addresses 48 and 49. Their tags
identify source words 70 and 71 relative to VI_ORIGIN. They even
carry the expected bit of the field number. The other visits kept
the seed there. See the [counts and controls](qualification/vi-output.md#analog-timing-replay).
This observation alone cannot tell us whether either extra word
reached the display.

### Repeat the pressure controls

Start with a base parameter below. Add 0 for a wait at phase 2, 1 for
reads at phase 2, 2 for a wait at phase 5 or 3 for reads at phase 5.
The [shared worker](../src/vi/vi_contended_line_worker.inc) uses the
2717 CPU/RCP phase gate and an uncached 32-bit load from physical
`001b0000`. Refresh stays enabled. Delay is requested Count after the
first CURRENT 160 observation and precedes the gate. The wait arm
holds the same deadline in registers. Only the repeated-field worker
keeps VI sync running after CURRENT 166.

| Base | H start | dx | Reads | Delay | Loaded map lag in bytes |
|---|---:|---:|---:|---:|---:|
| 900 | 108 | 896 | 16 | 3720 | 0 |
| 904 | 108 | 896 | 16 | 3840 | 0 |
| 908 | 108 | 896 | 16 | 3960 | 32 |
| 90c | 108 | 512 | 320 | 64 | 0 |
| 910 | 108 | 896 | 320 | 64 | 256 |
| 914 | 76 | 896 | 16 | 3840 | 32 |
| 918 | 108 | 896 | 16 | 128 | 0 |
| 91c | 108 | 896 | 16 | 6400 | 0 |

Map lag describes the USB records. A picture is needed to locate a
split. The H = 76 prefix is partially outside this capture aperture.
A disturbed prefix also cannot establish field identity. See the
[qualification record](qualification/vi-output.md#bank-and-timing-captures)
for field identity and capture checks.

### Does inspection affect the map?

Compare three versions of the 3960 opening on **2704**. Even parameters
wait and odd parameters run the 16 loads.

| Wait / load | Between fields | Maps available |
|---|---|---|
| 908 / 909 | Enter the diagnostic mode in blank, read and reseed | All 300 |
| 928 / 929 | Leave CTRL and both diagnostic registers alone | Last only |
| 948 / 949 | Leave CTRL fixed, read address then data once in blank | Last only |

All three final maps matched byte for byte within each workload.
The 908 / 909 comparison above already shows both split positions
with between-field inspection. A final map alone cannot distinguish
those positions or recover a sequence of earlier fields.

The live reads are a poor substitute for those maps. With TEST_MODE
clear, VI_TEST_ADDR read as zero in all 299 blanks per arm. VI_STAGED_DATA
returned 16 distinct values in the wait arm and 14 under load.
In each arm only one value in 299 matched stopped slot zero. The
most frequent value matched stopped slot 32 (151 and 154 reads).
That correspondence does not establish a specific internal port
selection mechanism. Do not reconstruct earlier maps from these reads.

## Analyze a capture

Use Python with NumPy and Pillow. Supply the raw packet saved from the
same hold as the images. The optional reference is a separate matched
hold, for example the untouched `b20` control or the phase-matched
`908` wait arm.

```sh
python3 tools/check_vi_output.py raw.bin --check > raw.json
python3 tools/measure_vi_scanout.py raw.bin a.png b.png --quiet control.png
```

The [measurement tool](../tools/measure_vi_scanout.py) uses the measured
aperture of this capture path. For frozen banks it compares the source
and all 64 phases. For the short raster it reports light intervals
and absolute paired differences. For pressure it reports Count
brackets, lag ranges, recoverable field markers and the fitted split.
At dx 896, `blocks` compares both lookback distances. For each
possible final lag it gives the number of matching paths and the
union of positions for each successive miss. `first_incompatible_cell`
means no path remains at that point. `changed_spare_slots` counts writes
outside the three tracked row lanes relative to the prepared seed.
Clock estimates use the first and last edge brackets over 299 field
intervals. Positive ppm means more Count ticks per VI field than
nominal. This estimate separates rate drift from the CPU/RCP gate.
It cannot recover absolute VI phase. Use the [dedicated clock
rows](vi-fetch-timing.md#reading-the-clock-rows) for startup and suite
measurements.
