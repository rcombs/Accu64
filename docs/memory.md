# Memory access timing

[Memory timing qualification](qualification/memory.md) · [Indexed cache writeback qualification](qualification/cache-writeback.md)

## Installed RAM

The ordinary build fits within base 4 MiB RAM. A linker assertion leaves at
least 512 KiB beyond the static image for the SDK stack, framebuffers and heap.
`ACCU64_REQUIRED_RAM=8` permits larger diagnostic builds; it is not the default
and does not change the SDK's runtime RAM detection.

ID 160 records the SDK's detected RAM size. ID 1130
(`ram.expansion-regions`) returns observation zero on a 4 MiB system. On an
8 MiB system it allocates private storage covering each additional MiB region,
writes address-dependent patterns throughout the owned upper-memory ranges,
and verifies them before repeating with complemented patterns. All ranges
are filled before any are verified, so aliasing between allocations is
detectable. Observation `F0` means all four regions passed; allocation,
coverage or data failures report a mismatch. The allocations are released
on completion or fault. This does not overwrite code, stack or SDK buffers,
and does not claim to test every installed RAM byte.

## Access probes

The landing integration moved these tests from provisional IDs 700–798 to
900–998 because main had assigned the earlier range to COP1/refill tests.
Historical reference transcripts retain their original IDs; add 200 to map
a `mem.*` row to the current ID. Their measurements and ROM identities are
unchanged.

IDs 900–998 measure CPU memory access costs with explicit cache preparation,
paired controls and start-phase sweeps. On NTSC with 8 MiB, the ROM grades
the paired delta extrema for all groups except the phase-sensitive refresh
synchronization group (966–974). The extrema remain readable as Count in
the report. Setup, data and overlap witnesses are scored independently.
Baseline groups 900–947 disable automatic refresh during each probe;
refresh and peripheral-contention groups leave it enabled.
[Refresh guard and calibration](cpu.md#refresh-free-memory-baselines) Compare captures from the same ROM with
`python3 tools/check_text.py candidate.txt --timing-reference silicon.txt`.
Repeat the reference option to form an envelope from several console runs.
[Assembly](../src/memory/memory_programs.S) · [Setup and sampling](../src/memory/memory.c)

Each group has six rows. For base ID `b`, `b` and `b+1` are control minimum
and maximum, `b+2` and `b+3` are treatment minimum and maximum, and `b+4` and
`b+5` are the minimum and maximum of **paired treatment minus control**.
These differences are calculated per pair, rather than by subtracting
independent extrema. Difference words are signed two's-complement values;
the transcript checker decodes them into signed decimal Count ticks.
During a full batch, each probe runs one measured cohort and supplies all six
rows from it; the refresh uncertainty rows share that same refresh cohort.
This avoids repeating the same sweep just to display another statistic.
For groups 900–947, Default samples eight of the 128 CPU start phases in
both orders. The sample spans the two Count halves, short delays, and the
wider delay range. An explicit single-row run measures a fresh full sweep
and replaces only that row, so a partially rerun report can contain
measurements from different cohorts.

The cached worker writes back and invalidates each selected D-cache index
before placing the test tag. The clean-fill treatment leaves those indices
empty. This retires any same-index dirty line from refresh setup before the
timing bracket. [VR4300 User’s Manual, chapter 16, CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

Each timing leaf fills its own instruction lines after the final call from
the C runner. The refresh helper can displace lines touched by an earlier
dry run. The leaf fills its code before preparing the timed data lines.

| Base ID | Probe | Control | Treatment |
|---|---|---|---|
| 900 | Cached load-use | 64 dependent integer moves | 64 dependent loads through 64 warm D-cache lines |
| 906 | Clean line fills | Warm dependent loads | Same loads with all 64 target lines absent |
| 912 | Dirty eviction | Target lines absent, clean same-index victims resident | Same victims dirty before the target loads |
| 918 | Uncached latency | Warm cached dependent loads | Same physical ring through KSEG1 |
| 924 | Sequential reads | 64 cached word loads | Same 64 words through KSEG1, without address dependencies |
| 930 | Store issue timing | 64 warm cached word stores, then SYNC | Same stores through KSEG1, then SYNC |
| 936 | Instruction fills | Warm 1 KiB instruction body | Same body with its 32 I-cache lines invalidated |
| 942 | Address locality | Uncached dependent ring, 16-byte stride | Uncached dependent ring, 4096-byte stride |
| 948 | SP read contention | Uncached dependent ring, SP idle | Same ring during SP DMA from separate RDRAM |
| 954 | SP write contention | Uncached dependent ring, SP idle | Same ring during SP DMA to separate RDRAM |
| 960 | VI contention | Uncached ring, enabled VI with empty horizontal window | Same ring with 320×240 16-bit scanout from a private framebuffer |
| 966 | Refresh synchronization | Uncached dependent loads with free-running refresh phase | Same loads following an observed RI refresh-bank 0→1 transition |
| 975 | RDP contention | Uncached ring, RDP idle after FullSync | Same ring during a 512×128 RGBA16 fill to a private buffer |
| 981 | AI contention | Uncached ring, AI idle | Same ring during a silent 128-byte descriptor at DACRATE 1520 |
| 987 | PI contention | Uncached ring, PI idle | Same ring during a 32 KiB cartridge-to-RDRAM DMA |
| 993 | SI contention | 4096 uncached dependent loads, SI idle | Same loop spanning completion of a 64-byte PIF-to-RDRAM DMA |

IDs 972–974 report the refresh marker's maximum polling uncertainty, minimum
start-phase lower bound and maximum start-phase upper bound, respectively.
They are Count observations from the refresh cohort, rather than load windows.

The earlier [single-master reference extracts](memory-reference.txt) and
[provenance](memory-reference.json) retain the original standalone-memory
ROM's identity. The contention references also predate landing integration.
The integrated `docs/landing-reference.txt` also predates refresh suppression
in 900–947. Those baseline values describe a different measurement contract.
Its [qualification record](qualification/contention.md#integrated-memory-and-contention-suite) identifies the historical ROM;
collect a fresh reference from the current ROM for comparisons.
Do not treat a different ROM's address-dependent observations as universal
timing bands.

The unit is elapsed CP0 Count ticks **per complete instruction window**,
including timestamp overhead and the terminal SYNC. Count ticks represent
two CPU cycles; one tick is about 21.33 ns at the nominal N64 CPU clock.
Most memory windows perform 64 word accesses. SI windows perform 4096 loads
in a hot 16-load loop with an integer counter and branch. The instruction-fetch window instead
executes a 1 KiB body, including its return branch. These are comparisons of
specific sequences, not bare bus transaction times. Cached stores leave dirty
cache lines resident: their later writeback is outside the timing bracket.
Dirty-eviction timing measures writeback pressure separately.

The instruction-fill worker runs from reserved memory-pool scratch. After
refresh is paused, it warms its timing head, body and tail from within the
same routine. The cold arm then invalidates only the 32 body lines. Neither
arm returns to the caller between cache preparation and the timing stamps.

### Idle CPU ring at two refresh periods

Default test #2518 runs the SI-idle loop from #993 with 64, 512,
2,048 and 4,096 dependent KSEG1 loads. The 64 ring links are spaced
16 bytes apart within one RDRAM page. The 16-load loop shares its
body and branch sequence with #993. All prefixes execute at the
same addresses and vary the immediate trip count. Parameter `1`
executes the same loads at the same entry address with a 32-load
unroll to expose branch overhead.

On NTSC, the fixture crosses an empty VI field using temporary
geometry, stops VI and restores the entry timing before the first
sample. It compares H_SYNC 2047 and 3093 while parked and restores
the original VI state afterward. The cold short arm uses the
inherited value. The warm path can program 2047 to produce the
same short-period control. It leaves RI programming intact, checks
idle DMA and launches no SI work. Each prefix opens at the same
targeted Count distance after a witnessed BANK rise in each period.
Launch targets are 192, 1,088 and 1,312 Count. The latter two place
the end of the 512-load short-period window on opposite sides of
the fifth refresh opportunity. The second visit reverses period,
launch and prefix order.

The pre-run BANK brackets measure the cadence in each block after a
fixed settling interval whenever the fixture changes H_SYNC. A copied
scratch worker warms its code and result lines, polls BANK with the live
timestamps in registers, and takes a fresh starting sample after recording
each edge. The I-cache fills for the load loop precede its launch gate.
Only dependent KSEG1 loads
access the bus between the Count stamps. The terminal pointer,
exhausted loop counter and unchanged ring links establish
completion. Results are in CP0 Count, which advances at half
PClock. [VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
[RCP refresh register](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Read the raw IRG1 packet with `python3 tools/check_idle_ring.py CAPTURE`.
The packet keeps every interval and the per-visit short-minus-long
contrasts can be computed directly from the recorded rows. The
post-window BANK bit is an endpoint observation. It cannot count
refreshes during a long run.

The guest checks the cadence brackets and every absolute duration
against its own line period, launch target and unroll bands. It
checks the 4,096-load short-minus-long contrast in each visit and
the added short-period 512-load cost from the middle to the late
launch. That 512-load contrast resolves one extra refresh opportunity
and has a 24–48 Count band for both unrolls. The 64-load endpoint
also distinguishes the short-period windows that pass the first
opportunity from the windows that finish before it.

#### Read prefixes across successive BANK opportunities

Run #2518 with parameter `2` or `3` for the precision scopes in
reciprocal order. They use the same uncached page, circular ring
and three-slot loop control. Each launch finishes one designated
prefix. The full groups preserve the original branch cadence.
The last group falls through to a straight tail that closes directly
after the designated dependent load. The 32-load padded arm puts
three register-only slots after the first 16 loads of each group
so its spacing matches the 16-load branch arm.

The fixture settles after changes to H_SYNC before acquiring the BANK
brackets. The sampler warms its copied code and live record before polling RI.
Four transition brackets precede the train and four follow it. Each
bracket retains both RI reads and their Count stamps. The opening
uses the midpoint of the last rising BANK bracket and phase 2
relative to the in-fixture DPC origin. The opening and dependent-use
close have Count triplets. Only the scheduled loads and register
instructions execute between them. H_SYNC 2047 is the main arm,
with H_SYNC 3093 as the period control. VI fetch and DMA stay idle,
and refresh remains enabled.

The +192 Count schedule covers the first five expected opportunities.
The 175 and 209 Count leads move the second collision relative to the
225-load cut. The 109 Count lead targets the 16-only branch after
112 loads, with an equal-spacing register-pad comparison. The ROM
checks the quiet cadence and timing flanks while the decoder retains
the mixed boundaries. Projected opportunity windows provide timing
comparisons across prefixes. A BANK sample records the bit at the
read and a projected window places a possible opportunity between
the observations.

```sh
python3 tools/scope_mailbox.py select accu64.z64 irg-prefix.z64 2518 2
python3 tools/check_idle_ring.py mailbox.bin --check
```

`SYNC` is a NOP on the VR4300; it does not establish write-buffer or RDRAM
completion. The historical `mem.store-drain` names identify CPU store
instruction windows, with data checks afterward. They must not be read as
proof that the last external write completed before the ending timestamp.
[NEC instruction definition, p. 524](https://hack64.net/docs/VR43XX.pdf#page=524)

## Cached LD to cached or uncached SD

ID 858 copies 301 or 309 aligned doublewords between private
Expansion Pak buffers at `500000` and `502A00`. Both aliases use
the same six-instruction loop. The source and destination are
warmed before each timed interval. In the cached-destination arm
the guest checks the cached payload and the old backing values
before an explicit line writeback. In the uncached-destination
arm it reads the backing payload directly. Both arms check the
uncopied tail, the source and guards on both ends.

The `LDSD` trace records four raw Count samples in order. The
first is at loop entry after setup. The second follows the last
iteration and precedes SYNC. The third follows SYNC, so it can
be compared with either loop entry or the pre-SYNC sample. The
fourth follows a dependent KSEG1 read of the last doubleword.
That read witnesses CPU-visible data and its interval includes
the read latency and the next Count sample. The empty-copy
control measures the same sequence using a guard word. The
`LDSDDELTA` records report signed differences for the loop,
SYNC interval, dependent read, through SYNC and through read.

The fixture compares VI stopped after an empty field with active
16-bit scanout at raw CURRENT line 192. It records VI_CONTROL,
both vertical and horizontal windows and the beam before and
after each interval. A guarded private stack uses separate
D-cache indices so startup and menu entry preserve the same
copy-line residency. The trace records the stack pointer.
The other bus masters are idle. Four repeats alternate the context and copy-arm order, reporting
unsigned Count intervals and signed alias, size and video deltas.
With VI stopped, both aliases start from the same RI BANK rising
edge delay (160, 800, 800, 160). With scanout active the sampler
brackets CURRENT 190 to 192. `LDSDOPEN` retains the delay and edge.
The ROM grades the alias difference by opening and length, the
eight-copy increment by alias, and the scanout cost by alias and
stopped delay. Uncached size comparisons subtract both elapsed
edge-to-loop-end brackets. They must contain the 72 Count cost
of eight more stores. The cached size contrast uses loop stamps
directly. Bit `0x100` identifies a loop timing miss.
[Console qualification](qualification/memory.md#cached-ld-to-cached-or-uncached-sd)

## Clock phase and cache controls

Every ordinary cohort measures 128 delay settings, each in both control-first
and treatment-first order: 256 pairs / 512 measured windows. The first 64
settings use consecutive delay counts. The remaining 64 use
`((phase - 64) * 73 + 17) % 2048` to spread starting times over a wider window.
Each extra delay iteration is five CPU instructions/cycles in the warm loop.
Five is coprime with both Count's two-cycle cadence and the three-CPU-cycle
period of the CPU/RCP clock relationship. Delay is placed **after** the last
MMIO read so an uncached register transaction cannot immediately resynchronize
the CPU and erase the intended sweep. Zero delay has its own shorter branch
path. Both arms use the same delay routine and timestamp instruction sequence.
The SI completion-bracketing loop uses delays 0–7, repeated sixteen times,
so its launch-to-measurement gap stays below a microsecond while its long
measured window spans the short DMA. The refresh-specific sweep is described
below.

The VI cohort uses 16 settings, each in both orders, to bound the runtime of
waiting for scanlines. Each horizontal-window change waits for vertical blank
at halfline 522; changing `VI_H_VIDEO` during active scanout can wedge VI
fetching and leave a striped display. The first arm starts with an empty
window and allows a field to settle before sampling. The first eight use consecutive delays; the remaining
eight use `((phase - 8) * 293 + 17) % 2048`. Each arm selects the same visible
scanline, distributed from line-counter values 80 through 320, and waits
through the preceding line after selecting its window. Fine and coarse delays
then vary position within or beyond that line. Geometry is fixed progressive
NTSC in both arms. A bounded scanline wait must succeed.

The ordinary probes **sample phase sensitivity**, including Count rounding and
CPU/RCP arbitration variation. Refresh is suppressed in 900–947; the
contention groups retain its variation. They do not claim to lock the CPU to an RI
refresh edge or match the exact instantaneous bus phase between separate arms.
Small paired differences can be negative. Retain repeated-run envelopes and
both extrema rather than treating a one-tick difference as a regression.
The stride experiment also changes the footprint and address sequence; it
does not uniquely identify a particular RDRAM bank or row timing parameter.

All timed code is fixed assembly, with no stack or result stores inside the
Count bracket. A discarded call warms its instruction path before every
measurement; the real call repeats cache preparation. The cache hit/miss
experiments use 64 consecutive 16-byte D-cache lines. Clean/dirty victims are
8192 bytes from their corresponding targets, matching D-cache indexes with
different tags. Assembly performs the last preparation accesses, avoiding C
stack traffic between preparation and timing. Pointer rings close after
exactly 64 dependent loads and their final pointer is checked. Stream reads
and stores have separate data witnesses.

## Bus ownership and contention witnesses

The runner drains and suspends SDK Joybus work for memory tests, including
individual reruns. Each measured cohort masks CPU interrupts, blanks ordinary VI scanout,
and requires an idle SP, AI, PI, SI and DPC command interface. Background
refresh is paused only for baseline groups 900–947, with accelerated recovery
sweeps between short groups. Contention and refresh-specific groups retain it. Device-state checks, data initialization and cache
maintenance occur outside the timing bracket. Cleanup restores CPU Status,
VI registers and borrowed SP DMEM and DMA cursors. Polling is bounded.

SP contention uses 32 rows of 4096 bytes (128 KiB), with no skip, in a private
RDRAM buffer separate from the CPU ring. The halted SP's DMEM wraps within
each 4 KiB row. DMA starts in assembly before the phase delay. The same
SP_DMA_BUSY reads bracket delay plus timing in both arms. Treatment requires
busy at both ends and control requires idle at both ends. A single transfer
is launched, so the busy endpoints witness overlap throughout the timed
window. Completion and changed endpoint tags are checked before proceeding.
The former DMEM contents and SP cursors are restored after the row.

VI contention keeps the timing generator enabled in both arms, enabling
pixel fetch only in the treatment's horizontal window. Disabling VI entirely
is unsuitable for matching scanline progression. The CPU ring and framebuffer
do not overlap. Both blanked and active scanout can have timing variation;
the test retains it rather than imposing a positive minimum difference.

RDP, AI and PI also require idle at both busy witnesses in the control and
active at both in the treatment. RDP uses a private 512×128 RGBA16 fill with
a terminal FullSync. A priming FullSync establishes an idle control state;
command/DMA/pipe busy bits witness activity, and completion must raise MI.DP.
Changed first/last pixels verify the fill. The fixture restores DPC control
flags and acknowledges its own interrupt. The application reserves RDP
render state for these tests; ordinary UI drawing uses the CPU. Color-image,
scissor and fill-mode commands are write-only state owned by the fixture.

AI uses a silent 128-byte buffer at DACRATE 1520 and BITRATE 22. Its BUSY
flag must span the measurement. The descriptor drains before the next arm;
cleanup disables AI and acknowledges its interrupt. Like the audio suite,
this fixture owns the write-only DAC/precision settings. Individual DMA beats
are sparse, so the phase sweep retains windows with and without a beat.

PI copies 32 KiB from this ROM into a separate private buffer. Both transfer
endpoints must replace inverted source tags, PI busy must span the window,
and cleanup restores both address cursors. An initially pending PI interrupt
is left pending; otherwise each test-owned interrupt is acknowledged. A
pre-existing PI error prevents taking ownership.

SI is a short transfer, so requiring busy after a long CPU window would
exclude the completion burst itself. Its matched 4096-load loop requires
busy immediately after launch and idle at the end, spanning transfer
completion. The fine delay is under a microsecond. All 64 destination bytes
must change from inverted tags to the saved PIF RAM contents. No PIF command
is written or controller accessory accessed. SDK Joybus is already drained
and suspended. Each transfer is acknowledged and the SI cursor restored.
The marker-to-Count gap is still a few instructions; the witness is not an
electrical timestamp of an individual bus beat.

Skip reason 1 means the SP was running or transferring; reason 2 means another
guarded bus master had active or unsuitable pending/error state. Runner skip `0x100` means SDK Joybus failed to
drain. An exact setup failure has the following bitmap, with arm in bit 8,
phase index in bits 22:16 and pair order in bit 24:

| Bit | Failure |
|---|---|
| 0 | VI scanline wait expired |
| 1 | Selected master's busy/completion witnesses did not match the arm |
| 2 | SP DMA failed to drain |
| 3 | DMA/fill destination tags did not change as expected |
| 4 | CPU load-ring, stream-read or store data witness failed |
| 5 | Elapsed Count was zero or exceeded the 10 ms sanity limit |
| 6 | Refresh-bank 0→1 transition was not observed within the polling bound |
| 7 | RDP/AI/PI/SI failed to complete within its bound |

## Phased cached workload across VI and SP delivery

ID 1442 uses a guarded, cached
pointer walk and one authored RSP task. The worker visits a
4 KiB ring in 64 slices and verifies the pointer, sum and
backing data. Identical code runs with warm or invalidated
data. The preceding milestone is a bracketed transition to
VI halfline 112 with H_START closed. Three worker deadlines
and two independent SP release deadlines put the same work
on either side of a VI line interrupt at halfline 118 and a
tagged RSP BREAK. Two visits reverse the matrix.

Every arm observes raw MI through the same polling code.
Immediate delivery admits real IP2 interrupts at checkpoints
between worker slices. A companion runs a short peer after
ERET and before dispatching the original worker. The
deferred arm leaves CPU delivery masked until the worker has
finished. It retains both raw edge apertures. Simultaneous
pending sources can share one exception entry and preserve
their separate raw observations and ACK state.

The custom exception vector reads Count in its jump delay
slot. A second bracket spans ERET and its first landing
instruction. The landing checks that EXL and ERL are clear.
The resumed worker's first instruction reads Count again.
The report ties that stamp to the same worker entry PC and
saved next pointer. Service before the worker starts or
after it finishes has no continuation stamp. Worker wall
time, time inside slices, and peer work outside EXL have
separate fields.

The decoder retains signed intervals from raw assertion to
service and from EXL exit to actual worker continuation.
It also retains actual launch beam, release skew, Cause,
EPC and both raw event orders. These are CPU sampling
apertures for the authored checkpoint schedule.

```sh
# USB commands on accu64.z64: RUN 1442, then RAW 1442
python3 -B tools/check_workload_irq_phase.py report.bin --json decoded.json
```

[Console qualification](qualification/memory.md#phased-cached-workload-across-vi-and-sp-delivery)

## Hit Writeback Invalidate D, SYNC and uncached stores

ID 1418 prepares two private
16-byte lines at distinct D-cache indices. It tests both
clean, dirty left, dirty right and both dirty, then repeats
with both addresses shifted by 16 bytes. An uncached tail
marker distinguishes actual writeback from an untouched clean
line. The short arm checks the published first word too.
The full arm checks that the later stores replace both first
words while the tails retain the writeback witness. Separate
backing changes and cached reloads check invalidation.
Interior words and adjoining guards also remain checked.

The assembly installs two bodies at the same aligned
instruction address. They share the opening Count read,
both `CACHE 0x15` operations and the first SYNC. The short
body samples Count there. The full body executes two
KSEG1 word stores and a second SYNC before sampling Count.
The bodies contain no device reads. The publication and
refill checks run after the closing timestamp.

The guest settles 320×240 RGBA16 NTSC with visible scanout
or H_START zero and uses both halfline 4 and 114 as beam
anchors. The timing selector begins at least 2,048 Count later.
It targets the two observed Count halves in each of the three
Count residues and records the actual opening Count and half.
A fixed, warmed gate selects each phase relative to the same Count
origin. Packet version 2 appends that origin after the trials so the
decoder can account for a Count wrap. The timed body must open six CPU clocks after the selector
stamp. All six phases must match their requested openings on the first
visit. The ROM checks each duration against its actual opening half.
The relative CPU/RCP phase uses the opening CPU-cycle index
modulo three. A post-body beam read brackets where the work
landed. SP stays halted, the DPC range stays idle and automatic
refresh stays enabled. AI is drained and PI/SI stay idle.

```sh
# USB commands on accu64.z64: RUN 1418, then RAW 1418
python3 tools/check_dcache_hit_vi.py report.bin --check-timing --summary
```

The checker reports phase-matched dirty-minus-clean,
full-minus-short, visible-minus-blank and shifted-minus-unshifted
contrasts. It also retains signed deviations from the console
counts by opening half. `--check` verifies the geometry and
data witnesses independently of the timing check. Omit
`--summary` for the raw Count and per-line cache observations.
[Console qualification](qualification/memory.md#hit-writeback-invalidate-d-sync-and-uncached-stores)

### Same-layout short-body controls

Use ID 1419 to replace the two CACHE slots and SYNC
with NOPs. Use ID 1420 to keep the two CACHE
operations and replace only SYNC. ID 1418 runs the original
CACHE/CACHE/SYNC instruction sequence.

Each control uses the original Count read addresses, full
timed body, cache-line placement and phase sweep. After the
timed code returns, the controls execute CACHE/CACHE/SYNC
before checking backing words and invalidation. The data
checks therefore witness the post-bracket publication
protocol. The original cartridge independently checks
publication by its timed CACHE sequence.

```sh
# USB commands on accu64.z64: RUN 1420, then RAW 1420
python3 tools/check_dcache_hit_vi.py report.bin --short-body cache-pair --check-timing --summary
```

Pass `--short-body empty` for the NOP capture. The decoder
uses the selected short-body Count reference and the shared
full-body reference, with the original signed deviation and
phase checks. Save each ROM or capture before switching the
build to another variant.
[Console qualification](qualification/memory.md#cache-only-and-nop-timing-controls)

## Hit-cache maintenance in stopped VI

**#2508 HCM1** runs a four-instruction loop from warmed cached RDRAM.
One fixed instruction slot holds a NOP, Hit Writeback D (`CACHE 0x19`)
or Hit Invalidate I (`CACHE 0x10`). The worker keeps its instruction
indices clear of the I-cache operand and all timing state in registers
through the ordered read. It crosses an empty VI window before parking
scanout, checks for idle DMA, and leaves refresh enabled. The full
profile launches at +384 and +1,536 Count from a rising RI BANK bracket
and visits the arms in both orders.
[VR4300 User's Manual, CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

The D-cache arms cover one probe and 25-probe streams with invalid,
matching clean, mismatched dirty and matching dirty operands. The
matching-dirty streams put the only dirty line last, put four dirty
lines at the end, or spread them over indices 0, 8, 16 and 24. The
same final operand supplies the uncached dependent-read witness.
The packet records stamp positions after the loop, after SYNC and
after the read. SYNC executes as a NOP on the VR4300. The value from
the uncached read, backing words, data guards and tags are checked
separately. [VR4300 User's Manual, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

The I-cache sweep uses 13 addresses at a 32-byte stride. It records
all operand tags before and after the sweep. A fixed call to the
last operand records the successor fetch interval and verifies its
tag and return value. An uncached read of that operand orders the
tag-record stores and primes the backing page before the call.
Invalid, mismatched and matching preparations
each have a NOP control.

`RUN 2508` selects the compact Default matrix.
`RUN 2508 00000001` selects the full scope. The decoder preserves
paired issue, ordered-read and successor differences in Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hcm1.z64 2508 1
python3 -B tools/check_hit_cache_maintenance.py capture.bin --check
```

[Console qualification](qualification/cpu.md#hcm1-hit-d-cache-writeback-and-i-cache-invalidate)

### Hit Writeback Invalidate D lookup and cadence

**#2508 HWI1** uses the HCM1 instruction slot at `0x801a6280` for
NOP, Hit Writeback D (`CACHE 0x19`) and Hit Writeback Invalidate D
(`CACHE 0x15`). It uses the same four-instruction loop with a 16-byte
stride and visits each operand once. It uses disjoint data indices at
`0x801aa000`, with congruent mismatched tags at `0x801ac000`.
A matching `0x15` writes dirty data back and clears validity.
[VR4300 User's Manual, Chapter 16 CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

Single, five-line and 25-line streams cover invalid, clean and
dirty-mismatched tags. Matching dirty arms use one line by itself,
one at the end of the long train, four adjacent lines, and four
spaced lines. The guest checks pre/post tags, the final ordered word
and all backing words and guards after recording the timing cuts.
#1662 independently checks hidden dirty state across tag revalidation.

The worker warms the copied image, drains setup traffic before the
aperture and brackets a rising RI BANK transition with VI stopped and
DMA idle. It opens after +384 or +1,536 Count and checks that the BANK
word holds through the timed read. The measured loop fits inside one
I-cache line. The open and ordered-read stamps use pairs spaced three
CPU clocks apart. The loop-exit and pre-read stamps straddle SYNC and
one NOP at the same spacing. These pairs resolve the Count halves
with timing state held in registers until after the read.

The ROM scores exact issue time. Each CACHE adds four CPU clocks per
lookup. Matching dirty lines add six clocks per writeback for either
opcode. Matching clean lines add two more clocks for `0x15`. The
post-SYNC uncached read has its own timing check and preserves the
longer tail after adjacent dirty hits.

Parameters 6 and 7 select reciprocal visit orders. HCM1's Default
row and full parameter 1 retain their original arms and grades.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hwi-forward.z64 2508 6
python3 -B tools/scope_mailbox.py select accu64.z64 hwi-reverse.z64 2508 7
python3 -B tools/check_hit_cache_maintenance.py capture.bin --check
```

[Console qualification](qualification/cpu.md#hwi1-hit-writeback-invalidate-d)

### Prior-page writeback and ordered read

**#2508 HWP1** fixes the final dirty Hit Writeback D in slot 24 of a
25-probe train. A second dirty hit can occur in slot 23, in slot 16
on the same 2 KiB page, or in slot 16 on a different 2 KiB page of
the same 1 MiB region. Slot 16 uses a prepared base pointer at the
same cache instruction in every active arm. The final-only arm
keeps the earlier operands clean. A sham puts a NOP at each CACHE PC
and leaves the final line dirty in cache.

Every history is crossed with an uncached dependent load from the
final writeback word or the corresponding word on the displaced
page. Both loads run immediately after the SYNC bracket or after
32 ALU instructions. A separate read checks publication of the last
dirty write even when the timed load reads the displaced page.
Backing data, guards, and pre/post D-cache tags are checked for both
writeback placements.

The code runs hot with VI stopped and DMA idle. The 80 arms span
+384 and +1,536 Count from a rising BANK sample and run in both
orders. The packet records the BANK aperture, issue, SYNC, gap,
and load intervals separately. The ROM scores absolute timings,
immediate read differences between dirty-hit histories, and
convergence after the longer gap.

`RUN 2508 00000002` selects HWP1.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hwp1.z64 2508 2
python3 -B tools/check_hit_writeback_prior_page.py capture.bin --check
```

[Console qualification](qualification/cpu.md#hwp1-prior-page-writeback-and-ordered-read)

### MI read after cache writeback

**#2680 MWB1** uses the HWP1 cache train, scratch indices, seed words,
and two refresh-relative launch ages. Slot 16 writes back a dirty line
from the final line's 2 KiB page or its congruent peer page. The
final-line-only control keeps slot 16 clean. Slot 24 then hits a clean
or dirty line. The instruction sham replaces CACHE
with NOP at the same PCs. Every case has forms with SYNC and with NOP
at the SYNC PC. All accesses through the timed successor run in the
warmed sampler. The original word, backing guards and cache tags are
checked after the timing window. [VR4300 User's Manual, cache and write buffer](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=280)

The fixed uncached `LW` reads `MI_VERSION` after 0, 1, 2, 4, 8, 16 or
32 ALU slots. The immediate and 32-slot comparisons also sample
`MI_INTR`, `VI_WIDTH`, both RAM pages, and a register-only successor
at the load PC. The natural eviction control replaces the final hit
with a congruent load miss that evicts a clean or dirty victim. Each
active arm has its own sham adjusted to the observed read opening age.
The packet retains launch, issue, SYNC, read opening and return stamps.
The matched-age tolerance is four Count, and a missing refresh match
fails the fixture checks. [VR4300 User's Manual, Count and CACHE](https://hack64.net/docs/VR43XX.pdf#page=164)

Original hardware paid about 3 Count before an immediate load opened
after the dirty hit. The `MI_VERSION` service interval then grew by
2–4 Count for the same-page history and 8–9 Count for the displaced
history compared with the clean hit. With only the final line dirty,
the service interval grew by 6–8 Count. `MI_INTR` and `VI_WIDTH` also
showed an immediate residual after the displaced history. The
register-only successor bounded the stamping cost. The delayed MI
reads converged within Count rounding. These observations describe
the CPU-visible ordering and service intervals. The fixture leaves
the internal arbitration point unresolved.

Default samples early, intermediate and settled MI probes, both page
histories, both SYNC choices, the other targets and the eviction
controls. `RUN 2680 00000001` and `RUN 2680 00000002` select the full
sweep in forward and reverse order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mwb1.z64 2680 2
# Retrieve RAW 2680 after the scoped run.
python3 -B tools/decode_mi_after_writeback.py capture.bin
```

#### Writeback overlap by successor

#2680 parameters `a` and `b` select MWR1 in reciprocal orders.
They keep the MWB1 CACHE at `0x801a6380` and successor LW at
`0x801a6428`, with no SYNC and 0, 2, 4, 8, 12 or 24 integer
slots before the successor stamp. Targets are MI_VERSION, VI_WIDTH,
SP_STATUS, DPC_STATUS, RI_REFRESH, halted SP DMEM, the uncached
final line and an arithmetic control at the load PC. Each target
replays the same-page, displaced-page and final-line-only histories
with matched dirty, clean and register-only predecessor controls.

The copied worker warms the original code and operands, then
brackets rising RI BANK. Its guarded DPC origin selects phases
0, 2 and 4 before the CACHE train. The opening triplet and fixed
one-clock issue pair recover the half of Count before the read.
The dependent use precedes the return triplet and all subsequent
device observations. This separates the CACHE issue interval
from read service and total CPU clocks. The no-CACHE references
match each active arm at its realized successor phase and
refresh-relative age. The ROM checks the tags, backing words and
stable device registers, and retains the raw timing stamps.
[VR4300 User's Manual, load interlock, Count, and CACHE](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM scores the issue interval, isolated service, and each
phase's dirty-minus-clean read-service difference. With the
same-page predecessor, the final dirty hit adds six clocks before
the successor opens. Read service adds another six clocks for
immediate MI and three for the external replies. The external
paths converge by four slots and MI by eight. Displacement leaves
a positive register residual at 12 slots and none at 24. Halted
DMEM has a longer isolated service than the remote register
reads and follows their dirty-minus-clean curve. An uncached
read of the final RDRAM line can gain row locality after the
dirty write. RAW reports signed CPU clocks. The shared test row
rounds a timing error outward to Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mwr1.z64 2680 a
python3 -B tools/decode_writeback_return.py mailbox.bin --check --json
```

#### Dirty victim, isolated writeback and SP lead

#2680 parameters 3 and 4 select the reciprocal DVR1 eviction sweep.
Parameters 6 and 7 replace the congruent LW with Hit Writeback D in
the same slot. Both paths retain the MWB1 victim at `0x801aa180` and
the demand and successor PCs at `0x801a6380` and `0x801a6428`. The
congruent demand address is `0x801ac180`. The fixture keeps VI fetch
off and leaves the DPC parked.

The worker warms the existing primer indices and the complete
code image. It brackets a rising RI BANK edge and uses the guarded
DPC Count origin to open the demand on relative phases 1, 3 and 5.
The same 128-byte SP DMA uses physical source `0x201000` and DMEM
`0xe00`. The launcher moves only the SP length store and its
bracketing stamps in the pre-demand NOP runway. It sweeps separations
12–63 in one CPU clock steps, with an idle control and longer leads
80, 112 and 160. The source is in a different 1 MiB address interval
from both CPU lines. [VR4300 load interlock and Count, §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The immediate MI read keeps the original zero-slot path with SYNC
replaced by NOP. A warm-load successor uses the line already touched
at the demand PC. A prefix ends after the demand and dependent use
and recovers the closing Count half there. The other replays sample
SP_DRAM_ADDR independently at the demand and successor PCs. Settled
checks cover the cursor, DMA payload and guards, cache tags and
original backing words. The cursor register can return after SP
service. A terminal value leaves the last parcel's timing unresolved.

The ROM checks phase-matched dirty and clean pairs, the exact
phase-specific elapsed clocks and the SP observations. The shared
#2680 result expresses clock errors in Count and rounds a
half-Count miss outward. Default keeps the earlier MWB1 checks
and adds the phase 1 DVR1 pairs with SP parked, lead 40 and lead 45
using the same quiet setup. Parameter 5 exports that compact DVR1
capture separately. Default continues to export its MWB1 packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr1.z64 2680 3
python3 -B tools/check_dirty_victim_retry.py mailbox.bin --check
```

#### CPU-started SP publication sweep

#2680 parameters 8 and 9 visit the isolated DMA matrix in reciprocal
orders. The CPU writes one SP_RD_LEN descriptor while SP is halted.
The source stays at physical `0x201000`, the destination stays at
DMEM `0xe00`, and the tap stays at the DVR1 opening PC `0x801a6380`.
The main arms use 128- and 256-byte continuous reads. The latter
contains two 128-byte parcels in one descriptor. No-DMA arms replace
the length store with a NOP. They use the working cursor and length
read back before the visit as their value controls.

The worker fills its instruction lines, brackets a rising RI BANK
edge and primes the source page before its Count gate. The guarded
DPC origin and opening stamps establish all six CPU/RCP phases.
The offer moves through separations 1–16 in single-clock steps.
Later taps include 20–24 for the second parcel and drained controls.
An alternate primer on the next page in the same bank tests the
first, second and sixteenth slots of the 128-byte read. The guest
requires overlapping BANK-relative ages at a shared phase and gap.

SP_DRAM_ADDR, SP_MEM_ADDR, SP_DMA_BUSY, SP_RD_LEN and the first and
last destination words each have their own replay. Another replay
replaces the read with an MFC0 Count at the same PC. Count samples
before RD_LEN and after the dependent use give the exact CPU offer
slot, matched CPU tap slot and return interval. The tap slot
describes when the CPU reaches the instruction. The register value
describes the subsequent response aperture, including any wait.
The guest grades the phase-controlled values and return clocks
separately and checks both settled cursors, RD_LEN, idle HALT,
the complete payload and adjacent guards after each arm.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RSP Programmer's Guide, DMA Wait](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

For the 128-byte read, the gap-1 register tap returns +128
in 32–33 CPU clocks, compared with the 24–25 clock idle latency.
For 256 bytes the same tap returns +128 with RD_LEN at `0x78`.
At gap 22 the second parcel is visible on relative phases 1 and 4.
At gap 23 it is visible on all phases. The alternate primer adds
7–8 clocks to the early DMEM response without changing the cursor
response. These timings distinguish CPU-visible cursor progress
from DMEM return timing.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-sp.z64 2680 8
python3 -B tools/check_dvr_sp_publication.py mailbox.bin --check
```

#### SP local memory at terminal DMA release

#2680 selectors `0000000c` and `0000000d` reuse the DVR1 publication
worker in reciprocal orders on NTSC. Each replay uses the same RD_LEN
offer, load PC and Count stamps. A dry replay replaces the offer with
a NOP. A separate issue-only replay replaces the load with a Count
read. The other five replays independently read SP_DMA_BUSY, SP_STATUS,
the first and last DMEM words in the descriptor, or a seeded IMEM word
outside its destination. Each row retains the read duration, returned
value, DPC phase and BANK bracket. The guest checks the complete DMEM
transfer, the IMEM word and its guards, both terminal cursors,
RD_LEN and idle HALT.

At the first sampled gap of one CPU clock, the two DMEM loads and the
IMEM load all return more slowly than their dry replays. The two DMEM
loads already return transferred data and the IMEM word retains its
seeded value. This is consistent with a common local-memory gate during
DMA. The two status reads return BUSY and have shorter spans than the
three local-memory reads.

| Descriptor and primer | Dense gaps | First BUSY-clear and dry local-memory cut by CPU phase |
| --- | --- | --- |
| 128 bytes, source row | 43–51 | 45 / 45 / 46 / 45 / 45 / 46 |
| 256 bytes, source row | 70–80 | 74 / 73 / 74 / 74 / 73 / 74 |
| 128 bytes, opposing row | 49–56 | 53 / 52 / 53 / 53 / 52 / 53 |

The result is the same for SP_DMA_BUSY and the DMA_BUSY bit in
SP_STATUS. At all six phases, the three local-memory reads first equal
their dry spans at the same cut that both status reads see idle. The
256-byte descriptor adds 28–29 clocks to the boundary relative to the
128-byte descriptor. Displacing the source-row primer adds 7–8 clocks.
The 160-clock cuts confirm that all five reads remain settled. The
agreement is between CPU-visible replays at one-clock cut spacing.
[RSP Programmer's Guide, DMA Wait](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-release.z64 2680 0000000c
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin
```

#### SP DMA register return paths

#2680 selectors `00000020` and `00000021` compare SP_DRAM_ADDR,
SP_STATUS, VI_WIDTH and MI_VERSION in reciprocal order. The
128- and 256-byte active replays use the publication sampler's
read PC, source primer and issue-only cut. One dry NOP replay
serves both lengths because the descriptor is unused in the dry
path. Gaps are 1, 5–14, 20–27 and the settled control at 160
CPU clocks. The guarded DPC Count origin selects all six phases.
Register replays must share an RI BANK aperture with their controls.
The sampler audits its measured instruction lines after closing.

All four targets take extra clocks at gap 1. MI_VERSION reaches its
dry curve by gap 10, while SP_DRAM_ADDR, SP_STATUS and VI_WIDTH share
an excess through gap 13. For 256 bytes, those three peripheral ports
gain three clocks at gap 22 on phases 1 and 4, where the independent
cursor tap sees the second parcel. The same three-clock excess
appears on all phases at gaps 23–26. At gap 27 it is 5 / 4 / 3 clocks
by phase. MI_VERSION stays on its dry curve at those later cuts.
The later delay reaches a VI register with no SP state to publish.

Two matched two-block descriptors hold the first source and DMEM
destination fixed. The skip field moves only the second source block
to the next RDRAM page. At the sampled boundaries it changes the
cursor and payload while preserving the peripheral return clocks.
The guest checks exact phase-dependent clocks and retains signed
contrasts, both settled cursors, terminal length, pending state,
payload and guards.
[RSP Programmer’s Guide, DMA length and skip](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-registers.z64 2680 00000020
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin
```

#### Peripheral return at the second and third SP DMA parcels

#2680 selectors `00000022` and `00000023` sample each gap from 19
through 46 for one 256-byte descriptor. Selectors `00000024` and
`00000025` sample gaps 21–33 and 46–75 for one 384-byte descriptor.
Both pairs run reciprocal orders, with an early gap of one and a
settled gap of 160 clocks. Each cut includes a local MI_VERSION read.
Selected cuts in the short sweep include a 128-byte descriptor control.
The worker retains the
register probe's opening PC, source-row primer, dry runs, and
Count-only issue replay. It changes the second row's DRAM address
at gaps 21–32 and 160 in a pair of otherwise identical two-block
descriptors using the RD_LEN skip field. Each arm checks both final cursors, terminal
length and idle state, the whole payload, and adjacent guards.
[RSP Programmer’s Guide, DMA length and skip](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

The table gives the first cut that shows the advanced cursor and
extra return clocks, and the first later cut that returns to the
dry timing. Phases are the three RCP residues, repeated in the
second Count half.

| Descriptor and continuation | Cursor advances and peripheral delay starts | Peripheral delay settles |
| --- | --- | --- |
| 256 bytes, second parcel | 23 / 22 / 23 | 32 / 31 / 32 |
| 384 bytes, second parcel | 23 / 22 / 23 | 32 / 31 / 32 |
| 384 bytes, third parcel | 51 / 51 / 52 | 60 / 60 / 61 |

SP_DRAM_ADDR and VI_WIDTH return at the same measured times throughout
the grid. The 256-byte linear and split descriptors reproduce the same
cursor and timing curves. Moving only the second block to the opposing
page advances the reported address by `0x780` and leaves the timing
curves equal. The 128-byte descriptor stays on its dry curve at the
selected later gaps. The local MI_VERSION spans also match their dry
controls at the sampled continuation cuts. The cursor remains advanced
while peripheral return timing settles. These CPU-visible edges leave
the order of internal command offers and data beats unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-continuation.z64 2680 00000022
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json > edges.json
```

#### Posted SP address store and DMA launch

#2680 selectors `0x26` and `0x27` extend the register return sampler
with a same-value SP_DRAM_ADDR store between the NOP and RD_LEN
controls. They retain the fixed `0x801a6380` tap, the source page
primer, all six guarded DPC phases and both reciprocal orders.
Each visit seeds the working cursors using a drained 8-byte transfer
ending at physical `0x201000` and DMEM `0xe00`. The timed store slot
then holds NOP, SW to SP_DRAM_ADDR with value `0x201000`, or SW to
SP_RD_LEN with a 128-byte descriptor. The dry arms check untouched
DMEM, length and working cursors before verifying the staged
descriptor with a length write outside the measurement. Every visit
checks the payload, HALT, idle DMA and pending state.

MI_VERSION, VI_WIDTH and SP_DRAM_ADDR each get an independent
dependent LW at gaps 1–17 and 160 CPU clocks. A Count-only replay at
the same PC checks the live issue gap. The worker brackets a fresh
rising RI BANK edge and closes all Count stamps by +576 Count from
the earliest possible edge. In-RAM packet capture follows the timed
window. The guest compares exact read words and clock counts and
checks that the matched BANK apertures overlap.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RSP Programmer's Guide, DMA Wait](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

The address store delays MI_VERSION by 8–9 CPU clocks at gap 1
and matches RD_LEN at every sampled cut. MI_VERSION is on the
NOP curve in all phases by gap 10. VI_WIDTH and SP_DRAM_ADDR
share the same clocks. The address store adds 4–6 clocks at
gap 1 and reaches the NOP curve in all phases by gap 7. RD_LEN
adds three clocks over the address store at gaps 1–8, another
three clocks at gap 11 and a phase-dependent tail through gap 13.
The two dry arms read SP_DRAM_ADDR as `0x201000` and the RD_LEN
arm reads `0x201080`, including at the earliest tap. These are
CPU-visible response intervals. The internal admission time of
the posted write or first DMA request remains unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-launch.z64 2680 26
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json
```

#### DPC status reply across SP DMA

#2680 selectors `0x28` and `0x29` use the launch-only worker at
`0x801a6380`. The independent taps read idle DPC_STATUS, VI_WIDTH
and SP_DRAM_ADDR. Each has a Count-only issue control at the same
PC. Reciprocally ordered treatments are NOP, a same-value
SP_DRAM_ADDR store, and SP_RD_LEN launches of 128 and 256 bytes
from physical `0x201000` into DMEM `0xe00`. The source primer,
guarded DPC origin, all six issue phases and fresh rising RI BANK
aperture are shared. No DPC command or counter reset occurs in the
sweep. The guest checks that DPC_STATUS retains its idle word and
scores return clocks separately from register data.

In the sampled cuts DPC_STATUS stayed at `0x00000080`, and all
three registers had identical phase-matched response clocks. At
gap 1 the address-only store adds 6 / 4 / 6 CPU clocks over NOP
and both DMA lengths add three more. With 256 bytes, the second
parcel adds 0 / 3 / 0 clocks over the address-only store at gap
22, where the independent cursor read reaches +256 bytes on
phases 1 and 4. Starting at gap 23 the second parcel is visible
on all phases. The 256-byte return excess at gaps 26–32 equals
the first parcel's excess at gaps 8–14. At those later cuts the
128-byte arm remains on the idle curve.

The common profile describes when the CPU gets its reply. A
stable idle word leaves the DPC's internal sample time unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-reply.z64 2680 28
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json
```

#### SP DMA launch across descriptor lengths

#2680 selectors `0x2a` and `0x2b` use the address-store and NOP
controls at the same opening and with the same source primer. Each
active replay launches one aligned RDRAM-to-DMEM transfer of 8, 120,
128, or 136 bytes. The two orders take VI_WIDTH, MI_VERSION, and
Count-only issue samples at gaps 1, 6, 8–15, and 160 in all six
CPU phases. The unchanged read PC is `0x801a6380`. All replays
warm the same sampler, wait for a fresh rising BANK edge, and use
the guarded DPC Count origin. The ROM checks the exact return
spans and values with overlapping BANK brackets.

| Gap in CPU clocks | VI_WIDTH excess of RD_LEN over the address store |
| --- | --- |
| 1, 6, 8 | 3 / 3 / 3 |
| 9 | 5 / 4 / 3 |
| 10 | 5 / 3 / 4 |
| 11 | 3 / 3 / 3 |
| 12 | 2 / 1 / 3 |
| 13 | 2 / 0 / 1 |
| 14, 15, 160 | 0 / 0 / 0 |

All four lengths produce this curve in both Count halves.
MI_VERSION adds zero clocks over the address store at every
sampled cut. The active replays advance both cursors by the exact
requested length, with RD_LEN at `0xff8` and HALT set. The payload
check includes the untouched destination beyond each transfer.
Even an eight-byte transfer incurs the early VI_WIDTH launch delay.
The result covers the first launch window and leaves later packet
timing to the continuation profiles.
[RSP Programmer’s Guide, DMA length and skip](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-width.z64 2680 2a
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json
```

#### SP local release by descriptor length

#2680 selectors `0x2c` and `0x2d` use the warmed DVR1 release
worker at `0x801a6380`. A halted SP receives CPU-started reads of
8, 120, 128 and 136 bytes from physical `0x201000` into DMEM
`0xe00`. Three separate visits read SP_DMA_BUSY, the last word
of that descriptor's destination and the untouched IMEM word at
physical `0x04001200`. A Count-only visit measures the CPU issue
gap. Both traversal orders retain all six DPC-relative phases and
the fresh rising RI BANK aperture. Each active cut has an independent
NOP control with the same length, tap address, delay and phase.
The gap-one triplet adds a same-value SP_DRAM_ADDR store and verifies
its staged descriptor after the cut.

| Bytes | Local read clocks at gap 1 | First BUSY-clear cut | First dry local-read cut |
| --- | --- | --- | --- |
| 8 | 56 / 55 / 55 | 24 / 24 / 25 | 24 / 24 / 25 |
| 120 | 77 / 76 / 76 | 44 / 43 / 44 | 45 / 45 / 46 |
| 128 | 77 / 76 / 76 | 45 / 45 / 46 | 45 / 45 / 46 |
| 136 | 84 / 83 / 84 | 53 / 52 / 53 | 53 / 52 / 53 |

All values are CPU clocks, by phases 0–2. Phases 3–5 repeat the
same results. DMEM and IMEM share the duration at every sampled
phase. BUSY clears 1–2 clocks before local release only at 120
bytes in this matrix. The gap-one address-only store charges
6 / 4 / 6 clocks over NOP for each tap and width. A DMA adds three
more to BUSY's return duration. Its local-memory increment over the
store depends on the descriptor length. The 120- and 128-byte
reads share the entire matched local return curve. Extending the
read to 136 bytes moves local release by 7–8 clocks.

The in-ROM checks grade the exact BUSY bit, returned data and
response clocks separately. They also check the source, complete
payload, adjacent DMEM and IMEM guards, both final cursors,
RD_LEN, HALT and pending state.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-local-width.z64 2680 2c
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json
```

#### SP local release at odd and even beat counts

#2680 selectors `0x2e` and `0x2f` cover 8, 16, 24 and 32 bytes.
Selectors `0x30` and `0x31` cover 112, 120, 128, 136 and 144 bytes.
Each pair runs forward and reverse over six phases at the same
fixed load PC. Separate replays read SP_DMA_BUSY, read an untouched
IMEM word, or replace the read with a Count-only issue tap. Each
length has a gap-one cut, a consecutive window around the two
release edges, and a settled cut at gap 160.

The first source is physical `0x201000`. Additional 24-, 32- and
120-byte arms start at `0x201008`, keeping the same row primer and
DMEM destination of `0xe00`. The NOP controls use the same source
alignment and every corresponding gap. The same-address store
controls run at gaps one and 160. The fixture reseeds the working
cursors with a completed DMA before the BANK gate and checks both
final cursors, RD_LEN, idle HALT, the entire payload and guards.
[RSP Programmer’s Guide, DMA length and skip](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

| Bytes | IMEM read clocks at gap 1 | First BUSY-clear cut | First dry IMEM cut |
| --- | --- | --- | --- |
| 8, 16 | 56 / 55 / 55 | 24 / 24 / 25 | 24 / 24 / 25 |
| 24 | 59 / 58 / 58 | 26 / 25 / 26 | 27 / 27 / 28 |
| 32 | 59 / 58 / 58 | 27 / 27 / 28 | 27 / 27 / 28 |
| 112 | 74 / 73 / 73 | 42 / 42 / 43 | 42 / 42 / 43 |
| 120 | 77 / 76 / 76 | 44 / 43 / 44 | 45 / 45 / 46 |
| 128 | 77 / 76 / 76 | 45 / 45 / 46 | 45 / 45 / 46 |
| 136, 144 | 84 / 83 / 84 | 53 / 52 / 53 | 53 / 52 / 53 |

The CPU-clock triplets repeat in the second Count half. Each
source-shifted arm reproduces the clocks and BUSY values at every
matched cut. In this grid the four odd/even length pairs share
their IMEM traces. BUSY clears one to two clocks before the
paired local edge at 24 and 120 bytes, and coincides with it in
the other widths. The guest grades each sampled width and phase
against its measured response and BUSY value.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-beats.z64 2680 2e
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json
```

#### SP local read through DMA launch

#2680 selectors `0x32` and `0x33` use the same guarded DVR1 sampler
for consecutive CPU gaps 1–19, cuts 24–28, references at 31 and 43,
and a settled cut at 160. Both halted transfers start at physical
`0x201000` and DMEM `0xe00`. They transfer 32 or 128 bytes. For
each gap and each of six CPU read phases, independent visits read
SP_DMA_BUSY, read the seeded IMEM word, or reconstruct the achieved
gap from Count. NOP and same-value SP_DRAM_ADDR controls run at
every coordinate. The reverse selector inverts the full visit order.

The table gives the achieved gap plus the IMEM read span in CPU
clocks, grouped by launch residue `(read phase - gap) mod 6`. The
triplets shown repeat for residues 3–5. The later blocked values
apply until the read reaches its idle latency of 30/31/30 CPU clocks
by read phase. For example, 128-byte phase-0 IMEM takes 77 clocks at
gap 1, 45 at gap 31 and 33 at gap 43. All IMEM reads return the same
seeded word, `0x8b2da197`.

| CPU gap | 32 bytes | 128 bytes |
| --- | --- | --- |
| 1–6 | 59 / 59 / 60 | 77 / 77 / 78 |
| 7 | 60 / 59 / 60 | 78 / 77 / 78 |
| 8 | 60 / 61 / 61 | 78 / 79 / 79 |
| 9 | 57 / 58 / 61 | 75 / 76 / 79 |
| 10 onward, while blocked | 57 / 58 / 58 | 75 / 76 / 76 |

Both lengths reach the later blocked endpoint at gap 9 for launch
residues 0 and 1 and at gap 10 for residue 2. The two lengths stay
18 clocks apart throughout that crossing. The BUSY read span is
the same at both lengths through the early cuts and is idle by
gap 14, while the bit still reads one. The 32-byte bit clears
at gaps 27/27/28 by read phase. The 128-byte bit still reads one
at 43 and zero at 160. The address-only controls reach idle
by gap 7 and leave BUSY clear.

The guest scores every achieved gap, phase-specific read span and
value. It checks the halted SP, terminal cursors and length, MI
pending state, DMA payload and guards. The long sweep is on demand.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvr-crossing.z64 2680 32
python3 -B tools/check_dvr_sp_publication.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin
```

## Hit Writeback D before a cold jump

**#2533 HWJ1** uses the [PDF1 trampoline workspace](cpu.md#posted-pair-across-two-instruction-refills-and-a-dirty-stack-allocation)
with a fixed destination at `0x80220810`, byte +16 of its instruction
line. The scratch image warms the helper, return and target neighbor.
It invalidates the actual target line for the cold arm. An explicit
Hit Writeback D (`CACHE 0x19`) replaces one NOP in the hot path.
The requested gaps are 2, 4, 8, 12, 16, 24 and 128 intervening instructions.
The two-instruction gap leaves room for the final jump and its Count
delay slot. The eight-instruction gap crosses both taken transfers.
The CPU refills the instruction cache from the first word of the line
even though the jump enters at +16. [VR4300 User’s Manual §11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282) ·
[VR4300 CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

The D-cache line has the same warm tag in the clean, dirty and NOP arms.
The NOP arm retains a modified scratch word in cache. The test primes
the data's backing page, then opens either the code page or a different
page in the target's region. This gives two possible open pages in
the separate-bank comparison and competing pages in the shared bank.
The first target instruction reads Count. The hot return completes
the closing Count triplet, followed by an ordered read of the data's
backing word. Tag snapshots and adjacent backing words verify the cache
and memory state before and after the jump.

The fixture crosses an empty field, stops VI and checks for idle DMA.
It leaves automatic refresh enabled. The full scope uses two rising
BANK ages, three requested RCP residues and reciprocal visit order.
The settled NOP cold jumps identify the realized residue through
their independent code-page histories. A single common opening bracket
must cover all hot and cold controls for a gap at the same phase and
BANK age. The ROM checks each arrival interval and subtracts the
warm cost from the dirty and clean cold costs before comparing them.
It also checks the signed difference between code-page primers and
between bank placements.

Default runs all gaps with one BANK age and requested phase.
`RUN 2533 00000001` selects the full scope. The decoder reports
CPU clocks from the enclosing triplets and Count from the final
jump delay slot to the first target instruction.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hwj1.z64 2533 1
python3 -B tools/check_hit_writeback_jump.py mailbox.bin --check
```

[Original-console and emulator results](qualification/cpu.md#hwj1-hit-writeback-d-before-a-cold-jump)

## Hit Writeback D at a sequential I-cache boundary

**#2508 HWF1** pairs a NOP, a clean Hit Writeback D and a dirty Hit
Writeback D at offsets +20, +24 and +28 of a resident instruction
line. All arms fall through to the same first Count stamp at
`0x801a6320` with that follower either warmed or invalidated. The
operand is `0x801a8320` or `0x80226320`. Both have the follower's
offset within a 2 KiB page. The first shares its 1 MiB RDRAM region
and the other is independent. The assembly opens the code page
before the launch and keeps scratch and stack traffic out of the
measured path. VI is stopped after an empty field, other devices
are idle and normal RI refresh remains enabled.
[VR4300 User's Manual §11.3.3, instruction refill](https://hack64.net/docs/VR43XX.pdf#page=282) ·
[Hit Writeback D](https://hack64.net/docs/VR43XX.pdf#page=404)

Each setup records clocks through the first follower stamp and
then through an uncached dependent read. Separate arms use an
immediate read of the written backing word or a delayed read of
the code or data page. The late arms wait 160 Count after the
follower observation. Control arms deliberately open the data
page before that wait. Their read latencies identify the page
state independently of the sequential refill duration. The scope
also has a three-writeback train with 128-byte operand spacing and
its final hit at +24. The train uses fixed earlier slots so the
final writeback and cold fetch PCs match the single-hit case.

The ROM checks the opening aperture, instruction and data cache
tags, backing and guard words, the follower and read spans, and
the cold-minus-hot effect after subtraction of each NOP pair.
Use #2508 parameter 3 for the three issue phases and two lead ages
in both orders. Compact Default #2531 uses one phase and age and
includes late probes at +24 and +28. The runner samples the guarded
RCP phase before warming the copied code and uses it as the origin
for the opening stamp. HWF1 packet version 2 records that Count origin.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hwf1.z64 2508 3
python3 -B tools/check_hit_writeback_fetch.py --check --json mailbox.bin
```

[Console qualification](qualification/cpu.md#hwf1-hit-writeback-and-sequential-refill)

### Hit Writeback D before the first cold loop branch

**#2508 HCL1** places Hit Writeback D at `0x801a6318`, an unsigned
register compare at `0x801a631c`, and the branch and stride increment
at `0x801a6320` and `0x801a6324`. The copied worker warms the image and
invalidates the branch line or a dummy. The same loop runs one or
25 trips, incrementing the address by 16 bytes per trip. Each cut uses
clean lines, a dirty first line, or dirty indices 0, 8, 16 and 24.
The one-trip arm publishes only the first probed line.
[VR4300 instruction refill and Hit Writeback D](https://hack64.net/docs/VR43XX.pdf#page=404)

The data addresses share the instruction stream's 1 MiB RDRAM region
or use the independent region from HWF1. Two uncached primers open
the code page followed by the sampled data page or its neighboring
2 KiB page. These run before the Count phase gate. The worker brackets
a rising RI BANK transition, waits 384 Count, and checks the actual
phase of its warmed opening against the guarded DPC origin. VI stays
stopped after an empty field, DMA is idle, and normal refresh stays on.

The one-trip tap records the first executed branch and delay slot. The
25-trip tap uses the same code with no intermediate stamp. Both record
the final uncached read separately. The guest checks the full cache
tags, backing words, and guards outside the timing interval. The main
contrast subtracts the hot dirty-minus-clean difference from the cold
dirty-minus-clean difference at the same phase and refresh aperture.

| Data region | Initial data page | Extra dirty cost with a cold branch, CPU clocks at phases 0, 2, 4 |
| --- | --- | --- |
| Same as code | Open | 15, 15, 15 |
| Same as code | Displaced | 23, 22, 23 |
| Independent | Open | 12, 12, 12 |
| Independent | Displaced | 19, 20, 19 |

The guest grades those exact contrasts at both the first branch and
the 25-trip endpoint. A hot dirty hit costs six clocks beyond a clean
hit. With four spaced dirty hits the hot train pays 24 extra clocks.
The ordered read is graded separately using the last page opened by
the primers, cold fetch or final dirty hit. The fast interval is
35–36 clocks and the displaced interval is 43–44.

Parameters `4` and `5` select the same arms in reciprocal visit orders.
The compact HCM1 Default and the HWP1 and HWF1 scopes use their existing
fixtures.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hcl1.z64 2508 4
python3 -B tools/check_hit_writeback_cold_loop.py --check --json mailbox.bin
```

## Indexed D-cache writeback and invalidate under VI

ID 1416 pairs 320×240 NTSC
RGBA16 scanout with H_START zero. Both modes keep refresh
enabled, use the same private framebuffer and geometry, and
settle after a vblank mode write. The cached-store pass and
index sweep each start at a bracketed transition into VI
halfline 192. SP, DP, AI, PI and SI stay idle. DPC cursor
readbacks distinguish idle status and free-running counters
from command transfer activity.

The first timed assembly loop clears 64 KiB through KSEG0.
Its last 8 KiB fills all 512 cache indices with dirty lines.
The guest verifies cached zeroes and old backing RAM before
preparing the sweep state. Untimed Hit Writeback leaves the
clean lines valid. The all-invalid arm uses Index Writeback
Invalidate before the timed sweep. Each measured arm executes
the same 512 indexed operations with all lines invalid, all
valid and clean, or 16, 128, or 512 dirty lines. Registers hold
loop state throughout. Each timing endpoint precedes a separately
timestamped SYNC.

An uncached marker in each final line distinguishes dirty
writeback from clean or invalid state. The guest changes each
backing marker again and reloads through KSEG0 to catch stale
lines after invalidation. It also verifies every word of the
earlier zeroed region, the other words in each final line,
and the adjacent guards.

```sh
# USB commands on accu64.z64: RUN 1416, then RAW 1416
python3 tools/check_dcache_index_vi.py report.bin --check-timing --summary
```

The report preserves raw Count stamps and beam brackets,
absolute issue and SYNC intervals, signed visible-minus-blank
pairs and differences from the all-clean case. The timing
grade uses the store and sweep intervals separately. IDs 32–35
remain the refresh-free quiet reference.
[Console qualification](qualification/memory.md#indexed-d-cache-writeback-and-invalidate-under-vi)

## Cached word-pair issue

ID 1488 times 64 unrolled pairs
of cached word operations with CP0 Count. Each body executes
256 instructions between the Count reads. The spaced control
moves one of the two NOPs per pair between the operations and
keeps the first operation in the same slot. Each assembly entry
primes its own I-cache lines and both data lines before Count.
Four visits reverse both the matrix and adjacency order.

The matrix includes independent `LW→LW` on distinct words,
independent `LW→SW` at three placements, dependent load address
and store data, all three `SW→LW` placements, separate-line
`SW→SW`, and an integer control. The data addresses are
`80027480`, `80027484` and `800274A0`. The two same-word
load/store directions alternate distinct store tags. The final
loaded register identifies the previous tag in the load-first
case and the latest tag in the store-first case.

The checker verifies loaded registers, cached words, untouched
neighbors and the backing arena after writeback. The guest
blanks and stops VI and checks SP, DP, AI, PI and SI before
and after the sweep. The JSON retains absolute Count stamps
and signed adjacent-minus-spaced values. Timing checks can
be enabled separately from the data checks.

```sh
# USB commands on accu64.z64: RUN 1488, then RAW 1488
python3 -B tools/check_cached_word_pair.py report.bin --check-timing --json decoded.json
```

[Console qualification](qualification/memory.md#cached-word-pair-issue)

### Same-word load pairs

The extended packet adds a separate same-word `LW→LW` scope.
One arm names the same base register in both instructions.
The other copies the base into a second register before Count.
Both loads write distinct destination registers and read the
same cached word at `80027480`. A same-word `NOP→LW` control
keeps the second load and instruction count fixed. Each arm
has adjacent and spaced variants with the same four visits
as the original matrix.

The v2 packet retains both loaded values and the cached word,
neighbor and backing guards. Older packets retain the original
matrix. Use `--scope same-word` to grade the added cases or
`--scope original` to grade the original matrix. Both selections
still check all data and device witnesses in the packet.

[Same-word console qualification](qualification/memory.md#same-word-load-pairs)

### Mixed-hit load pairs

ID 1489 companion times one pair
after each cache prime so the timed miss occurs exactly once.
It keeps the original split-word addresses `80027480` and
`800274A0`. A same-index alias 8 KiB higher supplies the
clean or dirty victim at either index. The both-hit control
uses the same word values. Tag reads record residency, and
uncached backing reads identify the dirty prime and verify
writeback. Final data, both loaded registers, their XOR and
neighbor words are checked.

Each pair executes four fixed slots between Count reads.
One NOP moves between operations in the spaced arm. The
dependent arm uses the first result as the second load's base,
with the same effective address. All four bodies execute at
the same warmed address, and a second closing Count records
the result after a dependent XOR. Eight visits reverse the case
order on alternate passes.

The quiet run settles a field with the vertical window closed,
then stops VI and AI. The queued run uses closed H_START and
silent PCM submitted at halfline 104. It schedules the pair
from the halfline 116 transition and brackets it with real
VI_CURRENT and AI_LEN samples. Comparisons retain the actual
submission age, beam interval and AI_LEN. The decoder marks
disjoint openings and retains their raw times. Signed Count
contrasts and functional checks are separate.

```sh
# USB commands on accu64.z64: RUN 1489, then RAW 1489
python3 -B tools/check_cached_word_pair_mixed.py report.bin \
  --reference cold-a/report.bin --reference cold-b/report.bin --check-reference --json decoded.json
```

[Mixed-hit console qualification](qualification/memory.md#mixed-hit-load-pairs)

### Cached byte-pair issue

The independent ID 1490 cartridge brackets
64 four-slot pairs with warmed instruction and data cache
lines. The signed LB cases place two independent destinations
at the same byte, at distinct bytes of one word, at distinct
words of one line and on separate lines. A matched translated
independent and dependent pair read the same two physical bytes.
The first signed LB result serves directly as the second
instruction's base in the dependent case. A borrowed cached
4 KiB TLB entry preserves all D-cache index bits and is restored
after the sweep. The integer, LW→LW and SW→LW controls link
the existing word-pair instruction bodies.

The repeated warm SB→LW arms use each byte lane and a separate
hot stack-word line. Single-pair arms time one store and one LW
after each cache prime. They use the same store and hot stack
addresses with a warm destination, a clean same-index victim or
a dirty same-index victim. The placed assembly body warms its
own instruction lines before Count and brackets the dependent
consumer independently. Three opening and closing stamps recover
the Count halves. Cache tags, victim backing, both operand
results and every unaffected word are checked.

Both families reverse arm order on alternate visits. One NOP
moves between the two instructions in the spaced arms. VI is
settled and stopped and SP, DPC, AI, PI and SI stay idle. The
decoder keeps signed spacing, dependency, residency and victim
contrasts separately from the functional checks. It accepts
independent raw captures as comparison inputs.

```sh
# USB commands on accu64.z64: RUN 1490, then RAW 1490
python3 -B tools/check_cached_byte_pair.py report.bin   --against cold-a/report.bin --against cold-b/report.bin --json decoded.json
```

[Console qualification](qualification/memory.md#cached-byte-pair-issue)

### Cacheable TLB byte copies

ID 1450 times an authored seven-slot
LBU, independent pointer increments, SB and countdown loop.
The same source bytes are used through KSEG0 or a cached
C=3 TLB mapping with 64 KiB pages. The KSEG0 destination
stays at physical `070404`. Source offsets `1004` and
`0404` in the same physical source page select disjoint
or identical D-cache indices. The mapped view preserves
all index bits. The temporary TLB entry is read back
and restored.

The 12-byte leg fits inside one 16-byte line. The 1,020-
and 2,044-byte legs cover 64 and 128 lines. Each placement
has warm-source, cold-source and dirty-victim arms at the
source indices. With disjoint indices the destination
always starts resident. With identical indices only the
chosen source, destination or victim can start resident.
Index-load tags count residency before and after the copy.
The test verifies the pointers, final byte, copied payload,
untouched tail, backing publication and buffer guards.

Two reciprocal visits launch 512 Count after the observed
transition to halfline 114 or 192, with both visible RGBA16
scanout and H_START zero. The complete copy loop, following
SYNC and explicit destination writeback/invalidate each
have a separate Count interval. The guest samples the
post-copy beam and makes no controller requests. The decoder
retains common launch bounds, signed view and preparation
contrasts, and per-arm native differences against raw
reference packets.

```sh
# USB commands on accu64.z64: RUN 1450, then RAW 1450
python3 -B tools/check_tlb_byte_copy.py report.bin --against cold-a/report.bin --json decoded.json
```

`RUN 1450 00000004` selects the TBC2 short-length sweep. It uses the
same warmed loop, source and destination addresses and three cache
preparations at halfline 114 with H_START zero. Both address views and
both index layouts run in forward and reverse order. Lengths
1, 2, 4, 8, 11, 12, 13, 16, 24, 27, 28, 29 and 32 start four bytes
into the line, so bytes 13 and 29 make the next line resident.

One opening/closing Count pair covers the entire copy. After the timed
body, uncached reads record the first and last destination words before
and after explicit writeback. The same-index case has published the
previous bytes by then and retains its final byte in cache. The disjoint
case retains all copied bytes until writeback. The guest scores cache
tags, contents, beam overlap and the signed same-minus-separate timing
pattern. At both boundaries, the signed increase for the first byte of
a new line is positive and smaller than for the preceding in-line byte.
The decoder reports each signed comparison, the individual spans and
the shared opening brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tbc2.z64 1450 00000004
python3 -B tools/check_tlb_byte_copy.py tbc2.bin --against cold-a.bin --json decoded.json
```

`RUN 1450 00000008` selects TBC3. It uses warm KSEG0 source lines,
both index layouts and the original seven-instruction copy loop. The
ten lengths from 12 to 2,044 bytes all end at the same position in a
cache line. Forward and reverse visits use the same line-114 aperture
with H_START zero. One set opens 512 Count after the measured edge
and the other opens at 1,024 Count.

The guest checks the copied bytes, source and destination tags,
backing publication, pointers and guards. The timing grade requires
intersecting openings at each launch age and a higher signed
per-line cost over 1,020 to 2,044 bytes than over 12 to 28.
The decoder computes the change in same-index minus separate-index
Count at each length step and divides by the number of added 16-byte
lines. Each result retains the opening shared by its four arms.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tbc3.z64 1450 00000008
python3 -B tools/check_tlb_byte_copy.py tbc3.bin --check-timing --json tbc3.json
```


`RUN 1450 00000010` selects TBC4. It crosses the TBC3 warm KSEG0
body with the TBC1 cold-source and dirty-victim preparations. It uses
the same source and destination addresses, both index layouts and
reciprocal visits at +512 and +1,024 Count from the halfline-114 edge.
H_START stays zero. Both passing and empty V_START windows run with
automatic refresh enabled and with a bounded pause. Each combination
uses 12, 28, 44, 60 and 76 bytes. The passing, refresh-enabled control
also runs 2,044 bytes.

The packet retains the beam and Count apertures, programmed and sampled
VI/RI values, refresh restoration and recovery, absolute copy and drain
stamps, and the byte, tag and backing guards. Paused visits restore RI
within a 24,000-Count budget and wait at least 45 ms before another
visit. Cleanup also restores the original TLB entry and the saved
video and audio state. The timing check compares adjacent length
steps at intersecting opening brackets. At 44 to 60 bytes for
+512 and 28 to 44 bytes for
+1,024, the signed same-index penalty grows under each individual
gate and grows further with both. The decoder retains the raw signed
steps and the difference between joint and individual gate costs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 tbc4.z64 1450 00000010
python3 -B tools/check_tlb_byte_copy.py tbc4.bin --check-timing --json tbc4.json
```

[Console qualification](qualification/memory.md#cacheable-tlb-byte-copies)

### Cacheable TLB aliases with different virtual bit 12

On-demand ID 1530 uses two writable C=3 4 KiB mappings in one TLB entry.
The mapped byte addresses `04600B40` and `04601B40` translate to the
same physical byte at `1A8B40` or `1A9B40`. Each placement pairs
KSEG0 with itself, KSEG0 with the bit-12-preserving mapping, KSEG0 with
the bit-12-flipping mapping, and the two mapped addresses with each
other. The two visits reverse access and placement order.

One warmed assembly image brackets the cold first LBU, a repeat at
the same address, and the second view's LBU at fixed instruction
addresses. A clean control and two dirty visits distinguish a second
slot allocated after the byte store from one primed before it. Index
Load Tag records both slots around the second LBU and Hit Writeback.
Uncached reads capture both complete backing lines before and after
writeback. Both slots can hold the same physical tag. A separate
slot retains the old byte, including after the first slot writes back.
The writeback updates only the selected physical line. The other
bit-12 page and the three untouched words retain their guards.

The measured body uses no stack accesses and its report stage is at a
different D-cache index from either line. The probe stops VI after an
empty field and records peripheral status at both endpoints. It checks
both slots are invalid before exit, restores the saved backing words
and TLB staging registers, and verifies the restored entry. Timing
contrasts are reported as signed Count observations.

```sh
# Send RUN 1530 followed by RAW 1530
python3 -B tools/check_dcache_tlb_alias.py report.bin --check

# Create a cold scope with the same binary layout and RDRAM mailbox
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1530
```

[Console qualification](qualification/memory.md#cacheable-tlb-aliases-with-different-virtual-bit-12)

## Cached zero-fill across a VI H_START write

The probe fills 256 KiB through KSEG0 with an original
eight-store assembly loop. It starts at the transition into NTSC
halfline 384. A shared observer reads the beam every 256 bytes and
issues one H_START write on the first sample of halfline 4. The
controls rewrite their initial value, either zero or the visible
aperture. The closing arm starts visible and writes zero. All three
use the same instruction body, video format, framebuffer and memory
placement.

Every cache index initially holds a known resident alias. In the
clean arm, Hit Writeback publishes the tags before launch. In the
dirty arm, the alias backing still has its old values. The guest
reads the first and last backing tags before launch and verifies
every victim and destination word and both guards after the run.
Before the final index drain, uncached samples check that an early
store was already written back and the tail still has its old data.

The report records the byte cursor at H_START issue, the preceding
beam bracket, the write and readback aperture, and stamps at fixed
64 KiB cuts. Store issue ends before SYNC. The final 512-line index
drain and its SYNC have their own timestamps. IRQ delivery is masked
and the peripheral witnesses qualify the idle non-VI buses.

```sh
# USB commands on accu64.z64: RUN 1421, then RAW 1421
python3 tools/check_dcache_zero_vi.py report.bin --reference cold-a.bin --reference cold-b.bin --check-timing
```

Expansion Pak runs preserve the archived scanout, fill and victim
offsets within an RDRAM device. Jumper Pak runs use the same
relative spacing in the shared scratch arena. The timing reference
comparison requires matching offsets within the device.

The decoder gives signed visible-minus-blank, closing-minus-visible
and dirty-minus-clean measurements and signed differences against
the reference packets. Optional timing checks add 512 Count for the
store windows, 128 Count for the drain and one group for the byte
cursor. The clean closing arm's post-write timing remains an
observation because both physical ranges recur.
[Console qualification](qualification/memory.md#cached-zero-fill-across-a-vi-h_start-write)

### First-pass cache timing under VI scanout

Use IDs 1422, 1423 or 1424
to take Count stamps at 8, 16 and 24 KiB. In the first 8 KiB every
index replaces its prepared clean or dirty alias. In the second and
third 8 KiB windows both arms replace destination lines dirtied by
the earlier stores. All three cuts finish before the H_START write.

Each 16-byte line has four stores followed by a branch and delay
slot. The branch enters a prewarmed block with 0, 16, or 48 extra
NOP slots. Within each timed body, the branches, stores and observers
keep their original instruction offsets. The scanout modes keep the same
launch beam, placement, and VI_CURRENT sampling every 256 bytes.
The full fill, post-store SYNC, index drain, and data checks still run.

Use IDs 1422, 1423, and 1424 for the three spacings. Save each packet
before switching spacing. The packet identifies the first-pass
variant. Pair reference captures using the matching ROM hash and
supply its spacing to the decoder.

```sh
# USB commands on accu64.z64: RUN 1423, then RAW 1423
python3 tools/check_dcache_zero_vi.py report.bin --first8-gap 16 \
  --reference cold-a.bin --reference cold-b.bin --check-timing
```

The optional timing grade checks first-pass visible-minus-blank
and dirty-minus-clean ranges against the matched console reference
envelope with 64 Count of slack. Absolute timings, the later cuts,
and the full fill and drain remain separately available in the JSON.
[Console qualification](qualification/memory.md#first-pass-cache-timing-under-vi-scanout)

The [gap-zero observer control](qualification/memory.md#first-pass-vi-read-control)
also measures the first 8 KiB with only the endpoint VI_CURRENT
read. Its matched ROMs preserve the original launch bracket and
cache checks and record the actual endpoint read count.

## Cached byte stores under AA scanout

The NTSC fixture measures the first 8 KiB of a cached
zero fill at a fixed beam. Each 16-byte destination line replaces a
resident line exactly 8 KiB away. Both victim states install the same
tags. The clean arm writes those tags back with Hit Writeback D before
the run. The dirty arm leaves the tags resident and checks the old
backing values before starting. The target and victim are in the same
2 MiB RDRAM region, and the framebuffer is in a separate region. The
cartridge requires an Expansion Pak.

The byte loop advances one byte in four scalar issue slots and stores
in the branch delay slot. The controls use one word store per line, with
zero or 96 intervening NOPs. The cartridge primes the instruction cache
before preparing the data cache. Start, 4 KiB, end and post-SYNC Count
stamps stay in registers until after the workload. The midpoint adds a
single control-flow boundary without a memory access. Each arm starts
after sampling the 198→200 VI transition and records the actual launch
bracket and ending halfline. It checks every target and victim word and
both guard lines after writeback.

All arms use a 320-wide progressive opaque RGBA16 framebuffer. Blanking
only zeroes H_START. The two visible AA modes use the same aperture and
geometry. A visible AA0 arm also clears the dither-filter bit. Mode,
kernel and victim visits run in reciprocal orders. SP is halted and
the RDP, AI, PI and SI are idle at both endpoints.

```sh
# USB commands on accu64.z64: RUN 1449, then RAW 1449
python3 tools/check_dcache_byte_vi.py report.bin \
  --reference cold-a.bin cold-b.bin
```

Without references, the decoder checks setup, beam chronology and data.
Supply two cold packets from the exact same ROM to grade AA0 minus blank
and AA0 minus AA1 independently for each kernel and victim state. The
JSON also retains both halves, the SYNC interval, absolute timing errors,
AA1 minus blank, dither-filter and dirty-minus-clean contrasts. The
bands describe this fixed layout and phase.
[Console qualification](qualification/memory.md#cached-byte-stores-under-aa-scanout)

### Mixed victims in a cached byte stream

**#4144** (MVB1) reuses BVI1's four-instruction step, with `SB` in
the branch delay slot. The destination is the first four lines at
physical `0x240000`. The near alias is 8 KiB away in the same bank.
The other alias shares the cache indices and resides on the Expansion
Pak. Each arm uses one fixed cached entry and store PC, prepares and
checks the resident tags, and primes the target's 2 KiB RDRAM row.
Hit Writeback D leaves TagLo at `0xc0` on the console, so the prelaunch
backing samples distinguish published clean marks from dirty marks
that are still resident. TagLo also witnesses the invalid control.

The fixture stops VI after an empty field, brackets a rising RI
BANK edge and gates the opening from the quiet DPC Count origin.
Separate runs finish immediately after the first byte or last byte
of each line, using a different limit with the same issue body.
The closing Count triplet precedes SYNC. The worker timestamps that
SYNC and a separate four-index drain, with the post-prefix tags
captured in registers before the drain. It then checks every word
and both guards at the target and both victim addresses.

The first-store prefix closes, in CPU clocks at residue 0, are:

| Victims | Line 1 | Line 2 | Line 3 | Line 4 |
| --- | ---: | ---: | ---: | ---: |
| Clean, clean, clean, clean | 44 | 145 | 247 | 349 |
| Clean, dirty, clean, clean | 44 | 145 | 257 | 358 |
| Clean, dirty, dirty, clean | 44 | 145 | 257 | 368 |
| Dirty, dirty, dirty, dirty | 44 | 155 | 266 | 377 |
| Invalid, dirty, clean, clean | 44 | 145 | 257 | 358 |
| Clean, other-device dirty, dirty, clean | 44 | 145 | 247 | 359 |
| Other-device dirty, dirty, dirty, dirty | 44 | 145 | 257 | 368 |

Residue 2 adds one CPU clock from line 2 onward. The remaining 15
byte stores in each line add exactly 60 clocks. A single `SW` per
line, with the same 64 issue slots between successive line offers,
matches the corresponding first-`SB` prefixes. In the clean–dirty–dirty
pair, moving the second victim to the other device removes ten clocks
at the third line's first store while preserving that line's near
dirty victim. The visible delay follows the preceding same-bank
writeback in this fixture. The exact internal writeback and row
reopen dates remain unresolved.

Default checks every prefix at residue 0. Parameter 1 reverses
the visits. Parameters 2 and 3 cover residue 2 in both orders.
The prefix timing and final SYNC have exact grades. The separately
timestamped index drain has a bounded completion check.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mvb1.z64 4144 2
python3 -B tools/check_mixed_byte_stream.py mailbox.bin --check
```

### VAA1 horizontal AA admission

ID 2475 uses BVI1's progressive NTSC 320-wide RGBA16 configuration,
`X_SCALE=512`, `Y_SCALE=1024`, origin `0x640000`, and the 198→200 launch
edge. It compares closed H_START, AA0 and AA1. The opaque phase sweep
uses BVI1's two-color CPU-prepared plane. The CPU demands physical
`0x240000` or `0x680000`, with clean victims 8 KiB above each target.
Both placements have the same page offset and D-cache indices. The
near placement shares the framebuffer's 1 MiB address region and uses
different 2 KiB pages. The placement comparison leaves the device and
bank mapping open.

The assembly sampler warms its fixed I-cache image and makes a deliberate
uncached same-page read at target + `0x100` on the preceding line. It brackets
that read and the beam edge separately. Then it measures a clean cached SB,
LW at the same PC, or four consecutive clean SB allocations. Count stamps
and loaded words stay in registers through the last demand. The timed body
uses no stack, tag probes or trace writes. The guest verifies demand and
victim data, final tags, scanout geometry, and quiet SP, DP, AI and PI.
It records raw RI and pending MI outside the capture interval.

Parameter `1` sweeps the line with reciprocal visits. Parameter `2`
uses AA1 with identical RGBA16 bytes in both treatments. The two
sweeps clear the previous VI interrupt and observe CP0 Cause clear before
bracketing the next line-200 compare. It checks that the complete issue
bracket lies between two Count before and eight Count after the selected
delay. The RDP prepares
full or incomplete coverage in rows 72–95 before scanout. Only the
fractional left edge changes for each one-pixel-wide strip. A separate
destructive CVR1-style blend after the timing verifies the two coverage
states. The CPU-prepared opaque profile witnesses the color words and
records the writing method.

The grader checks the closed spans and selected signed contrasts only
where the issue apertures intersect. The opaque sweep checks both
placements at +1252 and the near third-store stall at +1340.
It retains the grant boundary observations at +1256 and +1344.
The coverage sweep scores the signed treatment effect separately at
the near +1160 and +1280 cuts and at the separate +1284 cut in
each visit. The near +1340 and separate +1284 cuts use the tighter
six-clock compare sampler and a fixed register-only wait. The
opening stamp follows the first positive compare sample by the
chosen age plus two Count. The separate +1280 cut remains available
in the packet. At +1200 the scorer checks the three leading
requests. The fourth-request contrast varies within overlapping compare
brackets and remains observational. At +1728 each placement grades the
first demand and its excess ceiling and records the interior and tail
delay shapes. The decoder includes the individual intervals,
the first demand with a signed change greater than one Count, and
the raw RI observations. A Count span around the store measures the
allocation interlock, with writeback and data verification after the capture.
[VR4300 User's Manual §§4.6.6–7 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=111)

```sh
# USB commands: RUN 2475 00000001, then RAW 2475
python3 -B tools/scope_mailbox.py select accu64.z64 vaa1.z64 2475 00000001
python3 -B tools/check_vi_aa_admission.py cold-a.bin --reference cold-b.bin --json phases.json
```

[Console qualification](qualification/memory.md#vaa1-horizontal-aa-admission)

#### RGBA16 AA word admission

**#2475 parameter `3` (VAW1)** uses the same 320-wide RGBA16
plane and line-200 compare as VAA1. The active arms differ only
in VI_CONTROL bits 9:8 for AA0, AA1, and AA2. An AA2 arm with
H_START zero supplies the closed control. The frame stays at
`0x640000`, and every LW reads the same KSEG1 word at physical
`0x680000`. The preceding line primes its RDRAM page. The ROM
checks that the uncached load preserves the cached victim tag,
both memory lines and the scanout image.

The copied worker brackets the VI compare with Cause reads
spaced six CPU clocks apart. It opens the LW at the first
eligible CPU phase at or beyond the requested age from the
bracket's early side. The idle DPC sampler supplies the phase
reference measured before enabling scanout. A dependent OR
precedes the closing Count triplet. Both triplets recover the
Count half to measure CPU clocks. RI stays enabled. Its samples
straddle the load and the ROM checks their agreement. Each
mode and age runs on consecutive fields to cover both BANK
states. The reciprocal pass reverses the entire schedule and
exercises the other Count half at the same CPU/RCP phase.

The 896 visits sweep the first observed service window, two
later windows and the gaps between bursts. Each four-way
comparison requires a shared beam interval and the same BANK
and CPU phase. The ROM grades the closed and inter-burst
latency and selected blocked returns against their actual
closing aperture. Selected transition cuts admit a quiet read
or a delayed read whose close reaches the calibrated busy
return window. The remaining boundary samples retain their
measured durations for comparison. The second service window
includes a scored cut where AA0 and AA1 delay the load and AA2
matches the closed control.
[VR4300 User's Manual §6.3.3, Count](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164) ·
[Nintendo VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-aa-word.z64 2475 3
python3 -B tools/check_vi_aa_word.py --check mailbox.bin
```

[Console qualification](qualification/memory.md#vaw1-rgba16-aa-word-admission)

#### VI row displacement and early AA word windows

**#2475 parameter 4 (VRD1)** uses the original VAW1 uncached LW
and dependent return witness. The same-page prime, clean cached
victim, and demand move together between the original placement at
`0x680000` and the separate VAA1 placement at `0x240000`. The VI
plane stays at `0x640000`. AA2 scans with V empty and H open,
V passing and H closed, or both windows passing. A prime opens
near +96 Count from the preceding or measured line's compare,
well before the `+368` and `+388` Count demand cuts.

The worker brackets each compare with Cause reads and resolves the
prime's phase from three Count stamps at the actual load PC. It gates
the prime at DPC-relative phase zero across placements and refresh
BANK values. The demand retains the original reciprocal phase and
Count-half witnesses. The packet includes the RI read before the
prime and the RI reads straddling demand. The comparisons retain
both BANK labels separately. Cache tags, backing values, the prime
payload, scanout guards and beam remain checked in ROM. The ROM
matches both placement openings in each demand BANK. For the two
pre-horizontal demand ages, it grades 44 CPU clocks for the near
preceding-line prime with V passing, and 36 for the other arms.
[VR4300 User's Manual §§4.6.7, 6.3.3 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

**Parameter 5** keeps the preceding-line prime and the original
placement. It sweeps neighboring ages across the first eight
nominal AA service slots, with an H-closed peer at every age.
The decoder retains individual idle and delayed returns, and
pairs each read with the closed sample only where their measured
opening brackets intersect. The ROM grades H-closed controls, all
quiet left cuts, the right cut of each AA1 and AA2 slot, and every
sample in the even-numbered AA2 slots at exactly 44 CPU clocks.
Each AA0 and AA1 slot and every odd-numbered AA2 slot must show a
stall at its interior cut in both passes and both repeats. This is
the +6 Count cut from the nominal center in AA0. For the shorter
AA1 and AA2 trains the interior uses the center or +2 Count,
according to the slot and opening phase. The first AA1 slot opens
one Count before center in phase 3 to stay away from the trailing
transition. Each mode and the H-closed control retain that
earlier cut in all eight slots.

A transition cut can return at 44 clocks. Each delayed return
must reach its calibrated beam-relative release aperture and stay
within the mode's clock ceiling. The ROM retains separate flags
for a missing active cut, a stall at a quiet cut and an invalid
plateau. Individual cuts determine the verdict even when the
highest observed latency varies between passes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-row.z64 2475 4
python3 -B tools/scope_mailbox.py select accu64.z64 vi-word-windows.z64 2475 5
python3 -B tools/check_vi_aa_row.py --check mailbox.bin --json rows.json
```

**Parameters `30` and `31`** compare a KSEG1 word and a clean
D-cache miss at the same fixed LW and dependent OR. Both use the
preceding-line prime and the original RGBA16 plane at `0x640000`,
with width 320, X increment 512 and integral Y increment 1024.
Parameter `30` selects AA0 and `31` selects AA2. Each uses the
same VI_CONTROL word for its H-open and H-closed arms.

| CPU demand and prime page | Placement relative to the VI plane |
| --- | --- |
| `0x680000` | Another 2 KiB page in the same 1 MiB bank interval |
| `0x780000` | Other 1 MiB bank interval in the same 2 MiB device |
| `0x480000` | Same offset in a separate 2 MiB device |

These labels follow the 2 MiB device layout of the qualification
console. The RI_REFRESH BANK bit is a timing witness. The physical
target, victim and prime retain their cache index and page offsets.
The worker changes only the alias selection before the phase gate.
The ROM checks that KSEG1 preserves the clean victim and that the
cached LW replaces it with the expected clean demand tag. Both arms
verify the same backing words and framebuffer.

The first-window sweep uses programmed ages +384 through +438 Count,
including one-Count steps around admission. The idle DPC reference
and six-clock VI Cause brackets identify the actual opening and
return. Reciprocal visits exercise phases 0 and 3 and both refresh
BANK values. The ROM requires intersecting H-open and H-closed
apertures for the demand and its preceding prime in both BANK values.
It grades exact closed and quiet-flank latency and a bounded AA0
interior cut. The decoder retains the transition, placement and
demand-class contrasts with their own raw clocks and brackets.
[VR4300 User's Manual §§4.6.7, 6.3.3 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf) ·
[N64 Programming Manual, RDRAM](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro04/04-03.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-aa0-demand.z64 2475 30
python3 -B tools/check_vi_aa_row.py --check mailbox.bin --json rows.json
```

### Cached zero-fill within one VI line

ID 1470 keeps VI_ORIGIN, NTSC
geometry and the timed store instructions fixed. It measures
warm target, clean alias and dirty alias cache preparation.
The 382→384 VI_CURRENT bracket anchors five launch ages.
The first Count cut follows eight 16-byte cache lines and
the second follows 64. All MMIO and backing checks fall
outside the timed store body.

The gate arms use H_START zero and three 640-dot windows.
The two translated windows move both endpoints by −64 and
+64 dots from `006C02EC`. Two visits reverse gate and phase
order. The decoder retains both raw Count apertures and only
pairs intersecting opening bounds. It accepts original two-gate
packets separately from the four-gate version.

```sh
# USB commands on accu64.z64: RUN 1470, then RAW 1470
python3 -B tools/check_dcache_zero_phase.py report.bin \
    --reference cold-a.bin --reference cold-b.bin --check-timing
```

[Console qualification](qualification/memory.md#cached-zero-fill-within-one-vi-line)


### Strided cached stores at a fixed VI aperture

ID 1506 writes three words at offsets 0, 8, and 16 in each of
256 consecutive 24-byte records. A packed-word control uses the same
768 stores, touched cache lines, pointer advances, and branch cadence.
Within each line its stores use neighboring words wherever the
endpoint permits. Origins 0 and 8 modulo 16 touch 384 and 385 lines,
respectively, in either shape. Both shapes use the same scratch
locations and one warmed, aligned assembly runner.

Reciprocal visits cross a warm target, a clean same-index alias, and
a dirty same-index alias. Both H_START settings use the same NTSC
framebuffer and open at nominal +192 or +1,632 Count after halfline
384. AI, PI, SI, SP and DPC are quiet. The packet retains the measured
beam-edge and launch brackets, the beam after the first ordered
operation, and the device state before and after.

The store issue bracket ends at the first Count read after the final
loop branch. A separate tail interval measures either a SYNC or an
ordered KSEG1 load with a dependent operation. The target cache flush
runs after those clocks. Every touched word, untouched target word,
alias tag, and exterior guard is checked. The raw packet shows first
and last alias backing before and after the work. SYNC elapsed time
does not measure the publication of the new resident target lines.

Send `RUN 1506`, then `RAW 1506`.

```sh
python3 -B tools/check_dcache_strided_store.py report.bin \
    --reference cold-a.bin --reference cold-b.bin
```

The decoder reports raw Count, signed paired contrasts and optional
signed errors against reference rows with intersecting opening
brackets. Timing data remain observations.
[Console qualification](qualification/memory.md#strided-cached-stores-at-a-fixed-vi-aperture)


### First cached store under shifted VI H_START

ID 1473 adds a Count read
immediately after the first aligned cached SW in the zero-fill
body. The opening Count, SW, and closing Count are consecutive
instructions. The warmed hit, clean alias and dirty alias use the
same body. The subsequent eight- and 64-line cuts and the backing
and guard checks still run.

All four H_START arms keep VI_ORIGIN and the vertical window
fixed. The three visible arms shift the same 640-dot window
by −64, 0 or +64 dots. The fourth closes H_START. Two visits
sweep 17 launch delays after the observed halfline 382→384
transition, reversing gate, delay and cache-state order.

The timing check requires a one-Count warm hit and 24–25 Count
in the closed miss controls. Each visible clean or dirty group
must show ordinary and delayed samples, including a sample above
the closed maximum with an overlapping closed launch bracket.
The reference comparison uses the range pooled across the two
supplied cold packets. Signed gate translation and dirty-minus-clean
comparisons retain their phase, visit and opening brackets.
The first-store stamp measures CPU progress through the store.
The backing checks run later in the sequence.

```sh
# USB commands on accu64.z64: RUN 1473, then RAW 1473
python3 -B tools/check_dcache_first_store.py report.bin \
  --reference cold-a/report.bin --reference cold-b/report.bin \
  --check-timing --json decoded.json
```

[Console qualification](qualification/memory.md#first-cached-store-under-shifted-vi-h_start)

### First cached store across the horizontal line end

Send `RUN 1473 00000007` and `RAW 1473` for OHSC.
The visible arms all start at horizontal pixel 172. Their right
edges are 773, 774, and 812. The fourth arm closes H_START.
NTSC H_SYNC is 3093 quarter-pixels and both LEAP counts are 3093.
The RGBA16 control, 320-pixel pitch, framebuffer origin, X/Y scales,
and V_START stay fixed across the sweep.
[RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The fixture crosses an empty vertical field and clears VI pixel type
with H_START zero from the halfline 514 compare interrupt.
A warmed scratch routine schedules the gate and pixel-type restore
8,940 Count after the clear. It publishes its witnesses after the
restore. This uses the pixel-type reset that clears a retained aperture
in VHS3.
The full sweep compares clean and dirty replacement and a warm
hit at 37 launch ages on halfline 384. Four additional cuts
run at halflines 36, 38, and 40, spanning the programmed V_START
of 37 after the blank predecessor. These cuts keep the origin
fixed. The first and settled lines can address different source rows.

The first cached SW and its two Count stamps use the shared #1473
body. The observer uses the VI compare interrupt as a Count
reference and holds the beam witnesses in registers through the
last store. The packet retains the eighth- and 64th-line timings,
the backing guards, and coarse RI bank parity at endpoints outside
the timed store.
The decoder reports signed differences for intersecting launch
apertures at each halfline. On halfline 384, each visit must show
16–32 Count of clean-store delay at +1005 with H_END 812 relative
to closed. At this cut, the preceding line's compare schedules
16 consecutive Cause reads across the target compare. The Count
bookends verify the read cadence. The last clear and first pending
samples locate the interrupt within one Count. The store launches
from that bracket with compensation for the Count gate's loop phase.
The entire opening bracket must fit between +1009 and +1011 Count
for both the overlong and closed arms. The full sweep reports OHSD.
The other late cuts retain the 32-Count ceiling. Each visit also
requires the +992 cut to remain quiet on the first two eligible lines.
The ROM also grades the warm hits, closed misses, and the misses
before the programmed vertical onset.
[VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

**#2417** runs OHCB in NTSC Default. It uses the same compare-anchored
pixel-type reset and warmed launch sampler as the full sweep. Both
reciprocal visits grade the clean first store at +1005 on halfline 384
against the closed-window control. Each visit must show +16…+32 Count
with H_END 812. The dirty and warm controls follow in the same field
at halflines 440 and 496.
Send `RUN 2417`, then
`RAW 2417` to retrieve the compact packet.

```sh
python3 -B tools/check_dcache_first_store.py report.bin \
  --reference cold-a/raw.bin --reference cold-b/raw.bin \
  --check-timing --json decoded.json
```

### Fixed-aperture VI source advance

The `scale` mode of ID 1473 keeps the nominal 640-dot H_START
window, V_START, origin, width, stride and VI timing fixed. Two
settings, `VI_X_SCALE=0100` and `01C0`, advance through at most
160 and 280 source pixels across the window, respectively. Both
use zero X offset and leave room for filter taps inside the same
320-pixel backed row. The H_START-zero control repeats both X
settings. The measured timings bracket CPU demand and VI beam
position.

Reciprocal visits sweep six launch delays after VI_CURRENT
382→384, including +192 and +1,632 Count from the four-gate
fixture. The probe preserves warm, clean-alias and dirty-alias
first SW, eight-line and full-store measurements. It stages the
cache state near the measured edge. A separate warmed code path
times a KSEG1 word load from the same physical target and its
immediate dependent ALU operation. The KSEG1 path bypasses cache
replacement. The guest checks both loaded and
consumed values, the original backing data and the guard words.

```sh
# USB commands on accu64.z64: RUN 1473 scale, then RAW 1473
python3 -B tools/check_dcache_zero_scale.py report.bin > decoded.json
```

The decoder retains absolute Count and beam brackets, raw device
state, both X_SCALE readbacks and the signed faster-advance minus
slower-advance contrast. The four-arm interaction subtracts the
closed contrast from the visible one. Use only comparisons whose
opening bounds intersect. The original 1470 and 1473 packets and
scoring still use their own geometry.
[Console qualification](qualification/memory.md#fixed-aperture-vi-source-advance)


#### Repeated uncached ring at the fixed aperture

The `ring` mode of ID 1473 keeps the same X_SCALE settings, H_START
arms, line 384 anchor and framebuffer geometry. It uses reciprocal
visits at +192, +232 and +1,632 Count and repeats the original
warm, clean-alias, dirty-alias and single uncached-load controls.

The repeated-load arm adapts #960's dependent traversal to the
same 64 target lines used by the store body. One word per 16-byte
line points to the next uncached node. A register-only sham advances
through the same pointers, including the wrap, with one integer
instruction in place of each LW. Both use warmed cached instructions
and take register-only Count stamps at launch and after 1, 8 and
64 operations. The VI edge before launch and the beam read after
the final cut bound the apertures. The guest checks the pointer
results, full backing ring, untouched alias, and guard words.

```sh
# USB commands on accu64.z64: RUN 1473 ring, then RAW 1473
python3 -B tools/check_dcache_zero_scale.py report.bin > decoded.json
```

The `ZXR1` packet retains the three absolute durations in both
arms, the signed ring-minus-sham differences, and the X_SCALE
interaction before and after subtracting the sham. The decoder
reports the common launch bracket for each comparison. The signed
timing values remain observations. The original `scale` and plain
`RUN 1473` packets retain their formats.
[Console qualification](qualification/memory.md#repeated-uncached-ring-at-the-fixed-aperture)

#### Mid-field H_START close and reopen

The on-demand #1473 profile holds the progressive beam, vertical
window, framebuffer and X_SCALE fixed. A phase-bracketed early write
in the preceding field establishes the initial state. The measured
trial writes H_START at one of three Count ages
after the edge into visible halfline 384 or 400. It pairs closing
and reopening with same-value writes to the settled open and
closed windows. A single visit measures one post-write aperture
with the warmed dependent KSEG1 ring. Most visits sample the
first eight loads, one uses the full 64-load ring, and two open
from a fresh beam edge in the following field. The full visit
order is reversed on the second pass.

```sh
# USB commands on accu64.z64
# RUN 1473 00000002
# RAW 1473
python3 -B tools/check_vi_h_start_edge.py --check report.bin > decoded.json
```

`VHS1` retains the beam edge, H_START store and SYNC brackets,
absolute Count stamps through the first, eighth and final loads,
closing beam, H_START echo and RI refresh words. It also retains
the write, read and beam brackets from the preceding field. The decoder
reports signed differences for each four-arm cohort. Use the
common write and witness apertures for comparisons. Current-field
visits also require a common elapsed interval from the write,
while following-field visits align the witness to their own
measured field edge. The guest checks apertures, ready devices,
ring contents and guards. Timing is reported as a measurement of
contention on the CPU read path.
[Console qualification](qualification/memory.md#mid-field-h_start-close-and-reopen)

#### Field persistence after an H_START close

Send `RUN 1473 00000003` and then `RAW 1473`. The `VHS2`
profile uses the same H_START store and dependent KSEG1
load instructions as `VHS1`. It measures 64 loads at +1,632
Count from the same halfline edge one, two, or four fields
after the initial write. Every intervening edge gets its own
bracket. The original early-close, late-close, reopen, and
same-value controls run in reciprocal order.

At the first following field the profile either rewrites
the same H_START value at +64 Count or runs a
register-only sham. The report retains the second store or
sham bracket, both RI snapshots and the original write and
load records. `tools/check_vi_h_start_edge.py --check`
decodes both packet formats and verifies the guest guards.
The signed timing measures CPU read service in the sampled
window. It leaves individual VI request times unobserved.

#### Clearing VI pixel type after a late H_START close

Send `RUN 1473 00000004` and then `RAW 1473`. The `VHS3`
profile pairs the original close and held-closed modes at the three
write ages on halflines 384 and 400. Every visit rewrites H_START
zero at +64 Count in the first following field. At +768 Count from
that same edge, the toggle clears only bits 1:0 of VI_CONTROL.
It restores the original CONTROL after a further 6,144 Count while
H_START remains zero. The register-only sham uses the same read
and ordering sequence. The packet records the CONTROL and H_START
echoes, the beam around both events, and the actual disabled interval.

The original warmed 64-load ring opens from fresh edges at +1,632
Count in the second or fourth field. If the beam restarts, the
observer searches for the first new crossing and retains the shorter
field interval. The decoder reports signed toggle-minus-sham and
close-minus-held-closed durations, their interaction, and the
intersection of the write, restore and load apertures in each
reciprocal cohort. Both timing treatments retain separate RI snapshots.
Use `tools/check_vi_h_start_edge.py --check` for the captured packet.

#### Paced and dependent CPU reads after an H_START close

Send `RUN 1473 00000005` and then `RAW 1473`. The `VGC1`
profile uses the VHS2 prior-field gate preparation and a line-384
H_START write at +2,420 Count. It holds the window open, closes it,
or holds it closed. The next line-384 crossing supplies the shared
+1,632 Count opening and the +64 Count rewrite sham. VI uses origin
`1A4400`, width 320 and X_SCALE `01C0`. The three histories run
in reciprocal order with refresh enabled and other devices idle.

The two eight-load bodies read the same KSEG1 ring words starting
at `1A2000` with a 16-byte stride. The paced body uses the ZVB1
48-Count deadline schedule and keeps all eight issue/return pairs
in registers until the final read. The dependent body runs without
interior stamps in its endpoint visit. Each of six separate prefix
visits adds one Count landmark after load 2 through 7 at the same
preceding instruction addresses. The original 64-load VHS2 body
has its own visits. A dependent landmark records an elapsed prefix
in a separate visit. It gives no independent issue stamp for the
following load.

The ROM checks the pointers, backing guards, device state, actual
beam apertures and the delayed service after a late close. The
decoder retains raw stamps, RI snapshots, and signed contrasts at
overlapping write and load phases. Run
`python3 tools/check_vi_load_cadence.py --check --json raw.bin`
for the individual openings, elapsed brackets and missed phase matches.

#### Held-closed CPU reads with an empty DPC range

Send `RUN 1473 00000006` and then `RAW 1473`. VGD1 reuses
the VGC1 held-closed 64-read schedule and its installed load PC. Each
visit primes DPC with the same mapped FullSync and acknowledges it. The
drained arm leaves CURRENT at END. The next arm accepts an equal
START and END, allowing PIPE_BUSY to remain set. A third arm holds a
nonempty NOP range under FREEZE until after the witness. It then
thaws the list and checks the terminal CURRENT, FullSync interrupt,
ACK and unchanged command words.

Each reciprocal cohort has a pre-load tap and a same-slot register
sham for every DPC state. The tap brackets STATUS, START, CURRENT,
END, BUFBUSY and raw MI with Count. The packet also retains the device
snapshots on either side of the measurement, the VI and RI observations,
the first, eighth and full read stamps, and the ring and data guards.
The drained and empty visits have no unread command words. The
frozen visit retains unread words at a held CURRENT and supplies a
separate nonempty-range control.

Run `python3 tools/check_vi_dpc_idle.py raw.bin --check --json` for the
raw observations and signed intervals at intersecting openings.

#### Uncached page history after a refresh-active dwell

Send `RUN 1473 00000001` and then `RAW 1473`. The same dependent
KSEG1 load always reads physical `1A2000`. One prime reads a word
in the same 2 KiB page and the other reads a word in the preceding
page. Each prime is followed by a register-only dwell, from 4,096
to 800,000 requested Count. Each setup is repeated with refresh
enabled at issue and with a short, guarded refresh pause after the
dwell. VI is stopped after crossing an empty field. One warmed scratch
routine runs the prime, the dwell, the refresh transition and the
dependent load before publishing the witnesses.

The ROM scores loaded tags, matching beam and Count brackets,
refresh restoration, and the 17–18 Count same-page and 21–22 Count
adjacent-page returns. `tools/check_kseg1_dwell.py` retains the
realized dwell and opening-phase witness for matched comparisons.

#### Equal-dwell VI origin and vertical window

ID 1509 extends the fixed-aperture profiles of #1473. It runs the
existing single dependent LW
body, 64-node uncached ring and register-only ring sham. The reads all
use the ring at physical `1A2000`. At the same scheduled halfline-384
opening in the preceding field, a dependent LW primes the final
same-page guard at `1A240C`. The raw packet retains the prime's issue,
return and beam brackets alongside the demand's first, eight and full
cuts. Visits reverse the complete order and reuse the +192, +232 and
+1,632 Count launch ages.

Both same-content RGBA16 planes have 64-byte-aligned origins with
the same low 20 bits. The plane at `1A4400` shares the CPU target's
1 MiB address region and occupies other 2 KiB pages. The plane at
`4A4400` uses reserved Expansion Pak space. The address `2A4400`
overlaps live report storage. The programmed width is 320 and X/Y
scale is `0100/0400`. Each plane crosses V_START `002501FF` and
`03FF0000` with H_START zero and the progressive beam running.
The guest pins the origin and window in the preceding vblank and
checks VI and RI readbacks, device idleness, ring pointers and data.

```sh
# Read the verdict from RUN 1509. Use RAW 1509 to collect diagnostics.
python3 -B tools/check_dcache_zero_bank.py report.bin > decoded.json
```

The four-cell comparison requires intersecting real prime and demand
openings and prime-to-demand dwell brackets. The decoder retains the
signed same-minus-other origin contrast for each V_START setting,
their interaction, and the continuation costs after the first read.
The ROM checks the initial VI readback and the per-arm device, data
and timing guards. It scores cohort overlap, first-read contrasts,
continuation placement controls and the register-only sham in the
`RUN 1509` result row. The decoder reports the ROM's failure mask with
the raw observations and derived contrasts.
[Console qualification](qualification/memory.md#equal-dwell-vi-origin-and-vertical-window)

#### Paced uncached reads across the VI service aperture

`RUN 1509 00000001` selects ZVB1. Both scanout planes from
the equal-dwell test retain their physical addresses, width
and Y_SCALE. They cross X_SCALE `0100`/`01C0` and
H_START `006C02EC`/zero with V_START passing. Each visit
disables pixel fetch across several lines in prior vblank
and restores it before the previous-field same-page prime.
The target is a self-pointing uncached word at `1A2000`.
Every demand uses that address, including after a delayed
preceding load. The remaining ring words and guards retain
their original data.

Only VI drives Cause.IP2 during the sampled field. Its line
384 edge is bracketed entirely from warmed cached code with
CPU interrupt delivery masked. Reciprocal visits sweep 17
programmed openings from +1,568 to +1,696 Count after the
positive Cause tap. One body stops after its first load.
The paced body executes eight dependent loads on 48-Count
deadlines. A register-only body uses the same schedule.
The live plan and copied code have fixed separate addresses.
The first load shares its PC between isolated and paced
visits. Each actual issue and dependent-return stamp stays
in registers until the last cut. No timed loop reads VI or
RI registers. The packet retains independent post-run
beam, MI assertion and ACK witnesses, plus the prime dwell
and both VI/RI snapshots.

The ROM grades data, the launch and cadence guards, the
register-only accesses, and phase-matched visible-minus-closed
read times. Each scale, origin and reciprocal visit must
include a paired load within ±2 Count and another at least
8 Count slower with H_START open. Those checks allow the
positions and widths of delayed slots to vary. The original
`RUN 1509` and #1473 ring remain independently selectable.

```sh
# USB commands on accu64.z64: RUN 1509 00000001, then RAW 1509
python3 -B tools/check_vi_service.py --check report.bin > decoded.json
```

The decoder retains every Count sample and per-slot slip.
It pairs phases by the observed issue-age and prime-dwell
brackets and exports the signed X_SCALE × H_START interaction
for each origin. The divided address regions are explicit
physical placements.

#### Standard-scale VI service on two halflines

`RUN 1509 00000002` selects ZVB2 at X_SCALE `0200`.
It repeats the open and closed H_START, two origins,
isolated load, paced train and register-only controls
at halflines 384 and 400. The targeted VI interrupt
changes with the halfline. Width, stride, origin within
each pair, and the scanout windows and scales stay fixed.

The fixed observer takes the same-page prime in the prior
field at the same halfline as the demand. Both use a
Cause.IP2 edge bracket. The packet keeps their separate
timestamps and the realized dwell, so comparisons can
use only overlapping issue and dwell apertures. Every
load retains its observed issue and return bounds and
its lateness against the programmed 48-Count slots.

Use `RAW 1509` with the existing decoder. ZVB2 retains the
quiet and delayed slot checks for each halfline, origin
and reciprocal visit. The signed line contrast and the
analysis of the proposed period are independent of that
timing verdict. ZVB1 still covers X_SCALE `0100` and `01C0`.

### Cached-store crossing with H_START closed

ID 1474 varies automatic RI refresh
and the VI vertical window independently while H_START stays zero.
Two reciprocal visits run warm, clean-alias and dirty-alias stores
at two launch ages after the same observed halfline 382→384 edge.
The guest records the opening and closing VI_CURRENT brackets
and the Count cuts after eight and 64 cache lines. The bulk arm
keeps the store body between those cuts free of MMIO. A companion
arm samples VI_CURRENT at the eight-line cut and times its suffix
separately from the beam read.

RI refresh is paused only around the short window and restored
before the backing and guard reads. The decoder checks the refresh
state, recovery and device guards. It retains absolute intervals
and signed comparisons, pairing matched-launch arms only when
their opening brackets overlap and their crossing state agrees.

```sh
# USB commands on accu64.z64: RUN 1474, then RAW 1474
python3 -B tools/check_dcache_zero_crossing.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --json decoded.json
```

[Console qualification](qualification/memory.md#cached-store-crossing-with-h_start-closed)

### Reciprocal VI origin and CPU cache placement

ID 1471 uses the same timed
store body as the H_START translation fixture. It fixes the
VI windows and sweeps VI origin and the CPU target/victim
pair independently across two physical regions separated by
1 MiB. The first region starts at the end of the overlay window,
currently physical `0c8000`. The offsets `18000`, `6000` and `4000`
are held for origin, target and victim. The address region
does not specify an internal RDRAM bank.

The two visits reverse placement and phase order. Each runs
closed or visible H_START and warm, clean or dirty initial
cache state at +192, +512 and +1632 Count from the measured
halfline-384 edge. The decoder retains the first-eight and
full 64-line cuts, raw Count and beam values, and the cache
and backing witnesses. It compares only four-arm groups
with a common intersection of all measured opening brackets.
It reports each origin and CPU move and the sum of the two
cross-region durations minus the two same-region durations.

```sh
# USB commands on accu64.z64: RUN 1471, then RAW 1471
python3 -B tools/check_dcache_zero_origin.py report.bin \
    --reference cold-a.bin --reference cold-b.bin --check-timing
```

The optional timing check compares the visible contrasts and
the warm and small closed-window controls against separate
cold packets. The H_START translation keeps its own cartridge
and timing results. [Console qualification](qualification/memory.md#reciprocal-vi-origin-and-cpu-cache-placement)


### Independent write-allocate and victim placement

ID 1472 gives the write-allocate
destination and the resident victim separate region selectors.
VI origin has a third selector. Each role independently uses
one of two regions within a test pair. The primary regions
start at `200000` and `300000`. A second pair at `400000` and
`500000` holds the same offsets and cache indices. The cartridge
requires an Expansion Pak.

For each pair, the two visits reverse the eight placements and
phase order. Each placement crosses warm, clean and dirty initial
cache states and visible or closed H_START. All launches target
+192, +512 or +1632 Count from the measured halfline 384 edge.
A register-only Count stamp after one cache line joins the existing
eight- and 64-line cuts. The guest checks the cache backing before
and after the timed stores, both buffers' skirts and idle devices.
The VI origin, actual beam, Count stamps and backing probes remain
in the USB packet.

The checker holds one role fixed while crossing the other two.
A cohort contributes only if all four measured launch brackets
intersect. It reports each absolute duration and the signed sum of
the two separated durations minus the two matched durations.
The optional timing checks score the dirty target-by-victim contrasts
and their absolute bands at the two early closed H_START phases.
The warm, clean, visible and later-phase measurements stay available
in the same output.

```sh
# USB commands on accu64.z64: RUN 1472, then RAW 1472
python3 -B tools/check_dcache_zero_victim.py report.bin     --reference cold-a.bin --reference cold-b.bin --check-timing
```

[Console qualification](qualification/memory.md#independent-write-allocate-and-victim-placement)


### Word-store victim spacing

Select **Word-store victim spacing** under #1472, or send
`RUN 1472 00000001` followed by `RAW 1472`. The cold mailbox
and controller trace viewer export the same WVS1 packet.

The scope issues an aligned cached SW to the first word of each
of 64 consecutive 16-byte lines at physical `406000`. The
prepared victim starts at `404000` or `504000`. These are
same-index aliases in the target's 1 MiB region and in the
adjacent 1 MiB region. The RGBA16 scanout origin stays at
`418000` and uses the original #1472 AA0 geometry. The two
visits reverse the full matrix, with H_START closed or visible
and a +512 Count launch from the later halfline-384 edge stamp.

A generated straight-line block inserts 0, 4, 8, 12, 16, 24,
32 or 48 NOPs after each store. Every spacing has warm and both
dirty-alias controls. Clean aliases use the two endpoint
spacings. At 4, 8, 16 and 48 slots, a reciprocal arm replaces
the first three NOPs with stores to the other words of the
same line. The dynamic instruction count, allocating-store
PCs, and line order agree with the corresponding NOP schedule.
The first SW is at a fixed PC across the entire sweep.

The block stamps Count at its opening, after the first and
eighth stores, around the final allocating store, after its
padding or hits, and after SYNC. Count taps add fixed slots
at those observation points. I-cache warmup, the VI gate,
and D-cache preparation run before the first timestamp. The
same uncached word in the target page ends the preparation
in all arms. The guest checks all target and victim backing
words and skirts, validates all 64 cache indices before and
after the timed block, and retains the end tags and evicted
words. The evicted words are settled witnesses collected
after SYNC outside the timed interval.

The ROM grades the unpadded warm controls, the padded warm single-store
controls, and the closed dense dirty plateaus through 12 slots. The
decoder reports signed contrasts for the first store,
the train after the first store, the final store's bracket,
the full issue body, and its SYNC suffix. Each contrast keeps
the measured intersection of the two launch brackets where
one exists.

```sh
python3 -B tools/check_dcache_word_store.py 1472.bin > decoded.json
```

[Qualification](qualification/memory.md#word-store-victim-spacing)

### Paired word-store write allocation

**#2434** runs the compact WPS1 timing check in Default. Send
`RUN 1472 00000002` followed by `RAW 1472` for the full reciprocal
profile, or `RUN 2434` and `RAW 2434` for the compact packet.

The fixed seven-instruction loop advances the pointer, executes three
independent slots, stores in slot 5, branches, and stores again in the
delay slot. Two iterations fill a 16-byte D-cache line. The reverse
order is +4, +0, +12, +8. The forward order is +0, +4, +8, +12.
Both run at the same cached PC with the same store value and branch
schedule. The installed worker and its uncached scratch stack keep
instruction warming and stack traffic independent of the tested lines.
The two warm iterations occupy 14 CPU cycles, or seven Count ticks
per line, with one tick of possible endpoint rounding.

The expanded profile uses 64, 256, 512 and 1,024 lines with the
destination at physical `406000`, the near victim at `402000`, and
the far victim at `502000`. Warm destination and clean near-alias
controls run through 512 lines. In a 1,024-line visit, the second half
replaces the dirty lines written by the first half. The near placement
leaves room for independent guard words on both buffers, including
at 512 lines. These addresses specify the placement without assuming
an RDRAM bank mapping.

Both AA modes keep H_START closed with VI counters and RI refresh
running. The full profile gates from halfline 384 at +512 Count and
reverses the order of cells and stores on the second pass. Default
uses the next eligible halfline at the same programmed age. Issue
ends after the final delay-slot store. A separate SYNC and dependent
uncached backing read record the ordered suffix. Cache tags, evicted
backing words, still-resident backing words, the final payload, and
the scanout seed are checked outside the issue interval. The ROM
grades issue, the signed forward-minus-reverse contrast, and the
ordered suffix. The host decoder retains separate SYNC and read
intervals and the measured launch intersection.

See the VR4300 User's Manual for [pipeline timing (§4.6.7)](https://hack64.net/docs/VR43XX.pdf#page=111),
[write buffering (§4.9)](https://hack64.net/docs/VR43XX.pdf#page=120),
[Count (§6.3.3)](https://hack64.net/docs/VR43XX.pdf#page=164)
and [store misses (§12.5.3)](https://hack64.net/docs/VR43XX.pdf#page=304).

```sh
python3 -B tools/check_dcache_paired_store.py 1472.bin --summary --check-timing
```

[Qualification](qualification/memory.md#paired-word-store-write-allocation)

### Isolated store after a target-page prime

**#2435** runs the compact ISP1 check in Default. Send
`RUN 1472 00000003` and `RAW 1472` for the full reciprocal sweep,
or `RUN 2435` and `RAW 2435` for the compact packet.

The full profile crosses aligned SB and SW at physical `406000`
with warm, clean near/far, and dirty near/far preparations. The
victims at `404000` and `504000` share the target's D-cache index.
The final uncached LW uses `406100` or `406900`, on the target's
2 KiB page or the adjacent page. Both are reached after a common
uncached read at `407100`. The addresses specify the experiment's
placement without assigning them to RDRAM banks. The byte store
changes the high byte of the aligned word on the big-endian CPU.

The copied worker fills its instruction cache after preparing the
data tags. VI runs with H_START closed. The common read opens about
512 Count after the VI CURRENT edge bracket closes. One RI snapshot
about 256 Count into the line and one after the timed sequence
verify that the interior aperture stays within the same observed
refresh-bank phase. A fixed 32-slot gap follows the common read, then
the final prime and first store each have their own Count bracket.
The first close precedes the fixed independent cached LW at
`6265c0`, either after three instruction slots or after 256 additional
NOPs. The dependent use of the loaded value precedes its closing
stamp. The separate train arm follows the first SW with three
consecutive SWs on the next lines.

The sample records SYNC and the ending RI and VI observations after the
last timed instruction. The worker checks the first and last tags
and samples all four victim backing words before the cached caller
can evict untouched tags. The guest also checks the settled payload,
untouched words and scanout guard. Store issue, later refill time and
settled writeback are separate observations. The ordering and buffering
contracts are in the VR4300 User's Manual.
[§4.9 Write Buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§12.5.3 Store Miss](https://hack64.net/docs/VR43XX.pdf#page=304)

```sh
python3 -B tools/check_dcache_primed_store.py 1472.bin --summary --check-timing
```

[Qualification](qualification/memory.md#isolated-store-after-a-target-page-prime)

### Halfword allocation after a cached pointer read

The NTSC Expansion Pak test **#1577** runs in Default. Use `RUN 1577`
for the compact set or `RUN 1577 00000001` for all lengths and
preparation states. Follow either with `RAW 1577` to export SHP1.
The original #1472 word-store tests keep their own setup and verdicts.

Each 16-byte record holds its successor, its destination pointer, and
two guard words. The fixed loop reads the destination pointer with
`LW`, leaves one NOP, executes three destination slots, then loads
and follows the successor. The four bodies put three NOPs, a single
`LW`, a single `SH`, or three `SH` at offsets 0, 2 and 4 in those
slots. A register XOR retains the result of each destination load.
The primary variants keep the pointer loads and all branch addresses
fixed. A separate warm comparison interleaves NOPs between stores and
before the next-pointer access, with an equally spaced no-store control.

The record chain starts at physical `0x401000` and the 16-byte
destinations at `0x400800`. The alias starting at `0x402800` shares
the destination cache indices and holds different backing values.
The copied loop runs at `0x801d0200`. Its launcher, timer and return
are warmed together. The four preparation states are all warm, invalid
destination, dirty destination alias, and invalid source with warm
destination. The test captures pre- and post-access tags plus the old
and settled target and alias words. It verifies every record, destination,
victim and neighboring guard. A fixed SYNC follows the close bracket.
The explicit writeback that verifies settled data follows the aperture.

One-, two- and eight-record visits give a first-record cost, the change
on adding a second record, and the accumulated cost of the longer
chain. Default keeps all eight-record variants and the one-record
load/store pair for an invalid destination or a dirty victim. The
next-pointer load and branch are included in every bracket.
The empty-VI and visible RGBA16 cases use the same NTSC beam geometry
with idle SP, DP, AI, PI and SI. Each visit retains the actual opening
through its VI edge bracket, the six raw Count stamps, the SYNC stamp,
and pre/post device and RI observations. The order is reversed on the
second visit for each video setup.

The manual predicts one extra clock when a hit store immediately
precedes another cache access. The three contiguous stores therefore
add three clocks per record. The single store and the spaced cluster
have an intervening slot after each store. TagLo identifies resident
tags, and backing words confirm which dirty lines were published.
[VR4300 manual §§3.2.1 and 4.6.7](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[TagLo, Figure 5-18](https://hack64.net/docs/VR43XX.pdf#page=155) ·
[Cache replacement, Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=281)

[Two-boot qualification and signed results](qualification/memory.md#shp1-halfword-write-allocation)

```sh
python3 -B tools/check_sh_pointer.py 1577.bin --check --rows
```

### Word-store scanline crossing

Select **Word-store scanline crossing** under #1474, or issue
`RUN 1474 00000001` followed by `RAW 1474`. The SAS1 profile
uses the WVS1 64-line stream with one cached word store per line
at physical `406000`. The two dirty victims are `404000` and
`504000`. The VI origin stays at `418000` in the target's 1 MiB
region, with disjoint backing. H_START remains zero. The profile
also runs resident targets at every phase and placement-independent
gap. These regions describe physical addresses.

Two reciprocal visits sweep different launch ages after the 382→384
beam edge for dense and 32-NOP streams. The padding is between stores.
The final six stores each retain a Count before issue and a cached
CP0 Cause sample after return. Only VI can drive IP2, at halfline 386.
A final Count samples store return, followed by a bracketed dependent
consume of one independent cold cached LW at `406410`. The ordered
and closing beam cuts follow. All first-store PCs and cache indices
are pinned. Neither the store train nor its cold demand polls MMIO.

The dense subset crosses passing and empty V_START. Refresh stays
enabled, with RI readback before the body and after the closing cut.
The original four-store #1474 profile remains selectable without a
parameter and retains the guarded refresh-paused control. The SAS1
grade checks the warm stream and the dense no-crossing dirty control.

`tools/check_dcache_store_scanline.py` decodes the Count and beam
brackets, the last store observed before IP2 and the first observed
after it, and signed placement, vertical-window and
launch-age contrasts. Cause brackets show when the CPU observed VI's
interrupt. The later end-beam sample gives an independent coarse cut.
The guest checks the target, both victim buffers, guards, cache tags,
scanout data, and the cold demand's returned word and final tag.

See [the two-boot qualification](qualification/memory.md#word-store-scanline-crossing)
for measured phase brackets and the sealed-emulator comparison.

## Short indexed writeback admission spacing

ID 1361 visits the same 16 resident D-cache indices in order, with
0, 2, 4, 8, or 16 NOP clocks between adjacent CACHE 0x01 instructions.
The last 1, 2, 3, 4, or 16 indices are dirty. Each case has an all-clean
control with identical resident words, instructions and addresses.
The clean arm primes those words from RAM, and the dirty arm stores
them through KSEG0 while its backing retains the earlier tags.
The generated body starts at the first CACHE of each case and ends at the same CACHE
instruction for every gap. Two visits reverse the arm order.

The fixture programs a VI interrupt at NTSC halfline 192. VI is
the sole MI source on CPU IP2 during the trial, with CPU exception
delivery masked. The warmed assembly brackets assertion of IP2 using
CP0 Cause and Count and schedules the burst and first ordered access
from the upper timestamp, with nominal offsets of 324 and 836 Count.
A SYNC or a dependent KSEG1 load of a fixed word in a different 2 KiB
row provides the ordered access. The VI runs the same RGBA16 geometry
with H_START zero or visible and automatic refresh enabled. The test
restores the MI mask, VI and AI state. It checks writeback, invalidation,
a clean guard line, neighboring words, the ordered-read value, and device
idleness.

The data, generated code and distinct word start at physical
`1BA080`, `1BA400` and `1BB000`. The runner is copied to `1BC000`.
Its instruction-cache indices are disjoint from the generated body.
The runner fills the generated body in the instruction cache before
waiting for the beam edge. The timed path stays in the runner and body
and keeps its working state in registers.

The ROM checks the IRQ witness and an issue launch 327–328 Count
after the upper IP2 timestamp. It also checks the closing halfline,
requires overlapping issue and ordered-access brackets for each
clean/dirty pair, and scores the short-burst issue costs and the
blank 16-clock recovery control. The first ordered-access contrast
keeps its qualified checks at two and 16 dirty lines. The other
populations retain the signed ordered-access samples. All samples
check the final SYNC contrast. For the 16-line cases,
it also compares each gap to its zero-gap control at a shared issue
phase. The clean issue duration grows by the inserted NOP clocks.
The dirty duration stays near a plateau at short gaps and grows by
a smaller amount at 16 clocks. Send `RUN 1361` for the verdict
and `RAW 1361` for the individual timestamps, apertures and witnesses.
The decoder reports signed comparisons across the tested gaps and
ordered accesses. It also subtracts adjacent dirty-population
contrasts at intersecting apertures to isolate the cost of adding one
line after removing each population's clean control. Version 4 has
400 arms and retains the beam readings at arming and after the
ordered access. The decoder also accepts earlier packets.

```sh
python3 -B tools/check_dcache_index_spacing.py capture.bin --reference reference.bin
```
[Console qualification](qualification/cache-writeback.md#short-indexed-writeback-admission-spacing)

### Four-line launch-phase sweep

Use `RUN 1361 00000001` and `RAW 1361` for the version 5 packet.
The sweep keeps four trailing dirty lines and matched clean controls
at 0, 2, 4 and 8 NOPs. It runs with H_START visible and zero. The copied
runner changes its launch immediate to move both gates by −24, −12,
0, +12 or +24 Count. The timed instructions, cache indices, direction
of traversal and VI geometry stay fixed. The zero-offset visits use
the original #1361 score. Shifted visible peaks use signed differences
from their phase-matched blank controls.

The packet retains raw IP2 edge, issue, ordered-access and final SYNC
timestamps. Both the SYNC and distinct-address read suffixes run at
each phase. The decoder reports the actual issue and ordered-access
phase brackets, dirty-minus-clean times, visible-minus-blank
contrasts and each shifted pair's signed difference from its
zero-offset control. A launch compares with the corresponding
visibility and spacing control. Signed ordered-access observations
remain separate from the issue score.

[Console qualification](qualification/cache-writeback.md#four-line-launch-phase-sweep)

### Fixed first dirty index

Send `RUN 1361 00000002` and then `RAW 1361` for the fourth-line
profile. All arms run the original 16 CACHE visits. Indices 12–14
are dirty in both arms. The fourth visit in the burst, index 15,
has the same cached and backing values in both arms. Its preparation
optionally performs a same-value cached store before setting a
shared backing canary. The normal post-timing writeback check must
find that canary after the clean arm and the cached value after the
dirty arm. Both arms also check ordinary invalidation and neighboring
words. TagLo records the fourth line's valid tag in both modes.
Its indexed read does not expose the clean/dirty distinction.
[VR4300 user's manual, TagLo and TagHi](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=155)

Within each matched comparison, the IRQ and Count gates, generated
CACHE/NOP sequence and return PCs stay fixed. Both orders run at the peaks for 0, 2, 4 and 8
NOPs and the nearest offsets from the earlier sweep. Blank and
visible scanout each run with the original origin and with the
origin advanced by 384 bytes. Width, scale, beam line and pixel
content stay fixed. The ordered KSEG1-read and SYNC suffixes
retain their own complete Count and beam brackets.

The version 6 packet adds origin readback and TagLo to each
original-format row. `tools/check_dcache_index_spacing.py`
reports four-minus-three timing, its visible-minus-blank
contrast at each origin, and the difference between those
scanout contrasts. The comparisons require intersecting
measured apertures. The scope retains the data and timing
results of the shifted-origin control separately. The scope scores
the blank fourth-line timing and the positive visible peak contrast
at the original origin. The shifted-origin contrast is an observation.
The legacy and phase-sweep grades are unchanged.

[Console qualification](qualification/cache-writeback.md#fourth-line-timing-with-the-first-dirty-index-fixed)


### First dirty line visibility to RSP DMA

Send `RUN 1361 00000004` followed by `RAW 1361`. The scope
keeps the original four-NOP CACHE body and the v6 three- and
four-dirty-line preparations. Indices 12–14 are dirty in both
arms. An RSP-origin 8-byte read samples index 12's backing
canary. The paired dry program replaces RD_LEN with a NOP.
Neither version reads SP or the first dirty word from the CPU
during the CACHE issue interval. The original SYNC suffix and
backing, invalidation, and neighboring-word checks still run.

The copied CPU runner uses the original VI edge and CACHE
gate. A warmed hook before the issue gate brackets HALT release
and lets a register-only RSP countdown run concurrently.
The scope crosses the five launch offsets from −24 to +24 Count
with blank, original visible, and visible H_START shifted
right by 32 dots at the same width, origin and scale. It reverses
the visit order. The ROM checks the launch apertures and matched
dry/DMA issue phases, the old early and new late DMA samples,
the second copied word, the SP cursors, and the interrupt and
guard state. The intermediate old/new outcomes remain observations.

Separate clock-only visits use the same countdown and use Cause
to bracket signals immediately before and after the RD_LEN slot.
These visits leave the CACHE burst unissued. The decoder joins
clock and CACHE visits by countdown and intersecting release
apertures. The resulting Count envelope describes CPU visibility
of the offer markers. The copied word reports the value seen
when the active DMA sampled RDRAM. Signal propagation, concurrent
traffic and RSP DMA service contribute to the separation between
the marker envelope and source sampling.

```sh
python3 -B tools/check_dcache_index_publication.py 1361-00000004.bin
```

The decoder retains both directions of signed comparison
for the overlapping apertures. One subtracts dry from DMA, and
the other subtracts three dirty lines from four. It also retains nonmonotonic old/new sequences
and the raw issue, ordered access and final SYNC stamps.
[Console qualification](qualification/cache-writeback.md#first-dirty-line-visibility-to-rsp-dma)

### Reciprocal Count halves and CP0 consumers

Send `RUN 1361 00000003` and then `RAW 1361` to measure both
opening halves on two legacy workloads at VI half-line 192. The H_START-zero case uses 16 trailing dirty indices
spaced by eight NOPs and a read from a distinct uncached word. The
visible case uses four trailing dirty indices spaced by four NOPs
and SYNC. Each has its all-clean control with the same cached and
final backing values. The visits reverse order. They retain the
original generated CACHE instructions and addresses.

A one-instruction launch adjustment selects the measured Count half
after the last issue-gate poll. Adjacent Count reads witness both
issue endpoints, both ordered-access endpoints and the closing SYNC
endpoint. The report records the original architectural Count
subtractions and the elapsed CPU clocks resolved by those witnesses.
Match the IP2-to-issue and IP2-to-ordered brackets separately.
The decoder reports all four dirty/clean combinations of the two
halves, including the reciprocal contrast with opposite halves.
The timed CACHE body has no additional reads or stores.

A separate warmed register-only body holds CPU delivery disabled and
masks MI sources. Sixteen MFC0 operations feed either an immediate
Cause→ANDI / Count→SUBU consumer or the same consumer two independent
instructions later. Both Count halves, both captured CP0 values and
the first and last Count stamps are retained. The CPU case therefore
does not need an actual MI edge. The version 7 raw packet and
`tools/check_dcache_index_spacing.py` cover both experiments. Use
`--reference` with one or more version 7 hardware packets for signed,
aperture-matched comparisons.

## Indexed D-cache writeback placement and ordered reads

ID 1468 sweeps all 512 resident
D-cache indices through one warmed `CACHE 0x01` body at a fixed
code location. Each dirty trial has its own all-clean control with
the same physical tags and read target. It tries 1, 2 and 16 dirty
lines at the start, at the end, and at even index spacings. The split
case keeps the leading index order and alternates those resident
lines between the two physical arenas. They are `1E0000` and
`3E0000` in the maintained ROM, and `180000` and `380000` in
the archived standalone cartridge.

The blank and visible NTSC RGBA16 arms change H_START with the same
beam geometry. Their launch phases are halfline 192 plus 256 or 768
Count, and halfline 416 plus 1,216 Count. The VI-off arms use the
same software delays from a Count anchor. The packet retains the
actual Count and beam apertures. SP is halted and DPC, AI, PI and SI
are idle during the measurements.

After the last CACHE instruction, an isolated suffix executes SYNC
or one KSEG1 load. The load reads the backing word of the final
dirty index or a distinct, guarded RDRAM word. The CPU records Count
and the consumed value before the common final SYNC. The guest
checks resident cached and backing words before the sweep, all
post-sweep writebacks, invalidation through a changed backing tag,
and the remaining words and guards in both banks.

```sh
# USB commands on accu64.z64: RUN 1468, then RAW 1468
python3 tools/check_dcache_index_order.py candidate.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

Use reference packets captured from the same ROM. The decoder reports
each arm's absolute Count and keeps signed dirty-minus-clean,
placement, video, phase and read-target contrasts. The ordered
read bounds the first observation by this CPU path. Visibility to a
different bus client needs its own observation.
[Console qualification](qualification/cache-writeback.md#indexed-d-cache-writeback-placement-and-ordered-reads)

### One-clock openings at fixed writeback placement

Send `RUN 1468 00000010` and then `RAW 1468`. This profile
uses the original VI_CURRENT poll and 512-index CACHE loop.
It opens at 1,536 or 1,537 CPU clocks from the upper stamp of
the 190-to-192 beam bracket. A register-only correction after
the rough Count gate selects the entry slot in warmed code.
Eight reciprocal visits use two or sixteen leading or trailing
dirty indices, their all-clean controls, and blank or visible
scanout. Both openings keep the maintained physical ranges
`1E0000` and `3E0000`.

The backing load, distinct load and SYNC sham retain the five
original Count stamps and adjacent half-cycle witnesses. The
decoder reports Count and CPU-clock intervals separately and
identifies comparisons where ordered entry also moved by one
CPU clock. A shift in sweep service can move the ordered
entry by a different amount. The beam bracket remains in the
packet for each arm.

```sh
python3 -B tools/check_dcache_index_order.py report.bin
```

[Cold and native comparisons](qualification/cache-writeback.md#one-clock-openings-at-fixed-writeback-placement)

### Paired 16-line writeback under blank video

Use the targeted `paired` mode of ID 1468 to compare all clean, 16
leading dirty indices and 16 dirty indices spaced 32 indices apart.
Every run uses the same 512-index instruction loop. The 96 arms visit
physical `058000` and `180000` in reciprocal order, with one or four
cached stores per dirty line and identical final cached data. They
start immediately after observing the 190-to-192 VI_CURRENT transition
or wait another 256 CP0 Count. H_START stays zero. AI, PI, SI, DPC
and SP DMA remain idle.

Once the lines are resident, the marked arm changes an untouched
backing word through KSEG1. The sham makes an otherwise identical
write of the existing value. The post-SYNC word distinguishes a
whole-line writeback from publication of only the stored word. The
guest also checks all backing words, guards and cache invalidation.
It saves and restores the requested backing ranges, including their
guards, while interrupts are masked. Before borrowing either range,
it checks that the entire window lies in a read-only data section
or in the completed boot probe image.

```sh
# USB commands on accu64.z64: RUN 1468 paired, then RAW 1468
python3 -B tools/check_dcache_index_pair.py report.bin --check
```

The decoder reports absolute issue and SYNC Count, the prior and
current beam samples, the edge-to-issue bracket and each signed
contrast. For same-phase comparisons it also reports the intersection
of the measured opening brackets. The neighbor witness provides a
post-SYNC observation. Local issue and SYNC timing are separate from
visibility to a second bus client.
[Console qualification](qualification/cache-writeback.md#paired-16-line-indexed-d-cache-writeback)

### RSP visibility of indexed writeback

The [independent response test](rsp.md#incoming-sp-dma-response-without-cache-work)
samples one SP register or destination word per visit.

`RUN 1468 rsp` uses the original 512-index CACHE loop, with
1, 2 or 16 leading dirty indices and 16 spaced dirty indices.
The test uses the reserved #1468 arena at physical `1E0000`.
It anchors CPU issue to halfline 192 with H_START zero and captures
idle AI_LEN and STATUS around the trial. A fresh RSP launch samples
one 8-byte parcel from the first or last dirty index. The second
word is an untouched neighbor. The RSP retains initial BUSY,
DRAM_ADDR and RD_LEN, plus its terminal MEM_ADDR, DRAM_ADDR and
RD_LEN. The CPU collects the copied tags, DMA cursors, raw MI.SP,
BREAK and a separate ACK.

At each delay the no-DMA control runs the same RSP program with a
NOP at the RD_LEN write. The timed CPU loop and its immediate
SYNC contain no SP reads. The later KSEG1 guard reads after the
RSP has stopped, so it cannot publish the word being sampled.
The guest also verifies all backing data, refill tags and guards.

A third visit polls the issued, drained and raw SP signals at the
same beam and delay with no concurrent CACHE sweep. Its brackets
calibrate the delay from RSP release. The concurrent visit retains
its actual release, CPU issue and SYNC times plus one post-SYNC
STATUS sample. Publication is reported by the copied tag.
Interpreting the clocking run's brackets as a precise DMA word
read time in a concurrent run would conflate different observers.

```sh
# USB commands on accu64.z64: RUN 1468 rsp, then RAW 1468
python3 -B tools/check_dcache_index_rsp.py report.bin --physical-controls
```

The decoder retains signed active-minus-sham CPU issue and SYNC
differences alongside the opening intersection and raw per-arm
observations. The early and late controls authenticate the old
and new tags. The intermediate visits retain either outcome.
[Console qualification](qualification/memory.md#rsp-visibility-of-indexed-writeback)

#### Independent short-read cuts

`RUN 1468 00000014` keeps the 512-index loop, the blank halfline-192
release, and the original RSP offer at PC `034`. The source is always
the second line at physical `1E0010`. That source line is clean with
one leading dirty line and dirty with two. The visits reverse the
order and cover delay-loop counts 84, 88, and 92. The CPU records
the release, CACHE issue and SYNC. Dedicated clocking visits bracket
the RSP offer and endpoint signals. The separate register-only visit
keeps the active transfer and the no-DMA visit replaces RD_LEN with
a NOP.

Each measured visit executes just one early RSP read. BUSY, DRAM_ADDR,
and RD_LEN retain their original instruction positions. A DMEM word
read uses the DRAM_ADDR slot in its own visit. The terminal copied
qword, SP cursors, BREAK, raw MI.SP and ACK remain independent of the
early sample.

The isolated arm skips CACHE and holds the source, instruction
positions and delay 88 fixed. A drained primer tags the prior
register state and a warmed CPU release sled steps through six
adjacent CPU-clock offsets. The raw Count pairs give the
realized release offset and Count half. The CPU holds the release
stamps in registers until the RSP runway has finished. Additional isolated DRAM_ADDR
slots extend from three to sixteen intervening instructions, with
later RD_LEN and DMEM word reads. The original
[8-, 16- and 48-byte response controls](rsp.md#incoming-sp-dma-response-without-cache-work)
also cover different post-offer gaps and offers by the halted CPU.

```sh
# USB commands on accu64.z64: RUN 1468 00000014, then RAW 1468
python3 -B tools/check_dcache_index_rsp.py report.bin --reference cold-control.bin
```

The decoder preserves the raw words, device guards, the signed
two-minus-one issue contrast and intersecting launch brackets.
Reference comparisons report signed timing and both sampled values.

Use ID 1469 for the version 2 locality
and dwell control. Every arm sweeps the same indices with either
all clean lines or one dirty final line. The first ordered access is
SYNC or an uncached read of one of these physical words:

| Ordered read | Address |
| --- | --- |
| Written backing word | `181FF0` |
| Another word in the same 2 KiB row | `181FF8` |
| Another row in the same 1 MiB bank | `1817F8` |
| Same row offset in the other 1 MiB bank of the device | `081FF8` |

The bank comparison follows the documented per-megabyte active
page organization. [N64 Programming Manual](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro04/04-03.html)

A cached wait requests 0, 64, or 1,024 Count from the end-of-issue
stamp. The launch delay moves in the opposite direction for matched
read phase. Both actual apertures remain in the report, along with
the dirty-minus-clean issue, dispatch, read, through-order, and final
SYNC measurements. Through-order minus issue exposes the signed
contribution of the suffix, independently of data and guard checks.
The dwell anchor is an instruction-issue timestamp. Publication to
other bus clients remains a separate observation.
[Locality control qualification](qualification/cache-writeback.md#indexed-d-cache-ordered-read-locality-and-dwell)

## Serialized domain-1 PI DMA under VI scanout

The standalone `pi-serial.z64` uses generated ROM test data.
Each trial reads 4,096, 4,096 and 2,528 bytes from consecutive
ROM ranges into the same 512-byte-aligned RDRAM destination.
The initial ROM address is page-aligned, one halfword into
the page, or halfway through it. The packet keeps the physical
source and destination and the PI domain-1 LAT/PWD/PGS/RLS
readbacks. Each trial uses `40/12/07/03` in hexadecimal.

The issue schedule starts from VI halfline 192. The three
Count targets are +24,000, +144,000 and +264,000. The integrated
test latches the initial VI sample and Count in a warmed assembly
routine. The first destination is prepared before that epoch.
Each later destination is prepared before entering the fixed launch
observer, which rejects entry past its launch deadline. It waits 24
more Count before sampling VI and writing PI_WR_LEN to preserve the
qualified launch phase. Each arm first crosses an empty vertical
field. The visible and H_START-zero runs then use the same NTSC
320×240 RGBA16 mode and a separate scanout buffer. Each arm has
three visits. SP, AI, DP and SI are quiet.

One observer leaves PI enabled in MI and holds CPU delivery
while polling raw MI.PI. It brackets the PI_WR_LEN store and
the first raw assertion, then records PI_STATUS, Cause,
the CPU unmask request, and entry to the RDK callback.
The fixed scratch routine warms the launch and raw poll together.
It holds the issue bracket, PI status and MI.PI samples in registers
through the final raw observation. The closing Count read precedes
the branch and the final sample stores.
The SDK acknowledges PI before this callback. The callback
posts a single software token and the foreground takes it.
The packet keeps the callback, post and receipt timestamps
for the synthetic consumer. An otherwise matched arm leaves
CPU delivery enabled at issue and times the callback and
receipt without polling raw MI.PI.

Each transfer verifies the complete payload, neighboring
guards, final cursors, drained state and the ACK. The guest
also checks for an extra completion after the sequence.
The decoder reports signed visible-minus-blank and
unaligned-minus-aligned contrasts. The ROM scores issue-to-raw MI.PI
against the qualified bands. Callback and receive timing
remain separate measurements.

```sh
# USB commands on accu64.z64: RUN 1443, then RAW 1443
python3 tools/check_pi_serial.py report.bin --check-timing --summary
```

The standalone sends a 15,232-byte raw USB packet. Omit
`--summary` for each issue and MI.PI bracket and every
software timestamp.
[Console qualification](qualification/contention.md#serialized-domain-1-pi-timing-under-vi)

#### Phase-matched 4 KiB PI publication and delivery

`RUN 1443 phase` adds the 192-byte start offset and retains
offsets 0 and 2. The same 4,096 bytes per transfer, destination
layout, generated source, and domain-1 `40/12/07/03` are used
throughout. The original `RUN 1443 000000c0` spelling also
selects this matrix. The visible and closed H_START arms bracket the
actual transition to halfline 208 or 288. They schedule issue
at +512 Count after the first observation of that line and
retain both beam reads, the VI edge aperture and the actual
PI_WR_LEN store bracket. The prior-completed arms verify an
earlier 4 KiB transfer and ACK in the same field. The first
arms wait through the corresponding phase without a priming
transfer. AI is idle and the packet retains its LEN/STATUS
and the PI cursor and status at setup, raw IRQ and drain.

Two reciprocal visits use a last-word tap, a register-only
sham at the same sparse tap deadlines while CPU delivery is
held, or normal CPU delivery without polling raw MI.PI. The
tap keeps the actual uncached read bracket and MI on both
sides. A last-sentinel plus first-new pair bounds last-word
publication. A missing positive tap is retained with its
last observed sentinel. Both gated visits record raw MI.PI
before enabling delivery. A traced exception vector records
Count at entry and snapshots raw MI and PI status before
chaining to the normal RDK interrupt path. The SDK
acknowledges PI, calls the callback, and returns the software
token to the foreground. The packet keeps all three clocks
and checks the original data guards. Cleanup restores device
state and the original vector.

```sh
# USB commands on accu64.z64: RUN 1443 phase, then RAW 1443
python3 tools/check_pi_serial.py report.bin --check --summary
python3 tools/check_pi_serial.py emulator.bin --check --summary --reference report.bin
```

The version 2 decoder retains signed contrasts from paired
visits with intersecting actual issue-phase intervals. It
can compare either cold reference separately.
[Console qualification](qualification/contention.md#phase-matched-pi-publication-at-offset-192)

The version 1
timing bands remain available with plain `RUN 1443` and
`--check-timing`.


#### Offset-192 PI with a short predecessor and queued PCM

`RUN 1443 audio` crosses an isolated 4 KiB transfer and the second
of two 4 KiB transfers with idle AI or an active two-entry silent
PCM queue. Each cell runs twice in reciprocal order with visible
and zero H_START at the same measured halfline 208 or 288. All
PI descriptors start at page offset 192 and use domain 1
`40/12/07/03`. The measured transfer retains the original
destination. The leading transfer uses a second aligned, guarded
destination so both complete payloads can be verified after the
timed window. The preceding DMA completes and is ACKed with
CPU delivery held, before the final offer roughly 38,300 Count later.
The leading offer is scheduled 864 Count after the early edge to
give setup and warming time before that field's measured halfline.

The guest submits 1,024 and 1,088 silent bytes at DACRATE `05F0`.
The packet keeps both actual LEN write brackets and three
Count-bracketed STATUS/LEN/STATUS snapshots from the early phase
through final completion. BUSY and FULL plus strictly decreasing
AI_LEN witness an active first descriptor and a queued second.
The idle controls take the same FIFO samples at their matched
beam phases. AI delivery stays masked, and cleanup drains and
acknowledges the test-owned queue before restoring the devices.

The last-word tap, masked MI-only sham and normally delivered
pre-ACK exception entry use separate visits. Version 3 preserves
the original PI payload, cursor, guard and IRQ checks and reports
signed audio, history, scanout and observer contrasts for
intersecting issue brackets. It also retains both offers' absolute
brackets, PCM age, the observed publication window and the
callback and foreground receipt clocks.

```sh
# USB commands on accu64.z64: RUN 1443 audio, then RAW 1443
python3 tools/check_pi_serial.py report.bin --check --summary
python3 tools/check_pi_serial.py emulator.bin --check --summary --reference report.bin
```

#### PI-only Cause.IP2 near the final word

`RUN 1443 cause` adds a separate version 4 packet to the offset-192
short-history and PCM fixture. It keeps the two beam anchors, visible
and closed H_START, and reciprocal idle/queued and isolated/paired
visits. The PCM arms explicitly program DACRATE `05F0` and bitrate
15, then verify the original descriptor lengths, admission stamps
and LEN progress.

Cold mailbox parameters `000000C1` and `000000C2` select the
audio and Cause profiles. The parameter can be written into a
copy of the normal ROM with `tools/scope_mailbox.py`. The
phase profile uses `000000C0`. The three profiles use the same
fixed WR_LEN offer aperture and retain the opening and closing
VI_CURRENT samples. The audio and Cause profiles use one warmed
image to bracket the beam edge, sample the second FIFO state,
and offer WR_LEN with the live witnesses held in registers.

During each aperture MI_MASK enables only PI and CP0 Status.IE
is clear. The warmed assembly polls Count and Cause only. It
keeps the last clear and first set IP2 brackets. At each of three
deadlines, +36,542, +36,582 or +36,676 Count from the upper WR_LEN
stamp, the paired visit executes one uncached 32-bit final-word
load or a register-only sham. Count brackets the actual load and a
dependent consume. Cause is sampled immediately around that sequence.

The guest checks MI mask, CP0 Status and PI/MI state outside the
aperture. It verifies visible PI at close, terminal cursors, payload
and guards, and exactly one exception and ACK after unmasking. The
sham's IP2 bracket must fit within 16 Count. The word arm retains the
wider bracket if the load straddles IP2. The decoder reports signed
intervals and their overlaps.

The `audio` profile provides the independent raw MI sham and the
normal pre-ACK entry controls. Compare it with `cause` at intersecting
actual beam openings. The output retains PCM-age intersections for
queued cells and reports Cause visibility, the word aperture, and
ordinary IRQ entry separately.

```sh
# USB commands on accu64.z64: RUN 1443 cause, then RAW 1443
python3 tools/check_pi_serial.py cause.bin --check --summary --reference audio.bin
```

#### PI Cause and final-word timing by transfer length

`RUN 1443 lengths` or cold parameter `000000C3` selects version 5.
It measures 128, 160, 256, 512, 1024, 2048, 2528, 2560 and 4096
bytes. The 160-byte transfer ends with a 32-byte tail after the
first 128 bytes. The 2528-byte transfer ends with a 96-byte tail.
Each size starts at a 512-byte source page boundary and again at
offset 192 from that boundary, with the same 512-byte-aligned
RDRAM destination, domain-1 `40/12/07/03`, idle AI and
PI-only MI mask. The offset is a source address displacement.
The warmed issue gate opens 512 Count after the detected VI
halfline 208 edge in both H_START states.

The sampler runs from a fixed scratch address with warmed
instructions and a fixed stack. The PI offer and the last-clear
and first-pending Cause reads have independent Count brackets.
The paired observer runs a register-only sham or one uncached
32-bit read of the final destination word. It retains Cause
before and after that read and verifies the settled buffer and
guards after acknowledgement. The decoder reports phase-matched
scanout, placement, length and tap contrasts separately.
Each length, placement and video state uses fixed tap gates at
−224, −48, +48 and +224 Count around its calibrated quiet endpoint.
The ROM scores the sham completion intervals, signed beam- and
source-placement contrasts, and early-new or late-old word returns.
See the [two-boot calibration](qualification/contention.md#pi-length-and-final-word-timing)
for timing bands and overlap limits.

The [N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)
defines the independent Game Pak timing fields. The
[VR4300 User's Manual §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)
defines the two-CPU-clock Count tick. The timing compares the
observed bus schedule as the source crosses pages and the
transfer crosses multiples of 128 bytes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 audio.z64 1443 000000c1
python3 -B tools/scope_mailbox.py select accu64.z64 cause.z64 1443 000000c2
python3 -B tools/scope_mailbox.py select accu64.z64 lengths.z64 1443 000000c3
python3 -B tools/check_pi_serial.py lengths.bin --check-timing --summary
```

#### PI delivery and restart with a resident interrupt handler

Use `RUN 1443 delivery` or cold mailbox parameter `000000C4` for
PDT1. **#2436** runs one visit per treatment in Default. Send
`RAW 1443` for the full packet or `RAW 2436` for the compact one.

Each train reads three contiguous 4,096-byte blocks followed by
1,168 bytes from the generated Game Pak payload. The first
cartridge address is 384 modulo 512, with the original domain-1
settings `40/12/07/03`. The RDRAM destination starts at `1e8800`
with the same low 12 address bits as the motivating startup
transfer. H_START is closed, SP, DP, AI and SI are idle, and
the MI mask admits PI alone. The guest retains the full MI word,
including any masked, co-pending source.

Each reciprocal visit pairs a delivery-held Cause.IP2 sampler
with warm, I-cache-displaced and dirty-frame-victim exception
arms. The vector's first instruction samples Count. The handler
saves the caller-saved registers to a fixed frame, samples MI and
PI status, brackets the PI ACK and observes its clear. ERET returns
to a fixed in-train resume PC. The runner stamps its first resumed
instruction and the subsequent WR_LEN offer. Cache displacement
precedes the first offer. Later exceptions in the same train use
the frame and instructions warmed by the first handler.

The held control samples Cause with CPU delivery disabled and uses
the same PI ACK operations as the exception path. The first offers
share the halfline-208 gate. Subsequent offers keep separate Count
and beam observations because the preceding handler changes their
opening. The ROM checks publication or vector timing, context save,
MI recognition and ACK, resumption, and restart against original
console apertures. The first-transfer score uses separate bands for the
four handler treatments. Cache tags, victim backing, terminal cursors,
every transferred halfword and the buffer skirts provide separate guards.

The domain fields, interrupt handling and return sequence follow
the [N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)
and [VR4300 User's Manual §6.4.18](https://hack64.net/docs/VR43XX.pdf#page=199)
and [ERET](https://hack64.net/docs/VR43XX.pdf#page=434).

```sh
python3 -B tools/check_pi_delivery_train.py capture.bin --summary --check-timing
```

[Console qualification](qualification/memory.md#pi-delivery-and-restart-with-a-resident-interrupt-handler)

#### PI delivery across a refresh boundary

Use `RUN 1443 delivery-refresh` (cold parameter `000000C5`) or
`delivery-refresh-reverse` (`000000C6`) for PDR1. Each independently
launched transfer starts from the PDT1 cartridge page phase, uses the same
`40/12/07/03` domain and writes physical `0x1e8800`. H_START stays closed.
Ordinary RI refresh stays enabled throughout the transfer.

The copied cached sampler brackets an RI BANK rise before the offer and
records the beam at that anchor. A Count triplet reconstructs the CPU half
at the fixed WR_LEN PC. The coarse ages sample the refresh period. Fine
visits step by one CPU clock and interleave full 4,096-byte and 3,968-byte
offers. Both lengths use the same code and end at different 128-byte
boundaries. Reciprocal visits run the matrix in opposite orders.

CPU interrupts remain disabled. During the transfer the sampler reads
only Count and Cause. The retained last clear and first pending stamps
are separate from terminal PI addresses, raw MI and acknowledgement.
The test checks elapsed timing, respects the observed RI aperture, and
verifies the payload and both destination guards after the transfer.

```sh
python3 -B tools/check_pi_delivery_refresh.py capture.bin --check
```

[Console qualification](qualification/memory.md#pdr1-pi-delivery-across-a-refresh-boundary)

#### PI refresh prefix ladder

#1443 profiles `0xC7` and `0xC8` measure all 32 successive
128-byte prefixes at +2144 and +2168 Count from the rising RI
BANK sample. The source is cartridge `0x1006c980`, the destination
is physical `0x1e8800` and Domain 1 uses `40/12/07/03`.
The quiet offer precedes the final-buffer refresh crossover and the
late offer samples its delay. The time spent waiting for refresh
depends on where the final buffer reaches the busy interval. The
configured final-buffer pair requires at least 40 Count of added
delay even at the lower endpoint of its measured difference. Its
upper limit and the shorter-prefix checks use the original limits.
The ladder crosses an empty field and stops VI before preparing V_SYNC
and the vertical window. A warmed instruction-cache line waits 184
Count from the closing falling-BANK stamp and enables VI. The ladder
starts its rising-edge search at halfline 204. This earlier gate and
the +2168 Count offer keep the final transfer inside the qualified
refresh-delay interval across the sampled restart phases. The rising
BANK aperture and beam are retained. The WR_LEN instruction, Count half
stamps and held Cause.IP2 loop remain at their C5 PCs.

H_START stays closed. Each full profile measures the configured
vertical window and the empty one in both orders. The compact
**#2854** Default case keeps the configured-window pair at 3,968
and 4,096 bytes. The report retains last-clear and first-pending
Cause brackets, the measured launch half and RI aperture, terminal
addresses, acknowledged MI and payload and guard checks.

The ROM scores configured-window absolute times, adjacent-prefix
increments and quiet-to-late changes at the two fixed ages. The
decoder retains the age and vertical-window differences and emits
exact-beam comparisons where the reciprocal visits provide a match.
The empty-window timings remain diagnostic. During the transfer
the original C5 loop reads only Count and Cause.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ladder.z64 1443 c7
python3 -B tools/check_pi_delivery_refresh.py capture.bin --check
```

#### PI launch in a taken delay slot

**#2853 PDL1** launches a 128-byte ROM-to-RAM transfer from a
resident jump's delay slot. The jump and store are at +20
and +24 in their line. The next line starts cold or resident,
and the jump enters it at +24 or +0. A resident NOP control
uses the same jump with the store slot empty. A Count sample
before the jump and the first instruction at the target mark
the CPU interval. Two further samples resolve the target's
Count half in preloaded code. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The fixture enables MI.PI with CPU delivery held. The same
resident Cause.IP2 loop retains the last clear and first
pending brackets. PI and MI reads, acknowledgment and payload
verification follow those brackets. The test primes the DMA
row in the Expansion Pak and the instruction row in base
RDRAM after a witnessed rising RI BANK edge. The guarded DPC
origin controls six opening phases. Both VI treatments cross
an empty field before the timed work. One leaves scanout
enabled with empty windows and the other stops it.
[N64 RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

On TAS-Mini, the resident targets take seven CPU clocks.
The cold target adds 43–44 clocks. The paired completion
brackets place the cold indication 27–59 clocks after the
resident indication across both offsets and VI states.
The ROM grades absolute target and completion times and
their paired differences at matched openings. The positive
shift is visible at the held indication. Ordering inside
the PI controller and bus arbiter remains unresolved.

Default visits the full matrix in both orders. Profile 1
starts in reverse before visiting the same matrix forward.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 delay-launch.z64 2853
python3 -B tools/check_pi_delay_launch.py delay-launch.bin --check
```

#### PI delivery across VI origin and vertical window

**#2451 PDV1** reuses the PDT1 runner and handler. Each train writes
three 4,096-byte blocks and a 1,168-byte tail to physical `0x1e8800`
using domain 1 settings `40/12/07/03` and the same cartridge source
alignment of 384 modulo 512. The two equal-content framebuffer
origins are `0x1a4400`, in the destination's 1 MiB address region,
and `0x4a4400`, in Expansion Pak memory. They have identical low
20 address bits. Each origin crosses V_START `0x002501ff` and
`0x03ff0000`. H_START stays zero and the 320-wide PDT1 VI
geometry runs throughout.

A separate warmed setup routine brackets the VI edge and register
writes. The full scope installs the origin at halfline 520 with the
vertical window empty and programs treatment at halfline 522 after
one empty field. Default installs the origin at halfline 512, five
lines before the same treatment gate at 522.
The worker opens the first WR_LEN offer after halfline 208. Default
and the full PDV1 scope use the VI compare interrupt to bracket this
edge and acknowledge it before the first offer.
The ROM checks the first-offer overlap and allows up to 32
Count of measured dwell separation across the four arms, reflecting
the polling aperture. Later blocks preserve their actual Count
and beam brackets.

Default runs the four-cell comparison with CPU interrupt delivery
held. The full scope adds the warm handler and reverses the entire
order. It retains raw Cause or vector entry, MI and PI status, ACK
and its clear, first resumption, cache and backing witnesses,
RI endpoints, and the complete payload and guards. The decoder
reports signed origin and window contrasts and their interaction
for each chunk, including whether the measured offers overlap.
The interrupt and cartridge timing references are the
[VR4300 User's Manual §6.4.18](https://hack64.net/docs/VR43XX.pdf#page=199)
and the [N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html).

```sh
# RUN 2451 00000001 and RAW 2451 also expose the reciprocal scope.
python3 -B tools/scope_mailbox.py select accu64.z64 pdv1.z64 2451 1
python3 -B tools/check_pi_delivery_origin.py --check-timing mailbox.bin
```

[Console qualification](qualification/memory.md#pdv1-pi-delivery-across-vi-origin-and-window)

##### PDP1 held third-transfer prefixes

**#2451 parameter 2** sweeps all 32 complete 128-byte prefixes of
the third held-Cause transfer. The first two transfers stay at 4 KiB,
and the original 1,168-byte tail keeps its original addresses. Both
framebuffer origins use the fully settled passing vertical window.
Buffers 16, 24, and 32 also run with the empty vertical window. The
schedule runs in reciprocal order with H_START closed.

The worker fetches each preloaded length from the warmed trace in
the existing length slot, with an intervening instruction before the
length is consumed. It retains the original WR_LEN and Cause PCs.
The guest checks terminal cursors, PI acknowledgement, all transferred
bytes, and the sentinel gap after a short third prefix. [VR4300 load delay](https://hack64.net/docs/VR43XX.pdf#page=95)

A falling and a rising RI BANK transition are bracketed before the
worker starts, and the packet records a BANK read after the train.
The worker records the line-208 launch reference, all actual offers,
beam reads and held Cause completion brackets. An origin pair must
share compatible first, second and third offers, second completion,
VI dwell, BANK-relative apertures and beam readings. Adjacent-prefix
changes use the intersection of the two matched origin cohorts.
The guest grades the first two transfer timings, all individual
prefixes and the signed passing-window contrast in matched pairs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdp1.z64 2451 2
python3 -B tools/check_pi_third_origin_prefix.py --check --json mailbox.bin
```

[Console qualification](qualification/memory.md#pdp1-held-third-transfer-prefixes)

##### PDI1 first-transfer origin and VI phase sweep

**#2451 parameter 3** issues one held-Cause transfer using the full
PDV1 field preparation and repaired line-208 VI compare reference.
The alternate origins, H_START setting, source phase, destination,
Domain 1 settings, and warmed WR_LEN and Cause PCs are shared with
PDV1. The first length and the relative opening are immediate
operands in the original worker instructions. The loop exits after
the first transfer's Cause, ACK, and terminal cursor observations.

The passing window sweeps 22, 23, 24, and 32 complete 128-byte buffers
at −24, −12, 0, +12, and +24 CP0 Count from the nominal opening.
Empty-window controls run at −24, 0, and +24. Both windows also cover
buffers 1–12, 16, and 21 at nominal, and buffers 23 and 32 at
+36 through +84 Count in 12-Count steps. All cells run in both visit
orders. The guest checks the transferred data and the untouched tail,
as well as the cache, framebuffer, and restored PI/VI state.

The packet retains the actual WR_LEN and held Cause brackets, beam
reads, and a spaced falling/rising RI BANK observation before the
worker takes its VI anchor. The decoder distinguishes VI-matched
contrasts from matches that also share an RI-relative opening.
The guest grades the actual openings and first-transfer durations.
The 22-buffer plateau uses the outer ±24 Count cuts. The 23-buffer
slope uses ±12 Count since the outer early cut can straddle an
additional timing edge. Other signed contrasts remain observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdi1.z64 2451 3
python3 -B tools/check_pi_initial_origin_edge.py --check mailbox.bin
```

##### PDE1 early line-edge PI prefixes

**#2451 parameter 4** keeps the PDI1 line-208 Cause reference, full
VI setup, RI bank brackets, PI domain, physical addresses, and warmed
first-offer and Cause PCs. The interrupt-only visits sweep 128, 256,
and 384 bytes from +32 through +52 Count in steps of two. The 4,096-byte
visits keep the +36 and +48 witnesses. Both framebuffer placements and
both vertical windows run in reciprocal order with H_START zero.

The guest scores the duration shift between the actual +36 and +48
openings separately for all four lengths and each vertical window.
The intermediate cuts retain raw WR_LEN and first held-Cause brackets
for locating the transition. The decoder reports both VI-relative times
and WR_LEN-to-Cause durations. It keeps comparisons with an overlapping
RI-relative bracket distinct from VI-only matches.

Separate near-origin visits use 384 bytes and take one uncached LW of
the second buffer's last word at destination +252. Their +36 and +48
launches use both vertical windows and five programmed observation ages.
The guest requires the old word at 2288 and 2328 Count and the new word
at 2376 and 2520 Count. The +48 passing window also probes 2344 and
2360 in reciprocal order around the common 2352 tap. These three
transitional ages retain either valid state, including individual
published halves. The terminal payload and guards are still checked.

The VI compare pulse on line 208 anchors WR_LEN, and each load age
uses the Count stamp immediately after WR_LEN. The RI bank sampler
records a separate refresh reference before the offer. The word
failure bits are computed after collection so a publication mismatch
leaves the independent Cause grade and raw brackets available. The
decoder reports the load's closing stamp as its own WR_LEN-relative
interval. It also compares that interval with the held Cause bracket
of the matched 256-byte prefix when the reference is present.
The Count rate and uncached response are described in the VR4300
User's Manual [§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
and [§12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305).

Default #2861 uses the +48 passing window with the 2328 and 2376
taps. It runs the same full-field setup, single-load observation and
independent word check. The scoped #2451 interrupt-only visits retain
the original poll stream.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pde1.z64 2451 4
python3 -B tools/check_pi_initial_origin_edge.py --check mailbox.bin
```

[Console qualification](qualification/memory.md#pde1-second-buffer-word-visibility)

##### PSA1 second PI admission after interrupt return

**#2451 parameters 5 and 6** run the second-offer matrix in reciprocal
order. The worker retains PDT1's full 4,096-byte first transfer,
exception entry, context save, ACK and restart. The second transfer
ends at 1, 13, 14 or 32 contiguous 128-byte buffers. Every arm uses
the same warmed WR_LEN and vector PCs and checks both DMA regions,
the untouched tail, the context frame and the cache tags.

The VI compare at halfline 208 anchors the first offer. H_START stays
zero, with origin `0x1a0000` in the destination's region, raw destination
`0x1e8800`, and source offset 384 within the 512-byte PI page. Both
vertical windows and the warm and displaced handler paths run with the
nominal first gate and direct restart. In the sweep the first gate
advances six Count and the same restart branch selects 0–24 CPU clocks
of warmed padding. The one-buffer lane advances in two-clock steps.
Longer prefixes advance in four-clock steps. Additional empty-V visits
add 64 clocks of padding to each endpoint to compensate for their earlier
first interrupt and compare against the active-V second offer.

The packet retains the last-negative and first-positive VI compare
stamps, RI BANK fall and rise, both WR_LEN brackets and first vector
stamps, and the PI/MI terminal state. The decoder compares prefixes
and vertical treatments by their realized VI and RI openings. SC64
qualification scores second-vector service at the separated endpoints.
The middle displacement cuts remain observational, since the Count
brackets can admit either side of the service edge.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 psa1.z64 2451 5
python3 -B tools/check_pi_second_admission.py --check mailbox.bin
```

[Console qualification](qualification/memory.md#psa1-second-pi-admission-after-interrupt-return)

##### PFA1 first PI admission around buffer 23

**#2451 parameters 7 and 8** run the first-offer matrix in forward and
reverse order. Each visit ends after one transfer and reads 1, 21, 22,
23, 24 or 32 whole 128-byte buffers. The one-buffer arm is a short
control. A held Cause.IP2 poll and a warm normal-vector entry give
separate observations of PI publication and CPU interrupt delivery.
Both cuts acknowledge the interrupt and check the terminal PI cursors,
payload, untouched tail, cache tags and context frame.

PFA1 uses the PSA1 line-208 VI compare bracket and cart source
`0x1006c980` with 512-byte page phase 384, destination `0x1e8800`, and
WR_LEN at `0x801d624c`. Domain 1 is `40/12/07/03`. The active and empty
vertical treatments retain the PSA1 field preparation with closed
H_START, origin `0x1a0000`, and 320-wide RGBA16. A separate falling and
rising RI BANK observation precedes the VI anchor. The original and
advanced PSA1 gates are present in both cuts.

The coarse ladder varies the Count wait from −96 to +96 Count. Each
fine lane fixes that wait and inserts single CPU clocks through the
warmed PSA1 sled. Separate lanes sample the 22-buffer control, the
rise and fall of the 23-buffer delay, the onset around the 24-buffer
cut, and the later onset at 21 buffers. The launch store and its Count
stamps retain their PCs.

The guest scores the +24 and +36 plateaus, the early −12 versus +24
contrast and the late +48 versus +36 contrast separately in each
window and each observation cut. The decoder preserves each interval
and reports held/vector, active/empty and adjacent-prefix comparisons
with their recorded VI and RI overlap. Count runs at half the CPU
clock. Publication at the RCP and the CPU's recognition of an
interrupt are separate events.
[VR4300 User's Manual §§6.3.3 and 6.4.18](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pfa1.z64 2451 7
python3 -B tools/check_pi_first_admission.py --check mailbox.bin
```

[Console qualification](qualification/memory.md#pfa1-first-pi-admission-around-buffer-23)

##### PFL1 late first-offer prefixes

**#2451 parameters 9 and 10** run the late PFA1 opening in forward and
reverse order for prefixes of 1, 2, 3, 9, 10, 11, and 21 complete
128-byte buffers. Each visit ends after the first transfer. It uses
the same line-208 VI compare, RI BANK reference, working PCs, cart
source, destination, and Domain 1 settings as PFA1. The guest retains
the actual offer and completion brackets for held Cause and warm vector
observations. Payload, the untouched destination, and both framebuffer
regions are checked.

The coarse sweep includes +36, +48 and +60 Count in both vertical
treatments. The near origin at `0x1a0000` and the disjoint origin at
`0x4a0000` retain the same offset in their respective 1 MiB regions.
Video uses 320-wide RGBA16 with H_START closed. Fine cuts insert one CPU
clock at a time through the warmed PFA1 sled. The SI, SP, DP and AI
guards stay in force. RI reads are outside the measurement loop.

The decoder compares the excess over the same prefix at +36. For
neighboring prefixes it subtracts the shorter prefix's excess from the
longer prefix's excess, carrying the uncertainty from all four
observations. Both VI-relative offer and RI-relative offer overlaps are
reported. These comparisons locate the first affected prefix and later
increases in the duration to Cause or the vector.

The guest scores the clear endpoints, the appearance of the delay
at buffer 2 on both origins, and its decay at the later gates.
The +48 and +60 contrasts check the increments at buffers 3, 10 and
11. The two observation cuts are graded independently and the interior
fine steps retain their raw brackets.
[VR4300 Count and Cause](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pfl1.z64 2451 00000009
python3 -B tools/check_pi_first_late_prefix.py --check mailbox.bin
```

[Console qualification](qualification/memory.md#pfl1-late-first-offer-prefixes)

#### PIB1 PI staging boundary at fixed cartridge page count

#1599 is the small-transfer companion to #1443. It uses the same
generated Game Pak payload and domain-1 settings `40/12/07/03`.
The 120-, 128- and 136-byte reads start either at the same 512-byte
page boundary or at the same address 64 bytes before a page break.
All three reads in each set therefore visit one or two pages,
respectively. Each trio runs at a 512-byte-aligned destination and
again at destination +8. The schedule runs in both orders.

SP, DP and AI stay quiet. VI crosses a field with the vertical
window empty, then stops with H_START closed before the Count
schedule begins. The fixed, warmed worker retains three adjacent
Count stamps at the WR_LEN store and uses #1443's one-line raw
MI.PI polling loop. Each visit brackets a rising RI BANK edge
and schedules WR_LEN about 1024 Count later, leaving time for the
read to finish before the next refresh. A warmed scratch poll keeps
the preceding low BANK sample in registers. PIB1 version 2 records
the resulting bracket per visit and requires it to be at most 96
Count wide before issuing WR_LEN. The guest records PI_STATUS and
both cursors before issue, at the raw interrupt, and after the SDK callback's
ACK. Callback, posted token, and foreground receipt remain
separate from that raw interrupt. The entire payload and both
guards are checked after the transfer.

In separate 136-byte visits a single uncached LW samples either
of the destination words bracketing the aligned 128-byte crossing.
These are transfer offsets 124/128 when aligned and 116/120 at +8.
The +8 destination also repeats transfer offset 128 at its new
physical address to separate placement from transferred length.
The packet records the actual load aperture, old/new value and MI
on both sides. The decoder retains missing endpoints as censored
and keeps the unprobed IRQ visits as the timing controls.

The programming manual identifies the domain timing settings. The
patent describes a 16-doubleword PI register file. The length and
placement cross tests the CPU-visible effect of the boundary on a
retail unit.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)
and [US6239810B1 Fig. 44](https://patents.google.com/patent/US6239810B1/en)

```sh
# Send RUN 1599 and then RAW 1599 over USB.
python3 tools/check_pi_staging.py --check --rows report.bin
```

#### PBC1 CPU cartridge reads during PI DMA

**#4034** crosses a single uncached CPU cartridge `LW` with a 136-byte
cart-to-RDRAM DMA. The generated, read-only PI asset supplies distinct
CPU and DMA words. One source stays within a configured 512-byte cart
page and one crosses a page at byte 64. Both use the domain-1 tuple
`40/12/07/03` and the guarded RDRAM destination at `0x1b6800`.

The fixed, warmed worker at `0x801a8000` gates the DMA offer against
the guarded DPC origin after a rising RI BANK observation. Before
the gate, an uncached load reads one of two disjoint, guarded cartridge
words. Both primers differ from the requested word and the DMA source.
The alternate primer repeats the timed load at the same PC. VI crosses
an empty vertical field and stops. The worker records the Count and
half-phase of the offer, CPU load and dependent use. Independent visits
use a register-only sham, read MI_VERSION, read PI_STATUS or
PI_CART_ADDR, or sample the first or last RDRAM word. A separate
visit pairs a CPU cart read with a following PI_STATUS tap. The status
reports IO_BUSY, DMA_BUSY and ERROR as they appeared after the load.
An unprobed visit witnesses raw MI.PI. The decoder keeps one-sided
interrupt observations when the first MI read already sees the latch.

A parked PI, a pre-offer cart read and a post-drain cart read provide
known-order controls. The +64 probe checks DMA_BUSY and PI_ERROR
in the following status sample. The guest also checks raw interrupt
and ACK, all DMA words, the RDRAM guards and PI/VI restoration. The extended
selectors cross both orders with two guarded offer phases. The compact
Default path runs a reduced crossover with the same installed worker.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbc1-forward.z64 4034 1
python3 -B tools/scope_mailbox.py select accu64.z64 pbc1-reverse.z64 4034 2
python3 -B tools/check_pi_pbus_collision.py --check mailbox.bin
```

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### PBC1 single-clock PIO recovery

Selectors `04` and `05` restrict the PIO sweep to the first
busy-to-serviced transition of each 136-byte geometry. They
use the original read-only cartridge tags and domain tuple
`40/12/07/03`. Each PIO opening repeats the two primer words
and a register-only MI_VERSION visitor. The guest checks the
requested tag when the read is serviced and the preceding tag
with PI_ERROR when it is rejected. The page-seam and recovered
arms give separated controls. Additional graded cuts lie nine
CPU clocks either side of the calibrated recovery opening.
The grade also requires the
original payload, terminal DMA cursor and guards.

The warmed worker rounds the rising BANK bracket and lead to
a guarded DPC phase-zero epoch. Late in that lead it reads the
next 2 KiB row in the destination bank, giving DMA a closed
destination row regardless of the preceding CPU access. The
Count-half stamp and resident NOP runway set successive opening
CPU clocks without moving the tested LW. The DMA offer can
move three clocks while the visitor keeps its opening. The
parked PIO and unprobed MI.PI visits supply the reference
apertures for each geometry and offer phase.

Independent CART_ADDR, last-word, MI.PI and PI_STATUS loads
sample progress, publication, interrupt and BUSY at selected
openings. Each has its own MI_VERSION peer. The PIO tag and
sticky PI_ERROR classify the reply at the opening. The CPU
return latency measures the reply path. The separate captures
retain any overlap between the device-state and publication
apertures.
[PI status register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbc1-recovery.z64 4034 4
python3 -B tools/check_pi_pbus_collision.py mailbox.bin --check
```

#### PBC1 dependent return timing

Selectors `06` and `07` use the same worker and both primers at
early rejection, around the final competing packet, after drain and
with DMA parked. The visitor uses a fixed cart LW and a dependent OR.
The measured interval starts at the last opening Count stamp, three
CPU clocks before the LW, and ends at the first closing stamp after
the dependent use and branch delay slot. The two triplets resolve the
Count halves. This defines the CPU-clock aperture used in the grade.

Separate MI_VERSION visits use the same opening, offer phase and
overlapping RI BANK bracket. The ROM checks the absolute return and
the signed difference against this peer. It checks tag and PI_ERROR
independently, with explicit early-rejected, parked and post-drain
controls. At the transition it grades the duration for the response
observed and retains the response class. Three independent RDRAM
last-word visits bracket publication and identify the phase of the
final packet. The middle word distinguishes the two openings whose
publication times differ by three CPU clocks. Each phase selects one
exact timing expectation.

The compact Default row appends a shorter timing schedule to the
existing eight functional visits and retains the phase witness,
both geometries, both Count halves and the late and parked controls.
The original selectors `01`–`05` keep their separate grades.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbc1-return.z64 4034 6
python3 -B tools/check_pi_pbus_collision.py --check mailbox.bin
```

#### PI DMA across a Count write

PCD1 (#4073) uses the aligned 136-byte PBC1 cartridge-to-RDRAM
transfer, its `40/12/07/03` domain tuple and guarded buffer at
`0x1b6800`. After a rising RI BANK edge and a same-row prime, the
fixed worker launches the transfer at one of two DPC-derived phases.
The same slot executes either `MTC0 Count` during first-buffer
serial service or a NOP. Seeds −96, +97 and +98 relative to the
settled Count read cover all three new Count residues relative to
the old one. A separate control uses the same slot after completion.

Each launch reads one of CART_ADDR, the final destination word,
PI_STATUS or raw MI.PI. Fixed instruction budgets bound the delays
and IRQ poll. DPC CLOCK brackets the Count write and the single
read, and the packet keeps the Count triplets and Compare witnesses.
The worker restores the Count epoch after the IRQ poll. Cartridge
PIO is outside the measurement. The ROM checks the final payload,
both cursor endpoints, guard words and IRQ acknowledgement.

Default runs the reciprocal second-buffer and retirement pairs. The
extended scopes add a first-buffer cursor cut, a later NOP control,
and independent terminal cursor and data cuts. On the calibrated
SummerCart64 the ROM grades the exact tap at the physical DPC age.
Other cartridge identities retain the functional checks and the
comparison of Count writes that share the same measured aperture.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcd1.z64 4073 1
python3 -B tools/check_pi_dma_count.py --check mailbox.bin
```

[Qualification](qualification/contention.md#pcd1-pi-dma-across-a-count-write)

#### PRD1 PI short final drain across a refresh edge

**#2513** reuses [PIB1](#pib1-pi-staging-boundary-at-fixed-cartridge-page-count)'s
domain-1 timing, generated source bytes, and aligned RDRAM destination.
It crosses 128 and 136 bytes with a single cartridge page and a page
break at byte 64. VI crosses a field with the vertical window empty
and stops before launch. The compact Default schedule and the extended
schedule each visit both RI BANK polarities in both orders. Parameter 1
starts forward and parameter 2 starts in reverse.

The fixed, warmed sampler brackets two observed RI BANK transitions
before each WR_LEN store. It varies the launch lead, brackets the raw MI.PI
assertion in a single I-cache line, and then samples RI and brackets the
next observed transition. The packet retains the individual cuts and a
bracket for the target BANK transition, using the stopped NTSC
2,979-Count bank cadence. The first post-IRQ transition has its own
Count-derived ordinal, since RI can retain the old BANK value at a
refresh opportunity. One of the post-IRQ cuts may directly bracket
the target transition. Between the WR_LEN offer and raw MI the primary
visitor reads only MI and CP0 Count. At settlement, the guest checks
both terminal cursors, the interrupt ACK and every payload and guard word.

Parameters 3 and 4 reverse the order of separate final-word visitors.
Each makes one uncached LW at transfer offset 132 of the 136-byte
page-crossing arm and keeps the opening, return and value in registers.
Compare those publication apertures with the unprobed IRQ apertures.
The +1,318 Count drain age in the decoder is a reference emulator's
projected readiness. Original hardware exposes the BANK observation,
the RDRAM word and MI.PI.

Parameters 5 and 6 pair the page-crossing 128-byte and 136-byte
transfers at BANK leads 1,616, 1,640 and 1,664 Count. Both read the
same poisoned word at `+132` in separate visits. The shorter transfer
leaves it untouched and finishes before the taps. A third visit runs
136 bytes and reads the untouched guard at `+140` on the same RDRAM
row and cache line. Both lengths also run without a load to bracket
MI.PI independently. The taps include ages 1,280–1,352 in steps of
four Count, with separate early and late controls. Parameter 6 starts
in the opposite order to parameter 5.

The same installed sampler brackets the WR_LEN store, dependent LW
and later MI.PI observation. In tapped visits the first MI read takes
place after the LW, so the IRQ bracket can start before the tap. The
decoder retains each actual opening, pairs visits by lead, BANK polarity,
order and tap age, and reports the first delayed and first new samples
separately. The in-ROM grade checks phase overlap, short-transfer
completion, and the stable fast and delayed gates. The taps around the
first stall remain an onset trace. The combination of an intact guard
and a delayed read after the 128-byte transfer gives a CPU-only refresh
control. The untouched same-row word with 136 bytes tests whether the
observed stall requires reading the DMA's final word.
[Console qualification](qualification/contention.md#prd1-paired-loads-across-refresh-release)

See the [N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)
for PI domain parameters,
[the SDK's RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)
for `RI_REFRESH.BANK`, and the
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
for the half-rate Count clock.

```sh
python3 tools/scope_mailbox.py select accu64.z64 prd1.z64 2513 1
python3 tools/check_pi_refresh_drain.py --check raw.bin
python3 tools/scope_mailbox.py select accu64.z64 prd1-paired.z64 2513 5
```

##### PBI1 late PI admission across partial final buffers

**#2451 parameters 11 and 12** run the compensated-tail sweep in
forward and reverse order. Each transfer reads one full 128-byte
buffer and a final payload of 8, 16, 32, 64, 96 or 128 bytes.
A 128-byte control launches at each corresponding setting. Both
treatments use the PFL1 compare on halfline 208, the RI BANK bracket,
cart source `0x1006c980`, destination `0x1e8800` and WR_LEN at
`0x801d624c`. The second buffer starts at a cart-page boundary.
Passing V and empty V use closed H_START and the disjoint VI
origin `0x4a0000`.

Removing each halfword from the full second buffer moves the launch
later by `2 + PI_BSD_DOM1_PWD + PI_BSD_DOM1_RLS` RCP clocks. The
worker adds an even Count delay and uses the warmed branch sled
for the final odd Count and single CPU-clock steps. The result
records the actual WR_LEN bracket. Count reads immediately before
the last negative and first positive VI Cause polls supply the
tighter VI-relative comparison. The guest verifies the measured
shift against the full-tail visit and checks each same-launch
128-byte pairing.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

The normal-vector cut gives the fine sweep from +33 through
+52.5 compensated Count. Held Cause visits give independent
clear, delayed and recovery comparisons. The worker uses the
pre-offer beam value and keeps traffic within warmed CPU state
from WR_LEN until the completion cut. It checks PI/MI ownership,
both final addresses, the payload, destination guards, frame
context and the disjoint VI framebuffer.

Each visit's excess uses its own transfer length's unshifted
quiet duration. The ROM scores the quiet durations, the matched
128-byte controls, separated delay and recovery points, and the
realized launch spacing. The decoder retains the intermediate
onset samples and reports the cutoff interval admitted by their
actual VI poll brackets. The compensated partial lengths admit a
common cutoff in each vertical window on the console, with shorter
quiet transfers still completing earlier. The Default #2451
dispatch uses the compact PDV1 path.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbi1.z64 2451 0000000b
python3 -B tools/check_pi_buffer_ingress.py mailbox.bin --check
```

##### PRA1 dependent guard-load admission across refresh

**#2513 parameters d and e** keep automatic refresh enabled and VI
stopped. Each visits both BANK polarities and reverses the order of
four isolated reads. The 128-byte transfer tests its untouched +132
word, the 136-byte transfer tests its untouched +140 word, and a
parked PI visit reads each address with the same destination prime.
The copied worker keeps the PRD1 WR_LEN and dependent LW instruction
addresses. The parked arm substitutes a NOP at WR_LEN, and all four
paths run the same Count-only schedule to the guard read.

The guarded DPC origin fixes the WR_LEN residue. The closing RI BANK
stamp sets the 1,664-Count launch lead and the CPU-clock target for
the read. Two intervening BANK brackets use different poll spacing
to supplement the prior, anchor, and follow brackets. The worker
checks both Count halves at the dependent LW, and samples Cause one
clock before the opening stamp to verify that the short transfer has
already signaled completion. It retains the read and its stamps in
registers. PI completion polling and the following RI read occur
after the guard read has returned.

The ROM grades early and late fast reads and a settled delayed read
for all four arms. The short and long DMA guards share the same fast
band. The parked guard has its own fast band. The dense onset sweep
remains observational because the admissible BANK interval can span
both fast and delayed reads at one nominal target. Default **#2865**
runs the three scored targets at both BANK polarities with the same
guard, cursor, payload, and ACK checks.

```sh
python3 tools/scope_mailbox.py select accu64.z64 pra1.z64 2513 d
python3 tools/check_pi_refresh_guard.py --check mailbox.bin
```

[Console qualification](qualification/contention.md#pra1-dependent-guard-load-admission)

##### PGW1 compensated PI tail versus a dependent guard load

**#2513 parameters 0xf and 0x10** run the stopped-VI comparison
in reciprocal order. **0x11 and 0x12** keep VI enabled with closed
H_START and an empty vertical window. Automatic refresh stays
enabled in both configurations. Both BANK polarities run in both
visit orders. The first 128-byte buffer starts at the original PRA1
cart source. The same DMA offers a second buffer of 8, 16, 32, 64
or 128 bytes. A 128-byte-only DMA launches at each corresponding
setting. A parked visit leaves the PI offer slot empty.

The copied worker keeps WR_LEN at `0x801ea158` and the dependent LW
at `0x801ea184`. The guard at physical `0x1a6308` is on the same
RDRAM page as the PI destination `0x1a6200`, eight bytes past
the largest transfer. Each arm verifies the guard, payload, final
addresses and ACK. The launch gate uses the same nominal serial
compensation as PBI1. The full-tail lead is 629 Count from the RI BANK
anchor's closing stamp, with skews −64, 0, +24 and +64 Count.
The shorter tails add 1,035, 966, 828 or 552 Count for 8, 16, 32
or 64 bytes respectively. The actual launch bracket remains in
each row.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

The copied Count-only gate rounds the requested guard opening
forward by up to two Count ticks to the same DPC-relative residue
and checks the CPU half. Separate Cause-only visits replace the
LW with NOP and sample CP0 Cause until IP2 is set. The active guard
visits preserve Cause at the opening and the post-return poll.
An IRQ observed after a stalled LW may have arrived during the
load. Use the Cause-only visits to measure the completion edge
with no CPU data request. The decoder retains opening and return
intervals separately and computes signed contrasts within each
BANK, launch and opening cohort.
[VR4300 manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM scores the settled reads, the full-tail penalty in the
held refresh window, its decay on the later launch, and the
independent Cause delay relative to the early launch. PGW1 fits a
common BANK period for the guard-return contrasts. Each projected
interval must fit inside the applicable bound, 10–50 CPU clocks at
zero launch skew and −24…+22 CPU clocks at +24 Count launch skew.
The absolute load-duration checks still apply. Compact
**#2865 Default** keeps the 24 PRA1 visits and adds 72 PGW1 visits
covering 8 and 128 byte tails. **#2513/0x13** exports the same
compact PGW1 cohort on its own. Default exports the PRA1 packet on
success and the corresponding subtest packet on failure.

In the decoder's paired contrasts, `opening_shift` and `return_shift`
give tail minus short in CPU clocks on that shared BANK clock.
`period_fraction` bounds the correction to 2979 Count in units of
1/4096 Count. Compact uses one fit across both banks. Each visit and
bank in a full sweep gets its own fit. A missing fit leaves these
fields null. `tail_minus_short` compares load durations. For example,
at +24 Count skew a load that opened about 22 clocks earlier took
23 clocks longer but returned within two clocks of the control.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pgw1.z64 2513 f
python3 -B tools/check_pi_writer_guard.py --check mailbox.bin > decoded.json
```

[Console qualification](qualification/contention.md#pgw1-compensated-pi-tail-and-guard-return)

##### PGK1 compensated short-write knee

**#2513 parameters 0x14 and 0x15** run the zero-skew PGW1 fixture
with VI stopped in reciprocal order. The second buffer sends 8, 24,
32, 40, 48, 56, 64 or 128 bytes. The full-tail gate opens at 629 Count
from the BANK anchor's closing stamp, and the other tails retain PGW1's
nominal serial compensation. A 128-byte-only control accompanies each
tail at its own launch setting.

Both WR_LEN and the dependent LW retain their PGW1 addresses. The
same-page guard is at `0x1a6308`. The Expansion Pak repeats 8, 40 and
128 bytes with a guard at `0x5a6308`, preserving its offset within the
device. That arm primes `0x5a6300` after the preceding refresh hold and
well before WR_LEN. The packet retains the prime, guard, data checks,
actual openings, both BANK polarities, and independent no-load Cause
cuts for the 128-byte comparator and two-buffer transfer.

The fit uses all five BANK timing witnesses per visit to constrain a
shared line period. The return difference cancels the common phase
origin and uses the measured Count halves. The ROM scores the held
5956 and 5968 taps, where the 128-byte comparator has already signaled
Cause and its guard still waits. The two-buffer Cause remains clear at
the matched load opening. The 5984 tap retains the later comparison and
6080 checks settled durations. The held grades check the short-tail
plateau, growth through the longer tails, and the signed difference
between placements for the three repeated lengths.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pgk1.z64 2513 00000014
python3 -B tools/check_pi_guard_knee.py mailbox.bin --check
```

##### PTM1 isolated PI completion samples

**#2513 parameters 7 and 8** use the PRD1 page-crossing 128-byte
transfer, at BANK leads of 1,616, 1,640 and 1,664 Count with both BANK
polarities. They traverse the same schedule in opposite orders.
The 136-byte holdout at lead 1,616 uses separate clear and set taps.
The original PRD1 no-load and RDRAM tap profiles remain available.

**Parameters 9 and a** hold the launch at a lead of 384 Count after an
RI BANK edge. Each parameter sweeps six WR_LEN opening residues with
reciprocal traversal, using BANK 0 for 9 and BANK 1 for a. The cartridge
source starts 64 bytes before a 512-byte page boundary or at that
boundary, giving crossed-page and single-page 128-byte transfers into
the same primed RDRAM destination. The phase-zero 256-byte control
starts at the crossing address and samples only Cause.IP2.
Every read in these profiles must return before the projected next
refresh bracket opens.

**Parameters b and c** hold the transfer at 256 bytes and use only the
Cause.IP2 observer. Cartridge starts at offsets `0x000`, `0x140`,
`0x180`, and `0x1c0` within a 512-byte page put the page boundary
outside the transfer or at byte 192, 128, and 64 respectively. The
cases use the same PI domain, guarded payload, destination prime, and
384-Count RI lead. Both orders check matched launch and refresh
brackets for the four sources at each of launch residues 0, 1, and 2.
The 128-byte position places the cartridge boundary at the PI's
buffer boundary.

The copied sampler uses the quiet DPC Count origin to select the WR_LEN
opening residue and retains the RI edges that bracket the launch and
following refresh. It verifies the realized residue from the Count
stamps before the store. After WR_LEN, a coarse Count wait leads into a
straight-line NOP runway. The runway selects the exact CPU-clock
opening for one MI_INTR, PI_STATUS or Cause read at the same
instruction address. The CPU keeps exception delivery disabled
with MI.PI unmasked and retains the opening and return in registers.
Terminal status, the cursors, payload, guard, and ACK are checked
after the isolated read. Every three-port comparison requires a
common RI-relative launch and refresh window.

The ROM grades the clear or set result for each tap at its measured
opening. At the fixed launch residue, the first set cuts for 128 bytes
are 2,492 CPU clocks for PI_STATUS, 2,499 for MI_INTR and 2,511 for
Cause.IP2. These offsets run from the pre-WR_LEN opening stamp to the
stamp immediately before the read. Each port's return stamp has its
own aperture. The offsets order CPU-visible observations of the three
registers at this launch phase. PI retirement and the internal
sampling point remain separate questions. See the VR4300 manual
[Count and Cause registers](https://hack64.net/docs/VR43XX.pdf#page=164).

Default **#2862** samples the same three edges and their clear and set
controls at lead 1,664 on both BANK polarities. At the 384-Count lead it
also visits the adjacent clear and set openings for both page placements
and all six launch residues, plus the phase-zero 256-byte Cause cut.
It then checks adjacent Cause openings for the four 256-byte source
offsets at residues 0, 1, and 2.

```sh
python3 tools/scope_mailbox.py select accu64.z64 ptm1.z64 2513 7
python3 tools/check_pi_terminal_sample.py --check mailbox.bin
python3 tools/scope_mailbox.py select accu64.z64 ptm1-phase.z64 2513 9
python3 tools/check_pi_terminal_sample.py --check --summary phase-mailbox.bin
python3 tools/scope_mailbox.py select accu64.z64 ptm1-buffer.z64 2513 b
```

[Console qualification](qualification/contention.md#ptm1-isolated-pi-completion-samples)

##### MIE1 MI interrupt samples with independent source controls

**#4095–#4097** use the warmed PTM1 sampler to move one
isolated register load through a completion edge in single
CPU-clock steps. Each visit uses one observer at the fixed
load PC. The offer phase is selected from the quiet DPC
Count origin. RI BANK brackets constrain the offer and show
that the sample closes before the next refresh opportunity.
Both Count half witnesses are retained.

**#4095** launches PTM1's 128-byte crossed-page PI DMA.
Separate visits read PI_STATUS, MI_INTR or MI_VERSION.
The PI_STATUS and MI_INTR visits independently locate their
last clear and first set openings. The MI_VERSION visit runs
against the same DMA and checks the stable local reply.

**#4096** uses the same PI completion and compares one
MI_INTR or MI_VERSION load followed by either an independent
instruction or an immediate consumer. The independent
span is 14 / 14 / 13 clocks by issue residue, counting the
opening and closing positions. Immediate use adds a clock
to either port. The ROM grades the absolute spans and both
matched differences separately from the interrupt cut.

**#4097** launches an RSP NOP sled that ends with BREAK
and has interrupt-on-break enabled. SP_STATUS supplies the
separate HALT/BROKE reference. A matched visit samples
MI_INTR for the SP pending bit, and another reads MI_VERSION.
The program uses no SP data memory or general-purpose registers.
The fixture checks the stopped PC and final pending state,
acknowledges the interrupt, and restores SP and video state.

The first set MI_INTR opening comes seven or eight clocks
after the corresponding source-status opening in these
fixtures. Each difference is between two CPU-visible read
apertures. The raw data bounds the sampled outcomes without
resolving the edge at any internal bus pin.
[VR4300 User's Manual §12.6.8](https://hack64.net/docs/VR43XX.pdf#page=317) ·
[§4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

Default keeps the clear and set neighbors at all six offer
phases. Selectors 1 and 2 visit the wider sweep in reciprocal
orders. Every visit keeps interrupt traps off and the
source's MI mask fixed. The PI payload and guards and the
final device pending and clear state are checked.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mie1.z64 4095 1
python3 -B tools/check_pi_mi_intr_edge.py --check --summary forward/mailbox.bin
```

[Original-console qualification](qualification/contention.md#mie1-mi-interrupt-sample-edges)

##### PTB1 PI completion after a destination-row prime

**#2864** keeps PTM1's page-crossing 128-byte source, physical
destination `0x1a6200`, PI domain and quiet NTSC setup. It gates the
same WR_LEN PC at the same DPC-relative phase using a 1,664-Count
RI BANK lead. Both BANK polarities are retained. A separately selected
visit makes one late uncached LW from guard word `0x1a62dc` in the
destination's 2 KiB row or from `0x1a72dc`. The addresses share their
low 12 bits and are 4 KiB apart, as in PBD1's row comparison. The
sham uses a register operation at the same PC.

The sampler patches the prime outside PTM1's launch and observation
bodies. It keeps the prime's Count stamps and word in registers through
the selected PI_STATUS, raw MI_INTR or Cause.IP2 observation. The intervening
work is the register-only Count gate and the PI offer. The sampler
establishes the quiet DPC reference and RI anchor before the prime. The
ROM checks the prime's word and bracket, the launch residue, the terminal
payload and guards, both cursors and ACK.

Each visit grades the sampled clear or set state at its actual opening.
The last clear and first positive for all three primes must share an RI
and launch cohort. Default checks the two sides of both observed edges
for each port and BANK polarity. Parameters 1 and 2 survey the dense
one-CPU-clock aperture with opposite starting orders.

```sh
python3 tools/scope_mailbox.py select accu64.z64 ptb1.z64 2864 1
python3 tools/check_pi_terminal_bank_prime.py --check mailbox.bin
```

[Console qualification](qualification/contention.md#ptb1-pi-terminal-destination-prime)

#### PBD1 PI setup, full-buffer service and final drain

**#2453** starts every isolated transfer at the same 512-byte-aligned
address in the generated Game Pak payload and at physical RDRAM
`0x1e8800`. It sweeps 128, 136, 160, 192, 224, 248, 256, 384, 512,
1,024, 1,168, 2,048 and 4,096 bytes in reciprocal order. VI settles
across an empty field and stops. SP, DP, AI and SI are idle.

The fixed, prefilled worker uses the same dependent uncached LW to
prime physical `0x1e8ff0` (the first destination 2 KiB page) or
`0x1e7ff0` (the preceding page). A Count phase gate follows the prime.
The worker retains the prime and WR_LEN brackets, both endpoint RI
snapshots and the last-clear and first-set Cause.IP2 interval, with
CPU interrupt delivery held and MI_MASK selecting PI only. After
completion, the SDK must deliver exactly one callback after its ACK.
Each visit checks both terminal cursors, the reply and untouched words.

Default runs the complete length and prime matrix with four quiet
Cause-only polls per cell across the two orders. The ROM grades the
earliest valid brackets and within-page length differences. `RUN 2453 00000001` adds reciprocal one-shot Cause
visits around the measured completion of that length and prime
cell. Separate visits sample one public CART_ADDR or DRAM_ADDR for
160 and 1,168 bytes around launch, the first 128-byte boundary and
the final drain. Each retains its actual opening and return. RI is
sampled outside DMA and its endpoint bank bit does not count refresh
events. The signed decoder retains the observed spread, including
one-shot endpoints that disagree across independent launches.

The domain fields follow the programming manual. The 128-byte
boundary is motivated by the 16 × 64-bit file in the PI description.
The decoder subtracts the C3 measured wire basis of 23 RCP clocks per
halfword and retains signed residuals in eighths of Count. The CPU
brackets include the device timing, with Count running at half the
processor clock.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[US6239810B1 Fig. 44](https://patents.google.com/patent/US6239810B1/en) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbd1.z64 2453 1
python3 -B tools/scope_mailbox.py extract mailbox.bin pbd1.bin --rom pbd1.z64
python3 -B tools/check_pi_buffer_drain.py --json pbd1.bin
```

`RAW 2453` exports the last native guest packet over USB.
[Original-console qualification](qualification/memory.md#pbd1-pi-setup-full-buffer-service-and-final-drain).

#### PCS1 PI cartridge page separation

**#2463** reuses PBD1's warmed WR_LEN and Cause.IP2 sampler, fixed
physical destination `0x1e8800`, and same-page primer `0x1e8ff0`.
The generated Game Pak source starts at offset `0`, `0x80`, or
`0x180` inside the same aligned 512-byte cartridge page. It transfers
128, 256, 512, 1,168, and 4,096 bytes. The 128-byte `0x180` arm ends at
the first page boundary. At 512 and 4,096 bytes the two shifted
sources touch equal numbers of pages and reach the first boundary
at different points in the transfer.

The copied worker warms its instructions, brackets a rising RI bank
edge, and waits for a fixed opening before the final uncached RDRAM
prime. The original PBD1 phase gate and offer bracket follow at
their original PCs. VI is stopped after an empty field. The other
RCP devices are quiet, and interrupts stay held through the last-clear
and first-set Cause observations. Domain 1 remains
`LAT/PWD/PGS/RLS = 40/12/07/03` in hex. Each visit checks the source's
generated bytes, guard space, terminal cursors and exactly one PI ACK.

The Default profile runs 36 visits in reciprocal order. It covers all
lengths at the quiet opening and repeats the 4,096-byte comparison near
the next RI edge. Parameter 1 runs 222 visits, adding a third opening,
two quiet repeats per order and separate single CART_ADDR reads before,
at, and after the first page boundary. The ROM grades absolute IRQ
brackets and signed within-length differences at intersecting
edge-relative openings. It grades the cursor brackets separately.
Raw repeats and endpoint RI bits remain in the packet. An endpoint
bit cannot count the refresh grants that occurred during the transfer.

The configured cartridge page is independent of the PI's internal
buffer depth. Count runs at half the CPU clock. The page contrast
and CPU-observed cursor brackets are calibrated on the console.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[PI buffer, US6239810B1 Fig. 44](https://patents.google.com/patent/US6239810B1/en) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pcs1.z64 2463 1
python3 -B tools/check_pi_cart_pages.py cold-a/mailbox.bin cold-b/mailbox.bin
```

`RAW 2463` exports the native guest packet over USB.
[Original-console qualification](qualification/memory.md#pcs1-pi-cartridge-page-separation).

##### Repeated cartridge page opens

PCS1 parameter 2 holds the generated cartridge source and RDRAM
destination fixed and transfers 2,048 bytes, one destination row.
Domain 1 PGS selects 512-, 256-, or 128-byte cartridge pages while
LAT, PWD, and RLS stay at `40/12/03` in hex. The fixture restores
PGS after each visit and the inherited domain settings on cleanup.
The 128-byte transfer fits in one page at every setting. The 4,096-byte
matrix repeats the page-size comparison across two destination rows.
At stock PGS, 512- and 1,024-byte same-row transfers support a
within-row projection. Both long lengths also have a preceding-row
primer control.

The standard refresh guard brackets a rising RI BANK edge and pauses
refresh for the transfer. VI is stopped after an empty field. The
fixed PBD1 WR_LEN and held Cause.IP2 observation use a DPC-relative
Count phase. Four offsets stagger the Cause polls after the same
offer. Refresh resumes before interrupt acknowledgment and payload
verification. The ROM checks the individual Cause brackets, the
matched opening interval, domain readback and restoration, both DMA
cursors, the payload, guards, and the PI callback.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ppr1.z64 2463 2
python3 -B tools/check_pi_page_reopen.py --check --json mailbox.bin
```

[Original-console qualification](qualification/memory.md#ppr1-repeated-cartridge-page-opens).

#### PBV1 PI buffer service across video modes

**#2478** runs one held PI transfer at a time from the shared PCS1 source
`0x1006c800` to RDRAM `0x1e8800`, with a same-page uncached prime at
`0x1e8ff0` and domain-1 fields `40/12/07/03`. The build pins the existing
shared DragonFS and keeps the aligned source bytes fixed across overlays.
Each visit checks the payload, destination sentinels, terminal PI addresses,
raw PI pending state, and exactly one acknowledged interrupt.

The four modes are stopped VI, running VI with empty V_START and closed
H_START, running VI with V_START passing and H_START closed, and normal
NTSC RGBA16 scanout at `0x4a4400` in the Expansion Pak. Running modes settle
through an empty field before applying the tested window. The copied sampler
brackets VI_CURRENT 190→192, or a rising RI BANK edge when stopped, before
the common prime and WR_LEN. Running programmed waits are +224/+1,408
Count. Stopped waits are +512/+2,880 Count from its own anchor. The packet
keeps the actual issue interval, beam echoes and initial/final RI state.
Only COP0 Count and Cause are polled between the offer bracket and
completion in the held arms. The CPU observes PI through the sole enabled
MI interrupt source while kernel delivery is held. SP, DP, AI and SI are
quiet.

Parameter 1 runs 128 reciprocal visits. It measures 128, 512, 1,168 and
4,096 bytes at both launch phases, then observes CART_ADDR or DRAM_ADDR
once per independent 4,096-byte visit at each of four early cuts. Cursor
visits keep their own return and completion brackets. The stopped bands
use their own RI-relative opening. Signed comparisons among running
modes require intersecting VI-relative WR_LEN brackets. Default uses
one 4,096-byte visit per mode at the later phase.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VI horizontal and vertical window fields](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2478 00000001, then RAW 2478
python3 -B tools/scope_mailbox.py select accu64.z64 pbv1.z64 2478 1
python3 -B tools/check_pi_buffer_video.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/memory.md#pbv1-pi-buffer-service-across-video-modes).

#### PVP1 PI buffer prefix across visible scanout

**#2506** reuses PBV1's Domain 1 configuration, page-aligned source
`0x1006c800`, destination `0x1e8800`, same-page primer `0x1e8ff0`, and
independent VI origin `0x4a4400`. The test leaves refresh enabled and
keeps other RCP clients quiet. The two running VI modes share the
line-192 gate and the +224 and +1408 programmed launch ages. The
visible arm opens H_START. The closed arm keeps H_START zero with
the same vertical window and pixel type.

The no-tap arms use the same warmed WR_LEN and held Cause.IP2 loop
as PBV1. Aligned lengths of 1024, 1536, 2048, 2560 and 3072 bytes join the
original 128, 512, 1168 and 4096-byte controls. The separate 4096-byte
observer arms issue one CART_ADDR load at each selected age, then
return to the held Cause loop. Each transfer checks the full payload,
guards, final PI cursors, interrupt acknowledgement and scanout data.
The prefix timings include the terminal drain for their programmed
length. The CART_ADDR cuts follow progress within an uninterrupted
4096-byte transfer.

Default checks 2048 and 3072 bytes at the early opening in both VI
modes. This pair covers the quiet prefix and the first longer prefix
with a resolved scanout delay in the scout.

Parameters 1 and 2 run both launch phases and both reciprocal orders,
starting in opposite directions. The packet retains Count triples,
VI transition and final beam brackets, RI snapshots, cursor apertures
and actual held interrupt brackets. The decoder compares visible and
closed IRQ brackets at their matching launch. It also reports changes
between neighboring prefixes and compares each tap against the no-tap
control. A progress comparison has its own cursor-read aperture.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[PI registers and interrupt](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2506 00000001, then RAW 2506
python3 -B tools/scope_mailbox.py select accu64.z64 pvp1.z64 2506 1
python3 -B tools/check_pi_buffer_visible_prefix.py --json cold-a/mailbox.bin cold-b/mailbox.bin
```

[Original-console qualification](qualification/memory.md#pvp1-pi-buffer-prefix-across-visible-scanout).

#### PBP1 PI_STATUS polling during bulk cartridge transfers

**#2499** keeps the PCS1 rising RI BANK gate, warmed WR_LEN instruction
and same-page RDRAM prime. It uses cartridge address `0x10100000`, the
start of Accu64's existing overlay bundle, and destination `0x480000`.
The CPU reads the source directly into a separate reference area before
the scheduled transfers. The test checks every destination word and
both guards after each transfer. Domain 1 is `40/12/07/03`, VI is
stopped, SP/DP/AI/SI are quiet, refresh stays enabled and CPU interrupt
delivery is masked.

The control samples CP0 Cause.IP2 using the PI interrupt as its
completion witness. The other arms use exactly one PI_STATUS load and
test DMA_BUSY in warmed 32- and 128-instruction loops. A separate Cause
sample follows the first clear status. The loops keep both endpoint
brackets, the poll count and status in CPU registers until the timed
window has closed. The capture also preserves PI and MI status, terminal
cursors, initial and final RI values, and ACK and payload checks.

Default uses 4 and 32 KiB at the first anchor age in one pass.
Parameters 1 and 2 add 128 KiB and the second anchor age. They visit
the full matrix twice in reciprocal order and start in opposite orders. The
decoder reports signed completion intervals only for comparisons at
intersecting BANK-relative WR_LEN brackets and the same issue phase
and starting RI value. The observation window includes the time to the
next poll, so the signed interval is divided by the number of 128-byte
buffers with its uncertainty retained.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[PI status and domain registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2499 00000001, then RAW 2499
python3 -B tools/scope_mailbox.py select accu64.z64 pbp1.z64 2499 1
python3 -B tools/check_pi_bulk_status_poll.py --rom pbp1.z64 cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/memory.md#pbp1-pi_status-polling-during-bulk-cartridge-transfers).

#### PBR1 PI bulk register-read cadence

**#2505** reuses PBP1's quiet NTSC setup, Domain 1 timing, rising RI BANK
gate at age 512, and same-page RDRAM prime. It reads an aligned cartridge
range at `0x10100000` into Expansion Pak address `0x480000`. Every arm
lets the PI interrupt remain pending until the held CP0 Cause.IP2 bracket
has closed. It verifies raw PI and MI, both terminal cursors, the ACK,
every destination word, and both guards.

The warmed poll has one fixed slot for a discarded `LW` of PI_STATUS,
PI_BSD_DOM1_LAT, or MI_INTR. The reference executes a NOP at that PC.
The backedge runs 32 or 34 instruction slots, with register return time
included in the actual cadence. The same Cause and Count instructions run
in every arm. The packet retains the final two slot apertures, both Cause
values, and the poll count. Register contents from the timed `LW` are
discarded. No sample stores execute until the terminal Cause observation.

Default runs both quartets at 8 KiB, crossing the zero padding into the
overlay bundle. Parameters 1 and 2 run both cadences at 128 KiB in
reciprocal order, starting in opposite directions. The decoder uses intersecting
BANK-relative launch brackets and matching RI and issue phase for signed
comparisons. Count deltas include the observation uncertainty. Actual
read-return cadence and port response phase can differ between arms.

[PI register and interrupt definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 User's Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2505 00000001, then RAW 2505
python3 -B tools/scope_mailbox.py select accu64.z64 pbr1.z64 2505 1
python3 -B tools/check_pi_bulk_return_cadence.py --rom pbr1.z64 cold-a/mailbox.bin
```

[Original-console qualification](qualification/memory.md#pbr1-pi-bulk-register-read-cadence).

#### PEP1 PI and MI register reads at a matched period

**#2507** reuses PBR1's aligned cartridge source `0x10100000`,
Expansion Pak destination `0x480000`, Domain 1 timing, same-page
prime, and rising RI BANK gate at age 512. VI is stopped and the
other DMA clients are quiet. All arms terminate on held CP0 Cause.IP2
and verify the PI interrupt, acknowledgement, terminal cursors,
payload, and guards.

The fixed PI_STATUS visitor executes the original 32-slot PBR1 loop.
The MI_INTR visitors execute 42, 44, or 46 slots around the same
read and Cause PCs. Twelve extra slots correspond to six CP0 Count
ticks before any phase-dependent register return cost. The second
44-slot visitor moves the Count/LW/Count bracket two slots earlier
and removes those slots from the backedge pad. All paths are warmed
before the RI anchor. The packet retains the pre-entry stamp, final
two read apertures, exact iteration count, and both Cause samples.

Default checks the 8 KiB Cause, PI_STATUS, and two 44-slot MI_INTR
arms. Parameters 1 and 2 run the six 128 KiB arms twice, starting in
opposite reciprocal orders. The decoder reports each signed
completion against Cause-only and also compares the MI arms against
PI_STATUS at intersecting launch brackets. The per-train measured
period describes actual register return cost in addition to the
programmed slot count.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[PI and MI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2507 00000001, then RAW 2507
python3 -B tools/scope_mailbox.py select accu64.z64 pep1.z64 2507 1
python3 -B tools/check_pi_mi_equal_period.py --rom pep1.z64 cold-a/mailbox.bin
```

[Original-console qualification](qualification/memory.md#pep1-pi-and-mi-register-reads-at-a-matched-period).

#### PDS1 single read at the first PI buffer drain

**#2683** uses PBR1's Domain 1 timing, cartridge address
`0x10100000`, and Expansion Pak destination
`0x480000`. Its aligned 256-byte transfer leaves the
first 128-byte buffer drain inside a continuing transfer. VI is
stopped. A fixed same-page RDRAM read follows the rising RI BANK
setup and precedes the Count phase gate.

The hot worker uses one warmed CPU LW of PI_STATUS, PI_DOM1_LAT,
VI_CURRENT, or MI_VERSION or executes a NOP in that slot. Idle
visits use the same launch and read layout with WR_LEN suppressed.
The programmed padding advances one CPU clock per dense step.
Count pairs recover the actual opening and response duration.
Parked PI_STATUS reads identify one bus phase origin relative to Count.
The launch gate uses that reference to select the same physical phase
before each visit. The live reads and the other ports are scored against
the reference, which the final parked reads independently confirm.
A separate RAM visit substitutes one uncached destination-word
read. Its bracket contributes to publication coverage and stays
outside the register-latency comparisons. The dense profiles also
include paired visits with one RAM tap after the register response
bracket. The decoder retains the actual RAM cut in each arm so a
late return can be distinguished from a change at a common cut.

The active visits poll Cause.IP2 at a later fixed Count gate with
CPU interrupt delivery held. The packet keeps the last negative
and first positive brackets, launch stamps, RI, raw device states,
ACK, and the complete payload and guard checks. Only cached instructions and CP0 observations run between the
single read and the completion bracket.
The brackets locate CPU issue, CPU-visible return and the
completion witness. The response includes any interconnect wait
before the dependent use.

Default samples early, middle and late phases. Parameters 1 and
2 run the dense sweep in opposite visit orders. Parameter 3
surveys a broader region in coarser steps.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 User’s Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pds1.z64 2683 1
python3 -B tools/check_pi_single_drain.py --rom pds1.z64 --check mailbox.bin
```

#### PDS2 PI drain length and pulse width

**#2683 parameters 4 and 5** reuse the PDS1 launch, priming read,
register tap and dependent-use instruction addresses. The 256-byte
control crosses a 128-byte continuing drain at Domain 1 PWD `0x12`.
The paired 256-byte arm changes PWD to `0x13`, one extra PI clock
per halfword. The 128-, 64- and 32-byte arms drain their terminal
buffers at the original setting. The decoder identifies the total
transfer length, first drain length and actual pulse register
separately.

Each dense opening uses independent active and idle reads of
PI_STATUS, VI_CURRENT and MI_VERSION, one active NOP visit and one
active CP0 Cause visit. A fixed late poll retains IRQ visibility
after each single tap. A separate dry visit opens the Cause loop
earlier and brackets completion with a clear and a pending sample.
All active visits check data, surrounding guards, terminal cursors
and acknowledgement. The PI mask admits only PI and CPU interrupt
delivery is held during the timed window.

The game-visible reply check compares the live-minus-idle extension
at each opening. The terminal profiles and original-speed quiet
control score completion timing. The slower 256-byte profile retains
its full-transfer IRQ bracket as an observation because both early
and late apertures occurred with matching launch and RI controls.

Parameters 4 and 5 run opposite visit orders. Parameter 6 surveys
a wider aperture with the PI_STATUS pair and independent Cause tap.
The Default row and parameters 1–3 retain the PDS1 workload.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pds2.z64 2683 4
python3 -B tools/check_pi_single_drain.py --rom pds2.z64 --check --json mailbox.bin
```

##### PDC1 independent PI completion cuts

**#2683 parameters 7 and 8** visit the 256-byte continuing PWD `0x12`
transfer in opposite orders. Each opening from 2,328 through 2,348
CPU clocks runs an active NOP, MI_VERSION, PI_STATUS, and VI_CURRENT
arm. The common PDS2 cartridge source, destination, prime, WR_LEN PC,
register tap PC, parked PI_STATUS phase calibration and rising RI BANK
gate carry over. Each arm begins at the same verified launch half.

The worker takes one Cause.IP2 sample at a deadline from the WR_LEN
opening, stepping one CPU clock per visit from 4,630 through 4,641.
It uses the read's closing Count half to enter the deadline gate at
a consistent half. Four Count stamps around the Cause read recover
the actual sample opening. The worker then waits for terminal PI
completion and acknowledges it after validating the cursors. The
guest grades each independent Cause bit, the read clocks, the launch
bracket and the payload and guard words. [VR4300 Count and Cause registers](https://hack64.net/docs/VR43XX.pdf#page=164)

Parameter 9 uses the standard short refresh guard and retains seven
openings in both orders with VI stopped. The decoder reports the
read cost against its parked timing, the last clear and first set
Cause cuts, and the signed completion shift from the NOP arm.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdc1.z64 2683 7
python3 -B tools/check_pi_command_cut.py --check --json mailbox.bin
```

[Original-console qualification](qualification/memory.md#pdc1-independent-pi-completion-cuts).

##### PDC1 register destinations during PI drain

Parameters `A` and `B` repeat the continuing 256-byte transfer in
opposite traversal orders. The read at each opening from 2,330 through
2,342 selects NOP, MI_VERSION, PI_STATUS, stopped VI_CURRENT, halted
SP_STATUS, or parked DPC_CLOCK. Separate idle visits use the same read
PC and leave out the PI offer. The guest independently grades each idle
reply and each active-minus-idle reply within the matched launch phase.
Independent Cause samples at 4,630 through 4,641 distinguish extra read
clocks from displacement of the PI interrupt. The shared worker and
payload, terminal cursor and ACK checks carry over from PDC1.

Default retains the 44 PDS1 visits and the 72 PDC1 register visits at
2,328, 2,333, 2,336 and 2,339. Each destination has a parked read
and two independent Cause visits bracketing the expected transition.
The PDS1 version 4 packet carries the compact register and RAM cuts
after its original rows.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdc1.z64 2683 a
python3 -B tools/check_pi_command_cut.py --check --json mailbox.bin
python3 -B tools/check_pi_single_drain.py --check --json default-mailbox.bin
```

[Original-console qualification](qualification/memory.md#pdc1-register-destinations-during-pi-drain).

##### PDC1 reciprocal PI and RAM access

Parameters `C` and `D` visit NOP, KSEG1, clean KSEG0 miss and hot
KSEG0 hit in forward and reverse order. The three loads use the
same word at physical `0x640400`, on a different RDRAM chip from
the PI destination at `0x480000`. The warm-up reads the word before
the rising RI BANK gate. A cache invalidate then selects the cold
treatments. Indexed data-cache tags taken before the gate and after
terminal observation check the specified residency. The existing
same-page PI prime, quiet VI, WR_LEN phase, read PC and Cause PC
are retained. [N64 RDRAM organization](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Intro_to_the_N64.pdf#page=35) ·
[VR4300 User's Manual §4.6.6](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[§12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

Each opening from +2320 through +2342 CPU clocks uses a parked
read and separately launched last-clear and first-set Cause cuts.
Count stamps verify the CPU opening, response and actual Cause
deadline, and the ROM checks the matched RI age, read word, payload
and guards, terminal cursors and ACK. Both RAM bus accesses first
delay PI at +2322, with a +2-clock Cause shift and unchanged read
time. Across +2322 through +2338 the identical Cause shifts range
from +2 to +17 clocks. At +2339 Cause returns to the NOP deadline
and the dependent reads first take longer, by 27 clocks in each
bus-access arm. The hot hit has no effect on PI and takes four clocks
whether PI is parked or active.

Default adds 96 RAM samples at eight representative openings. The
nested PDC1 version 3 packet keeps the existing 72 register samples
and stores the RAM tags and cuts separately from their register
controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdc-ram.z64 2683 0c
python3 -B tools/check_pi_command_cut.py --check --json mailbox.bin
```

#### SMD1 SP-memory replies during a PI drain

**#4137** compares halted RSP DMEM and IMEM reads with SP_STATUS,
stopped VI_V_INTR and MI_VERSION at the same warmed CPU load and
dependent-use PCs. PI transfers 8, 120 or 128 tagged bytes from one
aligned cartridge page to the same RDRAM buffer. Each length fits in
the first PI buffer. Parked counterparts suppress WR_LEN and retain
the launch phase and read PC. All visits use the parked PI_STATUS
phase calibration, a rising RI BANK bracket with a same-page prime,
and stopped video after an empty field.

The first tag is visible to the separate RAM read at CPU openings
269, 2201 and 2339, measured from the WR_LEN opening stamp. At those
openings the RAM response takes 46, 61 and 63 clocks respectively.
Both SP memories add three, three and two clocks at openings
11 through 9 clocks before the first tag. They add five, three,
three and two clocks starting at the first-tag opening. SP_STATUS
and VI_V_INTR share the latter cluster and also add three clocks
at each of the five preceding openings. MI_VERSION keeps its
parked timing across these windows. The parked memory replies
take 31 or 32 clocks through this dependent-use bracket.

Separate first-word and last-word reads check publication and RAM
return, including the previous canary. Another visit replaces the
load with a CP0 Cause sample. The first sampled PI interrupt is at
293, 2246 and 2385 CPU clocks for the three lengths. NOP visits
provide the matched no-read control. Terminal PI cursors, tagged
payload, guards, interrupt and ACK are checked independently of
the CPU reply. These public observations leave the internal bus
grant and arbitration interval unresolved.

Default samples both reply clusters and the publication and
interrupt edges. Parameters 1/2, 3/4 and 5/6 select the three
lengths in reciprocal order, stepping one CPU clock per visit
at the measured drain.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 smd1.z64 4137 5
python3 -B tools/check_sp_memory_reply.py mailbox.bin --check
```

#### PSR1 CPU read recovery after a PI terminal write

**#4138** uses SMD1's fixed Game Pak page, destination and dependent
`LW` sampler. It transfers 8 through 64 bytes in steps of eight, plus
a full 128-byte terminal buffer. Each visit uses one address or samples
Cause in place of `LW`. The sampler warms the whole copied worker and its
stack before the RI BANK bracket. It primes a base-RAM control page,
then the destination page, and retains both returned canaries. The
parked PI_STATUS calibration lands WR_LEN at two distinct residues
relative to the CPU/RCP phase. The triplet around WR_LEN and the paired
Count stamps around the load and its dependent use recover the CPU
halves. Matched visits check timing at the same RI setting and a
common BANK age bracket.

Let `C = 268 + 138 * (bytes / 8 - 1)` CPU clocks from the WR_LEN stamp.
The first and last words both change from a canary to their tags at
opening `C + 1` for launch residue 0 and `C` for residue 2. The table
lists independent dependent-use close floors and the first pending PI
Cause at offsets from `C`. Residue 0 precedes residue 2 in each pair.

| Bytes | Dependent-use close floor | First pending PI Cause |
| ---: | --- | --- |
| 8 | 47 / 47 | 25 / 24 |
| 16 | 47 / 47 | 26 / 26 |
| 24 | 47 / 47 | 28 / 27 |
| 32 | 47 / 47 | 29 / 29 |
| 40 | 47 / 47 | 31 / 30 |
| 48 | 49 / 48 | 32 / 32 |
| 56 | 50 / 50 | 34 / 33 |
| 64 | 52 / 51 | 35 / 35 |
| 128 | 64 / 63 | 47 / 47 |

The same floor holds for the unrelated primed word on the destination
page and the primed word on the base-RAM device. From the first tag
onward, the duration is the later of the floor minus the opening
offset and the phase-specific idle duration. VI_V_INTR has a separate
length-invariant stretch at each launch residue. The paired primes
control the read state on both RAM devices. The measurement resolves
the CPU-visible return floor and leaves the point of internal RI
acceptance open. The half-rate Count reference follows the
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164).

Default checks publication, the stalled and idle returns, the VI
marker and both sides of the Cause edge for every width and residue.
The ROM also checks the terminal cursors, interrupt, ACK, payload and
guards. Parameters `1` through `9` sweep each width at one-clock
spacing. Add `10` hexadecimal to reverse all visits, or choose `10`
hexadecimal to reverse Default.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 psr1.z64 4138 6
python3 -B tools/check_pi_short_read_recovery.py mailbox.bin --check
```

#### PRW1 idle cartridge ROM data loads

**#2509** times a CPU `LW` at `0xb0000004` from a fixed cached RDRAM
instruction address. It uses the cartridge's inherited PI settings
with the other DMA engines idle and VI stopped after an empty field.
The sampler leaves its operands and Count stamps in registers until
the measured interval has closed. The shared scratch installer and
the sampler's I-cache warming loop cover the entire copied body.
After warming, the sampler brackets a rising RI BANK edge and waits
384 Count from the upper stamp before the setup for the timed access.
This places the access away from the next refresh opening. The sampler
touches neither RI nor the stack from the final gate through the late
stamp. Packet version 2 records the BANK bracket for every visit.

Six arms use the same opening and two closing PCs. The NOP sham keeps
the register data path. The single-load arms consume the word either
immediately or after the first closing stamp. The two-load arms issue
a second independent `LW` in the next slot, at `0xb0000008` or
`0xb0000204`. The latter crosses the configured SC64 512-byte PI page
boundary. The last arm reads `PI_STATUS` before the phase gate and
records that read's independent Count bracket.

Default runs both reciprocal orders over all six opening phases.
Parameter 1 runs the same visits in reverse-first order. A Count
triplet recovers the CPU half at the opening and is used with Count
modulo three to pair the visits. The raw packet keeps the inherited
and final domain tuples, observed device state, data witnesses and both
Count closes. The decoder pairs early and late signed deltas at the
same CPU opening phase and visit. It can check both returned cartridge
words against the exact ROM. The brackets describe CPU-visible time
through each stamp. The independent opcode-fetch control is
[CPW1 (#2471)](memory-map.md#posted-sp-words-from-cached-and-cartridge-opcode-issuers).
The ROM checks every sham at its CPU half phase and grades the single
load and same-page return brackets for SC64 firmware `00020014`,
revision 2, with Domain 1 `40/12/07/03`. The new-page pair's timing is
observational because it varies at matched openings. Every visitor
checks the returned words and dependent register result.

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 prw1.z64 2509 1
python3 -B tools/check_pi_rom_word.py --rom prw1.z64 mailbox.bin
```

[Original-console qualification](qualification/memory.md#prw1-idle-cartridge-rom-data-loads).

#### PST1 Domain 1 word reads from RDRAM and halted SP IMEM

**#2509 parameters 2 and 3** run reciprocal orders of a one-word
CPU read from `0xb0000000`. A shared warm cached gate calls the same
32-byte body at `0x801ea300` or `0xa4001800`. The latter address
holds CPU instructions in halted SP IMEM. The load occupies offset
`+8` and its dependent XOR occupies `+0xc`. A matched NOP replaces
only the load. One cached I-cache line holds the entire body.

The programmed tuples hold RLS at 3 and sweep LAT and PWD separately
from `40/12` to `ff/ff`, including `41/12` and `40/13`.
The combined slow tuple runs at PGS 7 and 15. Stock and the slow PGS 15
tuple also get an unchanged RLS store in the instruction immediately
before the load or NOP. All other programming happens before warming
and drains through a timing-register readback.
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

The gate uses the DPC-calibrated origin and brackets a rising RI BANK
edge after warming. It checks six realized CPU phases and matches
the BANK aperture within each pair. The Count triplets in cached
code give exact CPU clocks around the call. The body records raw
Count before its two patchable slots and after the consumer. The
load-minus-NOP contrast includes the CPU-visible stall through the
dependent successor. Both sites keep SP DMA idle and VI stopped.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[VR4300 User's Manual §12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

The ROM keeps the payload, restored Domain 1 and Domain 2 settings,
restored IMEM, internal Count taps and exact enclosing intervals.
The load contrast is scored against the specified tuple on the
qualified SC64 firmware. The original PRW1 Default matrix remains
the independent inherited-timing control.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pst-forward.z64 2509 2
python3 -B tools/scope_mailbox.py select accu64.z64 pst-reverse.z64 2509 3
python3 -B tools/check_pi_slow_tuple.py --check --rom pst-forward.z64 mailbox.bin
```

[Original-console qualification](qualification/memory.md#pst1-domain-1-word-access-from-cached-and-sp-imem).

#### PDR1 PI timing-register rewrite before an idle word read

**#2509 parameters 4 and 5** run the release sweep in reciprocal
orders on PST1's direct SC64 setup. The same CPU body runs from warmed
cached RDRAM or halted SP IMEM. The aligned word at `0xb0000000` and its
immediate XOR consumer stay at fixed instruction addresses. A NOP
replaces the load in the word sham. The register write replaces one of
the earlier independent integer slots. The cached gaps comprise
0–6, 8 and 12 slots, and the IMEM gaps comprise 0–2 slots.

Each gap has a no-write control, a rewrite of the current Domain 1
RLS value, and a rewrite of the saved Domain 2 RLS value. The timing
programmer drains the stock `40/12/7/3`, one-tick LAT `41/12/7/3` and
slow `ff/ff/f/3` settings before warming. The return-only IMEM body
places the same write or NOP before its return, without a cartridge
access. Setup checks and cleanup cover both PI domains, SP IMEM and
the idle devices.

The copied sampler warms the entire runnable image before bracketing
the rising RI BANK edge. It gates the six cached openings from the
calibrated DPC origin, requires the BANK apertures for each matched
group to intersect, and checks that the saved BANK word survives the
closing tap. Triplets around the call resolve both Count halves. The
cached body's triplets resolve its subintervals in CPU clocks. The
IMEM triplets retain raw Count because they include uncached
instruction fetches. The ROM checks both the enclosing interval
and the internal taps at the measured phase. The cartridge read
timings use the qualified SC64 firmware. The shams and return-only
checks apply independently of cartridge timing. The decoder reports
the load-minus-sham, rewrite-minus-no-write and their signed
interaction separately.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-forward.z64 2509 4
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-reverse.z64 2509 5
python3 -B tools/check_pi_domain_release.py --check forward.bin reverse.bin
~~~

[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### PDR1 PI write-to-IMEM fetch horizon

**#2509 parameters 6 and 7** run 504 visits each in reciprocal
orders. The CPU issues one unchanged Domain 1 RLS rewrite, or
the matching integer sham, from halted SP IMEM. The rewrite
moves across gaps of 0, 1, 2, 3, 4, 6 and 8 independent slots
before the fixed JR at `0xa4001858`. The body uses the stock
timing tuple and makes no cartridge data read.

The JR targets warmed cached RDRAM at `0x801ea380` or aligned
IMEM at `0xa4001880`. Each target has two layouts. One samples
Count in the delay slot. The other uses a NOP there and samples
Count in the target's first slot. A straight-through control
replaces the JR with a NOP and uses the equivalent first tap at
`0xa4001860`. A second straight-through visit puts MFC0 at
`0xa4001858` itself and can observe the instruction immediately
after the rewrite. The remaining target cuts bracket the uncached
RLS readback and its dependent XOR before returning to the shared
cached close. The drain witness is the returned register value.
The raw packet retains those
stamps, the entry and pre-offer taps, the phase-checked enclosing
CPU clocks and the RI BANK brackets.

The shared PDR1 gate warms the cached path before acquiring its
RI edge. The packet uses the same DPC origin, six real openings
and restoration checks as parameters 4 and 5. The latter preserve
the separate Domain 2 rewrite and cartridge-LW controls. The
ROM checks every retained timing cut using the realized phase
and its own route's no-write baseline.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-horizon-forward.z64 2509 6
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-horizon-reverse.z64 2509 7
python3 -B tools/check_pi_domain_release.py --check forward.bin reverse.bin
~~~

[VR4300 branch delay, §4.2](https://hack64.net/docs/VR43XX.pdf#page=94) ·
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory.md#pdr1-pi-write-to-imem-fetch-horizon)

#### PDR1 PI timing-register return and immediate use

**#2509 parameters 8 and 9** run 432 visits each in reciprocal
orders. The CPU reads DOM1_RLS, DOM1_LAT or DOM2_RLS from halted
SP IMEM or warmed cached RDRAM. Both sites use the same body.
The LW stays at `0xa400186c` or `0x801ea36c`. Each LW has a NOP
control with the saved register value already in the destination.
The real load starts with a different seed so the captured word
witnesses the register read even when the XOR is independent.

The XOR uses the result immediately, uses an equivalent operand
in an independent register at the same PC, or uses the result
after one intervening NOP. Each sequence runs with a Count tap
in the slot immediately before the LW or with three instructions
between the tap and LW. The opening triplet, load and closing
stamps stay at fixed PCs. The copied PDR1 gate retains its six
DPC-relative openings and quiet RI BANK apertures. The scope
reads the programmed timing registers and verifies their values
and the XOR with PI idle throughout.

The ROM checks all six inner stamps and the enclosing CPU-clock
interval at the realized phase. The decoder reports the LW
minus its own NOP control, the immediate dependency contrast
and the tap-placement comparisons.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-consumer-forward.z64 2509 8
python3 -B tools/scope_mailbox.py select accu64.z64 pdr-consumer-reverse.z64 2509 9
python3 -B tools/check_pi_domain_release.py --check forward.bin reverse.bin
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[VR4300 uncached accesses, §12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305) ·
[Original-console qualification](qualification/memory.md#pdr1-pi-timing-register-return-and-immediate-use)

## Remaining scope

These probes cover CPU access costs and interference from each RCP bus
master separately. [Concurrent gameplay combinations](contention.md) are
tested separately. Remaining work includes DMA launch latency/bandwidth,
MMIO/cartridge access latency, every access width
or alignment, TLB caching modes, or a complete RDRAM bank/refresh matrix.
The phase sweep is useful coverage of refresh-related variation, not a
measurement of the RI refresh schedule itself. New timing bounds require
repeated matching console samples, including supported memory configurations.

## RI latency readback and DMA overlap

### RLR1 read-only RI_LATENCY

Test #2405 reads physical `0x04700014` after MI_VERSION and
PI_BSD_DOM1_LAT in reciprocal order. Both predecessors are read-only
accesses from this fixture. The guest grades the low nibble against
`0xf` and checks that the two actual predecessor values are stable and
distinct. It retains each full RI_LATENCY word, including its upper bits,
and snapshots RI MODE, CONFIG, SELECT and REFRESH around the reads.
The ELF entry Count and RI context come from the existing boot snapshot.
The four read brackets show how long after that entry the observation
was made. A cold scope includes the usual cartridge startup path up to
the first guarded case.

Both independent NTSC direct SummerCart64 calibration captures returned
`0x0000000f` in all four reads. The preceding read returned
`0x02020102` for MI_VERSION and `0x00000040` for PI_BSD_DOM1_LAT.
The RI snapshots gave MODE `0x0e`, CONFIG `0x40`, SELECT `0x14`
and REFRESH `0x007f3634`. This is the observed post-initialization
state on that boot path.

### RLD1 RI_LATENCY and one SP DMA

Test #2406 runs by explicit selection. Its original-setting visits leave
RI_LATENCY untouched. Same-value visits write the current word, and the
reduced visits replace only the low nibble with `7`. Both write treatments
first verify readback and restoration with the RSP DMA instruction
disabled and a resident CPU load. All visits require the observed `0xf`
input and automatic refresh enabled.

The CPU sampler warms its complete image and establishes a resident target
or a clean same-index victim. It brackets an RI bank transition before
priming the source and offering the release at a fixed age. H_START is
zero, VI pixel fetch is stopped, and the DPC is parked. The packet keeps
the beam readback, release bracket, data-read bracket, and raw Cause.IP2
samples bracketing the RSP BREAK interrupt. The RSP issues 64, 72, 128 or
136 bytes into a guarded DMEM range, with every source contained in one
2 KiB page. Dry visits replace the RSP offer with a NOP. A resident CPU
load supplies a control for isolated SP service, while the matched clean
miss adds one competing memory request. The retained RSP BUSY-loop count,
settled cursor and transferred bytes give independent service witnesses.

On two cold calibration boots the warm CPU load took 2 Count in every
resident visit. The earliest resident cut put the release-to-IRQ
brackets at 67–77 Count dry, 85–95 for 64 and 72 bytes, 91–101 for
128 bytes and 97–107 for 136 bytes. The guest scores those brackets and
checks the corresponding RSP BUSY-loop counts of 0, 3, 3, 4 and 5 across
the resident sweep. All three nibble treatments gave the same result.

In the 136-byte clean-miss visit at programmed slot 112, the actual CPU
opening was 57–61 Count after HALT release. The original and same-value
treatments added 12–14 Count to the CPU refill relative to the dry visit.
The reduced setting added 4–5 Count, a signed change of −10 to −8 Count
against the original setting. Its RSP BUSY loop took seven iterations
instead of five. Its IRQ moved by −1 to +20 Count using the conservative
paired brackets, so the IRQ alone leaves the shift unresolved. The ROM
scores the signed CPU contrasts and the loop witness in both reciprocal
visits after checking phase overlap. The complete sweep retains the
neighboring apertures and their raw timings.

The guest stops polling at its Count deadline and restores RI_LATENCY
from the warmed sampler before writing the report. The guarded fault
handler and cleanup restore RI before restoring SP, DPC and VI. Run the
write scope through a console lease that can power-cycle a stopped guest.
A bus transaction that never returns can prevent guest cleanup.

The patent labels register 1060 as a DMA latency and overlap control.
The measurements distinguish externally visible changes in timing and
data. The sampled BUSY loop and interrupt timing leave the internal burst
length unresolved. [US6239810B1, Fig. 37E](https://patents.google.com/patent/US6239810B1/en)

```sh
# Read-only USB: RUN 2405, then RAW 2405
# Active USB: RUN 2406, then RAW 2406
python3 tools/check_ri_latency.py --check report.bin
```

[Console qualification](qualification/contention.md#ri_latency-readback-and-short-sp-dma)

#### Continuation-window profile

Choose **Continuation window** for #2406 or send `RUN 2406 00000001`,
then `RAW 2406`. The original command retains its 300-visit sweep and
version 1 packet. The new version 2 packet adds a 624-visit reciprocal
sweep using the same warmed CPU and RSP images, physical placements,
readback preflights and restoration. All 13 cuts include dry, 72-,
128- and 136-byte visits with resident and clean CPU tags. Cuts 84,
88 and 92 exercise the CPU-first regime. Cuts 96, 100, 104, 108,
110, 112, 114, 116, 118 and 120 resolve the continuation window.

The guest grades the dry refill, exact BUSY-loop classes, absolute IRQ
brackets for the late 136-byte cuts and the signed setting effect on
clean CPU service. The signed comparisons require intersecting release
and CPU openings. The result also checks the setting change after
subtracting each treatment's own dry refill. At slot 120 the 136-byte
reduced setting admits either observed BUSY-loop class and checks its
corresponding CPU contrast. Raw Count stamps, refresh bank and beam
witnesses are retained for every visit.

The RSP guide defines BUSY as a completion witness. The RI register
description specifies latency and overlap. Neither specifies how this
CPU refill changes the next DMA grant. The two write treatments stay
within the previously qualified setup, with original `0xf` and reduced
`7`. The profile stays explicit because a stalled RI bus transaction
can prevent the guest's restoration code from running.
[RSP Programmer's Guide, pp. 88 and 96](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96) ·
[US6239810B1, Fig. 37E](https://patents.google.com/patent/US6239810B1/en)

[Continuation-window qualification](qualification/contention.md#ri_latency-continuation-window)

## RI error latches and CURRENT_LOAD readback

### RIE1 read-only status snapshot

Test #2407 reads all eight controller words at physical `0x04700000`
through `0x0470001c`, including the readback at the normally write-only
CURRENT_LOAD port. The warmed sampler reads forward and backward
with MI_VERSION and PI_BSD_DOM1_LAT as alternate predecessors. Each
RI read immediately follows a load of the selected predecessor at
the same instruction PCs. The sampler holds the eight returned words
in registers until the closing Count stamp. The packet retains
the first complete sample, both predecessor readbacks, the VI phase,
the REFRESH value within each read sequence and the ELF-entry boot
metadata. The direct SummerCart64 receipts also identify the launch
path. This is a post-initialization snapshot.

The independent [#2405 low-nibble check](#rlr1-read-only-ri_latency)
and [#1595 bank-status sweep](refresh.md#read-only-ri-bank-status)
cover RI_LATENCY and the changing bank-status bits. RIE1 keeps the
raw BANK_STATUS word. The read order and refresh phase can affect
its dirty bits.

### RIE1 explicit error-latch controls

Test #2408 saves the read-only snapshot before touching the latch.
With video quiescent and other requesters idle, it first samples the
inherited latch at each of the four previously tested clock-stop
settings. Those visits preserve the latch. The later reciprocal
matrix uses a single aligned uncached LW at one fixed PC. It reads
MI_VERSION, installed physical `0x003e0804`, or the previously tested
out-of-range `0x00be0804` from #1494. The installed word and its two
neighbors carry canaries. The last address couples absence and
address range. The fixture leaves independent ACK/NACK causes open.

The measured path clears ERROR at physical `0x04700018` at the start
of each stimulus visit, records ERROR and CURRENT_LOAD before the LW,
then observes both twice after the LW. It repeats the observations
with the assigned clock-stop bits and after a zero or one write to
ERROR. It changes only the already tested STOP_T and STOP_R bits
in the clock-mode arms and reads back the original MODE before any
report store. RI_CONFIG, RI_SELECT, CURRENT_LOAD and BANK_STATUS
stay passive. The runtime never reconstructs an inherited latch after
clearing it, so #2408 requires explicit selection. The console runner
uses a separate cold boot for each replicate.

Both NTSC direct-SC64 calibration boots start with ERROR `0x07`.
The absent read returns zero, sets ERROR to `0x05` and keeps that word
through both rereads. The installed and MMIO controls leave it clear.
Both ERROR clear values return the latch to zero. CURRENT_LOAD is
`0x1e` when ERROR bit 0 is clear and `0x1f` when it is set. Clearing
STOP_R changes those values to `0x16` and `0x17`, respectively.
Clearing STOP_T alone leaves them unchanged. The guest scores the
low five CURRENT_LOAD bits with SELECT held at `0x14`.

The raw single-load brackets on these boots are 7–8 Count for MI_VERSION,
17–18 for the absent read and 17–18 for the installed read with no
observed bank transition. Each boot has one 25-Count installed read in
a bank-transition visit. The guest allows 6–9 Count for MI_VERSION,
16–20 for either RDRAM target, and up to 27 for an installed read in
the transition class. The sampled ERROR stores take 2–3 Count within
the scored 2–4 Count interval. The recorded bank parity brackets the
visit and leaves the refresh event's position within it unresolved.

The register assignments and error clear come from the controller
description. The readback at CURRENT_LOAD and the meaning of each
error bit under the absent stimulus are hardware observations.
[SGI RCP register header](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[US6239810B1, Figs. 36–37](https://patents.google.com/patent/US6239810B1/en)

```sh
# RUN 2407, then RAW 2407
# RUN 2408, then RAW 2408
python3 tools/check_ri_status.py --check report.bin
```

[Console qualification](qualification/contention.md#ri-status-and-error-latches)

## Synchronizing to a refresh marker

The additional refresh probe polls bit 16 of `RI_REFRESH`, the refresh bank
field in the [SGI register definition](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm).
It first observes bank 0 and then bank 1; merely entering with bank 1 cannot
satisfy the guard. Polling is bounded. It never writes RI registers or resets
Count. Cache preparation precedes synchronization, and a discarded call
warms the synchronization path as well as the measured body.

The lower edge bound is the Count timestamp before the last bank-0 read;
the upper bound is the timestamp after the first bank-1 read. The bank value
is consumed before taking that upper timestamp. The CPU then executes the
common SP-busy witness, delay and Count bracket. The refresh probe uses only
fine delays 0–63, repeated twice, each in both arm orders. Five-cycle delay
steps vary the offset without spreading the probe across a whole refresh
period. The start Count is retained until after the timed body. For every
locked sample, `start - edge_upper` and `start - edge_lower` bracket the
elapsed Count from the marker to the starting stamp. IDs 972–974 retain the
worst edge width and the overall start-phase envelope.

This is a software lock to an **observable refresh-bank transition**, with
measured polling uncertainty. It does not identify the electrical beginning
or completion of every refresh command. Phase sweeps remain useful alongside
it, and a stable marker must not be inferred from a static emulator register.
Failure to witness a transition produces an exact setup failure, not a timing
observation. Failure bit 6 identifies that condition.

Interleaving a synchronized arm and its control can also constrain the
control's phase through timing history. The control has no explicit bank
wait; it is not an independently randomized phase reference. In the retained
cohorts its fine-delay control was as narrow as the synchronized arm. The
separate broad-delay uncached sweep retains a wider observed envelope.

Explicit matched refresh contention probes are documented in
[Refresh and timing](refresh.md#explicit-refresh-contention), including
SP transfers and RDP fills with automatic refresh enabled and disabled.

## On-demand cache-victim timing

| ID | Workload | Packet checker |
| --- | --- | --- |
| 1340 | Repeated dependent walk | `check_cache_victim_walk.py` |
| 1341 | Dependent and preloaded walkers | `check_cache_victim_walk.py` |
| 1342 | Split demand and return windows | `check_cache_victim_window.py` |
| 1343 | Phase-matched early and late windows | `check_cache_victim_phase.py` |
| 1344 | Fixed-admission cache history | `check_cache_victim_admission.py` |
| 1345 | Fixed-admission third-row refill | `check_cache_victim_admission.py` |

For each row, send `RUN <id>`, then `RAW <id>` before running another
test. The row checks the guest's functional witnesses. Use the host
checker for per-window Count and timing contrasts. The four fixed
regions move together by `0x180000` into the main ROM's shared arena.
The packet records the actual addresses. The checker accepts both the
original and integrated layouts. Compare timing against matching
original-console packets from the same layout. The phase sweep holds
its edge and AI samples in cached locals until the walker returns.
This keeps packet stores outside the launch interval and preserves
the original deadline and its 8-Count tolerance.

## Repeated dependent D-cache conflicts

IDs 1010–1017 repeatedly follow a synthetic pointer ring for 4,096
iterations. Each iteration executes four dependent cached LW instructions.
Two words model a stack slot and a second hot data line.
Moving only the synthetic slot by 16 bytes changes its D-cache index.
The guest's real call stack stays in place.

The two-line ring puts two pointer words in each primary line.
The other rings put a dependent LW between consecutive primary-line
accesses. The two alternating intervening lines share a separate
D-cache index. The nearby geometry places them one line before the
unshifted primary lines. The distant geometry moves both by 64 KiB
while retaining their index. The instruction PCs and iteration count
stay fixed across placements within the clean and dirty schedules.
The dirty schedule stores the iteration stamps in distinct words
of both primary lines.

The guest stops scanout and masks interrupts while it measures.
It matches the NTSC line period for a repeatable RDRAM refresh
cadence, using 3155 for H_SYNC and both LEAP periods on PAL,
and restores the incoming VI state on exit. It checks
the final pointer registers, the four original links, both
backing words before explicit cache maintenance, and both words
after writeback and invalidation. The pre-flush backing reads run
in the assembly leaf after the Count window. They occur before
the caller can touch its own cache lines.

| IDs | Schedule | Reported contrast |
| --- | --- | --- |
| 1010–1012 | Clean, two-line / nearby / distant | Conflict minus shifted |
| 1013–1015 | Dirty, two-line / nearby / distant | Conflict minus shifted |
| 1016 | Clean, conflicting stack index | Distant minus nearby |
| 1017 | Dirty, conflicting stack index | Distant minus nearby |

Assembly clears all three possible ring indices and prefills the gate,
loop and return. It waits for an RI BANK rise, reads the first pointer
through its uncached alias and waits until 192 Count after the closing
edge stamp. Each arm checks a bracket width of at most 128 Count and
an actual launch age of 192–200 Count including loop exit.
Each row alternates arm order over four pairs. Every signed Count
difference must pass independently in twice-Count units. USB retains the
absolute Count, every paired difference, address placement and
backing words. The ranges characterize this ring and its RDRAM
placement. [Raw report format](results.md#text)

When both primary lines are dirty and conflict, the pre-flush sample
reads the final stack stamp and the penultimate stamp for the other
line. The flush makes the final stamp visible in both. With the stack
index shifted, both backing words retain their initial values through
the pre-flush sample. The clean arms keep both initial words.
[Console qualification](qualification/memory.md#repeated-dependent-d-cache-conflicts)

### Quiet prefixes of the two-line ring

Parameter 1 of #1010 and #1013 measures one through four iterations of
the same clean or dirty pointer ring. Each arm opens at all six CPU/RCP
phases after a rising RI BANK edge, with the first pointer's RDRAM row
primed. The fixture stops VI after an empty field. The closing stamp
follows the loop's final SYNC and stays within 1,000 Count of the edge
bracket, inside the quiet portion of the NTSC line. The runner keeps
the loop and its observations resident and writes the result after
the closing bracket. Each prefix scores exact CPU clocks.

The shifted and conflicting rings take the same time on the first
traversal. Both must fill the two primary lines once. The shifted
arm then adds ten clocks per clean traversal or eleven per dirty
traversal. The conflicting arm adds 93 clocks per clean traversal.
With stores, the first recurrence adds 123 clocks and subsequent
recurrences add 126. The dirty costs include the final drain and show
when the conflict becomes visible in the interval. The Default
4,096-iteration aggregate still covers refresh crossings.

```sh
# Send RUN 1013 00000001 and RAW 1013.
python3 -B tools/check_cache_reuse_prefix.py raw.bin
```

### Phased LOCAL and FAR reuse prefixes

Parameter 1 of #1014, #1015 and #1017 measures the existing
four-address rings with an NTSC quiet-video fixture. #1014 compares
shifted and conflicting LOCAL walks, #1015 compares the corresponding
FAR walks, and #1017 compares the two conflicting placements. Each
pair runs with the clean and dirty schedules. The second visit
reverses the entire order. Every prefix ends on A, so the final
registers and backing words have the same interpretation across lengths.

After a field with an empty vertical window, the fixture stops VI
and programs the NTSC horizontal period. A DPC phase sample establishes
the Count origin before ring setup. Each warmed leaf brackets a rising
RI BANK edge, primes A through its uncached alias and selects one of
the six CPU/RCP openings. The guest checks the opening stamps and
requires the four clean and dirty age brackets to share an intersection.
It samples RI again after the closing triplet. BANK parity describes
the endpoints of the walk. The bracket can straddle the first refresh
and the 64- and 256-step controls can cross several.

The elapsed CPU clocks include the terminal SYNC. The guest grades
the absolute quiet-time prediction for each arm and the signed
arm-1-minus-arm-0 contrast where both arms finish within the quiet
aperture. The longest graded prediction is at most 5,300 CPU clocks,
which places it by +2,938 Count at the oldest permitted launch.
The refresh-crossing lengths retain absolute timings and contrasts
by opening phase, age bracket and terminal BANK. Their data and
fixture checks still contribute to the verdict.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Data cache replacement §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

Before the first refresh, the dirty FAR conflict takes 7–8 more CPU
clocks than the dirty LOCAL conflict. Both add 231 clocks per
recurrence. The tracked dirty walks first show refresh-sensitive
variation at 24 iterations. The clean FAR conflict already costs
15 extra clocks per iteration in the quiet window.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 reuse.z64 1017 1
python3 -B tools/check_cache_reuse_distance.py CAPTURE --check
```

#### First and repeat load cuts

Parameters 2 and 3 of #1017 time the first two traversals of the LOCAL
and FAR conflict rings and the shifted LOCAL control. Both parameters
visit all six CPU opening phases with the original clean and dirty
instruction schedules, in forward and reverse order. Parameter 3
starts with the reverse order. The quiet NTSC fixture stops VI before
the measurements and checks that the other DMA devices are idle.

Each visit starts over from the same seeded ring and RI BANK aperture.
After warming the copied instruction image, it uses the guarded DPC
Count origin from the fixture for the six openings. It takes an
independent Count cut at entry and after each dependent load. A
taken backedge performs the D load in its original delay slot and
lands on the second warmed copy, before the second A load. Every
cut uses a taken branch and NOP before the closing triplet. Subtract
adjacent cuts to cancel that fixed closing cost. Each difference
includes the original SW or NOP and ALU slots between the loads.

The guest checks the Count triplets, common RI opening aperture and
unchanged RI state, the loaded pointers, cache tags, and backing stamps
before and after the final flush. It scores each phase's load intervals
and the absolute one- and two-trip timings from both the copied and
original RUD1 workers. Both no-cut controls include their terminal
SYNC. The two workers match through every opening on the console.

Both dirty conflict rings add exactly 231 CPU clocks for the repeat.
The repeat A and B intervals are 45 clocks each, and the C and
delay-slot D intervals split the remaining 141 clocks as 70 and 71
depending on phase. The shifted control leaves A and B resident and
reaches them in four clocks each. On the first traversal, the LOCAL
and FAR dirty C intervals are 39 and 46–47 clocks respectively.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 reuse-cuts.z64 1017 2
python3 -B tools/check_cache_reuse_cuts.py CAPTURE --check
```

### Dirty victims with two intervening walker loads

This standalone companion to IDs 1010–1017 uses two primary cache
lines 8 KiB apart, with two logical records per line. The alternating
ring switches primary lines on every step. The grouped ring does
two steps per line before switching. Both rings take 512 steps,
execute the same instructions at the same addresses, and sum the
same payloads. Both return to the first record.

The next primary load depends on two walker loads. The four
addresses used by each walker either have distinct warmed indices
or collide at one index. The two walkers use disjoint index sets.
With zero, one or two conflicting walker sets, the addresses
change while the dependency chain and load count stay fixed.
The checksum load uses the already accessed second walker line.

Every step executes two stores, one before the two walker loads
and one afterward. In the clean control, both target dedicated
hot scratch lines. In the dirty arms, the selected store targets
the current primary line. The other store still uses its scratch
line. The assembly reads the primary backing words through KSEG1
immediately after the timed window. Eviction stamps are checked
before any explicit flush. The subsequent data check checks the
stamps again along with the links, payloads and guards.

Both views use a matched NTSC mode and launch halfline 116.
The horizontal aperture is either closed or visible, with a
private 320×240 scanout buffer. H_START switches in vertical
blank and settles for a field. AI is enabled and empty in the
control. The active arm starts one silent 512-byte descriptor
at DACRATE 1520 at halfline 104. The guest brackets STATUS/LEN/STATUS,
raw MI and the beam around the fixed assembly loop. The AI_LEN
difference records progress across the outer read apertures.
The exact Count margins to the inner CPU window are retained.
The SP, DPC, PI and SI stay idle and CPU interrupts are masked.

Send `RUN 1340` and then `RAW 1340` to retrieve the packet.

```sh
python3 tools/check_cache_victim_walk.py report.bin --check-timing --summary
```

The guest sends a 26,248-byte USB packet. The decoder retains
absolute Count, signed dirty-minus-clean and grouped-minus-alternating
timing, and matched spacing, audio and aperture contrasts.
`--against` computes signed differences against another complete
packet from the same layout. `--check-timing` checks the grouping
direction and the change in alternating dirty-minus-clean cost
from one to two walker misses, using separate closed and visible
bands. [Console qualification](qualification/memory.md#dirty-victims-with-two-intervening-walker-loads)

#### Preloaded walker address control

The paired cartridge retains the original walk's arena, all data
addresses and cache indices, and the PCM and scanout placements.
The same two visits cross the original miss, store, traversal,
audio and aperture arms. Each visit runs both schedules at the
same VI anchors, with their order reversed on the second visit.

The 512 steps use a four-state loop. Both schedules preload
the same two walker addresses and next primary address per
state before Count starts. Both execute the same four LW
slots, two stores, checksum update, and branch in each step.
The first three branches of a group target the next step.
The fourth returns to the start of the group. Each template
is copied to the same executable address and made visible to
the instruction cache before warming the loop.

Only the base-register fields of the 16 timed LW instructions
differ between templates. The dependent version gets those bases
from the chain. The preloaded version uses the supplied addresses
for the two walkers, checksum read, and next primary. Both keep
the loaded links and payloads, checksum, endpoint, backing stamps,
guards, and observed AI progress checks.

Send `RUN 1341` and then `RAW 1341` to retrieve the packet.

```sh
python3 tools/check_cache_victim_walk.py report.bin --summary --check-timing
```

The paired cartridge sends two walk packets in one USB report.
The decoder keeps the absolute Count and signed contrasts for
each schedule and subtracts matched dependent results from the
preloaded results. It scores the same qualified changes in
alternating dirty cost and the grouping direction on both.
The original build target and raw packet format remain available.
[Console qualification](qualification/memory.md#preloaded-cache-walker-addresses)

#### Split demand and return windows

The companion `cache-victim-window.z64` uses the preloaded alternating
walk with silent AI active, the same early and late store slots,
and visible or closed H_START. Each reciprocal visit measures zero
(warm), one and two walker misses with clean and dirty victims.
The full arm runs the original 512-step preloaded template.

The three split templates run at the same guest address as the full
arm. A single sampled group follows the first four steps. Its opening
Count is immediately before the next primary demand. The closing
Count is before walker 1, after walker 1 returns and before walker 2,
or after walker 2 returns. The two walker loads have the same
dependent consumers and the same three closing slots in all split
templates. The unused slots are NOPs. Each timed visit runs its
template once to warm the code, then prepares the data again.

The decoder retains the signed change in dirty-minus-clean Count
from one to two misses for each aperture. Differences between the
reciprocal aperture measurements estimate the first and second
demand service contributions. Each visit keeps raw Count/VI phase,
outer AI length and status, checksum, backing tags and guards.
The structural checks verify those witnesses and Count ordering.
The signed timing ranges are observations.

Send `RUN 1342` and then `RAW 1342` to retrieve the packet.

```sh
python3 tools/check_cache_victim_window.py report.bin --check
```

[Console qualification](qualification/memory.md#split-cache-victim-demand-and-return-windows)

#### Phase-matched early and late cache-victim windows

The standalone `cache-victim-phase.z64` keeps the fixed code address,
arena, preloaded one- and two-miss schedules, silent PCM buffer and
both store slots. Two reciprocal visits cross closed and visible
H_START, enabled-empty and active AI, and clean and dirty initial
victims. The warmed assembly starts at requested Count ages +1008,
+1344 and +1760 from the high end of the halfline 116 edge bracket.

The bulk arm has no internal Count reads. The other arms use the
same three split templates as each other at either the fifth or
505th step, after four or 504 ordinary steps. One closing stamp
per launch is before walker 1, before walker 2, or after walker 2
returns. The JSON retains absolute clean and dirty Count values
for the full walk, the prelude and each split. Subtraction of
separate matched closing cuts gives the walker service estimates.

Signed contrasts include clean two-minus-one, dirty-minus-clean
at each miss count, and the change in dirty-minus-clean from one
to two misses. A match requires intersecting beam-relative outer
start brackets. Active AI also requires the same pre-walk AI_LEN
and intersecting audio-relative sample and start brackets. Those
samples bracket outer DMA progress. The inner Count stamps do not
sample AI or VI during the walk. The JSON retains unmatched rows
and flags their alignment in reference comparisons.

Send `RUN 1343` and then `RAW 1343` to retrieve the packet.

```sh
python3 -B tools/check_cache_victim_phase.py report.bin \
  --against cold-a/report.bin --against cold-b/report.bin --json decoded.json
```

[Console qualification](qualification/memory.md#phase-matched-early-and-late-cache-victim-windows)

#### Fixed-admission cache history

The companion `cache-victim-admission.z64` uses the split walker's
arena, cached code address and silent PCM setup. One primary
`LW` from physical `052180` evicts `050180`. An independent
demand reads `052300` or `050300` at a shared Count deadline
after the observed halfline 116 transition. The two demand
addresses have the same D-cache index. H_START remains zero.

Two reciprocal visits cross both placements, empty and queued
AI, clean and dirty victims, cold and hot demands, and four
requested gaps of 28, 36, 48 and 192 Count. The old line contains
the same cached payload in both states. Early writeback makes it
clean in the control. Both return stamps follow dependent uses
of the loaded values. The decoder retains the measured age from
primary return to demand, the absolute issue and return stamps,
and backing, data, PCM and idle-device witnesses.

The four-arm signed interaction subtracts the dirty-minus-clean
hot cost from the dirty-minus-clean cold cost. Timing comparisons
retain the opening beam bracket and, for queued AI, the elapsed
Count from PCM submission and the measured AI_LEN. A placement
contrast requires a common opening for all eight arms. The decoder
keeps the underlying observations even when an opening fails
to intersect. Optional timing checks use two raw cold packets of
the same cartridge.

Send `RUN 1344` and then `RAW 1344` to retrieve the packet.

```sh
python3 -B tools/check_cache_victim_admission.py report.bin \
  --reference cold-a/report.bin --reference cold-b/report.bin --check-reference --json decoded.json
```

[Console qualification](qualification/memory.md#fixed-admission-cache-history)

##### Fixed-admission third-row refill

The `cache-victim-history.z64` companion keeps the aged 192 Count
request gap and adds a demand at physical `054300`. All three final
demand addresses select the same D-cache index. Each visit runs the
same intervening `LW` at `054200`, a different cache index in the
same 2 KiB address span as `054300`. Its request is scheduled
96 Count before the final demand. Cache preparation makes this
load a hit or a refill. The same observer and deadline instructions
run in both arms.

The matrix retains the reciprocal order, empty and queued AI,
clean and dirty victims, and hot and cold final demands. The
decoder records the three actual request/return brackets, primary
return-to-demand age and intervening return-to-demand age. It
reports the absolute demand times, signed dirty/cold interactions
and placement contrasts, and the change in each interaction after
the intervening refill. A matched contrast requires common sampled
beam brackets for both openings and, with queued AI, overlapping
PCM ages and a common AI_LEN. The physical address choice tests
a modeled row relationship. The decoder makes no assumption about
hardware bank mapping.

Send `RUN 1345` and then `RAW 1345` to retrieve the packet.

```sh
python3 -B tools/check_cache_victim_admission.py report.bin \
  --reference cold-a/report.bin --reference cold-b/report.bin --check-reference --json decoded.json
```

[Console qualification](qualification/memory.md#fixed-admission-third-row-refill)


##### Short-spacing third-row refill

`RUN 1362` measures two cached LW returns under closed H_START on
NTSC with the Expansion Pak. The code is warmed and neither read
shares a D-cache index with the other. The first LW replaces a valid
clean or dirty line. The second LW fills an invalid index or reads a
warmed line through the same instruction template. Four Index Load
Tag observations bracket residency and both backing reads witness
the dirty eviction. Both loaded words, the other words in each line,
and the PCM guards are checked.

The predecessor swaps between physical bases `0x430000` and
`0x530000`. Its old and incoming lines use offsets `0x180` and
`0x2180`, which share an index and occupy different 2 KiB pages.
The final demand uses offset `0x2300` beside the incoming line,
`0x300` beside the old line, or `0x4300` in a third page. The
third-page case also visits the other 1 MiB region at the same
offset. The second sweep reverses the full visit order.

A silent 512-byte descriptor starts at halfline 104. The two load
deadlines share the observed halfline-116 edge, with the demand
scheduled at +1040 Count. The expanded packet sweeps 24–28 Count
before that deadline. For the longer cluster it also uses a bounded
straight-line delay that selects warmed NOPs from the predecessor
return stamp. That avoids quantizing every sample to the Count polling
loop. The original 52- and 192-Count controls remain. The guest records
actual issue and dependent
consume for each LW. A predecessor that overruns the next deadline
shifts the actual demand, which remains in the report. Both FIFO,
beam and device observations are exported. The packet identifies
which realized issue gaps are within 64 Count. The original aged
intervening-load case remains available as #1345.

Send `RAW 1362` after `RUN 1362`. The decoder compares signed
dirty, warm, placement and short-minus-aged effects. It records
measured issue phases, PCM submission-age intersections and
opening AI_LEN for each comparison. The final-load phase matches
across gaps while the predecessor is intentionally moved. The
`exact_anchors` results cross both predecessor states and both
third-page placements at realized 26, 27, 34 and 37 Count. Each
four-arm comparison requires the same predecessor region and wait
method, intersecting issue and PCM-age brackets, and equal opening AI_LEN. The decoder lists
missing cells and keeps a witness for every distinct matched outcome.
The 1 MiB groups describe address placement. The original four-gap
packet is still supported.

```sh
python3 tools/check_cache_victim_short.py report.bin --reference cold-a.bin --reference cold-b.bin
```

Send `RUN 1362 regions` for the version 5 placement follow-up and
then `RAW 1362`. It keeps the same LW code, cache residency checks,
silent PCM, deadlines and wait templates. The physical line addresses
are ordered as the old victim, incoming primary and final demand.

| Predecessor order | Three separate regions | Same predecessor region control |
| --- | --- | --- |
| Incoming at `0x5BAAF0` | `0x606AF0 / 0x5BAAF0 / 0x4AAC80` | `0x506AF0 / 0x5BAAF0 / 0x4AAC80` |
| Incoming at `0x606AF0` | `0x5BAAF0 / 0x606AF0 / 0x4AAC80` | `0x6BAAF0 / 0x606AF0 / 0x4AAC80` |

Each control changes only the old line's physical region within a
predecessor order. Its D-cache index and low address bits stay fixed.
The decoder's `region_matches` retains absolute service and signed
comparisons at the same measured refill-start separation and separately
at the same elapsed Count from primary return. It requires intersecting
demand and PCM phase with the same opening AI length, and also matches
the primary phase in the start-to-start comparison. It reports the
matching witness keys so the 26/27 and 34/37 Count samples can be traced
to their individual visit, phase, absolute stamps and backing data.


#### Sustained dirty-refill control

Send `RUN 1362 00000001`, then `RAW 1362`, for the version 7
packet. It uses the original same-index primary addresses at
offsets `0x180` and `0x2180` from each of the two v4 bases. The
cold successor stays at offset `0x4300`. H_START stays closed
with the same halfline-104 PCM submission and halfline-116
measurement anchor.

Eight preceding LWs visit the eight neighboring cache indices
in the old and incoming 2 KiB pages. They use the same
instruction addresses and data across three histories. The
hot sham starts with the incoming lines resident. The clean
and dirty bursts instead start with eight matching victims.
The measured ninth LW independently replaces a clean or dirty
victim. Its requested issue remains +1,536 Count from the
halfline-116 anchor. The burst starts earlier for the longer
histories. Four opening offsets and a separately aged burst
retain the actual age from the eighth return. The successor
uses the 37- and 192-Count schedules.

The assembly uses the same Count/LW/dependent-consume/Count
template as the isolated fixture. It retains the first, eighth,
primary and successor return stamps. The first ordered uncached
load of the primary victim's backing word follows the successor
before tag diagnostics or capture writes. Its separate stamps
record when an ordered CPU read returns the published marker.
The read can wait for outstanding service. Both backing states,
every prefix line, the primary and successor tags, the PCM
guards and idle device witnesses are checked.

The ROM grades the fixed apertures, the hot prefix control, the
growth from first to eighth dirty refill, and the total clean
and dirty prefix ordering. The decoder keeps absolute timing
and signed history and primary-dirty contrasts. It retains
intersections for beam and PCM phase, the opening AI length,
and each matched sample's actual prefix, demand and ordered-read
ages. The existing isolated profiles keep their copied code
addresses and original packets.

```sh
python3 tools/check_cache_refill_sustain.py report.bin --reference cold-a.bin --json decoded.json
```

[Console qualification](qualification/memory.md#sustained-dirty-refill-control)

#### Dirty-prefix spacing

`RUN 1362 00000002` adds a version 8 capture of the eight dirty-victim
loads. Both visits keep the two address placements, the prefix and
primary cache tags, the launch anchor, and the primary and successor
deadlines. The primary still has both clean- and dirty-victim arms.
One copied instruction body varies only the register-only loop count
between prefix loads. The warmed body at `801D9000` has disjoint I-cache
indices from the launch observers and the return path.

The packet brackets the first, seventh, and eighth dependent loads
with separate Count stamps. It retains the seventh return to eighth
issue interval, the age of the eighth return at primary issue, and the
actual phase of each later gate. The ordered backing read still follows
the successor. The ROM checks both schedules, first and late prefix
service, PCM and idle-device state, and the same data and backing
guards as version 7. The decoder preserves short-minus-spaced deltas
and identifies pairs with disjoint achieved phases.

```sh
python3 tools/check_cache_refill_sustain.py report.bin --reference cold-a.bin --json decoded.json
```

[Console qualification](qualification/memory.md#dirty-prefix-spacing)

#### Beam snapshot copy before AI submission

Send `RUN 1362 00000003`, then `RAW 1362`, for the version 13
copy comparison. It follows the sustained fixture's line-104 beam
transition and line-116 audio observation. A fixed assembly caller
stages the four beam words in a private 16-byte cached source and
calls a paced four-word loop, four unrolled word transfers, or a
return-only sham. Both copy arms use the same 16-byte payload and run
from the copied instruction image. Version 9 captures identify the
earlier SDK copy arm.

The source starts resident or with both indices invalid. The
destination is uncached, cached and invalid, or cached and resident,
at offsets 0 and 4 in the same reserved view. The two visits reverse
the order. The raw packet retains the prepared tags, the beam
bracket, the staging and call clocks, the helper's exit and caller's
return, and both stamps around AI_ADDR, AI_LEN and SYNC. It also
retains the later beam, AI_LEN and MI observations. The copied record
and neighboring words are verified after the timed path.

The cached source uses a fixed address in the probe's scratch
space. It stands in for the original helper's stack snapshot.
The decoder reports signed copy-minus-sham costs and retains phase
overlap and audio length for each comparison.

```sh
python3 tools/check_cache_beam_copy.py report.bin --reference cold-a.bin --json decoded.json
```

[Console qualification](qualification/memory.md#beam-snapshot-copy-before-ai-submission)

#### First store in the beam snapshot

Send `RUN 1362 00000004`, then `RAW 1362`, for the version 15
store apertures. The caller runs four cached snapshot stores, then
uses the paced four-word loop to copy the record to the shifted
uncached destination. Version 15 records a separate store-opening
timestamp. Earlier packets used the line-104 closing stamp as the
store-opening timestamp, and version 10 used the SDK copy.

The new profile begins at source byte 0 for one cache line or byte 8
for two lines. Both layouts use the same two prepared tags, initially
invalid or resident. Three separate visits use neither Count slot,
only the slot immediately after the first store, or only the slot after
the fourth store. Each slot is either a NOP or an MFC0 at the same PC.
The scratch caller and the live record have fixed addresses. The slot
readings stay in a register until after the copy. The unstamped arm
keeps both NOP slots as an observer control.

The copied caller warms its entire instruction path and seeds the
source and destination before finding the line-100 transition. It
offers a silent AI descriptor there in the active arm and keeps the
FIFO empty in the idle arm. The same caller samples AI and the beam
before and after the store window. After the line-104 poll, it waits
at least 128 CP0 Count before opening the store timer, beyond the
variable cold-store delay near the transition. The four-word payload
still contains the line-104 beam bracket. The packet retains the
offer, beam, store and copy timestamps. The ROM checks both tags,
DMA state, payload, untouched words, the launch delay and the
separate store and copy intervals.

```sh
python3 tools/check_cache_beam_copy.py stores.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/memory.md#first-store-in-the-beam-snapshot)

#### First cached access after the beam bracket

Send `RUN 1362 00000005`, then `RAW 1362`, for version 11.
The scope keeps AI empty and H_START closed. It warms the copied
instruction body and prepares the same aligned data line as either
resident or invalid. A single fixed-PC data instruction performs
either a cached LW with an immediate dependent use or a cached SW.

After bracketing the edge into halfline 102, register-only waits
schedule the predecessor and the first data access around two
positions in halfline 104. The predecessor slot reads VI_CURRENT,
CP0 Cause, or a tagged uncached word. The two uncached addresses
have the same page offset and lie in the target's 2 KiB page or a
separate page. Each has a short and an aged lead. The packet keeps
the actual predecessor and demand brackets, an independent ending
VI_CURRENT bracket, and a separate line-period calibration. The two
visit orders are reciprocal. The copied body keeps the samples in
registers until the closing beam read.

Compare signed durations using the decoder's intersecting observed
issue brackets. A long predecessor can move the realized demand
past its planned phase. The ROM checks the beam, tags, data, and idle
device state. The durations remain diagnostic. The existing version
10 first-store profile is the holdout for the original sequence.

```sh
python3 tools/check_cache_beam_copy.py first.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/memory.md#first-cached-access-after-the-beam-bracket)

#### First-access refresh and vertical windows

`RUN 1362 00000006` and `RAW 1362` select the version 12
scope. It reuses the version 11 instructions at the same copied
predecessor and demand PCs. H_START stays closed and AI stays idle.
V_START changes during vertical blank between the passing window
and an empty one. Both modes keep the progressive VI counter running.

The reciprocal sweep covers enabled and paused RI refresh with
each V_START. The predecessor is Cause or a tagged uncached LW
from the target page or a separate 2 KiB page. The timed cold demand
is an aligned cached LW or SW at the fixed deadline. Five predecessor
deadlines surround the transition from halfline 102 to 104. The
packet keeps any actual shift of the demand when a predecessor runs
long. Version 10 and the original version 11 retain their own timing
and command selectors.

The caller warms the copied body before opening the short refresh
gate. The same preliminary line, register reads and settling delay
are used with refresh enabled. The paused visit restores RI after
the end sample and allows 45 ms of automatic refresh before another
pause. Fault recovery also restores the saved RI word. The packet
retains the measured gate duration, RI samples and the before and
after beam brackets. Device state, tags, backing words and timing
apertures are checked in the ROM.

The decoder projects the transition using both the halfline-102
and halfline-106 brackets and the calibrated line period. It reports
signed predecessor and demand times separately with the actual
issue intersections and the interval from predecessor return to demand.

```sh
python3 -B tools/check_cache_beam_copy.py gate.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/memory.md#first-access-refresh-and-vertical-windows)


#### RDRAM page history by predecessor and age

`RUN 1362 00000007` selects RAP1. The reciprocal-admission
locations are reused in the integrated arena. The predecessor
fetches physical `1D2180` through KSEG1 or KSEG0. The KSEG0
arms begin with either an invalid index or a dirty victim at
`1D0180`. The independent cold LW reads `1D2300` on the fetched
2 KiB page or `1D4300` on a third page in the same 1 MiB address
region. A dirty-replacement control reads `1D0300` on the old
victim's page. The placements use matching D-cache indices and
byte offsets within their respective pages.

The guest aligns to the halfline-104 edge with H_START and
V_START closed, then stops VI before issuing either load. Both
loads and their dependent consumers use the same warmed
instruction addresses and a fixed scratch stack disjoint from
the data indices. The runner acknowledges a completed cartridge
PI transfer before the fixture claims the quiet bus. A register-only
wait after the predecessor return targets 24, 64, 90, 105, 160 or
192 Count. The packet
retains actual issue and return Counts, adjacent half-Count
witnesses, the beam and VI-stop brackets, raw device states,
cache tags and backing data. The ordered backing check after
both loads verifies dirty publication.

Two reciprocal visits cover both automatic-refresh settings.
The paused arms use the version 12 bounded RI restore,
exception recovery and 45 ms recovery interval. The ROM checks
the address, payload, cache and timing guards in every arm.
At the shortest and longest paused gaps it requires a two-Count
advantage at the fetched page for uncached and clean predecessors
and at the victim page for dirty replacement, using pairs with
intersecting openings and actual ages within two Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 row-age.z64 1362 00000007
python3 -B tools/check_cache_row_age.py --check report.bin --reference cold-b/raw.bin
```

[Console qualification](qualification/memory.md#rdram-page-history-by-predecessor-and-age)

#### Final uncached row touch

`RUN 1362 retouch` and `RAW 1362` select the version 6 follow-up.
It keeps both reciprocal orders and their same-region controls, with
the same clean/dirty and hot/cold preparation. Each arm adds exactly
one uncached word load from the old line, the incoming line, or the
fixed unrelated Expansion Pak line at `0x746AF0`. The read uses the
same instruction and line offset in all three arms. It follows the
original old-backing read, tag observations and diagnostic writes.
The assembly holds its value and two Count stamps in registers until
both timed loads have returned.

The retouch target is +736 Count from the same observed halfline-116
edge. The final demand still targets +1040. The short retouch
wait uses a shorter NOP sled so the final Count/LW sequence and
its following fetches have the original addresses in the code
arena. The reciprocal traversal includes the short window
around the measured 34- and 37-Count starts and the 192-Count aged
control. The legacy version 4 and version 5 commands remain available
with the unchanged timed instruction bodies.

The decoder checks the retouch address, value and chronology along
with the original data, tag, backing, PCM and device checks. It
retains actual retouch-to-primary age, absolute primary-refill and
final-demand service, and signed contrasts between each touch and
the old-row control. The signed placement interaction is available
for four-arm cohorts with matching VI and PCM apertures, equal
opening AI_LEN and either the same actual start separation or a
matched primary-return age. The rows and unmatched samples remain
available for independent analysis.

## CPU parser and weighted pointer traversal

Send `CONFIG CPU_TRAVERSAL 1` over USB to enable ID 1018.
Select the test or send `RUN 1018`. The fixture crosses an empty
field and stops VI. Each measured call enters from warmed code
outside the parser invalidation range, 160 or 800 Count after
an observed RI BANK rise. `CPUWALKOPEN` records both edge stamps
and actual entry. Bit 16 identifies a missed opening.

Both timed bodies use 128 authored 16-byte records in two banks.
Moving the second bank by one data-cache line gives each bank
distinct indices. At the paired placement, corresponding records
in the two banks use the same index. The guest masks interrupts,
pauses VI, and checks that the other bus users are idle.

| Phase | CPU work | Paired control |
| --- | --- | --- |
| Parser | Decode 128 records in alternating bank order using three loads and scalar operations per record | Warm instruction cache versus invalidating the same parser instructions |
| Weighted walk | Follow 4,096 dependent links and accumulate a rolling checksum with identical instruction addresses | Alternate banks each step versus following all 64 records of a bank before switching |

Every arm runs the same body once before measuring it. This
establishes its data-cache history and verifies the checksum and
final pointer before any parser instruction invalidation. The
traversal visits the same records equally often in both orders,
with a different expected rolling checksum for each order.
The scored bitmap separates data and endpoint failures in bits 0–7
from timing failures in bits 8–15. USB retains every absolute Count
and signed paired difference for four rotations through the arms.
[Raw report format](results.md#text)

### Quiet traversal checkpoints

Parameter 1 trains the full parser or weighted walk and then runs a
short prefix at the same instruction addresses. The parser decodes
16 or 32 records with warm instruction lines. The weighted walk
closes after steps 1, 2, 3, 63, 64, 65 and 66, including the link load in the
branch delay slot. The grouped walk first loads a record in the
second bank on step 65. Each arm checks the checksum and end pointer.

The leaf primes the first record's RDRAM row and selects all six
CPU/RCP phases in the quiet portion of one line. Opening and closing
triplets score each prefix in CPU clocks. The shifted weighted walk
adds 14 clocks per step in either order. The conflicting alternating
walk adds 57 clocks per step at the measured cuts. The conflicting
grouped walk adds 51, 58 and 50 clocks across steps 64, 65 and 66.
These are whole-prefix differences with the same loop and closing
instructions. The Default checks still cover the full walk under
normal refresh.

```sh
# Send CONFIG CPU_TRAVERSAL 1, RUN 1018 00000001, and RAW 1018.
python3 -B tools/check_cpu_walk_prefix.py raw.bin
```

### Weighted walk with a closed horizontal aperture and silent AI

The companion uses #1018's timed 4,096-link kernel with
private rings and independently generated weights and tags. Records
start 16 or 32 bytes apart in each bank. Both orders visit every record
equally often and return to the same first record. The grouped order
follows all 64 records in one bank before switching. The alternating
order switches banks on each link. The same-index banks are 8 KiB apart.
The warm control offsets the second bank by another 2 KiB so the two
footprints use disjoint D-cache indices at either spacing.

Each ring is warmed once before the timed repeat, with AI enabled
and empty. Both measured arms use NTSC VI_CONTROL `13016` with
H_START zero and vertical window `002501FF`. The active arm starts
a private silent 4 KiB descriptor at DACRATE `05F0` six lines before
the target. It drains and acknowledges the descriptor before the
next shot. Four visits run reciprocal orders on VI_CURRENT 116 and
168. SP, DPC, PI and SI stay idle and CPU interrupts are masked.

The report keeps the exact in-kernel Count window and separately
brackets the launch, target beam edge, and the VI_CURRENT and
AI_LEN reads around the walk. AI_LEN deltas identify descriptor
progress across those outer brackets. AI_STATUS and MI are retained
separately. Every shot verifies both checksums and endpoints plus
the entire backing ring, spare words, and guards.

```sh
# USB commands on accu64.z64: RUN 1417, then RAW 1417
python3 tools/check_cache_walk_ai.py report.bin --check --check-locality --check-audio-timing --summary
```

Capture USB through the shared console queue. Omit `--summary`
for the individual brackets. The two optional timing checks score
the grouping benefit and the active-minus-empty contrast separately.
The decoder retains the signed stride and placement differences.
[Console qualification](qualification/memory.md#closed-aperture-d-cache-traversal-with-silent-ai)

## Sustained dense word stores under scanout

#2415 extends the #1472 WVS1 comparison to a consecutive write
allocation stream. Default runs 64 and 512 lines at the early gate
and 1,024 lines at both gates. Each cut compares one or four word
stores per line under closed and visible horizontal windows.
Use `RUN 2415 00000001` and `RAW 2415` for the
reciprocal matrix with all five lengths and both launch phases.
The full cold mailbox selects #2415 with argument one.

The installed loop writes two adjacent aligned lines per iteration.
The one-store arm replaces only the six follow-up store slots with
NOPs at the same PCs. There are no reads or intermediate Count
stamps inside the loop. The closing stamp follows the last loop
branch and its delay slot in both arms. The packet then brackets
SYNC, the closing VI_CURRENT observation, and an ordered read of
the last known victim. The timed drain excludes flushing the
dirty lines that remain resident.

The target starts at physical `0x406000`, the original victim at
`0x402000`, and the scanout plane at `0x418000`. The target and
victim start on 2 KiB page boundaries in the same 1 MiB address
region. In the 1,024-line arm the first 512 stores install the
target tags and the remaining 512 evict the stream's own dirty
lines. The test checks every prepared and final cache tag, the
original victim markers, and the first half's backing data before
explicitly flushing the remaining target lines.

The full matrix uses fixed NTSC 320 RGBA16 AA0 geometry and
anchors each visit at VI_CURRENT 192. The early and late
gates open 24 and 2,560 Count after the high stamp of the
anchor bracket. The packet retains both opening bounds and
the closing beam. The grade checks closed issue time, visible
and store-density contrasts, and the signed change between
launch phases at lengths with both cuts. The decoder pairs
intersecting apertures and subtracts separately launched
prefixes to expose the 512-to-1,024-line increment.
Default takes the next eligible scanline for its 64- and 512-line
pairs. Both 1,024-line phases use the same fixed VI_CURRENT 192
edge as the full matrix. The Default phase check includes the
uncertainty of both measured edge brackets and requires the
1,024-line visible contrast to fall at the late gate.

At 1,024 lines both profiles also check the late-minus-early issue
span independently in each horizontal window, for each store density.
The closed span must increase and the visible span must decrease.
The original visible-minus-closed phase contrast remains a separate
check. An excessive increase in both windows can make that contrast
fall even when the visible span rises.

The processor's store miss retrieves a line and merges the
store word into it. The former dirty line has a separate
writeback, and consecutive stores have a data-cache interlock.
The relevant sections are [VR4300 User's Manual §12.5.3, Store Miss](https://hack64.net/docs/VR43XX.pdf#page=304)
and [§4.6.7, Data Cache Busy](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=111).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dws1.z64 2415 1
python3 -B tools/check_dcache_dense_word.py 2415.bin > decoded.json
```

[Qualification](qualification/memory.md#sustained-dense-word-stores-under-scanout)

### Paired closed launches at 1,024 lines

#2415 profiles 7 and 8 run DCP1 in opposite orders. They keep the
DWS1 target, victims, first store PC, loop slots and scanout plane.
Two closed-H launches start near the production early and late
gates, at 48 and 5,120 CPU clocks after the DCF1 Cause witness.
Add zero to five clocks of padding at each gate to cover both Count
halves and all three CPU/RCP phases. A second sweep adds 384 CPU
clocks to both gates. That translation preserves the CPU/RCP residue
while moving the launch within the line and relative to refresh.
The 512-line closed prefix and an untranslated visible pair use
the same observer.

The copied worker surveys RI BANK before CURRENT 192, then gates
on the VI compare with a six-CPU-clock Cause aperture and records
exact Count triplets. RI reads and trace writes sit outside the
store train. Each closed sparse/dense pair has a common age
within the two measured BANK brackets. BANK polarity is retained
in each order. The ROM checks the closing beam, absolute spans,
late-minus-early shifts and the change in dense-minus-sparse span.
The decoder gives signed differences in CPU clocks. BANK brackets
locate the observed edge before the train and leave individual
refresh grants during the train unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dcp1.z64 2415 7
python3 -B tools/check_dcache_dense_word_pair.py --check mailbox.bin
```

[Qualification](qualification/memory.md#dcp1-paired-closed-launches-at-1024-lines)

### Phase cuts in the first 512-line sweep

#2415 parameters 5 and 6 collect DCF1 in reciprocal order. The
worker keeps the DWS1 target at `0x406000`, the 512 dirty victims
at `0x402000`, and the scanout origin at `0x418000`. The first
store stays at `0x801d016c`. All prefixes execute the same store
pairs and loop branch until the selected bound falls through.
The sparse arms replace the same six stores per pair with NOPs.
Only H_START changes between the visible and closed windows.

The worker arms the normal VI compare at CURRENT 192. A shared
DPC reference aligns a register-only Cause loop with a six-CPU-clock
cadence. The last low and first high samples bracket delivery.
An extra Count read identifies the closing half, and opening and
closing Count triplets verify the actual issue aperture. The first
store starts 44 to 192 CPU clocks after the first high sample.
The 48-clock start keeps the original +24-Count launch setting
with the tighter reference. An independent pre-arm RI BANK edge
and bracketed RI words before and after the train retain refresh
phase information. BANK parity is a diagnostic witness. The
observed VI compare marks the line, with scanout service inferred
from the difference between the two horizontal windows.

The ROM checks the final beam and data for each visit. On the early
flank, each density must admit the same calibrated close for its
prefix and horizontal window within the measured Cause aperture.
The dense cut allows its three final cache-hit clocks after the
same service close. Later, the two- and eight-line controls check
their phase-specific quiet durations. At sixteen lines, the stable
flanks grade the roughly 48-clock scanout cost and the larger cost
after crossing the next service opportunity. The +164 aperture and
the long-tail changes retain paired sparse and dense measurements
with their own Count, beam and BANK witnesses.
[VR4300 manual §§4.6.7 and 12.5.3](https://hack64.net/docs/VR43XX.pdf#page=304) · [VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dcf1.z64 2415 5
python3 -B tools/check_dcache_dense_word_fine.py --check mailbox.bin
```

[Qualification](qualification/memory.md#dcf1-phase-cuts-in-the-512-line-sweep)

### First and second dirty allocation near a VI fetch window

#2415 profiles 2 and 3 collect DWT1. They use the DWS1 horizontal
windows, the fixed VI_CURRENT 192 edge, and the same target, victim,
scanout and store PCs. Each visit prepares twelve dirty victims and
primes through the original uncached target word. The sparse slots
remain NOPs and the dense slots retain the four `SW`s per line.
Separate visits close after one, two, and ten lines. The short cuts
stamp in the first slot after the requested prefix, before loop
control. The ten-line close follows the original loop branch and
delay slot and includes three additional control clocks.

The warmed path walks 0 through 80 NOPs in four-CPU-clock steps
after one fixed Count gate. The reverse pass adds one CPU clock
and reverses age, prefix, density and window order. Profile 3 begins
with that reverse pass. The raw packet retains the actual edge
brackets, two Count triplets, closing beam, RI and MI snapshots,
raw writeback and untouched victim witnesses, and final cache tags.
Scanout fetch timing is measured with refresh active and AI and SI
idle. Sample stores run after the issue, SYNC and ordered read cuts.

The decoder keeps each phase's signed visible-minus-closed and
dense-minus-sparse intervals. Prefix increments come from separate
visits and retain their common opening bracket when one exists.
These are CPU observations of a store miss and its successor. The
individual write-buffer and VI grant timestamps remain open.
[VR4300 manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2, data replacement](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dwt1.z64 2415 2
python3 -B tools/check_dcache_dense_word_phase.py --check raw.bin
```

[Qualification](qualification/memory.md#dwt1-first-and-second-dirty-allocation)

### Translate the horizontal fetch window before the next line

#2415 profile 4 collects DTX1. It uses the DWT1 warmed store image,
placements and one-, two-, and ten-allocation closes. In the
translated arm both H_START endpoints move 32 dots earlier
(`0x006c02ec` to `0x004c02cc`). The translated closed and visible
launches both move 123 Count ticks earlier. The span stays 640 dots
and each launch still uses the VI_CURRENT 192 anchor. On this setup,
32 dots represent 128 nominal video clocks, approximately 123 Count
ticks. DTX1 measures the resulting placement relative to the next
line rather than assuming the conversion locates an exact fetch or
refresh grant. [RCP VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The forward pass adds 0, 20, 28, 32, 36, 76 and 80 CPU clocks of
padding. The reciprocal pass adds one clock and reverses the
translation, window, offset, density and prefix order. At each
offset the four arms compare visible against closed at each launch
age. The decoder retains both measured opening brackets after
accounting for the shift, exact Count halves, closing beam and the
visible-minus-closed contrast for each translation. The difference
between the two independently timed short prefixes estimates the
second allocation's contribution.

The ROM checks the original window against the DWT1 bands. In the
translated window it checks ten-line contention separately at the
middle and late offsets and requires the closing beam to stay on
line 192. At offsets 32 and 36, plus one clock in the reverse pass,
it checks that the first close stays flat in both windows and
the second adds contention in the original window. The translated
second-line increments and ten-line contrasts at 0, 20 and 28
remain observations.

Before the trains, DTX1 surveys the 192 and 194 transitions and
brackets the first observed RI BANK change between them. It also saves
RI before and after each train. The timed store stream has no trace
writes or RI reads. The surveyed line period bounds the close
relative to the next line, while the beam sample after SYNC can also
confirm that a close occurred before the transition. The BANK samples
record parity and do not count refresh grants during the train.

#2522 is the compact Default case. It compares the four horizontal
arms with ten sparse allocations and 32 CPU clocks of padding.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dtx1.z64 2415 4
python3 -B tools/check_dcache_horizontal_translation.py --check mailbox.bin
```

[Qualification](qualification/memory.md#dtx1-horizontal-window-translation)

### Dense word stores with silent AI

#2432 (DWA1) uses the eight-store DWS1 loop and its dirty indexed
aliases at physical `0x406000` and `0x402000`. Within each comparison
the instruction addresses and CPU beam opening are shared by the empty
and occupied AI arms. Scanout uses `0x518000`. Silent PCM uses guarded
512-byte buffers at `0x624000` and `0x624800`.

The reciprocal scope sweeps the AI offer across one nominal eight-byte
period before the fixed launch. It compares a 16-line train with AI
enabled and empty or steadily playing a descriptor at DACRATE 1520.
A 512-line pair and short FULL pairs retain the same store
slots. The second descriptor stays queued throughout the FULL train.
Both horizontal windows use the same initial coordinates per pair
and normal refresh. Full-sweep comparison arms leave an intervening
field and keep the two observed RI bank snapshots for matching.
Default uses two short pairs per horizontal window. The two comparisons
keep matching beam coordinates within each pair and target the unchanged
LEN interval and a predicted decrement.

The sampler brackets two preceding public AI_LEN changes, then
samples AI_LEN and AI_STATUS on both sides of the timed region.
The inner store issue span, SYNC, closing beam read and ordered victim
read stay separate. The decoder distinguishes unchanged outer LEN,
a single decrement with publication projected inside the issue
interval, and unresolved edge samples. Public AI_LEN is a progress
witness. Its timestamps leave the exact RDRAM request clock unresolved.
The projection uses the observed preceding LEN edges. See the
[DACRATE clock control](ai.md#dacrate-and-sample-clock) for the
independent stereo-frame period.

The ROM checks FIFO state, source and destination guards, dirty tags,
absolute issue time, and the signed contrasts of phase-matched pairs.
The short pairs with an observed eight-byte AI_LEN step and the 512-line
pairs compare completion relative to the measured beam-edge intervals.
The 512-line check also requires matching RI snapshots. The decoder
retains each arm's absolute issue duration and signed issue delta.
The full sweep requires both unchanged LEN and an 8-byte decrement
with a single descriptor in each horizontal mode. The audio divider
keeps running across offers. If the initial 88 visits miss either
phase, the scope acquires successive beam-aligned pairs for that mode
across the appropriate AI offer delays. It records and scores every
pair with matching CPU placement. The version 2 packet keeps up to 16
additional pairs per horizontal mode.

Use `RUN 2432 00000001` and `RAW 2432` for the full sweep, or load the
same selector with `tools/scope_mailbox.py`.
[Packet decoder](../tools/check_dcache_dense_word_ai.py)

#### Empty-AI scanout prefix cuts

`RUN 2432 00000002` reuses the DWA1 store PCs, `0x406000` target,
`0x402000` victim and `0x518000` scanout. AI is enabled with an empty
queue throughout. Both horizontal windows use the same vertical settings
and enabled refresh. The reciprocal sweep takes independent terminal cuts
at 2, 4, 6, 8, 12, 16, 24, 32, 64, 128, 256, 384 and 512 lines. Each
visit seeds and checks all 512 dirty tags at entry. Only the loop bound
and last victim word address vary with the prefix. The ROM checks the
evicted victims, resulting target, untouched tail, scanout and AI guards.

The DWA1 CURRENT 190→192 bracket and +192 Count gate provide the phase
reference. A Count read in the final gate branch's delay slot keeps the
first SW at the original PC and resolves the launch half. The loop logs
no samples. The terminal sequence retains the issue close, SYNC close,
closing beam bracket and uncached victim read separately. SYNC does
not establish writeback visibility on VR4300. The victim read supplies
the data witness. RI reads bracket the overall visit, and recorded bank
values classify comparisons without identifying an individual refresh
grant. [VR4300 User's Manual §§4.9, 6.3.3, 11.3.2 and SYNC](https://hack64.net/docs/VR43XX.pdf)

The ROM grades individual issue bands, stable short quiet increments,
and signed visible-minus-closed issue time for common openings in the
same Count half and starting RI class. The decoder exposes those classes,
same-mode prefix increments and separate readback differences. The
readback at the first service edge and the visible 256-line issue time
remain observational. The latter shifts by about 45 Count within the
same observed opening class. The complete
52-visit scope needs independently settled fields and runs on demand.
Parameter 1 retains the original 512-line endpoint and parameter 0
retains the existing compact Default comparisons.

### Closed-H dirty streams and posted-store successor

**#2455 DSV1** crosses an empty vertical window with a passing one at
half-line 192. Both retain H_START zero, fixed VI origin
`0x418000`, NTSC timing, ordinary RI refresh and no active DMA. Each
128-, 512- or 1,024-line prefix stores four words per 16-byte line,
using two lines per loop with the eighth store in the branch delay
slot. The cached target begins at physical `0x406000`; its initial
dirty victims start at `0x402000`, 8 KiB away in the same device
interval. The second half of the 1,024-line prefix evicts its own
earlier stores. Indexed tag observations and the uncached victim
witness precede the explicit writeback of live target lines.

The copied worker is warmed before alignment. Setup loads finish
before the old/new VI_CURRENT poll. A Count-only gate and opening
triplet identify the CPU half-phase. The first Count closes the
prefix, with separate stamps after the optional three-store group,
first successor SW, remaining successor stores and SYNC. The
beam and ordered-RDRAM witnesses bracket the whole visit. RI
snapshots are taken outside the timed worker, without programming
refresh. The short edge visits also stamp the last allocating SW
in the two-line prefix and slide that window toward the next line.

#### First passing vertical line

#2455 profiles 2 and 3 collect DVT1. They program V_START before
launch and let VI cross the programmed boundary during the
uninterrupted DSV1 store loop. The start moves through half-lines
196, 198 and 200, one scanline apart. The empty start is beyond the
field, and the passing start is before the line-192 launch.
All five windows share V_END 511, closed H_START, the same V_TOTAL,
origin, pitch, dirty aliases and normal RI refresh.
[N64 VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VI half-line count](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osViGetCurrentLine.html)

The reciprocal matrix uses the DSV1 24- and 2,560-Count gates
after the measured opening edge. Each arm independently runs the
same warmed two-line, eight-store code through its selected prefix.
The packet keeps the opening and closing Count stamps, sampled
VI_CURRENT after SYNC, full tag and backing checks, and the
interval to the ordered RDRAM witness. Separate VI reads survey
edges 192 through 202 outside the timed runs. The decoder pairs
overlapping openings, differences the prefix times against the
empty window and retains the beam evidence for the changes between
prefixes.

#2527 is the compact case with the empty, passing and center
transition windows. It uses 300 and 352 allocations at the early
gate to close on the programmed start line and the following line.
The ROM checks that the transition adds little issue time on the
start line and adds a distinct cost by the selected close on the
following line. The full profiles check both conditions at all
three starts and both launch ages.
Compact visits select CPU/RCP opening phase 1 from the guarded DPC
reference. The opening triplet verifies the phase on every visit.
The compact DVT1 version 3 packet retains the reference Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvt1.z64 2455 2
python3 -B tools/check_dirty_vertical_transition.py --check mailbox.bin
```

#### Odd V_START crossover

#2455 profiles 4 and 5 compare V_START 196, 197 and 198 with the
same empty and sustained controls. Progressive VI_CURRENT reports
even half-lines. The independent survey brackets CURRENT 198 and
200 for each programmed start, while the timed dirty stream uses the
same worker, origin and victim addresses as the even sweep. Eight
prefixes per age cover the cuts before, near and after those edges.
The same ROM visits both orders. Profile 5 starts with the opposite
order to profile 4.

The ROM compares issue time against the empty window and between
starts at the selected interior cuts. The short cuts near the edge
retain their beam samples and signed timing differences. #2527 also
checks V_START 197 against its existing empty and 198 visits at the
300-allocation cut. [N64 VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VI half-line count](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osViGetCurrentLine.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvt1-odd.z64 2455 4
python3 -B tools/check_dirty_vertical_transition.py --check mailbox.bin
```

#### Sustained windows at the second and third VI edges

#2455 profiles 6 and 7 use DVT1's continuously empty and passing
windows and reverse the measurement order. The early cuts are 164,
168 and 176 allocations around CURRENT 196, and 244, 250 and 258
around CURRENT 198. Both original 512-allocation launch ages are
holdouts. Separate 250-allocation visits open from the previous
scanline or later on CURRENT 192, placing the final allocation on
opposite sides of CURRENT 198.

The runner guards both Count halves against an independent DPC-status
CPU/RCP phase reference before VI setup. Each run retains a BANK bracket
from before launch, an observed opening, and the next CURRENT edge
in the same field after SYNC. A separate scanline survey supplies the
cadence used to project earlier edges from that observation. The ROM
compares only overlapping opening brackets at the same guarded phase.
The BANK observations track refresh timing and allow a skipped BANK
transition. [VR4300 Count register](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

The ordinary arms keep the original dense loop. In a separate visit
the same loop exits one pair early and a fixed terminal pair brackets
the last allocating SW. The Count close and the SYNC bracket are
recorded for both arms. The terminal arm retains the full payload,
dirty-tag and eviction checks. The ROM scores the terminal arm's
effect on issue time, the last-allocation and drain placement in the
separated controls, and each window's absolute issue time and changes
between adjacent cuts. The timestamps describe CPU observations of
the store and drain. [VR4300 dirty writeback and line allocation](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvt1-sustained.z64 2455 6
python3 -B tools/check_dirty_vertical_transition.py --check mailbox.bin
```

On original NTSC hardware, the 250-allocation passing-window excess
peaked at 96–105 Count at the original opening and fell to 54–67 at
258. In the separate later 250-allocation control it was 54–68 Count.
The empty-window issue time rose from 8,867–8,869 to 8,904–8,911 Count
between the two 250-allocation openings. The passing-window issue
times stayed within 8,963–8,972 Count and the bracket around SYNC was
one Count wide in every visit. The separated controls placed the last allocation,
prefix close and SYNC on either side of CURRENT 198. At the original
250-allocation opening, the last allocation's bracket overlapped that edge.

#### Last allocation at CURRENT 198

#2455 profiles 8 and 9 compare empty-window prefixes of 248, 249, 250
and 251 allocations at the original +24 Count gate. The guarded CPU/RCP
half, address stream, BANK survey and closing beam observer are shared
with profiles 6 and 7. The 250-allocation passing window controls for
the cost of changing the vertical window.

Pairs of lines execute at the original loop PCs, including the fixed
branch and delay slot. An odd prefix falls through from its final pair
to four stores on the remaining line. Each ordinary prefix closes
with Count after its last store. Independent 249-, 250- and
251-allocation visits bracket the final allocating SW. The separate
250-allocation launch shifts retain their actual opening intervals and
signed issue changes. The ROM scores the stable endpoints and the
matched final-store brackets. The shifted cuts remain observations.
[VR4300 dirty writeback and line allocation](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvt1-third-edge.z64 2455 8
python3 -B tools/check_dirty_vertical_transition.py --check mailbox.bin
```

The original NTSC console added 31–37, 34–38 and 71–79 Count across
the three adjacent prefixes. The independent last-store brackets
were 31–33 Count at 249 and 250 and 70 Count at 251. The 251 bracket
overlapped CURRENT 198, and the ordinary close was after that edge.
The shifted 250 openings changed the measured span by −11 to +4
Count across the two cold schedules. The pinned ares build placed
the long store bracket at 250, while Mupen64Plus placed it at 251.

#### Register-only spacing before the last allocation

#2455 parameters `0a` and `0b` use the same empty vertical window,
closed H_START, dirty addresses and +24 Count launch as the third-edge
scope. They run 249, 250 and 251 allocations with 0, 4, 8, 16 or
32 Count of NOPs before the last allocating SW. The 248-allocation
cut uses 0 and 32 Count and starts that last store earlier relative
to the edge. The reciprocal visits cover both Count halves at the
original guarded DPC relative phase.

The complete pairs run at the original loop PCs. The final tail
executes any remaining penultimate row and jumps into a warmed NOP
sled that ends at the same final SW PC for every treatment. Independent
terminal visits replace two fixed NOPs with Count reads. The ordinary
close and the terminal SW bracket are compared separately. A third
observer measures RI BANK changes from CURRENT 192 with no dirty
stream. Its brackets are relative to its own field and provide a
refresh phase reference for the timed visits. They do not identify an
individual grant inside a store bracket. The VR4300 specifies that a
dirty victim can occupy the write buffer while the refill proceeds.
The time to obtain RDRAM service is empirical.
[VR4300 User's Manual §4.9 and §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvt1-terminal-gap.z64 2455 0a
python3 -B tools/check_dirty_vertical_transition.py --check mailbox.bin
```

### Posted stores inside a dirty replacement train

**#2843 DPT1** uses the DSV1 setup and the same eight cached stores per
iteration. The first store to each 16-byte line replaces a dirty victim
8192 bytes away. After 128 of 256 allocations, a fixed slot issues three
uncached word stores to the primed sink at `0x601dc0`. The sham executes
three NOPs at the same PCs. The full profile crosses both with a
384-Count register-only dwell before the next allocation. This separates
store issue from the first successor allocation and lets pending stores
drain without any additional memory requests.
[VR4300 User’s Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§§12.5.3–12.5.4](https://hack64.net/docs/VR43XX.pdf#page=304) ·
[SYNC, p. 524](https://hack64.net/docs/VR43XX.pdf#page=524).

With demand and victim at `0x406000` and `0x404000`, the split falls
on their next 2 KiB address boundary. Moving both starts by 32 lines
puts the split in the page interior and moves the boundaries to
allocations 96 and 224, indexed from zero. H_START stays zero and normal
RI refresh remains enabled. Both vertical modes use the same scanout
origin. The test checks cache tags before and after the train and
verifies victim writebacks, the flushed target, the sink and the
surrounding guard words.

Default crosses both placements with V passing and empty at the early
gate. Select `RUN 2843 00000001` for both Count gates, both orders, and
the dwell crossover. Export either profile with `RAW 2843`. Count
stamps stay in registers until both halves are complete. The packet
includes CURRENT brackets, RI bank observations before launch and the
next CURRENT edge after the train. The independent full-profile VI
survey supplies the period for projecting intervening scanline edges.
The ROM scores each admitted pair's posted issue, first successor and
second-half contrasts, along with the absolute train timings.
[Original-console qualification](qualification/memory.md#dpt1-posted-words-inside-the-dirty-train).

```sh
python3 tools/check_dirty_posted_train.py raw.bin --check --json
```

#### Allocating-store crossing

Select #2843 parameter 2 for the aligned train. The early window
sweeps 13 launches spaced three Count apart around the first DPT1
launch. It taps prefixes of 78–85 completed allocations. The later
window taps prefixes of 163–167 at two launch ages, with sham and
posted midpoint stores. Empty and passing V use both traversal
orders, with H_START closed and normal refresh.

The DPC sampler provides the CPU/RCP origin before final cache
preparation. The legacy launch programs VI compare 192 after the
RI BANK history sampler reaches CURRENT 190. Its six-CPU-clock
Cause poll accepts an interrupt already pending from the previous
visit. The recorded 190 and 192 at launch are programmed labels.
The terminal and following CURRENT reads give the public beam
reference. The aligned wait advances in whole CPU/RCP periods.
RI and VI reads stay outside the timed store train.

The actor uses the original allocation/store loop, with one
eight-allocation window at fixed PCs. Each allocating store in
that window has two fixed slots. Only the selected slot pair
reads Count, immediately before and after the next allocating
SW. The rest of the train continues to the terminal stamp.
The slots and the branch into the window add a fixed amount of
work relative to ordinary DPT1.

DPX1 scores the returns at zero-based indices 78–81 for programmed
ages 49 and 76 Count. Empty and passing V are paired within each
order on their realized compare openings at DPC-relative phase 4
and half 0. The long return belongs to index 80 in empty V and
79 in passing V at age 49. At age 76 both move one index earlier.
The ROM grades the short and long bands and the signed
passing-minus-empty returns. Both RI BANK states use the same
bands. The raw packet retains the sampled BANK edge and every
tap, including the intermediate ages at which neighboring
allocations can share the hold. The CPU-side brackets date the
prefix and following allocation. A separate bus witness would be
needed to assign the cost to an individual refill or victim-write
grant. The full sweep runs on demand.

[VR4300 User’s Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)
[Original-console qualification](qualification/memory.md#dpx1-allocating-store-crossing)
[Scored landmarks](qualification/memory.md#dpx1-first-line-landmarks)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpt-crossing.z64 2843 2
python3 -B tools/check_dirty_train_crossing.py --check mailbox.bin
```

#### Allocating acceptance and the following dirty miss

Parameter `7` (DPB1) runs the DPX1 early window at the same warmed
allocating-store PCs. It separately terminates just before tap 79,
just after tap 79, before the following allocating store at tap 80,
and just after tap 80. The two tap-80 endpoints are measured with
zero and 24 additional CPU clocks of resident work. The branch to
the 24-clock pad retains the final store in its original delay slot.
Both gap arms reach the following allocating store at the same PC.
The quiet control uses the same window at taps 63 and 64.

Each patched prefix takes one terminal Count reading. Two further
taps resolve the Count half after the cut. The epilogue completes
any remaining words in the allocated line, brackets public VI
CURRENT and drains the last victim. The ROM retains the original
readback and tag checks for the completed prefix and the untouched
suffix. The clean-victim control loads the same physical donor
line from preseeded backing, while the immediate neighbors use
the usual dirty preparation. It retains the cached word and all
three D-cache tags. Index Load Tag reports the same valid state
for a clean or dirty line, so the load-only preparation establishes
the clean condition.
[VR4300 User’s Manual §5.4.8](https://hack64.net/docs/VR43XX.pdf#page=155)

The base DPX1 no-dwell image supplies the age-49 controls for empty
and passing V. The legacy terminal cuts span ages 46, 49 and 52.
The fresh-Cause arms witness an old pending interrupt at CURRENT
190, acknowledge it, witness a low, and then wait for the compare
at 192. Both modes keep H closed, preserve the DPC-relative opening
phase and Count half, and retain the preceding RI BANK edge.
The raw packet also retains the public line bracket reconstructed
from the next observed VI edge and the independent six-line survey.

In the fresh empty-V arms, age 49 is early. At age 172 the first
allocating return still matches that control, and the extra time is
first visible at the second allocating return. Adding 24 CPU clocks
before that miss consumes most of the remaining wait. At age 214
the first allocating store itself takes the extra time. Individual
cut bands and matched signed deltas grade these cases. The legacy
boundary and the delayed age-148 successor retain their ordered
observations through the crossing aperture. Pairs use the same
DPC phase and overlapping Cause and public-line brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpt-allocation-cuts.z64 2843 7
```

[VR4300 User’s Manual §§4.9, 6.3.3 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Original-console qualification](qualification/memory.md#dpb1-allocating-acceptance-and-the-following-dirty-miss)

#### Terminal cuts at the next VI edge

Select #2843 parameter 3 for the aligned short-age train. DPH1 uses
the legacy DPX1 Cause bracket and DPC-relative phase 4,
with a programmed launch age of 42 Count to clear the phase selector.
The midpoint still issues three uncached stores or three NOPs.
Immediately after allocation 160 a register-only pad shifts the
remaining train by 0, 6, 12, 18, or 24 Count. The cut completes
allocation 162–172 and branches to the terminal drain before the
next allocating store. Each posted/sham pair uses the same installed
PCs, pad and cut. Both V windows run with H closed and refresh enabled.

Count reads bracket the pad and the last allocating SW. The post-cut
CURRENT bracket and the preceding RI BANK aperture are outside the
timed train. The ROM checks the dirty tags and payload of the completed
prefix, the untouched backing and sink guards, and the realized timing.
It checks where the long allocating return lands at +6 and +24 Count
in empty V, and at zero and +24 in passing V. The other settings and
additional prefix timings record the crossover and subsequent issue
spacing. At zero in empty V, a sham cut at 164 can return quickly
even when the opening VI brackets agree.
The VR4300 can resume execution while dirty data is waiting in its
write buffer, so the Count brackets date the CPU-visible delay.
[VR4300 User’s Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)
[Original-console qualification](qualification/memory.md#dph1-terminal-cuts)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpt-hold.z64 2843 3
python3 -B tools/check_dirty_train_crossing.py --check mailbox.bin
```

#### Early dirty allocation and first VI collision

Select #2843 parameter 4 for DPE1. Empty and passing V run in
reciprocal order at programmed ages of 42 and 138 Count from
the same legacy Cause bracket. H stays closed and refresh
stays enabled. The DPC-relative opening is phase 4, with both Count
half witnesses and the preceding RI BANK bracket retained.

The sham cuts finish allocations 1, 64, and 81 through 85 before
the midpoint. The first SW is at the original DPH1 PC, with a Count
read in the next slot. For the later cuts the original actor runs
up to allocation 62 or 80. Its existing fall-through and two NOPs
enter a fixed warmed window at a cost of one six-clock RCP period.
Each unobserved pair keeps the eight stores and the original
branch and delay-slot cadence. The selected allocation alone
gets the opening and closing Count reads. Empty and passing V
use identical code and addresses at each cut.

The packet separates launch-to-tap prefix, allocating SW return
and terminal close. It retains the Cause and public CURRENT brackets
separately. The decoder reports passing-minus-empty
and identifies pairs with overlapping RI BANK intervals. The
cartridge checks the completed prefix, untouched suffix, victim
publication, sink, and guards. Count measures CPU-visible timing,
including any wait for a dirty replacement to progress.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)
[Original-console qualification](qualification/memory.md#dpe1-early-dirty-allocation)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpt-early.z64 2843 4
python3 -B tools/check_dirty_train_crossing.py --check mailbox.bin
```

#### Clean and dirty donor transitions

Select #2843 parameter 5 for DPM1. The aligned 64-line prefix
keeps the DPE1 target and donor addresses and primes the same
target page. H_START is closed, V is empty, and refresh is
enabled. The DPC origin selects phase 4 from the legacy Cause
bracket. The two launch ages are 42 and 138 Count.

Each quartet visits CC, DC, CD and DD, where C is a clean
resident donor and D is a dirty one at the same physical
address. Reciprocal traversal reverses the sequence. Both
preparations give the cached line identical contents. Only a
dirty donor starts with a different backing marker. The
load-only third donor is the fixed witness for what carries
past allocation two. Index Load Tag checks residency and
physical tags, and the backing markers verify publication.

Fixed Count slots bracket the first three allocating stores.
The first pair still issues all eight stores. A branch after
allocation one adds either zero or 96 Count of register-only
padding and reaches the same second allocating SW. The ROM
checks each return, both return-to-return intervals, the
64-line close, and the signed donor contrasts at matched
openings. A dirty donor leaves a wait at the following SW.
The added gap reduces the first-to-second cost while the
second-to-third cost persists. RI BANK and CURRENT witnesses
are sampled outside the timed interval.
[VR4300 User's Manual §§4.9, 5.4.8 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)

The donor differences are exact when both members of a pair
realize the opening Count half and their prefixes clear refresh.
The ROM projects the saved BANK bracket forward using stock
NTSC horizontal timing and includes the entire donor prefix in
the clearance check. The original one-Count allowance applies
when that bracket leaves refresh unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpm1.z64 2843 5
python3 -B tools/check_dirty_train_mixed.py --check mailbox.bin
```

#### Donor transitions during 320-wide scanout

Select #2843 parameter 8 for DPM2. It runs the same four donor
preparations with the target and victim backing guards intact.
A fourth stamped allocation observes what remains after the
third return. The third donor is clean and the fourth donor has
the same preparation in every visit.

The scanout surface moves between the target's 1 MiB bank and
the adjacent bank. The fixture uses a 320-wide NTSC AA0 line
with visible H, closed H with a passing V window, and empty V
with H open. Both banks and all three VI modes are tested at
768 and 1,500 Count from a fresh VI compare. The actor observes
Cause.IP2 pending at the preceding line, acknowledges it, and
checks for low before gating from the fresh compare and the DPC
phase-4 origin. RI BANK clearance covers all four allocations.

The empty-V and closed-H controls score each of the four returns
and the enclosure from the third issue through the fourth return.
The fully visible line retains the same data and fixture guards
and reports its return timings as observations. The per-allocation
intervals show whether a change first affects the opening return or
appears after a dirty donor.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpm2.z64 2843 8
python3 -B tools/check_dirty_train_mixed.py --check mailbox.bin
```

#### VI source-page turns during early dirty allocations

Select #2843 parameter 6 for DPR1. All visits use the DPE1 allocating
worker, target, dirty donors and terminal cut. The cuts are allocations
1, 64 and 81–85 at programmed ages of 42 and 138 Count. H stays closed,
refresh stays enabled and VI uses the same NTSC filter mode and
640-byte stride.

The launch programs a pending VI interrupt at CURRENT 188. After the
BANK history reaches 190 it samples Cause.IP2 high and reads CURRENT,
arms compare 192, acknowledges the pending interrupt, and samples
Cause.IP2 low. The same six-clock Cause poll then waits for a fresh
rise before the phase-4 launch. The ROM checks the pending, clear and
fresh witnesses and projects public line 192 from the post-cut CURRENT
edge and an independent six-edge survey. DPR1 and the legacy DPE1
control therefore have separate launch references.

The four origins are in one initialized scanout buffer and one 1 MiB
bank interval. Each runs in empty and passing V. The origin, V window
and cut order are traversed in both directions. The slot geometry uses
the [VRW1 source-page model](cpu.md#closed-h-vi-and-the-last-open-ram-row).
The third tap's last eight-byte beat starts 24 bytes into the tap.

| Origin adjustment | Tap starts at line 194, relative to the first tap's page | Line 194 geometry |
| ---: | --- | --- |
| 0 bytes | 128, 768, 1408 | DPE1 baseline within one page |
| +608 bytes | 736, 1376, 2016 | All taps within one page |
| +616 bytes | 744, 1384, 2024 | Third tap crosses the page |
| +640 bytes | 768, 1408, 2048 | Page turn between the second and third taps |

All four origins retain the same final fetch page at line 192. Its taps
start at offsets 1536, 2176 and 2816 in the baseline. In the three
translated arms they start within the final page. Empty V uses each origin
with identical CPU setup. The packet keeps the compare and public
CURRENT brackets, DPC origin, Count half, and the preceding and terminal
RI BANK observations. RI reads stay outside the timed allocation path.

For the +42 Count launch, the ROM checks the long return at allocation
84 with V passing and 85 with V empty. At +138 the next line arrives
earlier in the train and both long returns occur at allocation 82. The
test grades each visit's return in its own window and checks the
additional wait across the three translated passing-V layouts.

The decoder reports Count from launch to the selected SW, Count across
that SW, and the whole cut through the terminal close. Its origin
contrasts subtract each layout's empty-V sham before comparing passing
V and report the same-BANK subset. These brackets identify where time
accrues in the CPU stream. They leave bus request ownership unresolved.
[VR4300 User's Manual §§4.6.6–4.6.7 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[Original-console qualification](qualification/memory.md#dpr1-fresh-compare-and-vi-page-turns).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpr1.z64 2843 6
python3 -B tools/check_dirty_train_crossing.py --check mailbox.bin
```

### Short posted tail and hit spacing

**#2456 DSV1 posted tail** uses a 64-line dirty prefix at the early
gate. Three NOPs, three uncached SW or three prewarmed cached SW
occupy the same slots before the fixed branch and two further dirty
lines. The three stores use the same physical words at `0x601dc0`
in a different device interval. Their backing is sampled in assembly
after the last elapsed-time and beam stamps, before C cleanup can
evict the cached sink. The payload and neighboring guards are then
checked after writeback. The separate Count cuts can resolve a cost
carried onto the successor without locating the exact RDRAM bus
turn inside the window.

**#2457 DSV1 hit spacing** uses 64 dirty replacements with three hot
stores after each allocation. The 24 NOPs are split around the hot
stores, leaving each group and the branch at the same program
offset. The stores either merge into the just-filled line or hit a
separate prewarmed line at `0x601dc0`. Victims start at
`0x402000` or `0x602000`, with the same low 13 address bits in the
two device intervals. Both cases use the same target and instruction
addresses. The comparison measures issue across the 64-line train
and tests whether any recovered time depends on using the
just-filled line.

The VR4300 supports buffered uncached writes and a dirty victim
held behind the allocating read. The documented buffer capacity
and ordering motivate the successor cut. They leave memory service
around an N64 scanline edge to measurement.
[VR4300 User's Manual §4.9](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=120) ·
[§11.3.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=280) ·
[§§12.5.3–12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=304)

`RUN 2455 00000001` selects the reciprocal matrix, including the
posted tail, the short edge sweep and the 0/24, 1/23, 2/22 and 4/20
hit spacings. Export with `RAW 2455` or select the parameter in a
cold mailbox ROM. The Default rows take the early length matrix,
one posted triple and the 0/24 and 1/23 hit cohorts.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsv1.z64 2455 1
python3 -B tools/check_dcache_dirty_vertical.py --json mailbox.bin
```

### Posted word admission after a dirty victim

**#2464 DPA1** isolates DSV1's last allocating store and first
dirty successor. The targets are physical `0x4063f0` and `0x406400`,
with prepared victims at `0x4023f0` and `0x402400`. The uncached
sink stays at `0x601dc0`. The copied, warmed worker starts at
`0x801d0000`. The predecessor SW is at `0x801d02bc`, the seven
posted slots start at the DSV1 address `0x801d02c8`, and the
successor SW is at `0x801d02ec`.

The seven slots contain zero to seven aligned word stores and
NOPs. At three, four and five stores, additional arms shift one or
two NOPs from after the stores to before them. The predecessor
victim is clean or dirty and the successor victim is always dirty.
The same two Count brackets separate posted-store admission from
the first successor allocation. Adjacent MFC0 pairs recover the
half-Count at boundary stamps, so each interval is reported in CPU
clocks. The six CPU phase classes use Count modulo three and the
observed half. The packet also keeps the raw RI and beam brackets
for comparing openings.

Every visit uses closed H_START and an empty vertical window with
normal refresh, AI idle and the other DMA engines quiet. A rising
RI bank edge anchors the Count-only opening so the full reciprocal
matrix can run in Default without waiting for a specific half-line
on each visit. The timed stamps stay in registers through the
successor, and tag, backing, payload and guard checks follow the
timed window. The ROM scores the absolute intervals and the
dirty-minus-clean difference after subtracting each victim's
matched zero-store control. The decoder also reports signed
adjacent-length and leading-slot contrasts.

The outgoing write buffer and dirty replacement rules motivate
timing both windows. The source of the measured stalls within the
RDRAM transaction remains unresolved.
[VR4300 User's Manual §4.9](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=120) ·
[§11.3.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=280) ·
[§§12.5.3–12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=304) ·
[Matched DPC-phase control #1514](rdp.md#cpu-posted-stores-at-matched-dpc-phases)

`RUN 2464` and `RAW 2464` run and export the same 336-visit matrix
over USB. The cold mailbox also exports the exact same layout.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpa1.z64 2464
python3 -B tools/scope_mailbox.py extract mailbox.bin dpa1.bin --rom dpa1.z64
python3 -B tools/check_dcache_posted_admission.py --json dpa1.bin
```

[Original-console qualification](qualification/memory.md#dpa1-posted-word-admission-after-a-dirty-victim)

#### Three posted words with a hot gap

**#2464 parameter 1 (DPG1)** reuses DPA1's dirty target pair at
`0x4063f0` and `0x406400` and its separate KSEG1 sink at physical
`0x601dc0`. A read opens the sink row after the rising RI BANK
transition. Each visit either posts three adjacent words to that row
or executes three NOPs. The predecessor, three post slots, and
successor stay at fixed PCs across the sweep. An indirect jump into a
warmed NOP suffix selects the gap. The 64-NOP cut provides a drained
reference. A limited second set inserts 64 hot NOPs before the first
post to give the predecessor time to settle.

The worker records Count in registers from the predecessor opening
through the post close, successor offer, and successor return. Adjacent
Count reads recover the boundary halves. The gap labels count added
NOPs. The stamp pair and redirect contribute another four CPU clocks
from post close to successor offer, and the successor store follows
the offer pair. The ROM checks the actual gap and scores post
admission and successor latency separately. It compares each posted
arm with the NOP arm from the same pass, phase and RI aperture.

H_START is closed. VI crosses an empty field before the fixture stops
scanout, and the beam readings must agree across the measurement.
Refresh stays enabled. The fixture calibrates a DPC Count origin
before preparing the cache lines, then checks all six opening phases
relative to that origin. Each visit also checks the RI bracket, sink
prime, cache tags, victim backing, store data and guards. The compact
Default selection keeps the original DPA1 matrix.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpg1.z64 2464 1
python3 -B tools/scope_mailbox.py extract mailbox.bin dpg1.bin --rom dpg1.z64
python3 -B tools/check_dcache_posted_admission.py dpg1.bin
```

[Original-console qualification](qualification/memory.md#dpg1-successor-timing-after-three-posted-words)

### Posted words and successor page placement

**#2472 DPP1** crosses the successor and posted-store sink addresses at
DPA1's warmed SW and Count PCs. The predecessor still allocates physical
`0x4063f0` over a clean or dirty victim at `0x4023f0`. The second
victim at `0x402400` is always dirty. Every successor maps to the same
D-cache index.

| Role | Physical address | Relation to the predecessor |
| --- | --- | --- |
| Original successor | `0x406400` | Same 2 KiB page |
| Local successor | `0x408400` | Different page in the same 1 MiB region |
| Remote successor | `0x606400` | Different region, same low address bits |
| Original sink | `0x601dc0` | Different region |
| Local sink | `0x407dc0` | Different page in the same region |

The sink stays at the same cache index across placements. The worker
primes the chosen sink in every visit, including the zero-store control.
The signed sink interaction subtracts each sink's own zero-store
control to account for that preparation. Physical regions describe
the exercised addresses without assuming RDRAM bank wiring.

The seven issue slots contain 0, 1, 3 or 5 adjacent uncached SWs and
trailing NOPs. The video gate, RI anchor, I-cache prefill, register-only
stamps, data and tag guards are shared with DPA1. The packet retains the
three absolute CPU-clock intervals and their sum, with the Count stamps
and RI brackets needed to compare each forward or reverse visit. The
ROM scores the absolute spans and signed page, sink and dirty-victim
effects after acquiring the visits. Default runs both orders at all
six measured CPU phases.

The VR4300 write buffer can admit an uncached word while the external
transfer is pending. A dirty replacement also uses that buffer. The
documented store-miss sequence and external write protocol motivate
scoring admission separately from successor return. The request edges
on the RDRAM bus remain unobserved in this test.
[VR4300 User's Manual §4.9](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=120) ·
[§11.3.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=281) ·
[§12.6.3](https://hack64.net/docs/VR43XX.pdf#page=309) ·
[DPH1 dirty refill and page handoff](cpu.md#dirty-refill-return-and-page-handoff)

`RUN 2472` and `RAW 2472` select and export the 576-visit matrix.
The cold mailbox can export the same matrix.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dpp1.z64 2472
python3 -B tools/scope_mailbox.py extract mailbox.bin dpp1.bin --rom dpp1.z64
python3 -B tools/check_dcache_posted_admission.py --json dpp1.bin
```

[Original-console qualification](qualification/memory.md#dpp1-posted-words-and-successor-page-placement)

### Sixth posted word after a cached store

**#2479 DSO1** uses DPA1's predecessor and successor at
`0x801d02bc` and `0x801d02ec`. The predecessor at physical
`0x4063f0` can hit its prepared line, allocate over the clean
`0x4023f0` victim, or be a same-slot NOP with the hit's cache
preparation. An unchanged successor SW at `0x406400` replaces
the dirty line at `0x402400`. The seven warmed slots from
`0x801d02c8` contain right-aligned trains of 0, 5, 6 or 7
uncached SWs. Nonempty trains share the final store PC.

The sink is `0x601dc0` or `0x407dc0`. The local address is
in the demand's 1 MiB region on a different 2 KiB page, matching
DPP1's address contrast. After the RI edge and before the
Count gate, one uncached LW primes the selected sink page or
the next page in the same region at `0x6025c0` or `0x4085c0`.
Both use the same load PC. The packet keeps its opening, return
and data, along with the RI, VI and half-phase Count evidence for
the timed sequence. The earlier read changes the requested page,
and its survival until the burst is a measurement question.

The observer keeps three register-only Count intervals and their
sum, in CPU clocks. The sum excludes the two separating Count
stamps. DSO1 pairs visits on the actual RI-relative opening and
predecessor half phase. The decoder also keeps downstream phases
and reports signed 6-minus-5 contrasts and the predecessor, sink
and earlier-page interactions. Tag, backing, payload, guard and
quiet-device checks follow the timed windows. The ROM restores
the fixture's video and AI state.

The six-phase parameter 1 visits all treatments in both orders.
Default uses phases 0 and 3 with the same crossed treatments.
The write-buffer and store-miss description motivates the
separate admission and successor windows. CPU timestamps alone
leave internal buffer occupancy unresolved.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280) ·
[§§12.5.3–12.5.4](https://hack64.net/docs/VR43XX.pdf#page=304)

```sh
# USB: RUN 2479 00000001, then RAW 2479
python3 -B tools/scope_mailbox.py select accu64.z64 dso1.z64 2479 1
python3 -B tools/check_dcache_posted_origin.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/memory.md#dso1-sixth-posted-word-after-a-cached-store)

## Mixed store allocations on a short record stream

OMS1 (**#2430**) starts at physical `0x1bc120` and advances
`0x260` per record. The clean and dirty controls prepare
same-index victims at `0x1cc120` in the same 1 MiB region. The
resident control warms the target indices. VI uses the separate
region at `0x22ed80` with 320-wide NTSC RGBA16 AA0 geometry.
The two modes use the same passing vertical window and start
from half-line 192 with a fixed late horizontal opening.

| Retired slot | Mixed store | Offset |
| ---: | --- | ---: |
| 1 | SH | `0x7c` |
| 42 | SH | `0x08` |
| 46 | SW | `0x10` |
| 58 | SWC1 | `0x28` |
| 64 | SWC1 | `0x30` |
| 109 | SW | `0x58` |
| 111 | SH | `0x40` |

One SW control retains the addresses and uses the same 32-bit
payload in the touched word. The contiguous control keeps the
slots and uses offsets `0x00` through `0x60` at 16-byte stride.
The loop uses a fixed 184-slot body with warmed register-only
fillers, the same branch and stride update, and no timed stack
or report writes. The full matrix runs 1, 8 and 16 records at
two Count phases in reciprocal order. Default runs the 1- and
8-record dirty mixed and same-offset SW controls in both modes.

The packet records Count on the last record's first-store
successor, on either side of its final store, and at the end of
the body. The opening and body close triplets give exact CPU-cycle
spans. After SYNC, an uncached read brackets when the last victim
word is observable in RDRAM. The read supplies a visibility upper
bound and leaves the new target lines resident. The guest checks
the returned marker, position-specific tags, victim backing words,
the halfword merge and neighboring data before exporting the packet.
At a miss, the VR4300 retrieves the line for the store merge and
services the outgoing dirty line separately.
[VR4300 User's Manual §4.6.7 and §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 oms1.z64 2430 00000001
python3 -B tools/scope_mailbox.py extract mailbox.bin oms1.bin --rom oms1.z64
python3 -B tools/check_object_reset_store.py --json oms1.bin
```

Use `RUN 2430 00000001` and `RAW 2430` for the same full
packet over USB.
[Original-console calibration](qualification/memory.md#oms1-mixed-record-stores)

### PI source contention after a guarded transfer offer

**#2524 (PRC1)** times one dependent uncached LW at physical `0x1b6480`
following a PI length store or a same-slot NOP. An outbound eight-byte
PI_RD_LEN offer uses the isolated `0x04000000` sink and saves, guards,
and restores the original #1288 SP DMEM words. The inbound PI_WR_LEN
control reads eight header bytes from `0x10000000` into the guarded
RDRAM line. Outbound writes use only the isolated sink.

Each treatment uses `0x1b64c0` (same 2 KiB page as the CPU load),
`0x1b6cc0` (another page in the same 1 MiB address region), or
`0x2364c0` (another 1 MiB region). These placements describe physical
addresses without assigning device banks. The installed worker warms its
fixed code at `0x801d1000`, reads a rising RI bank edge, and primes the
CPU page via `0x1b6484`. VI crosses an empty vertical window and stops
before the measured activity. The SP stays halted and AI, SI, and DP
remain idle. Refresh stays programmed normally. No RI reads occur
between the PI offer and the CPU or IRQ cut.

The fixed LW and its dependent use precede a second Count triplet.
The triplets recover elapsed CPU cycles and the half-Count at each end.
Separate visits bracket raw MI.PI with no CPU LW. The report keeps that
completion aperture separate from the CPU offer and demand. See the
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
for Count and [§12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305) for
uncached reads.

Default uses the 0, 16, 64, and 512 CPU-clock gaps. RUN parameters `1`
and `2` add 8, 32, 128, and 256 clocks and run the full matrix in
opposite orders, with the same two offer phases in each. The ROM scores
each no-DMA span and the paired outbound RD_LEN timing. The inbound
WR_LEN timing remains diagnostic because it includes the cartridge's
ROM response. Decode the mailbox or extracted packet with
`tools/check_pi_read_source.py`. Signed contrasts subtract the no-DMA
timing from the same placement, gap, and phase.

#### PRC2 outbound source admission by CPU access class

**#2524 parameters `3` and `4`** keep PRC1's eight-byte transfer,
isolated sink, offer PC `0x801d1204` and demand PC `0x801d1a40`.
The worker invalidates the clean demand line, then preloads it in the
hot-hit treatment. A final uncached read of `0x1b6484` establishes the
CPU's RAM page. The dependent LW at the original PC reads `0x1b6480`
through KSEG1 for the word probe or KSEG0 for the cold refill and hot
hit. Each access class has matched RD_LEN, WR_LEN and sham visits.

The quiet DPC reference fixes adjacent CPU launch phases 0 and 1.
The rising RI BANK bracket gates each offer, and the Count triplets
verify the actual offer phase and demand opening. CPU opening is
15 clocks plus the programmed pad. Separate trips sample raw MI.PI
or Cause.IP2 with the CPU demand absent. Those trips isolate the later
interrupt bracket from the early demand and use all three PI treatments.
The ROM checks the PI cursors and ACK, source and destination guards,
and both restored SP DMEM words.

The CPU grade uses the measured demand phase modulo three relative to
the DPC origin. The two Count halves at each residue predict the same
sham and WR_LEN spans. The word spans are 36, 35 and 36 CPU clocks,
and the clean refill spans are 38, 37 and 37. The primed hit takes
four clocks. The Count half identifies the opening and the dependent
use observes critical-doubleword return. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164),
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

Before settling to the sham span, the RD_LEN word returns 65 CPU
clocks after the recorded offer. The refill returns at 66 or 67 for
launch phase 0 or 1. The other-page placement shifts each of these
returns by another 15 clocks. For each load triple, the ROM checks the
three absolute spans and the signed RD_LEN and WR_LEN differences
from sham. The capture reports functional flags and separate CPU load
and IRQ timing results.

**#2866** checks the same-page pads 0, 8, 13, 14 and 16, the other-page
pad 0, and the separate interrupt observers in Default. The full
profiles use pads 0, 1, 7, 8, 9, 13–17 and 24 on the same page and 0,
8 and 16 on the other page. Both profiles include both reciprocal
phase visits. The original #2524 Default and parameters 1 and 2 retain
the longer one-word and placement sweep. Decode the PRC2 mailbox with
`tools/check_pi_read_admission.py`.

[Console qualification](qualification/memory.md#prc2-outbound-pi-source-admission)

#### PRC3 outbound PI source length and row clipping

**#2524 parameters `5` and `6`** use the same PI sink `0x04000000`,
offer PC `0x801d1204`, and uncached dependent load at `0x801d1a40`.
The source at `0x1b6500` is aligned to 128 bytes. Lengths of 8,
128, 129, 136 and 256 bytes at that address are compared with
128 bytes at `0x1b6502` and at `0x1b67f8`, eight bytes before a
2 KiB boundary. The CPU load address stays at `0x1b6480`. A
matched NOP offer supplies the idle comparison for every shape.

The sampler saves and restores the first 272 bytes of halted SP
DMEM, covering the entire possible transfer and its trailing guard.
The cartridge destination stays within the original sink aperture.
That interval is outside the cartridge-side decode of the
[SummerCart64 PI map](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/01_memory_map.md).
The eight-byte ROM-read preflight uses PI_WR_LEN. Source words,
surrounding scratch, the demand line, both final cursors, PI ACK,
and the protected DMEM image are checked after the isolated visit.

The quiet DPC origin and rising RI BANK bracket from PRC2 gate
adjacent offer phases. Early cuts use the original NOP runway.
Later cuts first wait in registers and then use the same runway
to reach the selected CPU-clock opening. The Count triplets check
the realized opening and dependent return. Separate MI.PI and
Cause.IP2 visits bracket completion with the timed CPU load absent.
Default **#2867** checks all seven geometries, both IRQ observers,
and matched samples on each side of the early and later pulses.
The placement profiles retain the dense row-turn and 128-byte
windows.

**#2524 parameters `7` and `8`** hold the source and sink fixed and
sweep 8, 16, 32, 56, 64, 72, 80, 96, 112, and 128 bytes. They select
the same-page load at opening 15, every CPU clock from 23 to 41,
and additional openings through 1,536. Each phase grades the
matched RD_LEN minus sham delay from its fixed early return clock,
and checks the separate MI and Cause aperture endpoints. Default
also checks three load openings and both IRQ observers on each of
the eight intermediate lengths. Decode the previous and expanded
PRC3 layouts with `tools/check_pi_read_chunks.py`.

**#2524 parameters `9` and `a`** sweep both edges of the second load
stall at one CPU clock per opening. They cover the eight-byte row
clip, the source offset by two bytes, and aligned 136- and 256-byte
sources. Each phase brackets the first extra delay and the first
steady return with the original load and its matched sham. The
row clip changes the open RDRAM row. Its steady endpoint uses the
phase-specific row-turn cost after the transient. The other cases
settle to the sham. Independent load-free visits check the terminal
MI and Cause endpoints in each phase. Default includes adjacent
openings at both edges alongside its aligned-width controls.

[Console qualification](qualification/memory.md#prc3-outbound-pi-source-chunks)

### PI commands following a posted RDRAM store

**#2460 (PAS1)** issues either PI_WR_LEN for a 32-byte cartridge-to-RAM
transfer or PI_STATUS to acknowledge a previously completed transfer.
Both have a NOP command sham. The immediate bracket keeps the RAM
predecessor, opening MFC0 Count, PI store, and closing MFC0 Count in one
warmed instruction-cache line. The predecessor is either a NOP or one
uncached SW to expansion RDRAM at physical `0x6265c0`, with 0, 1, 3, or
12 intervening slots before the opening MFC0. The 12-slot gap includes
the two earlier Count reads used to recover the issue phase. PI uses a guarded buffer at
`0x1b2800` and a separate page-aligned cartridge payload. Each real
transfer checks all its bytes, both guards, final PI cursors and raw
MI.PI. The ACK sham starts with the same pending interrupt.

A separate visit makes one early PI_STATUS or MI_INTR read as soon as
the immediate bracket closes. Another gates the same observation on a
24-Count deadline from the opening stamp. The quiet visit has no read
at either cut. The records retain each read's own issue/return bracket
and raw value. The readback brackets bound when BUSY or the IRQ change
is observable by the CPU, including the observer's access time.

The worker warms its code, uses normal refresh at a measured RI bank
transition, and holds PI idle before the command. The VI setup crosses
an empty field before entering the 320-wide NTSC closed-H mode. SP, DP,
SI and AI stay idle. No RI reads occur during PI activity. If the RI
edge times out the guest still samples the command for diagnostics,
with the missing edge marked separately.

The VR4300 write buffer permits execution to continue when it can
queue an uncached store. That predicts a one-Count interval for the
two-CPU-cycle resident scaffold when both stores issue without a
stall. PAS1 measures the PI-specific aperture and readback wait.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Nintendo 64 hardware overview §2-6](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Intro_to_the_N64.pdf#page=37)

Default takes two Count phases in reciprocal order. Parameter 1 sweeps
all six phases using the same code, observers and memory layout. The
guest grades command Count and observer returns separately. Raw
observer and completion apertures are available in the same packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pas1.z64 2460 1
python3 -B tools/scope_mailbox.py extract mailbox.bin pas1.bin --rom pas1.z64
python3 -B tools/check_pi_posted_store.py --rows pas1.bin
```

[Original-console qualification](qualification/memory.md#pas1-pi-command-admission-after-a-posted-ram-store)

#### Register reads after posted RDRAM stores

MAR1 extends #2460 with a fixed cached LW after a no-store sham or
one, four, or five consecutive uncached SW instructions. The store
train uses consecutive words starting at the PAS1 physical address
`0x6265c0`. Its 0-, 1-, 3-, and 12-slot settings count the NOPs between
the train close stamp and the early-cut timestamp pair. The packet
records the actual opening and return. The delayed observer makes
a separate read roughly 128 Count after the origin, with only
register work at the early cut.

A dependent uncached primer reads `0x6266c0` in the store page,
`0x626dc0` in a different 2 KiB page in the same 1 MiB region, or
`0x5266c0` in another region at matching low address bits. These are
physical placement controls. The packet records the primer result,
its Count bracket and the refresh edge. VI is stopped after an empty
field and the measured interval contains no PI command or fence.

MI_VERSION is the primary response witness. Separate visits read
MI_MASK, idle PI_STATUS, or MI_INTR while PI's pending bit is held
stable. The register sham retains the same dependent instruction and
timestamps. The ROM checks both RAM buffers, the stable MI value,
PI status, the store-to-load opening and the response bracket.
Isolated register service and the actual posted-load phase are
available in the decoder.

The compact Default path retains the existing PAS1 checks and adds
two reciprocal MAR1 phases. Parameter 1 preserves full PAS1, parameter
4 selects its original compact path, and parameters 2 and 3 run MAR1
in opposite visit orders. The CPU model follows [the write-buffer
description in VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120).
The physical captures supply the measured response bands.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mar1.z64 2460 2
python3 -B tools/check_pi_posted_read.py mailbox.bin --check
python3 -B tools/check_pi_posted_read.py raw.bin --json
```

### AKR1 PI_STATUS return and posted interrupt acknowledgment

**#2858** isolates two sequences from the PDP1 PI service macro.
The return arm places the original three cached result stores
before one PI_STATUS load, then records that result with a dependent
store. At the same PCs an independent store uses the preloaded value.
A separate arm inserts one NOP before the dependent store, and a
no-load control retains the cached stores and final ORI. Count
triplets enclose the sequence and resolve both Count halves.

The ACK arm preserves the original PI_STATUS write, ACK-close Count
stamp, SYNC, two resident stores, MI-read opening Count stamp, and
MI_INTR read. Its reciprocal control replaces SYNC with a NOP.
The gap series uses a fixed write slot and inserts zero to six, 12,
or 64 intervening slots before MI_INTR. Each nonzero gap has a
SYNC variant and every shape has a no-write control. The immediate
ACK-only arm ends before the read and resolves the half at the
anchor's ACK-close stamp. Raw internal stamps are retained in the
anchor. The outer triplets give exact CPU-clock spans.

Every body runs at all six Count-half and CPU/RCP phases from the
guarded DPC origin. A completed 32-byte DMA establishes the held
PI interrupt for the pending arm. The idle arm runs without that
transfer. The fixture crosses an empty VI field, stops scanout, and
uses a bounded refresh pause for the resident code. Refresh stays
enabled during DMA and resumes before payload verification. The
ROM checks the ordered MI value, PI state and cursors, the physical
tag and values of the resident result line, payload, and guards.

The verdict grades each phase and the matched load, write, and
pending-state contrasts in CPU clocks. Default includes both
PDP1 anchors, the return series, and adjacent, drained, and
issue-only ACK controls. Parameters 1 and 2 select the full sweep
in reciprocal orders.

[VR4300 User's Manual, load interlock and write buffer](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[CP0 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[PI_STATUS acknowledgment](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 akr1.z64 2858 1
python3 -B tools/check_pi_ack_return.py mailbox.bin --check --json phases.json
```

### RSL1 resident store before an uncached register load

**#2859** holds the load and immediate consumer at fixed PCs in the
AKR1 worker. Two common stores land in a warmed result line with one
instruction between them. The last store to that line can be absent,
immediately before the load, or one slot earlier. The unused slots
execute NOPs. The following store uses either the loaded word or an
independent preloaded word. The same bodies with a NOP at the load PC
supply the dry control.

The load targets idle PI_STATUS, stopped VI_STATUS, or the read-only
MI_VERSION register. The PI and VI reads cross the RCP device path.
MI_VERSION supplies a local MI comparison with a distinct fixed value.
Scanout crosses an empty field before stopping, and refresh is paused
only around the warmed worker. Each visit records the guarded DPC
origin, both Count triplets, the returned and stored words, and the
resident line tags and guard words. The ROM checks the device state,
resident words, physical backing and guards after refresh resumes.

All six openings are scored in CPU clocks. The gate fixes the opening
relative to the guarded DPC origin. The load's scheduled slot is seven
clocks after the last opening stamp. The result includes any stall
before the load. The dry bodies all take 10 clocks. With an independent
consumer and the last store absent or spaced, PI and VI take
32, 31, 31 clocks by successive opening residues. MI takes 21, 20, 21.
An adjacent predecessor shifts each curve by one opening and adds one
clock. At the same opening its excess ranges from zero to two clocks.
The dependent consumer adds one clock to each register-read case. The
phase shift is consistent with a one-clock stall before a
phase-sensitive read response. No external bus signal is sampled.

Default covers the complete matrix. Parameters 1 and 2 run the same
visits in forward and reverse order. [VR4300 User's Manual §§4.6.5 and
4.6.7](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rsl1.z64 2859 1
python3 -B tools/check_pi_resident_store_read.py mailbox.bin --check --json phases.json
```

### SRC1 IMEM store and return instruction sources

**#4154** and **#4155** run a JR with an IMEM word store or a
register replacement in its delay slot. The target starts with a load
from a different guarded IMEM word or a register replacement. An
independent OR can run before or after the dependent XOR. The departing
and arriving blocks run from warmed RDRAM or IMEM, with the same
instructions and line offsets in all four pairs. JR is at line +0x18,
the delay slot at +0x1c, and the target begins on a nonconsecutive line.
Both targets return to the same warmed Count sampler.

The sampler gates each launch to one of six phases of the guarded DPC
origin after a rising RI BANK bracket. The RSP is halted and refresh
stays enabled. The checks cover the store and source words, the nearby
guards, both ALU results, return marker, and IMEM restoration. Each
comparison uses a common BANK-age bracket.

#4154 grades the exact register and delayed-use load timings and the
signed store effect on the load increment. #4155 grades the exact
immediate-use increment for each store treatment and the signed
difference between them. Default runs the four crossed instruction
sources. Parameters 1 and 2 add the cached and IMEM departures to an
uncached RDRAM target and both homogeneous fall-through controls.
They run the same cases in opposite orders.
[Console qualification](qualification/memory-map.md#src1-imem-store-and-return-instruction-sources)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 src1.z64 4154 1
python3 -B tools/check_sp_return_stream_cross.py mailbox.bin --check --json phases.json
```

### SRJ1 uncached RDRAM successor after a delay-slot LW

**#4158** independently places the issuing JR and its successor in
IMEM or uncached RDRAM. A guarded IMEM LW at line +0x1c runs in the
delay slot of JR at +0x18. The next instruction is an independent OR
at a new line, followed by the XOR consumer. The register sham
substitutes the same value for LW. The homogeneous straight-line
controls replace JR with a register OR and fall through to the
same-row successor line. All arms enter from and return to the same
warm RDRAM sampler. See the VR4300 user manual §§4.2 and 4.6.5 for the
branch slot and load-use interlock.

The ROM matches rising BANK brackets across all six routes and both
LW treatments at each guarded DPC phase. It checks the absolute sham
and LW clocks and the signed LW increment. SP status, the data and
guard words, the result and return marker, and saved IMEM are checked
independently. Default covers all 72 visits. Parameters 1 and 2 run the
same schedule in opposite orders. Use
`tools/check_sp_return_stream_cross.py MAILBOX --check` for the SRJ1
packet. [Console qualification](qualification/memory-map.md#srj1-uncached-rdram-successor-after-a-delay-slot-lw)

### RPT1 product stores before a RDRAM return

**#4172** and **#4173** call the same fixed SP IMEM leaf from
cached and uncached aliases of one RDRAM wrapper. The wrapper
holds the operands in registers and stamps Count before JALR and
at its return PC. The hot caller brackets the entire path with
Count triplets. The final returned value, link, product registers,
canaries and disarmed Watch state are checked after the timed path.

Each row crosses MULTU/MFHI/MFLO with a precomputed register
producer and selects the HI store, LO store, both or neither.
The short control returns through the same link with two leaf
instructions. All stores target one uncached line in the wrapper's
RDRAM row. The fixed prelaunch read primes that row after warming.
Default covers all six guarded DPC phases. Parameters 1 and 2 check
two rising BANK ages in opposite orders. The ROM scores exact
outer clocks, the quantized first-return Count difference, and
store penalties against the corresponding no-store producers.

`tools/check_sp_rdram_product_return.py MAILBOX --check` decodes
each scope. [Console qualification](qualification/memory-map.md#rpt1-product-stores-before-a-rdram-return)

### Short returns from halted SP memory

SSR1 uses the cached PZF1 call and the first cached Count triplet
at its return PC. Tests #4179 and #4180 call the same aligned
JR and delay slot in halted SP DMEM and IMEM, respectively. Each
bank has a matched cached RDRAM control. The ORI arm starts with
zero in the tag register and sets it in the delay slot. The NOP
arm starts with the tag already in that register. Both check the
cached link and an independent count of any prefix instructions.

The long arm adds eight serial register instructions before the
same two-word return. The CPU takes a settled PIF data read as a
launch anchor. A guarded DPC origin identifies the six actual
CPU/RCP phases, and each measure checks the opening and first
cached close with Count triplets. A fresh RI BANK bracket and
blank VI horizontal aperture protect the launch with refresh
enabled. The saved SP words, DMA addresses, and VI state are
checked after restoration. The fixture also preserves the
inherited SI status, including an idle sticky DMA-error bit.

Default uses all six openings once per arm. Parameters 1 and 2
reverse both the visits and the two horizontal leads. Parameter 3
reverses the compact order. Decode a captured scope using
`tools/check_sp_short_return.py MAILBOX --check`.

[VR4300 User's Manual §§4.6.7 and 6.3.3 and chapter 19](https://hack64.net/docs/VR43XX.pdf) ·
[Console qualification](qualification/memory-map.md#ssr1-short-returns-from-halted-sp-memory)

## Single dirty read victim during VI scanout

[Test 4001](test-index.md) compares a cached word load replacing a
clean or dirty conflicting line, followed by one independent cached word
load. The demand, victim and two cold successors use physical addresses
`0x406000`, `0x404000`, `0x408810` and `0x508810`. On the
qualification console the cold successors are on another 2 KiB row
within the demand bank and in the other 1 MiB bank of the same device.
Both use the same cache index. The resident control uses `0x408810`
with its line already installed.

Every arm uses the same demand LW and dependent OR. The first-response
cut jumps straight to the closing Count triplet. The pair cut jumps into
a register-only runway and reaches a second fixed LW and dependent OR.
The gaps from completion of the lead dependent use to issue of the
successor are 12, 36 and 64 CPU clocks. The extra Count triplet at the end
of the runway determines the successor offer time and its own
issue-to-use interval. A refill that delays the dependent OR changes the
absolute position of the successor in the scanline. Its realized offer
phase and age remain in the packet. The VR4300 manual describes the
load interlock and critical-doubleword-first refill in §§4.6.5 and 11.3.2.
Section 4.9 describes the write buffer around a dirty replacement.
[VR4300 user's manual](https://hack64.net/docs/VR43XX.pdf)

The scanout is NTSC noninterlaced 320-wide RGBA16 AA0, with an integral
vertical step. Both windows use the same VI setup and pixel plane at
`0x618000`. The closed arm clears H_START and the scanning arm uses
dots 108–748. A fresh VI compare interrupt gives the line origin after
a witnessed low IP2. Visits use hardware lines 64–448 in steps of 32
raw CURRENT units. At 640 bytes per row those steps keep the
scanout address constant modulo the 2 KiB RDRAM row size. The early
opening precedes the first pixel group and the later sweep crosses
the lead load and successor through a running pixel group. The CPU
opening uses the guarded DPC phase origin. An uncached word on the
demand page is the last deliberate bus access before the opening.
The fixture retains RI_REFRESH before the page primer and after the cut
with refresh enabled. It also checks the idle device states and unchanged
DPC command cursor. The free-running DPC clock is retained separately.

The worker saves its stack state, loads the plan and installs both cache
tags before warming the fixed scratch instruction image. The line edge
poll uses CP0 Cause. The only timed memory instructions are the selected
LW operations. The post-cut SYNC, loaded values, D-cache TagLo, and
uncached backing words distinguish a clean victim from a dirty one even
though Index Load Tag reports either valid D state as 11. Data and
timing checks report through the ROM row.

Default measures the early site and one busy site. It retains all
three gaps in the same bank, the middle gap in the other bank, and
the short-gap resident control. Parameters `1` and `2` run all
gaps and placements across the full beam-age sweep. Parameter `2`
reverses the video, age and victim order and selects the other
qualified opening phase.

```sh
# RUN 4001 1, followed by RAW 4001
python3 -B tools/check_visible_dirty_read.py raw.bin > rows.json
```

The verdict checks both the standalone and pair-derived lead response.
It checks the resident response at every gap, along with the quiet
cold response for each gap, bank and victim state. The signed early
dirty-minus-clean check tests recovery before pixel traffic reaches the
CPU access. The busy-site checks compare visible and closed windows
at the same beam age. Around the edge of a group the same beam bracket
can admit a quiet or delayed return. This occurs at the short-gap
successor opening and at the latest first-load opening. The raw packet and decoder retain the
successor ages, offer phases, refresh witnesses and signed contrasts
for those visits.

[Original-console qualification](qualification/memory.md#vdr2-dirty-read-recovery-during-visible-scanout)

### Quiet dirty-victim successor recovery

`RUN 4001 7` and `RUN 4001 8` run the QPR1 forward and reverse
sweeps. `RUN 4001 9` runs the compact comparison. They use the
original VDR demand at physical `0x406000`, its `0x406100` uncached
primer, and the same load, dependent use and successor PCs. Both
original closed-video VI ages, +240 and +984 Count from the compare,
remain controls. The first load opens at DPC-relative phase 1 or 4,
covering the same three-clock phase at opposite Count halves.
Successor phase follows from its own Count taps at the fixed LW.

The original victim at `0x404000` and the sibling at `0x504000`
have one D-cache index. The sweep compares the original peers
`0x408810` and `0x508810`, the exact original victim row at
`0x404010`, and another row at the same peer cache index,
`0x408010`. With the sibling victim it repeats the two original
peers and samples the exact sibling victim row at `0x504010`.
These coordinates describe the placement and low address bits.
The packet retains the exact addresses for comparison.

The full profiles step the original and exact-row paths from 11
through 42 CPU clocks, then sample 48–50 and 63–65. The crossed
placements run 11–26 with the gaps at 35–37 and 63–65. Prefix-only
and resident visits distinguish the lead response from peer
service. The guest grades exact lead and peer clocks, payload,
backing words and tags. The report keeps the absolute VI and
RI brackets and the signed clean-to-dirty difference. Decode a
QPR1 payload with `python3 -B tools/check_quiet_peer_return.py raw.bin`.
[Original-console qualification](qualification/memory.md#qpr1-quiet-dirty-victim-successor-recovery)


#### First visible demand collision

Parameters `3` and `4` sweep only the prefix at VI line 96. Both
hold the horizontal window open. The control gives VI an entire
field with an empty vertical window before sampling. The visible
arm uses the original scanout plane and vertical window. Each age
has separate clean and dirty visits at all six guarded CPU phases.
Parameter `4` reverses the window, age and victim order and rotates
the reversed phase order to vary its relation to field parity.
The fixed demand load, last uncached row primer and cache indices
are shared with the recovery profiles.

The VDR3 packet keeps the VI Cause edge bracket, Count opening and
closing triplets, and RI_REFRESH before and after the cut. The decoder
exposes the realized opening stamp phase and the next clock's load
issue phase, the edge-to-opening bracket, and the dependent-load
response in CPU clocks. The RI readings describe BANK and refresh
configuration at the endpoints of the cut.

The ROM grades the empty-window and +1000 Count visible responses
by the opening phase modulo three. The exact times are 37, 36 and
36 CPU clocks. At +1024
the visible load must take 52–76 CPU clocks. Openings closer to the
collision, including +1016, can return early or stall in overlapping
edge brackets and remain timing observations. The opening, setup
and payload guards still apply. Default retains all 48 recovery
visits and includes the two graded ages at phases 1 and 4 for both
windows and victim states. The compact schedule advances the line
within each window at the existing constant scanout row offset.

##### First visible release

Parameters `5` and `6` sweep the original load and uncached primer
on VI line 96 in opposite orders. They include one-clock cuts
through the onset and from 2056 through 2080 CPU clocks from the
observed Cause rise. Each coordinate visits consecutive fields
for both clean and dirty victims and retains the sampled RI BANK
at both ends of the load. The continuous empty and visible windows
also exercise selected cuts on adjacent line 98. Default adds
four visible cuts and the empty flank on line 96.

The two preceding VI compare lines give a local period estimate
for placing the dense Cause sampler. The warm sampler reads
Cause every two CPU clocks through the target compare and checks
its own cadence with Count triplets. Its last-low and first-high
reads leave two possible CPU clocks for the rise. This phase
reference precedes the primer and demand, and uses neither a
measured load time nor a per-console field period. The selected
offset is relative to the first high read. The exact launch gate
checks its Count and half at the original load PC. The guarded DPC
origin identifies the CPU/RCP phase of that launch.

For each possible rise clock, the ROM evaluates the issuing RCP
slot, the exact quiet response, and the applicable delayed
response candidates on the three-clock service lattice. Line 96
has a second, earlier candidate in its trailing transition.
The adjacent line has an earlier main release and its own quiet
flank. The grade accepts an exact candidate compatible with the
independent edge bracket. VDR4 keeps the VDR3 row layout and appends
a witness for each release visit, after the ordinary rows. The
decoder retains the two preceding
brackets, the raw Cause reads and Count cadence, the response
phase and the inferred service slots. The RDRAM grant itself is
outside the observation path.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 release.z64 4001 5
python3 -B tools/check_visible_dirty_read.py raw.bin > rows.json
```

[VR4300 User's Manual §§6.3.3 and 6.4.9](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vdr-edge.z64 4001 3
python3 -B tools/check_visible_dirty_read.py raw.bin > rows.json
```

[Admission sweep qualification](qualification/memory.md#vdr3-visible-demand-admission-edge)

## CPU request classes at the short SP read crossover

CRC1 (#4025) compares one uncached LW, a clean D-cache miss, and an
I-cache refill reached by a fixed cached jump. The resident D-cache
load and I-cache jump use the same instructions for their hot controls.
The write visits issue one uncached SW, a hit writeback, or a D-cache
miss with a dirty victim. The clean miss uses the same victim index as
the dirty miss, and the clean hit writeback uses the same CACHE opcode
as the dirty hit writeback. TagLo reports D-cache validity in both
states. The dirty setup writes distinct tags to both 64-bit halves of
the 16-byte line and checks the old backing word after preparation.
The cold I-cache visit invalidates the destination index and checks the
invalid tag before the launch. [VR4300 User's Manual §§5.4.8, 11.3 and CACHE](https://hack64.net/docs/VR43XX.pdf#page=402)

The two clean-row placements toggle A21 for both requesters. The CPU
target starts at physical `0x422800` and the eight-byte SP source at
`0x722840`. The swapped placement uses `0x622800` and `0x522840`.
The RSP worker uses the SRC1 entry at IMEM `0x500` and its length offer
at `0x5d8`. A release-only CPU visit runs the worker with the same
descriptor setup and annuls its RD_LEN write. The SP-only control
executes a CPU NOP at the tested slot. A separate donor uses the
RD_LEN slot for SET_INTR and brackets its observation at CPU Cause.IP2.
The donor bracket includes interrupt propagation. The incumbent
visits place a single 128-byte SP read before the same eight-byte offer
and check both guarded DMEM destinations. [SRC1 fixture](rdp.md#src1-fixed-device-clean-row-crossover)

The sampler copies its complete path to `0x801ea000` and fills it into
I-cache by line. The I-cache candidate has index `0x2800` and lies
beyond the copied span. The target and victim share D-cache index
`0x0800`, which is disjoint from the live record at `0x801eb000`.
The entry saves registers and prepares candidate tags before the RI
edge. The last SP and CPU primers target 96 and 52 Count before the
release gate. Cached trace writes use the live record's dedicated
indices. The fixed operation and its dependent return stay in registers
through the close triplet. The I-cache target executes a first-word
marker and returns directly to that close. Terminal polling reads CP0
Cause. Tags and the copied results are read after the timed interval.

The guarded DPC Count origin selects release phases 0 and 2, measured
at the first release stamp. The CPU operation follows the HALT-clear
store by 81 or 105 CPU clocks. The guest verifies these openings and
the preceding BANK and primer brackets with stock refresh and stopped
VI after an empty field. CPU timing grades use clocks, including the
fixed stamp and dependent-use instructions. The separate SP-local
word visits disable the BUSY loop and sample at programmed SP slots
16, 20 and 22 after the offer. BUSY poll counts and local words are
scored independently.

The first-visible visits direct the eight-byte SP read to the writer's
backing location. The dirty victim's backing lies in a different row
from the refill. The early and late known-order controls bracket OLD
and NEW in separate visits. Same-address CPU readback uses two
dependent loads in a separate CPU-only visit. The first load can drain
a posted write, and the two new values provide an upper bound for
observation of both dirty halves in that path. SYNC contributes a
timestamped instruction slot on the VR4300. The final backing line
and adjacent guards are checked after BREAK. [VR4300 User's Manual, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

Selectors 1 and 2 cover the reciprocal orders. The Default row
uses 52 visits at the original placement, with both release phases,
the isolated and joint checks for every operation, and the writer
observations. [Console and emulator qualification](qualification/memory.md#crc1-cpu-request-classes-at-the-short-sp-crossover)

## Dirty-victim qwords observed by independent SP reads

DVP1 (#4041) prepares a private 16-byte line with distinct words
in backing RAM and in both dirty halves. A resident RSP issues
one eight-byte read per visit, with its source set to the first
half, second half, or disjoint qword. The CPU runs a cached
same-index fill, a CACHE Hit Writeback, or an uncached SW.
Clean miss, clean writeback, and annulled dirty controls keep the
relevant cache state and instruction path. A posted SW writes the
tagged word in the selected half. The fixed CPU worker snapshots
backing RAM after the SP interrupt and final cache-tag observation,
before returning to the result buffer. The data visits interrupt
on BREAK. The idle donor interrupts from the offer slot.
[VR4300 User's Manual, §§5.4.8 and 11.3](https://hack64.net/docs/VR43XX.pdf#page=402)

The refill address is physical `0x422800`. The victim is at
`0x622800` when each device can retain its own open row, or
`0x424800` when the two rows share a device. Both aliases
retain the original D-cache index. Separate CPU reads of disjoint
words reverse the victim and demand primer order to verify that
these placements act independently or displace one another.
The main path primes nearby words and leaves the victim untouched
by uncached CPU reads until final backing verification.

The copied CRC1 worker holds a fresh rising RI BANK bracket with
refresh enabled. The guarded DPC-derived Count origin selects
release phases 0 and 2, and triplets record the first dependent
fill return. VI stays stopped after crossing an empty field.
A donor uses the same RSP length slot for an interrupt marker.
Separate no-write visits sample DMA_BUSY or first local data once.
The active local taps preserve the same CPU path and show when
the payload appears in SP memory. Their observation brackets
include the local read and marker propagation. The CPU return
stamp and the SP-local sample bound different stages of service.
[RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The in-ROM checks cover the exact calibrated CPU timing, the
phase-specific old/new transitions, guarded backing and SP
retirement. Parameters 1 and 2 reverse the full visit order.
Default and parameter 3 use the same compact witness suite.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvp1.z64 4041 1
python3 -B tools/check_sp_victim_halves.py capture.bin --check
```

[Original-console qualification](qualification/memory.md#dvp1-dirty-victim-qword-visibility)

## PI buffer publication against short SP DMA

#4029 PSB1 crosses one short RSP read with the first and second
128-byte PI deliveries. The inbound visits use the generated
`/payload.bin` bytes and Domain 1 tuple `40/12/07/03`. The
128-byte and 256-byte transfers use the same page-aligned source,
destination `0x422800` and WR_LEN opening phase. Separate PI-only
calibration visits start 64 bytes before the cartridge page boundary.
Their independent CART_ADDR samples bracket cartridge progress.
The destination remains at the same RDRAM address during calibration.
[PI cartridge page and buffer controls](qualification/contention.md#ptm1-cartridge-page-and-buffer-coincidence)

The RSP short read runs from IMEM `0x500` with RD_LEN at `0x5d8`.
It reads eight tagged bytes from `0x422940` or `0x422140`. The
two addresses differ only in A11. The first shares the PI destination
row. The second gives the SP a different row in the same placement.
The preparation primes the PI row. PI-only and SP-only shams use the
same CPU slots as their joint counterparts, with a NOP at the unused
offer. Each destination word and its neighboring guards are checked
after settlement.

The sampler preloads the whole CPU image at `0x801ea000` and
touches its cached live record at `0x801eb000` before taking a
fresh rising BANK bracket. It primes the PI row and gates WR_LEN
and HALT clear using the guarded DPC Count origin. Count triplets
retain the actual instruction openings. Between offers and samples,
the sampler uses the warmed image, registers and the pinned cached
record. VI crosses an empty field and stops before the bracket.
The RI configuration remains at stock refresh through the run.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

An observation visit executes one CPU read of the first word, the
second buffer's first word, PI_STATUS, CART_ADDR, DRAM_ADDR or raw
MI. The timing-slot sham keeps the same Count gates and omits the
read. Separate Cause-only visits select PI or SP delivery through
the MI mask. When the first observation is already high, the raw
packet leaves the lower endpoint open. The SP-local word visits
replace the BUSY loop with a fixed DMEM tap and a subsequent
SET_INTR marker. Matching donor visits give the marker's timing
with no SP DMA. The word-only arm's CPU Cause bracket gives an
upper bound for its committed SP sample.

The two far controls put a new SP qword ahead of an old PI word, or
a new PI word ahead of SP release. The late control executes the
same CPU data tap before HALT clear and then checks an old SP
local word in the same visit. The early control also uses the
matched SP marker path, with the CPU data tap after the upper
marker bound. Near the handoff, independently sampled data,
cursor and interrupt bounds preserve any overlap. Outbound
behavior uses the maintained safe-sink source fixture as a
holdout. The paired experiment grades cart-to-RDRAM traffic.

Selectors `01` and `02` walk the same matrix in opposite order.
Default retains isolated staging and the ordered PI/SP controls for
both PI lengths, including the first handoff of the 256-byte transfer.
[Console qualification](qualification/memory.md#psb1-pi-buffer-service-against-short-sp-dma)

### PSH1 SP payloads at the two PI buffer handoffs

#4029 selectors \`04\` and \`05\` use the PSB1 PI, SP release and
CPU observer PCs. The CPU gates WR_LEN from the guarded DPC
Count origin and brackets the rising RI BANK edge. The fixed early
SP release starts a resident scalar delay loop so the SP can
issue one eight-byte RD_LEN at the same PC near either handoff.
The donor substitutes SET_INTR at that PC and records the CPU
Cause bracket. This calibrates the autonomous schedule while
leaving acceptance time inside its measured aperture.

The 128-byte and 256-byte inbound transfers reuse the generated
cartridge bytes. Distinct qwords at offsets 0 and 128 replace the
independent old tags. The SP reads one of those addresses, an
untouched qword on the same RDRAM row, or the corresponding offset
on a different row. The 128-byte transfer keeps the second buffer
old. Across the first and second handoffs, the paired controls
sample the other buffer in a separate launch at the same delay.
The guest checks both DMA lengths, addresses, qwords, guards and
interrupt acknowledgements. The early and late ordered flanks
grade the SP's actual source data.

The primary visits leave CPU destination reads out of the
competition. Separate one-shot CART_ADDR and PI_STATUS visits
retain cartridge cursor and BUSY observations. They use the
same timed slot as a no-read comparison. A separate fixed RSP
local tap records when the captured data becomes visible in
DMEM. The decoder keeps offer donor, PI progress and IRQ, local
publication, and terminal SP qword evidence distinct.
[PI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pi-handoff.z64 4029 4
python3 -B tools/check_pi_sp_handoff.py mailbox.bin --check --json psb-handoff.json
~~~
