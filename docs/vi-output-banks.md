# What reaches the screen from the VI line buffer?

On this NTSC N64, **the CPU can draw a moving bar through the VI
diagnostic port while scanout runs**. With TEST_MODE set, even changing
the selected address can switch the visible colors. Repeated reads of
the address and data registers had no visible effect in matched runs.
With TEST_MODE clear, [inhibiting writes](#reading-frozen-banks) makes
both banks repeat. [Memory pressure](#a-shift-partway-through-a-line)
produces a different effect, a shift that begins partway through a line.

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

All coordinates below are zero based. These are [native 693×224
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
All four final maps were identical. Across every pairing of each arm's
three stills with the three untouched controls, mean absolute luma
difference over rows 0…55 was 0.57–0.72 on a 0–255 scale. No band
changed polarity. This comparison bounds large repeatable changes at
these times. It cannot rule out a short disturbance between samples.

**Writing the address has a visible effect.** In the left image below
the CPU only selects address 24 or 8. On the right it writes two
complete groups with opposite colors. Both produce bright center bands
at native rows 12…19 and 28…35. The outer regions change in the opposite
direction.

| Change the address only | Write both groups |
|---|---|
| `RUN 2703 00000b24` | `RUN 2703 00000b2c` |
| ![Address selection](screenshots/vi/port-select.png) | ![Two live commits per line](screenshots/vi/port-write.png) |

A model consistent with these captures is that TEST_MODE selects the
group within **each** bank using the diagnostic address. The normal
scan still switches banks. At address 24 the upper group at 88 is bright,
the lower group at 24 dark. Address 8 selects the opposite pair.
The center spans roughly columns 307…590, matching 64 RGBA16 pixels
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
Both holds showed the 20-line bar at several positions. The visible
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
columns 413…430. With TEST_MODE set and address zero, the target
disappears into a flat dark picture. Selecting 24 reveals the broad
center region. This is why a test that writes VI_TEST_ADDR to inspect
storage can change the very output under study.

`RUN 2703 00000a0b` lights the center **only on the last active line**
(native row 55). Open the native still to see the one-line bridge.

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
the bottom row of the short window (row 55). The start of the white
line moves right as the CPU waits longer. The center of the last
picture is still dark even though the buffer already contains the
new words when inspected in blank.

| 1,536 Count | 1,984 Count | 2,560 Count |
|---|---|---|
| `RUN 2703 00000a24` | `RUN 2703 00000a2b` | `RUN 2703 00000a2f` |
| ![Starts at native column 342](screenshots/vi/port-split-1536.png) | ![Starts at native column 475](screenshots/vi/port-split-1984.png) | ![No visible change to center](screenshots/vi/port-split-2560.png) |

The following are the first bright columns within the center, using
luma above 100. Each entry includes all three stills. CTRL is 3382.
“Full” means the bright portions joined across the entire center.

| Delay | First bright | Delay | First bright |
|---:|---|---:|---|
| 320 | Full | 1792 | 417, 422 |
| 768 | Full | 1856 | 435, 440 |
| 1152 | Full | 1920 | 453, 457 |
| 1408 | Full or 311 | 1984 | 475 |
| 1536 | 342, 346 | 2048 | 493 |
| 1600 | 364 | 2176 | 528, 533 |
| 1664 | 382 | 2304 | 564, 568 |
| 1728 | 400, 404 | 2560 | None |

For this worker and aperture, estimate the column as
`0.288 × requested Count − 97`, clipped to the center. The slope
comes from 1.10935 samples per dot, four VI clocks per dot and the
nominal VI/Count ratio. The intercept is fitted. It includes the CPU
sequence before lane 3 and any delay to the sampled output. Each
interior transition from a24 through a2e was within four native
samples of this estimate. The four- or five-sample spacing between
alternatives is close to one source pixel at dx 256. It does not
identify the phase of an individual field.

The three ordinary controls (a34, a38, a3b) left the target stripe
dark. Adding KILL_WE to TEST_MODE at delays 1792 and 2176 (a48, a4d)
gave the same sets of split positions as TEST_MODE alone.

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
denotes the source origin, outside the captured picture. The single
line lands at native row 55. The first visible cell can be partial.

The [memory-service control](qualification/vi-replicate.md#vkw1-write-enable-and-cpu-service)
found peak read times of 34–37 Count ticks at H start 140 with either
KILL_WE setting, versus 17–22 with an empty vertical window.
Frozen contents alone cannot tell us whether
a fetch was requested, whether it finished or where the data went.

## A shift partway through a line

The [2717 contention experiment](vi-fetch-timing.md#contended-stopped-line-scope)
found a 32-byte lag in the final contents of both banks. On the actual
video output, **the beginning of the line stays in place and the tail
shifts right by eight source pixels**. The original pictures first differ
at native column 323 in the interior. A [second split](#what-replaces-a-missing-block) appeared
on replay.

Use row **2704**, RGBA32 always AA (`3003`), H [108,748), V [161,163),
pitch 320, dx 896, dy 0, zero offsets. Zoom into row 55 of the original
stills to see the line. The leftmost code differs intentionally.

| Register wait | 16 uncached CPU reads |
|---|---|
| `RUN 2704 00000908` | `RUN 2704 00000909` |
| ![Quiet line, field 142](screenshots/vi/pressure-quiet.png) | ![Displaced tail, field 148](screenshots/vi/pressure-loaded.png) |

The [source](../src/vi/vi_output_pressure.inc) tags each physical
word once across overlapping AA footprints. Its brightness changes
in eight-word blocks. Source pixels 16…143 encode 16 bits, low bit
first, eight pixels per bit. The word is
`0x8000 | ((parameter & 31) << 9) | field`. Use it with the USB marker
to associate a still with its field (0…299). The loaded still above
reads `9294`, field 148. Its opening was 3,991…4,021 Count ticks after
CURRENT 160. All 48 updated data words in that field were 32 bytes
behind the quiet schedule, including the previous and next row taps.
Each field has its own map taken in blank. Only the last is also
read after stopping.

Across all nine pairings of the three quiet and three loaded stills,
a least-squares fit over native columns [186,687) picked a split at
323 and a shift of 10.2 samples (0.2-sample grid). The first and last
absolute differences above 15 luma units were at 323 and 686. Luma
can stay equal across neighboring blocks, so this locates visible
divergence to capture precision. It does not time an internal request.

Eight source pixels predict `8 × 1024 / 896` = 9.14 output dots,
or 10.14 capture samples. For columns [323,687), that translation
of the quiet trace gave RMS errors of 1.42–1.65 on a 0–255 scale.
The unchanged trace gave 55.92–56.10, a half-strength blend of the
quiet and fitted traces 28.05–28.16, and black over 112. There was
no visible recovery before the right edge of the fit. At the earlier
`900` / `901` opening the traces coincided to within four luma units
in the interior. The probes have only one active line per field.

### What replaces a missing block?

The first set of pictures hid another possibility. On the replay the
short burst sometimes changed **cell 34 instead of cell 33**. Number
eight-pixel cells from source X = 0. At H start 108 their first
visible differences land at columns 333 and 323 respectively. In
both cases the tail settles one cell behind and the final lag is 32
bytes. This happens at both CPU/RCP phases. At H start 76 we saw the
same two choices at columns 298 and 288, now at the 3840 opening.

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
same brightness. That explains why the original three fields also
fit a simple shift. This is a model of the emitted brightness sequence.
We cannot observe the internal read address directly.

The long burst is a stronger test. Compare these native stills at row
55, or pass a matched pair to the [analysis tool](#analyze-a-capture).

| Phase 5 wait | 320 reads, phase 5 |
|---|---|
| `RUN 2704 00000912` | `RUN 2704 00000913` |
| ![Uninterrupted source sequence](screenshots/vi/pressure-long-quiet.png) | ![Several stale blocks in the pressure trace](screenshots/vi/pressure-long-loaded.png) |

With dx 896 the lag builds during the line. A single translated tail
leaves an RMS error above 52 even at the best shift and split in the
search. For each of six loaded stills (911 and 913), compare the mean
of five native samples at each cell center, cells 24…68, against
the corresponding quiet trace. Allow 15 luma units per cell. Keep
every cursor position consistent with the observations, starting at 24.
Repeating the preceding block cannot explain cell 34 or, if it gets
that far, cell 52. The two-block rule fits all 45 cells in every
pairing with all three quiet references per phase.

The pictures alone allow seven or eight missed advances through cell
68. If we place all eight implied by the final 256-byte lag inside
this interval, the six compatible schedules per picture have these
positions.

| Miss | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Cell | 33 or 34 | 42…44 | 47 | 52 | 56 | 59 or 60 | 64 | 68 |

The first position is determined per picture. The second and sixth
are ambiguous because consecutive source codes coincide. The fitted
positions describe these fields. They do not predict the next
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
On analog replay each loaded arm produced **both** starts, cells
33 and 34. Even the arm with no port activity showed the variation.
All three wait arms preserved the quiet interior. The paired pictures
therefore show no new class of artifact from the reads. Three stills
per arm cannot establish how often each start occurs.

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
