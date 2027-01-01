# RDP command interface

[Texture and TMEM qualification](qualification/rdp-texture.md) ·
[Raster and framebuffer qualification](qualification/rdp-raster.md) ·
[Command fetch and completion qualification](qualification/rdp-commands.md) ·
[Graphics scheduling qualification](qualification/graphics-scheduling.md)

The [RDP tests](../src/rdp/rdp.c) use empty ranges and synthetic commands to
check the Display Processor Command (DPC) registers and interrupt line.
Per-pixel coverage and command FIFO timing require other tests.

The low `DPC_STATUS` read bits are `XBUS_DMEM_DMA=0x01`, `FREEZE=0x02`
and `FLUSH=0x04`. The range tests also read `START_GCLK=0x08`,
`PIPE_BUSY=0x20`, `CMD_BUSY=0x40`, `CBUF_READY=0x80`,
`DMA_BUSY=0x100`, `END_VALID=0x200` and `START_VALID=0x400`.
MI.DP is bit `0x20` in `MI_INTR`. The CPU clears it through
`MI_MODE` with command `0x800`.

## Manual RDP tests

In the default build, `ALL` and `FAST` report 44 manual tests as
`SKIPPED` with reason `0x00040000`. A stalled RDP can stay blocked after
Accu64 returns to its menu, affecting later graphics tests and subsequent
batches.

- **306** deliberately stalls the original N64's RDP with a covered COPY16
  triangle. [Triangle stall](#covered-copy-triangle-and-fullsync-stall)
- **307–308** are COPY32 rectangle controls that complete on the original N64
  and can leave the RDP blocked on emulators. [Rectangle controls](#standalone-copy32-rectangle-and-fresh-start)
- **1102, 1103 and 1105** are COPY16 opcode `0D` tests. The controls in
  1102 complete on the original N64. The arms in 1103 and 1105 stall.
  [Opcode tests](#copy16-opcode-0d-and-edge-step)
- **1107** recreates the steep Z-off stall to test queued RSP IMEM DMA across HALT
  while the RDP is blocked. [RSP DMA test](rsp.md#queued-wrapping-imem-dma-across-halt)
- **1110–1111** test the steep Z-off stall and verify its first-row output
  with two TMEM tag patterns. [Tagged tests](#tagged-tmem-holdout-for-the-steep-copy16-triangle)
- **1113–1114** test clipped and covered RGBA32 COPY triangles.
  [Coverage tests](#rgba32-copy-triangle-coverage)
- **1115–1118** vary the setup and operands of the steep COPY16 triangle.
  [Decoder controls](#copy16-opcode-0d-decoder-controls)
- **1119–1120** test forward and reversed-S multi-row palette loads.
  [Palette tests](#multi-row-loadtlut-and-fullsync)
- **1121–1123 and 1148–1150** test how LoadBlock affects a subsequent LoadTile.
  [LoadBlock history](#loadblock-history-before-loadtile)
- **1124** tests deferred FullSync with an unread FIFO tail.
  [Deferred FullSync](#deferred-fullsync-with-an-unread-fifo-tail)
- **1127** tests mapped triangle fetch during FREEZE and an END-only restart.
  [Partial triangle fetch](#mapped-triangle-fetch-during-freeze)
- **1109** tests frozen and blocked COPY16 ranges with pending START and END.
  [Frozen ranges](#frozen-and-blocked-copy16-ranges-with-pending-start-and-end)
- **1320–1330** run the eleven I4 FillRect/scissor and RGBA16 control variants
  in cartridge variant order. Use `RAW <id>` for the scissor checker.
  [FillRect probes](#i4-fillrect-and-vertical-scissor-bounds)
- **1331–1338** run the eight RGBA4 FILL triangle and control variants
  in cartridge variant order. Use `RAW <id>` for the triangle checker.
  [FILL triangles](#rgba4-fill-triangle-writeback-and-fetch-backpressure)

Select a row with A or send `RUN <id>` over USB. On the original N64, run
each stalling case last on a fresh boot and power-cycle before running
more graphics tests. Clearing `FREEZE` and pulsing `DPC_FLUSH` each
failed to recover the 1104 stall in hardware trials. Reset-button
recovery remains untested.
[FREEZE trial](qualification/rdp-commands.md#frozen-and-blocked-copy16-ranges) ·
[FLUSH trial](qualification/rdp-commands.md#dpc-flush-after-a-copy16-stall)

## START, END and FullSync

IDs 300–304 compare an empty range, a direct FullSync, an empty range
after FullSync, a second FullSync, and an eight-byte NOP range after
FullSync. The last three prime with their own FullSync. START alone
asserts `START_VALID`. END admits the range and CURRENT reaches that
END, including the empty case where START and END are equal. Empty
and NOP ranges settle at status `0x0a8` with the graphics clock
running and no MI.DP. FullSync settles at `0x080` and raises MI.DP.
The earlier `dpc-start-gclk-n64-01` cartridge measured all five cases.
Accu64 compares settled states and interrupt ordering so the check
allows for different CPU polling instruction placement.

| Failure bit | Meaning |
| --- | --- |
| 0 | START failed to latch |
| 1 | CURRENT failed to reach END with both valid latches cleared |
| 2 | FullSync did not raise MI.DP within the wait |
| 3 | Settled DPC_STATUS differed |
| 4 | Final MI.DP differed from the command's expected interrupt state |
| 5 | MI.DP stayed pending after acknowledgement |

The main operation uses bits 0–5. When the case primes with FullSync,
its prelude uses the same bitmap shifted left eight bits. An exact
match has a zero word.

### Empty successors during an active draw

EPS1 (#2483) offers a separate mapped START and END while a generated
RGBA16 list is fetching, after the old CURRENT reaches END with the
pipe still busy, and after an idle FullSync control. SP is halted and
VI is parked. The two rectangles use the same color and render state.
A NOP gap between the rectangles gives the active-fetch gate time to
open after the first draw command. An uncached read of the last filled
word supplies an independent raster witness for the terminal-CURRENT gate.
The pixel visitor reads it once at the scheduled cut and again after
the first accepted CURRENT.

Empty START=END pairs are offered below and above the old list. A one-qword
NOP successor controls actual command fetch. The independent CURRENT,
STATUS, END, MI.DP and pixel visitors record the old gate and both new
store brackets. The full sweep uses reciprocal visits at nominal ages
0, 32, 128, 512, 1,536 and 3,072 Count from the second store's return.
The immediate CURRENT visitors of empty arms issue a
second empty pair once the first CURRENT moves to its new address.
Each empty entry holds a FullSync sentinel that would raise MI.DP if
executed. After acceptance, the test waits for the last old pixel and
checks the full output and both color guards. A forward END extension
then exposes one sentinel. The test checks the pending latch, its ACK,
and the drained state. All lists and NOP padding live in the reserved
scratch arena.

[SGI RSP Programmer's Guide, Controlling the RDP](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=100) ·
[Nintendo Programming Manual, RDP synchronization](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-02.html)

```sh
# USB: RUN 2483 00000001, then RAW 2483
python3 -B tools/scope_mailbox.py select accu64.z64 eps1.z64 2483 1
python3 -B tools/check_rdp_empty_successor.py cold-a/raw.bin cold-b/raw.bin
```

[Console qualification](qualification/rdp-commands.md#empty-successor-acceptance-during-an-rdp-draw)

### Late FullSync after an acknowledged list

ID 1406 drains and acknowledges
a one-qword FullSync primer before each measured mapped range.
The short range draws one fill rectangle. The longer range
combines 24 patterned 2 KiB RGBA16 LoadBlocks, fill rectangles,
sync commands, and NOP padding. Each range is offered with one
END write. Its paired arms change one opcode bit in the last
qword, selecting FullSync or TileSync. The checker compares the
prefix hashes and the matched extents.

After the primer ACK, version 3 brackets a rising RI BANK edge
and schedules the measured END at age 512 Count. The observer
checks the actual END opening and retains the original timing
bands. RI polling finishes before the measured offer.

The warmed, fixed-address observer offers END and records an
early CURRENT, END, STATUS, MI, SP and TMEM sample. It keeps the
last negative terminal-CURRENT and raw MI.DP timestamps in registers.
The first positive samples close the two brackets and capture the
corresponding register snapshots in preloaded result slots.
Both tails are observed for 80 ms after END before ACK. FullSync
retains its first raw IRQ sample and the settled sample. TileSync
must keep raw MI.DP clear throughout the hold.

After that observation and ACK, a separate END-only extension
offers a recovery FullSync, checks its fresh IRQ and ACK, and
verifies the complete framebuffer and source. SP is halted, AI
is idle, and scanout is stopped during measurement. The fixture
uses its own command and data buffers.

```sh
# USB commands on accu64.z64: RUN 1406, then RAW 1406
python3 tools/check_rdp_late_fullsync.py report.bin --summary --json measurements.json \
  --timing-reference tests/rdp_late_fullsync/timing-reference-v2.json
```

The drained STATUS check scores FullSync `080` and TileSync `0A8`
at 80 ms. The first raw IRQ poll reads STATUS before MI. It can
straddle publication and retain the earlier STATUS value.
The IRQ timing check compares each FullSync bracket to the cold
console range separately for each list. JSON includes both
grades, signed END-to-IRQ deviations and the terminal
CURRENT-to-IRQ interval. For version 1 packets, the original
`timing-reference.json` applies and FullSync's settled sample
is taken at completion.
[Console qualification](qualification/rdp-commands.md#late-fullsync-after-an-acknowledged-list)

### I4 FillRect and vertical scissor bounds

The standalone `fill4-*.z64` cartridges use the same authored
FillRect and horizontal scissor. In the four I4 comparisons, the
top is 20 quarter pixels and the bottom is 8, 19, 20 or 36.
The fill enables Z compare and framebuffer image read in each.
The ordered RGBA16 control uses valid fill modes and checks all
expected pixels. A separate covered I4 control enables only
framebuffer image read in fill cycle.

Each case acknowledges a legal primer FullSync before
offering the tested range. The guest records terminal CURRENT,
the first fresh raw MI.DP, and STATUS up to 80 ms after END.
If the interrupt arrives, it acknowledges it and offers a fresh
legal marker. The report checks both framebuffer skirts, depth
guards, changed words and the successor's pixels and IRQ.
Run each stalling arm on a fresh boot. For the inverted case, send
`RUN 1320` and then `RAW 1320`.

```sh
python3 tools/check_rdp_fill4_scissor.py report.bin --json measurements.json \
  --reference tests/rdp_fill4_scissor/reference.json
```

Other variants are `quarter`, `equal`, `ordered`, `rgba16`
and `unsupported`. The checker scores target raw MI.DP, successor raw MI.DP
and successor marker pixel errors as separate fields. It also checks
terminal state and framebuffer witnesses. Count brackets remain
observations.
[Console qualification](qualification/rdp-raster.md#i4-fillrect-and-vertical-scissor-bounds)

#### Horizontal clipping and one covered row

The three `coverage-*` variants all use I4 FILL with image read
and the same rectangle at X 8–27 and Y 3–11. The ordered control
uses scissor words `ED010014 000F0024`. `coverage-x-empty`
moves only the left edge to X 28 (`ED070014`).
`coverage-one-row` lowers only the bottom edge to Y 6
(`000F0018`), leaving row 5 covered.

Build each with the command above and its corresponding `VARIANT`.
The guest keeps the 80 ms hold and fresh successor FullSync check.
It exports the actual scissor words and FNV-1a hashes of target color,
depth, successor color and guards after the hold and after the
successor stage. Hashes use big-endian framebuffer bytes. The same
checker recognizes both packet formats and scores against the
matching variant.
[Console qualification](qualification/rdp-raster.md#i4-fillrect-horizontal-clip-and-single-row)

#### Two covered rows

`coverage-two-rows` extends only the one-row scissor's bottom
edge to Y 7 (`000F001C`). It covers X 8–27 on rows 5 and 6.
`coverage-two-rows-half` moves the right scissor edge to X 18
(`0004801C`), so X 8–17 are covered on both rows. The latter
arm covers the same 20 pixels by count as the one-row control.

Both cartridges keep the authored rectangle, I4 image-read mode
`0x40`, the 80 ms hold, independent IRQs and the marker, depth
and guard checks. Build with the same `VARIANT` selector and
verify against the existing scissor reference file.
[Console qualification](qualification/rdp-raster.md#i4-fillrect-two-row-width-controls)

### Wrapped low-RDRAM FullSync

ID 305 primes a private ordinary FullSync, observes raw MI.DP
and acknowledges it before launching a resident SP loop. The CPU
then admits the 24-bit range `FFFFF8→000240` while DPC is frozen.
It offers a separate START and tries a different START before
unfreezing. The first pending address must survive until the CPU
explicitly grants END for it after scoring the wrapped range.

The wrapped list has low-RDRAM NOP padding and an authored fill
into a private four-pixel target. The last in-range word pair is
`A9AB5C21 56A1BC23` or `80AB5C21 56A1BC23`. The low six opcode
bits select FullSync or NOP and all other bits match. Both paths
must reach the bounded END and paint the target with its guard
intact. The FullSync path must assert a fresh MI.DP with SP running.
The NOP observation window leaves MI.DP clear. The test records
raw CPU snapshots and a Count bracket for the first observed
second DP. The final FullSync in the private pending range occurs
after measurement and drains the graphics pipe for cleanup.

The CPU masks interrupts, saves the low region below its text,
stages the commands through KSEG1, and verifies restoration of
the original bytes before restoring CPU interrupts. The offered
range includes one upper-address word before the staged low bytes.
SP_PC is retained as a raw observation. SP_STATUS and raw MI.SP
score the running-task condition.

### Covered COPY triangle and FullSync stall

ID 306 uses private command, texture, color and depth buffers. It
primes each arm by drawing two marker pixels and verifying a fresh
FullSync immediately before the primitive. The CPU acknowledges
MI.DP, resets the markers, and replays the setup with a NOP in
place of that FullSync. The offered END now includes the primitive,
an independent fill into a third marker pixel and a trailing
FullSync.

The arms use a COPY16 texture rectangle, a one-cycle RGBA16
triangle, a zero-span COPY16 triangle and a covered COPY16
triangle. The triangle is a right-major shaded, textured and
Z-buffered command covering two eight-pixel rows with depth
comparison enabled. The one-cycle control changes the cycle mode.
The zero-span control collapses the triangle's Y coordinates.
All three controls reach END, paint the third marker and raise
fresh MI.DP.

The covered COPY16 arm reaches END with status `0x0E0` and no
raw MI.DP at both 100 ms and one second. Both initial marker pixels
and a changed triangle sample are visible. The third marker stays
untouched. CURRENT reaching END establishes command fetch progress,
while the markers and MI.DP separately witness raster work and
FullSync retirement. This is a synthetic short-list reduction.
The longer captured game range also stalled, with an earlier
fetch cursor and different status.

This test runs by individual selection only. Use `RUN 306` or
select the row and press A. Run it last and cold-restart afterward.
Both automatic batch modes report skip reason `0x00040000`.
The guest stops at the first failing arm because the graphics
pipeline may still be blocked.

### RGBA32 COPY triangle coverage

Select #1113 for the covered one-cycle control followed by the clipped
COPY arm. Select #1114 to run the covered COPY arm independently. Both
COPY arms use the same private RGBA32 framebuffer, texture, steep opcode
0F triangle, bare COPY modes and FullSync tail. The texture setup uses an
RGBA16 LoadBlock with TLUT disabled. Changing only the scissor's
top from 0 to 2 pixels clips both triangle rows. The one-cycle control
keeps the same scissor and geometry as the covered COPY arm and changes
only the cycle type. Its coverage mask can leave those pixels untouched. The healthy
RGBA32 COPY rectangle cases remain available as #307 and #308.

Each arm submits and acknowledges a primer FullSync. The test then
observes terminal CURRENT and raw MI.DP independently, checks the
following marker, and records both candidate output rows. It verifies
the surrounding framebuffer and guards. The covered COPY case samples
at 100 ms and one second. Run these cases explicitly after a cold boot,
with #1114 last if running both. The covered COPY arm leaves the RDP
stalled on the original console.
[Qualification](qualification/rdp-raster.md#rgba32-copy-triangle-coverage)

### Standalone COPY32 rectangle and fresh START

IDs 307 and 308 use the same COPY cycle and RGBA32 target format
as the earlier #306 rectangle calibration. A primer paints a
marker and finishes with FullSync. After acknowledging it, the
guest replays the setup with a NOP in place of the primer's
FullSync, then submits a texture rectangle, an independent
marker and a trailing FullSync.

The target uses a private, aligned RGBA32 framebuffer. ID 307
starts the rectangle at x=0 with a uniform RGBA16 tile.
ID 308 starts at x=2 with a patterned RGBA16 tile. The test
compares the exact observed write footprint on row 2. Both
use `18181818` as the initial word.

| ID | Changed words on row 2 | Required packed value |
| --- | --- | --- |
| 307 | x=0 and x=1 | |
| 308 | x=2–5 | `42C6A55A` at x=3 |

The remaining copied words vary across original-console captures
and are retained in the raw report. All samples
outside the footprint, including the word before the row and the
first word of the following row, retain the initial value. The
guest records the copied words, first marker, raw MI.DP and
DPC CURRENT independently. After acknowledging the rectangle
range's FullSync, it writes a distinct START and samples the
pending latch and current cursor before granting END. A second
marker, a new raw MI.DP and terminal CURRENT witness completion
of that range. The guest attempts this range even if the copy
words were wrong, once the rectangle range has reached END and
its raw DP has been observed and acknowledged.

The result bits report primer failure (0), initial pixel prefill
(1), rectangle bytes (2), first FullSync or settled cursors (3),
following marker (4), fresh START (5), fresh FullSync or settled
cursors (6), and fresh marker or pixel preservation (7).
Run each control individually with `RUN 307`, `RUN 308` or
the menu. A stalled emulator may require a fresh boot between
runs. ID 306 scores the independent covered-triangle stall.
[Raw report format](results.md#text)

### COPY rectangle footprint and packing

`RUN 308 00000004` selects COPY32 and `RUN 308 00000008`
selects the matched COPY16 control. A cold mailbox can select either
profile directly. Use separate boots for the covered-triangle stall
and the rectangle profiles. Each rectangle scope visits all four
starting X residues, all four lengths, and both #307/#308 textures
in forward and reverse order.

Every visit first uploads a zero-filled 4 KiB image to give TMEM
known contents. The upload is drained and acknowledged before the
original primer and measured ranges. The scissor, color base,
RGBA16 source tile, and command slots are shared across profiles.
Only the destination format, horizontal rectangle extent, and
selected texels change. VI scanout is stopped after an empty field.

The profile checks the following COPY32 word masks relative to the
start of framebuffer row 2. Bit zero corresponds to X=0.

| X mod 4 | 1 pixel | 2 pixels | 4 pixels | 8 pixels |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 01 | 03 | 03 | 03 |
| 1 | 02 | 00 | 06 | 0E |
| 2 | 04 | 0C | 0C | 3C |
| 3 | 08 | 18 | 18 | 38 |

The patterned eight-pixel visit at X=2 also requires raw word
`42C6A55A` at X=3. The other COPY32 packed words remain raw
observations. The COPY16 profile checks each requested halfword
against the corresponding source texel and checks both adjacent
halves. Each profile retains the first 16 destination words, the
words immediately outside the row, all four marker words, the
raw DP bracket and its ACK. The fresh START snapshot precedes
the fresh END. A second FullSync confirms continuation.
[Cold console qualification](qualification/rdp-raster.md#copy-rectangle-footprint-and-packing)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 copy32.z64 308 00000004
python3 -B tools/scope_mailbox.py select accu64.z64 copy16.z64 308 00000008
python3 -B tools/check_rdp_copy_rect.py raw.bin --check --reference other-boot.bin
```

### Queued START and END behind a wrapped range

ID 309 arms a new high range while a 24-bit wrapped range owns
the fetch cursor. Both lists fit in the staged page below CPU
text. The higher range lies beyond the low range's END so an
emulator treating the new END as an extension still encounters
only authored commands. The CPU saves the low page, disables
CPU interrupt dispatch, and verifies memory restoration after
the lists finish.

Each arm raises and acknowledges a prior raw MI.DP. A resident
RSP program then executes BREAK with INTR_BREAK enabled. The
CPU checks the completion PC, HALT, BROKE, and raw MI.SP before
acknowledging SP independently. It freezes the RDP,
offers the wrapped range and samples its CURRENT before writing
the later START and, in two arms, its END. Both writes have
Count brackets and separate raw register snapshots.

The arms are FullSync with START+END, a masked NOP with
START+END, and FullSync with START only. The high list contains
a separate fill marker and a NOP. An additional FullSync lies
outside that offered END. The low range's FullSync or NOP
selects whether raw MI.DP asserts in the 4,096-Count observation
window after unfreeze. The trace preserves raw interrupt, ACK and settled DPC
snapshots separately. After scoring those samples, the CPU
grants the high FullSync for cleanup and checks the final
high marker and cursor.

On the qualified schedule, either low FullSync holds the low
CURRENT through the raw DP, ACK and terminal samples. The
START+END arm keeps both valid flags, and the START-only arm
keeps START_VALID. The high marker stays untouched in both.
The NOP arm issues no low DP and drains the queued range and
paints its high marker. The checks bound CURRENT within the
authored low range while the flags are pending. The result packs
one byte per arm. That byte scores the prior DP (bit 0), SP
notification (1), queued writes (2), low DP and ACK (3), low
marker and guards (4), cleanup drain (5), high marker and IRQ
(6), and terminal cursor and flags (7). Bit 24 records any
low-page restoration mismatch.
[Raw report format](results.md#text)

The START-only arm is a device-level control for the
`us-r8-y79-r22-lwu-0100-six-vi-01` observation. That game receipt
records a second kernel DP at +477,568 Count with audio active,
the graphics task pointer zero, and post-ACK SP_STATUS `4C41`.
Its freeze tuple was `7D0000/000030/0006E0/540`. The comparison
is observational. In #309 the SP reached HALT by an acknowledged
BREAK, and the test uses an authored FullSync and matched NOP.
CURRENT, the low fill marker and the raw DP/ACK samples provide
the command-progress and delivery witnesses for the synthetic range.
[Qualification](qualification/rdp-commands.md#queued-start-and-end-behind-a-wrapped-range)

## Paired status commands

IDs 310–343 issue CPU MMIO writes and IDs 344–377 issue RSP `MTC0`
writes, with the same 34 inputs each. The CPU or RSP starts with a
selected three-bit status pattern and writes each paired command.
For a status bit, the clear/set pair `01` clears it, `10` sets it,
and both `00` and `11` retain its previous value. The clear/set pairs
occupy command bits 1:0 for XBUS, 3:2 for FREEZE and 5:4 for FLUSH.
A write of `0x3f` holds all three. `0x5b` holds XBUS, sets FREEZE
and clears FLUSH. The matrix scores those three flags and confirms
CURRENT did not move. The physical `dpc-status-pairs-n64-01` packet
contains all 68 arms.

These results compare packed observed and expected words. To locate
a difference, compare the three-bit samples in the two words.

| Bits | Sample |
| --- | --- |
| 20:18 | RSP status before command, zero in CPU cases |
| 17:15 | RSP status after command, zero in CPU cases |
| 14:12 | CPU status after clearing all three flags |
| 11:9 | CPU status after setting the starting pattern |
| 8:6 | CPU status after the command |
| 5:3 | CPU status after an additional 128 CP0 Count |
| 0 | CURRENT changed during the command |

Each three-bit sample is the actual XBUS/FREEZE/FLUSH value. A
difference confined to bits 17:15 points to the RSP's immediate
readback. `0x80000000` indicates that the RSP helper did not complete
with the expected BREAK and PC.

Both families skip with reason 1 if the DPC is busy or has a pending
DP interrupt. An RSP writer also requires a halted, idle SP with no
pending SP interrupt. Cleanup restores the device masks and control
flags and acknowledges test-owned interrupts. The command range tests
leave the completed DPC cursor in place.

## RDP fetch backlog across paced END extensions

ID 1135 submits a clean-room RDRAM list with FREEZE clear, the SP
halted, scanout disabled, and no AI transfer. An untimed fill
initializes the color and depth surfaces and acknowledges its
own FullSync. The timed list opens with PipeSync and contains
64 shaded, textured, Z-enabled triangles and 16 texture uploads.
Two disjoint footprints use different constant textures and
descending depth. There is one timed FullSync after the last draw.

The paced arm writes START once, offers the prologue, extends
END every 8,192 Count for 16 groups of complete commands, then
extends it once more to expose FullSync. The bulk arm submits
the same bytes with a single END write. The paced NOP arm uses
the same schedule with only PipeSync, 16 NOPs and FullSync.
The six runs use forward and reverse arm order.

The guest samples END, CURRENT, STATUS and raw MI before and
after each offer. It also brackets terminal CURRENT and the
first raw MI.DP independently. The paced triangle arm requires
unread work at multiple intermediate offers and on both sides
of the final END write, with raw MI.DP still clear. The NOP arm
requires fetch to catch up before each extension. Every run
checks terminal cursors, DP acknowledgement and framebuffer
guards. The draw arms also check known interior color and depth
values and compare full surface hashes between schedules.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rdp-commands.md#rdp-fetch-backlog-across-paced-end-extensions)

### Opaque RGBA16 width and END cadence

The fixture crosses `24×16`, `48×8` and `48×16`
footprints with near and far depth clears and four image-read and Z
mode combinations. The first two geometries hold pixel count fixed.
The first and third hold span count fixed. Scanout is disabled and
the RSP is halted. An untimed priming range clears the surfaces,
uploads a constant texture and drains before the timed offers.

Each arm has twelve END writes at either 8,192 or 16,384 Count
intervals, four opaque textured triangles per offer, and a trailing
FullSync. The 48 arms run forward and then in reverse. Cursor cuts
start 512 Count after offers 0, 3, 6 and 9. The guest keeps the
actual END-write apertures, four CURRENT/END/raw MI samples, and
separate terminal CURRENT and raw MI.DP read brackets.

The ROM checks the full color and depth hashes and three
outside guard words. The decoder reports signed interval differences
for image-read on versus off, with and without Z, plus their
interaction and the slow width contrast. It retains final END to
terminal CURRENT, final END to raw MI.DP, and the CURRENT to DP
tail as independent measurements. The ROM timing check uses the
resolved hardware directions and the matched slow-cadence cursor
control.

```sh
# USB commands on accu64.z64: RUN 1451, then RAW 1451
python3 -B tools/check_rdp_opaque_width_cadence.py report.bin --check-timing
```

The binary USB report is 24,592 bytes and is also available at
physical `100000` after the `OWC1` header appears.
[Console qualification](qualification/rdp-raster.md#opaque-rgba16-width-and-end-cadence)

#### Framebuffer word alignment companion

The companion uses the same `24×16` far-clear workload with Z compare
and update clear. Each span covers 24 RGBA16 pixels. Translating its
left edge from X=8 to X=10 changes the number of aligned 64-bit words
intersected by each span from six to seven. Image read is toggled at
both placements. The command slots, color and Z bases, stride, texture,
and 16,384-Count END cadence are shared.

Each boot records eight reciprocal visits to the four arms. Scanout
stays disabled, and every first offer uses the same CP0 Count phase
modulo 16,384. The packet keeps the actual END apertures, VI state,
terminal CURRENT, raw MI.DP and their tail. The ROM checks both
384-pixel footprints, the full translated color hash, clear depth,
and the left, right and below guard words. The decoder reports the signed
translation in each image-read mode and their difference. The timing
check uses the observed positive translation in both modes at CURRENT
and MI.DP.

```sh
# USB commands on accu64.z64: RUN 1452, then RAW 1452
python3 -B tools/check_rdp_opaque_width_cadence.py report.bin --check-timing
```

The 9,104-byte report is available by USB or at physical `100000`
after the `OWA2` header appears.
[Console qualification](qualification/rdp-raster.md#opaque-rgba16-framebuffer-word-alignment)

### CPU work at paced END deadlines

ID 1153 submits the same 64 textured, shaded and depth-tested
triangles, sixteen texture loads, and single FullSync as the
authored #1135 draw. It divides the 11,952-byte list into a
40-byte prologue, 24-byte extensions and the final remainder.
The first slot follows a common 2,048-Count lead-in. The
next slot follows 1,024 Count later and the remaining slots
are 384 Count apart. All 498 slots use the same list,
surfaces and Count landmarks, with scanout blank,
AI idle and the SP halted.

- Bulk MI offers the full list at slot zero and polls raw MI.DP
  between common landmarks.
- Cached shadow offers the full list at slot zero and reads
  the cached END/deadline pair at each scheduled slot. It
  executes the wait, Count brackets and SYNC without the
  later END stores.
- Paced reads that same schedule and writes every END.
- Register shadow replaces the two cached reads per slot with
  register induction, including the same final remainder.
- Bulk sparse offers the full list at slot zero and waits on
  Count between the common samples. The two bulk arms visit
  only the sampling slots.

Every batch and targeted run executes both orders. The guest
retains the actual issue bracket and the joint END, CURRENT,
STATUS and MI samples before and after slot 0, slot 1, each
64th slot, and the final slot. The slot loop inlines its deadline
waits and register samples so fetching helpers cannot evict the
code that issues END. Independent terminal CURRENT
and first raw MI.DP brackets continue through a common dense
poll after the final slot. An edge first seen in a sparse
sample retains the corresponding wider aperture. The test
also checks the schedule proof, write counts, final cursor
and DP ACK, surface hashes, interior color and depth, and
guard words. Separate result bits check terminal CURRENT
and raw DP timing relative to the actual first END bracket.

The CPU lookup and issue totals are sums of measured Count
brackets. They include the Count and observer instructions.
The lookup bracket covers table reads or register induction.
The issue bracket excludes waiting for the deadline and
includes SYNC and any END store. The signed CURRENT and DP
contrasts use a shared launch origin in each arm. These
device contrasts include the effects of CPU activity and
sampling on RDP work. The active trial at `80276000`, schedule stack at
`80276c00–80276fff` and table at `80277000` use disjoint VR4300
data-cache indices in the fixed test buffer. The scheduler switches
to this stack for the slot loop and restores the caller's stack before
settling the device. The guest copies the completed trace to retained
storage.
[Raw report format](results.md#text) ·
[Console qualification](qualification/graphics-scheduling.md#cpu-work-at-paced-end-deadlines) ·
[Trace placement control](qualification/rdp-raster.md#paced-end-trace-cache-index)

### CPU posted stores at matched DPC phases

Run `RUN 1514` and save the packet with `RAW 1514`. The NTSC
Expansion Pak probe issues seven consecutive uncached word stores
in the line at `A0520000`. The warmed assembly brackets issue and
SYNC while a fixed 16 KiB NOP range is being fetched through the
high DPC aperture. A zero-length range is the idle control.
Both controls use the same START and END write sequence.

The seeded visits execute one Count write in either of two adjacent
slots. They use the same seed source, opening read, seven stores,
SYNC and observation instructions. The no-write visit leaves both
slots empty. Adjacent closing reads recover the Count half after
issue and SYNC. Three quiet KSEG1 read-return anchors identify the
opening CPU/RCP phase when the anchor combination resolves it.

The score requires both opening halves, an equal-service idle pair,
and an active pair with the same odd SYNC duration in CPU clocks.
Matched visits use the same derived CPU/RCP phase, END-to-opening
interval, DPC cursor and status before and after the stores, and
intersecting clock apertures. The packet keeps absolute Count, the
raw register brackets and the signed timing for each matched pair.
The decoder labels the pre-seed and post-SYNC register windows
separately. Timing dispersion in the other visits is retained in the
packet.

The high range drains before an independent mapped FullSync gives
a fresh MI.DP assertion and ACK. The test checks each stored word
and the adjacent untouched words. Decode the packet with
[`tools/check_rdp_posted_phase.py`](../tools/check_rdp_posted_phase.py).

#### Store-count prefixes at the same opening

Use `RUN 1514 00000008` followed by `RAW 1514` for the
1-, 2-, 4-, and 7-store sweep. Each prefix starts at the same
warmed PC and writes the same first addresses as the seven-store
body. The Count pair immediately follows the last store, then
SYNC and its own Count pair. Padding fills unused slots after
the timing taps. The opening assembly, pre-offer phase slides,
both Count seed slots, idle and active DPC paths, and final
FullSync checks are shared with the seven-store profile.

The ROM checks the short issue timings and the three-clock
primary SYNC interval. The seven-store issue must take longer
than its instruction count. The raw packet keeps actual issue
and SYNC times and the measured DPC register windows. Prefix
pairs intersect the actual START/END and pre-store register
brackets and match derived CPU/RCP phase and Count half.
The closing DPC tuple remains a measured result.

Two separate four-store visits replace the ordinary suffix
with a dependent uncached read before SYNC. One reads the last
stored word. The other reads the distinct anchor word. Each
capture gives the issue tap, observed value, first Count after
using the value, and post-SYNC Count pair. The CPU read is an
ordering operation. Its timing can include service of earlier
writes. The final checks validate the stored words, the untouched
suffix and guards in every visit.

The decoder reads both formats and accepts `--reference` for
phase-matched signed prefix comparisons.
[Console qualification](qualification/rdp-commands.md#store-count-prefixes-at-the-same-opening)

### Short SP DMA at matched END deadlines

ID 1154 submits 32 authored shaded, textured and Z-tested
triangles, eight texture loads and a single FullSync, with
VI blank and AI idle. The two orders exchange the two
disjoint draw regions while preserving descending Z within
each region. The SP repeatedly transfers aligned 512-byte
single rows, either reading twice or reading then writing.
It waits for each transfer to drain before starting the next.

Each active run learns the actual pre-write Count for all 64
ENDs. The paired run keeps SP halted and replays those times
with the same commands and actual END writes. The test
retains the before and after brackets for every write,
and samples END, CURRENT, STATUS and raw MI at three
landmarks. The pre-write landmark sample starts up to 896 Count
ahead of the END target to allow for contention with SP DMA.
Terminal CURRENT and first raw MI.DP have separate
brackets. Signed active-minus-idle intervals use both the
pre-release clock and the final END write.

The fixture checks SP progress throughout the offer schedule,
BREAK and raw SP acknowledgement, end cursors, DMA payload and
guards, and both complete renderer surface hashes. The
read-only and read/write pairs repeat in opposite order with
the draw regions reversed. Each replay's pre-write Count has
a 128-Count lateness budget against its learned target. The
signed CURRENT and DP ranges have independent timing checks.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rdp-commands.md#short-sp-dma-at-matched-end-deadlines)

### Short single-row SP DMA at matched END deadlines

ID 1156 uses the authored #1154 graphics workload with
four RSP DMA modes. Each mode repeats one single-row
descriptor: a 320-byte read within a 2 KiB page, a 320-byte
read split after 256 bytes, a 176-byte write, or an 8-byte
write. The RSP issues the descriptors and waits for BUSY
to clear before repeating. DMEM and RDRAM payloads and
guards are separately verified, along with both terminal
cursors, LEN aliases, BREAK and raw MI.SP acknowledgement.

Each active arm records all 64 actual END write brackets.
Its matched idle-SP replay uses the active pre-write Counts
as deadlines. Active writes can begin up to 256 Count after
their nominal targets. Idle writes have a 48-Count budget
against the learned targets. Both arms start on VI half-line 192 with AI
idle. Blank and visible arms use the same RGBA16 mode,
timings and scanout origin. The blank arm sets the horizontal
window to zero. Two visits exchange the draw regions and
reverse the DMA/VI arm order.

Reports retain actual submission jitter, joint END/CURRENT/
STATUS/MI samples at the first, midpoint and final offers,
and separate brackets for terminal CURRENT and raw MI.DP.
The signed cursor differences compare the paired samples
before and after each landmark. The signed elapsed-time
differences use each arm's own final END bracket. Both
arms verify the same color and depth hashes, the surface
guards, and DP acknowledgement. An SP sample just after DP
ACK confirms that the active RSP still has rows to transfer.
The score checks the final post-write cursor difference
and both signed Count intervals independently.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rdp-commands.md#short-single-row-sp-dma-at-matched-end-deadlines)

### CPU response to a DPC CURRENT read

`RUN 1531` selects the DCR1 scope. `RAW 1531` exports the packet.
For a cold run, select ID 1531 with `tools/scope_mailbox.py select` and
extract the RDRAM mailbox. Decode the result with
`tools/check_dpc_response.py --check`.

The CPU prefills a branch-relative instruction image at a fixed I-cache
index. At one fixed PC it uses an uncached LW and an immediate dependent
XORI. The dry arm uses a register copy in the LW slot with the same
following XORI. START, END, STATUS, MI_INTR and SP_STATUS use the same
LW site and dependency. The two surrounding Count readings give the
interval through the consumer. The extra Count readings and six
one-clock runway positions retain both Count halves and three relative
CPU/RCP phase classes. The phase labels are local to a boot.

The scope compares an empty DPC range, a newly offered mapped list, the
same list already drained, a live SP read with DPC idle, and the live
SP read with the mapped list offered. The list consists of 1 KiB of
NOPs ending in FullSync at a fixed address. The resident RSP body
optionally starts a single 3,968-byte RDRAM-to-DMEM read in all matched
observer visits. Quiet visit controls check the final copied data,
command arena, terminal cursor and interrupt acknowledgement. VI is
stopped after an empty field, and the packet retains VI and RI readback.

CPU sweeps keep CURRENT, SP_STATUS and the dry control in separate
visits. The packet reports CPU read openings and returns relative to
the bracketed END write. In independent RSP visits a single MFC0 of
CURRENT is followed by an SP interrupt marker. A no-read RSP control
signals from the same instruction. The CPU samples Cause.IP2 and
preserves the last clear and first set brackets. Those brackets time
the marker. The mapped fetch observations remain separate from the
CPU return intervals, with RDRAM grant order left open.

[Console qualification](qualification/rdp-commands.md#cpu-response-to-a-dpc-current-read)

### CPU return timing for STATUS and CLOCK reads

#2429 (DRP1) measures single DPC_STATUS and DPC_CLOCK reads and all four
ordered pairs. The warmed sampler keeps the first load at `0x801db1a4`
and places the second load in the next slot or one slot later. The
spacer is either a NOP or an immediate use of the first return. A dry
arm uses preloaded register values in the same timing scaffold.
[VR4300 User’s Manual, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

Each reciprocal pass covers six opening phases. Three Count stamps per
edge recover the half-Count phase. The score uses the single STATUS reads
to identify the RCP rotation and applies it across the idle matrix. The
packet keeps the raw Count, half phases and DPC_CLOCK values so CPU
completion and RDP clock advance can be compared independently.
[VR4300 User’s Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[SGI RSP Programmer’s Guide, STATUS and CLOCK](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=90)

VI is stopped after an empty field and the SP stays halted. The guarded
entry FullSync drains the DP and clears its counters. After instruction
prefill and the CPU store drain, each idle visit brackets one RI
refresh-bank edge and waits at least 4,096 Count so the read opens away
from the transition.
The DRP2 packet records the observed edge and the actual ensuing age.
The [independent RI period test](cpu.md#ri-refresh-bank-period-with-scanout-off)
measures the edge cadence separately.
The runner stages one row at a time and publishes completed rows through
KSEG1 outside the Count bracket. On two original-console boots the same
matrix produced late device results in ten of 24 sweeps with cached
trace output and none of 24 with uncached trace output. Dry spans stayed
at six CPU clocks. The cached trace and deliberate writeback comparisons
are retained under `Accu64Validation/research/dpc-read-grants-2026-12-18`.
The active control bypasses RI observation and uses its own gate
relative to the NOP list's END offer.
It records the active STATUS and checks terminal CURRENT, raw MI.DP,
acknowledgement and command guards after the sample. The host decoder
reports signed differences from the phase-matched dry arm and from the
two matching single reads.

```sh
# RUN 2429
# RAW 2429
python3 -B tools/check_dpc_idle_pairs.py --check report.bin
```

#### CPU fetch resumption after DPC_CLOCK

ID 4018 (FRT1) calls an eight-word body at `0x801db3c0`,
its uncached alias `0xa01db3c0`, or halted IMEM at
`0xa4001a00`. The cached caller and its return address stay fixed.
The uncached row control executes an identical tap-free body
after one clean uncached LW from physical `0x001db3e0` or
`0x001dbbe0`. The latter is one 2 KiB row away at the same
offset within the same base-memory bank.

The matrix uses the code-row primer for all three instruction
sources. It crosses an opening MFC0 Count with an inert integer
operation, then exchanges a DPC_CLOCK LW with an independent
integer operation. The affected slot can immediately follow the
prefix, move one word later, or occupy JR's delay slot with a
cached return target. The loaded GPR is published after the
cached closing Count triplet. The three close reads are
independent of that GPR, and the body contains no dependent
consumer of CLOCK. The optional Count result uses a distinct
GPR and is exported separately.

After VI crosses an empty field and stops, the warmed caller
brackets a rising RI BANK edge. A cached CLOCK reference precedes
the prime, which is the last external memory access before
execution. The register-only wait and guarded DPC phase gate
admit all six timed openings inside the same BANK interval.
A second cached CLOCK reference uses the same instruction
address and phase as the first. The outer Count triplets
resolve both CPU halves. Each CLOCK latch is projected relative
to the opening from those references without using the boot
epoch. Parameters 1 and 2 select opposite starting orders
for the same on-demand NTSC sweep.
[VR4300 User's Manual §§5.2.4, 6.3.3 and JR](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 frt1.z64 4018 1
```

In both cold starting orders, the tap-free uncached sham took
267, 269 and 268 CPU clocks after priming the code row at residues
0, 1 and 2. Priming the next row adds 9, 6 and 9 CPU clocks. The
Count prefix leaves every resolved duration and CLOCK projection
unchanged on the console.

KSEG1 adds 24 CPU clocks for a CLOCK read with a subsequent
uncached instruction and 21 when the read occupies JR's delay
slot. Halted IMEM adds 21 at the first two slots and 22 in the
delay slot. Moving the first read one word later changes the
latch by 66 half CPU clocks in KSEG1 and 60 in IMEM with the
same outer duration. Both native research builds match the
same-row KSEG1 sham and the delay-slot service. They miss the
next-row penalty and price the preceding KSEG1 reads at 21
CPU clocks with the inert prefix. The original DFS1 and SIQ1
ROMs remain independent holdouts.
[Original-console qualification](qualification/rdp-commands.md#frt1-cpu-fetch-resumption-after-dpc_clock)

#### DPC CLOCK around a dependent Count store

The #2429 `0x01` and `0x02` scopes run the same instruction sequence
from warmed RDRAM and halted SP DMEM. Each has the SBP1 cadence
`MFC0 Count`, `LW CLOCK`, `MFC0 Count`, `LW CLOCK`, `MFC0 Count`.
The two load slots can independently use ALU operations, and each
slot also has a DPC_STATUS control. A prefix `MFC0 Count` feeds a
DMEM store or an ALU operation at an identical program counter.
The independent data word and its neighbor are checked. The scope
preserves the CPU Count epoch.

The warmed caller selects six phases relative to the guarded DPC
origin after a checked rising BANK edge. Three Count reads at
each outer edge resolve the Count half. Cached CLOCK references
use the same PC and phase before and after the call. The raw
reference and body values locate the CLOCK sampling tick relative
to the launch and return. Comparing matched arms cancels the
unknown latch offset of the shared reference read. The raw interior
Count taps retain one CPU clock of uncertainty.

The ROM grades the matched read and two-read costs, the separation
of the two CLOCK samples in DPC ticks, and the relative sample
positions of the store and ALU prefixes in DMEM. It checks the
first sample against the independent single-read arm. The paired
results localize the sample shift relative to the warmed return
without using an absolute boot Count or reset time.

```sh
# RUN 2429 00000001
# RAW 2429
python3 -B tools/check_dpc_clock_epoch.py report.bin --check --json epoch.json
```

[Original-console qualification](qualification/rdp-commands.md#dce1-clock-reads-across-a-dependent-dmem-store)

#### External word reads after an SP store

**#4020 SWE1** holds CPU instruction fetch in halted IMEM at
`0xa4001a00`. The eleven-word body exchanges an independent OR for
one SW to guarded DMEM `0xa4000a40` or IMEM `0xa4001a40`. It moves a
single independent LW through the first three instruction slots
after the OR or SW. Each port's no-load sham uses the same leading
address setup, prefix and return slots. Both delay slots are NOP.

The warmed DCE1 caller used by SPC1 gates the opening against the
guarded DPC Count origin. It records a rising RI BANK bracket and
fixed cached CLOCK samples around the body. The opening path verifies
all six CPU/RCP residues. The
closing triplet resolves the enclosing duration in CPU clocks. The
test stops VI after an empty field and leaves refresh enabled. SI,
PI, AI and SP DMA stay idle. The trial touches the target register
only with the selected LW. The guest verifies both SP destinations
and their guards, IMEM body readback, SP and DPC state, and the
captured SI_STATUS, PI_STATUS or MI_VERSION value.

The ROM grades the absolute duration and matched-sham load cost
for DPC_CLOCK, SI_STATUS, PI_STATUS and MI_VERSION. Only DPC_CLOCK
supplies an internal sample projection in half CPU clocks. The
readbacks from the static registers establish data and idle state.
Default runs both reciprocal passes. `RUN 4020 00000001` starts
forward and `RUN 4020 00000002` starts in reverse.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 external-word.z64 4020 00000001
python3 -B tools/check_sp_external_word.py report.bin --check --json external-word.json
```

[Original-console qualification](qualification/rdp-commands.md#swe1-external-word-returns-after-an-sp-store)

#### MI response in a regular slot and in the JR delay slot

MIO1 (#4037) uses FRT1's eight-word body and warmed caller. It
executes the same words in hot KSEG0 at `0x801db3c0`, its uncached
DRAM alias at `0xa01db3c0`, and halted IMEM at `0xa4001a00`.
A single LW reads MI_VERSION, quiescent MI_INTR, or DPC_CLOCK.
The LW occupies either word 5 immediately before JR or word 7 in
its delay slot. The sham uses an OR at the same PC. The body
prepares the port address in both visits. A separate MI_VERSION
case places LW in word 4 and an XOR in word 5, with either a
dependent XOR or an independent XOR. The saved marker verifies
the value used at that consumer.

The caller's warm return begins with independent Count reads.
The first opening and closing Count triplets resolve CPU clocks
across the selected sequence. Quiet CLOCK reference reads sit
outside that interval. The projected CLOCK latch is reported in
half CPU clocks. For the static MI values, the comparison measures
the end-to-end effect of the load and return sequence. The bodies
expose no internal MI latch timestamp. Even the delay-slot case
still fetches that slot's instruction before returning to hot code.
[VR4300 User's Manual, Count §6.3.3 and JR](https://hack64.net/docs/VR43XX.pdf)

The guard-derived DPC Count origin supplies the six actual
opening phases. A rising RI BANK bracket and a fixed uncached
same-row prime precede each opening. Refresh stays enabled. VI
crosses an empty field and stops, SP is halted with no DMA, and
MI_INTR is clear. Both reciprocal sweeps retain the actual
opening stamps, BANK interval and tested word. Default and
selector 3 run the MI_VERSION regular and delay controls with
both fetch sources, phases and orders. Selectors 1 and 2 also
include the DRAM alias, other registers, and adjacent use controls.
[Packet decoder](../tools/check_mi_overlap.py),
[original-console qualification](qualification/rdp-commands.md#mio1-mi-load-timing-around-jr).

#### MI response before a fixed-site redirect

MIR1 (#4053) fixes the CPU LW in halted SP IMEM at
`0xa4001a10`. The following JR can issue immediately or after
one or two independent XORs. The displaced XORs execute in a
warmed KSEG0 suffix at `0x801db3e8` or a halted IMEM suffix at
`0xa4001a40`. Each measured path executes eleven instructions
before it reaches the original hot FRT1 caller. For each path
the LW and OR sham differ in just one instruction. The port
address, redirect destination and the delay slot are identical.
The same-site consumer pair instead lets the first XOR after LW
use the result. Its independent control XORs against zero.

The in-line control keeps the next two fetched words and the
continuation address `0xa4001a1c` fixed. It compares a sequential
NOP with a JR whose destination is the instruction following
the delay slot. That isolates taking a redirect from changing
the eventual destination. The comparison measures clocks to
the caller's closing stamp. DPC_CLOCK has a separate projection
of the latched value against the quiet reference read. Treat
that projection and the total return time as separate witnesses.
[VR4300 User's Manual, Count §6.3.3 and JR](https://hack64.net/docs/VR43XX.pdf#page=438)

The MIO1 BANK poll, same-row uncached primer, opening gate, and
closing Count triplet are reused. MI_VERSION, quiet MI_INTR and
DPC_CLOCK share the phase gate, redirect paths and matched shams.
Default runs the full pair of sweeps. Selectors 1 and 2 begin
with opposite orders. Selector 3 limits
the run to MI_VERSION across both destinations, both consumer
controls and the in-line pair. The report retains every raw
Count triplet, returned value and signed load-minus-sham duration.
[Packet decoder](../tools/check_mi_overlap.py) ·
[Original-console qualification](qualification/rdp-commands.md#mir1-mi-response-before-a-fixed-site-redirect)

#### CLOCK and STATUS by CPU instruction source

ID 4016 (DFS1) reuses the warmed DCE1 caller and the same cached
CLOCK apertures on either side of the measured call. The body
runs from KSEG0 at `0x801db3c0`, the KSEG1 alias `0xa01db3c0`,
halted DMEM at `0xa4000a00`, or halted IMEM at `0xa4001a00`.
The RDRAM entries share physical bytes at `0x001db3c0`. All
four entries use the same alignment, length, return slot, DPC
addresses and DMEM store destination `0xa4000a40`. The copied
caller seeds the first MFC0 destination with a known prior GPR
value. The packet retains that seed, the four MFC0 taps and the
actual stored word independently.

The ALU-only cases exchange a dependent OR for an independent
OR, and a dependent SW for an independent SW to the same
destination. Each pair also runs with one NOP moved from the
tail to the first word. The DPC cases exchange ALU, CLOCK and
STATUS in each of two fixed slots. CLOCK pairs run with the
independent OR or dependent SW prefix, and with one tail NOP
moved between the reads. The moved NOP keeps the return and
total body length fixed.

The test closes VI after an empty field, then takes a fresh
rising RI BANK bracket for each visit with refresh enabled.
The wrapper gates the final opening stamp against the guarded
DPC origin at all six CPU phases. Count keeps running throughout.
The fixed references and unsigned differences carry the epoch
across the call. The two cached Count triplets resolve the outer
CPU clocks. Each internal tap remains at Count resolution.
CLOCK latch projections refer to the first cached LW and retain
the second cached LW and the word-to-word tick separation so
the two sampled positions can be interpreted independently of
the total call time. Each starting order is followed by its
reverse. Parameter `0x01` starts forward and `0x02` starts
in reverse. DFS1 runs on demand on NTSC.
[VR4300 User's Manual §§4.3, 5.2.4, 6.3.3 and MFC0](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dfs1.z64 4016 00000001
```

On direct SC64, the immediate dependency adds 1 CPU clock in
KSEG0, 3 through its KSEG1 alias, and 0 from halted DMEM or IMEM.
This holds for both consumers and both first-word placements.
Moving one NOP ahead of the first MFC0 shifts that first tap
without changing the outer return. The dependent SW's value
precedes the first Count GPR readback by exactly 17 Count in
KSEG1. The six SP phases give 14/14/15/15/15/14 Count.

In the independent-prefix pair, KSEG1 adds 24 CPU clocks per DPC
read and SP adds 21. Adding a NOP between the reads leaves the
outer call duration and first latch unchanged on both uncached
paths. The second latch moves 66 half CPU clocks in KSEG1 and
60 in SP. The dependent prefix store moves the first and second
latches by 15 and 12 half CPU clocks in KSEG1 and by 9 and 6 in
SP, before the same spacing comparison. The ROM grades the
phase-matched differences individually.
[Original-console qualification](qualification/rdp-commands.md#dfs1-clock-and-status-by-cpu-fetch-source)

#### CLOCK and Count after an independent DMEM store

**#4019 SPC1** uses DFS1's warmed caller to move a single independent
`LW DPC_CLOCK` through the five instruction slots after an independent
DMEM `SW`. The paired control uses an OR at the store slot. Each prefix
runs with a preceding `MFC0 Count` or an independent ALU instruction.
The eleven-word bodies keep the same entry, return and alignment at
`0xa4000a00` in halted DMEM and `0xa4001a00` in halted IMEM. Both delay
slots are NOP. The store writes `0xa4000a40`, and the ROM checks the
stored word, guard, body readback and final SP and DPC state.

The shared caller warms its instruction and live-data lines before
bracketing a rising RI BANK edge. DMA remains idle and VI is stopped
after crossing an empty field. Each tested opening verifies its phase
against the guarded DPC Count origin. Two cached CLOCK references at
the same PC and phase bracket the call. Their samples normalize the
absolute latch projection to the opening, in half CPU clocks. The
enclosing Count triplets recover exact CPU-clock durations. A no-load
sham at each phase and prefix gives the added duration of the probe.

A separate set of bodies moves `MFC0 Count` and its immediate register
copy through the same five positions. The warmed caller saves that
copy and the eventual MFC0 destination separately after return. The
ROM checks both against the opening Count at each realized phase.

Default runs positions 1, 2 and 5 to cover both early effects and the
settled result. `RUN 4019 00000001` selects all five positions in forward
order first, and `00000002` starts with the reverse sweep. These selections
complete both orders in both SP memories and all six phases.

The paired CLOCK companion uses the same eleven words in halted IMEM
and the independent ALU lead. It reads into distinct GPRs at positions
(1, 2), (1, 3), (2, 3), (2, 4), and (3, 4) after the DMEM store or OR.
For (2, 4), the intervening word at position 3 is either a NOP or
`MFC0 Count` to a register the cached return overwrites. The pair,
each single load, and the no-load sham have both forms.
Both GPR results and the two outer Count triplets
survive the return. The cached references project each CLOCK edge
independently from the measured opening. The decoder also reports the
second projection minus its single-load control and the measured cost
of the earlier load. The ROM checks the exact duration, both projections,
and their separation. The body leaves the CLOCK results in their
destination registers until it returns.
[VR4300 User's Manual, §§4.6.5 and 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

Default runs the paired matrix once at all six phases. Select
`00000003` or `00000004` to run both orders, starting forward or
reverse respectively.
Use `RAW 4019` after a single run, or extract the cold mailbox packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-store-clock.z64 4019 00000001
python3 -B tools/check_sp_store_progression.py report.bin --check --json progression.json
```

[Original-console qualification](qualification/rdp-commands.md#spc1-clock-and-count-after-an-independent-store)

### Idle END and uncached RAM return phase

**#2482 ERA1** compares an idle DPC_END read and a reserved KSEG1 word
in base RDRAM. Both use the same LW at `0x801db1a4`. The following
instruction either uses the result or copies a fixed register to the
same destination. Both arms copy and check the loaded word later.
A register-only sham uses the same timing instructions and both
consumer placements.

The DP stays drained after the guarded entry FullSync. The SP is halted,
the other DMA engines stay idle, and VI crosses an empty vertical window
before scanout stops. The sampler fills its I-cache lines, waits
512 Count past an observed RI BANK edge, and reads one disjoint
word in the same 2 KiB page as the RAM target for every launch.
It keeps the prime and phase gate in the same copied code. Between
the primer and the closing Count stamps the measured LW is the only
instruction that can access external memory.

Each order samples all six openings. A single STATUS reference
set at the start identifies the RCP rotation for both targets.
A separate STATUS sweep at the end verifies the original anchor.
Each order grades the anchored absolute timings, the cost of the
immediate consumer, and the RAM-minus-END interval.
The RAW packet retains the absolute Count triplets, opening and
closing halves, and the CPU residue before any phase adjustment.
On two original-console cold boots, the six-slot STATUS and CLOCK
read-latency patterns stayed at 28/27/27/28/27/27 CPU clocks after a
counter clear, a FullSync and clear, and an empty END wake followed by
FullSync and clear. The FullSync and clear took 8.79–10.45 µs in the
probe. A CLOCK-only read immediately after a counter clear returned
9–10 ticks. The counter advances with the free-running RCP clock while
the graphics clock is gated.

With deliberate shifts of CPU Count, the six STATUS reads found all
three rotations. The probe then chose the even Count half in the
28-clock residue. Independent CLOCK reads took 28 clocks at that
opening and 27 at the next opening in every trial. Calibration took
0.253–0.419 ms with the refresh dwell. A timing fixture can acquire this
reference after its own setup and use the selected opening at the
measured instruction.

The half-Count reconstruction and the immediate consumer follow the
Count and load-interlock definitions in the VR4300 manual.
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Load interlock, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

`RUN 2482` runs the Default test, and `RAW 2482` exports its packet.
Use `python3 -B tools/check_rdp_end_ram.py packet.bin` for the phase
cells or add `--json` for the raw samples.
[Console qualification](qualification/rdp-commands.md#era1-idle-end-and-ram-returns)


#### ERA1 with programmed scanout

`RUN 2482 00000001` selects ERV1. It uses the same copied load and consumer
instructions, KSEG1 word and disjoint same-page primer as ERA1. The
RDP drains before the measurement. Both orders sample END, RAM and a
register sham across the six openings and both consumer placements.
One opening STATUS sweep establishes the phase for every VI state.
A closing STATUS sweep checks that anchor.

The programmed framebuffer is 320×240 RGBA16 in NTSC. Programmed
scanout arms open from the halfline-192 edge with horizontal video
closed, vertical video blanked, or both windows visible. The VI-off
arm crosses an empty field before stopping output. VI_CURRENT samples
bracket the sampler, and each arm keeps the RI edge, Count stamps,
primer value, raw loaded word and both consumer results. VI_CURRENT
is in half-lines and the Count register advances at half CPU rate.
[SGI VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 Count register](https://hack64.net/docs/VR43XX.pdf#page=164)

`RAW 2482` exports the active scope. Use
`python3 -B tools/check_rdp_end_ram_scanout.py packet.bin` to report
short returns and longer stalls separately under the shared phase
anchor. Use `--json` for the per-visit brackets and words.

Default #2486 runs the compact ERV1 comparison. It samples three
opening residues for each consumer and target in all four VI states.
Each enabled group starts at halfline 192 and completes in the same
field. The last STATUS sweep runs in the visible region. `RAW 2486`
uses the same decoder.

### Medium single-row SP DMA visibility

`RUN 1156 00000001` selects the MRH1 scope. A cold scope ROM can select the
same case with `tools/scope_mailbox.py select`. Use `RAW 1156` for the USB
packet after an interactive run, or extract the cold packet from the
RDRAM mailbox. `tools/check_sp_medium_row.py --check` decodes the raw data.

SP issues one 72- or 200-byte read or one 112-byte write from a resident
IMEM program. SP DMEM starts at `0x400`. The fixed RDRAM starts are
`0x1b93e0` and `0x1b97e0`. The second has 32 bytes before the next
2 KiB boundary. Scanout is stopped after an empty field. AI, PI and SI
are quiet. Refresh remains active. Reciprocal visit order, a dry BREAK
and four serialized transfers of the same descriptor provide controls.

The CPU parks in warm cached code. In separate visits it uses Cause.IP2
to bracket signals before and after the length write and after each
RSP-local head, tail, BUSY or cursor observation. The RSP observation PC
is fixed. The reported Count intervals include marker and polling
uncertainty. One-shot KSEG1 reads bracket outgoing head and tail
visibility separately. A register-only visit uses the same scheduled
opening. Tags, adjacent words, terminal SP status and address registers,
raw SP and DP interrupts and acknowledgement are retained.

The mapped control pairs the split 200-byte read with an unrelated
2 KiB NOP/FullSync list. One-shot CURRENT reads use separate visits.
A parked list and each deliberately drained-first order provide
controls. The packet retains overlapping observations and late negative
samples. The command cursor records fetch progress. The test requires
known offer order only in the drained controls.

[Console qualification](qualification/rsp-dma.md#medium-single-row-sp-dma-visibility)

### Mapped CURRENT progression with and without the medium SP read

`RUN 1156 00000002` selects MRC1. It uses the same MRH1 200-byte
page-crossing read, stopped VI and mapped command range. Both arms issue
the same DPC END from the same warm instruction image. The RSP's RD_LEN
slot issues the descriptor or executes a NOP. The dry arm preserves the
local data sentinels.

Separate CPU visits take one CURRENT read each before the first advance,
near the START+80 plateau and at the later parcel cuts. The packet keeps
the actual release, END and CPU read brackets. Separate RSP visits record
the first and last DMEM word and BUSY at fixed local instruction slots.
The decoder reports signed held-minus-dry cursor bytes alongside the END
and sample bracket overlap, beam and RI comparisons. The original MRH1
scope remains selectable at parameter 1.

```sh
python3 tools/scope_mailbox.py select accu64.z64 mapped-continuation.z64 1156 00000002
python3 tools/check_sp_medium_row.py raw.bin --check
```

### Paired BUSY and tail publication for 72-byte SP reads

`RUN 1156 00000003` selects MRH2. It reuses MRH1's same-page
and split 72-byte reads, local addresses, parked video and quiet
devices. The RSP writes RD_LEN at `0x5d0` and samples the last
DMEM word at `0x860` when the programmed slot is 24 through 32.
In the bracketed order, it reads SP_DMA_BUSY one instruction
before and one instruction after the tail load. In the post-load
order, it reads BUSY in the two slots after the load. A common
RSP signal three instructions after the load is observed through
CPU Cause.IP2 with delivery masked. The Count bracket times
that signal, and the packet identifies the local observation slots.

MRH2 includes MRH1's separate-read schedules and matched-layout
single-read and register-only controls. The latter share the
paired marker placement. Reciprocal visits include a dry control
at slot 28, a settled control at slot 160, full backing and DMEM
guards, SP terminal registers and interrupt acknowledgement. The
guest scores those guards. Report the raw paired BUSY and tail
outcomes without treating separate-visit apertures as a strict order.

Use `tools/check_sp_medium_row.py --check` for either packet.

### Queued RSP-issued medium DMA successor

`RUN 1156 00000004` selects MRQ1. The resident RSP issues a
200→72 or 72→200 byte read pair. The first source starts at
`0x1B97E0`, 32 bytes before a 2 KiB boundary. The second starts
at `0x1B9BE0` and fits within its row. The two descriptors target
disjoint DMEM at `0x400` and `0x600`. The second RD_LEN is six
scheduled RSP slots after the first. The first-only control uses
NOPs for the three successor programming writes. The already-idle
control adds a 160-slot runway before the same second offer PC.

Independent visits capture pre-offer BUSY, markers on either side
of the second RD_LEN write, and one local FULL, BUSY, DRAM_ADDR,
first word or last word sample. The CPU brackets the RSP interrupt
marker by polling Cause.IP2 from the original warmed MRH1 image.
The Count brackets time marker observation and include polling
uncertainty. The decoder retains the last old and first new slots
and their signed marker intervals relative to the offer markers.
Separate visits can have overlapping apertures.

The guest verifies immediate admission and the old successor
words, settled cursor and copied words, both backing regions
with their guards, and the SP interrupt and ACK. An already-idle
offer can also pulse DMA_FULL at slot 1. The pre-offer BUSY
witness distinguishes that case from a queued successor. The raw
packet retains later FULL, BUSY, cursor and data separately.

Use `tools/check_sp_medium_queue.py raw.bin --check` to decode MRQ1.
[Console qualification](qualification/rsp-dma.md#queued-rsp-issued-medium-dma-successor)

### Predecessor tail and queued DMA admission

`RUN 1156 00000005` selects MRQ2. It keeps the queued worker,
quiet NTSC setup, split first source and distinct destination tags
from MRQ1. The queued and first-only visits sample the last word
of the first descriptor on the same schedule as FULL, BUSY,
DRAM_ADDR and both successor words. Already-idle visits include
both first post-offer slots. The CPU retains the negative and
positive Cause.IP2 marker brackets, with VI and RI snapshots
outside the timed aperture.

At the two admission windows, separate visits read predecessor
tail then DRAM_ADDR, and DRAM_ADDR then predecessor tail, one
scheduled RSP instruction apart. A successor cursor followed by
an old tail demonstrates that the cursor is already public at
that read. A new tail followed by the first cursor demonstrates
the reciprocal order. Other outcomes leave the ordering open.
The marker in paired visits follows both reads. Independent
visits include their own phase and Count uncertainty.

`tools/check_sp_medium_queue.py raw.bin --check` decodes either
packet. MRQ2 keeps the MRQ1 row fields and adds a trailer with
the second raw word for each adjacent visit, or zero for
independent visits. Guest scoring checks the sentinels, final
DMA state and IRQ/ACK. Transition times remain observations.
[Console qualification](qualification/rsp-dma.md#predecessor-tail-and-queued-dma-admission)

### Mixed queued SP reads and writes with mapped fetch

`RUN 1156 00000008` or **Mixed SP read/write** selects MRW1.
The 320-byte RSP-origin read starts at `0x1b97e0`, 32 bytes
before a 2 KiB boundary, and fills DMEM `0x400`. The eight-byte
write copies a distinct two-word tag from DMEM `0x600` to
`0x1b9be0`. Neither descriptor touches the other operand or
its guards.

Both orders use the same two offer PCs. The second offer follows
after three scheduled RSP slots, or after a 160-slot runway
that lets the predecessor drain. Reciprocal visits include
both descriptors, either slot alone and an all-sham arm. A
first-only marker visit samples BUSY at the second offer PC.
FULL and BUSY have independent post-offer visits; a fresh
descriptor can pulse FULL even with an already drained predecessor.

The same warmed CPU image brackets HALT release and an optional
mapped DPC END for a 2 KiB NOP list ending in FullSync. VI is
stopped. Local tail reads and offer markers use the independent
Cause.IP2 sampler, with CPU interrupt delivery masked. The
first marker is two RSP slots before the first offer and the
second one is one slot after the successor offer. A CPU
KSEG1 load samples the outgoing word in a separate visit
from each one-shot CURRENT observation.

The raw capture retains old and new words, local DMA status,
terminal cursors and IRQ/ACK, guard hashes and RI at the endpoints.
Use the actual apertures to pair mapped CURRENT. The decoder
reports both-minus-singles plus sham and the tight-minus-drained
contrast within matching cuts. The timing score covers the queue and
offer-marker checks. Data publication and cursor cuts remain raw because
reciprocal visits can reach different parcels within the same Count
bracket. An overlapping bracket leaves strict publication order unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mrw1.z64 1156 00000008
python3 -B tools/check_sp_mixed_dma.py --check mrw1.raw
```

### Third SP read during predecessor drain

`RUN 1156 00000006` selects MRQ3. The first two offers use the
MRQ2 worker and quiet NTSC setup. A third 32-byte read from
`0x1B9CE0` targets disjoint DMEM at `0x800`. Its RD_LEN
instruction stays at `0xB14`. The jump into the preceding NOP
runway selects the slot measured from the second RD_LEN.

Each cut includes a two-descriptor sham, the third address writes
alone, and the full third offer. The full offer uses both
FULL-first and predecessor-tail-first samples after RD_LEN.
The local taps bracket the offer with FULL, DRAM_ADDR and the
predecessor's last DMEM word. The CPU brackets the post-tap
RSP interrupt from the installed warm Cause sampler.

The final tags distinguish intact first and second payloads,
a third read reaching its own destination, and a third source
replacing the second destination's first 32 bytes. The packet
retains the raw guarded second and third destinations, backing
hashes, terminal registers and IRQ/ACK. The guest scores those
guards and the separated early, later and settled admission
controls. The near-edge routing and Count apertures remain
individual observations.

The CPU observes the VI 6-to-8 transition, stops VI, then releases
the RSP 128 Count ticks after a rising RI BANK edge. The release
and refresh brackets must meet the same limits as MRQ5. The RSP
uses the original offer slots. Each after-clear control must copy
the complete payload to the third target on its only visit per order.

`tools/check_sp_medium_third.py raw.bin --check` decodes MRQ3.
[Console qualification](qualification/rsp-dma.md#third-sp-read-during-predecessor-drain)

### Third SP read source, length and local address

`RUN 1156 00000007` selects MRQ4. The first two byte counts,
source pages and DMEM targets follow MRQ3. The third RD_LEN
stays at `0xB14` with 16-, 32- and 48-byte requests.
The MEM_ADDR/DRAM_ADDR writes occupy slots −2/−1, −3/−1
or −3/−2 relative to that instruction. The RSP issues those
two writes in the same order in every case.

The regular visitor keeps the MRQ3 DRAM_ADDR and FULL taps
at −5/−4 and FULL and DRAM_ADDR at +1/+2. The preceding
tail read moves to −6 in all regular visits. Separate visits
raise the IRQ marker at −6 or +1 to bracket the fixed offer
using the same warmed CPU sampler. The latter visitor shifts
the three post-offer reads by one slot in their original order.
The decoder retains both independent brackets and reports
whether the marker visitors reproduced the regular data.
At the requested edge slots, the original write layout is also
repeated with the MRQ3 tail read back at −3. This keeps that
observer history available as a control for the −6 tap.

Two-only and address-writes-only controls verify intact payloads.
The settled control checks the requested length at the third
target. Early arms retain classified word tags in both
destinations, with the raw terminal MEM_ADDR, DRAM_ADDR,
RD_LEN and WR_LEN. The guest scores backing, local guards,
tagged data and interrupt cleanup while retaining the observed
source and destination combinations near the edge.

`tools/check_sp_medium_latch.py raw.bin --check` decodes MRQ4.
[Console qualification](qualification/rsp-dma.md#third-sp-read-source-length-and-local-address)

#### Pre-offer cursor phase sweep

#2431 (MRQ5) repeats MRQ4's 72 → 200 → 16-byte read at slot 12 with the
pre-offer marker and original address-write slots. In its paired control the
third RD_LEN slot is a NOP and both address writes still execute. The first
two source addresses are `0x1B97E0` and `0x1B9BE0`, with destinations
`0x400` and `0x600`. The 16-byte descriptor stages `0x1B9CE0` and `0x800`.
The initial row crosses `0x1B9800` after 32 bytes.

Both axes acquire the line 6-to-8 transition with empty horizontal and
vertical windows, then stop VI before releasing SP. The beam axis schedules
from the observed VI edge. The BANK axis uses two isolated RI_REFRESH reads
around the first full stopped opportunity at H_SYNC 3093. The Count guards
begin at +2942 and +2996 relative to the line bracket's upper stamp. They
leave the narrow inhibition window free of RI accesses. A rising pair
directly supplies the anchor. A falling pair proves the polarity of the next
opportunity, which is bracketed one line later. The ROM checks the transition,
the bracket and the release delay against the existing limits. Both axes
sweep eight Count delays from 64 to 192 with the live offer and NOP in
reciprocal order. The CPU reads only Count and Cause during the SP aperture.

The MRQ5 packet keeps the initial RI word, first guarded pair, line and
accepted BANK brackets, actual release and
marker brackets, ordered pre- and post-offer DRAM_ADDR and FULL, terminal
MEM/DRAM and length registers, both candidate destinations, first-transfer
hashes, RI snapshots, and IRQ/ACK. Extract the packet with `RAW 2431`
after `RUN 2431`, or select #2431 with the cold mailbox tool and decode
with [check_sp_medium_latch.py](../tools/check_sp_medium_latch.py).

Selectors `1` and `2` run both observer orders with opposite starting
orders. A warmed NOP runway varies entry into the legacy RI polling loop,
including the reciprocal delay-192 live and NOP pair. The scope records a
timeout before SP release and samples two independently spaced confirmations
after polling stops. Guarded controls also start one opportunity later to
exercise the opposite first BANK direction. Separate one-shot RI_REFRESH
and VI_CONTROL visits keep SP parked and share the same load slot, early
BANK sample and two later confirmations. The DPC Count origin identifies the
realized issue phase, and paired triplets retain the issue half and return
cost. The ROM scores old-BANK RI_REFRESH returns with three extra CPU clocks
against independent confirmation that the toggle was inhibited.

The in-ROM verdict checks both cursor and FULL pairs, terminal cursors,
destination words and guards, and the independently bracketed pre-offer
marker. The original MRQ4 scope retains the separate visit history that
exposed the slip.

#### SP read queue release at the last parcel

#4142 (MRQ6) keeps the MRQ3 offer and observation PCs while placing
the first 72- or 200-byte source 16, 32 or 48 bytes before the RDRAM
page seam. The second source, destination and length stay fixed in each
sweep. A same-page arm and a 72/80-byte pair with the same final parcel
start separate page placement and final parcel length. The stopped-VI
MRQ5 gate releases SP 128 Count after the observed rising BANK bracket.

For the split 72-byte predecessor, slot 11 accepts the third length with
both old addresses. Slot 12 uses the new DRAM source with the old DMEM
target. Slot 13 uses both new addresses. For 200 bytes the corresponding
slots are 28, 29 and 30. The first transition to the new source and target
stays at the same slots across all three split placements. A same-page
200-byte predecessor moves the corresponding cuts to slots 11–13. The
same-page 72-byte arm reaches the new target with the new source at its
first sampled slot, 9. Slots 9 and 10 use the two-NOP-shorter route to the
same RSP sampling PCs.

With the length write fixed, moving only MEM_ADDR into the spare −6 slot
keeps the old DMEM target through slot 18 or 35 for the two split lengths.
Moving only DRAM_ADDR into that slot produces the reverse mixture, with
32 bytes from the old RDRAM source in the new DMEM target. The ROM scores
both address mixtures from the terminal cursors and the tagged words. It
also checks no-third and address-only controls. Separate first-word and
last-word visits at the decisive cuts show that the third transfer can
receive both new addresses while the predecessor's final parcel still has
its old tags in DMEM. The Count marker includes RSP execution and register
read stalls. The observations leave the precise command and first-return
grant times unresolved.

Default covers representative cuts, both strobe changes, the first-word
check and the original slot-36 control. Select `4142/1` through `4142/8`
for the short and long sweeps, strobe offsets and first-word observers in
both orders. Decode the retained packet with
`tools/check_sp_medium_last_packet.py MAILBOX --check`.
[RSP Programmer’s Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The register verdict uses the qualified FULL and DRAM_ADDR plateaus at
both observation PCs for every scheduled visit, including the two-only and
address-only controls. Cursor expectations are relative to the staged DMA
sources and parcel boundaries. A short split read, for example, can clear
FULL at the pre-offer tap while DRAM_ADDR still points to the predecessor's
final parcel. The following cursor tap can show the second source while its
FULL tap is set. The same sampled values were observed from both visit
orders and from a separate warm sweep starting 12 Count later at the BANK
gate. The suite retains the 128-Count start.

The MRQ6 result mask identifies each of the four register failures
independently. Terminal route addresses, destination words and local
publication have their own bits. The version-7 packet decoder reports the
route and register verdicts separately from those same bits.

### Command fetch and raster work under the same SP DMA

ID 1157 pairs #1156's in-page 320-byte RDRAM-to-DMEM loop
with two equal-length command streams. Both begin with
PipeSync and a shared 1,536-byte NOP burst. The draw stream
then issues eight texture loads and 32 textured, shaded and
Z-tested triangles. The control uses NOPs through the same
slots. Both end with one FullSync at the same relative address.
The two reciprocal visits exchange the draw regions.

Each visit first learns nine actual END deadlines in a draw
with active SP DMA. All four measured arms replay those
deadlines and offer exactly the same qword counts. Each draw
and NOP pair compares active DMA to halted SP. The first
post-write MMIO read is CURRENT with its own Count bracket,
before the longer STATUS and raw MI snapshot. Two additional
CURRENT reads target +256 and +512 Count after the first
END bracket begins. The shared opening burst and another full group
at the final offer keep NOP fetch observable. The first, middle and
final SP progress samples each precede the DPC pre-offer snapshot so
the SP reads have time to finish before the END deadline. A fixed
scratch assembly block issues the first END and captures all three
opening cursor reads. A second block warms before the final scheduled
SP snapshot and handles the final END offer, terminal CURRENT and raw
MI.DP polls, and interrupt acknowledgment. Each block fills its own
instruction and sample lines after entry. Each timestamp closes before
its sample is stored, and the caller updates the trace after return.
SP progress is also sampled after DP and SP drain.

Blank visits run first. Visible visits use the same phase,
format, origin and timings, with the horizontal window
opened at vertical blank. AI stays idle. The fixture checks
the END writes, launch phase, SP payload and guards, both
surface hashes, terminal cursors and IRQ acknowledgments.

The report keeps active-minus-idle cursor bytes together
with the actual sample and write brackets for each offer.
Terminal CURRENT and first raw MI.DP use separate polling
brackets. The decoder also reports the signed
CURRENT-to-DP tail and the difference between the draw and
NOP contention contrasts. These observations distinguish
the command stream from work left after final fetch.
The ROM verifies the paired
opening cursor gaps, terminal fetch, raw DP and post-fetch
tail against hardware-derived allowances. It keeps the live
trials and learned schedule in fixed scratch before copying out
the report. The installed launch code waits for the VI 190-to-192
transition and sets the epoch 128 Count ticks later. Each arm uses
the same gate. The first post-END cursor pair must meet the signed
gap limit in each order, even at a command boundary.
The decoder can independently replay these checks.
[Report decoder](../tools/check_rdp_sp_fetch.py) ·
[Console qualification](qualification/rdp-commands.md#command-fetch-and-raster-work-under-matched-end-sp-dma)

### MCP1 matched-END color and depth placement

Select **Color/depth placement** in #1156's C-up menu, or send
`RUN 1156 00000009` and `RAW 1156`. The scope requires the NTSC
Expansion Pak layout. It uses #1156's 64 END offers, eight texture
groups, 32 textured and shaded Z-tested 0F triangles, one FullSync
and the repeated RSP-issued 320-byte DMEM row. The command bytes are
identical across the four placement arms. The primer sets the color
and depth addresses before the timed list. The matched NOP control
holds the offered byte counts and PipeSync and FullSync positions.

| Placement | Color start | Depth start | IPL3 device IDs |
| --- | --- | --- | --- |
| Original | `0x260000` | `0x280000` | 02 / 02 |
| Color moved | `0x460000` | `0x280000` | 04 / 02 |
| Depth moved | `0x260000` | `0x480000` | 02 / 04 |
| Both moved | `0x460000` | `0x480000` | 04 / 04 |

Each RGBA16 or Z16 plane is `0xd000` bytes with a following guard
word. The table uses the IDs assigned by IPL3 on the qualifying
console, which enumerates four 2 MiB devices. Both shifts preserve
the low 21 address bits. The command range at `0x270000–0x271770`,
the texture at `0x274000` and the source at `0x279400` or
`0x279700` stay fixed. Only the latter source crosses a 2 KiB page
boundary. The 320-wide VI runs at halfline 192 with H_START closed
or open. Each mode starts after an empty field.

The parked visit replays the active visit's observed END gates.
A four-Count lead compensates for the replay wait loop. The packet
records the actual before/after stamps for every accepted END,
the opening, middle and final DPC cuts, and separate terminal
CURRENT and raw MI.DP brackets. Two early SP samples retain
STATUS, DRAM_ADDR and RD_LEN. The next sample after DP and the
settled payload check retain the RSP loop's remaining count.
RI_REFRESH is sampled outside the measured loop.

Independent visits read one uncached word from the top lobe of
either surface between END offers. The decoder retains the last
old and first changed apertures, plus the read value and sample
count. The ordinary draw and NOP visits make no surface reads
during the timed sequence. Publication brackets describe the
first observed change at the sampled word.

The guest grades the actual END replay aperture, render hashes,
output and SP payload guards, terminal cursors and IRQ ACKs.
The decoder reports absolute parked and signed active-minus-parked
Count for each layout. It identifies which offer, line and release
brackets intersect before a phase-matched comparison is used.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mcp1.z64 1156 00000009
python3 -B tools/report_matched_placement.py mcp1.raw --check --json mcp1.json
```

#### SWZ1 sparse SP writes during interpenetrating draws

Select **Sparse SP writer** in #1156's C-up options, or send
`RUN 1156 0000000A` and `RAW 1156`. SWZ1 reuses MCP1's warmed
CPU sampler, 64 END offers and visible halfline-192 launch. The
320-wide RGBA16 stream uses `EF882C3F 00442478`, one resident
texture and 40 tapered 0F triangles. The triangles alternate
between 20 rows tapering from 16 pixels and 18 rows tapering
from 12 pixels. The mixed input sets alternating four-pixel
Z words near and far. In both input states each SP comparison
reuses the same draw bytes and initial Z words.

The physical ranges below use the measured IPL3 two-MiB devices.
The same-device Z control moves only the depth plane.

| Region | Physical start | IPL3 device ID |
| --- | --- | --- |
| Mapped commands | `0x500000` | 04 |
| Color | `0x504000` | 04 |
| VI origin | `0x518000` | 04 |
| SP write targets | `0x540000`, 256-byte stride | 04 |
| Z, split | `0x750000` | 06 |
| Z, same-device control | `0x550000` | 04 |
| SP read source | `0x760400` | 06 |

The parked, fast and slow arms request zero, 72 and 36 long
176-byte writes. The mixed arm adds two 8-byte writes and one
320-byte read after every six long writes. Each write advances
to a new aligned slot. The RSP publishes a completion count
after its BUSY wait. The guest checks the count, full transferred
payloads, distinct source and destination guards, settled SP state
and IRQ ACK. The NOP schedule retains the same END ranges and
sync positions. It also gives a release-to-SP-IRQ bracket for
the whole train when that edge follows DP.

CURRENT and STATUS are sampled before and after the first,
middle and last END offers. Terminal CURRENT and raw MI.DP
have separate bounds. The packet retains post-DP and settled
SP observations as separate cuts. All surface inspection follows
the timed window. The color check accounts for the RGBA16
coverage bit and keeps the complete per-plane hashes and guards.
The decoder retains signed active-minus-parked differences,
actual offer intersections and the largest remaining gap.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swz1.z64 1156 0000000A
python3 -B tools/report_sparse_writer.py swz1.raw --check --json swz1.json
```

### PPL1 paired color and depth publication

#1683 uses the MCP1 image placements with one resident textured
0F triangle. Color and Z start at `0x260000` and `0x280000`.
Either plane can move by 2 MiB, preserving its low address bits.
The primer clears RGBA16 to `2223` and stored Z to `fffc`, sets the
image addresses, and loads a constant green texture into TMEM.
Every measured placement offers the same mapped command bytes in
one END write. SP is halted throughout. VI crosses an empty field
and stops at the field boundary before the first visit.

The sampler warms the complete Count path and its fixed scratch
record before finding a rising RI BANK edge. It stops reading RI
before END. Each visit takes one uncached access at the selected
age. Color and depth use the same `LHU` at `(16,18)`, `(32,18)` or
`(16,19)`. CURRENT, STATUS and raw MI.DP use independent word-read
visits. The packet keeps the raw word from each plane. Depth
comparisons mask the bottom two visible bits to select the stored
14-bit Z encoding. The CPU load cannot recover the hidden RDRAM bits.
[N64 Programming Manual, Z buffer storage](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro15/15-05.html)

The dry list replaces the triangle with NOPs, keeping the command
addresses and FullSync. Dry and drained visits take settled reads at
the same plane addresses to report CPU access latency independently of
the draw. The Z-update-off control still compares depth and paints
the color plane. The ROM checks the fully covered pixels, both outer
guards, untouched pixels, retained commands and texture, terminal
CURRENT, raw MI.DP, and acknowledgement. The in-flight visibility
order stays observational. The packet retains an exact crop covering
the painted area on both planes and the full-plane hashes for each
visit.

`RUN 1683` runs the compact controls. Parameters `00000001` and
`00000002` sweep the same cases in reciprocal order. Use `RAW 1683`
or a mailbox ROM to retrieve the raw packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ppl-forward.z64 1683 1
python3 -B tools/scope_mailbox.py select accu64.z64 ppl-reverse.z64 1683 2
```

See [the original-console qualification](qualification/rdp-raster.md#ppl1-paired-color-and-depth-publication)
for the signed visibility intervals and their limits.

### Mapped NOP fetch during a single SP read

ID 1507 reuses the #1157 leading PipeSync, 192 NOP qwords, and
aligned 320-byte source at physical `0x279400`. The RSP uses the same
single-row read loop. Its three controls execute one read, repeat
the same read 64 times, or keep the RSP halted. A common drained
8-byte primer gives the readback cursor a distinguishable initial value.

The test schedules the first END at four offsets on either side of the
planned SP release. Separate visits sample CURRENT, SP_DRAM_ADDR, and
SP_RD_LEN at +128, +256 or +512 Count from the planned END. A denser
single-read sweep adds SP_STATUS and independent DMEM word reads at
the last words of the 128-, 256-, and 320-byte prefixes. Each visit
records the actual write and read brackets, the observed VI transition
into halfline 192, and the first beam read after the timed sequence.
Visible and H_START-zero visits use #1157's 320-wide RGBA16 NTSC mode.
The second visit reverses the order.

In repeated mode, the END offer scheduled for release +192 Count
also has one-read visits for CURRENT, SP_DRAM_ADDR, SP_RD_LEN,
SP_STATUS, all three DMEM tags, and the RSP's remaining-round counter.
The read follows the END write
and shares its nominal deadline. At +512 Count after that planned
END, separate STATUS, tag, and counter visits accompany the existing
CURRENT, DRAM_ADDR, and RD_LEN visits. The RSP overwrites the same DMEM
addresses with the same data on every iteration. A new tag confirms
publication by its read aperture. The RSP already updates the
remaining-round counter immediately after polling each DMA to idle.
It records completed loop iterations, and the SP register brackets
show progress through the current descriptor independently.

With the same release +192 END offer, five independent reads sample
CURRENT, SP_DRAM_ADDR, SP_RD_LEN, SP_STATUS, and the remaining-round
counter at +128, +256, and +384 Count after the planned END. The
+128 and +256 visits reuse the fetch sweep's existing cursor and
length reads. The +384 visits include a parked CURRENT control.
The later counter can close after a register read at the same
nominal deadline. Each reading retains its own aperture and the
decoder checks whether the readings intersect.

The cursor and DMEM tag samples are collected in separate executions.
A tag records the word returned to the CPU during that read's aperture.
The test extends END with a separate FullSync and checks raw MI.DP and
its ACK. It also checks terminal SP cursors and LEN, the independent SP
BREAK interrupt and its ACK, and the entire source and DMEM payload
with adjacent guards.

Use `RUN 1507` and `RAW 1507`.

#### SP source placement at the first mapped fetch

Use `RUN 1507 0000000C` followed by `RAW 1507`. MSL1 keeps
the full 1,544-byte PipeSync/NOP prefix at physical `0x270000`,
the fixed FullSync suffix and the original 320-byte RSP read
loop to DMEM `0x400`. The eight-byte primer always reads
`0x279600`. Each source contains the same guarded words.
The active RSP runs 64 iterations and the parked RSP keeps
the same staged instructions and data.

| RSP source | Physical placement |
| --- | --- |
| `0x279400` | Original #1157 and #1507 anchor |
| `0x270680` | Command 2 KiB row, beyond the end of the list |
| `0x270e80` | Adjacent 2 KiB row in the same 1 MiB range |
| `0x470680` | Remote range with the same low 20 address bits as the command-row source |

The test holds H_START closed and uses the original NTSC
halfline-192 release. The first END is due at release +16 Count.
Each visit reads exactly one of DPC_CURRENT, SP_STATUS, or
SP_DRAM_ADDR into registers. Thirteen planned read gates cover
release +8 through +272 Count. The +8 gate samples SP only and
precedes the planned END. Gates that slip retain their actual
read and write brackets. The score checks the settled list,
payload, both DMA cursors and the independent SP and DP
interrupts and ACKs.

The [decoder](../tools/check_rdp_mapped_sp_location.py) reports
first positive and preceding negative samples on the common
Count axis and marks intersecting release, END and read
apertures. The END or release write gives an earliest possible
edge when an earlier negative sample is unavailable. Source
progress is the sampled public cursor. The RSP can reoffer
the descriptor between separate reads.

The signed CURRENT comparison uses active minus parked for
each placement and subtracts the corresponding original-source
contrast when all four openings intersect. The decoder also
reports the independently sampled cursor before the FullSync
offer at the release +1,024 follow-up. The prefix can still be
unread there. Terminal drain is scored after FullSync.

[Console qualification](qualification/rdp-commands.md#sp-source-placement-at-the-first-mapped-fetch)

#### RSP-local DMEM parcel publication

Use `RUN 1507 parcels` followed by `RAW 1507`. The parcel profile
uses the same 320-byte read, halfline 192, and PipeSync/NOP prefix.
The prefix END is due 96 Count before SP release in both H_START
modes. Each visit starts with inverted tags in DMEM. The RSP reads
one word at byte offset 124, 252, or 316 after programmable instruction
spacing from RD_LEN. It signals MI.SP after consuming the load and
stores the captured word to a separate DMEM slot after DMA drains.
The CPU reads that slot only after HALT.

A register-only RSP sham keeps the same instruction slots and marker
path. A no-DMA arm verifies the old word. Three additional visits per
tail defer the CPU's first SP_STATUS read to release +144 Count.
For the timed marker the CPU brackets Cause.IP2 with Count while
only MI.SP is enabled and CPU delivery is disabled. The bracket
timestamps the marker after the RSP load. DMA progress and the time
spent returning the load can both affect the result.

Separate visits run the original RSP program and sample SP_DRAM_ADDR,
SP_RD_LEN or SP_STATUS at the chosen release-relative cut using the
existing warmed single-read schedule. The packet retains the actual
brackets, tags, full stopped SP readback, pre-ACK and post-ACK MI,
the DPC terminal cursor and the FullSync interrupt. The score requires
old and fully published controls and observes partial publication in
intersecting apertures. Interior cut values and marker delays remain
in the packet. Decode with
[`tools/check_rdp_mapped_sp_parcels.py`](../tools/check_rdp_mapped_sp_parcels.py).

The ROM scores both the early single-read lag and the later repeated
lag against parked controls with intersecting Count apertures. It also
checks single-read catch-up and independently observes live BUSY,
intermediate DRAM_ADDR, and nonterminal RD_LEN. The intermediate
sweep independently scores the matched completion counts and +384
CURRENT lag. The DMEM tags keep their own Count brackets.

[The decoder](../tools/check_rdp_mapped_sp_phase.py) retains absolute
Count and signed intervals relative to the actual END, SP release,
and VI edge brackets. It reports which repeated-mode samples intersect
the corresponding CURRENT aperture and retains the unmatched reads.
It accepts versions 2 and 3 from the earlier milestone and
repeated progress sweeps. Use `--check-timing`
to require the ROM's timing score as well as its functional checks.
[Console qualification](qualification/rdp-commands.md#mapped-nop-fetch-during-a-single-sp-read)

#### RD_LEN issue and late parcel retirement

Use `RUN 1507 00000004` followed by `RAW 1507`. This profile uses
the same source, command list, reciprocal order, beam and END schedule.
Its shared RSP prologue writes SIG0 just before RD_LEN and SIG1 just
afterwards. One independent visit lets the first write assert MI.SP.
A different visit lets the second write assert it. Interrupt on BREAK
is disabled in those visits, so BREAK cannot stand in for the marked
write. The CPU polls only Cause.IP2 with delivery disabled. Both
signal visits also run with RD_LEN replaced by NOP as a dry control.

The decoder combines matched releases and END apertures into an
envelope from the two CPU-observed signal brackets. Read it alongside
the separate dry envelopes and terminal signal bits. Publication of a
signal over MI and sampling by the CPU contribute to the bracket.

The local sampler uses 49–67 RSP instruction slots between RD_LEN and
LW, counting the post-offer SIG1 write. The first-slot and 70-slot
controls, register-only shams and no-DMA old words remain. Dedicated
CPU visits sample one STATUS, SP_DRAM_ADDR or SP_RD_LEN register.
Tagged and register-only RSP tails also have separate late STATUS
visits with the same RSP spacing. The original unmarked drain has
STATUS controls at release +16, +72 and +96 Count. Live signal bits,
DMA_BUSY, HALT and BROKE are reported separately.

The version 2 packet retains the original guards, terminal SP
readback, interrupt ACKs and independent FullSync. The decoder exports
the issue brackets, local old and new words and raw STATUS apertures.
Use `--reference` with the version 2 cold packets to compare measured
tap ages and data at matching release and END apertures.

[Console qualification](qualification/rdp-commands.md#rd_len-issue-and-late-parcel-retirement)

#### Idle RSP release phase

Use `RUN 1507 00000008` followed by `RAW 1507`. This profile fixes
the mapped command bytes and blank NTSC line-192 VI setup. END opens
at a common Count phase before the release window. A warmed CPU
instruction slide places the opening Count sample of the HALT-clear
write at each of 32 CPU-clock positions, four master clocks apart.
The ROM checks the actual Count and half for both stores. The
release bracket includes the write and its `sync`.

The dry and 320-byte read paths share one resident RSP image.
Two equal-length jump paths put RD_LEN and its dry NOP in the
corresponding delay slot. The three shared marker instructions set
SIG0 before the offer slot, SIG1 after it and SIG2 after a fixed
instruction budget. Separate visits select which signal asserts
MI.SP and sample Cause.IP2 with CPU interrupt delivery disabled.
BREAK does not raise an interrupt in this profile. A fourth visit
polls STATUS for the first observed BUSY. All four visits use the
same offer and release schedule. The second sweep reverses visit
order.

The ROM checks all three terminal signal bits, the expected raw
SP interrupt and ACK, live DMA BUSY and the dry timeout. It also
checks the terminal DMA cursors, payload and guards, mapped list
contents and an independent FullSync. The packet retains both
actual store brackets, the last negative and first positive polls,
and the timeout read for the dry BUSY arm. A positive first poll
uses the release opening as its lower bound. The packet also
retains the staged SP and MI state.

```sh
python3 -B tools/check_rdp_mapped_sp_release.py release-phase.bin
```

The decoder reports launch-matched before/after envelopes and
signed DMA-minus-dry arrival brackets. It also accepts qualified
packets through `--reference` for same-phase comparisons. The
CPU polls measure observed signal and BUSY arrival, including
the time taken for the state to reach the CPU.
[Console qualification](qualification/rdp-commands.md#idle-rsp-release-phase)

### Draw retirement with SP DMA released after terminal CURRENT

ID 1162 reuses #1157's generated scene, nine learned END
deadlines, SP row program and surface checks. The two draw
arms keep SP halted through the final mapped command fetch.
After observing terminal CURRENT, the CPU records a parked
SP witness, brackets raw MI, writes SP_STATUS, and brackets
raw MI again. The active write clears HALT when DP is clear.
The sham writes just the HALT-set mask. Both arms report the
actual write aperture and the raw bits on either side.

The ROM scores a draw pair when MI.DP is clear around
both writes, the active arm shows row progress at its
post-DP sample, and the command hashes, payload, render
surfaces, guards and acknowledgments pass. A pair with an
earlier DP or no SP progress is reported as ineligible.
The packet keeps each arm's absolute Count brackets for
final END, terminal CURRENT, SP release and raw MI.DP, plus
their signed differences. The SP sample has its own Count
bracket after DP observation.

Blank and visible each run reciprocal pairs. The original
NOP controls still run the DMA from launch against parked SP.
Their CURRENT-to-DP contrast checks the command-only case.

Send `CONFIG RDP_LATE_SP 1` over USB to replace #1157 with #1162.
Send `RUN 1162` for the targeted transcript or set the mode to `0`
to restore #1157.

```sh
python3 tools/check_rdp_late_sp.py console.txt --check-timing
```

The ROM result applies the post-fetch tail bands to eligible draw pairs
and verifies the zero-spanning NOP tails.
[Console qualification](qualification/rdp-commands.md#draw-retirement-with-sp-dma-released-after-terminal-current)

#### Optional Z-update control

Send `CONFIG RDP_LATE_SP 2`, then `RUN 1162`. Each
reciprocal visit adds a second late-release pair with only
`Z_UPDATE` cleared in the draw prologue. The same learned END
schedule, Z comparison, commands after the prologue, and RSP
work apply. The final color and guards must match the primary
draw arms. The full depth surface must retain its clear value.

`--check-timing` still checks the original draw and NOP witnesses,
using a separate visible draw band for this extended schedule.
Add `--check-z-update` to also check the signed difference between
the two draw penalties. That extra check uses only blank-video
pairs with identical CURRENT at the sampled END offers within
each active/sham pair. Both depth modes must separately qualify
the post-fetch HALT write and SP progress window. The decoder
retains visible intervals and the cross-mode cursor differences.
[Console qualification](qualification/rdp-commands.md#z-update-control-for-post-fetch-sp-dma)

### START/END ownership before the old FullSync IRQ

Default ID 1163 reuses #1157's authored textured scene and
nine paced END offers. SP remains halted and AI idle.
Each reciprocal pair starts at the same VI halfline with
scanout visible or H_START zero.

The early arm observes the old terminal CURRENT and
immediately writes a new, disjoint mapped START and END.
The first snapshot brackets the offer with raw MI.DP and
retains the accepted START, END, CURRENT and STATUS.
The completed control waits for the old raw interrupt,
leaves it pending, and issues the same START and END.
Its immediate snapshot can catch CURRENT within the successor.
The completed control checks the terminal cursor and STATUS at
an aperture opened 256 Count after the closing offer stamp,
with the old raw interrupt still pending.

The early arm also samples successor progress through
the first old interrupt. A pre-interrupt fetch observation
requires raw MI.DP clear on both sides of the cursor read.
The early arm requires successor CURRENT at END before
that old edge. After the old ACK, it samples CURRENT,
STATUS, raw MI.DP and the uncached marker for 4,096 Count.
The marker must still hold its sentinel and CMD_BUSY must
stay set in every sampled aperture. In the completed arm,
the first post-ACK sample must show the marker and CMD_BUSY
clear. The last held sample gives a lower bound on pending
paint at this polling cadence.

The second FullSync is exposed by an END-only extension.
The fixture checks both assertions,
both acknowledgements, the original color/depth hashes,
and all 32 successor pixels and their guards.

Use `RUN 1163` for the targeted transcript. The USB command
`CONFIG RDP_TERMINAL_OWNER 0` hides the row until reset or until
`CONFIG RDP_TERMINAL_OWNER 1` restores it.

```sh
python3 tools/check_rdp_terminal_owner.py console.txt --check-chronology
```

The decoder reports Count apertures and signed intervals separately
from ownership and data. `--check-chronology` checks the
pre-IRQ fetch, post-ACK apertures, and completed control
along with ownership, data and both IRQs. Use `--check-fetch`
to check archived captures that predate the post-ACK sampler.
[Console qualification](qualification/rdp-commands.md#startend-ownership-before-the-old-fullsync-irq)

#### END-only updates of a retained lower successor

`RUN 1163 00000001` selects RSE1. It reuses #1163's old draw,
nine paced END offers, and reciprocal visits in blank and visible
VI. After the old terminal CURRENT, it offers a short mapped
successor below the old START. The first successor END exposes
40 bytes. Each following update writes only END after sampling
CURRENT at the preceding endpoint. Those updates expose 64 and
88 bytes. The same-extent control offers 88 bytes in one write
with START, and the retired control runs the staged sequence
after observing old raw MI.DP.

Every arm exposes the same 88-byte payload and checks the old
surfaces and all three regions of the successor marker. A common
later END exposes the terminal FullSync only after old DP is
acknowledged. The packet retains raw MI across each write and
read, accepted START/END, CURRENT, STATUS, all fetch and IRQ
brackets, the two ACKs and the marker before FullSync. An offer
counts as pre-old only when both MI reads around the write are
clear and the old IRQ has never been observed. A naturally
earlier old edge remains an observed outcome.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rse1.z64 1163 00000001
python3 -B tools/check_rdp_owner_end.py capture.bin --check
```

[Console qualification](qualification/rdp-commands.md#end-only-updates-of-a-retained-lower-successor)

#### Lower successor while the predecessor owns fetch or paint

`RUN 1163 00000002` selects RSE2. It keeps the RSE1 command bytes,
old END schedule, lower successor address and installed sampler. The
terminal arm writes the full payload while the old terminal CURRENT
is visible, PIPE_BUSY is set and raw MI.DP is clear. It waits for the
old DP edge before any further offer.

The queued arm writes lower START/END for 40 bytes, then writes only
END to expose 64 and 88 bytes. Its first offer opens 4,096 Count after
the closing stamp of the final old END. It records CURRENT before and
after each write. The same-extent queued control exposes 88 bytes with
a single START/END pair at the same scheduled opening.

The guest verifies that the final payload reaches CURRENT before the
later FullSync offer, observes and acknowledges both DP edges, and
checks the final old surfaces and successor marker. The last marker
region can only be written by a command in the 64-to-88-byte extension.
The raw packet records START, END, CURRENT, STATUS and MI before and
after every offer. The decoder identifies predecessor and successor
CURRENT, and whether the write bracket has MI.DP clear, crosses the
assertion, or opens with it already asserted. Blank and visible VI
each run in reciprocal order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rse2.z64 1163 00000002
python3 -B tools/check_rdp_owner_end.py capture.bin --check
```

#### Successor START and the first FIFO fetch

`RUN 1163 00000003` selects RSE3. The two terminal arms use a
common mapped NOP prefix, texture setup and 208×52 shaded/textured
Z draw. After that prefix reaches CURRENT with PIPE_BUSY set, a
second old END offers either FullSync alone or a 22-qword 0F
followed by FullSync. The extra draw reuses the exact vertices and
depth values, preserving the final predecessor surfaces. The
queued control runs the original RSE2 predecessor and offers the
same 88-byte successor 4,096 Count after the old final END closes.

A fixed warmed assembly image reads CURRENT, STATUS and raw MI.DP
before writing lower START and END. Its first access after the END
barrier and Count stamp is CURRENT. It captures STATUS and raw MI.DP
after that read, then brackets the first sampled cursor beyond
the lower START. Early polling is bounded. The existing completion
sampler records a later first advance when the early window expires.
The packet keeps the original old END and terminal timestamps, both
raw IRQs, their ACKs, and the distinct final successor FullSync.

The terminal arms qualify a change to the lower owner while the old
pipe is active. The queued arm qualifies retention of the higher
owner. The signed first-fetch intervals are retained with their
launch and read brackets. The packet contains the exact generated
predecessor lists and successor bytes, final surface and marker
hashes, and the untouched guards.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rse3.z64 1163 00000003
python3 -B tools/check_rdp_owner_fifo.py capture.bin --check
```

### Draw-side texture use at fixed END offsets

ID 1136 uses the same shaded, Z-enabled geometry, command region,
END offsets and 8,192-Count cadence as ID 1135. It compares three
draw modes under both paced and bulk submission. The first two run
identical opcode 0F triangle packets. One uses the original
TEXEL0 × SHADE combiner and the other consumes SHADE alone.
Both use saturated green and red vertex shades that match the
constant textures. The third uses opcode 0D with SHADE and Z,
moves the depth words next to the shade coefficients, and emits
eight NOP qwords after each triangle to retain its original slot
length. Its timing contrast includes retirement of those NOPs.
Each mode still executes all sixteen LoadBlocks.

All six arms run in forward and reverse order. Each checks the
same color and depth witnesses, full surface hashes, guards,
terminal cursors and DP acknowledgement. CURRENT reaching END
and first raw MI.DP have separate Count brackets. The signed
texture contrasts are reported as observations. ID 1135 retains
the fetch backlog check.
[Console qualification](qualification/rdp-texture.md#rdp-draw-side-texture-use-at-fixed-end-offsets)

### Penultimate 0D padding placement

ID 1143 moves zero through eight NOP qwords from after the
penultimate padded 0D triangle in #1136 to immediately before it.
The same 64 shaded Z triangles, sixteen LoadBlocks, total list
length and END offsets run in every arm. The following triangle
and FullSync stay at fixed addresses. The paced arms retain
#1136's 8,192-Count schedule. The bulk arms use one END write.
Each schedule runs in forward and reverse placement order.

The test checks the offer schedule, output color and depth
hashes, guards, terminal cursors and DP acknowledgement. The
USB trace brackets accepted END, the cursor passing the shifted
triangle packet, CURRENT reaching final END, and first raw MI.DP.
It reports each event's signed difference from zero moved
NOPs within the same submission schedule and sweep direction.
The timing brackets are measurements of this list and schedule.
[Console qualification](qualification/rdp-raster.md#penultimate-0d-padding-placement)

### Opaque triangle opcodes and foreground Z

ID 1141 uses the same original vertices and descending depth
coefficients as #1136 with one bulk END offer. The three draw
arms use 0F with SHADE, padded 0D with SHADE, and 0F with
TEXEL0 × SHADE. Every 0D command has eight trailing NOP qwords.
The live-texture arm uses a constant white RGBA16 tile. Each
arm uploads that tile in an untimed list, then uses the same
one-cycle RGBA16 image-read and Z-compare/update mode
`EF882C3F 00552078` in the timed list.

The passing arms start with the far depth plane. The rejection
arms change only the initial depth plane to a foreground value
that rejects every triangle. The fetch-only control fills the
triangle slots with NOPs and keeps the far plane. All seven
arms have the same START, final END and FullSync position.
They run in reciprocal order with SP halted, AI idle and
scanout stopped.

The guest checks both covered pixels, full color and depth
hashes, untouched guards, terminal CURRENT and DP ACK. Ten
fixed Count snapshots retain fetch progress, status and raw MI.
Terminal CURRENT and the first raw MI.DP have independent Count
brackets. Each reciprocal reject-minus-pass pair scores
terminal CURRENT against −111,000 to −102,000 Count and raw DP
against −113,000 to −105,000 Count. Absolute END-to-DP timing
has separate gates of 240,000 to 249,000 Count for passing
draws, 130,000 to 139,000 for rejected draws, and 2,400 to 3,700
for padded NOPs. The signed contrast bounds include both Count
brackets and apply to this geometry and command layout.
[Console qualification](qualification/rdp-raster.md#opaque-triangle-opcodes-and-foreground-z)

### FullSync interrupt publication to CPU Cause

ID 1142 pairs the qualified #1141 opaque 0F draw with a
single FullSync and no draw. Both controls prime the same
color and depth surfaces. Each list runs twice in reciprocal
order, with the MI.DP mask enabled either before submission or
512 Count after the first observed raw DP assertion. CPU Status.IE
stays clear and all other MI masks stay disabled. SP is halted and
scanout and AI transfers are idle.

Each polling aperture brackets Cause.IP2 with two raw MI reads.
The USB report includes the first raw DP sample, the first Cause
sample surrounded by pending raw DP, and the settled sample.
Each records its Count aperture and unmasked MI and Cause values.
The report also records independent edge brackets for terminal
CURRENT, raw DP, IP2, mask enable, and both signals clearing on ACK.
The signed publication interval is relative to raw DP when enabled,
or the mask write when initially masked. Extending across zero means
the sampling apertures overlap.

The guest checks that raw DP stays pending, that IP2 stays low with
DP masked, and that IP2 publishes within the 512-Count observation
window once unmasked. It then checks that acknowledging DP clears
both signals and verifies color and depth hashes and untouched
guards. The edge brackets retain the observed timing at the guest's
polling resolution.

### FullSync interrupt service during cached CPU work

ID 4015 (FSW1) uses one mapped list with a fixed RGBA16 fill and
FullSync. The same foreground runs after the list drains and is
acknowledged, while the list overlaps with CPU delivery enabled, or while
the same overlap holds CPU delivery off with Status.IE. A fourth visit
keeps delivery off and polls raw MI.DP between foreground rounds until
the first assertion. Use the three visits without interior MI polling
for elapsed-time contrasts.

The fixture waits for the transition from half-line 126 to 128 with
H_START closed and an empty vertical window. SP is halted and AI, PI and
SI are idle. The fixed sampler brackets the END write and opens the
foreground at a shared Count deadline from the VI edge. The reciprocal
sweep changes the overlapping END age while holding the foreground
deadline fixed. Each quartet checks the realized beam and opening and
START/END/CURRENT, the final painted and untouched RGBA16 words,
the cached input lines and their checksum, and the pending and
acknowledged DP states.

The sampler warms the vector, handler and foreground code plus the
eight input lines and their disjoint trace lines before the VI edge.
The CPU foreground runs 2,048 rounds of eight adjacent LW/ADDU pairs.
The exception vector stamps CP0 Count, and the handler saves Cause,
Status, EPC and the round counter before reading raw MI.DP and
bracketing its ACK. ERET uses the interrupted EPC. The foreground
stamps the first completed round it observes after ERET and separately
records each quarter and the final completion. The last-clear and
first-set MI apertures in the polling visit bound raw publication
under that observer. The delivered visit bounds its own publication
from the opening raw-clear observation to the handler's first
raw-positive read. It retains the handler entry, ACK bounds, pre-ERET
stamp and first resumed round separately.

Count runs at half the processor clock. The eight dependent cached
loads each add the one-clock load interlock. Together with seven loop
instructions, the repeated part takes 31 processor clocks per round.
The in-ROM checks include the resulting quiet cadence, the signed
elapsed-time contrasts within each quartet, the service interval
inside the handler and the independently observed raw FullSync window.
Parameter 0 runs one quartet in Default. Parameter 1 runs two END
ages in both orders. The supported console mode is NTSC.
[VR4300 User's Manual §§4.2, 4.6.5, 6.3.3, 6.3.5–7, 6.4.18 and ERET](https://hack64.net/docs/VR43XX.pdf)

Two direct SummerCart64 cold boots passed all 16 visits each at the
same half-line with the two observed RI bank states. Both measured
31,761 Count in the drained and held arms. Delivery added 39–41 Count
within the matched quartets, including 31–32 Count from entry to the
pre-ERET stamp. The first completed foreground round followed that
stamp by 5–13 Count. The independent observer bracketed raw DP at
26,672–26,736 Count after END across the two boots. Its polling added
11,345–11,676 Count to foreground completion. The compact USB
command-to-test-end preflight took 109.589 ms on NTSC.

### Leading PipeSync at the first END extension

ID 1137 reuses ID 1135's literal five-qword prologue and first
work group. It offers offsets `0x28`, `0x310` and `0x318` at
the prologue, +8,192 Count and +16,384 Count. The final extension
makes one FullSync qword available after the original group.
The SP is halted and VI scanout and AI transfers are idle.

The sham and FREEZE arms share the same commands, addresses and
Count schedule. Both make a status write at +15,360 and again
at +32,768 Count. Sham writes zero. FREEZE asserts the hold on
the first write and clears it on the second. The guest brackets
the original prologue, first partial fetch, successor offer,
held state and thaw. Each snapshot reads END, CURRENT, STATUS
and raw MI in that order within a shared Count bracket. CURRENT
and STATUS have distinct read instants. The immediate snapshot
after the first extension uses a warmed register-only sequence
from its END write through all four reads. It saves the raw
stamps after the final read.

The guest scores the calibrated first-extension pair of CURRENT
at command base + `0x78` and STATUS `1E8` within 128 Count of the
END write bracket opening. The ordinary first snapshot closes
by +96 Count. The exact calibrated pair also allows a delayed
observer that starts within 72 Count of the upper END-write
stamp and spends at most 44 Count reading the registers.
If the first snapshot sees CURRENT at the prologue end with STATUS `1A8` or `1E8`, or sees an
aligned qword between the prologue and `0x78` with STATUS `1E8`,
it retries within the existing observation window before storing
the offer in the report. These prefix samples can also be followed by
base + `0x118` with the later STATUS pattern within 192 Count.
The new END must be latched and raw MI.DP must stay clear. The guest requires CMD_BUSY after the successor offer. The held FREEZE
sample preserves that cursor and keeps raw MI.DP clear. By the
same Count target the sham has drained and asserted MI.DP.
Both arms verify the final cursor, FullSync acknowledgement,
rendered color, depth and untouched guards. The three paired
repetitions alternate which arm runs first.
`RUN 1137 00000004` and `RUN 1137 00000005` select explicit warm
and invalidated I-cache observers. Both use the same preloader,
END write and register read schedule. The second profile invalidates
only the sampling line. Each trace retains the END write bracket,
first register opening, and last register return. The original
default observer and its score remain available.

[Console qualification](qualification/rdp-commands.md#leading-pipesync-and-the-first-end-extension)

### FREEZE during an external command fetch

FEP1 (#2485) holds SP halted and parks VI. It compares a bounded
external command fetch with installed NOPs. The external starts are
`0x99b000` and `0x99af60`. Each END is 4,096 bytes beyond START.
These ranges stay within the portion traversed in the earlier
hardware experiment. The short pilot reads every word it offers
with the CPU and requires zero before starting the RDP. The full
sweep scans its entire offered range and confirms a one-group DPC
pilot before each address is used for timing. The pilot checks
terminal CURRENT, interrupt state and an installed color canary.
The external path requires explicit selection on an NTSC 8 MiB setup.

The warm sampler opens after CURRENT crosses the first or second
80-byte offset and records the actual cursor. It compares FREEZE
with a no-write twin at the same instruction address and in both
visit orders. It reads CURRENT then STATUS at nominal ages 0, 64,
150, 500 and 2,048 Count, followed by two observations after thaw.
The three-store visitor uses 150 and 256 Count in place of 64 and
150. This leaves room for the longer first read to return.
The START-first and END-first visitors put those registers at the
same read instruction. Each five-register snapshot retains the
individual issue and dependent-return brackets. The full sweep
crosses an empty CPU write queue with three independent uncached
stores before FREEZE, and separates the write, SYNC and first read.

The retained packet reports the first observed frozen CURRENT
plateau alongside the complete STATUS and END. The DMA_BUSY bit
can stay asserted during a held cursor before END. The sample
brackets describe CPU observations and leave the internal queue
depth and exact fetch-completion edge unresolved.

Default runs four installed-RAM visits at the two offsets. Parameter
`3` selects the full installed-RAM sweep. Both paths use the same
sampler as the external sweep and score cursor hold, thaw, drain,
reply timing and the packet guards in the ROM. The external pilot
scores its independent address and completion guards.

Parameters `4` (external) and `5` (installed) use one post-gate
`DPC_CURRENT` read per visit. Each read has its own Count issue and
dependent-return stamps. The sweep compares 512- and 4,096-byte lists
at the same START and gate, with and without the three posted stores.
Separate visits read after FREEZE or after thaw, leaving the path to
each cut free of earlier post-gate reads. The ROM checks that the
first cursor is short of the frozen frontier, that the settled cursor
reaches the expected frontier or END, and that the final thaw cut
shows renewed progress wherever the frozen frontier was below END.

[RSP Programmer's Guide, DPC registers and status writes](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=90)
[Console qualification](qualification/rdp-commands.md#freeze-during-an-external-command-fetch)

```sh
# USB: RUN 2485 00000002 for the single-group external pilot.
# USB: RUN 2485 00000001 for the external sweep, then RAW 2485.
python3 -B tools/scope_mailbox.py select accu64.z64 fep1.z64 2485 1
python3 -B tools/check_rdp_external_freeze.py cold-a/raw.bin cold-b/raw.bin
```

### Frozen END-only extension after CURRENT reaches END

ID 1144 uses the same command addresses, five-qword prologue
and first work group as #1137. It crosses an empty VI field
before stopping scanout. A single START opens the prologue.
The next END offers the work group through `270310` at the
same +8,192 Count target as #1137.

The guest polls CURRENT, then proves that CURRENT and accepted
END both equal `270310`, with DMA and the address latches idle.
One arm asserts FREEZE after the first proof and a depth read.
The other waits another 16,384 Count after the proof. Both then
extend END alone through one FullSync qword at `270318`. The
snapshots read END, CURRENT, STATUS and raw MI in the same
order as #1137. If the first snapshot reads the old CURRENT
and DMA_BUSY clear, one extra CURRENT read must reach the new
END. The USB report retains the original snapshot and the retry.
The held and pre-thaw snapshots require both END and CURRENT at
the new address with MI.DP clear. The guest checks for a
FullSync interrupt after thaw and a clear MI.DP after ACK.

The two waits retain different held READY states. A late
depth word is sampled before FREEZE and during the hold. It
distinguishes partial and final writes at that pixel. Final
surface hashes, the untouched footprint and guards match
the #1137 workload. The companion keeps the backlogged
control available under #1137.
[Console qualification](qualification/rdp-commands.md#frozen-end-only-extension-after-current-reaches-end)

## Triangle color visibility before FullSync

ID 1138 primes a private RGBA16 surface and offers ten NOPs, an
original shaded opcode 0D triangle and one trailing qword. The
triangle starts on a 2 KiB RDRAM boundary. The trailing qword is
either PipeSync or a NOP. The no-draw controls replace both
triangles with equal-length NOPs.

All arms write an END at +384 Count. The early-successor arms
expose a second, disjoint triangle in the same stream. The deferred
arms repeat the first END and expose that same successor with the
final FullSync. The final END is offered at +2,048 Count in every
arm. The SP is halted, VI scanout is disabled and AI is idle.

Each trial takes one uncached CPU halfword read at an interior
pixel on the first or last covered row. Separate trials sample
those rows at seven Count targets from +64 to +1,024. The CPU
brackets the read separately from the immediately following END,
CURRENT, STATUS and raw MI snapshot. A second device snapshot
precedes the final FullSync offer. The equal-length no-draw arm
bounds the CPU read bracket under the same sampling schedule.

The calibrated score uses actual read bounds relative to the
first END write. A read bracket that ends by +96 Count on the
first row or +224 on the last row must still show grey. A
bracket that begins at or after +192 or +320 Count respectively
must show red. Brackets between those anchors contribute
observations of the publication transition.

The test verifies both old triangle rows and the successor marker
after FullSync, checks its acknowledgement, and checks an
untouched guard on the same framebuffer page. The raw record
keeps publication and command/IRQ state separate.
[Console qualification](qualification/rdp-raster.md#triangle-color-visibility-before-fullsync)

## Drained whole-command ring restart

ID 1155 drains and acknowledges a whole-command fill list
including 32 NOPs and FullSync. It then submits a shorter
nonempty fill list with the same START, or restarts from a
disjoint lower START after an otherwise identical upper
primary. Both lists draw separate markers in a private
RGBA16 surface. The two address arrangements run in reciprocal
order with SP halted, VI scanout stopped and AI idle.

The guest snapshots the pending START while CURRENT and END
still belong to the old range, then samples the accepted END
and CURRENT. A fixed, warmed sampler captures the first raw
MI.DP observation in that sample and polls MI through the edge.
If the initial CURRENT sample was still in flight, it then
closes the separate terminal CURRENT bracket. The old marker,
untouched new marker and both markers after the restart are
sampled, with a framebuffer guard and a separate ACK for each
FullSync.

The successor's first raw MI.DP must lie within +88 to +224
Count of its END write. The score subtracts the bracketed
END write from the raw DP bracket and checks the full signed
interval. Terminal CURRENT remains a functional check with
its own timing bracket. The raw trace also gives the signed
CURRENT-to-DP interval for each reciprocal trial.

[Console qualification](qualification/rdp-commands.md#drained-whole-command-ring-restart)

## Partial triangle across disjoint RDP ranges

ID 1139 offers a list containing PipeSync, nine NOPs and the
four edge qwords of an authored shaded 0D triangle. The guest
waits for CURRENT to reach the old END and reads raw MI.DP and
the untouched target before offering the rest of the triangle.

The lower and upper START arms supply identical shade and Z
coefficients and a terminal FullSync from disjoint, equally
aligned RDRAM addresses. A contiguous END-only extension and a
bulk draw use the same command bytes. A separate equal START/END
arm holds for at least 1,024 Count with no bytes available, then
extends END by one qword to expose a control FullSync. All five
arms run in forward and reverse order with private RGBA16 color,
SP halted, VI scanout off and AI idle.

The score checks that START_VALID can latch while END and
CURRENT still belong to the drained prefix, that the final
CURRENT reaches the accepted END, and that the sole FullSync
asserts raw MI.DP and acknowledges cleanly. It checks both
covered rows and the untouched guard. The Count brackets and
transient STATUS are recorded for comparison.

[Console qualification](qualification/rdp-commands.md#partial-triangle-across-disjoint-rdp-ranges)

## Compare-only Z blending and RDP fetch backpressure

ID 1140 submits a private 4,304-byte list with 24 overlapping
one-cycle shaded/textured opcode 0F triangles on an RGBA16
surface. The compare-only Z mode uses `EF882C3F 005045D8`
with image read and forced blending enabled. The paired mode
arm clears just those two bits, leaving Z comparison, geometry,
texture, combiner and command layout unchanged.

The two controls use zero-width edges over the same 64 rows or
replace every triangle qword with a NOP. All four arms keep the
same prologue, texture upload, byte count and single FullSync.
They run in reciprocal order with SP halted, AI idle and VI
scanout stopped. The fixture uses no game commands or assets.

A bulk END offer starts the Count measurement. The CPU polls
terminal CURRENT and raw MI.DP separately. Fixed Count targets
from +64 through +32,768 supply joint END/CURRENT/STATUS/MI
snapshots, including the first command-buffer slowdown. The raw
timestamps give the actual sample brackets. The result also
retains two covered RGBA16 words, corresponding depth words,
both full-surface hashes, and guards.

The score checks the joint fetch state at the +1,024 and +2,048
targets. All three triangle arms must hold CURRENT at list start
plus 480 bytes, with command and DMA busy and raw DP clear. At
+2,048 the NOP control must already be at END with raw DP pending.
Terminal CURRENT and raw IRQ each have their own timing window.
The score also checks output, untouched depth and guards.

[Console qualification](qualification/rdp-raster.md#compare-only-z-blending-and-rdp-fetch-backpressure)

### Compare-only Z blending under AA0 scanout

`RUN 1140 00000001` selects BVS1. It reuses the four #1140
command lists, texture, render surfaces and output witnesses.
A settled NTSC RGBA16 AA0 mode scans a separate, fixed 320×240 frame.
Each pair varies only H_START between `006C02EC` and zero. The
launcher brackets the transition into halfline 192, the END write
and VI_CURRENT on both sides of the offer. RSP, AI, PI and SI remain
quiet. The original `RUN 1140` retains the stopped-VI score.

Each cold boot runs both orders of the four scanout pairs. The
packet preserves all thirteen timed CURRENT, END, STATUS and raw
MI snapshots. It retains terminal CURRENT, the first raw MI.DP
assertion and ACK separately. The decoder uses the actual Count
of each cut. The ROM checks command and surface identity, both
render guards, launch overlap and bounded visible-minus-closed
timing for terminal CURRENT and raw MI.DP.

```sh
# USB commands: RUN 1140 00000001, RAW 1140
python3 -B tools/scope_mailbox.py select accu64.z64 blend-aa0.z64 1140 00000001
python3 -B tools/check_rdp_compare_scanout.py capture.bin --check
```

[Console qualification](qualification/rdp-raster.md#compare-only-z-blending-under-aa0-scanout)

### Zero-width edge service by height

`RUN 1140 00000002` selects ZWE1. The scope compares 16, 64 and
108 rows from the same top edge. It keeps the #1140 color, depth and command
bases and the BVS1 AA0 beam launch. Each 4,304-byte list has the same
texture and blend preamble, 24 draw slots and a single FullSync. It offers
one END near halfline 192 +224 Count. Each height has coincident edges,
a 16-pixel-wide tapered triangle, a qword-for-qword NoOp control, and a
coincident-edge triangle with only Z compare cleared. The taller primer
clears 126 rows at the original surface addresses.

Each boot runs the matrix in both orders with H_START zero or
`006C02EC`. The guest checks a common opening bracket, terminal CURRENT,
raw MI.DP, ACK, idle devices, full surface hashes and untouched guards.
The packet keeps the actual launch and END brackets, both independent
completion brackets, and settled video state. The decoder reports signed
differences only at intersecting openings within a visit. Both earlier
#1140 selectors remain available.

```sh
# USB commands: RUN 1140 00000002, RAW 1140
python3 -B tools/scope_mailbox.py select accu64.z64 zwe1.z64 1140 00000002
python3 -B tools/check_rdp_zero_width.py capture.bin --check
```

[Console qualification](qualification/rdp-raster.md#zero-width-edge-service-by-height)

### Shade-only framebuffer read and force-blend timing

ID 1147 crosses image-read and force-blend on eight overlapping
one-cycle RGBA16 shade-only opcode 0C triangles. It leaves Z compare
and Z update clear in every arm. The fifth arm uses the same packets
with zero width and both blend controls enabled. The covered arms
share the authored 192-by-80 geometry, alternating red and green
shade, half alpha, and the same framebuffer-memory blend input.
Both VI scanout and AI payload traffic are idle, with the RSP halted.

The guest primes the color and depth surfaces. It submits the same
six setup qwords, then four triangles, then the remaining four and
one FullSync. Offers use the same 0, 8,192 and 16,384 Count targets.
Before and after each END write, the probe reads END, CURRENT,
STATUS and raw MI. It independently brackets when the last END is
accepted, CURRENT reaches it, and raw MI.DP rises. The final read
checks terminal cursors and the DP acknowledgement.

Both interior color pairs and the full surface hash are retained.
Each force-only visit primes the measured surface, then draws
into the blue scratch image used in #1161 to set the blender's
prior memory color. That arm scores the upper color pair, which
reproduced across runs with the blue seed. The other arms score
both color pairs and the full surface hash. Every arm checks the
depth fill and both guards.
The reciprocal pass reports signed differences for each mode bit
with the other held fixed, and covered minus zero width.
[Original console qualification](qualification/rdp-raster.md#shade-only-framebuffer-read-and-force-blend-timing) ·
[Conditioned force-blend qualification](qualification/rdp-raster.md#force-blend-memory-color-and-first-extension-follow-up)

#### 96-pixel covered holdout

ID 1152 uses the four covered mode combinations and changes
the authored width from 192 to 96 pixels. Its 80 rows, eight
packets, surface, mode words, coverage destination, Z controls
and END schedule match #1147. The two widths have separate
results and telemetry. #1147 supplies the zero-width control.

The same joint sample immediately after the second END checks
CURRENT between the prologue END and list start +0x80, with DMA
busy and the sample ending within +128 Count of that write.
The fixture retains the actual observed CURRENT and STATUS
and scores this aperture apart from terminal fetch and raw DP.
Read-off terminal CURRENT and DP are bounded at +9,200 to
+10,600 and +19,500 to +21,800 Count from final END. Read-on
uses +28,000 to +30,600 and +50,000 to +52,800.

Every visit fills the measured color and depth buffers, then loads
the blender's memory color with an image-read draw into a separate
scratch surface. The forward pass uses red and the reverse pass uses
blue, so each pass compares the mode bits with the same seed. The ROM
checks the scratch readback and the force-only arm's upper color word
for each seed. It records the lower word and full color hash. The
other modes score both color words and the full color hash.
Every arm also scores both depth words, the depth hash and both guards.
The reciprocal signed DP contrasts give the image-read and force-blend
effects with the other bit held fixed.
[Console qualification](qualification/rdp-raster.md#shade-only-blend-at-a-second-width)

#### Memory color carried into force-blend

ID 1161 primes the same 192-pixel fixture, then draws an image-read
triangle into a separate red or blue RGBA16 scratch image. It waits
for FullSync, checks a color word in the scratch image, and submits
the force-only workload with the same packets and surface contents
in both cases. The predecessor is the only draw with image-read
enabled. The test scores the exact upper color pair for each seed,
along with depth, guards, timing and completion. It records the
lower pair and full color hash, which varied on hardware. The four
trials seed red, blue, blue and red in that order.
[Console qualification](qualification/rdp-raster.md#force-blend-memory-color-and-first-extension-follow-up)

##### Standalone RGB carry map

The companion to #1161 draws two separated, constant-shade RGBA16
rectangles with force blend enabled, IMAGE_READ clear and dithering
disabled. Each is 96 pixels wide. The probe keeps six sampled rows
at fixed coordinates and adds 0, 2, 16 or 64 covered rows ahead of
the first sample. It records the first and last two pixels of each
sampled row. It also scans every covered pixel for the first RGB
difference from the initial pair, including in the added rows.

A draw with IMAGE_READ enabled into a third image gives each trial
the same preceding memory color. A second predecessor uses a red
or blue seed and has its own IMAGE_READ switch. It draws either into
the seeded scratch image or into a seeded strip of the measured
image. The measured rectangles have independently selected
background colors in both cases. A PipeSync and a FullSync or
equal-width NOP precede the force-only draws. The CPU extends END
on the same command range. Both predecessor readbacks, CURRENT,
raw DP, ACK and the surrounding pixel guards are checked separately.
The ROM also checks RGB landmarks and the high coverage bits on both draws.
Each draw must exhibit the red-control transition across reciprocal visits.
An individual visit can yield the unchanged RGB landmark on one draw.

```sh
# USB commands on accu64.z64: RUN 1407, then RAW 1407
python3 tools/check_rdp_blender_map.py report.bin --check-rgb --summary
```

The fixture emits a 47,176-byte raw USB packet.
The decoder retains each RGBA16 sample, its RGB bits and its stored
high coverage bit separately. Omit `--summary` for the row maps and
matched seed, background, predecessor, target, sync and prefix
comparisons. `--check` verifies completion, guards and the stored
coverage bit. `--check-rgb` adds the qualified RGB landmarks.
[Console qualification](qualification/rdp-raster.md#force-only-blender-memory-rgb-map)

## VI scanout across a pending RDP wrap

ID 1437 compares blank and visible NTSC RGBA16 at the same
halfline 240 transition. A warmed scratch routine starts the offer
schedule 128 Count after detecting the transition, issues all four
offers, and polls for completion at 256-Count deadlines. The live
trial row and rolling sample slots use fixed cached locations. Before
each run, the fixture crosses one field with an empty vertical window,
then restores the active vertical window and settles the selected
horizontal aperture. VI geometry, the private scanout buffer, the CPU
offer schedule, and the RDP inputs stay fixed during measurement.
The RSP stays halted, with AI, PI and SI idle. The guest primes and
acknowledges a clearing list before each trial.

The drawn workload contains 24 one-cycle textured, shaded and Z-writing
opcode `0F` triangles in each lobe, separate patterned RGBA16 tiles,
and a single FullSync at the final END. The upper and successor triangles
write distinct color and depth markers. They use generated geometry and
private buffers. The upper END is followed by a lower START and END while
the upper range is active. The linear control offers the same successor
bytes through END alone, with a timed sham at the START deadline.
Equal-length NOP lobes and a one-qword drained predecessor with an
independent FullSync provide separate fetch and dispatch controls.

The opcode comparison adds wide and half-width shade-and-texture
`0E` triangles with the same 27/29 covered row extents. It uses the
one-cycle mode word `005041C8` and omits the four Z-coefficient words.
Two NOP qwords pad each triangle slot. The paired `0F` uses the same
color, coverage, texture uploads and mode with four zero Z words.
FillRect uses the matching bounding boxes and NOP padding instead of
triangle or texture work. All six new recipes keep the original offered
byte counts and END deadlines and run both linear and wrapped. The
original Z-writing `0F` and both inert recipes remain in the same ROM.

The packet retains actual write brackets, a sample before the successor
offer, START-only and START/END samples, and raw DPC and MI state around
pending-clear, first successor CURRENT, terminal CURRENT and raw DP.
The signed comparison uses corresponding blank and visible visits on
each cold boot. It reports the terminal-to-IRQ interval independently
and checks completed color, Z, source hashes, guard words and ACK.
The two triangle encodings must produce identical surfaces at each
width. Their depth hashes and the FillRect depth hashes must match the
cleared control. The decoder also reports signed wide-minus-short and
`0E`-minus-`0F` intervals per visibility and signed differences in their
scanout penalties.

```sh
# USB commands on accu64.z64: RUN 1437, then RAW 1437
python3 tools/check_rdp_vi_wrap.py candidate.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

Supply physical packets from the same ROM as the two references.
Use `--report-only` to retain all observations from a failing engine.
Ownership, signed timing and functional discrepancies are reported
separately. Version 1 packets from the original three-workload ROM
still decode against their original references.
The ROM scores every visible-minus-blank interval for each
workload and layout. It checks ownership and render witnesses on
every visit.

Add `--check-blank-terminal` with the same physical references to
compare absolute first-END-to-terminal CURRENT for blank, Z-disabled
`0E` and `0F`. The host comparison checks each width and the paired
wide-minus-half-width interval for linear and wrapped offers. It
pairs the same visit across packets using intersecting beam-relative
START and END brackets, then reports absolute Count bands and signed
residuals. Every visit needs a matching aperture. The two widths
share the 27- and 29-row extents.

[Opcode qualification](qualification/rdp-raster.md#shade-and-texture-across-a-pending-rdp-wrap) ·
[Original qualification](qualification/graphics-scheduling.md#vi-scanout-across-a-pending-rdp-wrap)

### Intermediate CURRENT in no-Z shade-and-texture draws

`RUN 1437 00000001` selects the R0E1 scope. It offers a linear
generated list once with SP halted and AI, PI and SI idle. It
uses the #1437 one-cycle RGBA16 opcode `0E` geometry and mode
`005041C8`. The two widths cover the same 27 rows and use the
same command slot size. The short and long lists contain 12
and 48 triangles. Every arm primes the texture before the
timed offer. After every six triangles, the texture arm
repeats SetTextureImage, SetTile, LoadSync, LoadBlock and
PipeSync. The resident arm fills those qwords with NOPs.
Command length, addresses and final output are paired within
each footprint and list length.

Each trial settles visible scanout or crosses a vertically
empty field and stops VI after alignment. It opens from the
measured edge into halfline 240. The fixed cached sampler
records the END write and an initial DPC ownership and MI
snapshot. Subsequent observations poll one register at a time.
Independent visits watch the first and last triangle groups,
the adjacent texture slots, the FullSync boundary, terminal
CURRENT and raw MI.DP. The two passes reverse visit order.

Each intermediate cut keeps the last read below the target,
the first at or above it, the last read at that value, and the
first greater value. The decoder distinguishes the requested
cut from the actual command and byte where CURRENT holds.
It reports crossing brackets and dwell bounds separately and
keeps signed comparisons at intersecting launch phases. The
guest checks command, texture, depth and color hashes,
sentinels, ownership and IRQ/ACK behavior. Timing remains an
observation.

```sh
# USB commands on accu64.z64
# RUN 1437 00000001
# RAW 1437
python3 -B tools/scope_mailbox.py select accu64.z64 no-z-current.z64 1437 00000001
python3 -B tools/check_rdp_0e_retirement.py report.bin --check
```
[Console qualification](qualification/rdp-raster.md#intermediate-current-in-no-z-shade-and-texture-draws)

#### Equal word coverage across different scanline counts

`RUN 1437 00000002` selects R0E2. The generated 0E edge
packets use vertical edges with Ymid equal to Ylow so the
upper spans cover a rectangular footprint. At the same
destination origin and 256-pixel stride, the 96×24 and
48×48 footprints each paint 576 aligned 64-bit RGBA16
words per draw. The 48×24 footprint keeps the wide
arm's 24 rows and paints 288 words. Each arm plays 48
identically placed draws with the same resident TMEM,
padded command slots, one mapped END offer and a final
FullSync.

The observer reuses the stopped and settled visible
halflines and samples CURRENT at START+720 inside
the first draw group. Separate visits bracket terminal
CURRENT and raw MI.DP. Every arm checks the actual pixel
footprint, populated rows, full and partial words, render
hashes, untouched depth and guards after the timed window.
The original R0E1 upload/resident and 12/48-draw profiles
remain available at parameter 1.

```sh
# USB commands on accu64.z64
# RUN 1437 00000002
# RAW 1437
python3 -B tools/check_rdp_0e_retirement.py report.bin --check
```
[Console qualification](qualification/rdp-raster.md#equal-word-coverage-across-different-scanline-counts)


#### No-Z textured mode crossover at fixed geometry

`RUN 1437 00000003` selects R0E3. It pairs the same R0E2
geometry, resident tile, draw bytes, surface addresses and settled VI
phases under two SET_OTHER_MODES words. Both use high word
`EF882C3F`. The original low word is `005041C8` and the alternate
is `00552048`, with image read enabled and force blend clear.
The guest changes only the mode command in the separate setup
list. The three measured draw lists have the same hashes across
modes.

Every arm checks the painted rows and full RGBA16 words, its
mode-specific color hash, untouched depth and guards. Independent
visits retain the +720 draw-only CURRENT cut, terminal CURRENT
and raw MI.DP. Use `RAW 1437` and
`tools/check_rdp_0e_retirement.py --check` for the packet. The decoder
reports the mode contrast and each mode's separate geometry and
scanout contrasts. Color mismatches have a dedicated guest flag
so their timing brackets remain available for comparison.

#### Offered length for aligned and tapered 0E draws

`RUN 1437 00000004` selects R0E4. It crosses the aligned
96×24 R0E2 footprint with the original R0E1 taper (108×27
nominal), using 12, 24 and 48 draws. Both use resident TMEM
and `EF882C3F 005041C8`. Each list starts at the same physical
address and is exposed by one END. The first 12 draw slots
and their resident NOP groups match byte for byte across
lengths within each shape. A final FullSync occupies the
first qword after the last offered group.

Stopped and settled visible VI visits reuse the fixed
halfline-240 launch and sampler. Separate visits retain
arrivals and dwell at the shared CURRENT thresholds
START+720 and START+1816, both inside a draw slot, as well
as terminal CURRENT and raw MI.DP. Each partial visit
reports the actual landed cursor. The guest grades the
accepted range, fresh IRQ and ACK, command and common
prefix hashes, mode-specific input, the shape's color
hash, untouched depth and the surface guards.

Use `RAW 1437` and
`tools/check_rdp_0e_retirement.py --check` for the packet.
The decoder retains signed intervals by length, shape
and VI state with the actual launch intersections. R0E1,
R0E2 and R0E3 retain their existing selectors.

#### Color-word alignment in resident 0E draws

`RUN 1437 00000005` selects R0E5. With VI stopped, it
translates the aligned rectangle and the original tapered
footprint by 0, 1, 2 and 4 pixels. Every arm offers 24
draws from the same command address at the same halfline-240
deadline. The framebuffer base, pitch, resident TMEM and
`EF882C3F 005041C8` stay fixed. Only the three horizontal
edge coordinates change in each triangle slot.

Each reciprocal visit has a separate observer for CURRENT
at START+720, at START+1816, at terminal CURRENT, or for
raw MI.DP. The ROM checks every occupied pixel, recentered
color with its screen-position dither, the normalized list
hash, depth, surface guards and IRQ acknowledgement. It
exports full and partial RGBA16 destination words and the
actual landed cursor offsets. At matched terminal and IRQ
apertures, it grades the order of the translated cases
established by original hardware.

Use `RAW 1437` and `tools/check_rdp_0e_retirement.py --check`
to inspect the signed pair differences. The four-pixel
translation preserves alignment and changes the destination
address. R0E4 retains the independent offered-length controls.

#### Framebuffer origin and screen X in resident 0E draws

`RUN 1437 00000006` selects R0E6. It reuses the R0E5
24-draw resident lists, stopped VI, beam-aligned END and
four independent observers. It crosses screen X +0/+4
pixels with a color-image origin +0/+8 bytes. The color
pitch is 512 bytes, and the backing surface is cleared
and guarded at the original address before either origin
is bound in the same primer slot.

At RGBA16, X+4 with origin+0 and X+0 with origin+8 cover
the same physical bytes. Each visit exports the actual
SetColorImage words, first changed physical address and
exclusive last painted address. The guest checks every
pixel, the recentered color and command hashes, depth and
guard data, terminal CURRENT and the interrupt ACK. The
matched physical pair must have overlapping terminal and
raw MI.DP timing brackets. The guest also scores the
observed order of the three placements for each shape.

Use `RAW 1437` and `tools/check_rdp_0e_retirement.py --check`
to compare signed screen-shift, origin-shift, same-destination
and interaction intervals within each launch cohort. R0E5
remains available at parameter 5.

#### Color origin phase in resident 0E draws

`RUN 1437 00000007` selects R0E7. Both R0E6 shapes use the same
24 resident-texture draws and fixed screen X, pitch and command
address. The primer selects nine RGBA16 color origins from
`001B6820` through `001B6860` in eight-byte steps. Each visit clears
and guards the original backing surface and stops VI after aligning
to halfline 240. The linked sampler reuses the R0E6 END gate and
separate CURRENT +720, CURRENT +1816, terminal CURRENT and raw MI.DP
visits in reciprocal order.

The guest checks the translated pixel footprint, the recentered
color, the command, texture and depth hashes, and terminal IRQ and
ACK. It verifies common launch apertures and scores the R0E6
terminal and interrupt timing order at +0, +8 and +16 for each
shape. Later origins are timing observations. The +64 case is
designated for holdout comparison.

The decoder compares each origin with +0 and with its preceding
eight-byte step. Cumulative intervals subtract the earlier signed
shift from the later shift only when the independent visits share
a launch aperture and any compared intermediate reads land at the
same CURRENT. It retains both actual landing offsets and the raw
Count brackets. Use `RAW 1437` or the cold scope mailbox.

```sh
python3 -B tools/check_rdp_0e_retirement.py --check report.bin
```

#### Image-read control at matched color origins

`RUN 1437 00000008` selects R0E8. It holds R0E7's stopped-VI launch,
512-byte pitch, resident texture, command bytes and both shapes. The
primer uses `EF882C3F 005041C8` or `EF882C3F 00504188`, changing
only IMAGE_READ_EN. Both shapes cross origins +0, +8 and +64.
The rectangle also compares +40 and +56, which touch equal numbers
of aligned destination groups in R0E7.

Separate reciprocal visits record the first and second CURRENT cuts,
terminal CURRENT and raw MI.DP. The guest checks the painted footprint,
the command and texture hashes, unchanged depth, ACK and the paint
witnesses for each mode. Read-enabled draws retain the exact recentered
color hash. Read-disabled visits retain the hash and palette, and score
the observed pixel colors and footprint. Their color hash can vary
across visits with the same inputs.

The decoder reports each origin contrast independently and subtracts
the enabled contrast from the disabled contrast only for a shared
launch aperture and equal intermediate CURRENT. The guest scores the
sign of that interaction at the terminal and interrupt cuts for +0/+8
on both shapes and +40/+56 on the rectangle. The +64 placement remains
a holdout. R0E7 is still available under parameter 7.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 r0e8.z64 1437 00000008
python3 -B tools/check_rdp_0e_retirement.py --check report.bin
```

#### Pixel-level RGB source control

`RUN 1437 00000009` selects R0E9. It uses R0E8's one-cycle
RGBA16 mode words `EF882C3F 005041C8` and `EF882C3F 00504188`.
VI is stopped after an empty field. The three aligned 16×3
opcode 0E rectangles share a white texture and black shade
with half alpha. The force blender weights the incoming RGB
and the memory RGB by input alpha and its inverse.

A read-enabled donor draw uses one of two red or blue lane
ramps. The destination has separate green tags for the row,
64-bit word and pixel lane. An additional donor control
recolors untouched words directly before and after its
rectangle. Every list has a PipeSync before switching from
donor to destination. It places either a PipeSync or an
equal-size NOP between the two same-state destination draws.
Only ColorImage moves by eight bytes for the origin control.

Two reciprocal visits run the read-enabled controls before
the read-disabled draws. The ROM checks the donor and
read-enabled destination colors, every untouched pixel,
terminal CURRENT, the fresh MI.DP assertion and its ACK.
The disabled arms check the neighboring-word and donor-lane
RGB bands by physical word parity. A draw may show the
neighboring color in both word classes. For each donor,
neighbor color and origin, both destination draws must show
the alternating pattern across the reciprocal controls.

The decoder retains every packed pixel in order, including
the stored high coverage bit, and the physical address of
each row. It compares the overlapping physical pixels after
the origin shift. END-to-observation Count and raw DPC and MI
values are retained. Timing does not determine the grade.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 r0e9.z64 1437 00000009
python3 -B tools/check_rdp_0e_color_latch.py --check report.bin
```

[Console qualification](qualification/rdp-raster.md#pixel-level-rgb-source-control)

#### Donor word and traversal control

`RUN 1437 0000000A` selects R0EA. It retains the R0E9 command and
surface placement and tests the original and +8-byte destination
origins with image reads enabled and disabled. The two untouched
64-bit words on each side of every donor row have distinct
RGB555 tags. The palettes change independently on the leading
and trailing sides. Each tag encodes the row, word and halfword
lane, with even RGB components for a unique half-strength value.

The donor's reciprocal traversal switches the major edge and
the orientation bit while preserving the 16×3 coverage, texture,
shade and donor seed. The destination commands remain the same.
Each recolor pair has identical command bytes and the guest
checks their hashes across visits. It verifies the donor and
read-enabled pixels, untouched tags, texture, terminal CURRENT
and raw MI.DP and ACK.

The disabled forward arms score the immediate trailing word's
lane tags at even destination words and the halved donor lanes
at odd words. A draw can use the trailing word in both word
classes, with an alternating witness required across reciprocal
visits. The reversed donor arms score equality with the donor
RGB readback and the stored high coverage bit at each destination
pixel. The decoder retains all ordered pixels, stored coverage,
tagged source addresses and draw occurrence counts. It compares
only overlapping physical pixels for the destination shift.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 r0ea.z64 1437 0000000A
python3 -B tools/check_rdp_0e_color_latch.py --check report.bin
```

[Console qualification](qualification/rdp-raster.md#donor-word-and-traversal-control)

#### Mapped triangle and command frontier

`RUN 1437 0000000B` selects RDS1. With H_START closed and VI stopped
after an empty field, the CPU offers a fixed mapped list from idle.
An independently completed primer clears the surfaces and makes the
texture resident. The measured range starts with a 22-qword
prefix and has two 256-qword NOP tails and a terminal FullSync.
The prefix is all NOPs, a 20-qword 0E triangle followed by two
NOPs, or a 22-qword 0F triangle with depth compare and update.
Both draw types cross a 16×4 footprint with a 192×88 footprint.
The list base and tail bytes stay fixed.

Primary visits each read one DPC tuple at a fixed Count cut.
CURRENT, STATUS, accepted END and raw MI have individual apertures.
A denser set of cuts covers the large draws' frontier advances.
Separate visits record one uncached first- or last-row color word
or bracket either terminal CURRENT or raw MI.DP with a single-register
poll. The decoder retains plateau lengths, each read aperture,
and signed differences between the separately measured endpoints.

An END-only arm offers the second NOP range and FullSync at +768
Count while the large 0E frontier is held. Its late counterpart
offers the same range at +28,672 Count. A separate last-row tap
checks publication before the late offer. The NOP-only arms
use the same split schedules. The guest checks the fixed plateau,
early acceptance, late first-range drain, completed color and
depth footprints, guards and IRQ ACK. The original
[#1432 paint-tail control](#rsp-range-handoff-after-upper-fetch-with-paint-outstanding)
continues to isolate RSP successor acceptance after the first
range has fetched.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rds1.z64 1437 0000000B
python3 -B tools/check_rdp_command_slots.py --check report.bin
```

[Console qualification](qualification/rdp-raster.md#mapped-triangle-and-command-frontier)

#### One SP read across matched mapped END offers

`RUN 1437 00000015` selects SSP1. It uses the RDS1 large 22-qword
textured Z triangle, a same-size inert prefix, and two 256-qword
tails. The primer completes before START and leaves the same
starting texture, color, and depth in each visit. Two inert
SetPrimColor tags mark the qword immediately after START+400
and the start of the successor range. FullSync remains last.

The CPU offers the first range and extends END at +768 Count.
It also programs a single 320-byte RDRAM-to-DMEM transfer at a
selected phase. The RSP stays halted. A reciprocal sham writes
the unchanged SP_MEM_ADDR at the same slot. The source addresses
start in the same 2 KiB page and differ in whether the descriptor
crosses its end. Open and closed H_START use the same progressive
beam and vertical window. Each cohort starts after an empty field.

The warm observer records the actual first END, extension, and
SP offer brackets. Separate visits track first CURRENT movement,
the qword after START+400, a plateau CURRENT sample, first and
last row color, first row depth, SP BUSY, terminal CURRENT, and
raw MI.DP. An independent END readback brackets successor acceptance
at the SP phase near early paint. The early and late paint probes read only one halfword
address per visit. A last negative and first positive read bound
an observed transition. A first read that is already positive
has only an upper bound. Inert pixel visits retain their unchanged
word and time of observation. Late draw observers start near the
plateau exit measured by the scout. The sampler gives the scheduled
stores priority when its next load would approach an offer.

The qword after START+400 is a public fetch witness. Compare the
independent plateau sample and the fetch crossing before assigning
it to FIFO reuse on a given arm. The decoder preserves all raw
reads, absolute Count, bracket overlap and signed active-minus-parked
comparisons. The functional checks cover copied data, guards, final
color and Z, terminal cursors, and interrupt acknowledgement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ssp1.z64 1437 00000015
python3 -B tools/check_rdp_single_sp.py --check report.bin
```

#### Mapped FIFO credit and first-row color

`RUN 1437 0000000C` selects RFC1. It uses the RDS1 large 0E and
0F draws, primer, resident texture, color and depth addresses,
and timed CPU observer. The RSP is halted and VI is stopped
after an empty field. One END offers the entire list. The
2 KiB-aligned START adds 0 or 5–10 NOPs ahead of the draw.
The inert control holds the same list length, two long NOP
tails and final FullSync. The shifted START puts the next page
at START+440 and repeats 5, 6, 7 and 8 leading NOPs.

Each cut reads CURRENT first and retains separate Count
brackets for DPC STATUS, accepted END and raw MI. In separate
visits, one uncached read samples the entry pixel at each
early cut. For the aligned 0F with no leading NOPs, reciprocal
visits compare entry and far pixels on the same first covered
row at +256, +384, +512, +640 and +896 Count. Each visit checks
the completed surfaces, terminal cursor, raw interrupt and ACK.
The guest grades the observed late frontier and qualified
first-row states. Earlier and partial-burst observations keep
their actual apertures and signed cursor differences.

```sh
# USB commands on accu64.z64: RUN 1437 0000000C, then RAW 1437
python3 tools/check_rdp_fifo_credit.py report.bin --check
python3 tools/scope_mailbox.py select accu64.z64 fifo-credit.z64 1437 C
```

[Console qualification](qualification/rdp-raster.md#mapped-fifo-credit-and-first-row-color)

#### Staggered CPU and RSP reads of one mapped range

`RUN 1437 0000000D` selects RSC1. It offers one 8 KiB mapped
list of NOPs ending in FullSync, with SP DMA idle. The same
visible RGBA16 scanout, command image and halfline-192 launch
serve all visits. A fixed cached CPU image warms its instructions
and sample area before the beam gate. It brackets HALT release,
the END write and the accepted END echo separately.

The CPU uses the same sixteen cuts at 256-Count spacing in
halted, running arithmetic-sham and running CURRENT-observer
visits. Four offsets move the sampling train by 0, 64, 128 or
192 Count. Each pair reverses which processor reads CURRENT
first. The RSP runs resident code and stores its samples in DMEM.
An indexed SP signal identifies each request and its completion.
The CPU samples status around its own cut and opens the RSP
request either before or after it. The running sham replaces the
RSP CURRENT read with one `ORI` at the same IMEM address. All
other instructions and the CPU's observation schedule are shared.

The packet retains actual Count and beam apertures, both observed
cursor sequences, and independent terminal CURRENT and raw MI.DP
brackets. A final settled check verifies the DPC cursor, the
interrupt and ACK, the command hash and the backing guard.
Read-order uncertainty and missing tagged RSP replies are visible
per slot. The guest grades integrity and completion. The decoder
compares signed cursor differences at intersecting apertures and
retains signed terminal and IRQ intervals.

```sh
# USB commands on accu64.z64: RUN 1437 0000000D, then RAW 1437
python3 tools/scope_mailbox.py select accu64.z64 stagger.z64 1437 D
python3 tools/check_rdp_staggered_clock.py report.bin --check --summary
```

[Console qualification](qualification/rdp-raster.md#staggered-cpu-and-rsp-mapped-fetch-observations)

#### Long mapped fetch with open and closed scanout

`RUN 1437 0000000E` selects RFB1. Its SP stays halted and
it offers the RSC1 8 KiB NOP range at `001B3800–001B5800`,
including the same final FullSync. The NTSC timing registers,
RGBA16 format, 320-pixel stride and origin `001D3800` are shared.
Before each visit the CPU disables VI pixel type for at least
4,096 Count in vblank, writes the requested H_START and restores
the format. The closed arm writes zero, and the open arm writes
`006C02EC`. Both settle before the 190-to-192 halfline edge.
Refresh stays enabled, and AI, PI and SI are idle.

The warmed RSC1 CPU observer runs at the same installed address,
including the same CURRENT and raw MI read instructions. The
only edited instruction fields set the nominal END deadline
(+144 or +272 Count after the sampled beam edge) and first
CURRENT deadline (+32 through +304 in 16-Count steps, with
+336 and +400 holdouts). Each trace retains all sixteen cuts
with the original 256-Count spacing. The +208, +272, +336 and
+400 cuts at the original END phase reproduce the original
halted CPU-first schedule. The second visit reverses launch,
cut phase and open/closed order.

The packet preserves the vblank reset witnesses, actual Count
brackets for END and echo, unsigned DPC CURRENT and raw MI at
each cut, final device guards and command hash. The decoder
compares signed visible-minus-closed results only at compatible
apertures. It derives observed 2 KiB crossing, terminal CURRENT
and raw MI.DP intervals separately. Overlapping bounds and
cross-visit disagreements remain in the report.

```sh
# USB commands on accu64.z64: RUN 1437 0000000E, then RAW 1437
python3 tools/scope_mailbox.py select accu64.z64 fetch-beam.z64 1437 E
python3 tools/check_rdp_long_fetch_beam.py report.bin --check --summary
```

[Console qualification](qualification/rdp-raster.md#long-mapped-fetch-with-open-and-closed-scanout)

#### First scanout pause with parked SP

`RUN 1437 0000000F` selects RFB2. It reuses the RFB1 command
bytes, START `001B3800`, END `001B5800`, scanout origin
`001D3800` and warm CURRENT load at `801A81E0`. As in RFB1,
each visit resets the VI pixel type during vblank and settles
the open or closed horizontal window before the launch. SP
stays halted and AI, PI and SI stay idle.

Sweep programmed END from +264 to +280 Count in steps of two at
halflines 192 and 194. Each phase runs separate visits with first
CURRENT targets at +48, +64 and +176 Count from the programmed
END. These observe the first pause, the next command parcel
and a later burst aperture. The installed image changes only
the immediates for the beam line, END deadline and first-read
deadline. The original echo and parked-SP reads precede each
CURRENT cut. Later CURRENT and MI.DP checks keep the original
256-Count cadence and have separate brackets.

The opening and closing Count stamps record the realized beam,
offer and read apertures. The decoder compares visible with
closed and the same phase on successive programmed halflines.
A common aperture bounds the CPU observation time and leaves
the relative order of internal grant and publication open.
Each visit checks the range, monotone aligned cursor, final
interrupt and ACK, and command hash and guard.

```sh
python3 tools/scope_mailbox.py select accu64.z64 fetch-pause.z64 1437 F
python3 tools/check_rdp_long_fetch_beam.py report.bin --check --summary
python3 tools/check_rdp_long_fetch_beam.py native.bin --reference cold-a.bin --reference cold-b.bin
```

#### First-span launch and second-row entry

`RUN 1437 00000010` selects RFS1. The 192×88 draw is the
2 KiB-aligned RFC1 0F Z draw with zero leading NOPs, the same
preamble, resident texture, image addresses, two inert tails
and single END. The second draw changes only width to 96 pixels.
VI is stopped after an empty field and the RSP stays halted.

Each visit times one uncached halfword read. The independent taps
are two pixels into row one, the middle, two pixels from the far
edge, and two pixels into row two. Each includes its seed and
settled color word, sampled outside the timed aperture. Separate
visits bracket terminal CURRENT and raw MI.DP. The guest checks
terminal images, depth and command guards, IRQ and ACK, and
physical clear and painted controls around each measured transition.
The decoder retains the actual apertures and the signed width
and row differences in both visit orders.

```sh
# USB commands: RUN 1437 00000010, then RAW 1437
python3 -B tools/scope_mailbox.py select accu64.z64 rfs1.z64 1437 00000010
python3 -B tools/check_rdp_first_span.py capture.bin --check
```

[Console qualification](qualification/rdp-raster.md#first-span-launch-and-second-row-entry)

#### Mapped FIFO fifth and sixth bursts

`RUN 1437 00000011` selects RFB1. It reuses the RFC1 large 0F
Z draw, aligned START, primer, surfaces, resident texture and
single END. VI is stopped after an empty field. Six, eight and
nine leading NOPs are each paired with a length-matched inert
list. Reciprocal visits sample CURRENT once per list at every
eight-Count step from +96 through +160 relative to the END
gate. The tuple also retains separate Count brackets for DPC
STATUS, accepted END and raw MI, with terminal cursor, image
hashes, guards and ACK checked after the aperture.

The decoder reports the last observed cursor below and first
observed cursor at or beyond +328, +408 and +480. Each endpoint
is a Count bracket from its own visit. A cursor sampled beyond
a threshold remains recorded at its actual offset. The paired
cursor contrasts require intersecting offer-relative Count
brackets. The guest checks timing, list acceptance and matched
final witnesses. The early burst offsets remain raw measurements.

```sh
# USB commands: RUN 1437 00000011, then RAW 1437
python3 tools/scope_mailbox.py select accu64.z64 rfb1.z64 1437 E
python3 -B tools/check_rdp_fifo_bursts.py capture.bin --check
python3 -B tools/check_rdp_fifo_bursts.py native.bin --reference console.bin
```

[Console qualification](qualification/rdp-raster.md#mapped-fifo-fifth-and-sixth-bursts)

#### Crossed START and leading NOPs in the mapped FIFO

`RUN 1437 00000012` selects RFB2. It uses the RFB1 0F draw,
primer, surface addresses, resident texture and cached observer.
The two START values are `1b3900` and `1b3910`. The first six
80-byte reservations fit in their common 2 KiB page. Six and eight
leading NOPs give four draw arms. The early START with eight NOPs
and the late START with six place the same triangle at `1b3940`.

Each START has one inert list with fixed bytes and length. Both
reciprocal visits take one CURRENT sample per aperture at the seven
eight-Count steps from +96 through +144. They retain separately
bracketed STATUS, accepted END and raw MI, then check terminal
CURRENT, the full image hashes, guard words and ACK. The decoder
joins the same-triangle and same-lead comparisons on intersecting
offer-relative Count brackets. It reports signed cursor deltas,
deltas with the matched inert contrast subtracted, and threshold
brackets at +328, +408 and +480. These timing comparisons remain
observations, including cuts that give inconsistent bounds across
independent visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rfb2.z64 1437 00000012
python3 -B tools/check_rdp_fifo_bursts.py capture.bin --check
```

[Console qualification](qualification/rdp-raster.md#crossed-start-and-leading-nops-in-the-mapped-fifo)

## VI scanout and paced FullSync

IDs 378 and 379 compare the latency from the final CPU write to
DPC_END to the first MI.DP assertion. The test builds an original
RDRAM list of eight 320×240 fill rectangles with PipeSync between
draws and a sole FullSync at the end. Four END writes expose two
draws at a time. The guest aims for offsets 0, 2,048, 4,096 and
6,144 Count from START and records the bracket of every write.

Each pair starts at the same VI halfline, 192 for ID 378 and 416
for ID 379. The VI control and 16-bit depth stay fixed, with
H_START either zero or set to the visible window. VI scans a
private buffer separate from the RDP render target. AI stays
disabled, the SP stays halted, and MI.DP delivery is masked so
the CPU can poll and acknowledge it directly. The fixture starts with a
full field with vertical fetch disabled, then enables its scanout window
in vertical blank. Teardown waits for vertical blank before stopping a
visible field. Each arm switches H_START
during vertical blank and lets the setting settle for a full field.
Each mode draws a warmup list before four measured pairs alternate which
arm runs first. The warmups verify completion and payload. The measured
draws also enforce the END offer schedule. The final framebuffer corners
and drained DPC cursors verify that each list finished.

For each arm, the latency bracket subtracts the latest possible
END write from the earliest possible DP assertion at its lower end
and uses the opposite endpoints at its upper end. The paired
contrast subtracts the blank interval from the visible interval.
Each of the four contrast midpoints must pass independently.
The result row uses quarter Count units. Positive
values mean scanout delayed FullSync. The raw samples retain the
register and Count brackets separately.

Both IDs collect all eight samples in the same scratch view at
`0x801A8250` and copy the trace to resident storage after grading.
Writing directly to the retained array made the result depend on
its D-cache indices. In one layout the fourth blank sample fell at
`0x8014FE40`, in the index range used by the guarded stack. That
draw alone completed over 200 Count later. The END offers stayed on
schedule. A cache conflict changing traffic during the draw is a
plausible explanation. The captures do not identify a particular
eviction or RDRAM grant.
[Raw report format](results.md#text)

| ID | Launch halfline | Accepted visible minus blank per pair |
| --- | ---: | ---: |
| 378 | 192 | +43,000 to +45,000 Count |
| 379 | 416 | +30,250 to +32,250 Count |

The same N64 calibration applies to the synthetic fill list at startup
and on reruns. Earlier builds changed H_START at arbitrary scanlines and
produced negative or near-zero contrasts despite matching VI register
settings. Switching during vertical blank produced consistently positive
contrasts with the same fill and visible timings.
The distinct parked graphics-list experiment measured
a positive contrast on N64, and the live game observer found
prior graphics still busy at the next audio launch. The live
ordering depends on the launch and bus history as well as the
renderer. [Console qualification](qualification/rdp-commands.md#vi-scanout-and-paced-rdp-fullsync)

Earlier cold runs changed the scanout and fill buffer placement across
physical RDRAM banks. Those observations retain their original setup and
bounds. See the [refresh audit](refresh.md).

#### Mid-field VI writes with live DPC traffic

`RUN 1437 00000013` selects VDT1. It starts from settled NTSC
RGBA16 scanout at halfline 400 with the VHS1 horizontal window
and X scale. The cached sampler offers a new mapped list at
+2080 Count and targets the VI store at +2420. H_START zero
pairs with an H_START rewrite. Clearing just the two VI_CONTROL
pixel-type bits pairs with a VI_CONTROL rewrite. All four stores
issue at the same cached PC.

A generated resident-TMEM workload draws 48 aligned, textured
0E triangles with Z disabled, using OtherModes `00552048`.
The fetch control replaces its command words with NoOps through
the same final FullSync, retaining the list length and physical
addresses. Each treatment receives an independent terminal
CURRENT observer and an independent raw MI.DP observer. A third
visit runs the VHS1 first, eighth and 64th load cuts at +2644
using the fixed 1 KiB dependent ring. The ring also runs with
DPC parked and no END offer.

The packet retains the preceding beam and write brackets, the
pre-write CURRENT, END and status, and post-observer VI echoes.
It retains the MMIO edge brackets, ring pointers, terminal
cursor and raw interrupt ACK, and the command, color, Z and
surrounding guards. Visit order reverses on the second pass.
The guest scores the resolved draw timing contrasts, the
NoOp comparison and the parked pixel-type ring contrast.
The decoder also identifies pairs with identical pre-write
CURRENT, since command fetch can vary at intersecting phases.
[Physical qualification](qualification/rdp-raster.md#mid-field-vi-writes-with-live-dpc-traffic)

```sh
python3 tools/scope_mailbox.py select accu64.z64 vi-transition.z64 1437 00000013
python3 tools/check_rdp_vi_transition.py capture.bin --check --json vi-transition.json
```

#### Live VI writes with different amounts of draw work

`RUN 1437 00000014` selects VDT2. The 12- and 24-draw lists
share VDT1's aligned 96×24 geometry, resident TMEM, OtherModes,
surfaces, and first-12-draw command prefix. Both use the
original halfline-400 END aperture. The VI store issues at
the original target or 12,288 Count later in the same stream.
The installed sampler uses the same instruction addresses.
Only the pre-write, write and poll deadlines move at the later gate.

H_START zero and pixel-type zero each pair with a same-register
rewrite. Terminal CURRENT and raw MI.DP are measured on separate
visits in reciprocal order. The guest scores the two effects
within each measured frontier and records the pre-write cursor,
beam and signed timing brackets. The packet verifies the command
prefix, full lists, texture, surfaces, guards and final DP ACK.
VDT1 provides the original 48-draw, NoOp and parked holdouts.

```sh
python3 tools/scope_mailbox.py select accu64.z64 vi-remaining.z64 1437 00000014
python3 tools/check_rdp_vi_transition.py capture.bin --check --json vi-remaining.json
```

### VI scanout and the post-END fetch cursor

ID 1478 extends the paced FullSync setup
with a mixed workload and direct post-END cursor observations. The
original list contains 96 textured shade+Z triangles and 24 LoadBlocks
over two synthetic RGBA16 textures. The list, texture, color, depth and
VI buffers stay at the same addresses in every arm. Scanout uses its
own 320×240 buffer, with AI idle and the RSP halted. H_START changes
during vertical blank and the new mode settles for a full field.

The CPU brackets its START and 26 END writes. END offers begin 384 Count
after the observed VI edge, at intervals of 8,192 Count. Four reciprocal
pairs start at each of halflines 192 and 416. The final END adds the sole
FullSync. The guest samples CURRENT, END, STATUS, raw MI and the beam
just before and just after final END and at offsets of 65,536 and
147,456 Count afterward. Each snapshot brackets sequential MMIO reads.
The polling after the last cut separately brackets CURRENT reaching END
and the first raw MI.DP assertion. The guest acknowledges DP and checks
color, depth and untouched memory guards.

On the main ROM, send `RUN 1478`, then `RAW 1478` over USB.
The fixture sends a 10,952-byte raw USB packet.
`python3 tools/check_rdp_vi_fetch.py report.bin --check` verifies completion,
output and matched setup. The JSON includes each offer and snapshot,
signed visible-minus-blank unread bytes, terminal fetch and IRQ latency
brackets and the CURRENT-to-IRQ tail. `--summary` pools the observed ranges
by launch phase. `--check-scanout` requires raw DP clear at both delayed
cuts, more unread bytes in the visible arm at each cut, and later
terminal CURRENT and raw DP. It scores the direction of each contrast.
[Console qualification](qualification/rdp-commands.md#vi-scanout-and-the-post-end-fetch-cursor)

#### First sampled cursor visits and in-flight surfaces

ID 1479 holds the original command bytes, physical
buffer addresses, END schedule and two launch halflines fixed. It runs
two reciprocal visits per phase with three CPU sampling schedules.
Sparse sampling retains the original cuts. Cursor-only sampling reads
CURRENT after each nonfinal END write and polls it between the original
post-final cuts. The third schedule adds four uncached color and four
depth reads on each landmark crossing. The cursor-only arm retains the
same small Count aperture around the omitted surface reads.

The landmarks are the ends of group 8, the first cyan triangle,
the first cyan group, group 20 and the list. For each, the packet keeps
the last sample below the landmark and the first sample at or beyond
it. The first eligible END offer tightens the lower bound. The decoder
reports the bracket width, exact hits and overshoot when a sample passes
the landmark. If one sample crosses multiple landmarks, they share the
same observation. Before and after each readout, the guest separately
brackets CURRENT, END, STATUS, raw MI and the beam. Yellow and cyan words
witness completed texture use. The sampled depth words also track changes
from later overlapping draws to the same footprints.

On the main ROM, send `RUN 1479`, then `RAW 1479` over USB.
Run `python3 tools/check_rdp_vi_visits.py report.bin --check` on its
31,476-byte packet. The decoder verifies matched setup, final colors,
depth, guards, DP acknowledgment and the cursor brackets. It reports
signed visible-minus-blank landmark latencies and signed changes to
terminal CURRENT and raw DP from adding either sampling schedule.
Use `--summary` to pool the ranges. `--check-visits` additionally checks
that visible scanout delays each landmark and raw DP, that raw DP stays
clear through every readout, and that the in-flight colors and depth
progression match the console.
[Console qualification](qualification/rdp-commands.md#paced-dpc-cursor-visits-and-in-flight-surfaces)

#### Retained mapped work with a fixed MI polling schedule

ID 1480 uses the same authored
17,904-byte list, mapped addresses and 26 END offers as the
cursor visits fixture. Both scanout modes preserve the NTSC
RGBA16 geometry and start at the same VI halfline. The RSP
remains halted and AI idle. Four reciprocal visits at each
of halflines 192 and 416 cross visible and H_START-zero
scanout with two post-END observers.

Both observers read raw MI at fixed 256-Count slots, starting
256 Count after the nominal final END target. The cursor
observer adds a bracketed CURRENT read after each MI sample
until CURRENT reaches END. The MI-only control uses the same
offer and MI deadlines. Both capture the shared pre-final
state and read the final DPC and surface controls after raw
DP was observed.

The packet preserves all actual END write brackets and the
first post-END CURRENT read, the last nonterminal read and
the first terminal read. It separately retains the raw
MI.DP bracket, MI polling count and maximum polling lateness.
The decoder subtracts the actual final END bracket for fetch
and interrupt latencies. It also reports the signed interval
from terminal CURRENT to raw DP and how adding CURRENT
polling moves raw DP for each scanout mode.

```sh
# USB commands on accu64.z64: RUN 1480, then RAW 1480
python3 tools/check_rdp_vi_retained.py report.bin --check-timing --summary
```

The ROM scores output, guards, the polling schedule and the four
signed visible-minus-blank intervals. The 19,192-byte packet carries
the measured evidence for replay. The summary keeps
the absolute intervals by launch halfline, scanout mode and
observer. In the MI-only arm, fetch and post-fetch intervals
are null because it does not sample CURRENT. Omit `--summary`
for each visit's actual END, CURRENT and raw MI.DP brackets.
[Console qualification](qualification/graphics-scheduling.md#fixed-cadence-retained-mapped-dpc-work)

#### Retained mapped work with AA0 and AA1

ID 1481 runs the same
17,904-byte generated list at the same mapped addresses,
26 END targets and NTSC geometry. Each four-arm visit
crosses VI_CONTROL AA0 (`0x13016`) and AA1 (`0x13116`)
with visible and H_START-zero scanout. The mode and
horizontal window are programmed in vblank and settle for
a field. Launches and observers are the same as in the
fixed MI polling fixture. Visit order reverses each time.

The 37,112-byte packet records the actual VI control and
beam, all END issue brackets, CURRENT and raw MI.DP. The
summary preserves absolute intervals by mode, signed
visible-minus-blank intervals within each AA mode, and
AA0-minus-AA1 differences at the same aperture and
between the two scanout effects. The tail from terminal
CURRENT to raw DP is available from the cursor observer.
The MI-only arm retains the matched polling control.

```sh
# USB commands on accu64.z64: RUN 1481, then RAW 1481
python3 tools/check_rdp_vi_retained_aa.py report.bin --check-timing --summary
```

The ROM scores the device state, schedule, surfaces,
guards, IRQ acknowledgement, and the signed scanout effects
and their cross-AA contrasts. Omit `--summary` to inspect each visit.
[Console qualification](qualification/graphics-scheduling.md#retained-mapped-dpc-work-with-aa0-and-aa1)

#### Intermediate CURRENT with AA0 and AA1

ID 1482 reuses the same 26-offer
textured list, four draw footprints, generated textures and
RDRAM placements. It keeps both observers and the reciprocal
AA0, AA1, visible and H_START-zero visits at halflines 192
and 416. Only the CURRENT observer adds readouts.

After final END, the observer retains changed CURRENT samples
in two 512-byte windows starting at the group 8 and group 20
boundaries. Each record keeps the last lower CURRENT sample,
the first observation of the new address, STATUS, the beam,
a confirming CURRENT read and raw MI on both sides. The
decoder reports matched Count intervals only where all four
arms confirm the same address with raw MI.DP clear. It retains
the actual END write, terminal CURRENT and raw DP brackets
alongside the signed intermediate contrasts. The MI-only arm
uses the same MI polling deadlines.

```sh
# USB commands on accu64.z64: RUN 1482, then RAW 1482
python3 tools/check_rdp_vi_retained_aa.py report.bin --check-timing --summary
```

The 138,488-byte packet uses the same decoder as the terminal
comparison. The ROM timing check also requires confirmed visits to
START+6,016 and START+14,976 and checks the directions of both
visibility penalties and their AA contrast. The full report
keeps every observed address and signed Count bracket available
for further comparisons.
[Console qualification](qualification/graphics-scheduling.md#intermediate-current-with-aa0-and-aa1)

#### Repeated texture uploads at pre-END cuts

ID 1483 reuses the 17,904-byte textured list,
26 END targets, buffer addresses and frame checks from the
retained AA comparison. It runs blank scanout at halflines
192 and 416. An acknowledged priming list loads the same
128-byte first-half RGBA16 source into TMEM in every arm.
The original stream repeats that upload in each of its first
12 groups. The resident-tile arm replaces those 12 LoadBlock
qwords with NoOps. LoadSync, the other setup commands, both
sets of draws and the second-half uploads stay in their
original slots.

At 512 Count before END indices 2, 4, 8, 12, 16 and 25, the
observer brackets CURRENT, END, STATUS, MI and beam, followed
by a separate bracket for the DPC_TMEM counter. The dummy
observer reads DPC_START in place of CURRENT and DPC_TMEM
at the first five cuts, using the same MMIO read count. Both
observers retain the original pre-final CURRENT sample.
The packet records the counter baseline before launch and
the counter after completion. Both observers use the same
post-END polling deadlines for terminal CURRENT and raw MI.DP.

```sh
# USB commands on accu64.z64: RUN 1483, then RAW 1483
python3 -B tools/check_rdp_vi_upload_cuts.py report.bin --json decoded.json
```

The 28,440-byte packet keeps the paired CURRENT differences,
TMEM count and busy witnesses, exact END issue brackets and
signed terminal and raw DP intervals. Use `--summary` to
pool intervals by launch phase and observer.
[Console qualification](qualification/graphics-scheduling.md#repeated-texture-uploads-at-pre-end-cuts)

#### Texture-source row history before a common suffix

`RUN 1483 00000001` selects TRH1. It reuses the generated
mapped shade/texture/Z groups and the surface checks. The 24 prefix
LoadBlocks either read one row throughout or rotate three adjacent
2 KiB rows. The three sources contain identical 128-byte textures at
offset `0x3c8`. Both sequences end on the first row. Only 16 prefix
SetTextureImage address words differ. The suffix has two or 18 groups
using a fixed fourth row and ends with FullSync.

The sampler launches from the halfline-192 transition. Visible
scanout uses the existing 320-wide NTSC configuration. The off
control settles an empty vertical window over a field, aligns
on the live beam, and stops VI before offering any commands. Setup
and three later END offers have fixed deadlines at +1536, +8192,
+16384 and +24576 Count from the closing edge stamp. A warmed fixed
assembly sampler brackets CURRENT, END, STATUS, raw MI and beam
just before the suffix offer. It retains separate last-negative and
first-positive brackets for CURRENT reaching the prefix boundary,
terminal CURRENT, and raw MI.DP. The terminal polling loop holds
its stamps in registers.

The ROM checks the actual offer slots, normalized command and common
suffix hashes, source bytes, full color and depth hashes, guards
and DP acknowledgement. The decoder compares rotated-minus-repeated
within each reciprocal visit, suffix length and scanout state. It
reports elapsed Count from the first END, from the suffix offer,
and from the measured prefix cursor crossing. The prefix cursor
crossing measures command fetch progress. Raster work can remain
live after that mark.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 texture-rows.z64 1483 00000001
python3 -B tools/check_rdp_texture_rows.py report.bin --check
```

#### Triangle-2 depth visibility at the first upload cut

ID 1484 uses the same two command streams,
triangle geometry, texture bytes, list placement and 26 offer
deadlines as the upload-cut cartridge. Each reciprocal visit
crosses the two original surface addresses with copies two MiB
higher. Color and depth move independently, so the matrix includes
both shared regions and both orientations of the split.

Every arm keeps the original pre-offer CURRENT, STATUS, TMEM, MI
and beam snapshots. The cursor-only control adds no surface read.
At the pre-offer-2 cut, six other arms each issue one bracketed
uncached LW immediately after the first CURRENT read. The three
watched words are
a triangle-1 reference at (20,12), early triangle 2 at (144,16),
and late triangle 2 at (138,49). Each read has its own sham at a
word outside the draws in the same depth scanline and RDRAM row.
A second CURRENT and raw MI read bound cursor movement and DP
state through the LW. The next END still uses the original deadline.
Terminal CURRENT, raw DP, ACK, full hashes and guards are retained.

Untimed copies of the original command prefixes calibrate the
depth words after priming, triangle 1, triangle 2 and triangle 4.
The original packed clear value and the triangle-specific Z
values identify each halfword, including a partial update. These
witnesses report when a value is CPU-visible. An unchanged word
leaves the issue time open. A triangle-2 value surrounded by the
same CURRENT establishes publication without cursor advancement
over that observation window.

```sh
# USB commands on accu64.z64: RUN 1484, then RAW 1484
python3 -B tools/check_rdp_vi_upload_visibility.py report.bin --json decoded.json
```

The decoder records the raw values, calibration prefixes, individual
Count and cursor brackets, plus signed read-minus-sham and
read-minus-cursor-only differences by placement, stream and visit.
[Console qualification](qualification/graphics-scheduling.md#triangle-2-depth-visibility-at-the-first-upload-cut)

#### Retained 0F depth alignment and draw cadence

ID 2476 (RZA1) reuses the #1482–1484 0F triangles A (92×32),
B (96×36), C (112×40) and D (88×34) at their original positions.
Each measured list repeats one shape with flat, decreasing Z and a
resident copy of its original texture. It retains the 256-pixel
RGBA16 pitch, shaded texture combiner, and other modes
`EF882C3F 00552078`. The five setup qwords per four draws keep
their original positions, with a NoOp in the resident LoadBlock
slot. Each list has one terminal FullSync.

VI runs in AA0 at halfline 192 with H_START zero. From the closing
beam stamp, a fixed warmed sampler offers the 40-byte setup at
+384 Count and the draws at +8,576. It logs both write brackets
and a pre-draw CURRENT/STATUS/MI bracket. Independent visits
poll either CURRENT or raw MI.DP every 64 Count, with the last
negative and first positive reads stored after the capture. When
the first poll already sees terminal CURRENT, the draw offer
provides its lower bound. The color and Z pointers use the
64-bit alignment described in the programming manual.
[RDP synchronization](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-02.html) ·
[Image alignment and Z format](https://jrra.zone/n64/doc/pro-man/pro15/15-05.htm)

Parameter 1 crosses eight simultaneous +0…+56 byte shifts with
eight draws of each shape, in 8-byte steps. Shared starts are color
`0x1bb820` and Z `0x1cc020`. Split moves Z to `0x3cc020` before
applying the shift. At offset zero, it also measures 1, 2 and 16
draws on both placements. The reciprocal run reverses the whole
schedule. The guest checks output hashes across alignments,
an interior color and compressed Z value, exterior pixels,
guards, and IRQ acknowledgement. It grades the strong signed
phase contrasts and original-placement length controls.

The compact Default case compares the original and +32 shared
placements of shape A with eight draws, using reciprocal raw
MI.DP visits. The full selector retains independent CURRENT and
MI.DP brackets for all four shapes. The original #1482–1484
selectors keep their schedules.

```sh
# USB commands: RUN 2476 00000001, then RAW 2476
python3 -B tools/scope_mailbox.py select accu64.z64 rza1.z64 2476 00000001
python3 -B tools/check_rdp_retained_z.py cold-a.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#retained-0f-depth-alignment-and-draw-cadence)

#### Retained 0F depth span boundaries

**#2480 RZB1** uses RZA1's resident texture, shaded 0F mode
`EF882C3F 00552078`, decreasing all-pass Z, surface bases and
two pinned END offers. It holds H_START at zero with AA0 running
and takes independent terminal CURRENT and raw MI.DP timestamps.
The same sampler and Count brackets serve both tests.

The main matrix draws eight identical 32-row spans. Their left
edges are at byte phases 0, 8, 24, 32 and 56 modulo 64 in
both RGBA16 and Z. For each left edge it sets the right edge just
before, exactly at and one pixel beyond a 32-byte or 64-byte
boundary. The two endpoint groups sit in the next 64-byte block.
The upper minor edge has zero slope in the same 0F command slots.
Every visible color and depth pixel and the surrounding clear
pixels are checked, including the two halves of a partially
covered 32-bit word.

The equal-width arms fix the span at 32 pixels. Phase 0 and phase
32 both touch eight 64-bit words and cross one 32-byte boundary
per row. Phase 32 crosses a 64-byte boundary as well. Phase 8
adds a 32-byte boundary relative to phase 32 with the same count
of 64-byte crossings. Two controls step the pitch from 512 to
520 bytes, rotating the phase by 8 bytes per row. The original
sloping shape A and the aligned straight span retain the 1/2/8/16
draw series. Each full arm runs in both orders, on the shared
and split placements, with the same independent timing observers.
The two planes share the same geometric phase. Color stays at
`0x1bb820`. The depth base is `0x1cc020` for shared placement
and `0x3cc020` for split placement.

The Default row uses one forward set of three equal-width shared
arms with the independent DP interrupt observer. It checks the
absolute interrupt intervals and the two signed crossing contrasts.

[RDP Command Summary, Triangle Commands](https://hcs64.com/files/RDP_COMMANDS.pdf#page=12) ·
[Image alignment and Z format](https://jrra.zone/n64/doc/pro-man/pro15/15-05.htm)

```sh
# USB: RUN 2480 00000001, then RAW 2480
python3 -B tools/scope_mailbox.py select accu64.z64 rzb1.z64 2480 1
python3 -B tools/check_rdp_retained_z_boundaries.py cold-a/raw.bin cold-b/raw.bin
```

[Console qualification](qualification/graphics-scheduling.md#retained-0f-depth-span-boundaries)

#### Long mapped RDP tail after final SP

ID 1485 uses the same VI settle,
synthetic textures, color and Z witnesses and guards as the
post-END fetch fixtures. It expands the authored workload to
320 textured, shaded, Z-enabled triangles in 80 groups with one
terminal FullSync. The 59,568-byte list and buffer addresses
are identical in the visible and H_START-zero modes. AI is idle.
Four reciprocal visits start at each of halflines 192 and 416.

The CPU submits a 40-byte setup prefix and witnesses its drain
with raw DP clear. At +8,192 Count from the launch beam edge it
releases a resident RSP program. The program writes the final
mapped END, sets SIG2 and breaks. The CPU brackets raw MI.SP
and MI.DP with the same polling loop, samples CURRENT/END/STATUS
at the first SP observation, and acknowledges SP independently.
It retains three more snapshots +65,536, +524,288 and +1,048,576
Count from the nominal release target. A fixed 256-Count polling
schedule brackets terminal CURRENT and raw MI.DP separately.
The packet also checks the final surfaces, guards and DP ACK.

```sh
# USB commands on accu64.z64: RUN 1485, then RAW 1485
python3 -B tools/check_rdp_post_sp.py report.bin --check-timing --summary
```

The 6,488-byte packet retains each raw aperture and the signed
final-SP-to-CURRENT, final-SP-to-DP and CURRENT-to-DP intervals.
The ROM timing check also requires at least 48 KiB unread near SP,
at least 32 KiB with raw DP clear at the last cut, and a positive
visible-minus-blank shift at terminal CURRENT and raw DP. These
checks use the standalone workload. The one-entry VI mailbox
is covered separately by #380.
[Console qualification](qualification/graphics-scheduling.md#long-mapped-rdp-tail-after-final-sp)

#### Mapped RDP backlog before the first graphics yield

ID 1487 keeps the long-tail list,
framebuffer, texture and depth checks, and two launch halflines.
A synthetic RSP producer offers 28 groups at release, offers the
next 28 on a CPU signal, then waits for the yield request. The CPU
samples accepted START/END/CURRENT/STATUS after each burst and
records raw MI in the same Count brackets. It samples again on
first yielded SP, checks the resumed PC and SIG state, and ACKs SP.

At the fixed resume deadline the RSP offers the remaining 24
groups and the only FullSync, then signals final graphics SP.
The inherited observer retains the fixed cursor cuts after this
release and separately brackets terminal CURRENT and raw MI.DP.
Each phase visits visible scanout and H_START zero in reciprocal
order. The 64 KiB mapped arena has room for the full list and uses
one contiguous range. IDs 1145 and 1151 supply actual wrap controls.

```sh
# USB commands on accu64.z64: RUN 1487, then RAW 1487
python3 -B tools/check_rdp_pre_yield.py report.bin --check-timing \
  --reference cold-a.bin --reference cold-b.bin --summary
```

The decoder grades backlog and tail separately. The backlog grade
checks absolute unread bytes at four milestones and the joint
visible-minus-blank contrast before and at yield. Tail grading
uses final SP to terminal CURRENT, final SP to raw DP, and terminal
CURRENT to raw DP. Signed differences and raw samples are available
independently. Match the standalone ROM and physical layout when
selecting reference packets.
[Console qualification](qualification/graphics-scheduling.md#mapped-rdp-backlog-before-the-first-graphics-yield)

#### Long post-SP tail with far and near depth clears

ID 1486 uses the same 59,568-byte
mapped command stream, 80 texture uploads, physical buffer layout,
RSP END/BREAK program and fixed cursor cuts. The priming fill sets
depth to `FFFCFFFC` for the far clear or zero for the near clear.
The far arm paints both textures and updates Z. The near arm
preserves the clear color and depth. All output hashes and
framebuffer guards are checked.

Both video modes close H_START. One keeps the prior NTSC beam
and control settings. The other settles for a full field with
an empty vertical window, aligns to the same launch halfline,
then clears VI_CONTROL before START. It restores the running
beam for the next trial. Both controls use four reciprocal
far/near pairs at each of halflines 192 and 416 with AI idle.

```sh
# USB commands on accu64.z64: RUN 1486, then RAW 1486
python3 -B tools/check_rdp_post_sp_depth.py report.bin --check-timing --summary
```

The 12,528-byte packet retains final SP, all fixed cursor and
raw MI cuts, terminal CURRENT, raw DP and the CURRENT-to-DP
tail. Each cursor interval records transferred bytes, its
actual Count bracket and whether both arms were still fetching.
The ROM timing check scores earlier near-clear completion and extra
near-clear progress at the two later in-flight intervals. The
summary also reports signed changes from stopping VI at each
depth setting.
[Console qualification](qualification/graphics-scheduling.md#long-post-sp-tail-with-far-and-near-depth-clears)

#### GPU color writes across the depth buffer

`RUN 1486 00000008` extends the long post-SP test with a second primer
list after the original near clear and FullSync. It selects Fill mode
for a 256-by-48 RGBA16 rectangle with `FFFCFFFC`, restores the draw mode
and color base, then acknowledges a second FullSync. The alias base at `001D5020`
covers Z rows 8–55. The disjoint base at `001A5020` is in the same
1 MiB address region. All four arms use the original measured list,
textures, surface addresses and RSP END/BREAK schedule.

The far, near, disjoint and aliased cases reverse order across two visits
at each of halflines 192 and 416. Both H_START-zero VI modes are included.
Four uncached words straddle the written depth range, and four words
witness the disjoint fill and its two guards. The ROM checks those words,
the separate FullSync and ACK, and final color/depth hashes and guards.
The mixed final hashes use the corresponding rows of the far warmup and
the near clear elsewhere. The version 12 packet retains the original
Count-bracketed final SP, three CURRENT cuts, terminal CURRENT and raw
MI.DP. The decoder reports signed contrasts for each visit and phase.

```sh
python3 tools/scope_mailbox.py select accu64.z64 depth-history.z64 1486 00000008
python3 tools/check_rdp_depth_history.py report.bin --check --summary
```

[Console qualification](qualification/graphics-scheduling.md#gpu-color-writes-across-the-depth-buffer)

##### Long preloaded-texture control

`RUN 1486 00000001` selects the DTP1 comparison. Both treatments
preload the same two 128-byte textures into TMEM word addresses
`0x000` and `0x020` as part of the untimed depth/color setup.
The upload treatment then runs the original 80 LoadBlocks and
all 320 triangles. The preloaded treatment puts one NOP in each
LoadBlock slot and selects render tile 1 for the last 160 triangles.
SetTextureImage, load-tile programming, LoadSync, PipeSync and
FullSync retain their slots. The list stays 59,568 bytes and uses
the original physical layout, RSP END/BREAK producer and offer
deadlines. The ROM checks both command shapes against the
canonical `333ef487` fingerprint and checks full frame hashes,
source bytes and ACKs.

Both treatments cross far and near depth clears with H_START
zero and the running NTSC beam. Four reciprocal quartets at
each of halflines 192 and 416 retain the original Count cuts,
final SP bracket, terminal CURRENT and raw MI.DP. The live
recorder uses fixed cached scratch at `0x80265400`. Each arm
copies its samples to the report after the timed observation.
The decoder
pairs the actual offer, release and final-SP apertures. It reports
preloaded-minus-uploads for each depth and the interaction
`(preloaded − uploads) near − (preloaded − uploads) far`.
The sweep retains signed intervals for all qualified visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 depth-preloaded.z64 1486 00000001
python3 -B tools/check_rdp_post_sp_depth.py report.bin --check --summary
```

##### First-half resident-texture control

`RUN 1486 00000002` selects DTP2. Both arms prime the first
128-byte texture at its original TMEM address. The original
stream keeps 80 LoadBlocks. The resident treatment replaces
the 40 first-half LoadBlock qwords with NoOps. It preserves
the second-half uploads, all draw words, texture selectors,
PipeSync, LoadSync and the 59,568-byte mapped range. It uses
the original END/BREAK producer and the fixed live record.

Both arms cross far and near clears with H_START closed and
the NTSC beam running. Independent terminal CURRENT and raw
MI.DP brackets and the three fixed cursor cuts retain the
post-SP timing. The guest reads DPC_TMEM once after priming
and before aligning the beam, and once after recording both
terminal edges and the DP ACK. Each read has its own Count
bracket and uses no slots in the timed poll loop.

The guest scores the direction of the terminal and TMEM
differences within quartets that share the measured launch
aperture. Color, depth, command, device and closure checks
retain their own result flags. Use `RAW 1486` and
`tools/check_rdp_post_sp_depth.py --check-timing --summary`
to inspect signed intervals and the depth interaction. The
decoder's `--check` covers the functional witnesses. Profile 1
retains the two-texture preload control, and profile 0 retains
the original VI and depth crossover.

##### Color and Z placement in the long post-SP tail

`RUN 1486 00000003` selects DTP3. It keeps the full-upload DTP2
treatment, all 59,568 measured command bytes, the first texture
seed, and the original END/BREAK producer. The setup crosses
color and Z at their original physical bases `001C3820` and
`001D4020` or at those bases plus `00400000` on an Expansion Pak.
The primer binds the two render targets and uses the selected
Z address for the depth-clear fill. The decoder verifies the
actual primer address words and the normalized primer and list
fingerprints.

Four reciprocal sweeps at each of halflines 192 and 416 cover
both depth clears and all four placements with H_START closed
and the beam running. The fixture retains the original final-SP
marker, three cursor cuts, terminal CURRENT, raw MI.DP, surface
hashes and guards. The guest checks the shared launch aperture
and the original far/near contrast. At both clears, each
single-surface move must advance the last cursor cut and the
two terminal events relative to either shared placement.

The decoder reports the two single-surface contrasts, both moved
versus original, and the four-way signed interaction within each
matched sweep. Halfline 416 is retained as a separate holdout.

```sh
# RUN 1486 00000003
# RAW 1486
python3 -B tools/check_rdp_post_sp_placement.py --check --summary report.bin
```

##### Mixed depth rows in the long post-SP tail

`RUN 1486 00000004` adds DTP4 at halfline 192 with H_START closed.
It uses DTP3's full-upload list, END/BREAK producer, original Z base,
and original or +4 MiB color base. Each visit starts with the usual
far clear. After the primer retires, the CPU clears selected depth
rows to zero before aligning to the timed beam aperture.

Each footprint has one contiguous split or alternating rows.
The contiguous boundaries balance the actual tapered coverage.
Both cadences seed 71 near and 71 far footprint rows. A second
polarity swaps near and far. Each polarity runs in both traversal
orders. The all-pass warmup supplies a per-row coverage reference and
the expected full mixed color and Z fingerprints. The guest checks
equal accepted coverage across cadences, per-row color, sample depth,
texture, guards and ACK, plus the placement timing order and the sign
of the cadence-by-placement interaction at terminal CURRENT and raw MI.DP.

The decoder retains the prefix END, the SP release and final-SP
apertures, all three timed CURRENT cuts, terminal CURRENT and raw
MI.DP. It reports signed cadence, placement and interaction intervals
within a common opening and keeps the complementary polarities
separate. Both original all-pass and all-reject warmups remain.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dtp4.z64 1486 00000004
python3 -B tools/check_rdp_post_sp_placement.py --check --summary report.bin
```


`RUN 1486 00000005` adds DTP5 with all four color and depth placements
for each cadence and polarity. The command list stays at `0x1b3000`
and the textures stay at `0x1c3000`. Color moves from `0x1c3820` to
`0x5c3820` and depth moves from `0x1d4020` to `0x5d4020`.
The packet keeps all 32 measured visits and both warmups. It records
the common aperture at every intermediate cursor cut.

The decoder compares the cadence effect of each moved placement
against the original. The two single-surface moves have the same
interaction sign within each polarity. Their cadence differences
and the both-moved versus original cadence differences each fit
within 2,048 Count at terminal CURRENT and raw MI.DP. The absolute
placement differences and intermediate CURRENT values are reported
separately. The addresses describe the physical RDRAM locations used
in the test.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dtp5.z64 1486 00000005
python3 -B tools/check_rdp_post_sp_placement.py --check --summary report.bin
```


### CPU and SP arbitration during a mapped textured list

`RUN 1487 00000004` selects JRA1 on NTSC with an Expansion Pak.
It reuses the generated #1487 shaded, textured and Z-enabled list,
its surfaces and visible VI setup. The RSP offers the first,
second and final ranges at the original programmed deadlines.
The packet retains the CPU trigger and first observed acceptance
with Count and VI_CURRENT for each offer. The RSP's actual END
write lies inside those observed bounds.

The warmed sampler crosses two factors at the same nonterminal
CURRENT. It crosses 48 clean cached refills with the same 48 loads
from resident lines, and a single CPU-issued 320-byte SP read with
a zero-command SP_STATUS store. Both CPU arms wait to the same
2,048-Count window deadline. The SP descriptor targets the same
DMEM address and uses identical donor bytes at `0x1a9400` or
`0x5a9400`. The CPU loads from `0x1a6800`. The near donor is a
different 2 KiB page within the CPU address's 1 MiB region. The
remote donor retains the low 20 bits. These are address placements.

Each source runs SP-first and CPU-first with a fixed SP issue
deadline. The sampler records the actual CPU opening, first return,
burst completion and SP MMIO brackets. In separate visits one
selected register is read at the early SP-relative cut and again
at the window deadline. Choices are DPC_CURRENT, SP_DRAM_ADDR,
SP_RD_LEN and SP_STATUS. The quiet visit keeps those slots
register-only. The terminal sampler retains last-negative and
first-positive CURRENT, MI.DP and MI.SP stamps in registers and
publishes them together after completion. Final SP payload,
framebuffer, Z and raw ACK values have independent guards.

The decoder pairs all four arms within each reciprocal visit,
source, issue order and observer. It checks measured intersections
for the initial CURRENT, CPU and SP openings, the END schedule and
each tap. It retains signed CPU-only, SP-only and
`both - CPU only - SP only + neither` intervals for each cohort.

```sh
# USB commands on accu64.z64: RUN 1487 00000004, then RAW 1487
python3 -B tools/scope_mailbox.py select accu64.z64 rdp-cpu-sp.z64 1487 00000004
python3 -B tools/check_rdp_cpu_sp.py report.bin --check
```

#### CPU-origin SP DMA cursor and retirement

`RUN 1487 00000005` selects JRA2. The RSP body, the CPU RD_LEN
instruction at `0x801a445c`, and the mapped command bytes are shared
with JRA1. The CPU loads already resident lines. Each arm offers one
320-byte RDRAM read into DMEM at `0x0400` while the RSP waits in the
same scalar signal loop. At the first RSP offer, the live arm admits
the first 28 draw groups and the parked arm repeats the drained
setup END. Both later admit the same remaining commands and
complete the same frame.

The two positions use SP sources `0x1a9400` and `0x5a9400`, with
the remote launch programmed 12 Count later. Compare parked and
live at each position. They share the visible VI configuration and
halfline-192 launch. The six programmed tap ages are +30, +45,
+60, +75, +90 and +120 Count from the closing RD_LEN offer stamp.
Separate visits read SP_STATUS, SP_DRAM_ADDR, SP_RD_LEN, or the
last destination word at DMEM `0x053c`. The same register or word is
read again near the 2,048-Count window close. Each tap keeps its own
Count bracket. The last-word read can wait for local memory and its
return is a distinct witness. The two visits reverse the matrix
order.

The ROM checks the opening DPC state, aperture, legal readbacks,
settled descriptor, donor and DMEM guards, and the rendered frame
and ACKs. The packet retains accepted END and CURRENT, the original
terminal CURRENT and raw MI.DP brackets, and the raw SP values.
The decoder pairs live and parked samples only where the measured
launch and tap brackets intersect. Its milestone summaries keep
last unsettled and first settled observations per visit and position.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-progress.z64 1487 00000005
python3 -B tools/check_rdp_cpu_sp.py report.bin --check
```

#### CPU refill prefixes after the early tap

`RUN 1487 00000006` selects JRA3. It keeps the CPU-first JRA1
launch, live mapped commands and RSP producer for remote quiet,
near DPC_CURRENT and near quiet. Each reciprocal visit crosses
resident and clean-refill CPU arms with active and sham 320-byte
SP offers. The first load, original early tap, CPU data, warm
instruction slots and scheduled END offers are shared with JRA1.

Independent visits close after 1, 2, 4, 8 or 47 of the loads
following the early tap. The shorter cuts redirect after the last
executed LW and ADDU and take Count in the delay slot. The
untapped 47-load control uses the original sampler image. Every
visit waits through the original 2,048-Count window and retains
terminal CURRENT, raw DP and SP interrupts, payload and surface
guards, and separate ACKs. A separate visit per register reads
SP_DRAM_ADDR or SP_STATUS just after the closing stamp. It shares
the original initial tap and reports its measured opening and
closing apertures.

The decoder shows the signed interaction through the early tap
and across each cumulative prefix. It compares consecutive
prefixes only where the measured CPU and SP openings, early tap
and DPC opening agree. Register-observer visits keep their own
phase matches and timing differences against the equivalent
quiet visit. A terminal public address and an idle DMA status
are separate observations. The timing is reported alongside the
functional checks.

```sh
# USB commands on accu64.z64
# RUN 1487 00000006
# RAW 1487
python3 -B tools/scope_mailbox.py select accu64.z64 rdp-refill-prefix.z64 1487 00000006
python3 -B tools/check_rdp_cpu_sp.py report.bin --check
```
[Console qualification](qualification/graphics-scheduling.md#cpu-refill-prefixes-after-the-early-tap)

#### CPU refill tails with later RDP offers held back

`RUN 1487 00000007` selects JRA4. The original CPU-first load
body and 8- and 47-load cuts run with the near and remote
320-byte donors and the original quiet and CURRENT early taps.
One background starts the first draw range before the CPU
window. The parked control repeats the drained setup END.
Both backgrounds use the same complete list, VI setup, and
resident RSP producer.

The next two RSP release signals move 4,096 Count later than in
JRA3 and follow the original 2,048-Count CPU window. A post-window
END read verifies that the original range stayed in the latch
before either release. Separate visits sample DPC_CURRENT or
SP_STATUS at each prefix close. The quiet visits retain the
CPU timing, and all visits check final rendering, transfer data,
terminal CURRENT, raw MI.DP and MI.SP, and separate ACKs.

The decoder compares the signed 8-to-47 CPU interaction at
intersecting pre-cut apertures and reports later END acceptance
separately. CURRENT reaching the held END records the end of
command fetching for that range. The final DP interrupt is a
separate observation.

```sh
# USB commands on accu64.z64
# RUN 1487 00000007
# RAW 1487
python3 -B tools/check_rdp_cpu_sp.py report.bin --check
```
[Console qualification](qualification/graphics-scheduling.md#cpu-refill-tails-with-later-rdp-offers-held-back)

#### Raster publication while later END offers are held back

`RUN 1487 00000008` selects JRA5. It uses the JRA4 reverse
remote/quiet and near/CURRENT openings, both live and parked
backgrounds, and the original 8- and 47-load bodies. The first
list, scanout and delay of the later END offers match JRA4.

One uncached word is read in each surface visit, after stamping
the CPU close. The probe samples early interior color and Z
on rows 12 and 16 of the first triangle, a lower Z word on
row 20, and an untouched Z word on row 16. Each sampled address
also gets a settled read after final rendering. The packet keeps
both Count brackets and distinguishes an untouched word from one
or two changed halves. Independent CURRENT and register-only
visits preserve the fetch and CPU timing comparisons without
the surface read.

```sh
# USB commands on accu64.z64
# RUN 1487 00000008
# RAW 1487
python3 -B tools/check_rdp_cpu_sp.py report.bin --check
```

#### Publication by age in the first held range

`RUN 1487 00000009` selects JRA6. The first accepted
mapped range, render geometry, framebuffers, visible VI
launch and later RSP END gates reuse JRA5. The fixed
sampler copies its RSP release and first-END acceptance
instructions from the JRA5 image. The new continuation
waits in cached code with no CPU refill train, then issues
one uncached observer read at a programmed age relative
to the closing first-END acceptance stamp.

Separate reciprocal visits sweep color and Z at (20,12),
(20,16) and (20,20), along with the untouched Z guard at
(0,16), DPC CURRENT and SP STATUS. Each marker read has
an independent settled read after both later ENDs. Quiet
arms leave SP DMA parked. The other arms offer the
existing remote 320-byte DMEM read 32 Count before the
programmed read age. The decoder uses independently
matched STATUS and CURRENT reads to compare actual DMA
and accepted-range progress. It retains the raw transient
Z word even when it differs from the settled value.

The ROM grades the held END, launch brackets, DMA payload
and guard data, terminal CURRENT and separate ACKs. Quiet
visits must also show a touched row with the next sampled
row still clear at intersecting apertures with CURRENT
held at START+440, for both color and Z between each pair
of adjacent sample rows. The original refill-train
observations remain at parameter 8.

```sh
# USB commands on accu64.z64
# RUN 1487 00000009
# RAW 1487
python3 -B tools/check_jra_publication_age.py --check report.bin
```

#### Publication at two sites in one held row

`RUN 1487 0000000A` selects the quiet JRA7 scope. It reuses
the JRA6 fixed observer, first-END acceptance, visible VI
phase and later END schedule. Row 16 is sampled at color
words starting at x=20 and x=72. Independent visits read the
two words, the untouched row-16 color guard at x=0, and
DPC CURRENT. Each visit has one timed uncached read and
keeps the raw word and separate high and low halfwords.

The original width is 92 pixels. The paired control starts
the first triangle at the same left edge with nominal width
76. Both samples remain inside it. The only changed list
words are the first triangle's right-edge position and
slope. Its later draws, framebuffer addresses, accepted
END, and final color and depth hashes are shared.

The ROM grades an early clear period, the completed left
read before a separate clear right read, and eventual
publication at both sites. It uses intersecting issue and
acceptance apertures with the guard clear and CURRENT at
START+440. Independent terminal and IRQ/ACK witnesses
verify the later fully offered range. Use `RAW 1487` and
`tools/check_jra_publication_age.py --check` for raw and
signed bracket comparisons. JRA6 retains its selector.

For an absolute JRA7 timing check, give the decoder the two
independent cold hardware packets from the qualified layout.
It reports one absolute result for each width, reciprocal
visit and site. A transition runs from the opening of its
last clear read through the closing of its first changed read,
both relative to the first END acceptance bracket. The reference
band spans both hardware transition brackets. The compared
packet must share the hardware's observed beam, read issue and
acceptance apertures at both transition endpoints, while the
initial END holds, CURRENT is START+440, MI.DP is clear and
the guard remains untouched. Read the signed interval as
observed minus hardware. Negative intervals are early, positive
intervals are late, and missing comparable endpoints are unresolved.

```sh
python3 -B tools/check_jra_publication_age.py report.bin --check \
  --reference cold-a/raw.bin cold-b/raw.bin --check-absolute
```

#### Late row with an independent SP DMA offer

`RUN 1487 0000000B` selects JRA8. It reuses the first held
JRA6 range and its row-20 color and depth markers, untouched
depth guard and terminal checks. It pairs a parked SP sham
with the same remote 320-byte SP DMA at 32 and 80 Count before
each programmed marker age. The sampler patches only the offer
wait's immediate for the second lead. The instruction addresses,
read and store slots, render commands and later END schedule
stay the same.

Each reciprocal visit samples one marker, guard, CURRENT or
SP STATUS at a time. The raw packet includes the real offer
Count bracket, read bracket, held END/MI, beam and settled
sample. The decoder reports both leads separately. It compares
publication brackets from matched active and quiet cohorts with
CURRENT held at START+440, and reports the signed active-minus-quiet
interval and the independent BUSY readings. The guest grades
the existing device, aperture and rendering guards.

```sh
# RUN 1487 0000000B
# RAW 1487
python3 -B tools/check_jra_publication_age.py --check report.bin
```


### Matched RGBA16 fill pacing across scanout modes

`RUN 378 00000001` selects FEP1. It uses #378's original eight
320×240 RGBA16 fills and fixed command, render and scanout addresses.
The two submission patterns make the full list available at the first
END or offer its four two-fill increments at 2,048 Count spacing.
The one-offer pattern retains the same instruction slots for the
three later writes. The guest verifies the realized apertures, the
immutable list, five color samples, both adjacent guards and DP ACK.

The enabled controls settle the beam with H_START closed or visible
and launch at live halfline 192. On the console, disabling pixel type
stops VI_CURRENT readback. The stopped control captures its last
live halfline-192 edge and disables the pixel type there, then waits
at least the measured upper bound of one field before the first END.
The packet retains the measured field, stop write, and stopped readback
alongside the elapsed-time launch aperture. The fixed sync geometry
and scanout address are shared.

Independent visits observe terminal CURRENT, CMD_BUSY clear, PIPE_BUSY
clear or raw MI.DP. Each retains its own Cause.IP2 bracket with only
DP unmasked at MI and CPU interrupt delivery held. This exposes the
effect of DPC polling on DP timing. Both first- and final-END brackets
are reported. Subtracting the final END on the paced arm removes the
elapsed offer schedule from the result. The packet keeps that interval
and the first-END interval separately.

Decode the packet with
`python3 tools/check_rdp_fill_end_pacing.py raw.bin --check`.
The original #378, #379 and #386 rows remain available with their
own qualification. [FEP1 console qualification](qualification/graphics-scheduling.md#matched-rgba16-fill-pacing-across-scanout-modes)

### RGBA16 fill geometry and render stride

`RUN 378 00000002` selects FEG1. The sampler and single END use
FEP1's addresses and code. All 232 bytes stay in the same command
range. Every fill slot retains its SetFillColor and PipeSync.
The leading rectangle slots become NOPs to leave one, two or
eight active draws. The eight full-size draws reproduce FEP1's
command bytes.

The draw shapes are 320×240, a full-width 320×224 vertical inset,
64×64 and 256×16 at stride 320, and 64×64 at stride 64. Both
64×64 arms share the color base, rectangle words and 320-wide VI.
Only the stride field in SetColorImage changes. The strip and
square at stride 320 write the same pixel count over different
numbers of scanlines.

The color base remains `0x1F4580`. A separate scanout plane
ending at that base is paired with one at `0x22ED80`. The two
planes have identical contents and the same offsets within a
2 KiB page. Each placement crosses stopped, closed and visible
VI at the FEP1 halfline-192 anchor. The stopped visitor retains
the stop write, one-field dwell and actual VI_CURRENT.

Separate visits bracket terminal CURRENT and raw MI.DP, each
with its own Cause.IP2 bracket. After drain the guest verifies
the entire guarded color buffer, the command hash and DP ACK.
`tools/check_rdp_fill_service_geometry.py raw.bin --check` retains
signed Count contrasts and each pair's realized opening brackets.
[FEG1 console qualification](qualification/graphics-scheduling.md#rgba16-fill-geometry-and-render-stride)

### RGBA16 fill mode and scissor

Select **Fill mode and scissor** under #378 or send `RUN 378 00000004`
and `RAW 378`. FMS1 reuses FEG1's warmed sampler, single mapped END
and 232-byte command interval at `0x219D80`. It runs on NTSC with an
Expansion Pak. Both render surfaces use RGBA16 at stride 320 and have
the same low address bits. Their physical bases are `0x1F4580` and
`0x5F4580`. The independent VI plane stays at `0x1CED80`.

The mode pair uses `EF300000 00000000` and `EFB82C3F 0F0A4000`.
For each mode, a 320×224 clear at Y=8 through 231 inclusive uses
either the full scissor or the scissor with Y bounds [8, 232).
The command slots can clear either surface independently, write the
two eight-row edge bands at the second surface, or do both clears and
the bands in one train. The scissor returns to full height before the
band slots in every arm. The empty arm substitutes NoOps in all the
rectangle slots. SetColorImage, SetFillColor, PipeSync and FullSync
stay at the same positions.

Both `FFFCFFFC` and `00010001` are tested with H_START closed.
Stopped and settled visible VI repeat the `FFFCFFFC` matrix. The
sampler records the actual half-line 192 edge, offer and observer
brackets. Terminal CURRENT and raw MI.DP use independent reciprocal
visits. The guest checks both full surfaces, the adjacent guards,
command integrity, quiet devices and fresh MI.DP acknowledgement.
The decoder retains signed mode, scissor, color, placement and VI
differences at overlapping launch apertures. It also reports the
train time minus the three isolated service times, with the shared
empty-list time added back twice. The packet retains raw timing
without an absolute timing band.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fms1.z64 378 00000004
python3 -B tools/check_rdp_fill_mode_scissor.py --check cold-a/mailbox.bin
```

### RGBA16 fill PipeSync overlap

`RUN 378 00000003` selects FPS1. It reuses the FEG1 single END,
232-byte command range at `0x219D80`, RGBA16 color image at
`0x1F4580` and 320-pixel stride. An untimed list at `0x21C9D0`
sets the image, scissor, fill cycle and constant color between
PipeSyncs. It drains through FullSync and acknowledges DP before
each visit. The packet retains the DPC status on entry and after
the primer to document the initial idle PIPE_BUSY state. The timed list repeats the same image, scissor and
mode values and leaves each former SetFillColor slot as a NoOp.

The active rectangle count is zero, one or eight. Every active
rectangle covers the same 320×240 surface. Within each draw count the four command lists
independently keep or replace the setup PipeSync and the eight
later PipeSyncs with NoOps. The rectangle positions, terminal
FullSync and END address stay fixed. H_START stays closed.
At the real halfline-192 anchor the sampler disables VI pixel
type and waits one measured field before its END offer.

Four passes alternate visit order and swap the terminal CURRENT
and raw MI.DP observers. Each has the independent Cause.IP2
bracket. The guest checks both FullSync acknowledgements, launch,
command integrity and every framebuffer word after retirement.
The no-draw control must preserve the sentinel. All drawing arms
expect the same final color. The packet retains the first
mismatched word and value if a surface check fails.

`tools/check_rdp_fill_pipe_sync.py raw.bin --check` exports each
signed setup-only and later-slots comparison with the actual
opening brackets. It also reports the difference in the later
PipeSync effect between draw counts at common opening phases.
[Console qualification](qualification/graphics-scheduling.md#rgba16-fill-pipesync-overlap)

## Second retrace deadline with a graphics handoff

The setup logs raw SP and AI state and can drain an inherited
empty AI descriptor before the timed VI work. [AI setup controls](ai.md#disabled-descriptor-setup-for-380)

ID 380 starts at VI halfline 192 in a fixed NTSC mode. VI signals
at halfline 2 with the horizontal scanout window closed. The CPU
acknowledges the first retrace and constructs the same 256-command
sequence and fill tail in each arm. Before the timed run, it writes
back and invalidates the next list, then reads one word from each of
its first 16 cache lines. The early and late construction phases are
halflines 506 and 522.

The CPU constructs the new list while a small prior fill and FullSync
are outstanding. When construction finishes, the submitter waits for
the prior FullSync, acknowledges it and submits the new list as a
separate START/END range. The prior-drained control runs and
acknowledges the same prior fill before starting construction. The
CPU-only arm constructs and publishes the same bytes to RDRAM with
DPC idle. It leaves both pixel bands untouched. Drawing arms verify
both bands, an untouched guard and both independently acknowledged
FullSync events.

The second wait arms after the handoff. Its contract is to wait for
a fresh VI edge. If MI.VI is already pending, the guest records and
acknowledges that deadline before waiting for the following field.
The trace gives the first retrace, raw second-field edge, selected
second observation and the raw MI.DP brackets and ACKs separately.
It also reports construction time, queue wait and signed deadline
slack. Negative slack means the second wait armed after its deadline.
The CPU polls raw MI with CPU interrupt dispatch disabled.
[Raw report format](results.md#text)

The check requires the list to be ready before the nominal second
edge in every arm. Only late construction with prior work outstanding
must miss that edge during the handoff and observe the following field.
The acceptance windows are +490,000 to +510,000 Count from launch
to the first edge, 780,000–787,000 Count between consecutive edges,
4,000–8,000 Count for construction, 8,000–12,000 Count from prior END to
raw MI.DP and 8,500–11,600 Count from next END to raw MI.DP.
[Console qualification](qualification/graphics-scheduling.md#second-retrace-deadline-with-a-graphics-handoff)

A differing result marks the failing arms in bit order. Bits 0
through 5 are outstanding early and late, drained early and late,
then CPU-only early and late. The raw arm bitmask gives more detail.

| Raw arm bits | Check |
| --- | --- |
| 0–3 | Launch phase, first VI, prior drain or construction phase timed out |
| 4–6 | Prior DP, selected VI or next DP timed out |
| 7 | Launch or construction phase, VI ACK or pixel witnesses |
| 8 | DP ACK or final cursor |
| 9 | Prior-list state at handoff or unexpected CPU-only graphics activity |
| 10–11 | Deadline selection, construction readiness or VI timing |
| 12 | Construction or DP completion timing |

### One-entry VI queue during graphics wait

Test 380 also runs paired software notification controls with the same
prior list and VI mode. The guest handles the first VI and posts its
token to a private one-entry queue. At halfline 524 both waits begin
with that token still queued. The outstanding arm has just submitted
the prior list and enters with its graphics completion mailbox empty.
The drained arm submitted the same list after the first VI and keeps
the posted graphics completion until the matched wait phase.

The guest polls raw MI. When DP asserts, it saves the raw bracket
and DPC state, acknowledges DP, and posts the software completion.
The waiting code brackets its own receipt separately. A VI handler
acknowledges each VI it observes and attempts a nonblocking enqueue.
In the outstanding arm the next VI arrives during the graphics wait,
its token is dropped, and the original token survives. In the drained
arm the graphics wait returns before the next edge. The consumer
frees the slot and the next VI posts a new token.

The check accepts 7,000–12,500 Count from prior END to raw MI.DP.
It accepts a 6,500–13,000 Count active graphics wait and up to 512
Count when the completion was already posted. Both arms require the
two VI edges to be 780,000–787,000 Count apart on NTSC. The same
525-halfline fixture clocks faster on PAL hardware. Its modeled
field interval is 764,689–771,553 Count, selected by the boot TV type.
Bits 6 and 7 of the
test result score the outstanding and drained queue arms respectively.
The original retrace-deadline arms continue to use their fresh-edge
wait. [Raw report format](results.md#text)

### One-entry VI queue across graphics receive

A matched three-arm extension of ID 380 starts each graphics receive
with the first VI token already queued and the graphics mailbox
empty. All arms submit the same prior fill and FullSync. The early
arm submits at halfline 516. The inside-wait and boundary arms submit
9,000 and 256 Count after halfline 518. After receiving the graphics
token, the boundary arm services raw MI notifications for at least
6,800 Count. The other arms use 3,100 Count. Only then does the guest
consume the original VI token.

| Arm | Nominal second VI | Result |
| --- | --- | --- |
| Early | After graphics receive and VI consumption | The handler posts token 2 |
| Inside wait | During the graphics receive | The handler drops token 2 and the next field posts token 3 |
| Receive boundary | After graphics receive and before VI consumption | The handler drops token 2 during post-receive work and the next field posts token 3 |

The guest brackets the raw VI assertion and the software handler
separately. Each handler records the slot before and after, the
token it posted, and the token it dropped. The trace also brackets
the graphics receive and later VI consumption. Signed slack is the
nominal second VI minus the receive or consume bracket. A separate
signed bracket gives VI handler time relative to graphics receive.
The boundary arm offers graphics early enough for the whole VI
observation bracket to follow graphics receipt, then keeps working
until the VI handler has had time to run.
The test uses Accu64's polling handler and its own graphics list.

Bits 8 through 10 in the aggregate result identify the early,
inside-wait and receive-boundary arms. These controls use active
graphics in every arm, alongside the earlier drained control.
[Raw report format](results.md#text)


### Title-style work around graphics receive

The title-style arms of #380 submit the same private prior draw
and FullSync just after the first VI. The VI token and graphics
completion are both queued when the CPU starts work at halfline
490. The CPU rebuilds #380's private next display list before
graphics receive, consumes the ready graphics token, and then
rebuilds the list again before consuming the first VI token.
Each phase independently uses two or ten passes through the same
builder. The guest checks publication to RDRAM at the end of
each phase and records both the work window and the summed
construction Count. It services MI while building.

| Receive arm | Before receive | After receive | Second VI post | Second VI receive |
| --- | ---: | ---: | --- | --- |
| 3 | 2 passes | 2 passes | Keeps token 2 | Token 2 |
| 4 | 10 passes | 2 passes | Keeps token 2 | Token 2 |
| 5 | 2 passes | 10 passes | Keeps token 2 | Token 2 |
| 6 | 10 passes | 10 passes | Drops token 2 | Token 3 |

The prior DP has already been acknowledged in all four arms.
Each graphics receive must return before the second raw VI.
The two-long arm requires the VI handler to drop its post
during post-receive work while token 1 is still present.
The other arms free the slot before the edge. The trace
retains the second receive separately from first consumption
and keeps the signed deadline slack. Bits 11–14 score the four
arms. [Raw report format](results.md#text)

### CPU and graphics deadlines at a one-slot VI mailbox

ID 1444 begins on a matched
NTSC halfline 192 with H_START zero. After the first raw MI.VI
posts token 1, it crosses three CPU start deadlines with three
graphics release deadlines. Every arm walks the same 32 KiB
of private cached nodes for 8,192 dependent steps, using fixed
64-step chunks. Every arm releases the same RSP program to
offer one mapped fill list and FullSync, set SIG2, and BREAK.

The CPU polls raw MI between chunks and while waiting. The
software handler acknowledges SP, DP and VI independently and
records each VI post or drop. The consumer takes the graphics
completion after CPU work, then receives two VI tokens. If
field 2 found the one-slot mailbox full, the received tokens are
1 and 3. The trace keeps CPU active and wall time, RSP release to
raw SP and DP, the graphics receive wait, and signed CPU, raw DP,
and first-receive margins relative to the second VI post.

```sh
# USB commands on accu64.z64: RUN 1444, then RAW 1444
python3 -B tools/check_vi_mailbox_deadline.py report.bin --check-timing \
  --reference cold-a.bin --reference cold-b.bin --summary
```

The decoder grades the CPU clock, graphics timing, and deadline
outcome separately. The optional timing comparison requires
reference packets from the same ROM and schedule. See #380 for
the software queue behavior around a ready graphics receive and
the [pre-yield fixture](#mapped-rdp-backlog-before-the-first-graphics-yield)
for unread command backlog and the long renderer tail.
Use `RUN 1145` and `RUN 1151` for the complementary
[SP-owned ring wrap](#graphics-rsp-yields-with-a-live-list-wrap)
and its signed drain timing.
[Console qualification](qualification/graphics-scheduling.md#cpu-and-graphics-deadlines-at-a-one-slot-vi-mailbox)

### Preposted graphics at the second VI deadline

ID 1447 runs the same mapped
RSP producer, guarded fill and fixed cached walk as the deadline
fixture. It releases the RSP at +240,000 Count from the first
observed raw VI. In every arm the CPU sees and acknowledges
SP and FullSync before the cached work starts. VI runs with
H_START zero.

The primary arm posts the graphics token after those ACKs, before
starting the walk at +545,000, +577,000 or +608,000 Count.
The two other arms keep the same real DP completion and hold
the software graphics post to +775,000 or +789,000. They exercise
publication on either side of the second VI post. Across three
visits, the middle visit reverses the nine schedules. Every arm
checks the walk checksum, pixels, guards and both acknowledgements.

The CPU clocks the actual 190→192 halfline transition, each raw MI
edge, VI ACK/service and the narrower software mailbox post or drop.
The report gives CPU active and wall intervals, graphics depth at
receive entry and at the second VI, and which token each receive took.
At a full mailbox the first token survives and the next accepted
post is token 3. CPU interrupt delivery is masked during the sample.
Raw edge times are polling brackets.

The decoder reports signed first-receive, workload and incoming-VI
residuals separately. The optional comparison scores the spread
from at least two distinct cold console packets of the same layout.

```sh
# USB commands on accu64.z64: RUN 1447, then RAW 1447
python3 -B tools/check_vi_mailbox_preposted.py report.bin     --reference cold-a/report.bin --reference cold-b/report.bin --check-reference
```

[Console qualification](qualification/graphics-scheduling.md#preposted-graphics-at-the-second-vi-deadline)

### Raw DP and graphics publication at the VI mailbox deadline

ID 1445 companion uses the same
authored CPU walk, RSP producer and fill as the deadline fixture.
The consumer enters graphics receive before the second VI, with
token 1 queued. An owner stays live from RSP release until the
software graphics post. The observer records raw SP and DP, their
ACKs, the graphics post and receipt, and every VI post attempt.

The early pair releases the RSP at +749,000 Count from the first VI
anchor. One arm posts after ACK. Its matched arm acknowledges DP
at the same opportunity and holds the post until +788,000,
+794,000 or +800,000 Count. The late-DP control releases at +779,000
Count and posts immediately after ACK. It leaves the graphics owner
live when the second VI handler runs. The three phase settings start
the same CPU work at +420,000, +440,000 or +460,000 Count and use
reciprocal arm order.

At the second VI, the packet records whether the graphics receiver is
waiting, whether the task is still owned, graphics queue depth and
whether DP was already acknowledged. The two late-receive controls
must drop token 2 and retain token 1 while the graphics slot is
empty. After the consumer takes token 1, the third VI posts token 3.
The ROM scores raw DP before the failed VI post in the held
arm and after it in the late-DP control. The early-post control
consumes token 1 in time for token 2.

```sh
# USB commands on accu64.z64: RUN 1445, then RAW 1445
python3 -B tools/check_vi_mailbox_publication.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

These are intentional synthetic publication schedules. The guest
classifies raw device completion and software publication
separately, and the decoder retains signed Count brackets against
the direct SC64 captures.
[Console qualification](qualification/graphics-scheduling.md#raw-dp-and-graphics-publication-at-the-vi-mailbox-deadline)


### Active DPC at the VI mailbox deadline

ID 1446 companion posts graphics completion
immediately after acknowledging natural FullSync. It keeps the fixed CPU walk,
the one-slot mailbox, and the mapped RSP START/END producer from the deadline
fixture. CPU IRQ delivery is masked during the trial. The guest polls raw MI,
with VI and DP enabled in MI_MASK. NTSC VI runs with H_START zero.

The producer submits either 568 or 33,080 bytes from the same aligned address.
Each size has the same 32 command slots for large RGBA16 FillRects or equal-width
NoOps. The extra bytes are NoOps in both padded arms. Every list has the same
final marker and one FullSync. This keeps offered size independent of the heavy
draw work and gives all four arms a real completion. All arms check the marker,
the draw or NoOp pixel, the surrounding guards, the CPU checksum, and both SP
and DP acknowledgements.

Each visit crosses the four lists with releases at +740,000, +754,000, and
+768,000 Count from the first VI. Visits reverse arm order. At the second VI,
the guest brackets START, END, CURRENT, STATUS and beam with raw MI reads before
it ACKs or publishes either event. It records whether the graphics receive is
waiting, whether the display owner is live, and whether the graphics slot is
empty. The same mailbox checks require the original token to survive a failed
post and token 3 to supply the second receive. Sparse CURRENT reads separately
bound terminal fetch; the raw DP and software receive brackets remain distinct.

```sh
# USB commands on accu64.z64: RUN 1446, then RAW 1446
python3 -B tools/check_vi_mailbox_dpc.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-reference
```

The decoder reports progress, mailbox results and timing separately. Its
reference check compares the observed physical spread at each release and
command arm. It exports signed size and draw contrasts within each visit.
[Console qualification](qualification/graphics-scheduling.md#active-dpc-at-the-vi-mailbox-deadline)

### Accepted graphics backlog versus an unissued END at the second VI

ID 1448 combines the incremental
mapped END and SIG0/BREAK yield from the graphics resume tests with
the one-slot VI mailbox. It uses a private 33,096-byte linear list
with 32 fills, a NoOp span, a separate marker and one terminal
FullSync. Visible NTSC scanout uses a separate framebuffer. The
producer starts from the same beam and field anchor in each arm of a
phase pair. The waiting CPU performs genuine yield acknowledgement and
resumes the same RSP PC and graphics owner.

After the resume, both arms have offered the same prefix. One opens the
final END gate before the graphics receive. The other keeps the
producer waiting on SIG3 until after the second VI post. The latter
represents commands still held by the producer. Both arms keep a
monotone END and use the same START throughout. They offer identical
final bytes and check the complete rendered image and guards.

The report brackets the RSP END instructions with DMEM progress
markers, then independently records the first accepted DPC sample
for each END. The pre-resume, graphics-receive and second-VI
snapshots retain START, END, CURRENT, STATUS, SP state and raw MI
on both sides. Terminal CURRENT, raw and acknowledged DP, graphics
publication and consumption, and each VI post attempt and receive
have separate Count intervals. The CPU services raw events in the
guest with interrupt delivery masked. A dropped post leaves token 1
in the mailbox and token 3 supplies the second receive.

```sh
# USB commands on accu64.z64: RUN 1448, then RAW 1448
python3 -B tools/check_vi_mailbox_backlog.py report.bin \
  --reference cold-a/report.bin --reference cold-b/report.bin \
  --reference cold-c/report.bin --check-reference --json decoded.json
```

The ROM scores the render, interrupt order, END acceptance and
mailbox outcomes. The optional reference check uses the measured reciprocal
phase envelopes and retains the signed differences for each matched
visit and for the paired deferred-minus-accepted contrast. It also
exports signed intervals from the final END acceptance bracket to
graphics receive entry and return, terminal CURRENT, raw DP, DP ACK,
and the graphics mailbox post. The raw DP-to-post interval measures
publication separately. In the deferred arm, the receive can start
before acceptance, giving a negative acceptance-to-entry interval.
The bracket spans the last pre-offer observation to the first CPU
sample confirming accepted END with clear range latches. The
late-tutorial game timings motivate the apertures. The expectations
come from the authored workload.
[Console qualification](qualification/graphics-scheduling.md#accepted-graphics-backlog-at-the-second-vi)


## Graphics RSP yield and RDP drain

ID 381 runs a private graphics RSP task with three matched work segments
at VI halfline 192. The same silent AI FIFO is queued at launch in every
arm. Both VI fetch windows are blanked with native HSYNC and automatic
refresh running. The setup crosses a field boundary to clear inherited
vertical fetch state, then verifies one untimed no-yield trial to warm the
CPU observer and start each measured cohort after a completed render.
The guest supplies zero, one or two SIG0 yield requests, which the RSP samples at segment
boundaries. On each yield the RSP sets SIG1 and SIG2 and breaks. The CPU
records and acknowledges MI.SP, runs a short audio RSP task, acknowledges
its own MI.SP, and resumes graphics at the saved PC. The audio task uses
a private instruction slot and a scratch register that graphics resets.

The last segment submits the same eight-draw list in all arms and signals
graphics completion with SIG2. A DMEM marker verifies that graphics
completed all three segments. The CPU polls raw MI, brackets the service
of each assertion around its acknowledgement, and checks SP status and
the resumed PC. Before the final graphics release it checks the idle END
and CURRENT values. The final SP observer polls raw MI alone. After it
services SP, separate checks observe acceptance of the final DPC_END with
both range-valid latches cleared and terminal DPC_CURRENT. Their brackets
can span the final SP assertion. The DP snapshot records both cursors
and DPC_STATUS independently.
The test checks the terminal cursors and framebuffer witnesses. The signed
DP-minus-final-SP brackets are reported for raw MI and CPU service.
The accepted raw drain tail is +265,900 to +266,500 Count on NTSC.
Other regions use the +260,000 to +350,000 Count band.
Each audio release-to-SP bracket must fit 2,900–3,400 Count. A
graphics release that runs *n* segments must complete within
6,000 × *n* to 6,500 × *n* + 300 Count. The summary's low three
bits identify failing arms in yield-count order.

SIG0 requests and audio dispatch are supplied by the guest. Software
service means a polling acknowledgement in this fixture. The graphics
segments and list are original to Accu64.
[Raw report format](results.md#text)

## 4-bit LoadTile around a draw burst

The probe crosses a 4-bit LoadTile source/tile size with
legal RGBA16, each before and after the same 48-draw burst. Both
sizes use a 64-texel-wide image, aligned private source, one TMEM
qword per tile row, and a 4×4 LoadTile. A short first END exposes
a red marker without FullSync. An END-only extension exposes the
LoadTile, the repeated fills, a blue marker, and FullSync. After
the 80 ms observation and ACK, a disjoint START/END offers a yellow
marker and its own FullSync. The SP, AI and VI scanout stay idle.

Each phase keeps Count brackets for the END store, register
publication, LOAD and burst cursor crossings where applicable,
terminal CURRENT, and the first raw MI.DP. It retains the first
48 register-state changes, settled STATUS and counters, and
independent framebuffer readbacks. The green burst mark and blue
tail mark verify draw retirement. The yellow mark verifies the
fresh range. The ROM checks those markers together with command
progression, the fresh IRQ sequence and guards.
Texture fetch contents are outside this fixture.

```sh
# USB commands on accu64.z64: RUN 1414, then RAW 1414
python3 tools/check_rdp_loadtile_width.py report.bin --summary --check
```

The four build variants are `legal-front`, `legal-back`,
`four-front`, and `four-back`. Use an independent cold boot and a
shared queue lease per cartridge. Omit `--summary` for raw stamps,
DPC states and color readbacks. The decoder checks the console-
qualified completion and fresh-IRQ sequence and retains signed
timing as measurement.
[Console qualification](qualification/rdp-texture.md#4-bit-loadtile-around-a-draw-burst)

### Tagged TMEM readback after 4-bit LoadTile

The companion uses two independent full-TMEM seed
patterns. Each of seven modes reuploads the seed, then submits the
same aligned 64-texel-wide source with a 4×4, line-one LoadTile.
The seed-only control replaces the narrow upload with NOPs. The
origin cases use T=0 and TMEM qword 0. The offset cases use T=1
and qword 8 for all three sizes. The source byte pattern is shared
by the 4-, 8-, and 16-bit loads.

After the upload's raw DP and ACK, a fresh COPY range renders all
2,048 TMEM halfwords as a 32×64 RGBA16 surface. Its own CURRENT
and raw DP brackets remain separate from the upload. The decoder
retains all halfwords, maps matching source tags back to their
RDRAM indices, and exposes the four nominal row slots, the three
additional 4-bit qwords, and both outside neighbors. Frame and source guards are
checked independently. A missing readback leaves contents
unobserved.

```sh
# USB commands on accu64.z64: RUN 1410, then RAW 1410
python3 tools/check_rdp_loadtile_tmem.py report.bin --summary --check
```

The ROM result scores both ranges and compares every read-back halfword
with the qualified footprint. Request the raw packet for diagnostics
after completion or bounded timeout. Omit `--summary` for the full TMEM
surfaces. Use `--check-completion` to score the DPC ranges, raw interrupts,
ACKs and RDRAM guards alone. The full check also compares every
halfword with the tagged, silicon-qualified footprint. The preceding
[4-bit LoadTile draw-burst probe](#4-bit-loadtile-around-a-draw-burst)
has the separate FIFO, marker and successor control-flow coverage.
[Console qualification](qualification/rdp-texture.md#tagged-tmem-readback-after-4-bit-loadtile)

### YUV4 LoadTile with reversed T

Use ID 1411 for an
isolated reversed-T control. It primes all TMEM with either of the
two tagged patterns and acknowledges that list. The next list
submits the exact LoadTile words `34353637 38394142` with a YUV4
width-779 source and a tile-0 descriptor with line 16 and TMEM
qword 47. It uses its own aligned source, a separate 8×8 marker
surface and a legal fill suffix. An equal-width NOP uses the
same setup and suffix. The third list uses a legal 4×4 RGBA16
load in the same command slot.

The ROM checks all marker pixels and guards, then checks
all 2,048 TMEM halfwords in a fresh COPY range. Each range has
its own terminal CURRENT, raw MI.DP and ACK. A stalled COPY
leaves TMEM contents unobserved even when the first range
painted its marker and posted DP. Use the same decoder with
`--check` for all three ranges, marker and tag checks.
[Console qualification](qualification/rdp-texture.md#yuv4-loadtile-with-reversed-t)


## Graphics RSP startup and short END offers

ID 1146 begins with a completed one-qword RDRAM FullSync range
and acknowledges its DP interrupt. The guest stages an original
scalar RSP program, masks CPU interrupt delivery and samples a
matched quiet bus with scanout stopped and no AI payload queued.

The program has 512 three-instruction initialization iterations
before the DMA issue slot. Both arms stage the same SP addresses.
The DMA arm sends one 512-byte RDRAM-to-DMEM transfer and polls
BUSY. The no-DMA arm executes a NOP in the length slot and uses
the same three data operands preloaded into DMEM. The remaining
DMEM words and two guards distinguish completed DMA from the
preloaded control. Both arms check the scalar checksum. The
DMA arm also checks its terminal SP MEM and DRAM cursors.

After START there are three groups of 224 three-instruction
work iterations. Counting setup, the loop backedge and the
END write, each group places 680 instruction slots between
offers. The RSP offers END at +8, +48 and +144 bytes. The
list is an opening PipeSync, NoOps and a single terminal FullSync.

The CPU brackets the actual SP release store and retains the old
range in the first joint read. A START-only poll tightens the
first new START bracket. The following joint START, END, CURRENT,
STATUS and MI read checks that the old range still owns CURRENT
while START is pending. Separate first-observed END and CURRENT
brackets track each later milestone. The observer keeps raw MI.SP
and MI.DP independent and checks the terminal cursor and both ACKs.

The two arms score the observed state sequence and broad producer
timing. A separate release-to-START result requires each signed
bracket to overlap its arm's physical band. The no-DMA control
uses 1,536–1,632 Count and the single 512-byte transfer uses
1,610–1,700 Count. The wider DMA range includes a cold direct-boot
aperture of 1,658–1,700 Count. The same trial preserved the START,
END, CURRENT and interrupt sequence. A controlled sweep varied the
pre-launch RDRAM refresh phase and shifted the DMA aperture by
over 30 Count without changing that sequence. The guest retains each
bracket and the signed DMA-minus-control interval. Fetch intervals track
overlap between END and CURRENT apertures.
[Raw report format](results.md#text) · [Console qualification](qualification/graphics-scheduling.md#separate-graphics-rsp-release-to-start-score)


### Empty END before the first data qword

`RUN 1146 00000004` selects EST1. Both arms release a resident
scalar RSP from the same IMEM address with the previous private
FullSync range drained and acknowledged. The 512-byte initial
DMEM read occupies one RD_LEN slot. The resident arm executes a
NOP in that slot and starts with the same tagged operands already
in DMEM. The subsequent RSP program and both command addresses
are identical.

After its first fixed work loop, the RSP writes START and that
same address to END. A second loop leaves time for the CPU to
observe the accepted empty range. The next END exposes one NOP
qword and the RSP breaks. The task advances without CPU
handshakes. Reciprocal launch pairs match actual Count apertures
at blank NTSC halfline 192.

An accepted END requires two equal END reads around the sampled
START and STATUS with both pending bits clear. CURRENT has its
own Count bracket inside each snapshot, and the first accepted
data END and first terminal CURRENT remain distinct events even
when the CPU brackets overlap. The CPU appends an independent
FullSync after the one-qword prefix and checks raw MI.DP and ACK
separately from the RSP BREAK, DMA cursors, payload and guards.

```sh
# USB commands on accu64.z64: RUN 1146 00000004, then RAW 1146
python3 -B tools/scope_mailbox.py select accu64.z64 empty-end.z64 1146 00000004
python3 -B tools/check_rdp_empty_startup.py report.bin --check --reference cold.bin
```

The decoder reports release, empty-to-data, acceptance-to-fetch,
signed DMA-minus-resident and cross-capture brackets.

### Graphics startup after serial DMEM and IMEM DMA

The companion to #1146 boots from the first 128 bytes of
IMEM. It issues one 0x800-byte RDRAM-to-DMEM read and waits for an RSP
BUSY read of zero. After a fixed 64-iteration gap it issues a single
incoming row to `0x1080` and waits again before jumping into the
copied program. A resident BREAK at that entry leaves the execution
marker unset. The copy source contains a fixed prologue before its
DPC START write, then END offers at +8, +48, and +144. A longer
fixed interval before the last offer lets the observer ACK the old
FullSync separately. Both source buffers are 4 KiB aligned.

Each reciprocal sweep crosses two IMEM lengths (0x800 and 0x0F80)
with the same predecessor fill either drained or still active.
The short arm uses #385's 2 KiB length with this fixture's serial
DMEM prelude and fixed prologue. Neither arm changes the copied
producer code. VI keeps the NTSC beam running with H_START zero.
Both release schedules use the transition to VI_CURRENT 118 and
the same Count delay. The raw packet gives the actual phase and
predecessor END offer. It includes the old DPC tuple on both sides
of release, both FullSync witnesses as applicable, terminal SP
cursors, payloads, checksum, color markers and guards.

The boot code sets one SP signal immediately after each RD_LEN
write and another after its first zero BUSY read. CPU snapshots
also look for the matching active cursor and an independent
terminal-cursor/BUSY-clear sample. Admission and first-zero
brackets include marker publication and CPU polling. A missing
CPU witness stays unobserved. Keep overlapping signed intervals
and the raw SP, DPC and MI fields when comparing event order.

```sh
# USB commands on accu64.z64: RUN 1434, then RAW 1434
python3 tools/check_rdp_dma_start.py report.bin --summary --check
```

Collect the single USB packet through the shared console queue.
Omit `--summary` for all absolute Count stamps and raw register
samples. Omit `--check` to inspect incomplete arms and failed
guards. Summary pairs retain active-minus-drained and long-minus-short
timing independently for each milestone.

The active predecessor check requires separate CURRENT +8 and +48
samples with raw MI.DP clear, followed by CMD_BUSY set at old raw
DP. GCLK, PIPE_BUSY, and Count remain raw observations. Build with
`RUN 1435` to move both source buffers and both RDP lists.
Use `RUN 1436` for the same relocated producer
with START and END writes replaced by NOPs. That control requires
the old completion with CMD_BUSY clear and a separate SP BREAK.
[Console qualification](qualification/graphics-scheduling.md#graphics-startup-after-serial-dmem-and-imem-dma)

#### Short transfers after the empty startup END

`RUN 1434 00000001` selects DSS1. The producer reuses the serial
startup bootstrap and its 2,048-byte DMEM and 3,968-byte IMEM
reads. The predecessor range is drained before release.
The copied producer publishes START and an empty END, then
offers a 136-byte IMEM row at local `0x1800` and a 320-byte
DMEM row at local `0x0900`. The sham replaces the two incoming
RD_LEN writes with NOPs and uses the same descriptor setup,
status markers, BUSY polls and RSP instruction addresses.

Both variants keep an eight-byte SP write from DMEM `0x0900`
to the first command word. The guest seeds a distinct NOP
qword there and verifies that the DMA replaced it with the
authored PipeSync qword. After the outgoing BUSY wait, the
producer offers END +8, then exposes the remaining list
with a final FullSync. The guest checks the incoming data,
the first qword, buffer guards, terminal cursors, raw SP
and DP interrupts, and separate ACKs.

Each visit crosses an empty vertical window, aligns to
halfline 118 and stops VI before the fixed Count release.
Independent visits read SP_STATUS, DPC_END, DPC_CURRENT, or
the first command word. The data observer spaces reads by at
least 64 Count after the preceding read. The packet retains
the last earlier read and the first changed read at every
transition. The decoder matches actual release apertures
and reports skipped intermediate cursors explicitly. A
status marker brackets the observed producer slot or its
first idle read, including the observer's read cost.

```sh
# USB commands on accu64.z64
# RUN 1434 00000001
# RAW 1434
python3 -B tools/check_rdp_dma_suffix.py report.bin --check
```
[Scoped hardware qualification](qualification/graphics-scheduling.md#short-transfers-after-the-empty-startup-end)


#### Serial startup DMA under three VI states

`RUN 1434 00000002` selects DSS2. It crosses the two DSS1
short-transfer variants with stopped VI, enabled VI with
H_START closed, and enabled visible RGBA16 scanout. All visits
use the same private 320-pixel scanout plane and align the
release to +800 Count from halfline 118. A fresh empty field
clears inherited scanout before the selected gates are set.
The packet keeps the actual beam and release brackets, video
readbacks, and quiet AI and refresh checks.

The long DMEM and IMEM offer and idle markers are retained
independently. END, CURRENT and SP_STATUS still have separate
visits. The word-read visit keeps its pre-release observation,
then starts the tighter poll at +1,544 Count from release and
waits eight Count after each return. Its last-old and first-new
bracket is compared with END +8 only at intersecting release
apertures. The decoder retains the signed interval when they
overlap, leaving their order unresolved.

```sh
# USB commands on accu64.z64
# RUN 1434 00000002
# RAW 1434
python3 -B tools/check_rdp_dma_suffix.py report.bin --check
```

#### Serial startup DMA after a late horizontal close

`RUN 1434 00000003` selects DSS3. Use `RAW 1434` to export
its 64 visits, or select the same parameter in the cold
mailbox. It keeps the DSS2 bootstrap, incoming and outgoing
descriptors, command bytes, source and destination addresses,
and fixed CPU observer. The release uses the fresh line-118
edge and the same +800 Count deadline.

Each visit starts with an empty video field. The four histories
are settled RGBA16 scanout, settled H_START zero, a late close
from RGBA16 scanout, and that same late close followed by a
pixel-type reset. At line 400 the close targets +2420 Count
and the next field rewrites the current H_START at +64. At
+768 the reset clears pixel type for about 6144 Count and
then restores RGBA16 with H_START still zero. The other arms
take the same timestamp and echo slots without the control
writes. Edge and write brackets, control and H_START echoes,
and the fresh release aperture are retained in the packet.

DSS3 observes the two long offer and idle markers separately
from END, CURRENT, and published-word visits. Reciprocal
visits retain the two short incoming transfers and their
NOP shams, terminal transfer cursors, command and DMA
payloads, and SP/DP interrupt acknowledgements. The
decoder reports signed contrasts only with their release
apertures, including the shared aperture for each quartet.
The ROM requires the long IMEM duration and the release-to-empty-END
interval to be longer in both scanning histories than in either
closed control, with intersecting release apertures. It retains the
other signed differences for comparison.
`tools/check_rdp_dma_suffix.py --check` verifies export
completion and the guest verdict.

#### Serial DMA across the horizontal close aperture

Select **Scanout close aperture** under #1434 or send
`RUN 1434 00000038` and `RAW 1434`. DSA1 uses DSS3's resident
producer, bootstrap, addresses, and copied observer. It takes
independent SP_STATUS and END visits with the short transfers
enabled, and keeps the existing payload, terminal cursor, and
interrupt checks. Each release uses a fresh half-line 118 edge
plus 800 Count.

After an empty VI field, the ordinary window `0x006C02EC` closes
at half-line 400 at +64, +128, +256, +320, +384, +448, +512 or
+800 Count. The shifted window `0x008C030C` repeats +320, +384
and +448 with both edges moved by 32 and their separation fixed.
The 18 histories include settled closed, both settled-visible
windows, late closes at +2420, and separate late controls for
pixel-type reset and the zero-rewrite sham.

On the following field the H_START rewrite or sham uses half-line
402 plus 512 Count. The pixel-type control retains the DSS3
+768 assert and 6,144-Count hold before restoring RGBA16.
The packet keeps the actual write and ordered brackets, register
echoes, edge stamps, and the subsequent release aperture. RI and
AI snapshots stay outside the timed polling loop.

Two reciprocal visits per history and observer produce 72 rows.
The decoder reports signed IMEM, DMEM and empty-END differences
at shared release apertures, including the same-age shifted
window and no-rewrite controls. The sweep reports raw timing
alongside its functional verdict. DSS3 retains its separate
four-history timing grade.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsa1.z64 1434 00000038
python3 -B tools/check_rdp_dma_suffix.py --check cold-a/mailbox.bin
```

#### CPU publication around an RSP refill

`RUN 1434 00000004` selects DLR1. It uses the DSS3 2,048-byte
DMEM and 3,968-byte IMEM bootstrap through the empty END, then
runs the 136-byte IMEM read or a NOP at the same offer PC. Both
arms run the same resident scalar work and issue a 320-byte
read into DMEM at `0x900`. The input is a generated buffer
with two adjacent dirty lines at source offsets `0x70` and
`0x80`. The old and replacement words identify every lane
independently, including on either side of the 128-byte boundary.

The guest clears inherited scanout with an empty field and stops
VI after a Count-bracketed halfline 118 edge. After staging the
same cached stores, it sweeps two hit writebacks at fixed PCs
and records each CACHE opening and return plus the following
SYNC. These are CPU instruction brackets. The transferred words
show which version the RSP received. The guest checks old backing
before release and the new backing
after the run. RSP signals immediately before and after RD_LEN
give a separate issue bracket. Public BUSY, the first local
idle read and BREAK retain separate observations. CPU status
polling runs in warm cached code. Independent quiet visits at
four matching gates defer the first status poll until after the
writeback window and retain the resulting payload.

The earliest and latest gates check both lines new and both
lines old respectively. An additional control issues the
writebacks only after observing the RSP's post-drain BREAK.
The guest grades these controls, the fixed release aperture,
qualified wait-visit issue and BREAK apertures, and the payload,
cursor and interrupt guards. At +2,208, the guest and decoder
require old/old for the NOP prefix and new/new for the short
IMEM prefix when the release and both CACHE brackets intersect
the common aperture from the two archived cold runs.

```sh
# USB commands on accu64.z64: RUN 1434 00000004, then RAW 1434
python3 tools/check_rdp_late_refill.py report.bin --check
python3 tools/scope_mailbox.py select accu64.z64 late-refill.z64 1434 4
```

[Direct console qualification](qualification/graphics-scheduling.md#cpu-publication-around-an-rsp-refill)

#### Adjacent hit writebacks around the 128-byte offset

`RUN 1434 00000005` selects DLR2. The RSP and CPU timing images
are shared with DLR1. The source remains physical `268800` and the
single 320-byte DMA still targets DMEM `900`. Each prefix and gate
pairs adjacent dirty lines inside the first 128 bytes, at offsets
`60/70`, with adjacent lines at `70/80`. The scope uses stopped VI
after the same halfline-118 alignment and reverses the visit order.

The polled visits retain the two RSP offer signals and the local
idle and BREAK witnesses separately. The quiet visits delay SP
status reads until after the writeback window. Each packet retains
the exact CACHE and ordered Count marks, all eight received words
and old and new backing guards. The placement comparison joins on
the actual release and both CACHE brackets within each visit.
The early and late tags and the archived-aperture DLR1 crossover
remain scored. Other placement differences are retained as observations.

```sh
# USB commands: RUN 1434 00000005, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 dlr2.z64 1434 00000005
python3 -B tools/check_rdp_late_refill.py capture.bin --check
```

[Direct console qualification](qualification/graphics-scheduling.md#adjacent-hit-writebacks-around-the-128-byte-offset)

#### One CPU writeback during the late RSP refill

`RUN 1434 00000006` selects DLR3. It uses the DLR2 RSP program,
the 136-byte IMEM prefix, and the same stopped-VI release from
halfline 118. One 320-byte DMA runs from physical `268800` to DMEM
`900`. The only published line is at offset `60`, `70`, or `80`.
The second CACHE instruction hits a clean line at `268980`, outside
the source range. Release, both CACHE instructions and the SP status
read retain their DLR2 addresses. The scoped CPU image prepares the
clean line with a cached load and records both valid tags before release.

The primary visits defer SP status until +3,600 Count. They sweep
+2,200 through +2,248 in steps of eight, with +850 and +3,300
controls. The independently polled visits use +2,208, +2,224 and
+2,240. Both keep the release and two CACHE brackets, the SYNC stamp
and the subsequent uncached read bracket. The polled visits also
retain the offer signals, DMA idle and BREAK. The setup reads all
four prior backing words for each candidate line before the beam
anchor, then rereads the selected line after the cached stores.
The packet retains these values, the complete DMA words, settled
backing and clean-line guards.

The guest scores the early and late tags, settled state, ACK, and all
untouched words. The decoder compares placement only with intersecting
release and CACHE brackets and retains the signs and observer effects.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlr3.z64 1434 00000006
python3 -B tools/check_rdp_late_refill.py capture.bin --check
```

[Direct console qualification](qualification/graphics-scheduling.md#one-cpu-writeback-during-the-late-rsp-refill)

### Single-row wide IMEM progress

`RUN 1434 00000004` selects WIM1. A resident issuer below
IMEM `080` offers one `0F80`-byte RDRAM read to `1080`.
The terminal local cursor wraps to `1000`. The two sources
start at offsets `330` and `380` within the same 2 KiB page.
Both cross the same two page boundaries and carry identical
tagged bytes. The RDP is idle, and the same blank NTSC
halfline-192 Count gate controls both source placements.

One observer reads SP_STATUS around the RSP signals immediately
before and after RD_LEN, and tracks the first BUSY and first
clear after BUSY. A separate observer reads only SP_DRAM_ADDR.
It records the first cursor advance, both page transitions
and terminal advance. A CPU Count-only visit provides the
no-early-read control. The Cause.IP2 visit avoids SP MMIO
during the aperture and samples the signal set by the resident
RSP after its first zero-BUSY read. All four observers use
the same issuer and final payload checks.

The Count brackets are CPU observations of register or signal
publication. The final byte checks cover the entire incoming
row, the resident IMEM region and both source guards. The
terminal cursor, resident work count, raw MI.SP and interrupt
ACK are retained independently. The decoder reports alignment
contrasts at intersecting launch apertures and combines the
offer and cursor brackets only as a comparison across visits.

```sh
# USB commands on accu64.z64: RUN 1434 00000004, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem.z64 1434 00000004
python3 -B tools/check_rsp_wide_imem.py report.bin --check --json decoded.json
```

### Wide IMEM register-only observer

`RUN 1434 00000008` selects WIO1. It reuses WIM1's resident issuer,
both guarded source addresses, `1080` destination, idle RDP and closed
NTSC scanout. Reciprocal visits use both original halfline-192 launch
gates. One visit reads only CP0 Count and Cause during DMA. Matched visits
sample Count, SP_STATUS or the idle DPC_STATUS every 40 or 80 Count.
SP_STATUS and DPC_STATUS use the same uncached load instruction. The
Count substitute occupies the same slot in the same warmed code
address. The sampler warms its entire body before waiting for the
absolute launch gate.

The only store from the release opening through the observation
window is the clear-HALT command. The sampler retains the first and
last slot values, their OR, the read-opening timestamps, number of
reads, maximum lateness and the last BUSY / following idle bracket
in registers. It publishes after the aperture. The independent
Cause.IP2 bracket includes any time spent inside a sampled read. Raw
MI.SP, ACK, settled cursors, resident BUSY-loop iterations, source
guards and the complete IMEM verification are recorded afterward.
The decoder reports signed differences only for intersecting
halfline and launch-age brackets.

```sh
# USB commands on accu64.z64: RUN 1434 00000008, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-observer.z64 1434 00000008
python3 -B tools/check_rsp_wide_observer.py report.bin --check --reference console.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-register-only-observer)

### Wide IMEM with cached CPU data accesses

`RUN 1434 0000000C` selects WIC1. It retains the WIM1 issuer, its two
source offsets and payload, and the closed halfline-192 launch gates.
The sampler prewarms all instruction lines and prepares the data cache
before aligning the beam. It uses the same virtual load address and
instruction for a hot line, a clean same-index victim and a dirty
same-index victim. The sampler advances by 16 bytes per tap. The
register-only control substitutes one instruction at that same PC.
A hot-store control pairs the hot load with a cached store to an
independently prewarmed line at a disjoint index. All other arms use a
NOP in the store slot. The quiet control samples only CP0 Cause and
Count during the aperture.

The test schedules the accesses every 64 or 96 Count and keeps the
timestamps and checksum in registers. It records both the first
Cause.IP2 bracket between accesses and a second Cause read after the
last scheduled access, before publishing the samples. Settled raw MI.SP,
ACK, the terminal cursor and the resident loop count come from WIM1's
common completion checks. The test verifies which victim first words
reached backing RAM and verifies the logging words before and after an
explicit post-aperture cache writeback. Those are settled data checks.
The decoder retains CPU service times, signed interrupt differences at
intersecting launch brackets and the cache checks separately.

```sh
# USB commands on accu64.z64: RUN 1434 0000000C, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-cache.z64 1434 0000000c
python3 -B tools/check_rsp_wide_refill.py report.bin --check --reference console.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-with-cached-cpu-data-accesses)

### Wide IMEM with cached write allocation

`RUN 1434 00000010` selects WIC2. The same WIC1 sampler, fixed
execution address, cache indices and launch gates support three
additional arms. They use a zero-word cached SW to the original
load address with warm, clean-victim and dirty-victim preparation.
The SW replaces the LW at the same instruction slot. The Count
stamps, Cause polling, address step and remaining instructions
are shared. The hit, clean and dirty LW arms run in the same
reciprocal visits for paired comparison.

The packet retains the first, maximum and last access bracket,
the independent post-replay Cause.IP2 sample and the resident RSP
loop count. After the aperture, it checks the destination tags
and reads the cached words and their untouched neighbors. It
separately checks old backing and the words published by explicit
writeback. Displaced victim writes and new demand writes have
separate witnesses. The decoder also reports a four-arm contrast
for the additional dirty penalty under SW versus LW at intersecting
launch brackets.

```sh
# USB commands on accu64.z64: RUN 1434 00000010, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-allocate.z64 1434 00000010
python3 -B tools/check_rsp_wide_refill.py report.bin --check --reference console.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-with-cached-write-allocation)

### Wide IMEM with a faster cache cadence

`RUN 1434 00000014` selects WIC3. It adds the nominal 48-Count
cadence to the WIC2 load and store matrix and retains its 64- and
96-Count controls in the same reciprocal visits. The demand
instruction stays at the original installed PC. Demand, victim
and logging line placements, both DMA sources and all cache
tags, data and backing checks use the WIC2 fixture. The new
cadence has the same 19-line footprint as the 64-Count control.

The sampler follows the next scheduled deadline and issues a
late access as soon as the loop reaches it. It packs each
opening's lateness into three CPU registers after the access.
It publishes the record after the aperture. The packet
retains the actual access count, raw endpoints and maximum
lateness. The decoder reconstructs per-slot Count openings,
their gaps and overruns, and compares IRQ brackets at
intersecting launch phases. A packed value saturated at
1,023 Count is marked as a lower bound for intermediate samples. The original WIC2 selector has its own
qualified sampler and packet.

```sh
# USB commands on accu64.z64: RUN 1434 00000014, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-fast.z64 1434 00000014
python3 -B tools/check_rsp_wide_refill.py report.bin --check --reference console.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-with-a-faster-cache-cadence)

### Wide IMEM with per-access close timing

`RUN 1434 00000018` selects WIC4. It uses the WIC3 matrix, launch
brackets, demand PC, and tag and backing checks. One subtraction
in the existing branch delay slot sends opening-to-close deltas
to the same register packer. The original WIC3 selector continues
to export actual openings. Both selectors retain first and last
raw Count stamps and the maximum access duration.

The decoder can pair WIC4 with a separate WIC3 capture at the
same phase. It reports each access duration and opening gap and
estimates the remaining time from access close to the next
opening. The estimate combines independent visits and includes
the sampler and its scheduling work between accesses. The
per-access trace measures the interval between the CPU Count
stamps.

```sh
# USB commands on accu64.z64: RUN 1434 00000018, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-close.z64 1434 00000018
python3 -B tools/check_rsp_wide_refill.py closes.bin --check --openings openings.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-with-per-access-close-timing)

### Wide IMEM with one cached CPU demand

`RUN 1434 0000001c` selects the single-demand scope on NTSC
with the Expansion Pak. The extended packet is WIS2.
It uses the original resident RSP issuer and the 3,968-byte row
from physical `0x270330` into IMEM `0x1080`. VI has width 320,
`H_START=0` and an empty `V_START=0x03ff0000`. The release is
scheduled after halfline 190→192. The demand sweep uses nominal
release-relative gates 288–312 in two-Count steps, in forward
and reverse order.

| Placement | RSP source | CPU demand | CPU victim |
| --- | ---: | ---: | ---: |
| Overlap | `0x270330` | `0x276a40` | `0x270a40` |
| Separated | `0x270330` | `0x676a40` | `0x570a40` |

The demand PC is `0x802721e0`. Both placements use the same
cache index and page offsets. In the overlap pair a dirty victim
can write one changed canary in the DMA source row. The separated
pair moves both CPU addresses while holding the RSP source
fixed. It compares two physical layouts without requiring a
hardware bank decode. The canary copied by DMA, backing data,
data-cache tags, resident IMEM and guard words are checked
separately from timing.

Each phase compares a dependent cached LW with clean and dirty
victims, a DMA-off replay that substitutes a NOP for the RSP
`RD_LEN` write, and a register-only CPU replay at the demand PC.
The LW is bracketed with Count and a dependent XOR. Results stay
in registers until the end of the aperture. Separate cursor
visits substitute a single SP_DRAM_ADDR read at the same PC.
WIS2 keeps the original 320 WIS1 visits in order, including the
288- and 312-Count taps. It appends reciprocal sweeps at 224,
248, 280, 296, 304, 320, 332, 344, 464, 488, 512, 560 and
624 Count after release in both layouts. Each new visit uses
the same RSP program and clean cache preparation as the
original cursor controls.

The packet retains the beam and release brackets, CPU access
endpoints, raw Cause samples, and post-drain Cause.IP2 bracket.
Terminal SP/MI, ACK and final IMEM are checked after the timed
window. An already asserted dry-arm IP2 has a release-to-first-
positive bracket.

The decoder reports signed Count by operation, placement and
visit. It identifies comparisons that intersect at the sampled
release and CPU opening, both relative to the beam and relative
to release. It accepts both WIS1 and WIS2 and reports cursor
values and independent below/at-or-above samples for the source
page boundaries at `0x270800` and `0x271000`, the overlapping
word at `0x270a40`, and the terminal cursor. The Count bracket
combines separate visits and describes public cursor progress.
The copied IMEM canary remains the source-data witness.
WIC4 retains the sustained-load trace.

```sh
# USB commands on accu64.z64: RUN 1434 0000001c, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-single.z64 1434 0000001c
python3 -B tools/check_rsp_wide_single.py report.bin --check --reference console.bin
```

[Original single-demand qualification](qualification/graphics-scheduling.md#wide-imem-with-one-cached-cpu-demand) · [Cursor sweep qualification](qualification/graphics-scheduling.md#wide-imem-single-read-cursor-sweep)

### Wide IMEM refill and cursor phase sweep

`RUN 1434 00000030` selects WIS3 on NTSC with an Expansion
Pak. It uses WIS2's `0x270330` source, full 3,968-byte
IMEM row, clean victim and both original placements.
The installed LW at `0x802721e0` and its Count and
dependent-XORI instructions have the original addresses and
encoding.

A warmed instruction delay advances the same opening by two
CPU clocks per programmed step. The sweep uses 27 release-relative
steps from +288 through +314 Count, with margins around the
+292…+312 region. The CPU chooses the delay before the HALT
write. The two visits reverse the entire matrix. Each
placement and step has four separately staged executions.

- One dependent LW with live wide IMEM DMA
- The same LW with the RSP RD_LEN replaced by NOP
- One SP_DRAM_ADDR read at the LW slot with live DMA
- The same SP_DRAM_ADDR read with RD_LEN replaced by NOP

The CPU records each timed slot's own opening and return, the
release and beam brackets, and the post-drain Cause.IP2
bracket. The raw public address and terminal SP/MI and ACK
fields accompany the original cache, backing and payload
guards. The dry cursor must retain its preceding value.

The decoder keeps the before-write Count label separate from
the full release-relative aperture. It matches observed
openings for the CPU comparison and the independent register
taps, and marks which remapped-minus-original comparisons of
the two live-minus-off timings have intersecting apertures.
The public address records the value returned during its read
bracket.

```sh
# USB commands on accu64.z64: RUN 1434 00000030, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-phase.z64 1434 00000030
python3 -B tools/check_rsp_wide_single.py report.bin --check --reference console.bin
```

[Console qualification](qualification/graphics-scheduling.md#wide-imem-refill-and-cursor-phase-sweep)

### Wide IMEM source phase

`RUN 1434 00000034` selects WIS4, a companion to the original
WIS3 selector. The 3,968-byte DMA row starts at `0x270370`,
64 bytes after the original start in the same 2 KiB page.
The first-page part of the transfer is 1,168 bytes instead of
1,232. The source is seeded with the same ordered payload and
guard words. The CPU demand and victim addresses and both
reciprocal orders stay fixed. The separated victim keeps its
original clean contents. The overlapping victim contains
the source word at that physical address.

The same installed sampler runs the two original placements,
four independently staged live/off LW and cursor arms, and
one-Count steps from +282 through +308. Both sweeps cover the
public cursor steps to `0x270a00` and `0x270a80`. Each
bracket retains the observed beam and release phase and the
completed Cause.IP2 witness. Returned cursor words are shown
as absolute addresses, advance from the source start, and
offset from the common `0x270800` page boundary.

The decoder pairs WIS4 against WIS3 by reciprocal visit,
placement and programmed delay and reports their common
measured opening brackets. Both the signed live-minus-off
LW contrast and its signed change across source phases are
available for each matched opening.

```sh
# USB commands on accu64.z64: RUN 1434 00000034, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 wide-imem-source-phase.z64 1434 00000034
python3 -B tools/check_rsp_wide_single.py relocated.bin --check --reference original.bin
```

### Dry IMEM refill address crossover

`RUN 1434 00000020` selects WIX1 on NTSC with an Expansion Pak.
It uses the same warmed LW at `0x802721e0`, closed scanout and
halfline-192 release as WIS2. Every visit substitutes a NOP
for the RSP RD_LEN write. The original dry RSP sequence still
signals and retires so the usual cursor, IMEM, MI and ACK checks
can verify the negative control.

The matrix crosses demands `0x276a40`, `0x476a40` and `0x676a40`
with prepared victims `0x270a40` and `0x570a40`. Two additional
arms swap the roles of the original pairs, giving demand/victim
addresses `0x270a40/0x276a40` and `0x570a40/0x676a40`.
All addresses share a cache index and the same offset within
their 2 KiB pages. Each preparation seeds the demand and victim
words, then primes the selected victim clean or dirty. The
swapped donor address uses the same explicit demand value as
the other targets. Its backing check accounts for that seed.

The 96 visits include the +288, +300 and +312 Count gates in
reciprocal order. The packet retains raw Count, the beam and
release brackets, prepared and final tags, load result and
backing guards. The decoder compares demand addresses at fixed
victim, victim addresses at fixed demand and dirty-minus-clean
at fixed addresses. It marks actual opening intersections and
retains the four-arm interaction. The two common placements
can also be compared with an archived WIS2 packet.

```sh
# USB commands on accu64.z64: RUN 1434 00000020, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 dry-refill-cross.z64 1434 00000020
python3 -B tools/check_rsp_wide_single.py capture.bin --check --reference other-boot.bin
```

[Console qualification](qualification/graphics-scheduling.md#dry-imem-refill-address-crossover)

### Dry IMEM refill after an uncached predecessor

`RUN 1434 00000024` selects WIX2 on NTSC with an Expansion Pak.
It uses the same warmed LW at `0x802721e0`, halfline 192, closed
H_START, empty V_START, and disabled SP DMA as WIX1. The fixed
prepared victim is `0x570a40`. Both clean and dirty trials use
these same-index physical demands:

| Placement | Physical demand addresses |
| --- | --- |
| Base RDRAM scratch | `0x1a6a40`, `0x1e6a40`, `0x276a40` |
| Either side of 4 MiB | `0x3fea40`, `0x400a40` |
| Higher addresses from WIX1 | `0x476a40`, `0x676a40` |

The final deliberate RDRAM request before the cached demand is
one uncached LW of a tagged word, either at demand + `0x100` in
the same 2 KiB page or at the fixed address `0x226b40`.
The two arms seed both words and use an identical instruction
stream. The uncached access is scheduled 64 Count before the
existing +288, +300 and +312 Count demand gates. The intervening
cached code uses registers and Count while waiting for the
original demand aperture.

The 168 visits run in reciprocal order. The packet retains
both raw Count brackets, their actual separation, the VI edge
and release brackets, the load values, prepared and final tags,
backing guards, and the original dry SP/interrupt witnesses.
The ROM checks the data, aperture, tags and device guards.
The decoder reports signed same-page-minus-disjoint and
dirty-minus-clean differences and marks comparisons with
intersecting openings for both loads. The physical addresses
describe the placements in this fixture.

```sh
# USB commands on accu64.z64: RUN 1434 00000024, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 dry-refill-prior.z64 1434 00000024
python3 -B tools/check_rsp_wide_single.py capture.bin --check --reference other-boot.bin
```

[Console qualification](qualification/graphics-scheduling.md#dry-imem-refill-after-an-uncached-predecessor)

### Queued AI and wide IMEM DMA at one cached refill

`RUN 1434 00000028` selects WIA1 on NTSC with an Expansion Pak.
It uses the original 3,968-byte RSP-issued wide IMEM read, with
source `0x270330` and IMEM destination `0x1080`. The SP-off arm
executes the same resident program with its RD_LEN replaced by a
NOP. The cached LW always targets `0x276a40` with a clean victim
at `0x570a40`. The sampler primes and checks both cache tags
inside a fixed warmed scratch image.

The matrix crosses SP live or dry with an empty or a two-entry
silent AI FIFO. AI stays enabled with standard DACRATE 1520.
The CPU offers both descriptors at a selected lead before the
fixed demand gate, or just after closing the aperture in the
delayed-offer control. Empty arms execute the corresponding
address stores with no length offer. The active 512-byte PCM
descriptor starts at `0x275800` or `0x276800`, on different or
the same 2 KiB page as the demand, respectively. The queued
256-byte descriptor stays at `0x275000`. The ROM checks all
buffer and delimiter words.
These are physical address and page placements.

The sampler aligns to halfline 192 with H_START closed and
V_START empty, then stops VI before the measured releases.
It records SP release and each AI_LEN offer separately, then
measures one dependent LW and its return. The other visits
use that same slot for exactly one AI_LEN, SP_STATUS or
SP_DRAM_ADDR read. The ROM checks BUSY and the interior cursor
in their independent SP visits. The packet carries the
initial and later AI_LEN, AI_STATUS and raw MI, the RSP
completion Cause bracket, terminal SP counters, interrupt
acknowledgement and untouched backing witnesses.

Each physical address and device arm runs at planned AI leads
384, 2,560, 2,624, 2,688, 2,752, 2,816 and 2,944 Count,
plus the delayed-offer control. The visits reverse order.
The finer apertures sample the first post-prefill LEN change
seen in the standard-rate scout.

The decoder keeps absolute Count bands separate from paired
contrasts. The interaction is all-three minus CPU+AI minus
CPU+SP plus CPU-only. It labels Count and prior-release/offer
opening intersections and the independently matched register
taps. AI_LEN change establishes progression in the separate
tap visits, with its own read aperture.

```sh
# USB commands on accu64.z64: RUN 1434 00000028, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 ai-sp-refill.z64 1434 00000028
python3 -B tools/check_rsp_wide_arbiter.py capture.bin --check --reference other-boot.bin
```

[Console qualification](qualification/graphics-scheduling.md#queued-ai-and-wide-imem-dma-at-one-cached-refill)

### Cached refill after one RSP source beat

`RUN 1434 0000002C` selects WIR1 on NTSC with an Expansion Pak.
It holds the timed CPU LW at `0x80272184`, the physical demand at
`0x276a40`, the clean victim at `0x570a40` and the uncached prime
at `0x276b40`. The sampler warms its instruction lines and aligns
to halfline 192 with H_START closed and V_START empty. It stops VI
before the prime and keeps the AI FIFO empty.

The resident RSP performs one eight-byte read to DMEM `0x380`.
Each source has the same low 11 address bits. The clean victim and
CPU load stay fixed as the RSP source changes across the
following physical address groups.

| Source | Placement relative to the CPU demand |
| --- | --- |
| `0x276c40` | Same 2 KiB page |
| `0x277440` | Different 2 KiB page in the same 1 MiB address range |
| `0x476c40` | Different 1 MiB address range |

A matched dry arm replaces only RD_LEN with a NOP. In both arms
the RSP waits for BUSY clear, reads both DMEM words to a separate
witness area, sets SIG2 and raises MI.SP. The CPU waits for that
event using cached CP0 Cause polling and gates the dependent LW
at 56, 72, 96 or 144 Count from the uncached prime's measured
return. The packet retains the actual demand opening, including
any delay first waiting for the RSP. The first positive Cause
sample bounds completion before the demand without an intervening
CPU MMIO or RDRAM access. The terminal SP cursor, local words,
raw interrupt and ACK, final cache tag and backing guards are
collected after timing closes. Each boot visits the same matrix
in forward and reverse order.

The decoder checks the packet layout, keeps absolute Count
values and reports signed live-minus-dry and source-placement
contrasts. It marks intersections in the prime, release and
demand openings. The addresses describe tested physical
placements.

```sh
# USB commands on accu64.z64: RUN 1434 0000002C, then RAW 1434
python3 -B tools/scope_mailbox.py select accu64.z64 sp-row-history.z64 1434 0000002c
python3 -B tools/check_rsp_row_history.py capture.bin --check --reference other-boot.bin
```

[Console qualification](qualification/graphics-scheduling.md#cached-refill-after-one-rsp-source-beat)

## Graphics RSP yields with a live list wrap

ID 1145 uses the #381 graphics and audio scalar workloads, two
SIG0 requests, a fixed release schedule and the silent two-entry
AI FIFO. VI starts at halfline 192 with its scanout windows empty.
The RSP offers END after each graphics segment and issues one
FullSync at the end of the third. Both arms use the same eight fill
draws, PipeSyncs, 72 padding qwords and two audio tasks. The pad
keeps the first range unread at the yield. The last five fills
leave the top 16 rows alone, so the final framebuffer independently
shows the first range's color above the successor's color.

The linear control extends the original END twice. In the wrap
arm, the RSP writes a lower START and its first END after the second
graphics segment. The final segment extends that pending END without
rewriting START. CPU snapshots after the two yielded SP interrupts,
two audio completions and final graphics SP record START, END,
CURRENT, STATUS and raw MI in Count brackets. The wrap arm requires
both range-valid bits while CURRENT is still in the old range. A
separate observation records the first sample in the successor with
both latches clear. The test then checks terminal CURRENT, raw DP
and ACK, and four pixels straddling the draw boundary.

The raw DP interval is signed relative to final SP and retained
separately from fetch completion. The fixture scores the ownership
and event sequence. Absolute Count brackets are measured as
qualification evidence.
[Raw report format](results.md#text)


### Signed renderer tail

ID 1151 reruns the same six linear and wrapped trials with its own
result and trace. It checks the ownership, SP and DP ordering, ACKs
and surfaces for each run, then scores two signed Count intervals.

- Raw final MI.SP to the first accepted successor sample must be
  +74,000 to +77,500 Count. The wrapped arm samples CURRENT in the
  promoted lower range. The linear arm samples CURRENT in the
  appended portion of its existing range. These are joint read
  apertures for the first positive observation.
- Terminal CURRENT to raw MI.DP must be +154,000 to +157,500 Count.

Each interval subtracts the latest possible start from the earliest
possible finish for its lower bound and uses the opposite endpoints
for its upper bound. The raw DP-minus-final-SP interval is also
reported. #1145 retains its separate ownership result and raw trace.
The complete launch, SP polling and renderer-drain path executes from a
self-contained assembly image in named scratch space. It warms itself after
entry and before VI alignment and the Count epoch. Tiny operations expand
as assembler macros; the image makes no calls into C. Live state and samples
have fixed, disjoint scratch views. C prepares the fixture, scores the retained
measurements and performs cleanup after the image returns.

[Raw report format](results.md#text) ·
[Console qualification](qualification/graphics-scheduling.md#graphics-renderer-tail-timing)

The [direct SummerCart64 q117 comparison](qualification/graphics-scheduling.md#sp-owned-wrap-and-the-opening-vi-deadline)
cross-references both controls with the independent one-slot VI
mailbox test.

### Mapped backlog across visible graphics yield and resume

ID 1158 reuses the paced RSP producer from #1145 and #1151 with a
single linear, mapped RDRAM range. All arms settle into the same
NTSC 320×240 RGBA16 scanout and release graphics at halfline 192.
The suite reports an expected region skip on PAL and M-PAL.
The VI reads its own buffer. Graphics writes three increasing END
values for eight private fills and one terminal FullSync. The first
offer places a block of NOPs between its second and third draws. The final five draws
preserve the first sixteen rows. Four color words and two untouched
guards verify both portions of the render.

- The live arm requests SIG0 at +3,000 Count during the first
  segment. After the first END and yielded SP, graphics resumes
  at +12,500 with at least the third draw still unread. The next audio program
  is released at +30,000 after final graphics SP.
- The no-yield arm runs the same three segments and END offers
  continuously, with the same +30,000 audio target.
- The drained control requests the same yield and waits for CURRENT
  to reach the accepted prefix END before resuming. It waits for
  terminal FullSync and acknowledges DP before releasing audio.

The test records raw SP and DP separately from acknowledgement,
and samples the mapped START, END, CURRENT and STATUS before and
after resume, at intermediate END and final SP, and just before
the following audio release. Each sample has a Count aperture and
an unread byte count. The signed Count pairs use the audio release
as zero. The guest checks the state and event order. Absolute Count
values are observations of the guest's schedule and sampling traffic.

The silent AI FIFO is seeded identically at graphics launch. AI_LEN
at the audio release records any change while the drained arm waits.
This fixture's Count and backlog ranges are scoped to its authored
list, independently of the motivating SM64 trace.

`python3 tools/check_gfx_resume.py console.txt --generation 2 --check`
decodes the raw samples and checks the reported ordering.
[Raw report format](results.md#text)

The on-demand VYR1 profile (`RUN 1158 00000001`, then `RAW 1158`)
replays the live, continuous and drained workloads at eight opening
delays in reciprocal order. It uses a warmed cached observer with
DPC_STATUS, MI_INTR and DPC_STATUS reads in one instruction-cache line.
Each read is bounded by Count marks and a dependent register use. The
observer keeps the last IRQ-negative triplet, the first IRQ-positive
triplet, and the last CMD_BUSY opening and first idle return in
registers until the capture ends. The settled CURRENT/END and DP ACK
have their own apertures. The fixed-aperture profile retains the original
SP, AI, beam and render guards.

Decode the raw VYR1 packet with
`python3 tools/check_rdp_resume_edges.py raw.bin --check`.
The signed CMD_BUSY-clear minus raw MI.DP interval retains overlapping
bounds. Busy before and idle after an IRQ-positive MI read identify a
triplet spanning the transition. A busy value on the second STATUS
read would instead demonstrate busy sampled after positive MI. The
legacy Default control keeps its original STATUS and MI reads.

### Conditional second graphics yield under visible scanout

ID 1475 uses the shaded-Z draw lobes
from the incremental-offer fixture. It starts at NTSC halfline
192 with visible scanout and draws into separate guarded color and
depth surfaces. The original three arms run the same bounded no-DMA
RSP program at both scheduled audio slots. Each slot reports raw SP
and has its own ACK.

The CPU requests SIG0 twice at fixed deadlines. The first real
yield follows the first END. After resume, graphics extends the
upper range, writes the lower START in the wrap arms, and offers
the first successor END. It then tests SIG0 after a scalar loop.
The long wrap and long linear arms reach this check after the
second request and can yield before issuing final END. The short
wrap reaches it sooner and can issue final END and BREAK before
that request. The third graphics slot records its SP and DPC state
even when final SP has already arrived. All three use the same
command sequence and render witnesses.

The RSP logs the values it actually writes. A CPU sample counts
as an accepted END when the reported value matches and both range
latches are clear. A recorded lower END can remain pending or be
superseded before an accepted sample is available. The decoder
preserves both cases. The second yield and third slot record
CURRENT's position relative to the upper END, pipe status, an
uncached upper-depth witness and raw MI on both sides of the
sample. Successor CURRENT, terminal CURRENT, raw DP, and its
separate acknowledgment are bracketed independently.

Four additional reciprocal arms offer an 8,640-byte upper prefix
before the first yield. The first-yield and pre-resume samples keep
the accepted START and END fixed. Both samples include Count, DPC
CURRENT and STATUS, raw MI, the RSP offer ledger and an uncached
upper-depth word. The longer first slot either runs a scalar,
no-DMA audio body or writes HALT at the matched deadline. The later
audio slot and conditional second SIG0 still run in all four arms.

The drawn prefix and its equal-size NOP control share the later
draw suffix, lower range, final END and render witnesses. The
decoder reports unread bytes at both endpoints, signed cursor
advance and depth change, the time between the two sampling
apertures, and separate audio release and raw SP intervals.
Signed comparisons pair audio with sham and draw with NOP.
The archived earlier packet format remains readable.

Use the `RUN` row for the verdict in #1475, #1476 and both #1477
modes. The ROM scores the captured schedule, interrupt and ACK
order, END ledger, final cursor, layout, surface hashes and guards
after the timed visits. The raw header's ready word has bit 1 set
for these ROM-scored packets. The failure mask uses bits 0–5 for
setup, schedule timeout, SP schedule or interrupts, RDP offers,
DP completion or the publication aperture, and rendering or
guards.

```sh
# USB commands on accu64.z64: RUN 1475, then RAW 1475
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

The decoder reports the ROM's verdict and timing contrasts for new
captures. It still checks legacy captures without the ROM-scoring
flag. Optional cold-reference comparisons use separately captured
packets for research across runs.
[Console qualification](qualification/graphics-scheduling.md#conditional-second-graphics-yield-under-visible-scanout)

#### Audio slots driven by device events

ID 1515 runs the #1475 RSP producer and its four linear END offers
with raw MI.VI slots at VI lines 194 and 210. The first slot
requests SIG0. The CPU acknowledges the yielded SP interrupt,
releases the scalar audio task and resumes graphics when that
audio task breaks. The second slot either acts on VI immediately
or waits for the earlier FullSync acknowledgment. When graphics
has completed, the CPU dispatches audio without issuing SIG0.

A real FullSync ends the first offered command prefix. Drawn and
equal-length NOP prefixes put that interrupt on opposite sides
of the second VI. Each prefix has both scheduling policies.
The two short producer controls use the NOP prefix and finish
graphics before the second slot. Later draws cover the same
surface and depth footprint in every arm. Each sweep reverses
the previous sweep's visit order.

The CPU records the earlier DP assertion and ACK independently
of final DP. If a suffix remains at the first ACK, the fixture
writes the current END again to continue the linear range. The
packet records that store, the cursor and the END value. The
earlier FullSync and final FullSync each have their own raw MI
and ACK observations.

The report keeps both VI brackets, the observed DPC and SP
state at the second VI, the time the second slot became eligible,
each SIG0 store, each SP BREAK and ACK, audio releases, graphics
resumes and final DP. The ROM scores the expected order and
graphics outcome for each arm, with command-offer and surface
guards. The decoder retains signed differences within a visit
and across exact-geometry reference captures.

```sh
# USB commands on accu64.z64: RUN 1515, then RAW 1515
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#audio-slots-driven-by-device-events)

#### Transient depth at matched CURRENT

The publication arms keep the first accepted END fixed and give
the old upper range until the delayed graphics resume to reach
both cursor cuts. The cuts are START+560 and START+800 bytes.
They are +240 and +480 from the original first-yield cursor.
The recorder retains an overshoot as an unmatched observation.
A matched sample requires CURRENT at the target on both sides of
the uncached reads and raw MI.DP clear at both ends.

Three depth words come from early, middle and late rows of the
same draw. An adjacent out-of-surface guard is also checked.
The matrix crosses color and depth placement independently in
two 2 MiB RDRAM regions, visible and blank H_START, and Z writes
enabled or disabled. Both final surface hashes and the original
yield, successor and interrupt controls remain in the packet.
The decoder reports signed timing and depth differences at
matched offsets as separate fields.

The decoder also reports `START_GCLK` from raw DPC_STATUS
at each exact CURRENT cut. With cold `--reference` packets,
it compares the observed bit against eligible samples with
the same cursor, visit, color/depth layout, Z mode, H_START
and VI_ORIGIN. Each comparison retains the Count aperture,
the preceding CURRENT sample, the launch beam bracket and
the logged first-yield and pre-resume VI_CURRENT snapshots.
It reports signed Count differences and overlap separately
from bit agreement. Unmatched cuts remain in the output.

Use `--check-start-gclk` to require agreement for the
eligible comparisons. The normal functional result and
`--check-reference` depth and timing checks are independent.

[Console qualification](qualification/graphics-scheduling.md#transient-depth-at-matched-current)

#### Final-row publication after a live second-yield handoff

`RUN 1510` extends the #1475 producer and fixed SIG0/audio schedule.
Two real graphics yields and two independent audio completions precede
final SP. At that point the wrapped arm still reads upper CURRENT
with both successor latches pending. The linear arm has extended
the same command bytes monotonically. The upper range contains
176 shaded-Z groups in the large arm or 32 in the shorter control.
The two extents share the same 13,832-byte successor, including one
terminal FullSync. The large arm requires 32–55 KiB of combined
unread work at final SP. The list, shaded render results and
guard hashes match across layouts within each extent.

The launch is at halfline 192 in the original visible NTSC
320×240 RGBA16 configuration, using the same scanout buffer as #1475
and an idle AI DMA queue. The last successor triangle alone touches
the observed color and depth at row 123, column 102. An acknowledged
prime initializes both to sentinels. The CPU verifies the sentinel
before the producer and reads the final value after completion.

After final SP, reciprocal visits sample one of CURRENT, uncached color,
uncached depth, or MI alone at the same requested cadence. Each observer
retains the last negative and first positive sample and its raw MI values.
The cursor visit also records the first observed successor aperture and
status. All visits independently bracket the first raw MI.DP, a separate
pre-ACK read and the ACK itself. The MI-only visit provides a control for
the repeated reads. Surface publication is the visibility of the selected
word at this CPU aperture.

The ROM checks SP command windows, interrupt and ACK ordering, ownership,
and the rendered marker and guards. The cursor visit requires terminal
CURRENT before the raw MI.DP bracket. A surface visit fails if it still
reads the sentinel after observing raw MI.DP. A surface change and MI.DP
assertion within one sample leave their order unresolved. The ROM also
requires the DP delay brackets to separate the large list from the short
control and either surface observer from MI alone. Use the `RUN 1510`
result row for the verdict.

Send `RAW 1510` after the run. The version 7 decoder exports the raw
traces, signed intervals from final SP, observer-versus-MI-only and
wrapped-minus-linear contrasts, and absolute received values. The
original small and early-depth visits remain available under their
existing IDs.

```sh
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#final-row-publication-after-a-live-second-yield-handoff)

##### CPU halfword read placement and cadence

Send `RUN 1510 00000001` on an NTSC console with an Expansion Pak,
then `RAW 1510`. The profile repeats the short and large extents and
the wrapped and linear layouts of the terminal-publication workload.
It keeps the original commands, producer, launch VI and final image
checks. It visits all 32 combinations in both orders.

Each aperture brackets a single uncached `LHU` with raw MI reads.
The data address is the final color pixel, an out-of-draw guard in
the same 2 KiB row, or the same guard word at its +4 MiB alias. The
register sham uses an OR in the same instruction slot. Both guards
carry identical halfwords and neighbors. The ROM restores the
same-row guard after checking it so the original color hash still
covers the complete image.

The probe runs at 384 or 1,536 Count per aperture. A terminal
CURRENT tap follows the closing MI read at both cadences. The
trace retains the last clear and first asserted MI bracket, the
last active and first terminal cursor bracket, the corresponding
pixel visibility bracket, and the separate pre-ACK and ACK stamps.
A post-ACK fallback records the first changed color when the
pixel still has its initial value at the IRQ aperture. Overlapping
brackets leave the event order unresolved.

The copied sampler runs at `801A8000`. It preloads all 16 of its
I-cache lines, keeps state in registers from the launch gate
through the final tap, and records the caller's stack address
outside that aperture. The caller stages the sampler work record
before RSP release and supplies the first aperture's final-SP-relative
deadline at handoff. The only sampler word that changes across
the four reads is the sham instruction. The existing unparameterized
profile still uses its original code addresses and packet format.

The ROM checks matched openings, the offered ranges, acknowledgements,
all rendered output and guards. For terminal CURRENT and raw MI.DP
separately, it checks that the fast read penalties exceed the
corresponding slow penalties and that the two fast local reads cost
more than the fast remote guard. The decoder retains signed intervals
over the register sham, between placements, and between cadences.

```sh
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#cpu-halfword-read-placement-and-cadence)

#### Raster service across draw footprints and bursts

`RUN 1510 00000002` measures an independently submitted shaded-Z
list using the #1510 surface placement and the 160×32 and 208×52
upper-lobe geometries from #1510 and #1515. The RSP is halted and the
other DMA devices are idle. The fixture crosses 16 and 240 draws
with closed and open H_START. Both VI windows use the same NTSC
320-wide RGBA16 frame, origin and vertical timing. Each of the
eight combinations runs in forward and reverse order.

Every group contains an opcode 0D shaded-Z triangle, PipeSync and
fixed NOP padding. All groups use one-cycle mode `00552078` and
descending Z values. The first 16 groups are byte-identical between
bursts at each footprint. A single terminal FullSync follows each
burst. Both H_START settings use the same START, END, list bytes,
image bases and shaded output. The test checks the full color and
depth hashes, covered pixels, sentinel borders and fresh DP ACK.

The copied observer at `801A8000` warms its I-cache lines before
the 190→192 VI transition. It issues START/END at one scheduled
age and samples CURRENT and raw MI.DP every 384 Count. Both
events retain their own last-negative and first-positive bounds.
The timed sampler issues no surface reads. The guest records the
realized opening brackets and the final VI, SP and DPC state.
The ROM grades the two END-relative intervals and the two
open-minus-closed contrasts independently against console
calibration. The post-terminal Count window remains visible.

After the scoped run, send `RAW 1510`.

```sh
python3 -B tools/check_rdp_raster_service.py capture.bin --reference hardware.bin
```

The decoder reports END-to-terminal, END-to-raw-DP and the
post-terminal interval in Count. It retains the signed open/closed,
wide/narrow, sustained/short and interaction brackets. Each
comparison carries its opening overlap.


#### Textured depth placement across draw footprints

`RUN 1510 00000003` selects TZF1. With the RSP halted, the CPU makes a
single mapped START/END offer at halfline 192. The 160×32 and 208×52
footprints have 32 and 52 populated spans and cover 1,280 and 2,704
aligned RGBA16 qwords in their geometric footprint per color or depth plane. Each command group has
one one-cycle shaded and textured 0F draw, PipeSync and padding. The
16-draw list is the common prefix of the 240-draw list up to FullSync.

A separate primer loads the same tile and sets opaque mode
`EF882C3F 00552078` or interpenetrating mode `EF882C3F 00442478`.
The far and near depth clears use identical descending draw depths.
The far clear permits color and Z updates across the footprint. The
near clear preserves both initial surfaces. The entire surface hashes,
touched-pixel counts, depth endpoints and outside guards authenticate
these outcomes.

The color and depth bases are `0x580020` and `0x590820` or the
matching addresses 2 MiB higher. Matching arms keep color fixed and switch depth
between the two address regions. The reverse placement moves color
to the high region and repeats the depth pair. Both placements run
with open or closed H_START and a fixed scanout origin. The second
visit reverses arm order.

The warmed sampler retains the actual CURRENT and raw MI at about
+3,072 and +12,288 Count after END. It brackets terminal CURRENT and
raw MI.DP independently. Pairwise signed terminal, interrupt and cursor
deltas use intersecting measured launch brackets. The ROM scores the
five observed timing directions independently of absolute times.
Visible, shared, depth-pass, wide and sustained arms take longer
than their paired controls. Raw MI.DP follows terminal CURRENT.
The raw packet retains the last active cursor, full surface hashes
and device guards.

```sh
python3 tools/scope_mailbox.py select accu64.z64 textured-depth.z64 1510 00000003
python3 tools/check_rdp_depth_footprint.py capture.bin --json textured-depth.json
```

#### Narrow textured spans and split FullSync

`RUN 1510 00000004` selects TNZ1. Send `RAW 1510` after the run
or cold-boot a mailbox ROM. It uses TZF1's halted-SP primer, fixed
texture and opaque/interpenetrating Z modes. The four narrow shapes
cover 1, 2, 4 and 8 aligned RGBA16 qwords per span. The 160×32 shape
is the wide control. The 16×64 and 32×32 shapes cover the same total
number of qwords in each pass and use different numbers of spans.

Each of 16 passes draws two disjoint row bands with the same depth.
The reciprocal command order draws the lower band first and retains
the same pixels, depth sequence and command count. Within each order,
the matrices cross far and near depth clears, H_START open and closed
and launches at halflines 192 and 8. The programmed vertical window is
fixed. Halfline 192 starts in the active window and halfline 8 starts
above it. The 1- and 8-qword shapes also have matched depth placement
at `0x590820` and `0x790820` with color fixed at `0x580020`.

The raw packet contains two early CURRENT and MI samples, the last
nonterminal CURRENT and its Count, and independent terminal CURRENT
and raw MI.DP brackets. The decoder retains signed differences and
actual launch and sample intersections. Function checks cover command
hashes, rendered colors, depths, touched pixels, surface guards,
quiet-device state and DP acknowledgement.

The packet also has a single 208×52 draw with the same FullSync bytes
in both offer schedules. The split schedule offers only through the
draw, then extends END to include FullSync about 18,432 Count after the
first offer. The other schedule offers both at the first END and uses
the same extension slot as a sham. Separate visits pair a final-row
color read and a register sham at each sample age. Each visit records
CURRENT, STATUS, raw MI.DP, END and the relevant Count brackets before
the extension. The final color and depth hashes match across all visits.

```sh
python3 tools/scope_mailbox.py select accu64.z64 narrow-texture.z64 1510 00000004
python3 tools/check_rdp_narrow_spans.py capture.bin --json narrow-texture.json
```


#### Shaded texture right edge at a memory word boundary

`RUN 1510 00000008` selects TEW4. The left edge stays at X=16
and the integer right edge gives spans of 3, 4, 5 or 31, 32,
33 pixels. Both sweeps keep TNZ1's two 16-row bands, 0F draw
commands, 32-group list, generated texture, surfaces and mode
`00552078`. The launch is matched at halfline 192 with
H_START held closed. Far and near Z clears separate passing
draws from visits with no color or Z writes.

Each geometry and clear has three independent observers in both
visit orders. The early observer reads only CURRENT at +768
and +3,072 Count. The terminal observer polls only CURRENT
at 96-Count intervals. The interrupt observer polls only raw
MI at the same interval. All three retain their original offer
bracket and check the settled range, raw MI.DP, ACK, beam
and idle-device state. The packet retains both touched masks,
the actual qwords beginning at X=20 or X=48, and the next untouched
right qword for every populated row. The guest checks the surrounding
guards and verifies which of the four boundary lanes was written.
It also checks matching openings and the signed
terminal and raw DP steps. The decoder reports the early cursor
differences and both signed completion brackets.

```sh
python3 tools/scope_mailbox.py select accu64.z64 right-edge.z64 1510 00000008
python3 tools/check_rdp_right_edge.py capture.bin --check
```

#### Textured right-edge service by span height and draw count

`RUN 1510 00000009` selects TEW5. The line-192 crossover holds
H_START closed and reuses TEW4's texture, 0F render mode and
surfaces. The left edge stays at X=16 and widths are 31, 32 and
33 pixels. Each geometry is offered with far and near Z clears.

| Layout | Draws | Rows per draw | Populated spans | Surface rows |
| --- | ---: | ---: | ---: | ---: |
| Short | 32 | 16 | 512 | 32 |
| Tall | 32 | 32 | 1024 | 64 |
| Split | 64 | 16 | 1024 | 64 |

The split layout divides each tall draw into two disjoint bands.
It keeps the final coverage and 16-pass depth sequence at each
pixel and adds one draw and PipeSync per split. The short layout
keeps the original TEW4 workload. The independent halfline-8
profile crosses widths 4 and 5 with H_START closed and open
using the far clear. Its post-sample VI_CURRENT must remain above
the active vertical window.

Each geometry has early CURRENT, terminal CURRENT and raw MI.DP
observers in both visit orders. The sampler keeps the TEW4 code
slot, offer instructions, early cut ages and 96-Count poll cadence.
The packet retains the actual offer and post-observer VI brackets,
device guards and the ACK. It also retains both raw boundary qwords,
the neighboring guards and both coverage masks for each geometry's
first early visit. The guest checks the masks and words on every
visit and matches the full surface hashes and launch apertures.
The decoder reports signed edge, equal-span split and border
contrasts at intersecting openings, along with their interactions.

```sh
python3 tools/scope_mailbox.py select accu64.z64 edge-height.z64 1510 00000009
python3 tools/check_rdp_edge_height.py capture.bin --check
```

#### Repeated mapped LoadBlock and triangle composition

`RUN 1510 0000000A` selects MTC1. Each visit offers one mapped
2,312-byte list with 16 identical groups and a final FullSync.
A group contains LoadSync, one width-one RGBA16 LoadBlock or
NOP, and four non-textured triangle slots. The upload reads
2 KiB from `0x57f000` with zero S/T origin, DXT 256 and tile 7
at TMEM zero. The triangle slots contain NOPs, zero-area
triangles, or flat red triangles. Masking either treatment
preserves every group boundary and the END address.

The sampler offers END on halfline 192 with H_START closed and
SP halted, AI idle and PI/SI quiet. Forward and reverse visits
each repeat the same six lists. Each list has independent
terminal CURRENT, raw MI.DP and DPC_STATUS observers. The
status visits keep full words at +768 and +3,072 Count.
All visits retain settled DPC_TMEM before and after the list,
raw MI before and after ACK, and the beam and RI guards.
The guest checks both independent flat color markers, every
pixel in the color image, neighboring guards, and source and
command integrity. Terminal CURRENT and MI.DP have independent
upload-minus-mask timing checks. The decoder gives signed upload-minus-mask
intervals and difference-of-differences at intersecting
offer apertures, with raw brackets retained for each visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mtc1.z64 1510 0000000A
python3 -B tools/check_rdp_mapped_texture_composition.py report.bin --check
```

[Console qualification](qualification/rdp-raster.md#repeated-mapped-loadblock-and-triangle-composition)

#### Mapped LoadBlock during visible scanout

`RUN 1510 0000000B` selects MTV2. The scope reuses the MTC1
load-only and zero-area command lists, the 2 KiB texture at
`0x57f000` and the installed END sampler. Each reciprocal visit
crosses the upload and draw choices with H_START closed or
`006C02EC` and two identical 320-wide RGBA16 scan planes.
The beam starts at halfline 192 with the same vertical window,
scales and stride in all arms. The fixture crosses an empty
field before enabling scanout for each visit.

The original VI origin is `0x1fe800`. The second origin is
`0x550000` in the texture's 1 MiB address group, with the scanned
plane entirely outside the texture's 2 KiB page. The pair
changes physical placement without assigning an RDRAM bank.
The same command and color addresses are used in every arm.

The packet keeps the END and opening beam brackets, a separate
beam read after each observer closes, and settled VI and RI
readbacks. Current, raw MI.DP and sparse TMEM_BUSY have independent
visits. The settled DPC_TMEM delta and untouched color and scan
planes are retained. The guest scores the closed upload cost,
the signed scanout and placement effects, the change in the
zero-area contrast and the texture activity witnesses.
The decoder compares upload cost across
scanout states and the change in zero-area cost with scanout,
using intersecting END apertures for every contributing visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mtv2.z64 1510 0000000B
python3 -B tools/check_rdp_mapped_texture_scanout.py report.bin --check
```

[Console qualification](qualification/rdp-raster.md#mapped-loadblock-during-visible-scanout)

#### Empty textured triangles during mapped uploads

`RUN 1510 0000000C` followed by `RAW 1510` selects MTE1.
The single mapped offer contains 16 groups, each with LoadSync,
a width-one RGBA16 2 KiB LoadBlock or NoOp, and four 22-qword
draw slots. The slots contain only NoOps, an empty opcode 08,
or an empty shade-and-texture opcode 0E or 0F. Unused qwords
are zero. All three opcodes use the same edge words with equal
upper, middle and lower Y. Opcode 0F adds the depth coefficients.
Both the TMEM primer and the common `00552048` other-modes word
are fixed. Z compare and update are disabled.

All 1,442 qwords use the same command base. Texture, color and
depth remain at `0x57f000`, `0x580020` and `0x590820`.
The original MTV2 scan plane at `0x1fe800` is paired with
H_START closed and `006C02EC` open at halfline 192.
The reciprocal visits independently observe terminal CURRENT,
raw MI.DP and DPC_STATUS at +768 and +3,072 Count. They retain the
settled DPC_TMEM counters and initial and post-observer beam
brackets. The guest checks the paired launch windows, command
and texture integrity, untouched color and depth, and fresh DP
interrupt and acknowledgment.

The decoder reports absolute intervals, 0E and 0F minus 08,
upload-minus-mask, and each draw's upload effect relative to
the padded NoOp control. Use only matched launch cohorts when
comparing those intervals. MTC1 and MTV2 retain their original
slot lengths and score bands.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mte1.z64 1510 0000000C
python3 -B tools/check_rdp_mapped_texture_empty.py report.bin --check
```

#### Single mapped LoadBlock clock

`RUN 1510 0000000E` followed by `RAW 1510` selects LBC1.
It reuses the MTE1 command arena, halfline-192 END sampler,
scan plane and guarded surfaces. One mapped list contains
SetTextureImage for width-one RGBA16, a LoadSync and LoadBlock
pair, a padded NoOp tail and one final FullSync. The masked
list replaces both upload qwords with NoOps at offsets +8 and
+16. The list has 128 qwords within one 2 KiB command page
and draws no pixels.

The 3,200-byte upload uses S=T=0, tile 7 at TMEM zero and
DXT 103. Sources `0x57D1C0` and `0x57D740` begin in
the same 2 KiB page and span two and three pages respectively.
Each arm seeds the same generated words before launch. A
2,048-byte DXT-256 control uses `0x57D1C0`. The matrix
pairs H_START zero with `0x006C02EC` at the same scan origin.

Independent visits take two sparse DPC_STATUS taps, two sparse
DPC_CURRENT taps, a terminal CURRENT bracket or a raw MI.DP
bracket. DPC_TMEM is read after the primer and after a common
settle deadline. Readback verifies the fresh FullSync and ACK,
unchanged color and depth, and all source and surface guards.
[Raw packet and decoder](results.md#lbc1-single-loadblock-clock)


[Console qualification](qualification/rdp-raster.md#empty-textured-triangles-during-mapped-uploads)

#### RGBA16 LoadBlock page offsets

Select **LoadBlock page offsets** under #1510 or send
`RUN 1510 0000001F` followed by `RAW 1510`. LPO1 uses LBC1's
generated RGBA16 source pattern, guarded surfaces, scan plane and
warmed CPU observer. The four starts are `0x57D1C0`, `0x57D1C8`,
`0x57D0C8` and `0x57D3C8`. They occupy the same 2 KiB starting page.
Every load is width one and uses `F3000000 073FF100`, with S=T=0,
tile 7 at TMEM zero, 2,048 bytes and DXT 256.

One group and sixteen groups use the same 13-qword template. PipeSync,
color and texture images, combine and mode writes, tile setup, the
LoadSync/LoadBlock slots and render tile settings stay at fixed group
offsets. The matched mask replaces just the LoadSync and LoadBlock
slots with NoOps. Each list has a single mapped END through FullSync
and draws no pixels. SP stays halted. The one-group and repeated
arms for each offset have identical first groups. Before each offer the
guest seeds TMEM and runs the same untimed surface primer.

The matrix crosses H_START closed and visible with a half-line 192
launch and the same vertical window. It retains three independent
observers in each order. Two sparse CURRENT taps open at +768 and
+3,072 Count. Separate visits bracket terminal CURRENT and raw MI.DP.
All retain endpoint DPC_TMEM, the accepted range and settled device
state. The functional check covers the masks, quiet devices, source
and surface guards, the launch phase, a fresh FullSync and ACK.

The timing grade uses DPC_TMEM from the sparse CURRENT visits.
The single and repeated closed bands are 800–860 and 13,250–13,850
ticks. The corresponding visible bands are 900–1,024 and
14,500–15,450. The endpoint-poll visits retain their own counter
values. The decoder reports signed upload-minus-mask, offset-minus-0x1c0
and repeated-minus-sixteen-singles contrasts with phase intersections.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lpo1.z64 1510 0000001F
python3 -B tools/check_rdp_loadblock_page_offsets.py --check cold-a.bin > cold-a.json
```

[Console qualification](qualification/rdp-raster.md#lpo1-rgba16-loadblock-page-offsets)

#### Populated 0E tile pairs during mapped uploads

Select **Populated 0E tile pairs** in #1510 or send
`RUN 1510 0000001E` followed by `RAW 1510`. PTP1 crosses populated
and degenerate 0E pairs with masked and active uploads, at 4 and 12
pairs per offer. Each populated pair covers an 80×20 patch with two
complementary triangles and a shared diagonal of −4 pixels per row.
Groups tile adjacent patches, three across, alternating which triangle
is issued first. The triangles sample a generated texel with red and green
shades. The render target is a 320-wide RGBA16 image at the 2 KiB-aligned
address `0x580000` with one-cycle mode `EF882C3F 00552048`.

A settled primer clears the target and preloads the generated 3,200-byte
texture from `0x57D1C0`. Its width-one RGBA16 source and tile 7 at TMEM
zero use the LBC1 DXT-103 encoding. Each 344-byte group contains PipeSync,
LoadSync, a LoadBlock or one NoOp qword, and the same two 0E slots.
Short and long lists share their first four groups verbatim. A single
mapped END exposes the entire selected list through its final FullSync.
SP stays halted and the CPU observer runs from the warmed, fixed
raster sampler.

The active vertical window stays programmed in all visits. Closed and
visible H_START launch at half-line 192. A third setup keeps H_START
open and launches in vertical blank at half-line 24. The latter keeps
scanout configured through completion, so long raster arms can cross
into the visible window.

Three independent observers retain CURRENT at the early +768 and +3072
Count taps, terminal CURRENT, and raw MI.DP. Endpoint DPC_TMEM reads are
outside each observer aperture. The 144 visits preserve raw Count and
beam stamps, command and texture checksums, both per-patch color markers,
the full settled color hash, guards, the fresh interrupt, and ACK. The
guest checks the painted footprint, source, device state, and launch
controls. The decoder reports signed timing and DPC_TMEM contrasts for
the four work combinations, their interaction and the 12-minus-4 group
comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ptp1.z64 1510 0000001E
python3 -B tools/check_rdp_populated_tile_pairs.py --check cold-a.bin > cold-a.json
```

[Console qualification](qualification/rdp-raster.md#ptp1-populated-0e-tile-pairs)

#### LoadBlock with stale VI_CURRENT

Select **LoadBlock live beam** in #1510's C-up Options, or send
`RUN 1510 0000000F` and then `RAW 1510` over USB. LBL1 reuses the exact
LBC1 commands, primer, scan origin, and guards for the 3,200-byte DXT-103
and 2,048-byte DXT-256 uploads at `0x57D1C0`. An untimed LoadTile
initializes all of TMEM before the LBC1 primer on each visit. Each upload has a matched mask
with the same NoOp tail and fresh FullSync.

The warmed sampler polls raw MI.VI at halfline 24, reads VI_CURRENT once,
then acknowledges VI and waits for the programmed halfline-192 compare.
That is the only VI_CURRENT load before START, END, and the selected
observation. H_START zero and
`0x006C02EC` use the same VI timing and the same scan origin. Forward
and reverse visits independently capture sparse STATUS and CURRENT
cuts, terminal CURRENT, and raw MI.DP. Settled DPC_TMEM provides an
independent service count. The packet retains both raw VI interrupt
windows, the early VI_CURRENT read bracket and value, actual END
timing, RI snapshots, and final device and surface guards.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lbl1.z64 1510 0000000F
python3 -B tools/check_rdp_loadblock_live_beam.py report.bin --check
```

#### Horizontal phase of a single LoadBlock

Select **Full LoadBlock phase sweep** under #2477 or send
`RUN 2477 00000001`, then `RAW 2477`. LBH1 uses LBL1's
4 KiB TMEM initialization and narrow primer, width-one RGBA16
source at `0x57D1C0`, and 128-qword mapped list. All arms
end with FullSync and leave the guarded color and depth planes
untouched. The two mask slots substitute NoOps for LoadSync
and LoadBlock. VI runs with H_START zero or `0x006C02EC` in
each pair, while SP, AI, PI and SI stay idle.

Each full sweep visit reads VI_CURRENT at the early raw MI.VI
compare on half-line 24. It then brackets the raw compare on
half-line 192 and schedules DPC_END from the closing Count stamp.
The actual offer bracket includes the uncertainty of both the
compare and END. START prepares the address latch before the
offer deadline. Each forward and reverse sweep runs both the
3,200-byte DXT-103 upload and the 2,048-byte DXT-256 control.
Independent visits observe the settled TMEM counter, terminal
DPC_CURRENT, or raw MI.DP. A TMEM-only visit spins on Count from
END through the settling interval.

The SDK reference describes DXT and texture placement. The TMEM
counter counts RDP clocks spent loading TMEM.
[SDK LoadBlock reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/gdp/gDPLoadBlock.html) ·
[RSP Programmer's Guide, p. 93](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=93)
The VI compare and END brackets use free-running CP0 Count.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

H_START gives the programmed video window. The HRE1 refill
apertures and LBH1's measured offers supply the phase reference
for memory service. An END after the late fetch window can
still leave upload work active during another window.

Default runs the 3,200-byte counter comparison at the +224 Count
deadline. It gives each H_START arm one masked and one upload
visit. The compact mask and upload use half-lines 120 and 480
respectively, with the same half-line and measured horizontal
phase for each closed/visible pair. The full sweep compares all
four treatments at half-line 192. The Timing row combines counter
and elapsed Count checks using the shared signed ppm scale.
[Timing scoring](timing-scoring.md#common-measurement-scale)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lbh1.z64 2477 00000001
python3 -B tools/check_rdp_loadblock_horizontal.py --check raw.bin > decoded.json
```

[Raw packet and signed comparisons](results.md#lbh1-loadblock-horizontal-phase) ·
[Console qualification](qualification/rdp-texture.md#lbh1-loadblock-horizontal-phase)

#### Absolute LoadBlock intake and refill

Select **LoadBlock intake** in #1510's C-up Options, or send
`RUN 1510 00000010` followed by `RAW 1510` over USB. LBI1 reuses
LBL1's full TMEM primer, width-one RGBA16 source, 3,200-byte DXT-103
and 2,048-byte DXT-256 lists, exact upload masks, and closed/visible
scanout. The single early VI_CURRENT read is at halfline 24.
The independently bracketed raw MI.VI compare at halfline 192 anchors
the END offer. Scanout is prepared across an empty field at the start
of each horizontal block and held at the same settings across its visits.

One warmed observer captures the first nonzero CURRENT and the first
CURRENT above the 240-byte prefix. Separate one-shot visits read
CURRENT, STATUS or DPC_TMEM at programmed ages +20 to +176 and +648 to
+1344 Count after the closing END stamp. These controls show whether
repeated CURRENT reads affect refill timing and let the counter and
TMEM_BUSY be compared at matched apertures. The packet preserves the
last unchanged and first changed reads, full register words, and the
opening and closing Count values. Separate terminal CURRENT and raw
MI.DP visits use the qualified LBL1 completion bands. The first CURRENT
movement and 240-byte crossing use their own Count bounds from the
direct pilot. The scope also checks the scanout,
command and texture backing, both full surfaces, and fresh IRQ
acknowledgement after completion.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lbi1.z64 1510 00000010
python3 -B tools/check_rdp_loadblock_intake.py raw.bin --check
```

#### Mixed Z words within narrow textured spans

`RUN 1510 0000000D` followed by `RAW 1510` selects ZWM1.
The one-END, 32-group list and resident texture come from TNZ1's
32-pixel, 32-row geometry. The opcode 0F draws use interpenetrating
Z mode `00442478`. Before offering the list, the CPU writes and
verifies near or far Z in each of the eight aligned 64-bit words
per span. The accepted words are clustered (`0F`) or alternating
(`55`), numbered from the left, with both inverted masks. This
keeps four accepted qwords per span and 512 accepted pixels in
every visit. All 128 accepted qwords in each surface and their
untouched neighbors are checked after completion.

The color surface stays at `0x580020`. Depth is at `0x590820`
or `0x790820`, two MiB apart. Both placements run with
H_START closed and open at the matched halfline-192 aperture.
The clear and texture primer has the same size in every visit.
The independently sampled endpoints are terminal CURRENT and
raw MI.DP, plus sparse CURRENT at +768 and +3,072 Count. Separate
color-only and Z-only visitors load qwords 1 and 4 of the first
covered row at the same two deadlines, using fixed 64-bit read
instructions and retaining both actual apertures and full qwords.
They also retain the settled first row, full plane hashes, and
the IRQ and ACK witnesses. The qword cuts bound publication at those addresses. The two
addresses have separate sample times.

For each matching polarity, placement and scanout condition, the
guest scores a conservative +7,000 Count minimum on the lower
bound of alternating minus clustered at both timing endpoints.
The raw brackets preserve magnitude and sign for every pair.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 zwm1.z64 1510 0000000D
python3 -B tools/check_rdp_narrow_mixed_z.py report.bin --check
```

[Console qualification](qualification/rdp-raster.md#mixed-z-words-within-narrow-textured-spans)

#### Shaded span edge words at fixed coverage

`RUN 1510 00000005` selects TEW1. It shares TNZ1's fixed 0F
sampler, generated texture, surfaces and opaque Z mode
`00552078`. Each list offers 32 groups followed by FullSync,
with two 16-row bands and 16 visits to each pixel. Moving the
four-pixel span from X 16 to X 17 crosses one qword boundary
in the RGBA16 color and depth planes. The eight-pixel controls
cross two versus three qwords. The list length and the physical
addresses of the color, depth, texture and command buffers
remain fixed.

Two more four-pixel geometries inset only the right edge by a
quarter pixel at each alignment. The guest checks the first
and last covered pixels and both untouched neighbors, the
coverage and exact Z across all 32 rows, and the surface
guards. Far clears allow every draw to pass. Near clears
reject every draw. Reciprocal visits cross these clears with
H_START open and closed at halflines 192 and 8, while SP is
halted and AI, PI and SI are quiet.

The raw packet preserves the actual offer and both early
CURRENT and MI sample apertures, the last nonterminal cursor
and its lower Count bound, terminal CURRENT, raw MI.DP and the
ACK. The guest checks matching apertures and verifies the command
and surface witnesses. The guest grades the terminal and raw DP
contrasts by beam, H_START, depth outcome and endpoint. The signed
bracket must intersect the selected half-step band. The decoder
reports both brackets and the word-footprint contrast
at each matched beam and depth clear.

```sh
python3 tools/scope_mailbox.py select accu64.z64 edge-words.z64 1510 00000005
python3 tools/check_rdp_edge_words.py capture.bin --check
```

#### Shaded edge inset with AA and image reads controlled independently

`RUN 1510 00000006` selects TEW2. The four-pixel TEW1 draw
uses X=16 or X=17 and moves the right edge inward by zero,
one eighth or one quarter pixel. Each alignment and inset
uses the original mode `00552078`, AA_EN clear `00552070`
or IM_RD clear `00552038`. Near and far clears cross each
mode. Reciprocal visits hold the list length, generated
texture and physical buffers fixed. They run with SP parked
and VI H_START closed, at the measured halfline-192 opening.

The packet keeps the +768 and +3072 Count CURRENT and raw MI
cuts, terminal CURRENT, raw MI.DP and the acknowledgement.
The settled export retains both 64-bit color and Z words
over X=16…23 on each of the 32 populated rows. The guest
checks every covered and untouched pixel against the integer
reference at its own alignment and depth clear. It also checks
command and texture hashes, device state and surface guards.
After collection it grades the signed inset-minus-integer
intervals and the eighth-to-quarter comparison. The decoder
retains the actual timing intervals and the change in the
inset cost when either bit clears.

```sh
python3 tools/scope_mailbox.py select accu64.z64 edge-coverage.z64 1510 00000006
python3 tools/check_rdp_edge_coverage.py capture.bin --check --json edge-coverage.json
```

#### Shaded edge raster X and framebuffer lanes

`RUN 1510 00000007` selects TEW3. Each timed list repeats a
shaded and textured 0F draw on scanline 1 with the original
texture, opaque Z pipeline, and a decreasing Z sequence.
Both the four- and eight-pixel spans use the same starting lane
and the same last lane modulo four. Integer and quarter-inset
right edges cross the original and IM_RD-clear modes, with both
depth clears. An AA-off repeat uses the shifted four-pixel span.

The color and depth bases remain `580020` and `590820`. The
untimed SetColorImage sets the stride to `256 + lane - (X - 16)`
pixels. At either raster X, lane zero starts at `580240/590A40`
and lane one starts at `580242/590A42` in color/Z order. The
RDP shares the image stride with Z. The two raster X positions
therefore use exactly the same physical color and depth footprint
at each fixed lane. At fixed X the paired draw lists are identical.
[Set image command reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/gdp/gDPSetImage.html)

The sampler uses the existing halfline-192 H_START-closed
aperture and +768/+3072 Count cuts. A single original TEW2
translated, quarter-inset reject arm runs before the reciprocal
matrix. The guest verifies the written values, both adjacent
guards and full surface guards. It requires intersecting launch
windows and grades the resolved late cursor and raw MI.DP lane
penalty on the eight-pixel inset reject arm with each image-read
setting. The remaining signed intervals are exported for comparison.
[Cold console qualification](qualification/rdp-raster.md#shaded-edge-raster-x-and-framebuffer-lanes)

```sh
python3 tools/scope_mailbox.py select accu64.z64 edge-alignment.z64 1510 00000007
python3 tools/check_rdp_edge_alignment.py capture.bin --check --json edge-alignment.json
```

#### Reciprocal scanout origin at matched CURRENT

Use ID 1476 for the VI_ORIGIN contrast.
It repeats the full publication matrix with identical scanout pixels at
physical `46D800` and `66D800`. The command buffers at `448000` and
`449000` retain their original offsets within the RDRAM device. The four original color/depth
placements, Z-write-off arms, fixed END, and Count schedule
carry over. One fixed observation buffer serves all timed
runs. The original command lists, render hashes and guards
still verify.

Each visit writes the selected origin and H_START at halfline
522, lets a field settle and uses the same 190→192 launch
anchor. VI_ORIGIN is read back before the trial and after
completion. A preliminary live-wrap run warms the observer
before the first scored release schedule. The second visit
reverses the matrix. Both blank-H_START origins are controls.

The v4 packet retains the +560 and +800 exact CURRENT
samples and depth words. The decoder reports the absolute
Count windows, visible minus blank at each origin, high
minus low at matched visibility, and the difference between
the two visible penalties. Each contrast requires all of
its contributing cuts to have exact CURRENT and raw MI.DP
clear. The same signed comparisons are available for the
interval between the two cuts.

```sh
# USB commands on accu64.z64: RUN 1476, then RAW 1476
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#reciprocal-scanout-origin-at-matched-current)

#### Textured draw placement at matched CURRENT

ID 1477 companion repeats the
reciprocal-origin matrix with the same 208×52 old-lobe
footprint using shade/texture/Z opcode 0F. Both opcode
streams have the same group size, command addresses and
END offsets. The 0F coefficients replace padding and the Z
values remain descending. A fixed eight-texel RGBA16 tile
at physical `57F000` is loaded before the priming FullSync.
The 0F draw samples the first texel. Texture contents, list
hashes, final color and depth, guards and interrupt ACKs
are checked. The Z-write-off arm keeps Z compare enabled.

The 0D cuts remain START+560 and +800. For 0F the first
exact cut is START+640, confirmed by the cold scout. Its
second cut remains START+800. Each eligible aperture has
the same CURRENT on both sides and raw MI.DP clear. The
producer deadlines, active observation address, commanded
surface placements and both scanout origins carry over.

The decoder groups each opcode separately. Shared-minus-split
holds the color address fixed and moves depth to the other
2 MiB region. It reports both blank and visible intervals
alongside the visible-minus-blank and reciprocal-origin
contrasts. The actual Count brackets remain available for
each exact cut and the interval between cuts.

```sh
# USB commands on accu64.z64: RUN 1477, then RAW 1477
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

[Console qualification](qualification/graphics-scheduling.md#textured-draw-placement-at-matched-current)

#### Textured draw Z-mode comparison

`RUN 1477 z-mode` repeats the Z-write-enabled 0F matrix
with three low Other Modes words and the same high word,
`EF882C3F`. The reciprocal visits hold the display lists,
texture, Z inputs, END deadlines and surface addresses fixed
for each layout. The register words are `00552078` (opaque),
`00552478` (only Z mode changes to interpenetrating) and
`00442478` (complete comparison mode). Z compare and update
are enabled in all three. Each mode covers both scanout origins,
visible and closed H_START, and all four color/depth placements.

At START+640 the CPU samples uncached color alongside depth
at rows 10, 22 and 59 of the first lobe and checks the neighboring
guard. The same aperture brackets CURRENT and raw MI.DP on both
sides of the reads. START+800 retains the depth-only sample.
These reads show data visible to the CPU at the sampled cut.
RSP offers, accepted END, successor promotion, terminal CURRENT,
raw DP and ACK retain their own brackets.

```sh
# USB commands on accu64.z64: RUN 1477 z-mode, then RAW 1477
python3 -B tools/check_rdp_second_yield.py report.bin --json decoded.json
```

The v6 decoder reports signed mode, visibility, origin and
shared-minus-split contrasts for eligible apertures, including
the interval between +640 and +800. Passing `--reference` a v6
console packet adds the same-mode signed residuals and transient
surface comparisons. See the [cold console results](qualification/graphics-scheduling.md#textured-draw-z-modes-at-matched-current).



#### Within-draw surface publication

`RUN 1477 00000004` runs the RWP1 publication scope. It reuses
the 208×52 textured 0F geometry, tile, gradient values and mode
`EF882C3F 00442478` from the Z-mode test. The CPU offers the first
eight draw groups at the original upper-list address with SP halted.
A FullSync occupies the last padded qword. Two isolated controls keep
only the second or third draw group, replacing the other groups
with equal-size NOPs. This preserves the draw's command address and
the final END while making its initial clear and rendered values distinct.

At rows 10, 22 and 59, column 40, uncached halfword reads retain
separate depth and color bounds. Each sweep has forward, reverse and
no-surface-read visits, run in reciprocal order with visible and closed
H_START. Each sample retains CURRENT, PIPE_BUSY and raw MI on both
sides of the reads. At exact START+640 and START+800, with PIPE_BUSY
set and MI.DP clear, the early row can show the next depth while both
later rows still show older data. The isolated draws also distinguish
written and untouched color at their respective cuts. The decoder
reports command-fetch and surface-write brackets separately, along
with terminal CURRENT, raw DP, ACK and observer timing contrasts.

```sh
# USB commands on accu64.z64: RUN 1477 00000004, then RAW 1477
python3 -B tools/check_rdp_row_publication.py report.bin --check --json decoded.json
python3 -B tools/scope_mailbox.py select accu64.z64 publication.z64 1477 00000004
```

The same decoder accepts a cold scope mailbox's extracted raw
packet. See the [cold console results](qualification/graphics-scheduling.md#within-draw-surface-publication).



#### Uncached halfword and word return during raster work

`RUN 1477 00000008` runs the RWL2 CPU load-width scope. Each visit
executes one aligned uncached `LHU`, a same-address `LW`, or the
matching register-only instruction. The target is a tagged word outside
the triangle on the depth image's row 22. The two halves of the word
differ, and the halfword's high bit is set. The code checks the full
word, the zero-extended halfword and the untouched backing word.

The assembly warms its entire launch path and the sample's cache
lines before acquiring the RI BANK and VI anchors. It sets up the
target row with a witnessed uncached read. The DPC END offer uses a
fixed CPU/RCP phase from the shared DPC-derived Count origin. The
guest records that offer independently of the requested read deadline
and the DPC CURRENT and PIPE_BUSY observations. Idle visits annul START
and END at the same instruction slots as active visits. RI refresh stays
enabled. The sampler constrains END and the read to the interior between
projected BANK opportunities and samples RI again after FullSync. The quiet
scanout control crosses an empty field and keeps both display windows
closed while the beam runs. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The three aligned 32-byte bodies use identical offsets for the opening
Count, load or sham, dependent XORI and closing Count. Opening and
closing triplets recover both halves of Count and verify the interval
in CPU clocks. The warmed sample and the pause before the selected
load run without a stack access. The two reciprocal passes cover all
six CPU/RCP opening residues across the four requested beam deadlines.

The 96 reciprocal visits cross four measured launch ages on halfline
192, visible or stopped scanout fetch, and an idle DPC or RWP1's isolated
second 0F draw. SP stays halted. The busy rows keep the original parked
list, texture, mode and FullSync. Count, CURRENT, STATUS and raw MI are
recorded on both sides of the single access, with separate final render,
guard, IRQ and ACK witnesses. The guest grades absolute access times
and the matched draw-minus-idle difference after subtracting each
visit's register control. Matches require the same read phase, an
intersecting beam-age bracket and END-relative read ages within four
Count. Both width comparisons keep the closed and visible regimes
separate. The decoder also accepts historical RWL1 packets and can
compare repeated packets of the same layout.

```sh
# USB commands on accu64.z64: RUN 1477 00000008, then RAW 1477
python3 -B tools/scope_mailbox.py select accu64.z64 read-width.z64 1477 00000008
python3 -B tools/check_rdp_read_width.py report.bin --check --json decoded.json
python3 -B tools/check_rdp_read_width.py native.bin --reference cold-a.bin --reference cold-b.bin --json compare.json
```

[Original-console and native qualification](qualification/graphics-scheduling.md#phase-conditioned-rwl2-scoring)

### Incremental RSP END offers under scanout

ID 1433 runs a synthetic RSP producer
at NTSC halflines 114 and 242 with visible RGBA16 AA0 and H_START zero.
It writes two successive ENDs in the upper range, then two more ENDs
after a lower START or at the next linear address. The authored
draw list uses shaded Z-writing triangles, disjoint marker footprints,
and one final FullSync. A same-size NOP stream has the same producer
program and FullSync. The CPU primes and acknowledges a separate
clear list before releasing the RSP.

The RSP runs 1,024 scalar loop iterations after every END, including
the final one before BREAK. It exports the offered address values,
the scalar checksum, and a finish tag through DMEM. The CPU reads
this ledger after BREAK. Independently, CPU samples bracket each
observed END milestone, lower admission, BREAK, terminal CURRENT,
and raw MI.DP. An unsampled END stays missing in the timing report
even when it is present in the producer ledger.

The CPU also records DPC and raw MI at phase-relative targets
+16,384, +49,152, +98,304 and +750,000 Count with actual sampling
bounds. The decoder calculates unread bytes across both lobes
when the new END is accepted and the old range still owns CURRENT.
Final END to DP, BREAK to DP, terminal CURRENT to DP, and
visible-minus-blank deltas retain signed intervals. Reference scoring
separates producer timing, backlog and ownership, absolute consumption
intervals, and scanout contrasts. Both images, guard lines and
independent SP/DP acknowledgments are checked.

```sh
# USB commands on accu64.z64: RUN 1433, then RAW 1433
python3 -B tools/check_rdp_rsp_offers.py report.bin \
  --reference cold-a/report.bin cold-b/report.bin
```

Use captures of the exact same ROM. Add `--report-only` to collect
per-visit timing from an engine that misses the physical bands.
The ROM checks every reciprocal Count bracket
and checks ownership, backlog and data on every trial.
[Console qualification](qualification/graphics-scheduling.md#incremental-rsp-end-offers-under-scanout)

#### Shaded 0D image-read and Z service

Use `RUN 1433 00000002` for the wide lobes, `RUN 1433 00000003`
for the narrow lobes, or `RUN 1433 00000004` for the longer upper
span. Capture each with `RAW 1433` before the next run. All three
profiles use blank scanout and the original four END offers. Every
arm draws both lobes and crosses the image-read and Z-compare/update
bits with linear and wrapped submission. The narrow and longer-span
profiles touch equal numbers of pixels and 8-byte words and distribute
them across different numbers of scanlines.

The ROM checks the command and surface hashes, guard words, offers
and interrupt acknowledgments on every trial. It scores all
producer and consumer brackets plus the paired image-read, Z, and
interaction effects. Terminal CURRENT, raw MI.DP, and the interval
between them have separate bands. `tools/check_rdp_rsp_offers.py`
exports the measured intervals and paired effects.

#### Shaded 0D image-read and Z under AA0 scanout

`RUN 1433 0000000c` takes the original narrow-long far-clear
profile and uses linear offers in both video windows. It crosses
image read and Z compare/update with visible AA0 and H_START
zero at halflines 114 and 242. Both windows cross an empty
vertical field before opening the measured aperture. The RSP
producer, command lists, surface addresses and output guards
come from the original shaded profile. The wrapped, depth-clear
and placement profiles keep their own selectors.

The CPU records the four observed ENDs, BREAK, timed CURRENT
cuts, terminal CURRENT, raw MI.DP, and both interrupt ACKs.
The guest compares terminal CURRENT and raw DP in pairs with
intersecting release and final-END brackets. It requires a
positive visible-minus-closed change on every visit
in each mode and at each halfline. The decoder retains the
absolute brackets, matched signed contrasts, and how the image
and Z effects change with scanout.

```sh
# USB commands: RUN 1433 0000000c, then RAW 1433
python3 -B tools/scope_mailbox.py select accu64.z64 shaded-aa0.z64 1433 0000000c
python3 -B tools/check_rdp_rsp_offers.py capture.bin
```

[Console qualification](qualification/graphics-scheduling.md#shaded-0d-image-read-and-z-under-aa0-scanout)

#### Shaded 0D depth-rejection and placement controls

The narrow-long list crosses four surface placements with two depth
clears. Select a profile with `RUN 1433` followed by its argument and export
it with `RAW 1433`. The far clear allows all draws to pass. The near clear
rejects all Z-tested draws.

| Far argument | Near argument | Color surface | Depth surface |
| --- | --- | --- | --- |
| `00000004` | `00000005` | Original | Original |
| `00000006` | `00000007` | Original | Original + 4 MiB |
| `00000008` | `00000009` | Original + 4 MiB | Original |
| `0000000a` | `0000000b` | Original + 4 MiB | Original + 4 MiB |

The timed commands, RSP instructions, command arena, VI address and blank
video window stay fixed. Each relocated surface preserves its low 22
address bits and requires an Expansion Pak. The placement changes the
priming image commands. Within each placement, the depth clear changes
only the priming FillRect's fill color. With Z
disabled, both clears render the same color image and leave the primed
depth intact. With Z enabled, both marker footprints and the full color
and depth buffers verify the pass or reject outcome. The guard bands
and independent SP/DP acknowledgments apply to every arm.

`--matched-profile` reports signed test-minus-baseline intervals per
visit and the corresponding changes in the read and Z effects. It
checks the exact surface shifts, unchanged list hashes and paired
render witnesses. It records intersection at the measured release age
and final END separately. Use packets from the same ROM and boot
configuration. A pair may vary depth clear or placement. Terminal
CURRENT and raw MI.DP remain separate outcomes.

```sh
python3 -B tools/check_rdp_rsp_offers.py near.bin --matched-profile far.bin
```

### Matched post-yield DPC wrap checkpoint

ID 1431 uses a fixed Count schedule to replay the
graphics offers on the CPU. A separate RSP body raises yielded
and final SP completions without writing DPC. The first END
offers 13,728 bytes of original shaded-Z commands and padding.
After the second SP completion, a lower START and END offer
the same 5,728-byte successor used by the contiguous END-only
control. A measured sample before the release target records
START, END, CURRENT, STATUS, raw MI, SP_STATUS and VI_CURRENT.
SP is parked during the measured tail. VI crosses an empty
field before being stopped. The CPU keeps the snapshots before
the old END, successor END and release in registers until after
each scheduled write so recording those snapshots cannot delay
the offers.

Before those VI fields, setup polls the existing idle-device
conditions for up to 5 ms. Each poll snapshots SP, DPC, MI, AI,
PI and SI. The test keeps the last entry snapshot and reports
setup failure if it cannot establish the idle state.

The timed observer runs from a fixed instruction-cache view. Its
trial, snapshots, and saved registers use fixed, disjoint data-cache
indices. Every poll reads CURRENT, STATUS, START, END, raw MI,
SP_STATUS, and VI_CURRENT in that order and copies the snapshot
with explicit word operations. The early observer walks the poll
phase with seven 193-Count steps and one 185-Count step, averaging
192 Count. The fixed early control (`RUN 1431 00000034`) and the
late observer use 192-Count slots. The first snapshot and any
transition record reserve a further 768 Count before polling resumes.
The ROM checks the first actual
poll and greatest lateness against the programmed Count schedule.
Each phase appears once in forward order and once in reverse order.
The test copies each completed trial into the USB packet.

ID 1511 repeats the command schedule with a late observer. It starts
polling at 1,179,648 Count after the trial epoch, while the RDP still
has old commands to serve in the four slow-render modes. The empty-old
control polls at 32,768 Count to catch its earlier completion. Both
observers use the same pair of phase offsets and retain independent
timing references.

The unheld wrap and linear cases use the same absolute program
schedule and command bytes. The held cases assert FREEZE before
the old offer and clear it at the release target. The empty-old
control offers the same successor with the first range empty.
Both layouts verify distinct old and new RGBA16 footprints,
the untouched background, buffer guards, and each SP and DP
acknowledgement. The packet also records color and depth hashes.
The trailing pad precedes the last draw so terminal CURRENT and
raw DP can be observed separately.

```sh
# Early observer: RUN 1431, then RAW 1431
# Late observer: RUN 1511, then RAW 1511
python3 tools/check_rdp_pending_wrap.py report.bin --summary
```

Version 3 appends the existing unscored empty-old wrap warmup
to the numbered trials in both profiles. Sequence zero retains the
yielded and resumed SP snapshots, the DPC tuples and raw MI at
CUT and SETTLED, and the raw DP event when observed. On a poll
timeout, SETTLED records the final poll even when completion and
raw DP are still absent. Setup 3 keeps the warmup with zero
numbered trials. Setup 1 or 2 reports the entry state and a null
warmup. Version 7 keeps the version 3 packet layout and identifies
the phase-walking early observer. The decoder still reads historical
version 1 and 2 packets.

Use a fresh boot and the B shortcut before `RUN 1431` or
`RUN 1511` for isolated timing. The full default batch is a
separate reproducibility path. In the reference-engine
comparison, an earlier RGBA4 LoadTile could leave the renderer
crash latch set when the primer begins. The
[#1410 TMEM transfer](#tagged-tmem-readback-after-4-bit-loadtile)
and [#1414 successor control](#4-bit-loadtile-around-a-draw-burst)
cover that dependency. The
[entry comparison and timing](qualification/rdp-commands.md#full-batch-primer-and-isolated-timing)
record primer progress independently of the numbered trials.

#### Frozen command words in the pending wrap

Send `RUN 1431 00000030` followed by `RAW 1431`. The
version 6 scope uses the same early completion observer and
SP, START, END, and thaw schedule. It adds two small shaded
color and depth markers in the primary list's NOP padding.
An independent no-write visit verifies that both markers are
still clear while CURRENT holds at primary START+0xF0.

Separate edits target scissor operands at START+0x8C and
START+0x18C. Each edit has a same-address, same-value sham
at the same Count deadline, between successor END and thaw.
The fixed KSEG1 writer retains Count before SW, after SW, and
after SYNC. The held CURRENT and status are sampled on both
sides of the write using the original observer sequence.

Wrapped and linear successors run in reciprocal order. The
guest verifies the backing words and full primary and successor
hashes, the color and depth effects of each operand, output
guards, independent SP ACKs, terminal CURRENT and raw DP.
The decoder reports the ordered write aperture and signed
edit-minus-sham completion brackets.

```sh
python3 tools/check_rdp_pending_wrap_word.py --check --json report.bin
```

For the on-demand cache control, boot directly with the same controller
configuration and enter `RUN 1431 conflict` or `RUN 1431 disjoint`, then
`RAW 1431`. Start with opposite profiles on independent cold boots and
reverse their order after the first capture. Both profiles use the fixed
observer, command list, and render checks. The on-demand pair uses
256-Count poll slots with the same first sample and release targets. This
gives the cache-conflicting observer enough time to finish a sample before
the next slot.
Each pending poll reads a tag at `0x802690D0` and copies tagged raw MI to
either `0x802670D0` or the next 16-byte cache line at `0x802670E0`. This
recreates the archived shared D-cache index `0x10D0` at two fixed scratch
addresses. The assembly records the real stack pointer without moving it
or accessing the C stack. Each trial resets the two synthetic cache lines
before the draw, including the later visits.

Version 4 adds both cache addresses, the real stack pointer for every
trial, initial AI control, RI refresh at setup and cleanup, and the tag
and backing guard results. The
guest checks those guards, the ordinary functional conditions, the
observer schedule and the live-linear event brackets. The historical
stack timing is an external comparison. The decoder pairs visits by
their measured offer apertures, DPC state, commands and surface hashes.
It reports signed conflict-minus-disjoint intervals for successor entry,
terminal CURRENT and raw MI.DP, including the terminal-to-interrupt tail.

```sh
python3 tools/check_rdp_pending_wrap.py conflict.bin --cache-control disjoint.bin --summary
```

#### Alternating snapshot targets at the same cadence

These #1431 scopes use one fixed observer at the same address.
The two fixed controls execute the same XOR instruction with a
zero immediate. The alternating scopes use one immediate that
switches between `802670D0` and `802670E0` after each snapshot
store. The source stays at `802690D0`, with the 256-Count slot
and existing event-recording pauses in every schedule.

| USB command | Snapshot schedule |
| --- | --- |
| `RUN 1431 00000020` | Fixed conflict |
| `RUN 1431 00000024` | Fixed disjoint |
| `RUN 1431 00000028` | Alternating, conflict first |
| `RUN 1431 0000002C` | Alternating, disjoint first |

Send `RAW 1431` after each run. The version 5 packet retains the
release, successor, terminal CURRENT and raw MI.DP brackets.
It also keeps the two last MI tags and backing words, the store
count and the next target. The decoder derives the store count
per target from the schedule and checks it against the recorded
poll count and final target. Compare independent cold boots in
reciprocal order.

```sh
python3 tools/check_rdp_pending_wrap.py conflict-first.bin --summary \
  --cadence-control fixed-disjoint.bin --cadence-control fixed-conflict.bin
```

[Cold console and passive refill measurements](qualification/rdp-commands.md#alternating-snapshot-targets)

The ROM checks the command addresses and hashes, offered register
values and Count apertures, and the matching pre-release state.
Both GCLK readbacks are eligible at the cut. The ROM checks each
visit independently against the timing reference for its observer
and mode. The release-to-edge brackets for latch clearing,
successor CURRENT, terminal CURRENT, and raw MI.DP are independent.
The result row carries the verdict and the packet preserves the
raw states and brackets for diagnosis.
An event already true at the cut retains its raw positive
observation with no fabricated lower bound. The signed
successor-to-terminal and terminal-to-DP intervals are separate.

The [long post-SP tail](#long-mapped-rdp-tail-after-final-sp)
and the [pre-yield producer](#mapped-rdp-backlog-before-the-first-graphics-yield)
exercise larger lists with actual RSP END production and visible
scanout. The new checkpoint lets the offer schedule remain fixed
while measuring mapped RDP service. The [paced LoadBlock
control](#transfer-size-before-the-second-end) keeps texture
service independently observable.
[Console qualification](qualification/rdp-commands.md#fixed-early-and-late-polling)

### RSP range handoff after upper fetch with paint outstanding

The fixture uses a leading PipeSync, one large opaque
opcode 0F primitive and eight trailing NOP qwords in an upper list.
The CPU first observes CURRENT at the upper END. It then starts
a short RSP program that offers a disjoint lower START and END with
FREEZE clear. The lower list draws a blue marker and issues FullSync.
The old draw paints red. Uncached samples at its first and last
rows distinguish early paint from last-row publication.

The drained control appends an old FullSync and ACKs it before the
lower offer. The END-only control uses identical successor commands
laid out contiguously and replaces the RSP's START write with a NOP.
Each boot runs four reciprocal visits across the three arms.

The RSP reads START, END, CURRENT and STATUS just before START, after
START and after END. Separate SP signals bracket the offer in CPU
Count. CPU samples include the first joint pending-bit observation,
the first observed successor cursor with both pending bits clear,
the last-row and successor pixel publications, and raw MI.DP. The
first successor cursor can be tentative. Terminal CURRENT, the two
color marks and the raw interrupt independently verify that the
new range actually ran. The report preserves the CPU sampling
apertures and checks final pixels, guards and ACKs.

```sh
# USB commands on accu64.z64: RUN 1432, then RAW 1432
python3 tools/check_rdp_paint_tail.py report.bin --check-handoff --summary
```

Capture USB through the shared console queue. Omit `--summary` for
all RSP and CPU samples, including timeout snapshots and signed
event intervals. The hardware-qualified ordering requires an old
cursor at END before the offer and successor admission while the
old last-row pixel is still clear. START_VALID is visible following
the wrapped START write. The post-END RSP sample shows both
valid bits clear. `--check` verifies completion and surfaces
independently of this ordering. [Console qualification](qualification/rdp-commands.md#rdp-range-handoff-after-upper-fetch)

## Fixed-request graphics preemption

ID 382 launches at VI halfline 192 with the same graphics and audio
programs and AI FIFO as ID 381. Both arms start with one requested
graphics yield, launch the first audio task at +8,500 Count, and
resume graphics at +12,500. The resumed graphics loop uses 1,024
iterations per segment in the short arm and 6,144 in the long arm.

The CPU stops polling for early graphics completion 512 Count before the
request target to give the last MMIO reads time to finish. At +20,000 Count,
the CPU checks whether graphics already completed.
It writes SET_SIG0 only while graphics is running and brackets that
write independently of the audio release. Both arms dispatch the
same second audio program at +36,000 Count. The long arm expects a
second yielded SP before dispatch and resumes graphics after audio
completes, at +40,500 Count. The short arm expects final graphics SP
before the request and still dispatches the second audio task.

For each audio release, the CPU sets SP_PC while the processor is
halted. The deadline loop, SP_STATUS write, and closing CP0 Count
sample fit in one instruction-cache line. The release bracket begins
at the Count sample that reaches the deadline and ends after the
ordered SP_STATUS write.

The result scores both audio releases within 256 Count of their
scheduled times, the graphics halt or yield state at the request,
and the signed interval from raw final graphics SP to second audio
release. Its bracket must fit +16,500 to +18,000 Count in the short
arm or −11,500 to −9,900 Count in the long arm. The request check
must start within 256 Count of its target and finish within 512.
A halted, recognized graphics PC allows the audio dispatch to proceed
even if the status flags fail their separate check.
Both arms verify ACK, final graphics work, the accepted END and
terminal CURRENT, and the framebuffer witnesses after FullSync.
The request snapshot retains raw DPC START, END, CURRENT and STATUS,
including both range-valid bits. The private list uses a single
nonwrapping RDRAM range.

[Raw report format](results.md#text)

## Graphics RSP producer clock and output wait

ID 383 is the timing control for the yield and audio cases. It marks
the private RSP program as a graphics task and runs either 2,048 or
8,192 iterations of the same three-instruction scalar loop. AI is
disabled, the program issues no SP DMA, and each run starts at VI
halfline 192 with horizontal scanout blanked. The RSP then submits
the same private RDRAM list and sets SIG1. The CPU brackets the
first visible SIG1 independently of the subsequent SP interrupt.

Each length has a bypass arm that breaks immediately after SIG1 and
an output-wait arm that polls DPC CURRENT and STATUS until the list
is consumed and the command and range busy bits clear. The program
and input are identical through SIG1. Both arms check the terminal
DPC cursors, FullSync interrupt, ACKs and framebuffer corners.
The release-to-SIG1 bracket must fit 3 × iterations − 256 through
3 × iterations + 768 Count in both arms. The bypass arm requires SP
before DP and at most 1,024 Count after SIG1. The wait arm requires
260,000–275,000 Count from SIG1 to SP and a raw SP/DP separation
within ±1,024 Count.
The trace retains release and SIG1, accepted END, terminal CURRENT,
raw MI.SP and MI.DP and their CPU acknowledgements. Signed differences
can be computed from the corresponding bracket endpoints.

[Raw report format](results.md#text)

## CPU SP register sampling during graphics work

ID 384 starts a private graphics RSP program at VI halfline 192 with
blank horizontal scanout and idle AI. The RSP offers the first part of
the list, runs 30,000 scalar loop iterations, offers the remaining
commands, and runs another 30,000 iterations before BREAK. The list
ends with FullSync. One arm breaks immediately and a second waits
for terminal CURRENT and clear DPC busy flags before breaking. The
same CPU schedule also runs with SP halted and DPC at an empty range.

Each arm polls MI on the same 576 Count targets, with deterministic
240–303 Count spacings. The three extra instruction slots use
register copies in the MI-only arm, cache-resident loads in the CPU
load control, MI mask reads in the RCP MMIO control, or
SP_PC/SP_STATUS/SP_PC reads in the sampled arm. Slot lateness and
sample cost are recorded so the timing comparison has a CPU pacing
control. The SP sampler counts running samples, PC changes within
a bracket, and SP DMA status. The graphics program issues no SP DMA.

The guest observes raw SP and DP separately and records ACKs.
An assertion seen during the fixed sampling window remains pending
until that window ends. The final cursors and framebuffer corners
verify the completed list. The maximum permitted slot start lateness
is 64 Count. Signed differences use the release bracket and each
event's own bracket. In the immediate-BREAK context, SP-register
sampling versus MI-mask sampling must stay within ±256 Count at
SP and add +128–1,024 Count at DP in all three repeats.
The report flags and retains every individual out-of-band pair.

[Raw report format](results.md#text)

## Active IMEM overlay before DPC admission

ID 385 primes a completed private FullSync range, then starts the RSP
in untouched IMEM. The resident arm jumps to a preinstalled gate.
The other two arms launch the same 2 KiB incoming IMEM DMA. The
replacement gate is the last eight-byte parcel. One arm polls DMA
BUSY before jumping to it. The other jumps immediately. The old and
new gate instructions take different paths and write distinct DMEM
tags. The resident and DMA-drain arms must execute the new gate.
The immediate-fetch arm must execute the old gate. The guest records
raw BUSY and cursor samples when available and verifies the copied
words, both guards, final DMA cursors and terminal HALT/BROKE.

The old gate breaks without making a DPC request. The new gate
writes DPC START and sets SIG1. The CPU samples START, END,
CURRENT and STATUS while the RSP is held at the signal handshake.
The first END exposes only an eight-byte NOP. The CPU observes
terminal CURRENT for that prefix with the range-valid bits clear
and MI.DP clear. A second handshake lets the RSP expose the final
FullSync. Raw MI.SP and raw MI.DP are bracketed independently.
The guest verifies the terminal DPC tuple and clears both interrupts.

[Raw report format](results.md#text)

## Sequential wrapping DMEM and IMEM reads before DPC admission

ID 390 starts two RSP read descriptors with 256 rows of 4 KiB
and 4,088 bytes of source skip. The first targets DMEM, and the
second targets IMEM at `0x13f0` with a source view eight bytes
later in the same private row bank. The first descriptor leaves
two copied words in a DMEM witness before the RSP signals drain.
The CPU records its terminal cursors and releases the second stage.

Two arms run the same immediate gate fetch with zero and 2,048
RSP loop iterations after that release. A third arm uses the
long spacing and waits for the second DMA to drain before fetching
the same gate. The gate's delay-slot operand selects an offset in a
private RDP command bank. The RSP saves the operand before writing
DPC START. Both offsets lead to a bounded NOP and FullSync range.

The CPU records pending START against a completed prior range,
releases the RSP to offer the NOP prefix, and waits for CURRENT to
reach it before allowing the FullSync END. It brackets raw MI.SP
and MI.DP independently. The final checks compare both banks to
their source views, with separate checks for the DMEM witness
words and the copied IMEM gate. The raw timing includes the CPU
handshakes and the guest's own polling. The larger source bank
requires an Expansion Pak.
[ID 391](rsp.md#serial-dma-before-a-wrapping-dmem-read) measures the
first descriptor with and without a serial DMA prelude.

For first-NOP acceptance the CPU samples raw MI and DPC CURRENT
every 128 Count from the second SIG0 release stamp. It checks DPC
STATUS when CURRENT reaches the NOP endpoint. Between cuts the
sampler uses CP0 Count and registers, keeping stack and data reads
outside the loop. SP_STATUS remains part of the separate DMA and
START observations.

ID 395 publishes the immediate, zero-spacing START-to-first-NOP
interval from ID 390 as a signed timing result in CP0 Count. Each
trial subtracts the observed START bracket from the first accepted
one-NOP prefix bracket. The lower endpoint is NOP lower minus
START upper. The upper endpoint is NOP upper minus START lower.
All three signed bracket midpoints must pass independently.
The window is 120,000–132,000 Count.

In a batch, ID 395 uses the existing ID 390 trials. Running ID 395
directly measures a fresh cohort. The spaced and drained arms,
the first DMEM drain from RSP launch and the raw brackets remain
in the ID 390 detail. The first-DMEM interval has its own launch
reference.

### Autonomous second READ timing

ID 1050 is an on-demand companion to #390. Both arms reuse the
two 256×4 KiB descriptors, source views eight bytes apart, and
the first DMEM payload witnesses. The control waits for the
same CPU SIG0 handoff as #390. The autonomous arm replaces the
park-loop branch with NOP, so the RSP writes the second RD_LEN
as soon as its own first-drain path finishes. Both wait for the
IMEM transfer to drain and then execute a common BREAK. The
copied gate targets BREAK directly. The existing #390 DPC and
#395 START-to-NOP controls remain separate.

The CPU brackets the first-drained SIG1, the second read's first
BUSY observation and its last BUSY to first clear transition.
The RSP sets SIG2 immediately after the second RD_LEN, which
gives a separate post-write witness. The accompanying cursor
sample confirms the IMEM bank and retains both LEN aliases.
The CPU also takes a Count-bracketed snapshot at its first
sampling opportunity at or after +250,000, relative to launch.
The raw IRQ-on-BREAK, ACK, terminal cursors, and both final
payloads have independent checks. Scanout is stopped after an
empty vertical window, with DP and AI idle.

Run `RUN 1050` on an Expansion Pak console. The signed
service interval subtracts the admission bracket from the drain
bracket, retaining their widths. For the CPU arm the decoder
also applies the observed pre-SIG0 Count as an admission lower
bound. The raw brackets remain unchanged. The decoder reports
autonomous-minus-CPU contrasts and the sampled payload at the
fixed Count cut. The cut matches the research question. Its
measured payload and timing use the synthetic fixture's own
schedule.

```sh
python3 -B tools/check_dma_pair_admission.py console.txt --generation 2
python3 -B tools/check_dma_pair_admission.py console.txt --generation 2 \
    --reference cold-a/console.txt --reference cold-b/console.txt --check-timing
```

[Raw report format](results.md#text) ·
[Console qualification](qualification/rdp-commands.md#autonomous-second-read-in-the-wrapping-dma-pair)

#### Short prelude and wrapping read with prior bulk draw

#4013 runs the same RSP program with an unread #1135 bulk draw and after
that exact list has drained and its DP interrupt has been acknowledged.
The RSP first copies 1,280 bytes from RDRAM `3fe000` to DMEM `f00` and
keeps a word from that transfer in a register. It then offers `ffffffff`
from `400000` to DMEM `0000`. The long read has 256 rows of 4 KiB and
effective source skip `ff8`. The final row, short prelude witness, SP
cursor and LEN, two rendered surface hashes and the surface guards
all have independent checks.

A cached fixed-address caller warms its instruction image before
observing the transition from VI halfline 190 to 192. It offers the
live list at about +96 Count and releases the RSP at about +240 Count
from the upper beam-edge stamp. Both arms verify the realized beam.
H_START stays zero and AI is disabled. The edge visitor brackets
the RSP's short issue, short return, and the two signals around
the long `RD_LEN` write. Coherent long BUSY and subsequent idle
publication retain their own raw samples. Terminal DPC CURRENT,
raw MI.DP and acknowledgement use separate brackets.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

The quiet visitor takes independent full snapshots at programmed ages
+192, +4,096 and +12,288 Count after release. It uses a register-only
wait between cuts. Both DRAM reads, the local address and both STATUS
reads must describe the same active DMA before either cursor is used.
The host retains transitions and missing live BUSY alongside the raw
cuts. It computes signed live-minus-drained Count, payload and rate
intervals by visit. The rate check applies the same physical band to
both conditions and permits either sign of the paired contrast.

Use selector `1` for forward then reverse order or `2` for the opposite
order. The Default case uses one four-arm pass when an Expansion Pak
and NTSC timing are available.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swd2.z64 4013 1
python3 -B tools/check_rdp_short_wrap.py mailbox.bin --check
```

#### RDP completion with the wrapping read overlapped or deferred

#4014 SWR1 uses the #4013 draw list, guarded surfaces, short RSP
prelude and wrapping DMA descriptor. Both arms submit the same
#1135 bulk list at the matched VI halfline-192 edge. The RSP holds
the short result in a register and waits for SIG4 before offering
the long read. The overlap release sets SIG4. In the deferred arm
SIG4 stays clear until the observer has sampled raw MI.DP. Both
arms receive the same post-MI.DP SIG4 store and both devices finish
before acknowledgement.

The fixed cached observer warms its full instruction span and
trace ledger before waiting for the beam. H_START is zero and AI
is disabled. END and RSP release are enclosed by individual Count
brackets. Subsequent cuts are paced from release in 512-Count
steps. They preserve short and long RSP markers, the coherent
BUSY cuts and both DRAM cursor reads, and separate terminal CURRENT,
raw MI.DP and SIG4-store brackets. The overlap BUSY cut must have
unread DPC bytes and clear MI.DP. The deferred raw-MI.DP cut must
still show all three long-gate signals clear.

The guest checks the surfaces, guards, short result and final DMA
witnesses in both arms. It scores both endpoints of the signed
overlap-minus-deferred END-to-CURRENT and END-to-MI.DP intervals
against 121,000–126,500 Count. The signed CURRENT-to-MI.DP difference
is retained as an observation at its actual uncertainty. Selectors
`1` and `2` run both pair orders, starting with opposite arms.
Default runs one pair.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swr1.z64 4014 1
python3 -B tools/check_rdp_wrap_overlap.py mailbox.bin --check
```

[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console qualification](qualification/rdp-commands.md#rdp-completion-with-the-wrapping-read-overlapped-or-deferred)

#### Wrapping read poll pressure

`RUN 1576 1` and `RUN 1576 2` select WPP1 on NTSC with an Expansion Pak.
They keep the autonomous descriptor pair and use the same SP_STATUS poller
and live sample slot in each visit. A full resident-work visit warms
the release path, wait entry, and edge poller and retains its own
witnesses. Two subsequent groups
visit continuous SP_STATUS, resident work, and paced MI_INTR reads in
reciprocal order. Parameter 2 reverses which order comes first.

The resident and MI arms share a fixed register-only Count loop with one
instruction slot changed from NOP to LW. They resume the usual SP_STATUS
loop about 120,000 Count from launch and, after observing both second
admission and SIG2, about 242,000 Count from launch. Neither wait writes
sample data before it returns. The earlier first-done, admission, and
drain witnesses remain independent. The packet keeps negative and
positive status observations, the raw BREAK interrupt, the ACK, and
both payloads through the existing terminal guards.

VI scanout is stopped. Each launch is gated from a bracketed rising
RI refresh bank edge with refresh enabled. The launch stamp brackets the
original sequenced release helper, including its preceding SP setup.
Use the common RI age and the signed intervals for each reciprocal
group. First admission, launch-to-drain, and admission-to-drain answer
different questions. WPP1 scores the upper endpoint of the paired
launch-to-drain contrast with a +16 Count aperture allowance. First
admission and the second-leg duration stay observational. The #1576 WPP1
profiles keep both reciprocal groups. #1576 parameter zero retains the
legacy admission check and text trace.

`RUN 1576 3` and `RUN 1576 4` select the WPP2 spacing sweep. Each
reciprocal group keeps the three WPP1 controls and crosses four
SP_STATUS loop lengths with three first-access phases. The near-rate
loops add 42, 43 or 44 independent CPU NOPs between iterations. The slow
loop adds 105. MI_INTR and resident controls use the same 43-NOP
back edge at all three phases. The access and dependent operation use
fixed instruction addresses, and each iteration counts one access slot.
The resident control patches the access slot to a NOP. Its actual slot
rate can differ from the read arms.

Before staging the pair, the shared quiet DPC sampler measures a
CPU/RCP Count origin. The gap entry checks three consecutive CPU-cycle
residues from that origin using a Count stamp pair. The first access
follows the opening stamp by six CPU clocks. The DPC origin identifies
CPU/RCP residue at the first access. RI refresh stays enabled and
the WPP1 RI-edge reference bounds DMA release age. Later
iterations include any CPU stalls caused by the reads. Interpret
cadence from the measured slot counts and durations, with Count running
at half the CPU clock. See VR4300 User's Manual
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) and
[§12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305).

Each gap uses a common Count deadline and a resident tail before
resuming the original SP_STATUS event observer. The packet keeps both
gap durations and the original launch, admission and drain brackets
for every visit. The ROM checks the observed phase, the gap and
payload guards, and the established WPP1 drain controls. A candidate
period or phase effect can be compared through the retained intervals.

The full WPP2 scopes warm both observers before the measured groups.
Default #2857 uses the spaced observer for its warm-up, its three WPP1
controls and one representative 43-NOP SP arm. After staging, Default
warms the observer and the selected gap code before sampling RI. Each
arm brackets its SP_STATUS release store on one instruction-cache line
after preparing DMEM and SP_PC. The SP arm uses phase
2 after a phase 0 warm-up. The full reciprocal sweep is available
through #1576.

[Console qualification](qualification/rdp-commands.md#wrapping-sp-dma-poll-spacing)

```sh
python3 -B tools/check_wrapping_poll_pressure.py cold-a/mailbox.bin
```

#### Wrapping SP_STATUS cadence with parked controls

`RUN 1576 5` and `RUN 1576 6` select reciprocal WPC1 profiles. The
DMA arm uses the original WPP2 descriptors, payload guards and terminal
observations. The halted arm sends the same SP launch command with HALT
set. The resident SP arm clears HALT and executes a four-instruction
local program whose DMEM heartbeat advances without issuing DMA or an
interrupt. The ROM checks STATUS and MI bits, the heartbeat and the
unchanged DMA cursors at both gap boundaries in the two parked arms.

The CPU installs the same WPP2 image at the same addresses in all
three states. It crosses 42, 43, 44 and 105 NOPs with phases 0–2 and
includes the 43-NOP MI_INTR and resident CPU controls. A quiet DPC
response supplies the common Count origin. Each gap checks its own
opening stamps. The existing RI bank edge bounds release, and the
parked arms replay the two Count deadlines from that release. Their
second entry is scheduled inside the DMA arm's observed opening region.
Each matched triplet must have a common RI release-age interval.
Refresh stays enabled and RI traffic stays outside the loops.

Each gap contributes its own start and stop stamps and slot count.
The first slot skips the NOP sled. The remainder follows the
calibrated quiet recurrence, with a fixed allowance for entry and
phase settling. The ROM checks the actual duration against that
slot-count-dependent band. The resident CPU control takes exactly
`4 + 25 × (slots − 1)` Count. A DMA SP_STATUS train has a separate
per-slot allowance for the extra observed cost during transfer.
The original drain brackets remain in the packet. See the VR4300
User's Manual [§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
and [§12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305).

Default #2860 uses phase 2 with 43 NOPs across all three SP states.
It also runs the MI_INTR and resident CPU controls with the SP halted.
The compact row uses the same packet, gap observer and duration scorer.

```sh
python3 -B tools/check_wrapping_poll_cadence.py cold-a/mailbox.bin
```

[Console qualification](qualification/rdp-commands.md#wrapping-sp_status-cadence-with-parked-controls)

## RDP rectangle fill completion cost

ID 386 varies the CPU-submitted list length and fill area with SP
halted, AI idle and horizontal VI scanout blanked. It compares two
or eight 320-pixel-wide rectangles at heights 60 and 240. A fifth
arm splits the two full-height passes into eight 60-line strips.
That pair visits every pixel twice in the same order and changes the
number of color, fill and PipeSync packets. Strip boundaries can
also affect the renderer's memory access pattern.

Every arm gets a warmup at the same VI phase. Each timed run starts
from an empty range so CURRENT has a distinct prior value. The CPU
brackets the final END write, the first terminal CURRENT observation
and raw MI.DP separately. Color witnesses verify the corners of the
covered region. Short repeated fills also check the first word
below it. The test checks the completed DPC tuple and clears MI.DP.
The graphics-yield fixture retains its own SP checks and timing.

| Rectangles | END write to raw MI.DP |
| --- | ---: |
| Two 320×60 repeated | 16,000–17,800 Count |
| Eight 320×60 repeated | 65,000–69,000 Count |
| Two 320×240 repeated | 64,500–68,500 Count |
| Eight 320×240 repeated | 263,000–272,000 Count |
| Eight 320×60 strips | 65,000–69,000 Count |

The matched-coverage strips must take 32–512 Count longer than
two full rectangles. Failure bits mark the five arms in order.
[Raw report format](results.md#text)

### Repeated opaque triangles

ID 1131 times a CPU-submitted list containing 64 one-cycle
shaded, textured and Z-buffered triangles. It uses a constant
authored texture, one 256-pixel-wide RGBA16 surface and one
Z surface. The timed list includes identical color and far-Z
fills, one texture upload and one final FullSync. Scanout is
off, the RSP stays halted and AI is idle. The fixture borrows
pages from the RSP DMA source so a batch and a targeted rerun
use the same addresses in the upper half of base RDRAM.

The two disjoint footprints are 16 RDRAM pages apart. The
four-row geometry fits one page per footprint, while the
16-row geometry spans four pages. Each footprint gets the
same 32 descending depths. Grouped and interleaved modes
submit the same triangles in different orders. The matrix
repeats in reverse, including a reversal of each order pair.

The case checks that the list reaches END, raises a fresh raw
MI.DP and can be acknowledged. It verifies full color and
depth hashes, footprint hashes and interior pixel pairs. It
scores absolute Count brackets for CURRENT reaching END and
raw DP at each height. The signed interleaved-minus-grouped
brackets are reported separately.
[Console qualification](qualification/rdp-raster.md#repeated-opaque-triangles)

### Framebuffer reads and Z traffic

ID 1132 uses the grouped #1131 triangles, fixed base-RDRAM
addresses and constant texture. The 64 primitives, command
slots and final FullSync stay fixed. At each height the guest
clears none of the mode bits, image read, Z compare and update,
or both. A second visit reverses the full sequence. The image
read comparison is paired separately with and without Z.

The case retains full color and depth hashes, footprint hashes,
interior pixels and two outside guard pairs for each surface.
With Z disabled, the depth hash must match the entire cleared
surface. The expected color hash distinguishes the read-on
no-Z mode from the other modes.

CURRENT reaching END and raw MI.DP are bracketed separately
from the same END write. Image-read-on minus read-off is scored
for both edges at both heights, with and without Z. The two
Z-enabled minus Z-disabled contrasts also appear as signed
observations.
[Console qualification](qualification/rdp-raster.md#framebuffer-reads-and-z-traffic)

### RDRAM placement isolation

ID 1133 reuses the grouped #1131 workload with four- and
16-row footprints. It moves the list, texture, color and depth
regions individually across base RDRAM and repeats with all four
moved. The lower and upper layouts use the same 2 KiB alignment.

| Region | Lower (#1133) | Lower (#1160) | Upper |
| --- | --- | --- | --- |
| Command list | `0E6800` | `1E6800` | `270000` |
| Texture | `0EA800` | `1EA800` | `274000` |
| Color | `0D6800` | `1D6800` | `260000` |
| Depth | `0F6800` | `1F6800` | `280000` |

#1160 repeats the same trial matrix with the lower layout moved up
by 1 MiB. Its lower depth surface crosses 2 MiB. Each layout has its
own signed command-list and color timing limits.

The RSP stays halted, scanout is off and AI is idle. Before the
#1160 comparison, VI crosses an empty vertical field and stops.
A preloaded observer launches each list 192 Count ticks after a
rising RI BANK edge. It keeps both completion brackets in registers
until polling ends. Each original pair must meet both limits.
Each run verifies the surfaces, footprints, interior pixels and
outside guards. It checks the command cursor, a fresh raw MI.DP and
its acknowledgement. #1160 reports the worst normalized bound
miss and emits the independent raw completion brackets. The lower, color-only and Z-only placements
also run with image reads, Z compare and update, or both
disabled. The full sequence runs forward and in reverse.

Each placement is paired with the all-lower arm at the same
height and mode. The default mode scores signed CURRENT-at-END
and raw DP differences. The signed change in the tail from
CURRENT-at-END to raw DP and the mode-control contrasts are
reported separately.
[Console qualification](qualification/rdp-raster.md#rdram-placement-isolation)

### RDRAM device placement holdouts

ID 1134 uses the same grouped opaque triangles and 4- and
16-row footprints. Its lower layout begins at `1B6800`, entirely
within the first 2 MiB device. The upper layout begins at
`260000`. Two additional layouts isolate the device placement.

- Move color and depth together to `260000` and `280000`,
  keeping the list and texture at `1C6800` and `1CA800`.
- Add `200000` to every lower address. The list, texture,
  color and depth then start at `3C6800`, `3CA800`,
  `3B6800` and `3D6800`. This keeps the offsets within
  one logical 2 MiB device fixed.

Each layout runs with the four image-read and Z settings in
both directions through the matrix. Scanout is off, SP is
halted and AI is idle. The translated layout uses the reserved
base-RDRAM tail on Expansion Pak runs and an exact heap lease
on Jumper Pak runs. The result scores completion, acknowledgement, render
witnesses and outside guards. Timing records retain absolute
CURRENT and raw DP brackets and signed differences from the
same-mode all-lower arm, including the time from CURRENT
reaching END to raw DP.
[Console qualification](qualification/rdp-raster.md#rdp-device-placement-holdouts)

### Texture-load completion

ID 1100 measures a drained RDP with scanout blanked at H_VIDEO,
SP halted and no nonempty AI transfer. The command buffer, texture source
and color target stay at the same addresses throughout the matrix.
The RGBA16 source starts at a 2 KiB RDRAM page boundary. Every
LoadBlock starts at S=T=0 and writes from TMEM address zero. DXT
zero keeps this a linear transfer.

Each trial first primes TMEM with the full texture outside the
measurement. The measured list uses real SetTextureImage and
SetTile, then 1 or 16 pairs of NOP/NOP, LoadSync/NOP, or
LoadSync/LoadBlock. The 128- and 2,048-byte loads bracket the
512-byte holdout. At each repetition count all lists have the same
number of qwords. A final LoadSync and PipeSync precede either
two NOPs or a fixed eight-pixel RGBA16 COPY rectangle, followed by
the same FullSync. The timing matrix uses unchanged texture data.
Two separate publication controls change the backing texture in
place after priming. COPY with NOPs must see the primed texels,
and COPY after LoadBlock must see the new ones. The test checks
the full small color target and the texture source and guards.

The observer brackets END acceptance, CURRENT reaching END,
and the first raw MI.DP from the Count tick before the END
write. It keeps the three observations separate since CURRENT
can reach END while work remains in the pipe. It also records
the DPC counters, terminal state, raw MI before and after ACK,
and VI position. The signed IRQ contrasts are LoadSync minus
NOP, LoadBlock minus LoadSync, and COPY minus no draw at matched
geometry. The outer bounds subtract opposite ends of the two
sample brackets, so a difference that overlaps zero is unresolved
at this polling cadence. The result row scores each midpoint
of LoadBlock minus LoadSync at 2,048 bytes and 16 repetitions
without drawing. IDs 1100, 1128 and 1129 report twice the Count
midpoint to preserve half ticks. The other timings remain individual
observations.

### Nonzero-DXT texture-load timing

ID 1128 keeps the source aligned to the same 2 KiB RDRAM page
across all arms. DXT 256 steps the texture row after eight qwords
(32 RGBA16 texels). DXT 512 steps it after four qwords (16 texels).
Each trial loads an old seed into TMEM before timing and prepares
a new seed in the same RDRAM source. The measured arms use
LoadSync/NOP or LoadSync/LoadBlock. Each pair has the same list
length, and the 128-, 512- and 2,048-byte sizes each run once or
16 times, in two orders.

In the dependent-draw arm, two COPY rectangles sample eight
pixels each, one from the even row and one from the odd row.
LoadSync/NOP must preserve the old seed. The measured LoadBlock
must make the new seed visible on both rows. Equal-width NOPs
occupy the same slots in the no-draw arm. The test checks the
entire guarded target, source values and source guards.

The report keeps the END-acceptance bracket, terminal CURRENT
and first raw MI.DP separate. DPC counters include TMEM before
END and after the raw IRQ. Each matched pair reports signed
LoadBlock-minus-LoadSync brackets for all three edges. The
result row scores both orders of the 16 × 2,048-byte no-draw
contrast at DXT 512. ID 1100 remains the DXT=0 linear control.
[Console qualification](qualification/rdp-texture.md#nonzero-dxt-texture-load-timing)

### SetTextureImage width during LoadBlock

ID 1129 repeats the DXT 256, 16 × 2,048-byte no-draw workload
with SetTextureImage widths 1 and 32. Four pairs alternate
which width runs first. Source and list addresses, S and T,
the load tile, the DXT row pitch and the contents of RDRAM
stay fixed. A list signature with the width field masked
out must agree between both arms. ID 1128 retains its original
width-32 arm.

After raw MI.DP and ACK, a separate COPY reads all 1,024
loaded texels using the same 32-texel TMEM pitch in both
arms. The result checks the complete readback and the
surrounding color guards, as well as the source and its
guards. The COPY is outside the timing interval.

The report keeps separate Count brackets for END acceptance,
CURRENT reaching END and raw MI.DP. It records the TMEM
counter before END and after raw DP and publishes width 1
minus width 32 brackets for each edge. The result row scores
each absolute raw DP bracket midpoint for width 1.
[Console qualification](qualification/rdp-texture.md#settextureimage-width-during-loadblock)

### Width-one 4 KiB LoadBlock holdout

The standalone #1129 companion retains the 16 × 2,048-byte,
DXT 256 timing control and adds 16 × 4,096 bytes at DXT 128 and
256. All measured loads use RGBA16, image width one, S=T=0 and a
load tile with line and TMEM base both zero. Each geometry runs
from a 2 KiB-aligned source and from an 8-byte-aligned source at
page offset `7C8`. The shifted source crosses its first 2 KiB
boundary after 56 bytes.

A full tagged primer runs before each measured list. The timing
control replaces each LoadBlock with a NOP after the same LoadSync.
Both arms have the same command counts and a terminal FullSync.
The guest keeps END acceptance, terminal CURRENT, raw MI.DP and DPC
counters. The observer keeps H_START zero and SP and AI idle.
Reciprocal passes preserve signed load-minus-control, size, DXT and
source-placement contrasts.

After ACK, a separate COPY reads all 2,048 TMEM halfwords with the
appropriate render pitch. The 2 KiB arm verifies the untouched
upper half. The LoadSync/NOP arms verify the original tags across
the whole surface. All arms check source words and framebuffer guards.

```sh
# USB commands on accu64.z64: RUN 1408, then RAW 1408
python3 tools/check_rdp_loadblock_4k.py report.bin --summary --check
```

Use the shared console queue to collect the raw packet. Omit
`--summary` for each arm's raw Count and DPC registers.
`--check-timing` also requires the matched CURRENT and raw-DP
contrasts to overlap the broad physical bands for each size.
[Console qualification](qualification/rdp-texture.md#width-one-4-kib-loadblock-holdout)

### Short width-one RGBA16 LoadBlock

ID 1409 times 16 repetitions
of each short upload. Both geometries use SetTextureImage
width one, RGBA16 load tile 7, S=T=0, line zero and TMEM
base zero. The 128-byte load uses DXT 1024 for 8 texels
per logical row. The 512-byte load uses DXT 512 for 16.
The same tagged source is placed at offsets `000`, `180`
and `780` in a 2 KiB page. At `780`, the short upload
ends at the boundary and the larger upload crosses it.

Within a pair, the control replaces each LoadBlock with a
NOP after the same LoadSync. The mapped command addresses,
list length and FullSync are shared. The observer warms
once, then samples CURRENT, raw MI.DP, STATUS and END at
the same 192-Count cadence in both arms, beginning 64
Count after the END write bracket. It keeps five joint
snapshots, the last nonterminal CURRENT and independent
brackets for accepted END, terminal CURRENT and raw DP.
The report includes actual read brackets and late polls.
The cadence sets the read targets. A late observation
can widen the measured bracket. H_START is zero and SP
and AI are idle.

After ACK, a separate COPY checks all 2,048 TMEM halfwords.
The loaded prefix must have the new tags, and the
untouched suffix and the entire control must retain the
primer's tags. Source and destination guards are verified.
The timed list's TMEM counter is retained separately.

```sh
# USB commands on accu64.z64: RUN 1409, then RAW 1409
python3 tools/check_rdp_loadblock_short.py report.bin --summary --check-timing
```

The summary shows absolute Count intervals, signed
LoadBlock-minus-NOP and source placement contrasts, and
remaining command bytes at each snapshot. The timing
check scores raw DP for both sizes and terminal CURRENT
for the 512-byte arm. Placement contrasts are observations.
Omit `--summary` for each Count aperture and raw register
sample.
[Console qualification](qualification/rdp-texture.md#short-width-one-rgba16-loadblock)

### Paced LoadBlock and PipeSync

ID 1464 compares one upload in the final
group with an upload in each of 16 groups. Each of those arms runs
with and without a PipeSync after the LoadBlock slot. All four use
the same prologue, LoadSync slots, qword counts and 384-Count END
schedule. The test uses width-one RGBA16 sources and covers 2,048
bytes at DXT 256 and 3,200 bytes at DXT 103. SP, AI and scanout are
idle during the measurements.

Each END write has a preceding CURRENT, END, STATUS, raw MI and TMEM
counter sample. Four more snapshots and an independent terminal
CURRENT bracket follow the final data offer. The only FullSync
arrives in a separate END extension after a fixed wait with raw
MI.DP clear. The decoder reports its CURRENT and raw DP edges
separately and checks the ACK. A subsequent COPY verifies two rows
of uniquely tagged texels, the source, and the framebuffer guards.

```sh
# USB commands on accu64.z64: RUN 1464, then RAW 1464
python3 tools/check_rdp_load_pipe.py report.bin --summary --json measurements.json \
  --timing-reference tests/rdp_load_pipe/timing-reference-v4.json
```

Reciprocal passes keep signed repeated-minus-single and
PipeSync-minus-NOP contrasts. The timing reference checks the
repeated-minus-single unread bytes at four cuts and final-data
END-to-CURRENT delay, with and without PipeSync. Each reciprocal
visit must pass independently. The fixed scratch program prefills its
instruction and work lines after entering, before START. It handles the
END offers, cursor polling, FullSync and ACK in one assembly image. The
caller assembles the arm report after timing ends. Each cut brackets
CURRENT itself before reading END, STATUS, MI and TMEM for context.
Between cuts it polls CURRENT alone, at 32 Count near expected completion.
MI.DP stays latched until ACK, so the fixed cuts and the pre-FullSync
sample can detect an early interrupt. Before START, the warmed program
waits for a falling refresh BANK transition and opens at a prescribed age.
The forward passes use 1,024 Count. The reverse passes use 512 and
896 Count. The last launch avoids the cursor transition observed at
the third 3,200-byte PipeSync cut at ages 1,536 and 1,280 Count.
Packet version 6 records the BANK sample, edge Count and
pre-START Count for each arm. The program performs all RI reads
before START. The timing bounds remain those of the v4 reference, which keeps the
original brackets and uses a separate terminal floor for the 2 KiB
NOP pair when the single-upload prefix is drained and the repeated
prefix has exactly 1,520 unread bytes before the final END. It
keeps the same four cursor cuts and terminal upper bound. Use
`timing-reference-v3.json` to replay the original grading or
`timing-reference.json` and `timing-reference-v2.json` for the
earlier packet formats.
The warmup and each scored visit run exactly once. A missed CPU
aperture fails the sweep even if the RDP and data checks pass. The PipeSync-only contrasts and
the separate FullSync interval remain observations. The existing
#1135 draw/bulk/NOP comparison provides an independent paced
workload with FullSync.
[Console qualification](qualification/rdp-texture.md#paced-loadblock-and-pipesync)

#### Two-upload END spacing

ID 1465 offers the same prologue and
two 32-qword groups in every arm. Both groups have LoadSync. The
second always uploads the same 2 KiB RGBA16 source at DXT 256.
The first upload slot holds the identical LoadBlock or a NOP, and
the slot immediately after it holds a PipeSync or a NOP. The
second END is scheduled 384 or 1,024 Count after the first
data END. Both gaps run in reciprocal order with scanout stopped
and SP and AI idle.

The report retains both actual END write brackets and CURRENT,
STATUS, TMEM and raw MI immediately before the second END.
After that offer, it records four sampled cuts and the last
nonterminal and first terminal CURRENT observations. Delayed
polls retain their actual Count aperture. A later END appends
FullSync for a separate interrupt and ACK check. The same tagged
COPY and guard checks verify the transfer.

The final END write and polling loop run inside the per-visit
instruction-cache prefill. Each poll writes an aligned record to
fixed scratch. The observer assembles the per-arm report after
FullSync, keeping stack spills and report writes out of the
scheduled polling loop.

```sh
# USB commands on accu64.z64: RUN 1465, then RAW 1465
python3 tools/check_rdp_load_pipe.py report.bin --summary --json measurements.json \
  --timing-reference tests/rdp_load_pipe/pair-reference.json
```

The paired timing reference checks the two-upload-minus-one
unread bytes before the second offer and the signed terminal
CURRENT bracket in each gap and PipeSync condition.
[Console qualification](qualification/rdp-texture.md#two-upload-end-spacing)

#### Transfer size before the second END

ID 1466 uses the two-upload schedule for width-one RGBA16
LoadBlock at 2,048 bytes/DXT `0x100` and 3,200 bytes/DXT `0x067`.
Both have a 2 KiB-aligned source control. The 2,048-byte profiles
also visit page offsets `0x0C8` and `0x3C8`; the 3,200-byte profiles
also visit `0x740`. The patterned sources and COPY destination are
private. The guest attests the actual source address and LoadBlock
words for each layout, with SP halted, VI stopped and AI idle.

Both 384- and 1,024-Count gaps use the original four arms and
reciprocal passes. The pre-second sample retains Count, CURRENT,
END, STATUS, TMEM counter and raw MI. The size comparison reports
signed 3,200-minus-2,048-byte cursor, TMEM and timing differences
at aligned addresses. The qualification check uses the actual
pre-second aperture, unread bytes, TMEM_BUSY and whether the TMEM
counter advanced. The size comparison shares #1465's fixed scratch
observer and assembles the report after the separate FullSync. Raw MI.DP
must remain clear until that offer. Absolute Count deltas, terminal CURRENT
and the FullSync edge retain separate observations. A post-final cut
starting more than 128 Count late is flagged with its actual
bracket. The cursor, status and IRQ checks still apply to that cut.

```sh
# USB commands on accu64.z64: RUN 1466, then RAW 1466
python3 tools/check_rdp_load_pipe.py report.bin --summary --json measurements.json \
  --timing-reference tests/rdp_load_pipe/size-reference.json
```

[Console qualification](qualification/rdp-texture.md#two-upload-transfer-size)

#### TMEM_BUSY and GCLK around the two END offers

ID 1467 reuses the two-upload command lists, buffer spacing,
384/1,024 Count END schedule,
tagged COPY and source/pixel guards. Each trial takes one live
sample between the first and second data ENDs or after the second.
The runtime selector fixes the cut and read order for all four
reciprocal passes. ID 1465 is the joint-observer control.

STATUS-only runs sample +224, +240, +256, +272, +288 and +320
Count relative to the first data END deadline, or +736 through
+1,024 in 32-Count steps relative to the second. At +272 and +896,
separate runs exchange the STATUS and CURRENT reads between END
and raw MI.DP. Further runs sample DPC_CLOCK and DPC_TMEM in their
own Count bracket. The reports retain each actual END write, the
cut's actual Count bracket and its signed interval relative to the
corresponding write. The same delayed FullSync independently checks
raw MI.DP and ACK after the data range drains.

Encode the optional argument to `RUN 1467` as eight hexadecimal digits.
The argument is `delay + phase * 65536 + mode * 16777216`.
Phase 0 is after the first data END and phase 1 is after the
second. Modes 0 through 3 select STATUS only, STATUS before
CURRENT, CURRENT before STATUS, and CLOCK/TMEM respectively.
On the controller, use **C-up Options → Configure run...**. Select the
profile, observer, END reference and delay as separate fields. The shared
form packs those selections when running the test. The first-END delay
range is 1–383 Count; the second-END range is 1–16,383 Count. The short
TMEM, FullSync and freeze fixtures are named profiles in the same form,
with a separate observer field for freeze.

```sh
# USB commands on accu64.z64: RUN 1467 000000e0, then RAW 1467
python3 tools/check_rdp_load_status.py report.bin --json measurements.json
```

The decoder verifies the isolated cut, schedule, data, guards,
FullSync and ACK. It groups TMEM_BUSY and GCLK independently and
keeps the observer orders and counter reads in separate packets.
[Console qualification](qualification/rdp-texture.md#two-upload-status-and-counter-transitions)

#### Short LoadBlock ownership and retirement

`RUN 1467 04000000` selects TMS1. It uses the paired-load fixture's
stopped VI, command arena and tagged readback. The primer seeds TMEM
and binds a width-32 RGBA16 donor. The measured list is one LoadSync,
one LoadBlock or equal-size NoOp, and one FullSync. Both 128-byte
donors use the same TMEM destination and zero texture coordinates,
with DXT 256 and source offsets 0 and 128 in one 2 KiB row.
A separate 512-byte load and its NoOp control keep the other settings.

The fixed cached sampler brackets END and polls either both
TMEM_BUSY transitions, terminal CURRENT, or raw MI.DP. Other visits
take one STATUS, DPC_TMEM or DPC_CLOCK sample at each programmed
age. The sampler warms the cache line that holds the idle CLOCK
bracket before opening it, after the caller records its pre-offer
snapshot. The idle bracket anchors clock progress immediately
before END. All counter taps record their actual CPU read brackets.
The decoder uses overlap between those openings to compare the
separate taps and the LoadSync/NoOp control. A busy STATUS belongs
to its independently timed visit.

The guest checks the owner transitions, zero NoOp TMEM increments,
the size ordering of the settled counter, the translated texture
tags and untouched TMEM line, source and surface guards, and the
fresh terminal IRQ and ACK. Signed diagnostics report CURRENT and
IRQ independently of the owner interval.

```sh
# RUN 1467 04000000
# RAW 1467
python3 -B tools/check_rdp_short_tmem.py --check report.bin
```

#### Short TMEM running clocks

#2428 (TMR1) runs a representative set in Default. The **Dense sweep**
run option selects the full one-shot sweep. It uses TMS1's stopped VI,
physical command address `0x1a30c0`, texture source `0x1a4800`,
tagged TMEM primer and COPY guards. Each measured list is LoadSync,
an aligned width-32 RGBA16 LoadBlock with DXT 256 or a NoOp, and
FullSync. The active lengths are 128, 256 and 512 bytes.
[N64 Programming Manual, §13.9.3](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro13/13-09.html)

Each STATUS observer submits a fresh list and reads STATUS once after
END. The dense sweep targets +8…80 Count for NoOp, +52…116 for
128 bytes, +52…180 for 256 bytes and +52…228 for 512 bytes, at
two-Count steps. The 512-byte schedule includes +197. The cached
sampler keeps END and the read at the same PCs. The reverse pass
executes two more CPU instruction slots before END. The packet
retains the actual idle CLOCK, END and read brackets. The programmed
age names the intended opening relative to the first END stamp.

Before the idle CLOCK read, TMR1 uses the same refresh-bank edge gate
as the short mapped FullSync probe. Each visit records the observed
edge and RI value and checks that the offer falls within the
programmed refresh aperture. The END and observer PCs stay fixed.

Separate launches record CURRENT and DPC_TMEM at fixed cuts and
bracket terminal CURRENT and raw MI.DP independently. The decoder
reports raw STATUS and adjacent observations of GCLK, CMD_BUSY and
TMEM_BUSY. Each pair comes from two separate launches, with a
separate read interval for each sample. [SGI RSP Programmer’s Guide, Table 4-4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=90)

```sh
# RUN 2428 00000001
# RAW 2428
python3 -B tools/check_rdp_short_running.py --check report.bin
```

### Short mapped FullSync retirement

`RUN 1467 05000000` selects SFR1. It uses the same 480-byte cached
sampler, Count-bracketed END and fixed 64-byte-aligned command
address as TMS1. The four FullSync arms are bare FullSync,
NoOp/NoOp/FullSync, LoadSync/NoOp/FullSync and
PipeSync/NoOp/FullSync. Three NoOps form the interrupt freshness
control. A separate priming FullSync precedes each visit.

Each list gets independent terminal CURRENT and raw MI.DP visits,
with four alternating forward and reverse orders. The NoOp IRQ
poll stays active through its bounded timeout. The packet retains
the last negative and first positive reads, actual END bracket,
settled registers and separately bracketed MI ACK readback.
VI stops after empty-window fields. SP stays halted and AI, PI and
SI stay idle. Each END offer opens 512–896 Count after an observed
RI_REFRESH BANK change. All four bare IRQs must meet the ordinary
IRQ band. RI polling finishes before END, and the
packet retains BANK and the beam before and after the visit.
The command words and trailing guard are read
back after settlement. The guest scores terminal and IRQ timing,
the CURRENT-to-IRQ separation, the PipeSync prefix contrast and
NoOp interrupt freshness. The decoder reports signed contrasts
between equal-length prefixes and the separate length control.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sfr1.z64 1467 05000000
python3 -B tools/check_rdp_short_fullsync.py report.bin --check
```

[Console qualification](qualification/rdp-texture.md#short-mapped-fullsync-retirement)

### Freeze during a short LoadBlock

`RUN 1467 06000000`, `06000001`, and `06000002` select the
TFR1 STATUS, TMEM and raw IRQ profiles. Each stages the TMS1 512-byte
RGBA16 LoadBlock at DXT 256 and the matching LoadSync/NoOp list.
The source, command, seed and framebuffer addresses match TMS1.
VI is stopped and SP is halted. The CPU brackets the END, FREEZE
and thaw writes with a warmed assembly image at `0x801A6000`.

The early and active FREEZE writes are scheduled at +48 and +136
CP0 Count from END. Each has a matched sham that writes zero to
DPC_STATUS at the same two instruction addresses. Thaw is scheduled
at +432. Reciprocal visits observe STATUS and TMEM independently before
FREEZE, at two points during the hold and once after thaw. The
post-thaw counter cut is at +496 Count from END. STATUS uses +528
so the reverse early-thaw visit can reach TMEM_BUSY before the
read. A separate held visit samples CURRENT. The IRQ visit tests raw MI.DP late in the
hold and polls after thaw if it has yet to assert. An already positive
held sample supplies an upper bound. The selected paired observer runs
after the reciprocal controls. The active upload freeze is the last
visit because it can leave the owner stalled after thaw. The terminal
visits retain a second state snapshot after +32,768 Count.

Use a separate cold boot for each profile and power-cycle after each
capture. The packet includes the actual write and read brackets, the
terminal cursor and ACK readback. It checks the original TMS1 texels
after completed lists and checks the source and untouched framebuffer
on a stalled terminal visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tfr1.z64 1467 06000000
python3 -B tools/check_rdp_short_freeze.py report.bin --check
```

[Console qualification](qualification/rdp-texture.md#freeze-during-a-short-loadblock)

### Two RGBA16 uploads before COPY readback

The standalone `tmem-dependency.z64` uses private RGBA16
sources and independently seeds 256 TMEM texels with
distinct tags. It preserves the seven-arm cartridge order
from the original hardware comparison.

1. Two LoadBlocks with no explicit prior seed.
2. Seed only.
3. Seed, then one LoadTile overwrite.
4. Seed, then one width-one LoadBlock overwrite.
5. Seed, then the two LoadBlocks without padding.
6. Seed, then the same two LoadBlocks with a NOP after the first LoadBlock.
7. Seed, then the same padded list with PipeSync in the NOP's slot.

Both LoadBlocks use width-one SetTextureImage and transfer
256 RGBA16 texels. Between them, the list changes the
source and rewrites tile 7 to the disjoint TMEM base 256
in qwords. The NOP and PipeSync lists differ by only the
command in the slot before that rewrite. The seed, upload
and COPY readback retire in separate submissions. COPY
does not issue a texture upload.

Every nonempty submission checks terminal CURRENT, raw
MI.DP and acknowledgement. The guest checks all three
uncached source arrays before and after each arm and
checks all 224 pixels outside the 16×16 copy. The checker
requires exact single-upload, seed-only and PipeSync
pixels. The two seeded double-load arms must return an
uploaded prefix and a nonempty, correctly indexed
suffix from the earlier seed. The exact boundary and
the signed prefix changes are reported observations.
The unseeded arm's last texels remain observational.

```sh
# USB commands on accu64.z64: RUN 1403, then RAW 1403
python3 tools/check_rdp_tmem_upload_order.py report.bin --check --summary
```

Omit `--summary` to include all 256 raw pixels per arm.
[Console qualification](qualification/rdp-texture.md#two-rgba16-uploads-before-copy-readback)

### In-flight LoadBlock destination redirect

The independent two-bank cartridge seeds both 256-texel TMEM
regions with different indexed RGBA16 tags. Separate LoadTile,
FullSync and COPY submissions check both seeds before each arm.
The 96-byte upload lists then run in this order.

| Arm | Bank 0 | Bank 1 |
| --- | --- | --- |
| First LoadBlock only | First source | Seed 1 |
| Following SetTextureImage only | First source | Seed 1 |
| Following SetTile on the active load tile only | First-source prefix, then seed 0 | Seed 1 prefix, then first-source suffix |
| Second LoadBlock on a separately preconfigured tile | First source | First source |
| Full pair with NOP before rewriting the tile | First-source prefix, then seed 0 | Second source |
| Same pair with PipeSync | First source | Second source |
| Same pair with LoadSync | First source | Second source |
| Same pair with TileSync | First source | Second source |

The SetTile-only arm must preserve both untouched seed regions
and place every redirected texel at its corresponding offset
in bank 1. The checker requires a common nonempty split
and reports its position. The NOP pair checks its own retained
suffix independently. All three syncs occupy the same slot
and must preserve both complete uploads.

The guest checks all four uncached source arrays before and after
each arm, all seed and output framebuffer guards, and terminal
CURRENT, raw MI.DP, and acknowledgement for each submission.
The report retains upload Count brackets, exact tagged ranges
and the two raw 256-texel arrays.

```sh
# USB commands on accu64.z64: RUN 1404, then RAW 1404
python3 tools/check_rdp_tmem_bank_redirect.py report.bin --check --summary
```

The packet is available with `RAW 1404`.
Omit `--summary` to include the raw arrays.
[Console qualification](qualification/rdp-texture.md#in-flight-loadblock-destination-redirect)

### Paced END-only LoadBlock redirect

This timing test uses the same tagged banks,
COPY readback, and 96-byte command extent as the functional
redirect fixture. It runs one bulk SetTile-only control,
then 12 paired END-only append arms. The first END publishes
six qwords through the first width-one LoadBlock. The CPU
appends the other six qwords and FullSync with one more END
write. START receives only its original write.

At four planned delays (0, 96, 288, and 384 Count), the
suffix either rewrites the active load tile, changes only
SetTextureImage, or rewrites a separate preconfigured tile.
The guest verifies both seeds and all guards, uncached
sources, terminal CURRENT, and the acknowledged raw IRQ.
The guest also scores the indexed pixels across both banks.
The early active-tile rewrites must produce a shared split,
and both late rewrites must leave the first upload intact.
The older 192-Count target crossed the redirect transition
on a cold batch, so the first late arm uses 288 Count.
The exported packet records the exact split, the measured END-to-END gap, the
pre-append CURRENT/STATUS/MI sample, and separate terminal
CURRENT and raw DP brackets. The measured gaps include the
observer's MMIO reads and may overlap at nearby targets.

```sh
# USB commands on accu64.z64: RUN 1405, then RAW 1405
python3 tools/check_rdp_tmem_append.py report.bin --check --summary
```

The packet is available with `RAW 1405`.
Omit `--summary` to include both raw pixel arrays per arm.
[Console qualification](qualification/rdp-texture.md#paced-end-only-loadblock-redirect)

### Multi-row LoadTLUT and FullSync

IDs 1119 and 1120 use a private RGBA16 texture image, source width 1,
and tile 1 with zero line and TMEM base. Both execute a prior list with
a NOP in the upload slot, then a one-row LoadTLUT. Each list must
reach END and raise its own raw MI.DP, and the CPU acknowledges it
before offering the next range.

ID 1119 changes the LoadTLUT from one row to T=58…102, with forward
S=52…84. The immediately following FullSync stays silent through
80 ms. CURRENT reaches END and the two samples retain STATUS `0F0`
with the RSP halted. Fetch, execution status and raw MI.DP are
scored independently.

ID 1120 swaps the S endpoints and keeps the same increasing T.
Before the reversed upload it fills all TMEM with authored RGBA16
tags and verifies them through a COPY readback. The reversed list
raises a fresh MI.DP. Another range reads all 2,048 tags again with
the same expected values and unchanged framebuffer guards. This
checks the no-op result in memory as well as command retirement.

The two IDs are selectable individually through the menu or USB,
and the automatic batch skips both. Run #1120 before #1119 when
testing both on a physical boot. Cold-restart after #1119. The
bounds describe these synthetic lists and texture setup. The Y79
LoadTile predecessor investigation uses a different failure boundary.
[Console qualification](qualification/rdp-texture.md#forward-and-reversed-s-multi-row-loadtlut)
[Raw result format](results.md#text)

### LoadBlock history before LoadTile

IDs 1121–1123 start each arm with a private RGBA16 image of width one,
a short upload to tile 7 and an acknowledged prior FullSync. The
second range uses that image state and explicitly sets the tile 3
and tile 4 descriptors. Its authored texture data stays in private
RDRAM. The two command slots hold a tile-3 LoadBlock and a tile-4
LoadTile measuring 193 × 16 texels.

The tested LoadBlock has SL, TL, SH and DXT of 2507, 900, 1739 and
852. Its 12-bit wrapped span covers 3,329 texels. The controls in
#1121 omit that block or replace it with another large descending-S
span, an increasing-S span of the same length, or swapped S
endpoints. The last control replaces the target LoadTile with
FullSync at the same command slot. That marker raises raw MI.DP.

In #1122 the target retains the LoadTile with FullSync in the next
slot. CURRENT reaches END and the settled state is STATUS `0E0`
with MI.DP clear through 80 ms. #1123 submits the same command path
through a bounded RDRAM wrap, starting at `FFFFF8` and ending in the
low saved page. It first verifies a NOP-prefix arm and a fresh DP,
then tests the active block with a second private texture source.
The harness restores and verifies the low memory region after
sampling the stalled range.

The tests score the END cursor, status, raw interrupt, SP halt,
ACK and unchanged source words separately. The automatic batch skips all
three rows. Select each ID after a fresh boot and cold-restart
afterward. Even the before-marker arm can leave the texture stage
blocked for a successor. [Console qualification](qualification/rdp-texture.md#loadblock-history-before-loadtile)
[Raw result format](results.md#text)

IDs 1148–1150 hold the RGBA16 width-one prime, source alignment, tile,
SL 2507, TL 900, DXT 852, command slots and following LoadTile fixed.
The second list inherits the texture image without reissuing it.
Only SH changes. SH 459, 1099 and 1739 give signed spans of 2,049,
2,689 and 3,329 texels, respectively. The 2,049 arm completes with
fresh raw MI.DP and STATUS `080`. The 2,689 and 3,329 arms reach
END with STATUS `0E0` and raw MI.DP clear through 80 ms. Each ID
runs one arm. Select it after an independent cold boot, and power
cycle before another arm after either stall. The trace separates
fetch, IRQ, settled state, ACK and the source-data check. These
three outcomes apply to the tested command history and coordinates.
[Span qualification](qualification/rdp-texture.md#signed-loadblock-span-holdout)

### Deferred FullSync with an unread FIFO tail

ID 1124 uses a private RDRAM list and a guarded RGBA16 fill surface.
The RSP stays halted. In each deferred arm an initial FullSync
fires and is acknowledged. FREEZE holds the old list at the
next unread burst. The CPU offers START at the old END, repeats
that same END, then explicitly clears FREEZE. START and END for
the queued range are equal, and the entire old range is backed
by authored commands.

The empty control submits only the first FullSync before the
same register sequence. The two unread-tail cases place a second
FullSync after a long NOP prefix. One draws a 64 × 32 fill just
before it and the other substitutes a NOP at the draw slot.
A direct arm submits the same fill and terminal FullSync with
the first FullSync replaced by NOP and no freeze or pending
range. Extra NOPs after the second FullSync make CURRENT report
the stopped fetch frontier inside the accepted range.

The test scores the unread frontier before release and the
fresh raw MI.DP after release. It checks pending START and END,
DMA_BUSY, CMD_BUSY and PIPE_BUSY separately from pixel
publication. An acknowledged, private recovery FullSync
verifies that the pending range can subsequently finish.
The automatic batch skips this case. Select #1124 in the menu
or use `RUN 1124` over USB. [Console qualification](qualification/rdp-commands.md#deferred-fullsync-with-an-unread-fifo-tail)
[Raw result format](results.md#text)

#### TEQ1 early thaw apertures

Select **Equal END thaw** under #1124 or send `RUN 1124 00000001` and
then `RAW 1124`. TEQ1 uses the original mapped NOP and fill tails,
leading FullSync and private recovery FullSync. With SP halted and
VI stopped, the CPU acknowledges the leading FullSync and gives the
frozen reader time to settle before two matched MMIO slots. Each
visit makes two zero DPC_STATUS writes, reoffers the old END in
the second slot, or offers START and END equal to the old END.

The copied sampler brackets each offer and clears FREEZE 512 Count
after the END-slot close. Separate visits read CURRENT, STATUS, END,
raw MI.DP, or the first color word near +32, +64, +96 and +192 Count.
Later visits read the first and last fill words. An independent raw-MI
poll brackets the old tail's FullSync or records the final clear
observation near +4096. The register-only visitors do not add a color
access in their timed cuts. All modes record the frozen cursor and
color sample before thaw.

The sham can remain parked after thaw. The scope records the parked
state before reoffering END, acknowledging the old tail's interrupt,
and offering the separate recovery command. The original four arms
are available through `RUN 1124`.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 teq1.z64 1124 00000001
python3 -B tools/check_rdp_deferred_thaw.py --check teq1.raw
```

#### TEQ2 PipeSync at the resumed tail

Select **Thaw PipeSync** under #1124 or send `RUN 1124 00000002`
and then `RAW 1124`. TEQ2 uses TEQ1's stopped VI, halted SP,
mapped NOP-tail addresses and warmed sampler. Both active arms make
the same pending START and equal-END offers. One retains the
PipeSync at START+`0xb00` and the other uses a one-qword NOP there. The FullSync at
START+`0xb30`, unread padding and separate recovery FullSync stay
at their original addresses. The no-offer sham keeps the PipeSync.

Reciprocal visits sample CURRENT at +32 and +192 Count as early
controls. Separate visits sample CURRENT, STATUS and raw MI.DP
at +648, +672, +704, +736 and +800 Count from thaw. The last
age covers the late side of the original FullSync aperture.
An independent raw-MI polling visit begins at +648 to bracket the
fresh interrupt, or record how long it stayed clear in the sham.

The report preserves actual thaw and read brackets, parked cursor,
settled state, command and surface guards, and both IRQ ACKs.
The CURRENT offset is a fetch observation. Treat overlap with the
raw interrupt interval as unresolved order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 teq2.z64 1124 00000002
python3 -B tools/check_rdp_deferred_thaw.py --check teq2.raw
```

### Mapped triangle fetch during FREEZE

ID 1127 uses private RDRAM command and color buffers with scanout off.
The RSP starts a list of ten NOPs, a 14-qword one-cycle shaded-Z
triangle and FullSync. The triangle starts at a 2 KiB boundary. At
each of eight instruction offsets the RSP reads CURRENT, writes
FREEZE or zero, then reads CURRENT and STATUS again. The offsets
cover the transition from the NOP prefix to a partially fetched
triangle. The exact qword and Count values are reported as samples.

The CPU offers a disjoint START and END while FREEZE is held. It
checks that the original draw and raw MI.DP stay clear even when
CURRENT fetches through the successor END. After thaw, the first
DP must accompany only the original marker. The CPU acknowledges
that DP and repeats END without repeating START. The successor
marker must then be visible with a separate, fresh DP. The sham
uses the same commands and checks both final markers and guards.
The IRQ and settled snapshots allow CMD_BUSY to remain set during
the handoff, then check that the device retires. The short-END and
pending-ownership cases have their own controls.

The automatic batch skips this test. Select #1127 or send `RUN 1127`
after a fresh boot. The `RDPPARTIAL` trace includes the RSP witness
and Count brackets for the raw IRQs. `RDPPARTIALEDGE` preserves
the DPC registers, MI and both pixels at each CPU checkpoint.
[Console qualification](qualification/rdp-commands.md#mapped-triangle-fetch-during-freeze)

### COPY16 opcode 0D and edge step

IDs 1102, 1103 and 1105 use a private RGBA16 image, depth surface and
texture, plus two RGBA32 markers. They initialize all of TMEM with
seed A and verify its readback before the first arm. The only
triangle is opcode 0D, with constant authored shade and Z coefficients.
Each arm first submits a FullSync immediately before the triangle.
CURRENT reaching this first END, the first marker, and raw
MI.DP verify the setup. After ACK, the guest replays the setup
with that FullSync replaced by a NOP and extends END through
the triangle, the second marker and a final FullSync.

The narrow arms share a two-row, eight-pixel clip and the same
right-major orientation. The straight case has constant left
and right X. The stepped case uses a 4,096-pixel-per-scanline
delta on the major and minor edges. The two modes differ only
in the Z_COMPARE bit of SetOtherModes. ID 1102 also runs an
empty span and a 321-pixel-wide straight-sided control in a
352-pixel framebuffer.

Each test records the first terminal CURRENT and the first raw
MI.DP as separate Count brackets. The blocked arms sample the
cursor, STATUS, counters, marker words, two rows and the leading
guard at 100 ms and one second. In the stepped Z-enabled case
the first row is recorded separately and checked for stability across
both samples. Select a case in the menu or use `RUN <id>` over USB.
Use a fresh boot for each potentially stalling arm. The stall can
persist after the guest returns to the menu.

ID 1104 is deprecated and has been replaced by 1110.

### Tagged TMEM holdout for the steep COPY16 triangle

IDs 1110 and 1111 each fill all 2,048 RGBA16 TMEM halfwords with
unique tags, using its own pattern. LoadTile writes a 32 × 64
tile. A healthy COPY rectangle reads back every tag before the
test uses a short LoadBlock and the steep Z-off
triangle. The guard words around the readback must stay at prefill.

Seed 0 uses `0x8005 | (i << 4)`. Seed 1 uses
`9 | (((621 × (2047 − i)) & 2047) << 4)`. Here `i` is the
linear source and readback index. The odd-row TMEM packing
used by the tile applies to both directions. The eight first-row
pixels must match source indices 1730, 1731, 1728, 1621, 1832,
1833, 1834 and 1727 at both post-triangle checkpoints. The guest
also records STATUS, interrupt and markers.

Choose one seed after a cold boot and run it last. The covered
triangle stalls the RDP. [Qualification](qualification/rdp-texture.md#tagged-tmem-copy16-holdout)

### Tagged COPY16 render line pitch

ID 1126 repeats #1110 with the same seed A, full tagged upload and
readback, short LoadBlock, and steep Z-off triangle. The final
render SetTile word changes from `F5100400` (LINE=2) to `F5100600`
(LINE=3). Each arm uses its own cold boot. Select #1110 for the
LINE=2 control and #1126 for LINE=3. Run the selected arm last.

The guard, before-triangle marker, trailing marker, terminal
CURRENT and raw interrupt checks match the tagged stall fixture.
The text retains both eight-pixel rows at the 100 ms and one-second
checkpoints. The archived verifier inverts seed A and applies
the 32-texel seed tile's odd-row bank swap to recover TMEM
halfword addresses. It reports the four signed differences from
pixels 0–3 to their corresponding lanes at pixels 4–7. The
LINE=3 addresses and deltas are telemetry.
[Console qualification](qualification/rdp-texture.md#tagged-copy16-render-line-pitch)

### Startup TMEM readback

ID 1125 copies the inherited 4 KiB of TMEM to a guarded 32 × 64
RGBA16 image before the Accu64 boot batch. The command list submits
no texture upload. The result records an FNV-1a fingerprint, and
the text report contains all 2,048 halfwords in the same linear
order as the tagged tests. The menu and `RUN 1125` report the retained
capture. Power-cycle to obtain another sample.
[Cold-boot study](qualification/rdp-texture.md#startup-tmem-across-x7-cold-boots)

### COPY16 opcode 0D decoder controls

IDs 1115–1118 use tag seed A and the same steep, Z-off opcode 0D
triangle as #1110. The opcode contains shade and Z words. Select
one arm per cold boot and run it last. The target triangle leaves
the RDP stalled. IDs 1110 and 1111 both run the tagged readback before
the triangle.

| ID | Control |
| ---: | --- |
| 1115 | Fill all TMEM with LoadTile and replace the priming readback rectangle with two NOPs. Verify that the readback buffer and guards remain at prefill. |
| 1116 | After the short upload, render a one-cycle textured opcode 0A triangle into a separate guarded RGBA16 target. Supply S=1, T=0, W=1 and dS/dX=+1. |
| 1117 | Use the same earlier triangle and change its texture coefficients to S=5, T=1, W=2 and dS/dX=−1. |
| 1118 | Change all four opcode 0D Z words with Z compare and update clear. Keep the same tagged readback and short upload as #1110. |

The STW arms restore the COPY target, scissor and cycle without another
texture load between the earlier draw and opcode 0D. They check the
earlier draw's output and both guards in the primer and again in the
timed replay. All arms retain the eight raw RGBA16 pixels and the two
stall checkpoints. The score checks the setup, guards and stall.
[Qualification](qualification/rdp-raster.md#copy16-opcode-0d-decoder-controls)

### Frozen and blocked COPY16 ranges with pending START and END

Select ID 1109 or send `RUN 1109` over USB after a cold boot. Run this case last.
The covered-triangle arm intentionally leaves the RDP blocked with
a queued range, so a cold restart restores the console for other
RDP tests.

Each arm ACKs a primer FullSync, then submits a private COPY16
list padded with NOPs to 8 KiB. A tagged fill and FullSync form
the successor. The primary has a marker before and after the
triangle. A resident RSP loop finishes independently with SIG2
set. The CPU records and acknowledges raw MI.SP separately from
MI.DP.

| Arm | Primary and offer schedule | Witness |
| --- | --- | --- |
| Open | Healthy primary drains with FREEZE clear | SP is ACKed before the successor END. The successor paints and raises DP. |
| Frozen | Healthy primary offered with FREEZE already set | CURRENT reaches START+0xF0. Both successor latches stay pending through SP delivery and ACK. Clearing FREEZE releases the list and the successor. |
| Stalled | Covered steep Z-off triangle stalls before FREEZE is set | Both successor latches stay pending through SP delivery and ACK. Clearing FREEZE preserves the old cursor and the covered-triangle stall. The successor stays unpainted and MI.DP stays clear. |

The guest preserves the raw START/END/CURRENT/STATUS tuple at each
edge, the three marker words, the raw interrupt register and the SP
status and PC. The timed hold and post-clear window give bounded
state observations. The measured Count brackets are telemetry.

The second exact R8D1 capture observes STATUS `0x762` with a
stationary CURRENT and both queued address latches. The writer of
FREEZE and the original write order remain unobserved. The guest
sets and clears FREEZE explicitly with synthetic commands.
The research receipt is `upper-q3903-y79-cursor-r29-r2-metadata-n64-02.json`
(SHA-256 `44c9cfb9e6415b06d590acb1fcf0bbc458afd1b1b257dd5210bb00c0950baa9f`).
[Console qualification](qualification/rdp-commands.md#frozen-and-blocked-copy16-ranges)

The held cursor is scored at all seven samples from ACTIVE through
HELD. Healthy CURRENT stays at primary START+0xF0 and all three
marker words retain their prefill. The blocked COPY control stays
at START+0x1E0 with the first marker already painted. Cursor and
held-marker failures have their own verdict bits. Thaw-to-DP Count
remains a separate observation in the original trace.

#### Command custody and pending address writes under FREEZE

Send `RUN 1109 latches` before the stalled control and then `RAW 1109`.
This separate packet uses an 8 KiB mapped primary with two fill
markers and FREEZE set before START and END. It uses the original
#1109 address arena and independent SP program. A pending successor spans three guarded
marker blocks. Each possible START begins at an independent setup.
Each arm places one FullSync at its selected short or long
endpoint. The sham and overwrite lists share the same successor
bytes. The RSP BREAK and raw MI.SP ACK occur while the first
successor pair is held.

The overwrite visit makes two uncached stores while frozen. One
changes the original fill-color operand inside the observed CURRENT
and the other changes an operand beyond it. The matched sham writes
back the original words. Target prefill is checked during the hold
and the two output colors identify which command effects survived
thaw. The observations separate command-byte custody from visible
renderer writes. Silent parser activity has no independent signal
in this fixture.

Another visit uses the sham data and writes a duplicate START at the
second marker block, then substitutes the shorter END. It captures
START/END/CURRENT/STATUS and raw MI after each write with FREEZE
still set. The original START's first marker, the short endpoint's
marker and the unpainted long extension identify the admitted
successor after thaw. The packet separately retains raw DP, ACK
and terminal CURRENT, with the write and thaw Count brackets.

```sh
python3 tools/check_rdp_frozen_queue.py console.txt --legacy --check
python3 tools/check_rdp_frozen_queue.py latch-packet.bin --check
```


## RGBA4 FILL triangle writeback and fetch backpressure

The standalone `fill4-triangle-*.z64` cartridges use two authored
opcode `08` triangles, private width-one color and depth surfaces,
and a separate RGBA16 successor marker. A legal primer draws and
acknowledges a fresh FullSync. SP is halted, AI is idle and VI is
stopped during the test. Run one variant per cold boot.

| Variant | Target list |
| --- | --- |
| `rgba4-write` | One-column RGBA4 fill, then four NOP qwords in place of the second triangle |
| `rgba4-short` | The same one-column fill plus a clipped left-major triangle with a reversed Y split, ending at the last coefficient qword |
| `rgba4-long` | The same two triangles followed by PipeSync, 2,048 NOP qwords and FullSync |
| `nop-long` | Long list with both triangle packets replaced by equal-length NOPs |
| `rgba16-long` | Long list with the same geometry and a legal RGBA16 color image |

The CPU brackets each END write and five DPC register snapshots through
80 ms after it. The raw samples retain both pending bits, DMA, command
and pipe busy, and MI.DP. The last negative and first positive samples
bound the observed cursor or IRQ event. RAM reads use uncached
addresses and separate Count brackets. The packet retains the first
64 scratch color words, full surface hashes before and after the
successor, and depth and guard checks. A second START/END offers the
legal marker even after a stalled target. The checker grades target
and successor fetch, bus state, interrupt and RAM output individually.

For the long RGBA4 case, send `RUN 1334` and then `RAW 1334`.

```sh
python3 tools/check_rdp_fill4_triangle.py report.bin --json measurements.json \
  --reference tests/rdp_fill4_triangle/reference.json
```

Count brackets record the sampling aperture. Exact Count values and
individual early busy-bit transitions are telemetry.
[Console qualification](qualification/rdp-raster.md#rgba4-fill-triangle-writeback-and-fetch-backpressure)

### TPR1 fill primer after a tapered draw

Select **Tapered draw primer** in #1163's C-up options, or send
`RUN 1163 00000004` followed by `RAW 1163`. TPR1 offers the
seven-qword RGBA32 fill primer from the independent triangle
matrix. It issues PipeSync, a width-four color image, fill mode,
scissor, fill color `708090a0`, a one-pixel fill and FullSync.
The marker begins at `10101010`, with three untouched words and
guards on both sides. The CPU keeps the original order of
DPC_STATUS `0x15`, MI.DP ACK, fresh START and END.

The predecessor uses #1156's eight texture groups and 32 tapered
shade/texture/Z triangles. The parked arm drains the same draws
through their FullSync. The two live arms stop offering one qword
short of that FullSync. One offers the primer while the predecessor
CURRENT is still below END. The other waits for terminal CURRENT
with the pipeline still busy. The live predecessor supplies no
FullSync IRQ. SP remains halted, AI idle and VI stopped after an
empty field.

The warmed scratch sampler records the predecessor register tuple,
the status and ACK aperture, and separate brackets for successor
CURRENT admission, data fetch, terminal CURRENT, first changed
marker and raw MI.DP. Each visit repeats the same primer on a
fresh range in the same command page after drain. The final visit
includes the #1338 stepped RGBA4 command sequence as an independent
target witness, with its own hashes, guards and completion bracket.
The guest checks the predecessors, rendered data and terminal and
ACK witnesses. The old 400,000 Count deadline is retained as a
comparison in the decoder.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tpr1.z64 1163 00000004
python3 -B tools/report_successor_primer.py tpr1.raw --check --json tpr1.json
```

### Single-triangle raster controls

The `moving-short` and `moving-long` cases each use one
left-major RGBA4 FILL triangle with a moving major edge and a
clipped, reversed Y split. The short list ends after the edge
coefficients. The long list appends the same PipeSync, NOP tail and
FullSync as the two-triangle fixture. The accepted `step-long`
control uses a stepped minor edge and a one-column scissor. All
three retain the independent RGBA16 successor and use private
scratch RDRAM.

With a reference packet, the checker reports `score_failures.raster`
for the whole-image observations before and after the successor,
the first color word and the 64-word prefix. It reports cursor,
terminal STATUS, pending bits, marker and raw MI.DP under
`score_failures.fifo_irq`. It also accepts the original 1,220-byte
scout packets for these three variants. Count brackets remain
available in both formats.

For the short moving-edge case, send `RUN 1336` and then `RAW 1336`.

```sh
python3 -B tools/check_rdp_fill4_triangle.py report.bin \
    --reference tests/rdp_fill4_triangle/reference.json
```

[Console qualification](qualification/rdp-raster.md#single-triangle-rgba4-raster-controls)

### CPU and resident RSP FullSync offers

Use `RUN 1467 07000000` and `RAW 1467` for the RFO1 packet. For cold
autostart select the same parameter with
`tools/scope_mailbox.py select accu64.z64 scope.z64 1467 07000000`.
The original SFR1 prefix scope remains under `05000000`.

The new scope uses one mapped qword at physical `0x1a30c0`, containing
FullSync or the NoOp freshness control. Both producers use the
SFR1 warmed sampler and CPU load at `0x801a60e4`. The CPU dispatch
either writes END directly or clears HALT on a resident RSP worker.
The RSP writes SIG0, END and SIG1 at IMEM `0x534`, `0x538` and
`0x53c`. Separate CPU visits capture DPC END readback and the
two signals. Independent RSP visits execute one CURRENT or STATUS
read at instruction slot 2, 8 or 16 after the END write and retain a
later CPU read from the same register.

Each CPU visit samples one device register. Dedicated ACK visits
observe the latched interrupt later. The live record at `0x801a6480`
keeps its cache indices disjoint from the sampler plan at `0x801a6400`.
The record is copied out after settling and ACK. A PipeSync/FullSync primer is fully drained
and acknowledged for one history. The idle history uses an empty
parked range to obtain an identifiable old END. Its first visit uses
the originally idle device when END is already distinct. Both histories
have a stopped beam and retain actual VI, RI, command and DMA guards.

Decode with `tools/check_rdp_fullsync_producer.py raw.bin --check`.
CPU write and RSP release stamps have their own meanings. CPU-visible
END brackets provide a common reference for signed differences.
The local SIG0/END/SIG1 positions give instruction ordering, and the
CPU reads bound its external visibility. The RSP release stamp is the
origin of its separate END-readback interval.

### Mapped FullSync after a resident RSP restart

Use `RUN 1467 06000003` followed by `RAW 1467` for RDO1.
One control uses the RFO1 CPU START followed by the resident
END worker. A second uses the same CPU START and a first RSP
release that runs a sham and BREAK. In the third, that first
program writes START from IMEM `0x628` before BREAK at `0x630`.
The CPU observes the first BREAK, clears raw MI.SP when enabled,
and sets up the common END worker. IRQ-on-BREAK and disabled
arms both run in reciprocal order.

Each visit begins with the same drained and acknowledged
PipeSync/FullSync range. Old CURRENT and END remain `0x1a3050`
while the START for the mapped qword at `0x1a30c0` is pending.
The quiet beam, RI snapshots, both SP DMA cursors, local guard
words and unchanged command bytes are checked. The common
fixed sampler uses the clear-HALT store at `0x801a60a4`
and the register load at `0x801a60e4`. SIG0, END and
SIG1 use the original RFO1 sites `0x534`, `0x538` and
`0x53c`. The first release and ACK and the timed second
clear-HALT have separate Count brackets.

One-shot reciprocal visits observe END, terminal CURRENT,
DPC_STATUS, the RSP signals, HALT/BROKE, raw MI.SP and raw MI.DP.
Separate resident CURRENT reads at slots 2, 8 and 16 after END
retain the original RFO1 positions. The decoder keeps both
release-relative and CPU-visible-END-relative Count intervals.
SIG0 and SIG1 bound the END instruction in RSP program order.
Their CPU reads and the END echo bracket external observations.

The console grades the first observed SIG1 return at +24…+30
Count relative to the clear-HALT bracket. It separately grades
the fixed DPC load and dependency bracket at 11…16 Count.
The raw reports retain both grades, the individual endpoint
and read apertures, and the final ACK witnesses.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rdo1.z64 1467 06000003
python3 -B tools/check_rdp_restart_offer.py report.bin --check
```

[Console qualification](qualification/rdp-texture.md#mapped-fullsync-after-a-resident-rsp-restart)

### RGBA16 coverage after a CPU framebuffer restore

Run #1510 with **CPU coverage restore** in the C-up options or
`RUN 1510 00000011`, then export with `RAW 1510`. CVR1 primes the
same 32-pixel-wide RGBA16 image for each arm. The seed triangle
covers one pixel with either a quarter-pixel inset or a full-pixel
edge. Both leave `0805` at the target and its neighbors. A fixed
one-cycle textured `0E` triangle with AA and image reads enabled
probes the target through a three-quarter-pixel inset. It runs
without Z, with the SP halted and VI stopped after an empty field.

The restore treatments are no write, uncached SD, SW, SH, the two
SB lanes, a cached SW with explicit line writeback, and an eight-byte
SP DMEM-to-RDRAM transfer. Each treatment writes the existing bytes.
The guest grades the final halfword against the console matrix and
checks unchanged neighboring pixels, surface guards, and both
FullSync/ACK sequences. The SP arm checks local data and both DMA
cursors after retirement. The consumer is the same in every arm.
The result is an indirect coverage witness through visible color.

### IA16 DXT-512 LoadBlock intake

Select **IA16 DXT-512** under #1510 or use `RUN 1510 00000012`.
LIA1 uses LBI1's copied sampler, mapped command address, 128-qword
offer and halfline-192 launch. Its source geometry is width-one IA16,
tile 7, line and TMEM address zero. The 1,024- and 2,048-byte uploads
use `F3000000 071FF200` and `F3000000 073FF200` respectively.
Generated textures sit at `0x57d690` and `0x57e238`, keeping the two
source offsets within their 2 KiB pages. Each mask retains its own
SetTextureImage and SetTile while the LoadSync and LoadBlock slots
contain NoOps. The command and surface guards also cover the mask.

Reciprocal closed and visible beam visits separately observe the
first CURRENT movement, the +240-byte frontier and the subsequent
refill, TMEM_BUSY, the live DPC_TMEM counter, terminal CURRENT, and
raw MI.DP. A sparse frontier interval uses the last below-threshold
read and the first at-or-above-threshold read. An exact +240 value
is recorded separately. The IA16 endpoint grade uses its own cold
hardware bands. #1128 retains its repeated nonzero-DXT workload.

### NZC1 no-Z CPU read contention

Select **No-Z CPU reads** in #1510's C-up options or send
`RUN 1510 00000013` followed by `RAW 1510`. NZC1 submits one mapped
range of 96 generated RGBA16 shade/texture triangles (opcode `0E`,
`SET_OTHER_MODES EF882C3F 00552048`) and a FullSync. Each triangle
paints the same 96×24 rectangle with resident TMEM. The RSP is halted
throughout the range. The color and depth planes begin at physical
`0x3c8020` and `0x4c0020` and the depth clear stays intact.

From warmed cached assembly, the CPU makes one observation per 384 or
768 Count at the same instruction address. It either consumes a
register value, reads DPC_STATUS, or issues an uncached LHU. The LHU
reads outside the draw at `0x3c99e0`, in a 2 KiB page touched by the
draw, or at either congruent guard `0x5c99e0` or `0x7c99e0`. All three
hold the same value and are checked before and after. The offsets
describe physical placement without assuming a device or bank decode.

Each observer runs independently with either terminal DPC_CURRENT
or raw MI.DP as its endpoint, with ordinary Count pacing and no
sample stores in the timed loop. The 320-wide VI remains programmed
with a passing vertical window. Two reciprocal visits cross H_START
zero and open at observed half-lines 194 and 426. Only phase-matched
pairs contribute signed contrasts. The ROM checks render and device
guards, the observed launch, and the calibrated signed contention
of each observer against its register sham. NZC1 and NZC2 also
require a common launch across the observers and compare the same-page
read directly to each remote read by H_START, period and endpoint.
For each visit all three guard reads must admit one common time
inside the observed register-sham bracket. Subtracting their
allowed delays cancels that shared time. The same-page penalty
must remain positive even when the individual delay bands overlap.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nzc1.z64 1510 00000013
python3 -B tools/check_rdp_no_z_contention.py --check nzc1.raw
```

#### NZC2 same-region guard pages

Select **No-Z RDRAM pages** in #1510's C-up options or use
`RUN 1510 00000014` followed by `RAW 1510`. NZC2 uses the NZC1
mapped draw bytes, surfaces, TMEM primer, warmed CPU sampler, and
END gate. It runs at half-line 194 with a 384-Count cadence, crossing
settled H_START zero and open in both visit orders.

Two extra guards use the same 2 KiB page offset `0x1e0` as the
original color-page guard at `0x3c99e0`. The preceding page guard
is at `0x3c91e0` and the farther guard is at `0x3d41e0`, 21 pages
above the original. Both are in the same 2 MiB address region
as the color plane, on pages outside the triangles' footprint.
The primer initializes them to the background value. The CPU
checks both guard halfwords before and after every visit. The
`+2 MiB` and `+4 MiB` guards, DPC_STATUS and register sham are
included at the same aperture, with separate terminal CURRENT
and raw MI.DP visits. The comparisons describe address placement
without assigning an RDRAM device or bank decode.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nzc2.z64 1510 00000014
python3 -B tools/check_rdp_no_z_contention.py --check nzc2.raw
```

#### NZC3 uncached read width during no-Z drawing

Select **No-Z read width** in #1510's C-up options, or send
`RUN 1510 00000015` followed by `RAW 1510`. NZC3 uses the 96-draw
mapped RGBA16 opcode 0E list, fixed color/depth surfaces, TMEM
primer, and half-line 194 launch from NZC1 and NZC2. Both visit
orders cross settled H_START zero and open at 384-Count spacing.

In each data arm the same aligned address supplies either LHU or LW.
The warmed sampler uses the same destination register and dependent
instruction for both loads. The original same-color-page guard
`0x3c99e0`, the preceding page in the same 2 MiB region `0x3c91e0`,
and the +2 MiB guard `0x5c99e0` each have both widths and a matched
register sham. The recorded words and halfwords verify the selected
width. Both guard halfwords survive every trial.

Independent visits time terminal CURRENT and raw MI.DP. The
no-draw control offers an empty mapped range at the same beam gate
and runs exactly 64 slots at the same cadence. Its endpoint slot
counts iterations in a register. The guest verifies no pending
range, fetch, command or TMEM work and a clear raw MI.DP after the
aperture. The empty offer's PIPE_BUSY latch remains visible in
the raw status. The packet retains the realized
sample count and first and last load brackets for all three endpoints.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nzc3.z64 1510 00000015
python3 -B tools/check_rdp_no_z_contention.py --check nzc3.raw
```

### CRP1 cached CPU pressure during mapped raster service

Select **Cached CPU pressure** in #1510's C-up options, or send
`RUN 1510 00000016` then `RAW 1510`. CRP1 submits one mapped END
at the half-line 192 gate with visible 320-wide scanout and the RSP
halted. The generated lists use resident RGBA16 texture data. They
contain sixteen 224-row opcode 0E draws with 96-pixel rectangular or
108-pixel tapered geometry, a byte-sized NOP equivalent of the
rectangular list, or sixty-four 20×20 interpenetrating opcode 0F draws.
Each list ends in FullSync. Color is at `0x508000` and depth at
`0x730000`.

The same warmed CPU sampler calls a small cache target, issues a cached
load and stores the slot ordinal in every work slot. Identical
callee lines alias at 16 KiB, and identical data lines alias at 8 KiB.
The resident, I-conflict, clean D-conflict, dirty D-conflict and mixed
arms select addresses and a store destination. The sampler, ordinary
stack, store sink and observation lines are disjoint from the timed
demand indices. The two stream placements start at `0x420000` and
`0x620000`, keeping the low address bits fixed. The packet records
the physical addresses of both placements.

Work slots use programmed 48 or 64 Count spacing. Each block stops
issuing new work ahead of the 1,536 Count cursor/MI cut, so slower accesses
can reduce the number of completed transfers. The packet retains
completed and skipped slots, late openings, first and last access
brackets, maximum access duration, and raw tags and backing ordinals
before and after the final writeback. There are two reciprocal visit
orders. Each mode uses the same observer reads at the same programmed
cuts. Only selected early and later samples retain the additional beam,
END and STATUS echo. No RI reads occur inside the timed loop.

The decoder reports signed cursor and endpoint differences against the
same visit's resident arm. It marks whether the observed ages intersect
and preserves each CPU and DPC/RCP timing bracket. The ROM checks the cache
and render witnesses, quiet SP/AI/PI/SI, accepted range, raw DP completion
and acknowledgement. Timing differences remain raw measurements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 crp1.z64 1510 00000016
python3 -B tools/check_rdp_cache_pressure.py --require-complete cold-a/raw.bin cold-b/raw.bin
python3 -B tools/check_rdp_cache_pressure.py --json cold-a/raw.bin cold-b/raw.bin
```

### CRP2 crossed CPU rows during mapped raster service

Default #1597 uses Single A, Crossed A and their shared resident
control. `RUN 1597 00000001` repeats all four
placements with individual resident and clean-load controls in
opposite visit orders, using the CRP1 rectangular draw and its
equal-length NOP list. Each list has one mapped END and a final
FullSync. `RAW 1597` exports the samples.

| Placement | First physical line | Second physical line |
| --- | --- | --- |
| Single A | `0x422800` | `0x424800` |
| Single B | `0x622800` | `0x624800` |
| Crossed A | `0x422800` | `0x624800` |
| Crossed B | `0x622800` | `0x424800` |

The four lines share a D-cache index and a 2 KiB page offset.
The single-bank visits alternate pages within one region. The
crossed visits alternate regions using the same four addresses.
The same-value store witness records RI bank
bits for each address before any measured visit. Color, depth,
and visible 320-wide scanout stay at `0x508000`, `0x730000`,
and `0x560000`. SP stays halted.

Before each CRP2 visit, the fixture stops scanout and checks for refresh
row group 4 on all four addressed devices during the low RI BANK phase.
It observes the following rising edge and waits 512 Count before
re-enabling VI. The wait, enable stamp and control write fit in one
instruction-cache line warmed by the wait itself. The ROM checks that the
enable stamp is within six Count of the deadline. Automatic refresh stays
enabled. Version 2 packets retain the rising edge's closing stamp, the
re-enable stamp and the first observed subsequent BANK edge. The measured
launch follows the VI line-192 anchor.

The sampler reuses DFC1's fixed layout and counts 1,024 loads
at a 48-Count cadence. Each run warms the same call target,
starts with the second D tag resident, and confirms the last
I and D tags and all four backing lines after the aperture.
The fixed train runs overdue loads and counts them as late.
It exports the first and last access brackets, the sum of
all brackets, and the number of late slots. No DPC, MI, VI
or RI accesses occur during the train.

The first post-train snapshot opens at +65,536 Count from the END
close. CRP2 and CRP3 take the snapshot and subsequent CURRENT and MI
polls inside the same fixed scratch image as the load train. The
successful midpoint gate stamp and CURRENT read use one warmed
I-cache line. The MI read follows with its own stamps. The observer
keeps the terminal and interrupt brackets in registers until both
events arrive or the wait expires. The caller copies the packet
from scratch after those observations. The NOP list may already
have completed by the first read, in which case the END issue
supplies the lower bound. The decoder retains unmatched apertures
and the actual RI words. For the wide list the ROM scores the
intermediate cursor and absolute event bands, and grades
crossed-minus-single effects after subtracting the corresponding
resident control.

The NEC data sheet specifies 22 and 30 Rambus clocks for clean
and dirty row-miss retry spacing at the stated minimum device
settings. The CPU load interval and the DP displacement in
CRP2 measure two different effects on the console Count axis.
[NEC µPD488170L §8.2 and p. 299](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 crp2.z64 1597 1
python3 -B tools/check_rdp_crossed_pressure.py --check --rows cold-a/mailbox.bin cold-b/mailbox.bin
```

### CRP3 dirty refill pairs during mapped raster service

Default #2443 runs resident, clean alternating and dirty alternating
loads in Single A. `RUN 2443 00000001` repeats the three controls at all
four [CRP2 placements](#crp2-crossed-cpu-rows-during-mapped-raster-service)
in both visit orders. `RAW 2443` exports the samples. The wide list,
color, depth, visible NTSC scanout and halted SP follow CRP2.

All arms run 1,024 load/store slots at a 96-Count cadence. A warm cached
store to a disjoint scratch line serves as the sham. The dirty arm
targets the just-loaded line at the same store PC and starts with a
pre-dirtied opposite tag, so every conflicting load replaces a dirty
line. The sampler reads the last cached store value and discards that
line with Hit Invalidate after closing the final access bracket. This
keeps a final cleanup writeback out of the raster timing. The raw packet
retains initial and final tags, backing words, work and late slots, the
sum of CPU access brackets, and separate terminal CURRENT and MI.DP
brackets.

The VR4300 moves a dirty victim into its write buffer during cache-line
replacement. The cache tag readback and the backing-word witnesses serve
different purposes. The tag identifies the resident line, and the words
verify that its predecessors were written back. The NEC device timing
tables describe row-miss retries in Rambus clocks. The raster delay here
includes the RDP's response to the competing requests on the console Count
axis. [VR4300 User's Manual §§5.4.8, 11.3.1–2 and CACHE](https://hack64.net/docs/VR43XX.pdf) ·
[NEC µPD488170L §8.2 and p. 299](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 crp3.z64 2443 1
python3 -B tools/check_rdp_crossed_pressure.py --check --rows cold-a/mailbox.bin cold-b/mailbox.bin
```

### VPR1 mixed cache pressure across vertical blank

Select **rdp.cache-pressure-vertical-edge** on demand or send
`RUN 1555` followed by `RAW 1555`. VPR1 uses four of CRP1's 96×224
opcode 0E draws and puts a PipeSync between their commands. The
generated list has one END offer and ends in FullSync. It uses
resident RGBA16 texture, no depth access, the same command and color
addresses as CRP1, and a halted SP. The VI window stays fixed at
`H_START=0x006c02ec` and `V_START=0x002501ff`. The two launch
gates start at halflines 192 and 436.

Each arm completes 512 groups, starting at +20,480 Count from the
END bracket close and using a 192-Count group period. The resident
control calls a warm stub, loads three warm data lines, and stores to
a disjoint sink. The mixed arms alternate identical instruction stubs
at 16 KiB cache aliases and three data lines at 8 KiB aliases. The
dirty arm stores to the first of the three loaded lines, giving it
one dirty victim on the next visit to that index. The clean arm uses
the same sink as the resident control. All arms keep the same sampler
and demand instruction addresses. The packet retains completed groups,
late openings, raw cache tags and the two backing ordinals.

A light CURRENT read every four groups sharpens its in-burst endpoint.
Common full cuts retain the beam, CURRENT, STATUS and raw MI, followed
by a resident wait that brackets terminal CURRENT and raw MI.DP
separately. The burst must end before the last-clear raw MI cut. The
guest also checks the associated command bytes, render footprint,
color and depth guards, completed demand sequence and DP acknowledgement.

The decoder keeps each measured launch aperture and reports late-minus-early
and pressure-minus-control bounds within reciprocal visits. The interaction
uses all four arms' common launch aperture. The late beam cuts bracket the
programmed vertical edge with the VI mode unchanged.

The in-ROM score requires a common launch aperture across the visit.
Each raw MI.DP age uses the last clear poll's opening, the first set
poll's return and both END-offer stamps. The age bracket may span at
most 288 Count, comprising one 256-Count poll interval and 32 Count
for observation and offer uncertainty. CURRENT has its own bracket.
[N64 RCP register definitions, `MI_INTR_REG`](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The score intersects each late-minus-early bracket with its reference
and requires one feasible resident delta to satisfy the clean and
dirty interactions jointly. #1575 uses resident and mixed-dirty only.
The decoder's `score` section exposes raw endpoints, reference endpoints
and intersections on a pass or a miss. The representative is the lower
endpoint of an overlap, or the nearest observed endpoint when disjoint.
A result at −7,950 can represent an entire bracket touching the reference.
The compact result keeps the selected check's representative and bounds.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vpr1.z64 1555
python3 -B tools/check_rdp_pressure_vertical.py cold-a/mailbox.bin --check --rows
```

[Console qualification](qualification/rdp-raster.md#vpr1-mixed-cache-pressure-across-vertical-blank)

### SCA1 sustained RSP DMA with CPU and raster traffic

Select **Sustained RSP with CPU and raster** in #1510's C-up options, or
send `RUN 1510 00000020` followed by `RAW 1510`. SCA1 starts CRP1's
generated 64-draw resident-texture 0F list at half-line 192 plus 576
Count and releases the RSP at plus 1,152 Count. Both gates are relative
to the observed beam edge. The NTSC VI uses 320-wide visible RGBA16
scanout. The parked arm writes an empty END at the same gate. Command
bytes at `0x500000`, color at `0x508000`, depth at `0x730000`,
texture at `0x555000` and VI origin at `0x560000` stay fixed.

The original RSP worker runs from IMEM `0x500`. Each of 64 groups
offers one 320-byte read into DMEM `0x400` and two pairs of 8- and
176-byte writes from DMEM `0x200`. Each offer uses the same fixed
instruction runway and a BUSY wait. Incoming sources start at
`0x460000` with a 512-byte stride. Outgoing writes start at
`0x470000` with a 256-byte stride. The warm CPU and parked DP arm
also has a local control that executes the same resident schedule with
DMA disabled. The final SP cursor, every written word and its adjacent
guards, the incoming source tags and the final DMEM contents are checked.

The warmed CPU body chases eight cached dependent loads per iteration.
It alternates physical `0x422800` and `0x422810` in the warm arm, or
`0x422800` and the same-index `0x424800` in the refill arms. The same
store instruction writes to a resident sink at `0x422a00` or dirties
the just-read alias once per eight loads in the dirty arm. Cause.IP2
with only MI.SP unmasked brackets the same 320-slot RSP completion
and stops the CPU loop. CPU interrupt entry stays disabled. Cache tags,
backing ordinals, raw MI bits, display state and endpoint RI samples
are retained.

Two reciprocal orders repeat each combination. DPC CURRENT at RSP
completion gives progress at the actual SP cut. Separate visits then
bracket terminal CURRENT and raw MI.DP. When the first endpoint poll
already sees completion, it supplies an upper bound measured from END.
The decoder keeps the raw stamps, counts CPU loads, and reports signed
live-minus-parked, refill-minus-warm and interaction intervals for
intersecting END and SP release apertures. Render hashes, all backing
and device guards, and fresh interrupt acknowledgement are checked.
Timing intervals are reported without a pass band.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sca1.z64 1510 00000020
python3 -B tools/check_rdp_sustained_rsp.py --check cold-a/mailbox.bin
```

### SDC1 sustained SP descriptor contention

Select **Sustained SP descriptors** in #1510's C-up options, or
send `RUN 1510 00000021` followed by `RAW 1510`. SDC1 keeps
SCA1's cached CPU worker, empty mapped END and RSP release gates,
visible NTSC RGBA16 beam, cache indices and sink store. DPC remains
parked throughout. The eight-load CPU body uses either its two
resident lines or the dependent same-index clean-miss pair.

The RSP runs 64 groups in each reciprocal visit. Groups issue
320-byte incoming reads, 8-byte outgoing writes, 176-byte outgoing
writes, or two serial 88-byte outgoing writes. The incoming stream
starts at `0x460000` with a 512-byte stride. All outgoing streams
start at `0x470000` with a 256-byte stride. Single and split writes
publish the same 176 bytes, use the same destination rows, and stay
inside each 2 KiB page. The split waits for each 88-byte descriptor
to drain, so it changes the descriptor and BUSY episode counts
together.

The two descriptor slots share fixed IMEM PCs and programming
spacing. Inactive slots replace the address and length writes with
NOPs while retaining the fixed runway and BUSY poll. The local arm
uses two inactive slots. Every profile crosses warm and clean CPU
work. The guest checks the source, destination, DMEM, unwritten
skirts, final SP and DPC registers, CPU tags, sink, scanout, RI and
fresh SP acknowledgement. The packet preserves both launch
brackets, the first positive and last negative SP-interrupt stamps,
and CPU progress. Timing stays diagnostic.

The decoder gives each profile's absolute SP completion window, the
clean-minus-warm change, and its difference relative to the local
loop. The split-minus-single and corresponding CPU interaction
require overlapping END and release brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdc1.z64 1510 00000021
python3 -B tools/check_rsp_descriptor_contention.py --check cold-a/mailbox.bin
```

See [the direct-console qualification](qualification/rdp-raster.md#sdc1-sustained-sp-descriptor-contention)
for the phase-matched comparisons and captured packets.

### SDC2 SP write parcel drain

Select **SP write parcel drain** in #1510's C-up options, or send
`RUN 1510 00000024` followed by `RAW 1510`. SDC2 repeats the
SDC1 parked-DPC matrix with H_START closed and visible. It adds
single 88-, 128- and 136-byte outgoing descriptors. These use the
first offer slot, with the second offer inert and both BUSY poll
slots present. Each visit uses the same 64 groups, 256-byte write
stride, cached eight-load CPU worker, scanout geometry and END and
SP release gates.

The serial and queued 88+88 treatments write the same 176 destination
bytes per group. The queued worker submits the successor five RSP
instruction slots after the first WR_LEN, samples DMA_FULL in the
following slot and uses the original final BUSY poll. An inert
one-wait worker uses the same timing and FULL sample. The RSP sums
FULL observations in a register and publishes the count after all
groups. Ordinary visits retain the SDC1 local checksum. The scope
also verifies the settled backing words, unwritten skirts, cache
tags, device state and SP acknowledgement.

The packet records SP completion and CPU progress independently.
The decoder retains signed comparisons at intersecting actual END
and release brackets, including queued minus serial with the
one-wait and two-wait local costs removed. The completion bracket
includes the resident program's execution through BREAK. The
settled backing guard confirms the transferred bytes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdc2.z64 1510 00000024
python3 -B tools/check_rsp_descriptor_contention.py --check cold-a/mailbox.bin
```

See [the direct-console qualification](qualification/rdp-raster.md#sdc2-sp-write-parcel-drain)
for the raw captures and signed comparisons.

### TPD1 triangle startup, sustained service and drain

Select **Triangle startup/drain** in #1510's C-up options, or send
`RUN 1510 00000017` followed by `RAW 1510`. TPD1 uses CRP1's fixed
primer, 320-pixel pitch, RGBA16 scanout, mapped command address and
separate color and Z planes. SP stays halted. Each visit submits a
single END after the half-line 192 edge and finishes with one FullSync.

The main series offers 1, 2, 4, 8 and 16 wide or tapered opcode 0E
triangles, or 20×20 interpenetrating opcode 0F triangles. The 0F series
also includes 64. Every list has an eight-byte slot between draws.
The paired lists fill those slots with either NOPs or PipeSyncs, keeping
triangle words and addresses fixed. The repeated 0F draws use descending
depths with an identical prefix at each length. A disjoint grid verifies
each far-cleared tile separately, and a mixed control seeds alternating
four-pixel groups with near depth on that grid. The RGBA16 pitch is
320 and the tile starts and widths are multiples of four pixels.

The other arms cover aligned 40×10 and 16×25 rectangles at the same
400-pixel area, a 20×20 parallelogram with four pixels of slope per
row, reciprocal wide/taper order on disjoint footprints, and FullSync
with zero or sixteen triangles' worth of NOPs. Each render checks
whole-plane color and depth hashes, the expected changed pixels and
the adjoining guards. The depth arms also check the exact written
depth and the seeded near words that should survive.

A warmed fixed-address sampler runs independent CURRENT and raw MI.DP
visits at the same 96-Count cadence. CURRENT records the first qword,
half and end of the first triangle, a midpoint draw boundary, the
FullSync address and terminal CURRENT. Passages through several
boundaries in one sample share that raw bracket. The packet includes
the observed opening beam and the beam sampled immediately after each
endpoint. RI is sampled outside the timed body. CPU, renderer and
observer pairs keep their actual signed intervals. The guest scores
the functional and aperture checks and retains timing for comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tpd1.z64 1510 00000017
python3 -B tools/check_rdp_triangle_pipeline.py --require-complete cold-a/raw.bin cold-b/raw.bin
python3 -B tools/check_rdp_triangle_pipeline.py --json cold-a/raw.bin cold-b/raw.bin
```

### IFR1 isolated CPU fills during mapped raster service

Select **Isolated CPU fills** in #1510's C-up options, or send
`RUN 1510 00000018` followed by `RAW 1510`. IFR1 reuses the CRP1
primer, 16-draw 96×224 opcode 0E list and byte-sized NOP control,
color/depth and scan planes, and the visible half-line 192 END gate.
The RSP remains halted. The same 32-byte return stub and dependent
cached LW sequence execute in every work slot. The cache-resident,
I-miss, clean D-miss and dirty D-replacement arms differ in the
tag and dirty preparation. The measured demand addresses and
instruction PCs stay fixed within each comparison.

Single requests open around +49,152, +49,176 and +98,304 Count.
The short follow-up demands the adjacent I and D lines with a
12-Count gate measured from the first return. The sparse arm issues
32 adjacent-line demands on a fixed 8,192-Count schedule. Each arm
executes its planned request count even after terminal CURRENT or
raw MI.DP. The sampler records the actual gate, opening and return
and retains every slot in resident scratch. It checks the pre/post
I and D tags and dirty donor backing after the observation window.

The CPU stream bases are physical `0x420000` and `0x620000`.
The D demand starts at base +`0x2800` and its same-index incumbent
is another `0x2000` higher. The I-match alias is `0x4000` above the
I target. This describes the address crossing independent of any
device mapping. Both placements and video workloads use reciprocal
visit order.

CURRENT, raw MI.DP and beam reads are outside the CPU demand
brackets. Fixed observations precede the first request and
follow the last scheduled request. The sparse arm also brackets one
VI_CURRENT read 256 Count before each demand gate. Later terminal CURRENT and raw
MI.DP are bracketed separately at 128-Count cadence for the live
draw. The NOP controls preserve their early endpoint observations
and run with the same subsequent CPU work. RI reads are outside
the timed sampler. The guest scores cache, payload, completion,
launch and device witnesses. The decoder reports CPU latency
distributions, signed hit-relative timings and signed RDP
differences, with the actual phase intersection for each pair.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ifr1.z64 1510 00000018
python3 -B tools/check_rdp_isolated_fill.py --require-complete cold-a/raw.bin cold-b/raw.bin
python3 -B tools/check_rdp_isolated_fill.py --json cold-a/raw.bin cold-b/raw.bin
```

### TEB1 terminal END phase after long draws

Select **Terminal END phase** under #1510 or run
`RUN 1510 00000019` followed by `RAW 1510`. TEB1 holds the RSP
halted and uses visible NTSC RGBA16 scanout. The CRP1 primer leaves a
generated RGBA16 texture resident in TMEM and sets
`EF882C3F 005041C8` with pitch 320. The sampler offers one contiguous
mapped range at the measured half-line 192 edge plus 576 Count.

A NOP prefix crosses two 2 KiB boundaries before two disjoint 96×224
0E draws and a 64×40 draw. Ten NOPs and FullSync follow. The draw
starts are END minus 568, 408 and 248 bytes. The six base END
offsets are `0x640`, `0x648`, `0x650`, `0x6e0`, `0x6e8` and
`0x6f0` in the final RDRAM page. An extra-tail-NOP arm keeps START
and the draw addresses fixed and moves END eight bytes. Several
of these END addresses coincide with another base arm, giving
comparisons at fixed END as well as fixed draw addresses.

The cached sampler polls CURRENT and brackets DPC STATUS at the same
128-Count cadence in the cursor visits. It records changes of CURRENT,
the last aperture on each old plateau, and the first on the next.
First and last status reads are preserved along with the bitwise
intersection and union of observed status words for each closed
plateau. This retains status changes during a stationary cursor
without adding trace writes during steady polling. Separate raw-MI.DP
visits use the same launch and clock schedule. The host decoder keeps
terminal CURRENT, the raw interrupt, the last nonterminal cursor, and
the signed intervals between matched visits.

The guest checks accepted END, monotone in-range CURRENT, the fresh
IRQ and ACK, quiet device state, full surface witnesses, and equal
command and draw data across the appropriate arms. The reciprocal
orders keep initial and repeated visits, with actual Count and beam
apertures retained. Exact cursor plateaus and timing differences
are observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 teb1.z64 1510 00000019
python3 -B tools/check_rdp_terminal_burst.py --require-complete cold-a.bin cold-b.bin
python3 -B tools/check_rdp_terminal_burst.py --json cold-a.bin cold-b.bin
```

### SZS1 short sloping depth service

Select **Short depth slopes** under #1510 or run
`RUN 1510 0000001A` followed by `RAW 1510`. The SZS1 profile uses the
TPD1 texture primer, pitch-320 split color and Z images,
`EF882C3F 00442478` and visible NTSC scanout. The warmed TPD1
observer offers the entire mapped list at the measured half-line
192 edge plus 576 Count, with SP halted. Its independent CURRENT
and raw-MI.DP visits use the same launch and polling schedule.
The triangles form one contiguous draw list ending in FullSync.

The matrix repeats a 4×6 taper, a matched-height rectangle and an
8×9 taper 1, 8 and 32 times. At 32 draws it also includes a
one-pixel rectangle, a reciprocal major edge, 4×9, 12×9 and 12×16
tapers, and the 8×9 taper shifted by one or four pixels. The 8×9
control crosses a passing Z ramp with equal-depth repeats, a near
clear that rejects the entire ramp, disjoint tiles, and a Z image
at the original address plus `0x800`. A fully covered equal-depth
rectangle has a separate first-pass color check.

The packet records the authored slope and start X, a painted-pixel
mask for each row of the tile, and the number of touched 8-byte
color words in the settled image. A full word has four rendered
RGBA16 pixels.
Disjoint tiles verify the same local masks and report their
combined word count. The first draw uses a red shade and later
draws use a green shade across the depth treatments. This provides
a settled color witness for later equal-depth edge writes. The
guest also verifies depth, guards, command and surface data,
device state, terminal CURRENT and the fresh IRQ and ACK.

The host keeps the actual beam and read brackets, signed endpoint
differences for the matched contrasts, and early draw milestones.
The shortest lists can finish before the first poll. Their
records bound arrival above by that first read. The 1/8/32 series
and depth contrasts retain signed timing measurements as observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 szs1.z64 1510 0000001A
python3 -B tools/check_rdp_short_depth.py --require-complete cold-a.bin cold-b.bin
python3 -B tools/check_rdp_short_depth.py --json cold-a.bin cold-b.bin
```

### DSW1 aligned depth span widths

Select **Depth span widths** under #1510, or run
`RUN 1510 0000001C` followed by `RAW 1510`. DSW1 uses SZS1's
`EF882C3F 00442478`, resident texture primer, split pitch-320
planes and visible half-line 192 plus 576 Count gate. The SP
stays halted. Every list has sixteen generated 0F draws and one
terminal FullSync. The same warmed TPD1 sampler measures terminal
CURRENT and raw MI.DP in independent reciprocal visits.

The rectangular sweep covers 3, 4, 5, 6 and 8 aligned RGBA16
qwords per row at nine rows. It pairs a passing depth ramp with
the same command bytes over a near clear that rejects every draw.
Each width uses the original placement, both planes shifted by
`0x800`, and Z alone shifted by `0x800`. The five-qword case
adds color alone shifted by `0x800` and an equal-depth ramp
control at the original placement. The command arena, scanout
image and texture origin stay fixed. These addresses identify
physical page placements without assigning a memory bank.

The 16-pixel taper has a passing-depth visit and one with
alternating far and near rows. Its passing mask establishes the
covered words for each mixed row. The order holdout uses sixteen
disjoint tiles. Eight have three aligned words per row and eight
have four. One list issues the two groups in blocks. The other
alternates them in the same per-group order. The logical-order
triangle hash confirms the same command multiset and both lists
retain the same final color and depth.

Raw records include the command hashes, color and depth
fingerprints, per-tile settled masks, Count launch and read
apertures, early CURRENT milestones and the raw IRQ and ACK.
The decoder reports submitted span counts separately from
settled word and span witnesses. It retains signed contrasts
within matching launches, including the four-placement
interaction at five qwords and the early and terminal cuts
of the order pair.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsw1.z64 1510 0000001c
python3 -B tools/check_rdp_depth_width.py --require-complete cold-a.bin cold-b.bin
python3 -B tools/check_rdp_depth_width.py --json cold-a.bin cold-b.bin
```

### DFC1 dense CPU fills with settled scanout

Select **Dense CPU fills** in #1510's C-up menu, or send
`RUN 1510 0000001B` followed by `RAW 1510`. DFC1 uses CRP1's
mapped 96×224 0E list and its equal-byte NOP list, with SP halted.
The texture, color, depth and scanout addresses are identical in
the two lists. Both use the half-line 192 END gate. A fresh VI
setup for every visit crosses visible and closed H_START while
keeping the NTSC beam, origin, width, scales and vertical window.

Each visit makes 64 requests at planned 48- or 64-Count spacing.
The sampler issues every request in order, including requests whose
planned aperture has passed. It starts the train 128 Count after the
closing END stamp. The resident, I-miss, clean D-miss and dirty D-miss
arms reuse CRP1's alternating same-index targets from physical
`0x420000`. The I aliases are separated by `0x4000`. The D targets
are at `0x422800` and `0x424800`. Warm instruction lines, live
timing state and trace stores occupy disjoint cache indices from the
demanded lines. Each bracket includes the return stub, cached LW and
the store to either the resident sink or the just-loaded dirty line.

The full trace keeps each opening and close in warmed D-cache and
publishes the packet after the train. I-miss visits also have a
same-layout observer control that replaces the two post-close trace
stores with NOPs. Both observers keep aggregate access time, peak
latency, first and last brackets, and the first, last and number of
opens at least one full cadence late. A late gate is retained as a
measurement. The decoder provides the opening gaps, phase intervals,
latency distributions and signed contrasts. Post-train CURRENT and
raw MI.DP have independent brackets. RI is read outside the sampler.

The guest checks exact work, loaded values, pre/post tags, dirty
backing and untouched words, accepted END, settled CURRENT, fresh
IRQ/ACK, and paired surface hashes and guards. Timing remains raw.
CRP1's fixed-duration blocks and IFR1's sparse requests remain
available under their original profiles.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dfc1.z64 1510 0000001B
python3 -B tools/check_rdp_dense_fill.py --require-complete cold-a.bin cold-b.bin
python3 -B tools/check_rdp_dense_fill.py --json cold-a.bin cold-b.bin
```

#### Quiet primitive, span and pixel costs

`RUN 1437 00000016` selects **Span and pixel costs** (SPX1).
The console clears an empty VI field and stops VI, halts SP and
keeps AI, PI and SI idle. It initializes color and Z, loads constant
TMEM before the timed run, and offers one fixed mapped range. The
primary sampler waits in cached register-only code for Cause.IP2
with only MI.DP enabled in the MI mask and CPU delivery disabled.
Separate visits use the RDS1 sampler for terminal CURRENT and raw
MI.DP. The single-qword publication visits have their own measured
open and close and keep the seed and settled words. The measured
status/END/MI tuples use independent visits.

The baseline uses one-cycle untextured 0C at
`EF882C3F 00552000`. Four 22-qword slots per group accommodate a
single draw and padding or a split into four draws. Equal-byte
NOP visits measure the mapped range and FullSync overhead.
Four and twelve groups let the decoder compare growth independently
of the fixed costs. Shapes vary width from 1 to 128 pixels, hold
area fixed across 4×32 and 8×16, and keep the 8×16 coverage, span
count and word count fixed while splitting its rows between four
primitives. X+1 varies word alignment. The 32×16 pair at X=208
and X=220 places four of the latter draw's 16 color spans across
a 2 KiB seam with both shapes inside the scissor. The 128-pixel, X+1 and crossing
cases are held out of the additive fits.

At fixed 32×16 geometry, 0D compare-only and compare-plus-update
use the same commands. Initial depth crosses far, near, and
half-pass rows with clustered versus alternating masks. Each
group's constant Z is slightly nearer than the previous group's
so earlier writes leave later passing groups eligible. Image read
crosses depth disabled, compare-only and compare-plus-update.
The resident-texture 0E control uses the same geometry. The
64- and 128-pixel single-draw companions observe the first,
middle and last color qwords of the first span and entry to row
two, using 0E with image reads and 0F at exact mode `00442478`.
RFS1 retains the independent `00552078` first-span sweep.

The guest verifies actual coverage, unchanged words, scene hashes,
cursor acceptance, idle devices, raw interrupt and acknowledgement.
The guest scores positive Cause.IP2 interval separation for the
equal-area taller case and the far Z-update-minus-compare case.
The decoder retains signed intervals and separate primitive/span/pixel
and primitive/span/word residuals by observer and reciprocal visit.
Touched words describe color geometry. Internal fetch and raster
registers are outside this scope's observation.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spx1.z64 1437 00000016
python3 -B tools/check_rdp_span_cost.py --require-complete cold-a.bin cold-b.bin
python3 -B tools/check_rdp_span_cost.py --json cold-a.bin cold-b.bin
```

### HVR1 horizontal VI refill phase

Select **Horizontal refill phase** under #1510, or send
`RUN 1510 0000001D` followed by `RAW 1510`. HVR1 uses DFC1's
320-wide RGBA16 plane at `0x560000`, X/Y scale `0x0200/0x0400`,
vertical window `0x002501FF`, and NTSC half-line 192. It keeps SP
halted, AI empty and the DPC drained, with no commands offered.
RI refresh stays enabled. The five geometries use closed H_START,
`0x006C02EC`, `0x007C02FC`, `0x008C030C`, and `0x006C02EC`
with VI_ORIGIN at `0x560010`. Both horizontal edges move together.
Both origins read the same constant texels.

The copied, warmed sampler primes a clean cache line at `0x422800`
after the preceding line transition. It then touches `0x424800`
through KSEG1 in both arms, keeping the last deliberate CPU RDRAM read
fixed. The miss arm invalidates the target cache line before the
half-line 192 edge. The resident arm leaves that line valid. A single
shared `MFC0 Count; LW; XORI; MFC0 Count` sequence measures the
demand. Seventeen gates run from 1,160 to 1,288 Count in steps of
eight, relative to the midpoint of the observed edge bracket.
Each geometry, age and cache arm is visited in forward and reverse
order. No device reads or result writes occur inside the timed body.

HVR1 exports 340 visits with raw VI bracket reads before and after the
demand, the priming interval, actual opening/return Count, data and
cache tags, register echoes and RI/device snapshots. The guest checks
completion, apertures, data and quiet device guards. Latencies and
signed contrasts are measurements. The decoder keeps nominally paired
visits and identifies which ones intersect in measured opening phase.
Its optional 123.25-Count phase centroids describe the excess using
aperture midpoints. The individual edge brackets establish the phase
uncertainty.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hvr1.z64 1510 0000001D
python3 -B tools/check_rdp_horizontal_refill.py --check --json cold-a.json cold-a.bin
```

### HRE1 refill predecessor and horizontal end

Select **Refill row and horizontal end** under #1510, or send
`RUN 1510 0000003D` followed by `RAW 1510`. HRE1 uses HVR1's
installed sampler, VI plane, launch brackets and cache tags.
The cached demand stays at physical `0x422800`. The prior KSEG1
load reads either `0x424800` or `0x422810`. Both locations hold
the same words. The second is a distinct cache line in the
demand's 2 KiB page. The only instruction change between those
arms is the immediate offset in that uncached load. The spacing
from bracketed priming to the demand is retained in each visit.

The two primes run with a resident or invalidated target and
closed, unshifted, or +16 H_START. A separate end control keeps
the leading edge at 140 and compares ends 780 and 748. The
unshifted geometry also ends at 748, with lead 108. These
visits keep the other-page prime and the same VI_ORIGIN.

The optional five-load comparison uses the same first cold LW
and Count close. Four more loads with dependent consumes alternate targets at
`0x422800` and `0x424804`. They replace one clean cache index.
The matched tail reads `0x422804` instead of `0x424804`, keeping
the four tail loads resident after the first fill. Both tails
use the same instructions and consume the words in registers.
Their final Count and checksum are saved after the tail. The
train runs with unshifted visible and H-closed VI, using the
other-page prime.

The packet contains 400 visits in reciprocal order. The guest
checks aperture, tags, data, final train checksum and device
guards. The decoder retains raw prime and demand Count brackets,
both adjacent VI transitions, RI snapshots and the final train
stamp. It reports signed single-load and train contrasts with
their shared opening intervals.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hre1.z64 1510 0000003D
python3 -B tools/check_rdp_horizontal_refill.py --check --json cold-a.json cold-a.bin
```

### HRP1 horizontal refill train prefixes

Select **Horizontal refill train prefixes** under #1510, or send
`RUN 1510 0000003F` followed by `RAW 1510`. HRP1 keeps HRE1's
other-page uncached prime, warmed sampler, Count opening and
first cold LW at physical `0x422800`. The first close precedes
the four tail loads. All variants execute those four loads and
their dependent consumes at the same PCs. The loads alternate
between `0x422800` and `0x424800` for the prescribed prefix of
zero through four replacements, then stay on the last fetched
cache line. The words at offsets zero and four are identical
across the two lines. The two endpoints are HRE1's resident
and fully alternating tails.

The first and final Count stamps share the original HRE1 VI
edge brackets. Closed and unshifted visible H_START run at
eleven gates from +1176 through +1280 Count. A second series
at +1184, +1208, +1248, +1256, +1264 and +1272 adds a
warmed 18-slot scalar path after the first close. That path
has 16 NOPs, a branch and its delay-slot NOP. The tail
instructions and addresses remain paired across both
paths. H_START, VI origin and width, initial RI, first and
final cache tags, and the checksum and backing guards are
retained in the packet.

Each arm repeats on two consecutive fields, then the full
matrix runs in reverse order for 680 visits. The decoder
reports visible minus closed for the first load, the tail and
the full train. It also compares the prefix with zero
replacements, adjacent prefix lengths, and the delayed path.
The results retain opening and first-return intersections,
initial RI words and both absolute component times.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hrp1.z64 1510 0000003F
python3 -B tools/check_rdp_horizontal_refill.py --check --json cold-a.json cold-a.bin
```

### VFW1 VI final fetch width

Select **VI final fetch width** under #1510 or send
`RUN 1510 0000004E` followed by `RAW 1510`. VFW1 uses #1035's
NTSC RGBA16 AA0 mode, 320-pixel stride, X/Y scale `0x200/0x400`
and scanout plane at physical `0x1aed80`. The five visible
windows start at 108 and end at 716, 744, 748, 752 or 780.
The empty control keeps the same VI mode and sets H_START to zero.
Each window settles before sampling.

The HRE1 sampler primes `0x424800` through KSEG1 and invalidates
the demand line. At each gate it brackets one dependent cached LW
at `0x801ea164` targeting physical `0x422800`. Three series
around the expected trailing bursts and a late flank cover
+2600 to +2920 Count relative to the programmed line-192 gate.
The 672 visits retain actual CPU opening and return times against the
line-192 and line-194 edge brackets. Two visits per gate and window
retain both RI snapshots, and the sweep runs in reciprocal order.

The ROM checks the sampled aperture, VI geometry, device idleness,
cache tags, data and scanout plane guards. It also scores the signed
load-time difference between H_END 748 and 744. The expected difference
is +7 through +11 Count at gate +2744 and −1 through +1 Count at gate
+2864. Within each traversal, each repeat at these gates must have a
partner with equal before and after RI words and intersecting CPU
opening brackets. The ROM grades every eligible pair and reports
out-of-range differences separately from guard failures.

The closed window and H_END 752 remain controls in the captured matrix.
The decoder reports their timing contrasts alongside the other windows.
CPU return timing reflects both contention and row history, so the
address and count of VI requests remain unresolved. The sweep takes one
line per field and runs on demand.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vfw1.z64 1510 0000004E
python3 -B tools/check_rdp_horizontal_refill.py --check --json cold-a.json cold-a.bin
```

### NCC1 no-Z color and command credit

Select **No-Z color and command credit** under #1510, or send
`RUN 1510 00000022` and `RAW 1510`. NCC1 uses PTP1's generated
resident texture, RGBA16 image and `EF882C3F 00552048` mode.
A left-major, sloped 0E triangle covers 80 rows. Two consecutive
40-row successors draw into a disjoint part of the same image.
One mapped END offers all 8 KiB, including the NOP tail and final
FullSync. The reciprocal placements move one NOP between the
seven-qword lead and the tail. START, END, triangle bytes and
framebuffer addresses stay fixed across those placements.

SP stays halted. A settled VI keeps the active vertical window and
uses H_START closed or open. The warmed observer brackets the half-line
192 edge and mapped offer. At each one-shot cut it issues just one
uncached read of CURRENT or a selected aligned color word. The four
color addresses cover an early row, two sites on the same middle row,
and a late row. Every color cut has a separate CURRENT-only visit at
the same programmed age. The sweep runs without FREEZE.

A separate +576 cursor sample measures the filled frontier for each
cohort. Three CURRENT-only visits poll independent thresholds at the
frontier plus 8, 168 and 328 bytes. They retain the previous value and
both sides of the crossing bracket. These are relative cursor
observations, including any skipped qwords within a burst. The packet
also keeps separate terminal CURRENT and raw MI.DP brackets, the
settled cursor, status, IRQ acknowledgement, color and command hashes,
and refresh and beam observations. The score checks function and
capture integrity. The relative color and cursor times remain raw.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ncc1.z64 1510 00000022
python3 -B tools/check_rdp_no_z_credit.py 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#ncc1-no-z-color-and-command-credit)
for the placement contrast and signed publication windows.

### LPR1 RGBA16 LoadBlock recurrence

Select **LoadBlock recurrence** under #1510, or send
`RUN 1510 00000023` and `RAW 1510`. LPR1 keeps LPO1's
2,048-byte width-one RGBA16 LoadBlock, tile 7 at TMEM zero, and
DXT 256. All visits offer the same 16-group, 1,672-byte mapped
range through FullSync with SP halted. The range stays within one
2 KiB command page. Masked groups replace the LoadSync and
LoadBlock with two NoOps at the same addresses.

At each source, the controls issue zero real loads, or place
1, 2, 4, 8 or 16 real loads in the first groups. The spaced
four-load arm places them in groups 0, 5, 10 and 15. The
`0x1c8` source repeats the `0x1c0` comparisons with the
same generated bytes. The active vertical window stays programmed
with H_START closed. The warmed observer launches at half-line 192
with a +224 or +736 Count gate. Both reciprocal visit orders
retain the actual edge and offer brackets and raw RI snapshots.

The signed TMEM comparisons use the endpoint counter reads from
the independent sparse CURRENT visits. Terminal CURRENT and raw
MI.DP have separate observers, with their own counter and timing
records. The decoder subtracts the all-masked counter and compares
the active load time with the same-cohort single-load time
scaled by the number of real loads. It reports the spacing effect
and the difference across launch gates using their actual apertures.
The guest checks devices, command hashes, source data and settled
surface guards. LPR1 timing is observational and LPO1 retains its
original score.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lpr1.z64 1510 00000023
python3 -B tools/check_rdp_loadblock_page_offsets.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#lpr1-rgba16-loadblock-recurrence)
for the count, spacing and launch contrasts.

### LTS1 LoadSync service

Select **LoadSync service** under #1510, or send
`RUN 1510 00000025` and `RAW 1510`. LTS1 holds LPR1's mapped
command and texture addresses, offset `0x1c0`, H_START closed,
SP halted, and the +224 and +736 Count gates at half-line 192.
The full offer always contains 16 groups. A treatment enables
LoadSync alone or LoadSync plus LoadBlock in the first 1, 4 or 16
groups. Remaining groups retain both NoOps, and the all-masked
control uses NoOps throughout. The separate short offer ends with
the same FullSync immediately after group 4 and repeats all three
command treatments.

Each visit uses one of the original observers. The sparse visit
captures CURRENT at +768 and +3072 Count and supplies the sparse
DPC_TMEM delta. Separate visits bracket terminal CURRENT and
raw MI.DP. The guest checks launch apertures, backing content,
settled surfaces, device state and interrupt acknowledgement.
The decoder pairs contrasts by actual launch and uses matching
read apertures for sparse CURRENT. Its optional residual subtracts
three quarters of the sparse TMEM delta from the raw MI.DP delta.
That arithmetic uses independent visits and is an accounting
comparison of the endpoints. The packet preserves each original
counter and Count bracket.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lts1.z64 1510 00000025
python3 -B tools/check_rdp_loadblock_page_offsets.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#lts1-loadsync-service)
for the physical and emulator contrasts.

### RTF1 framebuffer-to-texture feedback

**#2839** draws two shaded RGBA16 bands into a 320-pixel-stride
framebuffer. The old surface has numbered texels at the two sampled
strips. A separate texture supplies a third numbered pattern to
TMEM. One aligned eight-by-two LoadTile replaces the middle two
rows of the six-row TMEM pattern. The surrounding four TMEM rows
remain tag witnesses. The upload uses the framebuffer stride and
starts at the selected early or late strip.

The main list keeps a fixed END and puts NoOp, PipeSync, LoadSync,
or both into the same two command slots. It moves NoOps from after
the upload to before it. The sweep records the number of NoOps and
the resulting LoadTile address. A command count gives the padding
in the list. Actual timing comes from the measured CPU windows.
[RDP synchronization and texture loads](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-04.html)
and [LoadTile stride and tile state](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro13/13-09.html).

The upload ends with LoadSync, PipeSync and a FullSync. The CPU
checks settled CURRENT, waits for the raw DP interrupt and
acknowledges it before submitting a separate synchronized COPY
to a disjoint surface. Controls also drain and acknowledge the
producer before upload, preseed its final source in RDRAM, upload
the old source, or preserve the TMEM tag by omitting the upload.
The ROM checks final source pixels, COPY placement, guards, and
each submitted list's interrupt and ACK. It scores the synchronized
results and controls. The NoOp and single-Sync feedback arms retain
their loaded texels as diagnostics.

Parameters 1 and 2 run reciprocal sweeps starting in opposite
orders. Separate visits sample source visibility with an uncached
LW, snapshot CURRENT or the TMEM counter, or bracket raw MI.DP.
The no-upload arm supplies matching counter and interrupt visits for
the untextured producer alone. Refined CPU cuts bracket the late strip
near the main list's interrupt.
The raw packet retains the beam and refresh brackets, both COPY
and producer/output texels, surface hashes and guards. Match
observations by actual END opening and refresh state. The
decoder classifies each uploaded texel as old, new, retained tag,
or other. Default checks the compact synchronized controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rtf1.z64 2839 1
python3 -B tools/check_rdp_texture_feedback.py --check raw.bin
```

### NCT1 no-Z tall successor credit

Select **No-Z tall successor credit** under #1510, or send
`RUN 1510 00000026` and `RAW 1510`. NCT1 keeps NCC1's first
160-by-80 0E triangle, mode `EF882C3F 00552048`, resident texture,
seven leading NOPs and single 8 KiB mapped offer. Each visit
runs uninterrupted with SP halted and H_START either closed
or open.

The two successor lanes start at x=160 and x=240 on row 16.
Both lanes use 80-by-40 triangles, 25-by-128 triangles, or
25-by-128 triangles sheared right by a quarter pixel per row.
The wider baseline in this scope uses the same two lanes.
A 320-by-144 surface keeps the existing color base and pitch
and reserves the extra rows in the No-Z scope's exclusive
framebuffer scratch. The settled-image guard records the
actual nonempty rows, changed pixels and covered 32-bit
color words for each draw.

The warmed sampler measures the initial frontier at +576 Count
and independently polls the frontier plus 8, 168 and 328 bytes.
Every crossing retains the target, previous and sampled CURRENT,
beam and Count brackets. Terminal CURRENT, raw MI.DP and each
late successor color word have separate visits. The decoder
reports the first-to-second and second-to-third crossing
intervals and retains one-sided color brackets when a marker
has already changed at the first cut. The full packet keeps
the settled image and command hashes and the IRQ acknowledgement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nct1.z64 1510 00000026
python3 -B tools/check_rdp_no_z_tall_credit.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#nct1-no-z-tall-successor-credit)
for per-transition timing and same-aperture shape contrasts.

### NCH1 no-Z successor horizontal phase

Select **No-Z successor phase** under #1510, or send
`RUN 1510 00000027` and `RAW 1510`. The successor triangles move
together in four-pixel steps across one 64-byte period on the 320-pixel
RGBA16 surface at `0x580000`. Both the 25- and 33-pixel widths use 128 rows
and 80 pixels between left edges. The 25-pixel same-phase references put the
left edges 96 pixels apart. The original and reversed 16-pixel phase pair
also run with H_START open. All other arms use closed H_START.

NCH1 reuses the NCT1 first draw, resident texture, render mode and single
mapped END. Independent visits capture the +576 Count frontier, then the
frontier plus 8, 168 and 328 bytes, terminal CURRENT and raw MI.DP. The
reciprocal visits retain the actual beam, Count windows, cursor and refresh
samples. The settled surface supplies the changed pixel count and the
number of distinct aligned 8-byte and 64-byte units touched per row.
These are coverage measurements from the image. The untouched pixels,
command and source guards, and IRQ ACK are also checked.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nch1.z64 1510 00000027
python3 -B tools/check_rdp_no_z_horizontal_credit.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#nch1-no-z-successor-horizontal-phase)
for signed offsets and actual footprint counts.

### SWD1 SP write drain and cursor

Select **SP write drain and cursor** under #1510, or send
`RUN 1510 00000028` and `RAW 1510`. The resident RSP worker writes
aligned 88-, 128-, 136- and 176-byte rows from DMEM to RDRAM. The
120- and 128-byte controls also move the destination by eight bytes
while leaving the DMEM source at `0x200`. All primary rows and their
88-byte successors stay inside the same 2 KiB page at `0x470000`. The
successor uses local address `0x400` and physical address `0x470200`.

The cached sampler follows a fresh VI transition at halfline 192 with
H_START closed and refresh enabled. It retains separate Count windows
for BUSY, FULL and DRAM_ADDR within each register visit, with earlier
cursor-only visits to resolve the first advance. Each backing
visit instead reads a single uncached qword, keeping both words at the
head, 16th or last position as applicable. Cause.IP2-only visits bracket
the WR_LEN offer and the queued offer. The phase controls move the first
RSP BUSY poll by zero through five scalar slots after WR_LEN, paired with
an inert offer at the same PC. The marker after the polling loop includes
its sampling cadence. Cursor, payload and marker observations do not
identify the same internal edge.

Complete packets retain both visit orders, sampled Count, beam and RI
windows, final SP state, raw MI and acknowledgement, DPC quiet checks,
and the local, backing and scanout guards.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swd1.z64 1510 00000028
python3 -B tools/check_rsp_write_drain.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#swd1-sp-write-drain-and-cursor)
for the measured cursor, backing and poll-phase results.

### NZF1 no-Z raster publication at FREEZE and thaw

Select **No-Z freeze publication** under #1510 or send
`RUN 1510 00000029` and `RAW 1510`. NZF1 reuses NCC1's seven-NOP
placement, generated three-triangle list and resident image-read texture.
Each arm offers the same mapped END at halfline 192. Closed and visible
H_START use the same scanout surface and their own four cut ages.

The warm fixed-address sampler brackets the DPC STATUS write and thaw
with Count and keeps a matched zero-command sham. During the hold it
reads six adjacent RGBA16 words in ascending address order along the
selected row, followed by one early-row and one late-row word, at
+128 and +2048 Count from the freeze write's closing stamp.
The matching CURRENT/STATUS visit reads no framebuffer words. The two
color-only visitors watch one word each on the selected row and three
rows later. They bracket the first observed word change after thaw.
The CURRENT-only visitor tracks the first observed cursor change.
A word already visible before thaw remains a one-sided result.

The raw packet retains both reciprocal visit orders, beam and RI
brackets, two held snapshots, the pre-thaw sample, and the last unchanged
and first changed samples. Settled image, list, source, guards and raw
MI.DP acknowledgement are checked. In-flight timing remains diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 nzf1.z64 1510 00000029
python3 -B tools/check_rdp_no_z_freeze.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#nzf1-no-z-raster-publication-at-freeze-and-thaw)
for the held strip and separate thaw intervals.

### SBC1 span-buffer coherency

Select **Span buffer coherency** under #1510 or send
`RUN 1510 0000002a` and `RAW 1510`. SBC1 pairs
`EF882C3F 00552048` and `EF082C3F 00552048` for resident-texture
0E draws. They differ only in the pipeline-mode bit. The short and
long trains contain 12 and 48 disjoint tiles. NOPs fill the remaining
slots so both offer the same 8 KiB mapped range once. There are no
PipeSyncs between draws.

The warmed NCC1 sampler takes independent visits for the early cursor
sample, the shared absolute CURRENT crossing, a watched RGBA16 word,
terminal CURRENT, and raw MI.DP. Both reciprocal orders retain the
actual Count and beam windows, RI samples, command and surface hashes,
and device guards. The decoder reports coherent minus multiple
primitive timing within each length. The difference between those
paired contrasts estimates the contribution of adding 36 draws. The
record retains the early cursor for each member of a comparison.

The half-alpha overlap and top-only control use the same separate
forced-blend mode. The green triangle has the same command offset in
both. The overlap adds a red triangle over the same pixels in the
preceding slot. The color hash and words are retained by mode, with
an independent settled geometry check for each variant.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbc1.z64 1510 0000002a
python3 -B tools/check_rdp_span_buffer_coherency.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#sbc1-span-buffer-coherency)
for the measured mode contrasts and overlap words.

### OVL1 overlapping blend dependencies

#1682 uses the SBC1 no-Z half-alpha blend with a red predecessor and
green successor. It compares identical coverage, a successor moved down
eight rows into the predecessor's tail, and a disjoint successor moved
another 28 pixels to the right. The aligned watched word stays at
X=30, Y=33 in the same RGBA16 image. Each pair uses the same mapped
8 KiB END offer. The closest pair has one intervening PipeSync or
equal-sized NoOp in both pipeline modes. Broader gaps move four or
24 NOPs from the tail to the space before the successor.

The calibration draws red alone, green alone, and red followed by green
after the CPU sees the first FullSync and clears MI.DP. The drained
calibration extends the original END while keeping the RDP-written
color and hidden coverage. Two other drained controls introduce a blue
CPU tag before red or after red has drained. Their watched words
distinguish early and inter-draw input. The tagged-store sweep and the
register-only control use separate visits.

For the timing sweep, VI crosses an empty vertical field. The copied
sampler aligns to NTSC half-line 192 and then disables VI fetch, waits
through a fixed beam-relative gate, and takes a rising RI BANK edge
before END. The sampler either reads the watched word, CURRENT, or raw
MI in one uncached operation, or runs the store or register-only
control. It settles on Count alone before checking terminal CURRENT,
raw MI.DP and its acknowledgement. The raw packet includes the beam,
refresh, END and observation windows, the calibrated words, and exact
settled crops with an index for each visit.

The ROM checks the image outside overlap against the isolated colors
and checks the synced and single-primitive overlap against the drained
surface. It also checks command and texture integrity and the terminal
interrupt. Unsynchronized multiple-primitive overlap and in-flight
timing stay observational. A read that skips an intermediate color
cannot identify whether the RDP forwarded data, briefly wrote it to
RDRAM, or waited for publication.

`RUN 1682` runs the compact controls and PipeSync cases.
`RUN 1682 00000001` and `RUN 1682 00000002` sweep the same treatments
in reciprocal order. Use `RAW 1682` or a mailbox ROM to save a packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ovl-forward.z64 1682 1
python3 -B tools/scope_mailbox.py select accu64.z64 ovl-reverse.z64 1682 2
```

See [the two-boot qualification](qualification/rdp-raster.md#ovl1-overlapping-blend-dependencies)
for the watched words and measured windows.

### SRA1 destination read-ahead in a blended span

#1598 uses flat no-Z RGBA16 draws with the SBC1 half-alpha blend
(`EF882C3F 005045C8`). The 48- and 96-pixel widths each draw 48 rows
at a 320-pixel pitch. The program changes the right edge in the same
command slots and offers one mapped END from the same NTSC half-line
edge. H_START is closed, SP is parked and RI refresh stays enabled.
The marked word begins at X=24 on rows 31, 32 and 33. The program
checks the adjacent word, command and depth hashes, color coverage,
the masked color hash and the outer guards after completion.

The dry draw and a draw with the replacement word preseeded before
START establish the two blended values. A settled-store control gives
the raw replacement word. A single uncached aligned SW in a separate
visit can leave the replacement blend, original blend, or unblended
replacement. The sampler brackets SW issue and return and records
the later SYNC stamp. The VR4300 can post uncached stores and executes
SYNC as a NOP. The store sweep therefore reports crossovers on the CPU
issue axis. Separate middle-row visits repeat the same SW and read the
word back to time its visibility to the CPU. A one-shot uncached LW
without a preceding store independently brackets color publication.
[VR4300 User's Manual §4.9](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=120)
and [SYNC instruction](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=524)

Terminal CURRENT and raw MI.DP have independent
observer visits and retain their last negative and first positive cuts.

The manual describes prefetching framebuffer pixels into span storage.
The patent describes storing blended results and writing them back later.
SRA1 measures CPU-visible ordering windows for the selected word. Its
decoder preserves a missing endpoint as a censored bound and retains
any additional result word or overlapping observations in the raw rows.
[N64 Programming Manual §12.2.3](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-02.html)
and [US6239810B1 memory interface 512](https://patents.google.com/patent/US6239810B1/en)

Default runs the 96-pixel middle-row controls. Select **Reciprocal
two-width row sweep** under #1598 or send `RUN 1598 00000001` for
both widths, all three rows and both visit orders. Use `RAW 1598`
for the retained raw packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sra1.z64 1598 1
python3 -B tools/check_rdp_span_read_ahead.py --check --rows cold-a/mailbox.bin cold-b/mailbox.bin
```

#### SRA2 horizontal destination sweep

Parameters 2 and 3 of #1598 hold the probe on row 32 and step through
aligned RGBA16 pairs across the 96-pixel span. They include X=24, pairs
on both sides of 8-, 16- and 32-byte boundaries, and a 48-pixel X=24
control. Six wide positions repeat with the color base eight bytes
higher, a legal Set Color Image alignment. The other geometry, the
320-pixel pitch, the half-alpha no-Z blend, and the primer stay fixed.
[Image alignment requirements](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro15/15-05.html)

Each position has dry, preseed, and settled-store controls. The sweep
uses independent uncached SW and LW visits at sparse cuts and adds
finer cuts around transitions observed on the console. A separate
visit repeats a selected SW with immediate readback. Each packet runs
the schedule twice in reciprocal order. Parameter 3 starts in reverse
order. The ROM checks both lanes, the separated early and late
endpoints, image coverage, unprobed pixels, depth, the adjacent words,
and Full Sync and ACK.

The sampler retains a bracketed RI read between the beam edge and
START, plus the post-settle RI value. It preserves separate CPU
opening, return, and post-SYNC stamps. The decoder groups bounds
by beam and refresh witnesses and preserves the result of each pixel
lane. SW timing bounds describe the CPU operation. The independent LW
cuts bound CPU-visible color publication. Neither reveals the internal
sample time or the size of a span buffer.

The raw packet includes three dry RGBA16 rectangles, one per image
layout, in row-major order. The ROM verifies every unprobed color word
against the corresponding dry reference. For a valid visit, replace
the selected pair in that rectangle with the retained final word to
reconstruct the color surface. Pixels outside the rectangle retain the
background. The packet also retains adjacent words, guard witnesses,
and full color and depth hashes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sra2.z64 1598 2
python3 -B tools/check_rdp_span_read_ahead.py --check --rows raw.bin
```

### FSL1 no-Z fixed span length

Select **No-Z fixed span length** under #1510 or send
`RUN 1510 0000002b` and `RAW 1510`. FSL1 keeps NCH1's generated
first triangle, resident texture, RGBA16 color image, and single
8 KiB mapped range. H_START stays closed. The primer uses no-Z
image-read mode `EF882C3F 00552048`.

Both successors use a vertical left major edge and a vertical right
minor edge for all 128 rows starting at y16. Their widths are 4, 8,
16 and 32 pixels, which cover 1, 2, 4 and 8 aligned 8-byte units per
span. They start 96 pixels apart, with the same x phase. Both x
positions move together in steps of four pixels through a 64-byte
period. The settled image records the actual first and exclusive end
pixel, aligned 8-byte units and aligned 64-byte units for every row
of each successor. A full image check covers both successors, the
original first triangle and the untouched background.

The warmed NCC1 sampler retains the early seed and separately brackets
CURRENT crossing the seed plus 8, 168 and 328 bytes, terminal CURRENT,
and raw MI.DP. Reciprocal visits retain the actual launch brackets,
command and color hashes, RI and device guards. The decoder keeps
signed phase contrasts within each width and signed width contrasts
at the same phase. These comparisons use a common observed seed and
intersecting launch windows.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fsl1.z64 1510 0000002b
python3 -B tools/check_rdp_fixed_span_length.py --check 1510.bin > decoded.json
```

See [the two-boot qualification](qualification/rdp-raster.md#fsl1-no-z-fixed-span-length)
for the measured per-width contrasts and matched capture archive.

### PCR1 one CPU refill against an SP parcel

Send `RUN 1510 0000002c` followed by `RAW 1510`. PCR1 uses the
SDC2 DPC park, NTSC origin, halfline-192 anchor and normal RI refresh
with an aligned 320-byte RSP-origin read. The physical source is
`0x460000`, the DMEM destination is `0x400`, and the CPU always
demands the same aligned word at `0x422800`. A clean seed at
`0x424800` replaces the tag at that index for the miss arms.
The report verifies both tags and the settled backing data.

The timed CPU sampler uses a prewarmed instruction sled with no
stack accesses. The number of NOPs selects the issue age while
the LW and its dependent instruction stay at the same addresses.
Each age has live and dry RSP workers crossed with warm and clean
CPU states, plus a clean miss with SP held halted. All visits use
a settled eight-byte cursor primer before the measured launch.
An unchanged RSP tail follows the BUSY wait and places BREAK after
the CPU demand. The guest records the last clear and first set
Cause.IP2 apertures and checks raw MI.SP and its acknowledgement.

Separate visits replace the LW data address with SP_DRAM_ADDR or
SP_DMA_BUSY, keeping the observer instruction and its Count bracket
fixed. These are public register samples. Elapsed Count and service
order comparisons use the measured release and load apertures.
The sweep runs in reciprocal order with closed H_START and repeats a
subset with visible scanout.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcr1.z64 1510 0000002c
python3 -B tools/check_sp_parcel_refill.py raw.bin --check > decoded.json
```

### PCR2 horizontal VI phase and a single SP parcel

Send `RUN 1510 0000002d` followed by `RAW 1510`, or build a cold
mailbox cartridge with the command below. PCR2 reuses the PCR1 source,
destination, cache index, launch store and dependent LW. At seven
nominal release-relative ages (+53, +61, +69, +73, +81, +89 and +97
Count), it crosses the live and dry workers with a warm hit or a clean
miss. Each reciprocal pass covers closed H_START, the normal RGBA16
window, both horizontal edges shifted by +16, a normal window with
the CPU and SP launch 32 Count later, and a second normal group.
The halfline, vertical window, framebuffer, scale and refresh remain
fixed. Use the measured brackets when comparing visits.

The five early ages have separate SP_DMA_BUSY and SP_STATUS visits
at the original LW PC. The STATUS visits replace three NOPs with a
SIG0 marker and its setup and cleanup, four RSP slots before RD_LEN.
The BUSY visits and all timed data loads use the original worker.
These reads bound public observations of the marker and BUSY. The
marker instruction is distinct from RD_LEN acceptance or first
parcel service. Post-run payload hashes, tag and backing guards,
poll counts, raw MI.SP and ACK are retained for the comparisons.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcr2.z64 1510 0000002d
python3 -B tools/check_sp_parcel_refill.py mailbox.bin --check > decoded.json
```

### SWL1 uncached LD and LW against one SP write

Select **SP write vs uncached LD and LW** under #1510, or send
`RUN 1510 0000002e` followed by `RAW 1510`. SWL1 reuses the SWD1
worker for one aligned 176-byte RSP-origin write from DMEM
`0x200` to physical `0x470000`. The dry worker substitutes a NOP
at WR_LEN. H_START stays closed, the halfline anchor is 192, and
mapped DPC is parked. The sweep visits nominal +40, +48, +54, +60,
+68 and +88 Count in reciprocal order.

The warmed sampler changes one instruction at `0x801ea158`
between LD, LW and register-only ORI. The opening Count, branch
and closing Count in its delay slot keep their original SWD1
addresses. Both instruction lines are prewarmed before release.
LD uses the final aligned destination qword at physical `0x4700a8`
or disjoint `0x470200` in the same 2 KiB row. LW uses the high
word at the same address. The register control issues no memory
request. The packet stores raw returned words, opening and closing
Count, both RI snapshots, beam and release brackets, and settled
destination, untouched data, SP cursor, MI and ACK guards.

Independent visits bracket WR_LEN with RSP markers and report an
early BUSY-poll completion marker before the common BREAK tail.
Timed CPU load visits keep the common worker tail and do not poll
during the measured aperture. A load can span the independently
observed offer and still return old data. The markers and CPU
bracket leave its precise bus grant and the source of any SP delay
open.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swl1.z64 1510 0000002e
python3 -B tools/check_rsp_write_drain.py mailbox.bin --check > decoded.json
```

### PCR3 SP parcel length and VI launch phase

Select **SP parcel length and VI phase** under #1510, or send
`RUN 1510 0000002f` followed by `RAW 1510`. PCR3 keeps the PCR2
normal RGBA16 scanout geometry and +81 Count CPU LW entry. It moves
the launch by −16 through +48 Count in steps of four relative to
the original line-192 gate. Closed H_START anchors use −16, 0, +16,
+32 and +48. The second pass reverses the order of the video groups,
gates and arms.

Each gate pairs resident CPU loads with live 128-, 256- and 320-byte
SP reads, and clean misses with dry and live 320-byte workers. The
read lengths use one aligned source at `0x460000` and local
destination `0x400`. The length immediate changes at a fixed RSP
PC. The offer, BUSY poll and BREAK instructions keep the PCR2 PCs.
The short reads verify both the transferred prefix and the untouched
DMEM suffix. Every visit retains the CPU tag, backing data, raw
Cause.IP2, MI.SP and ACK guards.

An early sampler records the five adjacent beam transitions from
182 through 190 before entering the original warm instruction sampler.
The line-192 bracket remains the launch anchor and is joined with those
five earlier brackets in the PCR3 packet. The entire sequence runs on
the same VI cadence. No extra register or memory tap runs between
release and the timed LW. Use the raw Count brackets for comparisons
and state the constant-local-period assumption if using the fitted
beam aperture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcr3.z64 1510 0000002f
python3 -B tools/check_sp_parcel_refill.py mailbox.bin --check > decoded.json
```

### PCR4 CPU refill opening at the final SP parcel

Select **sp.refill-opening-at-final-parcel** (#2412), or send
`RUN 2412` followed by `RAW 2412`. PCR4 is PCR3's fixed 320-byte
follow-up. It keeps the same warmed CPU and resident RSP programs at
their original scratch and IMEM addresses. The clean demand is
`0x422800`, its cache-index alias is `0x424800`, the SP source is
`0x460000`, and the destination starts at DMEM `0x400`. DPC
stays parked at `0x500000`. The role with no measured DMA keeps the
original pre-release primer and replaces the same RSP offer slot
with a NOP.

At line 192, the SP release uses PCR3's gates at +0, +8 and +16 Count
relative to the original release age. The same LW is reached by
starting at different slots in the original NOP sled. Each gate
sweeps nominal release-relative openings of +77 through +89 Count
in steps of two, with the actual release-write and LW brackets
retained. The closed H_START anchors use +83 at all three gates.
There are two forward and two reverse passes through the three
roles, live with a resident LW, live with a clean refill, and dry
with a clean refill. Positive SP BUSY iterations and Cause.IP2
brackets after BREAK accompany each individual LW measurement.

The additional VI sampler observes lines 134–172, ahead of the PCR3
brackets at 182–192. The decoder keeps the raw brackets and can
bound the launch relative to the beam under a constant line cadence,
a constant field cadence, or both. Signed role comparisons retain
their contributing rows, matching RI snapshots and actual aperture
overlap. Within one uninterrupted scanout series the decoder also
subtracts pairs of launch and LW timestamps on the same field clock.
This cancels the unknown absolute field origin and allows for the two
Count stamps' unknown fractional ticks. The ROM grades the
resident and closed controls independently. The +8 release gate
requires eight BUSY polls in every visible clean-refill arm.
At +16, the first NOP-sled cut, nominal opening +77,
requires fifteen polls in each order. Each required sample and
each other observed fifteen-poll sample must satisfy its deadline
band after adjustment to the nominal +83 Count opening. Each
other eight-poll sample is checked against the deadline ceiling,
with its short or long return retained in the packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcr4.z64 2412
python3 -B tools/check_sp_parcel_refill.py mailbox.bin --check > decoded.json
```

### SPC2 short SP packet against one CPU refill

Default #1596 measures the two crossover cuts with a single 8-byte
incoming DMA. Send `RUN 1596 00000001` and `RAW 1596` for the full
reciprocal sweep. It crosses resident and clean CPU loads with dry,
8-byte read, 16-byte read and 8-byte write workers. The CPU demand
stays at physical `0x422800`. The two SP addresses are `0x522840`
and `0x722840`, with the same low 21 address bits. DPC is parked
at `0x500000`, H_START is closed from an empty-field preparation,
and automatic refresh stays enabled.

Default runs the eight sibling-placement visits at slots 88 and
96. The ROM requires intersecting CPU and beam apertures and
matching launch and post-run RI samples for each live/dry pair.
At 88 it checks a clean-load contrast within ±2 Count and at least one extra BUSY
poll over the live resident load. At 96 it checks +4…+10 Count
and a BUSY-count contrast within ±1. Resident loads stay within
±1 Count of their dry controls. The full sweep checks both cuts
for each placement and order. The length and placement
contrasts travel in the raw packet.

The SPC2 overlay installs the PCR1 CPU sampler at the same scratch
address. After the beam wait, the pre-release gate samples RI BANK,
then reads a displaced row and the intended row at each placement.
The packet also retains the earlier setup sample. The release,
LW and dependent consumer keep their original PCs. The RSP
length immediate and offer opcode select the packet at fixed
IMEM positions. Separate status visits sample the pre-offer
signal with the DMA offer suppressed. The signal brackets provide
an RSP-relative witness. The primary visits retain the fixed
BUSY loop, Count brackets around Cause.IP2, settled cursors,
payload, tag and raw MI.SP/ACK checks. RI samples surround the
visit, outside the active DMA.

The decoder keeps CPU live-minus-dry, SP clean-minus-resident and
remote-minus-sibling contrasts separately. It marks whether the
measured CPU opening and beam-relative release apertures intersect
and includes the setup, launch and post-run RI values. Compare measured openings
within a visit before combining phase limits across boots. A
BUSY loop count resolves a change in the worker's progress even
when the two CP0 interrupt brackets intersect.

The NEC transaction table gives a two-channel-clock gap after a
memory read and a four-clock gap after a memory write when the
next request is to the same device. It gives zero for the
different-device write case. With the documented 10/4-clock
read/write hit offsets and a four-clock octbyte, the 8-byte
read ends at +14 and the 16-byte read at +18. The read-gap
predictions are then +16 and +20. An 8-byte write ends at +8,
giving +12 for the same-device successor and +8 for the remote
successor. These are device timings in channel clocks. SPC2
compares CPU and SP observations around the crossover and
does not assign a bus issue timestamp to either endpoint.
[NEC µPD488170L timing tables, printed pp. 298–299](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0) ·
[OKI MSM5718B70 Figs. 6–8 and 15](https://dtsheet.com/doc/514665/oki-msm5718b70)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spc2.z64 1596 1
python3 -B tools/check_sp_short_packet.py mailbox.bin --check --rows --contrasts
```

#### SRC1 fixed-device clean-row crossover

`RUN 1596 00000002` keeps the SPC2 8-byte RSP-origin read at
`0x722840` and the clean CPU refill at `0x422800`. The fixed CPU LW,
SP release and RSP offer PCs are shared with SPC2. The device census
and bank-bit witnesses travel with the packet. H_START stays closed.
Every launch uses a sampled low-to-high RI bank edge. RI sampling
resumes after the worker completes.

For each requester, the last two uncached primer reads visit the
target row and its adjacent row in the same device. Reversing those
two addresses changes which row is left open. The per-device primer
order, gated final primer openings and elapsed time to SP release are
recorded. Both requests are primed warm, or exactly one is displaced.
The CPU cache starts with the same clean alias at `0x424800` in every
arm. The SP-only visit uses the register sham at the CPU load PC.
The CPU-only visit keeps the RSP resident path and annuls its offer.

Slots 88, 92, 94 and 98 bracket the SPC2 switch. Slots 40 and 140
provide wider separation. Compare the displaced solo with the warm
solo before interpreting that requester's joint timing. The decoder
reports the two signed joint-minus-solo contrasts and the paired
refresh, primer and opening apertures. At slots 92 and 94, RSP-local
word-only visits sample DMEM after the offer on their own launches.
The BUSY worker and pre-offer SIG0 witness remain separate. Publication,
poll counts and interrupt brackets bound observable progress. The
internal request service and grant order remain open.
[NEC µPD488170L clean row miss timing, printed p. 299](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

```sh
# RUN 1596 00000002
# RAW 1596
python3 -B tools/check_sp_short_row_cross.py report.bin --check --rows
```

### SWQ1 CPU admission around a queued SP write

Select **SP queued write admission** under #1510, or send
`RUN 1510 00000030` followed by `RAW 1510`. SWQ1 keeps the SWD1
RSP program and the SWL1 aligned KSEG1 LD at `0x801ea158`. The
136-byte predecessor always writes from DMEM `0x200` to physical
`0x470000`. The second offer is 8 or 16 resident RSP slots after
the first and uses 88 bytes from DMEM `0x400` to `0x470200`.
The inert second offer keeps its address programming and substitutes
a NOP for the second WR_LEN. H_START stays closed.

One LD per data visit samples the successor head at `0x470200`,
tail at `0x470250`, or the untouched qword at `0x470280` in the
same 2 KiB row. The nominal launch-relative ages run from +66 to +80
Count in two-Count steps, with two extra +72 visits per condition.
The reciprocal pass reverses the complete sequence. Raw paired
qword values, signed CPU load timing, RI, beam, release, settled
SP/payload and IRQ/ACK guards are retained.

Separate visits sample SP_DRAM_ADDR alone or BUSY/FULL/SP_DRAM_ADDR
at +68, +72 and +76. Four Cause.IP2-only visits bracket the first
and second WR_LEN slots for each gap and active/inert condition.
The second pre-marker is three RSP slots before WR_LEN, ahead of
the two address writes. These are separate observations with their
own apertures. No MMIO read accompanies a timed data load.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swq1.z64 1510 00000030
python3 -B tools/check_rsp_write_drain.py mailbox.bin --check > decoded.json
```

### SLO1 SP read after a buffered CPU store

Default #2488 compares a resident SP read against one or four KSEG1
word stores. The one-store path replaces the three leading stores
with NOPs and uses the same final SW PC. The leading stores write
their existing values to disjoint words. The last store changes the
tag. The SP reads an aligned eight-byte parcel, either the tagged
parcel or an untouched parcel on the same 2 KiB row. A CPU-sham arm
omits the tag store, and an SP-sham arm keeps the address setup and
omits RD_LEN. Scanout stops after an empty field. The two reciprocal
passes start from opposite RI BANK transitions and share the same
settle delay and row primer.

The warmed CPU path retains the release and tag issue brackets.
Separate SP visits assert an interrupt before RD_LEN, just after it,
or after BUSY clears. The CPU polls Cause.IP2 for these visits. Another
visit brackets SYNC and the dependent return of a following uncached
same-row load. Read the DMEM tag and guards after retirement. The
marker brackets and ordered read describe separate observations of
the race. [VR4300 write buffer §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[RSP DMA and alignment](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

The Default row grades the early, split and late controls on both
refresh phases. The full scope adds intervening launch positions.
At overlapping positions it retains the returned value and all
brackets for analysis. [Console qualification](qualification/rdp-raster.md#slo1-buffered-store-and-later-sp-read)

```text
RUN 2488 00000001
RAW 2488
```

```sh
python3 -B tools/check_sp_late_offer.py mailbox.bin
```

### PTP2 mixed SP and CPU pressure on populated 0E tiles

Select **Blank tile pairs with mixed SP** under #1510, or send
`RUN 1510 00000031` and `RAW 1510`. The fixed mapped list starts with
H_START open at the raw VI_CURRENT 4→6 transition, before the vertical
scanout window. Its single END covers 24 groups of 376 bytes and one
FullSync. Each group loads the same 3,200 texture bytes at DXT 103 and
draws two complementary 80×20 triangles in mode `EF882C3F/00552048`.
The list draws the twelve PTP1 tiles twice under the original clip.
Commands at `0x1b0000` and texture at `0x1b41c0` lie below 2 MiB.
The color target at `0x580000`, VI plane at `0x1fe800`, SP source at
`0x1c0040` and SP destination pages at `0x1c4000` are disjoint.

Parked SP, a local-only worker, and the same worker with DMA enabled use
the same END and HALT-write instruction addresses. The worker runs four
paced rounds of 41 slots. Independent SP_STATUS visits bracket one
sticky signal per round. Read counts and a sum of the final word of each
read, the final local buffers, and every distinct write and guard
verify the DMA stream. These visits describe cadence with the sampler
present. The cursor visits have no SP_STATUS polling.

The CPU crossover issues 256 dependent loads from one fixed LW PC at a
128-Count cadence from +1024. Warm and clean-replacement visits differ
in the resident tag at each demand index. The demand at `0x1e2000` and
its 8 KiB alias at `0x1e4000` contain the same links. The fixed sampler
records the first and last load apertures and raw initial and final
tags. Each residency is paired with parked and mixed SP.

The base visits sample CURRENT at +768, +3072, +16000, +32000, +48000,
and +60000. The CPU crossover uses the common +48000 and +60000 cuts.
Terminal CURRENT and raw MI.DP have separate visits and retain the
last negative and first positive samples. RI, DPC_TMEM, VI readbacks
and device guards are exported. The decoder keeps signed paired
contrasts and labels the measured aperture intersection for each.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ptp2.z64 1510 00000031
python3 -B tools/scope_mailbox.py extract mailbox.bin ptp2.bin --rom ptp2.z64
python3 -B tools/check_rdp_mixed_tile_pairs.py ptp2.bin > decoded.json
```

### SIC1 SP service under CPU refills

Select **SP service under CPU refills** under #1510, or send
`RUN 1510 00000032` and `RAW 1510`. SIC1 uses the SCA1 IMEM program
at `0x500` and the same 64 groups at the same RDRAM and DMEM
addresses. Each group reads 320 bytes and writes two pairs of 8 and
176 bytes. Dry visits execute the same local worker with DMA
disabled. The DPC receives an empty range at `0x500000`. Launch
follows the observed VI_CURRENT 190→192 edge with separate END and
HALT-release brackets. Closed and open H_START use the same VI
origin and vertical window.

The I-cache pair visits eight targets per CPU block. Four lines
start at physical `0x440000` with 64-byte spacing. The second four
start at `0x444200` in the warm loop and at `0x444000` in the
conflicting loop. Corresponding conflict targets differ by
16 KiB and use the same direct-mapped index. All target lines are
32 bytes and carry the same three executed instructions per
position. Each advances a register count before jumping to the
next target. The packet verifies the first four tags before and
after priming the second four and checks the retiring tags after
the measured loop. The loop uses registers and samples Cause
once per eight-target block.

The data-only comparison uses the same eight dependent LW/SW
pairs in warm, clean-replacement and dirty-replacement visits.
The miss arms alternate the same two cached addresses 8 KiB apart
at one D-cache index. The clean arm sends stores to a warmed
sink. The dirty arm stores to each loaded line before the next
replacement. The displaced line's natural backing write and the
final flushed words are retained alongside the tags. The dry
worker gives CPU iteration rates for each of the five CPU
conditions. The two visits run in reciprocal order.

Independent closed-beam DMA visits sample SP_DRAM_ADDR once at
the first completed CPU block at or beyond +6,000 Count. The
actual cut and descriptor-address region are retained. The
untapped visits supply the completion comparison. The packet
keeps the last negative and first positive Cause.IP2 brackets,
raw MI.SP and its ACK, CPU block counts, VI and RI observations,
and complete DMA payload and sentinel guards.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sic1.z64 1510 00000032
python3 -B tools/scope_mailbox.py extract mailbox.bin sic1.bin --rom sic1.z64
python3 -B tools/check_sp_cpu_pressure.py sic1.bin > decoded.json
```

### RWS1 closed-beam SP row widths

Select **SP row widths and BUSY phase** under #1510, or send
`RUN 1510 00000033` and `RAW 1510`. The DPC stays parked at
`0x500000`. The NTSC RGBA16 VI advances through halfline 192 with
H_START zero. RWS1 uses the SDC2 CPU sampler and eight-dependent-load
blocks with warmed data or a clean replacement at the same index.
The raw packet keeps the VI edge, empty END, HALT release, last
negative and first positive Cause.IP2, and the number of CPU blocks
through that final sample.

The resident SP worker repeats one contained, no-skip descriptor
64 times per visit. Incoming widths are 32, 64, 72, 80, 128, 136,
200, 216, 232, 256 and 320 bytes. Outgoing controls are 32, 80, 272
and 544 bytes. Both directions use the same physical address sequence
from `0x460040` at a 1 KiB stride, with each transfer at least
64 bytes into its aligned 2 KiB page. DMEM starts at `0x400`.
A short prior read seeds the SP registers and an independent canary
before launch. The local-only case executes the same observer with
the DMA offer inert. Short warm-CPU visits separately bracket single
descriptors at 32, 80, 200 and 320 bytes incoming, 544 bytes outgoing,
and the local-only control.

The length write and the three-instruction BUSY loop each have a
fixed IMEM PC. With the CPU warm, the first BUSY MFC0 is preceded by
zero, one or two extra scalar NOPs, with complementary padding after
the loop. The worker records each descriptor's poll count, including
the first clear sample. For poll count (n), the code schedules
that sample at scalar slot `3 + phase + 3 × (n − 1)` from the length
offer, before any implementation-dependent stalls. The CPU interrupt
bracket measures elapsed Count through BREAK independently. The guest
checks the incoming words and sum, each outgoing row, the untouched
backing and local sentinels, and the terminal registers and IRQ ACK.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rws1.z64 1510 00000033
python3 -B tools/check_sp_row_width.py mailbox.bin > decoded.json
```

### SWF1 SP-local FULL and BUSY on outgoing writes

Select **SP-local write FULL and BUSY** under #1510, or send
`RUN 1510 00000034` followed by `RAW 1510`. The SWQ1 worker
writes from DMEM `0x200` and `0x400` to physical `0x470000` and
`0x470200`. The first write is 128, 136, 152 or 176 bytes.
The second is 88 bytes at the original eight-slot gap or the
sixteen-slot gap. First-only arms keep the second address writes
and replace its WR_LEN with a NOP. H_START is closed and the
DPC stays parked.

One slot in the resident program's quiet window becomes an MFC0
of DMA_FULL or DMA_BUSY. The ordinal is relative to the first
WR_LEN. FULL and BUSY use independent visits, with contiguous
observation slots through the main transition window and late
settled checks. The first-only BUSY sweep skips the programmed
second descriptor slots. A register-only sham at the first
post-offer slot keeps a matched run with no SP register read.
The scalar result is saved to disjoint DMEM after the original
drain wait. CPU code polls only Cause.IP2 before BREAK and exports
the result after the sample window.

The decoder records the last high and first low sample bounding
the final fall, or the first observed zero when a high sample
is absent. The slot identifies the MFC0 instruction in the
program. Raw Count brackets measure CPU release and the later
IRQ separately. Each visit retains VI and RI phase, raw final SP
registers, and the guarded backing and DMEM payload hashes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swf1.z64 1510 00000034
python3 -B tools/check_sp_write_full_local.py mailbox.bin > decoded.json
```

### SWI1 outgoing SP address issue and drain

Select **SP outgoing address issue and drain** under #1510, or send
`RUN 1510 00000049` followed by `RAW 1510`. SWI1 uses SWF1's
resident writer and cached CPU Cause sampler. The first WR_LEN
offers 136 or 176 bytes at the same PC. The next descriptor has
address slots +6/+7 or +14/+15. Independent visits execute neither
write, MEM_ADDR alone, DRAM_ADDR alone, or both. WR_LEN stays
inert in these visits. The active control executes both writes
and an 88-byte WR_LEN at +8 or +16.

The local BUSY taps occupy one slot at a time, with separate visits
around the first-only and active falls. The Cause-only controls
replace the tap with a register instruction. All visits branch
through the late quiet window to the same save and BREAK PCs.
The neither-write and both-write controls sweep zero to seven NOPs
on that route. The fixed BREAK path has no terminal BUSY poll.
This provides an elapsed-time observation independent of the
sampled local BUSY value. The raw Count brackets retain the
resolution of the CPU polling loop.

The packet keeps both actual address-write slots, the local tap,
the fixed BREAK PC, raw beam and RI, release and IRQ brackets,
terminal SP register state and both guarded local and RDRAM
payload hashes. These visits hold H_START closed and keep the DPC
parked. The result row checks functional guards. SWF1 retains its
original sampling path and result packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swi1.z64 1510 00000049
python3 -B tools/check_sp_write_address_issue.py mailbox.bin > decoded.json
```

### SWG1 outgoing BUSY by write length

Select **SP outgoing BUSY by write length** under #1510, or send
`RUN 1510 0000004a` followed by `RAW 1510`. SWG1 uses the SWI1
resident writer and Cause sampler. Each visit offers a single
120–200 byte write in eight-byte increments to `0x470000` from DMEM
`0x200`. The first address writes stay fixed. The writer issues no
successor addresses or lengths. The beam aperture, closed H_START,
parked DPC, and launch and IRQ sampling path stay fixed.

The main sweep issues WR_LEN at `0x5f0`. The 120–168 byte visits
also issue at `0x5f4` and `0x5f8` in the same IMEM line, preserving
each BUSY tap's slot relative to WR_LEN. Independent visits record
one local BUSY sample through each transition and outside the main
window. A register-only sham gives the independent fixed late BREAK
bracket. CPU polling observes Cause.IP2.

The packet keeps the actual offer shift and relative tap slot,
original beam and raw RI snapshots, Count release and IRQ brackets,
terminal SP registers, raw MI and ACK, and guarded payload hashes.
The first DMEM guard lies beyond the largest payload. The decoder
reports the last-high/first-low bracket and signed phase differences.
The result row scores the measured BUSY edge bracket against the
closed-beam reference in RSP slots after WR_LEN, after verifying
the functional witnesses. The reference comes from the single-write
measurements at this aperture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swg1.z64 1510 0000004a
python3 -B tools/check_sp_write_last_group.py mailbox.bin > decoded.json
```

### SWP1 outgoing address write aperture

Select **SP outgoing address write aperture** under #1510, or
send `RUN 1510 0000004c` followed by `RAW 1510`. The SWI1
writer offers one 136- or 176-byte transfer at IMEM `0x5f0`.
The surrounding SIG0 and SIG1 writes, RDRAM and DMEM addresses,
closed H_START, and parked DPC stay fixed. The successor WR_LEN
is inert.

MEM_ADDR and DRAM_ADDR occupy consecutive slots, starting at
+6 or every slot from +10 to +19 relative to the first WR_LEN.
Independent controls omit both address writes or issue only
MEM_ADDR at +13, +14, or +15. BUSY is read once per visit at
each slot from +20 through +31 and at +36. An early tap uses
+16 or the slot just before address writes starting at +15 or
later. For the pair starting at +19, slot +20 holds DRAM_ADDR,
so the sampler uses +32 in place of +20.

The independent sham visits retain the SWI1 zero-to-seven-slot
late padding, save at `0x780` and BREAK at `0x784`. The packet
keeps the actual address and tap slots, release, Cause and RI,
terminal cursor, both signal bits, guarded payloads and MI.SP
acknowledgment. The decoder compares the sampled BUSY brackets
and the signed BREAK intervals separately. After functional
verification, the result row scores the measured BUSY bracket
against the console reference in RSP slots after WR_LEN.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swp1.z64 1510 0000004c
python3 -B tools/check_sp_write_issue_aperture.py mailbox.bin > decoded.json
```

### SWS1 outgoing successor length

Select **SP outgoing successor length** under #1510, or send
`RUN 1510 0000004d` followed by `RAW 1510`. The SWI1 writer
retains its two signal markers, first WR_LEN at IMEM `0x5f0`,
and successor WR_LEN at `0x610`. The two aligned destinations
are `0x470000` and `0x470200` in one 2 KiB RDRAM page.
H_START stays closed, the DPC is parked, and normal RI refresh
stays enabled.

The 136- and 176-byte first writes each pair with 64, 80, 88,
96, 112, and 128 bytes. A 128-byte first write pairs with 80,
88, and 128 bytes. Every first width has an inert-WR_LEN
control that keeps the two successor address writes. Each
shape runs in reciprocal order with one RSP-local BUSY read
per visit at +9, +21 through +54, or the late +72 sentinel.
Offsets are RSP instruction slots from the first WR_LEN.
The late save and BREAK stay at `0x780` and `0x784`.

The packet retains terminal SP registers and both guarded
payloads, release and raw Cause brackets, RI snapshots, and
MI.SP acknowledgment. For SWS1 the row's active field holds
the actual successor byte count. After functional checks the
result row grades local BUSY in instruction slots. The decoder
keeps signed slot differences and the paired CPU release aperture.
The 176+80 and 176+88 byte pairs both clear at +42 on direct SC64.
These are local register observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sws1.z64 1510 0000004d
python3 -B tools/check_sp_write_successor_length.py mailbox.bin > decoded.json
```

### RWP1 closed SP row page order

Select **Closed SP row page order** under #1510, or send
`RUN 1510 00000035` followed by `RAW 1510`. This scope reuses
the RWS1 warm CPU sampler, closed H_START, parked DPC, and
SP RD_LEN and DMA_BUSY instruction addresses. It measures 64
incoming descriptors per visit at widths 32, 128, 200 and 216
bytes. Each order runs at three first-poll offsets and in two
reciprocal visits.

| Order | First physical byte | Address update |
| --- | ---: | --- |
| stride1024+64 | `0x460040` | +1024 |
| stride1024+1088 | `0x460440` | +1024 |
| stride2048+64 | `0x460040` | +2048 |
| repeat+64 | `0x460040` | +0 |
| repeat+1088 | `0x460440` | +0 |
| same-page-alternate | `0x460040` | XOR `0x400` |
| reverse1024 | `0x46fc40` | −1024 |
| stride512+64 | `0x460040` | +512 |

The source and one scalar instruction at IMEM `0x574` select the
order. The poll loop, local destination, and inter-descriptor
instruction slots are shared. The two same-page offsets and
reversing the original address set help separate an offset effect
from the identity of the preceding 2 KiB page. The first descriptor
follows a common primer and is reported separately from later
descriptors. Page identifies the physical address bits used by the
experiment. The decode retains actual launch and completion
brackets, RI words, raw poll counts, and same-address signed
comparisons with the forward order. Poll numbers give ordinal
instruction positions. Total elapsed Count is measured through
the independent BREAK interrupt.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwp1.z64 1510 00000035
python3 -B tools/check_sp_row_width.py mailbox.bin > decoded.json
```

### RWE1 SP row widths at the VI line edge

Select **SP row widths at the VI line edge** under #1510, or send
`RUN 1510 00000038` followed by `RAW 1510`. The RWP1 worker
alternates physical `0x460040` and `0x460440`, with a fixed first
poll three instruction slots after the length write. It runs
64 contained reads of 32 or 200 bytes, or 64 writes of 272 bytes.
H_START stays zero, DPC stays parked, and automatic refresh follows
the native NTSC VI clock. The vertical window either passes halfline
192 or is fully closed. Programmed release ages are +768, +1152 and
+1536 Count relative to the sampled line-192 transition.

The CPU sampler retains the cached RWP1 code and data addresses.
Only the three aperture immediates move with release age. The packet
keeps Count brackets at halflines 188, 190 and 192, the empty END and
release stores, the RI reads before release and after DMA drains,
and the Cause.IP2 interrupt window. Two independent first-offer visits
execute BREAK in the length slot and in its successor, respectively.
They bracket the offer by a proxy through CPU observation. Two
shorter replays stop either side of the expected line crossing with
the original poll body and report all their polls and IRQ bounds.

The output keeps every ordinal poll, including the first clear read.
The decoder reports elapsed Count less 4.5 times the total poll count
in twice-Count units. It estimates line 194 from the preceding line
periods and reports signed prefix windows and an estimated position
for the longest descriptor. These estimates and the overlapping
release/RI cohorts support a comparison across visits. The internal
DMA grant and individual refresh events remain unobserved.

A separate nominal-age visit uses the same first offer PC for 64
128-byte reads, 64 200-byte reads, and an inert length slot. Between
offers the resident SP code executes a fixed scalar delay with no
BUSY polls or local-memory operations. It rotates eight 256-byte
DMEM slots, then verifies every final slot and its untouched tail
along with the RDRAM backing, terminal registers, and IRQ ACK. The
fixture checks data, cache residency, launch and completion and
exports poll durations and signed timing contrasts as observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwe1.z64 1510 00000038
python3 -B tools/check_sp_row_edge.py mailbox.bin > decoded.json
```

### SLT1 local BUSY and DMEM observer timing

Select **SP BUSY and DMEM tap timing** under #1510, or send
`RUN 1510 0000003B` followed by `RAW 1510`. The scope reuses
RWE1's cached CPU sampler, +1,152 Count opening from halfline
192, closed horizontal and vertical windows, and parked DPC.
The RSP alternates sources `0x460040` and `0x460440` within
the same 2 KiB page for each 64-descriptor train.

The fixed scalar worker offers 32, 128 or 200 bytes at IMEM
PC `0x530`, then runs 288 consecutive instruction slots.
It replaces one NOP at gap 4, 20 or 192 with MFC0 DMA_BUSY or
an LW of disjoint DMEM at `0x700`. Gap zero is the first
slot after RD_LEN. No instruction consumes the result. The
inert-length control keeps the address writes and observer
slots, using a NOP at the RD_LEN PC. The runtime verifies all
eight final DMEM slots, their untouched tails, and the
disjoint word.

The same widths also run the original polling worker with
either its two immediate post-poll DMEM loads or register-only
zero assignments in those slots. The guest keeps the full
per-descriptor poll log and checks backing data, incoming data,
terminal registers, BREAK and interrupt acknowledgement.

Each arm runs on consecutive fields in each direction of
the schedule. The decoder pairs equal initial RI words and
reports overlapping launch brackets, signed elapsed Count,
and independent poll-count differences. Its polled residual
uses the same 4.5 Count arithmetic as RWE1.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 slt1.z64 1510 0000003b
python3 -B tools/check_sp_row_edge.py mailbox.bin > decoded.json
```

### SWT1 third outgoing SP write admission

Select **Third SP write admission** under #1510, or send
`RUN 1510 00000036` followed by `RAW 1510`. SWT1 reuses the SWQ1
and SWF1 resident writer and cached CPU sampler at the closed-beam
half-line 192 aperture with a parked DPC. The first write is 128
or 136 bytes from DMEM `0x200` to RDRAM `0x470000`. The second
offers 88 bytes at slot +8 from `0x400` to `0x470200`. Slots
are relative to the first WR_LEN at IMEM `0x5f0`.

The 32-byte third descriptor stages DMEM `0x600` and physical
`0x470400` at fixed slots +9/+10. Its WR_LEN sweeps +11 through
+16, with a +56 repeat using those addresses and a positive
control that stages them at +54/+55. Separate quiet controls hold
WR_LEN inert or remove the third staging. First-only visits also
cross inert second staging at +6/+7 and +14/+15, including
MEM-only and DRAM-only variants of the later pair. Each visit
exports all 64 raw words from each destination. The guest checks
the guards, local tags, the unchanged two-write and quiet
first-only payloads, and the late re-staged transfer. Other
payload differences are observations of admission and placement.

The local FULL, BUSY, and DRAM_ADDR taps each run in separate
visits. An independent CPU SP_DRAM_ADDR load uses Count offsets
+64 and +80 from HALT release, with its actual read bracket.
Quiet and local-tap arms retain the cached Cause.IP2 BREAK
bracket. The RSP writes its tap result after the original BUSY
wait to the disjoint DMEM word `0x180`. The decoder checks the
reciprocal arm order and reports tag runs, raw cursor values,
beam and RI brackets, and whether a probe changes its quiet
control's payload.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swt1.z64 1510 00000036
python3 -B tools/check_sp_write_third_offer.py mailbox.bin > decoded.json
```

### LTE1 local read timing edges

Select **SP local read timing edges** under #1510, or send
`RUN 1510 0000003E` followed by `RAW 1510`. LTE1 uses SLT1's
fixed scalar worker and CPU sampler. The worker makes 64
32- or 200-byte reads, alternating sources `0x460040` and
`0x460440` and rotating through the eight local destinations.
The dry control retains both descriptor address writes and
leaves RD_LEN inert. Both VI windows stay closed and DPC
stays parked.

Each descriptor executes at most one replacement in the
288-slot sled after RD_LEN. The sweep uses gaps 4, 12, 15–24,
26, 28, 32, 36, 40, 44, 48, 52 and 192, with separate MFC0
BUSY and disjoint DMEM LW visits. Gap zero would be the
first slot after RD_LEN. Both reads target the unused RSP
register `t1`. A scalar ADDU to `t1` uses selected slots
throughout the sweep. Same-slot NOP, ADDU and read controls
also run dry at gaps 4, 20 and 192, with additional dry reads
at 16, 24, 32 and 52.

The packet retains 616 visits in reciprocal order, including
two consecutive fields per arm, raw VI edges, CPU release
and Cause.IP2 completion brackets, both RI snapshots, raw SP
and MI, and the backing and local guards. The scalar worker
produces no per-descriptor poll values. The compact LTE1
packet omits that array and the ROM still checks it is clear.
The decoder compares each observation with the closest
available byte-identical NOP body of the same width, DMA
state, reciprocal visit, and initial RI. It reports the
actual release intersection and the signed 64-descriptor
contrast. Sparse dry controls also give a paired
live-minus-dry comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lte1.z64 1510 0000003E
python3 -B tools/check_sp_row_edge.py cold-a.bin > decoded.json
```

### SLC1 local cursor during outgoing SP writes

Select **Outgoing SP local cursor** under #1510, or send
`RUN 1510 0000003C` followed by `RAW 1510`. The scope reuses
the SWF1 cached CPU sampler and the SWT1 resident writer.
The first WR_LEN at IMEM `0x5f0` offers 128 or 136 bytes to
`0x470000`. The second offer is 88 bytes to `0x470200` at
slot +8. H_START is closed and DPC stays parked.

The first-only control writes the second MEM_ADDR and
DRAM_ADDR at +6/+7 and leaves +8 inert. The pair runs with
and without third-address staging at +9/+10. The staged
pair is also compared with a live third WR_LEN of 32 bytes
at +12. Each visit samples one RSP-local register at a
fixed slot. The cursor sweep reaches from setup through the
drain, and the live third offer has separate BUSY and FULL
taps at selected slots. The result is exported after the
original drain wait. The packet preserves all three raw
destination windows and the guards around them and the
local sources.

Separate +11 and +14 marker visits compare staged inert and
live third WR_LEN on both sides of the offer. The cached
sampler brackets Cause.IP2 and then waits for the writer
to settle before collecting the final registers and data.
Each marker repeats on consecutive fields. The decoder
pairs equal initial RI words, retains the launch brackets
and reports the signed change across the offer. A local tap
is labeled by its instruction slot. The marker measures an
IRQ observation bracket on the CPU Count axis.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 slc1.z64 1510 0000003c
python3 -B tools/check_sp_write_third_offer.py mailbox.bin > decoded.json
```

### SSE1 outgoing SP second cursor end

Select **Outgoing SP second cursor end** under #1510, or send
`RUN 1510 00000040` followed by `RAW 1510`. SSE1 uses SLC1's
fixed CPU sampler and resident writer. The first WR_LEN at IMEM
`0x5f0` offers 128 or 136 bytes to `0x470000`. The 88-byte
successor goes from DMEM `0x400` to `0x470200` at +8, +16 or
+56 slots. Its MEM_ADDR and DRAM_ADDR writes stay two slots and
one slot before its WR_LEN. The pair programs only these two
descriptors. H_START stays closed and DPC stays parked.

Each cursor visit reads local SP_DRAM_ADDR once. The decoder
retains the raw address, the slot from the first offer and the
signed slot relative to the second offer. An isolated 88-byte
visit uses the same DMEM source, backing destination and first
offer PC. Its first tap is +2, leaving the original signal at
+1 in place.

Independent IRQ marker visits run three slots before and one
slot after each second offer, preserving the actual descriptor
writes in both visits. Their Count brackets include the
observation latency. Each marker is repeated before the
reciprocal pass so the decoder can pair equal initial RI and
intersecting release apertures. The end of each visit retains
raw SP and MI, the IRQ acknowledgement and all three guarded
destination windows. The guest checks the final 88-byte
descriptor cursor and payload in every arm.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sse1.z64 1510 00000040
python3 -B tools/check_sp_write_third_offer.py cold-a.bin > decoded.json
```

### SWA1 third SP address-write order

Select **Third SP address-write order** under #1510, or send
`RUN 1510 00000039` followed by `RAW 1510`. The SWT1 CPU sampler,
resident writer, first WR_LEN at IMEM `0x5f0`, and +8 successor
slots are shared. The first write is 128, 136 or 176 bytes. The
successor is 88 bytes. H_START stays closed and the DPC stays
parked. Each schedule runs in two reciprocal visits.

The active third descriptor retains its +56 WR_LEN. With DRAM_ADDR
at +55, MEM_ADDR runs at +9 through +15 or at +54. With DRAM_ADDR
at +9, MEM_ADDR runs at +10 through +15 or at +54. The original
+9/+10 pair has separate late MEM-only and DRAM-only rewrites.
The inert-successor variants keep both second address writes and
replace the +8 WR_LEN with a NOP.

Independent marker visits keep the third length inert and set MI.SP
at scalar slot +20. No-address, MEM-only, DRAM-only and both
early-order controls reach that marker at the same PC. The worker
continues through its original BUSY loop and BREAK. CPU Cause.IP2
and Count bracket the marker or BREAK independently of the
settled STATUS, PC, DMA registers, data and IRQ ACK. Each backing
window retains all 64 words and identifies the distinct source tags
from DMEM `0x200`, `0x400` and `0x600`. The decoder compares each
marker with its same-width sham and reports bracket overlap, RI
agreement, signed IRQ differences and the three payload windows.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swa1.z64 1510 00000039
python3 -B tools/check_sp_write_third_address.py mailbox.bin > decoded.json
```

### SIM1 one CPU instruction miss against an SP parcel

Select **One CPU instruction miss vs SP parcel** under #1510, or
send `RUN 1510 00000037` followed by `RAW 1510`. SIM1 holds
H_START closed and the DPC parked. It uses PCR1's resident worker
and half-line 192 launch gate, with a dry local run, one
320-byte RSP-origin read, and a separate 176-byte RSP-origin
write. Both DMA directions use physical `0x460000` and DMEM
`0x400`. The dry run replaces the length offer with a NOP.
The write changes the length field and selects WR_LEN at the
same IMEM PC.

The CPU uses the same warmed branch path into `0x80440000` in
every visit. The instruction-miss arm replaces its valid I-cache
tag with `0x80444000` at the same index. The first Count read is
word zero of the target line. The data comparator keeps the
instruction line warm and changes the D-cache seed for the LW
at word four. The LW uses physical `0x422800` in both memory
comparisons. The return and delay slot fit in the same line.
The sampler checks that the adjacent line stays warm.

Paired Count samples retain the branch opening, first target
instruction, and return after the dependent load. The decoder
reports branch-to-entry and entry-to-return intervals separately
and derives CPU clocks where the three-slot Count pairs identify
their halves. A warmed NOP sled sweeps the branch through the SP
transfer. Independent warm-code visits substitute SP_DRAM_ADDR or
DMA_BUSY for the data operand at selected openings. Each row
keeps the physical beam and RI, local BUSY poll count, CPU
Cause.IP2 bracket through BREAK, raw MI.SP and ACK, and payload
guards. Phase comparisons preserve actual launch brackets and
record the opening Count halves and RI match.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sim1.z64 1510 00000037
python3 -B tools/check_sp_instruction_miss.py mailbox.bin > decoded.json
```

### SIE1 instruction refill at SP parcel edges

Select **Instruction refill at SP parcel edges** under #1510 or
send `RUN 1510 0000003A` followed by `RAW 1510`. The CPU sampler,
target, alias, launch and worker addresses are the SIM1 addresses.
H_START stays closed and the DPC stays parked. The unmodified
cached sled covers every scalar slot 88 through 136. Each opening
has a warm target and an I-cache-conflicting target for the dry
worker, the 320-byte read and the 176-byte write. Separate warm
cursor and BUSY observers run at seven openings through the same
span.

The predecessor controls replace the last eight sled NOPs with
one uncached LW and cached stamps. Both placements execute the
same copied image with the same branch, target and tag checks.
An equal word at physical `0x440100` or `0x440900` is the only
deliberate uncached CPU data access in the window. The addresses
share a 2 KiB page offset. The first is on the target's page and
the second is one page away in the same 1 MiB address region.
The dry visits establish the isolated response before comparison
with the live DMA visits. The decoder retains actual opening
overlap and RI values, since the predecessor can itself move
the branch aperture or compete with SP service.

Both reciprocal visits retain the first-instruction Count pairs,
local BUSY polls, release, raw IRQ and DMA data guards. The
decoder retains same-slot signed comparisons and opening-matched
predecessor comparisons when the read shifts the realized slot.
The original coarse and D-miss controls remain at parameter
`0x37`.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sie1.z64 1510 0000003A
python3 -B tools/check_sp_instruction_parcel_edge.py mailbox.bin > decoded.json
```

### UPR1 uncached predecessor row

Select **Uncached predecessor row** under #1510 or send
`RUN 1510 00000041` followed by `RAW 1510`. UPR1 keeps SIE1's
Count bracket around the uncached load from physical `0x440100`
and the same subsequent I-cache conflict. A preceding uncached
LW reads the same value at either `0x440180` or `0x440980`.
The first prime is in the measured load's 2 KiB page and the
second is in the adjacent page. Both have the same page offset.
This describes the address geometry without assigning RDRAM
banks or devices.

A register-only ORI substitutes for the measured LW at the
same PC. The dry worker and its 320-byte read run at each of
four launch slots in forward and reverse order. H_START
stays closed, with the same beam gate and parked DPC as SIE1.
The prime and measured loads each have their own Count bracket.
The prime's timestamps and data stay in registers through the
conflict and Cause.IP2 observation. The packet retains the
realized release, predecessor and conflict openings, the target
entry Count pair, raw RI, IRQ, settled data and cache tags.
The decoder reports signed comparisons for each slot and visit
with their actual aperture overlap.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 upr1.z64 1510 00000041
python3 -B tools/check_uncached_prior_row.py mailbox.bin > decoded.json
```

### LBP1 SP local reads at later parcels

Select **SP local reads at later parcels** under #1510 or send
`RUN 1510 00000042` followed by `RAW 1510`. LBP1 uses the
same fixed LTE1 worker. Each visit executes 64 iterations
with a fixed RD_LEN slot. A single slot per iteration can contain a
disjoint DMEM LW at `0x700`, an SP DMA_BUSY read, or a NOP.
The gap counts the slots before this instruction after RD_LEN.
The LW and BUSY read write the unused scalar register `t1`.

The 200-byte visits sweep every gap from 29 through 45, with gap
28 as an LTE1 control. BUSY reads cover 35, 36, 39 and 40. Dry
visits at 35 and 36 retain address programming and omit RD_LEN.
The 128- and 136-byte controls sample 31–37 and 41. The 272-byte
visits include the leading control at 16 and sample selected odd
and even gaps through 57. This last group uses a 512-byte
destination stride in the same worker instruction slot, so
the four destination slots stay disjoint. The other widths
retain LTE1's 256-byte stride and eight slots.

H_START and the vertical window stay closed and DPC stays
parked. The packet retains forward and reverse visits, the
actual release and completion brackets, raw RI endpoints and
their Count brackets, the device and interrupt observations,
and settled payload guards. The decoder pairs each tap with
a same-width, same-direction NOP with equal initial RI and
reports the actual release overlap. The signed Count brackets
cover the whole train. A BUSY instruction is a timing observer
here and its per-descriptor return value is discarded.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lbp1.z64 1510 00000042
python3 -B tools/check_sp_row_edge.py mailbox.bin > decoded.json
```

### RFP1 CPU refill prefix during SP reads

Select **CPU refill prefix during SP reads** under #1510 or send
`RUN 1510 00000043` followed by `RAW 1510`. RFP1 runs
the original 64-descriptor RWS1 phase-zero worker with 200-byte
rows and with 32-byte one-parcel rows. The source sequence, VI
line-192 gate, H_START zero and parked DPC are shared.

The CPU executes the same eight dependent LW instructions at
the RWS1 PCs. The finite prefix makes 0, 1, 2, 3, 4 or 8
clean misses, then follows a self-link on the warmed line at
`0x422810`. The conflicting data tags remain `0x422800` and
`0x424800`. Successive entries in each line are four bytes
apart to encode the number of remaining misses in the loaded
pointer. The sustained reference follows the original two links
with repeated conflicts. The backing links, pre/post cache tags,
iteration count and settled SP data are checked in the guest.

Quiet and bracketed visits share both address plans and the
eight load slots. The first bracket opens before the first
LW and closes at the existing Count stamp after the sink store.
The bracketed path takes a two-instruction detour after its
first negative Cause sample to preserve the closing stamp. Its
subsequent loop entries use a register jump to the same LW PC.
Quiet visits supply the independent poll sequence and finish
control. Both orders retain all 64 descriptor poll counts,
the release and raw interrupt brackets, RI words and guards.
The decoder reports the first-group timing and signed poll
changes with the actual release overlap and initial RI match.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rfp1.z64 1510 00000043
python3 -B tools/check_sp_row_width.py mailbox.bin > decoded.json
```

### RFH1 first CPU refill and SP page handoff

Select **First CPU refill and SP page handoff** under #1510 or
send `RUN 1510 00000044` followed by `RAW 1510`. RFH1 reuses
RFP1's bracketed CPU group and phase-zero SP worker for four
descriptors. It measures one and two clean CPU misses with
200-byte reads, and two and three with 32-byte reads. The
first CPU LW, SP RD_LEN and BUSY poll remain at the same
instruction addresses. H_START stays closed and DPC stays parked.

Each pair has a direct-launch anchor. The phase sweep takes the
same post-release branch route through zero to eight warm NOPs
before the first CPU Count stamp. The two branches execute
the original timeout setup operations in their delay slots.
The routed zero therefore has a fixed cost relative to the
direct anchor. The decoder retains both the programmed slots
and actual Count brackets from release to CPU opening and return.
The dry controls use the same four-descriptor poll train with
the SP descriptor writes replaced by NOPs and sample direct, zero and
eight warm slots.

The live worker alternates `0x460040` with either `0x460440`
or `0x460c40`. The second address changes page and retains
its low 11 bits and payload. Both choices use the same source
advance instruction with a different immediate. The following
two descriptors repeat the pair. This placement describes the
physical addresses without assigning a bank mapping.

Both orders retain two visits per cell, all four BUSY poll
ordinals, the CPU and SP release and return brackets, initial
and final RI, cache and payload guards, and raw MI and ACK.
If the first CPU group already sees Cause.IP2, the retained
positive Cause bracket also closes that group.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rfh1.z64 1510 00000044
python3 -B tools/check_sp_row_width.py mailbox.bin > decoded.json
```

### RHR1 CPU refill placement during SP reads

Select **CPU refill placement during SP reads** under #1510 or
send `RUN 1510 00000048` followed by `RAW 1510`. RHR1 keeps
RFH1's four-descriptor worker, parked DPC, closed H_START, normal
refresh and installed CPU load group. The live source alternates
`0x460040` with `0x460440` or `0x460c40`. The two load chains
demand first/alias, then optionally first+4, at one D-cache index.
The resident tail and sink stay at `0x422810` and `0x422a00`.

| CPU first line | Conflict alias | Placement |
| --- | --- | --- |
| `0x422800` | `0x424800` | RFH1, in the SP source's 1 MiB region |
| `0x522800` | `0x524800` | +1 MiB |
| `0x622800` | `0x624800` | +2 MiB |
| `0x460800` | `0x462800` | First line in the same 2 KiB page as `0x460c40`, outside its payload |

The first three pairs retain the low 20 address bits. The fourth
retains the cache index. These are physical address relationships.
RHR1 crosses 32-byte descriptors and two or three CPU misses with
the direct release and routed +0, +1, +6 and +7 CPU NOP slots.
The 200-byte two-miss controls use direct launch. Each placement and
size retains a direct dry visit per repeat and direction. Each
condition runs twice in a forward pass and twice in a reverse pass.

The packet retains the actual CPU chain addresses and cache tags,
all four BUSY poll counts, the CPU group's Count opening and close,
the SP completion bracket, the beam and raw RI, payload guards,
and raw MI and ACK. The decoder reports signed CPU and SP intervals
and identifies comparisons with overlapping launch and CPU openings.
The result row checks the functional guards. RFH1 retains its
original profile and packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rhr1.z64 1510 00000048
python3 -B tools/check_sp_row_width.py mailbox.bin > decoded.json
```

### SPA1 outgoing SP address staging phase

Select **Outgoing SP address staging phase** under #1510 or
send `RUN 1510 00000045` followed by `RAW 1510`. SPA1 uses
the SSE1 CPU sampler and its 88-byte outgoing write. The
MEM_ADDR and DRAM_ADDR instructions move together from two
and one scalar slots before WR_LEN, advancing by zero, one
or two slots. Each context fixes WR_LEN. The isolated write
uses `0x5f0`, the late successor uses `0x6d0`, and the
early successor uses `0x630`. The two paired WR_LEN slots
retain the resident writer instructions and source and
destination addresses.

The isolated and +56 successor visits sample the local DRAM
cursor once at +1 through +6 relative to the 88-byte offer.
The late case covers both 128- and 136-byte predecessors.
A 136-byte predecessor with its +16 successor is sampled at
absolute slots +24 through +29 relative to the first WR_LEN.
The normalized isolated comparison moves SIG0 and SIG1 to
fixed slots −5 and +7 so it can use adjacent address writes
and the +1 cursor tap. A separate isolated anchor retains
the original SSE1 signal slots and the +2 through +6 taps.

Separate marker visits bracket the staging and offer with
RSP IRQ signals at −6 and +2 relative to WR_LEN. Their raw
CPU Count brackets supplement the instruction positions.
Each cold packet keeps forward and reverse visits, raw
cursor values, RI, settled cursors and backing words, guard
checks, raw MI and ACK. The decoder exposes the installed
instruction PCs and matched marker pairs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spa1.z64 1510 00000045
python3 -B tools/check_sp_write_third_offer.py mailbox.bin > decoded.json
```

### PIE1 primed instruction refill edges

Select **Primed instruction refill edges** under #1510 or send
`RUN 1510 00000046` followed by `RAW 1510`. PIE1 runs UPR1's
bracketed predecessor LW and its ORI control before the same
I-cache conflict. The predecessor PC is `0x801ea4e8`, the target
is `0x440000`, and the conflicting tag comes from `0x444000`.
The next I-cache line at `0x440020` stays warm. The CPU and
RSP use the UPR1 release and observation code with H_START
closed and DPC parked.

With the 320-byte read active and prime at `0x440180`, PIE1
visits every sled slot from 16 through 64. Slot 16 enters at the
first instruction of the preserved priming sequence. Entering
at a lower slot would skip part of that sequence. The adjacent
prime at `0x440980` spans slots 16–28 and 36–54 with the same data
and measured load at physical `0x440100`. Dry controls cover both
primes at 16, 17, 21, 24, 40, 44, 45, 48 and 52. This retains all
four original UPR1 slots in each of its eight conditions.

The packet contains 198 visits in each direction. It retains the
raw beam, RI, Count stamps, SP poll count, IRQ and ACK, cache tags
and DMA guards. The decoder reports branch-to-entry CPU clocks
from the Count pairs and compares controls with intersecting
realized release and conflict openings. It keeps the Count halves
and equal-RI status visible for each comparison. Timing is diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pie1.z64 1510 00000046
python3 -B tools/check_uncached_prior_row.py mailbox.bin > decoded.json
```

### SVW1 SP write phase under scanout

Select **SP write phase under scanout** under #1510 or send
`RUN 1510 00000047` followed by `RAW 1510`. SVW1 uses the
SDC2 SP writer and eight-dependent-load CPU loop, with parked
DPC at `0x500000`, the original addresses, and the halfline-192
anchor. Each pass crosses 8- and 176-byte outgoing descriptors,
warm and clean CPU loads, and three settled horizontal windows:
closed, visible `0x006c02ec`, and equal-width `0x007c02fc`.
The vertical window, origin, scale and sampled launch gates are
shared.

The quiet 64-group controls use the original installed images.
Separate quiet visits end at group 8 or 16 by changing the count
immediate in the RSP setup, keeping the loop and BREAK addresses.
Each visit records CPU loads and the SP completion bracket
through BREAK. The 88+88 split runs quietly for 64 groups
with the same two offer slots and destination.

In the BUSY trace visits, an increment in the first BUSY branch
delay slot counts the one-based ordinal of its first clear sample.
A DMEM store in an existing NOP slot logs each group's ordinal.
The first 16 and full 64 ordinals are available. Separate visits
stamp the CPU's first load group through its sink store, using the
existing warmed first-group route. Both observers have quiet
counterparts. The raw report retains beam, END and HALT release
apertures, SP completion and pending/ACK, CPU tags, RI, payload and
untouched backing. Its signed comparisons use the measured openings.
The count of BUSY samples describes the RSP poll loop and leaves
individual DMA grants unobserved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 svw1.z64 1510 00000047
python3 -B tools/check_sp_visible_write_phase.py mailbox.bin > decoded.json
```

### MCR1 mixed CPU refills during queued draws

Select #1534 **rdp.mixed-cpu-refills** and press A, or send
`RUN 1534` followed by `RAW 1534`. MCR1 has its own test
overlay. The warmed CPU sampler and the target indices retain
fixed scratch and RDRAM addresses after installation.

The RSP stays halted. At the IFR1 halfline-192 END gate the CPU
submits a generated 16-draw 96×224 textured 0E list, or an
equal-sized NOP list ending with FullSync. The draw uses
force blending, color reads, Z compare and Z writes with
descending primitive depth. Color is at physical `0x508000`
and depth is at `0x3c8000`, on opposite sides of the base
memory boundary. Both vertical-phase controls use the same
parameters and generated surfaces. H_START is either settled
visible or closed.

Every arm executes 64 dependent cached LWs and 64 calls to
distinct 32-byte targets. The CPU always executes those same
target addresses. Priming selects resident data, conflicting
I tags alone, clean or dirty D victims alone, or each D treatment
with conflicting I tags. In the close schedule four
instructions separate the LW and target entry. The spaced
schedule routes through 14 additional instructions before
entry, with complementary spacing after entry in the close
schedule. Both keep the total instruction count, measured PCs
and target sequence fixed. Seeding, tag reads and record
stores stay outside the timed body.

The NOP list's FullSync is acknowledged before the CPU opening.
An early raw interrupt in a live visit remains visible to the
pre/post guards. A live visit must show a nonterminal busy
CURRENT and clear MI.DP across the CPU interval. The packet
retains both cuts, raw Count and beam brackets, all cache tags,
dirty victim backing, eventual terminal state and acknowledgements,
plus color and depth hashes and guards. Comparisons keep the
signed live-minus-NOP cost and the mixed cost after accounting
for both single-cache controls.

**#1573** uses the four close-spacing resident and mixed-dirty
arms with visible scanout. The CPU work opens 48,640 Count after
END, 512 Count earlier than the full MCR1 scope. The compact
result grades the raster cost of the mixed walk after subtracting
the resident raster cost. Its existing range is +790…+1,050 Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mcr1.z64 1534
python3 -B tools/check_rdp_mixed_refills.py mailbox.bin > decoded.json
```

### MCR2 mixed refills with depth and color placement

Select **rdp.mixed-refill-depth-placement** (#1537) or send
`RUN 1537` followed by `RAW 1537`. MCR2 uses the MCR1 installed
sampler, 64 instruction targets and 64 dependent loads at the
original addresses. It uses the close four-instruction route,
the same halfline-192 gate and the same 16-draw list at
physical `0x500000`. The NOP control retains the list size and
FullSync. Both visible and closed H_START use the six CPU
controls, with forward and reverse visits to all 96 conditions.

Only the color image moves, from physical `0x508000` to
`0x1a8000`, across the 4 MiB boundary with the low 16 address
bits preserved. The depth plane stays at `0x3c8000`, the texture
at `0x555000`, and the scanout source at `0x560000`. Z compare
and update switch together. Primitive depth commands, color
format, blending and color image reads stay fixed. The guest
expects identical painted color and intact surface guards.
Depth must remain clear with Z off and change in the painted
area with Z on.

The packet retains raw Count around the VI edge and END, the CPU
interval, and the two DPC CURRENT, BUSY, VI and raw MI cuts.
The first device cut is scheduled 384 Count before the CPU
opening. RI is sampled before launch and after completion.
A live visit requires nonterminal CURRENT, busy DPC and clear
MI.DP at both cuts, followed by completion and ACK. The
decoder reports the signed live and NOP interactions and their
difference, and the depth and placement contrasts with the
intersection of their realized apertures and the equal-RI
status. Timing remains diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mcr2.z64 1537
python3 -B tools/check_rdp_mixed_refill_depth.py mailbox.bin > decoded.json
```

### DWC1 dirty refill during an outgoing SP continuation

Select **sp.dirty-refill-write-continuation** (#1535), or send
`RUN 1535` followed by `RAW 1535`. It runs on NTSC with an
Expansion Pak and uses a dedicated test overlay. The timed CPU
sampler is copied to the fixed cache-pressure scratch address.
It warms every instruction line before aligning at halfline 192.
H_START stays zero and DPC START, END and CURRENT stay parked.

The cached demand at physical `0x424800` replaces the valid line
at `0x422800`. Both variants put the same data in the victim
line. The clean variant writes the line back before alignment.
The dirty variant leaves the old word in its uncached backing
until the demand evicts the line. The guest verifies the cached
seed, initial backing, valid tag and final tag. The successor
uses the same LW PC with either a prewarmed disjoint address
or the uncached alias of the victim. It timestamps the refill
and successor separately and retains the actual word returned.

The resident RSP worker comes from SIE1 and uses the same
release age, offer PC, destination `0x460000`, DMEM offset
`0x400` and BUSY loop. It runs dry, writes one 128-byte
parcel, or writes 176 bytes including the 48-byte continuation.
At 19 sled slots the fixture crosses both victim states and
successor choices. Separate visits substitute a single
SP_DRAM_ADDR read at the demand PC. All 570 visits retain the
beam and release brackets, raw RI, RSP BUSY poll count,
Cause.IP2 and raw MI.SP brackets, ACK, final cursor, victim
backing, and payload and guard checks.

The decoder reports signed dirty-minus-clean results and
compares those differences across dry, 128-byte and 176-byte
arms. It retains within-visit comparisons and reports
independent reciprocal pairs whose realized release and CPU
opening intervals overlap with the same beam and initial RI.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dwc1.z64 1535
python3 -B tools/check_sp_dirty_refill.py mailbox.bin > decoded.json
```

### DWB1 outgoing SP BUSY cadence

Select **Outgoing SP BUSY cadence** under #1535, or send
`RUN 1535 00000001` followed by `RAW 1535`. DWB1 keeps the
DWC1 writer, the WR_LEN at IMEM `0x5d8`, the DMEM source at
`0x400`, and the RDRAM destination at `0x460000`. It crosses
consecutive MEM_ADDR and DRAM_ADDR writes with a one-slot gap
before WR_LEN. Both address writes move earlier together.
The CPU sampler keeps H_START closed, the DPC parked, and the
original beam edge and launch age. RI is sampled outside the
timed window.

The dry, 128-byte and 176-byte arms each use the original
five-instruction loop, independent one-shot BUSY reads, a
branch-free train of BUSY reads, and a scalar-only sham.
The linear arms use slots +1, +6, through +71 from WR_LEN.
Unused reads execute a register instruction at the same PC.
The train keeps its samples in a register, with the earliest
sample in the high bit. The linear arms store their result
at a shared late slot. The original loop keeps its own exit
and store, and all visits retain the fixed BREAK PC.

The CPU runs the slot-48 clean refill and ordered uncached
successor, or register instructions at the two load PCs.
Both paths keep the original Count brackets and Cause poll.
The guest visits each arm in reciprocal order, checks the
guarded data and terminal SP state, and records Cause.IP2,
raw MI.SP and ACK.
The timing grade compares positive BUSY sample counts for
all register-only arms and the 176-byte clean-ordered loop.
The other clean-ordered timing rows remain available in the
packet with their actual launch and read brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dwb1.z64 1535 00000001
python3 -B tools/check_sp_write_busy_cadence.py mailbox.bin > decoded.json
```

### TLP1 two uncached loads across SP read parcels

Select **sp.two-load-late-prime** (#1536) or send `RUN 1536`
followed by `RAW 1536`. The NTSC Expansion Pak scope uses its
own overlay and installs the PIE1 sampler at the original scratch
address. The HALT release, first LW and second LW/ORI remain
at `0x801ea154`, `0x801ea4cc` and `0x801ea4e8`. The two
uncached operands are physical `0x440180` and `0x440100`
in the same 2 KiB page. The original I-cache conflict follows
both access brackets. The target, alias and warm neighbor are
`0x440000`, `0x444000` and `0x440020`.

The sampler warms all its instruction lines before aligning at
halfline 192. It reloads the cached predecessor pointer after
detecting the beam edge, before the SP release gate. Thirty-one
entry points in its aligned NOP sled
move the first LW opening through roughly +25 to +90 Count
after release. After the IRQ aperture it checks the I-cache
tags from the release line through the closing Count stamp at
the branch return. The deliberate target conflict is checked
separately. The test checks the realized prime opening against its
sled setting and retains the raw brackets in both reciprocal visits.

H_START stays zero and the DPC stays parked. The resident
worker runs dry or issues the 128-byte or 320-byte incoming
read from `0x460000` into DMEM `0x400`. The two-load visits
cross LW and an ORI in the second load's slot. Separate visits
use the first slot to read public SP_DRAM_ADDR or the final
word of the first parcel at DMEM `0x47c`, and use a warm
branch target and ORI afterward. The local-port read can wait
for a parcel. Its old/new word is therefore interpreted with
its own issue and return bracket.

All 468 visits retain beam, release, RI, both access stamps,
BUSY poll count, Cause.IP2, raw MI.SP, ACK and payload guards.
The decoder joins actual first openings, reports the second
and branch opening overlaps separately, and retains the
signed timing without assigning a grant order. UPR1 and PIE1
remain the earlier-opening controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tlp1.z64 1536
python3 -B tools/check_sp_two_load_prime.py mailbox.bin > decoded.json
```

### PFG1 first SP read service after a same-page or adjacent-page primer

Select **sp.page-first-grant** (#1538) or send `RUN 1538` followed by
`RAW 1538`. The timed worker starts at IMEM `0x500`, offers RD_LEN at
`0x5d8` and issues BREAK at `0xb0c`. Its source is always physical
`0x460000` and its DMEM destination is `0x400`. The length is 128
or 320 bytes. The CPU uses the warmed TLP1 sampler with its HALT
release at `0x801ea154` and observer at `0x801ea4cc`.

After the halfline-192 anchor, the warmed sampler schedules the same
eight-byte completed primer from `0x460700` or `0x460f00` into DMEM
`0x100`. These addresses have the same page offset and differ by one
2 KiB page. It records the primer offer, last observed BUSY, first idle
and terminal cursor before releasing the worker at the original gate.
H_START stays closed, DPC is parked, and refresh stays enabled.
The raw RI samples flank the measurement. The code and parameter lines
used between primer and release are warmed before the primer.

Separate visits read public SP_DRAM_ADDR, SP_DMA_BUSY, or the first
incoming DMEM word. The CPU uses the same observer PC with successive
even and odd NOP counts for the two polling phases. Register-only
visits retain the RSP-local BUSY poll count without a CPU device tap.
The optional uncached LW from `0x440180` uses the same load PC and
opens around the TLP1 transition, with earlier and later controls.
Forward and reverse visits retain the selected address, cache tags,
Count and beam, pre/post data, Cause.IP2, raw MI.SP and its ACK.

The decoder brackets the first published cursor advance and BUSY
clear separately from the local word. A CPU DMEM read may wait for
the local port, so the word is available by the recorded return rather
than at an assumed cursor timestamp. Timing remains diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pfg1.z64 1538
python3 -B tools/check_sp_page_first_grant.py mailbox.bin > decoded.json
```

### LCP1 mapped LoadBlock under CPU and SP traffic

Select **rdp.loadblock-cpu-sp-pressure** on demand or send `RUN 1540`
followed by `RAW 1540`. The standard optical viewer and cold mailbox
use the same LCP1 packet.

Four mapped LPO1 command groups contain either zero-origin RGBA16
LoadBlocks or NoOps in their LoadSync and LoadBlock slots. The primary
commands use tile 7 at TMEM zero, source `0x57d1c0`, 3,200 bytes and
DXT 103. The holdout uses `0x57d1c8`, 2,048 bytes and DXT 256. Within
each pair, command length, source, output addresses and FullSync remain
fixed. No draw runs during the measured list. A separate copy witness
after both devices drain reads from the uploaded part of TMEM and from
a resident word outside either upload.

Visible NTSC RGBA16 scanout holds H_START at `0x006c02ec`. The fixed
sampler offers END at half-line 192 plus 576 Count and clears SP HALT at
plus 640 Count. The CPU repeats the same eight dependent cached LWs on
resident lines or alternating tags at one index. It reports completed
loads and opening and closing tag values. The RSP uses a common
descriptor slot for a local sham, disjoint 320-byte RDRAM-to-DMEM reads,
or 8-byte DMEM-to-RDRAM writes. The per-slot runway is fixed across
these arms. The trailing BUSY wait accounts for any overrun. The packet
retains the completed descriptor count, payload hash, guard checks and
final cursors.

The quiet visitor reads DPC_TMEM before the launch and after settling.
Independent visitors sample terminal CURRENT, raw MI.DP, one in-flight
DPC_TMEM cut, the first SP signal and raw MI.SP at BREAK. The signal
follows the first descriptor slot and bounds its issue in a separate
visit. Register reads in those visits can affect the clock and CPU
load count. The decoder records missed observation windows and keeps
the pressure-stop and drain timestamps. RI is observed before launch and after both devices
settle. The timing grade uses the settled quiet DPC_TMEM
deltas and their paired pressure contrasts.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcp1.z64 1540
python3 -B tools/check_loadblock_pressure.py raw.bin --check --rows
```

### STR1 tiny incoming SP rows under CPU pressure

Select **sp.tiny-read-pressure** on demand or send `RUN 1541` followed
by `RAW 1541`. STR1 uses the RWS1 sampler and phase-zero BUSY loop at
their original runtime addresses in a dedicated overlay. It keeps 64
descriptor slots for each 8-, 16-, 32- and 48-byte row and its DMA-off
control. The measured source alternates between `0x460040` and
`0x460440` on one 2 KiB page, with destination DMEM `0x400` and no
skip. The original short primer is independent of the measured rows.

The main comparison parks the DPC and closes H_START. The CPU executes
the same eight dependent loads per block using warm lines or alternating
clean replacements at one D-cache index. The packet records Count at
END, HALT release and the Cause.IP2 interrupt bracket. It retains CPU
blocks, cache tags, all 64 first-clear ordinals, final cursors, source
and destination guards, and the raw MI acknowledgement. The nominal
first-clear slot for ordinal *n* is `3 + 3 × (n − 1)` from RD_LEN.
BUSY interlocks and other stalls can change the elapsed time.

The open-H_START 8/32-byte control also runs with a parked DPC and
during the generated resident-texture SCA1 draw list. Separate visits
bracket terminal CURRENT and raw MI.DP. The same render and memory
guards apply to DMA and dry visits. RI is sampled before launch and
after SP and DP settle. In both STR1 and SMP1 the closed arms sample the first BANK change
after the middle of halfline 184. Both directions receive the same
grade. The last two clock words bracket the transition, and
`ri_before` records the new RI word. The ROM verifies
the elapsed time to release at halfline 192.
The quiet timing grade uses the release-to-SP
interval for DMA minus dry and the additional clean-refill contrast.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 str1.z64 1541
python3 -B tools/check_sp_tiny_read.py raw.bin --check --rows
```

### QDR1 CPU refill across queued draws

Select **rdp.queued-draw-refill-crossover** on demand or send `RUN 1542`
followed by `RAW 1542`. QDR1 primes a resident RGBA16 texture, keeps SP halted
through the measured interval, and offers two generated no-Z shaded,
textured rectangles in one mapped range. A control replaces the second
triangle's 20 qwords with NoOps and preserves START, END and the final
FullSync. Visible NTSC scanout starts from the same halfline transition
in all visits. The packet retains both VI edge stamps, actual END offer
stamps, and the pre-launch and settled RI words.

The sampler runs at `0x801ea000` from a dedicated overlay. Both CPU
treatments read `0x80422800` at the same LW instruction. The warm visit
seeds the demand's own tag. The clean-refill visit seeds the same index
with the alias at `0x80424800`. Tag, dependent result and Count are
preserved per access. Each quiet visit measures one load. Separate
raw MI.DP visits use up to four 96-Count-spaced loads at adjacent
16-byte lines to make a small cumulative effect observable.

Independent one-shot pixel visitors read the late predecessor word
and the first sampled successor row. The CPU's access can be compared
with that public color transition. It cannot directly timestamp when
the GPU starts the triangle. Other visits retain one-shot CURRENT,
a sparse terminal-CURRENT bracket or a sparse raw MI.DP bracket.
The decoder keeps left-censored endpoints when the first poll already
sees the event. It reports signed refill-minus-warm intervals and the
successor interaction within matching measured END apertures. The test
grades tag, payload, render, guards and acknowledgement. Its timing
checks use the direct-console terminal CURRENT bracket and one-sided
successor publication bounds. The signed CPU and MI.DP interactions
remain diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 qdr1.z64 1542
python3 -B tools/check_queued_draw_refill.py cold-a/mailbox.bin cold-b/mailbox.bin --rows
```

### SMP1 incoming SP rows into DMEM and IMEM

Select **sp.imem-dmem-pressure** on demand or send `RUN 1543` and
`RAW 1543`. SMP1 compares 320-byte DMEM, 408-byte DMEM and IMEM,
and 544-byte DMEM and IMEM with NTSC RGBA16 and H_START closed.
The 408-byte companion opens H_START with the DPC parked and then
repeats with the same generated resident-texture draw list already
offered. Independent visits measure terminal CURRENT and raw MI.DP.

Each visit uses 64 RSP-issued single rows, alternating the source
between `0x460040` and `0x460440` within one 2 KiB page. The length
offer is at RSP PC `0x530` and the first BUSY read is at `0x544`
in all live arms. Destination offset `0x800` is the same in the two
local banks. The resident instructions at `0x500…0x59b` and both
scalar canary reads in DMEM are disjoint from either destination.
The dry arm uses three NoOps in place of DMA programming, with the
same remaining instructions and branch targets. The CPU sampler uses
the same eight dependent LW slots and alternates warm hits or two
clean conflicting lines. It retains CPU load counts and tags.

The packet retains the VI edge, actual END and HALT release brackets,
raw SP and DP interrupt observations, cursor snapshots, all per-row
BUSY ordinals, and the guards of both local banks plus the full
worker, source, color, and depth hashes. Compare Count independently
of the BUSY ordinals. An IMEM transfer can leave fewer opportunities
for the RSP to reach the polling instruction while it is active.
RI is sampled before launch and after SP and DP settle. Signed
comparisons retain the intersecting launch apertures and the initial
RI words. The timing grade uses the dry-adjusted closed-beam CPU
pressure contrasts and the warm 408-byte destination contrast.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 smp1.z64 1543
python3 -B tools/check_sp_imem_pressure.py cold-a/mailbox.bin --check --rows
```

### DSW2 moving depth span widths

Select **rdp.moving-depth-span-width** on demand or send `RUN 1545`
and `RAW 1545`. DSW2 uses the generated DSW1 texture, nearer-depth
ramp and split color/depth placement. It offers 16 mapped draws in
one range with a final FullSync. The command buffer starts at
`0x500000`, color at `0x508000` and depth at `0x730000`. All visits
use visible NTSC scanout and the same measured halfline-192 opening.

The 20-row bands have nominal widths of 12 or 16 pixels. Both edges
have a step of 0, 1 or 4 pixels per row and start on an aligned pixel
or one pixel to its right. Every geometry uses far and near Z clears
with identical command bytes. The 32-row profiles add the three
aligned 16-pixel bands and a 16-pixel taper using far and alternating
far/near rows. The packet retains each row's nominal left and right
edges, observed pixel and qword masks for both surfaces, full output
hashes, and guard and acknowledgement witnesses.

The sampler records first qword, half triangle, first triangle,
mid-list, FullSync position and terminal CURRENT on one visit and
raw MI.DP on a separate visit. Each visit retains the beam and END
brackets and the pre-launch and settled RI words. The decoder reports
signed intervals within reciprocal cohorts. For comparable moving
bands it also interpolates each endpoint from the two stationary
alignments, weighting either nominal or swept qwords. These weights
describe geometric coverage. They do not measure RDRAM requests.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsw2.z64 1545
python3 -B tools/check_rdp_moving_depth.py cold-a/mailbox.bin --check --rows
```

### LCP2 LoadBlock joint cadence

Select **rdp.loadblock-joint-cadence** on demand or send `RUN 1546`
and `RAW 1546`. LCP2 uses LCP1's four 2,048-byte RGBA16 LoadBlock
groups at DXT 256 and the corresponding slot-masked list. It keeps
the open NTSC halfline-192 launch, mapped command and surface addresses,
texture offset, and the fixed CPU deadline. The unchanged scratch
sampler at `0x801ea000` uses the same eight dependent LW slots for
warm data and alternating clean replacements.

The RSP visits 40 slots in all arms. The local arm has no DMA.
The full arm reads a 320-byte row in every slot. The alternating
arm reads on slots 0, 2, …, 38 and the dense arm reads on slots
0…19. Both reduced arms read the same 20 donors in order, beginning
at `0x460000` with a 512-byte stride and a common DMEM destination
at `0x400`. The first length offer is at RSP PC `0x52c`. Subsequent
offer sites are 24 bytes apart. All arms use the same call and return
slots and retain the nominal LCP1 period. The program counts each
real offer and waits for BUSY to clear after each slot.

Each reciprocal pass pairs upload and masked commands, warm and
refilling CPU, and all four SP schedules. The quiet visit supplies
settled DPC_TMEM for scoring. Other visits bracket terminal CURRENT,
raw MI.DP, the mid-window TMEM read, the first SP marker and the SP
BREAK interrupt. The packet retains actual beam and launch brackets,
CPU completion and load count, SP slots, reads and overruns, settled
payloads, and guards. RI is sampled before launch and after drain.
The timing grade uses masked-adjusted quiet TMEM and the joint
penalty after subtracting the separate CPU and SP penalties.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcp2.z64 1546
python3 -B tools/check_loadblock_pressure.py cold-a/mailbox.bin --check --rows
```

### LCP3 LoadBlock CPU refill spacing

Select **rdp.loadblock-cpu-spacing** on demand or send `RUN 1549`
and `RAW 1549`. LCP3 keeps LCP2's four 2,048-byte RGBA16 uploads,
the corresponding slot-masked list, visible NTSC halfline 192, and
the same mapped END and SP release targets. The RSP either runs the
local sham or reads 40 successive 320-byte rows at the original offer
sites. The test retains the number of offers and any BUSY overruns.

The scratch sampler runs the same eight dependent LW instructions at
the same PCs for every arm. The warm control uses two resident lines at
`0x422800` and `0x422810`. The clean-refill arms use `0x422800` and
`0x424800`, which share a D-cache index. The links walk words within
each line to vary how often they change tags. With A and B denoting the
two lines, the post-priming cycles are:

| Profile | Eight LW slots | Refill slots (zero-based) |
| --- | --- | --- |
| Warm | ABABABAB | none |
| Full | ABABABAB | 0–7 |
| Half, even | AABBAABB | 0, 2, 4, 6 |
| Quarter, even | AAAABBBB | 0, 4 |
| Half, clustered | ABAAABBB | 0, 1, 2, 5 |

The half- and quarter-rate arms wait at least 224 Count between block
openings. The even and clustered layouts vary spacing within each block.
The warm and full-rate arms run continuously. The unpaced pilot showed
why the gate is needed. Blocks with more hits took less time, leaving
their realized cold-load rate close to the full-rate control.

The packet reports completed LW blocks, their refill-slot mask, and
the number of executed cold loads implied by the checked links and
opening and closing tags. These are CPU cache replacements. The test
does not observe when each request received a memory grant. The fixed
deadline can yield different numbers of completed blocks across arms.

Two reciprocal passes cross CPU spacing, local/full SP, and masked
versus uploading commands. Separate visits retain quiet settled TMEM,
terminal CURRENT, raw MI.DP, an intermediate TMEM cut, the first SP
marker and the SP BREAK interrupt. The decoder reports
upload-minus-masked and joint-minus-singles differences at overlapping
launch apertures, with executed refills in each arm. It flags comparisons
where the RSP had to extend a slot to finish DMA. The guest grades
the original warm/local upload and quiet masked timing controls. The
spacing contrasts are diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcp3.z64 1549
python3 -B tools/check_loadblock_pressure.py cold-a/mailbox.bin --check --rows
```

### LCP4 LoadBlock SP donor placement

Select **rdp.loadblock-sp-bank-placement** (#2425) on an NTSC console
with the Expansion Pak. The full scope is parameter 1. It repeats
LCP3's four 2,048-byte mapped uploads at DXT 256 and their slot-masked
partners, with warm or continuously refilling CPU and local or incoming
SP. The original LCP3 spacing case remains separately selectable.

The 40 incoming rows begin at `0x460000` in the CPU aliases' 1 MiB
address region, `0x240000` in base RDRAM, or `0x560000` in the texture
source's 1 MiB region. All three start at offset zero within a 2 KiB
page, with 512-byte stride and identical 320-byte payloads in the same
order. The texture source remains `0x57d1c8`. The comparison groups
addresses by their physical locations and leaves internal bank mapping
open. The RSP length, count and skip fields and the local destination
are independent of the donor address.
[Nintendo RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The full scope retains reciprocal visits for the original observers
and two independent register-only CPU cuts, targeted 3,000 and
8,200 Count after the programmed release. The cuts change the
sampler's deadline immediate at the same PC. The quiet full-window
visits keep LCP3's original deadline. Compare the actual release
and CPU close brackets to the separate raw SP interrupt visit before
interpreting either short window. The packet retains completed CPU
loads and implied clean refills, SP reads and overruns for both
upload and mask, VI and RI snapshots, and settled donor, DMEM, texture,
surface and ACK guards. The full scanout buffer is checked in eight
sequential slices outside the timing windows.

Default runs eight quiet visits. It compares full-rate CPU refills with
local and active SP for all three donors, and runs the original masked
and warm-upload controls. The guest scores signed CPU refill and TMEM
contrasts, including the change in the SP surcharge between placements.
The full scope also scores the mask-adjusted joint interaction.

The decoder pairs each donor's SP-minus-local result and subtracts
the original placement's contrast only at a common END and release
aperture. For full visits it also retains the upload-minus-mask
interaction after subtracting the CPU-only and SP-only costs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcp4.z64 2425 1
python3 -B tools/check_loadblock_pressure.py cold-a/mailbox.bin --check --rows
```

### LCP5 LoadBlock SP length steps

Select **rdp.loadblock-sp-length-steps** (#2426) on an NTSC console
with Expansion Pak. Parameter 1 runs 144 visits in reciprocal order.
The SP uses the LCP3 worker and the LCP4 original donor address,
`0x460000`, with a 512-byte stride and local destination `0x400`.
The local sham and 320-byte read anchor a sweep through 120, 128,
136, 144, 248, 256 and 264 bytes. Each row is within one 2 KiB page.
The worker visits all 40 offer slots in every arm and records any
slot extended by BUSY. Count and skip are zero. The length field is
the number of bytes minus one, with eight-byte granularity. [SGI RSP Programmer’s Guide, DMA Addressing Bits](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=97)

The crossed controls preserve the 2,048-byte uploads or their
slot masks, warm or alternating clean CPU loads, and the visible
halfline-192 END and release apertures. RI_LATENCY retains the
programmed value, sampled once before the first visit and once after
the last. Every arm verifies the last transferred DMEM prefix, its
untouched suffix, donor and local guards, final addresses, and RDP
output and ACK. The quiet visits measure settled TMEM and full-window
CPU work. Separate visits move only the CPU deadline to near +3,000
Count from release and preserve the actual close stamp and load count.

The decoder subtracts the matching mask from the upload at each
length. It then subtracts the local-SP arm to measure the SP effect
for warm and refilling CPUs, and differences those two effects to
remove the single pressures. Adjacent-length comparisons report the
change for eight more bytes per descriptor in a common aperture.
The measured change covers the whole 40-slot workload, with
individual RI grants unobserved.

Default uses eight quiet visits at local, 128 and 136 bytes. It scores
the 128→136 warm and joint TMEM increases with the local mask and
upload controls. The full sweep also scores the mask-adjusted
256→264 increases. The smaller eight-byte steps and CPU progress
deltas remain diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcp5.z64 2426 1
python3 -B tools/check_loadblock_pressure.py cold-a/mailbox.bin --check --rows
```

### QRV1 queued draw row visibility

Select **rdp.queued-draw-row-visibility** on demand or send `RUN 1547`
and `RAW 1547`. QRV1 uses QDR1's generated 96×48 rectangles and
resident RGBA16 texture, at the same color, depth, texture and scanout
addresses. The mapped list has one slot between the two shaded and
textured no-Z draws. It contains either PipeSync or NoOp. The list
length, command addresses and END aperture stay fixed. The primer
chooses other mode `ef882c3f/005041c8` or `ef882c3f/00552048`
before the timed offer. The SP stays parked.

The installed QDR1 sampler at `0x801ea000` brackets one uncached
RGBA16 LHU per marker visit. Both draws are sampled four pixels from
their left edge, at row offsets 0, 24 and 47. Every crossed mode has
the same programmed ages for a given marker, with finer spacing
around the last predecessor and first successor rows. Two reciprocal
orders retain actual Count and VI brackets, the initial and settled
RI words, raw pixel data, expected rendered extents and surface
hashes, guards, and acknowledgement. Terminal CURRENT and raw
MI.DP are sampled on separate visits with no color read.

The decoder uses a clear sample's issue stamp as the lower bound
and a painted sample's return stamp as the upper bound. Each stamp
is relative to the bracketed END. It retains censored and inverted
intervals from independent visits. The timing grade uses one-sided
hardware row visibility constraints and separate CURRENT and MI.DP
windows. Use the signed row spans and last-to-first boundary to
compare publication across modes and sync treatments.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 qrv1.z64 1547
python3 -B tools/check_queued_row_visibility.py cold-a/mailbox.bin --check --rows
```

### QRV2 color row granularity

Select **rdp.color-row-granularity** on demand or send `RUN 1551`
and `RAW 1551`. QRV2 uses QRV1's two generated 96×48 draws,
surface and texture addresses, no-Z `ef882c3f/005041c8` mode, NoOp
slot, open VI, parked SP and fixed END aperture. The sampler is
the same installed image. Each marker visit performs one timed
uncached LHU and retains its issue and return Count stamps.

The first draw is sampled at x+4, x+48 and x+88 on rows 0, 24 and
47. The three columns in each row use the same Count grid on
separate visits. Left-only markers on rows 12 and 36 sample the
row cadence. The matrix runs forward and in reverse. Separate
visits retain terminal CURRENT and raw MI.DP. Each arm checks the
settled color, unchanged depth, parked SP, command and surface
guards. The guest retains QRV1's timing checks for the three
original left markers and the two device visitors.

The decoder bounds visibility with the latest clear issue and
the earliest painted return at overlapping END apertures. It
retains censored and inverted bounds and the raw pre-launch RI
word. It reports signed column deltas by reciprocal visit and
also by matching beam and pre-launch RI across the two passes.
Middle minus linear subtracts the predicted time at x+48 on a
straight line in X between the x+4 and x+88 intervals. Negative
bounds put the middle ahead of that prediction. These intervals
describe CPU-observed visibility and include the duration of
the uncached access.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 qrv2.z64 1551
python3 -B tools/check_queued_row_visibility.py cold-a/mailbox.bin --check --rows
```

### QRV3 color visibility through an SP DMA read

**#2838** reuses QRV2's generated 96×48 draws, NoOp slot, resident
texture, memory placement and visible NTSC scanout. It samples row 24
at x+4 and x+88 of the first draw. The SP reads one aligned eight-byte
qword into guarded DMEM. Separate visits run a one-shot CPU LHU with
SP parked, with the same running RSP and a NOP at its length-offer
slot, and with an eight-byte SP read from a disjoint, untouched qword
in the same RDRAM page. SP-only visits have no CPU framebuffer load
before the draw completes.

The CPU uses QRV2's fixed halfline-192 END gate and releases the resident
RSP after it. A scalar loop sets the requested offset while keeping the
length-write PC fixed. The RSP emits markers immediately before and
after the length write and after its local BUSY wait. Each SP visit
enables just one of these markers to assert MI.SP, which the CPU
observes through Cause.IP2 with exception delivery masked. The CPU
reads raw MI.DP at a separate later aperture in every visit. RI
snapshots precede launch and follow drain.
[RSP Programmer's Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The raw packet keeps the four destination halfwords, SP and DP guards,
command and settled surface hashes, and last-negative and first-positive
interrupt reads. The decoder matches fields, RI snapshots and overlapping
END apertures. The post-offer marker bounds length issue from above.
The post-drain marker supplies an upper bound on the RDRAM sample time.
The lower bound uses the fastest possible execution of the resident
loop from the release stamp. Intermediate grant, transfer and publication
time remain unresolved. The decoder also retains per-halfword visibility
and the raw MI.DP shifts relative to parked SP.

Default runs the clear SP reference, both row cuts at the midpoint,
and the settled SP reference. Parameter 1 sweeps the crossing region
in both orders. The guest checks the clear and settled reference
states, timing brackets, payload guards and final rendering. At the
midpoint it validates each halfword against the clear and settled
values. The observed mixture remains in the packet because the SP
drain bracket can overlap publication.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 qrv3.z64 2838 1
python3 -B tools/check_qrv_sp_visibility.py cold-a/mailbox.bin --check
```

### DSW3 varying thin depth rows

Select **rdp.varying-thin-depth-rows** on demand or send `RUN 1548`
and `RAW 1548`. DSW3 uses DSW2's generated RGBA16 textured 0F
mode, resident texture, split color and Z placement, and original
fixed sampler. Every arm offers 16 draws and a final FullSync at
the shared open halfline-192 launch. Color is at `0x508000` and Z
is at `0x730000`.

The 8-to-1 tapers cover 12 or 24 rows. The left edge is stationary
or advances one pixel per row. The right-edge slope narrows the
nominal span to within 23 units of 16.16 precision of one pixel
at the final row. The 24-row cases also include a half-pixel shift
and a 16-to-1 width control. Every geometry has far-clear passing
and near-clear rejection visits using the same command bytes.

The mixed-height cases draw eight 12-row and eight 24-row tapers
on disjoint footprints, in blocks or alternating. Each footprint
retains its own depth ramp. Both schedules keep the full coverage,
settled surfaces and END identical. The mid-list cut observes
different prefixes of those schedules. The terminal and raw IRQ
cuts compare equal full coverage.

The packet retains each row's nominal 16.16 edges, observed color
and Z pixel masks, observed qword masks, surface and command
hashes, guards, and the realized launch aperture. The decoder also
reports a geometric qword count for the subpixel sweep. The
geometric and observed masks describe coverage. Physical request
ownership remains unmeasured. Intermediate and terminal CURRENT
come from a separate visit from raw MI.DP. The ROM grades coverage,
payload, command, phase, interrupt and guard witnesses. Signed
timing is retained for comparison without a timing threshold.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsw3.z64 1548
python3 -B tools/check_rdp_thin_depth.py cold-a/mailbox.bin --check --rows
```

### OTP1 split-plane tapered depth

**#2484 rdp.split-plane-opaque-taper** compares DSW3's
`EF882C3F/00442478` mode with `EF882C3F/00552078`. The high word,
generated RGBA16 texture, 320-pixel pitch, split color and Z placement,
parked SP, and halfline-192 launch are shared. The low word changes
the Z mode and blend inputs. Both modes enable Z comparison and
updates. [SGI RDP Command Summary, Set Other Modes](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf#page=28)

The walking 8-to-1 taper covers 12 or 24 rows. The list holds one
triangle or 16 consecutive triangles with DSW3's descending Z ramp.
A byte-matched NOP list controls command service at each size.
Far and near depth fills cover the all-pass and all-reject cases.
The mixed fill sets even pixels near and odd pixels far. The RDP
fills the active band in both planes to seed the hidden bits, and
the exterior and plane guards remain canaries across the sweep.
The packet retains geometry coverage, expected passing pixels and
words, observed color and Z masks, and the settled plane hashes.

The compact test records raw MI.DP, terminal state and ACK in each
selected arm. `RUN 2484 1` adds the full matrix in reciprocal orders
and observes first and terminal CURRENT separately from the raw
interrupt. A first poll can bracket several command landmarks.
The decoder preserves the observation apertures and reports signed
intervals for a longer taper, additional triangles relative to the
byte-matched NOP stream, and the low-mode-word change.
The ROM checks that the added 12 rows of the all-pass opaque
train cost more raw-IRQ time than the short train after subtracting
its NOP control. The full matrix checks that relation for both modes.
[SGI RSP Programmer’s Guide, command intake](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=100)

Use `RAW 2484` to export a visit set. Run
`python3 -B tools/check_rdp_opaque_taper.py packet.bin --contrasts`
for the paired intervals or add `--json` for raw samples and masks.

### DSW4 depth interior edge

Select **rdp.depth-interior-edge** on demand or send `RUN 1550`
and `RAW 1550`. DSW4 uses DSW3's resident texture and RGBA16
0F mode, split color and Z planes, visible halfline-192 launch,
and one END for 16 triangles followed by FullSync. The triangles
are 24 rows high, from row 8 through row 31. The major edge
starts at X=32. It is vertical or shifts by half a pixel per
row. Horizontal reflection reverses the major edge's direction
and switches which edge is left.

The minor edge starts at the major edge, reaches an 8- or 16-pixel
span at row 12, and meets the major edge again at the bottom
to within the encoded slope precision. The 8-pixel case also peaks
at row 4 with the same nominal area of 96 square pixels. With a walking
major edge in this early-peak control, the two minor segments
point in the same screen-X direction while the relative span
still grows and shrinks. The packet records the encoded 16.16 slopes
and midpoint coordinate, and observed RGBA16 and Z pixel and qword
masks for each row. Discrete coverage may vary with edge position
even at equal nominal area.

Both reciprocal passes use paired far-clear and near-clear visits.
The guest checks the expected interior and outer coverage, settled
depth, unchanged rejected pixels, command and surface consistency,
launch brackets, and drain and IRQ guards. The fixed sampler
captures first-command, mid-list (eight draws), FullSync and
terminal CURRENT cuts. Separate visits bracket raw MI.DP. Signed
timings are diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsw4.z64 1550
python3 -B tools/check_rdp_depth_interior.py cold-a/mailbox.bin --check --rows
```

## VRV1 same-page refill and dirty victim under scanout

Run `RUN 1582` followed by `RAW 1582` on an NTSC Expansion Pak
console for the reciprocal sweep. Default #1583 uses eight visits
at the +1232 and +1264 Count gates. At +1232 the visible excess lands
on the clean victim's third demand and on the dirty victim's second
demand. At +1264 the first demand carries the excess with either
victim. The ROM checks both successors independently and retains the
first-return and combined-tail checks. The full sweep grades the same
zero-gap arms in both visit orders. VRV1 reuses the HRP1
320-wide AA0 beam geometry for a three-load
train. Both video modes keep `H_START=006c02ec`. The control closes the
vertical window and leaves the beam running. Each mode starts after a
field with an empty window, and each pass keeps that mode programmed
across the consecutive sampled fields.
The full sweep repeats each arm in adjacent fields to balance the
observed RI bank bit.

The three cached LWs use physical addresses `422800`, `422810` and
`422820`, with a KSEG1 prime at `422830` before the opening. All four
addresses occupy the same 2 KiB page. The prepared tags for the
replacements are `424800`, `424810` and `424820`. The dirty arm
changes one backing word on the first alias and checks its eventual
writeback. The other two aliases are clean. The resident control retains
the three demand tags. The warmed instructions use the same PCs
with both spacings. The spaced path adds 16 NOPs before the second
load, with both paths executing the same branch and delay slot.

The packet keeps absolute Count and VI_CURRENT read brackets at the
line-192 and line-194 edges, along with the prime bracket and a Count
opening and dependent-use close for each load. For the graded successor
arms, the sampler acknowledges VI at line 190, then brackets the fresh
line-192 compare assertion through CP0 Cause with VI as the sole enabled
MI source. The graded arms prime 72 Count before the gate, then use a
six-clock Count loop to open on the first eligible DPC phase at least
three Count after the gate. The sampler matches each visible visit to the empty visit
with the same state, gate and repeat index. Their first opening and
prime return must have common apertures relative to the compare edge.
Data stores, tag inspection and RI samples are outside the measured
train. The decoder preserves the raw stamps and fits the field period
for wider observational sweeps. RI agreement remains a separate witness.

The VR4300 write buffer can retain a dirty victim while the pipeline
continues. The CPU manual describes that behavior and critical-word
restart. VI takeover is measured by the difference between the first
return and the following intervals. [VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/check_vi_refill_victim.py vrv1.bin --check --rows
```

### MWF1 mixed CPU walk with drained, frozen and live graphics

Run `RUN 1586` and `RAW 1586` for the full sweep. Default #1587
runs its compact live and frozen comparison at the existing +62 Count
launch shift. Both use a dedicated
overlay and the same warmed sampler in cache-pressure scratch.
The 64-step walk executes one cached dependent word load and one
call to a fixed 32-byte target per step. In the mixed case both
are replacements. The prepared data victims alternate between
clean and dirty, and the same irregular instruction gaps separate
the load dependency from the target call in all arms. The first
four steps retain separate Count stamps for the load opening, its
dependent return, and its successor return. The sampler writes
these stamps and reads tags outside the timed walk. The line
and tag geometry follows the VR4300 cache definitions. Count
increments at half the processor clock.
[VR4300 manual §11.2–11.3](https://hack64.net/docs/VR43XX.pdf#page=275) ·
[VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The generated 64-triangle textured Z list and its FullSync occupy
physical `0x500000…0x502c08`, with color at `0x508000` and depth
at `0x3c8000` on opposite sides of 4 MiB. The frozen visitor
offers the list with FREEZE set and leaves it held for the entire
CPU interval. CURRENT must be stable and below the accepted END.
PIPE_BUSY and DMA_BUSY are recorded at both edges because those
bits can stay set in the frozen state. After the CPU walk a
separate color/depth witness checks that the first covered words
are still clear. Thaw then renders the same list and asserts
a fresh raw MI.DP. The drained arms have already completed and
acknowledged FullSync by the walk. The live arms offer END at the
same line-192 gate as the frozen arms and record nonterminal
CURRENT and PIPE_BUSY at both cuts.
[RDP command and status registers](#rdp-command-interface)

The SP-only and joint arms release the SCA1 read/write loop from
IMEM `0x500`, with 32 groups. Each group reads 320 bytes and writes
two pairs of 8 and 176 bytes. The RSP source and destination start
at `0x460000` and `0x470000`. They remain disjoint from the
command and surface rows. The SP-only comparison uses a drained
copy of the same draw. The full sweep supplies equal-length
drained NOP and NOP-plus-SP controls, a 62-Count CPU opening shift,
settled open and closed H_START, and both visit orders. The unshifted
closed-H_START mixed group opens 16 Count earlier to keep the SP-only
arm within the earlier service interval. The VI
origin stays at `0x560000` with 320-wide NTSC RGBA16. The sampler's
first and last device reads occur outside the CPU interval. The
packet retains Count brackets, RI endpoints, actual SP cursor and
status, terminal CURRENT, raw MI.DP, and final payload, surface
and acknowledgement witnesses.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mwf1.z64 1586
python3 -B tools/check_rdp_mixed_walk.py mailbox.bin --check --rows
```

## RFC1 adjacent command rewrite and FREEZE

ID 2491 offers one mapped qword. The CPU issues four consecutive
KSEG1 stores from warmed cached code, in order to DPC_START, DPC_END,
the first command word, and DPC_STATUS.SET_FREEZE. Word two remains
zero. The same addresses hold the opposite edit and unchanged controls.
Other visits put the rewrite 16 or 64 instruction slots before START
or move START/END 16 or 64 slots before the original offer position.
Independent live controls replace SET_FREEZE with a NOP at the same PC.
The source is physical `0x1f7000` in reserved RDRAM scratch.

The CPU warms the phase runway and then watches a stock RI BANK
transition. It retains the transition's Count bracket, both RI values,
the launch phase, and the issue window around the four store slots.
The fixture leaves SP halted and VI off. CURRENT is the first device
read after the train, followed by STATUS and raw MI. A second snapshot
reads the same registers after a fixed wait. After CLEAR_FREEZE the
CPU polls raw MI.DP to a bounded deadline and independently checks
terminal CURRENT, START, END and STATUS. It retains the complete
backing qword and its guards before and after. A quiet MI.DP at the
poll deadline identifies a NOP only when the range has drained.

The VR4300 manual describes how uncached stores enter the write
buffer. The RDP and RSP guides define FullSync and the DPC FREEZE
masks. The console's read apertures bound CPU-visible events.
[VR4300 User's Manual, §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
· [SGI RDP Command Summary, Sync Full](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf#page=41)
· [RSP Programmer's Guide, DPC status writes](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=91)

Default visits both BANK directions at two Count phases and uses
all twelve treatments. Parameter 1 uses all six phases in each
BANK direction and reverses the visit order. The ROM scores the
command choice, early and held cursor state, FullSync response after
thaw, drain and guards. The raw observations keep all of those
witnesses independently available.

[Original-console qualification](qualification/rdp-commands.md#rfc1-adjacent-command-rewrite-and-freeze)

```sh
# USB: RUN 2491 00000001, then RAW 2491.
python3 -B tools/scope_mailbox.py select accu64.z64 rfc1.z64 2491 1
python3 -B tools/check_rdp_first_command_rewrite.py raw.bin --json rewrite.json
```

## DRO1 ordered read after a mapped DPC offer

ID 2492 reuses RFC1's warmed START/END/RAM edit/FREEZE quartet.
Every visit starts after an identical FullSync primer has drained
and its IRQ has been acknowledged. SP stays halted and VI stays
off. The offered range is empty or contains one initially zero
qword. The CPU stores the FullSync word at physical `0x1f7000`
or at disjoint scratch `0x1f7040` in the same 2 KiB page.

Separate visits issue CURRENT or RI_REFRESH at the same cached
load PC, `0x801a6334`. The drained controls issue only that load
in the timed window. In the gap visits the store quartet moves
earlier by whole 32-byte I-cache lines. The first load stays at
the same PC. The sampler compensates the BANK-relative offer
age and launch phase, and records the actual Count apertures
and stock RI samples. The quartet has no intervening reads.
[VR4300 User's Manual, §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
· [RSP Programmer's Guide, DPC status writes](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=91)

The ROM checks the first read, held CURRENT and FREEZE, raw MI.DP
through thaw, final drain and both sets of backing guards. It also
scores the pre-store-to-return and issue-to-return brackets.
Default runs 72 visits across both BANK directions, two launch
phases and gaps of 0 and 32 issue slots. Parameter 1 runs 816
visits across six phases, four gaps (0, 8, 16 and 32) and both
visit orders. The decoder retains each raw value and subtracts
controls within the same phase, BANK direction and visit order.

[Original-console qualification](qualification/rdp-commands.md#dro1-ordered-read-after-a-mapped-dpc-offer)

```sh
# USB: RUN 2492 00000001, then RAW 2492.
python3 -B tools/scope_mailbox.py select accu64.z64 dro1.z64 2492 1
python3 -B tools/check_rdp_ordered_read_drain.py raw.bin --json drain.json
```

### DRO2 independent CURRENT publication

Parameters 2 and 3 retain the same mapped addresses, cached offer and
first-read PCs, and the BANK-relative phase gate. Parameter 2 uses the
original CURRENT or RI_REFRESH first read. Parameter 3 replaces all three
early RCP reads with register operations and keeps the first ordered CPU
read at the later held snapshot. The gap of 0 or 32 issue slots, real or
empty range, same-address or disjoint edit, and both BANK directions run
in forward and reverse order. The original Default and parameter 1 keep
their independent DRO1 grade.

The CPU brackets clearing SP HALT with Count and a pre-offer SP_STATUS
read. The RSP executes 248, 256, 264, 272 or 284 straight-line NOPs from a
selected aligned PC, then reads CP0 DPC CURRENT at SP PC `0x600`, stores
the value locally and executes BREAK. Matched sham visits substitute a
register instruction at the same PC. A halted visit retains the same
CPU layout. The nominal slot ages use the RSP-to-CPU clock ratio and the
release bracket, leaving the DPC read's internal sample and any RSP
instruction stall unresolved.

In the cached-tail visits a Count-bracketed Cause.IP2 tap near +40 and
another near +96 Count from the pre-store stamp precede the first ordered
CPU read. MI masks only SP and CPU interrupt handling stays disabled.
A positive Cause sample bounds completion of the RSP read and local
store, which precede BREAK. Each record keeps the raw CURRENT, actual
release and CPU cut stamps, RI state, held and terminal DPC state, IRQ
and ACK, and command and SP-local data guards. The ROM scores those
functional and ordering checks. For the phase-0 CPU openings it scores
the ordered return and cached tail in Count, including each matched
real-minus-empty contrast. The ordered CURRENT must equal the offered
end. With the qualified release bracket, RSP slot 248 must show the
primer's terminal cursor, 256 and 264 must show START, and 284 must
show the offered end. Slot 272 accepts START or the offered end.
The separate late launch class at slot 256 remains observational.
Aperture, CPU value and RSP value faults have separate result bits
`0x400`, `0x100` and `0x200`. Timing-only failures retain their Count
verdict. The extended sweeps are explicitly selected.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
· [SGI RSP Programmer's Guide, DPC registers](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=91)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dro2-ordered.z64 2492 2
python3 -B tools/scope_mailbox.py select accu64.z64 dro2-deferred.z64 2492 3
python3 -B tools/check_rdp_independent_publication.py ordered/mailbox.bin --deferred deferred/mailbox.bin
```

### DRO3 RAM write and early FREEZE isolation

Parameter 4 uses the same mapped START and END, launch phase, RI BANK
directions, visit orders, and RI-first PC as DRO2. It offers an empty
range or one safe NOP. The optional RAM write targets physical
`0x1f7040` in the command's 2 KiB page or `0x1f7840` in the next page
of the same 1 MiB bank interval. A register sham occupies the same slot.
The long gap includes a two-issue-slot shift of the write with the
early FREEZE PC and RI load PC held fixed.

Real offers retain the timed FREEZE store with either an initially
idle or a pre-frozen DPC. A separate pre-frozen empty control replaces
the timed FREEZE store with a register instruction. Bare real offers
stalled at START and passed END during recovery, including with a
safety FREEZE after the first RI read or with only an initial FREEZE.
The command page uses safe NOP words, with the primer cleared and
backing guards in the ignored low words. The packet retains initial
STATUS, the held CURRENT and FREEZE checks, raw MI.DP through thaw,
terminal START/END/CURRENT, and both write guards. The ROM scores the
empty return, the matched real-minus-empty delay, and the timed
FREEZE-minus-sham delay for pre-frozen empty offers.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dro3.z64 2492 4
python3 -B tools/check_rdp_ordered_write_isolation.py isolation/mailbox.bin
```

### DRO4 write placement and FREEZE order

Parameter 5 uses the DRO3 long gap and fixed START, END and RI load
PCs. Every offer retains a timed FREEZE. The setup holds VI off and SP
halted, selects the same phase in both BANK directions, and crosses
initially idle and pre-frozen DPC states in both visit orders. An
Expansion Pak provides the separate-device placement.

| Edit word | Position relative to command `0x1f7000` |
| --- | --- |
| `0x1f7040` | Same 2 KiB page |
| `0x1f7840` | Next 2 KiB page in the same 1 MiB bank interval |
| `0x0f7040` | Other 1 MiB bank interval in the same 2 MiB device |
| `0x5f7040` | Same low 21 bits in an Expansion Pak device |

The fixture completes uncached command and target reads in that order
after the BANK edge and before the offer gate. The reads use the same
addresses and values in the real and empty visits of each pair. The
packet records their Count bracket, the RI read, the programmed edit
and FREEZE PCs, and the held and terminal DPC and IRQ state. Checked
backing words confirm the write appeared at the selected address.

Slots are indexed from START, with END in slot 1. The placement
crossover uses edit slot 2 and FREEZE slot 3. The same-page spacing
crossover also places the edit in slots 4 and 6 with FREEZE in slot 3.
Separate visits move FREEZE to slot 5 at edit slots 2 and 4, with a
matching write sham at each FREEZE position. The ROM scores the paired
real-minus-empty timing with each supported aperture and keeps the
order interaction available in the raw packet. The exact write commit
and DPC fetch clocks remain outside the CPU apertures.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dro4.z64 2492 5
python3 -B tools/check_rdp_ordered_write_bank.py bank/mailbox.bin
```

## Numeric coverage and blender results

[Rows 2650–2673](rdp-alpha-coverage.md) check fractional sample masks, coverage
write modes, alpha modulation and comparison, and one/two-cycle blender
muxes and arithmetic against independent numeric references.

## LoadTLUT packing and boundaries

[Rows 2800–2802](rdp-tlut-load.md) score all 4 KiB of TMEM after one-row
palette loads, including untouched holes, bank splitting and address wrapping.

## Palette upload layout and reinterpretation

[Rows 2810–2812](rdp-palette-reinterpretation.md) grade exact RGB and alpha
for replicated and distinct-lane palettes, tile-size reinterpretation and
filtered lookup behavior.

## Eight-bit COPY framebuffer

[Rows 2820–2823](rdp-ci8-copy.md) check exact destination bytes, neighbors
and guards for TLUT-enabled CI8 COPY and per-byte alpha-threshold masks.

## RGBA16 alpha, coverage and depth

[Rows 2830–2837](rdp-alpha-depth.md) check fragment admission and storage
with active depth compare/update, including unchanged-color depth writes,
hidden coverage and later occlusion.

### RDRAM service witnesses for RDP request classes

RRC1 (#4026) compares mapped command intake, a single 128-byte RGBA16
LoadBlock, framebuffer traffic, and depth traffic. Every measured
range ends at its one NOP, one LoadBlock, or one shade/Z triangle.
All raster arms use the same triangle words and geometry. The texture
mask preserves the texture primer and replaces LoadBlock with a NOP.
The framebuffer read arm blends from destination memory, while the
opaque draw supplies a plain write control. The three depth modes
preserve the framebuffer path and toggle Z compare or Z update
independently against the disabled control.

The fixture quiets VI across an empty field and stops the beam. The
copied CPU worker warms each I-cache line, loads all plan operands,
primes a separate RDRAM word and opens at a checked phase from the
guarded DPC Count origin. The opening uses the VR4300 Count half-rate
relationship. The worker brackets the END write, fixed dependent LW,
RD_LEN store or tag store, and optional local or DPC sample. It stays
in cached code through the quiet close. The caller reads RI outside
the timed window and appends FullSync after that close.
[Installed worker](../src/rdp/rdp_request_class_program.S)

The CPU and SP offer one request each in separate visits. Their
guarded common targets are on the RHG1 page pair at `0x1d0000` and
`0x1d0800`, with exchanged page assignments. The tested texture or
surface occupies one page. Its early and later witnesses are texels
0 and 32 or the words at the start of raster rows 1 and 6. The SP's
second word and neighboring DMEM guards also establish its payload.
The physical addresses describe the placement in this fixture.

For texture, the copy from TMEM after drain distinguishes the old and
new source words from the preloaded green mask. For framebuffer reads,
the blend output exposes the destination tag. For Z reads, the color
shows whether the near tag rejected the fragment. Known-before and
known-after CPU tag stores calibrate the read inputs. For color and Z
writes, separate CPU and SP reads of the destination have forced
old and new controls. The started-raster visits read CURRENT and
STATUS before issuing the contender, with END already limited to the
single triangle. These retain the intake bound independently of
status and useful pixel or depth data. Separate donor and local SP
tap visits share the same timed offer.

Parameters 1 and 2 exercise the same placements and Count openings in
reciprocal order. Parameter 3 exports the compact Default case. The
ROM scores the guarded outputs, old and new controls, legal tag
states and timed fixture integrity. The packet retains Count windows,
DPC status and progress, TMEM and pipe counters, CPU and SP results,
and the eventual framebuffer, texture and depth tags. Output and
cursor visibility bound progress. A first RDRAM grant needs a direct
witness within that bound.
[Packet decoder](../tools/check_rdp_request_class.py),
[original-console qualification](qualification/rdp-raster.md#rrc1-rdp-request-class-witnesses).

### Tagged RDP operand and output publication cuts

RTI1 (#4042) extends the RRC1 measurements with one eight-byte
SP DMA write to RDRAM. The CPU issues SP_WR_LEN with the RSP
halted, at the same installed PC in both gate orders. The guard's
DPC Count origin selects the opening phase. The cached sampler
brackets a rising RI BANK, primes a disjoint word and dispatches
the preloaded END, WR_LEN and optional read schedule from registers.
For each target, the disjoint writer uses the same tagged qword
at offset `0x740` of the same 2 KiB page. VI is stopped after an
empty field. The matched writer-off arm runs the same schedule.

The blend uses RRC1's memory-color mode. The first covered
word is at X=6, so it shares a qword with the untouched X=4,5
word. The untouched word provides a donor-publication marker.
The covered word can retain the old-input blend `0x035e`, the
new-input blend `0x7b40` or the raw red donor `0xf801`, with
the coverage bit ignored for color comparisons. A raw-red
final word identifies the last writer. A separate in-flight
color tap can catch the blended result before such a write.
The Z arm writes the depth qword and reads the compare outcome
in the separate color plane. The texture arm preserves isolated
LoadBlock and the resident-TMEM NOP control. A copy after
FullSync exposes the loaded texels.

Only one independent tap enters a timed visit. CURRENT and
STATUS measure intake and the started-raster control. Other
visits observe the donor word, the operand or color word,
SP_STATUS, or the SP address. The reciprocal scopes retain the
actual intervals and report which CURRENT=END visits bound
intake before a matched write. The CPU offers FullSync after
the timed window and records raw MI.DP before acknowledging it.
Spans outside the tagged lanes and guards remain checked.

Early and late writes calibrate the signatures and the ROM
scores the settled controls, intake checkpoints and selected
operand landmarks. Raw cuts through the transition preserve
mixed or overwritten words. The compact Default path keeps
both parcels, directions and guarded phases. Parameters 1
and 2 exchange visit order and page phase. Parameter 3
exports the compact packet.
[Nintendo 64 Programming Manual, Chapters 3 and 13](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=45) ·
[RSP Programmer’s Guide, RDP command intake](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=100)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rti1-forward.z64 4042 1
python3 -B tools/scope_mailbox.py select accu64.z64 rti1-reverse.z64 4042 2
python3 -B tools/check_rdp_tagged_input.py --check mailbox.bin
```
