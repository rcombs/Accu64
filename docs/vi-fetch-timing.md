# When VI line-buffer predictions fail

The [overwrite model](vi-line-buffer.md) predicts what completes if
every triggered fetch reaches its intended bank. Three effects matter
near the limits.

* The X scaler can skip an entire eight-byte group. That removes a
  trigger even when there is time for a transfer.
* The last block can straddle a bank change. One row can go to the
  other bank while the center lands where expected.
* A sequence of triggers can demand more memory service than is
  available. Adding CPU reads moves the failure boundary.

The first effect is in the [predictor](../tools/vi_line_buffer.py).
The next two have measurable boundaries and counterexamples below.
They remain observations. [Tests 2711–2719](#self-scoring-scanouts)
score the predicted stopped state with ample time between requests.

## First fetch selection with another RDRAM requester

VFP1 (4027) uses one RGBA32 replicate scanline with pitch 320, X
increment 512, Y increment and both offsets zero, and V [161,163).
H [96,196) selects the ordinary window. H [128,228) shifts it by 32
dots at the same width. The matched empty-window visit uses V
[161,161). The first block starts at the VI origin and occupies
diagnostic slots 64–127. The continuation starts 128 bytes later
and occupies slots 0–63.

The CPU replaces the first eight bytes of one block with a single
uncached SD at an observed Count interval. Separate early and late
stores establish the possible tag values. The diagnostic selector
stays at slot 127 during capture. The sampler stops VI at CURRENT
164, then checks two reads of the stopped banks and the payload
guards. The empty window must leave the seeded bank contents intact.
The port and prior bank data are restored alongside the VI registers.
The stopped diagnostic data lanes follow the established [VI bank
tests](vi-output-banks.md#reading-frozen-banks).

The timed image runs at `0x801a8000`. Its schedule and result area
are warmed at `0x801fc000`. Both the compact and on-demand paths
bracket the same adjacent CURRENT 158→160 edge and sample
RI_REFRESH before and after the edge with refresh running. The
packet retains the actual CPU and SP offer brackets rather than
inferring them from the programmed ages. Count increments every
other processor clock. [VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The two physical origins are `0x1b4000` and `0x5b4000`. Relative
to each origin, the short SP transfer starts at `+0x3c0`, the
uncached word at `+0x540`, and the longer SP read used to queue
the short descriptor at `+0x800`. The short read writes eight
bytes to DMEM `0x100`. The longer read writes 1,024 bytes to DMEM
`0x400`. Moving all three sources preserves their low address
bits and page offsets. The fixture makes no assumption about the
device or bank decode for those addresses.

The offered short transfer, its local word, its settled payload,
and the queued-and-busy status have separate observations. A
CPU delay measures return of an unrelated word. A tag gives the
value selected for a VI block relative to the CPU donor write.
Those observations expose no internal VI ready bit, FIFO
occupancy, or grant clock.

### Tagged SP writes across the first two fetches

VFR1 (#4043) keeps the two VFP1 horizontal windows and the same single
RGBA32 replicate line. The head and continuation each have their own
old and new word pairs. A visit changes the first eight bytes of one
block. The original uncached CPU SD remains a control for the CPU-issued
SP write. The RSP stays halted and the outgoing word is preloaded at
DMEM `0x200`. With length 7, count zero and skip zero, the SP descriptor
sends one aligned eight-byte unit when the CPU writes WR_LEN.
[RSP Programmer’s Guide, DMA Interface Registers, pp. 82–84](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)

The VI sources are at `0x1b4000` and `0x5b4000`. The companion sends
the same write to the live word, to the live word with its original
value, or to a disjoint word at offset `0x640` from one of those
origins. The two disjoint cases choose the VI source's own page and
the corresponding location 4 MiB away. Moving that address changes
physical placement and preserves the low address bits. The no-write
control runs a scheduled sham. All visits retain the actual beam and
RI brackets. The diagnostic selector stays parked at 127 through the
single active line. CURRENT 164 stops VI before either bank is read.
The two identical stopped reads, the empty-window control and the
unchanged words identify the retained result before another visible
line can reuse the bank.

Each backing-publication visit uses one uncached dependent LW to the
first donor word. The quiet donor visit supplies the selection result.
Comparing the same donor, placement and opening with the backing tap
shows when the tap changes selection. A separate 1 KiB SP reader queues
an eight-byte successor ahead of the shifted continuation. Independent
SP_STATUS and DMEM taps witness pending and delivered data. The queued
CPU-donor arm has no outgoing SP descriptor. The observed Count
intervals include CPU access response. The fixture does not expose VI
request readiness at a joint grant.

Parameters 1 and 2 reverse the schedule and order of the two placements.
The Default path and parameter 3 run the compact controls. The ROM
scores the early and late tagged reads, the central continuation
crossover for both donors, the empty and disjoint controls, and the
queued SP status/data landmarks. The narrow sweep near selection
remains available as raw observations. See the
[console qualification](qualification/vi-output.md#vfr1-sp-donor-publication-and-vi-fetch-selection).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vfr1-forward.z64 4043 1
python3 -B tools/scope_mailbox.py select accu64.z64 vfr1-reverse.z64 4043 2
python3 -B tools/check_vi_fetch_race.py --check mailbox.bin
```

## Inspect one scanline

```sh
python3 tools/vi_line_buffer.py --ctrl 0x3303 --origin 0x100000 --width 320 \
    --h-video 0x006c02ec --v-video 0x00a100a3 --x-scale 2064 --y-scale 0 \
    --schedule-line 0 --count-per-line 2979.186 --ppm 200
```

The extra `schedule` array describes one zero-based active line.
The ordinary `sources` and optional `slots` still describe the whole field.
For each candidate `k` the tool reports the following quantities.

| Field | Meaning |
|---|---|
| `dot`, `dots_to_end` | Nominal position from line start and distance to H end |
| `bank`, `base` | Bank 0 (lower) or 1 (upper) and center byte address. Null base means the trigger was skipped |
| `unique_bytes` | Union of source groups for this trigger, including AA extensions. A lower bound on payload for independent reads without reuse |
| `count` | CP0 Count interval from the line anchor |
| `gap_rcp` | RCP cycles since the preceding trigger, null for a skip or the first trigger |

The intervals propagate just the supplied clock-rate uncertainty.
The default rate is nominal NTSC with zero added uncertainty. Add the
anchor uncertainty separately for absolute times. A gap between two
triggers has no common anchor error. Neither interval includes arbitration.

## Where requests disappear

In the example above each block is 32 pixels. Candidate 0 is near
line start. Candidate 1 is at H start. Later positions are
`H_START + t` from the [horizontal equations](vi-line-buffer.md#horizontal-selection).
The final allowed `t` is `span + 2 - D`. These are timing references for
the requests. We cannot see the internal launch or grant cycle directly.

Candidate 9 needs a visit to source pixels 256 or 257. At dot 127
relative to H start the accumulator is at 255.984375 pixels. One step
later it is at 258. **No lower-bank request occurs.** Candidates 8 and
10 both target the upper bank, reading consecutive blocks 8 and 9.
The next lower-bank read uses block 10. Here is the stopped result with
only the X increment changed.

| X increment | Last candidate | Skips | Lower source block | Upper source block |
|---:|---:|---:|---:|---:|
| 2048 | 39 | 0 | 39 | 38 |
| 2049 | 39 | 0 | 39 | 38 |
| 2064 | 39 | 1 | 38 | 37 |
| 2128 | 40 | 0 | 39 | 40 |

The original crossing count alone missed the reversal. We froze the
trigger rule before collecting another 360 one-line images with different
spans, X offsets and high increments. Exact matches include all 128 slots.

| Mode | RGBA16, dx 3500–4095 | RGBA32, dx 2049–4095 |
|---|---:|---:|
| 3 replicate | 60/60 | 60/60 |
| 2 integral Y | 60/60 | 56/60 |
| 2 fractional Y | 60/60 | 5/60 |

Each geometry was shared across the three rows. Mode 2 with a fractional
Y needs a second row at every trigger. The [host regression](../tests/test_vi_line_buffer.py)
reconstructs both replicate columns and checks their combined hardware digest.

## Timing evidence independent of stopped bytes

We used CPU reads as a probe of shared memory service. A warmed loop
started just after observing VI_CURRENT 160, read one fixed uncached
RDRAM word 320 times and stamped Count after each read. Code and cached
sample storage were in separate reserved scratch ranges. The loop had
no calls, stack accesses or extra register polling. It competes with
the VI, so we also collected scanouts without it.

With a single active line at V 161–163, the first long interval near the
next line boundary was 77–81 Count in replicate mode versus 57–60 with
an empty V window. Both have a delay there. We use the line boundary
as the block 0 reference and exclude that interval from the following
comparison.

In a second sweep we translated a 560-dot window to H starts 96, 128
and 160. We counted read intervals of at least 25 Count ending between
3150 and 5900 Count after the stamp immediately before the first matching
CURRENT read. Blank reads away from the line boundaries took 20 or 21.
The model predicts the end of a slow interval near

```text
Count per line * (1 + 4 * dot / 3094) + observation delay
```

For RGBA32 replicate at dx 512, the first such endpoints were
3372–3376, 3495–3497 and 3620–3624 Count. The expected shift per step
is 123.25. Across 120 traces, **all 1,820 predicted post-head triggers
had a corresponding slow interval**, in order, with no extras. This
includes the suppressed RGBA16 replicate train at H start 96 and dx 512,
its return at 513, and the missing triggers at RGBA32 dx 2064 and 2560.
The endpoints trailed the formula with zero observation delay by about
17–52 Count. All 120 stopped images matched too.

This correspondence holds for the tested workloads in that sweep.
When the memory system is busy, multiple transfers can overlap one
read interval. Conditional AA can also cause two separated delays.
Counting slow reads alone cannot recover an arbitrary DMA trace.

### Full fetch-train profile

Arguments 5 and 6 of #2717 reproduce the translated train in
the standard ROM. They run the same visits in opposite orders.
Each geometry pairs V [161,163) with V [161,161), both with
320 uncached loads and with register-only waiting. The pitch is
320 pixels. H starts at 96, 128, or 160, with a fixed span of
560 dots. X offset and Y increment are zero.

The profiles include all nine archived geometries. RGBA32
replicate uses X increments 512, 1024, 2064 and 2560. RGBA16
replicate uses 512 and 513. Those six geometries use zero
Y offset. Three RGBA32 controls use Y offset 512, with
AA mode 2 at X increment 512 and modes 0 and 1 at X increment
256.

The copied worker warms its instruction and sample lines
before observing the beam. The timing origin is the Count
stamp immediately before the first matching VI_CURRENT 160
read. The record retains the last miss, first match and stamp
after the match, plus brackets at CURRENT 16, 84, 154, 344 and
500. Their separation bounds Count ticks per line. The timed
loop uses the original load, XOR, Count read and cached stamp
store cadence. The registers and test address are restored
along with both stopped banks. The raw packet carries the
stopped map for every visit, including the register-only controls.

The ROM counts intervals of at least 25 Count whose ending
stamp lies strictly between +3150 and +5900 Count. Within
that aperture the fitted line rate predicts a timestamp
window for each selected crossing, in order. The score
checks disjoint windows and exact event counts, including
zero events in the empty controls and in the H=96 RGBA16
replicate arm at X increment 512. The 32-dot translations
also score the signed shift of the first RGBA32 replicate
event at X increment 512 using the difference of the two
event windows. Line-edge stalls remain in the raw traces
outside that scored aperture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-train.z64 2717 5
python3 -B tools/check_vi_fetch_train.py mailbox.bin --check --json vft.json
```

[Row 2721](vi-output-banks.md#what-still-fetches-while-the-screen-is-black)
uses this same interval detector on either side of a pixel type
change. In a field that began fetching RGBA32, type 1 can leave
the detector quiet while newly written framebuffer data still
arrives in the upper bank. Keep line-head and later requests
separate when interpreting a missing train.

### VI write-enable control

#2841 crosses VI_CTRL bit 11 (`KILL_WE`) with one active RGBA32
replicate line and an empty vertical window. It uses pitch 320,
X increment 512, integral Y, zero offsets and H [108,748). Each
visit writes and verifies distinct contents in all 32 groups,
then loads a separately tagged framebuffer. The sampled control
word has TEST_MODE clear. Both 128-slot diagnostic reads take
place after scanout stops, in the same blank diagnostic mode.
The original registers, diagnostic address and both banks are
restored.

`RUN 2841 00000001` repeats the four cases with H [140,780)
and in reverse order, with and without a CPU probe. The worker
uses the closing edge stamp as the origin for 12 uncached word
reads at 28-Count gates around the first post-head burst. At H
start 108 it brackets the VI_CURRENT 158→160 transition and uses
a nominal opening of 3300 Count. At H start 140 the scored probe
brackets the line-160 VI interrupt in CP0 Cause and uses a nominal
opening of 3436 Count. The tighter bracket places the read inside
the burst even when the test's linked layout shifts the phase of
the earlier CURRENT polling loop. The fixture masks CPU interrupt
delivery, exposes only MI.VI during sampling, acknowledges the
compare and checks that it restored the original MI mask. The
VKW1 version 3 packet records the compare bracket and retains the
opening stamp, closing stamp and returned word for each read.
The fixed scratch worker warms the sample lines before observing
the edge and issues no VI or RI polls between the measured loads.
The stopped maps remain available for every arm.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

Default uses the four H [140,780) visits with the CPU probe.
The ROM scores each stopped group and both diagnostic passes,
and checks quiet read apertures in the empty and active windows.
At H start 140, an active-window read in the first burst
aperture must take 26–45 Count with either KILL_WE setting.
The H start 108 reads retain the smaller timing change as
an observation. The probe measures CPU service through the
sampled aperture. The map checks measure buffer replacement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vkw1.z64 2841 1
python3 -B tools/check_vi_kill_we.py mailbox.bin --check --json vkw1.json
```

### TEST_MODE and RDRAM service

#2841 arguments 2 and 3 compare ordinary, TEST_MODE, KILL_WE and
both bits set at each RGBA32 horizontal position. Each mode has
its own empty vertical window, and each geometry has an independent
no-probe visit. Argument 3 starts with the reverse order. The
worker uses the line-160 compare bracket for the H start 140
first-burst pairs and the VI_CURRENT 158→160 bracket for the
other visits. Both use the 12-load cadence and sample the same padded, tagged source
allocation in every arm. The code and sample lines are warm
before the beam observation. Between loads, the worker touches
only Count and its warmed sample lines.

The RGBA16 arms use the [#2703 raster geometry](vi-output-banks.md#leaving-the-diagnostic-port-alone)
with control `0x3302` or `0x3382`, H [127,735), V [37,163),
pitch 160, and X increment 256. Each is paired with V [37,37).
Both formats select diagnostic address 24 while parked and hold
the control word throughout the measurement. Bank preparation
takes place while parked. After the beam passes the window,
the fixture checks the programmed registers, reads both banks
twice and verifies that the source stayed intact. It restores
the parked diagnostic address with the original stopped bank
contents and VI registers.

Profiles 4 and 5 stagger the RGBA32 openings at H start 140 and
108 respectively. Each uses nine trains of 12 reads, with first
gates from +2780 through +5471 Count relative to the closing
stamp of the beam bracket. Profile 6 uses 18 trains at H start
127, from +2780 through +5789 Count in steps of 177. Active and
empty visits use the same gates in each mode. The raw packet
retains actual opening and closing intervals, RI refresh
endpoints, and both stopped maps. These scans sample discrete
CPU read apertures, with gaps between reads and some trains.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vkw-test-mode.z64 2841 2
python3 -B tools/check_vi_kill_we.py mailbox.bin --check --json vkw-test-mode.json
```

#### RGBA16 replicate threshold

#2841 parameter 7 crosses H [127,735) and [128,736) at the
same 608-dot span and pitch 160. It uses RGBA16 replicate
with X increment 256 and zero Y increment and offsets.
Both ordinary `0x3302` and TEST_MODE `0x3382` have paired
V [37,163) and V [37,37) visits in reciprocal order.

The same source placement and warmed 12-read worker bracket
CURRENT 158→160. The head and two later windows have
staggered openings, with the later windows centered on the
hypothesized H-start and H-start-plus-256-dot triggers.
Read openings are matched against the empty window for
the same H start and control word. The packet retains each
read's opening bracket, closing stamp, and payload, along
with RI refresh endpoints and beam progress. Diagnostic
address 24 is selected before scanout and checked when it
stops. The worker leaves both CTRL and the port untouched
during the probe.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks both banks against the #2708 ordinary maps
and the empty and TEST_MODE seed controls. The ordinary
H=127 lower bank survives. At H=128 the lower bank starts
at source word 32 and the upper at word 64. Independent
unprobed visits check the same maps. The sampled delays
remain observations. A latency measurement gives a CPU
service interval within its beam aperture. Identifying
transfer size requires a separate witness.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vkw-rgba16-threshold.z64 2841 7
python3 -B tools/check_vi_kill_we.py mailbox.bin --check --json vkw-rgba16-threshold.json
```

### Page timing after a single RGBA16 head

The VPF1 scopes in #2841 combine the #1507 page-history probe with an
isolated RGBA16 head. Use the NTSC Expansion Pak configuration.
Two adjacent 2 KiB pages start at `0x1d0000` and `0x1d0800` in a
four-page guarded allocation. The CPU primer reads offset `0x40`
and the dependent CPU witness reads offset `0x280`. The aligned VI
sources and both CPU targets have independent data tags.

Profile `30` measures the two CPU page orders with an empty V, both
with a late primer and with the earlier primer used throughout the
VI experiment. The ordinary VI source is then placed wholly on
each page with the CPU primer on the other page. One visit measures
one CPU target. The reciprocal schedule gives both target orders.
The warmed sampler brackets VI_CURRENT 158→160, takes an RI snapshot,
then reads the primer and the witness at fixed beam-relative gates.
Count triplets retain the witness's opening and closing halves.
The timed path after the primer uses only registers until the
witness returns. The packet retains both stopped banks and the
original and restored diagnostic state.

Profiles `31` and `32` include the calibration and move the origin
from −144 to −112 bytes in eight-byte steps relative to `0x1d0800`.
They keep H [127,735), pitch 160, X increment 256 and Y increment
zero. They cross the ordinary, TEST_MODE, KILL_WE and combined
control words, with V [161,163) for the head and [161,161) for the
empty control. Profile `32` reverses the starting order.

Profiles `33` and `34` try resample (H [127,175)) and conditional AA
(H [127,151)). The shorter windows keep the horizontal trigger count
to one. Each mode has an empty-V arm, a source wholly on each page,
and five origins at eight-byte spacing around its modeled center
size (64 and 32 bytes). Conditional AA uses integral Y and fully
covered source tags. The stopped map includes the preceding eight-byte
halo and the extra group after the center. A page transition in this
mode can include those accesses.

Compare signed right-minus-left durations at common beam apertures,
keeping the raw CPU half and refresh snapshots visible. A distinguishable
last page supports an address crossing only for the calibrated
conditions. Earlier accesses, transaction count and physical burst length
remain unresolved. Timing differences that overlap remain observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vpf1-calibration.z64 2841 30
python3 -B tools/check_vi_page_footprint.py mailbox.bin --check --json vpf1.json
```

### VI origin and AA tap pages

VRD1 #2475 parameters `0x32` and `0x33` sweep VI_ORIGIN in
128-byte steps across 2 KiB, for AA0 and AA2 respectively.
Both profiles sample the first and seventh horizontal contention
windows. The AA0 `0x34` profile samples the first window at +401
and +408 Count in 32-byte origin steps.

The same RGBA16 plane is written at each aligned origin with two
rows of valid tap margin on either side. The VI uses the same
320-pixel pitch, scales, vertical window and VI_CURRENT 200.
The processor reads one uncached word at physical `0x480000`
on the separate RDRAM device. The DPC Count origin and
prime and demand Cause-compare brackets keep the request in the
qualified phase and aperture. The fixture verifies the framebuffer,
clean-victim tag, word and prime contents and normal RI configuration.

The packet keeps both RI endpoints for every visit. Both H-closed
repeats provide the 36-clock idle reference independently. The
decoder first matches beam and phase and prefers the same RI
state for the prime and demand. It retains the exact RI matches
alongside all the aperture matches. The ROM also scores the
signed origin steps at qualified cuts. The +401 Count fine cut
and the +2016-byte return boundary remain observations because
admission or release can fall inside a valid opening aperture.
Default retains its compact horizontal-admission workload.
The origin scopes need many fields with separate open, closed
and reciprocal visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vrd1-taps.z64 2475 0x34
python3 -B tools/check_vi_aa_row.py mailbox.bin --json taps.json --check
```

[Original-console qualification](qualification/timing-state.md#vrd1-aa-tap-page-crossings)

### A CPU word followed by a probe of the first AA0 group

VRD1 #2475 parameters `0x35` and `0x36` sweep one earlier uncached
word and an independently scheduled uncached probe in reciprocal
orders. The fixture uses the original AA0 plane, the VI compare on
line 200, normal refresh, and a parked SP. The three calculated
source lines start at `0x64c800`, `0x64ca80`, and `0x64cd00`.
The first word uses `0x64cec0` near the end of their shared page,
`0x6806c0` on another page in the same bank, or `0x7806c0` in the
other bank. The original plane supplies the word at `0x64cec0`.
The other ports return the same word. The probe reads an independent
word at `0x7806c4` or `0x6806c4`.

The warmed VRD1 image uses the guarded DPC Count origin and the
six-clock Cause compare bracket. It primes the probe page on the
preceding line. Register-only spacers, first-word-only arms and
probe-only controls use separate fields. Two register-only references
reach the probe through the deadline and immediate handoff paths.
The probe deadlines are +410 and +416 Count from the early end of the compare
bracket. The worker saves both opening and closing triplets.
When the first word uses the remaining time, its final closing
stamp also opens the probe. In that case the two raw triplets share
their three samples. A probe whose opening misses its aperture
retains its actual stamps as a late observation.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM grades H-closed row history at each actual CPU phase. With H
open, the register-only +410 probes must take at least one extra CPU
clock. The latest possible completion from the measured beam bracket
is bounded at 873 CPU clocks for the other-bank port and 880 for the
same-bank port. The caps cover both launch paths with two CPU clocks
of margin above the cold and warm console maxima.

At +416, the probe after a quiet +391 first read may take zero to two
extra CPU clocks. After a quiet +394 first read the accepted excess is
seven to nine clocks for the other-bank probe and six to eight for the
same-bank probe. After a +391 conflicting-page read, the immediate
probe must take 14–16 clocks more than the register-only immediate
reference. The ROM pairs these reads within each visit and placement
by actual CPU phase, overlapping beam brackets, and RI configuration.
It requires on-time openings for all these checks. The +392 and +393
cuts and other late probe cases retain their signed observations. The
decoder retains the raw RI BANK witnesses and the separate row-history
and same-path comparisons.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vrd1-release-a.z64 2475 35
python3 -B tools/scope_mailbox.py select accu64.z64 vrd1-release-b.z64 2475 36
python3 -B tools/check_vi_aa_bend.py mailbox.bin --check > release.json
```

### Contended stopped-line scope

[Row 2704 captures the corresponding video](vi-output-banks.md#a-shift-partway-through-a-line)
with a visible field number. It also compares the final maps with and
without diagnostic accesses between fields.

`RUN 2717 00000001` runs one-line, always-AA RGBA32 scanouts at
pitch 320 and V 161–163. The same tagged source and independently
seeded diagnostic banks are used in quiet and loaded visits, in
both visit orders. A fixed uncached, 32-bit CPU load runs 320
times at the CURRENT 160 opening for X steps 512 and 896.
Shorter 16-load bursts sweep across a post-head block with H
starts 108 and 76 at the same width. Empty-V and early and late
pressure controls keep the exact quiet-state verdict.

The fixed worker brackets CURRENT 158 and 160 against Count.
The shared DPC origin gates the actual opening on complementary
CPU halves at the same RCP phase. Refresh stays enabled and its
configuration is sampled outside the active window. Quiet visits
wait in registers through the same deadline as the loaded arm.
The worker stops the VI in blank before diagnostic reads, and
the ROM verifies the restored buffer and programmed registers.
[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
· [Nintendo 64 Programming Manual, VI DMA](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-01.html)

The ROM checks every quiet slot, CPU read completion and payload,
and fixture integrity. Under active pressure each half of an
eight-byte group may retain its seed or contain a correctly aligned
word from the union of the scheduled source footprints. The raw
address, auxiliary byte and zero slot distinguish a complete group
from a partial update. The decoder reports source differences by
bank, center and neighbor lane, with separate addresses for the
two words. The resulting offsets and any other-bank source parity
are observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-pressure.z64 2717 1
python3 -B tools/check_vi_contended_line.py mailbox.bin --check
```

#### Original-console qualification

VLC1 passed all 44 visits on each of two direct-SC64 NTSC Expansion
Pak cold boots and two warm dispatches. Both Default #2717 visits
and quiet #2708, #2711, #2718 and #2719 also passed. The two warm
VLC1 runs took about 1.19 seconds from USB RUN to test end.

The 320-read arm at dx 512 reproduced the exact quiet image. At
dx 896, each of the six four-group runs in the two banks was 256
source bytes behind its quiet counterpart. The phase-matched
16-read runs resolve where a smaller shift first persists in the
stopped image among the selected onsets.

| Short burst opening after CURRENT 160, Count | H [108,748) | H [76,716) |
| ---: | --- | --- |
| 3,749–3,782 | Exact image | Exact image |
| 3,869–3,903 | Exact image | 32-byte source lag |
| 3,989–4,023 | 32-byte source lag | 32-byte source lag |

Each lag affected both words in all 24 written groups. The first
sampled onset with a lag moved earlier with H by one selected
step, close to the nominal 123-Count translation for 32 dots.
All reciprocal visits agreed. The ROM grades tags and guards.
The observed displacement describes these stopped images.

The scoped ROM SHA-256 is
`4617fa41c34c0fddaff74c4791f04351505b905274fea1db3d3a513515e486dc`.
The archive retains the initial relocation fault and the later
two-clock phase mismatch. The final sampler brackets the corrected
physical opening at phases 2 and 5 in both traversal orders.

## A late neighbor can change banks

Use RGBA32 mode 0, pitch 320 pixels, H start 108, X increment 672,
initial Y fraction 512, zero X offset and Y increment, and V 161–163.
Vary only the span. At 640, candidate 53 first qualifies, at dot 742.
Its center belongs in the lower bank. Inspect the four groups for
the preceding source row in **each** bank. These are the first byte
offsets relative to VI_ORIGIN. Each run is 32 bytes.

| Span | Dots left after trigger | Groups 4–7 | Groups 20–23 |
|---|---:|---:|---:|
| 639 | Candidate 53 absent | 352 | 384 |
| 640–642 | 6–8 | 352 | 416 |
| 643–651 | 9–17 | 416 | 384 |

For spans 640–642, the center and the other two rows were correct.
The preceding row for block 53 starts at `53*32 - 1280 = 416`.
It appeared in the **upper** bank while the lower bank retained block
51. A simple cancellation would have left 384 in the upper bank.
Both sweep directions gave the same mapping. At dx 544 we saw the same
pattern with six and seven dots left, then normal placement with eight.
At dx 768 the two directions sometimes disagreed. There is no single
end margin that the observations establish as safe.

There was also a miss **inside the original warning limits**. With
V 37–39, dx 320 and span 640, groups 12–15 began at 3296 instead of
3360, one same-bank update behind. The other 28 groups matched. Those
settings leave 25 dots after the last trigger. The late bank change
alone cannot explain all neighbor failures.

### Stopped-map scope

`RUN 2717 00000002` runs the 639, 640, 641, 642, 643, and 651
spans at dx 672 in both directions. A separate empty-V arm uses
the same 651-dot H window. Each visit seeds both banks in the
stopped diagnostic port and verifies that seed before enabling
scanout. The 4 KiB source offset gives the preceding row padding
at the original aligned VI_ORIGIN. The source words are individually
tagged, and each visit checks that the VI leaves them unchanged.

The relocated sampler warms its instructions and its fixed sample
lines before polling CURRENT. It bounds CURRENT edges from
the last negative and first positive reads. The 160 bracket
anchors a register-only wait of 10,000 Count ticks through
the active line. No CPU load train or MMIO poll runs during
that wait. The early and late edges bound the VI-to-CPU clock
ratio within 500 ppm of nominal. The sampler stops the VI at
CURRENT 500 in the same field, with refresh enabled at both
endpoints. The scope verifies the programmed VI state and
restores the inherited test address and both banks.
[VR4300 User's Manual §6.3.3, Count](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

The ROM checks all 32 groups in each map, including both data words,
their auxiliary bits, and the zero commit lane. The empty and
comfortably timed arms have exact maps. The 639-dot arm grades
the older lower-bank center as the witness that candidate 53
never qualified. The 640–643 arms grade the last three lower
center groups as the candidate 53 witness and score the other
rows. The two preceding-row runs and the first lower center
group retain each half's placement as an observation. The
preceding-row halves must come from the seed, the previous fetch
for their bank, or the candidate 53 preceding row. The first
center group accepts its own data or a displaced beat from that
last preceding row. This keeps a missing transfer, an upper-bank
transfer, and a split transfer distinguishable.

The initial short sweep captured a different 642-dot outcome
from the historical cut. The lower preceding-row groups began
at 416, 424, 440 and 376 in both orders. In the forward visit
the two words at 440 and 444 also occupied lower center group 0.
The remaining three lower center groups kept candidate 53.
The adjacent 641 and 643 controls had overlapping VI edge
brackets and the same refresh BANK in the forward pass.
The endpoint samples leave the within-line refresh phase open.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-late-neighbor.z64 2717 2
python3 -B tools/check_vi_late_neighbor.py --check mailbox.bin
```

#### Late-neighbor qualification

Two independent NTSC Expansion Pak direct-SummerCart64 boots
and one warm dispatch each passed all 14 visits. The lower
preceding-row starts below are byte offsets from VI_ORIGIN for
groups 4–7. The upper starts describe groups 20–23. Both halves
matched the archived map at every listed span except 642.

| Span | Lower preceding row | Upper preceding row | Candidate 53 |
| ---: | --- | --- | --- |
| 639 | 352, 360, 368, 376 | 384, 392, 400, 408 | Absent |
| 640–641 | 352, 360, 368, 376 | 416, 424, 432, 440 | Admitted, preceding row in upper bank |
| 642 | 416, 424, 440, 376 | 384, 392, 400, 408 | Admitted, part of preceding row in lower bank |
| 643 and 651 | 416, 424, 432, 440 | 384, 392, 400, 408 | Admitted, preceding row in lower bank |

The 642-dot visits had three full candidate 53 preceding-row
groups, including the group for 440 written into the slot
ordinarily used by 432. In three of the four cold visits the
two words at 440 and 444 also appeared in lower center group
0. One of the two warm visits also had the displaced group.
The 642-dot visits had the same sampled RI BANK with and
without displacement. The 16-to-500 clock brackets were all
contained in −40 to +65 ppm of nominal. The eight-dot aperture
remains a transition alongside the six- and seven-dot upper-bank
cases and the nine- and seventeen-dot lower-bank controls.

The warm dispatch took about 525 ms from USB RUN to test end.
#2717 Default passed before and after the warm sequence.
#2717 parameter 1 and #2708 Default also passed.

The scoped ROM SHA-256 is
`126f289b706f0e0081c1adc1986d397b476db922945ad4333baf909f85bf59b5`.
The ROMs, raw packets, and historical comparison are under
that hash in `Accu64Validation/runs/`. The handoff SHA-256 is
`88960e19675249b7d70f624736611ee4a0b2597087b589ec969f67e8a38cca39`.

## Estimating the bandwidth limit

For regular crossings without skips, the mean spacing in RCP cycles is

```text
G = (N * 1024 / dx) * (4 * Count_per_line / 3094) * 4/3
```

The individual gaps use integer dots. For high X steps use the
actual `gap_rcp` sequence, which accounts for skips. Payload divided
by G gives the sustained bytes per RCP cycle that successful scanout
would require. The number of source rows matters even for identical
payloads. One contiguous 128-byte footprint and four 32-byte rows
showed different costs.

### A controlled change in memory traffic

We paired the same one-line settings with and without 320 uncached
CPU reads during scanout. Each pair was visited twice with reversed
sweep order and interleaved clock measurements. These are RGBA32
at pitch 320, H start 108, span 640, V 161–163, zero X offset and
Y increment. Fractional Y means an initial fraction of 512.
Each entry counts complete 128-slot matches.

| Mode | Y | dx | Without added reads | With reads |
|---|---|---:|---:|---:|
| 3 | Integral | 2048 | 2/2 | 2/2 |
| 2 | Integral | 2048 | 2/2 | 2/2 |
| 2 | Fractional | 2048 | 2/2 | 0/2 |
| 0 | Integral | 896 | 2/2 | 0/2 |
| 0 | Fractional | 512 | 6/6 | 6/6 |
| 0 | Fractional | 800 | 2/2 | 0/2 |
| 0 | Fractional | 832 | 0/2 | 0/2 |
| 1, full coverage | Integral | 1472 | 2/2 | 0/2 |
| 1, partial coverage | Fractional | 512 | 7/8 | 0/8 |

For the last row, one unloaded image already differed outside the
center groups. At dx 2048, mode 2 has about 41.1 RCP cycles per trigger.
Adding the second source row doubles demand from 64 to 128 bytes.
Replicate needs 128 bytes about every 82.2 cycles. This explains why
a pixel-rate cutoff alone does poorly.

### Predicting a pressure boundary from sparse reads

For this particular CPU loop, we tried a simple service estimate.
The blanked loop spends about 27 RCP cycles per iteration. At dx 512
subtract the blanked duration of the 319 inter-read intervals from the
active duration, convert Count to RCP cycles, and divide by the number
of triggered blocks including block 0. Call this extra time E. If each
block has to share service with one CPU iteration, the approximate
crossover occurs at `G = 27 + E`. This assumes serial costs and ignores
overlap. We picked the next sweep around those estimates.

| RGBA32 workload | E in RCP cycles | Estimated crossover dx | Separate loaded sweep |
|---|---:|---:|---|
| Mode 0, integral | 28 | 765 | All 60 post-head intervals at 768, 61 of 62 at 800 |
| Mode 0, fractional | 37 | 657 | All 53 at 672, 53 of 54 at 688 |
| Mode 2, fractional | 29 | 1502 | All 65 at 1696, 66 of 68 at 1760, both images exact |
| Mode 3 | 19 | Above tested range | Exact throughout 1536–2560, including skips |

The independent sweep repeated each point three times. These first
shortfalls in the long-interval count repeated in each direction. The
estimate works best for always-AA. In mode 2 the VI could make progress
while the probe failed to resolve every event. Conversely, fractional
mode 0 at dx 608 had all 48 intervals and still returned incorrect
groups with only six dots left. A shortfall in the count and corruption
of the final image are distinct observations.

**The deficit can predict the actual bytes in part of the overload
region.** For integral mode 0 at dx 800, 832 and 864, the traces fell
short by 1, 5 and 8 intervals. Subtracting 32, 160 and 256 bytes
respectively from each written group's predicted source, keeping the
same banks and leaving retained groups alone, reconstructed all nine
images. At 896 one trace was short by 12 and followed the same rule.
The other two were short by 13 and had mixed rows that it missed.
This is a trace-assisted reconstruction. Predicting those mixtures
from the registers alone remains open.

Two overloaded conditional-AA samples even violated the assumption
that a group comes from one aligned eight-byte address. With partial
coverage and integral Y, group 0 at dx 1024 held tagged words
`40480000 40480300` (indices 0x2400 and 0x2403). Group 28 at dx 640
held `00405200 00405200`, neither a source word nor its seed. Both
auxiliary bytes were zero. All other groups in the 2,746 snapshots
could be decoded as a complete tag pair with its auxiliary bits or
the original seed. The probes cannot locate the stage at which those
two groups changed.

### VBC1 paired bandwidth crossover

Accu64 #2717 parameters 3 and 4 pair the stopped line-buffer map
with a trace of the archived 320-read loop on the same line. Both
arms run RGBA32 at pitch 320, H [108,748), V [161,163), with zero X
offset and DY. A blank V control measures the same CPU loop without
active scanout. The matrix crosses integral always-AA at DX
768/800/832/864/896, fractional always-AA at 672/688, fractional
resample at 1696/1760, replicate at 2048, and full/partial
conditional-AA at 640. One additional partial case moves the
opening gate six Count later.

The warmed scratch worker uses the DPC Count origin, brackets
CURRENT 158 and 160, and selects one of two CPU launch phases.
The quiet and loaded visitors share the opening gate and a fixed
deadline in blank. The loaded arm issues the archive's uncached LW,
dependent XOR, Count stamp and cached stamp store cadence. The
stamp range is warmed before the VI brackets, and the worker
keeps each close stamp. The packet retains the first matching
CURRENT read's opening, every stamp, refresh snapshots, and all 128
stopped slots, including auxiliary bytes.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks overlapping opening brackets within each pair,
beam drift, trace completion, memory and seed integrity, and device
restoration. Stable map controls cover the blank arm, quiet integral
AA at DX 768 and replicate at 2048. The host uses the original
25-Count interval threshold and 3150–5900 Count post-head window.
It reports the resolved intervals, model displacement, paired
displacement and retained groups separately for each bank. The
32-byte-per-interval reconstruction is evaluated only for integral
always-AA. Raw words retain mixed or unrecognized tags, and the ROM
leaves the active pressure-map displacement observational.

Each profile visits both launch phases and both orders within a
pair. Parameter 4 reverses parameter 3's complete visit order.
Parameter 1 still selects the short-onset and long-loop comparison.
Parameter zero runs the original quiet #2717 fixture.

```sh
# USB: RUN 2717 00000003 or RUN 2717 00000004, then RAW 2717.
python3 -B tools/scope_mailbox.py select accu64.z64 vbc1.z64 2717 3
python3 -B tools/check_vi_bandwidth.py raw.bin --check --json bandwidth.json
```

## Clock phase and drift

The [nominal CPU and RCP rates](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/include/n64sys.h) give
46.875 MHz for CP0 Count and 62.5 MHz for the RCP. The
[NTSC video clock](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/audio.c) is nominally 48.681818 MHz.
See also the [N64 refresh-rate reference](https://github.com/meauxdal/N64-Refresh-Rate-Reference)
and the [measured progressive field timing](qualification/timing-state.md#vlp1-progressive-vi-field-and-leap-timing).
Here both ordinary and LEAP lines have 3094 video clocks. One line
is nominally 2979.16668 Count ticks and a horizontal dot is four
video clocks, about 5.135 RCP cycles.

Bracket a CURRENT transition by the Count before the last negative
poll and the Count after the first positive poll. For two unwrapped
brackets [a,b] and [c,d] separated by L lines, use

```text
(c - b - 1) / L <= Count_per_line <= (d - a + 1) / L
```

The extra tick allows for quantization. This bounds the observed
poll transition subject to the read path and its synchronization delay.
Seven times within the paired sweep we measured the same two transitions
(CURRENT 16 and 500) 64 fields apart, using L = 64 × 263. Intersect
the two intervals within each calibration. Relative to nominal, those
seven intervals together spanned approximately **+5.87 to +7.15 ppm**
over 27.56 seconds. The recorded power-off interval was 5.03 seconds
and the host issued RUN about 2.35 seconds after power-on. We did not
measure earlier thermal history or ambient temperature. Recalibrate over
time and across boots. These values do not establish an oscillator limit.

A fractional rate error of p ppm contributes at most
`elapsed_lines * Count_per_line * p / 1,000,000` ticks of displacement
if that bound holds throughout. For example, ±200 ppm gives ±144.2
ticks across 242 lines but only ±1.19 across two. The CURRENT 160
anchor brackets spanned 28–31 ticks in the paired sweep. Anchoring close
to the active line matters more here than another digit in the ratio.
An unknown starting phase remains even with a perfect rate measurement.

We also stepped launch by zero through five CPU instructions. Two
Count reads three instructions apart identify the half tick from their
difference (one or two). Grouping by `2 * (first % 3) + difference - 1`
labels the CPU launch modulo six cycles, up to a constant offset within
this boot. All six labels occurred in each of twelve configurations.
Across 30 loaded observations per setting, fractional mode 0 matched at
dx 320 and 512, had correct centers with misplaced neighbors at 672,
and had center errors at 736. The last setting produced three distinct
images. These labels control for CPU launch alignment relative to the
CPU/RCP cadence. They cannot identify absolute VI phase or refresh state.

### Reading the clock rows

On NTSC and PAL, [#174, #19 and #65535](boot.md#boot-time-and-cpuvi-drift)
report how much the ratio of CPU clocks to video clocks differs from
nominal. Positive means more CPU ticks per video clock. Either oscillator
can contribute. The row detail shows signed ppm. The three `OBSERVED`
words are the estimate, lower and upper endpoints in signed two's-complement
**parts per billion**. Divide each by 1000 for ppm. The estimate rounds the
interval midpoint to nearest and the endpoints round outwards.

For a bracket spanning `F` whole progressive fields, use

```text
nominal_ticks = F × 263 × 3094 × 46875000 / VI_Hz
ppm = (elapsed_Count / nominal_ticks − 1) × 1000000
```

Use the [RDK video clock](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/audio.c)
for the console's TV type, **48,681,818 Hz on NTSC** or **49,656,530 Hz
on PAL**. Both use 46,875,000 Hz for Count. The ROM programs the same
263 lines of 3,094 video clocks on both systems. Using the usual PAL
display field length here would give the wrong ratio. MPAL skips the
three ratio rows.

Each [live row](../src/vi/vi_clock_ratio.inc) sets the progressive
[#1572 geometry](qualification/timing-state.md#vlp1-progressive-vi-field-and-leap-timing)
with horizontal output blanked. After acquiring CURRENT 16, the
[fixed polling loop](../src/vi/vi_clock_poll.S) captures 1,969 consecutive
line transitions. Its code runs from scratch, holds both polls and the
timeout in registers, and writes one 16-byte record after closing each
bracket. The following read starts a new bracket before the next edge.
It makes no calls or stack accesses. The loop times out at 2²³ Count.
The row checks the mode before and after, every line step including
524 to 0, completion and restored VI registers. A broken capture reports
a difference. The offset itself has no pass band, including at ±500 ppm.

Pair the first 128 transitions with the final 128 at the same beam
positions seven fields later. Use unsigned 32-bit elapsed Count for each
endpoint and the one-tick allowance above. Intersect the 128 intervals
assuming a common rate during this short capture. If the intersection is
empty, report the full envelope and set the disjoint flag. The bounds
cover polling and quantization under that model. They cannot isolate
synchronizer latency or bound drift between measurements.

```sh
python3 tools/check_vi_clock.py --suite console.txt
python3 tools/check_vi_clock.py --boot raw-1353.bin raw-1354.bin
python3 tools/check_vi_clock.py --live raw-65535.bin
```

Use complete ascending batches for `--suite`. The decoder subtracts
#19 from #65535 within each current report, taking the late lower bound minus
the early upper bound and vice versa. **If zero lies inside this interval,
the readings do not resolve the direction of drift.** Shuffles and replays
follow the requested order. Individual `RUN` commands retain other results,
so a mixed transcript can contain endpoints from different runs.
The reader uses the original #3999 late ID in archived reports and
accepts archived raw VCR1 packets with the same ID.

To recompute #174 on either console, retrieve `RAW 1353` and `RAW 1354`
from the same boot. The decoder checks the TV type, epoch and first
wrap against both packets. For either live row, issue `RAW` immediately
after its individual `RUN`.

VCR1 starts with eight big-endian words (magic, version, ID, flags,
completed count, fields, pairs, disjoint). Version 2 adds four words
for TV type (0 PAL, 1 NTSC), nominal VI Hz, lines per field and clocks
per line. Two 14-word VI register snapshots follow, then four words per
transition (Count before, Count after, old line, new line). The
[decoder](../tools/check_vi_clock.py) also accepts version 1 packets
from the original NTSC live rows.

For thermal comparisons, record the preceding power-off interval and
ambient conditions alongside #175. A warm restart can begin at a
different temperature even at the same elapsed time.

### On-demand clock recorder

Select **#4000** in the controller UI or send `RUN 4000` over USB.
Hold **B** briefly on controller port 1 or send **`STOP`** to finish and retain
the capture. The cap is two hours of console Count time. The row's
Options menu also offers 3, 10 and 30 seconds and five minutes. USB RUN
parameters are eight-digit hexadecimal seconds (`00000003`, `0000000a`,
`0000001e` and `0000012c`).
The Default, ALL and FAST suites exclude this on-demand row.

For a capture from the standard early-boot startup path, select the row
in a copy of the ROM. The packet gives the actual Count age at acquisition.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 recorder.z64 4000 12c
```

While H is closed the console keeps the VI programmed in the same
progressive geometry as #19 and #65535. The best-effort serial progress line shows
elapsed console seconds, cap, completed samples, and the latest signed
CPU/VI estimate in ppb. The optical display shows the first-window ratio
after the capture, including when the console has no attached debugger.
The recorder samples every half second and
uses the same 128 matched beam positions seven fields apart as the
snapshot rows. Polling and the timing-out return use the copied
`VI_CURRENT` worker. It warms its code before sampling and stores each
edge after its closing Count read. Controller, USB and fitting work
take place outside those windows. Endpoints use modular Count
differences and the scheduler extends Count between windows.

The full cap uses 14,400 sixteen-byte records and a 308-byte header.
Each record carries the actual opening Count relative to the capture
start, the observed opening aperture and the seven-field lower and
upper Count spans. Slot indices and the retained extended timestamps
preserve wrap and gap information. A missed window or missing edge has
an explicit record. A disjoint within-window intersection retains the
outer envelope and its flag. The temporary per-line edge brackets are
reused after each window. Only acquisition, geometry, timing sequence
and restoration determine the pass result.

After stopping, use **R** on the row for its last capture. A toggles
page playback, D-pad Left/Right moves a page, and C-right changes Hue,
Mono or Data Matrix. USB `RAW 4000` and `TRACE 4000 last` replay the same
retained VDR1 packet. The cold view accepts `RAW` to replay its mailbox
and `TRACE NEXT` / `TRACE VIEW` for optical capture. The same transport
CRC protects the time series and fit on USB, ISViewer and every
optical path. A newer recording replaces the retained packet.

```sh
python3 -B tools/check_vi_clock_recorder.py --check --csv samples.csv \
  --baseline-csv baselines.csv recorder.bin > fit.json
python3 -B tools/decode_video.py recording.mp4 --trace-dir decoded --recover > video.json
```

The ROM and host fit up to 96 time bins and compare a constant with
one or two warm-up terms of the form `A(1−exp(−t/τ))`. The amplitudes
may have either sign. Reports give the initial and extrapolated settled
values, time constants and RMS residual. The host also reports the
change across the observed window. Model selection penalizes extra free
parameters and flags short, flat or poorly extended captures.
The host also fits longer, nonoverlapping intervals using the opening
brackets about five seconds apart. It infers each adjacent whole-field
separation only when there is a unique answer after expanding the
observed local period envelope by 1%. This adds a clock-continuity
assumption between sampled windows. The longer spans improve ratio
resolution while leaving ambiguous separations as gaps.
The fit describes the CPU/video ratio and its uncertainty cannot identify
which oscillator changed. For a VI/CPU emulator profile, convert a
reported signed ratio offset `q` in ppb using the multiplier
`1 / (1 + q / 1e9)` relative to nominal. Invert each time point before
fitting a reciprocal profile.

## Self-scoring scanouts

Tests **2711–2719** run in Default on NTSC. Select a row from the
menu or try `RUN 2713` over USB. Each [ROM row](../src/vi/vi_replicate.c)
checks three entire stopped images against fixed maps, including
every retained word, hidden byte and zero slot. The fixture seeds the
buffer once per row and changes the source tags **on every pass**.
A retained group must match the seed or the previous checked image.
It also checks the launch, the quiet interval and field wrap, the
programmed registers, source integrity and restoration. A single miss
fails the row. The [VLR1 packet](vi-replicate.md#run-the-regression-tests)
is available after each row for diagnosis.

| ID | What distinguishes the three passes |
|---|---|
| 2711 | Replicate 16-bit at H start 96. X step 512 suppresses the second bank, 513 admits it. Start 128 also admits it at 512 |
| 2712 | Span 380 misses a crossing. An initial half pixel or two more output dots admit it |
| 2713 | Replicate 32-bit. Skip a whole group, then reach the next crossing with one more dot |
| 2714 | A two-pixel X offset moves the aligned source by eight bytes. The third pixel changes the final crossing |
| 2715 | Resample with Y offsets 0, 1 and 1024. Only the fractional offset replaces the second row |
| 2716 | A 3.5-row Y step alternates advances of three and zero. After 3, 5 and 7 lines the centers are on rows 3, 6 and 9 |
| 2717 | Always AA fetches three or four runs. Switching to RGBA32 preserves the extra RGBA16 run |
| 2718 | Conditional AA, integral RGBA16. Full coverage, a partial right halo in the lower bank, then a partial upper center |
| 2719 | Conditional AA, fractional RGBA32. The partial halo is on the second center row. Expansion replaces the entire affected bank |

For 2713 each source block holds 128 bytes. At step 1024 and span 64,
blocks 1 and 2 finish in the lower and upper banks respectively. At
step 2176 the scaler jumps from 31.875 to 34 pixels. Candidate 2 is
absent. At span 60 the lower and upper banks hold blocks 1 and 0.
At span **61** candidate 3 puts block **2** in the **lower** bank and
the upper bank still holds 0. A model that counts every crossing,
advances the source on a skip or alternates banks only on successful
reads gives a different answer.

### Allowance for clock phase

The supported fixture is standard progressive NTSC with normal RI
refresh, aligned resident RDRAM, quiet bus masters and a Count/VI
ratio within ±500 ppm of nominal. We score functional state. No
particular clock phase, latency or measured drift is required.

* The [launcher](../src/vi/vi_paced_rdp.c) crosses a field with empty
  windows. The short windows use V_START 161 and last one to
  seven lines. They are fixed well before active video. Every source
  has 512 words of leading padding and all reads stay within the
  5,120 initialized words. The source stays fixed throughout scanout.
* The [scratch routine](../src/vi/vi_replicate_wait.S) first polls
  CURRENT 64 with a bounded wait. Starting around line 32 it spins for
  262,144 CP0 Count ticks. At either rate endpoint this is about 88 lines.
  Even allowing a whole line at each end, lines 80–86 are inside the
  spin. Its instruction lines warm before the active window. The loop
  uses only registers, with no stack, loads, stores, calls or VI polls.
  It checks that CURRENT is between 200 and 299 on exit. The ordinary wrap
  wait follows. See VR4300 User's Manual §6.3.3 for Count and
  [Programming Manual ch. 8](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=102)
  for VI DMA.
* The X and Y decisions use VI dots and lines. No cross-clock timestamp
  chooses a bank or a source address. To bound the time for service,
  take the **floor** of the shortest gap in RCP cycles at the low end
  of the clock ratio. This allows arbitrary alignment to a cycle edge.
  Use `floor(dots * 4 * 62500000 / 48681818 * 0.9995)`. In every pass
  with a second trigger it is at least 492 cycles from the line head.
  Even in 2713 the subsequent gap is at least 159 cycles and the last
  trigger is at least 153 cycles before H end. The AA rows have at least
  246 cycles at the end and only two triggers per line.

The spacing calculation bounds available time. The latency of an
arbitrary RDRAM request remains unknown. The tests rely on ordinary
uncontended VI service and avoid the [late neighbor](#a-late-neighbor-can-change-banks)
and [sustained contention](#estimating-the-bandwidth-limit) regimes.
The clock bound alone would not make those cases deterministic. The
[host regression](../tests/test_vi_line_buffer.py) checks the spacing
and reconstructs the captured slot digest independently of the ROM
maps. See the [hardware results](qualification/vi-replicate.md#short-scanouts).

## Reproducing the observations

The `vi-fetch-timing-70dd5344` validation archive holds the schedules,
temporary [2708](../src/vi/vi_replicate.c) variants, ROMs, raw port
reads, timestamp arrays, receipts and comparison scripts. Each scanout
used tagged memory and a checked seed as in the
[initial experiments](vi-line-buffer.md#original-console-evidence).
The probes used one NTSC console with Expansion Pak and direct boot.
Their guest checks cover register programming, memory, timing progress
where instrumented, and restoration. The comparisons here are offline
diagnostics. Passing the guest checks does not certify a timing model.
