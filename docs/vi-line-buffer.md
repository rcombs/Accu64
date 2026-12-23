# Predicting VI line-buffer overwrites

The VI reuses two 128-byte banks as a scanline advances. **A fetch
replaces only the groups needed for that block.** Every other group
keeps its previous value. That value can come from an earlier block,
an earlier line, or even a different display mode several fields ago.

This explains [the corrupted band in 2703](vi-replicate.md). It also
predicts which groups that test's predecessors left behind. The
[reference model](../tools/vi_line_buffer.py) matched every diagnostic
slot in 432 held-out scanouts on one original NTSC console. There are
also [settings that produced several answers](#where-the-model-breaks)
with identical registers, RAM and initial line-buffer contents.
The [timing experiments](vi-fetch-timing.md) separate skipped triggers
from cases where the VI falls behind under memory contention.
[Tests 2711–2719](vi-fetch-timing.md#self-scoring-scanouts) now check
27 predicted scanouts in the ROM.

## Try a field

This example uses the chart's RGBA16 replicate geometry and an example
physical origin of 1 MiB. Register values use the same names as the
[VLR1 decoder](../tools/check_vi_replicate.py).

```sh
python3 tools/vi_line_buffer.py --ctrl 0x3302 --origin 0x100000 --width 160 \
    --h-video 0x006c02ec --v-video 0x002501ff --x-scale 256 --y-scale 256
```

The 32 entries in `sources` correspond to **eight-byte groups** in
diagnostic order. A number is the physical byte address that last
supplied that group. A null means keep the incoming group. Here the first
16 groups survive. The last 16 start at `0x1049c0`, row 59 column 0.
Change just `--ctrl` to `0x3202` and all 32 groups change. The model
now fetches beyond the 160×60 image. It never clips to a framebuffer
rectangle.

To predict the data too, add these inputs as appropriate.

* `--rdram ram.bin` takes a big-endian dump starting at physical address
  zero. Supply `--hidden aux.bin` with one packed auxiliary byte per eight
  RAM bytes, or `--cpu-written` for the probe's 32-bit CPU stores. The
  latter duplicates each halfword's low bit into its two hidden bits,
  in address order. Don't infer RDP coverage this way.
* `--previous file.json` takes a prior prediction or decoded VLR1 snapshot
  with a `slots` array. Rerun with the next field's registers and memory
  to model a sequence. Unknown values stay null until overwritten.
* For mode 1 without a dump, choose `--coverage full` or
  `--coverage partial` to explore a uniform assumption. For mixed
  coverage use the dump or supply a Python callback to `predict`.

With data inputs the result includes 128 `slots`. At addresses
`4*g` through `4*g+3` are two big-endian words, the auxiliary byte
and zero. Retained groups keep all four slots. See
[port access and write order](vi-replicate.md#reading-and-writing-the-retained-bytes).
The mapping is a prediction of stopped state. It does not observe
the final video signal or reconstruct every RDRAM transaction.

## Horizontal selection

Use byte units for addresses, pixels for VI_WIDTH and 10 fractional
bits for both scale registers. Let `b` be 2 or 4 bytes per pixel,
`P = b * VI_WIDTH`, and `R` the current row address, initially VI_ORIGIN.
Let `u` and `dx` be the upper and lower 12-bit X fields. For aligned
rows, each mode chooses a center block size `B` and thus `N = B / b`
pixels. These are center sizes. Neighbor reads may fill more of a bank.

| AA mode | B in bytes | N for RGBA16 | N for RGBA32 |
|---|---:|---:|---:|
| 3 replicate | 128 | 64 | 32 |
| 2 resample | 64 | 32 | 16 |
| 1 conditional AA | 32 | 16 | 8 |
| 0 always AA | 32 | 16 | 8 |

For each active scanline, find the last candidate index `K` as follows.
All divisions below round down.

```text
start = R + (u >> 10) * b
A = start & ~7
phase = ((start - A) / b) * 1024 + (u & 1023)
D = 2*N if dx <= 512 else N
W = H_END - H_START
K = 0
if H_START >= D and W + 2 >= D:
    K = 1 + ((W + 2 - D) * dx + phase) / (1024 * N)
```

Candidate 0 always targets the upper bank (groups 16–31) in the
measured range. **Candidate 1 has a fixed threshold.** It targets the
lower bank (groups 0–15). For `k = 2..K`, check whether the accumulator
actually visits the first eight-byte group at the crossing.

```text
target = (k - 1) * N * 1024 - phase
t = (target + dx - 1) / dx
skip if t * dx - target >= 8192 / b
```

At `dx=0` there are no such crossings. Only RGBA32 above `dx=2048`
can skip a group this way. **Bank parity follows k even across a
skip. The source advances only on a trigger.** Number the triggered
blocks `i = 0, 1, ...` in order. Each starts at `A + i*B` and writes
the upper bank for even k or the lower for odd k. See the
[measured schedule](vi-fetch-timing.md#where-requests-disappear)
for an example with two consecutive writes to the same bank.

For example, for RGBA16 mode 3 at H start 128, `dx=256`, `u=0`,
width 125 gives one block. The second appears at 126 and the third
at 382. At width 380 an initial half-pixel offset is enough
to get the third block. At H start 127 the second block never appears,
even with a wide window. This gives the [documented replicate glitch](https://n64brew.dev/wiki/Video_Interface?oldid=5791#Errata)
when the display reads the bank that survived. At `dx=513`, D drops to 64.

## What each block writes

Let `C = A + i*B` and number groups **within the chosen bank** from
0 to 15. The table gives the first group, length and first source
address of each write. A fractional line means the ten-bit Y fraction
is nonzero, even if it is only 1.

| Mode | Every block | Extra writes on fractional lines |
|---|---|---|
| 3 | 0–15 from C | None |
| 2 | 0–7 from C | 8–15 from C + P |
| 0 | 0–3 from C, 4–7 from C − P, 8–11 from C + P | 12–15 from C + 2P |
| 1 | 15 then 0–4 from C − 8 | 7–12 from C + P − 8 |

Mode 1 has a second step. Check all six eight-byte groups in each of
the one or two runs just written. If **any pixel** has incomplete
coverage, apply the mode 0 writes on top. For RGBA16 full coverage
requires the pixel's low bit and both associated hidden bits to be set.
For RGBA32 it requires bits 7..5 of the low byte to be set.
The probe varied coverage with CPU stores. The individual hidden bits
were not varied independently of the low bit.

This rule accounts for a seemingly odd surviving group. On an integral
line, the mode 0 writes replace group 4 but leave group 15 with the
eight bytes before C. On a fractional line the mode 0 writes replace the
entire bank. The model therefore visits earlier blocks even when the
final two center addresses are known.

## Vertical selection

For the progressive NTSC timing used here, the number of lines was
`(V_END >> 1) - (V_START >> 1)`. Shifting the two endpoints separately
matters when their parity differs. Start with the low ten bits of the
initial Y offset. Changing the two integer bits alone did not move the
first row. After each line, update the fraction and row address.

```text
step = (fraction + dy) & 4095
R = R + (step >> 10) * P
fraction = step & 1023
```

The two-bit advance wraps. At `dy=3584` with zero initial phase the first
five row indices are 0, 3, 3, 6, 6. This refines the
[N64brew Y scale erratum](https://n64brew.dev/wiki/Video_Interface?oldid=5791#0x0440_0034_-_VI_Y_SCALE)
with a per-line prediction. Integer lines can preserve data from the
last fractional line. That is why reducing a field to its final row
alone gives the wrong answer.

## Worked reconstruction

In [2710](vi-replicate.md#run-the-regression-tests) the first pass
uses mode 2. Line 236 is integral at Y = 59. The preceding line had
Y = 58.75 and fetched row 59 as its second row. The last two center
offsets are 256 and 320 bytes. The lower bank now holds two copies of
the 64 bytes immediately past the chart. The upper bank holds two
copies of the chart's final 64 bytes.

Next, menu geometry with Y fixed at zero fills groups 0–7 and 16–23
alone. Finally mode 3 at H start 108 writes only groups 16–31. That
leaves groups 0–7 from the menu and 8–15 from the chart's fetch padding.
The chart, menu and replicate sources can all occupy the same RAM.

## VUO1 origin alignment scope

Accu64 #2708 parameters 1 and 2 run the RGBA16 replicate origin
matrix. Each visit uses pitch 320, H start 128, DX 512, zero scale
offsets and DY, and one line at V [37,39). The same padded physical
frame supplies all visits. The register selects offsets +0, +2, +4,
+6 or +8 bytes from its aligned origin. The +8 control advances the
start by one complete group. The ROM seeds both banks for every visit.
[RCP Documentation rev. 6, Video Interface registers](https://shygoo.net/o64-backup/attachments/Reality%20Coprocessor.pdf#page=7)

The H span is 252 or 320 dots. The longer window gives the third
candidate time to complete and admits that candidate for the aligned
origins. For these origins the ROM checks every slot, including the
replacement of upper-bank block 0 by block 2 in the longer window.
Unaligned visits grade the source, seed, beam and register integrity
and retain the actual bank maps. A specific bank choice or mix of blocks
is outside the unaligned verdict.

The fixed scratch worker warms its I-cache after the shared empty-field
launch. It brackets the CURRENT 30→32 and 48→50 edges with Count, with
a register-only wait across the active line. The second edge and the
quiet polling resumption bound drift and confirm scanout ended before
diagnostic reads. Raw RI snapshots provide context for matching visits.
The packet includes the 128 seed and final slots per visit and the
restored banks and registers. Each tagged halfword decodes to its own
physical source position. The decoder shows those positions alongside
the programmed origin rounded down to an eight-byte boundary.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

Both profiles visit the complete matrix four times with interleaved
spans and reciprocal ordering. Parameter 2 reverses parameter 1's full
order. Parameter zero runs the original #2708 replicate comparison.

```sh
# USB: RUN 2708 00000001 or RUN 2708 00000002, then RAW 2708.
python3 -B tools/scope_mailbox.py select accu64.z64 vuo1.z64 2708 1
python3 -B tools/check_vi_unaligned_origin.py raw.bin --json origins.json --check
```

## Where the model breaks

The equations describe a completed sequence of reads from stable RAM.
The real machine sometimes leaves a mixture of several transfers. Two
controls show why a function of registers, memory and initial slots
alone cannot always give a unique answer.

* With RGBA16 mode 3, pitch 320, H start 128, span 252, X increment
  512, zero offsets and one active line, a two-byte displacement from
  an aligned origin produced **three different images in 12 runs**.
  For example, some lower-bank groups still contained data from block 1
  while others had changed to block 2. The aligned control gave the
  same predicted image all 12 times.
* With RGBA32 mode 0, pitch 320, H start 108, span 640, initial Y
  fraction 512, Y increment 0 and four lines, X increment 1024 produced
  **five images in 12 runs**. The 512 control matched the model on
  every run. This is consistent with fetch demand affecting completion.
  The probe cannot distinguish arbitration, refresh phase and internal
  VI scheduling.

For unaligned rows the tool makes a further estimate. If R is displaced
by at least one whole pixel within its eight-byte group and the integer
X offset stays in that group, reverse the bank choice starting at block
2. In a dedicated alignment sweep this improved the exact results from
210 to 382 of 432. This is a fit to that sweep. It does not account for
split transfers.

The tool warns outside the following conservative limits. We chose them
to group the observations below. They are empirical limits.

* Progressive NTSC with the normal 525/3093 timing, pixel advance 3,
  eight-byte-aligned origin and pitch, and at least 32 bytes per row.
* H start at least 48, end at most 768, span at least 32. V start at
  least 32 and end at most 511. Small X increments, very narrow windows
  and H ends beyond the normal line can leave surprising state.
* X increment at least 192 and no greater than the values below.

| Mode | RGBA16 upper limit | RGBA32 upper limit |
|---|---:|---:|
| 3, 2 | 2048 | 1024 |
| 1 | 640 | 320 |
| 0 | 1024 | 512 |

These limits describe the first sweep. **An empty warning list does
not guarantee completion.** A [later single-line probe](vi-fetch-timing.md)
found a stale quarter even inside these limits. Some much faster cases
also matched.
No claim is made about PAL, interlace, mid-line register changes,
unmapped memory, simultaneous DMA or a field interrupted during active
video. The model assumes ordinary timing for any omitted registers.
It predicts the data available to the output stage. Pixel selection,
filtering and analog output are separate questions.

## Original-console evidence

We used experimental builds of the [2708 fixture](../src/vi/vi_replicate.c)
from main `8de6cbf7` on an NTSC N64 with Expansion Pak and direct
SummerCart64 boot. The temporary callback installed 32,768 individually
tagged words with padding before and after the image. Before each
scanout it wrote and checked a distinct seed in all 32 diagnostic
groups. It crossed an empty field, enabled the programmed windows,
waited for wrap, stopped VI and saved all 128 slots. Each trial checked
register programming and all RAM words. Each batch checked restoration.
The exploratory guest verdict covers fixture integrity. We compared
the model against the observations offline. That study used the original
[2708–2710 controls](qualification/vi-replicate.md).

| Sample | Exact 128-slot images | Different |
|---|---:|---:|
| Development, within limits | 3,935 | 0 |
| Separate held-out cases, within limits | 432 | 0 |
| Outside limits, including deliberate stress and repeated controls | 1,942 | 660 |

The counts above are for the model before trigger skips. Replaying
the same data with the eight-byte trigger rule adds 11 exact images
outside the limits (1,953 exact, 649 different). All in-range results
are unchanged. The counts include repeated settings. The development
data informed the equations and limits. The 432 held-out cases used 54 different settings
per mode and format, including mixed coverage, arbitrary scale fractions,
both vertical endpoint parities and rows that carry through several
source lines. We saved the predictions before running those cases.
All 55,296 slots matched, including the hidden bytes. The later unaligned
estimate has no effect on this set.

The [host regression](../tests/test_vi_line_buffer.py) reconstructs its
inputs and checks the SHA-256 of the original big-endian slot stream.
Run `python3 -m unittest discover -s tests -p test_vi_line_buffer.py`.
The final model also matched all 21 passes in nine independently
recorded VLR1 packets from 2708–2710.

The `vi-line-buffer-8de6cbf7` validation archive contains the capture
sources, schedules, ROMs, raw observations, original predictions and
comparisons including every miss. The holdout ROM SHA-256 is
`f867842baaf9fab4991c8d45d073110dc1e13f7befbb050b4e3de13272232bd1`.
