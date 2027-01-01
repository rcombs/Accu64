# Concurrent peripheral memory access

[Peripheral contention qualification](qualification/contention.md)

IDs 800–853 and 860–889 measure uncached CPU loads while several RCP bus
masters are active. They complement the [single-peripheral probes](memory.md). The
combinations model devices expected to coexist during rendering, audio,
controller polling and cartridge streaming. The command lists and DMA bursts
are synthetic; their sizes are not a claim about a particular game's traffic
or frame time. CPU interrupts and SDK Joybus work are suspended during each
cohort, and refresh remains enabled.

VI scanout is enabled in **both** arms of every group: progressive NTSC,
320×240 RGBA16, from a private framebuffer. The remaining devices are:

| Base ID | Control | Treatment | Sweep |
|---|---|---|---|
| 800 | VI | VI + RDP | 16 line/delay coordinates |
| 806 | VI | VI + AI | 16 line/delay coordinates |
| 812 | VI + RDP | VI + RDP + AI | 16 line/delay coordinates |
| 818 | VI + RDP + AI | VI + RDP + AI + SP read DMA | 16 line/delay coordinates |
| 824 | VI + RDP + AI | VI + RDP + AI + PI read DMA | 128 coordinates, on demand |
| 830 | VI + RDP + AI | VI + RDP + AI + SI read DMA | 128 coordinates, on demand, long window |
| 836 | VI + RDP | VI + RDP + AI | 32 coordinates, refresh-anchored, on demand |
| 842 | VI + RDP + AI | VI + RDP + AI + SP read DMA | 32 coordinates, refresh-anchored, on demand |

The default batch uses the four 16-coordinate groups and the short versions
below. Each short version selects eight coordinates from its corresponding
full sweep and keeps both arm orders and all overlap and data checks.

| Short base ID | Full base ID | Selected coordinate indices |
|---|---|---|
| 860 | 824 | 0, 1, 18, 37, 64, 91, 110, 127 |
| 866 | 830 | 0, 17, 34, 51, 76, 93, 110, 127 |
| 872 | 836 | 0, 3, 6, 9, 18, 23, 28, 31 |
| 878 | 842 | 0, 3, 6, 9, 18, 23, 28, 31 |

Six rows per group report control min/max, treatment min/max, then paired
treatment-minus-control min/max. Each automatic batch measures one cohort
per enabled group and shares it across its result rows. Every coordinate is measured in **both
orders**, controlling drift from always running the same arm first.
An explicit `RUN <id>` always measures a fresh cohort.

