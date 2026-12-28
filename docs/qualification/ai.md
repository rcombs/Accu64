# Audio Interface qualification

[Qualification overview](../qualification.md) · [Test documentation](../ai.md)

## Transient AI FIFO phase across VI retraces

Two independent cold NTSC N64 boots through an EverDrive-64 X7
ran standalone ROM
`6feb10fe479704574c4d5f370cc325ccaa0dca15d3b2f75a5a3cafb926654373`
with libdragon `e356bf3f56f7`. All 16 arms passed. Each arm used
the same three private silent PCM descriptors at DACRATE 1520.
Five retraces retained STATUS/LEN/STATUS, raw MI, VI_CURRENT and
the Count aperture. [Fixture and decoder](../ai.md#transient-fifo-phase-across-vi-retraces)

Measured first LEN writes were −65,358 to −64,880 Count
from the first retrace in the early arms and
+65,712 to +65,800 in the late arms. The third write was
+180,396 to +180,542 Count from retrace 1. All write brackets
closed within 535 Count of their target. The actual writes and
read apertures are in the archived packets.

Across both orders, the early arms saw BUSY+FULL at retrace 0,
BUSY alone at retraces 1 and 2, and idle at 3 and 4. The late
arms saw idle at 0, BUSY+FULL at 1 and 2, BUSY at 3, and idle
at 4. Raw admission and promotion assertions, foreground
service and ACK preceded their paired retrace samples in all
early arms and followed them in all late arms. The signed ACK
apertures relative to those samples span −81,313 to −20,742
Count in the early arms and +48,960 to +110,366 in the late arms.

| Descriptor order | Retrace 0 | Retrace 1 | Retrace 2 | Retrace 3 | Retrace 4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Forward | −1,920 | −1,824 | −1,888 to −1,880 | +280 | 0 |
| Reverse | −2,048 | −1,824 to −1,816 | −1,752 | +280 | 0 |

The table reports signed late-minus-early AI_LEN in bytes.
The compared LEN registers can describe different active
descriptors. The paired FIFO flags are kept alongside them.
The N64 service samples at both promotions saw the full new
length, with 8 bytes in the preceding sampler aperture.

| Engine | Admission to first promotion, forward | Admission to first promotion, reverse | First to second promotion |
| --- | ---: | ---: | ---: |
| N64 | 766,467 to 768,180 | 813,275 to 814,487 | 797,192 to 797,283 |
| ares v21 | 767,132 to 768,095 | 813,330 to 815,016 | 797,151 to 797,303 |
| Mupen64Plus v29 | 773,599 to 774,282 | 820,574 to 820,940 | 797,207 to 797,273 |

The timing table uses raw MI.AI edge brackets in Count. The
scored first-promotion windows are 765,000–770,000 Count forward
and 812,000–816,500 in reverse. Later promotion timing, the
residue values and signed magnitudes remain observations.

Selected ares `214dd02e` and Mupen64Plus `171dd570` both pass the
queue, retrace ordering, drain and guard checks. ares overlaps
the physical first-promotion ranges and passes the phase check.
Mupen misses that interval in all eight arms. Relative to the
physical envelopes, it is +5,419 to +7,815 Count later in forward
order and +6,087 to +7,665 later in reverse. Its later promotion
spacing overlaps hardware. At both promotion service samples,
Mupen reads the new length minus eight, while ares and N64
read the full new length.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `be7b19ac7c63b38465506eff9c491aaabd6d921822226c8bf2fbdeedbed938cb` |
| N64 B | `d21a5c10027481ad5dbbe2ab76b3eecb6fbdcbede803826b6311c44bd6a7bf89` |
| ares v21 | `daf884433e53a45531c1a6fb00d15cd0cba5e8466d6ec42d57ea668759331e75` |
| Mupen64Plus v29 | `71497e1638df7fc621bfc069d7449b3951a2ed525623b7d154ceb117f978173b` |

The validation archive is indexed by the standalone ROM SHA-256.

### Opening length and first promotion

Re-decoding the same two X7 packets finds a stable BUSY-only state
with a nonzero LEN in all 16 first post-write samples. Relative to
the first LEN write, the post-write tuples span +2…+194 Count and
the first IRQ-service tuples span +195…+611. On each boot the signed
post-write-minus-service difference is 0 bytes once, +8 bytes six
times and +16 bytes once. First service reads the active descriptor
length minus 16 bytes. First promotion service reads all 2,176 bytes
of the next descriptor. These brackets capture a change in exposed
length between observations.

The archived ares, selected Mupen and detached Mupen packets have
zero post-write-minus-service difference in all eight arms per build.
The combined detached prefill and rounding trial passes the existing
phase bands and matches the first service and first promotion lengths.
Its first post-write length is up to 16 bytes below hardware and raw
first promotion remains +164…+1,452 Count late relative to the first
LEN write. At first promotion the corresponding service apertures
from the first LEN write are disjoint. The signed comparison retains
their beam and Count brackets alongside the lengths.

The original fixture is the independent FIFO baseline. The re-decoded
observations and exact native receipt pins are in
`Accu64Validation/runs/6feb10fe479704574c4d5f370cc325ccaa0dca15d3b2f75a5a3cafb926654373-length-apertures/`.

## Divider and bitrate readout with an empty FIFO

Two independent cold direct SummerCart64 boots on an original
NTSC N64 with an Expansion Pak passed all eight AIS2 arms each.
The cold mailbox ROM SHA-256 is
`62134110ee98ee43757e71b76ba04357241676c96cb11e95e3284575ff2a962a`.
Both untouched entry STATUS words are `0x01180000` on both
boots. Every arm keeps AI_CONTROL disabled and the FIFO empty.
Each boot records 12,288 raw STATUS words. The separate DACRATE
and BITRATE write brackets each span one or two CP0 Count.

| DACRATE | BITRATE | Period in divider ticks | Observed wraps per arm | Common bit-19 cutoff in divider ticks |
| ---: | ---: | ---: | ---: | --- |
| 1,008 | 15 | 1,010 | 99–110 | Transitions cluster at wraps |
| 1,520 | 15 | 1,522 | 65–66 | 493–496 |
| 2,000 | 15 | 2,002 | 50 | 973–976 |
| 1,520 | 7 | 1,522 | 65–66 | 1,005–1,008 |

The periods use the known twice-NTSC-video-clock scale and
the measured Count brackets. After the partial opening wrap,
the longer periods fit an alternating comparison. The cutoff
intervals intersect across both visits on both boots and allow
two ticks of readback uncertainty. Five of the 24,576 raw words
fall outside their arm's common fitted tick origin. The
decoder preserves each word and reports its index separately.

At BITRATE 15 the DACRATE change of +480 moves the paired
cutoff by +473…+487 divider ticks. At DACRATE 1,520, changing
BITRATE from 15 to 7 moves the cutoff by +507…+521 divider
ticks while the period stays 1,522. For 1,008/15, 214 bit-19
transitions are bracketed across wraps and 18 within periods
after the partial opening wrap. This arm has a different
transition pattern from the longer dividers.

A later warm control sampled 1,078 and 1,054 on its first two
1,008-rate reads. The adjacent readings and Count brackets tracked
a valid descent that started before the first reload at the new
rate. The previous 192-Count initial dwell let this phase enter
the steady-state grade. The current fixture waits at least 8,192
Count after programming. The bound covers even the longest
previous 14-bit divider period before the first scored read.

A warm 2,000/15 arm later returned the same normalized bit-19
polarity at countdown words 1,014 and 966, then the other polarity
at 892. The 966 word's read aperture was 11 Count. The fixed
two-divider-tick allowance could not account for the counter and
bit straddling the cutoff within that aperture. The guest now
propagates each measured read window at the existing divider clock
scale. Every coherent read constrains the common cutoff and that
intersection must still overlap the qualified cutoff band.

The same-build AIS1 selector passed all 140 brackets on a
separate direct cold boot. The exact pinned ares and Mupen
replays complete every AIS2 arm with constant low-16-bit
readback and zero observed wraps. The reference lock is
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`.

| Raw packet | SHA-256 |
| --- | --- |
| SC64 A | `4a3cdc57dae14a6131d242771a64b3210ee5ad1f75e30f91f53b25bf2acc5dfb` |
| SC64 B | `7f1e91005a5c5b87b537f06d22c9059c58374d4a90b80543de011b17c75fbc98` |
| SC64 AIS1 holdout | `1776a76bf5b92c00b000f3b035f6b0a48677dad97261729ea6b34fea16dce9fa` |
| ares | `d089f0e3e00f74c1261e3a249f655e0c219311181ec453b231b1a870b781a48b` |
| Mupen | `630c3f6b87390bc57240b13ed59e94dce2a1c63a5852d883891ae1efc120bea6` |

The validation archive is keyed by the integrated ROM SHA-256
`758767edfc650ad147baae0dc034285266132b8427c7f5ab7aa3b0858d116a8e`.
It records handoff revision
`92c35fe82a3238586c8da73fe9e3f8b70d4ff7631cfcb24dd95c39c7c603a2d2`.
[Fixture and decoder](../ai.md#divider-and-bitrate-readout-with-an-empty-fifo)

## First DACRATE programming and stereo LEN phase

AFD1 uses a dedicated cold mailbox of #419, parameters 3–8. The
application records the first DACRATE and BITRATE writes after the
direct loader. The libdragon loader's RCP reset acknowledges AI
STATUS. The packet retains the earlier ELF-entry AI status, LEN and
MI, then samples the inherited state again before any AFD1 write.
The pre-programming countdown is zero in the cold console captures.
The earlier #419 native PIF trace records DRAM_ADDR and LEN both
written as zero before the loader ACK. The physical AFD1 packet
starts after that boot path. [Boot write trace](#quiet-refill-ai-startup)

The scratch sampler at `0x801A8000` records 16 STATUS pairs before
the programming stores and 128 after them. Then it issues the 128-byte
silent offer at the same retrace-relative gate. Timed LEN reads witness
112→104 and 104→96, after the two opening prefetch beats. All arms
retain the independently bracketed offer, pre-offer countdown,
raw MI.AI and ACK. The scratch PCM begins at physical `0x20A100`.

The six calibration boots cross BITRATE 22, 6 and 15 with two
programming-delay settings at DACRATE 1520. The scored image keeps
the calibration sampler and offer schedule. It requires
the first raw wrap bracket to intersect +710…+780 Count from DACRATE.
It checks idle countdown continuity through a sham, a same-value
rewrite, and a 1008→1520 write. When the changed-rate write straddles
a wrap, the grade allows either observed reload period. The decoder
records the reload sizes consistent with the raw timestamps.

Both LEN steps must agree with the measured stereo cadence. Their
spacing bracket must intersect 2,920–2,945 Count and their individual
phase brackets must intersect +190…+280 Count for BITRATE 6 and 22
or +465…+585 for BITRATE 15. Phase is relative to the projected
STATUS wrap and is measured modulo the observed half-period wrap.
The grade runs after collection. The untouched-divider precondition
requires a separate cold launch and keeps the scope out of Default.

Six independent cold direct SummerCart64 NTSC Expansion Pak boots
of the scored image pass all 24 arms. The offer stays on half-line
54. The first DACRATE-relative STATUS wrap is +725…+795 Count
across all three BITRATE settings. The first bit-19 edge moves by
about 277 Count at BITRATE 15 while BITRATE 6 and 22 overlap.

| BITRATE | First bit-19 edge from DACRATE | LEN−24 phase | LEN−32 phase |
| ---: | ---: | ---: | ---: |
| 22 | +203…+254 | +204.01…+262.14 | +203.42…+262.24 |
| 6 | +203…+254 | +204.11…+258.41 | +201.45…+262.09 |
| 15 | +464…+515 | +478.51…+538.14 | +483.93…+562.50 |

Each phase column encloses the individual LEN brackets from the first,
sham, rewrite and rate-change arms. Compared at the same program delay
and control, BITRATE 6 minus 22 encloses −58.03…+50.82 Count at LEN−24
and −53.18…+51.66 at LEN−32. BITRATE 15 minus 22 gives
+222.07…+327.99 and +224.99…+351.51 Count respectively. The LEN
phase moves with the bit-19 timing. The raw countdown wrap itself
overlaps across the three settings.

All warm-control countdown discontinuity brackets include zero after
accounting for wraps. On two boots, the sample interval straddling
the 1008→1520 store accepts the old 1,010-tick reload. The later
wraps follow the 1,522-tick period. The packet retains the per-arm
wrap parity and raw bit-19 transitions.

Both sealed emulators drain all four descriptors at each of the three
early-delay selectors. They expose a constant low-16-bit STATUS
readout and score `0x2A4` in each replay. The first LEN−24 bracket
stays at +2,891…+2,921 in ares and +5,841…+5,873 in Mupen across
all three BITRATE settings. The physical offer and emulator offers
intersect on half-line 54.

The qualification archive is indexed by parameter 3 ROM SHA-256
`f5c7550c94028a28daeefc39455c0ae34d27f79a8977fb1cce96ce4a8b2fc925`.
It retains the other five selected ROMs, the exact ELF, the two
independent hardware runs per BITRATE, and the per-arm signed analysis.
The sealed reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
The addressed handoff SHA-256 is
`97d5161c603d0cd9dbf01e64d4fc76847051857311963c7a4b043275bebffcf4`.

## Cold AI divider and BITRATE write order

AWO1 (#419, parameters `0x09`–`0x0E`) uses one cold visit per
selector. The scratch sampler at `0x801A8000` keeps the DACRATE
store PC, retrace-relative gate, later AI_STATUS load PCs and LEN
measurement fixed. The BITRATE 6 store occupies one slot at
−384, +80 or +384 Count. The other two slots execute a sham.
The shifted control delays just the first STATUS pair by 32 Count.
The lower DACRATE control repeats the preset and late writes at
1008 instead of 1520. All arms offer the same silent PCM at
half-line 54.

A late BITRATE store gives STATUS low bits of zero during the
early samples. The counter runs in samples after the write. When
BITRATE is preset, the first STATUS pair after DACRATE already
shows a running counter. The ROM scores those paired observations
against the complete BITRATE bracket, along with the settled
period, LEN cadence and data and interrupt guards. The finer
projected phase and STATUS bits 16 and 19 remain in the raw packet.

All 12 direct SummerCart64 cold captures completed, with two per
selector. Between each paired write-order arm and its preset, the
DACRATE and offer brackets intersect and the offer beam matches.
Both reads at every unchanged early STATUS slot also intersect.
The table gives raw LEN brackets relative to the offer and the
common low-16 projection window across both boots. The projection
uses the complete DACRATE bracket, the measured divider rate and
two ticks of allowance. The earliest nonzero sample selects the
wrap period displayed on the DACRATE-relative axis.

| Parameter | Actual BITRATE from DACRATE | Projected origin from DACRATE | LEN−24 from offer | LEN−32 from offer |
| --- | ---: | ---: | ---: | ---: |
| 09 | −385…−379 | −1.73…+11.25 | 2179…2210 | 5105…5136 |
| 0A | +81…+86 | +83.44…+83.96 | 2248…2296 | 5191…5223 |
| 0B | +387…+391 | +390.24…+393.39 | 2558…2591 | 5486…5533 |
| 0C | −383…−379 | −0.04…+4.86 | 2179…2210 | 5105…5136 |
| 0D | −385…−379 | +1.17…+11.77 | 1851…1899 | 3811…3843 |
| 0E | +385…+390 | +392.44…+399.19 | 1282…1313 | 3227…3258 |

Projecting directly from the actual BITRATE bracket gives
+0.44…+0.96, +1.24…+4.39 and +4.44…+11.19 Count in the
three delayed arms. The shifted first read moves from +6…+20
to +34…+47 Count. Both LEN brackets overlap between that arm
and the unshifted preset. The first observed bit-19 edge is
+153…+316 Count across the preset and +80 arms, and +572…+635
across both +384 arms. The later read schedule bounds those
edges.

Within each boot's matched pair, LEN−24 moves +39…+117 Count
for the +80 write, +348…+412 for +384 at rate 1520, and
−617…−538 for +384 at rate 1008. The shorter period changes
the phase at the fixed offer. Both delayed rates move the
projected divider origin later.

The final scored +80 confirmation passed its ROM checks and
retained the pre-write zeros. Its first running pairs project
+81.07…+95.87 Count from DACRATE. Two of its 256 dense samples
produce an empty common origin interval with the fixed two-tick
allowance. The raw STATUS words are `0x01180306` at +2582…+2596
and `0x011005DE` at +3763…+3776. The table reports the two
calibration boots. The confirmation retains all samples and
keeps the fine projection outside the ROM verdict.

The shift of both countdown readback and stereo LEN timing
requires an explanation that includes divider readback as well
as sample delivery. STATUS and LEN can establish that external
behavior. The internal state before the write and its exact
acceptance clock remain unresolved.

The pinned ares and Mupen integration candidates both complete
the scored preset control. Both set the write-order failure
for +80 at rate 1520 and +384 at rate 1008. Their low counters
already advance in the reads before BITRATE. The selected
sealed reference runs additionally expose a settled counter
failure.

The qualification archive is indexed by scope ROM SHA-256
`f32d98d08ef15d548b758f905f77ff57b125dffcbaa157147f1e57e4e1a4a7ee`.
It retains the six scope cartridges, exact ELFs, both raw cold
packets per selector, the signed comparison, and the final ROM
with the write-order verdict. The addressed handoff SHA-256 is
`f77451d086570744dcbad1c8ff4a68d46eb2339a393ce49a9b9d6a0825c8eff1`.

[Fixture and decoder](../ai.md#bitrate-write-order-at-first-dacrate-programming)

## CPU exception after an idle AI_LEN store

AIE1 (#422) checks CPU delivery separately from the raw MI.AI
admission witness. The N64 uses 256-byte silent descriptors at
DACRATE 1520 and BITRATE 15, with scanout stopped. Two reciprocal
orders run five Count-read slots with unmasked empty, masked
empty, and unmasked queued offers. The queued arm acknowledges
the first admission while its descriptor stays active.

The warmed AI_LEN store is at `0x801A8880`. The Count read
occupies slot 1 through 5. On both calibration boots all 20
unmasked idle interrupts restart at slot 21 or 22
(`0x801A88D4` or `0x801A88D8`), after every tested Count read.
Cause reports IP2 with BD clear. The vector delay-slot Count
is +14…+15, the raw MI read is bracketed at +23…+30, and the
first resumed Count is +51…+52 relative to the pre-store Count.
Entry to resumed instruction is 37 Count with this handler.

The successor stamp across all treatments takes 1 Count at
zero NOPs, 1–2 at one NOP, 2 at two NOPs, 2–3 at three and
3 at four. The enabled-minus-control contrasts are within one
Count in both orders. The masked idle arm retains raw MI.AI.
The queued arm retains BUSY and FULL without AI pending inside
the runway. Neither control enters the handler. The unmasked
handler witnesses and clears MI.AI, samples Count at the first
resumed instruction, and replays the saved EPC.

The ROM checks FIFO, IRQ, Cause and resume guards before scoring
the opening Count, restart slot, vector entry, handler span
and paired timing. Report values use CPU clocks. The Count
checks use two clocks per tick, while each straight-line EPC
slot represents one issue clock of the warmed runway. Raw Count
timestamps and EPC remain independent in the packet.

On the pinned ares integration every first idle interrupt
restarts at slot 1, with the Count successor still unexecuted.
Its entry is +2 Count on the calibration image and the measured
successor includes the handler. The pinned Mupen integration
asserts raw MI.AI without taking an exception in the measured
runway. Its Count successor stays within the physical control
range. These are synthetic instruction boundaries and provide
no precise timestamp of the AI_LEN bus acceptance.

The calibration cartridge SHA-256 is
`23a7838ac7a476cfaaea23f7982ad52c26d8bf0d6c0cb6d3a79cf0f4c547ec76`.
The archive is indexed by the scored cold scope SHA-256
`570d4650770b003d8e5de7230d9dd7e4620866471345232fb92556e783b7116c`.
Both scored cold runs repeat the EPC and Count windows and pass all
30 visits. Cold Default and warm ALL on the rebased cartridge
`6e8aaeb454687df0a30af9cec12b075d77f1034f97f2ad7de0b563a1fbe8c1ba`
pass all 1,407 rows with 257 expected skips per suite and no
unexpected results. The `500 422 501` reordered check passes
after switching from the SI overlay. A targeted run from SI takes
142.529 ms from the USB command through the test end, including the
overlay load and cleanup. The retained guest interval is 111.100 ms.
Its entry-to-resume span is 37–38 Count. EPC spans slots 21–22
and vector entry spans +14…+15 Count. The qualification record retains
the full transcripts and both identical USB copies of the targeted
packet.

The addressed handoff SHA-256 is
`e3f6f2aa183eb8c2d5701634f99677278c3554679554a9edf786b3802d493db2`.

[Fixture and decoder](../ai.md#cpu-delivery-after-ai_len)

## AI admission, pending and acknowledgement

AIP1 (#423) keeps AIE1's warmed offer at `0x801A8880` and
the same exception runway. Both silent buffers are 256 bytes at
physical `0x20A040` and `0x20C040`. The N64 has stopped scanout,
an idle predecessor or an acknowledged active descriptor, and
DACRATE 1520 with BITRATE 15. The only possible CPU interrupt
source under observation is MI.AI.

Two independent NTSC direct-SummerCart64 surveys on ROM
`1dd75bd5c6bf2d40ef0ecc7aae4fdcef93fe15d6feacf36f54460f7d884405d1`
set the score windows. In the two surveys, a foreground ACK
before the exception cleared raw MI.AI without canceling
delivery. The early runs keep the original results from a
preliminary guard that required the raw latch to remain set
at handler entry. The scored fixture accepts that pending
delivery and checks the early and late handler witnesses.

The scored ROM is
`731de7d0046e5b620bafb9b554552968809b73f2c43fdaf86ef9765fafee2ff3`.
All 698 reciprocal visits pass on both cold boots. Every tap
retains its opening and closing Count and the full value.
The main findings are:

| Control | Last-clear / first-set Cause tap slots | CPU exception entry, Count |
| --- | --- | ---: |
| Idle AI_LEN admission | 20–21 / 21–22 | +14…+15 |
| Already-pending MI.AI unmasked with MI_MASK | 11–12 / 12–13 | +9…+10 |

Slot 1 is the first instruction after the store. The raw MI.AI
and AI_STATUS reads at slot 1 already publish the enabled
admission in both boots. Their longer Count apertures close at +12…+13 Count for MI and +17…+18 for AI_STATUS.
The MI aperture overlaps the AI_LEN Cause edge at +10…+13 Count.
The already-pending unmask edge spans +5…+9 Count. The result brackets visibility
to the guest and leaves exact AI_LEN acceptance and any
ordering effect of MMIO reads unresolved.

Across matched visits, admission enters the CPU vector 4–6 Count
later than unmasking an already-pending latch. The handler
resumes 37–38 Count after entry in both controls. All foreground ACKs at gaps 0, 4, 8, 12 and 16
leave a CPU exception with raw MI.AI clear by the handler read.
At gaps 24, 28 and 32, the handler sees the latch still set.
The gap-20 scout visits saw both latch values, so this gap
remains an observation. A separate ACK of an already
observed pending Cause clears within 12–13 Count of
the pre-ACK stamp. The MI-masked and queued quiet controls
have no pending Cause before that ACK.

A warm replay of unchanged main `d405da26`, using
`420 421 422 423`, recorded a positive sample at +12 and
the first clear sample at +17 Count. An independent aperture
survey reproduced the same endpoints. The former score used
the first clear sample as the transition time. The current
score checks the last-pending to first-clear bracket against
the original 11–14 Count window and independently requires the
four-to-five-Count sample interval. The masked and queued
quiet ACK checks retain their original bounds.

The revised full-sweep ROM
`a2bd6e1b3e2e80cd909213fe7c4681b17f66c8d3c65cf7c3209bf588d22737bd`
passes all 698 visits on a direct SummerCart64 cold boot. Its raw
packet SHA-256 is
`6cb0b33248c9195b6977a616fba020893907ea1b9c71a11a275f8fa0a6943e8e`.
The PDT1 archive retains the failing pre-change replay and the
independent bracket survey.

Both pinned emulator builds expose Cause.IP2 at the first
sample after AI_LEN. Ares takes the admission exception at
slot 1. Mupen misses it, and does take an exception when the
same worker unmasks an already-pending MI.AI. The native
receipts identify the exact core, firmware and loaded plugins.

The 32-visit Default subset keeps early and late Cause,
independent raw MI and AI_STATUS, masked and queued arms,
the pending MI unmask, and reciprocal early/late ACK controls.
Cold Default and warm ALL each passed all 1,408 rows with 257 expected
skips and no unexpected results. The `500 423 501` replay passed. A
targeted run after the SI overlay took 143.184 ms from command through
test end, with 108.895 ms in the guest fixture. #422 passed in both
full batches on the same ROM. The exact cartridges, ELF and reports
are archived under the scored cold ROM hash.
The full measured sweep takes 2.470 seconds per boot
from entry through cleanup.

A later cold Default captured a masked zero-gap MI read taking
54 Count against the existing 11–14 Count band. The tap value,
FIFO state and cleanup ACK still matched. AIP1 now uses AIE1's
refresh observer with the offer and all tap positions held fixed.
The repaired compact and full scopes placed the offer at 519–520
Count after the sampled rising BANK edge and passed the existing
bands. Version 2 records the refresh witnesses per visit.

[Fixture and decoder](../ai.md#ai-admission-causeip2-and-acknowledgement)


## Opening LEN and the first two refill beats

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
216/216 visits of #1402 parameter 2. The scoped ROM SHA-256 is
`6b514c8064bd032160cfa8e1f1f07773620a5c6fb154750998da47a312f2d8f0`.
Every LEN visit returned the full offered length on its first read,
which closed at +15…+17 Count. The separate STATUS and raw MI visits
saw BUSY by +18 and MI.AI by +13. All descriptors drained with the
recorded ACK and silent PCM guards intact.

The two realized offers span +65,538…+65,561 and +66,306…+66,329
Count from their retrace brackets. The pre-offer VI_CURRENT reads
return 44 and 46 respectively. The table encloses observed
last-negative and first-positive cuts in the 0, 12 and 24 Count
bursts, in Count relative to the LEN store.

| Offered bytes | Earlier LEN − 8 | Earlier LEN − 16 | Later LEN − 8 | Later LEN − 16 |
| ---: | ---: | ---: | ---: | ---: |
| 16 | +29…+70 | +41…+76 | 0…+39 | +19…+51 |
| 128 | +27…+69 | +39…+77 | 0…+39 | +19…+51 |
| 2,112 | +27…+68 | +39…+76 | 0…+39 | +19…+51 |

Every one of those early bursts at the later launch includes an
intermediate length of offer minus eight. The separate DAC counter
projection uses the AIS2 1,522-tick period and the measured pre-offer
Count bracket. Eleven same-size, same-burst comparisons have
overlapping projected offer counters across the two launch ages.
In six, the later launch's first decrement bracket is entirely
earlier. Their paired signed upper bounds range from −10 to −8 Count.

Pinned ares and Mupen both finish 216 visits. At all 216 matched
LEN openings across both console boots, ares returns 16 bytes less
than hardware and Mupen returns eight less on the first read.
Ares sees BUSY on 32/48 first STATUS reads and Mupen on 48/48.
Both see raw MI.AI on all 60 first MI reads. The raw STATUS, MI
and LEN visits remain separate in the archive
indexed by integrated ROM SHA-256
`9db6feba2185e63460de306d5ca8b49132d9cce01f0dd4fddd9837f162d2859c`.

## Idle refill across a scanline

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
88/88 visits of #1402 parameter 3. The AIF2 mailbox ROM is
`22eae6d8a9d13c0ffbb1e9dc3d632a221034e50cdad6290937f12534a5ad78a0`.
The 512-byte sampler matches AIF1 byte for byte and runs at
`801A8000`. The silent PCM source is `0020C000`.

Each immediate AI_LEN read returned 128 and closed +15…17 Count
from the opening LEN-store stamp. Separate anchor visits saw BUSY
by +17 and raw MI.AI by +12. The two boots both observed 120 before
112 in the early openings. All FIFO, PCM, drain and ACK guards passed.

Each interval below encloses the two boots' independently pooled
last-negative and first-positive cuts. The beam column shows the values
before the offer and after the burst. A zero lower bound means the
negative read supplies no later lower bound after the LEN-store bracket.

| Programmed age | Realized offer from retrace | Beam before/after | LEN − 8 | LEN − 16 |
| ---: | ---: | :---: | ---: | ---: |
| +65,536 | +65,538…65,561 | 44/46 | +42…61 | +54…73 |
| +65,664 | +65,666…65,689 | 46/46 | 0…+32 | +26…44 |
| +65,792 | +65,794…65,817 | 46/46 | 0…+33 | +27…44 |
| +65,920 | +65,922…65,945 | 46/46 | 0…+32 | +27…44 |
| +66,048 | +66,050…66,073 | 46/46 | 0…+32 | +26…44 |
| +66,176 | +66,178…66,201 | 46/46 | 0…+32 | +30…45 |
| +66,304 | +66,306…66,329 | 46/46 | 0…+33 | +27…45 |
| +68,515 | +68,517…68,540 | 46/48 | +41…61 | +53…73 |
| +69,283 | +69,285…69,308 | 48/48 | 0…+33 | +27…45 |

The first decrement moves earlier by at least 10 Count at the first
128-Count step and by at least 8 Count at the corresponding adjacent
scanline comparison. The line 42/44 reference period is bracketed within
2,936…3,022 Count. The slow opening recurs one programmed scanline later.
In both boots, the reciprocal +12 burst at ages +66,048 and +68,515
has intersecting projected DAC counters but a later first decrement
at +68,515, by +9…66 Count. The archive retains the projection and the
actual DAC bracket separately.

Pinned ares and Mupen both finish all 88 visits. Across both console
boots, all 144 paired LEN profiles overlap at the opening and first
read brackets. Ares immediately reads 112 and Mupen reads 120 instead
of the hardware's 128. The raw BUSY and MI.AI records remain separate.
The reference lock SHA-256 is
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`.

The same-build cold AIF1 holdout passed 216/216 visits. For 128 bytes
its early pooled edges were +43…54 and +55…66 Count. Its late
edges were 0…+33 and +27…45.

## Opening AI request versus a CPU RAM load

Two direct SummerCart64 NTSC Expansion Pak boots pass all 1,492 AOC1
visits per boot, one for each #1402 opening order. The CPU windows
repeat at the +384 and +1,024 Count rising-BANK launch leads. The table
shows selected CPU-only rows from those boots. The dependent LW bracket
is in Count. The gap is the programmed number of instruction slots
after the LEN-store closing stamp.

| Gap | Load opening from store close (Count) | Same bank, 128 bytes | Other bank, 128 bytes | Zero-byte controls |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 0–1 | 19–20 | 19–20 | 19–20 |
| 6 | 3–4 | 17–18 | 17–18 | 17–18 |
| 8 | 4–5 | 34–35 | 30–31 | 17–18 |
| 16 | 8–9 | 30–31 | 26–27 | 17–18 |
| 36 | 18–19 | 21–22 | 17–18 | 17–18 |
| 40 | 20–21 | 30–31 | 26–27 | 17–18 |
| 56 | 28–29 | 22–23 | 18–19 | 17–18 |
| 128 | 64–65 | 21–22 | 17–18 | 17–18 |

The other-bank control sees both stalls. The same-bank load has a
further cost that survives between them and after the second stall.
The zero-byte writes preserve the fast open-row witnesses. These
comparisons show AI-related interference by the 4–5 Count opening.
Timing begins at the CPU's store stamp and says nothing precise about
the instant or priority of an AI bus grant.

With no CPU load, the two independently sampled LEN cuts pool to
8–29 Count for `128→120` and 26–42 Count for `120→112`. With the
earliest CPU load in either bank, the first LEN sample already sees
120, by +41–42 Count. The second decrement brackets land at 32–48
Count. The second brackets shift with the load, but they overlap the
AI-only apertures. These reads leave the effect of the CPU load on
the AI return time unresolved.

Sealed Ares `84c21368` and the rebuilt staged prototype `5186665a`
both keep the CPU at 17–18 Count at gap 8. At gap 40 the sealed build
takes 23 Count in both banks, and the staged build takes 17–18 Count.
Both stay at 17–18 Count in both banks after the stalls and put the
uncontended second LEN cut at 36–51 Count. Both fail the AOC1 guest
grade. The staged source rebuild has a different executable hash from
the archived prototype and reproduces its earlier AIF2 raw packet
byte for byte. The sealed executable also reproduces the
pinned AIF2 raw packet.

| Parameter | Raw packet SHA-256 |
| ---: | --- |
| 6 | `51fd3f740ba3ca9d27f950fd07b5063336a00859cd8ac7bcebbda5a353edaaa2` |
| 7 | `0560c69dd42c58171420a7044f7b95b90f718041054dcd5706b57fab8251e428` |

The existing AIF1 and AIF2 holdouts pass all 216 and 88 visits
respectively. The unparameterized #1402 row passes a warm USB dispatch
in 977.718 ms.

The ROMs, packets, timing comparisons and build receipts are archived
under `Accu64Validation/runs/184b6dfad5fb924067fffeea012a3482e3cbea170e5543a61a2edaaff4a601fe/`.
[Fixture and commands](../ai.md#opening-ai-request-versus-a-cpu-ram-load)

## LEN phase after a drained FIFO restarts

Two independent cold direct SummerCart64 boots on an NTSC Expansion
Pak console passed all 20 ART1 train visits and eight idle divider
controls per boot. The scoped #1402 parameter 5 ROM SHA-256 is
`ef69e2df958b47f54565ca50e46c51f9e5b8473c8f4fbb3c753b94c52888843a`.
The fixed sampler runs at `0x801A8000`. Both grouping arms play from
the same physical PCM range, `0x20C100–0x213F7F`. The first offer has
beam 46 throughout. Its actual Count bracket starts 38–41 Count
after the programmed retrace-relative gate and closes 80–83 Count
after it, including uncertainty in the retrace edge.

These are enclosing intervals from the restart offer, in CP0 Count.
Individual console LEN brackets are 28–30 Count wide.

| Cumulative LEN progress in bytes | 15 offers | Eight grouped offers |
| ---: | ---: | ---: |
| 32 | 4,576–5,821 | 4,436–5,898 |
| 1,920 | 696,309–697,555 | 696,172–697,621 |
| 15,168 | 5,550,120–5,551,351 | 5,549,978–5,551,440 |
| 29,952 | 10,966,674–10,967,919 | 10,966,536–10,967,997 |

The first timed LEN read always returns the full offer. The 32-byte
edge moves by more than 1,400 Count across visits. Relative to the
pre-offer STATUS countdown, its phase falls in +201…+267 Count modulo
one divider wrap. This supports a running divider through restart.
Every grouped-minus-separate interval measured from that early edge
contains zero. At the late 328-to-320 cut those intervals lie inside
−80…+90 Count. The late edge is +24…+139 Count from the nominal
rate projection based on the first edge. The scope resolves no
grouping-dependent phase reset across the extra promotions.

At both rewrite gates, all eight same-value DACRATE writes across
the two boots cover zero projected shift, with intervals contained
in −14…+13 Count. All eight sham intervals cover zero as well.
The measurement is modulo the observed divider period.

Both sealed reference engines complete all 20 trains on the same
ROM. Their first reads are 16 bytes below the offer in ares and
eight below it in Mupen. The raw STATUS countdown is constant
in both replays. In the 40 comparisons matched on realized offer
bracket and beam, ares minus console at the late cut is
−584…+1,191 Count and Mupen minus console is +2,817…+4,296.
Anchoring to the early edge reduces those late signed intervals to
−176…+6 and −158…+21 Count, respectively. The signed comparisons
retain the individual visits and their raw divider state.

| Raw packet | SHA-256 |
| --- | --- |
| SC64 A | `f4dca40f8c462eea902fd92caab17ad9369433b01c48c95f96fd1ff6a7ca5109` |
| SC64 B | `bca1c88e10650def93be9fea06048b57b82ebb10d827b33de4c317d254b8506e` |
| Sealed ares | `0c55d53df3e262d83fdbdd6a88dee4858458ff497ccd0101675daf454e079956` |
| Sealed Mupen | `38ca05f80589304c6471422a99a52e3cc52492e9cbcb53528b345a4a628e9bd5` |

The archive is indexed by scoped ROM SHA-256. It retains the exact ELF,
reference lock `90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
and handoff revision
`8b8eb4f65122089a667a70329eae15478af88371744a9f3f1e7fc8f46d348335`.

## First FIFO promotion during paced graphics

Two independent cold direct SummerCart64 boots on an original NTSC N64
with an Expansion Pak each passed all 12 visits of #1402 parameter 1.
The mailbox ROM is
`7294d9e8a233bc79ccd00e86ab627af76b700aa84e161d5c0709ad941085382a`.
The two PCM offer apertures intersect for all six pairs per boot.
Their observed ages span 65,538…65,562 and 69,634…69,658 Count from
the preceding retrace, with VI_CURRENT pairs of 46/48.
Each active visit sees the SP executing and the RDP servicing the list
on both sides of its promotion sample. The parked visits preserve the
untouched surface and all PCM, rendering, drain and ACK guards pass.

| Observer | SC64 A, first visit | SC64 A, reciprocal | SC64 B, first visit | SC64 B, reciprocal |
| --- | ---: | ---: | ---: | ---: |
| AI_LEN | +611…+683 | −692…−620 | +612…+683 | −679…−610 |
| AI_STATUS FULL clear | +619…+689 | +797…+870 | +601…+671 | +770…+845 |
| Raw MI.AI | −853…−809 | +793…+838 | −853…−808 | +800…+843 |

The table gives the bracketed active-minus-idle edge differences in
CP0 Count from the first LEN offer. Individual visit bounds and absolute
Count stamps are in the raw packets. The different observers ran in
separate visits. The LEN observer sees 8 bytes at the last nonzero old
sample and 2,176 bytes at the first new sample. The later STATUS/LEN/STATUS sample with MI.AI still pending
lands at +832,052…832,153 Count and reports signed paired LEN differences
of −8, 0, +8 bytes. These measurements retain the between-visit variation
in the edge timing and a later residue that differs by at most one beat.

Both pinned emulator stacks complete 12 visits with the same descriptors
and final data checks. With ares, SP and DPC satisfy the live guards.
Its active-minus-idle LEN edge spans −831…−625 Count and raw
MI.AI spans −691…+659.
On Mupen, the RDP list has drained before polling and the SP has
halted by the post-edge sample. All six active visits flag the overlap
guard. The Mupen guest records its raw MI.AI at 773,782…773,798 Count
from the first LEN offer,
with a first-new LEN of 2,168 bytes.
The emulator receipts identify the exact executable and loaded components
under reference lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`.

| Raw packet | SHA-256 |
| --- | --- |
| SC64 A | `2d8780f9535535adf855850835501039d071b7f60d69ee1667aed7207d818b4e` |
| SC64 B | `d23c46ba9ca98fd38f727b4335d81b0f85b9fcaab5b0548543cb8e3689a270d0` |
| ares | `70c09f390a1648dbdb6a37faaeacf35c3d3b1ff45c353b11d001afb42ade6adc` |
| Mupen | `c5d145bff8ed01c7bd8ad0c2230ebb559c0eb306e9f49521fd76dadf07053a94` |
| SC64 quiet AFP1 holdout | `573d883aae532730f0819a5894b6df1973cb6c1805a92b38af61ea3c047af076` |

The original AFP1 mailbox selection also passes the quiet FIFO phase
decoder on direct SC64. The qualification archive is indexed by the
integrated ROM SHA-256
`f739edcc304118b77c71a65bb5916290018c8f11277dac58ec60ec237a887629`.
The archived handoff revision is
`6dcb42ce53db1fac8f39d14161c3446a10ed5bc6b9b47daa2b9181680d02694a`.
[Scope and decoder](../ai.md#first-fifo-promotion-during-paced-graphics)

## CPU timing of AI register reads

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`5450a8925be46bf644575ddfc0a90c01627d5aefa6d908dd26a433833b7797c7`
built with libdragon `e356bf3f56f7`. Both passed all 576
instruction and readback trials per boot plus device, PCM guard,
drain and ACK checks. Active sweeps captured a 24–32 byte LEN
decrement. VI format and CPU interrupt delivery stayed disabled
for each measured sweep. [Fixture and decoder](../ai.md#cpu-timing-of-ai-register-reads)

Values are CP0 Count ticks to the first stamp after the producer.
The signed columns subtract the ALU from the corresponding read
within a trial. Each boot and state contributes 64 paired samples.

| Engine and AI state | ALU | AI_LEN | AI_STATUS | AI_LEN minus ALU | AI_STATUS minus ALU |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 disabled-empty | 1 | 11–12 | 11–12 | +10 to +11 | +10 to +11 |
| N64 enabled-empty | 1 | 11–14 | 11–12 | +10 to +13 | +10 to +11 |
| N64 enabled-active | 1 | 11–12 | 11–12 | +10 to +11 | +10 to +11 |
| ares, all three | 1 | 11 | 11 | +10 | +10 |
| Mupen64Plus v28, all three | 1 | 1 | 1 | +0 | +0 |

One of 128 enabled-empty AI_LEN reads took 14 Count. All
others took 11–12 Count. The dependent-consumer stamp added
one Count in every arm on both boots and both emulators.

Selected ares `61d2149d` and Mupen64Plus `6a72aebb` both pass
the device and instruction checks. ares passes the per-visit
median timing check at the low edge of the physical band.
Mupen64Plus misses the paired +10 to +11 Count band for both
registers in all states.

The separate qualified RI/VI matrix ROM
`f38331a5344e43b105be409c7a4870bbd1dda40d9b0039dee02c6233836be7e6`
provides an archived cross-check. Before branch demand, 394 of
416 N64 enabled-empty AI_LEN brackets took 11–12 Count.
Twenty-one took 13 and one took 14. All 96 enabled-active
brackets took 11–12 Count. Selected ares took 11 and selected
Mupen64Plus took 1 in every pre-demand bracket. The archived
extraction uses the Count stamps surrounding the AI_LEN load
before the branch, separately from the branch refill interval.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `b431f8b5f12e742f3b8fb8b475f1ee5d58dc83d3f3724cf1554b8ef3e7b384bc` |
| N64 B | `f12f833355ec15a868c356bfa9230f37ab489d2dcf6c2feb1d1d21efc97070d0` |
| ares | `1ebb5ac3b3abd926d5fa391b3e5374b15454eaec5b28376a693c63c296dc0972` |
| Mupen64Plus | `f4db5833f9e1b5d4366f36104dba96e8cb51c6b87a5aed93af5e827e46eb5624` |

The validation archive is indexed by the standalone ROM SHA-256.
It includes the extraction from the earlier cartridge.

## AI DMA continuity with CPU interrupts masked

ID 420 passed all 24 trials from two independent cold NTSC N64
boots and their targeted reruns. The boots used an Expansion Pak,
EverDrive-64 X7, and four neutral controllers. OBS was unavailable.
USB reports and wire captures were retained. Both 715-row batches
had 280 exact matches, 265 observations, 145 timings in range,
one expected BREAK, the known X7 #139 difference, and 23 planned
skips. All 714 earlier outcomes matched. The expected BREAK moved
from `0x800142B0` to `0x80014FE4` with the code layout. The
archived ELF disassembly verifies both locations.
[Fixture and controls](../ai.md#dma-continuity-with-cpu-interrupt-delivery-masked)

The scored ROM SHA-256 is
`29214bb66b5a249dac1fe2754d46397f0e7f484f6f0e15ea3c3c5682206458fa`,
built from `4463b67` with libdragon `e356bf3f56f7`.

Each arm offered 1,024 and 1,536 aligned bytes at DACRATE 1520.
Only AI was enabled in MI, and CPU Status.IE remained clear.
Both descriptors were present at admission and the initial raw
bit cleared on the first ACK. FULL cleared and the second
descriptor was advancing at the +540,000 cutoff. After promotion,
raw MI.AI remained pending through DMA drain and cleared on the
final ACK. The CPU-work arm kept the same endpoints and ran
cached arithmetic across the +260,000 to +540,000 gap. The
rollover arm crossed Count zero during that gap with the same
FIFO transition.

| Checkpoint (Count) | Observed AI_LEN (bytes) | Signed from nominal (bytes) | CPU minus quiet (bytes) | Rollover minus quiet (bytes) |
| ---: | ---: | ---: | ---: | ---: |
| +20,000 | 952 to 960 | −16 to −8 | −8 to +8 | −8 to +8 |
| +140,000 | 624 to 632 | −16 to −8 | −8 to +8 | −8 to +8 |
| +260,000 | 296 to 304 | −16 to −8 | 0 to +8 | −8 to +8 |
| +540,000 | 1,072 | −16 | 0 | 0 |
| +720,000 | 576 to 584 | −16 to −8 | 0 to +8 | −8 to +8 |
| +880,000 | 144 | −16 | 0 | 0 |
| +1,060,000 | 0 | 0 | 0 | 0 |

The sampling aperture was 41 to 43 Count. The initial LEN was
1,008 to 1,016 bytes. CPU-work trials performed 497,344 to 497,472
dependent additions in the gap. The first post-wrap sampling
aperture opened 15,720 to 15,721 Count after zero.

The gate permits a 48-byte difference from the nominal sample
clock for active checkpoints. The signed values above retain the
physical spread separately. Both locked emulators, Mupen v27 and
ares v20, passed all six arms on the exact ROM. The native packets
and component identities are retained.

An initial calibration boot rejected a conflicting MI command
at setup. The next two cold boots had the correct mask and passed
the progression and drain checks. Their first LEN read could
already be 1,008 bytes, so the final fixture accepts up to two
eight-byte beats of early progress. The calibration ROMs and
captures are retained separately from the final scored trials.
IDs 418 and 419 remain in the optional diagnostic build.
All eight combinations of the three diagnostic build flags fit
the original RAM budget.

Exact ROM, wire captures, native packets, and signed brackets
are indexed under
`Accu64Validation/runs/29214bb66b5a249dac1fe2754d46397f0e7f484f6f0e15ea3c3c5682206458fa/`.
The earlier-outcome baseline is
`Accu64Validation/runs/32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0/boot-a/console.txt`.

## Quiet refill AI startup

On the exact previously qualified #798/#799 ROM
`acdc7ed897f98b27ad71e03f667e837fab5fdbb013fabf385e8ee82fe354a5f6`,
three physical X7 boots reported AI_LEN `00000000` and
AI_STATUS `01180000` at application entry. Both AI FIFO flags
and MI.AI were clear. #380 reached its already-idle path without
enabling AI. #799 completed all 128 timing samples. The console
observations begin at the application handoff. Earlier writes
are visible in the native observer and exercised separately in
the authored #419 sequence.

A passive AI MMIO log with selected ares v20 machine objects
reproduced the full 4,132,480-byte result export exactly,
SHA-256 `48760f7a445f50c6e55ca9c7b5c483ef2daa4819575e2a94de2d450cd8e450cf`.
These are the logged states immediately after each write.
AI_CONTROL is write-only. DMA enable and FIFO occupancy in
the table come from the native device model.

| Native instruction | AI write | DMA enabled | FIFO entries | Raw MI pending |
| --- | --- | ---: | ---: | --- |
| PIF at `BFC00074` | DRAM_ADDR = 0 | 0 | 0 | `26` |
| PIF at `BFC0007C` | LEN = 0 | 0 | 1, zero bytes | `26` |
| Loader at `807FFA78` | STATUS = 0, ACK | 0 | 1, zero bytes | `20` |

MI.AI was already set during the PIF writes. The loader ACK
cleared it. Ares retained one disabled zero-byte descriptor
through #799. Both setup reads had AI_LEN `00000000`,
AI_STATUS `41100000` (BUSY set, FULL clear), raw MI pending
`00` and mask `02`. The outer page guard filters bit 3 when
LEN is zero and FULL is clear. The shared quiet guard rechecks
raw BUSY/FULL, so #798 completes and #799 reports setup bit 3
with zero samples.

The #418 diagnostic checks disabled zero-length admission
and the bounded drain before acknowledging the descriptor.
#419 adds the cold PIF address/length offer followed by the
loader-style ACK. It explicitly keeps DMA disabled and observes
the FIFO after ACK. The 512-byte control checks that ACK does
not retire occupied work.
[Diagnostic fixture](../ai.md#disabled-pif-zero-offer-and-later-ack)

The diagnostic ROM SHA-256 is
`6ae4402fc79e6fced94c9ceb3f9026aa8e25688b18cfa376d9fc847363e73384`,
source `17bb33e`. Two independent NTSC N64 cold boots with
Expansion Pak, X7 and four neutral controllers each completed
691 rows with only the known X7 #139 difference. Both #418
and #419 matched at boot and on targeted reruns. #799 completed
128 samples at boot and on both reruns. The standard and
diagnostic ROMs were verified over USB. OBS was unavailable
for a fresh optical capture.

| #419 arm | N64 BUSY/FULL before offer → before ACK → after ACK → settled | N64 AI_LEN before offer → after offer and through settle |
| --- | --- | --- |
| Zero, prompt ACK | `00 → 00 → 00 → 00` | `00000000 → 00000000` |
| Zero, delayed ACK | `00 → 00 → 00 → 00` | `00000000 → 00000000` |
| 512 bytes, ACK | `00 → 10 → 10 → 10` | `00000000 → 00000200` |

MI.AI followed `0 → 1 → 0 → 0` in all physical arms.
The prompt pre-ACK sample was at 132–138 Count. The delayed
pre-ACK sample was at 5,685,256 Count in all four runs. Both
are measured from immediately before the offer. They are
observations.
The standard witness ROM
`18ff3376af1cc27e0558e5ca3f7aeed691d24f46156ddc116213ed4e6280265c`
also passed the full 689-row batch with the known X7 #139
difference and completed #799 on targeted rerun.

On the diagnostic ROM, selected ares v20 passed #418 and
scored `0x0210` on #419. Both disabled zero offers stayed BUSY
through the settled sample, while MI.AI, FULL and LEN matched.
Selected Mupen v27 scored `0x2042`. Its zero offers lacked MI.AI
and its disabled occupied LEN advanced from `01F8` to `01F0`.
Both engines had zero #799 samples. Ares reported the inherited
AI setup rejection, and Mupen reported `RI_EDGE_TIMEOUT`.

An isolated native experiment on the original ROM retired
only the sole zero-byte descriptor at the PIF LEN write.
It preserved MI.AI and the subsequent ACK. The #799 result
moved from AI setup bit 3 to `RI_EDGE_TIMEOUT` at 9,391 Count
against a 9,375-Count limit, with zero refill samples. The
hardware result supports correcting disabled zero-length
admission in ares and retaining the shared quiet guard.
Accu64 keeps the optional guarded drain for #380. No emulator
build or refill timing threshold changed.

| Capture | USB wire SHA-256 |
| --- | --- |
| Diagnostic boot C | `6bd332fd68b6413250106a2c47d0fd4cb5e40558848056b52aa0c9f52d71e0ae` |
| Diagnostic boot D | `6bd0579a664e57590db86507a9d0fbb67c2c74cc3e963f0b643473122d78eff1` |
| Standard boot | `34bf72bb06aa7be831a4212f6d2231dcede8c0d4ca06f8b6a8d589b850b8fe9c` |

The exact ROMs, captured packets, host observer attestation
and verifier are archived by the #419 diagnostic ROM SHA-256.

## AI setup for the retrace deadline

The standard #380 ROM built from `759ec98` with the pinned SDK
has SHA-256 `08248852cff94214884e8908c2c5554fbc3e70225e32666a686a929055f05e14`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed #380 in the 612-row startup batch
and on targeted reruns. Both raw AI_STATUS samples at the #380
gate were idle with AI_LEN zero. The gate performed no drain on
those runs. All 3 corrected optical packets matched
their USB generations. Boot 2 had a USB-verified result and its
summary image yielded no optical grid. The standard ROM retains
the calibrated paced-scanout and DMA buffer addresses. [Setup procedure](../ai.md#disabled-descriptor-setup-for-380)

The separate ID 418 diagnostic ROM SHA-256 is
`405c620330e745ae68056ab062f95851c6521c0add2d69aaf048e3c3a6b617b3`.
Its cold and targeted runs both verified the clean control,
disabled raw LEN writes 0 and 7, and a disabled 512-byte buffer.
The N64 posted MI.AI for both zero writes and already reported
BUSY/FULL clear at the first sample. With no bytes left to play,
the diagnostic exercised the shared bounded enable/drain/disable
and retained the pending MI.AI. The nonzero control stayed BUSY
with LEN `00000200` and its interrupt pending through the gate.
Fixture cleanup drained that private buffer afterward.

| Diagnostic arm | BUSY/FULL at first sample | AI_LEN at first sample | Gate outcome | Empty drain Count |
| --- | --- | --- | --- | ---: |
| Clean | `00` | `00000000` | Idle | — |
| Raw LEN 0 | `00` | `00000000` | Idle, drain exercised | 47,177–47,241 |
| Raw LEN 7 | `00` | `00000000` | Idle, drain exercised | 47,098–47,102 |
| 512-byte descriptor | `10` | `00000200` | Occupied and preserved | — |

The diagnostic build moves the paced-scanout buffers and is used
for the setup controls. The standard ROM qualifies the VI/DP
ordering. The qualified #380 receive-order measurements remain
the hardware reference for those schedules.

The original selected ares v17 guard receipt for the earlier
`4f76afe4…` qualifying ROM observed SP_STATUS `00000001`,
AI_LEN `00000000` and AI_STATUS `41100000` with the CPU guard
returning skip 1. Raw status identifies BUSY with FULL clear.
The host reported DMA enable clear. The N64 diagnostic
witnesses a cleared BUSY by its CPU sample and exercises the bounded
empty drain. The older ares BUSY-zero state is a startup observation.
`accu64-380-ares-v17-guard-01.json` SHA-256
`08ebcf0fad310bbbf65b60fbaddf2b11a9898d326b075d0d67d1ec98f780cf79`.

After console validation, the same standard ROM on pinned ares v17
recorded SP_STATUS `00000001`, AI_STATUS
`41100000` / `41100000` around AI_LEN
`00000000`. Gate disposition 3, #380 result
`DIFFERENT 00003001`. The passive host
reader exported 12 title-style receive traces, with second tokens
3, 3, 3 in the two-long arm.
The old AI guard no longer hides the VI queue behavior. The two
single-long arms drop token 2 on ares and keep it on N64. The
combined result also flags the original active-prior early arm.

| Title work, passes before/after | N64 raw VI minus consume, Count | ares raw VI minus consume, Count | ares minus N64, Count |
| --- | ---: | ---: | ---: |
| 2/2 | +40,338 to +41,365 | +34,184 to +35,192 | -7,181 to -5,146 |
| 10/2 | +16,949 to +18,124 | -3,368 to -326 | -21,492 to -17,275 |
| 2/10 | +16,437 to +18,031 | -3,345 to -325 | -21,376 to -16,762 |
| 10/10 | -8,017 to -5,562 | -40,127 to -36,680 | -34,565 to -28,663 |

- ares result packet SHA-256 `80be43045856c3a025237057934e8cd810fda5c2df34ecd468d47ab7d59c98af`.
- ares setup and title trace SHA-256 `3f56153bf87627af431a07fd53a42c750a4b95d8e55b1c45fc2e8bad234f5fe4`.
- Standard boot 1 USB wire SHA-256 `b98cae6ada84acfd5041fe96fb445344b34a1b7894f6244f7360a566f2297908`. Text SHA-256 `ce3482ffce58c8cbb390652607e894de8379fbb97baf86dd36dd78a6931078a7`.
- Standard boot 2 USB wire SHA-256 `2c4a0370da25a50ec1ce4d20bb92c799253d7426b4769598dc8f1a504714063d`. Text SHA-256 `f5f3a8e870f134e5d0ed2ebd6d27d643fb3585dd3d61d245750e1d569f776938`.
- Diagnostic USB wire SHA-256 `0b343427fbcf22bd0ac0e048cb3c327ae7cf98e59fd1fc1f198f42457dd774dc`. Text SHA-256 `9d315dcb2a0dd3c31c4e45ea1951dc8f71a7e524c54f305bc6a52565dbd7ad86`.

## Fixed audio dispatch across a graphics yield deadline

Test 382 was built from source revision `d8c8076` with the pinned
libdragon SDK. ROM SHA-256
`053fa206a864dedceab4856f06c94bfceb2650fa75e31b85f5d056a42f086238`.
An NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted the ROM
over volatile USB after 5.030 seconds powered off with four neutral
controllers. The 581-row batch had 207 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known X7
format difference at 139 was the only exception. Test 382 passed
the cold batch and targeted rerun. All three checked-in optical
packets matched USB generations 1, 1 and 2.

The table covers three repeats per arm from each of those two runs.
Absolute brackets are CP0 Count from launch. The signed column is
computed from the release and raw SP brackets within each trial.
[Standalone schedule](../rdp.md#fixed-request-graphics-preemption)

| Graphics work | Second request check | SET_SIG0 write | Second audio release | Raw final graphics SP | Audio release minus final SP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Short | 20,003–20,146 | — | 36,010–36,054 | 18,662–19,041 | +16,995 to +17,383 |
| Long | 20,064–20,212 | 20,136–20,197 | 36,009–36,021 | 46,638–46,721 | −10,712 to −10,619 |

The long arm's second graphics yield was visible at 30,937–31,022
Count. The short arm had already submitted its list when the CPU
checked the second request. DPC_STATUS was `0x060` or `0x068` with
both range-valid bits clear. In the long arm the cursor was still
at the empty range and STATUS was `0x0a8`. The independent END
acceptance brackets were 18,646–18,792 Count (short) and
46,646–46,751 (long). Raw MI.DP arrived at 287,143–287,407 and
314,920–315,084 Count respectively.

Pinned Mupen v23 on the exact ROM dispatched both audio tasks,
with its second release at 36,008–36,045 Count. The short arm's
signed interval was +22,453 to +22,538 Count. The long arm's CPU
read back SIG0 after writing it. Graphics reached its final PC
with SP_STATUS `0x2c3` and no second yield. The second audio release
followed final SP by +14,375 to +14,512 Count. Both arms failed the signed
timing check. The Castle Grounds observer separately showed the
second audio task dispatching on both selected emulators after
graphics final SP, while it preceded final graphics SP on N64.
The fixture uses original work and independently measured
acceptance windows.

Two integration builds with the unaligned overlap sampler passed
382 but reported about 303 kB at the first SI milestone in 1024
and failed its SP timing and progress checks. Aligning the overlap
sampler to a 32-byte instruction-cache line restored about 381 kB
and passed 1024 with its existing windows. The paced-list and DMA
buffer addresses also match the earlier qualified layout.

USB wire SHA-256 `cbb6b95c163d471d69bf4452f96b6f773637d35d35396362f9da5e040951a8e5`.
USB text SHA-256 `e53e28740c9775ea7edbdb3f0e9b6fbc389fe6e6603e7c9925f1b42f501250d1`.
Mupen RAM packet SHA-256
`a7b8a2804fac3229042025faf7235fe530a1a469cd8b83fcb0fafe556689e96b`.

## Idle AI_STATUS readback

Both independent SummerCart64 direct cold NTSC boots with an
Expansion Pak passed all 140 Count-bracketed AIS1 samples.
In the first visit on each boot, before programming the divider,
all entry reads were exactly `01180000`, with LEN and both FIFO
flags clear. This repeats case 128's cold application observation.

The table lists the observed upper 16 bits of AI_STATUS. Each
row pools both cold boots
and both visits. The packet retains both full STATUS words, LEN,
MI state and the Count brackets.

| Stable idle sample | Upper-word possibilities | Raw MI.AI |
| --- | --- | --- |
| Enabled empty, before disabling | `0310xxxx`, `0311xxxx`, `0318xxxx`, `0319xxxx` | Clear |
| After disabling or redundant ACK | `0110xxxx`, `0111xxxx`, `0118xxxx`, `0119xxxx` | Clear |
| Disabled zero-byte offer | `0110xxxx`, `0111xxxx`, `0118xxxx`, `0119xxxx` | Set |
| After the zero-byte ACK | `0110xxxx`, `0111xxxx`, `0118xxxx`, `0119xxxx` | Clear |
| Silent buffer drained, DMA still enabled | `0370xxxx`, `0371xxxx`, `03d1xxxx`, `03d8xxxx`, `03d9xxxx`, `03f0xxxx`, `03f1xxxx`, `03f8xxxx`, `03f9xxxx` | Set |
| After ACK, DMA still enabled | `0310xxxx`, `0311xxxx`, `0318xxxx`, `0319xxxx`, `0350xxxx`, `0351xxxx`, `0358xxxx`, `0359xxxx` | Clear |
| After disabling drained DMA | `0110xxxx`, `0111xxxx`, `0118xxxx`, `0119xxxx` | Clear |

The drain observation bracket closed before the first enabled
idle cut. One or more of bits 21–23 appeared in idle read
brackets from +7 to +4,248 Count relative to that close. Bit 22 also appeared
after ACK, at +4,463 to +5,515 Count relative to the same drain
sample. The last read of each post-ACK visit had all three bits
clear. The sequence measures their visibility while idle and
retains the sampled age. The ROM grades stable bits 20, 24 and 25
separately from the observed bit 19 variation and the FIFO/IRQ
checks. The per-aperture values of bit 16 and bits 21–23 remain
observations. Both older #419 hardware logs and the independent
#1401 read-clock packets contain the bit 19 variation.

The exact selected ares and Mupen captures under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`
complete all 140 samples and pass the FIFO checks. Ares returns
`01100000` disabled or `03100000` enabled and raises the zero
offer's raw IRQ. Mupen returns zero in stable idle and misses
the zero-offer IRQ. Both return bit 19 clear throughout. Replays
of the archived #1401 cartridge on the same lock reproduce the
empty readback difference.

The scoped ROM, two cold packets, pinned native replays and
legacy extraction are in
`Accu64Validation/runs/bece3d3d34c9b2251741192acb73c430a45ffac9bf243b7fe562c034f72dbfc4`.
[Fixture and decoder](../ai.md#idle-ai_status-readback)

## AAC1 AI successor address carry

The `00000004` scope of #1402 uses direct AI_ADDR and AI_LEN stores.
The same 4,096-byte silent predecessor ends at physical addresses
`0x20dff8`, `0x20e000` and `0x210000`. The two candidate successor
addresses are `0x214000` and `0x216000`. They hold independently
ramped 1 kHz and 2 kHz stereo markers. The scope begins and ends with
explicit plays of both addresses for comparison. The
[Nintendo AI reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osAiSetNextBuffer.html)
describes the SDK workaround for the middle exclusive end.

The direct NTSC SummerCart64 A and B boots of scoped ROM
`966feef76074f54532d4872800a23a2061cbc5a4117b6d9234f73cd138491eef`
both passed all 16 register and buffer-guard visits. The queued
successor offers start 4,242…4,256 Count after the previous offer
closes. The idle successor offers start 47,023…47,050 Count after
the first stable idle sample. The queued handoff reports LEN 4,096
and a fresh raw MI.AI. The idle handoff reports LEN zero before the
new offer. All trial IRQs acknowledge cleanly. The sealed Ares and
Mupen under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
also pass the register checks. Their packets contain register
observations.

**Physical PCM address coverage is pending.** The register results
leave the successor's physical source unresolved for all six
comparisons. Both audio-only Cam Link recordings contained only zero-valued PCM
and stalled before the explicit markers. A scout that opened the input before
power-on also recorded only silence. The first combined video/audio
attempt was rejected at 60 Hz. Sessions at the device-reported
480-line mode delivered no PCM, including after USB-only port
recovery. All five cold boots passed the guest register and guard
checks. The capture archive carries the
native packets, the cold USB packets, the audio attempts, and a
decoder that requires successful explicit markers before classifying
a successor address.

Cold Default and warm ALL each reported 1,318 rows with the same
verdicts as the qualified parent. The final ROM retains the qualified
loaded bytes apart from the displayed Git revision.

## AIE1 fixed refresh opening

During the VWT1 integration, warm ALL measured 78 CPU clocks from
#422 exception entry to resume against the 72–76 bound. The candidate
cold Default and both current-main batches passed. The failed packet
and the closest earlier passing control share EPC slot 21, entry
+14 Count and raw MI bracket +23…+29. The following pre-ERET stamp
is +51 on the failure and +48 on the passing control. The ACK and
second MI read fall in that interval. The original failure has 39 Count
from entry to resume. The matching control has 37.

AIE1 now waits for a rising RI bank edge after warming its worker and
vector, then opens at age 516–529 Count on the two physical cold boots.
Both boots pass all 30 visits and retain 37–38 Count from entry to resume.
All original offer, Count, vector and handler PCs remain fixed. The ROM
uses the original timing bounds. Independent diagnostic openings between
age 2841 and 3034 also give 37–38 Count. Those controls leave the original
delay localized after the first MI read without establishing its trigger.

The [VWT1 qualification](timing-state.md#vwt1-vi-posted-write-train-across-one-cached-load)
archive retains the initial warm failure, closest passing packet, exact
diagnostic and repaired ROMs, both cold captures and final landing run.

## AFR1 AI refill and a short SP contender

The scoped ROMs built from `cb723d85` passed 978 visits on each of two
independent direct SummerCart64 NTSC Expansion Pak cold boots. The order
reverses the placements and cuts. Selector 3 passed all 85 compact visits.
The unselected Default dispatch passed in 188.088 ms from the USB command
to the test-end marker. The compact guest packet measured 6,946,989 Count.
AQR1 #1434/0x3c, AIF1 #1402/0x2, and RHG1 #1507/0x50 passed with
252, 216, and 1,152 visits.
[Fixture and selectors](../ai.md#ai-refill-and-a-short-sp-contender)

The worker at `0x80216000` opens at `0x80216220`, offers AI
at `0x80216288`, offers SP at `0x8021625c` or `0x80216320`, and
samples at `0x80216348`. The packet gives the DPC Count origin, Count
half, rising RI BANK bracket and actual DAC status before each visit.
Using the end of the AI offer as zero, the BANK brackets lie within
−193…−90 Count and the AI store bracket within −2…0 Count. SP offer
brackets extend from −70 to +11,542 Count. The fixed VI window is empty
at beam zero and RI refresh stays enabled. The phase gate acquired the
requested DAC slice in 953 forward and 967 reverse visits. Phase-matched
comparisons require acquisition.

CPU and isolated tagged SP controls agree that the upper-minus-lower
load time is +3…+4 Count after a lower-page access and −4…−3 Count
after an upper-page access. Both boots reproduce the appropriate
signature on the mirrored AI-only prefill visits. At +2,570 the
same-page solo geometry favors the lower row and its seam control
favors the upper row. In the corresponding SP-contended visits that
classification follows the SP source row. This comparison uses schedules
whose signed BANK, tap and projected-DAC brackets overlap in both boots.
Both geometries read eight bytes from AI_LEN at +2,573…+2,586.

For placement 0, the solo queued visits still favor the primary row
at the +5,300 and +6,860 cuts. The independent MI.AI visit already sees
the successor's promotion at +5,302…+5,310. The row contrast reaches
the successor at +7,400. With the SP qword present, the same placement
favors the SP source row at +6,280 and +9,000, and follows the successor
at +7,400. The SP local marker is already visible in the first dependent
DMEM reads, whose brackets sit within +3…+35 Count of the SP offer.
These visits bound row retention and local publication. The individual
AI fetch and serializer phases remain unresolved. The available capture
setup yielded silence. VI was parked throughout the measurement.

Earlier scouts returned BUSY with a stable 8- or 16-byte remainder,
including a queued donor with no external contender and a single-buffer
seam visit. The control with a 64-byte primary returned a 24-byte
remainder. The investigation separately varied the poll cadence, bit
rate, inter-visit idle interval and primary length.
The in-flight RI endpoint was moved after DMA completion. Matched
before/after variants both passed an entire sweep, so the experiment
does not isolate the original stall's cause. The final sweeps acquired
all eight targeted upper-row probes. In both sweeps each active visit
retired by the first sparse drain observation. The archived scouts
retain the actual failed packets and their closest controls.

Both pinned ares and Mupen builds completed all 978 visits in each
reciprocal ROM. The forward replay sometimes returns 24 bytes at an
early prefill sample where hardware already reports 16. The guest
scores the later settled prefill, FIFO and payload guard checks. The
raw emulator packets preserve the individual length and status
differences.

## ARS1 single-refill page transition

ARS1 runs on an NTSC console with Expansion Pak, direct SummerCart64
boot, blanked and stopped VI, and stock refresh. It preserves the AFR1
AI_LEN offer PC `0x80216288`, late SP offer `0x80216320` and
one-shot tap `0x80216348`. The sample records the guarded DPC Count
origin, opening triplet, BANK bracket, accepted DAC countdown and
both Count stamps for the DAC read. The two physical setups use
DPC phases 0 and 2 and DAC slices centered on `0x002a0` and
`0x80380`, including the alternating channel bit.

Independent CPU and SP calibrations reverse the signed
upper-minus-lower read time from +3…4 Count after the lower row
to −4…−3 Count after the upper row. Sham and delayed visits keep
the lower signature. Within a cohort the primary and successor
lengths, DAC programming, AI_LEN offer, SP geometry and tap
schedule are fixed. The seam moves just the second of the first
two qwords into the upper row compared with the lower shadow.

In the first prefill, the gated scout gives a lower-row contrast at
the +12 cut and an upper-row contrast at +17. The individual
dependent read intervals overlap, so these cuts distinguish the
two schedule settings. The separate AI_LEN sample reads 24 bytes
at both cuts and reaches 16 by +25. This gives the row witness
and public length separate observation windows. The earliest
scored +0 cut favors the lower row in the seam arm, and the +21
cut favors the upper row. The +36 cut still favors the upper row
when the SP offer is sampled at +9…10 Count. The +48 cut retains
the lower row when the SP offer is sampled at +19…20. The final
SP tag agrees in both cases. Cut labels name the scheduled tap,
while the packet records actual DPC, DAC, offer and probe stamps.
All offsets are Count from the end of the primary AI offer.

For the queued successor, MI.AI remains clear at +4,250 and is
set by +5,300 in both setups. At +4,750 it is set in phase 0
with LEN 16 and clear in phase 2 with LEN 8. The three placements
still favor the lower row at +5,300. The upper-only successor
first differs from the seam and lower shadow at the retained
late single-qword cuts (+7,600 in phase 0 and +9,000 in phase 2),
when LEN reads eight bytes. At +10,100 the seam still favors
the lower row. At +10,600 it favors the upper row in phase 0
and retains the lower row in phase 2. Offering the lower SP
qword at +10,539…10,542 gives the lower-row signature in both
setups. The final
AI drain is a guard and does not time serializer output.

Each differing row signature is paired with an AI-only control
and independent SP_BUSY and local-data samples. The SP-only
known orders reproduce the effect of opening either row. The
contended prefill can retain the AI row or the SP row at different
apertures. Promotion precedes the new row signature. These
witnesses bound which page the CPU probe finds and leave the
earliest AI or SP grant unresolved.

For the first contended prefill cut, an early independent
`SP_DMA_BUSY` read sees it asserted in +14…29 Count and a local
read sees the tag by +37. The later BUSY read sees it clear in
+39…51. The three observations use separate visits and include
MMIO return latency. The first idle drain check starts 24,000
Count after the AI offer.

One idle scout read returned `0x007e` in the `0x0380` DAC
slice. It appeared at an ordinary BANK and Count opening with
identical payload and row-probe timing to the nearest passing
controls. The repaired gate checks both the countdown window
and progression from the earlier Count-bracketed reading before
offering AI or SP traffic. The exact anomalous packet is retained
with the scoped archive.

Compact Default tests 64 visits. At the intermediate +21 and
+5,300 cuts it retains the seam and both public-register visits.
The reciprocal scopes include both shadow placements at those
cuts. Full-order ares `a487` and Mupen64Plus `m487` replays each
complete 340 visits per order and differ on 17–19 graded witnesses
in the retained packets. The raw packets, original console
receipts and native identities share the
`Accu64Validation/runs/afr1-single-refill-page-transition-c603e4761246-scoped/`
archive.

[Fixture and selectors](../ai.md#a-single-ai-refill-crossing-a-row-seam)
