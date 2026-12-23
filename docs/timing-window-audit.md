# Timing windows that combine distinct hardware states

The original audit describes the checks at `41c19cad`. The
source links below open the current implementations. See the
[follow-up qualification](qualification/timing-windows.md) for
the ROM changes, controls and results.

At that revision, the strongest case for synthesizing two states
is **#2433 MST3 at +68 Count**. A two-tick shift in the recorded CPU
opening separates every short result from every long result in three
original-console packets. **#858** is the simplest scoring change.
It already exercises four distinct conditions but grades all four alike.

This is a source and archived-packet audit. The historical tables use
CP0 Count ticks. Observed extremes guide the next experiments. The
[calibration procedure](development.md#calibrate-a-new-timing-check)
applies before changing any ROM verdict.

## System-clock timing follow-up

The pass against `8f0a4489` reviewed CPU, cache, quiet RDRAM and SP
graders for wide scores and long endpoint-only measurements. A raw
Count band one tick wide spans two CPU clocks. A visible VI setting or
an RI edge used as a launch reference can coexist with exact scoring
when the scored interval avoids the next service boundary.

| Check | Finding | Control or next measurement |
| --- | --- | --- |
| [#2459 and #2684](cpu.md#i-cache-tag-after-a-branch-or-jump) | The separate alias call allowed two adjacent Count values. #2684 also allowed a two-clock span for the refill cost at the successor stamp. | Score the Count readings predicted by the branch-close phase and the alias refill phase. Score the #2684 successor and close separately. |
| [#769–772](cpu.md#cop1-single-precision-issue-timing) | Exact totals of 59,788 or 61,708 CPU clocks covered 2,048 register-only operations each. | Use the existing loop-count input for exact 2-, 32-, 64- and 96-iteration prefix visits, including the same result drain. |
| [#1513](qualification/memory-map.md#i-cache-collision-at-a-helper-return) | The relocated and rewarm controls score 148 Count. The collision grade allows 320–326 Count, and two conditioned hardware captures each report 324. | Sweep CPU/RCP phase with a fixed final RDRAM primer. Check whether the extra I-cache fills occur at the same offsets and carry the expected phase costs. |
| [#2452](../src/icache/icache_sequential_crossing.inc) | The compact two-fill absolute score can span 102–104 CPU clocks. The full profile already has an exact request-phase model. | Apply the full profile's demand gate to a compact set and qualify the two fills and their interaction in the empty-window and closed-horizontal-window controls. |
| [#2473](../src/icache/icache_index_restart.inc) | Full-profile restart timing is exact, but the other-page primer still accepts 17–22 Count and several redirect brackets span two CPU clocks. | Resolve the primer and redirect endpoints separately. Use their actual issue phases to distinguish observation rounding from a RAM row or path difference. |
| [#2466](cpu.md#posted-words-before-a-demand-i-cache-refill) | The dirty cold-refill contrast admits 50–52 CPU clocks. | Keep the posted-data state and actual offer phase fixed while bracketing the first observed successor. Test whether a posted write changes the fill or the work before it. |

In the two [#2466 cold captures](qualification/cpu.md#pwi1-posted-words-before-a-demand-i-cache-refill),
all 22 clean- or dirty-allocation pairs with the same opening Count half
and modulo-three residue measured a 51-clock cold-successor cost. The
five allocation pairs that measured 52 had different opening residues.
This comparison matches openings within each boot. A physical CPU/RCP
reference and a controlled sweep are needed to predict each arm's cost.

The [reuse rows #1010–1017](../src/cpu/vr4300_reuse_program.S) primarily
score signed differences between 4,096 turns around a four-link ring.
[#1018](memory.md#cpu-parser-and-weighted-pointer-traversal) verifies the
endpoint and checksum of a 4,096-link traversal and scores paired spans
that cross many horizontal edges. Both need intermediate checks. Place witnesses
around the first conflict, steady-state recurrence and group transition.
Check short quiet-line prefixes separately from the full walk's
edge-dependent timing. RSP #392 likewise scores a single release-to-IRQ
bracket around an 8,192-iteration loop. A local-loop prefix would separate
its issue cadence from the initial RDRAM DMA and the CPU/MI interrupt observer.

## Reproduce both outcomes in #2433

`RUN 2433 0000000A` measures a single uncached CPU load during a
2,048-byte SP transfer. [MST3](contention.md#uncached-cpu-load-placement-during-the-same-sp-transfer)
already stops VI after an empty field, anchors to a refresh transition,
primes two addresses and pairs each live read with the same parked
address. The [grader](../src/contention/mmio_sp_train_pages.inc) selects by
programmed delay. At +68 it accepts **+3…26** for live minus parked
across four placements and both directions. Default samples +42 and
+56 only. The +68 cut in [MST6](../src/contention/mmio_sp_train_grant.inc)
is an independent observation.

| Live first LW opening relative to release | Incoming MST3 | Outgoing MST3 | Incoming MST6 | Outgoing MST6 |
| --- | ---: | ---: | ---: | ---: |
| +69…72 | +6…7 (19) | +8…10 (18) | +6…7 (3) | +8 (2) |
| +71…74 | +18…19 (5) | +19…20 (6) | +18 (3) | +19…20 (4) |

Counts in parentheses are matched pairs. The two original MST3 boots
gave 28 early and four late pairs. The later integrated MST3 capture
gave nine early and seven late pairs, reproducing the split. The same
placement can show both results. On boot B the incoming last-page read
took 40 against 22 parked on the forward visit, then 28 against 21
parked on the reverse visit. Both live visits took 43 SP polls. The
difference is already visible at the CPU read.

**Why the existing match misses it.** The two opening brackets overlap
at +71…72. [Pair matching](../src/contention/mmio_sp_train.inc) accepts
intersection. In 27 of the 48 MST3 pairs the parked and live opening
brackets differ. Even perfect within-pair matching would still allow a
device that always produces the early result to pass the single band.

**Next experiment.** Sweep the one-load issue delay around +68 in
single-CPU-clock steps. Keep the same release path, RI age, primer,
load site and SP worker. Interleave direction and placement and retain
both release and load brackets. First establish whether the split
follows the opening within each placement across boots. The overlapping
timestamps alone cannot identify the grant edge. Choose two delays
inside reproducible regions, require both in each direction, and
match the parked arms to those same regions. Keep the boundary sweep
diagnostic. Include both regions in compact coverage once qualified.

**Replay.** Use [the packet decoder](../tools/check_mmio_sp_train.py)
on the [two MST3 cold packets](qualification/contention.md#mst2-and-mst3-cpu-load-placement-during-sp-dma)
and the [MST6 qualification archive](qualification/contention.md#mst6-first-sp-grants-with-one-uncached-cpu-load).
The latter supplies two MST6 cold packets and the integrated MST3 and
MST6 USB packets (SHA-256 prefixes `bd28028d0e80` and `4ff1aa6f253d`).
For each decoded packet, use `comparisons(rows, PAGE_TARGETS)`, retain
age 68 and the 2,048-byte shape, and require `cpu.matched`. Group
`cpu.summed_read_count` by profile, direction and the live row's
`opening` at `cpu.row`. MST6 uses only the other-bank target. The
grouping uses no completion information.

## Default rows to tighten first

### #858 cached LD to cached or uncached SD

The [loop check](../src/cpu/cpu_copy64.c) accepts +1,024…3,072 for
every uncached-minus-cached pair. The [original-console pairs](qualification/memory.md#cached-ld-to-cached-or-uncached-sd)
separate cleanly even before further phase control.

| Doublewords | VI stopped | Visible at halfline 192 |
| ---: | ---: | ---: |
| 301 | +1,776…1,818 | +2,332…2,349 |
| 309 | +1,861…1,867 | +2,380…2,398 |

A constant +2,000 passes every loop check while missing all four
ranges. Index the grade by the existing context and length. Preserve
the signed visible-minus-stopped and size contrasts so that losing
scanout cost or the last eight stores is detectable. The combined ROM
also separated stopped and visible results. For the remaining stopped
301 spread, vary refresh age after warming and examine the dependent
read separately for work still pending at loop exit. In visible arms
bracket the line transition and actual loop entry. The current
[beam check](../src/cpu/cpu_copy64.c) identifies the line only.

### #1024 and #1026 controller response time

Both [#1024](../src/contention/wire_device_overlap.c) and
[#1026](../src/contention/wire_device_overlap.c) allow 44,000…62,000.
The [controller mask](../src/si/si.c) is already available and
the reply is checked. The two tests have different time origins.

| Measurement | No controllers | Four controllers |
| --- | ---: | ---: |
| [#1024 launch to MI.SI](qualification/si.md#sp-dma-progress-and-normal-completion-with-an-ai-fifo), AI idle or FIFO | 47,975…48,134 | 57,012…57,227 |
| [#1026 SI issue to MI.SI](qualification/si.md#ai-fifo-prior-dp-and-si-ordering), DP drained or outstanding | 46,949…47,064 | 55,975…56,073 |

A constant 52,000 would fit both absolute checks in either setup.
For #1026 it could also satisfy the ±512 paired limit. Outstanding
minus drained covered −64…+98, and prior DP itself took 2,716…2,797
against 2,000…4,096. Keep those independent checks.

Exercise all 16 masks with a controlled responder, as in the
[controller timing calibration](si.md#controller-detection-and-pif-replies). Match by
verified mask before testing whether count alone suffices. Also
check physical controllers and response pulse variation. Use each
test's own packet and actual issue-to-IRQ bracket, retaining #1024's
launch and ordering checks. Requalify the current [SP poll path](qualification/landing.md#overlays-rebased-onto-heap-free-main).
Do not interpolate the missing masks or require a particular player
setup. Update both the explicit predicates and timing collection in
#1026 together.

### #2433 Default and matrix, CPU read during SP DMA

The [MBC1 grade](../src/contention/mmio_bus.c) checks quiet DMEM and IMEM
at 16…17 but allows 36…96 with the first 512-byte transfer active.
[Two boots](qualification/contention.md#mbc1-non-rdram-bus-and-sp-local-timing)
gave 16 and 48…49 respectively. The selection uses requested age 32.
Bracket the actual probe against the offer, then move release through
early and near-refresh ages with the same source history. Verify both
local memories and reciprocal orders. Grade the active-minus-quiet
stall within each reproducible opening. Keep RI reads outside DMA.

### #1018 parser and pointer traversal

[Current paired limits](../src/cpu/vr4300_reuse.c) and
[NTSC results](qualification/memory.md#cpu-parser-and-weighted-pointer-traversal)
show substantial margin even within each existing schedule.

| Contrast | Accepted | Recorded |
| --- | ---: | ---: |
| Parser conflict, warm | 2,600…3,100 | 2,841…2,889 |
| Parser conflict, cold | 2,600…3,100 | 2,815…2,877 |
| Walk conflict, alternating | 84,000…95,000 | 89,205…89,250 |
| Walk conflict, grouped | 73,000…83,000 | 77,296…77,448 |
| Grouped minus alternating, same index | −13,000…−10,500 | −11,946…−11,794 |

The warm parser band even includes the archived +3,008 emulator
contrast. The walk already detects that emulator. Keep the rotating
order, signature and endpoint controls. Compare cold and displayed
starts after an explicit empty VI field and stop. The local helper
writes VI_CONTROL zero and the runner already parks scanout. Measure
whether that additional preparation matters. Then hold cache residency
and recent bank accesses fixed, vary refresh start age and check
horizontal cadence over the long walks. Avoid disturbing the cold
I-cache treatment while acquiring phase.

## Other promising checks and limits of the evidence

* **#1235 VI rollover.** [One 760,000…805,000 window](../src/vi/vi_rollover.c)
  covers both field and line IRQ periods. [Recorded periods](qualification/timing-state.md#vi-cadence-across-natural-count-rollover)
  were 780,452…783,630 and 781,898…782,175 respectively. Compare
  like CURRENT parity and edge type across idle, running and idle.
  The recorded signed changes fit −234…+246 including polling.
  Separate the promotion follow-up and timeout that reuse the same
  constants. Preserve actual wrap coverage and qualify each TV mode.
* **#1402 FIFO retrace phase.** The [first promotion](../src/ai/ai_fifo_phase.c)
  separates descriptor order but pools early and late offers. The
  [re-decoded packets](qualification/ai.md#opening-length-and-first-promotion)
  show 0, 8 or 16 bytes of LEN movement before service. Sweep first
  write phase with fixed drained history and retain the actual write,
  admission and first LEN transition. Test whether this predicts
  promotion within each order. Service latency can itself change LEN,
  so the three values alone do not establish three device states.
* **#1541 and #1543 on demand.** [STR1](../src/sp/sp_tiny_read.c)
  accepts overlap with +875…1,150 for warm DMA minus dry, versus
  [+982…1,034 across widths](qualification/rdp-raster.md#str1-tiny-incoming-sp-rows-under-cpu-pressure).
  Width alone barely separates them. [SMP1](../src/sp/sp_imem_pressure.c)
  allows +125…400 for warm 408-byte IMEM minus DMEM after dry
  subtraction. [Four comparisons](qualification/rdp-raster.md#smp1-incoming-sp-rows-into-dmem-and-imem)
  span +137…269. Two reverse visits sharing an initial RI word span
  +137…211. Cross direction of visit order with measured refresh age
  before release. A matching RI word does not prove matching phase.
  Preserve the foreground loads and quantify their polling cost before
  tightening clean-refill contrasts.
* **#1510 parameter 5, TEW1.** The [same signed limits](../src/rdp/rdp_raster_edge.inc)
  serve both beams, H_START states, depths and endpoints. Shifted
  inset allows +1,536…4,096. At the [visible far-depth opening](qualification/rdp-raster.md#shaded-span-edge-words-at-fixed-coverage)
  terminal CURRENT gave +2,671…3,470 and raw MI.DP +2,679…3,467.
  Preserve matched END openings and stratify by those existing
  controls. This one subset cannot establish limits for the others.
* **#1510 parameters 0x13 and 0x14, NZC1 and NZC2.** The
  [direct page comparison](../src/rdp/rdp_no_z_contention.inc)
  allows +1…12,000 for on-page minus remote. The separate comparisons
  against the register sham already constrain this difference by
  H_START and sampling period. At [open H_START with 384-Count sampling](qualification/rdp-texture.md#nzc1-no-z-cpu-read-contention)
  the on-page delay was +10,381…11,550 and the remote delays together
  +4,999…6,192 at raw MI.DP. Recompute the direct difference within
  each visit, period, beam and endpoint. Check whether a tighter
  paired grade rejects any plausible error that the sham grades
  miss. Subtracting pooled extremes would discard the pairing.

## Scope and safeguards

The policy export lists 1,459 descriptors including 290 observations.
I screened source and qualification records for pooled grades, phase
splits and large margins. A supplementary search of 995 top-level
`src` C, header and include files found 36 calls to
`accu_timing_check`, `accu_timing_in_range` or `accu_timing_overlaps`
with decimal literal endpoints at least 100 apart and at least 35% of
the larger absolute endpoint apart. This was a search aid. It misses
tables, named constants and short intervals, and mixes units. The
findings above come from tracing selected graders and evidence.
This is not a proof that all other rows or parameter paths are tight.

Avoid narrowing on range width alone. For example, [#381](qualification/graphics-scheduling.md#graphics-yield-drain-timing-on-ntsc)
already tested AI alignment, launch offsets and vertical blanking.
Further alignment did not consistently reduce its spread. Preserve
cross-crystal uncertainty, last-negative/first-positive polling
brackets, and the difference between overlap and containment checks.
Keep every valid outlier. Require each intended state in the ROM,
then verify separate cold boots, warm reruns and shuffled orders
before adopting tighter limits.
