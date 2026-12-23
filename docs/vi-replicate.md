# Predicting the bad pixels in VI replicate mode

The band in the RGBA16 capture of [test 2703](vi-output-samples.md#rgba16-mode3-fetch-behavior) contains
**128 bytes left in the VI line buffer**. In this example the left half
came from the results menu. The right half came from the guard words
after the preceding test's image. The complete 2703 framebuffer, including
its own guards, stayed the same when we changed the band.

| 2702 with the original guards, then 2703 | 2702 with 16 changed guard words, then 2703 |
|---|---|
| ![Dark menu color and thin stripes in the center](screenshots/vi-replicate/original-guards.png) | ![Same menu color followed by a chosen sequence of colored stripes](screenshots/vi-replicate/changed-guards.png) |

To reproduce these pictures in the ordinary NTSC Accu64 ROM, highlight
**2703** in the results list, press **C-up** for Options and press **A**
on **Original guards** (left) or **Changed guards** (right). Over USB
use `RUN 2703 00000110` or `RUN 2703 00000111` respectively. Each run
constructs the preceding chart and scans a line of menu background at
the menu pitch before showing 2703. You need no particular test order.
The ordinary `00000100` profile inherits whatever ran before it.

Capture the video output during the five-second hold after
`ACCU64/1 VOSREADY`. After the matching result, save `RAW 2703`.
[Decode the packet](vi-output.md#reproducing-the-visual-experiments)
and compare `retained_words` between runs. Only words 16…31 should
change. Both complete final source snapshots should be identical
between the two runs.

Both pictures show **2703** on an original NTSC console. Coordinates below
are zero-based source pixels before horizontal magnification. The video
captures show the [native 720×240 signal with non-square pixels](vi-output-blanking.md#where-the-capture-clips).

For other geometries, see the [VI line-buffer model](vi-line-buffer.md).
It predicts the last source of each eight-byte group from the registers,
coverage and prior contents, and gives examples where the same inputs
produced several different outcomes.

## Run the regression tests

For a wider range of scanouts, [2711–2719](vi-fetch-timing.md#self-scoring-scanouts)
check scale, bank selection, skipped groups and AA neighbors using the
same diagnostic port and packet format. The table below describes the
three original controls.

On an NTSC console or emulator, select **2708**, **2709** or **2710**
from the menu, or send `RUN 2708`, `RUN 2709` or `RUN 2710` over USB.
All three run in Default. The [ROM](../src/vi/vi_replicate.c) checks
the internal state directly. A capture device is optional. A renderer
can still select or filter the wrong pixels despite a correct buffer.

Each test saves the incoming VI registers and line buffer, seeds every
group with distinct data and verifies the seed. Each pass replaces the
whole source with words tagged by pass and offset. The ROM checks field
progress, VI programming, all 5,120 source words, all 128 diagnostic
slots after scanout and restoration of the saved state. It retains the
first mismatch and counts every failed check.

Each cell below gives the first 32-bit word of a contiguous 16-word run
relative to that pass's VI origin. The columns cover consecutive quarters
of the diagnostic address space. **Keep** requires equality to the same
slots in the preceding checked snapshot, including the auxiliary byte.
The first pass compares against the seed. For a new fetch the two other
slots of each group must be `0xff` and zero with this CPU-written source.

| Test and pass | 0–31 | 32–63 | 64–95 | 96–127 |
|---|---:|---:|---:|---:|
| 2708 RGBA16, H start 127 | Keep | Keep | 0 | 16 |
| 2708 RGBA16, H start 128 | 32 | 48 | 64 | 80 |
| 2709 RGBA32, H start 63 | Keep | Keep | 0 | 16 |
| 2709 RGBA32, H start 64 | 160 | 176 | 128 | 144 |
| 2710 RGBA16, resampled chart | 4800 | 4800 | 4784 | 4784 |
| 2710 RGBA16, resampled menu geometry | 144 | Keep | 160 | Keep |
| 2710 RGBA16, replicate | Keep | Keep | 0 | 16 |

2708 and 2709 use a 608-clock window, pitch 160, X increment 256
and Y increment zero. In 2710 the chart spans 160×60 pixels, so word
4800 is the first word past its visible end. The second pass uses
pitch 320 and X increment 512. The last two passes repeat a single
source row to remove dependence on menu contents. All three passes
start at 108 with a 640-clock window.

After a single run, request `RAW` with the same ID. Decode the 3,472-byte
VLR1 packet with `python3 tools/check_vi_replicate.py raw.bin --check`.
It includes the full register and diagnostic snapshots, including
`lower_hex` and `upper_hex` in pixel byte order in the decoded JSON.
Failure arms 0–2 identify a pass, 3 the seed, 4 restored registers,
5 restored line data and 6 the pass count. In each pass, fields 0–127
are test addresses, 0x100–0x102 cover launch, wrap and source mismatch
count, 0x110 plus a register index is the VI readback, and 0x200 plus
a word index identifies the first source mismatch.
[Original-console qualification](qualification/vi-replicate.md)

## Staged writes with VI stopped and running

**2720** exercises the CPU path to VI_TEST_ADDR and VI_STAGED_DATA.
Each arm seeds all 128 slots in blank diagnostic mode (`VI_CTRL = 0x3880`)
and finishes a separate sacrificial group to give the staging latches
the same starting history. The stopped controls check that writing lanes
0 and 1, with or without lane 2, leaves the seed intact. A write to lane 3
commits the two words and reads back zero even when the value written to
lane 3 is nonzero. The 0, 1, 3 control records the auxiliary byte without
scoring a specific latch value.

The running controls use progressive NTSC, test mode clear, horizontal
start 127, X increment 256, and zero X and Y offsets. They compare a sham,
an address-only sequence, and the full transaction at CURRENT 162 on
the last active line and at CURRENT 174 in vertical blank. Both address
and store traffic occur in a single warmed assembly routine. It brackets
the CURRENT edge and records Count before the sequence and last write,
and after a VI_CTRL read that fences the CPU MMIO stream.
CURRENT must still identify the expected line. The routine closes the
control in blank at CURRENT 184–190, and the ROM checks that the stop
fence is within 45,000 Count ticks of the anchor. The ROM then records
its transition into diagnostic mode and reads both banks.

The target is the lower-bank group beginning at test address 24. The
normal fetch preserves that bank and overwrites the upper bank from the
framebuffer. The overwrite control starts with the CPU payload in
the target and changes H start to 128 before launch. This makes the
framebuffer replace the CPU payload. The ROM checks both banks outside
the observed live target, the source words, and restoration of both
banks, VI_TEST_ADDR and programmed registers. The target's running data
and auxiliary reads remain observations. A post-stop match to the CPU
payload would establish retention through the stop and diagnostic
transition. The [2703 live raster experiments](vi-output-banks.md#changing-the-last-active-line)
show the corresponding analog output with TEST_MODE off and on. They
also [isolate live reads from address writes](vi-output-banks.md#leaving-the-diagnostic-port-alone).

Run `RUN 2720` followed by `RAW 2720` to retain the VSW1 packet. The
[fixture](../src/vi/vi_staged_write.c) defines the arm order and the
[scratch routine](../src/vi/vi_staged_write_program.S) records the timing
witnesses in 32-bit Count ticks. The ROM also runs this case in Default.
[Original-console qualification for 2720](qualification/vi-replicate.md#staged-vi-writes)

### Running with TEST_MODE and KILL_WE

`RUN 2720 00000001` repeats the Default controls and expands the
RGBA16 contrast to four VI_CTRL settings. Each runs with H
[127, 735), a pitch of 160, X increment 256 and zero offsets and Y
increment. The ordinary H-start 128 control still uses the separate
prepainted overwrite geometry.

| VI_CTRL | TEST_MODE | KILL_WE |
| --- | --- | --- |
| `0x3302` | Clear | Clear |
| `0x3382` | Set | Clear |
| `0x3b02` | Clear | Set |
| `0x3b82` | Set | Set |

Each mode compares a sham, address-only traffic, lanes 0–2 and
lanes 0–3 in separate visits on CURRENT 162 and 174. Each visit
starts from the same seeded banks, sacrificial latch reset and
tagged source. Compare each write arm with the sham under the
same control word and line. The upper bank shows which source
words fetched into the observed storage. If a sham replaces the
target, use the blank visit to distinguish retention from later fetching.
Test 2841 measures [memory service under KILL_WE](vi-fetch-timing.md#vi-write-enable-control).

The sampler brackets the preceding and target CURRENT reads in
Count, waits 320 Count ticks from the upper edge stamp and checks
CURRENT again before offering stores. It brackets the lane 3 offer
and closes the transaction on an ordered VI_CTRL read. It stops in
blank at CURRENT 184–190 with a 45,000 Count deadline referenced to
the lower edge stamp. The recording separates launch control,
beam progression, ordered store completion, the stop fence and the
subsequent diagnostic transition. The guest scores the established
controls, source, restoration and available ordering witnesses. The
additional mode results and unavailable windows are diagnostics.
Post-stop CPU tags show retention through the diagnostic transition.

Default retains the 8,880-byte VSW1 version 1 export. The explicit
profile has 39 visits in a 24,944-byte VSW1 version 2 packet.
The 588-byte rows start at byte 1,232 and retain the Default layout.
The 20-byte per-visit extension starts at byte 24,164. Its five
big-endian words are programmed VI_CTRL, launch VI_CTRL readback,
launch CURRENT, launch Count, and window status. Status values 0–4
indicate a measured window, unavailable launch, unavailable edge,
missing blank stop, and a mismatched offer or control witness.
[Original-console qualification for the mode matrix](qualification/vi-replicate.md#running-write-mode-matrix)

## What was already known

* [N64brew's VI X scale errata](https://n64brew.dev/wiki/Video_Interface?oldid=5791#Errata)
  describe the RGBA16 trigger, the repeating 64 good and 64 bad pixels,
  and the workarounds. [RDK's display code](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/display.c#L423-L432)
  uses an X increment of 513 instead of 512 for the affected 320-pixel
  configuration. The separate narrow-width resampling issue in
  [libdragon #759](https://github.com/DragonMinded/libdragon/issues/759)
  is outside this experiment.
* [Angrylion r114](https://github.com/TASEmulators/angrylion-rdp/commit/7d3c139d0c297cd767585bd11fe85078e2959941)
  already modeled the glitch in 2021. The
  [format-specific trigger](https://github.com/ata4/angrylion-rdp-plus/blob/9c8b9ed3e7d7f00dff8bc872ccdd3fba1a3673fc/src/core/n64video/vi.c#L651-L655)
  includes RGBA32. Its [pixel path](https://github.com/ata4/angrylion-rdp-plus/blob/9c8b9ed3e7d7f00dff8bc872ccdd3fba1a3673fc/src/core/n64video/vi.c#L273-L279)
  wraps the live part of the row and substitutes black for the bad part.
* N64brew also describes the [diagnostic control bits](https://n64brew.dev/wiki/Video_Interface?oldid=5791#0x0440_0000_-_VI_CTRL)
  and [line-buffer read/write registers](https://n64brew.dev/wiki/Video_Interface?oldid=5791#0x0440_0038_-_VI_TEST_ADDR).

The measurements here connect those registers to the bad pixels. We found
no earlier account in the sources reviewed of the address mapping below,
the two successive partial overwrites, or a recipe for choosing the
displayed contents. Unpublished work or other implementations may have covered
these details independently.

## Pixel rule for the tested modes

With mode 3, zero initial offsets and an X increment at most 512, the
observed pattern agrees with the following model.

| Format | Affected H start | Live pixels per period, N | Retained pixels | Period |
|---|---:|---:|---:|---:|
| RGBA16 | below 128 | 64 | 64 | 128 |
| RGBA32 | below 64 | 32 | 32 | 64 |

For source coordinate `x`, take `j = x % (2*N)`. If `j < N`, use pixel
`j` of the current row. Otherwise use pixel `j-N` of the retained bytes
in the **current** format. Apply output processing such as gamma after
pixel selection. For example, in the 160-pixel 2703 chart, x = 128..159
shows the start of the row again. The barcode at the top makes the wrap
visible. At H start 108 the same chart in RGBA32 is outside the trigger.

The next four pairs cross the [documented thresholds](#what-was-already-known).
In each pair, the chart in RAM stays fixed and the retained band
disappears at the higher setting. The early starts also affect
brightness and horizontal alignment on the [capture path](vi-output-blanking.md#where-the-capture-clips).
Use the diagnostic words to distinguish retention from those effects.

## RGBA32 boundary comparisons

On NTSC, highlight **2707**, press **C-up** for Options, choose a
**Prime** entry below and press **A**. Alternatively send the USB
command above each picture. Each case sets up its own history. Capture
the [physical output](vi-output.md#reproducing-the-visual-experiments)
during the 300 fields after READY. Save `RAW 2707` after the result.
The PNGs show all 720×240 samples with non-square pixels.

The [fixture](../src/vi/vi_output_bands.inc) first scans three fields
of repeated `ff00ffe0` words as **RGBA16**, with H [128,736), pitch 160,
dx 256 and dy 0. It verifies the words in both banks. It then replaces
the source in RAM with the ordinary 2707 chart and scans it as **RGBA32**
(`VI_CTRL = 0x3303`). Any surviving word now reads as magenta. Neither
test mode nor write inhibition is enabled during display.

### Move the window by one dot

| Prime H63 dx256 | Prime H64 dx256 |
|---|---|
| `RUN 2707 00000120` | `RUN 2707 00000121` |
| ![H start 63, two magenta bands](screenshots/vi-replicate/h63.png) | ![H start 64, chart across both bands](screenshots/vi-replicate/h64.png) |

The windows are [63,703) and [64,704). Both use pitch 160 and
dx = dy = 256. Look at source X = 32…63 and 96…127. At 63 the
lower bank still holds the primer. At 64 the VI replaces it.

### Increase the X increment by one

| Prime H56 dx512 | Prime H56 dx513 |
|---|---|
| `RUN 2707 00000122` | `RUN 2707 00000123` |
| ![X increment 512, repeated magenta](screenshots/vi-replicate/dx512.png) | ![X increment 513, magenta gone](screenshots/vi-replicate/dx513.png) |

Both use H [56,680), pitch 320 and dy = 128. Each VI row now spans
two consecutive rows of the same 160×60 chart. At dx = 512, each
32-pixel magenta run starts at X = 32 modulo 64. At 513 the
[minimum start for a second fetch](vi-line-buffer.md#horizontal-selection)
drops from 64 to 32. H start 56 now qualifies.

The ROM checks the **stopped** data below against the primer or RAM.
Numbers give the first of 32 consecutive words relative to VI_ORIGIN.
Word 9600 starts the padding after the chart. The last fetch can reach
that padding even when no padding pixels appear on screen.

| Parameter | Lower bank | Upper bank |
|---|---:|---:|
| `120` | Primer | 9440 |
| `121` | 9600 | 9568 |
| `122` | Primer | 9280 |
| `123` | 9568 | 9600 |

### Choose the retained RGBA32 colors

Keep H [56,696), pitch 160 and both increments 256. Change only the
earlier three-field scan. The menu entries **Magenta H56**, **Cyan
H56** and **Red-green H56** supply words `ff00ffe0`, `00ffffe0` and
alternating runs of four `ff0000e0` then four `00ff00e0` respectively.
Each 32-word sequence appears twice, separated by the live chart.
The lower bank keeps all 32 words. The upper bank starts at word 9440.

| Magenta | Cyan | Red and green |
|---|---|---|
| `RUN 2707 00000124` | `RUN 2707 00000125` | `RUN 2707 00000126` |
| ![Two magenta bands](screenshots/vi-replicate/magenta.png) | ![Two cyan bands](screenshots/vi-replicate/cyan.png) | ![Alternating red and green stripes in both bands](screenshots/vi-replicate/red-green.png) |

## RGBA16 boundary comparisons

Select **2703** the same way and save `RAW 2703`. These four options
prime with the **Primed tags** color sequence from `00000114`.
Both passes use RGBA16 replicate (`VI_CTRL = 0x3302`). When the lower
bank survives, the 64 tagged halfwords appear at X = 64…127 and repeat
every 128 pixels.

| Tag H127 dx256 | Tag H128 dx256 |
|---|---|
| `RUN 2703 00000130` | `RUN 2703 00000131` |
| ![Color tags at H start 127](screenshots/vi-replicate/h127.png) | ![Chart at H start 128](screenshots/vi-replicate/h128.png) |

Keep the end at 748, pitch 160 and dx = dy = 256. Moving the start
from 127 to 128 enables the second fetch. The chart replaces the tags.

| Tag H108 dx512 | Tag H108 dx513 |
|---|---|
| `RUN 2703 00000132` | `RUN 2703 00000133` |
| ![Repeated color tags at 512](screenshots/vi-replicate/rgba16-dx512.png) | ![Both runs gone at 513](screenshots/vi-replicate/rgba16-dx513.png) |

Keep H [108,732), pitch 320 and dy = 128. Increasing dx from 512 to
513 drops the minimum start from 128 to 64. Both copies of the band
disappear. At 512 the two copies are 284 native samples apart, as
expected for 128 source pixels at two dots each. They agree closely
with each other, but two dots give little room to resolve each color.
Use the diagnostic readback for exact tags.

These stopped offsets count **32-bit words** from VI_ORIGIN, so the
chart ends at word 4800 exclusive.

| Parameter | Lower bank | Upper bank |
|---|---:|---:|
| `130` | Primer | 4720 |
| `131` | 4752 | 4784 |
| `132` | Primer | 4640 |
| `133` | 4800 | 4768 |

## Reading and writing the retained bytes

With scanout stopped, the probes saved VI_TEST_ADDR, set VI_CTRL to
`0x3880` (blank, TEST_MODE and KILL_WE set, pixel advance 3), selected
each address with VI_TEST_ADDR at `0x04400038` and read VI_STAGED_DATA
at `0x0440003c` twice. They restored the address and cleared the diagnostic
control before restarting VI. The images below use the same 2703 chart.

| Prime by scanning an earlier image | Write only the right half in color, the left in black |
|---|---|
| ![Eight colors in the retained band](screenshots/vi-replicate/primed.png) | ![Black and eight narrower bars written through VI test registers](screenshots/vi-replicate/direct.png) |

Choose **Primed bars** (`RUN 2703 00000112`) for the left image or
**Direct bars** (`RUN 2703 00000113`) for the right. Expect eight
eight-pixel bars starting at source X = 64 on the left. On the right,
the first 32 pixels are black and the eight four-pixel bars begin at
X = 96. The [pattern generator](../src/vi/vi_output_bands.inc) also
provides these controls through the same menu or USB interface.

| USB command | What to look for |
|---|---|
| `RUN 2703 00000114` / `00000115` | Two distinct 64-pixel sequences, one scanned and one written through the diagnostic port |
| `RUN 2703 00000116` / `00000117` | Last fetches at row 59 column 64 and row 29 column 192 respectively |
| `RUN 2703 00000118` / `00000119` | Red or green menu color on the left, blue primer on the right |
| `RUN 2703 0000011a` / `0000011b` | Gamma chart after 2707 with zero or red/green padding |
| `RUN 2703 0000011c` | Primed bars with gamma enabled |
| `RUN 2707 0000011d` | RGBA32 magenta/cyan stripes at H start 63. Export with `RAW 2707` |

For parameters `110…113` and `134…138`, capture the 300-field hold at 720×240
using limited-range Rec. 601. With NumPy and Pillow installed, run
`python3 tools/measure_vi_band.py raw.bin still.png`. The script samples
three columns around each magnified pixel center over rows 33…172 and
compares 64 RGB threshold codes with the corresponding PNG here.
An empty `changed_source_x` means the coarse colors agree. Color
conversion can move intermediate intensities across a threshold.
Use the diagnostic words to compare exact halfwords.

For each group `g = 0..15`, concatenate the two 32-bit words at
**test addresses** `4*g` and `4*g+1`, most significant byte first.
That gives 16 groups of eight bytes. Each group supplies four RGBA16
pixels or two RGBA32 pixels. Skip `4*g+2` and `4*g+3`. When we wrote
`0x42420000 | address` across the port, these two locations returned the
low byte and zero respectively. The experiment does not assign a meaning
to every bit of those locations.

For a direct write, select each of the four addresses in turn and write
VI_STAGED_DATA at each one. Supply the two packed words, the auxiliary
byte, then zero. **The last write matters.** Writing only the two data
words left all 32 old words in place. Adding only the auxiliary write
also left the group unchanged. Including the fourth write committed
the data, even in a probe that omitted the auxiliary write. Use all
four to define the whole group. After that correction, an independently
tagged sequence matched all 32 words both immediately and after scanout,
and all 64 colors appeared in order in both physical captures.

The lower 64 test addresses were identical before and after 300 held
fields in all 15 RGBA16 diagnostic cases. The upper 64 contained the
first 64 pixels of the last live row after 2703. Writing distinct colors
into the two halves before launch showed which half survived. At H start
63 in RGBA32, alternating groups of magenta and cyan in the lower half
appeared twice, with a live region between them. The
[solid and striped primers](#choose-the-retained-rgba32-colors) give
the same bank order without using the port to write the colors.

### Which lanes commit the group?

On **2703**, compare **All lanes**, **Lane masks 0-3** and **Lane
masks 3-0**. Each option writes a known starting pattern with VI
stopped, then offers distinct tags in increasing group order. After
reading the result it starts the ordinary chart at H [108,748).
Look at the four successive 16-pixel sections of the center band.

| All lanes | Ascending masks | Descending masks |
|---|---|---|
| `RUN 2703 00000136` | `RUN 2703 00000137` | `RUN 2703 00000138` |
| ![New tags across the band](screenshots/vi-replicate/lanes-full.png) | ![Dark left half and new right tags](screenshots/vi-replicate/lanes-ascending.png) | ![New left tags and retained right tags](screenshots/vi-replicate/lanes-descending.png) |

All three write lanes 0 and 1. Mask bit 0 adds lane 2 (`0x50 + g`).
Bit 1 adds lane 3 (zero). The full case uses mask 3 everywhere.
The others use masks 0, 1, 2, 3 or 3, 2, 1, 0 in four-group runs.

| Mask | Lanes written | Data words after the offer | Auxiliary byte |
|---:|---|---|---|
| 0 | 0, 1 | Old | Old |
| 1 | 0, 1, 2 | Old | Old |
| 2 | 0, 1, 3 | New | Last staged lane 2 |
| 3 | 0, 1, 2, 3 | New | New |

**The right half of the descending case still shows the ascending
tags.** Each option reconstructs the menu color on the left.
On the right it seeds red and green for the full case, the full case's
tags for ascending, and the ascending result for descending. The ROM
checks the seed, immediate readback and stopped result. Compare addresses
32…63 of `banks.prepared` between the last two packets. Mask 2 commits
`0x57` in groups 8…11 going up and `0x53` in groups 4…7 going down.
In the first case the byte comes from group 7 even though that group's
own data never committed. The pictures alone cannot show this.

### Choosing the band without diagnostic writes

1. Set up RGBA16 mode 3 with pitch 160, H window [128,736), V window
   [37,511), X increment 256, Y increment 0 and both offsets zero.
   Set the desired colors at halfwords 64..127 relative to VI_ORIGIN.
   Provide padding for fetches past the visible row.
2. Display that line for three fields. Stop scanout and overwrite the
   same memory with the 160×60 chart. Keep other displays off between
   the two images.
3. Start the chart in mode 3 with H window [108,748), V window [37,511)
   and both increments 256. The earlier 64 colors fill x = 64..127
   down the image. A new eight-color sequence predicted from those
   halfwords matched all 64 positions in each of two captures.

Both starts used a field with an empty vertical window before enabling
the picture. The prime's last fetches matter. With the same horizontal
window and a Y increment of 256, the retained run began at halfword
9,504, or row 59 column 64. At X increment 512, pitch 320 and Y increment
128 it began at 9,472, or row 29 column 192. A model that always copies
columns 64..127 of the previous image will fail.

## Solid guard replacements

Choose **Green guards** or **Magenta guards** on **2703**. Only the
first 16 words beyond the preceding 2702 chart change, to `07c107c1`
or `f83ff83f`. The menu still replaces X = 64…95 with its background
color. The solid strip at X = 96…127 follows the padding.

| Green guards | Magenta guards |
|---|---|
| `RUN 2703 00000134` | `RUN 2703 00000135` |
| ![Dark menu color then green](screenshots/vi-replicate/green-guards.png) | ![Dark menu color then magenta](screenshots/vi-replicate/magenta-guards.png) |

## How the preceding scanout changes the stripes

Run [the two 2703 profiles](vi-output-samples.md#rgba16-mode3-fetch-behavior)
after 2702. The menu and 2703 leave the guard stripes in the right
half. The alternative primer in `0000011a` uses 2707. Each column
below describes 64 bytes read back through the diagnostic port.

| After | Addresses 0..31 | Addresses 32..63 |
|---|---|---|
| 2702, RGBA16 resample | First 16 guard words | Same 16 words |
| Menu, 320×240 resample | 32 copies of RGBA16 `0x0889` | Guards preserved |
| 2703, RGBA16 replicate | Menu background | Guards preserved |
| 2707, RGBA32 replicate at H start 108 | First 16 RGBA32 guard words | Zeros |
| Menu, then 2703 with gamma after 2707 | Menu background | Zeros |

To predict the stripes, take words **4816..4831** from either complete
2702 VOS1 source snapshot. There are 16 prefix words and 4,800 visible
words before them. Split each guard word into high then low halfwords.
The first two words, `0x0effa382` and `0x0ffea282`, give the first four
stripe colors at X = 96..99. Replacing only these 16 words in 2702
changed the corresponding 32 colors in 2703. All 9,632 source words of
2703 stayed the same. A blue primer followed by a red or green line
at the menu's horizontal settings changed only the left half.

Compare `RUN 2703 0000011a` and `RUN 2703 0000011b` with gamma enabled.
The zero-padded 2707 leaves the right half black. Putting eight copies
of `0xf801f801` followed by eight of `0x07c107c1` immediately after
its 16 guard words turns that strip red and green. Both visible
framebuffers and their guards stay unchanged. Keep fetch padding
inside owned memory when reproducing this experiment.

The ROM checks framebuffer and machine state. The diagnostic dumps
and physical captures on this NTSC N64 with Expansion Pak do not
establish the internal timing fault, power-on contents or behavior
at arbitrary scale, offset, interlace or region settings.