The VI-plus-AI group prepares AI_DRAM_ADDR in both arms and runs
from the fixed mixed-device sampler address. Each pair brackets the
same programmed offer age after the rising refresh BANK edge.
On NTSC with 8 MiB, #806–809 check both absolute arm ranges against
1040–1170 CP0 Count. The extrema cover every admitted load train.
#810–811 also check the signed treatment-minus-control extrema
against −32…+96 Count.
The eight-coordinate SI group (#866–871) runs the long untimed CPU
load train before bracketing the launch scanline, 32 lines beyond
the requested warmup line. The warmed sampler reads RI at +384 Count
and targets the offer at +512 Count. The second arm waits for the
same scanline with the first arm's BANK parity before launching.
Stock refresh remains enabled. The load train spans many refresh
periods, and two offers on the same scanline and BANK parity can still
have different refresh ages. Both arm orders contribute to the paired
timing observations (#870 and #871). Each visit checks device overlap,
completion, the final CPU pointer, and all 16 SI destination words.
Any failed check invalidates the cohort. The 128-coordinate SI group
(#830–835) retains its original warmup sequence and reports timing
observations.

### VI and AI paired timing packet

Use `RUN 810 00000001` and `RAW 810`, or select #810 parameter 1 with
`tools/scope_mailbox.py`. The VAP1 packet records the 64 visits in
execution order through the same 16-coordinate grid as Default.
Each visit carries the requested line and delay, the bracketing Count
stamps and the raw VI_CURRENT values, the RI BANK edge bracket, the
launch gate stamp, the actual load opening and duration, and AI_STATUS
before and after the loads. The packet remains available on a guest
check failure. Count is half-rate and VI_CURRENT counts in half-lines.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164),
[N64 VI current line reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osViGetCurrentLine.html),
[N64 Programming Manual §8.8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-08.html).

```sh
python3 tools/check_vi_ai_contention.py raw.bin --check --json
```

The decoder keeps the original reciprocal order and also lists the
same-coordinate comparisons whose actual load openings have overlapping
RI-relative and VI-relative brackets. The rising RI BANK gate can land
one scanline later in one arm of an original pair. Comparing across
orders can recover the common beam aperture. The phase-matched signed
differences are diagnostic. The absolute score covers the whole grid,
including the longer coordinate 11. See the
[VAP1 qualification](qualification/contention.md#vi-and-ai-paired-load-timing)
for the hardware and native comparisons.

## Pre-integration N64 observations

The pre-integration [reference data](contention-reference.txt) and
[capture provenance](contention-reference.json) cover full, fast and
full-runtime cohorts on the earlier qualified ROM. The integrated landing
ROM has a separate [qualification record](qualification/contention.md#integrated-memory-and-contention-suite) and
[reference data](landing-reference.txt). Paired added-time envelopes in the
earlier captures were:

| Added contender | Existing background | Added time per CPU window |
|---|---|---:|
| RDP | VI | +1.79 to +2.97 µs |
| AI | VI | −0.49 to +0.34 µs |
| AI | VI + RDP | −0.49 to +1.02 µs |
| SP read DMA | VI + RDP + AI | +6.21 to +8.06 µs |
| PI DMA | VI + RDP + AI | −0.58 to +1.60 µs |
| SI DMA | VI + RDP + AI, long window | −4.67 to +8.30 µs |
| AI, refresh-anchored | VI + RDP | −0.49 to +0.64 µs |
| SP read DMA, refresh-anchored | VI + RDP + AI | +6.17 to +8.19 µs |

Except SI, these windows perform 64 loads; SI performs 4096. These are
extrema of actual paired differences, not differences between independent
minima/maxima or mean slowdowns. Negative differences reflect phase/history
variation and do not establish that a peripheral improves CPU latency.
Address placement and traffic differ from the single-master fixtures, so
their costs cannot simply be summed to predict these results.

The original full and fast USB batches took about 42.6 and 25.5 seconds respectively,
before fast mode also omitted long-buffer audio observations (see [AI](ai.md)).
Current builds select the shorter streaming cohorts in both batch modes.
The paired delta extrema from the other Default cohorts are scored on
NTSC with 8 MiB, along with the absolute VI-plus-AI extrema described above.
The full PI, SI and refresh-anchored on-demand cohorts report observations.

IDs 848–850 report the maximum edge-detection width, minimum starting-phase
lower bound and maximum starting-phase upper bound for group 836. IDs
851–853 report the same for group 842. IDs 884–886 and 887–889 report
the corresponding bounds from groups 872 and 878. Both arms contribute.
All values are CP0 Count ticks; one nominal tick is about 21.33 ns. Paired
differences are signed two's-complement words. Timings remain observations,
with no assumed universal pass/fail bands.

The comparison is a marginal cost against the stated background: for
example 818 measures the additional effect of SP DMA with VI/RDP/AI already
active. It is not a comparison against all devices disabled. Envelopes from
separate cohorts cannot establish exact additivity of contention costs.

## Paired CPU, SP and mapped DPC publication

The PGA1 scopes use #1507's on-demand entry and cold mailbox. The CPU
executes a single dependent LW from cached code, or publishes END for a
256-byte mapped list of NOPs and one terminal FullSync. The RSP uses its
own resident program to offer a tagged 64-byte DMEM read. Solo arms
preserve the timing slots with their second requester dry. Both arms
sweep the relative issue phase, reverse visit order and retain the
same-page and reciprocal remote placements. A fixed uncached read primes
physical `001D0040` before release. The remote alias region begins at
`005D0000`.

| Selector | Workload |
| --- | --- |
| `RUN 1507 00000020` | Uncached CPU LW and SP, with idle and active-owner arms |
| `RUN 1507 00000024` | Mapped DPC fetch and SP, with idle and active-owner arms |
| `RUN 1507 00000028` | CPU and queued SP behind matched 1 KiB and 2 KiB owners |
| `RUN 1507 0000002C` | DPC and queued SP behind matched 1 KiB and 2 KiB owners |
| `RUN 1507 00000030` | Cached LW with a clean or dirty same-index victim and SP |
| `RUN 1507 00000034` | Visible VI with the uncached CPU and SP pair |
| `RUN 1507 00000038` | Visible VI with the mapped DPC and SP pair |

Each row retains the actual Count stamps around HALT release and the CPU
LW or END store. Dedicated fresh visits sample one CPU-visible SP
register, DPC CURRENT or raw MI. RSP-local visits read one DMEM tag.
For the DPC pair the adjacent RSP CURRENT and END reads are placed
before or after that tag. In the CPU pair a separate raw SP marker
is placed on either side of the local read, with Cause samples around
the CPU load and a separate SP HALT observation. Raw completion IRQs,
settled payloads, address guards and acknowledgements are verified.

The long-owner control starts the older SP DMA before the RSP offers
its contender. Queue FULL, an old last word from the older DMA, an
accepted DPC END and an unchanged CURRENT identify both pending at the
observed device boundaries. Other local cuts reveal publication order
when one witness has advanced and the other still has its prior value.
Overlapping apertures remain ambiguous. The decoder keeps public cursor,
local tag, ready-signal and completion evidence with their own clocks.

Every visit aligns to NTSC halfline 192. The quiet arm settles an empty
vertical window and stops VI after beam alignment. The visible arm keeps
320-wide RGBA16 scanout enabled at the same halfline. RI_REFRESH is
sampled before and after the aperture. The cached cases stamp actual
cache tags around the fixed LW and check the old and ordered backing
words. The signed timing and phase relations remain observations.

```sh
python3 tools/scope_mailbox.py select accu64.z64 paired-grants.z64 1507 00000024
python3 tools/check_rdram_grant_order.py scope.bin --check --summary
```

[Console qualification](qualification/contention.md#paired-cpu-sp-and-mapped-dpc-publication)

### First-qword publication behind an SP owner

Use `RUN 1507 0000003C` for the 8-byte queued SP read and one mapped
NOP qword behind the 2 KiB CPU-started SP transfer. This uses the
owner crossover's addresses and NTSC halfline. The two primary
END phases put DPC ready before and after the SP offer. Two nearby
END phases refine the readiness crossover. The 64-/256-byte
comparison remains available at `0000002C`.

After aligning to the blank beam, the CPU uses a fixed cached worker
and parks in registers until after the observation window. CPU
SP_DRAM_ADDR, DPC CURRENT and DMEM samples each get a fresh launch.
RSP-local visits sweep fixed DMEM read slots through the owner's
last-word and the queued destination transitions. The RSP can sample
CURRENT and END on either side of a local word. Its optional IP2
marker follows the local sample. The Count bracket applies to that
marker, while the report retains the read PC and NOP entry offset.
The CPU records a later FullSync END offer, raw MI.DP, final CURRENT,
payloads and IRQ acknowledgements separately. Refresh remains enabled,
with RI reads outside the measured window.

Use `RUN 1507 00000040` for the startup control. A fixed RSP entry
executes one SET_INTR or a NOP with identical CPU HALT release code.
No-owner, 1 KiB and 2 KiB owner comparisons use reciprocal visit
order. IP2 on the marker path measures the first signal. IP2 on the
NOP path measures BREAK. An already-set first Cause sample gives a
one-sided bound. A missing positive Cause sample leaves the interval
open and the packet still retains post-window SP status and raw MI.

The decoder preserves signed cursor intervals and cases where one
word or cursor is visible while the other is still old. These
apertures bound publication. The first grant requires an independent
bound on the latency from each grant to its corresponding witness.

```sh
python3 tools/scope_mailbox.py select accu64.z64 first-qword.z64 1507 0000003C
python3 tools/scope_mailbox.py select accu64.z64 first-signal.z64 1507 00000040
python3 tools/check_rdram_grant_order.py first-qword.bin --check --summary
```

### Command word visibility and SP owner completion

`RUN 1507 00000044` puts one RSP-origin DMEM-to-RDRAM write behind
the 2 KiB CPU-started owner. Its destination is the first mapped DPC
qword at `001D0100`. A NOP and SET_FILL_COLOR swap roles as initial
and written qwords. The NOP carries a distinct ignored low word so
that an F7 opcode paired with that payload has its own color witness.
Two close END offers cross the SP offer and a late offer checks the
settled qword. Separate RSP-local visits retain the owner tail,
SP queue state and DPC CURRENT/END. The CPU's timed worker makes no
data or MMIO reads after the offer.

The audit submits a draw and FullSync after the isolated first-qword
window. Its first two pixels authenticate the sampled command. A
second paint and untouched pixels guard the audit. The SP-only
control starts the audit after the first qword, and the DPC-only
control authenticates the seeded word. The report retains the
original qword, the write data and the final backing independently
of the color result, CURRENT and raw interrupt.

`RUN 1507 00000048` measures the 1 KiB and 2 KiB CPU-started owner.
Separate visits take one SP_STATUS read or one local RSP read of the
owner's last word. The CPU STATUS deadline is relative to the
closing RD_LEN stamp. The RSP publishes a marker after its local
sample. Its Count bracket and the programmed local read slot are
separate. The original NOP path retains a BREAK control for each
descriptor. The apertures run with RI refresh enabled.

`RUN 1507 0000004C` adds the one-qword successor to the 2 KiB owner
and crosses its separate DMEM destination `0D00` with the owner's
last qword at `0BF8`. The latter can expose three distinct words
from the seed, owner and successor. The CPU keeps the original
age-168 and age-220 single-load cuts, and retains separate dry,
STATUS-only and RSP-local visits. Other CPU visits add one
independently bracketed STATUS read immediately after closing the
DMEM load, with the same opening instructions. The quiet visits use
the same read deadline with a register-only slot. The original
read/read and startup selectors remain available.

[Console qualification](qualification/contention.md#command-word-visibility-and-sp-owner-completion)

### Two readers around one PI publication

RVO1 (#4130) gives SP and mapped DPC independent ways to sample an
identical RDRAM qword. The initial word and PI replacement share
the SetFillColor opcode. PI reads a 128-byte cartridge buffer
with the replacement payload and the same zeroes as the surrounding
initial span. The RSP copies one qword into guarded DMEM. DPC END
exposes just the SetFillColor. The surface audit draws after
settlement and checks the selected color, a separate reference
color and untouched neighbors.

The RTX1 CPU caller records all three offers from its warmed
guarded Count origin. The RSP and CPU register-only paths stay
quiet between the launches and terminal observations. Empty END
and absent-DMA controls keep the same offer slots. A separate
PI-only visitor takes one uncached payload read, with its own
dependency-close bracket. It does not run alongside an active
SP read or DPC command.

Forced early and late orders check both payloads, both mixed
orders and the solo readers in each color assignment. Selectors
1 and 2 sweep adjacent DPC opening halves while sliding the PI
offer. They repeat the shared qword at two aligned list addresses
and retain same-row and disjoint controls. Selector 3 preserves the
coarse calibration. Selectors 4 and 5 move the pre-primer opening
63 Count later in the same enabled-refresh aperture. Selectors 6
through 9 exercise the other two Count residues at the guarded DPC
reference in both visit orders. The PI, SP and DPC offer sites and
instruction paths are the same for all four pairs of sweeps.

An old SP word with a new DPC color orders the samples SP, PI,
DPC. A new SP word with an old DPC color gives the reciprocal
order. Equal versions leave reader order open. The ROM scores the
observed pair at each shared cut of the original guarded phase, at
both command addresses and with both palettes. Both BANK openings
qualify that grade. The other two phase profiles retain the physical
and functional checks and report their version pairs for diagnosis.
Default keeps the mixed reversal at PI opening +200 Count and adds
two one-clock controls in which just one reader changes version.
See the [phase scoring qualification](qualification/contention.md#rvo1-phase-controlled-version-checks).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rvo-forward.z64 4130 1
python3 -B tools/scope_mailbox.py select accu64.z64 rvo-reverse.z64 4130 2
python3 -B tools/decode_rdp_pi_versions.py mailbox.bin --check
```

### Pairwise readers around PI publication

RVP1 (#4131) uses the same versioned command, aligned PI buffer,
SP release at +1160 Count, warmed page, and separate raster audit
as RVO1. The packet preserves the rising RI BANK interval, Count
origin, three offer brackets and half observations, and final backing.
SP can annul its fixed RD_LEN instruction. DPC can close an empty
range at the scheduled END or substitute a NOP at that store PC.
The NOP arm retains the timed START and checks that START_VALID
remains set through retirement. Its empty range closes before the
untimed audit. The two shams distinguish a DPC register transaction
from a DPC fetch. [VR4300 User's Manual §§4.6.5 and 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

Selectors 1 and 2 test every CPU issue clock 2730–2741 at PI ages
+200, +213, and +214 Count. They reverse the same visit set across
both command addresses and palettes. They include PI-off controls
with the identical reader launches. Selectors 3 and 4 sweep every PI
age from +190 to +222 with each isolated reader at four DPC phases.
Selectors 5 and 6 repeat the isolated SP sweep with DPC END annulled.
Default retains representative one-clock DPC and one-Count PI
transitions, the empty-END contrast, late controls and setup audits.

At PI +200, DPC alone changes between clocks 2733 and 2734. With
SP present, DPC changes between 2731 and 2732, while SP changes
from new to old. SP alone samples the old word at PI +200 across
the grid with END annulled. The empty END write makes it sample the
new word at clocks 2738–2740 without a DPC fetch. The two-reader
pair is new/new there and returns to SP-old/DPC-new at 2741.
The grade checks the version at each scheduled phase and both
PI-only word taps. These are sampled publication outcomes. Equal
versions leave relative reader order open, and the observations
leave private grants unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rvp-forward.z64 4131 1
python3 -B tools/scope_mailbox.py select accu64.z64 rvp-reverse.z64 4131 2
python3 -B tools/decode_rdp_pi_versions.py mailbox.bin --check
```

### Post-grant RDRAM page witness

`RUN 1507 00000050` calibrates one dependent KSEG1 word load after
SP-only, DPC-only, and ordered SP/DPC one-qword reads. Both order
controls wait for the first client to settle before issuing the
second. The SP and DPC each use both page assignments. The CPU
targets both pages independently. The adjacent pair starts at
`001D0000` and `001D0800`; the remote pair substitutes `005D0000`
for the latter. These addresses describe placement. The CPU-only
controls deliberately retouch either page without a device read.

The fixed cached worker polls SP STATUS and DPC CURRENT/STATUS to
observe settlement, then brackets the dependent CPU read. It
retains absolute Count, the age since the last terminal observation,
the probe duration and the raw device state. RI and beam samples
remain outside the measured access. DPC FullSync is an independent
extension after the CPU probe. Functional checks cover the tagged
SP qword, command guards, CPU result and fresh IRQ acknowledgement.

`RUN 1507 00000054` uses the adjacent pair and the fixed 2 KiB
CPU-started SP owner from the earlier PGA1 witness. Both readiness
directions retain fresh one-shot RSP-local owner-tail, SP queue and
DPC END/CURRENT controls. Their observations authenticate a window
where both clients are pending. The primary CPU read starts after
both clients settle. Its duration can be compared against the
independently captured known orders. Overlapping timing bands and
unmatched ages remain explicit observations.

`RUN 1507 00000058` moves only the second known-order launch
through a later sweep on the adjacent pair. It calibrates the
terminal ages seen behind the old owner. The decoder requires
intersecting absolute and terminal-relative age ranges before
comparing a concurrent sample to the two known-order bands.

```sh
python3 tools/scope_mailbox.py select accu64.z64 row-known.z64 1507 00000050
python3 tools/scope_mailbox.py select accu64.z64 row-pending.z64 1507 00000054
python3 tools/check_rdram_post_grant_row.py known-a.bin known-b.bin --check --summary
python3 tools/scope_mailbox.py select accu64.z64 row-late.z64 1507 00000058
python3 tools/check_rdram_post_grant_row.py pending.bin --check --summary \
    --reference late-a.bin --reference late-b.bin
```

[Console qualification](qualification/contention.md#post-grant-rdram-page-witness)

### RDRAM incumbent and follower readiness

`RUN 1507 0000005C` selects INC1. The same one-qword SP DMA and
mapped DPC NOP use pages `001D0000` and `001D0800`, with
reciprocal assignments and CPU targets. The incumbent SP read
uses 2 KiB beginning on the SP page, on the DPC page, or on
`001D1000`. The different-owner control offers an 896-byte
mapped NOP burst at `001D1080` and submits a distinct START
and END for the follower. A matching empty END launch omits
the incumbent. The CPU aligns with the empty VI window at
halfline 192 and stops VI before measuring. Refresh stays on
and is recorded at the endpoints.

The resident RSP has 28, 36 or 44 iterations in its release
delay. The CPU schedules the follower START at +198, +216 or
+234 Count from its epoch, with offsets −28, −16, −8, 0 and
+16 for SP incumbents. The mapped burst uses offsets −24,
−16 and −8. The empty-incumbent control uses −28, −8 and
+16 at the middle release delay. Raw records retain the actual
END write brackets. The RSP records END before its own offer
and takes later local snapshots at separate 4- and 20-slot
cuts. It retains queue, CURRENT, END and STATUS, the incumbent
tail tag, and the short-read destination tag. The SP-only
control repeats the tail cuts with both followers parked.

The quiet pair makes one dependent KSEG1 LW after both publicly
observed completions. The installed demand instructions and
address match RHG1. The worker retains separate last-negative
and first-positive SP and DPC observations. FullSync and ACK
follow the load. No RDRAM payload observer precedes the load
in the quiet pair.

`RUN 1507 00000060` supplements the late RHG1 calibration at
the +340 Count demand. The second device offer sweeps nine
4-Count steps from the earlier +220 gate, with both known orders.
Use both cold packets for that bridge and both archived late
controls as decoder references. INC1 retains the signed
SP-page-minus-DPC-page duration for each reciprocal pair. An
inferred last page needs timing support and a separately
captured pending witness at matching offer brackets.

```sh
python3 tools/scope_mailbox.py select accu64.z64 incumbent.z64 1507 0000005C
python3 tools/scope_mailbox.py select accu64.z64 bridge.z64 1507 00000060
python3 tools/check_rdram_incumbent.py incumbent.bin --check --summary \
    --reference late-a.bin --reference late-b.bin \
    --reference bridge-a.bin --reference bridge-b.bin
```

[Console qualification](qualification/contention.md#rdram-incumbent-and-follower-readiness)

### DPC fetch during a 176-byte SP write

`RUN 1507 000000A0` selects CWW1. A 2 KiB SP read is the incumbent
for the joint cases. The RSP queues one 176-byte DMEM-to-RDRAM write.
The two placements put 48 or 128 bytes of that write before the
same 2 KiB boundary at `0x1d1800`. Each visit offers exactly one
mapped qword, at either end of the 176-byte interval. The color
audit is appended after that CURRENT and SP idle are verified.
Reciprocal NOP and SetFillColor words encode initial, written and
mixed opcode/payload observations. The full settled backing, local
data and guards are checked before the audit overwrites any words.

The one-qword writer, unrelated-page writer, and writer-off visits
reuse the same command signatures. A known-before arm confirms
terminal CURRENT before SP release. In the late control the RSP
sees empty END after BUSY clears, and the DPC then consumes the
written qword.

Separate visits tap the head and tail backing words, CURRENT,
SP_STATUS, SP_DRAM_ADDR or SP_WR_LEN. The backing reads have a
register-only sham at the same installed PC. RSP-local pending
samples retain the older DMEM tail, SP queue and STATUS, and DPC
CURRENT, END and STATUS. The CPU retains its actual offer and
one-read Count brackets. Before/after RSP offer markers, the
pending marker, and the BUSY-clear marker have separate visits.
The BUSY-clear bracket includes RSP observation and CPU IP2
propagation. The decoder preserves when a marker was already
asserted at the first CPU poll.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cww1.z64 1507 000000a0
python3 -B tools/check_rdram_command_write.py raw.bin --check --summary
```

### Command placement during the split SP writer

`RUN 1507 000000A4` selects CWW2. It keeps the CWW1 2 KiB
incumbent, 176-byte SP write, both splits and both command qword
positions. It repeats the first two END apertures at +74 and +122
programmed Count. Within a comparison the writer and command data
stay fixed, while the mapped command moves through three placements.

- The command overlaps the writer.
- The command is disjoint and in the same 2 KiB page as the
  corresponding head or tail command. It moves by −512 bytes at the
  head and +512 at the tail.
- The command is 4 MiB above the overlap address, with the same low
  address bits.

The RSP-local cut reads END, DPC STATUS and the incumbent's last
DMEM word before reading CURRENT and then SP STATUS. The latter pair
can witness a terminal cursor followed by BUSY. The retained queue
state and incumbent word distinguish a queued writer from the
BUSY state after the incumbent. The local slot and CPU bracket for
its subsequent Cause.IP2 marker are both recorded.

Separate visits record CPU CURRENT, a register-only sham, and two
SP_STATUS cuts. The writer-off control retains the incumbent read.
The known-before control reaches terminal CURRENT before SP release.
The packet keeps the actual END and observation brackets and beam and
RI snapshots. The ROM checks addresses and device state, data, and
settled color and IRQ/ACK. The signed placement outcomes and order
witnesses are available in the host decoder.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cww2.z64 1507 000000a4
python3 -B tools/check_rdram_command_write.py raw.bin --check --summary
```

## Traffic and overlap witnesses

Short windows execute 64 dependent loads through a private 64-node KSEG1
ring. RDP fills a separate 512×128 RGBA16 buffer, with a terminal FullSync.
AI plays 128 zero bytes at DACRATE 1520 and BITRATE 22. SP reads 32 rows of
4096 bytes (128 KiB total) into halted DMEM. PI copies 32 KiB of this ROM
into another private buffer. These use the same traffic sizes as the
corresponding single-master probes.

The SI group uses 4096 dependent loads in a hot 16-load loop. Its backgrounds
are deliberately long enough to remain active: four 512×512 RDP fills and
a silent 1024-byte AI descriptor. The SI copies 64 bytes from the already
quiescent PIF RAM; it does not send commands to accessories or start a new
Joybus transaction. This longer window includes the short SI transfer's
completion. Its absolute durations should not be compared directly with
the 64-load groups.

Each active RDP/AI/SP/PI must be busy at both witnesses bracketing delay and
timing. Inactive slots must be idle at both. The SI treatment instead requires
busy before and idle after its long window. The status reads bracket the
Count window with a small polling gap; they are not electrical timestamps
of individual bus beats. AI is an active stream with sparse memory beats,
so some short windows can contain no AI beat.

RDP, AI and the extra DMA are launched in that fixed order by assembly.
They cannot start atomically. Matched status reads sample all three slots in
both arms. DP completion must raise MI.DP, and GPU pixels and DMA destinations
must replace inverted endpoint tags. SI verifies all 64 bytes. Every CPU
ring must return to its starting pointer. VI control, origin and horizontal
window must retain their configuration, and the observed line-counter
interval must stay within the visible field without wrapping.

All buffers are disjoint. Cleanup drains each submitted job, acknowledges
test-owned interrupts, restores device masks/cursors and VI state, and
restores borrowed SP DMEM. A previously pending PI interrupt is preserved.
Write-only RDP render state and AI DAC/precision settings are owned by the
fixture, as in the individual-device tests. Polling is bounded. An assembly
submission marker lets exception cleanup distinguish a prepared slot from
a job actually submitted to hardware.

## Phase and cache controls

The assembly executes the actual load body once before starting devices,
then stays inside that routine through setup and measurement. This prevents
the C caller or a polling helper from displacing its warmed instruction
lines. The final load is consumed before the ending Count stamp. Result
stores and status reads are outside the measured instruction window.

Each arm first waits through a preceding scanline to the same target line.
The 16-coordinate groups distribute target half-line counters across
80–320. The first eight delays are consecutive; the other eight use
`((n - 8) * 293 + 17) % 2048`. Group 824 uses 128 lines across 80–334,
with consecutive delays for its first 64 coordinates and
`((n - 64) * 73 + 17) % 2048` for the rest. Group 830 crosses 16 earlier
scanlines, 80–110, with eight fine delays: 128 distinct coordinates. Its
early positioning leaves room for warming and the long window while keeping
all measured loads in the visible field.

Every delay iteration is five CPU cycles, after the **last** MMIO status
read. Five is coprime with Count's two-cycle cadence and the three-CPU-cycle
period of the CPU/RCP clock relationship. No later MMIO can erase that
intended delay before the first Count stamp.

The Default RDP+AI and RDP+AI+SP groups also wait for a rising BANK
edge after warming. They retain their 16-coordinate beam and delay grid.
Both arms offer the devices at a fixed Count age from the edge and must
have overlapping offer-age brackets. The copied sampler and its live
block have fixed scratch addresses. The load train still starts after the
last device status read and the requested delay.

The anchored groups use fine delays 0–31 and scanlines across 80–328.
Both arms wait for RI_REFRESH bank 0→1 **before launching traffic**, after
warming. They preserve the Count bracket around the observed edge and the
starting stamp, exposing the polling uncertainty and launch-to-measurement
offset. This anchors to an observable bank transition, not a proven
electrical start of refresh. The extra device changes startup work; a common
edge and requested delay do not promise identical instantaneous bus phase.

## Full and fast modes

Both suites leave 824–853 on demand with reason `0x00100000`. Fast also
omits tests that took at least 500 ms in a cold Default run on an original
NTSC console with an Expansion Pak. The measurement includes loading the
test overlay and test cleanup. When several rows share a measurement, Fast
skips the whole group so a later row cannot rerun that measurement. Select
any of these rows with A or `RUN <id>` to measure it individually.

Open **Test sets** with C-left to select Fast, or send `FAST` over USB.
Fast omissions use reason `0x00020000`. The text checker accepts them with
`--allow-fast-mode`.

## Failure word

| Bit | Meaning |
|---|---|
| 0 | Target scanline wait expired |
| 1–3 | RDP, AI or extra-master busy/completion witnesses differed |
| 4 | VI configuration changed or the observed interval left the visible field |
| 5 | CPU pointer result or elapsed-time sanity check failed |
| 6 | Refresh bank transition was not observed within the polling bound |
| 7 | A submitted device failed to complete within the polling bound |
| 8 | RDP destination tags did not become the fill color |
| 9 | SP/PI/SI destination tags differed |

Bit 12 records the arm, bits 22:16 the coordinate index and bit 24 the pair
order. Setup skip 1 means a required initial device state was unsuitable.
Runner skip `0x100` means SDK Joybus did not drain.

### Short SP publication behind mapped DPC

`RUN 1507 00000064` selects DIP1. The old mapped NOP range,
`001D1080–001D1400`, is the INC1 DPC incumbent. Its control
offers an empty range from the same START. Both arms make the
same CPU START and END writes for the follower. The SP follower
reads eight bytes into DMEM `0D00` from `001D02C0` or
`001D0AC0`. Swapping those sources also swaps the one-qword
DPC list between `001D0900` and `001D0100`. VI aligns at
halfline 192 with an empty vertical window and stops before the
measurement. RI refresh stays active.

The RSP visits sweep the same RD_LEN PC through seven launch
delays. Independently repeated visits sample local DMA_BUSY,
DRAM_ADDR, the DMEM tag, DPC CURRENT, END or STATUS at one fixed
instruction slot. The jump over a programmable NOP lead changes
the elapsed RSP slots. Slots count instructions from RD_LEN and
do not measure elapsed CPU Count. In the delay-36 cells the
finer tag and BUSY samples have separate nearby cursor and flags
witnesses. The original INC1 CPU path still stamps the END
write and waits for SP and DPC settlement.

A separate CPU observer holds the RSP delay and the CPU START
gate fixed. One Count-bracketed LW per repeat observes CPU-visible
SP status, DRAM_ADDR, DMEM, or one of the DPC registers. A distinct
primer descriptor gives the earlier DRAM cursor its own value.
The SP status signals immediately before and after RD_LEN can
bound the offer from independent visits. The source-update
variant uses one Count-bracketed uncached SW of a second tagged
word, with a same-page neighboring-word store control and
independently retained final DMEM data. These stores are explicit
extra bus requests. Their Count brackets do not independently
timestamp visibility in RDRAM.

Quiet reciprocal probes reuse INC1's exact dependent LW and
retain the original SP image for those apertures. FullSync
and ACK follow the measurements. The decoder carries the
matched END, release, Count, beam and refresh observations,
pending-latch witnesses and known-order timing signatures.
An overlapping local or public bracket leaves the ordering
unresolved.

```sh
python3 tools/scope_mailbox.py select accu64.z64 dpc-publication.z64 1507 00000064
python3 tools/check_rdram_dpc_publication.py report.bin --check --summary \
    --reference late-a.bin --reference late-b.bin \
    --reference bridge-a.bin --reference bridge-b.bin
```

[Console qualification](qualification/contention.md#short-sp-publication-behind-mapped-dpc)

### SP offer crossover around the DIP1 DPC pair

`RUN 1507 00000068` selects DIP2. It keeps DIP1's eight-byte
SP read, resident delay loop, tag addresses, reciprocal pages,
stopped scanout and enabled refresh. It compares the original
empty and mapped DPC incumbents with a parked DPC. The parked
arm prepares a drained empty range before the measured aperture.
During the aperture its owner END and follower START/END store
slots execute NOPs at the same addresses. The Count and SYNC
instructions stay in place.

The CPU status cuts use delays 32, 36 and 40 at nominal START
+192. Delay 36 adds START +176 and +208. A single Count-bracketed
SP_STATUS load observes the two signals around RD_LEN. The
same CPU slots can run before START or after END. Both START
and END retain their actual brackets, including when an early
status read delays the pair. The decoder preserves each ordering
stratum and the incomplete marker bounds. The marker states
bound what the CPU saw through the SP status path.

Independent RSP reads at slot 25 cover all three backgrounds
and all five delay/START cells. Slots 9 and 33 supplement delay
36 at START +192. The observer reads one of DMA_BUSY,
DRAM_ADDR, the DMEM tag, DPC CURRENT, END or STATUS. Local
slots are instruction positions after RD_LEN. The CPU slot in
these arms is register-only. The source-store and same-page
neighboring-word sham repeat the delay-36 START positions,
keeping their actual Count brackets and the transferred words.

The original DIP1 selector remains the independent source and
page-history holdout. DIP2 retains signed START/END differences
and actual read/store apertures. A stimulus whose aperture moves
across START or END remains distinguishable in the raw data.

```sh
python3 tools/scope_mailbox.py select accu64.z64 dpc-offer-crossover.z64 1507 00000068
python3 tools/check_rdram_dpc_crossover.py report.bin --check --summary
```

[Console qualification](qualification/contention.md#sp-offer-crossover-around-the-dip1-dpc-pair)

### First mapped command capture around DIP2

`RUN 1507 0000006c` selects DSV1. At delay 36 and START +176,
+192 and +208, the first END still offers one mapped qword. Its
SET_FILL_COLOR data changes from A to B or B to A through the
one-shot CPU store slot. The SP and DPC pages swap independently
of the color direction. With the SP DMA offer replaced by a NOP,
the same resident loop and marker instructions provide a DPC-only
control. With all DPC offer slots parked, the color surface stays
untouched.

The tap spans the uncached SW and its SYNC. The matching store sham
redirects the same SW to a guard on the same SP source page. The
no-store arm and separate after-drain write verify that subsequent
reads of the command backing do not determine the rendered tag.
After the timed aperture, a second END offers a draw and FullSync
that use the captured color. A reference pixel and untouched guards
authenticate the audit. DPC CURRENT and the first completion bracket
are retained independently. If the audit sees the replacement, the
first qword could not have been captured before the store started.
If it sees the initial word, the replacement’s DPC-visible time
remains unresolved.

Independent untagged visits retain the source-store, local tag,
BUSY, DRAM_ADDR and CPU offer-marker observations. Separate
store-free page visits compare the warmed dependent KSEG1 load
on both probe pages against the corresponding solo and dry controls.
The outer START gates add one-shot marker visits to establish
separated offer orders. Treat the latency as a retained-page witness
and leave first-beat ordering unresolved where the marker and
aperture comparisons cannot establish it.

```sh
python3 tools/scope_mailbox.py select accu64.z64 first-dpc-data.z64 1507 0000006c
python3 tools/check_rdram_dpc_first_service.py report.bin --json first-dpc-data.json
```

### Quiet SP/DPC readiness crossover

`RUN 1507 00000070` selects DSV2. It uses DSV1’s installed CPU
and RSP images and the same two reciprocal pages. The quiet sweep
compares both requesters with each solo requester at SP delays
34, 36, and 38 and nominal START gates +176 through +208 in
4-Count steps. Each condition probes both pages at the unchanged
post-settlement dependent KSEG1 load. The +120 and +276 controls
also include the dry cell and separately sampled SP offer markers.

Five pairs near the crossover add independent CPU SP_STATUS
reads and RSP-local DMEM tag, DMA_BUSY, and DRAM_ADDR taps. Treat
the local tap positions as RSP instruction slots. DRAM_ADDR is
a public cursor. The DMEM tag and BUSY status establish their
own visibility brackets. The decoder pairs the actual release,
START and END apertures of the quiet and observer visits. When an
early MMIO read shifts START or END, both apertures remain in the
packet.

Three delay-36 gates have separate command-word and SP-source
store sweeps. Each uses the same CPU store and SYNC slots with
joint and solo controls. The command-word audit reads both tag
directions, includes a store-to-guard and an after-drain control,
and uses a later draw to authenticate the first captured word.
The SP-source visits retain the transferred tag and a guard-store
control. Store times and data selection are separate observations.

The quiet page witness identifies which solo page history is
compatible with the two load durations. The decoder requires
both probe targets within a reciprocal placement, matches the demand
openings to within two Count and retains the signed differences
and refresh snapshots. Only nonoverlapping device brackets
establish order directly. The quiet, sampled and store visits
retain separate records throughout.

```sh
python3 tools/scope_mailbox.py select accu64.z64 dpc-ready-crossover.z64 1507 00000070
python3 tools/check_rdram_dpc_ready.py report.bin --json dpc-ready-crossover.json
```

### SP-first handoff across a shared source page

`RUN 1507 00000074` selects DSV3. It holds the delay-36 SP
release and sweeps DPC START +196 through +204, with one-Count
steps near +200. In either reciprocal assignment the DPC command
and audit stay at offset `0x100` of their page. The eight-byte SP
source moves between offset `0x2c0` of the other page and the same
offset on the DPC page. The command bytes, source tags and scratch
instruction addresses are held across the placement comparisons.

The command-tag pair compares live SP and a suppressed RD_LEN
offer at the same Count-bracketed CPU store and SYNC. The source
tag compares live DPC and parked DPC, and has its own store-to-guard
control. Reciprocal color tags, an after-drain command-word store,
and the late draw audit preserve the independent first-data
witness. Quiet dependent-load controls at +120, +192, the fine
sweep gates and +276 use the separate-page placement.

Independent RSP local cuts preserve destination data, BUSY and
DRAM_ADDR. A separate Count bridge uses fresh SIG3/SIG2 markers
around the slot-25 local LW and one CPU SP_STATUS read per visit.
Other visits put DPC CURRENT in the same CPU read slot. The
decoder keeps the observed retirement interval, current cursor and
the store-tag capture bound separate. The reported capture bound
uses the beginning of SW for a replacement and the positive
completion observation for its outside limit. The actual CPU write
visibility and grant phase remain open within overlapping brackets.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-first-handoff.z64 1507 00000074
python3 tools/check_rdram_dpc_handoff.py report.bin --json sp-first-handoff.json
```

### Independent command-data and CURRENT apertures

`RUN 1507 00000078` selects DSV4. It keeps the delay-36 SP
program and START +200 command experiment in both reciprocal
placements, with the SP source either in the command page or
in a disjoint page. The original DSV3 selector retains its
independent controls.

The cursor observer compares the original `MFC0; LW; SYNC;
MFC0` with an adjacent Count close, `MFC0; LW; MFC0; NOP`.
Both use the same cached LW PC. The register-only sham replaces
only the LW slot. Visits run in even-length blocks so read
paths and solo/joint cohorts can be paired on the observed RI
bank, the actual beam bracket, release, START and END.
Each read retains the actual Count aperture and the raw value.

Separate color visits sweep the same single CPU SW at the same
PC with SYNC or a NOP in its following slot. The unrelated-page
sham writes through the same KSEG1 mapping and checks both
neighboring words. The captured command color, ordered SW
close, and final backing remain independent witnesses.
The late original-word comparison and after-drain color audit
stay in the matrix.

Independent SP marker visits offer DPC at +200, +212, +224,
and +240 with the same SP delay. They observe fresh SIG3/SIG2
around the slot-25 local load. Separate RSP-local taps retain
the data, BUSY, DRAM_ADDR and observed DPC END. The decoder
reports one-sided SP publication or BUSY comparisons only
when the actual read and END brackets are disjoint. It also
keeps signed command-capture and cursor edge bounds when their
intervals overlap.

```sh
python3 tools/scope_mailbox.py select accu64.z64 data-cursor-aperture.z64 1507 00000078
python3 tools/check_rdram_dpc_aperture.py report.bin --json data-cursor-aperture.json
```

### Short SP DMA eligibility

`RUN 1507 0000007C` selects DSV5. It retains DSV4's Count epoch,
HALT-release stamps, 36-iteration RSP runway, one-qword descriptor,
and mapped DPC offer at programmed +200. Visits reverse the page
assignments and cross a shared command/source page with separate
2 KiB pages. The parked DPC arm keeps the original worker schedule
and substitutes NOPs for the START and END offers.

Independent CPU one-shot visits read SP_STATUS, SP_DRAM_ADDR, or
the first DMEM data word. Each visit retains its own Count bracket,
actual release and DPC offer stamps, beam and RI endpoints, plus
settled descriptor, guard and ACK state. Separate RSP-local visits
read the first DMEM word at runway slots 13 and 25. CPU STATUS
reads in those visits timestamp the before/after signals around the
local load. The CPU and RSP data reads have distinct apertures.

The quiet signal arm changes the terminal RD_LEN write to a
SP_STATUS write that sets fresh SIG3. The same r2 load and terminal
instruction PC are used in both paths. The signal arm varies only
the loop seed between the long and shallow preludes. The scope
checks the staged IMEM runway and the settled pulse or DMA data.
It grades early and settled samples and requires an observed BUSY
sample in each DMA cohort. Intermediate timing results retain both
sides of each independently observed transition.

Taps before the programmed DPC gate can delay its actual offer.
Pair on the recorded release, beam and offer brackets when comparing
a live DPC cohort. The original DSV4 selector retains the separate
command-color and CURRENT witnesses used for grant-order comparisons.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-eligibility.z64 1507 0000007c
python3 tools/check_rdram_sp_eligibility.py report.bin --json sp-eligibility.json
```

### CPU SP_DRAM_ADDR sample aperture

`RUN 1507 00000088` selects DSA1, a narrow follow-up to DSV5.
It retains the actual HALT release, delay-36 prelude, one-qword
descriptor, page placements and the mapped DPC gate at programmed
+200 Count. Both visits preserve the same original CPU LW address.

The CPU samples at programmed +196, +198 and +200, with +192 and
+204 as surrounding controls. Separate visits use the original LW
and SYNC, the same LW followed by a dependent XORI, and a register
copy followed by that XORI. The original Count instructions bracket
each pair of slots. The decoder keeps returned data, signed read
widths and the actual release, START and END apertures. An early tap
can move the later DPC offer, including in the dry visit.

Independent SP_STATUS, CPU DMEM and RSP-local DMEM observations
retain the BUSY and payload controls. The RSP DRAM_ADDR arm reads
once at a selected instruction slot after the original RD_LEN
write. The first two slots use adjacent SP signals, and later slots
use the original before/after marker sites. A no-read RSP visit at
each slot keeps the same marker schedule. The CPU reads STATUS
in these visits to bracket the signals. Each visit reseeds the
post-offer instructions before installing its tap.

The CPU response duration and cursor classification remain separate
from the local RSP sample and its marker brackets. The fixture leaves
simultaneous RDRAM eligibility and first grant open. The original
DSV5 selector remains the broader timing and payload control.

[Console qualification](qualification/contention.md#cpu-sp_dram_addr-sample-aperture)

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-cursor-aperture.z64 1507 00000088
python3 tools/check_sp_cursor_aperture.py report.bin --json sp-cursor-aperture.json
```

### Empty DPC END at the SP cursor aperture

`RUN 1507 0000008C` selects DSE1. Each visit starts from a drained
mapped DPC range at `1D1080`. The four reciprocal treatments cross
a setup START with an equal-address END just before HALT release.
Each disabled END uses the same instruction slot as a NOP. The START
and its sham are bracketed before beam alignment. The scope retains the
halt release, delay-36 RSP program, one-qword descriptor and both
physical page assignments, with shared and separate 2 KiB pages.

The CPU uses the dependent LW/XORI and matched register-only body at
programmed +196, +198 and +200, with a +252 terminal control.
Independent RSP visits retain cursor reads at instruction slots 1, 2
and 7, their corresponding dry visits, and CPU STATUS brackets around
the marker transitions.

After every tap an identical empty-range drain retires any pending
START before the nonempty offer. The drain waits for the old CURRENT
and clear valid latches before allowing the original mapped START and
END instructions to run. This keeps the later offer on the same
schedule across treatments and places it after the read, including
at the programmed +200 equality. DSA1 retains its original offer
scheduler.

The decoder retains setup START, pre-release END, HALT release,
read opening and return, common drain, and later START and END
brackets. It reports signed shifts and intersects actual beam and
release-relative apertures by visit, page, programmed cut and observer.
CPU cursor data, read duration and RSP marker results stay separate.

```sh
python3 tools/scope_mailbox.py select accu64.z64 empty-end-phase.z64 1507 0000008c
python3 tools/check_sp_empty_end_phase.py report.bin --json empty-end-phase.json
```

[Console qualification](qualification/contention.md#empty-dpc-end-at-the-sp-cursor-aperture)

### DPC START address and START_VALID at the RSP launch edge

`RUN 1507 00000098` selects DLA1. It reuses DLX1's delay-28
RSP worker, empty and mapped incumbents and anchored CPU
DPC STATUS read and register-only sham. The prior DPC START
is `1D1080`. The successor START is `1D0100` or `1D0900`,
with reciprocal source placements and visit order.

The CPU keeps the original HALT release, START and END instructions
and Count brackets. At each gate from 182 through 194, three
independent visits sample RSP DPC_START, DPC_STATUS or DPC_END
at slot 9. All three use the same COP0 instruction address.
Gate 218 is the pre-START control. Gate 144 uses the same sample PC
after a longer RSP wait at slot 233 to let the mapped predecessor
and successor drain. The guest checks the two endpoint states and
the original payload, cursor, completion and ACK guards.

The decoder keeps actual release-to-START and release-to-END
intervals, beam and RI phase, and all three raw values. Its match
joins the independent visits by incumbent, reciprocal placement,
gate and anchored CPU read or sham. A changed START address,
START_VALID and the END witness describe the visible latch state.
The comparison leaves hardware issue order open where apertures
overlap.

```sh
python3 tools/scope_mailbox.py select accu64.z64 dpc-start-address.z64 1507 00000098
python3 tools/check_dpc_start_address.py report.bin --json dpc-start-address.json
```

### Empty DPC END to SP release spacing

`RUN 1507 00000094` selects DSE2. The aligned DSE1 RSP worker still
offers one tagged qword and drains it before BREAK. The CPU starts
from a drained DPC range with no pending START. A single fixed slot
selects a NOP, the empty END, a DPC STATUS write with all command
bits clear, or a write of the existing zero to VI_H_START with VI
stopped. Both visits reverse the treatment order and exchange the
physical SP and DPC pages.

The same CPU write and release PCs surround a SYNC, a Count stamp
and a selected 0, 2, 8, 24 or 128 NOPs. The pre-slot wait compensates
for the NOP count. Each visit records the actual write and release
brackets, the previous halfline-192 beam bracket, and RI snapshots.
Separate CPU SP_DRAM_ADDR and SP_STATUS visitors use the dependent
DSE1 tap at programmed cuts +196 through +204 in steps of two.
The register-only tap is retained at +198 and +202.

An independent visitor uses cached MFC0 Cause with only MI.SP
unmasked and CPU interrupt delivery disabled. The cuts are +198,
+202, +204, +206, +207, +208, +210 and +224. The RSP sets a sticky
interrupt in its existing SIG0 instruction immediately before
RD_LEN. The dry visitor issues SIG0 alone, and still completes the
same DMA and final BREAK. The Cause cut uses only cached CPU
instructions. A positive dry Cause sample flags the run while the
scope still collects the remaining visits. The observed marker
includes HALT release acceptance, RSP execution and propagation
to IP2.

The original empty drain and deferred mapped START/END guard run
after each cut. The decoder pairs each treatment with its same-gap
NOP and retains signed Count shift bounds, raw readbacks, separate
read widths, intersecting opening brackets and RI agreement.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-release-window.z64 1507 00000094
python3 tools/check_sp_release_window.py report.bin --json sp-release-window.json
```

### CPU DPC response before an incumbent launch

`RUN 1507 00000090` selects DLX1. It reuses INC1's SP-on-SP
delay of 28 around gate 190 and DIP1's local STATUS slot 9 around
gate 192. Both visits reverse the test order and cross the physical
page assignments. INC1 includes the no-incumbent control, and DIP1
crosses empty and mapped DPC incumbents.

Before each launch, a warm cached instruction sequence executes a DPC
CURRENT load for INC1, a DPC STATUS load for DIP1, or the same-slot
register move. The free-running sequence carries the read cost into the
launch. The anchored sequence waits for a common Count target after the
read or move. Compare the actual release, START and END brackets to
establish which visits share an aperture.

Separate visits observe RSP STATUS and CURRENT, reciprocal settled page
loads, or an independent DIP1 DMEM tag. The decoder retains read return,
beam, owner offer, SP release, START, END and completion stamps. It
reports signed shifts and compares settled probes against the
independent known-order calibration, including the age from the last
observed completion. The settled signature leaves first-grant order
unresolved. DCR1 is the independent CPU register-duration control.

```sh
python3 tools/scope_mailbox.py select accu64.z64 dpc-launch.z64 1507 00000090
python3 tools/check_dpc_launch_crosscheck.py report.bin --json dpc-launch.json
```

## Reciprocal readiness at the last mapped incumbent parcel

`RUN 1507 0000009C` selects INC2. It keeps the INC1 CPU demand, the
eight-byte SP follower and the mapped follower on the same installed
instruction and data addresses. The mapped incumbent is the same
896-byte NOP range. The DPC gate advances in single Count steps around
each of five RSP delay settings. The no-incumbent and three SP-incumbent
placements provide early and late controls. Reciprocal visits reverse the
CPU probe page, swap the SP and DPC follower pages and reverse sweep order.

Each visit records DPC STATUS before RD_LEN and in the delay slot of the
subsequent RSP jump. Fixed later RSP reads capture CURRENT, END, STATUS,
SP BUSY and the follower word. The two reciprocal demand rows each have
their own pending witness. CPU offer and demand brackets, the two public
retirement brackets, RI snapshots and settled tags are retained.

`tools/check_rdram_incumbent.py --summary` takes the original RHG1 late and
bridge packets as `--reference` inputs. It reports whether both observed
CPU offers overlap, both probes witness pending work and the signed
SP-page-minus-DPC-page demand distinguishes the two calibrated last-page
signatures. It records the sampled readiness separately. A public cursor
or latch transition alone leaves grant order unresolved.

```sh
python3 tools/scope_mailbox.py select accu64.z64 incumbent-parcels.z64 1507 0000009c
```

### Count labels and mapped command publication

`RUN 1507 000000C0` selects DSC1. Select `000000C4` or
`000000C8` to rotate which Count seed occupies each visit slot
without changing the timed body. An idle RDP accepts the same
mapped SetFillColor qword at `1D0900` on each visit. The SP stays
halted. A fresh line-192 VI interrupt establishes the launch
bracket. The worker reads the beam and stops the empty-window VI
before the timed offers. The CPU masks interrupt delivery and
writes `60000000`, `60000001` or `60000002` to CP0 Count at
the same cached PC.

A fixed warm instruction body offers START and END. A jump into
a NOP slide adds 0–55 CPU instruction clocks one at a time
after the END write, with two later cuts at 72 and 96. Each
visit samples one uncached command store or one dependent
DPC CURRENT read. Both share the same patched instruction slot.
The packet records the fresh edge before the Count write, the
raw stamps in the seeded clock, both offer brackets, the tap
and ordered close, the independent terminal cursor and raw
FullSync MI.DP before acknowledgement. RI is sampled before
and after the measured interval.

The original and replacement fill words are held across all
seeds in a direction, then the two color values exchange roles.
An independent draw and FullSync audit checks the captured
color and guards after the timed range drains. Early and late
writes authenticate the two marker values. The register-only
visit keeps the store site inactive. The two late cuts score the original
color and terminal cursor. Earlier cuts retain both observed
outcomes. Separate DSV3 and DSV4 selectors retain their original
SP and page placement controls.

```sh
python3 tools/scope_mailbox.py select accu64.z64 count-publication.z64 1507 000000C0
python3 tools/check_rdram_dpc_count.py report.bin --check --json count-publication.json
```

### Pre-offer RSP signal aperture

`RUN 1507 000000AC` selects PSG1. It keeps the DSV5 worker addresses
and the original SIG0, RD_LEN and SIG1 slots. The RSP sets SIG0 one
slot before the single-qword offer and sets SIG1 one slot after it.
The settled dry control substitutes a terminal SIG3 write at the
RD_LEN slot. Both paths run with parked and live DPC, reciprocal page
assignments, and the same aligned beam preparation. The beam reaches
halfline 192 with an empty vertical window and H_START closed before
VI stops. Capture RI at the endpoints of each visit.

The compact CPU STATUS tap uses the same load and Count PCs as DSV5
and consumes the read word in the former SYNC slot. The original
SYNC tap and a register-only sham keep their own results. The live
DPC END gate moves from +200 to +180 in an additional STATUS sweep.
Use the realized HALT-release, beam, and DPC-offer brackets when
comparing the dense cuts. A STATUS sample can reveal SIG0 while
BUSY and SIG1 are clear. The bracket timestamps CPU readback of that
combination.

CPU DMEM reads use separate visits. In one additional visit type the
RSP reads its first destination word at slot 13. CPU STATUS supplies
an independent sample between the adjacent SIG3 and SIG2 markers.
BUSY, that marker window, and the saved old word must all be present
in the same visit to report the combined witness. Final cursor,
payload and ACK guards remain in the packet. DSV5 keeps its original
selector and timing checks.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-pre-signal.z64 1507 000000AC
python3 tools/check_rdram_sp_pre_signal.py report.bin --json sp-pre-signal.json
```

### RSP retirement and SP interrupt publication

`RUN 1507 000000B0` selects SIP1. VI settles through an empty
vertical window and stops. PI, SI, AI, SP DMA and mapped DPC work
remain idle. MI enables only SP and CPU interrupt delivery stays
masked. RI is sampled outside each primary aperture.

A resident RSP program performs 240 dependent integer additions,
stores the result at DMEM `0x100`, and sets SIG0. It reads the
prepared software-halt word before the final instruction at IMEM
`0x4D4`. That instruction either writes SP_STATUS (SET_HALT with
or without SET_INTR) or executes BREAK (with or without
interrupt-on-BREAK armed). Every arm executes the same preceding
instructions at the same PCs.

The next instruction stores a separate result at DMEM `0x104`.
The guest verifies its agreement with the stopped PC, including
software HALT settling either before or after that instruction.
A guard in the next slot at DMEM `0x108` detects further execution.
It verifies the common work, BROKE, raw MI.SP and Cause.IP2 after
settling, and confirms the SP ACK clears both interrupt witnesses.

The fixed warmed CPU sampler uses the PSG1 dependent read shape.
It brackets HALT release and executes just one observation per
visit from the same PC. Separate visits read SP_STATUS, raw MI,
Cause.IP2, the work word, or the successor store. A register-only
sham preserves the instruction slots. Reciprocal visits reverse
the sweep and add one CPU clock in the delay sled. The dense cuts
use 160…216 programmed Count after the release bracket's close,
with earlier and later controls. The packet retains the actual
release and read brackets. It makes no ordering claim when
independently sampled apertures overlap.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-irq-publication.z64 1507 000000B0
python3 tools/check_rsp_irq_publication.py raw.bin --check
```

[Cold qualification](qualification/contention.md#rsp-retirement-and-sp-interrupt-publication)

### CPU SIG0 yield and the RSP task-kind word

`RUN 1507 000000BC` or **CPU yield task kind** selects YTK1.
The resident RSP worker at IMEM `0x100` checks SIG0 after each
set of 24 dependent additions. A normal exit completes all
12 sets. A recognized yield publishes the work completed at
the matching SIG0 poll. Both paths store a distinct result
word before executing the same BREAK with its interrupt enabled.

Only DMEM `0xFC0` varies across the task-kind controls (zero,
graphics one, audio two). The worker never reads the task
header. The cached CPU sampler aligns HALT release to a
free-running Count grid and brackets a single SET_SIG0 store
at ages +64 through +416. A NOP in the same CPU instruction
slot supplies the no-write control. Reciprocal visits reverse
the matrix.

Independent visits sample SP_STATUS and DPC CURRENT once or
poll raw MI.SP and Cause.IP2 after the CPU offer. A separate
DMEM visit reads the result at an earlier slot before the
write deadline. The other observers use a register-only
instruction in that slot. The
packet retains the actual issue and response brackets and
the last clear poll when one exists. A first positive poll
with no negative sample is an upper bound. A fixed +832 Count publication check and a bounded drain precede
the final DMEM, SP PC, HALT/BROKE and ACK checks.

VI is stopped and no SP DMA is used. A companion arm launches
a mapped NOP range before SP release, from the same CPU
instruction schedule. Its independent CURRENT readings and
settled FullSync distinguish a live mapped reader from the
zero-write DPC_STATUS sham. Only SP is unmasked at MI, and
CPU interrupt delivery stays disabled in both arms.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ytk1.z64 1507 000000BC
python3 -B tools/check_rsp_cpu_yield.py --check raw.bin
```

### SP interrupt and Cause sampling phase

`RUN 1507 000000B4` selects SCP1. It uses the SIP1 resident RSP
program at IMEM `0x100`, including both IRQ-enabled stop instructions
and their dry controls. Each CPU visit aligns to a free-running Count
boundary, then moves the release across six cached CPU slots. A
complementary delay holds the programmed observation time fixed for
each age and reciprocal pair. The packet keeps the realized anchor,
release and sample brackets.

Independent visits read raw MI, SP_STATUS or CP0 Cause. Both Cause
arms execute MFC0 at the same PC. One uses ANDI in the following
slot and one inserts a NOP before it. The full Cause word and consumed
IP2 bit are stored after the timed bracket. Each edge estimate
retains individual last-negative and first-positive samples.
Aperture pairs also retain actual overlap and signed opening differences.
The guest checks quiet state, stopped PC, DMEM markers and ACK in
both stop modes. The signed timing intervals remain observations.

`RUN 1507 000000B8` selects the same experiment with an enabled,
already-pending MI.VI line. It latches VI through an empty vertical
window, then stops scanout for the timed visits. Two CURRENT
snapshots after settling confirm that the beam readback is stable.
Cause.IP2 must already be set in this control and stay set
through the SP ACK.
The final VI ACK clears the aggregate line.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-cause-phase.z64 1507 000000B4
python3 tools/check_rsp_cause_phase.py raw.bin --check
```

### Short SP DMA word and BUSY retirement

`RUN 1507 00000080` selects DSV6. It uses the DSV5 runway, stopped
scanout, and reciprocal separate-page placements. The SP transfers
eight bytes from `1D02C0` or `1D0AC0` to DMEM `D00`. The mapped
START/END offer uses the other page at programmed Count +200. Its
parked control executes the same CPU schedule with no DPC offer.

The RSP samples the first DMEM word between adjacent reads of DMA_BUSY
or SP_STATUS. The word-first control moves both register reads after
the load and retains the first post-load read at the same instruction
slot. Single-word and single-DRAM_ADDR visits provide independent
controls. Slots 12–27 sweep the transition on separate launches, with
slots 8 and 60 as early and settled controls. The word load keeps its
IMEM PC. Only the runway and tap instructions change across slots and
observers.

A separate CPU SP_STATUS sweep retains actual Count brackets and the
RSP signals around a fixed local slot. The local observer visits use
a register-only CPU sham. The packet also records the beam, HALT
release, START and END brackets, RI endpoints, final SP and DPC state
and raw MI around ACK. The decoder reports the order within each
visit and compares tap orders at intersecting CPU apertures. A new
word followed by a BUSY-set read is a direct same-launch witness.
Other tuples bound the observed edges at instruction-slot resolution.
Use the [DSV4 settled page witness](#independent-command-data-and-current-apertures)
for grant-order evidence.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-retirement.z64 1507 00000080
python3 tools/check_sp_retirement.py report.bin --check --json decoded.json
```

[Cold qualification](qualification/contention.md#short-sp-dma-word-and-busy-retirement)

### Short SP DMA control-register interlock

`RUN 1507 00000084` selects ISD1. It uses the DSV6 beam and release
worker with parked DPC, VI format disabled, and the same eight-byte
descriptor from `1D02C0` to DMEM `D00` throughout. The RSP
writes DRAM_ADDR one or two instruction slots before RD_LEN. With
two slots, the intervening instruction is a NOP or the original
SET_SIG0. Separately, the slot at LW−3 contains SET_SIG3 or a NOP.
The RD_LEN and local observer PCs stay fixed. Local DMEM, standalone
DMA_BUSY, SP_STATUS, and DRAM_ADDR retain separate raw observations
with word-first and word-only controls.

Independent CPU STATUS visits sample the SIG2 marker after the
RSP's slot-18 observation. Each visit keeps the RSP observer and
records the actual Count bracket of the CPU read. The local-only
visits use the register sham. Use those visits to assess the word
and BUSY transitions.

The DSV5 CPU-local-port subset uses the original RSP register
program and the original fixed CPU tap PC. At programmed +196,
+198 and +216 Count, separate reciprocal visits execute a KSEG1
DMEM LW, a NOP, or a STATUS LW. The original SYNC and the Count
captures bracket each path. Compare the returned word and raw
STATUS at matching openings. The signed LW-minus-sham duration
includes the original SYNC path. CPU STATUS comes from its own
launch. The older DSV4 settled-page observation supplies
independent grant-order evidence.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-interlock-dsv.z64 1507 00000084
python3 tools/check_sp_status_interlock.py report.bin --check --json decoded.json
```

[Cold qualification](qualification/contention.md#short-sp-dma-control-register-interlock)

## Non-RDRAM register and requester pairs

#2433 (MBC1) uses single, aligned CPU word reads from a fixed warmed
instruction slot. It measures CPU return and an independent one-shot
peer observation from separate Count brackets. Default visits the
quiet control, SP/PI/SI/AI DMA, and the mapped and XBUS DPC routes.
The full scope adds phased apertures, resident RSP issue and a settled
VI horizontal-window comparison. Reciprocal visits reverse port and
cut order. A register-only control and an uncached RDRAM word share the
same CPU slot. The CPU target map includes DMEM, IMEM, SP_STATUS,
DPC_STATUS, DPC_CLOCK, DPS BIST, MI_INTR, VI_CURRENT, AI_LEN, PI_STATUS,
RI_REFRESH, SI_STATUS, the cartridge header, and a PIF RAM data word.
The PIF visit reads an ordinary data word and uses RD64B with the
existing idle packet. It never writes a PIF command or control byte.

In Default and matrix, the +32 DMEM and IMEM reads use matched
quiet and SP DMA offers at +160 and +2,752 from an RI BANK rise
on the two passes. MBC1 v4 packs the lower and upper refresh ages
in the high and low halves of these rows' unused second terminal.
The ROM checks the actual opening, the independent read costs and
the active-minus-quiet stall within each pass.

RI_REFRESH runs as a timed CPU target in quiet, ordered-register
and compatible peer arms. During SP DMA and both DPC fetch paths,
the packet samples RI in setup and after drain. This follows the
[RI observer interference control](refresh.md#explicit-refresh-contention).

| Selector | Workload | Observable |
| --- | --- | --- |
| Default | One cut per CPU access and quiet, SP, mapped DP, XBUS DP, PI, SI or AI, plus reciprocal DMEM tags | CPU return, peer progress, and producer/consumer visibility |
| `1` | Six phase cuts per CPU access across all peers | CPU return, cursor, BUSY, remaining length, or beam |
| `2` | Ordered CPU target pairs, two read spacings, and address-routing controls | Both read durations and actual gap, RSP local alias tag, DPC terminal cursor |
| `3` | Ordered offers between distinct requesters, quiet and settled VI background controls | Primary progress, contender offer bracket, and independent settled witnesses |
| `4` | CPU/SP local-port crossover with resident RSP and both SP DMA directions | CPU return, RSP-local tag and cursor, separate CP0 Cause cut |
| `5` | CPU PIF data read during an autonomous RSP-issued DMA, SI idle | CPU Count, fixed-slot DMEM tags and local BUSY, sticky SP IRQ |
| `6` | Same PIF/SP crossover with a preceding SI RD64B | Same cuts, SI offer bracket and settled packet guards |
| `7` | MI_INTR and SP_STATUS across a primed SP DMA return | Half-Count CPU bracket, separate RSP head, tail and BUSY cuts |

The ordered paths use documented addressing as a functional control.
The RSP executes scalar local reads with high address tags and separate
SP and DPC COP0 reads. The DPC starts a mapped list with high bits tagged
and checks the terminal cursor and FullSync at the expected 24-bit
address. XBUS has its own FullSync list in DMEM. The RDP command DMA
offers these two memory paths; the RSP COP0 map supplies SP and DPC
registers. Arbitrary CPU-space register reads are outside those native
instruction interfaces.
[SGI RSP Programmer's Guide, chapter 4 and XBUS command intake](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82) ·
[Nintendo SDK register map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The ROM checks the timed dry arm, the quiet and active SP-memory response,
functional route witnesses, DMA payload markers and retirement, and the
realized Count brackets. The two stable endpoints of each DMEM tag
transition are scored in the ROM. The host keeps both absolute access
intervals and signed differences.
Progress comparisons require intersecting actual observation brackets.
A late CPU return can push an observation past its nominal cut. The
packet retains that shift so a later read cannot stand in for peer
progress at the earlier cut. VI_CURRENT records beam phase. The packet
does not expose individual VI fetch grants.

The SP-local crossover uses one CPU LW or SW and a fixed RSP worker.
The RSP samples the tag at word slot 40, BUSY at slot 41, and the DMA
cursor at slot 44. A separate CPU read of CP0 Cause samples RSP BREAK
at one of two scheduled cuts. The CPU reads the RSP's saved samples
only after the aperture. Same-word CPU and RSP stores run in separate
producer/consumer arms. The DMA arms keep the offer PC and 320-byte
transfer fixed and compare a word near a parcel boundary, an interior
word and a disjoint DMEM word. The IMEM port uses an unused word beyond
the resident program. Versions 2 and 3 retain the half-Count opening
phase. Version 3 has the guarded RI coverage described above.
In the local-port comparisons, the decoder pairs each access with the
register-only control at the same measured release and opening phase and
the same preceding RI sample. It reports paired RSP cursor, tag, and BUSY
values even when a CPU stall makes the separate Cause cut too late to match.

Figures 6A and 38 of the hardware patent distinguish the internal
address and data paths. The packet separates CPU return, RSP issue
and payload visibility so a stalled CPU instruction cannot stand in
for the duration of a data grant.
[Coprocessor interconnect and CPU interface](https://patents.justia.com/patent/6593929)

```sh
# RUN 2433 00000001   # Phase matrix
# RUN 2433 00000002   # Ordered reads and address routing
# RUN 2433 00000003   # Requester pairs
# RUN 2433 00000004   # CPU/SP local-port cuts
# RAW 2433
python3 -B tools/check_mmio_bus.py --check --summary mbc.bin
```

[Two-boot qualification](qualification/contention.md#mbc1-non-rdram-bus-and-sp-local-timing).

### CPU PIF read and an autonomous SP DMA

PSP1 starts the resident RSP worker at IMEM `0x680`. A scalar delay
changes the age of its 64-byte RDRAM-to-DMEM offer while keeping the
offer PC and CPU LW slot fixed. The two dry visits annul the LW, and
the register sham reads MI_INTR. The PIF arm reads the ordinary word
at physical `0x1fc007c0`. The RD64B variant offers an independent SI
read with the existing no-command PIF packet after SP release. Each
CPU treatment has an RD64B-only dry control at the same scheduled
opening. Both profiles leave VI stopped.

The CPU warms the entire sampler before observing a low-to-high
RI_REFRESH bank transition. Both launch ages retain the actual RI
edge and release brackets. The CPU holds Count, value and Cause
samples in registers until after the LW aperture and the independent
SP interrupt. The worker keeps the DMEM head word, tail word and
DMA_BUSY in registers at fixed instruction slots. The head slots
are 1, 8, 18, 34 and 58 after RD_LEN. Their tail and BUSY samples
follow one and two slots later. A sticky SP interrupt from BREAK
marks the end of the worker, after it has saved the samples.
CPU interrupts stay disabled. RI is sampled again after both
devices have settled.

The ROM requires an interior completion at two fixed delay settings.
The programmed scalar loop gives a conservative earliest offer
after the CPU opening, and a positive post-load Cause sample plus
the worker's final new tags and clear BUSY bound DMA completion
before CPU return. The worker executes at least 32 scalar slots
between that BUSY sample and BREAK. The IRQ interval is wider when
the first positive Cause value is sampled directly after the load.
Use the independently polled late IRQ brackets and local tags for
edge comparisons. The local samples identify changes by instruction
slot and do not timestamp an individual grant.
[SGI RSP Programmer’s Guide, chapter 2](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26)

```sh
# RUN 2433 00000005    # SI idle
# RUN 2433 00000006    # SI RD64B control and overlap
# RAW 2433
python3 -B tools/check_mmio_pif_sp.py --check --summary psp.bin
```

### Cartridge word return and SP DMA

**#2510 PRS1** issues a single aligned uncached LW from `0xb0000000`
with a dependent use in warmed cached code. The same Count bracket
surrounds an elapsed-matched ALU sham. The parked controls keep SP
halted. The live arms release a resident RSP worker, which issues one
64-byte DMA in either direction at a fixed IMEM instruction. A
straight-line RSP runway changes the DMA issue age. Independently,
the CPU executes one of two fixed-length paths from SP release to
its opening stamp at 259 or 260 Count. Count pairs spaced three
CPU clocks apart recover the clock halves of both access stamps.
The SP-only arm
starts polling CPU Cause immediately after the opening so it can
bracket BREAK while the other arms execute the LW or sham.

The RSP records its first clear local BUSY sample and runs a fixed
scalar tail before raising the BREAK interrupt. During the LW or sham
the CPU runs with only SP routed to Cause, no interrupts enabled,
VI stopped and all other engines parked. It reads no other MMIO
until the access bracket has closed. The rising RI BANK bracket
precedes the launch, and the next RI read follows DMA retirement.
The scalar pipeline rate bounds the earliest offer from the release
stamp. The fixed tail bounds the latest clear BUSY sample from the
first positive Cause bracket.
[SGI RSP Programmer’s Guide, clock speed and DMA](https://www.manualslib.com/manual/1954177/Nintendo-Ultra64.html?page=26)

The return cut uses a 128-byte read or a 256-byte write and raises
a separate SP interrupt from the RSP after offering it. The CPU
takes one SP_DMA_BUSY sample immediately after the closing stamp.
A positive Cause sample after the access
and a set BUSY bit on the ensuing read identify a transfer that was
already offered and still in progress at the CPU return. The RSP
saves its local sample and halts before the guest checks the payload.

The packet retains the loaded word, both PI domain tuples, PI status
and address latches, SP registers, source and destination guards, and
the launch, access and interrupt brackets. The compact and full matrices
leave PI Domain 1 at its inherited settings. The fixture performs no
cartridge writes.
Cleanup restores the PI cart-address latch, SP state and VI registers.
The cart timing bands apply to the qualified SummerCart64 firmware and
Domain 1 tuple. The compact matrix covers both CPU openings, the
441-slot write cut, and the 448-slot return witnesses. The 256-byte
write at 441 RSP slots and a 260-Count CPU opening is checked for
221–222 CPU clocks and a 2–4-clock increase over the parked cart arm.
[Nintendo 64 Programming Manual, chapter 8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 prs1.z64 2510 1
python3 -B tools/check_pi_rom_sp.py capture.bin --check
```

`RUN 2510` selects the compact Default matrix.
`RUN 2510 00000001` selects the full sweep.

`RUN 2510 00000002` and `RUN 2510 00000003` visit the PI-LAT matrix
in reciprocal order. They change only Domain 1 LAT and restore it on exit.
At LAT `40`, `41`, and `42`, the matrix crosses a 256-byte SP write
with the original 259-Count opening at all six CPU phases relative to
a guarded DPC origin. It checks the realized phases at release and at
the LW using separate Count pairs, and retains the RI BANK bracket.
At each phase, it pairs the parked LW with active LW and ALU controls at
RSP delays of 439, 440, 441, 442, and 448 slots. An independent completion
visit replaces the early interrupt instruction with a NOP so that its
polled interrupt bracket refers to BREAK. The ROM checks the signed
cart-minus-parked durations, post-access BUSY, and local RSP poll counts.

[Console qualification](qualification/contention.md#prs1-cartridge-word-return-and-sp-dma)

### Cartridge reply and posted SP write

**#4021 DBR1** measures a single cartridge-header LW at `0xb0000000`
and its dependent OR. The PI control changes Domain 1 LAT from `0x40`
to `0x60` on the calibrated direct SummerCart64 setup. The fast
control reads MI_VERSION from the same CPU instruction. The CPU can
post a tagged DMEM SW before the load or after its dependent result.
An otherwise identical visit omits the store or writes the existing
value. The store bracket bounds CPU issue. A resident RSP worker makes
one local observation per visit and publishes it before BREAK. The
CPU samples sticky Cause.IP2 with CPU interrupts masked.
[VR4300 User's Manual, §6.3.3 and write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

Separate visitors launch a tagged 8-byte RSP DMA into or out of DMEM
at one fixed IMEM instruction. A release-only CPU control brackets
the offer using the earliest scalar issue and the latest BREAK after
a short RSP tap. The load and DMA visitors sample incoming DMEM or
the RSP's local DMA_BUSY. Another visit makes one uncached CPU read
of the outgoing backing word. The primers are at the same offset in
the DMA word's 2 KiB row and in the next row. The probe records these
addresses without inferring a memory device or bank map.

The leaf at `0x801a8000` warms its complete code and live sample lines
before the rising RI BANK bracket. It primes the selected row after
the bank settle, then gates SP release and CPU access separately
against the guarded DPC phase reference. VI is stopped after the
quiet-video preparation and automatic refresh stays enabled. There
are no RI reads between the primer and the end of the timed visits.
The packet retains both triplets, launch and return brackets, PI cart
address and timing settings, the raw observer data, guard results
and the restored state.

The ROM checks phase, read data, retired DMA, tag ordering where
physically bracketed and settled guards. It checks the quiet and
posted-write CPU read durations on the calibrated flashcart
configuration and the independent fast-register path. The isolated
DMA competition timings and intermediate publication samples are
retained for comparison. The exact PI data-ready edge and downstream
write acceptance are outside the observed brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dbr1.z64 4021 1
python3 -B tools/check_dbus_reply.py capture.bin --check
```

`RUN 4021` selects the compact Default matrix. Parameters 1 and 2
run the full sweep in reciprocal starting orders.

### Cartridge reply and SP data direction

DRT1 (#4040) uses the DBR1 Count sampler and a resident RSP runway to
move a single tagged eight-byte DMA across a dependent cartridge
return. The CPU issues one header LW and its dependent OR. The
RSP offers RD_LEN or WR_LEN from one IMEM PC after a configurable
number of NOPs. A separate donor ends at that PC to bracket when
the same prefix reaches the offer slot. The donor reports the
slot and the actual DMA visits report acceptance and payload
observations separately.

The CPU keeps its issue PC and moves the cartridge return with
small PI Domain 1 LAT changes. A reciprocal set keeps stock LAT
and moves only the RSP offer. The CPU warms the installed worker
and live trace, brackets a rising RI BANK edge, and primes an
uncached word on the same row as the DMA payload. The guarded
DPC origin sets the realized release and read phases. VI stays
stopped after crossing an empty field. The timed worker reads
Count and Cause while it observes the independent RSP marker.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The RSP samples the incoming local tag or DMA_BUSY on separate
visits. An uncached CPU backing read replaces the cartridge LW
in the outbound publication control. Fixed-work visits balance
the RSP runway lengths and compare the marker with and without
the optional observer. The quiet MI_VERSION LW and same-value
DMEM store exercise the CPU bridge paths. The empty-command
control compares a private RSP DPC_END with a sham and a separately
timed CPU DPC_END. All three retain an empty frozen range.
[RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The guest records the distinct offer, BUSY, word publication,
dependent return, and BREAK apertures. Payload tags, read results,
device retirement, route state and phase witnesses contribute
to its verdict. The sample intervals bound points visible to
software. A precise PI data-ready time or an internal data-bus
grant would require a separate witness. Parameters 1 and 2 run
both orders with opposite starting order. Default and selector
3 run the same 160-visit compact matrix across both release phases.
At pre-offer 324 and CPU delay 104 Count, Default checks the
incoming DMEM word at cuts 12 and 24 and the outbound DMA_BUSY
bit at cuts 4 and 24. Each tap has its own launch with both
stock LAT and LAT +4. The old and new words and the asserted
and clear BUSY values are exact checks. Each launch also checks
the final qword, DMA cursors and guards.

Parameters 4 and 5 begin in opposite orders and examine the outbound
release with one RSP issue slot between successive cuts. BUSY, WR_LEN
and the SP DRAM cursor each get a separate launch. Matched no-DMA
marker and register-read launches bound the cost of the RSP tap.
At cuts 4 and 24 the outbound WR_LEN reads `0xff8` and the DRAM cursor
has advanced eight bytes, even though the early BUSY tap is asserted.

A separate visit stages a second pair of guarded addresses after the
initial offer. It writes another WR_LEN at the tap PC and samples FULL
in the next slot. Both destination qwords must contain their distinct
source tags, both cursor increments must be visible after completion,
and FULL must be asserted at the cut 4 and 24 anchors. Intermediate
FULL and BUSY cuts locate the observable transition windows. The FULL
sample also reflects the new request at a cut where the earlier DMA
can already be idle.

The CPU backing control replaces the cartridge read with an uncached
load from the destination. The same Count phase gate and BANK bracket
align it with a no-DMA read. The early and late anchors grade old and
new words. Intermediate return stamps show when a read took longer
with DMA active. A new word after an extended read gives a visibility
bound at the return and leaves its arrival during that read unresolved.
Default includes the WR_LEN, cursor, successor and CPU backing anchors
alongside the original BUSY and LOCAL checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 drt1.z64 4040 1
python3 -B tools/check_dbus_ready_turn.py capture.bin --check
```

[DRT1 packet decoder](../tools/check_dbus_ready_turn.py),
[original-console qualification](qualification/contention.md#drt1-a-phase-dependent-cartridge-reply-and-sp-transfer).

### Early command visibility and a pending cartridge reply

CBS1 (4032) separates an empty DPC command from three data paths.
A scalar cartridge-header LW uses the stock Domain 1 LAT or
LAT +32. The same slot can read MI_VERSION or run a register-only
sham. The CPU records its actual opening, dependent return and
Cause around the access. A posted CPU DPC_END, an unchanged
FREEZE command and an MI mask write have separate control cases.

The independent PI case uses an 8-byte ROM-to-RDRAM transfer.
It stages guarded old data at `0x1b6480` and records PI_STATUS,
the last destination word and raw MI.PI at separate openings.
CPU DPC_END offers span the accepted transfer and the late
reply window. In these visits the RSP observes the DPC's END
register, then publishes the observation before BREAK. The
marker and the settled START, END and CURRENT verify the route.
The MTC0 DPC_END arm supplies a different producer during the
scalar LW. The RSP-to-DPC route is a private-path control.
[RCP interconnect, Figure 6A](https://patents.google.com/patent/US6593929B2/en)

The DPC starts with CURRENT at `0x1b6300` and a distinct staged
START at `0x1b6308`. The active END equals that staged START.
FREEZE remains active so the test has no mapped command fetch or
FullSync side effect. The CPU write aperture measures issue.
The RSP readback and sticky interrupt give independent bounds
on visible acceptance. PI acceptance, data publication, raw
MI.PI and CPU dependent return remain distinct observations.

The data-conflict arm uses the same RSP offer PC for an incoming
or outgoing qword at `0x1b6400`, with DMEM `0x180`. Primers at
`0x1b6500` and `0x1b6d00` change the physical page while keeping
the offset and payload fixed. Separate visits observe incoming
local data, SP BUSY, or outgoing RDRAM data. The fixture keeps
the solo launch and the command-sham visits.
[RSP Programmer's Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The copied CPU worker at `0x801a8000` warms itself and its trace
before the rising RI BANK bracket. The guarded DPC reference
gates SP release and a Count triplet retains its phase. The
worker records the CPU offers and observations relative to that
release. VI is stopped after an empty field, and automatic RI
refresh stays enabled. Count increments at half the CPU clock.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

Run parameters 1 and 2 for the reciprocal sweep. Default uses
the same worker and a small set of stable controls. Exact bytes,
route state, settled IRQ, ACK and guards are scored in the ROM.
With initial Domain 1 `40/12/07/03`, the graded early command
and sham require an RSP observation before a PI_STATUS read
that still shows DMA_BUSY. The command must show the changed
END and the sham must show the original. The decoder retains
signed contrasts and the observation apertures close to the
reply boundary.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cbs1.z64 4032 1
python3 -B tools/check_cross_bus_service.py capture.bin --check
```

### RDRAM parcel yield and follower readiness

**#4024 RPY1** keeps the INC2 dependent LW and the RSP length-write
site in fixed scratch. The driver installs the same CPU and RSP
assembly templates as INC2, with explicit patches for incumbent
length, tap and instrumentation. The CPU records Count around the
mapped END and both terminal conditions. The RSP makes one selected
data or cursor observation per visit and sets a sticky MI.SP marker.
The CPU masks delivery, polls Cause for this marker, then polls the
two terminal conditions separately. A marker already high at the
first Cause read gives a bound on the latest arrival. The later
FullSync and raw MI.DP IRQ have their own bracket.
[VR4300 User's Manual §6.3.3 and §6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The SP incumbents are single-row 768- and 2,048-byte requests into
DMEM. Their sources begin at `0x1d2800` within a page or at
`0x1d2e00` with both transferring the first 512 bytes before the
2 KiB seam at `0x1d3000`. The two lengths share identical initial
tags. The mapped incumbent is the original 896-byte NOP range at
`0x1d1080`. The candidate followers are an eight-byte SP qword
and an eight-byte mapped RDP NOP. Their two RDRAM pages are
`0x1d0000` and `0x1d0800`, and reciprocal visits swap those
pages and interleave the two dependent CPU read targets.
The SP-RSP register contract defines eight-byte units and
zero-based length. [SGI RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The empty-incumbent sweep steps the DPC END around the RSP
offer, with independent SP-only and DPC-only known-page
controls. Earlier and later RSP snapshots retain old and new
words on each side of the seam, the long tail and the follower.
Separate samples retain mapped CURRENT, SP busy/full and the
outgoing SP cursor. An independent 128-byte cartridge-to-RDRAM
PI calibration at `0x1d4080` brackets the last word and raw
MI.PI. The later PI predecessor and elapsed sham use matched
CPU/RSP launch code. A CPU backing read is a memory requester
in its own calibration visit.

The physical anchor is a fresh VI half-line 190-to-192
transition. The stopped aperture follows an empty vertical
window and closed H_START, with RI refresh enabled. Raw
BANK and actual offer intervals accompany each armed comparison.
Publication through local data, a public cursor or an interrupt
can bound service. These markers leave the exact internal
RDRAM grant and equal-readiness tie unresolved.

```sh
python3 tools/scope_mailbox.py select accu64.z64 rpy1.z64 4024 1
python3 tools/check_rdram_parcel_yield.py capture.bin --check
```

`RUN 4024` checks the compact Default controls. Parameters 1 and 2
use reciprocal full-sweep orders and parameter 3 runs the compact
case explicitly.

### CPU registers across SP DMA return

PSR1 uses the PSP1 release and Count sampler with a fixed cached LW,
a half-Count stamp on each edge and a register-only sham. The RSP starts
from IMEM `0x680` and offers one 8- or 128-byte read to DMEM `0x200`.
Both reads start at the same physical address in one 2 KiB page. The
parked control keeps the resident instruction path and leaves the DMA
offer slot empty. VI is stopped. After sampling an RI bank edge, the
CPU primes the source with one uncached LW and records its bracket and
data. The next deliberate RI register read follows DMA retirement.

The worker samples head visibility in slots 12–22 and tail visibility
in slots 24–84 after RD_LEN. Word-only visits use DMEM reads.
Independent BUSY visits use local COP0 at the same observation slots.
A focused 256-byte secondary control uses the same source and one
DMA offer, with both word-only and marked visits. Marked visits assert
a sticky SP interrupt immediately after the slot-18 head observation. A positive Cause
sample before the CPU LW can bound head visibility. To certify a
same-visit head-before and tail-after witness, the decoder also
requires an old tail at a slot whose earliest possible scalar issue
falls after the CPU opening. The bound uses the architectural
CPU/RSP ratio and the fixed straight-line worker. The marker's own
effect on the observation is visible in the word-only control.
[SGI RSP Programmer’s Guide, chapter 2](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26) ·
[VR4300 User’s Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=171)

The independent parked and dry visits retain the CPU return costs.
Compare the local sample slots at matched observed phase. SP_DRAM_ADDR
is a settled payload guard. The fixture measures internal publication
and CPU return with one offer. It leaves external Rambus packet spacing
and the internal grant sequence open.
[Coprocessor interconnect, figures 6A and 38](https://patents.justia.com/patent/6593929)

Default runs a short subset covering the parked, early, launch and
settled CPU cases and the independent word and BUSY transitions.
The full reciprocal sweep runs on demand.

```sh
# RUN 2433 00000007
# RAW 2433
python3 -B tools/check_mmio_sp_return.py --check --summary psr1.bin
```

#### One CPU MMIO probe at the SP DMA launch

PSC1 extends #2433 with a single CPU probe at the original PSR1
LW PC, `0x801db284`. A register-only gate before clear-HALT pins
the CPU half-phase. The sampler measures Count from the rising
RI BANK transition, confirms the same-page prime at `0x1bb330`,
and reads both opening and closing Count halves. VI crosses an
empty vertical window before it stops. The original PSR1 sampler
and its parameter 7 remain independent.

The RSP runs at IMEM `0x680`. The descriptor length and offer move
together around the nominal RSP slot 145, while the entry and BREAK
stay fixed. The resident worker reads or writes 8 or 128 bytes
between RDRAM `0x1bb330` and DMEM `0x200`. The 8-byte incoming
case steps through −12 to +12 RSP instruction slots. The other three
geometries retain the central consecutive slots and far controls.
Each timed visit runs one SP_STATUS, MI_INTR, parked DPC_CLOCK,
or stopped VI_CURRENT read. The dry controls annul the load at
the same PC. Each register has a parked descriptor visit.
[RSP Programmer’s Guide, chapter 2](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26) ·
[VR4300 User’s Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=171)

Separate visits use one RSP DMEM word read or one local BUSY
read. The worker holds that result in a register until it passes
the observation window. Incoming head and tail are independent
visits. Outgoing visits sample BUSY. The CPU sampler uses Cause
only after the load and checks the final payload, cursor, IRQ and
guard after retirement.

The scorer checks the measured CPU timing contrasts and the
independent publication witnesses. The decoder retains every
opening, including possible ties and unmatched visits. It reports
CPU-clock contrasts only where CPU phase and the release, prime
and RI-age apertures match. The computed RSP offer is relative to
clear-HALT and the programmed instruction slot. The first RSP
issue, actual command acceptance and memory grant remain unresolved
within that construction.

`RUN 2433 0000000C` and `RUN 2433 0000000D` select independent
reciprocal orders. Default includes live and parked DPC_CLOCK
and MI_INTR reads at the nominal 8-byte incoming launch.

```sh
python3 -B tools/check_mmio_sp_command.py --check forward.bin reverse.bin --json psc1.json
```

#### Single CPU MMIO probe across an SP read continuation

SCC1 uses the PSC1 cached CPU load and Count stamp triplets, clear-HALT
phase gate, rising RI BANK reference, and uncached prime of RDRAM
`0x1bb330`. The source and DMEM destination are shared by parked,
128-byte and 256-byte visits. Both transfer lengths fit within the
same 2 KiB source page. The second 128 bytes are part of one DMA
descriptor.

The return-only sweep moves the programmed offer from −20 to +3
RSP slots relative to PSC1. The fixture keeps the original VI-off
sequence and visits the two RI-relative release ages. It compares
dry, MI_INTR, SP_STATUS and parked DPC_CLOCK. The ROM grades the
128-byte read against parked and the 256-byte read against 128 bytes
at matched openings. The 256-byte continuation repeats the six-point
first-command CPU response shape 12 programmed slots earlier. Dry
and MI_INTR remain unchanged.

Independent visits observe one DMEM word at offset 128 or sample
the local DMA BUSY flag. The ROM grades publication of the second
packet's first word and BUSY retirement on the same grids for each probe. An
independent 128-byte first-word cut checks the earlier PSC1 delay
in the same ROM. The observed slot brackets include local sampler
timing and bound changes in publication and retirement at their
resolution.

`RUN 2433 0000000E` and `RUN 2433 0000000F` select reciprocal orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scc1.z64 2433 e
python3 -B tools/check_mmio_sp_continuation.py --check mailbox.bin
```

#### Reciprocal SP DMA and DPC END spacing

**#2689** (RGC1) issues an SP DMA length write and a DPC_END
write from resident RSP IMEM. The CPU establishes an empty DPC
range. The RSP's END write extends it by one RDRAM NOOP word.
The active and dry cases share the same command PCs, with NOPs
at inactive sites. Gaps of one, two, three, four, eight and
sixteen instruction slots run in both device orders. Both solo
clients and the neither control are retained.
[RSP Programmer’s Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The CPU clears the VI fetch window and stops VI. The cached
worker brackets a rising RI bank edge, primes the SP page and
gates clear-HALT, then keeps the quiet experiment in registers.
A separate single-tap visit samples the incoming DMEM head,
SP DMA_BUSY, DPC_CURRENT or DPC_END. Both command slots stay
reserved in every mask, including the dry controls. The CPU
brackets terminal BREAK through Cause for comparison with
the untapped runs. It reads RI again after both devices settle.

The geometry scopes move the DPC list to a conflicting 2 KiB
page or the Expansion Pak device, and repeat short gaps with
8-byte and 128-byte reads and writes. The CPU treatment scopes
add one CPU SP_STATUS load while independently sampling the
RSP-local BUSY and DPC_CURRENT witnesses. The CPU load's return
bracket and its observed BUSY bit are recorded separately.

The decoder matches each client's progress to its own isolated
visit at the same nominal offer slot and opening phase. Local
BUSY and END describe public state. The incoming DMEM word and
DPC_CURRENT describe later movement of data. The nominal
instruction slots leave uncertainty about actual eligibility
and any stalls in the observer. The terminal BREAK bracket
bounds changes to the RSP path at that bracket's resolution.
The guest scores matched launch controls, payloads, qualified
progress taps and CPU response timing. The compact case uses the
two-slot gap and samples both clients during and after their
separation in data movement.

The single-clock crossover holds the two-slot RSP command gap
and the cached CPU load PC fixed. It changes only the CPU runway
length to place the access opening at each CPU clock from 157
through 163 relative to the clear-HALT stamp. The CPU recovers
the half-Count at each edge. The internal SP register sample
remains unresolved. Each opening has a quiet branch-likely sham,
separate parked and single-client visits, and one RSP tap per
visit for BUSY, CURRENT or END. The packet measures tap PCs from
the first offer PC. The decoder also reports offsets from the
command PC for the tapped device.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=171)

With DPC first, the CPU reads at 157 and 158 move BUSY drain
earlier and CURRENT later. From 159 through 163 both return to
their original sides of the slot-22 and slot-24 cuts. END is
already visible one RSP slot after its nominal offer in both
regimes. The ROM checks this crossover independently of the
CPU load's timing. Default adds the 157- and 163-clock openings
with quiet, parked and single-client controls to the existing
two-slot cases.

`RUN 2689 00000001` and `RUN 2689 00000002` select the core
reciprocal orders. Parameters 3 and 4 select the geometry
orders, 5 and 6 select the CPU treatment orders, and 7 and 8
select the single-clock CPU sweep in reciprocal visit orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rgc1.z64 2689 1
python3 -B tools/scope_mailbox.py extract mailbox.bin rgc1.bin --rom rgc1.z64
python3 -B tools/check_rcp_command_spacing.py rgc1.bin
```

[Original-console qualification](qualification/contention.md#rgc1-reciprocal-sp-dma-and-dpc-end-spacing)

#### First and continuing DP parcels with local SP offers

**#4136** (DLP1) uses the RGC1 resident programs with the CPU load
annulled. RSP slot 0 writes DPC_END, extending an empty mapped list
in the same primed 2 KiB RDRAM page as an incoming SP qword. The
RSP issues RD_LEN at a scheduled slot. The paired sham puts a NOP
at that PC. Separate visits sample the incoming DMEM head, SP
DMA_BUSY and DPC_CURRENT. A dry visit samples the terminal BREAK
through CPU Cause at the same offer PCs. All visits gate on the
guarded DPC Count origin and a rising RI BANK bracket after VI
has crossed a blank field and stopped.

For first-parcel offers at slots 1 and 2, the first new DMEM word
and first clear BUSY are both visible at slots 29 and 28,
respectively, for lengths 1, 2, 5 and 9. They become visible one
slot later when the first parcel has ten words. With SP shammed,
CURRENT first shows qword 1 at slot 16 and qword 11 at slot 42.
An active SP offer at slot 2 shifts those two CURRENT edges one
slot earlier.

For continuing lengths of 11, 12, 15, 19 and 20, SP offers at
slots 24 through 26 finish in 17 slots. CURRENT first shows
qword 11 at the offer slot plus 28. With SP offers at slots 27
through 29, CURRENT first shows qword 11 at slot 42 and the SP
word and BUSY change at slot 55 for the clipped tails and slot
56 for the full ten-word tail. At the 26-to-27 cut the two
visible outcomes exchange order. These are independent public
observations. They leave the internal grant and occupancy
intervals unresolved.

Default checks selected first-parcel lengths, both sides of the
continuing cut, and the solo and sham controls. Parameters 1/2
cover the full first-parcel set, 3/4 sweep the continuing cursor
with SP shammed, and 5/6 and 7/8 cover local SP offers before and
after the continuing cut. Each pair runs in reciprocal order.

Parameters 9/a and b/c sweep SP offer slots 11–18 and 19–25,
respectively, with SP only and mapped ten- and eleven-qword lists.
For both mapped lengths, offers at 11 and 12 expose the new SP
word and clear BUSY at slot 30. From offer 13 onward, both match
the SP-only interval of 17 slots. With eleven qwords, CURRENT
still reaches qword 11 at slot 42 through offer 14. Offer 15 moves
it to slot 43, and each later offer moves it by a further slot.
The early CURRENT samples also resolve a one-qword lead at
offer +2 for active offers 13–22. The following sample rejoins
the sham. Default grades the recovery and successor boundaries
and includes the issue-24/25 comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlp1.z64 4136 5
python3 -B tools/check_dp_local_parcel.py mailbox.bin --check
```

[Console qualification](qualification/contention.md#dlp1-local-sp-offers-across-dp-return)

#### VI register replies at a displaced DPC successor

**#4139** (DVC1) uses the DLP1 resident END and RD_LEN offers. It
stages ten or eleven qwords, with SP shammed or active at RSP slot
14, 20 or 24. A longer cached CPU runway reaches the successor
while preserving the load and dependent-use PCs. The single
VI_V_INTR read shares its issue clock with an annulled-read visit.
MI_VERSION, SP-only and fully parked visits provide independent
controls. The guarded DPC phase, rising RI BANK bracket, same-page
tagged prime and stopped VI carry over from DLP1.

With either mapped length the first DPC window spans clear-HALT
CPU openings 159–167. The eleven-qword list adds the successor
window below. The ten-qword list supplies the control at the same
openings, including where SP itself delays the VI reply.

| SP offer slot | Dry qword 11 first visible at RSP slot | VI successor window in CPU clocks |
| --- | ---: | --- |
| Shammed | 42 | 198–206 |
| 14 | 42 | 198–206 |
| 20 | 48 | 207–215 |
| 24 | 52 | 213–221 |

The VI successor window moves by nine and fifteen CPU clocks with
the two displaced cursors. Across all four arms its nine added
reply times are 3, 3, 3, 3, 4, 4, 3, 1 and 1 clocks. Independently
the active SP offer adds that shape at openings 180, 189 or 195
for slots 14, 20 or 24. The SP-only controls retain the measured
SP windows. MI_VERSION retains its parked timing at the sampled
openings.

Independent DMEM, BUSY and CURRENT taps also check changes caused
by the CPU probe. Relative to the start of each applicable VI
window, openings −5 through +3 move the affected local edge by
1, 1, 2, 3, 3, 0, 1, 1 and 2 RSP slots. A probe near the SP
window can move qword 11 even with an offer at slot 14. The ten-word
controls keep their terminal cursor, and the current, BUSY and
word samples bracket the calibrated edges in separate visits.
Samples and terminal state constrain visible progress. The
internal issue and grant dates remain unresolved.

Default covers both sides of the VI successor cut and selected
local edges. Parameters 1/2 sweep CPU replies at one-clock spacing,
3/4 sweep local progress for SP sham and slots 20 and 24, and 5/6
exercise the slot-14 and SP-only controls. Each pair reverses the
order of visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvc1.z64 4139 3
python3 -B tools/check_dp_local_vi_return.py mailbox.bin --check
```

#### Quiet RSP release and the VI reply window

**#4141** (QSL1) starts from an empty DPC range and halted RSP with
interrupt-on-BREAK enabled. It reuses DVC1's cached clear-HALT and
single VI_V_INTR load sites. An RSP RD_LEN, a single mapped END or an
annulled offer occupies slot 20, 21 or 22 relative to DVC1's offer
site. Separate visits annul the CPU load and sample the RSP DMEM word
or DPC_CURRENT. A BREAK-only image places the stop in the corresponding
slot with a NOP prefix. Its one CPU Cause sample uses the same gated
opening in place of the load.

The parked DPC sampler supplies a Count origin for the clear-HALT
gate. A Count triplet verifies the realized CPU half and residue at
the release stamp, two CPU clocks before the SP_STATUS store. The
following SYNC close is checked separately in Count ticks. Every
visit brackets a fresh RI BANK rise and primes the tagged RDRAM page
after the empty VI field and with VI stopped. The worker keeps its code
and registers resident through the single probe and then dwells to
let the devices retire before reading terminal state. The CPU halves
are recovered using half-rate Count.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

Each list is ordered by RSP slot 20, 21 and 22. Both commands give the
same nine-opening VI window in these quiet geometries. The last column
uses independently matched BREAK-only visits. Both columns use CPU
clocks from the release stamp.

| Release residue | First delayed VI opening | First pending BREAK Cause opening |
| ---: | --- | --- |
| 0 | 189 / 190 / 192 | 202 / 204 / 205 |
| 1 | 188 / 189 / 191 | 201 / 203 / 204 |
| 2 | 188 / 190 / 191 | 202 / 203 / 205 |

When the first opening plus the release residue is 1 modulo 3, the
VI additions are `3, 3, 3, 3, 3, 5, 3, 3, 2` CPU clocks. The other
measured windows add `3, 3, 3, 3, 4, 4, 3, 1, 1`. The local DMEM
word first changes 17 RSP slots after RD_LEN, and CURRENT first
changes 16 slots after END, at every sampled release residue. The
independent BREAK and local cuts constrain the launch-relative
timeline. Internal HALT delivery and command acceptance remain
unresolved between these observations.

Default brackets all nine launch and slot combinations, including
nulls on both sides of each VI window, both peak coordinates, the
local data changes and the first pending Cause. Parameters 1/2, 3/4
and 5/6 sweep each release residue in both orders. Parameter 7
reverses Default.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 qsl1.z64 4141 5
python3 -B tools/check_sp_quiet_launch_vi.py mailbox.bin --check
```

#### SP_STATUS sampling versus the CPU reply

PSS1 (#2688) uses the PSC1 incoming 8-byte transfer, original CPU
load PC, uncached prime, and register-only release gate. It loads the
DMA length and the signal word before the RSP runway. Each visit
places one `SET_SIG0`, an inert SP_STATUS write, or a NOP in the
runway. The DMA slot and marker slot can move independently. The
paired parked visit annuls RD_LEN, and a marker that would occupy
the same instruction slot is recorded as missing.
[RSP Programmer’s Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

Readback of SIG0 brackets when the programmed marker became visible
to the CPU load. The packet also retains the CPU Count opening and
return with their half phases, the clear-HALT and RI BANK apertures,
and raw register and payload guards. The decoder keeps CPU clocks
and RSP slots distinct and converts a difference in programmed slots
at three CPU clocks per two RSP clocks. The resulting aperture also
includes delays on the marker path. Separate local-head visits annul
the CPU load and check whether changing the marker affects visible
DMA progress. The parked cursor check uses the published SP_DRAM_ADDR
readback before release as its reference.
[VR4300 User’s Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The independent VI_CURRENT cohort keeps the VI counter running with
both fetch windows closed. Before priming, the warmed worker brackets
an ordinary line transition using the VRC1 method. A later gate moves
the RSP release and single CPU probe together across the next line.
The packet retains both the earlier edge bracket and the realized
opening and close. The decoder groups DMA-on and parked samples by
their VI and RI relationship and keeps the old-to-new apertures.
Crystal drift and the observed edge width limit the resolution.
[VRC1 line-transition measurements](cpu.md#vi_current-and-mi_intr-read-cadence)

At the fixed PSC1 opening, the last visible parked marker is slot 150.
Across shifts −4 through +3, the live cutoff moves by 0, 1, 2, 3, 2,
2, 2 and −1 RSP slots. The marker-free return extends by 0, 1, 3,
4, 3, 3, 3 and 0 CPU clocks. The largest cutoff movement is
compatible with pre-sample delay, with additional uncertainty from the
marker command. Three quiet PI_STATUS replies at fixed CPU openings identify
the physical bus phase before the SP sweep. The copied sampler selects the
calibrated phase for each visit, including after a Count wrap. A reciprocal
phase control reproduced a five-clock return difference at shift −1 in the
adjacent phase, with the same marker and local-progress checks.
The running-VI brackets leave the sampling and reply
components unresolved at CPU-clock resolution.

The ROM checks the programmed status cutoff, marker-free reply delta,
local-head endpoints and the early and late VI line controls. Default
uses the boundary markers at four launch shifts, separate local-head
controls and the early and late running-VI visits at shift −1. Parameters
1 and 2 run the full matrix in reciprocal orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pss1.z64 2688 1
python3 -B tools/decode_mmio_sp_sample.py raw.bin
```

#### Reciprocal register commands with idle DMA

**#4022 CBA1** uses one warmed CPU store and one resident RSP CP0
operation at fixed instruction addresses. A gated `CLEAR_HALT` starts
the RSP at IMEM `0x180`. Its command slot is `0x280`, and a warmed CPU
runway moves the CPU store through the RSP opening without changing
the store PC. The guarded DPC Count origin labels the release and the
opening. Refresh stays enabled. The worker brackets one rising BANK
edge and leaves RI alone until the RSP reaches BREAK. VI crosses an
empty field, then stops. There are no DMA offers in the observation
window. The DPC operates in mapped mode with a frozen empty range.
Its pending START is consumed by an END at the same address.

The primary pair uses CPU SP_STATUS `SET_SIG0` and RSP DPC_END. Two
comparisons use CPU DPC_END with RSP `SET_SIG1`, and CPU `SET_SIG0`
with RSP `SET_SIG1` at the same destination. A fourth route uses an
RSP DPC_END read with the CPU signal store. It retains the RSP read
result independently. The published architecture includes a shared
C-bus and a private SP-to-DP path. These measurements identify
visibility at the tested endpoints.
[RCP bus architecture, Fig. 6A](https://patents.google.com/patent/US6593929B2/en)

Each local latch visit takes one RSP sample with the CPU reply
annulled. Separate CPU reply visits omit the RSP sample and use
SP_STATUS, DPC_END, MI_VERSION, or a register-only sham. Solo visits
select each command independently. Donor visits put one local DMEM
publication at the RSP command PC and omit the CPU store. Their CPU
loads bracket publication with the last old opening and first new
close. Those brackets measure local publication together with CPU
load service.

The guest scores the absolute offer and reply apertures, the reply
duration by phase, and qualified early, late and adjacent latch
observations. The decoder retains touching and overlapping brackets
and reports them in programmed RSP slots. Default runs the reduced
cut set with both CPU Count halves. Parameters 1 and 2 use the same
full matrix in opposite traversal orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cbus-acceptance.z64 4022 1
python3 -B tools/check_cbus_acceptance.py raw.bin --check --json cbus.json
```

[Original-console qualification](qualification/contention.md#cba1-reciprocal-commands-with-idle-dma)

##### Conflicting and disjoint command order

**#4022 CBO1** uses the same warmed CPU and resident RSP slots under
parameters 3 and 4. The two writers set or clear the same scratch
SP_STATUS signal, and each word sets an independent issuer tag.
The terminal snapshot reads the conflict bit alongside both tags.
The scope tests both initial bit values, swaps set and clear,
and checks solo operations and forced early and late orders.
The decoder pairs the initial states before classifying a winner.
A surviving initial value or a missing tag has its own outcome.

The offer moves one CPU clock at a time around both CBA1 boundaries
at all six release phases. The DPC-derived origin and saved Count
triplets identify those phases. The BANK bracket and stopped VI
keep the same quiet fixture. A local BREAK marker and a CPU
post-return SYNC bracket mark the terminal paths. Independent
observer visits record SP_STATUS and empty DPC_END at programmed RSP
slots, or record CPU read service near the opening. The donor visit
replaces the RSP command with a local DMEM publication.

The disjoint arms exchange which issuer stages SP_MEM_ADDR and
SP_DRAM_ADDR. Both DMA cursors start at the same drained addresses.
The commands only write address registers. After the collision,
the CPU checks both visible cursors and launches one isolated
8-byte read that consumes the staged operands. The destination,
source tag, guard words and final cursors identify the accepted
addresses. A Count tap after the length write and SYNC bounds
the latest acceptance of those operands. Separate CPU MMIO reads test the address-register
replies against an idle RSP and preserve the fast MI control.
The empty END arms retain the DPC route as an independent comparison.
[RSP Programmer's Guide, §4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The guest grades the controlled orders, issuer tags, parked device
state and staged-address acceptance. At the qualified collision
phase, both SP_STATUS tags appear while the conflict bit retains its
initial value. When the two writes target the separate staged
addresses, only the CPU's new operand reaches the deferred DMA at
the same openings. The qualified cuts use the actual DPC-relative
release phase and CPU offer timestamp. Observer visits also retain
the separately sampled publication windows and their perturbation.
The result leaves sub-slot separation and order on other routes open.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 cbus-order.z64 4022 3
python3 -B tools/check_cbus_command_order.py raw.bin --check --json cbus-order.json
~~~

### SP memory loads across DMA release

**#4125 SBR1** runs one uncached, dependent CPU LW during a resident
RSP program. The RSP launches a 136- or 256-byte same-page transfer
from RDRAM to DMEM at IMEM slot 56. The quiet control executes a NOP
there. The CPU word in DMEM is outside the transfer. The comparison
uses a word outside the IMEM program, SP_STATUS, MI_VERSION, and an
annulled LW sham. The source, both SP banks, and the empty DPC ranges
have checked guards. The DMA prefix and untouched suffix are verified
word by word after retirement.

The installed #2689 sampler warms its complete code image, brackets a
rising RI BANK transition, primes the DMA source and gates RSP release
against the guarded DPC Count origin. Moving entry into its NOP runway
moves the LW issue without moving its PC. Its closing Count triplet
follows the dependent use. Default compares all ports at +111 CPU
clocks relative to the last pre-release Count tap, then checks both
memory ports at +84, +153 and +180. These cuts cover issue before the
wait, while only the long descriptor still delays the reply, and
after both releases. The expanded sweep moves the issue through both
closing edges with the same addresses and RSP program. VI crosses an
empty field and is then stopped. Refresh stays enabled, with no RI
access during the measured interval.

The RSP probes are programmed in separate visits. One taps DMA_BUSY.
Another supplies an END equal to a pending START under FREEZE, so
publication can change DPC registers without creating fetch work.
A third clears an SP status signal. The visibility selectors place a
single observer on either side of a programmed offer. Two RSP reads
of the free-running 24-bit DPC_CLOCK bracket the path through the
probe. The RSP holds their values in registers until after the latest
transfer. The CPU independently observes the terminal BREAK through
internal Cause once the LW has returned. An IMEM load to a word
outside the program adds one RSP clock. The corresponding DMEM
load has the same CPU return timing and leaves the RSP clock interval
unchanged. The collision control exchanges the LW for a CPU SIG2 set
at the same instruction PC while the RSP clears SIG2. Both initial
signal states distinguish retained state from ordinary last-writer order.

The compact probe visits check matched interior and release cuts
for both lengths. At the release cuts the CPU DMEM read adds two
RSP clocks when the observer precedes the END offer and one when
it follows. Both local observers retain the expected old or new
register value. Adding 120 bytes moves the matched cuts 14 RSP slots
later. The expanded read-only peer reproduces the one-clock effect
while leaving END parked. Moving CPU issue among +102, +111 and
+126 retains the matched release cut. The observed displacement
tracks the return window. The precise arbitration stage and route
topology remain unresolved.

The single-probe Default sentinels and dense END and SIG2 sweeps
check exact RSP elapsed clocks at the fixed +111 CPU-clock issue.
The quiet sham takes 208 RSP clocks. The DMEM read adds one clock
at slots 71 and 73 in phases 0 and 2, and 72 and 74 in phase 1.
During DMA, both arms share a one-clock delay at slots 54 and 58,
at odd slots 73 through 89, and at even slots 92 through two
slots before the release cut. At release slot 96 or 110 for the
136- or 256-byte descriptor, respectively, only the DMEM arm
takes 209 clocks. All other matched single-probe visits take 208.
The absolute checks enforce a zero signed difference outside
the quiet and release edges, including the cuts immediately
before and after each release. Default samples the first quiet
edge, the release edges and their neighbors, and one alternating
sham delay for each DMA length.

Count and DPC_CLOCK resolve dependent CPU return and RSP progress
respectively. The RSP tap identifies a register value at its programmed
slot. The manuals describe the uncached transfer and the RSP's
local register interfaces. [VR4300 User's Manual §§12.5.4, 12.6](https://hack64.net/docs/VR43XX.pdf#page=305)
[SGI RSP Programmer's Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=85)

[Original-console qualification](qualification/contention.md#sbr1-stalled-sp-memory-loads)

### Consecutive CPU issue clocks during a blocked SP load

**#4133 SRS1** keeps the SBR1 RSP length offer, resident program,
CPU release and dependent load site. Each visit gates release on
the DPC Count origin after bracketing a new rising RI BANK edge
and priming the same source page. The aligned source at `0x1b6100`
allows the longer descriptor to stay in that page clear of the
empty DPC list. The same address is used with 136, 256 and 448
bytes. The CPU loads a separate DMEM word. VI is quiet, refresh
stays enabled and the timed path uses hot code, register state
and internal Cause. The packet captures the actual launch and
issue halves, both Count triplets, RSP clock interval, terminal
cursor and guarded source and destination words.

Selectors 1 and 2 advance the CPU offer through consecutive clocks
in all six launch phases, with no RSP probe after the launch. The
first waiting issue is +96 / +95 / +95 CPU clocks, repeated across
the second three phases. The earliest waiting cuts have a transient
one- to three-clock change in dependent close. Across all ten
interior ages +107–116, each phase has one absolute close for each
length. The 256-byte descriptor moves it 21 clocks later than the
136-byte control, and 448 bytes move it 66 clocks later. Late cuts
return to the phase-specific quiet timing.

Selectors 3–8 move one frozen END publication through consecutive
RSP slots and pair each visit with the CPU load annulled. The quiet
collision moves as CPU issue advances. During DMA the alternating
19-slot pattern is present in the sham and in the load arm. The
paired extra tick is at RSP slot 96, 110 or 140 for the three
descriptor lengths, independent of the tested interior CPU issue
residues. The ROM checks both absolute RSP clock measurements and
their paired difference. The negative interior result limits the
effect visible to this probe. Private acceptance and retries remain
unresolved. Default retains each release and a neighboring slot,
the cadence control, the quiet collision and the CPU wait boundaries.
[Original-console qualification](qualification/contention.md#srs1-consecutive-issue-clocks)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srs-forward.z64 4133 1
python3 -B tools/decode_sp_blocked_release.py mailbox.bin --check
```

## Arbitration history and sustained request controls

[SRC1](rdp.md#src1-fixed-device-clean-row-crossover) has the
fixed-address row-readiness crossover. Its two independent solo
arms establish the clean row penalties for the CPU and SP.

### Previous reader at the short SP packet crossover

`RUN 1596 00000003` selects SPW1. It retains the CPU LW and SP
release at `0x801ea59c` and `0x801ea104` and the RSP length offer
at IMEM `0x5d8`. The demand and SP source are `0x422800` and
`0x722840`. VI uses a closed window. Each visit gates release
after a sampled RI bank edge. The CPU first primes its demand
page. The two predecessors read the same qword at `0x722880`,
once through a CPU KSEG1 LD and once through SP DMA into a
separate DMEM slot. CPU-last and SP-last arms contain both
operations. Their order changes. The race uses the same tagged
CPU victim and RSP worker, with CPU-only, SP-only and joint visits.

`RUN 1596 00000004` adds a mapped DPC predecessor reading a single
NOP qword from the common address. Each visit performs all three
predecessors, reversing the order of the first two on the
reciprocal pass. The guest brackets the END store and the first
terminal CURRENT read. The terminal DPC state and absent DP
interrupt are checked separately. The measured race offers no
new DPC work.

The scope records both short and settled gaps and saves the
predecessor offer and retirement witnesses, release and CPU
return, and independent RSP-local BUSY counts. Separate visits
at cuts 92 and 94 read the destination word at RSP slot 22
with the local BUSY loop removed. The decoder reports each
joint result against its own solo, then compares those contrasts
across previous readers. It requires an overlapping realized
predecessor-to-release interval when labelling a comparison
phase matched. The CPU dependent-return stamp, SP idle read,
and DPC CURRENT are different public endpoints.
[VR4300 User's Manual, §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf) ·
[SGI RSP Programmer's Guide, §§4.2–4.4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf)

```sh
# RUN 1596 00000003 or 00000004, then RAW 1596
python3 -B tools/check_sp_short_predecessor.py report.bin --check
```

### Audio reserve and shifted scanout windows

`RUN 1434 0000003C` selects AQR1, a WIA1 companion. The
same cached demand at `0x276a40` competes with a 512-byte
silent AI descriptor at `0x276800`, with the SP offer annulled
and VI stopped after beam alignment. The active offer is
identical for a single descriptor and one with a 256-byte
successor queued at `0x275000`. Empty and delayed-offer
controls run at the same cached access PC. Independent visits
patch that PC to take one AI_LEN sample or to do register
work, and the outer AI_STATUS, AI_LEN and raw MI samples
stay outside the CPU demand. The phase sweep brackets WIA1's
first observed post-prefill LEN change. Queue state and
equal public LEN are observable conditions. The packet's
offer-relative age and LEN comparison leave the exact AI
fetch opportunity and internal priority open. The ROM scores
21–24 Count for the delayed-offer CPU load, which closes before
either descriptor offer. The single-versus-queued contrast
remains an observation.

`RUN 1509 00000003` selects ZVB3. It uses the ZVB2 sampler
at halfline 384, X_SCALE `0200`, with the same origin and
dependent KSEG1 target. The two open windows advance both
H_START endpoints by 32 horizontal units between arms, holding
the programmed width and source geometry fixed. The closed
window and register-only body provide separate controls.
Each pair retains programmed and observed ages, the independent
Cause.IP2 edge, prior-field prime dwell and beam/RI snapshots.
The CPU delay pattern can resolve motion of the observable
service window. The number, occupancy and priority of pending
VI fetches remain unobserved. Each open window must include
a phase-matched paced slot with at least eight Count of added
latency. The offset and size of the differences between the
two open windows remain observations.
[Nintendo RCP register definitions, VI horizontal video](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
# RUN 1434 0000003C, then RAW 1434
python3 -B tools/check_rsp_wide_arbiter.py aqr1.bin --check
# RUN 1509 00000003, then RAW 1509
python3 -B tools/check_vi_service.py zvb3.bin --check
```

### Sustained CPU register reads during autonomous SP DMA

`RUN 2433 00000008` selects MST1. A fixed warmed CPU sampler
paces twelve operations at 24- or 64-Count deadlines from SP
release. It compares MI_INTR, SP_STATUS, parked DPC_CLOCK,
a KSEG1 RDRAM load and an equal-schedule register-only slot.
The same issue PC executes every treatment. The CPU retains
the first and last apertures, summed issue-to-dependent-use
Count and worst deadline slip in registers. There are two
matched launch ages after a sampled RI bank edge. The guest
stops VI before taking the edge and leaves RI alone until the
worker settles.

The RSP independently starts a 2,048-byte DMA in each direction,
or annuls its offer for the parked CPU baseline. It counts
local DMA_BUSY polls in a register until it observes idle.
The CPU publishes timing only after its last read and polls
Cause for completion after that point. BUSY counts measure
progress in the RSP program independently of CPU reads.
The decoder reports live-minus-parked CPU spans and
register-read-minus-dry SP counts, retaining actual windows
and refresh brackets. Payload, terminal cursor, interrupt and
ACK are checked by the ROM. The RDRAM pressure control must add
100–150 Count across the dense train and 52–94 Count across
the spaced train, each relative to its phase-matched parked-SP
arm. Default runs one refresh stratum with both cadences, all
five CPU slots, and the parked, incoming and outgoing SP arms.
The explicit profile retains both strata and reciprocal order.
[SGI RSP Programmer's Guide, §§4.2–4.4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf) ·
[VR4300 User's Manual, §§4.6.5, 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

```sh
# RUN 2433 00000008, then RAW 2433
python3 -B tools/check_mmio_sp_train.py report.bin --check
```

## Reciprocal MI reads during SP, PI and RDP work

MRP1 (#2677) compares the CPU's fixed-PC `LW` train and the selected
device's completion in the same visit. Each device visits a Cause-only
sham, `MI_VERSION`, `MI_INTR`, `MI_INTR_MASK`, its own status port, and a
different device's status port. Every arm also runs with the workload
parked. The different-device port is `SP_STATUS` for PI and `PI_STATUS`
for SP and RDP. [SGI RSP Programmer's Guide, §§4.2–4.4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf) ·
[Nintendo 64 Programming Manual, §27.1](https://ultra64.ca/files/documentation/online-manuals/man-v5-1/pro-man/pro27/27-01.htm)

The three workloads are a 2 KiB RDRAM-to-DMEM DMA, a 512-byte cartridge
DMA, and a mapped RDP list that fills a guarded 64×24 RGBA16 surface.
The SP observer polls its local DMA-busy register and raises BREAK after
the transfer. PI uses its DMA interrupt and RDP uses FullSync with the
RSP parked. Only the selected MI source drives Cause.IP2. CPU service is
disabled, VI is stopped after an empty field, and RI refresh stays
enabled.

Both launch ages are measured from a rising RI bank indication. The
cached sampler then offers the workload, visits absolute 27-Count probe
deadlines and seals the result using Count and Cause. SP uses 7 probes,
PI uses 96, and RDP uses 32. Each train ends before its completion on
the console, leaving a finer Cause-only tail. Each raw sample includes
its actual opening, return and Cause bracket. In guests that slip a
probe, the next deadline stays on the original schedule. Count advances
every two CPU clocks. [VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks register data, payloads and guards, completion and
acknowledgement, phase admission, probe cadence, and the individual MI
and external read latency classes. It also checks the Cause-only
completion bands and the signed changes versus Cause. On original
hardware, both external status ports delayed the fill's FullSync by
14–27 Count in the two launch phases with the short train. The scored
RDP delay band is 10–40 Count, with a signed band of −16 through +16
Count for the other completion comparisons. The decoder retains signed
completion intervals relative to each phase's Cause arm and signed
per-read delay relative to the same port's parked visit. An interval
containing zero gives the resolution of that comparison. SP completion
includes the RSP's local observation and BREAK publication, and the
completion intervals describe the selected device and workload only.

Default runs both phases in forward order. Explicit parameter `1`
uses the same order, and `2` reverses phases and arms for the cold
holdout. The raw packet is available in the trace viewer and over USB.

```sh
# RUN 2677 00000001 or RUN 2677 00000002, then RAW 2677
python3 -B tools/decode_mi_reciprocal.py report.bin
```

#### Uncached CPU load placement during the same SP transfer

`RUN 2433 00000009` selects MST2, a reciprocal placement sweep of
the twelve-load 24/64-Count MST1 trains. `RUN 2433 0000000A`
selects MST3, which runs one load per visit at programmed release
ages 28, 36, 42, 48, 56, 68 and 92 Count. Two additional fixed
loops (selectors 67 and 69) force openings +72 and +74 from the
release lower stamp in parked and live arms. The polled +68
uses its measured opening for the same split grade. Both use MST1's cached
LW site `0x801db104` and RSP offer at IMEM `0x75c`, with the
same direction, slot, and transfer of `0x800` bytes between
physical `0x1bb340` and DMEM `0x200`. Parked SP and register-only
visits use the same release and timing code with the respective
memory operations annulled.

| CPU treatment | Physical address | Placement |
| --- | --- | --- |
| First page | `0x1bb330` | 16 bytes before the transfer, in page `0x1bb000` |
| Last page | `0x1bbf30` | MST1 control, beyond the transfer in page `0x1bb800` |
| Disjoint page, same bank | `0x1ba730` | Page `0x1ba000`, in the same 1 MiB region |
| Other bank | `0x3ba730` | Same low 21 address bits as `0x1ba730`, on the other 2 MiB base-memory device on the qualification console |

The first-page address shares the low ten bits with the other
three. Matching bit 10 as well would put the first-page word
inside the 2,048-byte transfer. The other-bank arm changes
the device as well as the physical bank. Its residual includes
shared service costs and any same-device versus other-device
turnaround differences. [OKI MSM5718B70, Figs. 6–8 and 15](https://dtsheet.com/doc/514665/oki-msm5718b70)

After a sampled refresh-bank edge, the warmed sampler reads
`0x3ba730` then `0x1bb330` before every release, including the
dry visits. The packet retains the primer bracket and both
returned words. MST2 retains both original refresh launch
ages. MST3 uses the early refresh age. VI is stopped and MI.SP
alone can drive Cause.IP2. Between release and BREAK, CPU
observations stay in registers and the early-finishing single
load waits in cached code on Cause alone. RI, SP status and
payload reads happen after retirement.

The decoder keeps signed CPU live-minus-parked timings and
SP live-minus-register-only poll counts for each placement.
It compares those CPU interactions across placements using
each placement's own parked cost. Actual first and last read
stamps, summed Count, worst slip, and the sampled RI stratum
remain available. SP BUSY polls measure RSP progress and the
Count brackets measure CPU elapsed time. The ROM scores the
phase-matched CPU contrasts and checks the payloads, guard words,
SP retirement and ACK. Default with an Expansion Pak adds one
dense cohort with all placements and both directions, plus the
other-bank single load at +42, +56 and both fixed openings with dry and parked
controls. [SGI RSP Programmer's Guide, §§4.2–4.4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf) ·
[VR4300 User's Manual, §§4.6.5, 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

```sh
# RUN 2433 00000009 or 0000000A, then RAW 2433
python3 -B tools/check_mmio_sp_train.py report.bin --check
```

#### First SP grant and the short-transfer boundary

`RUN 2433 0000000B` selects MST6. It uses the same fixed LW site,
resident bidirectional SP worker, independent other-bank primer and
early RI-relative release as MST3. The measured load targets physical
`0x3ba730`. The linear descriptors transfer 128, 256 or 2,048 bytes
between physical `0x1bb340` and DMEM `0x200`. An additional 256-byte
descriptor begins at `0x1bb7c0`, 64 bytes before the next 2 KiB
boundary. Both physical placements use the same pre-release read of
`0x1bb330` as the last primer. VI is stopped during capture.

One-shot visits use programmed ages 40 through 62 in steps of two
Count, and a +68 anchor. Each descriptor and age runs with the SP
transfer annulled, incoming, and outgoing, crossed with the timed
LW and the register-only twin. The second visit reverses the entire
order. The packet retains actual release, LW open and return,
RI phase, local BUSY poll counts, completion, and data guards.
The ROM grades phase-matched CPU delay at +42, +48, +56 and +62,
including the signed 256-minus-128 contrast at +56. The decoder
also compares BUSY counts and the two 256-byte placements using
each configuration's own controls. [DMA encoding and setup, pp. 84 and 96](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84) ·
[CP0 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# RUN 2433 0000000B, then RAW 2433
python3 -B tools/check_mmio_sp_train.py report.bin --check
```

## CPU demand behind a tagged SP DMA

CSP1 (#4023) puts a dependent KSEG1 load and an RSP-origin qword read
behind a tagged, CPU-started 2 KiB SP read. The CPU and follower use
disjoint words on one RDRAM row or the RHG1 pair at physical
`0x1d0000` and `0x1d0800`, with reciprocal page assignments. The
incumbent is at `0x1d1000` and the last CPU prime is at `0x1d2040`.
The ROM scores payload and guard words, the terminal SP state, both
forced-order controls, an early checkpoint with an occupied follower
slot and both old local words, and a late checkpoint with the new tail
and follower words. The compact Default case runs both checkpoints and
both forced orders for each geometry and page assignment.

The CPU worker warms all of its copied I-cache lines and preloads all plan fields before the
uncached prime. It opens at a checked phase from the guarded DPC Count
origin with VI stopped after an empty field. Three Count reads spaced
three and five CPU clocks apart identify the realized opening half
(VR4300 User's Manual §6.3.3). It brackets the incumbent command and
RSP release and uses the same Count gate, LW instruction and dependent
consume when the owner is absent, already complete, or active, and
when the follower is suppressed. A register move at the LW site
supplies the local issue-to-consume floor. RI is read before entry and
after the worker returns. Refresh stays enabled.
[Worker assembly](../src/rdram/rdram_cpu_sp_pending_program.S)

The RSP reaches fixed offer and sample PCs via IMEM NOP slides. A
single visit reads DMA_FULL, the incumbent tail, the follower's first
word and SP_STATUS in that order. Separate donor visits run the same
offer with the four local reads replaced by register moves. Separate
marker visits replace the CPU LW with a one-shot SP_STATUS read to
bracket SIG0 ahead of RD_LEN and SIG1/SIG2 around the RSP's local
sample. This preserves the distinction between a bracket measured in
the same visit and a calibration transferred from a different one.

The CPU-first control checks SIG0 clear after consuming the CPU value.
The SP-first control checks the RSP halted, its completion signal set,
and both DMA bits clear before permitting the CPU load. Both controls
schedule the later request near the same release-relative age and try
the RHG1 probe at +430 and +470 Count. Each probe uses the exact CPU or
SP word for its arm, after checking SP halted and idle and after
consuming the CPU result. The range of possible last-service ages is
retained with the probe latency. The tagged auxiliary arm makes the SP
follower write the CPU's qword, checks the old and new CPU values in the
forced orders, and records visibility separately for the unforced
write direction.

Parameters 1 and 2 traverse the same full matrix in reciprocal order.
Parameter 3 exports the compact Default path. The decoder retains
signed CPU timestamps, RSP publication bounds, marker calibrations,
probe ages, and observed service order. A queued descriptor and a CPU
return timestamp leave the RDRAM service edge open.
[Packet decoder](../tools/check_rdram_cpu_sp_pending.py),
[original-console qualification](qualification/contention.md#csp1-cpu-demand-and-queued-sp-follower).

### Calibrated CPU and SP read visibility

CSC1 (#4039) keeps CSP1's CPU word, follower qword, and two physical
pages. The incumbent reads 1,024 tagged bytes from `0x1d1000`.
The CPU either reads on the follower's page or on the other page,
with both page assignments retained. The two live launch orders
cross the same guarded RCP opening and use the same CPU LW and
RSP RD_LEN PCs. The warmed CPU sampler brackets a rising RI BANK
edge, waits until its quiet region, and reads the disjoint primer
before the shared Count phase gate. VI stops after an empty field.

Independent visits insert one RSP sample at one of three adjacent
slots for DMA_FULL, the owner's last word, and the follower's first
word. The annotated sample can set a sticky SP interrupt in the
next slot. Parked and owner-only visits place the same marker on
either side of each sample and repeat with the marker absent.
Separate live marker-free visits retain the same local sample
and CPU workload. CPU exception delivery is masked. MI enables
only SP, so cached Count/Cause polling can bracket the latch without
reading SP registers or RDRAM.

The CPU stamps Cause immediately before the LW and after the
dependent result. A post-sample sticky marker bounds the sample
from above. The minimum number of issued scalar slots since
release bounds it from below. Quiet calibration carries its
measured uncertainty into later comparisons. Independent RD_LEN
markers and a BUSY-retirement loop give separate observations of
offer and retirement. Final payload, guards, raw MI and ACK are
checked after the timed interval.

The forced CPU-first control finishes the load before the earliest
possible execution of the follower's RD_LEN. The forced SP-first
control checks the sticky BUSY-retirement marker before the CPU
load. Both run behind the same incumbent. The later probe reads
the exact CPU or SP word on its own visit. The decoder retains
absolute and retirement-relative probe windows and compares
signatures only when both forced orders have matched ages.
CPU result visibility and an old follower tag can bound which
results were available. CPU admission and next grant remain
independent events.

Parameters 1 and 2 exchange visit order and guarded phase for
each page assignment. Parameter 3 retains the compact Default
path. The ROM scores the early occupied slot and old local words,
the late published words, and both measured visibility relations.
The page classifier remains diagnostic.
[SGI RSP Programmer's Guide, Chapters 2 and 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf) ·
[VR4300 User's Manual, §6.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 csc1-forward.z64 4039 1
python3 -B tools/scope_mailbox.py select accu64.z64 csc1-reverse.z64 4039 2
python3 -B tools/check_rdram_cpu_sp_calibrated.py --check mailbox.bin
```

### CPU load around a queued SP DMA follower

LCC1 (#4126) uses the fixed cached RGC1 CPU sampler to issue a
single uncached load to the first word of an incoming SP DMA
follower. The resident RSP offers the incumbent at slot 64 and
the follower at slot 74. The DMA payloads use distinct guarded
words on the same primed RDRAM page. The CPU completes the RSP
release write before starting down the cached runway. The sampler
uses the guarded DPC Count origin, a rising RI BANK bracket and a
stopped VI after an empty field.

The CPU starts on the same instruction at adjacent CPU clocks.
The load value identifies the old or follower word. The Count
stamps independently measure the delay before the value returns.
The four arms park both transfers, offer only the incumbent,
offer only the follower, or offer both. Independent visits
read the incumbent's last local word, the follower's first word,
DMA_FULL or DMA_BUSY with one RSP instruction. These visits retain
the programmed RSP slot and the terminal BREAK interrupt bracket.
The decoder reports conservative sample intervals in half master
ticks. CPU issue is separated from eligibility and the visible
tags and queue state do not expose a grant or its clock edge.

The standard CPU sweep uses 128- and 144-byte incumbents and
reserves 136 bytes as a held-out release shift. Additional
parameters extend the follower payload or delay its offer with
the same incumbent. Each pair can run in forward and reverse
order. The Default path scores the observed tag transitions for
the 128- and 144-byte incumbents, the stable return intervals,
and selected independent FULL and follower-word observations.
The raw packet retains the transitional returns and conservative
local sample intervals for comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcc1-forward.z64 4126 1
python3 -B tools/scope_mailbox.py select accu64.z64 lcc1-reverse.z64 4126 2
python3 -B tools/decode_sp_late_contender.py --check mailbox.bin
```

## Three-client readiness and mapped-train deferral

RTC1 (#4036) retains the INC2 mapped incumbent at `0x1d1080`,
its 896-byte prefix, the calibrated RSP delay loop and the
eight-byte SP and DPC follower geometry. The CPU offers the
mapped follower at gate 198 or 218 with RSP delay 40. A fixed-site
dependent CPU load follows at a separate Count slot. The parked
owner and the 896-byte mapped owner each use the full set of
single and paired controls. Both page assignments are interleaved
so repeated probes at one assignment land two VI edges apart.
The CPU demand can use a separate page or the incumbent's page.

The CPU warms its copied instruction image and retains the DPC
Count origin and the actual opening triplet. A fresh 190-to-192
beam transition precedes the opening. VI crosses an empty field
and stops at that transition, with stock refresh enabled. The
CPU observes the sticky RSP marker through Cause.IP2 and brackets
SP and DPC retirement in separate reads. The final dependent
page load follows retirement. Its three-address contrast uses
the independent parked solo visits to calibrate the last-page
signature. [VR4300 User's Manual, Count and Cause §§6.3.3 and
6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The primary RSP visitor reads the SP destination word, DPC_CURRENT
or SP_STATUS. The paired data visitors also retain a later read
from the other endpoint at a fixed RSP instruction distance. A
DPC cursor at the follower END followed by an old SP word gives
one public ordering. A new SP word followed by the incumbent's
cursor gives the reciprocal ordering. The donor retains the
offer and retirement observations with both data sites dry.
The SP payload guard, DPC completion, raw interrupts and separate
post-measurement FullSync check each device independently.
[SGI RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The sustained arm starts with the same 896-byte mapped prefix.
The replenished arm writes two later ENDs to extend the contiguous
NOP train to 4096 bytes. The finite-prefix arm holds its original
END. A single tagged SP qword is offered at an early or late
delay. Independent no-SP cursor visits cover the same gates.
The decoder collects distinct cursor positions, marks 128-byte
milestones, and retains the latest local tag bracket. These
observations bound the tested deferral interval. Internal grant
order inside that interval remains unresolved.

Selectors 1 and 2 export reciprocal scopes. Selector 3 exports
the eight-visit Default fixture. The guest scores the separated
SP-first and DPC-first readiness controls, the tagged SP qword
and bounded late train behavior, and the guarded setup, CPU
control, cursor and acknowledgement checks.
[RTC1 decoder](../tools/check_rdram_three.py),
[original-console qualification](qualification/contention.md#rtc1-reciprocal-three-client-and-sustained-holdout).

#### SP, DPC and PI through an idle crossover

**#4036 RTX1** uses selectors 6 and 7 for reciprocal traversals.
The SP/DPC sweep includes both RPY1 launch windows, at 190–192
and 193–195 Count after the translated SP release.
Selector 8 runs the solo and deliberately separated pair controls
with a dense DPC Count-half calibration. Selectors 9 and 10 hold the
SP release and DPC END on both sides of that crossover and move the
PI lead through the possible insertion window.
The RSP offers a single local RD_LEN qword at the RTC1 PC.
The cached CPU publishes one mapped DPC NOP qword at a fixed END
store. A 128-byte PI cartridge-to-RDRAM transfer uses the page-aligned
generated PSB1 payload and a guarded destination on a third page.
Vary the lead of its WR_LEN store while the SP release and each DPC
schedule remain fixed. The CPU checks all destination words and the
unwritten guards. Independent PI-only taps bracket the first buffer's
publication with old and new data. [PSB1 calibration](qualification/memory.md#psb1-pi-buffer-service-against-short-sp-dma)

VI crosses an empty field and stops. A rising RI BANK bracket and
the guarded DPC Count origin identify the launch opening. The
installed caller fills its instruction lines and warms the fixed
trace allocation before taking BANK. It reads a separate primer
word before opening. The packet retains the Count half witnesses
for each offer and the CPU observer. The measured schedule has no
RI reads between the opening and the post-retirement page probe.
[VR4300 User's Manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

Each active observer gets a separate visit. The RSP reads either
the local SP tag or DPC_CURRENT at the same instruction PC. A CPU
load samples the first PI destination word at its own gate. Dry
visits preserve the schedule with these instructions suppressed.
The Cause bracket follows the RSP data tap and is recorded
separately from device settlement. The calibrated post-retirement
dependent read checks the last-page signature on matched known-order
pairs, including each pair containing PI. Page assignments are
exchanged for SP and DPC. A mapped predecessor has a separate
pre-RD_LEN cursor witness and remains outside the idle fit.
[SGI RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The insertion scope repeats each SP/DPC schedule with PI omitted,
then pairs each contender with PI. The same early CPU tap PC samples
the first PI word immediately after the DPC offer, with a later
observation in a separate visit. The RSP records SP STATUS or DPC
STATUS at matched local slots in their own visits. This preserves
independent evidence about progress at the initial decision and the
subsequent handoff. The two clocks straddling a Count increment are
checked separately when shifting the DPC opening by one CPU clock.

The guest grades the separated arrival controls, forced-page
signatures, Count apertures, terminal data and cursor state, and
IRQ acknowledgements. The decoder retains open publication ranges
and flags observers whose launch or post-settlement comparisons
diverge from the dry visits. Its pairwise threshold fit tests a
fixed-delay explanation under the last-page proxy and carries the
launch brackets through the triad predictions. Different publication
paths and internal opportunities can still produce the same public
witnesses.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rtx-forward.z64 4036 06
python3 -B tools/scope_mailbox.py select accu64.z64 rtx-reverse.z64 4036 07
python3 -B tools/scope_mailbox.py select accu64.z64 rtx-insertion.z64 4036 09
python3 -B tools/check_rdram_three_crossover.py forward/mailbox.bin reverse/mailbox.bin --json
```

#### Joint phase translation of the SP and DPC pair

**#4128 RTJ1** starts from the idle RTX1 SP/DPC fixture, with PI idle
throughout the aperture. It reuses the local RSP instruction image,
the single-qword DMA, the one-word DPC list, and the late probes of the
two competing RDRAM pages. Forced orders move the DPC well ahead
or behind the SP. The solo and empty visits establish the expected
open and closed page costs at each measured phase.

A guarded DPC Count origin supplies the phase model. A fresh rising RI
BANK bracket places the trial inside a quiet portion of the refresh
interval. The worker opens the primer row, stamps an unshifted reference,
then schedules the measured primer read and the trial opening from that
reference. Fixed instruction sites release the SP, write DPC END, and
collect the observation and later page probe. The ROM verifies their
elapsed CPU clocks, including the Count halves. It checks that the BANK
state remains the same through the page read. The live working state
and full CPU image are warmed before the reference. The RSP keeps the
local observation in a register before its terminal store. VI crosses an empty field and then
stops for the trial.

The two archived DPC ages of +1363.5 and +1364.0 Count are retained.
Adjacent half-clock cuts check where the change actually falls in the
warmed fixture. A step moves both contenders three CPU clocks, or two
RCP clocks. Each reciprocal grid covers 16 steps. Separate grids add a
two-CPU-clock launch offset, and both grids repeat from another
BANK-relative reference. Both page assignments run in each grid.
The two-clock RCP stride aliases the other parity within a grid.
The CPU-clock offset changes the CPU/RCP phase and the solo page-probe
cost at some cuts, so the ROM grades that grid with its own calibrated
costs. The projections describe observable offer coordinates. The
global arbitration epoch and its internal grant order remain unresolved.

[Original-console qualification](qualification/contention.md#rtj1-joint-sp-and-dpc-phase-translation)

#### CPU commands before the SP/PI crossover

**#4129 DCH1** keeps RTX1's short RSP read, aligned 128-byte PI
transfer and late dependent page probe. The DPC stays at an empty
range. After both launch stores have completed, a fixed cached
worker opens two Count-gated instruction sites. Each can execute a
warm ALU sham or read MI_VERSION or VI_H_START. A shared Count
gate aligns CPU continuation. Separate closing stamps retain when
each command returned, including the clocks spent on the bus.
The main race visits issue no other CPU access before device
retirement.

The phase matrix brackets the two adjacent PI openings at the
last-page crossover and swaps the SP page assignment. The gap
matrix changes the number of inserted reads and their distance
from the race. Separate visits check isolated transfers, forced
arrival orders, the RSP tag, first PI destination word and PI
cartridge cursor. The close guard uses the earliest programmed
SP offer and PSB1's aligned cartridge-fill observation. A separate
late control includes a CPU read of a third RDRAM page during the
measured window. [PSB1 cartridge and delivery bounds](qualification/memory.md#psb1-pi-buffer-service-against-short-sp-dma)

The ROM checks the return values and timing, guarded Count halves,
PI and SP completion, payloads, and the calibrated late page
signature. The page classification refers to the calibrated
separated-order controls. Internal RAM grant times remain
unobserved. The PI and its 16-bit external bus use the direct
cartridge path in this fixture.
[Nintendo 64 Introductory Manual, PI](https://ultra64.ca/files/documentation/online-manuals/man/kantan/step1/2-6.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dch-forward.z64 4129 1
python3 -B tools/scope_mailbox.py select accu64.z64 dch-reverse.z64 4129 2
python3 -B tools/decode_rdram_drained_history.py --check mailbox.bin
```

#### Full-parcel markers in the RTC1 train

**#4036 RTP1** uses parameters 4 and 5 for reciprocal traversals.
Both begin with eight of the original RTC1 readiness checks at
gates 198 and 218, interleaved across the two page assignments.
The parcel sweep keeps those page assignments and the same
resident SP offer and tap PCs. A guarded DPC Count origin and the
saved opening triplet fix the CPU phase. A blank VI field precedes
the line-192 launch, and the CPU records RI before launch and
after the completion polls.

The mapped arms start at a finite 896-byte predecessor. The
first END extends that range by 1,152 bytes, and the second END
extends it to 4,096 bytes in the train arm. The earlier arms annul
one or both stores at their fixed instruction slots. The SP
offers a single qword at the early or late RTC1 delay. The
replenished schedules also shift the late offer toward the
boundary by eight RSP delay-loop iterations. Separate
RSP visits capture an old SP word with BUSY set, then bound it
with the command cursor, or read the cursor before a dependent
SP data witness. An RSP cursor sample before the SP offer bounds
the farthest possible DPC advance through a later new SP word.
The CPU brackets each END offer and independently
brackets the SP and DPC retirement after the sticky RSP marker.

The tagged lists put two different small fills at aligned
command addresses 128 bytes apart. The first address is
\`0x1d1400\` in the early schedule and \`0x1d1600\` in the late
schedule. Unmarked lists keep identical END submissions. In
sparse independent visits one CPU load samples a selected color
word. A matched visit annuls that load at the same gate.
The solo visits check both colors and the cursor beyond the
second command. FullSync follows the measured interval and
checks the final exact endpoint qwords and untouched guards.
The early replenishment schedules also sample an independent
CPU load from the incumbent or third row, where the original
triad had a placement-dependent reply.

The decoder distinguishes a cursor step over an aligned milestone,
the complete interval between markers, and a color witnessed
before a later old SP word. It retains incomplete matches and
reports the launch and service bounds in Count. Waiting age and
unlimited fairness remain open beyond the demonstrated train.
[SGI RSP Programmer's Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=100)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rtc-parcels.z64 4036 4
python3 -B tools/check_rdram_three_parcel.py raw.bin --check --json rtc-parcels.json
~~~

## External register reads during a waiting SP request

CRB1 (#4124) uses the RTC1 RSP launcher and the RTX1 warmed,
phase-aligned CPU caller. At a fixed CPU instruction the parked
control offers an empty END. The active arms offer 1,120 or 1,536
bytes of mapped NOPs from the same `0x1d1080` START. A fresh RI
BANK bracket and the guarded DPC origin set the opening. VI crosses a
blank field before scanout stops. No PI, SI or AI transfer is active
during the measurements. The RSP offers an eight-byte read from
`0x1d02c0` into DMEM `0xd00`, or reaches the same instruction slot
without issuing the request.

The CPU uses a fixed slot to read VI_V_INTR, read MI_VERSION, write
VI_V_INTR or execute a NOP. Parameters 1 and 2 sweep the VI read at
successive CPU clocks in reciprocal order and retain all four
instructions at representative cuts. The Count pair resolves the
issue half. The dependent close retains one CPU clock of absolute
uncertainty. Same-arm SP-on minus SP-off contrasts use the actual
opening and retain both endpoints. Compare the two owner lengths at
the same coordinate before attributing a delay to the SP request.

Independent RSP visits mark the slot after the offer, read the local
DMA word, read SP STATUS or read DPC CURRENT. The CPU samples the masked
sticky SP marker from CP0 Cause. A marker bounds the preceding RSP
instruction from above. Poll delivery and the RSP launch delay limit
the absolute lower bound. A subsequent FullSync on a distinct range
audits command completion without adding raster work to the measured
window. The parked positive collision, data witnesses, terminal state,
posted write echo and prompt response controls also run under Default.

The dependent read measures the whole CPU-visible response. The posted
write measures CPU retirement and an eventual register echo. Neither
measurement identifies the time at which an internal request was
accepted. An external read can also change when the RSP data becomes
visible, so the decoder retains the local sample in that same visit.
[VR4300 User’s Manual §§4.6.5 and 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)
[SGI RSP Programmer’s Guide, Chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=100)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 crb-forward.z64 4124 1
python3 -B tools/scope_mailbox.py select accu64.z64 crb-reverse.z64 4124 2
python3 -B tools/decode_cbus_ri_ready.py mailbox.bin --check
```

### Matched CPU commands across delayed SP service

CGR1 (#4132) uses the CRB1 CPU caller and moves its single RSP
RD_LEN offer through eight one-slot steps. A jump inside the
existing IMEM NOP runway holds the offer PC fixed. Moving DPC END
and extending the mapped NOP range are independent of this RSP
schedule. The launch retains the guarded Count origin, enabled
refresh, rising BANK bracket and tagged RDRAM primer. The separate
RSP word, BUSY and DPC CURRENT visits cover the wait and release.

The forward and reverse VI sweeps measure one dependent VI_V_INTR
read per visit at each CPU clock. The comparison pairs every
active visit with the identical DPC and dry-SP schedule. Matched
NOP and MI_VERSION cuts control CPU timing. Additional visits use
separate local witnesses to distinguish changed DPC progress from
changed SP publication after a VI read. The compact selection
scores representative positive and quiet cuts and both sides of
the local publication edge.

At CPU clock 2742 in the stock mapped range, CGR1 grades a
matched VI_V_INTR, MI_VERSION and NOP group with both SP masks.
Each group samples word, BUSY and DPC CURRENT independently at
RSP slots 15–17. The surrounding CPU clocks 2741 and 2743 are
graded in both stock history orders. These cuts check the
localized VI displacement under the guarded launch phase.

For a separate external command, the CPU posts SP_STATUS SET_SIG2
while the RSP samples SIG2 at selected slots. The RSP template's
own SIG2 write is suppressed. The local flag bounds when the CPU
command became visible, and the final SP state verifies its
eventual effect. See the [CGR1 qualification](qualification/contention.md#cgr1-cbus-reply-and-command-visibility).

### DPC return tails and SP publication

DRT1 (#4134) keeps CGR1's stopped-video setup, mapped command
source, RDRAM primer and SP destination. END clips the list after
0, 1, 2, 5, 9, 10 or 11 qwords beyond the first 140. An untruncated
list provides the original long control. Each word, BUSY, CURRENT
or Cause observation is an independent visit with a CPU NOP and a
matched annulled RD_LEN. The fixture checks the END and SP release
Count brackets and their halves. The CPU gates its opening on the
guarded DPC origin after a fresh rising RI BANK bracket.

At the later half of END +1090 Count and SP step 3, the new DMEM
word and idle status first appear at slot 12 with zero tail words,
slot 21 with one through nine, and slot 22 with ten or more. The
CURRENT witnesses still distinguish the shortened ranges. At step
0, the active SP word and idle status appear at slot 12 for every
tail length, and the first post-140 DPC word is visible at slot 28
when END permits that word. The +12 Count late END arm supplies
a separate SP-first control. These public boundaries distinguish
the observed tail effects while leaving internal allocation open.

Both END halves from +1090 to +1094 Count are crossed with SP
steps 0–3. The Cause marker for the slot-4 CURRENT tap shifts by
four Count on selected +1092 cuts, including sham visits. The
test also moves the SP start three Count later with END fixed.
At +1090 the corresponding four-slot RSP offsets agree. Near
+1092, shifting the SP start changes some publication and CURRENT
observations even where the nominal combined delay is the same.
The grade checks the observed edges, selected cursor values and
public Cause brackets. [Original-console qualification](qualification/contention.md#drt1-dpc-return-tails)

Selectors /0xb and /0xc cross tail length and SP offer phase in
reciprocal order at CPU END clock 2185 with the original SP release.
At step 1, END at qword 141 or 145 gives first new DMEM data and
clear BUSY at slot 23. END at 150 or the full train gives slot 24.
With the full train, the corresponding slots at steps 0, 3 and 7
are 12, 22 and 18. The matched CURRENT samples resolve the step-1
lead over the sham and show that the step-7 cursor has already
advanced at the first observer. The two discriminating cuts match
the DP-relative floor and cross the proposed offer-relative slot 21
in opposite directions. Default grades adjacent word and BUSY
taps at those two cuts along with their sham, CURRENT and Cause
witnesses.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 drt-forward.z64 4134 1
python3 -B tools/decode_cbus_ri_ready.py mailbox.bin --check
```

### CPU reads during a clipped DPC return

DLK1 (#4135) keeps the DRT1 command row, enabled refresh and
stopped-video origin. The RSP executes its resident sham with
RD_LEN annulled in every arm. Each CPU visit issues a NOP or one
dependent read of an untouched, guarded SP DMEM word, VI_V_INTR
or MI_VERSION. The dry RSP observation waits until after the CPU
window. Separate visits sample CURRENT and the RSP Cause marker.

Against the parked DPC control, the full train adds 2–6 CPU clocks
to the DMEM close at selected issue clocks. The 78-clock repetition
also appears in the VI response, with different leading cuts and
shared later cuts. MI_VERSION retains its parked timing. END 140
removes the delay in both read paths in the clipped sweep. END
141, 149 and 150 give identical DMEM delays at clocks 2737–2739
and 2748–2751. Further delay in the full stream appears after
those clips have settled. The ROM checks each dependent close at
its actual phase, including every quiet arm.

Independent CURRENT visits distinguish quiet CPU timing from a
quiet device history. For example, the DMEM read at 2747 can delay
visible CURRENT while its own response stays on the parked floor.
The four delayed DMEM issues at 2748–2751 preserve the measured
CURRENT witnesses. Moving the RSP sham release 48 Count moves its
launch marker by the same amount and preserves the CPU return
windows. These observations establish a non-RI read-response effect
with SP DMA annulled. They bound the public response sequence and
leave internal link allocation and recovery timing unresolved.
[Original-console qualification](qualification/contention.md#dlk1-cpu-reads-during-a-clipped-dpc-return)

The long-train launch scopes (/0b and /0c) use the same
4,096-byte mapped NOP range with no CPU probe or SP DMA. Each
cursor visit takes one RSP CURRENT sample. Separate dry visits
bracket BREAK through CP0 Cause with interrupts masked. They
use the same launch sequence with either a parked or mapped END.
Default includes a compact selection of these two observations.

Moving the CPU's clear-HALT write 48 Count later moves the
three sampled late cursor transitions 64 local slots earlier,
relative to SP release. When the running RSP offers END itself,
all six cursor transitions agree relative to that offer, from
qword 1 through qword 151, across two compensated release times.
The two launch paths share the matched late intervals after
alignment by the dry BREAK brackets. The CPU-END arms sample
the late edges only. The brackets include marker transport time.
[Long-train qualification](qualification/contention.md#dlk1-long-train-launch-origin)

### SP clear-HALT during a DPC command train

SHD1 (#4140) keeps the CPU END offer and the resident SP program fixed, with
SP DMA disabled. It moves only the CPU clear-HALT write, one CPU clock at a
time through the 39-clock command repeat. The expanded scopes sample both sides
of the qword 131, 141 and 151 CURRENT transitions in both visit orders. At the
original release, the first local samples at those qwords are slots 263, 289
and 315. With release 48 Count later, they are slots 199, 225 and 251.

The qword 131 transition stays at local slot 244 from release clocks 29 through
31, then moves to slot 238 from clocks 32 through 37. Each of the two later
transitions follows the same pattern at a 26-slot interval. Independent visits
sample CP0 Cause directly on either side of the first visible SP interrupt
from BREAK at local slot 96 or 100. Relative to a parked END, the first sampled
interrupt moves later by 5, 5, 3, 2 and 2 CPU clocks at release clocks 32
through 36. Moving BREAK four SP slots later moves both edges six CPU clocks
later and preserves those differences.

Ending before the successor removes the delay. Allowing one qword or ten qwords
of the successor reproduces the full train delay. Separate local CURRENT reads
bracket the successor's first qword. These observations constrain when the
command train affects SP execution and leave the internal grant and transfer
timing unresolved. Default exercises both original anchors and selected release
phases. Select `4140/1` through `4140/6` for the expanded scopes and use
`tools/decode_cbus_ri_ready.py` to read their retained mailbox packets.
