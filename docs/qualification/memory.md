# Memory timing qualification

[Qualification overview](../qualification.md) · [Test documentation](../memory.md)

## PRC1 PI RAM-source contention

Two independent NTSC SummerCart64 direct boots passed 162 visits apiece
with opposite traversal orders. The 90-visit compact scope and the
original #1287 and #1288 transfer guards also passed. The same cached
code and load placement were used for the NOP sham, the guarded outbound
transfer, and the read from cartridge ROM.

The table reports outbound minus sham in exact CPU clocks from both
cold captures. The pad is measured in CPU clocks. The opening is the
Count bracket from the PI offer to the CPU load's opening stamp.

| Pad | Opening (Count) | Same page | Other page, same region | Other region |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 6–8 | +14 | +29 | +14 |
| 8 | 10–12 | +6 | +21 | +6 |
| 16 | 14–16 | 0 | +14 | 0 |
| 32 | 22–24 | 0 | +7 | 0 |
| 64 | 38–40 | 0 | +8 | 0 |
| 128 | 70–72 | 0 | +7 | 0 |
| 256 | 134–136 | 0 | +8 | 0 |
| 512 | 262–264 | 0 | +7 | 0 |

Independent raw MI.PI visits bracket outbound completion at 139–155 Count
in the same page and other region, and at 148–164 in the other page of
the same region. The early CPU load changes before that bracket. The
other-page penalty persists beyond it, consistent with a retained
page effect. This fixture leaves the exact grant and cartridge emission
order open. The ROM-read control adds no CPU clocks at pads 0–128, then
adds 9–24 at pad 256 and 0–10 at pad 512, depending on placement.

The archived d0ba76f5 Default rows #1287 and #1288 match on the console
and on ares f362b5e5 and Mupen 541a672a. On the exact PRC1 ROM, ares
completes all 162 visits with clean guards and measures zero for every
signed RD_LEN and WR_LEN contrast. Its raw IRQ bracket is 130–146 Count
throughout. The exact Mupen candidate reaches the RDK `_exit` loop
without publishing the new mailbox. Its original Default rows remain
the available comparison.

Validation archive and parameter-1 ROM SHA-256
`8402f7c53f58ad669925fff9c8a0c20418624ca14776dbc6330fb43b527bfaa5`.

## PRC2 outbound PI source admission

The [PRC1 extension](../memory.md#prc2-outbound-source-admission-by-cpu-access-class)
measures the same eight-byte offer with a dependent KSEG1 word, a
clean KSEG0 refill and a primed KSEG0 hit. Both NTSC direct
SummerCart64 cold boots pass all 276 visits. They check adjacent CPU
launch phases against a quiet DPC Count origin and a rising RI BANK
bracket. Each direction and its sham share the same CPU-demand
opening, which is 15 CPU clocks plus the pad after the offer.

| Placement | Pad | CPU opening | RD minus sham, word | RD minus sham, refill |
| --- | ---: | ---: | ---: | ---: |
| Same page | 0 | +15 | +14–15 | +13–15 |
| Same page | 8 | +23 | +6 | +6 |
| Same page | 13 | +28 | +1–2 | +1–2 |
| Same page | 14 | +29 | 0 | 0 |
| Same page | 16 | +31 | 0 | 0 |
| Other page, same region | 0 | +15 | +29–30 | +28–30 |
| Other page, same region | 8 | +23 | +21 | +21 |
| Other page, same region | 16 | +31 | +13–14 | +13–14 |

All columns use CPU clocks. The hot-hit span is four clocks for all
treatments. Early WR_LEN has a zero contrast at both placements and
for each access class. The outgoing delay affects both memory-reaching
access classes by the earliest measured opening. It ends at the same
adjacent opening for both on the same page.

The separate Cause.IP2 replica brackets outgoing completion at
147–153 Count on the same page and 151–157 Count on the other page.
The separate MI.PI polling loop gives broader brackets. The CPU
collision is already visible well before either IRQ
bracket. The start of RAM ownership before the first CPU aperture and
the cartridge data emission remain unresolved.

Default #2866 passed 132 visits in 44.554 ms on first dispatch and
37.562 ms after the PI controls, measured from test begin to test
end. Original #2524 Default and parameter 2 and the guarded #1287
and #1288 transfers also passed. The ROMs, raw packets and
phase-matched contrasts are in
`Accu64Validation/runs/pi-outbound-read-admission-fcb5a014d596/`.

### Phase-specific PRC2 load grades

On current main and on the regraded ROM, every hardware load triple
matched the phase model derived from the earlier reciprocal captures.
Both new cold orders passed 276 visits each, including 84 load triples,
and cold #2866 passed 132 visits, including 36 load triples. All six
DPC-relative demand phases agree across the available pads and orders.
The phase check uses the actual Count triplet and the guarded offer,
including the rising RI BANK bracket.

At pad zero the two launch phases put the CPU demand at residues 3
and 4 of the six-clock DPC-relative cycle. Both orders produced the
following clean-refill results in CPU clocks.

| Demand phase | Same-page sham / RD_LEN / WR_LEN | Other-page RD_LEN | Same-page RD_LEN minus sham |
| ---: | ---: | ---: | ---: |
| 3 | 38 / 51 / 38 | 66 | 13 |
| 4 | 37 / 52 / 37 | 67 | 15 |

The companion word accesses gave 36 / 50 / 36 and 35 / 50 / 35 on
the same page. Both other-page word spans were 65 clocks. The exact
absolute spans catch a shared error on sham and a PI treatment even
when the difference is correct. The originally archived ares
`49ba8132` was one clock short on the same-page refill sham and
WR_LEN in both phases at pad zero while matching the absolute
RD_LEN spans. The archived Mupen `486cba88` reproduced all 84
load triples in each order. Rebuilding both source revisions
reproduced all four archived packets byte for byte. On the new ROM,
Mupen passes both orders and ares fails the CPU load grade in both
orders. The independent ares IRQ grade and functional checks pass.

The new packets retain the functional flags and independent CPU load
and IRQ timing grades. The MI.PI and Cause.IP2 timing limits retain
their original bounds. Warm #2866 passed at 46.328 ms on first
dispatch and 38.385 ms after the holdouts, measured from test begin
to test end. Warm #2524 arguments 0, 2, 3, 4, 9 and 10 and guards
#1287 and #1288 also passed.

| Cold console scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| #2524 argument 3 | `f954ec55bfa18322ae203815d9cda2261087dae9b7909b06ba42066e660d6d6d` | `c22902a1eedad114a8d68a1cb614a543dc23f486f97e2742033920157bce9319` |
| #2524 argument 4 | `5db5fc8d2bd85ec747ca38956c44067db55df1589e38f84a9cc180220b368006` | `8394cfd100544151ab4cae1c8c5656ba82076b352061d363596442bb44908a40` |
| #2866 Default | `936ccf24ec8ed9e43faa90eba52b326113e023c9813d54a10e2720794c2eae42` | `362975a901d3980f0b65240a87320a86051681d82d72135fc72cbf8ccd595755` |

The addressed handoff SHA-256 is
`91f9608643f8896f8c6d41c5dac7c4684ecb134437641761eb4aa8ae30c05fda`.
The phase comparisons, receipt and raw packets are under
`Accu64Validation/runs/pi-admission-phase-grading-04544c98/`.

## PRC3 outbound PI source chunks

[PRC3](../memory.md#prc3-outbound-pi-source-length-and-row-clipping)
uses the original eight-byte sink and hot worker with the full
272-byte temporary DMEM guard. Two independent direct SummerCart64
cold boots passed 1,652 visits apiece. Each reciprocal visit uses the
quiet DPC origin and matching RI BANK brackets. The opening is
in CPU clocks from the actual PI offer. IRQ brackets come from
independent Cause.IP2 visits and use CP0 Count.

| Source and requested bytes | Initial RD minus sham at opening 15 (CPU clocks) | First positive cut of second pulse (CPU clocks) | Cause.IP2 bracket (Count) |
| --- | ---: | ---: | ---: |
| Aligned 8 | +14–15 | — | 147–153 |
| Aligned 128 | +24–26 | — | 1195–1201 |
| Aligned 129 | +24–26 | 2388 | 1283–1289 |
| Aligned 136 | +24–26 | 2388 | 1335–1341 |
| Aligned 256 | +24–26 | 2388 | 2383–2389 |
| Source +2, 128 | +24–26 | 2352–2356 | 1267–1273 |
| Final 8 bytes of row, 128 | +14–15 | 294–296 | 1271–1277 |

The aligned 128-byte control is flat throughout the second-frame
sweep. The aligned 129- and 136-byte pulses have the same opening
and fall to zero at 2408. The 256-byte pulse has a larger peak
and falls to zero at 2416. The +2 source moves the first positive
second cut 32–36 CPU clocks earlier and advances the final DRAM
cursor to `0x1b6588` while the cart cursor advances 128 bytes. A
129-byte request advances DRAM by 136 bytes and the cart cursor by
130. Its identical second RAM pulse with 136 bytes and earlier
terminal aperture distinguish RAM alignment from serialized length.

Clipping the first source group at the 2 KiB boundary gives the
initial eight-byte response. The later pulse falls to a +7–8 CPU
clock plateau at opening 330, which persists beyond completion.
Relative to aligned 128 bytes, the +2 source and row clip move
the complete Cause bracket by +72 and +76 Count, respectively.
The aligned second request is visible at opening 2388 near the
single-frame terminal bracket. The sampled apertures leave the
order of the internal RAM grant and last cartridge strobe unresolved.

Compact Default #2867 passed 280 visits in 105.101 ms on first
dispatch and 97.247 ms after the PI controls, measured between
test markers. The earlier PRC1 and PRC2 compact and scoped cases
and guarded #1287 and #1288 transfers passed on the same boot.
The exact ROMs, decoded cohorts and cold and warm receipts are in
`Accu64Validation/runs/pi-outbound-source-chunks-96cb565f8d3e/`.

### PRC3 intermediate aligned widths

#2524 parameters 7 and 8 passed all 1,280 visits on independent NTSC
Expansion Pak cold boots. The ten aligned widths use the same
source, sink, stopped VI, and same-page CPU load. The quiet DPC
origin and rising RI BANK bracket resolve both launch residues and
require a matched sham for each timed opening. All 640 paired load
contrasts and separate MI and Cause brackets reproduced across both
orders.

| Width (bytes) | RD minus sham at opening 15, phase 0 / 1 (CPU clocks) | Held LW return, phase 0 / 1 (CPU clocks) | Cause bracket (Count) |
| ---: | ---: | ---: | ---: |
| 8 | +14 / +15 | 65 / 65 | 147–153 |
| 16 | +14 / +15 | 65 / 65 | 219–225 |
| 32 | +14 / +15 | 65 / 65 | 359–365 |
| 56 | +14 / +15 | 65 / 65 | 567–573 |
| 64 | +14 / +15 | 65 / 65 | 635–641 |
| 72 | +14 / +15 | 65 / 65 | 707–713 |
| 80 | +15 / +17 | 66 / 67 | 775–781 |
| 96 | +18 / +20 | 69 / 70 | 915–921 |
| 112 | +21 / +23 | 72 / 73 | 1055–1061 |
| 128 | +24 / +26 | 75 / 76 | 1195–1201 |

The early return clock is constant from 8 through 72 bytes even as
the terminal bracket moves later. From 80 through 128 bytes, each
16-byte step adds three CPU clocks in both launch phases. Each
delayed LW returns at its width and phase's early return clock.
Later openings whose sham already reaches that clock have zero
extra delay, including every sampled opening from 41 through 1,536.
The trace constrains the CPU-visible overlap. The internal PI
request size remains unresolved.

Expanded compact #2867 passed all 440 visits in 147.867 ms on
first dispatch and 139.845 ms warm. The warm parameter 8 replay
reproduced the cold width curve and both interrupt observers. The
earlier PRC1–3 scope controls and guarded #1287 and #1288 cases
also passed.

The exact ROMs, phase tables including both IRQ observers, and
earlier Mupen and ares comparisons are in
`Accu64Validation/runs/pi-source-group-width-12ec5fb8d43b/`.

### PRC3 buffer-reuse onset and release

#2524 parameters 9 and a passed all 400 visits on each of two
independent original NTSC Expansion Pak boots. The worker uses the
original guarded sink and offer and dependent LW addresses. Each
opening is verified with Count stamps at the launch residue selected
from the quiet DPC origin, and each RD_LEN and sham pair has matching
RI launch brackets. The two windows around every edge sample at
single CPU-clock steps.

The observations below are openings in CPU clocks from the RD_LEN
stamp. In the row-clip case, steady refers to the row-turn plateau
of 7–8 extra clocks relative to sham. The other three cases return
to the sham duration at their first steady opening.

| Source | First delayed, phase 0 / 1 | Last above steady, phase 0 / 1 | First steady, phase 0 / 1 | Held return, phase 0 / 1 |
| --- | ---: | ---: | ---: | ---: |
| Final 8 bytes of row, 128 B | 294 / 295 | 328 / 328 | 329 / 329 | 372 / 373 |
| Source +2, 128 B | 2352 / 2353 | 2369 / 2370 | 2370 / 2371 | 2406 / 2407 |
| Aligned 136 B | 2387 / 2387 | 2404 / 2404 | 2405 / 2405 | 2441 / 2441 |
| Aligned 256 B | 2387 / 2387 | 2414 / 2415 | 2415 / 2416 | 2451 / 2452 |

For the row clip, phase moves onset by one clock and leaves the
steady boundary at 329. The source +2 case moves both edges by a
clock. The aligned 256-byte case shares the aligned 136-byte onset,
and its steady boundary moves by one clock between phases. The
two load edges therefore constrain different parts of PI service.
The internal bus selection point remains unresolved. Separate
load-free visits grade both endpoints of MI and Cause in each phase.

Compact #2867 passed all 504 visits in 166.237 ms on first dispatch
and 157.960 ms warm. The warm parameter a replay reproduced both
edges and completion brackets. The retained placement and width
profiles passed, including all 640 archived width pairs per order.

All ROMs, raw phase-tagged samples and terminal brackets, and the
archived Mupen and ares comparison are in
`Accu64Validation/runs/pi-group-reuse-phase-c4327b9b0eb0/`.

## PI delivery and restart with a resident interrupt handler

Two independent NTSC SummerCart64 direct cold boots with Expansion Pak
completed eight trains and 32 transfers each, with all timing, cache,
state and data guards passing. The PDT1 scoped ROM SHA-256 is
`742ca4a4161e8ee72fa0225b3ab8cd39c0fa89b287c11d93c0e4c7068b295e34`.
The raw packets are
`3c724407c67fc26950b9c43dcd68ab838077647c88673f88588b1262497f9e50` and
`d2c286b4f0189d4c56afeb5b3c11984f54b731d3eaa3e81857ae97cdea2be76a`.
Both boots transfer from cartridge bus address `1006bd80` to physical
RDRAM `1e8800`, with halfline 208 first offers at +558…+591 Count.

| First 4 KiB transfer | Offer to Cause or vector | Vector to saved context | MI read | ACK to resume | Resume to next offer |
| --- | ---: | ---: | ---: | ---: | ---: |
| Held | 36,563…36,580 | | 6 | 13…14 | 93…94 |
| Warm | 36,569…36,577 | 18 | 6…7 | 26…27 | 111…113 |
| I-cache conflict | 36,570…36,577 | 88 | 6…7 | 135…136 | 111…113 |
| Dirty frame victims | 36,569…36,573 | 555…556 | 12 | 26…27 | 111…113 |

The entries are Count intervals. Paired first vector minus held Cause
spans −11…+10 across the reciprocal visits. The context-save contrasts
are +70 for displaced handler instructions and +537…+538 for dirty
frame victims. Later saves always take 18 Count. The first MI read
opens 24…25 Count after vector entry warm, 115…116 with the I-cache
conflict, and 561…562 with dirty victims. ERET stamp to first resumed
instruction takes 2…3 Count. Raw MI is `0x18` at recognition,
including masked VI, and returns to `0x08` after PI ACK.

Both sealed references under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
completed all 32 transfers with zero functional flags on the exact
cartridge. Across both phase-matched console comparisons, the warm
vector bracket is +256…+265 Count on ares and +55…+64 on Mupen.
Warm ACK to resume is +10…+12 and −1…+1 respectively. Resume to the
next offer is +6…+9 and −61…−58. Later offers keep their absolute
intervals and individual beam observations in the archive.

Cold Default and warm ALL passed all 1,411 result rows with
257 expected skips per batch. #2436 also passed the
`500 2436 501` replay. A standalone run took 109.012 ms through
test end, with 81.305 ms measured by the guest. The full #423
sweep and four reciprocal #423 replays passed with the
[ACK bracket correction](ai.md#ai-admission-pending-and-acknowledgement).

[Fixture and decoder](../memory.md#pi-delivery-and-restart-with-a-resident-interrupt-handler)

## PDR1 PI delivery across a refresh boundary

Two reciprocal direct SummerCart64 cold boots pass 248 of 248 visits
each on source `e3e869ddb595fdbc04be0d8daed5427dfdb6d2bf`.
The C5 ROM SHA-256 is
`2777f6b0cd513aa30298665f1a9a1119e8197514686d75e703b2bd6b17c75d9a`.
The C6 ROM SHA-256 is
`4592bec72bfce030569ddebc8b1f9a72ab75fe3695cb69cc748c5516bad136c9`.
The archive holds both ROMs, all raw packets, the decoder and the addressed
request under the C5 digest in `Accu64Validation/runs`.

Both cartridges issue from `0x1006c980` to `0x1e8800`, with WR_LEN
at PC `0x801d630c`, PI domain `40/12/07/03`, H_START zero and
automatic refresh enabled. All programmed ages, including both CPU
halves, are realized against the closing RI stamp. The observed BANK
rise is bracketed within 27–32 Count, and the anchor's VI_CURRENT is
208, 210 or 212. WR_LEN's stamps are one Count apart. The last clear
and first positive Cause stamps span five Count.

| Transfer and programmed age from the closing RI stamp | Cold C5 | Cold C6 |
| --- | ---: | ---: |
| 4,096 bytes, +2,148…+2,159 | 36,550…36,556 | 36,550…36,556 |
| 4,096 bytes, +2,159.5…+2,167.5 | 36,550…36,628 | 36,550…36,628 |
| 4,096 bytes, +2,168…+2,172 | 36,606…36,624 | 36,614…36,624 |
| 3,968 bytes, all fine ages | 35,426…35,432 | 35,426…35,432 |

All values are offer-to-Cause Count brackets. Pairing ages 2,158/2,171,
2,158.5/2,171.5 and 2,159/2,172 within each length, visit and beam
sample gives a late-minus-quiet bracket of +58…+74 Count for the full
read and −6…+6 for the prefix. Both outcomes occur near the transition.
The prefix control localizes the difference to work after the shorter
transfer's endpoint. The RI and Cause apertures leave the exact refresh
grant and final PI publication sequence unresolved.

On both repaired current-main C4 captures, all eight original trains
and all 32 transfers pass per boot. The first offers remain at
+558…+590 Count from halfline 208. These captures and the legacy
boots constrain each handler treatment independently.

| First 4 KiB transfer | Observed on the two repaired C4 boots | Revised grade |
| --- | ---: | ---: |
| Held Cause | 36,562…36,580 | 36,557…36,586 |
| Warm vector | 36,569…36,577 | 36,563…36,583 |
| I-cache conflict vector | 36,569…36,572 | 36,564…36,583 |
| Dirty frame victim vector | 36,569…36,573 | 36,563…36,579 |

Later transfers retain their original bounds and individual Count and
beam brackets. Before the repair, cold C4 and standalone #2436 stalled
on first use. RDK's blocking DragonFS lookup needs MI.PI enabled for
the SDK's manual completion poll, including when CPU interrupts are
masked. The shared setup now enables the PI-only MI mask before that
lookup. The original entry mask is restored in cleanup. Standalone
Default preflights #2436 and #2451 both reported TIMING_MATCH.

The pinned installed ares and Mupen builds each complete all 248 C5
visits with clean functional guards. Within the 18 late full-transfer
visits with matching beam, CPU half and overlapping RI-relative offer
brackets, native minus cold C5 is −106…−82 Count on ares and
−110…−86 on Mupen. In the 62 matched prefix visits the corresponding
spans are −38…−2 and −42…−14 Count. The original packets and build
identities are in the archive.

## PDV1 PI delivery across VI origin and window

Two direct-SummerCart64 cold boots of
`f170e49ca7107602fe71b6651905b680934e3080e82527bed706756575a99636`
pass all 16 trains and 64 transfers of
[#2451](../memory.md#pi-delivery-across-vi-origin-and-vertical-window).
Each boot yields 28 launch- and dwell-matched comparisons. The full
scope takes 606.148 ms of guest time. Each train starts from cartridge
`0x1006c580` through the original WR_LEN PC `0x801d624c`, using
physical destination `0x1e8800` and the original domain-1 fields.
The source and payload stay fixed across the scope.

All first offers fall within +558…+590 Count of halfline 208. The
final VI setup bracket to first offer spans 316,210–316,235 Count.
The previous empty-window setup to final setup spans
786,492–786,513 Count. Across launch-matched four-cell comparisons,
the largest gap between actual dwell brackets is 16 Count. The
packet retains both write stamps, the two beam edges and the
per-train RI endpoints.

These are absolute offer-to-Cause or offer-to-vector bracket
envelopes in CP0 Count on the two boots.

| Observer | Origin and vertical window | 4 KiB 1 | 4 KiB 2 | 4 KiB 3 | 1,168 B tail |
| --- | --- | ---: | ---: | ---: | ---: |
| Held Cause | Same, passing | 36,571…36,580 | 36,553…36,562 | 36,607…36,620 | 10,521…10,530 |
| Held Cause | Disjoint, passing | 36,549…36,562 | 36,553…36,567 | 36,513…36,526 | 10,512…10,521 |
| Held Cause | Same, empty | 36,526…36,540 | 36,517…36,526 | 36,513…36,567 | 10,512…10,521 |
| Held Cause | Disjoint, empty | 36,531…36,540 | 36,517…36,526 | 36,513…36,566 | 10,512…10,521 |
| Warm vector | Same, passing | 36,569…36,587 | 36,559…36,561 | 36,612…36,615 | 10,562…10,564 |
| Warm vector | Disjoint, passing | 36,556…36,559 | 36,520…36,521 | 36,533…36,536 | 10,517…10,519 |
| Warm vector | Same, empty | 36,531…36,539 | 36,520…36,521 | 36,533…36,535 | 10,517…10,519 |
| Warm vector | Disjoint, empty | 36,529…36,543 | 36,520…36,521 | 36,533…36,535 | 10,517…10,519 |

The signed rows compare same minus disjoint within each reciprocal
visit. The interaction subtracts that empty-window contrast from
the passing-window contrast. These ranges describe the midpoints
of the signed brackets in CP0 Count. The archive also gives the
full signed uncertainty intervals and separates later blocks whose
actual issue brackets or beam values diverge.

| Observer and contrast | 4 KiB 1 | 4 KiB 2 | 4 KiB 3 | 1,168 B tail |
| --- | ---: | ---: | ---: | ---: |
| Held, passing | +17.5…+22.5 | −5…+0.5 | +90…+99 | +9…+9.5 |
| Held, empty | −5…+0.5 | −0.5…+0.5 | −44.5…+45.5 | −0.5…0 |
| Held, interaction | +17.5…+23 | −5…0 | +45…+135 | +9…+10 |
| Warm, passing | +13…+29 | +39…+40 | +78…+79 | +44…+45 |
| Warm, empty | −11…+9 | 0 | −1…+1 | 0 |
| Warm, interaction | +4…+40 | +39…+40 | +78…+80 | +44…+45 |

The held passing pairs share issue brackets and beam observations
on chunks 1–3 in all four cohorts. The third chunk's full signed
bracket is +82…+107 Count, so the origin effect is already visible
with CPU interrupt delivery held. The warm passing pairs share
the first two offers. Their third- and fourth-chunk differences
include the train's changing launch history. The warm cohort with
identical RI endpoints has +29, +39, +79 and +44 Count. The held
passing comparisons retain differing RI endpoints. ACK to resume
stays 13–14 Count held and 26–27 Count warm. The empty-window held
third chunk is variable across visits. These observations support
an origin-dependent PI service effect while leaving the number and
timing of individual RDRAM turns unresolved.

Both sealed reference stacks under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
complete all trains and data guards on the same ROM. The ares
passing-minus-empty origin interactions stay within 2 Count of
zero, and Mupen's stay within 0.5 Count. Both miss the console
timing grade. Mupen's third-chunk same-minus-disjoint arm reports
1 Count against the scored +52…+114 Count band.

The integrated release ROM
`5ccc89706d175a74e68be4bfb73bcab85debe3abd5a74b40ef9c0bda8aff0cdd`
passes cold Default and warm ALL with 1,426 rows and 257
expected skips. Every previous row retains its verdict against
the prior qualified release. The `2451 2436 500 501` reordered
replay and the original eight-train `RUN 1443 000000C4` scope
both pass. Standalone PDV1 takes 166.954 ms from USB dispatch
through test end, with 135.176 ms of guest time. The compact
profile keeps the four held comparisons and the original time
from setup to issue. It uses one empty line before setup so the
case fits the Default budget. The host suite runs 180 tests with
10 optional skips.

### VI-compare reference in the full PDV1 scope

During PDP1 qualification, the original full scope's first-transfer
passing-window contrast measured +3 Count in a matched warm run
against its +6 minimum. The unchanged base ROM reproduced the
miss at 0 Count using the same Default-then-full sequence, source
address and WR_LEN PC. Both packets passed the functional checks.
The original CURRENT-poll bracket spanned up to 32 Count.

PDV1 version 5 uses the compact VI-compare reference in the full
scope. The repaired cold full boot and the matched warm sequence
both passed all 16 trains with the existing timing bounds. Their
first launch edge brackets were seven Count wide. The exact base,
both miss packets and the corrected captures are in the PDP1 archive
below.

## PDE1 second-buffer word visibility

Both independent NTSC Expansion Pak cold boots passed the tightened
#2451 parameter 4 profile. Each retained 280 interrupt-only visits
and 44 separate word-tap visits. Both skews and vertical windows
returned the old word in every 2328 visit and the complete new word
in every 2376 visit. The held Cause and word grades also passed
independently.

In the +48 passing window, all four 2344 taps returned old by
2364 Count, and all four 2360 taps returned new at 2446–2449 Count.
At 2352, one old read returned at 2371–2372 and three new reads
returned at 2446–2449. These CPU return apertures leave the exact
publication instant unresolved. The added cuts remain observational.

The first candidate captured a falling RI edge at line 198 on the
visit that stopped before WR_LEN. The reference search now starts
at line 188 and allows the RI bus to settle for at least 48 Count
between reads. The failing visit's opening matched the archived
passing aperture on both repaired boots. The line-208 VI compare
and the original PI offer and load instruction addresses are
preserved.

Default #2861 passed in 148.742 ms on its first menu dispatch and
117.947 ms warm between the test markers. Both visits in each run
have overlapping VI and RI opening brackets. The #2451 parameters
0–3, #2436 Default and #1443 parameter 0xc4 holdouts passed.
The TAS-Mini archive `Accu64Validation/runs/pi-second-word-grade-a4e8eaf0cd26`
retains the exact ROMs, failed acquisition, raw packets, aperture
tables and rebuild record.

[Fixture and decoder](../memory.md#pde1-early-line-edge-pi-prefixes)

## PSA1 second PI admission after interrupt return

Two independent NTSC direct SummerCart64 boots of #2451/5 and #2451/6
pass 320 trains and 640 delivered transfers each. The measured WR_LEN
PC stays at `0x801d624c`. The scoped ROM uses cartridge source
`0x1006c980`, first destination `0x1e8800`, and second destination
`0x1e9800`. The original PDT1 source and this source both start at
offset 384 of a 512-byte PI page.

The first-buffer, active-V, displaced-handler delay appears between
the six- and eight-CPU-clock padding settings. The respective actual
second offers bracket +37,550…37,560 and +37,551…37,560 Count after
the line-208 compare. Second offer to vector takes 1,198…1,200 and
1,258…1,259 Count. The first-resume-to-second-offer brackets are
114…116 and 116…117 Count. The two beam apertures overlap, so the
captures resolve the change in the padding sweep and leave the exact
physical boundary within those Count apertures.

| Second buffers | Active V, 24-minus-0 CPU-clock padding, Count to vector | Late active V minus compensated empty V |
| --- | --- | --- |
| 1 | +50…+53 | +14…+19 |
| 13 | +46…+49 | +29…+33 |
| 14 | +85…+87 | +68…+72 |
| 32 | +81…+84 | +84…+90 |

The ordinary warm-handler and empty-V sweeps change by at most
three Count. All 32 compensated active/empty comparisons have
intersecting VI-relative offers, with 15 also matching recorded
RI-relative openings. At the matched early and late apertures, the
13-to-14-buffer increment gains 36…41 Count in active V and changes
by −3…+2 Count in empty V. The compensated empty-V late first buffer
does have its own delay, reaching 1,233…1,236 Count to vector
compared with 1,198…1,200 at the early cut. These are prefix completion
measurements. Internal grant and final-drain events remain unresolved.

The first scored draft expected the compensated empty-V control to keep
the early duration. Both cold packets failed that provisional bound
with complete data, phase and functional guards. The qualified scorer
checks the empty-V late endpoint separately.

Warm holdouts pass PDT1 #2436 and #1443/0xC4, PDV1 #2451 and
parameters 1–4, and PDE1 #2861. The first and reordered PDV1
Default dispatches take 137.913 and 137.386 ms between USB test markers.

The archive
`Accu64Validation/runs/pdt1-second-admission-edge-e34c966277ca/`
keeps the draft and final ROMs, raw packets, late-minus-early comparisons
and predecessor holdouts. Addressed request SHA-256
`e34c966277caab71b4269e223a7e6b11c3915aeb73e541a7f51815ca541bc191`.

## PFA1 first PI admission around buffer 23

On independent NTSC Expansion Pak direct boots, #2451/7 and #2451/8
each pass all 876 visits in reciprocal order. The first WR_LEN stays
at `0x801d624c`, with source `0x1006c980` at cartridge page phase 384,
destination `0x1e8800`, and the PSA1 line-208 compare and RI BANK
references. The original −6 and 0 Count gates are included.

These signed intervals are changes in first WR_LEN-to-held-Cause
duration across the two cold boots. Launch shifts are Count settings
relative to the nominal PSA1 opening. The actual offers and their
uncertainty are retained in the packets.

| Prefix | Active V, −48 minus −60 | Empty V, −12 minus −36 | Active V, +48 minus +36 | Empty V, +48 minus +36 |
| ---: | ---: | ---: | ---: | ---: |
| 1 | −9…+9 | −9…+8 | −9…+9 | −9…+9 |
| 21 | −9…+9 | −8…+9 | +54…+76 | +32…+49 |
| 22 | −9…+9 | −9…+9 | +54…+72 | +31…+49 |
| 23 | +46…+68 | +23…+40 | +59…+77 | +27…+49 |
| 24 | +45…+67 | +18…+36 | +54…+71 | +27…+45 |
| 32 | +45…+63 | +19…+40 | +54…+76 | +28…+49 |

The 23-buffer active-V vector contrast at the early crossing is
+56…+61 Count. Its completion stamps at −12 and 0 overlap relative
to the VI compare. The 22-buffer vector advances +4…+19 Count over
those openings. The additional wait is present with Cause delivery
held, and the separate +48 opening delays service by the 21-buffer
cut. These measurements locate the departure in first-transfer
service and support a phase-dependent release. Individual RI grants
remain unobserved on the console.

Both pinned interpreters reproduce the archived PSA1 packets byte for
byte. Their passive traces place the single first-transfer retry at
buffer 23 in all 320 trains on each build. On the exact PFA1 forward
ROM, ares `asport` and Mupen64Plus `mrecov` complete all visits and
functional guards. Each shares both VI and RI offer apertures with
442 console visits. The active-V +48-to-+36 grade observes +1 and +4
Count respectively against the +51…+78 Count band. At nominal
23-buffer openings the signed vector residual remains only a few
Count and can be smaller than the opening brackets.

The warm unselected ROM passes all 876 PFA1 visits and the PDT1, PDV1,
PDP1, PDI1, PDE1 and PSA1 holdouts. The compact PDV1 Default dispatches
take 148.721 and 137.335 ms between USB test markers. The host suite
runs 391 checks with four optional skips.

The archive `Accu64Validation/runs/pi-first-23rd-admission-58b11b889fbf/`
retains the original-console ROMs, trial packets and exact request,
predecessor holdouts, and interpreter identities and comparisons.
Addressed request SHA-256
`58b11b889fbfb83da06d02d1225ea83f74f280b4834e6f411ba0c3600739fcc5`.
[Fixture and decoder](../memory.md#pfa1-first-pi-admission-around-buffer-23)

## PFL1 late first-offer prefixes

Two independent NTSC Expansion Pak SummerCart64 cold boots pass all
728 visits each in #2451 parameters 9 and 10. Forward and reverse
retain the PFA1 line-208 compare and RI BANK brackets, WR_LEN
`0x801d624c`, cartridge source `0x1006c980`, and RDRAM destination
`0x1e8800`. The two VI origins are `0x1a0000` and `0x4a0000`.
These intervals subtract the same prefix's +36 Count control from
its shifted opening and include the recorded held-Cause uncertainty.

| VI origin | Vertical window | +48, 1 buffer | +48, 2 buffers | +60, 2 buffers | +48, 21 buffers |
| --- | --- | ---: | ---: | ---: | ---: |
| `0x1a0000` | Active | −9…+9 | +58…+81 | +49…+67 | +55…+76 |
| `0x1a0000` | Empty | −8…+9 | +32…+49 | +19…+40 | +32…+49 |
| `0x4a0000` | Active | −8…+9 | +55…+72 | +37…+58 | +55…+71 |
| `0x4a0000` | Empty | −9…+9 | +31…+49 | +18…+40 | +32…+49 |

At +48, the two-buffer vector excess is +67…+72 Count in active V
at the near origin and +58…+61 Count at the disjoint origin. Both
placements retain the delay, and moving VI changes its size by
+6…+14 Count in the two cold comparisons. The held observation
places the first delay before CPU exception entry.

At +60 the vector excess difference from 9 to 10 buffers spans
−4…+5 Count across both origins and windows. The +48 comparison
spans −5…+6 Count. All eight comparisons at each gate overlap in
VI phase at both endpoints. The archive reports RI overlap separately.
This bounds a further buffer-10 step at the observed openings.
The fine near-origin cuts cross the delayed interval in CPU-clock
steps. Some distinct service durations share an offer bracket at the
edge. The scorer uses the separated programmed endpoints.

The unselected ROM passes all 728 warm PFL1 visits and the other
13 warm dispatches, including both PFA1 scopes and the predecessor
PI holdouts. The first and reordered compact PDV1 Default runs take
149.258 and 137.528 ms between USB test markers. The host suite runs
391 checks with four optional skips.

The pinned `aenabl` and `menabl` interpreters reproduce the archived
PFA1 packet byte for byte, including the packets from the passive
PI observers. The archive preserves the reproduced trace analysis
and same-ROM PFL1 comparisons. The traced admissions describe the
emulators' models. The N64 brackets locate CPU-visible service.

The archive `Accu64Validation/runs/pi-first-late-prefix-88def3ca1639/`
retains the exact request, test ROMs, raw brackets, holdouts, and
pinned emulator comparisons. Addressed request SHA-256
`88def3ca16397a1b825aa9216cce34c2b6bf96866650e7805e362020a1e78aa9`.
[Fixture and decoder](../memory.md#pfl1-late-first-offer-prefixes)

## PDP1 held third-transfer prefixes

#2451 parameter 2 passed 140 trains in each of two independent
NTSC direct SummerCart64 cold boots and on a warm replay. Both origin
orders ran all 32 passing-window prefixes and the empty-window
controls at 16, 24, and 32 buffers. The guest checked the first two
transfer timings, all third-prefix durations, and the signed passing
contrast in matched pairs. [Fixture and decoder](../memory.md#pdp1-held-third-transfer-prefixes)

The cold captures matched 45 and 43 of 64 passing pairs, and the
warm capture matched 52 of 64. Each capture matched all six empty
pairs. The measurements below pool the signed held Cause intervals
only after matching the actual third offer, second completion, RI
bracket and beam observations. Behavior in the two vertical windows
is reported separately because their launch cohorts differ.

| Third prefix (128-byte buffers) | Passing same minus disjoint (Count) | Matched pairs |
| ---: | ---: | ---: |
| 2 | −13…+9 | 6 |
| 3 | +49…+67 | 5 |
| 8 | +54…+72 | 6 |
| 16 | +64…+85 | 5 |
| 17 | +63…+81 | 3 |
| 23 | +73…+90 | 3 |
| 24 | +68…+90 | 5 |
| 25 | +73…+90 | 3 |
| 32 | +81…+103 | 5 |

Four adjacent-prefix comparisons sharing the late phase at both
lengths place the step from buffer 2 to buffer 3 at +41…+76 Count.
The steps into buffers 24 and 25 were −18…+17 and −17…+17 Count,
respectively. The first large origin difference is visible by 384
bytes, within the first destination row. The three empty-window
controls have signed intervals of −9…+9 Count on the scored runs.
An exploratory empty-window capture retained the existing variable
third-transfer timing, so the signed empty comparison stays
observational.

The compact PDV1 row, full PDV1 and both PDT1 holdouts passed on the
scored base ROM `894401e5c4f7d44ade257ffb37c003f0ad4b5cb47eec2e2759f976de82a60199`.
The raw packets, matched pair and step tables, and exact ROMs are under
`Accu64Validation/runs/pi-third-origin-prefix-894401e5c4f7/`.

## PDE1 native second-buffer visibility audit

Both original #2451 parameter 4 cold captures read the old word on
all eight 2328-Count taps and the new word on all eight 2376-Count
taps. Each total includes both visits, both launch skews and both
vertical windows. The later console capture used to qualify #2861
repeats these results on both boots.

| Same-ROM replay | New words at age 2376 |
| --- | ---: |
| NTSC direct SummerCart64, each of two boots | 8 / 8 |
| Parent ares (`aport`) | 1 / 8 |
| Parent Mupen (`mport`) | 5 / 8 |
| Proposed ares (`aslots`) | 8 / 8 |
| Proposed Mupen (`mslots`) | 8 / 8 |

The only new word on parent ares is the reciprocal return visit at
skew +36 in the empty vertical window. The forward visit in that
cohort reads old with the same 2423–2424 Count return bracket. Parent
and proposed builds of both engines read old at every 2328-Count tap.
The 2352-Count tap remains phase dependent on hardware. In the later
console scope, the +48 passing-window taps read old at 2344 and new
at 2360 on both boots. The audit retains the independent prefix Cause
brackets and phase-match flags. The word counts above use the actual
RDRAM readback.

The per-visit audit, source manifests and exact console receipts are
indexed in `Accu64Validation/runs/pi-second-word-grade-followup-38876293f389/`.

## PI register returns after completion and ACK

PAR1 (#2438) prewarms one cached instruction image. It completes a
32-byte domain-1 cartridge-to-RDRAM transfer, observes raw MI.PI and
acknowledges the interrupt before each visit. All visits keep H_START
zero on enabled NTSC VI. Fresh and aged visits use the same source,
destination, offer and ACK instructions. The packet records the actual
Count apertures and VI and RI snapshots outside the DMA polling loop.

The fixed body uses two empty slots, one selected LW, and one XOR.
The no-read control uses three empty slots. The PDT1 sequence uses
three consecutive LWs in DRAM_ADDR, CART_ADDR, STATUS order. For each
case the XOR consumes the last result or uses an independent register
at the same PC. Count triplets recover half-phase at both ends. The
[VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)
describes the immediate load-use interlock, and
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) describes Count.
[Chapter 12](https://hack64.net/docs/VR43XX.pdf#page=298) describes
external read service. The PI and MI return bands use console
measurements.

The ROM checks payload, neighboring guards, both final address
registers, MI.PI assertion and clear, timing phase and the selected
read and XOR witnesses. Every reciprocal visit must meet its exact
phase-specific timing. The guarded DPC_STATUS phase anchor sets the
origin for all six opening phases. The same PI and MI read-delay
model used by PRP1 advances the expected phase after each load.
Fresh and aged visits share the same expected times. The immediate-use
arm adds one clock after the last read.

| Body | Independent CPU clocks at guarded phases 0, 1, 2 |
| --- | --- |
| No read | 5, 5, 5 |
| PI_DRAM_ADDR, PI_CART_ADDR or PI_STATUS | 26, 27, 26 |
| MI_INTR | 16, 16, 15 |
| Three consecutive PI reads | 70, 69, 69 |

Phases 3–5 repeat phases 0–2. Every individual sample remains in the
packet. The development pilot recorded one extra three-clock delay
in a fresh dependent STATUS visit with an RI bank bit change across
the outer observation window. This identifies the affected aperture
and leaves the source of the delay open.

PAR1 runs in Default. Use `RUN 2438` and `RAW 2438` for a warm
standalone capture, or
`python3 tools/scope_mailbox.py select accu64.z64 par1.z64 2438 0`
for direct cold autostart. Read either capture with
`python3 tools/check_pi_address_return.py capture.bin`.

Two independent direct SummerCart64 cold boots passed all 576 visits
each. The transfer used cartridge `0x1006bc00` and RDRAM `0x1b2800`.
The body starts at `0x801a62a4`. Measured openings were 36–39 Count
after the ACK high stamp in the fresh arms and 226–231 in the aged
arms. The phase-matched scored result gives zero fresh-minus-aged
shift for all targets.

| Body | Independent CPU clocks | Immediate-use CPU clocks |
| --- | ---: | ---: |
| No read | 5 | 5 |
| PI_DRAM_ADDR | 26–27 | 27–28 |
| PI_CART_ADDR | 26–27 | 27–28 |
| PI_STATUS | 26–27 | 27–28 |
| MI_INTR | 15–16 | 16–17 |
| Three consecutive PI reads | 69–70 | 70–71 |

The table gives the bands from the pilot. Nine of 1,152 raw samples
take three clocks more than their corresponding phase and treatment
median. All nine have a changed RI bank bit across the outer
observations. The signed archive retains those samples and their
controls. Above the five-clock dry bracket, the scored excess for
the three-read sequence is within two clocks of the sum of the
matched single-read excesses.

The selected ares stack measures 25 CPU clocks for the two independent
address reads, 29–30 for STATUS and 25 for MI_INTR. Its independent
three-read total is 69–70. Selected Mupen gives five clocks for every
bracket. Both pass the functional guards on the exact ROM.

| PAR1 artifact | SHA-256 |
| --- | --- |
| Cold mailbox ROM | `d99c0322d8fac5c1086ab8df0e1ed2b3e64bcac0ecb36414c46d761dca728edb` |
| Cold A packet | `81093022b9bb42250e96ed9e5c54dd0e097cbcbc5c7877301941307813c4c184` |
| Cold B packet | `16088a0261d76d628abecb9d122dc7d1da5a5e60b02a5f7815bcb80f197ca583` |

The reference lock, packets, signed comparisons and cold mailbox
decoder are in Accu64Validation under the cold ROM SHA-256.

The integrated ROM `ef8bbece3156c5af70364bf7d1cabe9d8e398be81ccf46208fec4892267088f4`
passed cold Default and warm ALL. Both reported 1,413 rows and 257
expected skips, with no failures or verdict changes. The reordered
`2437 2436 2438` replay also passed. The standalone dispatch measured
78.256–86.952 ms through the USB test-end marker and retained both raw
samples, including the warm repeat on the same unmodified release ROM.
The host suite completed 179 tests with 10 optional skips.

### PI offer phase control

A later reordered replay completed all 576 visits with the same
payload and IRQ witnesses. Two fresh independent triple reads took
73 and 74 CPU clocks in a cohort whose other two visits took 70.
Those two longer visits crossed an RI BANK change. The fresh-to-aged
and immediate-use comparisons failed for that cohort.

The warmed sampler now waits for an RI BANK edge before the PI
offer. The version 2 packet retains the edge Count and BANK word.
The independent cold control placed every offer 516–517 Count
after the observed edge. The fresh and aged ACK-to-open brackets
remained 36–39 and 226–231 Count. Every triple read returned to the
existing 69–70 and 70–71 CPU-clock bands. The timing bounds and
the offer, ACK, and read PCs remain the same.

## PI register pairs after DMA ACK

PRP1 (#2442) reuses [PAR1](#pi-register-returns-after-completion-and-ack)
and its pre-offer RI BANK anchor. The fixture transfers 32 bytes
from the same patterned cartridge payload, waits for raw MI.PI,
acknowledges it, and applies the 192-Count age gate. It retains
the offer at `0x801a6078`, ACK at `0x801a60bc`, first LW at
`0x801a62a4`, and a common close at `0x801a62bc`. PI, MI, payload
and neighboring guard witnesses verify that every sample follows
the same completed DMA. NTSC VI stays enabled with H_START zero.

The pair inserts zero to three NOPs before the second independent
LW. It compares STATUS→STATUS, DRAM_ADDR→CART_ADDR,
CART_ADDR→DRAM_ADDR, STATUS→MI_INTR and MI_INTR→STATUS.
The dry control has all five observation slots empty. Each register
also has a single-read control in the first slot and at each
possible second slot. The original DRAM_ADDR, CART_ADDR, STATUS
triple fills the first three slots. Five observation slots and the
neutral XOR give a seven-clock dry bracket. The Count triplets
enclose the full body, leaving the two loads uninterrupted by
instrumentation.

Each boot runs four reciprocal passes through the six Count phases.
The [VR4300 User's Manual §12.6.4](https://hack64.net/docs/VR43XX.pdf#page=311)
describes flow control for processor read requests. The register
offsets follow the [RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm).
For this particular aperture, the isolated PI reads add 22, 21
and 21 CPU clocks by phase with a three-clock period. MI adds
11, 10 and 11. The first read's cost shifts the issue phase of the
next read. The in-ROM check scores absolute and incremental pair
times at every phase, with at least three valid visits. One phase
rotation, selected from the independent head-slot STATUS controls,
accounts for the inherited alignment between CP0 Count and PI service.
The same rotation scores all other slots and read orders. In warm ALL,
the controls moved by one CPU clock relative to Count and the pairs
moved with them. The raw packet retains individual read values and
both Count halves alongside their refresh and ACK brackets.

Use `RUN 2442` for a standalone result and `RAW 2442` for its packet.

```sh
python3 tools/scope_mailbox.py select accu64.z64 prp1.z64 2442 0
python3 tools/check_pi_address_return.py capture.bin --json
```

The scoped ROM is
`4adac59fe9b06d405cc6b2510554ee8a18b491381d5ebb944145383184871d0c`.
Both direct-SC64 cold boots passed all 1,008 visits and every
absolute and incremental timing check. The PI address orders and
STATUS/STATUS agree at every gap. Phases 3–5 repeat phases 0–2.
Offers open 515–518 Count after the observed RI edge, and the
last opening stamp is 226–231 Count after the ACK high stamp.

| NOPs between reads | Second PI read at phases 0, 1, 2 | Whole PI pair at phases 0, 1, 2 |
| --- | --- | --- |
| 0 | 21, 21, 22 | 50, 49, 50 |
| 1 | 22, 22, 21 | 51, 50, 49 |
| 2 | 21, 21, 21 | 50, 49, 49 |
| 3 | 21, 21, 22 | 50, 49, 50 |

All spans are CPU clocks. The second-read term subtracts the
aligned head single from the corresponding pair. The isolated
phase schedule predicts every observed PI and PI/MI pair.
The triple is 72/71/71 clocks at phases 0–2 and adds exactly
43 clocks over its aligned head single throughout the sweep.
The residual against free-slot timing is nonzero at some phases.
It vanishes when the first-read delay advances the second issue
phase. All qualified visits stay on their phase values. The
earlier refresh-related excursions remain visible in the PAR1
packets.

The exact selected ares packet matches the functional witnesses and
has a 55–56 clock adjacent STATUS pair and a 51–52 clock adjacent
STATUS→MI pair. Hardware measures 49–50 and 39–40 respectively.
The selected Mupen returns the seven-clock dry span throughout
and records no RI BANK-edge witness. Both native configurations
complete all 1,008 visits. The archived signed comparisons retain
the actual openings and distinguish matching Count phases from
overlapping ACK-to-open brackets.

## SHP1 halfword write allocation

Two independent NTSC SummerCart64 ROM-direct cold boots with an
Expansion Pak and four neutral ports completed all 200 visits apiece.
The scoped ROM is
`e7b754d85b86eeeb8e399596d8fd27111272628088af72bb732315b9a4df88cb`.
Both guest verdicts passed, including all warm absolute checks,
empty-VI absolute load/store bands and signed allocation checks.
The raw packet hashes are
`1843934b6506842b0f17ca9415a822545d1711e72920549a2932685cb5d572b9` and
`c670f7249fd734b34c93be680023912beee377924aeaac6531bb43f2501e2ae6`.

The table gives single `SH` minus `LW`, in CPU clocks, with a common
horizontal opening bracket. The absolute sample, raw Count delta,
RI bank readings and both beam brackets remain in each comparison.
All console openings lie within the recorded +649…+683 Count
brackets from their selected VI edges. The fixed SYNC stamp follows
the final close stamp by 1–2 Count.

| Empty VI, preparation | One record | Two records | Eight records |
| --- | ---: | ---: | ---: |
| Warm destination and source | 0 | 0 | 0 |
| Invalid destination | +3…+4 | +5…+6 | +24 |
| Dirty destination alias | +2…+3 | +3…+4 | +3…+4 |
| Invalid source with warm destination | 0 | −1…0 | 0 |

The one-to-two-record increment of the signed contrast is +1…+3
CPU clocks for the invalid destination and 0…+2 for the dirty alias.
From two to eight it is +18…+19 and 0 respectively. All dirty
payload and eviction witnesses passed. Across the eight-record
visible visits, the signed contrast is +52…+69 clocks with the
invalid destination and −35…−16 with a dirty alias. Those observed
values remain timing data in the packet. The empty-VI miss grade
allows a clock at either edge of the measured contrast to cover
variation across the reciprocal cold calibration captures.

Warm three-store visits incur three extra clocks per record in
both video conditions. Moving the gaps between stores and before
the subsequent pointer read gives the same 106-clock total as the
equal-slot warm sham. These arm predictions follow the load/store
pipeline conflict in the [VR4300 manual §4.6.7](https://hack64.net/docs/VR43XX.pdf#page=111).

Both reference stacks under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
completed all 200 visits with no functional flags. For the same
empty-VI 1/2/8 lengths, ares gives −3/+2/+32 clocks for the invalid
destination and +7/+13/+49 for the dirty alias. Mupen gives zero
throughout both series. The archive retains the exact component
identities, signed comparisons and complete console packets.

The compact case passed cold Default, warm `ALL` and `SHUFFLE 1`
with 1,355 rows and 249 expected skips per batch. A targeted
`RUN 1577` took 147.50 ms including the overlay transition and
cleanup. The 88-visit packet took 126.45 ms by guest Count. The
test claims and restores AI and VI state through the guarded runner.
The batch transcripts retain the existing #817 and #1443 timing
misses with their original grades. Both values have prior
original-console reproductions. [Earlier baseline comparisons](cpu.md#mdu1-vr4300-multiply-and-divide-timing)
[Fixture and decoder](../memory.md#halfword-allocation-after-a-cached-pointer-read)

## Independent write-allocate and victim placement

The [standalone victim placement cartridge](../memory.md#independent-write-allocate-and-victim-placement)
was built with libdragon `e356bf3f56f7`. Two NTSC SummerCart64 direct
cold boots with Expansion Pak and four neutral controllers completed
576/576 arms each. The console was off for 5.026–5.030 seconds.
Every comparison retained 16 reciprocal cohorts per boot, each with
four intersecting launch brackets and the third address held fixed.

| H_START closed, dirty victim | First line | Eight lines | 64 lines |
| --- | ---: | ---: | ---: |
| `200000/300000` at +192 | −5…−1 | −128…−124 | −1,136…−1,132 |
| `200000/300000` at +512 | −4…−3 | −127…−124 | −1,135…−1,132 |
| `400000/500000` at +192 | −4…−2 | −127…−124 | −1,135…−1,132 |
| `400000/500000` at +512 | −5…−2 | −128…−124 | −1,136…−1,132 |

The table gives the two separated durations minus the two matched
durations in CPU Count. Across these four conditions the absolute
eight-line dirty times are 273–274 matched and 210–211 separated.
The 64-line times are 2,247–2,248 matched and 1,680–1,681 separated.
At +192, the warm 64-line arms take 257–258 Count and the clean
arms take 1,442–1,446 Count. With visible H_START at +512, the clean
VI-origin-by-target contrast is −194…−155 for the base pair and
−195…−156 for the Expansion Pak pair. Each comparison holds the victim address fixed. The result holds for these address pairs.

Selected ares `3b2b44684681` and Mupen `553ad084afc6` under lock
`f48b11acb7a1` pass all functional checks and yield the closed dirty
placement contrast within two Count. Both placements take 2,296–2,297
Count over 64 lines on ares and 2,264–2,265 on Mupen at the early
phases. All 48 scored absolute comparisons miss on both engines.
Ares misses 22 of the 24 signed comparisons and Mupen misses all 24.

ROM `ae895f9c25f2d6e2c20b529c52396e5085d2538d5b085f35ebfa83b3101221a0`
indexes the validation archive. It retains the original and integrated
packet identities, all Count and address observations, direct console
USB frames, and both reference emulator receipts. The full default
cold batches from baseline `52ec983` and candidate `c5e9873` matched
all 873 outcomes by ID. Both existing phase and origin fixtures
retained byte-identical loadable ELF segments.


### Word-store victim spacing

The [WVS1 #1472:1 profile](../memory.md#word-store-victim-spacing)
uses scope ROM
`ad47378b67fc9f2237d80984ab67386c61b1bee7cb457c35f00a61e458540484` from candidate ROM
`b25032a5038bcf7feb499f4ae2db8453a3f2c92df743fec2ee17e517a582fd8c` at source revision `686d062`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 160 visits each.
Their raw packet hashes are
`4d78a127f2d4a7650e5c534641e1955c79db3184dd139e768d362eadcd950cc2` and
`697aa9a6086214ef162df242efb272900b191dcef62c32bcc01d5489345cfefe`.

With closed H_START and zero padding, the first dirty allocation
takes 23…24 Count across both placements. The 64-store issue span is
2244 Count with the nearby victim and 1677 with the other-region
victim, a signed far-minus-near difference of -567 Count.
The nearby train stays on its plateau through 16 slots and first
lengthens at 24, to 2294…2295 Count. The other-region train first
lengthens at 16 slots, to 1726…1727 Count. At 16 slots the three-hit
replacement shifts the near and far issue spans by +0 and
+92…+93 Count respectively. These timings separate the initial
allocation bracket from the cost accumulated by consecutive victims.

At zero padding, visible AA0 changes the same issue span by
+389…+399 Count near and +290…+300 Count far, using only
paired apertures with a measured intersection. The sealed ares
and Mupen builds each pass all 160 functional visits. Their
closed zero-gap far-minus-near differences are -1…+0 and +0 Count.
The packet retains the first and final store brackets, the
post-store suffix, and the settled eviction witnesses.

The address roles match the first Expansion Pak placement pair in
the original #1472. This scope fixes the destination and scanout
origin and primes the same target page after preparing either
victim. Preparation and tag reads stay outside the measured store
body. The ROM grades the calibrated closed warm and dense dirty
controls. All other timing contrasts remain in the raw data.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes and zero verdict changes. Host tests completed
165 cases with four optional scanner-dependent skips. The original
576-visit #1472 profile passed on the same cartridge. Controller
selection and optical export matched the complete 24,436-byte USB
packet. The deliberate one-row incomplete cold profile matched
all 332 exported bytes.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`812cb1e2270b2e7492b0cf42571a405882e22cfb47ac6f25d5592d12cc7aec8d`.
The scoped ROM, ELF, raw packets and signed comparison are under
`Accu64Validation/runs/ad47378b67fc9f2237d80984ab67386c61b1bee7cb457c35f00a61e458540484/`.

### Paired word-store write allocation

[WPS1 #1472:2 and Default #2434](../memory.md#paired-word-store-write-allocation)
were built at `1269fe0b` with libdragon `e356bf3f56f7`.
Two independent direct-boot SummerCart64 runs on an NTSC Expansion Pak
completed all 76 visits and passed the in-ROM timing checks. The scoped ROM
SHA-256 is `5bf7c48f79edde02729ae5439744cba7d1a5bfedfcc4444c2909d9e5d338f948`.
The raw packet hashes are
`36128e8b1400f4bb676497709fef853d6385d5cd789eb00207bf1662af251372` and
`8a771f8ebdb40baf1e58f156c2d481e1835f1ce8477cb3e5e13488b0056d5bbd`.
Both boots used four neutral controllers and at least 61 seconds off.
The loop PC was `801d018c` and the stack top `a01d1000` in all visits.

All issue brackets opened within +515…+547 Count from the halfline-384
edge, with an intersection for every reciprocal pair. The table uses
those pairs. The first two columns of timings combine both store orders.
The signed columns compare forward with reverse within each pair.
All values are CP0 Count ticks.

| Lines | AA0 near dirty issue | AA0 far dirty issue | Near order contrast, AA0 | Near order contrast, AA3 |
| ---: | ---: | ---: | ---: | ---: |
| 64 | 2,250…2,251 | 1,683…1,684 | 0…+1 | −1…+1 |
| 256 | 9,177…9,184 | 6,862…6,870 | 0…+6 | −2…+12 |
| 512 | 18,361…18,369 | 13,711…13,719 | −7…+6 | −1…+11 |
| 1,024 | 36,736…36,738 | 32,075…32,083 | −1…+2 | −1…+12 |

The paired far-minus-near contrast is −567 Count at 64 lines,
−4,656…−4,644 at 512 and −4,662…−4,655 at 1,024. Both
placements recycle their own dirty writes after line 512. The clean
near-alias control takes 6,643…6,651 Count at 256 lines. Warm controls
take exactly seven Count per line with at most one Count of endpoint
rounding. The data rule out an accumulating half Count per line due
to store order in this setup. The SYNC bracket spans one Count, followed by a
19-Count far read or a 22…23-Count near read at 64 lines. The
suffix-order contrasts stay within one Count in the full sweep.

Calibration retains both unscored surveys and the first scored boots.
The surveys attempted to distinguish valid clean and dirty tags by
Index Load Tag. The VR4300 reports the valid encoding for either, so
the qualified test checks residency and verifies the load-only or
marker-store preparations with data and tag witnesses. The first scored
boots reproduced the issue and suffix bands, and reversed some of the
observed signed order contrasts. The final in-ROM order check bounds
the magnitude. It retains the individual absolute bands and all signed
samples. See [VR4300 User's Manual §5.4.8](https://hack64.net/docs/VR43XX.pdf#page=155).

On the exact scoped ROM, both sealed engines completed all 76 visits
with zero functional flags. Ares reported zero near/far contrast at
every length. Mupen reported −1…0 Count. Both missed the calibrated
absolute timing, and Mupen's ordered near read at 64 lines took one
Count. Their lock SHA-256 is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.

The integrated ROM SHA-256 is
`6db92a206e935f4386e7c126389a2cb33fc4237a84c142c3b85ab90ed7527b9b`.
Cold Default and warm ALL each completed 1,409 rows with no unexpected
results. The reordered `500 2434 501` sequence and the standalone
12-visit #2434 run passed. The targeted run took 158.377 ms from
the USB command through test end, including overlay setup and guarded
cleanup. The host suite ran 178 cases with nine optional skips.

The addressed handoff SHA-256 is
`561d2afcd0690e22be280899c17e1f77d93237d9e2478f78cb8808b7711a3422`.
The ROM, ELF, exact component receipts, packets and phase-matched
comparisons are under
`Accu64Validation/runs/5bf7c48f79edde02729ae5439744cba7d1a5bfedfcc4444c2909d9e5d338f948/`.

### Isolated store after a target-page prime

[ISP1 #1472:3 and Default #2435](../memory.md#isolated-store-after-a-target-page-prime)
were built at `e4e2b1c1` with libdragon `e356bf3f56f7`. Two independent
SummerCart64 direct boots on an NTSC Expansion Pak with four neutral
ports passed all 88 visits. The scoped ROM SHA-256 is
`30db4c92b3559d9ed66db162a8bf5fcf8c79eea2e17ff2d830d66edad4ea434f`.
The raw packet hashes are
`06d3c291a20fd28a07b58a5beea9e63e42f74a1026fc42c33b74352222a75779` and
`aa724238c5d052cac8b6df053364e4c13aa2e60bfa69fabdfea18fe25e7cb968`.
Both boots kept the console off for at least 61 seconds.

The store and successor PCs were `801d0274` and `801d0688`.
Common read issue opened +515…+547 Count after the halfline-192
edge, final prime issue +553…+585, and store issue +575…+607,
including the uncertainty in the observed edge. The last RI reads
closed by +793 Count. The beam and RI bank snapshots agree at the
ends of every measured aperture, with both initial bank values
represented equally. The early bank-poll survey timed out on the
second physical visit and the first Mupen visit. The qualified
aperture takes its phase from VI and keeps RI observations outside
the timed memory sequence.

| Prepared state | Store after same page | Store after adjacent page | Immediate refill | Aged refill | Three-store tail |
| --- | ---: | ---: | ---: | ---: | ---: |
| Warm target | 1 | 1 | 19 | 18…19 | |
| Clean near or far | 19…20 | 23 | 18…19 | 18…19 | |
| Dirty near | 19…20 | 23 | 27…28 | 18…19 | 104…105 |
| Dirty far | 19…20 | 23 | 23…24 | 18…19 | 77…78 |

All entries are CP0 Count. The immediate and aged openings follow
the first store's closing stamp by 1…2 and 129…130 Count.
For dirty victims, switching to the adjacent prime adds +3…+4 Count
at the store. SB minus SW is −1…+1 Count in the matched dirty pairs.
With the same-page prime the immediate far-minus-near SW contrast
is 0…+1 Count at the store and −4…−3 at the successor. The SB
contrasts are zero at the store and −4 at the successor. The SW
contrast at the aged successor is −1…0 Count and the same-page
three-store SW tail gives −27 Count. These comparisons
retain the paired opening intervals and use the original 64-line WVS1
and paired WPS1 as independent long-stream controls.

The ROM grades the absolute prime, store, successor and suffix
intervals and the matched page, victim, spacing and width contrasts.
It checks phase intersections before grading a pair. On the exact ROM
both sealed engines finish all 88 visits with zero functional flags.
Ares measures 25…26 Count at the first dirty store under either
prime, and Mupen measures 24…25 Count. Ares measures 27…28 Count
for the immediate dirty refill at either placement, and Mupen
measures 35 Count. The far-minus-near three-store contrast is
−1…+1 Count in ares and zero in Mupen for the same-page prime.
The sealed reference lock SHA-256 is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.

The first integrated ROM `547980aa93c123e11a098621e26db3f9fcdb7fbee540d67295bf9c946ec1fa16`
returned skip `0x080f` at cold #556 and matched in warm ALL. All
four ports responded, and the skip came from an unsupported type
in the untimed INFO preflight. The burst fixture now uses the
existing controller timing confirmation before accepting an
unsupported type. The first integrated transcript and its ISP1
packets remain in the calibration archive. [SI burst fixture](../si.md#si-read-burst-timeline)

The final integrated ROM SHA-256 is
`aa9b33ad033d2f389cad76620817d44bcd6a784a7b53bb4dd9e71ff00143462b`.
Cold Default and warm ALL passed all 1,410 rows with no unexpected
results. Both batches and a separate `552 553 554 555 556 557 558`
replay passed the SI burst group with all four controllers at #556.
The compact ISP1 test passed the reordered `500 2435 501` sequence
and all 24 standalone visits. The standalone command took 120.090 ms
through test end, including overlay setup and guarded cleanup.
Host checks ran 178 cases with nine optional skips.

The handoff SHA-256 is
`b86e5ca32d58f8ddfdcded8a7d1fbda984b7756a95178be4d6f7352767b855f2`.
The scoped ROM, ELF, raw packets, native receipts and signed
comparisons are under
`Accu64Validation/runs/30db4c92b3559d9ed66db162a8bf5fcf8c79eea2e17ff2d830d66edad4ea434f/`.

## Cached byte stores under AA scanout

ROM `329d9c000f34c5b2fd358ae229d8fa1d4b50ccd6d469f6ebf66938449b4c91d0`
was built at `0b88bca` with libdragon `e356bf3f56f7`. Two independent
NTSC SummerCart64 direct cold boots used an Expansion Pak, four neutral
controllers and 5.025–5.029 seconds off. Both completed 96 arms. Target,
victim and guard checks passed, including both backing tags sampled
after victim preparation. The hardware retained every requested VI
control bit. The sampled edge was 198→200 in all arms.

| Dirty byte stores | N64 Count | Selected Mupen | Selected ares |
| --- | ---: | ---: | ---: |
| H_START zero | 28,800–28,802 | 28,420 | 28,932 |
| Visible AA0 | 31,100–31,111 | 28,420 | 31,236 |
| Visible AA1 | 28,802–28,815 | 28,420 | 28,932 |
| Visible AA0, dither filter off | 31,110–31,111 | 28,420 | 31,236 |

| Same-visit AA0 minus H_START zero | N64 Count | Selected Mupen | Selected ares |
| --- | ---: | ---: | ---: |
| Clean bytes | +2,723…+2,770 | 0 | +1,280 |
| Dirty bytes | +2,298…+2,311 | 0 | +2,304 |
| Dirty dense words | +2,001…+2,014 | +7,154…+7,155 | +2,048…+2,049 |
| Dirty words, 96 NOPs | +100…+114 | 0 | +2,304 |

Dirty byte AA0 minus AA1 is +2,285…+2,308 Count. Clearing the dither
filter in visible AA0 changes that kernel by −1…+10 Count. The physical
dirty AA0 first and second 4 KiB cuts take 15,541–15,553 and
15,558–15,560 Count. The separate SYNC bracket is 2 Count in all arms.
These intervals apply to the measured issue schedules and VI phase.

Selected native components use lock `58c3e0c7bccb`, Mupen identity
`c14e7f67ba99` (core `051204956e66`) and ares identity `d8fd64327938`
(executable `e6ce4fd2593f`). Both pass setup and data checks and miss
timing contrasts. The opt-in Mupen core `8e73ab0dae99` (manifest
`cb91e82115cf`) takes 31,225 Count on the dirty visible AA0 byte arms,
including with the dither filter off. Its other 88 totals move by at
most 1 Count from selected Mupen. The trial improves the visible
absolute time and leaves the dirty-byte AA0-minus-blank contrast
494–507 Count above the physical interval.

[Fixture and decoder](../memory.md#cached-byte-stores-under-aa-scanout).
The validation archive under the ROM hash retains the ELF, both raw
SC64 USB packets, three native packets and component receipts, signed
per-visit measurements and the complete default startup transcripts.

The full default startup gate compared `6209a65` (ROM
`51e09f88c117bddf5edf7d3a15de1f1d77491df93e2cbab1b68effb1a805230a`)
and `0b88bca` (ROM
`115ba43b7bd28de587b2983f3f0f8f2d10a6a18ae88178d0259fe941bc4f580f`)
on independent cold boots with the same setup. All 872 outcomes match
by ID. Both transcripts have 373 expected values, 145 timings in range,
284 observations, 69 documented skips and one expected BREAK.

## Hit Writeback Invalidate D, SYNC and uncached stores

Standalone ROM
`4855aa6c644f1532d3034fdedef813a658fcca3590bf64f0fa7b62a2c9497080`
passed all 2,304 data arms across three independent cold direct
SummerCart64 NTSC boots with an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. The cached bodies
share address `8003B240`. The unshifted lines are at physical
`0AEAF0` and `062BF0`, which use distinct cache indices. The
separate placement adds 16 to both addresses.
[Fixture and decoder](../memory.md#hit-writeback-invalidate-d-sync-and-uncached-stores)

The opening Count sample followed the beam anchor's upper
timestamp by 2,083–2,202 Count. The post-body
beam read still saw halfline 4 or 114 as requested. Both
windows ran visible and H_START zero. Every selector request
matched, and the Count and half stamps give a 20-CPU-cycle
selector-to-opening advance. All six opening phases occurred
in every cohort.

The first two cold boots gave the following exact Count
table. The independent third boot repeated it in every arm.

| Resident lines | Short, half 0 | Short, half 1 | Full, either half | Dirty minus clean |
| --- | ---: | ---: | ---: | ---: |
| Both clean | 10 | 9 | 11 | +0 |
| Dirty left | 12 | 11 | 13 | +2 |
| Dirty right | 12 | 11 | 13 | +2 |
| Both dirty | 14 | 13 | 15 | +4 |

The full-minus-short contrast was +1 Count at opening half 0
and +2 at half 1. The phase-matched visible-minus-blank and
shifted-minus-unshifted contrasts were zero in this schedule.
The Count bracket covers the instruction sequence. Separate
backing reads verified both dirty writebacks, the full-arm
store values, and the unchanged clean tails. Reloads and guards
passed independently. The packet also retains DPC cursors and
raw device state.

The exact-ROM ares executable `c2f77240a7e0` and Mupen core
`6844ca45ae9e` both passed the data checks and missed all
768 Count results. Ares shows +20 Count for either single
dirty line and +40 for both, relative to clean. Its signed
deviations from silicon are −6, +12 and +30 Count for zero,
one and two dirty lines. Mupen shows zero dirty-minus-clean
throughout and deviations of −6, −8 and −10 Count. Mupen
also had one selector-to-opening transition that differed
from its other visits.

The original warmup-to-stage setup-clock reports are
separate observations. Their blank dirty-minus-clean
difference was +7 to +8 Count on X7 and SC64 and +19 to
+20 on the two ares builds. The visible comparison gave
−50 to +68 on hardware and +19 to +22 on ares. The
ROM-indexed archive retains these receipt identities
alongside the new raw packets, beam and phase brackets,
data witnesses and native comparisons.

### CACHE-only and NOP timing controls

The two standalone controls reproduced the original
qualification's cache and instruction addresses. Each
completed all 768 functional, Count and phase checks in
an independent cold direct SummerCart64 capture. The
rebuilds matched the captured ROMs byte for byte.

| Resident lines | NOP, halves 0 / 1 | CACHE pair, halves 0 / 1 | CACHE pair minus NOP, either half |
| --- | ---: | ---: | ---: |
| Both clean | 4 / 3 | 10 / 9 | +6 |
| Dirty left | 4 / 3 | 12 / 11 | +8 |
| Dirty right | 4 / 3 | 12 / 11 | +8 |
| Both dirty | 4 / 3 | 14 / 13 | +10 |

The original short CACHE/CACHE/SYNC bracket and the CACHE
pair had the same Count in every matched phase and geometry.
The unchanged full timed body reproduced its original
11 / 13 / 15 Count bands in both control captures.
The controls check backing data and invalidation after the
untimed CACHE/CACHE/SYNC protocol.

The NOP ROM is
`30b378fe226555421f96996b4e22341b3bb3a6dcdf84cfa2b23067febbfc8117`
and the CACHE-pair ROM is
`6df6a190a9349c861356761652d6d24ae0cf68a94026849cd4a820e923fce122`.
Their binary USB records contain the raw Count, phase and
backing words. Separately, scoped ares and Mupen research
trials matched all 768 Count results on the original
cartridge. The Mupen trial retained its separate phase
selector alias.

[Fixture and decoder](../memory.md#same-layout-short-body-controls)

## Cached word-pair issue

Two independent cold SummerCart64 direct NTSC boots of
`8a2ca80eb7d4e08973911ea4973432c037c14c48fa0f7062fd81753426e4148e`
passed all 96 data and timing arms. Both used libdragon
`e356bf3f56f7`, an Expansion Pak and four neutral controllers.
The exact linked arena is `80027480`, one D-cache index period
above the research cartridge's arena. The paired code uses
the same alignment and runs 64 two-operation, two-NOP groups.

| Adjacent pair, 64 repetitions | Absolute Count | Adjacent minus spaced |
| --- | ---: | ---: |
| Integer control | 128 | 0 |
| Independent LW→LW, separate lines | 129 | 0…+1 |
| Independent LW→LW, same line | 128–129 | −1…+1 |
| Independent LW→SW, separate lines | 129 | 0…+1 |
| Independent LW→SW, same line | 128–129 | 0…+1 |
| Independent LW→SW, same word | 128–129 | 0 |
| Dependent-address LW→LW | 160–161 | +31…+32 |
| Dependent-data LW→SW | 160–161 | +31…+33 |
| SW→LW, separate lines, same line or same word | 160–161 | +31…+33 |
| SW→SW, separate lines | 160–161 | +31…+33 |

All spaced intervals fall within 128–129 Count. The checker
uses the pooled absolute bands and allows one Count of
endpoint phase rounding on the signed contrast. Loaded tags,
both potentially written words, same-line neighbors and all
backing words matched.

Under lock `5e19a1ab18a1`, Mupen build `3911fe1f1f69`
and ares `3b2b44684681` both pass all functional checks.
Mupen misses 20 timing pairs across the five independent
load-first cases, and ares misses 12 across the three
independent load/store placements. Their affected adjacent
intervals are +31…+33 Count slow by corresponding visit.
The archived Mupen topic `08a22e0d5db7`, core
`b51c6fa25491` in build `c7d4514564e8`, passes all 96
absolute intervals and all 48 signed contrasts on this ROM.

The supplied research cartridges `bcbc9104` and `048bf653`
retain their own two cold packets per ROM. The integrated
matrix reproduces the extended cartridge's pooled timing
bands and uses distinct store tags to verify same-word
read-before-write and write-before-read.

Cold default runs at `43ae39a` and `177b5fd` match all 873
outcomes by ID. The default load images differ only in the
displayed Git revision.

The exact ROM, linked instruction checks, USB wires, native
build pins and signed comparisons are archived under
`Accu64Validation/runs/8a2ca80eb7d4e08973911ea4973432c037c14c48fa0f7062fd81753426e4148e/`.
[Fixture and decoder](../memory.md#cached-word-pair-issue)

### Same-word load pairs

Both direct SummerCart64 NTSC cold boots of extended ROM
`d012ba14f729830a3e5fc4b53fe86c28a05d2e2cfbb354ba8e69b358681851c9`
passed all 120 arms. Each used libdragon `e356bf3f56f7`, an
Expansion Pak and four neutral controllers. The original
24 timed functions retain identical addresses and instruction
bytes. The 24 added arms share the same physical arena and
keep separate loaded registers and backing checks.

| New case, 64 pairs | Adjacent Count | Spaced Count | Adjacent minus spaced |
| --- | ---: | ---: | ---: |
| NOP→LW, same-word control | 128–129 | 128–129 | −1…0 |
| LW→LW, shared base register | 128–129 | 128–129 | −1…0 |
| LW→LW, two equal base registers | 128–129 | 128–129 | −1…+1 |

Selected ares `3b2b44684681` passed the added scope. Selected
Mupen `3911fe1f1f69` and the archived `08a22e0d5db7` topic
both take 160–161 Count in the adjacent LW→LW arms and miss
all eight added LW→LW timing pairs. Both match the new NOP and
spaced controls. The topic still passes the original 96
intervals and 48 signed contrasts.

The independent `e3e7ce1b` receipt measures 2,305 Count for
the older 512-iteration same-word loop on hardware and 2,561
for both Mupen builds. The added scope uses its own measured
64-pair bands.

Cold default runs at `dcb2c59` and `987ecd9` match all 873
outcomes by ID. The default load images differ only in the
displayed revision.

Exact pins, captures, the linked instruction comparison and the older receipt are in
`Accu64Validation/runs/d012ba14f729830a3e5fc4b53fe86c28a05d2e2cfbb354ba8e69b358681851c9/`.
[Fixture and decoder](../memory.md#same-word-load-pairs)

### Mixed-hit load pairs

Two direct NTSC SummerCart64 cold boots of
`4c0bb5d96740156cbd2243308134526606bd559c9dcceab598f4b5849fa093f2`
passed all 320 arms each. Both used the Expansion Pak, four
neutral controllers and libdragon `e356bf3f56f7`. Every timed
opening was 3–5 Count after its deadline. Data, resident tags,
dirty backing publication and guards passed. The dependent XOR
closing stamp followed the pair's closing stamp by 1 Count
in every physical arm.

The table pools both boots. It gives independent
adjacent-minus-spaced Count, with the queued column limited to
intersecting beam and PCM age brackets. Both queued samples
read AI_LEN 448 during the timed window.

| Residency | Quiet signed Count | Queued signed Count |
| --- | ---: | ---: |
| Both hit | −1…+1 | −1…+1 |
| Miss→hit, clean victim | +1…+2 | 0…+2 |
| Miss→hit, dirty victim | −36…+2 | 0…+2 |
| Hit→miss, clean victim | −38…0 | −1…+1 |
| Hit→miss, dirty victim | 0…+1 | 0 |

Quiet independent adjacent pairs took 2–3 Count with both
hits, 25 Count with a first miss and 23 Count with a second
miss. The three spaced tails in the quiet column were 51
and 61 Count for the first-dirty cell at visit 3 in the two
boots and 61 Count for the second-clean cell at visit 4 in
the second boot. The other quiet independent spaced
pairs took 2–3 Count with both hits or 22–24 Count with
one miss. The raw
tails remain part of the bands. Their cause is open.

The dependent-address comparison retains the same addresses
and instruction count. With queued AI the matched dependent
minus independent differences were −1…+1 for first-miss
pairs and 0…+2 for second-miss pairs. Across all schedules,
71/80 and 67/80 queued adjacency contrasts and 64/80 and
72/80 queued dependency contrasts had overlapping measured
openings in the two boots.

Under lock `1bddc81c646a`, selected ares executable
`be161b0ad9d9` and Mupen core `b51c6fa25491` pass all
functional checks. Both take 26–27 Count on all quiet
mixed-hit pairs and do not reproduce the three spaced tails.
Ares has matching queued openings for most individual
pairs, with independent second-miss times +3…+4 Count late
in those comparisons. Mupen reads AI_LEN 456, so its
queued timings are same-schedule observations.

Cold default runs at `25004ef` and `f1cd56a` match all 873
outcomes by ID. The default load images differ only in the
displayed revision. The existing same-word ROM rebuilds byte
for byte. The exact cartridge, raw SC64 captures, native packets, earlier
setup scout and signed timings are archived under
`Accu64Validation/runs/4c0bb5d96740156cbd2243308134526606bd559c9dcceab598f4b5849fa093f2/`.
[Fixture and decoder](../memory.md#mixed-hit-load-pairs)

### Cached byte-pair issue

The independent ROM
`92be4c1980f92ac8833184751e58454397ff1586fb46c33dd8155f95d32d672a`
passes all 104 repeated and 192 single-pair arms on each of two
cold direct NTSC SummerCart64 boots. Both boots used libdragon
`e356bf3f56f7`, an Expansion Pak and four neutral ports. The data
checks verify the signed LB results, each big-endian store lane,
the hot stack-word result, D-cache tags, victim writeback and
untouched backing. VI was settled and stopped, with other devices
idle. The word-pair and mixed-hit cartridges rebuild byte for byte.

The table pools both direct captures over each 64-pair body.
The three linked integer and word-pair controls agree with
their qualified absolute timing. The timed instruction
words match the parent controls.

| Repeated pair | Adjacent Count | Spaced Count | Adjacent minus spaced |
| --- | ---: | ---: | ---: |
| Independent signed LB→LB, all four direct placements | 128–129 | 128–129 | −1 to +1 |
| Independent signed LB→LB, cached alias | 128–129 | 128–129 | −1 to +1 |
| Dependent-address LB→LB, same alias | 160–161 | 128–129 | +31 to +33 |
| Warm SB→LW, all four byte lanes | 160–161 | 128–129 | +31 to +33 |

At the cached alias, dependency adds 31–33 Count to the
adjacent schedule and −1 to +1 Count to the spaced schedule.

The single-pair closing brackets cover the first pair and the
separate consuming XOR. Both opening Count halves occur in
each residency and spacing group. The table gives the normal
measurements from both boots. Each of the listed CPU-cycle
durations is exact over the other 383 single-pair observations.

| Store destination | Adjacent Count / CPU cycles | Spaced Count / CPU cycles |
| --- | ---: | ---: |
| Warm | 3 / 6 | 2–3 / 5 |
| Cold with a clean victim | 25–26 / 51 | 25 / 50 |
| Cold with a dirty victim | 25–26 / 51 | 25 / 50 |

One dirty spaced arm in cold boot B (visit 1, byte lane 3,
zero-based) takes 60 Count, or 120 CPU cycles. The signed
adjacent-minus-spaced contrast for that pair is −34 Count.
The opening and closing triples reconstruct cleanly, and
the victim publication and all data checks pass. The extra
70 cycles are within the timed pair bracket. This observation
is retained alongside the other 63 dirty spaced visits.

Under lock `610540fd6873`, both selected engines pass the data
checks and overcharge the four direct independent LB forms.
Against corresponding hardware visits, ares `be161b0ad9d9`
is +31 to +33 Count and Mupen core `909f72251692` is
+32 to +33 Count. Ares also overcharges the translated
independent pair by +31 to +33 Count and matches the
dependent pair within one Count. Mupen matches the
translated independent pair within one Count and runs the
dependent pair 31–32 Count early.

Both engines reproduce the warm SB→LW results. For the
regular cold single-pair observations, ares measures 52 CPU
cycles in both schedules, +1 adjacent and +2 spaced.
Mupen measures 53 adjacent and 52 spaced, +2 in either
schedule. Both replay the 120-cycle spaced hardware arm
at 52 cycles.

Raw Count, signed comparisons against both boots, exact emulator
pins and linked instruction bytes are in
`Accu64Validation/runs/92be4c1980f92ac8833184751e58454397ff1586fb46c33dd8155f95d32d672a/`.
The cold default batches for `5917925` and `0e50f72` match
all 873 stable IDs. Their loaded images differ only in the
displayed revision.

[Fixture and decoder](../memory.md#cached-byte-pair-issue).

### Cacheable TLB byte copies

Standalone ROM
`358ce855873bab39731dd18a9c02f338a24d85d2b230ff8bef2199d0f932f059`
completed 288 arms per boot on two independent direct NTSC
SummerCart64 cold boots with an Expansion Pak and libdragon
`e356bf3f56f7`. The guest makes no controller requests.
All 144 direct/translated pairs per boot have intersecting
beam-relative opening brackets. Every source/target index
and TLB tag, copied byte, pointer, dirty victim backing value
and guard passed.

The closed-scanout 2,044-byte disjoint-index arm gives the
following raw Count intervals pooled across both visits,
halflines and cold boots. The last column is a signed
per-visit difference.

| Source preparation | KSEG0 loop | TLB loop | TLB minus KSEG0 |
| --- | ---: | ---: | ---: |
| Warm | 7,154–7,155 | 7,154–7,155 | −1 to +1 |
| Cold | 9,481–9,503 | 9,482–9,500 | −3 to +2 |
| Dirty alias victim | 10,026–10,041 | 10,024–10,041 | −17 to +1 |

For the 12-byte warm disjoint-index arm both views take
42–43 Count across both display apertures. At 2,044 bytes,
a cold source adds 2,326–2,348 Count with H_START zero
and 2,428–2,444 with visible scanout. A dirty alias adds
another 524–560 and 819–928 respectively. SYNC takes one
Count in every loop. Explicit destination writeback and
invalidation is bracketed separately. For the long closed
disjoint-index cold arm it takes 1,405–1,408 Count.
For the same-index cold holdout, KSEG0 and TLB each take
about 114.4k Count with H_START zero. Their paired
translation contrast is −30 to +7 Count.

The exact selected ares executable `be161b0ad9d9`
(source `07f7bfc`) and Mupen build `a4e2fd6` (core
`909f72251692`) pass every data and residency witness
under lock `610540fd6873`. With closed scanout and a
2,044-byte cold source at disjoint indices, the eight
matched TLB samples give ares +659 to +677 Count
(+0.322 to +0.331 per byte) and Mupen −2,346 to
−2,327 (−1.148 to −1.138 per byte) against N64.
Mupen's TLB cold copy takes 7,154–7,155 Count, within
its warm range. Its signed same-index cold view difference
is −116,186 to −116,185 Count. The archive retains all
visible phases, writeback intervals and signed native
comparisons independently of the game traces.

Exact CPU and cart pins, raw packets and the prior
title evidence digest are in
`Accu64Validation/runs/358ce855873bab39731dd18a9c02f338a24d85d2b230ff8bef2199d0f932f059/`.
The complete cold batches for `0441da8` and `38a317d`
match all 873 test IDs, with only the displayed revision
changing in their loaded images.

[Fixture and decoder](../memory.md#cacheable-tlb-byte-copies).

#### Short line-boundary sweep

Two independent direct NTSC SummerCart64 cold boots of
`5b8c54c8a76742cb3b8c554fd7cc7c2bf021e6f6af02b1688d80e699d538aef5`
with an Expansion Pak passed all 312 TBC2 arms per boot. Each boot has
156 same-index versus separate-index pairs and 48 length-step comparisons
with intersecting beam-relative openings. The same build's TBC1 holdout
passed all 288 arms on a separate cold boot.

The table gives the signed change in same-index minus separate-index
Count as the copy grows by one byte. It pools both address views and
both reciprocal visits from the two TBC2 boots.

| Length change | Warm source | Cold source | Dirty victim |
| --- | ---: | ---: | ---: |
| 11 to 12, within line | +51 to +52 | +51 to +54 | +51 to +53 |
| 12 to 13, next line | +18 to +20 | +25 to +28 | +33 to +36 |
| 27 to 28, within line | +51 to +52 | +51 to +53 | +51 to +53 |
| 28 to 29, next line | +18 to +20 | +26 to +28 | +33 to +37 |

Both pinned references pass the guest timing shape and functional guards.
For cold-source boundary steps, the signed native-minus-console result is
−9 to −5 Count in ares and −8 to −6 in Mupen. With 32 bytes at the
same indices, their loop spans exceed the console by 36 to 45 and
35 to 45 Count, respectively. These comparisons use intersecting openings.

Raw packets, decoded signed comparisons, the scope ROM and ELF, and
exact native identities are in
`Accu64Validation/runs/994d87bfd7b747bca864f608af32ec2d3cdcb108ab79c3f37afbb7d8d48f38ca/`.
The handoff revision SHA-256 is
`cc7a0ac832a7960620c275f3ca2c67b6035b3bee5be6210640d7b7d915656875`.

#### Warm byte-copy line-rate sweep

Two independent direct NTSC SummerCart64 boots of
`f7105798bd40ff222b45d0b4e150a44e833af6e6cccbe1cc103f2871911d4211`
passed all 80 TBC3 arms each with an Expansion Pak. All 36 steps per boot
have an intersecting opening across both lengths and both index layouts.
The 12-byte same-index span is 636 Count at the original launch and
635 Count at the later launch.

The table gives the increase in same-index minus separate-index Count
per added 16-byte line. The common measured opening brackets are
515–549 Count for the early steps at the original launch and
1,027–1,062 for the corresponding later-launch steps.

| Length step | Launch +512 | Launch +1,024 |
| --- | ---: | ---: |
| 12 to 28 | +799 to +800 | +798 to +800 |
| 28 to 44 | +799 | +852 to +868 |
| 44 to 60 | +863 to +866 | +799 |
| 1,020 to 2,044 | +815.578 to +815.625 | +815.578 to +816.016 |

The early extra cost changes steps when the launch moves. The final
64-line interval stays within 0.44 Count per line across both
launches. Both pinned references pass the copy and backing checks,
with roughly +822 Count per line across the sweep. They fail the
physical early-to-late growth check.

The archive
`Accu64Validation/runs/61864372721302ac339a6ef7269c69470276c51cdb6a3044c9ee394d6aa2c7a2/`
retains all signed intervals, launch bands, raw packets, scope ROM and
native component identities. The handoff SHA-256 is
`7642a3f7fd56bd145a137a8c329aad8050f7d677f22a834c08f2f75676327f11`.

#### Cold and dirty byte-copy gate crossing

Two independent direct NTSC SummerCart64 boots of
`7c4fc8fd80a13524122b5b61be998672843dacfed0dc6fedd8686a64554ab9a0`
passed all 504 TBC4 arms each with an Expansion Pak. Each paused
visit restored the RI register within 5,258 Count and waited at
least 2,109,378 Count before proceeding. The 2,044-byte control
ran with refresh enabled and the passing vertical window.

The table gives the signed increase in the same-index penalty
from 44 to 60 bytes at +512 and from 28 to 44 bytes at +1,024.
The three effect columns subtract the corresponding result with
V_START closed and refresh paused. Each contrast uses intersecting
measured openings over both lengths, both index layouts and all
four gate states.

| Launch | Preparation | Both gates off, Count | Refresh alone | Passing V_START alone | Both gates |
| --- | --- | ---: | ---: | ---: | ---: |
| +512 | Warm source | +798 to +804 | +30 to +36 | +22 to +27 | +62 to +65 |
| +512 | Cold source | +806 to +807 | +28 to +31 | +13 to +23 | +51 to +55 |
| +512 | Dirty victim | +813 to +817 | +26 to +41 | +17 to +20 | +56 to +60 |
| +1,024 | Warm source | +798 to +800 | +31 to +40 | +13 to +29 | +53 to +69 |
| +1,024 | Cold source | +805 to +806 | +30 to +39 | +13 to +24 | +58 to +63 |
| +1,024 | Dirty victim | +815 to +817 | +27 to +41 | +12 to +15 | +49 to +53 |

Across boots and visits, the openings share 516–547 and 1,028–1,059
Count, respectively. The extra step appears with warm lines as
well as cold lines and dirty victims. The signed joint effect less
the two individual effects ranges from −3 to +20 Count across
cohorts. The 2,044-byte same-index copy spans 111,293–111,313 Count
warm, 114,501–114,588 cold and 116,190–116,246 with dirty victims.
SYNC takes one Count and explicit writeback takes 1,343–1,414
Count across those same-index arms.

Both pinned reference engines pass all 504 functional witnesses
and overlap all 24 selected console cohorts per engine. The
reference full-minus-neither contrast is −2 to +1 Count on ares
and −3 to +2 on Mupen, against +49 to +69 on hardware. Both fail
the timing grade. The archive retains separate signed native
and hardware records and the individual opening brackets.

The source and destination addresses match TBC3. The linked
copy body moves by 0x180 bytes. Its normalized words, including
Count marks, LBU/SB schedule, branch and delay slot, match the
original binary after resolving the I-cache warmup address.
The same-build TBC3 selector passes all 80 arms and all 36
length steps have overlapping openings.

The archive
`Accu64Validation/runs/9c19bc2cb935668335fc2b52081955334dc94981f2d96f40cf2c65b27627c90b/`
contains the packet, exact ROM, loop layout comparison and
pinned native receipts. The rechecked handoff SHA-256 is
`8324279d9f93c99a87b623e9f95d41054fc6a0b10e333e645da5b85e2c4a999c`.

## Cached zero-fill across a VI H_START write

Standalone ROM
`0c6b4bbeb69906d1d39130138c96ec86d9e28874ae0ae7ff8cae069cf88ac2ec`
passed all 72 arms on three independent cold direct SummerCart64
NTSC boots with libdragon `e356bf3f56f7`, an Expansion Pak and four
neutral ports. All backing, victim, and guard checks passed. Every
H_START write sampled raw VI_CURRENT `4` after `2`. The cursor
records issued cached stores, with final backing visibility verified
separately.

| H_START arm | Initial victims | Bytes at halfline-4 write | Store issue, Count | Final index drain, Count |
| --- | --- | ---: | ---: | ---: |
| Zero throughout | Clean | 97,024 | 599,104–599,176 | 5,464–5,528 |
| Zero throughout | Dirty | 94,208 | 605,312–605,344 | 5,531–5,538 |
| Visible throughout | Clean | 87,808 | 664,626–665,125 | 6,581–6,654 |
| Visible throughout | Dirty | 84,992 | 671,445–672,185 | 6,709–6,751 |
| Visible → zero | Clean | 87,808 | 620,251–620,474 or 676,156–676,459 | 5,532–5,533 or 6,798–6,913 |
| Visible → zero | Dirty | 84,992 | 626,638–626,876 | 5,525–5,530 |

With dirty victims, closing shortened the full store interval by
44,807–45,431 Count versus the matched visible arm. The third
64 KiB took 151,429–151,442 Count with closure and
151,434–151,439 with the aperture already closed. The clean closing
arm had two samples around 620k and ten around 676k Count, all
with H_START read back as zero and the same issue cursor. In those
two groups the third 64 KiB took 151,451–151,481 and
175,258–175,664 Count respectively. The raw per-visit packets
preserve both groups. The optional timing grade covers the first
64 KiB and closure cursor for this arm and leaves the later portion
observational. The first two boots set the stable references and the
third passed the timing check. Immediate SYNC after store issue
took one Count in every hardware run.

Selected Mupen `5f70473` and the combined `795c577a` bundle
returned identical packets and passed the functional checks. At
the closure write they had issued 10,240 fewer bytes with clean
victims and 11,008 fewer with dirty victims. The dirty closing run
took +9,844…+10,083 Count overall versus hardware even though its
third 64 KiB was −5,520…−5,507 Count early. In the always-visible
arms its store issue was +104,975…+105,475 Count with clean victims
and +108,651…+109,392 with dirty victims. Its index drain took
1,024–1,025 Count. The decoder retains the signed issue, cursor and
drain deviations separately.

The earlier title capture observes a different zero-fill loop and
an asynchronous H_START write. Its packets are retained as
motivation. The ROM-indexed archive under
`Accu64Validation/runs/0c6b4bbeb69906d1d39130138c96ec86d9e28874ae0ae7ff8cae069cf88ac2ec/`
contains the authored ROM, raw captures, signed decoder output and
matched default-suite comparison.

[Fixture and decoder](../memory.md#cached-zero-fill-across-a-vi-h_start-write)

## First-pass cache timing under VI scanout

The three standalone ROMs use libdragon `e356bf3f56f7`. Their
loaded code differs only at the two branch displacements selecting
the extra issue slots per 16-byte line. The target, victim and
scanout buffers have the same physical addresses in all three.
The original 64 KiB-cut build reproduced its qualified ROM exactly.

| Extra issue slots | ROM SHA-256 | Direct SC64 cold boots |
| ---: | --- | ---: |
| 0 | `0cf1e6974b1cbce9947521680c6f5d3f328c86f774276e6fe684fdd152adaf04` | 4 |
| 16 | `3c904a946d8bdb2e1e5c288e323bf72037204d0fe6bae7725fcc2bdb73c88a5d` | 3 |
| 48 | `474adf833a98b7efd9bd2230f0a5177016758d96e03226f0e8ec28cd2300ded3` | 3 |

All 240 console arms passed the data, device and beam checks.
The runs used NTSC, an Expansion Pak, four neutral ports, and at
least five seconds powered off. The timing grade uses paired
first-pass Count contrasts. The first gap-zero holdout widened the
visible dirty-minus-clean range to +6,515 Count. A further cold
boot passed the updated reference, as did the independent holdouts
at gaps 16 and 48 against their respective earlier captures.

| Extra slots | First-pass contrast | N64 | Mupen `4ed92d59` | ares `7e095cd1` |
| ---: | --- | ---: | ---: | ---: |
| 0 | Clean, visible minus blank | +1,641…+1,828 | −1…+1 | +1,279…+1,281 |
| 16 | Clean, visible minus blank | +1,958…+2,100 | −1…+1 | +1,279…+1,280 |
| 48 | Clean, visible minus blank | +2,269…+2,676 | −1…+1 | +1,280…+1,281 |
| 0 | Blank, dirty minus clean | +5,740…+5,842 | +3,264…+3,265 | +5,916…+5,917 |
| 16 | Blank, dirty minus clean | +2,338…+2,434 | 0…+1 | +2,559…+2,561 |
| 48 | Blank, dirty minus clean | +2,671…+2,800 | −1…+1 | +2,560 |
| 0 | Visible, dirty minus clean | +6,316…+6,515 | +10,340…+10,341 | +6,685…+6,686 |
| 16 | Visible, dirty minus clean | +2,289…+2,402 | +6,252…+6,253 | +3,583…+3,585 |
| 48 | Visible, dirty minus clean | +2,904…+3,201 | 0…+1 | +3,583…+3,584 |

Both pinned engines passed all 72 functional arms and missed the
timing grade at each spacing. The later cuts keep the scanout
effect measurable after both arms begin replacing destination
lines dirtied by the loop. The second and third windows retain
their own signed observations. Spacing also changes the phase of
memory requests, so the comparison leaves the individual refill
and writeback service times open.

The ROM-indexed archive under
`Accu64Validation/runs/0cf1e6974b1cbce9947521680c6f5d3f328c86f774276e6fe684fdd152adaf04/`
contains the raw console wire captures, all intervals, exact
emulator packets and a verifier. The matched direct SC64 default
batches had identical outcomes across all 853 IDs.
[Fixture and decoder](../memory.md#first-pass-cache-timing-under-vi-scanout)

### First-pass VI read control

Two companion gap-zero ROMs use equal-length warmed instruction
paths at each 256-byte beam sample. One reads VI_CURRENT at all
32 samples in the first 8 KiB. The other substitutes the last
beam value for the first 31 reads. Both measure the real 8 KiB
endpoint beam and keep the usual reads for all later samples.
The cartridge payloads differ only in the selector immediate at
`0x111B8`. The extended report moves the framebuffer 384 bytes
relative to the original gap-zero ROM, equally in both controls.

One cold direct NTSC SummerCart64 boot per ROM completed all 24
arms with four neutral controllers. All data and guard checks
passed. The endpoint brackets confirmed the 32-versus-1 read
counts and launch within the measured aperture. The paired
first-pass ranges are in CP0 Count.

| First-pass contrast | N64, reads | N64, skips | Mupen, reads / skips | ares, reads / skips |
| --- | ---: | ---: | ---: | ---: |
| Clean visible minus blank | +1,971…+2,058 | +1,787…+1,894 | 0 / 0 | +1,280 / +1,280 |
| Visible dirty minus clean | +6,074…+6,097 | +6,082…+6,180 | +10,201 / +10,201 | +6,623…+6,624 / +6,608 |

The clean scanout penalty persists with the sparse observer.
The skip-minus-read interval for that contrast is −271…−77
Count across the two physical boots. Removing the reads also
changes the phase of subsequent memory requests. The original
first-pass timing grade still uses the full-observer packets.

The read ROM is `2d6f2a4836b646a6e5c6c08f56a5b4aa2b8357b6aabe221ef67274ee821dcdc7`.
The skip ROM is `a33ef9bf1b9ff49727ca8c53ef5cab3205e78bb041bf7ee1d3a790c9d41d3c4b`.
The archive under `Accu64Validation/runs/2d6f2a4836b646a6e5c6c08f56a5b4aa2b8357b6aabe221ef67274ee821dcdc7/`
keeps both ROMs, raw USB captures, endpoint brackets and
byte-identical replays on Mupen `4ed92d59` and ares `7e095cd1`.

## Cached zero-fill within one VI line

The original `bc56e4b44114337e886f66061fdd1b83b69ceee7391fb4a44b85afba965b948f`
packets reverify all 60 arms in both direct cold captures.
The reciprocal H_START cartridge
`3e795536687277c73038968b98785df07d58c38bb18b5de01d90e13d91a7b352`
passed all 120 arms per direct SummerCart64 NTSC cold boot,
with Expansion Pak and four neutral controllers. Its latest
eight-line cutoff was within +2,632 Count of the observed
beam edge. The warm 64-line store body took 257 Count in
every hardware and native arm.

| First eight lines | Original hardware | Four-gate hardware |
| --- | ---: | ---: |
| Visible minus closed, clean +192 | −1…+1 | −1…+1 |
| Visible minus closed, clean +992 | +18…+32 | +26…+32 |
| Visible minus closed, dirty +192 | +7…+8 | +7…+9 |
| Visible minus closed, dirty +1632 | +44…+56 | +50…+56 |
| Later minus earlier H_START, clean +192 | | +7…+20 |
| Later minus earlier H_START, dirty +1632 | | −22…−10 |

The two reciprocal translation effects recur with the same
sign on each boot. Selected ares and Mupen report within
one Count of zero on both translated contrasts. The
measurements establish aperture-dependent service in this
probe. They leave the individual VI fetch slots unobserved.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `099f98c9fde8f6276acd35b758c835deb1f59dda1e8627ba3430e816a3c0b758` |
| N64 B | `8fd891565e13f4e1e18f02c70b70d6ec52039ccf3a8ec8f9fd3368ee647f68a1` |
| ares | `022a794e29f6f793e594427c361fad63b82823e1956be78c9ca09e02be286f6a` |
| Mupen64Plus | `542683d07cb725896561629ba88defbbfb13a74497bd1e3d7e8b8b5d2586bb6d` |

[Fixture and decoder](../memory.md#cached-zero-fill-within-one-vi-line)

### First cached store under shifted VI H_START

Standalone ROM
`9a6386ec4fdc4bcccde8d4a04adde5ffad69342d7ca28e95f3a75e7e0f611bba`
used libdragon `e356bf3f56f7`. Both direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral controllers
verified all 408 arms. The fixed physical target, alias and
scanout origin were `02C000`, `02E000` and `02E400`.
The cache, device, backing and guard checks passed before the
first-store distribution was scored.

| Cache state and H_START | Cold A | Cold B |
| --- | ---: | ---: |
| Warm, all gates | 1 | 1 |
| Clean or dirty, closed | 24–25 | 24–25 |
| Clean, earlier | 23–32 | 23–32 |
| Dirty, earlier | 23–32 | 23–43 |
| Clean, nominal | 23–36 | 23–36 |
| Dirty, nominal | 23–36 | 23–36 |
| Clean, later | 23–39 | 23–38 |
| Dirty, later | 23–34 | 23–52 |

Counts are from the opening Count read to the read immediately
after the first SW. Every visible miss group has ordinary
samples and samples above the closed maximum. Each group has a
delayed sample paired to an overlapping closed opening. The
signed visible-minus-closed range across all groups is −2…+14
on cold A and −2…+27 on cold B. At requested Count +472,
the later-minus-nominal clean contrast is 0…+12 on cold A
and 0…+1 on cold B. The check grades the distribution and
uses both boots for the envelope. Individual phase differences
remain signed observations.

Under lock `f48b11acb7a1`, Mupen `553ad084afc6` reads 24–25
Count in every miss arm. Ares `3b2b44684681` reads 20–21 and
25–26 in the closed clean and dirty controls, and 23 and 30
respectively with all three visible gates. Both pass the
device, data and aperture checks. Their timing differences
match the separate research ROM `4c583faa39d6`. The archived
first-store evidence measures CPU progress. The independent
stream probes retain the later eight- and 64-line evidence.

The full default cold runs at `9baebac` and `22a76bf` match
all 873 outcomes by ID. The existing phase, origin and victim
cartridges have byte-identical loaded ELF segments. The
default-suite load images differ only in the displayed revision.

The exact ROM, both cold wires, signed phase pairs, reference
engine packets and research hashes are in
`Accu64Validation/runs/9a6386ec4fdc4bcccde8d4a04adde5ffad69342d7ca28e95f3a75e7e0f611bba/`.
[Fixture and decoder](../memory.md#first-cached-store-under-shifted-vi-h_start)

### First cached store across the horizontal line end

The OHS5 ROM
`a861f8f9067291623d1cba3573271cd744d7e2025127bffcbefa38e7f40092b8`
passed all 744 visits on each of two independent direct SummerCart64
boots. The NTSC console used an Expansion Pak and four neutral
controllers. The target, victim and scanout origin are `1A2000`,
`1A4000` and `1A4400`. The first timed SW is at `80087A00`
in the qualified ELF. All warm stores took 1 Count. Cold stores
with H_START closed and on the blank predecessor at halfline 36
took 23–24 Count.

The table gives H_END 812 minus closed for clean first stores paired
at intersecting Count openings. Each row also has matching RI
pre-sample readbacks on both boots.

| Halfline | Programmed Count age | Boot A | Boot B |
| ---: | ---: | ---: | ---: |
| 38, first eligible | +832 | +16…+17 | +5…+7 |
| 38, first eligible | +992 | 0 | 0…+1 |
| 40, second eligible | +472 | −1…+4 | −1…+8 |
| 40, second eligible | +992 | 0…+1 | 0…+1 |
| 384, settled | +992 | +1…+19 | 0…+23 |
| 384, settled | +996 | +15…+21 | +13…+21 |

At +996 in steady scanout, the 773-arm clean stores took 34–40
Count on A and 23–34 on B. The 774 stores took 31–34 and 24–34.
The 812 stores took 38–44 and 37–44. At +1004 the 774 arm can be
slower than 812. The timing near the line end depends on the
opening, and the delay is already visible at vertical onset at an
earlier age. The CPU store and coarse RI brackets leave individual
scanout requests unresolved.

The original OHS ROM graded the largest excess across the
+984…+1,012 sweep on halfline 384. Earlier exact runs captured a 14-Count peak at
the single +992 cut despite a delay on other visits. The sweep
keeps +992 and grades the late peak across the measured aperture.
The +992 cut stays independently scored at onset with the closed,
blank-predecessor and warm controls.

The OHC7 Default companion, captured separately with ROM
`c277732a43c84a573e23ef03a89f1645d351a963e62740111a5721ad86e3a4b1`,
passed all 40 visits. At +984 on halfline 256 the phase-matched
812-minus-closed range was +1…+28. The separate +992 line-384 cut
was 0…+23. The +472 dirty and warm controls were retained. The
compact case used two gates and two reciprocal visits. The earlier
one-cut, four-gate case took 216.6 ms through the guarded runner.
The finer three-gate calibration reproduced the +28 early peak
against its preceding 16–27 bound. The revised compact sweep bounds
the measured peak at 16–32 with allowance for the sampled beam edge.

The integrated ROM
`47567047375ab82d96d7dd97abe100e302fc4b2f5236a0f119885962858598f9`
passed cold Default, warm ALL and SHUFFLE 1 on the same console.
Each batch had 1,384 rows and matched all 1,383 existing outcomes
from the exact main baseline. The targeted #2417 run took 165.4 ms
from the runner's begin marker to its end marker. Cold, warm and
targeted runs retained the compact packet. The shuffled batch
retains the #2417 verdict and a later #1010 trace. The original
#1473 profile completed all 408 visits with no guard failures.

The OHCA follow-up anchors pixel-type reset to the line 514 VI
compare. It removes the peak and checks the first-store difference
at line 384 +1005 independently in both visits. The original compact
scout at that launch age missed the lower bound with a polled reset.
On the compare-anchored control, fresh visits give +17 and +16 Count.
The warm replay gives +17 and +18 Count. The reset and launch witnesses
are retained in the compact packet.

The compact path fills the scanout through the data cache, writes it
back before VI begins fetching, and reuses the configuration's empty
field for the initial closed gate. Each later gate crosses its own
empty field. The complete targeted guarded dispatch, including overlay
load and restoration, measured 223.2 ms against 242.5 ms for the
previous compare-anchored compact path. The later fixture remains in
Default as the existing representative case.

During the PRS1 integration gate the forward #2417 first store
completed at 24 Count with H_END 812 and 23 with H_START closed.
The first eight stores still took 219 against 184 Count, placing the
delay later in the sequence. The opening bracket was +1007…1011.
The original sampler's full sweep reproduced the early shoulder
at that bracket and the falling delay at later cuts.

The revised compare sampler alternates the saved lower stamps and
brackets each Cause read with Count. The +1005 cut launches from the
bracket midpoint and compensates for the Count gate's loop phase
before the first store. Both arms must open inside +1008…1015 Count
relative to the compare. The first centered compact control gave
+21 and +16 Count in the two visits. The same 16–32 Count bound
applies to each visit.

Both native stacks completed all functional visits under reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.
The sealed ares frontend reached its collection limit on the
larger packet. A frontend-only relink increased the limit, kept
the selected device objects and reproduced the compact packet
byte for byte. On the settled line its clean 812-minus-closed
range was +2…+3 throughout the late sweep. Mupen's range was
−1…+1. Neither reproduces the hardware's late peak.

| Cold capture | Raw packet SHA-256 |
| --- | --- |
| OHS5 A | `35c6e92d84e222b621563d328801083c35eda9a572aafbdfb0ffc580828686da` |
| OHS5 B | `657eded88647f710ec5f2dab62e0699e2a3162529a31de6dc30da443a429ca9d` |
| OHC7 | `b92d4cadf590cf0b2c9316dfaef4c854d302d2b1951922d62b9dc8ab909362e9` |

The archive indexed by the OHS5 ROM hash retains the cold packets,
the compact companion, signed timings, native component receipts
and earlier calibration runs.
[Fixture and decoder](../memory.md#first-cached-store-across-the-horizontal-line-end)

### Fixed-aperture VI source advance

ROM `d2970d53d3e67223f3a5560576d9461a078ee76076ca1ed4d2410d1e081e1768`
passed all 192 arms on each of two independent direct SummerCart64
NTSC cold boots with Expansion Pak and four neutral controllers.
The fixed physical target, alias and scanout origin were `1A2000`,
`1A4000` and `1A4400`. All 288 signed comparisons per boot have
intersecting launch brackets. At the +192 and +1,632 programmed
delays, the pooled openings were +195…+230 and +1,635…+1,670
Count from the measured 382→384 transition. The dependent loads
all ended on halfline 384. The longer store windows retain a
separate ending beam sample.

The table subtracts `0100` from `01C0`, then subtracts that
same difference with H_START zero. All values are CPU Count.

| Programmed delay | CPU work | First SW | First eight lines | Full store body | Dependent LW |
| ---: | --- | ---: | ---: | ---: | ---: |
| +192 | Clean alias | −1…0 | −1…0 | +72…+94 | |
| +192 | Dirty alias | 0…+1 | 0…+1 | +178…+184 | |
| +192 | KSEG1 load | | | | −2…0 |
| +1,632 | Clean alias | −1…0 | +42…+49 | +128…+136 | |
| +1,632 | Dirty alias | −1…0 | +35…+36 | +178…+207 | |
| +1,632 | KSEG1 load | | | | 0…+1 |

The warm first SW takes exactly one Count throughout and the warm
64-line store body takes 257. The clean and dirty first stores take
23–24 Count across the six launch delays. KSEG1 load plus dependent
consume takes 21–22 Count across both gates and X settings. The
clean eight-line result establishes a source-advance effect with
clean victims. The sampled single accesses leave the individual
VI read grants unresolved.

The scoped native ROM uses the same probe with the startup dispatch
changed to select the scale mode. Both pinned engines complete
192 arms with lock `a49d2fc7` and produce near-zero scale contrasts.
At +1,632, the clean eight-line interaction is 0 Count on ares
`cf2d580e` and −1 Count on Mupen core `3385d37e`. Their KSEG1
load brackets are 17–18 and 1–2 Count, respectively. Each native
packet retains same-opening signed residuals against both cold
captures.

The default startup comparison covers 1,015 IDs per boot. The
unchanged main baseline reports the existing optional #1362 skip
and a #1464 LoadBlock timing difference. Both candidate runs retain
the skip and match #1464. All other outcomes agree. A second
unchanged-main cold launch also matches both default candidate
batches by ID. The legacy `RUN 1473` command verifies all 408 arms
on the candidate and both unchanged-main repeats. The current
physical layout gives 23–24 Count for closed first stores in all
three packets, one Count below the original standalone band.
The verifier records that pre-existing difference with the
original bounds. Exact ROMs, raw packets, beam and Count data,
source diff and native identities are in `Accu64Validation/runs/d2970d53d3e67223f3a5560576d9461a078ee76076ca1ed4d2410d1e081e1768/`.
[Fixture and decoder](../memory.md#fixed-aperture-vi-source-advance)


#### Repeated uncached ring at the fixed aperture

ROM `fd410363dee165fb20b03fb28a56e12fda6cdd15cd4cf807b51b8deb367959a1`
passed all 144 arms on each of two cold direct SummerCart64 NTSC boots
with Expansion Pak and four neutral ports. Both used approximately
five seconds off. The target, alias and framebuffer stayed at
`1A2000`, `1A4000` and `1A4400`. All ring openings and endings
observed halfline 384 after the 382→384 edge. The three measured
ring openings span +196…+230, +236…+270 and +1,636…+1,670 Count.
Every signed comparison has a shared opening bracket within its
physical capture.

For each cut, subtract the matched register sham from the ring,
take the `01C0` minus `0100` difference, then subtract the same
difference with H_START zero. The ranges pool both reciprocal
visits on each boot.

| Programmed phase | First load | Eight loads | 64 loads |
| ---: | ---: | ---: | ---: |
| +192 | 0…+3 | +1…+3 | +91…+92 |
| +232 | −1…+1 | 0 | +86…+87 |
| +1,632 | −2…+1 | +27…+29 | +116…+117 |

The first raw ring cut took 21–22 Count. Full ring durations were
1,064–1,065 Count closed, 1,130–1,154 visible at `0100` and
1,216–1,270 visible at `01C0`. The full register sham took 35
Count throughout. The retained single KSEG1 load and dependent
consume has at most one Count of scale interaction at +1,632.
The same packet repeats the cache-allocating controls. At +1,632
their clean eight-line and dirty full-store interactions are
+40…+41 and +175…+203 Count. Repeated requests observe the
scale interaction without allocating D-cache lines.

Scoped ROM `d27d036d56d85c5dfe673be78bdd85120ff1c443ac8ca4e1c5fb1a4051eb1ae5`
passed all 144 functional arms on pinned ares executable
`cf2d580e02a5` and Mupen core `3385d37e4a95` under lock
`a49d2fc7bd84`. At +1,632, ares gives a full sham-subtracted
interaction of 0…+1 Count and Mupen gives zero. Their matched
native-minus-hardware residuals there are −116…−115 and
−117…−116 Count. Their absolute full-ring times are 1,060–1,061
and 35 Count, respectively. The raw Count and beam endpoints
remain separate from the data and device guards.

Both candidate default cold suites match all 1,046 outcomes
on unchanged main `c939c9d`. Both original #1473 profiles also
complete on unchanged main and the candidate. The 408-arm original
first-store packets both give 23–24 Count for closed cold stores
against the original 24–25 band. The additional unchanged-main
control boot skipped #524 with flag `0x402`. The first baseline
and both candidate boots all observed #524.
ROMs, ELFs, raw and decoded packets, signed comparisons and
component pins are archived under
`Accu64Validation/runs/fd410363dee165fb20b03fb28a56e12fda6cdd15cd4cf807b51b8deb367959a1/`.
[Fixture and decoder](../memory.md#repeated-uncached-ring-at-the-fixed-aperture)

#### Mid-field H_START close and reopen

The cold-scope ROM
`47a66809dc9e57d50e6ac1354610cdf708f486c0295f6e6303cadf0407bb06df`
completed 672 visits on each of two direct SummerCart64 NTSC
boots with an Expansion Pak. It brackets an early H_START write
in the preceding field to set the initial state. The preparation
witness took 155–163 Count with the open window and 138–139
with the closed window on both boots. The settled closed controls
took 138–140 for eight loads and 1,064–1,066 for 64. An initial
setup that wrote H_START at unbracketed halfline 522 left the
later zero-rewrite controls sensitive to visit order. Those
packets are retained with the final captures.

Boots A and B had 125 and 132 phase-matched four-arm cohorts.
117 shared the same write and witness apertures across both
boots. These signed ranges pool the matched cohorts at halflines
384 and 400. The elapsed times are CP0 Count. The following-field
witness is aligned to its own measured beam edge.

| Programmed write age | Witness opening | Loads | Open − closed | Close − closed | Reopen − closed |
| ---: | --- | ---: | ---: | ---: | ---: |
| +64 | +30…+32 after write | 8 | −1…0 | −1…0 | −1…+1 |
| +64 | +110…+112 after write | 8 | −1…0 | −1…+1 | −1…0 |
| +64 | +222…+224 after write | 8 | +16…+24 | −1…+1 | +20…+24 |
| +64 | +1,635…+1,667 next field | 64 | +175…+205 | −1…0 | +175…+206 |
| +800 | +893…+897 after write | 8 | +23…+29 | +23…+28 | −1…+1 |
| +800 | +3,200…+3,202 after write | 8 | +16…+32 | +19…+29 | +18…+25 |
| +800 | +1,635…+1,667 next field | 64 | +161…+206 | +222…+236 | +175…+206 |
| +2,420 | +30…+32 after write | 8 | +20…+26 | +17…+29 | −1…+1 |
| +2,420 | +895 after write | 8 | +16…+26 | +20…+29 | +16…+28 |
| +2,420 | +1,634…+1,667 next field | 64 | +176…+206 | +222…+236 | +175…+206 |

At the +64 write, the +222…+224 opening and its closing beam
sample are in the original scanline. The probe sees the close
remove 16–24 Count relative to the same-open write and the
reopen restore a similar contention signal. The earlier two
apertures have little separation in the same-value controls.
At +800, reopening is still within one Count of the quiet
control at the same-line +893…+897 cut. It shows open-like
contention in the next scanline. At +2,420, the immediate
reopen is quiet and the next-line cut shows contention.
The two later closes still show a cost in the following field
despite a zero register echo. The eight- or 64-load aperture
measures bus service across a window. It leaves the exact
transition time of an individual VI request unresolved.

Both pinned reference stacks completed all 672 functional
visits. Their matched signed contrasts stayed within two Count
on ares and one Count on Mupen64Plus. The archive for scored
ROM `52c4ef0e305b82df582c48641249ef8e53e2faf190193134e4c68c54d40bedd6`
retains the exact ROM and ELF, raw USB frames, emulator receipts
under lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`,
and signed comparisons at shared physical and native apertures.
[Fixture and decoder](../memory.md#mid-field-h_start-close-and-reopen)

#### Field persistence after an H_START close

Cold-scope ROM
`acc63c781796e1c3f7a5d2ac72c6d81f6cf93d20c701a36b919df119f1deec6a`
completed 288 visits on each of two independent direct NTSC
SummerCart64 boots with an Expansion Pak. All 72 four-arm
cohorts shared primary-write, first-following-field rewrite
or sham, and witness apertures across both boots. The 960-byte
VHS1 assembly image retains its original bytes. VHS2 enters
its field observer after the original store and SYNC and
returns to the same dependent load body. A separate cold
boot completed all 672 visits in the original VHS1 profile.

The table pools halflines 384 and 400 and initial writes
at +800 and +2,420 Count. Values are 64-load time after
the late close minus the held-closed control, in CP0 Count.

| Fields after close | First-following-field sham | First-following-field zero rewrite |
| ---: | ---: | ---: |
| 1 | +210…+231 | +222…+236 |
| 2 | +200…+228 | +201…+229 |
| 4 | +178…+224 | +178…+224 |

The held-closed control took 1,064–1,066 Count. Closing
at +64 stayed within two Count of that control across all
horizons. At the fourth field the sham contrast decreased
by 1–45 Count relative to the same-key first-field visit.
Every late-close comparison still had a positive penalty
at field four with zero H_START readback. The phase-matched
zero rewrite effect on the field-four contrast ranged from
−24 to +11 Count. At fields two and four, the late-close
and held-closed arms had the same RI bank values at both
snapshots.

Pinned ares and Mupen64Plus each completed all 288 visits
and shared all 72 phase cohorts with both consoles. Their
late-close contrasts stayed within one Count of zero on
ares and at zero on Mupen. The archive for scored ROM
`6786fbee7830f3a51063878c08e3fc61d0155c8772bcaf911ed116543fd25bd3`
retains the exact ROMs, raw captures and signed comparisons
under reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
[Fixture and decoder](../memory.md#field-persistence-after-an-h_start-close)

#### Clearing VI pixel type after a late H_START close

Two independent NTSC Expansion Pak boots of the `VHS3` scope on
SummerCart64 direct ran all 96 visits with no failed guards. All 24
cohorts had overlapping write, rewrite, toggle and load apertures
within and across both boots. The scoped ROM SHA-256 is
`ccdbafd017d6201d6ed680fa94111364efbaf04befb7225f8020e8a5cd87de57`.
The original 960-byte observer, 320-byte VHS2 field continuation and
timed PCs match the existing archive. The original VHS2 scope also
passed 288 visits and matched all 72 cohorts on a separate cold boot
of the extended cartridge.

The 64-load cut opened at +1,635…+1,671 CP0 Count relative to its
fresh beam-edge bracket. The signed differences below pool the +800
and +2,420 Count closes on halflines 384 and 400 across both boots.

| Post-close crossing | Sham close − held closed | Toggle close − held closed | Toggle − sham interaction |
| ---: | ---: | ---: | ---: |
| 2 | +200…+228 | −1…+1 | −228…−199 |
| 4 | +186…+224 | −2…+2 | −224…−185 |

The +64 early-close differences stayed within two Count of held
closed with either treatment. Held-closed arms took 1,064–1,066
Count. All toggle visits showed VI_CURRENT zero before and
immediately after restoring the original pixel type. The sham
beam continued to advance. The guest used the first new crossing
of the matching halfline after restoration. The extra CPU load
cost disappears after the pixel-type toggle and beam restart.
The measurement leaves the individual VI request and retirement
times unresolved.

Pinned ares and Mupen64Plus shared all 24 apertures with both
console boots. Both completed all 96 functional visits and reported
the beam restart. Ares was within one Count of zero for the
late-close sham contrast and Mupen was at zero. The signed
timings and raw receipts under reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
are archived with scored ROM
`9fb444f135da4f7a82a0d55b988259518af7485a5282bf2ac788346ce40e3aaa`.
[Fixture and decoder](../memory.md#clearing-vi-pixel-type-after-a-late-h_start-close)

#### Equal-dwell VI origin and vertical window

Two independent cold direct SummerCart64 boots ran #1509 on an NTSC
N64 with Expansion Pak and four neutral controller responders.
ROM SHA-256 was
`86374b07f1801e22227237d369bdbacfa3512a517cf09254d1fc34b253560e78`.
The relay measured 5.030 s off on both boots. Both boots completed 72/72
visits and all 18 four-cell cohorts had intersecting prime openings,
demand openings and return-to-demand dwell. Their common dwell
brackets collectively spanned 783,507…783,526 Count. The pooled
matched demand openings for the three launch ages were +196…+230,
+236…+269 and +1,636…+1,669 Count after halfline 384. The original
`ring` profile passed all 144 visits in its subsequent run on each
boot. At matched closed apertures, its first-load measurements
differed from the archived ring controls by at most one Count.
The SDK was libdragon `e356bf3f56f7`.

The CPU read `1A2000` one field after the same-page prime at
`1A240C`. H_START stayed zero, the progressive beam continued and
RI refresh stayed enabled. The two equal-content origins were
`1A4400` and `4A4400`. The latter uses the Expansion Pak and keeps
the same low 20 address bits. The terms same and other refer
to 1 MiB address regions.

| Origin and V_START | Single LW | Ring first | Ring first eight | Ring full |
| --- | ---: | ---: | ---: | ---: |
| Same, passing | 21–22 | 21–22 | 138–140 | 1,064–1,065 |
| Same, empty | 17–18 | 17–18 | 134–136 | 1,060–1,061 |
| Other, passing | 17–18 | 17–18 | 134–136 | 1,060–1,061 |
| Other, empty | 18 | 17–18 | 134–136 | 1,060–1,061 |

The table gives absolute CP0 Count. Same-minus-other added
+3…+5 Count to the first load of both workloads with V_START passing.
The empty-window differences were −1…+1 for the single LW and
−1…0 for the ring. The paired difference between those origin
contrasts was +3…+6 single and +2…+5 ring. The continuation from
the first through the eighth cut and from the eighth through
the final cut stayed within one Count of zero for either
same-minus-other comparison. Their four-cell interactions stayed
within two Count of zero. The register-only ring took 35 Count
throughout. The ROM scores the first-read effect and the two
continuation controls with a Count allowance around the measured
contrast, and checks the full sham independently.

Native startup ROM `cc71964534f1` directly selects #1509.
Selected ares `b7bf04d69d31` and Mupen core `3385d37e4a95`
use lock `2f3fe7c4e7d4`. Each passed the data and device guards.
Ares matched all 18 cohorts but missed the first-load contrast.
Selected Mupen matched five cohorts and its first reads took 1–2 Count.
The exact detached Mupen core `25d4005d876b` matched all apertures
with the page hypothesis off and on. Its first-load interaction was
−2…+2 with the option off across both workloads. With the option
on it was +3…+4 for the single LW and +4…+6 for the first ring
load, and the packet passed all ROM scores. These measurements
localize the physical contrast to first-load service under the
tested address and VI conditions.

| Cold boot | RAW 1509 SHA-256 |
| --- | --- |
| A | `0ac73efb98db1769646466d00567811d23449c17388f2b8fbf9e724e5b81913b` |
| B | `5d89cf6c2b74c17824ce060df55af30979f55cb4c586587abc621b7d5906d016` |

The validation archive indexed by the scored ROM hash retains the
exact ROMs, USB transcripts, native component receipts and raw prime,
beam, device and read brackets. The earlier
`6bb1c20cc49db9f895e546d66ec7da489dbd0899885c003a12f844bf0ba40370`
archive holds the cold pilots and the command-parser build. Its first
warm `ALL` timed out after all cold verdicts matched. ID 1509 reuses
the #1473 bodies and preserves all existing resident function
addresses. Its first default qualification matched main in cold
startup, both warm `ALL` runs and the first shuffle. In
`SHUFFLE 3735928559`, #546 detected no response on port 1 INFO
(`83313A43`) and subsequently received the normal READ reply
(`FF010401`), scoring `0xDC0`. This attempt stopped before the
last shuffle. A cold retry of the same ROM matched main on startup
and stopped on its first warm `ALL` when #551 reported an unsupported
controller on port 2 (`SKIPPED 0x402`). The archive retains both
failed suite transcripts. The scoped #1509 and #1473 captures
completed their own guard and timing checks on both boots.
[Fixture and decoder](../memory.md#equal-dwell-vi-origin-and-vertical-window)

##### Rebased default and targeted qualification

The rebased ROM from `74b606a`
(`6876e2d20a5f8dfa1eb99f399d7b6a4fb26498c751ac854002515e55e4c80c4a`)
and its `1c988d8` base
(`a5ba3407e1076a8b24ebcb95db98789064129d194ebc7c393c18b35869924bba`)
ran on the original NTSC console using direct SummerCart64 boot, an
Expansion Pak and four neutral controller responders.

The rebased ROM failed #378, #379, #854, #856, #1022, #1035 and #1156
on cold startup, both warm runs and `SHUFFLE 3735928559`. #1509 was
skipped as scheduled in all four batches. The first warm run also
failed #1152 once. The base passed those eight IDs. The base reproduced
the historical #546 port-1 INFO failure `0xDC0` at the same shuffle
seed, and #1431 reported `DIFFERENT 2` in its cold, warm and shuffled
batches. Both ROMs passed #551 and #381. Each batch retained all nine
#381 yield-tail observations.

Targeted `RUN 1509` completed 72/72 visits with all 18 timing cohorts
matched, then reported `DIFFERENT 0x20` because the passing-window
same-minus-other first-load contrast was zero in every scored cohort.
The earlier console captures measured +3 to +5 Count. The full-suite
#378 trace also showed essentially equal RDP durations with the
horizontal window blank and visible, despite the expected VI readback.
The targeted #1473 ring profile passed on both ROMs.

The exact ROMs, traces, raw packets and per-ID comparison are retained
under the rebased ROM's validation archive. The #1509 packet SHA-256 is
`38961993b29259d2bea2bde4215baa6d78fb6a3e54f3bfbd39a221d813646928`.

The same failing ROM passed all 1,052 rows when USB sent `ALL` during
the countdown, bypassing the normal startup display teardown. A
subsequent `RUN 1509` passed all 18 cohorts. Conversely, a build of
`1c988d8` with just one additional result slot
(`d0befaf94598caf29353ab493d1d2073707b28432e99330c55918e4c34e255db`)
reproduced the same seven failures in both cold and warm runs. The
timing-sensitive transition was in the startup harness before #1509
could run.

The startup fix masks the SDK's VI callback and stops scanout in
vertical blank before changing the window and draining fetches. The
first fixed ROM passed the cold suite, warm `ALL` and targeted #1509,
with a +3 to +4 Count passing-window contrast for both workloads.

The committed fix `bd7f77c` and probe were tested at `b3002f3` with
ROM SHA-256
`2e36bb56d739174529d694fdc62bdd249a1577fa49363a8aab21d77a8d5a7822`.
The cold batch, both warm `ALL` runs and `SHUFFLE 3735928559` each
reported 1,052 rows with no failures or unexpected skips. The cold
and warm outcomes for the existing IDs matched the clean runs of
the identical base ROM. The fresh base cold run reproduced a
separate #1137 `DIFFERENT 2` and its warm run was clean. The records
retain both outcomes. #546, #551 and #1431 matched in all candidate
batches. The matched #381 verdicts retained all nine yield-tail
observations in each report.

The final `RUN 1509` returned `MATCH` with 72 valid arms and 18
matched cohorts. The passing-window same-minus-other first-load
contrast was +3 to +4 Count for both workloads. `RUN 1473 ring`
also returned `MATCH` and its full packet decoded against the base.
The validation archive under the final ROM hash retains both raw
packets, the complete USB reports and the per-ID comparison.

A second cold boot of the committed ROM followed the guide's ordered
sequence with two `ALL` runs, then `SHUFFLE 1`,
`SHUFFLE 3735928559` and `SHUFFLE 1`. All six reports had zero
changed outcomes, zero failures and zero unexpected skips.
#381 retained nine yield-tail observations in every report.

##### ROM scoring after the cartridge rebase

The ROM now rejects a mismatched initial VI register snapshot before
measuring an arm, and checks the nominal phase and bracket ordering
in the arm's Count and dwell guards. The packet decoder accepts
captured failures for diagnosis and reports the ROM's failure mask.
The ROM packager and overlay loader use the same 4 MiB size. The
cartridge write probe at `0x100f00` and overlay directory at `0x101000`
keep their file offsets. The initial 4 MiB pilot booted but skipped
the suite when the directory exceeded the loader's old fixed 1 MiB
limit. Its USB transcript is retained with the qualification.

The original NTSC N64 used direct SummerCart64 boot, the Expansion
Pak, the same isolated 4 Kbit EEPROM image, and four neutral
controller responders. The clean cold and warm baseline was
`977ee21`, ROM SHA-256
`bfc1ad305a128e2d0bcbc43dd85423e4d9e29feea2b5b24167658134a34ee862`.
The candidate at `0162393` used ROM SHA-256
`5afa09a743599a5f51000f3f993f01b632b78a7dc192671ae627d27c63a63c96`.

The candidate had 1,065 rows in each report. The cold startup, two
warm `ALL` runs and the `1`, `3735928559`, `1` shuffles had identical
verdicts and no failures or unexpected skips. All 1,064 shared
verdicts matched the base. Test #1292 matched throughout and #381
retained nine yield-tail records per batch.

`RUN 1509` reported `MATCH` with 72 completed arms and 18 matched
cohorts. The passing-window first-load contrast was +3 to +5 Count
for the single load and +3 to +4 for the ring. `RUN 1473 ring` matched.
The archive keyed by the candidate ROM hash contains the raw
captures, packet decodes and comparisons.

#### Paced uncached reads across the VI service aperture

Two independent direct SummerCart64 NTSC cold boots with an
Expansion Pak passed all 816 ZVB1 visits each. The edge
bracket is 8 Count throughout. All 4,624 corresponding
issue and prime-dwell apertures intersect across the boots.
The register-only slots take 1–2 Count. Isolated load
latencies span 21–44 Count, and paced load latencies span
17–48. Actual paced issue stamps are 1–6 Count after their
programmed deadlines. The original #1509 profile passed
its 72 visits on a separate cold boot. The original scale
load and 64-load observer match their baseline addresses
and bytes. The cold Default and warm ALL batches each
passed all 1,086 rows with zero changed verdicts or
unexpected skips.

At nominal +1,632 with the near origin and X_SCALE `01C0`,
the matched visible-minus-closed result is +12…+16 Count
on load 2, +6…+11 on load 5 and +6…+8 on load 8. Every other
slot is within one Count in the four reciprocal and
cold-boot comparisons. The load-2 issue apertures share
+1,684…+1,691 Count relative to the Cause edge. The scale
interaction summed across those eight slots ranges from
−5 to +6 Count, so the sum conceals the signed changes
at individual slots.

Across all 1,088 paced open/closed slots, 97 have an added
delay of at least eight Count on both boots, and 890 are
within ±2 on both. Each comparison retains intersecting
Count and dwell brackets. The delayed slots recur 43 times
at the near origin and 31 at the remote origin with X_SCALE
`01C0`. With `0100` they recur 18 and five times. The largest
observed open-minus-closed cost is +31 Count near and +24
remote. These widths and differences are observed CPU
service intervals.

Both pinned references complete all 816 functional visits
under lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
Ares takes 17–18 Count and reports −1…+1 Count of
visible-minus-closed cost in every matched paced pair.
Mupen64Plus takes 1–2 Count and its matched pairs also
report −1…+1. Mupen has fewer common prime-dwell brackets.
The ROM retains the separate pattern and aperture flags.

The scope ROM is
`41fae9fa218aa81f3bb60e134208b792c14d46afc7fce76f4400de00e8a469a5`.
The archive for scored ROM
`1f84a77a437e854cdb67f3072c43a9c73243cbe15a46a40d40b7675fd39a13a3`
retains both cold hardware packets, the old #1509 holdout, the
pinned native packets and the signed comparisons.
[Fixture and decoder](../memory.md#paced-uncached-reads-across-the-vi-service-aperture)

#### Standard-scale VI service on two halflines

Both direct SummerCart64 NTSC cold boots with Expansion Pak
passed 816/816 ZVB2 visits at X_SCALE `0200`. All 4,624
corresponding issue and prime-dwell brackets intersect.
The Cause edge brackets are eight Count wide. Across the
two boots, absolute isolated loads take 21–45 Count, paced
loads take 17–49 and register-only samples take 1–2.
Actual paced issues are 1–7 Count after their scheduled slots.
The original linked #1509 single and ring bodies and the
installed scratch observer match the ZVB1 ELF.

Across the 1,088 paired paced slots, 161 add at least eight
Count with H_START open on both boots. Another 797 remain
within ±2 Count on both. The largest visible-minus-closed
cost is +31 near and +24 remote. At nominal +1,632 with the
remote origin, the first load adds 15–16 Count and the
sixth adds 22–23 at both halflines. Register-only paired
differences stay within one Count.

The prior 124-Count period was held fixed while phase and
width were fitted by origin on cold A's line-384 paced
trains. Keeping those parameters, the model covers all
165 delays of at least eight Count on cold B, including
all 80 at line 400. It also predicts 78 additional strong
windows, 42 of them at line 400. The measured issue and
return bounds support a beam-relative cadence across
these two lines. The extra windows leave the width of
the reservations unresolved.

Both pinned references complete all 816 functional
visits and return pattern flag `0x800`. Matched paced
open-minus-closed load costs are +2…+3 on ares and
−1…+1 on Mupen. The reference lock is
`c17c35d4086ef70a9c893aa24337eeb21c0446a7c467d051fa61a08a499fbedd`.
The same-build ZVB1 holdout also completes all 816 visits
with its original X_SCALE values.

The scoped ROM is
`848ee92e516e21c1a3146578a5d98a5617da8c6fc9369938370b138d5cdb21da`.
The scored ROM archive is keyed by
`f8123b6c22dde3e037a06d5bbfc455017980c243ff01b1a58dafe8399f5c5d40`.
It contains both cold captures, exact native packets, signed
matched cuts, fit and holdouts, and request revision
`b064a9035e5d8d6b6cfbc1e8cada574a92164cc72ec1b75121b4550b1492c922`.

[Fixture and decoder](../memory.md#standard-scale-vi-service-on-two-halflines)

### Cached-store crossing with H_START closed

Standalone ROM
`ec397f902fe5f95e75a15c03615103d077d36f1c000d06c7cd38a6c169acaac9`
used libdragon `e356bf3f56f7`. Two cold SummerCart64 direct NTSC
boots with Expansion Pak and four neutral controllers each verified
96 arms. Both boots used about five seconds off. The physical
target, alias and VI origin were `028000`, `02A000` and `02A400`.
The refresh control was restored on every visit, with the pause
brackets spanning 562–2,594 Count and at least 45 ms of recovery.

The bulk clean interval is measured from the eight-line Count to
the 64-line Count. Both early launches stayed in halfline 384.
The later clean and dirty launches crossed to 386. The midpoint
beam control confirmed the eight-line cut was still in 384.
All differences are signed, in Count, pooled across reciprocal
visits and both boots.

| Refresh | VI vertical window | Clean, within 384 | Clean, crossing to 386 | Clean, late minus early | Dirty, late minus early |
| --- | --- | ---: | ---: | ---: | ---: |
| Enabled | Passing | 1,260–1,261 | 1,318–1,320 | +57…+59 | +60…+66 |
| Enabled | Empty | 1,261 | 1,291–1,292 | +30…+31 | +38…+39 |
| Paused | Passing | 1,260–1,261 | 1,281 | +20…+21 | +22…+23 |
| Paused | Empty | 1,260 | 1,260–1,261 | 0…+1 | +1 |

For phase-matched late clean bulk launches, enabling refresh adds
+37…+39 Count with the vertical window passing and +30…+32 with
it empty. Opening the vertical window adds +26…+29 with refresh
enabled and +20…+21 with it paused. The four-way interaction is
+5…+9 Count in the late clean arms with a common opening bracket.
These differences apply to this phase and store cadence. The midpoint
observer also retains the effect, with +61…+64 Count in the
clean suffix when both gates are enabled and −1…+1 with both
closed. The beam read itself cost 11–19 Count. Bulk warm
controls were 224–225 Count and stayed within halfline 384.

Under lock `f48b11acb7a1`, ares `3b2b44684681` and Mupen64Plus
`553ad084afc6` both pass the 96 functional and aperture checks.
Their clean bulk late-minus-early differences stay within −1…+1 Count across
the four gate combinations. For the clean, refresh-enabled,
passing-window pair, phase-matched ares is +27…+28 Count
within the line and −32…−29 crossing it. Mupen's launch
brackets do not intersect the physical brackets. Its absolute
clean bulk intervals are 1,540–1,541 Count at both launch ages.
The decoder retains timing contrasts separately from guard results.

The full default cold runs at `1dccaaf` and `f113e11` match all
873 outcomes by ID. The phase, origin, victim and first-store
cartridges have byte-identical ELF load segments. The default
load images differ only in the displayed Git revision.

The exact ROM, both cold wires, native packets, timing brackets
and full-suite receipts are in
`Accu64Validation/runs/ec397f902fe5f95e75a15c03615103d077d36f1c000d06c7cd38a6c169acaac9/`.
[Fixture and decoder](../memory.md#cached-store-crossing-with-h_start-closed)


## Reciprocal VI origin and CPU cache placement

The original `9d9a488d9c1d85c55fc4e0df0a149baea91c3c88f453b74510eba2b6844a6cf4`
ROM reverified both 144-arm cold packets. The integrated
`fa70702a2535fc815cc451cdc632602e31a913c8f8db1f096379fbe3777d5f65`
ROM passed 144 arms on each of two direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral controllers.
Every condition retained 16 four-arm comparisons per boot
with intersecting measured opening brackets.

| Full 64-line signed contrast, Count | Original hardware | Integrated hardware |
| --- | ---: | ---: |
| Visible clean +512, higher VI origin with lower CPU region | −97…−87 | −98…−78 |
| Visible clean +512, higher VI origin with higher CPU region | +77…+98 | +76…+98 |
| Visible clean +512, cross minus same | −185…−164 | −196…−163 |
| Visible clean +1632, cross minus same | −78…−49 | −76…−49 |
| Visible dirty +512, cross minus same | −73…−42 | −70…−31 |
| Visible dirty +1632, cross minus same | −159…−141 | −163…−138 |
| Closed clean +1632, cross minus same | −8…−6 | −15…−6 |

Warm full windows held at 257 Count in every placement.
Individual closed-window origin effects ranged from −11
to +9 Count on the integrated ROM, compared with at most
five Count in the original captures. The visible clean +192
first-eight interaction spans −1…+1 on the integrated ROM.
These controls retain the separate short and full-window
observations.

Both exact selected engines complete all functional arms
and report individual origin-move contrasts within one Count
of zero. Both miss the six scored visible comparisons and
the small closed interaction. Lock `f48b11ac…` pins ares
executable `1488bc69…`, Mupen core `8e780780…`, paraLLEl-RSP
`670dede0…` and Angrylion `9aa40550…`. The original and
integrated raw packets stay separately identified in the
ROM-indexed archive.

| Raw integrated packet | SHA-256 |
| --- | --- |
| N64 A | `4d2a344af38616f294009a9f07757bca8529cba2897b6a1d208918ca99ffe214` |
| N64 B | `bb48a6618404ea57e4f06317be0029c030f640c45f028ce8010e6e85bc924c3f` |
| ares | `e7ed10e48fd8c05053f9850d391fd0d09234f95c7e4ffec1b700987d5937da49` |
| Mupen64Plus | `e7b7731df6b5fdeec572f93df3ef6c3694125184c3ccffe78a74ded60523dc71` |

Both unchanged-main default cold boots ran all 873 IDs.
The first flagged #1137 when the retry observed the expected
later cursor `270118/1E8` with MI.DP clear in a +168…+213 Count
bracket against a +192 limit. The repeat flagged #1160 when
the four-row list-placement CURRENT contrast was −86…−6
against a −700…−50 bound. The candidate passed both checks
and all other default outcomes matched each baseline by ID.
The archive retains both baseline outliers and the candidate
transcript. These ROMs differ only in the displayed revision
and header checksum.

[Fixture and decoder](../memory.md#reciprocal-vi-origin-and-cpu-cache-placement)


## Indexed D-cache writeback and invalidate under VI

Standalone ROM
`50aa6e01047fcb6c1de7a3662fec4338d1850f05bac8fb40de2339fd03706adc`
passed all 120 arms on three independent cold direct
SummerCart64 NTSC boots with an Expansion Pak, four neutral
controller ports and libdragon `e356bf3f56f7`.
The writeback, invalidation and guard checks all passed.
Both measured loops start on separate transitions into VI
halfline 192. VI geometry stays fixed and automatic
RDRAM refresh remains on. DPC START, END and CURRENT were
stable. The packet retains latched DPC status and counters
without treating PIPE_BUSY as command transfer activity.
[Fixture and decoder](../memory.md#indexed-d-cache-writeback-and-invalidate-under-vi)

The 64 KiB cached zeroing loop took 141,189–141,235 Count
with H_START zero and 160,633–160,745 visible. Its paired
visible-minus-blank range was +19,399 to +19,531 Count. The
following table reports the separately timed 512-index sweep.

| Cache state | H_START zero | Visible | Visible minus blank |
| --- | ---: | ---: | ---: |
| All invalid | 2,049–2,050 | 2,049–2,050 | −1 to +1 |
| All valid and clean | 2,561–2,562 | 2,561–2,562 | −1 to +1 |
| 16 dirty | 2,699–2,700 | 2,694–2,705 | −6 to +6 |
| 128 dirty | 3,316–3,322 | 3,512–3,529 | +190 to +213 |
| 512 dirty | 5,503–5,505 | 6,586–6,634 | +1,081 to +1,130 |

The 512-dirty sweep cost +2,942 to +2,944 Count over the
paired all-clean sweep in blank and +4,024 to +4,073 visible.
The separate timestamps around SYNC differ by one Count
after either loop in every physical arm.

The first two boots set absolute and paired timing bands.
The store bands allow 256 Count slack per side rounded outward
to 64. The sweep bands allow 64 Count per side rounded outward
to 16. The third boot passed all bands as a holdout.
The ROM-indexed archive retains raw USB, per-arm Count and
beam brackets, signed results and exact emulator receipts.

Pinned ares executable `c2f77240a7e0` and Mupen core
`5156cb4d0d40` pass the data and device checks on the same ROM.
Their paired visible-minus-blank sweep intervals stay within
one Count in the 512-dirty arm. The absolute sweep there takes
11,265–11,266 Count on ares and 1,026 on Mupen.
They miss 84 and 108 of 120 timing checks respectively.
The title clear and sweep timings include their own surrounding
software and motivate the standalone test.

## RSP visibility of indexed writeback

ROM `1b2398f503022b4980adaee0e32fadb28f0f89479083e13f36a8cbdb6e3314b7`
passed all 420 arms in each of two direct SummerCart64 NTSC cold
boots with Expansion Pak and four neutral controllers. The off
intervals were 5.030 and 5.021 s. Both boots use the private #1468
arena at `1E0000`. All 280 CPU DMA/sham comparisons match at
intersecting actual openings. Their CPU issue brackets span
+260…+362 Count from the measured 190→192 VI transition, with
H_START and AI_LEN both zero.

Each row in the table pools four visits across the two boots.
The independently programmed delay is in RSP loop iterations.
All visits agree at every sampled delay. The CPU difference
column is the signed DMA-minus-sham issue interval.

| Dirty layout | Sampled index | Latest old delay | Earliest new delay | CPU difference (Count) |
| --- | ---: | ---: | ---: | ---: |
| 1 leading | 0 | 80 | 84 | −1…+1 |
| 2 leading | 0 | 80 | 84 | −1…+1 |
| 2 leading | 1 | 88 | 92 | −1…+1 |
| 16 leading | 0 | 80 | 84 | −4…+9 |
| 16 leading | 15 | 128 | 140 | −4…+9 |
| 16 spaced | 0 | 80 | 84 | −1…+1 |
| 16 spaced | 480 | 880 | 896 | −1…+1 |

The immediate SYNC takes the same Count in every matched pair.
The RSP sees BUSY in all 280 active samples. At the immediately
following cursor sample, DRAM_ADDR is at the source in 68 visits
and at source+8 in 212. At the RD_LEN sample, 59 visits still
return zero and 221 return `FF8`. The terminal cursors, terminal
`FF8`, untouched neighbor, guards, BREAK and ACK all verify.
Every no-DMA counterpart retains its DMEM sentinel. At delay
1400, the post-SYNC sample still sees SIG0 clear in every visit.

The clocking visits bracket the RSP signals independently. The
offer-signal brackets around the first transition can overlap
CPU issue, and neighboring delay brackets can overlap. The
copied tags establish an ordered change across the programmed
schedule. Each clocking bracket applies to its own visit. The CPU
phase and cost are separate measured
outcomes. ID 1469 retains its separate KSEG1 locality and dwell
comparison, and the paired 96-arm #1468 controls also pass.

Both locked native engines complete 420 functional arms in the
scoped probe under lock `a49d2fc7`. Neither observes BUSY in the
RSP's first poll. Pinned ares still reads the old tag at index
15 through delay 184. The N64 reads the new tag starting at 140,
with overlapping clocking brackets for all four delays from 140
through 184. Pinned Mupen also returns the old tag at index 480 in
both delay-1400 visits. Its separately measured RSP issue-signal
interval is earlier in the CPU sweep than the corresponding
physical interval. The archive retains the clocking and overlap
trials so the native timing differences remain distinguishable
from payload or acknowledgment errors.

A third cold boot with rebased ROM
`9cf43feaafaa5d0cc1f1e9233a83a2d78abae2f06ffddded57e0087f871a590e`
also passes all 420 arms, repeats every old/new decision and
keeps all signed issue differences within the table above.
The default cold comparison against main `bbd05e3` matches
all 1,015 outcomes by ID. Exact ROMs, raw console and native
packets, matched signed comparisons and startup reports are in
`Accu64Validation/runs/1b2398f503022b4980adaee0e32fadb28f0f89479083e13f36a8cbdb6e3314b7/`.
[Fixture and decoder](../memory.md#rsp-visibility-of-indexed-writeback)

### Independent RSP short-read cuts

The short-read profile uses ROM
`14eecde9528aabfb9ce379598fcc29a59132a0784ae9e3b713cfe753208751a4`.
Two direct SummerCart64 NTSC cold boots passed all 468 visits each,
after 30.716 and 30.754 seconds powered off with the Expansion Pak
and four neutral controller ports.
It keeps the original RSP offer and 512-index CACHE loop. It reads
the same source at `1E0010` with one or two leading dirty indices
and samples the register or DMEM word in a fresh visit. The
phase sweep uses the same RSP offer with blank H_START and a
drained primer, with CACHE work absent.

On direct SummerCart64, the one-line source at index 1 always
retains its clean tag. With two dirty lines, delays 84 and 88 return
the old word and delay 92 returns the new word. The active
one- and two-line sweeps take 2,563–2,564 and 2,565–2,566 Count.
The signed two-minus-one contrast is +1…+3 Count in active pairs
with intersecting openings, releases and clocking apertures.
Each boot has 30 such pairs, with openings spanning +260…+294
Count from the 190→192 beam bracket. The
separate clock visits bound the offer signal. Each concurrent
visit retains its own CPU release bracket and copied qword.

The isolated visits place the release bracket +271…+318 Count
from the beam edge and cover both Count halves. The following
values repeat in all twelve visits per cut on each boot.

| Independent tap | RSP instruction gaps after RD_LEN | Observed value |
| --- | --- | --- |
| BUSY | 1 | `1` |
| DRAM_ADDR | 2, 3 | `1E0010` |
| DRAM_ADDR | 4, 6, 8, 12, 16 | `1E0018` |
| RD_LEN | 3 | `000` |
| RD_LEN | 4, 8 | `FF8` |
| Destination word | 2, 12 | Original guard |

An earlier scout exported the release stamps to RDRAM during
the DMA window. Its isolated release brackets span +225…+273
Count and its gap-12 DRAM_ADDR sample gives the staged address
in 11 of 12 visits. The changed release brackets and CPU traffic
are both part of that measurement. The maintained quiet profile
keeps the stamps in registers until after the RSP runway.

Both native replays under lock `6515ba67` pass the terminal data and
device guards. Core `bd2c39f6` and ares executable `8f51f0c0` report
BUSY clear, terminal DRAM_ADDR and `FF8` at the early slots and
the copied word at the first DMEM read. Ares's two-minus-one issue
contrast is +19…+21 Count and Mupen's is −1…+1. Ares copies new in
eight of ten active two-line delay-88 visits with matching
console clocking and opening brackets. Mupen copies old in all ten,
with no joint aperture match in that comparison. The emulator
receipts retain the scoped host observer and component identities.

| Capture | RAW SHA-256 |
| --- | --- |
| Cold A | `9ecb837059257ee03eb771b393f71df4d8557e7269aa5585bbaca05271f6b8b8` |
| Cold B | `d2602854c8eb4f336bd59753ea0b1dc032a65bd7ca2a3b962f74f6676d374498` |
| ares | `2eca0b97e91a7bc7b99069fe9e203061e72ff8a78c39a5cff151809b44e087bd` |
| Mupen64Plus | `53932f9d688c5f0bd24a648515f08fd21a287a8f06151bd81c3a09390908bdb3` |

The archive indexed by ROM SHA-256 retains both boot transcripts,
the independent read slots and the signed native comparisons.

[Fixture and decoder](../memory.md#independent-short-read-cuts)

## Preloaded cache walker addresses

Two independent cold NTSC N64 boots used SummerCart64 direct boot
and libdragon `e356bf3f56f7`. All 768 arms passed on ROM
`e0f9ab668fa72cb40e13453a2f1d4cdea8ed8ab7f471b3bec31118eade1cac2c`.
The walk arena is still at physical `050000`, the PCM source
at `04C040`, and scanout at `026800`, as in `3bb53c5d…`.
The paired four-state loop runs at `80058000` in both schedules.
The templates differ only in the base-register fields of 16 timed
LW instructions. Checksums, endpoints, backing stamps and guards
passed. [Fixture and decoder](../memory.md#preloaded-walker-address-control)

The table shows the paired change in dirty-minus-clean Count
from one to two misses in the alternating order. It pools both
store slots and reciprocal visits. The last column subtracts the
dependent contrast from the matched preloaded contrast.

| Aperture | Audio | Dependent | Preloaded | Preloaded minus dependent |
| --- | --- | ---: | ---: | ---: |
| Closed | empty | −439 to −401 | −440 to −403 | −38 to +33 |
| Closed | active | −381 to −323 | −356 to −307 | −9 to +61 |
| Visible | empty | +673 to +836 | +585 to +806 | −213 to +104 |
| Visible | active | +594 to +899 | +527 to +815 | −358 to +119 |

The sign reversal persists in the preloaded schedule. The audio
descriptor advanced 24–112 bytes with the aperture closed and
24–128 bytes with it visible across the outer AI reads in both
schedules. Every empty arm read zero. The guest retains the beam
and AI read apertures alongside the exact inner CPU interval.

| Aperture | Dirty grouped minus alternating, dependent | Dirty grouped minus alternating, preloaded |
| --- | ---: | ---: |
| Closed | −7,908 to −7,587 | −7,908 to −7,784 |
| Visible | −9,151 to −8,722 | −9,152 to −8,795 |

| Aperture | Dependent absolute Count | Preloaded absolute Count | Paired preloaded minus dependent |
| --- | ---: | ---: | ---: |
| Closed | 8,824–40,786 | 8,624–40,789 | −372 to +109 |
| Visible | 10,414–46,525 | 10,170–46,455 | −247 to +592 |

The signed timing check applies the existing closed and visible
bands to each schedule. Both selected engines, ares v21 `214dd02e`
and Mupen64Plus v29 `171dd570`, pass the functional checks and
keep the one-to-two-miss change within −1 to +1 Count in both
schedules. The raw comparisons retain their signed deviations
against each cold boot. The earlier single-step loop remains
available as the default build target.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `28f764f86a317f7a9f294b59557b534da5b8c0fa61c2e0207f6e7c8f2fdd0560` |
| N64 B | `6f0a30084c63f580ae5f4e155a28599d28fe8c40e55f968415861b94390551c1` |
| ares v21 | `e7d1d895a5998ab4ffb3a29ee88f98055072fcabc9f20b3d8b4714cbd4a30199` |
| Mupen64Plus v29 | `2e266803b96a2be934b0ca443567d75077051255a907877a90e657af058efd8b` |

The validation archive is indexed by the paired ROM SHA-256.

### Split cache victim demand and return windows

Two independent cold NTSC SummerCart64 direct boots passed all 192
arms each on ROM
`c572310d12a2f603b4f0240e7164042d3e876d2e5615ae7504966cbcb3d964df`.
The test uses libdragon `e356bf3f56f7`, an Expansion Pak and four
neutral controllers. The original `e0f9ab66` packets pass their
existing checks. The full arm uses that cartridge's exact preloaded
assembly template at `80058000`. The three split templates differ
from each other only in the slot that reads the closing Count.

The table pools the two store slots and two reciprocal visits per
boot. Each value is the change in dirty-minus-clean Count when
going from one to two walker misses. The service estimates
subtract the adjoining apertures from separate matched trials.

| Aperture | N64 closed | N64 visible | Mupen closed | Mupen visible |
| --- | ---: | ---: | ---: | ---: |
| Full 512-step template | -349…-279 | +555…+813 | 0 | 0 |
| Primary to first demand | -1…+1 | -6…+5 | 0 | 0 |
| Primary to second demand | -1…+1 | +3…+5 | 0 | +0…+1 |
| Primary through second return | -1…+1 | +7…+19 | -1 | -1 |
| First walker service estimate | -2…+1 | +0…+10 | 0 | +0…+1 |
| Second walker service estimate | -2…+2 | +2…+15 | -1 | -2…-1 |

In the sampled group with visible video, the effect measures
+3…+5 Count before the second demand and adds
+2…+15 across its service aperture. Closed video has
a local second-service estimate of -2…+2. This early
sample leaves the source of the accumulated negative full-window
contrast open.

The hardware one- and two-miss openings lie +989…+1,329 Count
after the observed halfline 116 edge. Their closing samples lie
+1,063…+1,469 Count after it. The outer samples observe
40–128 bytes of AI progress during the whole walk.
The raw Count, beam, FIFO, payload, and backing observations retain
the actual phase and each store slot. They support timing comparisons
within the sampled group and the independent full-window holdout.

Selected Mupen `a87f5782` (manifest `f853b720`) passes the
structural checks on the exact ROM. The archived rows preserve
its signed differences against each hardware visit. Timing remains
observational in the companion decoder. The rebuilt legacy ELF
differs from the qualified image only in the failure-path assertion
line number. The original hardware image remains in the archive.

All 853 default-suite outcomes match by ID against `f9473ac`.
Both runs pass the separate strict #1157 host check.
The first candidate capture stopped at the transport startup line.
The fresh cold replay of the same ROM provided the full batch.
The ROMs, exact templates, signed rows and USB wire captures
are in
`Accu64Validation/runs/c572310d12a2f603b4f0240e7164042d3e876d2e5615ae7504966cbcb3d964df/`.
[Fixture and decoder](../memory.md#split-demand-and-return-windows)

#### Phase-matched early and late cache-victim windows

ROM `fc7dba00a04c35affd23e18b4e21eb46bd7daafbffacc5321542aae15fe49db1`
uses libdragon `e356bf3f56f7`. Both direct SummerCart64 NTSC
cold boots used an Expansion Pak and four neutral controllers.
All 1,344 arms per boot passed the device, backing, guard, data
and Count checks. All 624 within-boot contrast groups met the
beam and, where active, audio opening criteria. The preloaded
one- and two-miss schedules retain the original arena and code
addresses. The zero-walker and original split measurements
remain in the earlier cartridges.

Each table cell is in Count, pooled across both store slots,
three scheduled phases, two orders and two cold boots. The
interaction is the dirty-minus-clean difference for two demands
minus the same difference for one. The late prelude ends just
before the primary load in the group sampled after 504 steps.

| H_START / AI | Full clean, one demand | Full clean, two demands | Full interaction | Late prelude interaction |
| --- | ---: | ---: | ---: | ---: |
| Closed / empty | 25,008–25,026 | 34,861–34,906 | −485…−384 | −433…−373 |
| Closed / active | 25,013–25,194 | 34,898–34,952 | −424…−254 | −373…−259 |
| Visible / empty | 28,195–28,358 | 38,929–39,164 | +559…+877 | +519…+878 |
| Visible / active | 28,285–28,470 | 39,074–39,294 | +555…+888 | +507…+855 |

In the closed active-AI arms the early prelude interaction was
−11…+6 Count. The absolute full dirty intervals were
31,274–31,388 and 40,804–40,865 Count for one and two demands.
The late prelude captures most of the signed full-walk effect.
Later local cuts are at the same instruction slots, with their
own elapsed Count from the beam anchor. The outer brackets
do not pin the local bus phase at those cuts.

The selected Mupen core `fa9779bae878`, build `3911fe1f1f69`
under lock `5e19a1ab18a1`, passed all 1,344 functional arms.
Its clean full intervals were 28,928–28,929 and
40,960–40,961 Count in all four device settings, and its
full interactions were −1…+1. In the phase-matched closed
enabled-empty control, its clean absolute error across both boots
was +3,903…+3,921 and +6,054…+6,099 Count. The closed active
AI arms had pre-walk AI_LEN 456 in Mupen and 448 on hardware.
These have the same programmed schedule and a different
measured audio opening, so they are retained as unmatched.
The selected ares packet runner stops at 1,100 fields, before
this longer sweep publishes its packet.

Both archived `c572310d` console packets were decoded again.
On that cartridge the selected Mupen closed active-AI absolute
clean excess is +2,001…+2,031, +3,807…+3,855 and +6,072…+6,091
Count for zero, one and two demands. The one-demand dirty
excess is +894…+942. Those are same-schedule comparisons from
the original apertures.

Cold default runs at `ca6a2be` and `42004fb` match all
873 outcomes by ID. The original walk has an identical load
image, and the paired cartridges differ by one assertion
line-number byte each. The originally qualified ROMs remain
in their existing archives.

The exact ROMs, raw wires, native build pins, signed reference
comparisons and re-decoded absolute results for the original
split control are archived under
`Accu64Validation/runs/fc7dba00a04c35affd23e18b4e21eb46bd7daafbffacc5321542aae15fe49db1/`.
[Fixture and decoder](../memory.md#phase-matched-early-and-late-cache-victim-windows)

#### Fixed-admission cache history

Two direct NTSC SummerCart64 cold boots of
`ec5253b761230ebc7e2a208fd0644a5b67346ab5acbfe3d0f75e68e6fc87ded1`
passed all 128 arms. Both used libdragon `e356bf3f56f7`, an
Expansion Pak and four neutral controllers. The prior `f0ba4bac`
diagnostic also reverified 64 arms from each cold capture. Its timed
assembly matches the maintained observer. The new cartridge adds
the reciprocal demand address with the same prepared cache indexes.

All 32 dirty/cold cohorts and all 16 placement cohorts per boot
had intersecting demand-opening brackets. The queued cohorts had
common submission-relative Count windows and AI_LEN 448 at both
outer samples. Every hot demand took two Count. Near the incoming
primary (`052300`), clean cold demand took 18–19 Count, recent
dirty cold demand 29–32, and aged dirty cold demand 24. Near
the old victim (`050300`), the respective ranges were 22–23,
24–27 and 19. Both aged placements observed 168 Count from
the dirty primary return to the timed demand.

Each signed interaction is dirty-minus-clean cold service
minus dirty-minus-clean hot service. The final column is the
near-victim interaction minus the near-primary interaction.

| AI | Requested gap, Count | Near primary | Near victim | Placement contrast |
| --- | ---: | ---: | ---: | ---: |
| Empty | 28 | +10…+13 | +2…+4 | −11…−6 |
| Empty | 36 | +5…+6 | −5…−2 | −10…−7 |
| Empty | 48 | +5 | −4…−3 | −9…−8 |
| Empty | 192 | +5…+6 | −4…−3 | −10…−8 |
| Queued | 28 | +11…+14 | +4…+5 | −9…−7 |
| Queued | 36 | +5…+6 | −5…−3 | −11…−8 |
| Queued | 48 | +5…+6 | −4…−3 | −10…−8 |
| Queued | 192 | +5 | −4 | −9 |

The aged sign reversal follows changing the demand address
with the same measured dirty age and deadline. It establishes
placement dependence for this arena and schedule. The absolute
stamps and tags do not identify a specific internal RDRAM grant.

Under lock `5e19a1ab18a1`, selected Mupen `3911fe1f1f69`
and ares `3b2b44684681` pass the functional checks. Both give
zero aged dirty/cold interaction at both addresses. Ares
intersects all physical beam and audio openings. Mupen
intersects the empty-AI openings and samples AI_LEN 456
with a descriptor active. Its queued timing differences remain
same-schedule observations.

Cold default runs at `b2f2056` and `fb7df1d` match all 873
outcomes by ID. All four earlier walker cartridges retain
byte-identical ELF load images.

The exact cartridge, both cold wires, original diagnostic
provenance, and native comparisons are in
`Accu64Validation/runs/ec5253b761230ebc7e2a208fd0644a5b67346ab5acbfe3d0f75e68e6fc87ded1/`.
[Fixture and decoder](../memory.md#fixed-admission-cache-history)

##### Fixed-admission third-row refill

Two direct NTSC SummerCart64 cold boots of
`312b171f30dcd46ecaac41f683e4f983a013be7ef36db7b2c27e5fca9e19bdae`
passed all 96 arms each with an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. All 24 placement
contrasts and all 12 history contrasts per boot had intersecting
openings. Both queued-AI samples read AI_LEN 448 during the
timed interval. The primary return preceded the final demand
by 166–171 Count. The intervening load took 2 Count hot and
22–24 Count cold. Its cold return preceded the final demand by
70–75 Count. All hot final demands took 2 Count.

The bands below pool the reciprocal visits in both boots and
both AI modes. Each interaction is dirty-minus-clean cold
service minus dirty-minus-clean hot service.

| Intervening access at 054200 | Near primary 052300 | Near victim 050300 | Third row 054300 | Near victim minus near primary |
| --- | ---: | ---: | ---: | ---: |
| Hot load | +5…+6 | −5…−4 | +1…+2 | −11…−9 |
| Cold refill | −1…+1 | −1…0 | −1…0 | −1…+1 |

With the hot intervening access, cold final demand at `054300`
took 22–23 Count with a clean victim and 24 with a dirty victim.
After the cold refill at `054200`, it took 18–19 Count with
either victim state. After that refill, cold final demand at
either original placement took 22–23 Count. The control shows
that identical intervening service can remove the aged placement
effect in this schedule. The capture identifies neither the
physical bank decode nor the internal RDRAM grant.

Selected ares executable `be161b0ad9d9` and Mupen core
`b51c6fa25491`, under lock `1bddc81c646a`, pass the data and
device checks. Ares gives zero placement contrast in both
schedules. Mupen gives near-victim minus near-primary −1…0 with
the hot intervening load and zero with the refill. Its queued AI
openings differ from the physical AI_LEN. Both engines take
25–26 Count for cold final demands across all placements.

Cold default runs at `0df27b6` and `f22f3e0` match all 873 outcomes
by ID. The default load images differ only in the displayed revision.
The prior reciprocal cartridge retains byte-identical ELF load
segments. The raw wires, native packets, signed comparisons and
exact layout are archived under
`Accu64Validation/runs/312b171f30dcd46ecaac41f683e4f983a013be7ef36db7b2c27e5fca9e19bdae/`.
[Fixture and decoder](../memory.md#fixed-admission-third-row-refill)


##### Short-spacing third-row refill

ROM `762d8f7d84ebf39091710f318acb922c39dca269bb41aa2f4cca0c8938539783`
passed all 256 #1362 arms in each of two direct cold SummerCart64 NTSC
boots with the Expansion Pak and four neutral ports. All 384 visits
scheduled at the three short settings had observed issue separations
within 64 Count. Opening AI_LEN was 448 bytes. Warm demands took
exactly 2 Count. The existing #1345 also passed all 96 functional arms
on each candidate boot.

| Scheduled separation | Actual separation | Local third page, clean / dirty | Other-region third page, clean / dirty |
| --- | ---: | ---: | ---: |
| 26 | 25–28 | 22–23 / 30–33 | 18–19 / 25–27 |
| 36 | 34–38 | 22–23 / 23–24 | 18–19 / 18–19 |
| 52 | 50–54 | 22–23 / 23–24 | 18–19 / 18–19 |
| 192 | 190–194 | 22–23 / 24 | 19 / 18–19 |

Final cold service and issue separation are in CP0 Count. At the
shortest setting the demand starts 3–6 Count after the predecessor
return. Dirty-minus-clean adds +7…+10 Count locally and +6…+8 in the
other region across the eight matched pairs for each placement.
Moving the demand alone to the other 1 MiB region changes the
shortest clean contrast by −5…−3 Count and the dirty contrast by
−8…−3. With a dirty predecessor, short-minus-aged adds +6…+9 Count
at either third-page placement. The same-page and warm arms retain
their own absolute timings and signed results.

Both selected engines under lock `a49d2fc7…` passed 256 functional
arms on scoped ROM
`5330f0536e99c53b32c8c661b2b7a70ec20c3d7c65b73d3584b060d002b1adc6`.
Ares matches 255/256 opening apertures per physical boot and its
phase-matched cold-demand signed residual is 0…+9 Count. Its aged
cold demands take 25 Count at each placement. Mupen's aged cold
demands take 25–26 Count, with pre-demand AI_LEN 456 bytes. The
strict paired comparison keeps this FIFO difference visible and
excludes those samples from phase-matched residuals.

A fresh cold build of main at `b1e16be` passes all 910 startup
rows as expected. All 96 aged #1345 apertures on each candidate boot
overlap the corresponding main apertures. Their final LW differences
span −1…+1 Count. The existing #381 graphics-yield check passes on
main and fails on both candidate startups. Its first two-yield arm
takes 266,155–266,199 Count on main and 357,865–358,076 across the
candidates. All other existing row outcomes agree. This blocks the
landing gate. Exact ROM and build pins, raw captures, signed comparisons
and full startup transcripts are in the `762d8f7d…` validation
archive.
[Fixture and decoder](../memory.md#short-spacing-third-row-refill)


###### Exact refill-start separations

ROM `370f65f8d4a8c42d4d146b1eb48d558e4079fd3f14721eee5f181967d44d7777`
passed all 1,152 #1362 arms on each of two direct cold SummerCart64
boots. A bounded straight-line delay after the predecessor return
supplied separations skipped by the Count polling loop. Exact
comparisons use the actual start stamps and cross both predecessor
states and third-page placements at one predecessor base and cadence.
The issue brackets, PCM age and 448-byte opening AI_LEN match.

| Actual separation, Count | Local clean | Other region clean | Local dirty | Other region dirty | Boots with a complete match |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 26 | 23 | 19 | 32 | 27 | 2 |
| 27 | 22–23 | 18–19 | 30 | 25 | 2 |
| 34 | 22–23 | 19 | 24 | 18–19 | 2 |
| 37 | 23 | 19 | 23–24 | 18 | 1 |

The timing columns are CP0 Count for the final cold LW. At 34 Count,
dirty-minus-clean is +1…+2 locally and −1…0 across regions. The
37-Count capture has +0…+1 locally and −1 across regions. The decoder
retains the individual 37-Count traces from the second boot, where
the four cells did not form a matched comparison. The region groups
are defined by physical address bits.

The pinned Mupen capture under lock `a49d2fc7…` passes all 1,152
functional arms of the same code in a scoped main ROM. It reports
456 bytes at opening and has no strict cross-machine match to the
448-byte physical captures. The raw exact-start comparisons, prior
polling scouts and full startup transcripts are in the `370f65f8…`
archive. Both candidate startup batches reproduce the #381 failure
against the same current main baseline, so landing remains blocked.

##### Sustained dirty-refill control

The version 7 profile passed all 240 arms on two independent cold
NTSC Expansion Pak boots using direct SummerCart64, four neutral
ports and an isolated 4 Kbit EEPROM. Power-off intervals were
31.274 and 30.699 seconds.
Both boots also passed all 1,152 arms of the version 4 isolated
control. The scored ROM and archive SHA-256 is
`9d68489b6b094716a86e1f412f25df726d619735bef8dbb8b53fc5c10bdad832`.
The sustained packets have SHA-256
`5effb4f10d80ecf8250151d9eece12448529fe1a62f33cf7d365e39bf04f24f6`
and `21e374f87fd0412788d9ade6c46ec65ef8238be9524ed6a772ebf5092cbd2460`.

The physical primary tuples are `430180/432180/434300` and
`530180/532180/534300`, ordered old, incoming and successor.
The prefix uses the eight preceding cache indices on the same old
and incoming 2 KiB pages. The 604-byte copied sampler stays at
`801D8000` and has SHA-256
`680ce457dbd3cb1d7a8709fe4d6fb4f4b33338db06221aa3bc6176639a3830fc`.
The v4 and retouch assembly bodies match main byte for byte at
their original addresses. The original two v4 captures and scoped
ROM `2ebf9e17c701484db749c7f0608a279985d83b714b90fb15dc2238375228c31b`
remain independent controls.

Time is CP0 Count. This table combines both visits, both regions
and both successor deadlines for a dirty primary. Prefix time
runs from the first issue to the eighth dependent return. Recent
and aged primary times use the measured age of that eighth return.

| Prefix | First refill | Eighth refill | Eight-load span | Primary, recent | Primary, aged |
| --- | ---: | ---: | ---: | ---: | ---: |
| Hot | 2 | 2 | 13 to 14 | 22 to 23 | 22 to 23 |
| Clean | 23 to 24 | 18 to 22 | 155 to 168 | 18 to 19 | 18 to 19 |
| Dirty | 22 to 23 | 35 to 46 | 269 to 280 | 23 to 31 | 24 |

For dirty primaries with intersecting beam and PCM apertures,
equal AI_LEN and prefix-return ages within four Count, the
dirty-minus-clean prefix effect on the primary is
+5 to +12 Count in the recent window
and +5 to +6 in the aged window.
The first ordered uncached read returns the published victim marker
in all arms. Its interval spans
21 to 34
Count across the two boots. The measured backing load may itself
wait for publication. The decoder keeps the separate successor
and ordered-read stamps and the realized ages for each arm.

The selected ares build
`9542853446da3f5ed1c0e40a0154fb8f0760cc0cd378afffe758f6aef4b34526`
uses lock `d689a213eab573c0da41e1e88065dbcec6d59cb06f7f96eb4a7925282f7bd8bb`.
The option-off packet is byte-identical to the selected replay.
Both enabled variants use the same rebuilt CPU object
`f267c87d885ff162a8ac386fcccdc2810c0aa709225f62a572205d2f3efd0b5b`.
Compared with the completed-row-only variant, the separate-response
option reduces the first dirty refill and the entire eight-load
dirty prefix by 2–3 Count each. The eighth-read difference is
−1 to +1 Count. The final dirty primary also saves 2–3 Count
in each history. The ordered backing read remains 18 Count in
both variants. The archived long-copy holdout retains the separate
sustained geometry and its larger accumulated difference.

[Fixture and decoder](../memory.md#sustained-dirty-refill-control)

##### Dirty-prefix spacing

The version 8 profile passed 160/160 arms on each of two cold NTSC
Expansion Pak boots from the direct SummerCart64 ROM
`49dea0ae5a0108b5a355d7e0d5ac127f94d5e092ca01e87f365fc04ed0c5c3c6`.
Their packet SHA-256 values are
`a1543215fdee20e791600e06628f94b9b0359cfec4d1ff0219f5bc081d2ddc27`
and `8d8b8c565fc208428b1ec7e30d59d2b17f586e6f85b5f33d262f7586e79e87f0`.
The same profile passed after the targeted #1137 repeats on the scored
ROM `801f181b884e6f663efee50c79ed4acc55bada738cd9ca3bbdb409948a6dbddc`.
Its scoped packet is
`112deeac59a55b978e5a4801ce777e7d3c34766fce88d80e0626479c0ca16e36`.
All 160 arms also passed after the full suite, in packet
`05aa4f18685d6d0253c563f719ac65b0e9de3faa2a8ad305b11dccf00824a4eb`.
The linked layout proof retains the same version 8 measurement body
and the original five copied cache bodies.

Time is CP0 Count. Short and spaced visits returned from the seventh
load 2–3 and 18–19 Count before the eighth issue, respectively.
The measured seventh-to-eighth issue separations were 36–37 and 42–43.
The first refill took 22–24 Count with either spacing. The short
seventh and eighth took 33–34 and 32–33, and the spaced seventh
took 24. The spaced eighth took 24–28 in the two startup boots
and 24–32 in the scored ROM's two captures.

The table uses reciprocal short-minus-spaced pairs with intersecting
first-issue beam and PCM-age brackets and equal sampled AI_LEN.

| Capture | Pairs | First | Seventh | Eighth |
| --- | ---: | ---: | ---: | ---: |
| Cold A | 70 | −1 to +1 | +9 to +10 | +4 to +9 |
| Cold B | 63 | −1 to +1 | +9 to +10 | +8 to +9 |
| Scored ROM scope | 67 | −1 to +1 | +9 to +10 | +2 to +9 |
| Scored ROM after full suite | 67 | −1 to +1 | +9 to +10 | +1 to +9 |

Primary openings stay +2 to +4 Count after the common gate. Successor
openings stay +2 to +7 after their gate. Primary, successor and ordered
read contrasts are retained individually. For example, the matched
primary contrast spans −11 to +14 on cold A and −1 to +1 on cold B
and the scored scope. Both spacings retain the same payload, cache,
backing and AI witnesses.

Under lock
`682ee47bed2d9e463396de5225e210a048b33f9012a9aee3aeb55d68116d79d4`,
the selected ares `7953c7d` runs the scored ROM at 25 Count for
both first loads, with +9 and +8 Count short-minus-spaced on the
seventh and eighth. The detached open-page option gives 22–23 Count
for the first load, +10 and +9 for the late contrasts, and the same
34 and 33 Count short late loads. The option leaves the ordered
backing read at 18 Count. Signed ares ordered-read errors against the
scored scope span −16 to −3 Count in matched apertures.
Mupen `798753aa` completes all data and device checks and scores
60/160 timing arms. Its first refill takes 25–26 Count and ordered
reads take 1–2. Its opening AI_LEN is 456 versus 448 on hardware,
and its PCM-age brackets are disjoint from the scored physical scope.

The raw timings distinguish a first-response change from late
service in the same eight-address stream. The preceding writeback's
bus completion remains unobserved. The detached model and the
disjoint-index copy remain independent comparisons.

[Fixture and decoder](../memory.md#dirty-prefix-spacing)

##### Beam snapshot copy before AI submission

The version 9 scope uses direct SummerCart64 on an NTSC N64 with the
Expansion Pak, four neutral controller ports and a dedicated 4 Kbit
EEPROM. Both standalone cold scopes and the post-suite scope passed
all 72 arms on the beam-copy-only ROM
`f62efb5e9c58c552c1f63472fbbcef1243f2102f1b9b3aa303c62ec6440300c4`.
The cold packets are
`f09c248aaf02560041260a6e321e0c0b17badc0df10109d6d5a0649c52023922`
and `9e1c65cf7a68ee29106645336d5a7efd6f10e271c6b34b631424a81e34ea658e`.
The post-suite packet is
`d567b92560127a954063997aeaaa507ac8d6e42e0f0d2ebef1a18541e707cf1c`.
The final scored ROM and archive key are
`9d2e86ea207b324c0887022453ef89f4aaea1ffd0b17be563286944e2cea2ed9`.
Its cold scope passed all 72 arms in packet
`2cc60496f7dde82ffdf8c251939ece62aa434f2aed5a54bb4c49e6eaf3dcc025`.
The first post-suite scope of that ROM also passed all 72 arms in
packet `3dd14006f81aca78e4d7241811c65e7868944bf563aa6ded8ba3199d76009158`.
The separate full-gate repeat also passed the scope in packet
`cdbae9215c5588c54205ab9370b4bd39bb53158ace60e488afc6f557dfa5e452`.

The copied caller starts at `801DA000`, the cached source at
`801DA500` and the destination at `801DA700` or its uncached alias.
The shifted destination starts four bytes later. The first scout
found valid unrelated tags in some intended cold indices. Indexed
writeback and invalidation now establish empty indices before the
timed path, and the guest retains both tags for each view. The linked
proof retains all six earlier copied blobs and the 616-byte beam-copy
body across the two ROMs.

The snapshot-stage interval runs from the closing line-104 timestamp
to the stamp immediately before the copy call. It includes the four
cached stores and common call preparation. The caller-return interval
uses the helper's last instruction and the caller's first instruction.
The AI submission interval starts after the caller return and retains
the two MMIO stores and SYNC separately from the copy timing.

For the cold source and shifted uncached destination, the
physical scopes returned the following Count intervals.

| Operation | Snapshot stage | Copy-call bracket | Before AI submit | AI submit |
| --- | ---: | ---: | ---: | ---: |
| Return-only sham | 63–70 | 2–3 | 68–76 | 2 |
| Four word transfers | 63–70 | 6 | 72–79 | 6–7 |
| SDK memcpy | 63–70 | 23–24 | 89–97 | 2 |

The resident source stages in 7 Count. The same uncached destination
uses 23–24 Count for the shifted SDK copy, with the cold or resident
source. The return itself takes 0–1 Count. With a resident source and
an invalid cached destination, the first scope's SDK copy takes
62 Count at an aligned destination and 81 at the shifted destination.
The raw comparisons include the warmed destination and neighboring
word guards.

Under lock
`682ee47bed2d9e463396de5225e210a048b33f9012a9aee3aeb55d68116d79d4`,
selected ares `7953c7d` stages the empty source in 26 Count and selected
Mupen `798753aa` does so in 30–31. The detached Mupen AI-prefetch and
VI_CURRENT options give 448 bytes at the later observation and a
32-Count launch bracket. The selected Mupen reports 456 bytes and
10 Count. The hardware opening is 448 bytes and its first launch
brackets are 33–35 Count. Both emulator stacks retain the resident
source's 7-Count stage. All 72 native visits pass the data and device
checks. The cold stage is outside the physical timing band in each
native replay.

The shifted uncached SDK copy itself takes 23–24 Count on the
emulators. The reduced workload locates the shortfall before the
copy and retains the remaining AI and phase differences in separate
intervals. The original stack record and SDK call in the version 7
cartridge retain their own timing observations.

[Fixture and decoder](../memory.md#beam-snapshot-copy-before-ai-submission)


##### First store in the beam snapshot

The scored cartridge
`8c6b677d5c6cf57ed7b0c159dda8559026d3c9c16b313c1a526dabf764718186`
passed 48/48 version 10 arms on each of two direct SummerCart64 NTSC
Expansion Pak cold boots. The version 10 scope runs first on boot A
and after the original version 9 scope on boot B. The version 9 and
dirty-prefix version 8 controls also pass 72/72 and 160/160 on both
boots. The version 10 raw packets have SHA-256 values
`4d0236bdc919feb3f396e6117eb8f76f228579032a3ea93ab98194f07de6dc3b`
and
`ce7aa785d68c31e4cd31354fd5f5b8a598569b578cdb36a94d46f823e3d0357b`.
The warm caller at `801DA000` uses the original source and destination
lines. Its two optional Count slots are 16 bytes apart. The linked
version 9 body remains byte-identical to main.

| Source | AI | First SW cut | Fourth SW cut | Unstamped stage | SDK copy |
| --- | --- | ---: | ---: | ---: | ---: |
| One line, resident | Idle or active | 2 | 5 | 7–8 | 23–24 |
| Two lines, resident | Idle or active | 2 | 5 | 7–8 | 23–24 |
| One line, invalid | Idle | 64–65 | 67–68 | 69–70 | 23–24 |
| One line, invalid | Active | 65 | 67–68 | 69–71 | 23–24 |
| Two lines, invalid | Idle | 64–65 | 85–87 | 88–90 | 23–24 |
| Two lines, invalid | Active | 63–77 | 85–87 | 88–89 | 23–24 |

All intervals are CP0 Count. The cold-minus-resident one-line cost is
+62 to +63 Count in all eight aperture-matched first-cut pairs. The
same-layout active-minus-idle effect at that cut is 0 to +1 Count.
The cold split-minus-same contrast at the fourth store is +17 to
+20 Count. The active split first-cut arm retains a 77-Count sample on
boot A. It reaches the copy stamp 25 Count later, within the 24–25
Count seen after the first-cut stamp on all other cold split visits.
The guest sampled 496 and 480 bytes around the active store window
and zero on both sides in the idle arm.

On reference lock
`119d28462523b60d7e4566808472b21598c3bfcd670dc994a952458f246a624c`,
the scoped ares `b3141e49` and Mupen `0f1c76d2` replays complete all
48 arms with correct data and device witnesses. Both score only the
24 resident arms. Their first one-line cold cuts are 21–22 and 25–26
Count, respectively. Matched idle first cuts are −43 to −42 Count
on ares and −38 on Mupen. Active Mupen samples 504 and 488 bytes
around the window. The SDK copy still takes 23–24 Count on both.
The measured one-line shortfall is already present at the first SW cut.

[Fixture and decoder](../memory.md#first-store-in-the-beam-snapshot)


##### First cached access after the beam bracket

The cartridge `b02efc3b19d337ccc479d549968c97200be50ec8138b2a765fb49f6eba8b9c03`
completed all 96 version 11 arms on each of two direct SummerCart64 cold
boots with an NTSC Expansion Pak console and 30 seconds off. Boot A ran
version 11 first. Boot B ran version 10 first. Both passed all 48 version
10 arms. The original aligned idle one-line first store remained 64–65
Count with an invalid tag and 2 with a resident tag. Version 11's aligned
resident LW and SW controls took 1–2 Count across the full matrix.

| Halfline 104 aperture | Predecessor | Cold LW | Cold SW |
| --- | --- | ---: | ---: |
| Early | VI_CURRENT | 32–33 | 34–35 |
| Early | Cause | 31–32 | 32–33 |
| Late | VI_CURRENT | 22–23 | 24 |
| Late | Cause | 22–23 | 23–24 |

All intervals are CP0 Count. In intersecting early apertures the
VI_CURRENT-minus-Cause difference was 0 to +3 Count for cold accesses.
With Cause, early minus late was +8 to +9 for LW and +8 to +10 for SW.
The early cost in this scope persists for both access types without a
final VI register access. The original 64–65 Count sequence remains a
separate observation.

At the late opening, the short uncached predecessor returned 12–13
Count before the demand and the aged predecessor returned 81–82 Count
before it. Within those separate age groups, target-page minus
other-page cold demand was −5 to −2 Count short and −4 to −3 aged.
At the early opening, the short predecessor moved the actual demand
about 35 Count later than the Cause arm. Same-page minus other-page
within that shifted short aperture was −4 to −3 Count. The early
aged comparison was −1 to +1. The raw timings retain these phase
and age differences.

Both selected engines complete all 96 arms under lock
`157b876e2d42cee3ad6c2b54966524a5f505edb88f92baabec189cf2af908da6`.
Every same-key aligned physical/native comparison intersects under the
recorded line-period and edge bounds. At the early Cause opening,
ares `72b1cb1366ad` is −7 to −6 Count on cold LW and −12 to −11 on
cold SW. Mupen `7d9d31fe4776` is −6 to −5 and −8 to −7, respectively.
The late same-page minus other-page contrasts are zero on ares and
−1 to +1 Count on Mupen for the short and aged cold arms.

Version 11 raw packet SHA-256 values are
`fdfdfd58040ec200db63b54fb337817474ebc0a7f91a1391465f2ca48182d487`
and `72d33f9b040fccdb763e6976bf7ab37647a1944fbb1fa158436a4f490bc9e21d`.

[Fixture and decoder](../memory.md#first-cached-access-after-the-beam-bracket)


##### First-access refresh and vertical windows

Cartridge `3dd9542ed351bdfb87033bcdf1de3495fc3a3e81edd8667bd9c747fe0526c8f0`
passed all 240 version 12 arms on both direct SummerCart64 NTSC cold
boots with Expansion Pak. Each boot also passed the 96 version 11 and
48 version 10 holdout arms. The original version 10 first SW took
64–65 Count cold and 2 resident. Version 11's early Cause LW/SW
took 31 and 32–33 Count. Version 12 fixes its cached demand at a
separate +3040 Count deadline measured from the line-102 closing stamp.

| V_START | RI refresh | Predecessor +2928 | +2952 | +2976 | +3000 | +3024 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Closed | Enabled | 21–22 | 21–62 | 35–45 | 21–22 | 21–22 |
| Closed | Paused | 23 | 23–26 | 23 | 23 | 23 |
| Passing | Enabled | 21–22 | 21–22 | 60–64 | 35–39 | 21 |
| Passing | Paused | 22 | 22–41 | 22 | 22 | 22 |

The table pools raw uncached predecessor durations in CP0 Count over
both page placements, both demand opcodes, and the two reciprocal visits
on each boot. Cause takes 2 Count. With both gates active, +2976 has
projected predecessor issue ages from −4 to +35 Count around the
line-104 transition. The combined effect is phase-sensitive. At +2952
the longer values occur in different column combinations and are
retained as individual rows.

At +2976, refresh-enabled minus paused was +12 to +22 Count with
V_START closed and +38 to +42 with V_START passing. The four-way
interaction was +16 to +30 Count. The following cached demand changed
by −1 to +1 Count in the matched refresh pairs at that opening.
With V_START passing and refresh enabled at +2976 and +3000, the
predecessor returned only 3–4 Count before the cached demand.
The gate and demand apertures stay separately recorded.

Both selected engines completed the exact 240-arm workload under lock
`7152a7f45817b8db7743c574c33ecd688fa43a16755f0c372d656da5e521c413`.
Ares takes 18 Count for every uncached predecessor. Mupen takes
1–2. With both gates active at +2976, across all 16 same-key matches
each, ares is −46 to −42 Count and Mupen −63 to −58 relative to
hardware. Their single-gate contrasts are within one Count of zero.

The first preflight ROM missed the opening beam transition in its
first arm on both console boots. That arm entered the copied routine
after warming it inside the gate. The final ROM warms before the
gate and arms earlier on halfline 100. Its recorded paused windows
were 4,409–4,442 Count and all restores verified. The timed
instruction words and scheduled predecessor and demand cuts are unchanged.

Raw version 12 packets have SHA-256 values
`376d6d3c47cf3718a4993800ee4633737767c6f3cf2878178f3d54a314751b18`
and `8c4d9942b71956319d10538d828ca4154491336166bc6960c21cb98bba10c1f2`.

[Fixture and decoder](../memory.md#first-access-refresh-and-vertical-windows)


##### RDRAM page history by predecessor and age

Two independent direct SummerCart64 NTSC cold boots with Expansion Pak
completed all 168 RAP1 visits on ROM
`d500703167a6c2c37f84ab4a35fb3b0f0cfa98806964822434941632ca64515a`.
All 120 signed contrasts per boot had intersecting predecessor
and demand openings and actual return-to-demand ages within two Count.
The paused windows lasted 490–769 Count and restored RI throughout.
Both ROM timing scores are 3 Count against the two-Count minimum.

The table pools both boots with refresh paused. Negative values
mean the first-named demand is faster. The last column compares the
dirty victim page against the fetched page after dirty replacement.

| Actual return-to-demand age, Count | Uncached fetched minus other | Clean fetched minus other | Dirty fetched minus other | Dirty victim minus fetched |
| ---: | ---: | ---: | ---: | ---: |
| 25 | −4…−3 | −5…−4 | −1…+1 | −5…−4 |
| 65 | −4…−3 | −3 | 0 | −5 |
| 92–93 | −4…−3 | −3 | 0 | −6…−5 |
| 107–108 | −4…−3 | −4…−3 | 0 | −6…−5 |
| 162–163 | −4…−3 | −5…−3 | −1…0 | −4 |
| 193–195 | −4…−3 | −4 | −1…+1 | −6…−5 |

At 193–195 Count with refresh paused, the uncached and clean arms
take 18–19 Count on the fetched page and 22 on the third page. Dirty
replacement gives 18 on the victim page and 23–24 on the fetched
and third pages. Both reference engines take 25 on all of those
final demands.

With automatic refresh enabled, the fetched-page advantage for
uncached and clean predecessors is 3–4 Count across the sweep.
At the longest gap the dirty victim page is 4–6 Count faster than
either of the other two pages. These comparisons
bound the behavior through the last sampled age. The ordered backing
guard confirms the dirty word after both loads. It leaves the exact
writeback publication time open.

Selected ares and Mupen64Plus under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`
complete all 168 functional arms. Every same-arm timing bracket
intersects both console witnesses. Both engines give zero for
all aged paused placement contrasts and miss the ROM timing grade.

The first pilot encountered a stopped beam. The final code aligns
before stopping VI. During calibration the physical Index Load Tag
record used the same state bits for the dirty victim and a valid
refill. The maintained guard checks the valid tag and verifies the
dirty data through its old and ordered backing witnesses.

The existing #1345 scope passed 96 visits on the same integrated ROM.
Its packet confirms arena `1D0000` and the same cached predecessor and
demand placements. The original #1362 version 12 scope passed all
240 visits on the initial integrated build. The repaired build retains
its 416 installed bytes at `801DA000`.

The handoff SHA-256 is
`86156460c462e547d2ea1b8cf02e5c517b4b4c9de173731561256c2f82255075`.
The exact ROM, ELF, raw packets, Count brackets and signed comparisons
are in `Accu64Validation/runs/e97fe775c9dac8146a2d371c6fa71154dc8a147b30987189a29c29337da6fa5a/`.
[Fixture and decoder](../memory.md#rdram-page-history-by-predecessor-and-age)

## Dirty victims with two intervening walker loads

Two independent cold NTSC N64 boots through an EverDrive-64 X7
ran standalone ROM
`3bb53c5d5392368028f6024523a611f0dffd0cfde8775d2047a2c26f744e306e`
with libdragon `e356bf3f56f7`. All 384 arms passed. They used
the same 512-iteration loop at `80000480` with fixed load and
store PCs. Checksums, endpoints, eviction stamps, and final
backing guards passed in all clean and dirty placements.
[Fixture and decoder](../memory.md#dirty-victims-with-two-intervening-walker-loads)

The table pools both store slots and reciprocal visits.
The first three timing columns are signed dirty-minus-clean
Count for the alternating order. The last column subtracts
the one-miss dirty cost from the two-miss dirty cost within
each paired visit and store slot.

| Aperture | Audio | Zero misses | One miss | Two misses | Change from one to two |
| --- | --- | ---: | ---: | ---: | ---: |
| Closed | empty | +1,550 to +1,574 | +6,270 to +6,274 | +5,834 to +5,838 | −440 to −432 |
| Closed | active | +1,563 to +1,610 | +6,179 to +6,254 | +5,871 to +5,959 | −353 to −261 |
| Visible | empty | +3,169 to +3,200 | +6,247 to +6,405 | +7,100 to +7,246 | +698 to +853 |
| Visible | active | +3,182 to +3,236 | +6,350 to +6,579 | +7,071 to +7,324 | +555 to +871 |

Dirty grouped-minus-alternating timing was −7,923 to −7,588
Count closed and −9,161 to −8,795 Count visible. Across all
arms, absolute CPU time was 8,825–40,797 Count closed and
10,415–46,456 Count visible. The signed store-spacing and
audio contrasts stay available by placement. The timing check
requires negative grouping contrasts and an alternating change
in dirty cost within −600 to −150 Count closed and +500 to
+1,100 Count visible.

The active descriptor advanced 24–112 bytes closed and
24–128 bytes visible across the bracketing AI_LEN reads.
The empty arms read zero throughout. On hardware the outer
Count bracket began 395–515 Count before the CPU start and
ended 141–214 Count after the CPU end. The two STATUS reads,
AI_LEN, beam, raw MI and absolute Count values are retained.
AI progress is measured across that aperture. Active-minus-empty
CPU differences span −17 to +164 Count closed and −156 to
+439 Count visible.

Selected Mupen64Plus v29 `171dd570` and ares v21 `214dd02e`
passed the functional and grouping checks. Both give −1 to
+1 Count for the change in alternating dirty cost from one
to two misses, including the visible arms. The archive retains
signed absolute and contrast differences against each independent
console packet. These are measurements of the synthetic workload.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `342df031f00eaf6032ed21929223ca96b91d3f0bf48a6d21c4ab711e71710a85` |
| N64 B | `f33efa01a7bb6db82e45d73baeed6d16780ff56368d4388cb42eaca874c152ba` |
| ares v21 | `7b601cf2d0428b4429ea221806032779f764aaf87bb81d1cab2bbc177f241441` |
| Mupen64Plus v29 | `3f89dd0f1c5e7341a68bd5f38bbb078ff3b227e71b34c3e67b061bf0d695e247` |

The validation archive is indexed by the standalone ROM SHA-256.

## Closed-aperture D-cache traversal with silent AI

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`18a552d11870f8848f7ffd074b4a54b4b2b0f1ada8803f4bda4aefec2cd33d9e`
built with libdragon `e356bf3f56f7`. Both passed all 64 arms,
their warmup walks, endpoint and checksum checks, and complete
uncached readback and guard checks. Each active descriptor
drained before the next trial. [Fixture and decoder](../memory.md#weighted-walk-with-a-closed-horizontal-aperture-and-silent-ai)

The companion and #1018 have identical instruction words from
the first through the last Count read in the weighted kernel.
The new Count anchor store is after both reads. The quiet #1018
diagnostic's loadable segments compare equal to the previous
build apart from the revision label.

The table pools both cold boots. Grouped minus alternating
uses matched visit, spacing, AI state and bank placement. Warm
walks took 28,673–28,674 Count at either spacing in every
audio and visit order, with paired differences from −1 to +1.

| Spacing | AI | Conflicting alternating | Conflicting grouped | Grouped minus alternating |
| ---: | --- | ---: | ---: | ---: |
| 16 bytes | Empty | 118,663–118,680 | 106,395–106,429 | −12,285 to −12,234 |
| 16 bytes | Active | 118,792–118,827 | 106,751–106,802 | −12,071 to −11,990 |
| 32 bytes | Empty | 118,660–118,680 | 106,395–106,429 | −12,285 to −12,234 |
| 32 bytes | Active | 118,801–118,822 | 106,706–106,763 | −12,095 to −12,056 |

| Spacing | Active minus empty, alternating | Active minus empty, grouped |
| ---: | ---: | ---: |
| 16 bytes | +112 to +159 | +326 to +407 |
| 32 bytes | +131 to +162 | +308 to +346 |

The second table covers conflicting banks only. In matched
active grouped visits, 32-byte minus 16-byte spacing ranges
from −82 to −4 Count. The other conflicting stride contrasts
overlap zero and remain telemetry.

The timed repeat began on VI_CURRENT 116 or 168, 158–416
Count after the sampled transition in empty arms and 163–208
in active arms. All 64 active brackets recorded a LEN decrease.
Warm arms showed 72–80 bytes, while conflicting arms showed
288–328. The active LEN brackets open 39–40 Count before
the measured start and close 48–53 after the measured end.
They witness descriptor progress within that aperture.
No individual RDRAM grant is timestamped.

Selected ares `61d2149d` and Mupen64Plus `171dd570` pass
the data, phase and AI state checks. Both miss the conflicting
grouping and active-minus-empty timing checks. ares reports
zero for both contrasts. Mupen64Plus reports −1 to +1 Count
for each across the matrix. Native receipts pin the exact
components used for this standalone ROM.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `c408292390acd6aef43d4e8d507c1aa7861581840f3103c2d062330a57c2c4d3` |
| N64 B | `9bbec2a5c4a2ce995ec03b0ba7fb4ee7d5820614492ddb3fa674d9a3b236beea` |
| ares | `d7328cf383578a71692bde8f61bec22e7ba8b824f2fe64cf34e150cf1ae6701d` |
| Mupen64Plus | `a3155a2905ae37794b86d490d95c14dfb8bb2dbe8836e64d55864f39b9346b79` |

The validation archive is indexed by the standalone ROM SHA-256.

## Cached LD to cached or uncached SD

ID 858 matched on two cold NTSC N64 boots and both targeted USB
reruns using an Expansion Pak, EverDrive-64 X7 and four neutral
controllers. All 160 samples completed with the expected last
word, full readback, unchanged source and guards. Both 777-row
cold batches preserved the earlier outcomes apart from #1137,
which changed from the preceding ROM's timing difference to a
match. OBS was unavailable during calibration. The captures retain
the raw USB packets and separate Count and VI observations.
[Fixture](../memory.md#cached-ld-to-cached-or-uncached-sd)

The two cold boots used ROM SHA-256
`ee118bd97128d4c770282b3e4e3d000ba3a790a80c5af74fc594e70a099d8da0`
with libdragon `e356bf3f56f7`. Cached source `500000` and
destination `502A00` were common to every arm. The cold and USB
paths both used the fixture stack at `80503E78` during sampling.
When the destination was cached, the timed uncached read returned
the old sentinel and all backing words retained it until the
explicit line writeback. For the uncached destination, the timed
read returned the new last doubleword. Both arms checked the
remaining payload and the guards through KSEG1.

| VI | Doublewords | Cached pre-SYNC loop | Uncached pre-SYNC loop | Uncached minus cached | Uncached post-SYNC read |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stopped | 301 | 903–904 | 2,680–2,721 | +1,776 to +1,818 | 54–91 |
| Stopped | 309 | 927–928 | 2,788–2,794 | +1,861 to +1,867 | 54–55 |
| Visible, line 192 | 301 | 903–904 | 3,235–3,253 | +2,332 to +2,349 | 54–55 |
| Visible, line 192 | 309 | 927–928 | 3,308–3,325 | +2,380 to +2,398 | 77–81 |

All intervals are CP0 Count ticks. The loop columns end at the
Count read immediately after the last iteration and before
SYNC. The elapsed time from that sample through the post-SYNC
Count read was one tick in every copy arm. The dependent
backing read took 18–19 ticks in the cached arm. Empty-copy
controls measured
23–24 ticks for the stopped-VI read and 43–53 with visible VI.
The read interval includes the read and the next Count sample.
The paired uncached loop cost rose by +517 to +573 Count with
scanout, while the cached loop deltas stayed within one tick.
Adding eight doublewords cost +69 to +114 Count on the quiet
uncached path and +63 to +88 Count with scanout.

The motivating S64A game capture starts at the preceding stock
synthesis-end timestamp. The observer reads its end Count
immediately after the final iteration. It then stores the
timestamp, executes SYNC and publishes the record. The game
interval includes copy-entry bookkeeping. The fixture starts
Count at loop entry and reports the post-SYNC sample separately.

Calibration identified a fixture-induced cache conflict. In the
menu path the original copy destination shared data-cache indices
with the active stack and cached stores published five or ten
words before the explicit writeback, depending on placement
and count. The corrected fixture isolates the sampler stack and
avoids a cached SDK console-type read during the measured sequence.
The initial calibration and the recorded menu stack are retained.

Sealed Mupen v27 on the same two-boot ROM passed the cache,
backing, and guard checks and returned timing-only `0x100`.
Across the matched aliases its loop difference stayed within
one Count. The reference lock was
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The loop gate uses the broad +1,024 to +3,072 Count interval
on the paired alias difference. Absolute timings, VI and
copy-size comparisons remain separate measurements.

| Capture | Raw SHA-256 |
| --- | --- |
| First cold N64 boot and USB rerun | `6c53907f80ea6e7e0fc41137ead469dc074771c6319a640db6c760dc45ff1387` |
| Second cold N64 boot and USB rerun | `deb600e5fce7aeb62c0f6f45e15f6ef66789bff3898fb9e617523e2832945cb7` |
| Sealed Mupen trace | `4c814c32a658bdadd7531bec334fc478d600908a5898b3aa5f1013f4284b5cc2` |

The ROM, ELF, calibration captures, exact reference components,
raw snapshots and verifier are archived under
`Accu64Validation/runs/ee118bd97128d4c770282b3e4e3d000ba3a790a80c5af74fc594e70a099d8da0/`.

The combined ROM with the landed SI suite used SHA-256
`6049566e71f64614255ca4d92807d5c893d91eaf9f9304d4e2bccb60174c0438`.
Its 795-row cold batch and targeted rerun passed all 80 samples.
It reproduced the paired loop costs at +1,813 to +1,863 Count
with VI stopped and +2,332 to +2,398 Count with visible VI.
The cold report retained the X7 #139 difference. #544 measured
76,672 Count, inside its existing band on this boot. Every other
prior outcome agreed with the 794-row SI baseline.

Sealed Mupen v27 on this exact combined ROM passed the data
controls and also returned timing-only `0x100`. Its uncached
loops took 903–904 Count for 301 words and 927–928 for 309 in
both scanout states. Against the combined hardware ranges that
is −1,818 to −1,813 Count and −1,864 to −1,860 Count with VI
stopped, and −2,350 to −2,332 and −2,398 to −2,379 Count with
visible VI. Its uncached read interval took 1–2 Count.

The landed default ELF differs from the combined capture only
in its displayed revision label and the source line passed to
an SP I/O assertion. The linker places a CPU-only DMEM backup
in an existing alignment gap. Combined optional diagnostic
builds allocate their SP I/O results on the heap, preserving
the fixed hardware fixture addresses. All eight build modes
and the 75 host tests were checked. The integrated USB and
sealed trace SHA-256 values are
`79724d8e51556f380e8024015075343947a296274bcab16926270abd2231dde4`
and `7f70667dd9a7aea2c1345f339198c0eaf6e89d10135b860fdf51f482ea25e53b`.
The integration archive is
`Accu64Validation/runs/6049566e71f64614255ca4d92807d5c893d91eaf9f9304d4e2bccb60174c0438/`.

## CPU parser and weighted pointer traversal

ID 1018 was built from the test sources in `142ed31` with the
pinned SDK and `ACCU64_CPU_TRAVERSAL=1`. The measured ROM
has SHA-256 `ec1cc1176390e208b413040e5f5f73a745f3f778ad4ab310243f65fb7f066d31`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed ID 1018 in the startup batch
and on `RUN 1018`. Independent checks decoded the USB framing
and verified bank placement, every checksum and endpoint, and
all signed pair calculations. The six diagnostic optical packets
match their USB reports. The ranges include the startup and
targeted generations of all four trial pairs from each boot.
[Fixture and build option](../memory.md#cpu-parser-and-weighted-pointer-traversal)

| Workload and preparation | N64 Count | ares v17 − N64 Count | Mupen v24 − N64 Count |
| --- | ---: | ---: | ---: |
| Parser, shifted, warm | 466 | 0 | +64 |
| Parser, same-index, warm | 3,307 to 3,355 | +119 to +167 | +183 to +231 |
| Parser, shifted, cold | 788 to 820 | −29 to +4 | +40 to +72 |
| Parser, same-index, cold | 3,628 to 3,666 | +132 to +171 | +202 to +240 |
| Walk, shifted, alternating | 28,673 to 28,674 | 0 to +1 | +2,047 to +2,049 |
| Walk, same-index, alternating | 117,879 to 117,923 | +7,007 to +7,051 | +9,054 to +9,099 |
| Walk, shifted, grouped | 28,673 to 28,674 | 0 to +1 | +2,047 to +2,049 |
| Walk, same-index, grouped | 105,970 to 106,121 | +18,809 to +18,960 | +20,856 to +21,008 |

| Signed contrast | N64 Count | ares v17 Count | Mupen v24 Count |
| --- | ---: | ---: | ---: |
| Parser same-index − shifted, warm | +2,841 to +2,889 | +3,008 | +3,008 |
| Parser same-index − shifted, cold | +2,815 to +2,877 | +3,007 | +3,008 |
| Parser cold − warm, shifted | +322 to +354 | +325 to +326 | +330 |
| Parser cold − warm, same-index | +285 to +359 | +324 to +325 | +330 |
| Walk same-index − shifted, alternating | +89,205 to +89,250 | +96,256 | +96,256 to +96,257 |
| Walk same-index − shifted, grouped | +77,296 to +77,448 | +96,256 | +96,255 to +96,257 |
| Walk grouped − alternating, shifted | −1 to +1 | 0 | −1 to +1 |
| Walk grouped − alternating, same-index | −11,946 to −11,794 | 0 | −1 to 0 |

Signed differences against N64 use native minima minus console
maxima and native maxima minus console minima. The console
spread and the broader guest bounds apply to the authored
schedule. Both selected emulators return the expected
checksums and endpoints with a timing-only bitmap of
`0000B000`. The failed contrasts are both walk placement
penalties and the bank-grouping benefit at the same index.
[Head-load stage comparison](../coverage.md#early-head-load-retrace-deadline)

The optional build changes the RDRAM layout used by the older
#378 and #393 fixtures, which differ in its startup report.
The separate 612-row standard build from `98316ae` passes all
three USB generations with the established #139 EverDrive exception.
All three standard optical packets match those USB results.
The updated standard screenshots use that capture.

- Diagnostic boot 1 USB wire SHA-256 `b6bdc159de24352f68e01974f06daf2d42033568637467e2bb4b2ba53a8dfec7`.
- Diagnostic boot 2 USB wire SHA-256 `ffb9b08c811a7d22abc9b7ed8fe97aec64328f854a6a2ccd83a8b0cc198be584`.
- Mupen v24 same-ROM machine packet SHA-256 `74cf37ed443d1a5f70f47915b04e917f46486d08f5a5a2f6b6b67e79b23f809f`.
- ares v17 same-ROM machine packet SHA-256 `f64f6c30926cc7521f7ad7572a9a4112fd81857562ca5ba0d0a6172be648a0ef`.
- Standard ROM SHA-256 `620aae1a2f93f6f88ab61901c4753f91f25130b6bdc898adfcdc3c11945a7d93`. USB wire SHA-256 `fa861d22445159e0d1960080881df4486201da3897f687b315e0e56b8b1b220f`.

### Quiet parser and weighted-walk checkpoints

Each of two independent direct NTSC Expansion Pak boots passed the
384 visits of #1018 parameter 1, with CPU traversal enabled at
runtime. The original full-run grades also passed on both boots.
The prefix paths use complementary Count halves and a physical
CPU/RCP reference, with matching program counters during training
and measurement.

| Resident instruction path | Exact examples in CPU clocks |
| --- | --- |
| Shifted parser, 16 / 32 records | 120 / 236 at every phase |
| Same-index parser, first 16 records | 817 / 816 / 816 by residue |
| Shifted weighted, first step | 17 at every phase |
| Same-index weighted, first step | 54 / 53 / 53 for both orders |
| Same-index alternating, steps 63 / 64 / 65 / 66 | 3589 / 3646 / 3703 / 3760 at residue 0 |
| Same-index grouped, steps 63 / 64 / 65 / 66 | 3222 / 3273 / 3331 / 3381 at residue 0 |

The warmed same-index placement pays a cost from the first measured
step. The grouped prefix's increment rises from 51 to 58 clocks as
the body first loads a record in the second bank, then returns to 50
on the next step. The observed difference localizes the added cost
to the bank switch with the final link load included. These scoped
captures are archived with the
[quiet load timing checks](cpu.md#dlr1-quiet-train-checkpoints).

## Phased cached workload across VI and SP delivery

Two direct NTSC SummerCart64 cold boots of
`5473373d25f14ca4a038b47dc0dda9673302f767f4d3a2569b9d49b3038006a5`
passed all 72 arms each. Both used an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. Each boot has 36 disjoint
SP-first brackets, 32 disjoint VI-first brackets and four
overlapping pairs. The early/late SP release times and the three
worker launches stay separate in the report. Worker checksum,
saved successor pointer, SP tag, backing guards and restoration
of the exception vector and interrupt mask all passed.

Each boot has 28 in-work continuations with immediate delivery
and 28 with the post-ERET peer. The deferred arms see both raw
levels during or before the work and service them after the
last slice, with no worker resumption pending. Count is sampled
at the exception vector, around ERET, and by the first
instruction of the original worker's next slice.

| Delivery | Service entry to EXL exit | EXL exit to original worker |
| --- | ---: | ---: |
| Immediate | 121–262 Count | 267–704 Count |
| Immediate with peer | 121–131 Count | 1,848–1,961 Count |
| Deferred | 126–192 Count | No worker continuation |

The peer itself took 1,537–1,563 Count with EXL clear and CPU
delivery masked. For paired visits with both worker continuations
observed, the peer-minus-immediate exit-to-resume interval was
+1,236…+1,649 Count at SP and +1,565…+1,687 at VI. The raw
assertion-to-service bounds in deferred mode were
8,467–22,085 Count at SP and 9,740–20,064 at VI. Cold slices
sum to 11,196–11,272 Count and warm slices to 6,173–6,178.
Worker wall time includes the scheduler checkpoints and any
peer work between slices.

Selected ares `07f7bfc` (executable `be161b0ad9d9`) records
56 continuations and both disjoint event orders. Mupen core
`909f72251692` records 32 continuations. Its SP completes
first in all 72 arms and the live SP completions precede
the worker. Both pass the data and ordering checks for their
observed schedules under lock `610540fd6873`. These are
comparisons of the authored checkpoint schedule. The first
parser's retail thread residence remains separate evidence.

Cold default runs at `bebabdf` and `048e13b` match all 873
outcomes by ID. The default load images differ only in the
displayed revision.

The exact cartridge, linked marker instructions, cold USB
wires, native packets and signed intervals are in
`Accu64Validation/runs/5473373d25f14ca4a038b47dc0dda9673302f767f4d3a2569b9d49b3038006a5/`.
[Fixture and decoder](../memory.md#phased-cached-workload-across-vi-and-sp-delivery)

## Repeated dependent D-cache conflicts

Tests 1010–1017 were integrated on top of `7cd2d39` with the
[pinned libdragon SDK](../development.md#build-locally). The source archive build used
the CRC1 build identifier. ROM SHA-256 `fe96c7aba4f7373962395951a0b48aadb3a84cf245b220ddd8562f5938376140`.

An NTSC N64 with an Expansion Pak and an EverDrive-64 X7 cold-booted
from volatile USB after 5.021 seconds powered off.
The Teensy supplied neutral input on four ports. All eight new rows
passed at startup and in targeted reruns. The full batch completed
571 rows with 197 exact matches, 140
timings in range, 231 observations and one expected
breakpoint. The documented X7 boot-format difference (139) and early
controller fixture timing (539) were the only exceptions.

Each boot measured eight paired samples per row across the cold
batch and targeted reruns. The calibration and qualification boots
used the same RAM placement. The calibrated backing witness was the
penultimate stamp for the second line of the dirty conflict arm.
The final ROM checks that stamp independently from the eventual
writeback. All pointer and flush checks passed.
[Test schedule](../memory.md#repeated-dependent-d-cache-conflicts)

| ID | N64 control Count | N64 treatment Count | N64 paired range | Calibration paired range | N64 median | Mupen v23 median | v23 minus N64 median |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1010 | 20,525–20,531 | 192,529–192,567 | +172,004 to +172,038 | +171,989 to +172,038 | +172,036 | +192,465 | +20,429 |
| 1011 | 198,667–198,732 | 341,530–341,572 | +142,840 to +142,869 | +142,796 to +142,864 | +142,863 | +192,465 | +49,602 |
| 1012 | 198,675–198,743 | 372,592–372,604 | +173,861 to +173,925 | +173,846 to +173,919 | +173,886 | +192,465 | +18,579 |
| 1013 | 22,575–22,580 | 260,987–261,033 | +238,412 to +238,458 | +238,401 to +238,450 | +238,443 | +264,127 | +25,684 |
| 1014 | 198,757–198,808 | 478,491–478,543 | +279,724 to +279,756 | +279,726 to +279,756 | +279,739 | +272,327 | −7,412 |
| 1015 | 198,763–198,795 | 478,492–478,558 | +279,719 to +279,763 | +279,699 to +279,759 | +279,731 | +272,327 | −7,404 |
| 1016 | 341,538–341,570 | 372,591–372,612 | +31,021 to +31,073 | +31,011 to +31,062 | +31,041.5 | +0 | −31,041.5 |
| 1017 | 478,505–478,550 | 478,516–478,551 | −8 to +31 | −31 to +30 | +2 | +0 | −2 |

For IDs 1010–1015, the control shifts the synthetic stack index.
For IDs 1016–1017, the control uses nearby intervening lines. Selected
Mupen v23 matched the backing and pointer controls and missed seven
timing bands on the exact same ROM. On hardware the clean conflict
cost was sensitive to intervening-line placement. The dirty
distant-minus-nearby contrast remained near zero at this placement.

The external two-line and three-line N64 packets use independent
geometry. Their raw SHA-256 hashes are
`ab41a9629df1be43504744aa464c030ccf3b2baa3b4633f2e9b34bb66be1698c`
and `9e5d9d93fd3f93e95fd7de0b7479c4b6889a93fec944879676033df38b256adb`.
The title stack-shift anchor measured 20,911,197 and 13,489,656 Count
over its 20 joint groups.

The separate stack-preserving level-script observer measured
63,700,389 Count and 81 fields on N64, 64,415,393 and 82 in Mupen,
and 64,702,310 and 82 in ares. Graphics was already queued and the
first two retrace waits crossed zero and one field in all three
runs. Stock title wire timing was 82 fields on N64 and 83 in both
reference arms. A historical worker took 91 fields on the unchanged
early-stick intro. The raw receipts are pinned by SHA-256
`6112c70cb256444c642e5f1934ad79fa9203370537c47869317870c40eae403a`
(N64) and `6f6f7cfa72f429163f1747105590fb7fcb334d7697fb0bbfc7be879b69e12fe5`
(native comparison). The instruction-level cause remains open.

USB round trips completed for IDs 24, 524 and 1010–1017.
All three corrected optical packets matched the USB reports.
Qualification wire SHA-256 `d25153246054017c638bb37c8c3f433bd133787d38a626b9b97713a1d12e8488`.
The v23 RAM export SHA-256 was `346746aa92c897c75266e42cdc4a727748a0b5732bafc8d03daefa6cb9c8f5a1`.
Calibration ROM SHA-256 `42e215a4e30351e9fe534405906a2168d322485cc42c2226366b2de76ff69c9f`.

### Quiet two-line prefixes

#1010 and #1013 argument 1 each passed 96 visits per boot across two
independent direct NTSC Expansion Pak boots. Each visit checked its
own opening phase, refresh aperture, pointer results, and exact timing.
Both Count halves gave the same cost for each CPU/RCP residue.

| Test and placement | First traversal, residues 0 / 1 / 2 | Added clocks through traversal 2 | Added clocks per traversal through 3–4 |
| --- | --- | ---: | ---: |
| #1010 shifted | 90 / 89 / 90 | 10 | 10 |
| #1010 conflicting | 90 / 89 / 90 | 93 | 93 |
| #1013 shifted | 96 / 95 / 94 | 11 | 11 |
| #1013 conflicting | 96 / 95 / 94 | 123 | 126 |

The clean arms first diverge when the loop revisits the two primary
lines. The dirty arms also first diverge there. In the first traversal
of the conflicting dirty arm, the later pre-flush sample already sees
A's store in backing memory. These prefix deltas include the exit and
SYNC, so the three-clock difference within the dirty recurrence does
not identify an individual instruction or external transaction.

The long Default #1010–1017 rows passed their existing limits, as
did #1018 with its CPU traversal catalog enabled. With
refresh continuing, the 4,096-iteration conflict-minus-shifted costs
were 343,998–344,018 clocks for #1010 and 476,822–476,840 clocks for
#1013. Extrapolating the quiet recurrences gives 339,885 and 470,922
clocks, respectively. The short and long measurements therefore need
their own timing models. The ROM and raw packets are archived alongside the
[refill and restart checks](cpu.md#exact-compact-refill-restart-and-posted-pair-checkpoints).

## Strided cached stores at a fixed VI aperture

Two independent 5.030-second-off SummerCart64 direct NTSC boots with the
Expansion Pak and four neutral controllers passed all 192 #1506 arms.
The ROM SHA-256 was
`a62c10df67da744c7f89947cdfc4c086312d4f9b565ad535a77ea259b1eaeddd`.
Physical packet SHA-256 values were
`92862d47c20ca85b24d3d55cda8e0ac28e53b6d0f3adfb7fbc227b921296252c`
and `4b356738188ef0a81c0e0b23320eaa1f1daec29425cac4ea1c1e779d1fd1a0a6`.

Measured opening brackets span +196…231 and +1,636…1,671 CP0 Count
from halfline 384. All 208 contrast groups in each packet retained
intersecting openings. The warmed issue body took 959 Count throughout.
Across the dirty arms, strided minus packed issue was −11…+10 Count,
and moving origin from 0 to 8 added +23…+45 Count. Visible scanout added
+1,884…+1,910 Count for dirty victims, +1,077…+1,171 for clean victims,
and zero for warm targets.

These are the absolute issue brackets for the strided, offset-8,
dirty-victim arms, pooling the two independently measured tails.

| Nominal age | H_START | N64 | Ares | Mupen64Plus |
| --- | --- | ---: | ---: | ---: |
| +192 | Zero | 13,769–13,770 | 13,851–13,852 | 13,659 |
| +192 | Visible | 15,668–15,679 | 15,392 | 19,035 |
| +1,632 | Zero | 13,822–13,823 | 13,851 | 13,659 |
| +1,632 | Visible | 15,707–15,717 | 15,392 | 19,035 |

The pinned ares executable `b7bf04d69d31` and Mupen core
`3385d37e4a95` under lock `2f3fe7c4e7d4` passed all 192 functional
checks on shared startup-scoped ROM `8950b7882340`. The reference
decoder found a measured opening match for every native arm.
In the table's visible arms, ares was −325…−276 Count and Mupen was
+3,318…+3,367 Count relative to the matched console issue brackets.

The SYNC arm in those rows took one Count across the console and both
engines. The separate ordered-read arm took 30 Count on the console,
18 with H_START zero and 20–21 visible in ares, and 1–2 in Mupen. The
guest read back the ordered word and verified the evicted alias tags and
untouched target words. The final target flush occurred after the clocks.
The exact ROMs, raw packets, transcripts, build pins and signed
comparisons are in
`Accu64Validation/runs/a62c10df67da744c7f89947cdfc4c086312d4f9b565ad535a77ea259b1eaeddd/`.
[Fixture and decoder](../memory.md#strided-cached-stores-at-a-fixed-vi-aperture)

The `759f87d` cold startup, two warm `ALL` batches and three shuffled
batches matched all 1,048 existing outcomes. The new ID reported its
expected on-demand skip. The rebase onto `163eb31` retained identical
timed instruction addresses and bytes. Two more cold direct boots
passed all 192 arms each on exact ROM
`739713d5b548d85141649f424a04d365ce1adb52317630baed54bf2214dd09a9`.
The measured opening ranges and dirty visible-minus-closed bounds
repeated. The dirty strided-minus-packed range was −10…+11 Count.
The same native packets preserve the signed issue ranges when
compared with these visible offset-8 dirty arms.

The final pair powered off for 5.024 and 5.025 seconds.
Packet SHA-256 values were
`af220ebf566e3328f16958dfdd090ea29fb20a8e4eb8feeec9e0149ec65cfcf8`
and `82f4449643e631ab3de38f8a78fe7fdd1e5d59a523ca8ad36e05f91482e86991`.
That ROM's archive retains the raw data, selected-build comparisons,
and exact current main baseline.

The `163eb31` landing comparison matched all 1,048 existing IDs in
cold startup, two warm `ALL` batches, and `SHUFFLE 1`,
`SHUFFLE 3735928559`, and `SHUFFLE 1` on the same console setup.
Each candidate batch returned 413 exact matches, 145 timings within
bounds, 280 observations, one expected fault, and 210 expected skips.
ID 1506 reported its on-demand skip in all six default batches.

## Cacheable TLB aliases with different virtual bit 12

The on-demand #1530 scope ROM
`4745aec9b44de30790ad407b75b924d6e363d7c31a5b96309dfed31bd4e190af`
matched in 96 arms on each of two original NTSC N64 boots via direct
SummerCart64 with an Expansion Pak. The packets are
`815e986c4f390f23063be45f4fd5b32ff048fba5faf231120a5e23a6a341cc62`
and `6dc4eeb1f8d5d6efd6effb72b7a006b1c559d2f54df5496d30929788002ddbe8`.

The distinct indices both held tag `0001A8C0` for physical `1A8B40`
or `0001A9C0` for `1A9B40`. The preserving alias shared one resident
slot. After storing `D7`, the same-slot peer read `D7` while the
split-slot peer retained its original `92` or `31`, including after
Hit Writeback. Uncached backing changed from `924CC75A` to `D74CC75A`
or from `31A6D8E4` to `D7A6D8E4` only on the selected physical page.
Every other word and byte lane retained its guard. The cleanup tags
showed both test slots invalid, and TLB and scratch readbacks matched
the saved mappings and backing words.

| Second view | N64 minus preserving arm | ares minus preserving arm | Mupen64Plus minus preserving arm |
| --- | ---: | ---: | ---: |
| Split, clean and cold | +17 | +23 | +23…+24 |
| Split, dirty first slot and cold peer | +16…+17 | +23 | +23…+24 |
| Split, dirty first slot and primed peer | 0 | 0 | 0 |

The warmed read was 2 Count in all captures. The first cold read took
22–23 Count in all 192 final console arms. The split-minus-preserving
contrast for that first cold read was −1…+1 Count and the warm repeat
contrast was zero. Four earlier samples of
44, 46, 53 and 55 Count are retained in the initial qualification
packets. The comparison keeps both the raw clocks and
the signed differences. The guest verdict grades the data, residency,
writeback and restoration.

Both exact reference stacks under lock
`a55ede415ca17bfeac55ce6b36a0cd8eb4bb2ad618d8f04e2c16d9465df763b6`
matched the functional observations arm for arm. The handoff revision
used for qualification was
`8a5e69d9006c88b6b6170c95126e9933f0ab3be679558c85d482a935da763668`.
ROMs, raw packets, reference receipts and signed comparisons are
archived under
`Accu64Validation/runs/91cef53eb7729177d06a1fedc87cc1e3283a13178af39c915ef32ae933c38d8d/`.

[Fixture and decoder](../memory.md#cacheable-tlb-aliases-with-different-virtual-bit-12)

## VI grant cadence with the same CPU address sequence

VGC1 uses the VHS2 line-384 gate preparation and the next-field
+1,632 Count aperture with X_SCALE `01C0`. Both eight-load bodies
read `1A2000` through `1A2070` at a 16-byte stride. The paced body
uses 48-Count deadlines and stamps every read. The dependent body
retains its first and eighth markers, with six separately replayed
single landmarks for loads 2 through 7. The original 64-load body
provides an independent endpoint.

Each cold direct SC64 boot passed all 54 visits. All 108 reciprocal
pairs share H_START write and witness openings. The 36 three-mode
cohorts share a witness interval of +1,637…+1,666 Count from the
beam edge. Signed differences across both boots follow.

| Witness | Open minus held closed | Late close minus held closed | Late close minus open |
| --- | ---: | ---: | ---: |
| Paced eight, sum of load brackets | +11…+13 | +9…+16 | −4…+5 |
| Dependent eight, elapsed | +21…+27 | +27…+33 | +1…+11 |
| Legacy 64, elapsed | +192…+204 | +221…+228 | +22…+29 |

The first read changes by at most one Count. The late-close paced
delay appears mainly at slots 3 and 6. The dependent late-close
prefix stays within one Count of held closed through load 4,
then adds +27…+28 by load 5. Open scanout already adds
+21…+28 by load 2 in the dependent train. The RI endpoint samples
and individual issue and return brackets are retained. Independent
prefix visits leave the dependent train's intermediate issue
times unobserved.

The VHS2 observer passes all 288 visits in its own
cold profile of the same build. The scope ROM, exact ELF,
raw packets and signed comparisons are archived under
`Accu64Validation/runs/7978997605696b1e07ddec7baf0d06a65f25091ab055cd4e59daa97067937ba4/`.
The addressed handoff revision is
`ededf2c063f20e99ab65ff81914185143d6853f0303668cd4e46cd98a16386e2`.

[Fixture and decoder](../memory.md#paced-and-dependent-cpu-reads-after-an-h_start-close)

## Idle KSEG1 read service with an empty DPC range

VGD1 keeps VGC1's held-closed NTSC aperture at line 384 with
X_SCALE `01C0`, and runs the same cached 64-load code at
`801A2DF0`. Both cold direct SummerCart64 boots passed all 12
visits. The 28 within-boot comparisons and 12 cross-boot same-key
comparisons have intersecting write and load apertures.

| DPC state | STATUS | START / CURRENT / END | First / eight / full Count |
| --- | --- | --- | --- |
| Drained | `080` | `1A3C18 / 1A3C20 / 1A3C20` | 21–22 / 139–140 / 1,065–1,066 |
| Accepted empty | `0A8` | `1A3C20 / 1A3C20 / 1A3C20` | 21–22 / 139–140 / 1,065–1,066 |
| Frozen, nonempty | `162` | `1A3C20 / 1A3D10 / 1A3E20` | 21–22 / 139–140 / 1,065–1,066 |

The empty-minus-drained, frozen-minus-drained and tap-minus-sham
intervals were all −1…+1 Count at each load cut. The register tap
closed 137–140 Count before the first load. Both idle ranges had
CURRENT at END, DMA_BUSY clear, and no change in the command-busy
counter across the witness. The frozen list performed initial
lookahead and held 272 unread bytes throughout the trial. Its
busy counter advanced with CURRENT held. Thawing reached the
guarded FullSync and raised raw MI.DP, which cleared on ACK.

All 12 same-key openings for each native replay overlap each cold
boot. With reference lock `72b80a17b7ad`, ares takes 1,060–1,061
Count in either idle state and 1,284 in the frozen case. Selected
Mupen takes 36 in all three. The detached Mupen empty-range trial
takes 1,060 in both idle cases and 36 under FREEZE. In both Mupen
runs the frozen cursor stays at START. The ROM scores idle service
and records signed frozen timings separately.

The exact scoped ROM, decoder, receipts and raw comparisons are
in `Accu64Validation/runs/c005ece2397f6fe073ac3e93a218575353c81ef71ab28fad9f999414309e0d82/`.
The addressed request SHA-256 is
`26b7a6ffb089d062be5f48d0d56fc2ad897b8411cdf8ffb39fb2f4c1a34f4cfc`.

[Fixture and decoder](../memory.md#held-closed-cpu-reads-with-an-empty-dpc-range)

## Word-store scanline crossing

The [SAS1 #1474:1 profile](../memory.md#word-store-scanline-crossing)
uses scope ROM
`da3428fd24203bc82b2a9599513b3f42932ec60ab066c529bd222ea374a15469` from candidate ROM
`46dead44780391e9c76d16d7fc0d1e47be81d8297b8c3a5f3fa2ab79c660a43c` at source revision `1a3e4d9`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 102 visits each.
Their raw packet hashes are
`dc5a19ac1daecd1c2eecb5ad236d3c8228912753b7686dd0f795ab93862ea159` and
`7678da30109f3b23c676f21e16004ac058ff5d615bef2c5e526ebf0a3f28443a`.

With H_START closed and the vertical window passing, the dense issue
span moves from 2244 to 2292…2303 Count near and from
1677 to 1740…1742 Count far at their respective crossing phases.
At +704 the near following cold demand takes 91…93 Count versus
33 at +512, a signed change of +58…60.
At +1296 the far final SW takes 88…90 Count versus
26 at +512, a signed change of +62…64.
With 32 NOPs the near +448 and far +768 issue spans add
+51…59 and +52…58 Count respectively relative
to +288. The sweeps cover VI compare during the sampled tail, before its
last few stores, and after the last store. The padded far sweep
reaches the compare near the beginning of the six-store observation.
The warm issue spans are 66…67 Count dense and 1046…1047 at gap 32
and finish within halfline 384.

At +800, passing-minus-empty is 22…34 Count for the dense near
issue span and 0…1 for the following cold demand with intersecting
opening brackets. The sealed emulators both complete the guest
guards. Their +512 dense near/far spans are
2293…2294/2294
on ares and
2261/2261
on Mupen.

Calibration with RI gating stalled on the console, including a
reduced paused subset. A refresh-enabled build using the same store
and demand body completed 102 visits. SAS1 keeps refresh active.
The independently qualified #1474 ZCV1 scope retains its paused
refresh controls. The console logs retain the failed trials. On the earlier
refresh-enabled candidate, progress reached test end before the USB
report stalled. Restoring the MI mask with per-source set and clear
commands recovered the same WVS1 → ZCV1 → SAS1 sequence and controller
rerun.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes or verdict changes. The original 96-visit
ZCV1 and 160-visit WVS1 pass on the same candidate. Controller,
USB and optical export agreed on the complete 24,196-byte packet.
The deliberately incomplete cold profile matched all 424 mailbox
bytes. Host tests completed 165 cases with four optional
scanner-dependent skips.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`ebaf69574e7ae316a596290483cc8dc057b4fdfe971936b9a734281c4b46d71b`. The cartridge, raw packets and signed comparisons are
under `Accu64Validation/runs/da3428fd24203bc82b2a9599513b3f42932ec60ab066c529bd222ea374a15469/`.

## DSV1 closed-H dirty streams and posted stores

[Fixture and decoder](../memory.md#closed-h-dirty-streams-and-posted-store-successor)

Two independent ROM-direct NTSC SummerCart64 boots with the Expansion Pak
run the same 140-visit reciprocal scope. The demand begins at `0x406000`,
the initial dirty victim is at `0x402000` and the fixed VI origin is
`0x418000`. Both VI modes keep H_START zero and ordinary RI refresh.
The near/far hot-hit comparison uses victims at `0x402000` and
`0x602000`. The posted and warm sink starts at `0x601dc0`.

The table separates whole-train issue from the signed effect of making
V_START pass. The paired long slopes cross six additional observed
scanline edges. Subtracting the 512-line prefix within each mode retains
the difference across those six edges alongside the absolute issue time.

| Lines | Early empty Count | Early passing − empty | Late empty Count | Late passing − empty |
| ---: | ---: | ---: | ---: | ---: |
| 128 | 4,533…4,538 | +14…+24 | 4,561…4,567 | +50…+59 |
| 512 | 18,234…18,240 | +128…+134 | 18,238…18,239 | +177…+185 |
| 1,024 | 36,485…36,491 | +238…+251 | 36,513…36,521 | +272…+277 |

The early slope is 18,245…18,257 Count with V empty and 18,361…18,369
with V passing. The paired interaction is +104…+123.
The late slope is 18,274…18,283 Count with V empty and 18,369…18,377
with V passing. The paired interaction is +90…+97.

In the short edge sweep, the delayed next allocation occurs even with
an empty vertical window. At later openings the penalty moves to the
last store of the fixed prefix, and the succeeding allocation drops back
toward its early interval. The instrument brackets CPU issue and return
around those stores. The maximum successor brackets are 69 Count
empty and 88 passing. At the later peaks the final prefix store
takes up to 73 and 91 Count and the successor returns to 28–29.
The expanded late end of the sweep retains the raw last-store
brackets. The ROM grades the early last-store range and the
successor floor and peak from the independently calibrated ages
through +2888. The test leaves the device's precise writeback, refill,
and refresh grants inside the brackets unresolved.

Three uncached SW after the 64-line prefix take the same four Count as
the matched NOP slots through the posted-window close. The next
allocating SW takes 53 Count following the uncached stores
and 28 following the NOPs. Three cached hits give five Count and
27 Count, respectively. The posted write cost appears in the
following CPU allocation bracket under these conditions.

Moving one NOP before the hot stores saves one Count at the
near victim and 48 Count at the remote victim. Moving two or four
NOPs gives the same result. At either victim the signed savings agree
for the just-filled line and the separate warm line. The short loop
begins and ends on half-line 192. This result resolves a placement
dependence without identifying a merge-only interlock.

The exact scope ROM SHA-256 is
`62c13a9ac091ea0c7c600391ba97be3de1de20648060f41241bc5b081cdeb20d`.
The cold raw packets are
`5d617b3c5aef9094952a21c9d6c870faab0694cee51dbd3d10fcac16f8ebed81`
and
`aa66c62f2315f74428839d2f4663c6b072f7555dfccec448173b7bf970f6037c`.
Both boots give all 140 visits at actual phase 4, with all data and
timing guards passing. The dense prefix starts at `0x801d029c`.
The posted slots start at `0x801d02c8` and the first successor SW
at `0x801d02e4`.

Both native stacks under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
complete all 140 functional visits and match all opening brackets
against both boots. Both show zero passing-minus-empty shift.
At 1,024 lines early, Ares is +365…+371 Count empty and
+119…+127 passing. Mupen is −146…−140 and −392…−384 respectively.
For the posted contrast Ares gives +7 at the posted close and −3
at the successor. Mupen gives zero at both. With one leading NOP
Ares reports zero change and Mupen −32 Count at both victim
placements and for either hit address.

The integrated ROM SHA-256 is
`be166afbb35484f2e0e470c650e2a26cb3510fce71e579ed478ac7d07775e9ad`.
Cold Default and warm `ALL` each retain 1,432 rows with 257 expected
skips and zero failures. The only outcome changes from the archived
main reports are the three passing DSV1 rows. Reordering #2457, #2415,
#2456, #2448 and #2455 preserves their outcomes. The host suite ran
180 checks with ten optional skips.

The compact #2455 and #2456 runs take 154.925 and 109.675 ms
from USB command to test end. For #2457 the enclosing USB interval
is 203.727 ms, including dispatch. Independent progress markers put
the guarded test at 164.886…186.740 ms, including
overlay loading and test cleanup.

## DPT1 posted words inside the dirty train

[#2843 DPT1](../memory.md#posted-stores-inside-a-dirty-replacement-train)
passed 64 visits on each of two independent direct SummerCart64 NTSC boots
with an Expansion Pak, four neutral ports and the retained DSV1 EEPROM seed.
Each visit checks all 256 original victim tags and dirty words, the replacement
tags and payload, and the sink and its guards.

The physical opening reference is the VI_CURRENT 190→192 bracket. The
register-only gate uses programmed ages 24 and 2560 Count and verifies
Count phase 4 relative to the free-running origin saved for the cohort.
Each visit retains RI BANK before launch, the terminal VI_CURRENT bracket
and the following VI transition. The independent VI survey establishes
the line period. The terminal witness advances by three or four lines.
Across reciprocal orders, both opening brackets overlap in 28 comparisons
on the first boot and 26 on the second. The decoder retains those
comparisons separately from the original pair order.

Immediate treatment-minus-sham measurements, in CP0 Count:

| V window | Split placement | Entire train | First allocation | Second half |
| --- | --- | ---: | ---: | ---: |
| Empty | 2 KiB boundary | +14…+18 | +24…+25 | +16…+17 |
| Empty | 512 bytes into the page | +15…+20 | +24…+25 | +16…+18 |
| Passing | 2 KiB boundary | +29…+37 | +24…+26 | +32…+35 |
| Passing | 512 bytes into the page | +27…+39 | +24…+26 | +32…+34 |

Posted issue differs by −1…+1 Count. After the 384-Count dwell, the
first-allocation difference is zero in every pair and the second-half
difference is −1…+3 Count. In the immediate case, the measured tail
after the first allocation contributes −8…−7 Count in the empty
window and +7…+10 with V passing. The small page-placement contrasts
remain diagnostic.

On the exact scored ROM, the handoff's pinned Mupen64Plus stack passes
all timing and payload checks. It measures +16…+21 Count for the
immediate second half with V empty and +35…+37 with V passing. The
pinned ares stack passes every payload and phase guard and measures
+15…+16 Count in both vertical modes, below the 23 Count passing-V
floor. Both stacks reproduce the near-zero dwell contrast.

The compact Default path uses the blank field already crossed by video
setup. Its eight visits retain both vertical modes, page placements and
immediate treatment/control pairs. The first compact run on the cold
overlay takes 194.080 ms between guarded progress markers, including
overlay load and cleanup. Two warm replays take 164.839 and 164.844 ms.
#2455, #2456 and #2527 pass their existing checks in the reordered run.
The original compact implementation took 214.012 ms in the first
guarded dispatch. Its packet and runtime receipt are archived.

The final selected ROM SHA-256 is
`899edada4238083ec746fddc11440a8e35a72c6a5d86d8558347a9a526bf3bfc`.
The archive includes the two cold packets, the compact capture, decoder,
exact native receipts and the addressed request SHA-256
`be5a0bd10b4424b430e03e0e6b2d298323f029b86b95a4bef1ed1630541299ed`.

### DPX1 allocating-store crossing

[#2843 parameter 2](../memory.md#allocating-store-crossing) passed 496
visits on two cold NTSC Expansion Pak direct-SummerCart64 boots
and in one warm dispatch. Each run produced 576 comparisons with
intersecting VI opening brackets and phase 4 relative to the
calibrated DPC origin. Of those, 87, 80, and 73 also shared an
intersecting RI BANK bracket, respectively. The warm scope
took 8.41 seconds. #2843 Default passed before and after the warm
sequence, and parameter 1, #2455, #2456, and #2527 passed.

The two separated openings in the table move the long allocating
SW one position earlier. Allocation numbers are one-based.
Durations are CPU-visible Count from immediately before the SW
through its following Count read.

| Programmed age | V window | Long allocation | Return, Count |
| ---: | --- | ---: | ---: |
| 49 | Empty | 81 | 63 |
| 49 | Passing | 80 | 85–90 |
| 76 | Empty | 80 | 61 |
| 76 | Passing | 79 | 82–92 |

At age 49, the three RI- and VI-matched comparisons at prefix 79
show +3 Count before the allocating SW and +53…+58 during its
return. At prefix 80, the matched comparison shows +58 Count
before the next SW and −31 on its return. That dates the large
passing-V delay to allocation 80 and the empty-V delay to
allocation 81. The move to allocation 79 in passing V overlaps
the mixed 61 and 64 age cuts. The 392-visit scout had already
accumulated the first delay at its earliest tap, so the final
scope adds prefixes 78 and 79 at the same fixed observer PCs.

At the later window with passing V, the posted-minus-sham
difference has reached +29…+31 Count by prefix 163 at age 52
and +29…+41 at age 76 in the RI- and VI-matched comparisons.
The immediate allocation 164 return contributes 0…+1 at
both ages. Empty V at age 52 shows a −40…+2 Count change at
that return across VI-matched openings. The latter comparisons
have distinct sampled RI BANK apertures. The captures locate
where the CPU-visible delay lands, with the internal refill
and writeback grants outside the measurement.

The selected ROM SHA-256 is
`c3bc392e517b4c4a00279b034c6bd58c59fd427b8e063e6c449e24fc6f2f12fd`.
The ROMs, original packets, and signed comparisons are under
that hash in `Accu64Validation/runs/`. The addressed handoff is
`a53acb4e611a10e1b1d50af9cf97bf2eac4e8cc03b4e3013755f34255ad38626`.

The later compare audit also covers the scored DPX1 revision below.
The opening brackets in this section reference the sampled legacy
Cause assertion. See [Legacy Cause aperture](#legacy-cause-aperture).

#### DPX1 first-line landmarks

The current trampoline was rechecked on an unchanged main ROM.
It reproduces the archived long-return indices at both programmed
ages, with realized CURRENT 192 compare-relative brackets of
+56…61 or +83…88 Count, phase 4 relative to the DPC origin and
Count half 0. The scored ROM checks return bands for indices 78–81
and their same-order signed contrasts. The packet still exports all
496 visits. RI BANK parity and the preceding edge bracket remain
available for every visit.

| Programmed age | V window | Zero-based long index | Return, Count | Passing minus empty at that index, Count |
| ---: | --- | ---: | ---: | ---: |
| 49 | Empty | 80 | 61–63 | −32…−30 |
| 49 | Passing | 79 | 85–88 | +53…56 |
| 76 | Empty | 79 | 61–63 | −31…−28 |
| 76 | Passing | 78 | 85–92 | +56…63 |

The table covers two independent original NTSC Expansion Pak
direct-SummerCart64 boots and a warm replay. Each passes all timing
and functional checks and yields 576 compare-matched pairs.
Of these, 106, 125 and 107 have overlapping BANK apertures and the
same sampled BANK state. The checks apply in each order and across
both BANK states. The full warm scope takes 8.415 seconds. Default
#2843 before and after, parameters 1, 3 and 4, and #2455, #2456 and
#2527 all pass.

The pinned ares `aclrow` and Mupen `mclrow` each deliver all 496
visits with clean fixture guards on the same scored ROM. At age 49
in empty V, both put the long return at index 79. Ares yields
59–60 Count and Mupen 76, while hardware has a short 32 Count
return there. Ares also moves the passing-V peak to index 78.
Its signed contrast at index 79 is −28…−27 Count. Both ROM
verdicts report timing mismatches.

The selected ROM SHA-256 is
`083714b4fa50bcca9630bbb8fe4f18ab16ffa904cc51a03c9469525aeb77c984`.
The console receipts, native identities and signed data are under
`Accu64Validation/runs/dpx-stable-admission-check-93895c2a7fca/`.
Addressed SHA-256
`93895c2a7fca1fcac9456303e93721e00cda410f206073344ad32dbf3c248d33`.

### DPB1 allocating acceptance and the following dirty miss

[#2843 parameter 7](../memory.md#allocating-acceptance-and-the-following-dirty-miss)
ran 160 visits on each of two cold original-console boots. Both
include the forward and reverse orders, the clean donor, and the
passing-V holdout. The release ROM also passed DPX1 parameter 2,
DPR1 parameter 6 and the compact Default control.

With fresh Cause and empty V, age 49 is early. At age 172, the
first allocating return and both pre-successor cuts agree with
the early control. At the next dirty miss the extra time appears
in the successor return. The 24-clock pad shifts the complete
endpoint only a few CPU clocks at that collision. At age 214,
the first allocating return is already 123–126 clocks from its
preceding cut, compared with 64 in the quiet and successor-delay
cases. The subsequent miss returns in its ordinary interval.

The clean quiet control accepts the first store in the same
64 clocks. The following miss takes 40 clocks with either gap.
With a dirty donor it takes 64 clocks at zero gap and 50 after
24 clocks of resident work. At age 172 the clean donor again
shortens the successor return without shifting the first store
or the gap cuts. The physical D-cache tags and the cached donor
payload agree. Load Tag reports the same PState for both valid
states. [VR4300 User’s Manual §5.4.8](https://hack64.net/docs/VR43XX.pdf#page=155)

The public CURRENT bracket is independent of the Cause aperture.
At the legacy age-52 crossover, the CPU-visible hold can move
between independently launched cuts even when their public
intervals overlap. The raw vectors preserve those outcomes.
The fresh age-148 delayed successor also retains its observed
crossing timing. The nearby early, successor-delay and
allocation-delay cases have separate narrow grades.

The Ares source rebuilds at `0414c192` and `6af6076f`
reproduced the archived DPX1 packets byte for byte. On DPB1 the
newer revision follows the hardware's legacy age-49 hold placement.
Its earliest quiet clean difference is eight CPU clocks at the
first allocating return, with the preceding cut matched. Both
revisions report timing mismatches on the new scope.

The selected ROM SHA-256 is
`1ec6814f5c70217b9b8db40b937911e3b025250872f2e119ac708afc0c443fd0`.
The scoped receipts, cut comparisons and emulator identities are
under `Accu64Validation/runs/dpx-allocating-return-vs-victim-slot-1ec6814f5c70-scoped/`.

### DPH1 terminal cuts

[#2843 parameter 3](../memory.md#terminal-cuts-at-the-next-vi-edge)
passed 440 visits on each of two cold NTSC Expansion Pak direct-SummerCart64
boots and in a warm dispatch. Each run yielded 880 contrasts with
intersecting legacy Cause opening brackets at DPC-relative phase 4.
Of these, 302, 288, and 299 also shared the sampled RI BANK state and
intersecting BANK brackets. The warm scope took 7.48 seconds.
#2843 Default passed before and after the warm sequence. Parameters
1 and 2, #2455, #2456, and #2527 passed.

The chart gives the allocating SW return in Count on the cold runs.
Allocation numbers are one-based.

| V window | Pad, Count | Final allocation | Sham | Posted |
| --- | ---: | ---: | ---: | ---: |
| Empty | 6 | 164 | 71 | 62 |
| Empty | 24 | 163 | 32 | 68–73 |
| Empty | 24 | 164 | 61–64 | 32–33 |
| Passing | 0 | 162 | 32 | 91–94 |
| Passing | 0 | 163 | 81–83 | 31–32 |
| Passing | 24 | 162 | 90–92 | 81–83 |
| Passing | 24 | 163 | 32 | 31–32 |

These terminal returns put the additional wait ahead of the originally
expected allocations 166–169. In passing V without the pad, the extra
cost appears at 162 in the posted arm and at 163 in sham. With +24 Count
both arms see a long return at 162. The empty-V crossover goes from a
long return at 164 in both arms at +6 to a long return one allocation
earlier in the posted arm at +24. The sampled allocating SWs from 166
through 172 return in 31–33 Count in both windows. This is evidence for
a carried timing offset through those measured allocations. The
snapshots bracket the CPU return and the nearby VI and RI phase. They
leave the individual refill and writeback grants unresolved.

One cold development capture returned in 32 Count at the zero-pad
empty-V sham cut at 164. An earlier pass at the same coordinate took
73 Count, with identical launch and tap offsets relative to the VI
bracket and a different RI BANK aperture. This coordinate remains
observational. The separate +6 aperture controls the early empty-V
timing grade without combining both return lengths into a single band.

The pinned ares and Mupen64Plus builds reproduced the handoff's original
DPT1 packets byte for byte. Both complete all 440 DPH1 visits with
passing fixture checks. At the +24 empty-V cut at 163, ares measured
56 Count posted and 66 sham. Mupen64Plus measured 31–32 posted and
32 or 65 sham. Both fail the original-console timing grade.

The selected ROM SHA-256 is
`1812a2024b52913c976b66a1dca7bcae68aec2d950ceb08d32dab856901c344d`.
The archived qualification is
`Accu64Validation/runs/dirty-page-first-hold-49c0ce51b9a1/`, covering
handoff SHA-256
`49c0ce51b9a13ef8f27f88b4d5412ffb65d293a02c0d6d2e8845172afbb6cbdc`.

### DPE1 early dirty allocation

[#2843 parameter 4](../memory.md#early-dirty-allocation-and-first-vi-collision)
passes 56 visits on each of two direct SummerCart64 cold NTSC Expansion
Pak boots and a warm replay. Each yields 56 compare- and DPC-phase-matched
pairs. The opening bracket is +49…54 Count or +145…149 Count from the
legacy Cause assertion in DPC-relative phase 4 and Count half 0. The two
boots yield 22 and 24 pairs with overlapping RI BANK apertures.
Warm DPE1 takes 1,061.745 ms and yields 24 such pairs. #2843 Default
passes before and after the warm holdouts, as do parameters 1–3
and #2455, #2456 and #2527.

These are passing V minus empty V contrasts in Count across
the two cold boots, paired within each reciprocal order.

| Programmed age | Allocation | Prefix before SW | SW return | Whole cut |
| ---: | ---: | ---: | ---: | ---: |
| 42 and 138 | 1 | 0 | +4 | +3 |
| 42 and 138 | 64 | +3 | +1 | +4 |
| 42 | 81 | +60…62 | −31…−29 | +29…33 |
| 42 | 82–85 | +27…40 | −1…+1 | +27…40 |
| 138 | 81 | +31…33 | 0 | +31…33 |
| 138 | 82–85 | +22…35 | −1…+1 | +23…34 |

The first SW takes 19 Count with empty V and 23 with passing V
at both launch ages. Allocation 64 opens at 2,208 or 2,211 Count.
The first launch contributes a small persistent offset. Most of the
difference by allocation 85 accumulates between the quiet and
line-crossing windows. Moving the launch by 96 Count preserves the
first SW contrast while moving the long empty-V return off allocation
81. The scope scores both anchor cuts. The variable collision
coordinates retain their signed intervals and RI strata.
The +4 first-SW contrast also appears in all three first-SW pairs
with overlapping RI BANK brackets across the cold boots.

DPE1 accepts a short close while public CURRENT is still 190 and
preserves the following public transition bracket. The later audit
identified the preceding interrupt at those visits.
See [Legacy Cause aperture](#legacy-cause-aperture).

The same-ROM pinned ares `apiwin` and Mupen `mpiwin` each
complete 56 visits and pass the data and phase guards. Their first
returns are 24 and 23 Count, respectively, in both V modes and at
both launch ages. At allocation 64 both modes on both engines
open at 2,212 Count. In the early launch ares carries +14…17 Count
into allocations 82–85, against +27…40 on the console. Mupen
recovers the early allocation-81 crossover, with −32 Count
at the SW return against −31…−29 on the console.

The cold selected ROM SHA-256 is
`e3600354c00dd1c39d8838e4eb3cd5b0e86692836d9bdeec0ef1701d1be47f5f`.
Exact ROMs and captures are under
`Accu64Validation/runs/dirty-page-early-admission-0917362455f7/`.
Addressed request SHA-256
`0917362455f74265f7ae1cf7cb8090c5b4989843c058ca76901ef0c14e98558c`.

### DPM1 donor transitions

[#2843 parameter 5](../memory.md#clean-and-dirty-donor-transitions)
passed 32 visits on each of two NTSC Expansion Pak direct-SummerCart64
cold boots and one warm dispatch. Each run supplied eight quartets
with intersecting VI compare brackets and DPC-relative phase 4.
The warm scope took 637 ms. #2843 Default passed before and after
the warm sequence. The full-length parameter 1, parameters 2–4,
#2455, #2456 and #2527 also passed.

All first allocating SWs returned in 19 Count. The values below
recurred in every visit at both launch ages and in both traversal
orders. C and D refer to the first and second donors, in that order.
The third donor is always clean.

| Added gap | Donors | Second SW | Third SW | Second return minus first | Third return minus second | 64-line close |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 0 | CC | 20 | 20 | 23 | 23 | 2206 |
| 0 | CD | 20 | 32 | 23 | 35 | 2218 |
| 0 | DC | 32 | 20 | 35 | 24 | 2219 |
| 0 | DD | 32 | 32 | 35 | 36 | 2231 |
| 96 | CC | 20 | 20 | 119 | 23 | 2302 |
| 96 | CD | 20 | 32 | 119 | 35 | 2314 |
| 96 | DC | 25 | 20 | 124 | 23 | 2307 |
| 96 | DD | 25 | 32 | 124 | 35 | 2319 |

Changing the second donor from clean to dirty leaves its own return
unchanged and adds 12 Count to the third return. Changing the first
donor to dirty adds 12 Count to the second return. The 96-Count gap
reduces that carry to 5 Count. These are CPU-visible intervals, and
the remaining cost does not identify individual RDRAM grants.

The first scouts exposed a stale TagLo read after Index Load Tag and
an opening on the preceding public line. The qualified path leaves
the documented CP0 spacing and admits both bracketed CURRENT outcomes.
Index Load Tag
reports the same valid encoding for the clean and dirty preparations
on the console. The final grade checks that encoding and the physical
tag, with the marker and backing checks grading each donor separately.

Both pinned engines reproduce their original DPE1 packets byte for
byte. On the exact DPM1 ROM, aclrow passes all fixture guards and
reports a 6–8 Count third-return contrast where the console reports
12. Mclrow returns the invalid PState encoding for the clean donors
and completes all visits with valid backing checks. The final ROM is
`b72626d4b89cef7863d04eb8411d499c13fe38f8aea85dd127847ca67ed8520d`.
The packets and rebuild are in
`Accu64Validation/runs/same-bank-store-donor-transition-df6eec730ea9/`.

#### Refresh-clear DPM1 contrasts and DPM2 scanout controls

Two cold boots of the tightened parameter 5 each passed all 32 visits.
In each boot, 30 of the 32 nonzero donor contrasts had a matching
phase-4 opening half and cleared refresh through the third return.
They were exactly +12 Count for each adjacent donor and +5 for the
first donor with the 96-Count gap. The other two contrasts also
matched those values and retained their original one-Count allowance.
The two earlier console packets give the same clearance and contrasts
when decoded with the new filter.

Two independent cold boots of
[#2843 parameter 8](../memory.md#donor-transitions-during-320-wide-scanout)
each passed all 96 visits. The fresh Cause witness records the
acknowledgment at CURRENT 190 and the low interval before the 192
compare arms the phase-4 opening. The BANK bracket cleared refresh
through the fourth return in both boots. At both +768 and +1,500 Count,
the exact controls measured these per-allocation intervals.

| VI control | Donors | First SW | Second SW | Third SW | Fourth SW | Third issue to fourth return |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Empty V in either bank, or closed H in the disjoint bank | CC | 19 | 20 | 20 | 19 | 42 |
| | DC | 19 | 32 | 20 | 19 | 42 |
| | CD | 19 | 20 | 32 | 19 | 54 |
| | DD | 19 | 32 | 32 | 19 | 54 |
| Closed H in the shared bank | CC | 23 | 19 | 20 | 19 | 42 |
| | DC | 23 | 32 | 19 | 20 | 42 |
| | CD | 23 | 19 | 32 | 19 | 54 |
| | DD | 23 | 32 | 31 | 20 | 54 |

With closed H and passing V, moving scanout into the target bank adds
four Count to the first return in every donor preparation. The
empty-V and disjoint-bank controls place the difference at the
first allocation, consistent with a VI fetch turning the open row.
The one-Count shift between the third and fourth returns when the
first donor is dirty cancels over the common enclosure. The enclosure
increases by 12 Count only when the second donor is dirty. These
CPU-visible intervals bound the effect of a row turn. The fixture
does not timestamp an individual VI grant. With H and V both open,
the first return ranged from 23 to 46 Count in the shared bank and
from 19 to 42 in the disjoint bank. Those timings remain diagnostic.

On the archived DPM1 ROM, the exact a599 packet misses four qualified
second-return contrasts at +13 instead of +12 and four qualified
third-return contrasts at +11 instead of +12. Four zero-effect
comparisons at the second return also miss. The m599 packet matches
every contrast. On the tightened ROM, the source-pinned a599 rebuild
reports 13 against an exact 12 and m599 passes. The DPM2 replays
complete all 96 visits with clear fixture flags. They report a
timing miss of 26 and 25 Count, respectively, against an exact 19.
The rebuilt m599 components match their archived digests. The a599
rebuild uses the archived source revision and its executable and
RSP object have different digests.

Parameter 6 passed all 224 visits and unselected #2843 Default passed.
Exact ROMs, raw packets, and rebuild receipts are under
`Accu64Validation/runs/dpm-clean-turn-active-scoped/`.
Addressed request SHA-256
`7a24d6d771b8d0bb3362ee61bb9ab08f489a4f999406edc94264d73752f9125f`.

#### Legacy Cause aperture

The copied DPX1, DPH1, DPE1 and DPM1 workers program compare 192 and
acknowledge VI after the BANK history sampler reaches CURRENT 190.
The following Cause poll can see the previous VI interrupt before its
acknowledgement propagates. The worker writes 190 and 192 as labels
for the launch and independently samples CURRENT at and after the
terminal cut.

Projecting public CURRENT 192 back from the measured next edge gives
the following audit of both archived cold boots of each scope. Each
boot has one opening at public 192. The remaining openings follow the
BANK history at public 190.

| Profile | Visits per boot | Visits at public 190 per boot | Public 192 minus Cause at those visits, Count |
| --- | ---: | ---: | ---: |
| DPX1 scored | 496 | 495 | 2774–2885 |
| DPH1 | 440 | 439 | 2781–3013 |
| DPE1 | 56 | 55 | 2791–2873 |
| DPM1 | 32 | 31 | 2818–2866 |

The DPX1, DPH1 and DPE1 packets recorded MI clear at the first visit and
pending at the others. A DPE1 cut at +42/64 on cold boot A sampled Cause
at Count 287784376–287784379, closed with CURRENT still 190, then saw
the actual 192 edge at 287787210–287787239. The archived warm DPX1,
DPH1 and DPE1 controls all opened at 190 with MI already pending.
The older timing grades and their launch reference are preserved for
comparison with the fresh compare in DPR1.

### DPR1 fresh compare and VI page turns

[#2843 parameter 6](../memory.md#vi-source-page-turns-during-early-dirty-allocations)
uses the DPC entry origin and realizes phase 4 in the copied worker.
It programs the pending interrupt at 188, samples Cause.IP2 high at
public CURRENT 190, then records it low after ACK. The worker waits
for a fresh rise before the timed SWs. The terminal CURRENT sample and
the following beam transition project the public 192 aperture using a
separate six-edge survey.

Each of the three scored dispatches passed all 224 visits. The original
NTSC Expansion Pak ran one direct cold scope and two warm scopes at
3,969.717 and 3,970.518 ms. Cause.IP2 cleared 38–39 Count after the ACK
stamp and the fresh rise followed the observed low by 2,761–2,793 Count.
All first-SW cuts closed at actual CURRENT 192. Their projected Cause
brackets extended from −34 to +33 Count relative to public 192.

The +42 launch puts the long passing-V return at allocation 84 and
the long empty-V return at 85. Delaying the launch to +138 moves the
collision to allocation 82 in both windows. Every passing-V page turn
at those two long slots adds return time over the translated unbroken
layout. Splitting a tap adds further return time over the layout that
changes pages between taps. Empty V at each origin provides a sham.
The ROM grades the short and long returns at their own coordinates
and checks both ordered page-turn contrasts in each traversal.

These are the absolute allocating SW returns and the corresponding
passing-V minus empty-V contrasts in Count on the scored ROM.

| Layout | +42/84 empty | +42/84 passing | +42/84 difference | +138/82 empty | +138/82 passing | +138/82 difference |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Baseline | 32 | 91–92 | +59…60 | 62–65 | 81–82 | +16…19 |
| Unbroken | 32 | 90–92 | +58…60 | 62–64 | 81–82 | +17…20 |
| Turn between taps | 32 | 97–99 | +65…67 | 62–64 | 88–90 | +24…28 |
| Split tap | 32 | 102–104 | +70…72 | 62–64 | 94–95 | +30…33 |

At +42/85 the same four layouts return in 61–63 Count with V empty
and 31–32 with V passing. After subtracting each empty-V control,
the split tap adds 11–12 Count over the unbroken layout at +42/84 and
12–15 at +138/82. The turn between taps adds 5–9 and 5–11 Count,
respectively. The archive gives the full prefix and terminal spans and
the RI-matched subset. Of 112 compare- and phase-matched layout
quartets per dispatch, 8, 2 and 3 also shared an RI BANK state and an
overlapping BANK history bracket.

The isolated read control matches the width and tap offsets modulo
2 KiB at separate physical addresses. In the
matching width-320 line-194 geometry, the independent read is released
at RCP slot 99–100 with no turn, 109–110 with a turn between taps, and
116–117 with a split tap across the VRW1 records. This establishes
the corresponding page-turn cost in the isolated read fixture. DPR1
measures wait up to and across the allocating SW and its terminal
close. The measurements leave the order of individual victim
writeback and refill grants unresolved.
[VRW1 control](cpu.md#vrw1-same-field-release-phase).

The same scoped ROM on each pinned reference completes all 224 visits
with the expected fresh edge and functional checks. At +42 with V empty
and the baseline origin, ares returns from allocation 84 in 62–65 Count
and Mupen64Plus in 75–77. Original hardware places the earlier short
return at 32 Count and the long one at allocation 85. Turning off the
emulator VI filter still leaves the empty-V hold at 84 in both engines.

#2843 Default passed in 218.803 ms on its first warm dispatch, including
overlay loading and cleanup, and in 188.648 ms on its final dispatch.
Parameters 1–5, #2414/26, #2455, #2456 and #2527 also passed.
The selected ROM SHA-256 is
`7e0de4dfff9bd0954ee59630848a9bbc572d4d79a03a46e22d1cbe8cd5193ac2`.
The addressed request SHA-256 is
`2a375399f42054bdafa8dbb2b0ab1377be9dc5e01fb959e0683fc00cdd0d41c4`.
The scoped receipts and packet tools are under
`Accu64Validation/runs/vi-row-dirty-allocations-2a375399f420-scoped/`.

## Sustained dense word stores under scanout

The [#2415 DWS1 fixture](../memory.md#sustained-dense-word-stores-under-scanout)
uses source revision `bcbf41bc` on main `b610d4ad` with libdragon
`e356bf3f56f7`. The candidate ROM SHA-256 is
`71dac87833e99fc62b369be039d0ebcf15a5d86175f2b94098ba0bf710aad673`,
and the cold full-profile ROM is
`ec31b58e736c37ea72c5093a5daced148d703482e1302771ca2cc945a0c30681`.
Two independent ROM-direct NTSC SummerCart64 boots with an
Expansion Pak and more than 90 seconds off passed all 80 visits
and all in-ROM timing checks. Each boot produced 20 quartets with
intersecting opening apertures at VI_CURRENT 192. The timed loop
starts at `0x801d016c` in both packets.

The ranges below pool the dense and single-store arms, each
compared against its matching closed run. Values are CP0 Count
from the opening stamp through the closing issue-loop stamp.

| Lines | Early closed | Early visible minus closed | Late closed | Late visible minus closed |
| ---: | ---: | ---: | ---: | ---: |
| 64 | 2,263…2,270 | +315…+324 | 2,296…2,299 | +281…+295 |
| 128 | 4,579…4,586 | +600…+618 | 4,608…4,616 | +583…+599 |
| 256 | 9,205…9,215 | +1,197…+1,213 | 9,173…9,180 | +1,234…+1,244 |
| 512 | 18,390…18,400 | +2,507…+2,527 | 18,410…18,417 | +2,443…+2,455 |
| 1,024 | 36,758…36,769 | +5,030…+5,042 | 36,778…36,787 | +4,972…+4,989 |

With matched openings, subtracting the 512-line prefix from
the 1,024-line prefix gives +2,506…+2,546 Count of additional
visible cost as the stream evicts its own earlier stores.
The same 1,024-line workload changes its visible-minus-closed
contrast by −61…−47 Count when launched late. At 256 lines,
it changes by +27…+44 Count and the visible observer crosses four
lines at the late gate versus three at the early gate.
The dense-minus-single issue difference is −12…+12 Count
across the full matrix. SYNC closes one Count after the issue
stamp in every visit. The ordered witness bound, which includes
the intervening beam observation, closes 34…54 Count after it.
The packet retains the independent Count and data witnesses.

The separate scanout plane and both buffer guards passed. The
target and original victim share the low D-cache index bits at
`0x406000` and `0x402000`. The original victim stays fixed as the
continuous target walks across `0x408000`, where target stores
start to evict the first half. The test checked the evicted
prefix in RDRAM before explicit writeback of the remaining lines.

Both selected engines under reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`
complete all 80 functional visits and overlap all 40 console
quartets across both boots. At 512 lines the Ares visible
issue span is 386…444 Count early, with closed 9…35 late.
At 1,024 lines its visible span is 804…847 early and closed
71…99 late. Mupen's visible span is 4,405…4,463 Count late
at 512 lines and 8,866…8,910 late at 1,024 lines. The archive
retains the paired signed intervals, phase shifts and exact
component identities.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `dfb636f883ceea7d83eb341a2908fe470b7274fc5f4aa862b535332858d014c4` |
| N64 B | `e98c151f5aa64e0f8cc18ff379add1d2b4b4886d3a2bd1d472d6b4f9c0de9475` |
| Ares | `fd08a6d15454cba2848eed6e363cb37c575d094f62eba95459c86c2e88567149` |
| Mupen | `fb683957c206352ccb6031ee51592a00df10cd843ed97bca07bfb13be1523a35` |

The addressed handoff SHA-256 is
`0390894769a216ffbc8c3d735e9d39e6db2dbb9a4d2c5f8eac9ede65a4759f9e`.
The scope ROM, ELF, decoder and packets are indexed under
`Accu64Validation/runs/ec31b58e736c37ea72c5093a5daced148d703482e1302771ca2cc945a0c30681/`.

### Independent 1,024-line phase shifts

Current-main scopes reproduced an increase with H closed and a decrease
with visible scanout. At 1,024 lines each closed run crossed 12 scanlines
early and 13 late. The visible runs crossed 14 at both openings. The new
guest checks both store densities against +6…+38 Count in the closed
window and −64…−8 Count in the visible window. The bands cover
variation between the reciprocal visits and the compact path's moving
early lines. The 1,024-line visible-minus-closed phase contrast is also
scored with its existing bounds.

| Scored ROM | Closed late minus early | Visible late minus early | Visible shift minus closed shift |
| --- | ---: | ---: | ---: |
| Full, two independent cold boots | +10…+27 | −40…−24 | −61…−37 |
| Compact, two independent cold boots | +28…+33 | −43…−29 | −76…−57 |

The full scope ROM `49de27e745b6020f146c83ac3f420adae7f7e40ad6ea5e03c1f26e56613f492c`
passed all 80 visits on both cold boots. Its raw packet hashes are
`4b2cc2f5137d4384579f871e5999f9d98c0bc4471deec78e7bae683ba73bbc69`
and `4b479c208b2f9fde09b1bd8fee6afc047ca19a033146bb1d44cfdf1f5b268de8`.
The compact scope ROM `219ea12512c2d770e3c4841b9c3006c06fdad6cc6df652223480946fd8617cc6`
passed all 16 visits on both cold boots. Its raw packet hashes are
`f12b1b8ac53e94e14bdd527884a697d590acede630d264fe7d4244110b9f6e38`
and `0cc61e2db931913bc1e092ce9222826b47629e95ce0de450f78a0a62c057741e`.

Pinned ares `a93847b4` passes the previous compact grade and fails the
new one. Its eight 1,024-line issue spans and opening brackets agree
across the two ROMs. For single stores, closed increases by 50 Count,
visible increases by 25, and their difference is −25. For dense
stores, the corresponding values are +33, +16 and −17. Both
contrasts pass the earlier compact check. The original-console runs
show the opposite sign in the visible window. The historical full
packets show the same discrepancy at the fixed opening half-line, with
overlapping apertures and matching visible line counts. The packet
brackets the whole issue span and leaves the individual service events
unresolved.

### DCP1 paired closed launches at 1,024 lines

Both [#2415 reciprocal phase scopes](../memory.md#paired-closed-launches-at-1024-lines)
passed 56 visits each on separate NTSC Expansion Pak direct boots.
Every closed sparse/dense pair has overlapping BANK-age intervals
with 40–44 Count of overlap. The observed edges are 44–45 Count wide.
The nominal opening phases agree across the two orders. The captured
BANK polarity assignments include both orientations for the closed arms.

| 1,024-line closed launch | Late minus early, both densities (CPU clocks) | Dense shift minus sparse shift (CPU clocks) |
| --- | ---: | ---: |
| Original ages with six padding values | +34…+43 | −6…+6 |
| Both gates translated by 192 Count | +104…+113 | −5…+7 |

The common shift increases after translation even though the Count
halves and CPU/RCP residues are the same. The much smaller density
residual takes either sign. The separate 512-line closed control
shifts by +36…+43 CPU clocks. The visible control shifts by −64…−54
CPU clocks. The decoder retains individual spans and beam, RI and
cache witnesses. The translation moves the opening relative to both
the beam and refresh edge. Individual refresh grants and a separate
quantitative contribution from refresh inside the train remain open.

Replaying the production scorer with plausible independent changes
to the two densities rejects all 24 closed quartets on the residual
alone. The archived ares and Mupen splits reject all 12 untranslated
quartets when applied to valid captures. Ignoring the translated
launch ages rejects all 12 translated quartets. Legacy DWS1 `1`,
DTX1 `4`, DCF1 `5` and the compact Default row passed on the candidate.

[Scoped receipts and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/dws-closed-pair-phase-05cc9bc48ebb-scoped/README.md>)

## OMS1 mixed record stores

The [OMS1 record stream](../memory.md#mixed-store-allocations-on-a-short-record-stream)
holds the opening half-line at 192 and the horizontal age near +670
Count. It uses target `0x1bc120`, same-index alias `0x1cc120`, and
scanout origin `0x22ed80`. All seven first-touch PCs, both Count
triplets and the loop branch are identical across the three forms.

The original moving-line calibration showed that matching horizontal
edge brackets alone could leave wide signed differences when visible
scanout drew different source lines. The fixed-line controls retain
the initial discard as well as both later provisional ROMs and their
independent cold packets.

On the first scored ROM, both cold boots reproduced the shorter
635-cycle visible dirty one-record case. In that case the last store
opens at +233 Count and its local bracket is 48 Count. The other
observed class opens that store at +252…+255 Count with a 35–36
Count local bracket. At eight records the slower 5,279–5,280-cycle
class has the first-store successor of the final record at
+2,371…+2,372 Count, compared with +2,286…+2,296 in the shorter
class. Both classes are graded using their independent stamps.

The second scored ROM reproduced long visible dirty signed pairs of
−33 and −47 CPU cycles. The separately observed prefix accounted
for −32 and −48 cycles. After the final record's first-store
successor the signed residuals were −1 and +1 cycle. The final ROM
grades the prefix, full span and final-record tail separately. The
packet still exports the whole signed comparison.

The original integrated ROM also reproduced a two-cycle shift in each
short closed-H clean arm, with the last store opening one Count later.
A second integrated boot reproduced warm dirty totals of 588 and 4,683
cycles in both the mixed and same-offset word forms. Their cold totals
were 587 and 4,682 cycles. The worker, guarded stack and test addresses
matched the cold scope. The final grade checks the short total, the
first store successor in the last record and the last-store access
bracket in each closed-H arm.

The addressed request SHA-256 is
`0f504a608391f067b063e2d59628432238de7c7ef1779da38e1727c789a3d69f`.
The final cold scope ROM SHA-256 is
`3c407f2c94930ab26435e0105ce1b1b5210bec7cba2507e3efc8c84a6b83adb3`.
Both final direct NTSC SummerCart64 cold boots passed 108 visits.
The opening brackets lie within +672…+704 Count of the edge.
The post-SYNC stamp is one Count after the closing triplet. That
stamp opens the uncached last-victim read bracket. The final read
and its dependent instruction take 18–41 Count through the closing
stamp on N64. All visits return the expected backing marker. Dirty
rows take 19–40 Count with H_START closed and 18–41 with scanout.
The raw records also retain the last-store brackets and endpoint
RI readings.

| Records | Closed-H dirty total | Visible minus closed, dirty | Visible mixed minus same-offset SW |
| ---: | ---: | ---: | ---: |
| 1 | 587 | +48…+66 | −18…+3 |
| 8 | 4,682 | +534…+600 | −50…+63 |
| 16 | 9,416 | +924…+982 | −54…+36 |

Values are CPU cycles. The first two columns pool all three forms
within their corresponding dirty controls. The closed-H dirty
mixed-minus-SW and contiguous-minus-same-offset-SW contrasts are
zero at every prefix. For 16 records with scanout, the final-record
mixed-minus-SW tail is −2…0 cycles after accounting for the
independent prefix stamp, including its half-Count uncertainty.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `d33fd61158694f86e82f70cc6847999e192fc7071c7cfeb05aa93d8c62ee9f18` |
| N64 B | `61efe39145cf326ccc0f4009d3bce3e53abeb77f19cba52ed11572151eb4b51b` |

Selected reference lock
`e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`
preserves all 108 functional and aperture visits in each engine.
Ares adds two CPU cycles per warm mixed record and reports 10,466
cycles for the visible 16-record dirty train. Mupen measures all
warm timings exactly and reports 11,442 cycles on that dirty train.
Ares measures 19–42 Count at the last-victim read and Mupen measures
2–3 Count. The signed comparisons retain per-visit apertures and
the prefix, tail, SYNC and victim-read stamps separately.

[Combined landing qualification](landing.md#mixed-record-stores-and-clean-fill-index-preparation)

## DWA1 silent AI phase coverage

Exact main `c232d3df` reproduced the compact visible +23 Count
contrast under the original +22 bound. The two failing compact
packets have intersecting beam apertures and opposite RI endpoint
pairings. Both cross a public eight-byte AI_LEN decrement. A
24-visit control with an intervening field matches the RI snapshots
on every compact visible phase-6 pair. It still reaches +23 on two
visits. Two subsequent compact visible visits reach +27, with
beam-relative completion intervals of −4…+58 and −5…+57 Count.
Both intervals overlap the original −22…+22 band. The ROM grades
completion relative to the measured beam edge when a short visit
crosses the eight-byte LEN step.

In 16 exact-main full sweeps, four miss a short LEN phase class.
The long visible matched pairs take −34…+65 Count relative to
the empty control while consuming 56 bytes. The independent
intervening-field control measures −46 Count on the same long
geometry. The symmetric long visible limit uses the 65-Count
observed magnitude. An offer delay alone cannot control the
running DAC divider phase. Additional beam-aligned pairs acquire
missing short phase classes while retaining the CPU address and
beam aperture. The packet retains each acquired pair and its
full hardware checks.

Varying the supplemental AI offer offset as well as the field
acquires both phases in all 16 calibration sweeps. Six add pairs.
The two remaining long issue deltas outside the scalar limits
are +20 Count closed and +67 visible. Their beam-relative finish
intervals are −12…+50 and +38…+97 Count. The ROM uses these
measured beam-edge brackets for the long comparison and continues
to check each absolute issue duration.

On guarded release ROM
`f4fd8c965b77e994c46d8b8f2a47586e0fabdf04729e152242f744359b8a0dd7`,
all 24 compact runs and eight wide sweeps pass. Two wide sweeps
acquire three additional pairs each. Visible long issue contrasts
span −13…+67 Count in these sweeps. The exact-main reproduction,
intervening-field control and integrated release packets are retained
under the guarded ROM digest.

### Empty-AI scanout prefix cuts

The [parameter 2 sweep](../memory.md#empty-ai-scanout-prefix-cuts)
retains the DWA1 launch and dirty replacement loop with independent
terminal visits. The first six allocating stores have the same issue
span with H_START closed and visible in the phase-matched comparisons.
At six lines the final uncached read can already take longer. The
first visible issue excess appears at eight lines. The SYNC stamp is
one Count after issue close in each arm.

A scored draft observed 10206 Count at the visible 256-line cut against
10251 Count in a prior visit with the same opening half, overlapping
beam interval, and matching RI snapshots. Its quiet partner still took
9175 Count. The visible 256-line cut retains its raw timestamps and
payload checks. It has no timing verdict until the phase resolves.
The other cuts retain their own limits, including the original
512-line absolute band.

The rebuilt ares `6af6076f` reproduces the original DWA1 packet byte
for byte. In the prefix test its visible 64-line issue span is already
early on matched launches. Its 512-line endpoints are 20226 and 20227
Count. The excess console time at the long cuts is already present
at issue close. The ordered readback supplies an independent data
witness and does not account for the sustained difference.

The final direct-SummerCart64 ROM
`6ec2dbf92f783f3d5d621cf84af51b44d05a52002f49f7baee90d9e72cae2144`
passes all 52 visits on both cold boots. At 64 lines the console takes
2244–2245 Count closed and 2582–2585 visible. At 512 lines it takes
18356–18369 closed and 20464–20510 visible. The independent parameter 1
scope passes all 88 original visits on the same build.

## PBD1 PI setup, full-buffer service and final drain

[PBD1 (#2453)](../memory.md#pbd1-pi-setup-full-buffer-service-and-final-drain)
starts from Game Pak address `0x1006c600` and writes to physical RDRAM
`0x1e8800`. WR_LEN is issued at `0x801ea17c` with the same measured
CPU phase for every length. The last deliberate uncached LW primes
`0x1e8ff0` or `0x1e7ff0`. VI is stopped, MI_MASK selects PI only
and CPU interrupt delivery stays held until the Cause observation ends.

For the same-page prime, the earliest 128, 256, 384 and 512-byte
Cause.IP2 brackets are 1188–1194, 2312–2318, 3436–3442 and
4560–4566 CP0 Count. This gives 1124 Count per extra 128-byte
buffer by bracket midpoint, with the 128-to-512 slope bounded by
1122–1126. The 23-RCP-clock per-halfword wire basis leaves 18–22
Count per full buffer. The fitted intercept is 62–72 Count. It
includes the fixed terms in the offer-to-Cause path.

The 160-byte arm adds 282–294 Count relative to 128 bytes. Subtracting
the wire component and the fitted additional full-buffer service
leaves −14…−2 Count, centered at −8. The arm retains a 32-byte
final buffer. The decoder uses exact integer fractions of Count
for these residuals and retains the individual same- and other-page
comparisons.

In separate cursor visits, CART_ADDR is unchanged at the
+68…+82 Count cut and shows its first two bytes by the
+83…+97 cut. For the 160-byte read, at +1173…+1187 Count
CART_ADDR has advanced 128 bytes and DRAM_ADDR returns +0 or +40.
The DRAM cursor reaches +128 by +1188…+1202. Those are CPU aperture
brackets from independent visits, with the one-shot reads outside
the quiet Cause timing controls.

| Bytes | Earliest same-page Cause bracket | All quiet brackets across both primes |
| ---: | ---: | ---: |
| 1,024 | 9,116–9,122 | 9,116–9,158 |
| 1,168 | 10,444–10,450 | 10,444–10,494 |
| 2,048 | 18,224–18,230 | 18,224–18,270 |
| 4,096 | 36,448–36,454 | 36,448–36,494 |

The table uses CP0 Count. The near 4-Count short-transfer contrast
recurs after a preceding-page prime for most short lengths. The
136-byte and earliest 1,024-byte comparisons overlap exactly.
RI endpoint bank parity is retained for every visit. The intervals
above leave the number and timing of refresh grants unresolved.

Both boots collected clear and pending one-shot samples for all
52 length, prime and order combinations. The 128-byte same-page
forward cut narrows to 1191–1195 Count on both boots. The
1,168-byte preceding-page forward cut gives 10,451–10,455.
Four combinations on boot A and ten on boot B have a clear
observation later than a pending observation from an independent
visit. The decoder preserves the two endpoints and marks these
as split.

Two direct NTSC SummerCart64 boots pass all 780 visits with matching
terminal addresses, payload and guard checks and exactly one
callback per transfer. The scope ROM SHA-256 is
`afd6a38c3425934e82489769df760ada81fccc556833e5de874f50459dffbc3c`.
The packets are
`e56dbba31ca2feaff68c4e8d6742dc1d5ce0cb68d117f6c48cf7c07b5333b19e`
and `c6f2a57b5ad153dbf2d5e331311262d518ac30ac88c55454df509deca10b5572`.

Both sealed reference stacks under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
pass all 780 device and data checks and miss the in-ROM timing
grade. At 512 bytes ares is +290…+302 Count and Mupen +6…+18
relative to the earliest same-page hardware bracket. At 4,096
bytes ares is −110…−98 and Mupen +114…+126. The archive retains the
signed comparisons at all lengths, the exact component identities
and the addressed handoff revision
`007b594dbdb85a697df565f0ab1d8799cf301dd9f2702049550bb0db7333b760`.

The integrated ROM SHA-256 is
`43b41d4822a71275db65e2cc6dd1800482f4558db42c14cbb470ea0a3601fd39`.
The compact packet retains the scope's cartridge source, RDRAM
destination and worker PCs. Cold Default and warm ALL passed all
1,428 rows with 257 expected skips and every prior verdict preserved.
The reordered PBD1, DSC1, PIB1, PDT1 and controller control passed.
Standalone PBD1 completed 104 visits in 129.272 ms from USB dispatch
through test end. PIB1 retained its 304-visit holdout. The repaired
DSC1 Default case completed 540 visits in 197.377 ms. Host checks
ran 180 tests with ten optional skips.

The archive at
`Accu64Validation/runs/afd6a38c3425934e82489769df760ada81fccc556833e5de874f50459dffbc3c/`
retains the [DSC1 coverage repair](cpu.md#dsc1-phase-coverage-with-the-same-page-prime),
the failed integration packet and the two independently qualified
PBD1 packets.

## PAS1 PI command admission after a posted RAM store

[PAS1 (#2460)](../memory.md#pi-commands-following-a-posted-rdram-store)
completed 720 visits on each of two independent NTSC SummerCart64
direct boots with an Expansion Pak and four neutral controllers.
Both supply 576 phase-matched predecessor contrasts. All 720
cross-boot comparisons intersect at the measured issue phase, with
identical command spans. Each command and its sham takes 1 CP0 Count
between the adjacent Count reads around the command slot. PI DMA is
idle at that slot for both real command types. The ACK has a verified
PI interrupt pending.

The table gives the actual bracket of the early PI_STATUS or raw
MI_INTR read, in Count. The early read opens at +1…+2 Count from the
command opening stamp. The later read opens at +26…+28 and takes
12 Count for PI_STATUS or 6–7 Count for MI_INTR across all predecessors.

| Prior SW gap | PI launch sham | PI_WR_LEN | Pending IRQ sham | PI_STATUS ACK |
| --- | ---: | ---: | ---: | ---: |
| No SW | 11–12 | 13–14 | 6–7 | 9–10 |
| 0 slots | 15–16 | 20–21 | 11–12 | 16–17 |
| 1 slot | 14–15 | 20–21 | 11–12 | 16–17 |
| 3 slots | 13–14 | 19–20 | 10–11 | 15–16 |
| 12 slots | 11–12 | 14–15 | 6–7 | 10–11 |

On both boots the early and late PI_STATUS readbacks have BUSY set
after PI_WR_LEN. The MI.PI bit clears by the early observation after
the ACK and remains set for the pending-IRQ sham. For the adjacent
RAM SW, early PI_STATUS returns at +22…+23 Count from the command
opening, and early MI_INTR after ACK returns at +18…+19. Those are
readback apertures. The phase of the internal PI launch within the
first aperture remains unresolved. The quiet arms preserve completion
and the full destination and store guards.

On the same cartridge, locked ares takes 7–8 Count at gap zero for both
commands and 5–6 at gap three. Its gap-zero PI_STATUS read opens at
+7…+8 and returns at +20…+22. The early ACK observer returns at
+18…+19. Thus the engine puts much of the measured interval inside
the command bracket. Locked Mupen takes one Count in all immediate
brackets and returns from the early read in one Count. Its RI bank
edge is absent, so its samples carry the missing-phase flag and have
no hardware phase matches. Both engines reproduce the sampled bits,
data, cursor and guard checks. The reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.

The mailbox ROM SHA-256 is
`e1bc8e353a258684ddc5c4f40076d9134e9d584de20eadeabb5bd25064ccf4fa`.
The original-console packets have SHA-256
`f9c1d60b49d4403103e5ce21acd5a1a6b6645c2285c2ef4fb6f93be8564cc2d8`
and
`af7d74f2787237305e160e0523c738c8a6e5b270b5aa9d1a1b11fb86487015dc`.
The compact profile passes 240 visits in 67.301 ms of guest time and
105.524 ms from USB RUN to test end. The archive holds the exact
addressed request SHA-256
`a58c71b40a94237101feee06c9b3b7451a6359fe36e517f7653ae5b89e129520`,
ROM, ELF, raw packets, and signed per-arm comparisons under
`Accu64Validation/runs/e1bc8e353a258684ddc5c4f40076d9134e9d584de20eadeabb5bd25064ccf4fa/`.

The combined Default ROM SHA-256 is
`226b85f7d86018ab86bcb8edd99df6f2fc32a5de574016ec4d388116796251e8`.
Cold Default and warm ALL each report 1,435 rows with 257 expected
skips and zero failures, preserving every previous verdict. The
`2442 2460 2438 2448` replay passes all four entries. The host suite
reports 180 checks with ten optional skips. The combined release
includes the [DWO1 compact aperture adjustment](cpu.md#dwo1-compact-late-dense-opening).

## PCS1 PI cartridge page separation

[PCS1 (#2463)](../memory.md#pcs1-pi-cartridge-page-separation) passes all
222 visits on each of two independent NTSC direct SummerCart64 cold
boots. Each boot has 180 offset pairs with the same issue phase and
intersecting refresh-edge-relative opening brackets. All 222 openings
also match across boots. The 36-visit Default profile takes 99.052 ms
from USB dispatch to test end, including setup and cleanup.

The cartridge starts are `0x1006c800`, `0x1006c880`, and `0x1006c980`.
The destination, same-page primer and PBD1 WR_LEN PC are `0x1e8800`,
`0x1e8ff0`, and `0x801ea17c`. VI stays stopped. Both final packets
retain valid payload and guard words, terminal cursors, PI delivery
and ACK. Repeated quiet samples use nominal RI ages 512, 1536 and
2880 Count. The 780-visit PBD1 parameter-1 holdout on the same build
passes with its original version 2 layout, priors and timing bounds.

All entries in the timing columns are paired signed CP0 Count
intervals across both physical boots. The bracket arithmetic uses
the actual opening and raw Cause endpoints for each visit.

| Bytes | Pages at 0 / 0x80 / 0x180 | 0x80 − 0 | 0x180 − 0 | 0x180 − 0x80 |
| --- | ---: | ---: | ---: | ---: |
| 128 | 1 / 1 / 1 | −6…+6 | −6…+6 | −6…+6 |
| 256 | 1 / 1 / 2 | −6…+6 | +54…+66 | +54…+66 |
| 512 | 1 / 2 / 2 | +54…+66 | +54…+66 | −6…+6 |
| 1,168 | 3 / 3 / 4 | −6…+6 | +58…+70 | +58…+70 |
| 4,096 | 8 / 9 / 9 | +54…+66 | +54…+74 | −6…+14 |

The aligned 4 KiB quiet IRQ bracket is 36,448–36,454 Count for every
repeat. The two nine-page placements generally give 36,508–36,514.
The earliest `0x180` opening includes one +4 and one +8 Count repeat.
Later openings give the same bracket for the two nine-page placements.
The endpoint RI snapshots are retained without inferring a count of
refresh collisions from their bank bits.

Independent CART_ADDR samples in the 4 KiB transfer separate reaching
the first boundary from advancing beyond it.

| Source offset | Bytes to boundary | Reaches boundary (Count) | First word beyond (Count) |
| --- | ---: | ---: | ---: |
| 0 | 512 | 4,516–4,562 | 4,613–4,657 |
| 0x80 | 384 | 3,393–3,437 | 3,488–3,535 |
| 0x180 | 128 | 1,143–1,189 | 1,241–1,287 |

The sealed Ares stack under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
matches each of the 222 openings against both console boots. Its
4 KiB shifted-minus-aligned bracket is +478…+490 Count, and the
1,168-byte same-page-count `0x80` contrast is +358…+370. The two
native stacks pass the payload, cursor, and IRQ guards. Mupen's RI
bank bit is static, so the packet retains all 222 visit intervals
without a hardware phase match. Its raw 4 KiB intervals add 60 Count
for either shifted arm.

The scoped ROM SHA-256 is
`721a265ad5c77f8c8c205e66cb7adfc3b044dda18a5c23a52558f71f957ec464`.
The two physical packet hashes are
`f72fab6c8be9350a85071ba9db5c37c0ad6d821f8c25e43760e3f4ea909ae0e2`
and `99c8b40261e2050383b65a96edbb5f002c6cf77df0a0af624ad1e168e924b726`.
The [PBD1 holdout](#pbd1-pi-setup-full-buffer-service-and-final-drain),
native receipts, raw repeats, and exact addressed request
`46bb3ee2b5ad9879e290161bc2ee64e84e7ecdc02490fd45153128c8b1127b23`
are preserved in
`Accu64Validation/runs/721a265ad5c77f8c8c205e66cb7adfc3b044dda18a5c23a52558f71f957ec464/`.

Final candidate ROM
`55793c11db210455cb7ef17310f9230c444f5d1c1051c6348fc50c17b7988c4f`
passes cold Default and warm ALL with 1,438 rows and 257 expected
skips in each batch. PCS1 adds the only new verdict. The reordered
`2436 2463 2453 1599` replay passes all four timing rows. Host checks
ran 181 tests with ten optional skips.

## PPR1 repeated cartridge page opens

PCS1 parameter 2 passed all 104 visits on each of two independent
NTSC direct SummerCart64 cold boots and on a warm replay. Both orders
covered all four Cause poll offsets. The launch stayed on the selected
DPC-relative phase, and the guest verified the shared RI opening,
paused refresh, the exact Cause brackets, and the cartridge and DRAM
endpoints. [Fixture and decoder](../memory.md#repeated-cartridge-page-opens)

At each length the aligned cartridge start and destination stay fixed
when PGS changes. Signed differences below use the intersection of the
four staggered Cause brackets in each order. The 128-byte one-page
control agrees across all three settings, with a signed bracket of
−2…+2 Count.

| Bytes | PGS change | Extra page opens | Signed CP0 Count |
| ---: | --- | ---: | ---: |
| 2,048 | 7 → 6 | 4 | +241…+245 |
| 2,048 | 7 → 5 | 12 | +727…+731 |
| 4,096 | 7 → 6 | 8 | +484…+488 |
| 4,096 | 7 → 5 | 24 | +1,456…+1,460 |

The 24-reopen contrast admits 728/9…730/9 RCP clocks per added
page open. The only integer in this interval is 81. At stock PGS
the preceding-row primer moves every 2,048- and 4,096-byte poll bracket
four Count later. Projecting the 512-to-2,048-byte same-row slope
through the 4,096-byte row-crossing transfer leaves +2/3…+10 Count.
The 1,024-byte holdout on the same projection has a residual of
−5/3…+7/3 Count.

The original PCS1 Default and parameter 1 and PBD1 Default and
parameter 1 passed in the warm holdout. The scoped base ROM SHA-256
was `d77edad9ce4470640ed73ab607c7cb1150ef68e28ef5259f9d71179c8ea628df`.
Exact ROMs, data and checksums are under
`Accu64Validation/runs/pi-repeated-page-open-d77edad9ce44/`.

## PBV1 PI buffer service across video modes

Two independent direct SummerCart64 NTSC Expansion Pak boots of
`ffc2a50d9532cc56ef30b5b9dff0b743e358fff9005e891911c722d205584af6`
passed all 128 visits each. All 128 launch windows intersect across
boots. Each boot yields 96 matched within-visit video pairs. The
source `0x1006c800`, destination `0x1e8800`, same-page prime
`0x1e8ff0` and WR_LEN PC `0x801ea17c` match the original PCS1
layout. The shared cartridge asset is pinned at `0x1006c6d0`.

The running VI modes issue at +292…327 or +1,475…1,509 Count from
the 190→192 edge bracket. Stopped VI issues at +578…597 or
+2,948…2,963 from a rising RI BANK bracket. The clock origins
are independent. The following held-Cause brackets are in Count.

| Bytes | Opening | Stopped | Running empty V | Running closed H | Visible |
| --- | --- | ---: | ---: | ---: | ---: |
| 128 | Both | 1,188…1,194 | 1,188…1,194 | 1,188…1,194 | 1,188…1,194 |
| 512 | Both | 4,560…4,566 | 4,560…4,566 | 4,560…4,566 | 4,560…4,566 |
| 1,168 | Early | 10,444…10,450 | 10,444…10,450 | 10,444…10,450 | 10,444…10,454 |
| 1,168 | Late | 10,444…10,450 | 10,468…10,486 | 10,488…10,506 | 10,488…10,502 |
| 4,096 | Early | 36,448…36,454 | 36,448…36,454 | 36,448…36,454 | 36,568…36,582 |
| 4,096 | Late | 36,448…36,454 | 36,464…36,474 | 36,488…36,494 | 36,568…36,590 |

Matched late 1,168-byte visits add +10…+34 Count when V_START
passes with H_START closed, and opening H_START changes that
by −18…+14 Count. At 4,096 bytes those late differences are
+14…+30 and +74…+102 Count, respectively. Early 4,096-byte
visible-minus-closed adds +114…+134 Count in the final boots.
All four pairs at each 4,096-byte opening share the same initial
RI value for visible versus empty V. Their signed differences
are +114…+134 Count early and +94…+126 late.
An independent scout saw one +22…+34-Count bracket in that same
early visible-minus-closed comparison and other visits above +100.
The raw packet retains RI endpoint bank bits and the reciprocal
order for these cases. The two launch apertures distinguish when
the delay appears. The grant count within the transfer remains open.

Independent single reads at nominal +1,136, +1,168, +1,200 and
+1,232 Count from the offer close observed CART_ADDR advancing
124/128/130/134 bytes. DRAM_ADDR advanced 0/40/128/128 bytes in
the corresponding separate visits. First-buffer progress agrees
within these apertures. The separate held-only IRQ brackets resolve
the completion difference.

The compact four-mode path passed on a separate cold boot and took
163.363 ms from USB RUN to test end on the unselected candidate.
The exact ROM, original-console packets and phase-matched comparisons are in
`Accu64Validation/runs/ffc2a50d9532cc56ef30b5b9dff0b743e358fff9005e891911c722d205584af6/`.
[Fixture and decoder](../memory.md#pbv1-pi-buffer-service-across-video-modes).

A warm PBP1 qualification visit exposed a second early 512-byte
visible result at 4,584…4,590 Count. The stopped and closed-H controls
were 4,560…4,566. Replay on original hardware with pre-change main
`f7fc2da7` and its original scoring reproduced the same 18-Count miss
at the same +294…+326 VI-relative opening. Both slow samples began with
BANK high. One ended high and the other ended low. The early visible
512-byte check now admits the measured 0…30 Count addition and its
matched visible-minus-closed check admits −8…+30 Count. The original
failure packets both pass those two checks when decoded against the
calibrated bands. The combined ROM passed the warm PBP1/PCS1/PBV1
sequence and all 18 visits of the pre-change predecessor sequence.

## PVP1 PI buffer prefix across visible scanout

[PVP1 (#2506)](../memory.md#pvp1-pi-buffer-prefix-across-visible-scanout)
uses the PBV1 worker without changing its timed instructions. The
offers use the same page-aligned cartridge source, independent VI
origin, and closed-H and visible mode values. Each order contains
64 matched pairs, including 28 pairs with a separate CART_ADDR tap.
The final two independent direct SummerCart64 boots each passed all
128 visits. Actual launch brackets spanned +292…+327 and
+1475…+1509 Count from the VI edge bracket.

The first scored full sweeps put the early 2048-byte signed difference
at −6…+34 Count. Three 2560-byte pairs reached +78…+94 and the other
reached −2…+10. Their early 3072-byte pairs reached +94…+110. A
reordered compact run after PBV1 produced a second 3072-byte regime
at −6…+6 Count, with the same 27,340…27,346-Count closed-H completion.
The low and high differences both occur with the visible arm starting
on RI BANK high. The retained beam and RI snapshots only bracket
part of the request history. The calibrated early 3072-byte row scores
the closed-H baseline and accepts the observed signed variation.

At the later opening, the first resolved short-prefix contrast in the
full sweeps is at 1024 bytes. The partial 1168-byte transfer gives a
smaller signed contrast, and the later 4096-byte contrast grows again.
Each short prefix includes its own terminal drain. The independent
4096-byte cursor taps give progress on the continuing transfer.

| Opening | Bytes | Final console visible − closed | Rebuilt trial visible − closed |
| --- | ---: | ---: | ---: |
| Early | 2048 | +18…+38 | +14…+34 |
| Early | 2560 | +2…+94 | +14…+34 |
| Early | 3072 | +94…+114 | +22…+66 |
| Early | 4096 | +114…+138 | +34…+50 |
| Late | 1024 | +6…+26 | +14…+30 |
| Late | 3072 | −2…+22 | +10…+26 |
| Late | 4096 | +78…+102 | +6…+30 |

At the early opening, CART_ADDR trails by 10–12 bytes on the console
at the +27328 cut and by four bytes at +27424. At the later opening
the same cuts give −2 and 0 bytes. The early +27328 lag appears with
matched and differing initial BANK samples. The no-tap visits supply
the primary completion comparison. One early visible tap-minus-no-tap
IRQ bracket reaches −108 Count even with the same initial RI snapshot.

The rebuilt ares trial reproduces the archived PBV1 packet byte for
byte with the original cartridge and switches. It and the selected
ares build retain all functional checks on PVP1 and miss the timing
verdict. The final native launches match the console beam brackets.
Most native-to-console joins differ in initial RI BANK. The archive
keeps that distinction and includes the first-scored forward trial
comparison with all 128 initial RI snapshots matching.

Default runs the 2048- and 3072-byte early pairs in both video modes.
The final USB preflight took 169.663 ms. All four visits passed both
before and after the 128-visit PBV1 holdout, which also passed. The
first compact failure and its regrade are retained with the raw
packets. The timing correction leaves both PBV1 and its setup checks
intact.

The forward and reverse ROM SHA-256 values are
`11b4401367de4643d4ec1a10f01b9ac9085a2f775b4bebe4d411dcd5cd5c12d9`
and `1f400e84dd253c17e5c1e18e888523dc5cc3378005e6377cefc4631a43bed397`.
The forward hash identifies the `Accu64Validation/runs/` archive. The
addressed request SHA-256 is
`029adc0663dac6c312c50da479ffaf52a6d90955e462e8df500372e02557ea96`.

## PBP1 PI_STATUS polling during bulk cartridge transfers

[PBP1 (#2499)](../memory.md#pbp1-pi_status-polling-during-bulk-cartridge-transfers)
passed all 36 visits on each of two independent direct SummerCart64
NTSC Expansion Pak boots, one in each reciprocal order. Both had 24
matched status-minus-Cause comparisons. The six-visit Default profile
passed cold and took 141.563 ms from USB dispatch to test end.

WR_LEN issues at `0x801ea17c`. The Cause, dense PI_STATUS and sparse
PI_STATUS samples stay at `0x801ea554`, `0x801ea5a4` and
`0x801ea624`. On the console their final sample openings are
4, 27 and 75 Count apart, respectively. The last busy PI_STATUS
was `0x1`, the first clear status was `0x8`, and the following Cause
sample had IP2 set. Every physical visit retained the payload,
guards, terminal cursors and acknowledged PI interrupt.

The signed columns subtract each visit's phase-matched Cause endpoint
interval from its PI_STATUS busy-clear interval. These differences
include the uncertainty of both polls. The rates are obtained by dividing
each interval by the number of 128-byte buffers.

| Bytes | Programmed BANK age | Cause completion (Count) | Dense difference (Count) | Sparse difference (Count) |
| ---: | ---: | ---: | ---: | ---: |
| 4,096 | +512 | 36,449…36,455 | −16…+32 | −73…+23 |
| 4,096 | +2,880 | 36,449…36,455 | −16…+34 | −72…+25 |
| 32,768 | +512 | 291,653…291,667 | −4…+49 | −46…+52 |
| 32,768 | +2,880 | 291,581…291,683 | +50…+209 | −135…+126 |
| 131,072 | +512 | 1,166,489…1,166,503 | +510…+568 | −44…+70 |
| 131,072 | +2,880 | 1,166,409…1,166,419 | +513…+566 | −38…+201 |

Every settled 128 KiB dense pair resolves a positive effect. Its
envelope is +0.498…+0.555 Count per buffer. A preceding pair of cold
boots resolved +0.406…+0.555 across the same launch settings.
Sparse contrasts span both signs across the retained captures.
Both preliminary scored boots captured an alternate
32 KiB late Cause interval of 291,581…291,587 Count alongside
291,677…291,683 at the same opening. Their RI snapshots agreed at both
ends. The late Cause band covers both observations.

Both pinned emulator replays passed all 36 functional visits. At
128 KiB their comparable dense contrasts are +6,986…+7,069 Count on
Ares and −17…+59 on Mupen. Their 24 signed comparisons have intersecting
launch windows against each console boot. These observations resolve
the completion effect while leaving individual cartridge-buffer grants
unobserved. The separately archived 1 MiB startup observations and PI
counter logs were reproduced on both engines.

## PBR1 PI bulk register-read cadence

[PBR1 (#2505)](../memory.md#pbr1-pi-bulk-register-read-cadence) passed
16 visits on each of two independent direct SummerCart64 NTSC Expansion
Pak boots. Parameters 1 and 2 used opposite starting orders, and each
ran both directions. All 24 pairwise comparisons on each boot had
intersecting RI BANK-relative launch brackets and matched CPU phase and
starting RI. The WR_LEN, register-read, and Cause PCs were
`0x801ea17c`, `0x801ea444`, and `0x801ea44c`.

Each signed interval subtracts the matched Cause-only completion
bracket. The values below are bounds across the retained pairs, with
poll uncertainty included.

| Instruction slots | Cause-only completion (Count) | PI_STATUS − Cause | PI_DOM1_LAT − Cause | MI_INTR − Cause |
| ---: | ---: | ---: | ---: | ---: |
| 32 | 1,166,486…1,166,504 | +327…+567 | +327…+567 | −27…+14 |
| 34 | 1,166,478…1,166,514 | −28…+40 | −25…+50 | −35…+25 |

At 32 slots the PI register visits typically opened 27 Count apart
and performed 43,211–43,214 polls. MI_INTR opened 21 Count apart with
55,548 polls. At 34 slots the PI visits opened 30 Count apart at the
last cut, with 42,021 polls. MI_INTR opened 23 Count apart with 51,845
polls. The dense PI port ordering changed across visits, and the
MI_INTR cadence differs from both PI cadences. The measurements resolve
a cadence-sensitive penalty shared by two PI registers.

The guest checks the Cause-only absolute bands, the 16- or 17-Count
reference cadence, and the matched signed bands after capture. For
128 KiB, the dense PI_STATUS and PI_DOM1_LAT bands are +128…+896 and
+64…+896 Count, respectively. The other 128 KiB contrasts and the 8 KiB
contrasts use ±128 Count. The quiet reference bands are
1,166,310…1,166,610 Count at 128 KiB and 72,840…73,000 Count at 8 KiB.
The original PBP1 bounds and sampler PCs are retained.

The 8 KiB Default profile completed in 102.160 ms from USB dispatch
to test end. The two passes around all 36 original PBP1 holdout visits
passed with zero fixture flags. Its retained guest intervals including
teardown were 64.603 and 61.497 ms. The 32 KiB draft exceeded 200 ms on
USB dispatch, and a 4 KiB draft reached only zero padding. The 8 KiB
profile keeps both cadences and checks the nonzero overlay bytes.

Both pinned emulator stacks retained all 16 visits and all 16
console-relative launch matches per order. At 32 slots, ares gives
−33…+30 Count for PI_STATUS, −27…+31 for PI_DOM1_LAT, and +66…+189
for MI_INTR. Mupen gives −7…+60, −24…+32, and −25…+38 Count.
The native quiet absolute completion is also late. Both stacks miss
the in-ROM timing verdict with their functional witnesses intact.

The forward and reverse ROM SHA-256 values are
`fa0de891e70daef235106c2b0ab25054d184442c8548772090042ee938494f54`
and `b7852c8122971cbaf61ce6143dd5de96ea0a76e35136221e683d7864aae785f4`.
The forward hash identifies the `Accu64Validation/runs/` archive with
both physical and native packets and the per-visit signed comparisons.
The addressed request SHA-256 is
`dbdf1ced67d51470cacc7ec15b4bd662f510c5ae793e6560d24d69fd1bbdcb64`.

The forward scope ROM is
`9f6a25f2b2b6494573958081b39f5dedd36b153ef4642ca6fda3e987f59c011c`.
The exact ROMs, original-console packets, signed comparisons and native
reproductions are in `Accu64Validation/runs/` under that digest. The
addressed request SHA-256 is
`724943d42c72f5bff44b09176140ff4b0bdeab4b96da28e04668d01f882bdda7`.

## PEP1 PI and MI register reads at a matched period

[PEP1 (#2507)](../memory.md#pep1-pi-and-mi-register-reads-at-a-matched-period)
passed all 12 transfers on each of two independent direct SummerCart64
NTSC Expansion Pak boots. Both boots yielded all 18 launch- and
RI-matched comparisons. The WR_LEN and Cause PCs were `0x801ea17c`
and `0x801ea44c`. The normal register-read PC was `0x801ea444`.
Advancing the 44-slot MI read used `0x801ea43c`.

| Arm | Measured period (Count) | Last spacing (Count) | Signed completion versus Cause (Count) |
| --- | ---: | ---: | ---: |
| PI_STATUS, 32 slots | 27.0040…27.0066 | 27 | +328…+581 |
| MI_INTR, 42 slots | 26.2500 | 27 | −21…+25 |
| MI_INTR, 44 slots | 27.0000 | 27 | −12…+35 |
| MI_INTR, 44 slots, read advanced | 27.0000 | 27 | −39…+36 |
| MI_INTR, 46 slots | 28.5000 | 29 | −16…+32 |

The equal-period arms used 43,204–43,205 MI polls and 43,211–43,215
PI polls. The PI bracket remained +310…+575 Count later than its
matched MI controls. The two MI layouts agree within the retained
brackets. This identifies a port-dependent delay at the measured
cadence. The external brackets leave the internal request and return
phases unresolved.

The guest checks total elapsed Count against the programmed period
bands scaled by each train's own iteration count. It scores the
absolute Cause reference, each port's signed completion, and both
128 KiB PI-minus-MI contrasts. Default qualified in 82.457 ms from
USB dispatch to test end. Both four-visit compact runs passed, with
all 16 original PBR1 full-profile visits passing between them.

The rebuilt ares and Mupen trials both reproduce their archived
PBR1 packets byte for byte. Mupen's rebuilt core matches the
requested binary hash. The ares executable has a different hash
from its archived build. Each retains all 12 functional visits and
launch matches per new ROM. The ares trial reports −77…+99 Count for
PI_STATUS and +233…+348 for normal 44-slot MI_INTR. The Mupen trial
reports −23…+46 and −36…+40 Count, respectively. Both miss PEP1's
in-ROM timing verdict.

The forward and reverse ROM SHA-256 values are
`309722871137adffaef07b6f8f50c441debe4ceba36e09b7c482c5d5ffa0a930`
and `79b073a11ef2a786e1becba5203fc0532130c65394b18c97345f4cdedc26c308`.
The forward hash identifies the `Accu64Validation/runs/` archive with
the console and native packets, exact build identities, and signed
comparisons. The addressed request SHA-256 is
`e3b84f00975ba385a759432bf4f47de9edc0966734104408ebd0bafea6251e84`.

## DPG1 successor timing after three posted words

[#2464 parameter 1](../memory.md#three-posted-words-with-a-hot-gap)
passes all 288 visits on each of two direct NTSC SummerCart64 cold
boots and a warm dispatch from the unselected ROM. Every capture
contains 144 posted/NOP pairs with overlapping RI brackets. The
predecessor opens 543–561 Count after the bracketed rising BANK edge
with all six phases measured against the DPC Count origin. Both VI
CURRENT samples read zero on every visit. The predecessor, first post,
and successor PCs are `0x801d02bc`, `0x801d03d0`, and `0x801d04f4`.

Three posts add zero CPU clocks by the post close in every pair.
The table gives the excess at the successor over its matched NOP
arm, in CPU clocks. The gap is the number of extra hot NOPs after
the close. A settled predecessor has an additional 64 hot NOPs
before the posts.

| Predecessor | Extra NOPs | Console | Ares | Mupen64Plus |
| --- | ---: | ---: | ---: | ---: |
| Immediate | 0 | 49–50 | 39–41 | 49–51 |
| Immediate | 4 | 49–50 | 40–42 | 49–51 |
| Immediate | 12 | 46–47 | 37–38 | 47–48 |
| Immediate | 16 | 42 | 33–34 | 43–44 |
| Immediate | 18 | 40–41 | 31–32 | 41–42 |
| Immediate | 20 | 38–39 | 29–30 | 39–40 |
| Immediate | 24 | 34–35 | 25–26 | 35–36 |
| Immediate | 40 | 18 | 9–10 | 19–20 |
| Immediate | 64 | 0 | 0 | 0 |
| Settled | 0 | 36 | 35–36 | 46–47 |
| Settled | 18 | 18 | 17–19 | 28–29 |
| Settled | 64 | 0 | 0 | 0 |

At gaps 0 and 4 the original console's NOP control still carries
predecessor latency. At gaps 12 and later it stays within one clock
of 50. With immediate posts the absolute successor latency drops by
one clock for each added NOP through gap 40 and reaches the NOP
baseline at 64. With the deliberately settled predecessor, the
remaining excess at gap 18 is 22–23 clocks smaller than in the
immediate arm at the same addresses and gap. These controls quantify
the effect of elapsed time and predecessor history on the residual
stall. The request grants within that stall remain unresolved.

Both emulator builds complete all 288 visits on the same scoped ROM,
match all opening brackets, and pass the data and setup guards. Their
guest timing grades fail. Ares is at most 10 clocks early at the
immediate successor. Mupen's settled posted arm is up to 10 clocks
late at the successor. The pinned emulator identities and archived
DSV1 replay are retained alongside the independent DPG1 measurements.

The warm compact DPA1 preflight passes all 336 visits before and
after the DPG1 dispatch, taking 158.056 and 140.229 ms from USB RUN to
test end. The warm #2455 parameter 1, #2472 Default, and #2479 Default
holdouts pass all 140, 576, and 192 visits respectively. Host checks
run 316 tests with 15 optional skips.

The scoped ROM SHA-256 is
`9740f43901a871dc0be4d7e92bfd6eecd3f7a85b6bc2896ff058e93c46e9c6d5`.
The addressed request SHA-256 is
`3c10b71b9b48306af4a77141d6a017687f65fc208a993d8b95aa7565993e1671`.
The ROMs, raw packets, native build identities, and scoped receipt are in
`Accu64Validation/runs/9740f43901a871dc0be4d7e92bfd6eecd3f7a85b6bc2896ff058e93c46e9c6d5/`.

## DPA1 posted word admission after a dirty victim

Two independent direct SummerCart64 boots of the NTSC Expansion
Pak cartridge pass all 336 visits of #2464. All three intervals
agree on every matched opening. The final image preserves DSV1's
posted-window PC at `0x801d02c8`. The original DSV1 parameter-1
holdout passes all 140 visits on the same build. The Default row
reports `TIMING_MATCH`, and the USB compact preflight takes
154 ms. [Fixture and replay instructions](../memory.md#posted-word-admission-after-a-dirty-victim)

The table shows what each additional store changes, in signed CPU
clocks. Each comparison uses the same reciprocal pass, CPU phase
and overlapping measured age since the RI bank edge. There are
168 such adjacent-length pairs per boot. The allocating predecessor
takes 46–47 clocks with either victim.

| Word added | Clean admission | Clean successor | Dirty admission | Dirty successor |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0 | +3 | 0 | +16…+17 |
| 2 | 0 | +16…+17 | 0 | +16…+17 |
| 3 | 0 | +16…+17 | 0…+1 | +15…+17 |
| 4 | 0 | +16…+17 | +2 | +14…+15 |
| 5 | +1…+2 | +15 | +23 | −7…−6 |
| 6 | +15…+16 | +1 | +15…+16 | 0…+2 |
| 7 | +15…+16 | +1 | +15…+16 | 0…+2 |

The fifth word adds 16–17 clocks in total in either condition.
Two leading NOPs move 2 clocks from admission to the successor
at both the four- and five-store dirty cuts, leaving the sum
unchanged. Relative to each victim's own no-store arm, a dirty
predecessor at five through seven adjacent words adds 24 clocks
to admission and subtracts 10–11 from the successor compared
with the clean predecessor. The raw Count stamps and VI and RI
snapshots are retained for each visit. Physical predecessor
openings are 543–546 Count beyond the upper end of the RI edge
bracket, or 554–560 beyond its lower end. The VI phase varies with
the empty vertical window and H_START at zero. The RCP grant
phase remains unresolved.

The Ares stack selected by lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
matches all 336 openings against each boot. Its first dirty-arm
store adds 20 clocks at admission and removes 11 from the
successor. Its fifth adds 1–2 at admission and zero at the
successor. Across the exact matches, signed Ares-minus-console
errors are −5…+20 clocks at admission and −75…+12 at the
successor. Mupen completes all 336 visits with data and tag
guards intact and a static RI bank bit. Its raw admission holds
at eight clocks for every length, and the successor is 49 or 61
clocks after a clean or dirty predecessor, respectively. These
intervals lack hardware phase matches.

The scoped ROM SHA-256 is
`72c2c248b7efb54e5eceeaa14b22cee16df47ccb311926647bfde52afa15fb5e`.
The two physical packet hashes are
`0987c093d1448204fa8012dca2d46c5989ed7a900644dcced0f61bb0f6fbffc9`
and `0200d7919d44ddd4df347940c16de46e354dd07f72c68e31b79de3d66952f4db`.
The exact addressed request
`ab99b70d65737079a7f2f66eadc0a0f2bc805055278304fb8367774a555ae460`,
ROMs, ELF, native receipts and signed comparisons are preserved in
`Accu64Validation/runs/72c2c248b7efb54e5eceeaa14b22cee16df47ccb311926647bfde52afa15fb5e/`.

The unprofiled candidate ROM
`78fd1d51f76304d0edc81ca3267dbaa8229286269ac883640235fc8f9276a37e`
passes cold Default and warm ALL with 1,439 rows and 257 expected
skips in each batch. DPA1 adds the only verdict change relative to
the qualified main ROM. The reordered `2456 2464 2457 2455` replay
passes all four timing rows. Host checks ran 181 tests with ten
optional skips.

## DPP1 posted words and successor page placement

The two cold NTSC Expansion Pak captures each complete 576 visits.
All 576 reciprocal phase and RI-age matches agree exactly across
boots on predecessor, admission, successor and their sum. DPA1's
same-page pair and original sink retain their published bands.
[Fixture and replay instructions](../memory.md#posted-words-and-successor-page-placement)

With sink `0x601dc0`, moving the successor from `0x406400` to
`0x408400` adds 7–8 clocks with a clean predecessor at all four
posted lengths. It adds zero clocks with a dirty predecessor.
Moving the successor to `0x606400` adds 7–8 clocks at zero posted
words and 10–11 at nonzero lengths with a clean predecessor.
With a dirty predecessor the remote successor saves 3 clocks at
zero words and matches the original at nonzero lengths. These
effects all appear in the successor window.

The table reports the signed effect of moving the sink from
`0x601dc0` to `0x407dc0` after subtracting each sink's matched
zero-store control. The 1-, 3- and 5-word visits share the reported
bands. Admission contributes zero to every contrast in this table.

| Successor | Clean predecessor | Dirty predecessor |
| --- | ---: | ---: |
| `0x406400` | +18 | +10…+11 |
| `0x408400` | +10…+11 | +10…+11 |
| `0x606400` | +4…+5 | +7…+8 |

With the local sink, a clean predecessor's 7–8-clock local-page
contrast persists at zero stores and disappears after one or more.
The remote zero-store control itself changes by −7…−8 clocks for
either predecessor state when the sink moves. Sink preparation can
affect the baseline, so the sink result uses the paired subtraction.
At five words the dirty-minus-clean admission interaction is +24
clocks in all placements. The corresponding three-window total
interaction spans +6…+17 clocks, depending on the addresses.
These measurements separate the address-dependent successor cost
from the admission effect. The internal bank and grant sequence
remains unresolved.

The physical predecessor openings are 543–546 Count after the
upper endpoint of the RI anchor bracket and 554–560 after the lower
endpoint. The fixed worker executes at `0x801d0000`, with the
predecessor, first posted slot and successor at `0x801d02bc`,
`0x801d02c8` and `0x801d02ec`. DPA1's 336 visits on the new
build match the archived cold packet on all three timing intervals.

The exact reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
replays the qualified scope on both engines. Ares completes all
576 visits with valid RI pairings and zero page or sink contrast.
Across the matched openings, Ares minus console ranges from −6 to
+5 CPU clocks at the predecessor, −5 to +20 at admission and −77
to +12 at the successor. The signed sum ranges from −80 to +17.
Mupen completes all 576 visits and reports a static RI bank bit.
Its raw predecessor is 49 clocks, admission is 8, and successor is
49 or 61 after a clean or dirty predecessor. Those raw measurements
have no hardware-phase match.

The scoped ROM is
`10eb23e1cf28ad2e1f0b58084cc7eb2b68988f9ef7e2807f45e4b0d38f5d20e5`.
The corresponding physical packet hashes are
`b0fb4a78df7a503edb749433833479f554ba871f3e537c392a69bd36e6a9f5cd`
and `0dba5eceea4f05cc25c20b5f973bc55375420db46ce1b9ff053013c69fea0f99`.
The ROM, raw packets, native component receipts and signed
comparisons are archived by scoped ROM hash under
`Accu64Validation/runs/`. The addressed handoff revision is
`38f3f91b391ebcb6cd5274beaa836f778ec446d8c4d54882cd457364a86a96f8`.

The full 576-visit case runs in NTSC Expansion Pak Default. The USB
preflight measured 191.3 ms including overlay dispatch, setup,
grading and cleanup. Waits are bounded and the shared cleanup
restores video and AI configuration. The test leaves the other
DMA engines parked throughout the measurement.

The unselected ROM
`77b16e133d83006c46b76e5de5281b7b200ef01e02c595efbf61f3ca2ab38a6e`
passes cold Default and warm ALL with 1,449 rows and 258 expected
skips per batch. #2472 is the only verdict difference from current
main. The reordered `2464 2472 2456 2455` replay also passes all
four checks. Host checks ran 181 tests with ten optional skips.

## DSO1 sixth posted word after a cached store

Two independent direct SummerCart64 NTSC Expansion Pak boots of the
scored ROM passed all 576 visits each, with identical timing at all 576
matched openings. Two calibration scouts gave the same measurements.
The measured predecessor, first posted slot, and successor
PCs are unchanged from DPA1. The predecessor opens 546…555 Count
within the common RI-relative brackets. The cache-hit and NOP
predecessors both take two CPU clocks and have identical admission
and successor timings at every matched opening. The clean allocation
takes 46–47 CPU clocks. The return of the single earlier uncached
read is 493…509 Count before the predecessor.

For the remote sink with its own page primed, the sixth store
costs 15–17 clocks at admission relative to five stores. The successor
is unchanged. Earlier turnover adds another 7–8 admission clocks and
subtracts 7–8 successor clocks. The matched sum moves by at most one
clock. The same shift occurs for the hit and NOP with the local sink.
The local sink with a clean allocating predecessor already shows the
shift with the sink page primed. Applying earlier turnover there
preserves the observed sixth-store timing exactly.

These values are signed 6-minus-5 differences in CPU clocks.

| Predecessor | Sink and earlier read | Admission | Successor | Sum |
| --- | --- | ---: | ---: | ---: |
| Clean allocation | Remote, sink page | +15…+17 | 0 | +15…+17 |
| Clean allocation | Remote, other page | +23…+24 | −8 | +15…+16 |
| Clean allocation | Local, either page | +23…+24 | −8…−7 | +15…+17 |
| Hit or NOP | Remote, sink page | +15…+17 | 0 | +15…+17 |
| Hit or NOP | Local, sink page | +15…+17 | −1…0 | +15…+16 |
| Hit or NOP | Remote or local, other page | +22…+24 | −8…−7 | +15…+17 |

The archived PSW1 and MPT1 RDRAM SW visits add +24…+25 admission
clocks at six stores over their own NOP trains. Archived DPA1's
clean predecessor adds +17 clocks at the same length. DSO1 measures
+17…+18 with the remote sink page primed and +24…+25 across the
shifted conditions, in a single fixed layout. Five stores give
+1…+2 in all DSO1 conditions. The seventh adds another 15–17
clocks to the paired sum. The results constrain the split between
admission and the ordered successor. The page or buffer state at
each internal grant remains unobserved.

The selected Ares under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
matches every predecessor opening. Its earlier read returns 513…521
Count before that opening, and all twelve treatments give the same
15–17-clock sixth-store admission increment. Mupen completes the
data and tag guards across all 576 visits and reports an invalid RI
aperture because its BANK bit remains static. Its raw spans are
retained separately.

The two-phase compact profile passes all 192 visits on a separate
cold boot and takes 157.695 ms from USB RUN to test end.
The exact scoped ROM is
`769630253186ea2bd3b1af6b4107ec122fe928e927c7044268f58d83e263217e`.
The raw packets, signed comparisons and pinned native builds are
retained under that ROM hash in Accu64Validation.
[Fixture and decoder](../memory.md#sixth-posted-word-after-a-cached-store).

## VAA1 horizontal AA admission

Two independent NTSC Expansion Pak direct-SummerCart64 boots pass all
1,008 visits in the opaque phase sweep, and two independent boots
pass all 672 visits in the matched coverage sweep. All corresponding
first-issue brackets intersect between the two boots of each profile.
The edge uncertainty is 28–31 Count. SP, DP, AI and PI are quiet at
the bracket endpoints. RI_REFRESH is sampled before and after each
visit. The snapshots leave the refresh edge during the demand unresolved.

The closed single-store spans are 19–20 Count at physical `0x240000`
and 23–24 at `0x680000`. The matched single LW spans are 17–18 and
21–22 Count. Both CPU placements use 2 KiB pages disjoint from the
`0x640000` scanout buffer. In the four-store phase sweep the AA1
effect moves from the fourth store at programmed age +1200 to the
third at +1344 near the scanout buffer. The same cuts are within
one Count of closed H_START at the separate placement. AA0 also
delays isolated SB and LW at +2496.

| Opaque arm | Programmed age | Near minus matched closed | Separate minus matched closed |
| --- | ---: | ---: | ---: |
| AA0 single SB | 2496 | +12…+15 | +11…+12 |
| AA0 single LW | 2496 | +11…+12 | +11…+14 |
| AA0 four SB | 1200 | +14…+18 | +11…+14 |
| AA1 four SB | 1200 | +10…+12 | 0…+1 |
| AA1 four SB | 1344 | +11…+14 | 0…+1 |

The coverage profile retains a matching `0x441bfbc5` framebuffer
hash in both treatments. The destructive single-pixel witness returns
`0xf800` after full coverage and `0xb003` after incomplete coverage.
With identical visible RGBA16 bytes and AA1 programming, changing
coverage moves the signed four-store total in both directions.

| Programmed age | Near partial minus full | Separate partial minus full | First changed near demand |
| --- | ---: | ---: | --- |
| 1088 | 0…+24 | −1…0 | Third when present |
| 1160 | +6 | −1…0 | Second |
| 1200 | −9…−5 | −8…+3 | Fourth |
| 1280 | +5…+7 | 0…+1 | Second |
| 1728 | +8…+25 | +3…+5 | Second or fourth |

The reciprocal +1728 peaks in the original capture are +25 and +24
Count. A shorter visit sees a smaller fourth-store difference. Earlier
same-ROM replays also preserve the variable +1088 cut, including a
+25 Count increase on two additional cold boots.

The coverage follow-up narrows the line-200 aperture to a 4–6 Count
VI compare bracket. Each visit grades the +1160 and +1280 signed
contrasts with the existing bounds. At +1160 the dense phase sweep
measured +5…+8 near excess at the controlled launch, with a first
demand change within ±1. At +1168 the phase sweep instead measured
an +8…+10 Count increase at the first demand. This locates the
boundary that the former 28–31 Count aperture straddled.

The tighter sweep still measures either −13 or zero at the fourth
request at +1192 within intersecting launch brackets and matching
refresh BANK parity. At +1200 the corresponding fourth request
also varies while the leading three stay matched. The current grade
checks those three requests at +1200. At +1728 a warm coverage
comparison at the separate placement moved from a +5 total in one
visit to −3 in the other. Both first requests matched. The current
grade checks the leading request and the existing excess ceiling
at both placements. The fourth request at +1200 and the interior
and tail shape at +1728 remain in the raw coverage record.

The opaque sweep's polled +1344 cut also moved across the grant
boundary. One near visit measured a +2 total with a fourth-store
delay, while the reciprocal visit measured +13 with a third-store
delay. Two compare-anchored 1,128-row phase grids reproduced the
third-store delay at +1340. The near totals were +9…+10 there.
The earlier +1252 cut consistently delayed the near second request
and left the separate placement within ±1 Count. The opaque sweep
grades those cuts with its existing bands and retains the variable
+1344 responses as observations.

Default runs six reciprocal visits at +1200 with the near placement in
187.8 ms through the standard preflight. The provisional compact scorer
also captured +19 at AA0 on separate cold and warm runs. AA1 showed total
contrasts of +3 and +4 on independent warm boots, each with a +4
fourth-store difference. The final grade checks the stable leading
requests and calibrates the observed late-store variation. BVI1 passes
all 96 arms between two passing VAA1 runs on the same boot. Its clean
visible AA1 byte-store totals are 26,380–26,388 Count.

The native reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
The compact Ares replay has zero AA1-minus-closed excess at +1200.
Mupen completes both full scopes with all functional guards and phase
matches. It spreads +16 Count over the four opaque AA1 stores and gives
zero partial-minus-full contrast on the qualified coverage cuts.
The long Ares replays of the provisional cartridge timed out in the
packet runner. The compact replay completed on the final cartridge.

The horizontal ROM is
`6665248570a936be4bdfe4821ddf893eeed35058590532a2c325ca0d976dae49`,
and the coverage ROM is
`e9616b59c09e72deb51ed6a6dfef236c449124538097b86aaf47576c66d10ecd`.
Both ROMs, the exact integrated cartridge, raw packets, reports, and
signed comparisons are retained under the horizontal ROM's hash in
`Accu64Validation/runs/`.

The integrated ROM SHA-256 is
`4febb4e1083bce4dcebf66a9eed2c536179b2fa46e04aa59330f7b32a1dcafa3`.
It was built at `da21d7f82eb58e7d746a083f8220a5d3bccd7ba4` with
libdragon `e356bf3f56f7` and an empty exclusion list. Cold Default and
same-boot warm ALL each report 1,452 rows and 258 expected skips with
four neutral controller ports and seeded 4 Kbit EEPROM. All 1,451
inherited outcomes match the qualified `3c877625` baseline in both
orders. The host suite runs 181 checks with ten optional skips.

The addressed handoff SHA-256 is
`8ebef1fc003967cce06053338219c809e87cd5ff7d1460b9ef55cddf2c30974d`.

## VAW1 RGBA16 AA word admission

[#2475 parameter 3](../memory.md#rgba16-aa-word-admission) measures
one uncached LW on each VI line-200 visit. The fixed RGBA16 scanout
plane is at physical `0x640000` and the CPU reads at `0x680000`.
The 56 programmed Count cuts run through AA0, AA1, AA2, and AA2
with H closed. Consecutive fields supply both refresh BANK
values. The reciprocal order tests both Count halves. The
six-CPU-clock Cause bracket and the pre-scanout DPC origin give
an intersecting opening aperture for each four-way comparison.
RI_REFRESH is enabled throughout, and each visit retains its
endpoint readbacks and the unchanged victim tag.

The phase maps contained both 44-clock and delayed results
around the burst edges. At +400 Count an AA0 read returned in
44 clocks after an opening bracket of 793–800 CPU clocks. Other
visits with that same bracket took 74–75 clocks. At +408 AA2
occasionally returned in 45 clocks before settling to 44.
The second AA0 window also straddled the opening at +524.
The test grades positive stalls inside the windows and checks
the calibrated completion bracket for delayed samples on
selected boundaries. Quiet controls are scored separately.

Two independent cold boots and the warm run each pass 896 visits,
with 224 four-way matches and 672 matched closed comparisons.
The table gives the observed CPU-clock spans within those groups.

| Programmed Count age | AA2 closed | AA0 | AA1 | AA2 |
| ---: | ---: | ---: | ---: | ---: |
| 388 | 44 | 44 | 44 | 44 |
| 402 | 44 | 65–71 | 45–56 | 48–54 |
| 408 | 44 | 53–59 | 44 | 44 |
| 526 | 44 | 65–69 | 45–54 | 44 |
| 532 | 44 | 53–60 | 44 | 44 |
| 896 | 44 | 66–72 | 45–53 | 48–59 |
| 948 | 44 | 44 | 44 | 44 |

AA2 delays the fixed load inside the first and later windows.
At +526 AA2 matches the closed control while both AA0 and AA1
delay the load. At +532 the AA0 excess has fallen to 9–16 clocks.

The legacy VAA1 profiles also exposed two boundary effects.
The original near AA1 +1340 cut moved the delay from the third
store to the fourth and gave a +3 Count total. The separate
coverage +1280 cut gave +4 at the second-store boundary. In a
controlled sweep the near +1336 cut reproduced the fourth-store
case. The tuned +1340 cut uses the third-store window. The
separate +1284 cut makes both coverage treatments quiet at the
second store. The fixed wait keeps the [1342, 1345] and [1286, 1289]
Count openings for both Count halves. The existing score bands
are +7…+17 and −2…+3, respectively. The packet retains +1280
at the separate placement for diagnosis.

The warm run passes the two compact VAA1 controls, the legacy
1,032-visit and 680-visit sweeps, and #810 parameter 1. The
near opaque contrast is +9 and +11 Count, with the difference
confined to the third store. The separate coverage contrast is
0 and +1 Count. #960–963 return their expected observation rows,
and #964–965 pass their timing checks.

The pinned reference lock SHA-256 is
`502fc9bbd73215bd076d290c8ebfc98d72d2aff5c03e1a1a3cc919456731c160`.
Both pinned emulators complete all 896 visits on the scoped ROM
and fail its timing checks. Mupen reports 36 CPU clocks in every
mode, including the closed control. At +526 Ares gives AA2
84–87 clocks with matching phase, BANK and opening apertures.
Its closed control takes 44 clocks.

The selected ROM SHA-256 is
`70bbf20fbb9be90a4bc847e00b0226b70525b0d68d26e313badc7c42453e86b6`.
The scoped ROMs, raw packets, controls and rebuild record are under
that hash in `Accu64Validation/runs/`. The addressed handoff SHA-256 is
`a8362d9e7843a5ff739670d1da7d85a2af53fe3d9ff6c9710b3dd66c428787fd`.

## PDC1 independent PI completion cuts

#2683 parameters 7 and 8 passed all 1,008 visits per order on
independent NTSC direct SummerCart64 boots. Parameter 9 passed all
672 visits with refresh paused in both orders. The sample opened at
each requested CPU clock from 4,630 through 4,641. NOP and MI_VERSION
gave a last-clear and first-set Cause pair of 4,632 and 4,633 at every
opening. [Fixture and decoder](../memory.md#pdc1-independent-pi-completion-cuts)

PI_STATUS and VI_CURRENT gave the same signed CPU and Cause timing
at every opening. Read cost is relative to parked reads at the same
bus phase. Cause timing is relative to the NOP pair, in CPU clocks
from the WR_LEN opening.

| Read opening (CPU clocks) | Extra read cost | Cause shift | Effect |
| --- | ---: | ---: | --- |
| 2,328–2,329, 2,343–2,348 | 0 | 0 | Neither |
| 2,330 | 0 | +2 | Completion only |
| 2,331–2,332 | 0 | +3 | Completion only |
| 2,333 | 0 | +5 | Completion only |
| 2,334–2,335, 2,340–2,341 | +3 | 0 | Read only |
| 2,336 | +3 | +2 | Both |
| 2,337–2,338 | +3 | +3 | Both |
| 2,339 | +5 | 0 | Read only |
| 2,342 | +2 | 0 | Read only |

The Cause shift reflects the guest-visible completion interrupt at
the fixed sample deadline. The selected refresh-paused openings
reproduced every corresponding stock result. The WR_LEN and read PCs
were `0x801ea17c` and `0x801ea424`, and the independent Cause sample
PC was `0x801ea670`. The guest checked phase zero, the matched RI
aperture, the independent Cause state at every cut, and all data and
terminal cursors. Ordinary-refresh cold launch ages were 575–592
Count across their RI brackets. The paused controls opened at
4,158–4,232 Count and resumed refresh after the held worker returned.

The warm replay passed the reciprocal and paused scopes and the
existing PDS1 Default, PDS1 parameter 1 and PDS2 parameter 4 controls.
The tested base ROM SHA-256 was
`ec8b24906b609895bd20bef5cb73563c272d9818cc55fdb6176279bdc12bc112`.
Raw captures, calibration scouts, exact ROMs and checksums are under
`Accu64Validation/runs/pi-reciprocal-command-cut-ec8b24906b60/`.

## PDC1 register destinations during PI drain

Two independent NTSC direct SummerCart64 cold boots of #2683 parameters
`A` and `B` each pass 1,014 visits, with 936 active and 78 PI-idle
visits per order. The calibrated offer, read and independent Cause PCs
remain `0x801ea17c`, `0x801ea424` and `0x801ea670`. All requested
read and Cause openings are realized. The offer brackets lie at
575–592 Count from the rising RI BANK reference, with RI still enabled.
The cartridge source, destination and same-page prime are
`0x10100000`, `0x480000` and `0x4807f0`. Both packets retain the
three parked PI_STATUS calibration visits and the raw launch stamps.

PI_STATUS, stopped VI_CURRENT, halted SP_STATUS and parked DPC_CLOCK
share the same 25/26/25-clock idle response by phase. They also agree
at all thirteen active read openings on the paired CPU stall and the
independent Cause shift. The NOP and MI_VERSION arms have zero signed
contrast and first see Cause pending at 4,633 CPU clocks. Three of the
measured apertures illustrate the distinct outcomes.

| Opening from WR_LEN | Extra CPU clocks | Last clear / first pending Cause | Shift from NOP |
| --- | ---: | ---: | ---: |
| 2,333 | 0 | 4,637 / 4,638 | +5 |
| 2,336 | +3 | 4,634 / 4,635 | +2 |
| 2,339 | +5 | 4,632 / 4,633 | 0 |

The remaining openings reproduce the corresponding
[original PDC1 timing](#pdc1-independent-pi-completion-cuts). The data
establish equal CPU and PI completion effects for these destinations
in this workload. The internal occupancy and grant boundaries remain
unresolved. The DPC clock advances while the command cursor is parked,
so its raw sample is retained and the guest checks the counter width
and the parked device state.

The cold Default-selected packet passes the 44 original PDS1 rows and
72 appended PDC1 rows in 71.372 ms of guest time. The warm USB preflight
passes in 102.061 ms through test end. A separate warm replay passes the
reciprocal sweep and completes Default immediately afterward in
96.298 ms through test end. The compact openings cover no effect, a
completion-only shift, a joint shift and a read-only shift. Idle replies
are graded independently. The PDS1 full, PDS2 length, original forward
PDC1 and refresh-paused PDC1 holdouts pass.

The tested source is `815613953a1c39abbb5289140b093776eca4c63b`.
The parameter-A ROM SHA-256 is
`bfa5536e8c3e0c906fdc7ed1ef4dc9c510a955eac3f2686e2f9db7f96a553386`,
and the parameter-B ROM SHA-256 is
`e865efd8d7d516922d29827932fe601a2792c4e2043d2c223a6378b6ddba4cb7`.
The [fixture and decoders](../memory.md#pdc1-register-destinations-during-pi-drain)
are backed by exact ROMs, hardware packets and the addressed request
in `Accu64Validation/runs` under the parameter-A digest.

## PRW1 idle cartridge ROM data loads

The two direct NTSC SummerCart64 Expansion Pak boots pass all 72
[#2509 visits](../memory.md#prw1-idle-cartridge-rom-data-loads) each.
Parameter 0 starts forward and parameter 1 starts in reverse. The inherited
LAT/PWD/PGS/RLS tuples are `40/12/07/03` and `ff/ff/00/03` in hexadecimal.
The first and second load PCs are `0x801ea138` and
`0x801ea13c`. Returned words at offsets 4, 8 and 0x204
are `00000000`, `80000400` and `00000000` on both boots and in the
exact ROM. The PI status and MI.PI stay clear.

The immediate dependent read adds 107…108 Count above its
same-phase sham. Delaying the use changes the result by -1…0 Count.
The after-status arm changes it by 0 Count. The PI_STATUS read
itself takes 11…12 Count, with its close 29…32 Count
before the ROM opening. The late stamp is three Count after the early
stamp in all visits. CPW1's independent cartridge instruction issue
slope is 108 Count per added opcode.
[CPW1 qualification](timing-state.md#cpw1-posting-from-cartridge-opcode-fetches)

The final new-page minus same-page contrasts are 0…1 Count. One
provisional cold visit with the same sampler measured +2 Count in the
new-page arm at phase 1. It returned 217 Count to the early stamp
versus 215 for its same-page peer. The reciprocal boot had no
difference at that phase, with the same recorded RI endpoint values.
The raw packets retain this visit. The new-page timing stays
observational with all data guards active.

Signed Count above sham at the early and late cuts.

| Arm | Cold A early / late | Cold B early / late | Ares early / late | Mupen early / late |
|---|---|---|---|---|
| immediate | 107…108 / 107…108 | 107…108 / 107…108 | 135 / 135 | 5 / 5 |
| delayed | 106…107 / 106…107 | 106…107 / 106…107 | 135 / 135 | 5 / 5 |
| same-page | 213…214 / 213…214 | 213…214 / 213…214 | 270 / 270 | 10 / 10 |
| next-page | 213…214 / 213…214 | 213…214 / 213…214 | 270 / 270 | 10 / 10 |
| after-status | 107…108 / 107…108 | 107…108 / 107…108 | 135 / 135 | 5 / 5 |

The archived engines complete every visit with exact data.
Ares uses PGS `07`. Mupen reads back `37` with its original boot behavior. Their builds are pinned by lock
`8f17f4f4f078ed19674e6da25f701eaba20d724f7bb17b50d9dffcd577214e58`.
The native measurements use the forward-first qualified ROM.

The Default row takes 57.569 ms from USB dispatch to completion,
against the 200 ms budget. On the same boot the full six-phase
CPW1 passes all 288 visits between two passing PRW1 runs.
The host suite ran 194 checks with 10 optional skips.

| Capture | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward-first | `792b5b0030205069cab43f7aa55e7a4d73470e07aa3d48428bcf38cd62173849` | `77261256a3bdab57eaec4eed4d72e77a71767f7dcf42c2e5b44aa77b77aab66b` |
| Reverse-first | `729198d347ae2c9fbd13582e6f08c6b62c6f024d532d1db544d870e222452fe8` | `fd8b49c49db0d24e661d687c746248e0be912a006b2be6295fc20a44d74cd749` |
| Compact and CPW1 | `282bee8d3a11084ea3405a280d4793cc3fd68221a9f98ec0869dfd567cf928a0` | See controls receipt |

The qualified code revision is `3e89ee8f3093925c9f882f69d860cd744133d4af`. The addressed handoff
SHA-256 is `a0b0e8f4c279f9c9e2b97f0e46b811a0befadff8453f30de5be53b331cc6cd28`.
The cartridges, raw packets and signed phase joins are retained under
`Accu64Validation/runs/792b5b0030205069cab43f7aa55e7a4d73470e07aa3d48428bcf38cd62173849`.

### Refresh-aligned landing fixture

The first integrated cold Default and same-boot warm ALL both measured
111 Count in the forward after-status arm at phase 5 against the
108–109 Count band. The same-boot reciprocal arm had the same
12-Count PI_STATUS read and 31-Count gap to the ROM opening and measured
109 Count. The phase and data guards passed in both orders.

A 360-visit scout bracketed rising RI BANK before each access. With the
same load and stamp PCs, the immediate phase-5 arm reached 111 Count
when it opened 2,965 Count after the sampled upper edge. The same-page
phase-1 arm reached 216 Count at +2,966. The quiet controls opened about
420–436 Count after the upper stamp and met the original bands. The
repair uses a common 384-Count lead before the timing setup and retains
the original scoring bands. The BANK bracket and CPU phase are checked
on every scored visit.

## PST1 Domain 1 word access from cached and SP IMEM

Two direct cold NTSC Expansion Pak boots with SummerCart64 firmware
2.20.2 passed all 432 visits in reciprocal order. Both restored the
saved PI configuration and IMEM words exactly.

The same fixed-width load and dependent consumer run from warm
cached RDRAM and halted SP IMEM. The table gives the loaded visit
minus its same-site, same-phase NOP in CPU clocks. Refresh stays
enabled. Each pair shares the guarded DPC phase and intersecting
RI BANK opening intervals with VI stopped, SP halted and all DMA
idle. Raw Count taps bracket the body and keep the entry and return
visible independently of the exact enclosing cycle count.
[Fixture and decoder](../memory.md#pst1-domain-1-word-reads-from-rdram-and-halted-sp-imem)

| Domain 1 LAT/PWD/PGS/RLS (hex) | Cached added clocks | Halted IMEM added clocks |
| --- | ---: | ---: |
| `40/12/7/3` | 214–215 | 213 |
| `41/12/7/3` | 215–216 | 216 |
| `40/13/7/3` | 217–218 | 216 |
| `ff/12/7/3` | 500–501 | 501 |
| `40/ff/7/3` | 925–926 | 924 |
| `ff/ff/7/3` | 1,211–1,212 | 1,212 |
| `ff/ff/f/3` | 1,211–1,212 | 1,212 |

Holding the phase fixed, adding one PWD tick adds three CPU clocks
at both sites. Adding one LAT tick adds one or two clocks from
cached RDRAM and three from halted IMEM. PGS 7 and 15 give the
same timing at the slow setting for this aligned word. The RLS
rewrite adds 4–6 clocks to the cached stock load-minus-NOP contrast,
5–6 to the cached slow contrast, and three to both IMEM contrasts.
The IMEM NOP visit itself takes three more clocks with the RLS
rewrite. The cached NOP takes ten clocks in either treatment.
The extra time at the slow tuple remains visible through the CPU
consumer at either code site.

Selected ares and Mupen give 270 and 10 added CPU clocks,
respectively, for the drained slow tuple at both sites. All data,
PI readbacks and IMEM restoration checks pass on both engines.
Their packets retain the inactive SC64 qualification flag and
the independent sham timing verdict.

Exact ROMs and raw captures are in
`Accu64Validation/runs/pi-slow-tuple-sp-word-7fbce264efcc-scoped/`.

## PDR1 PI timing-register release

#2509 selectors 4 and 5 each passed 1,350 visits on independent
direct NTSC Expansion Pak boots with SummerCart64 firmware 2.20.2.
The exact enclosing clocks and internal taps matched both scouts
cell for cell. The DPC-referenced openings fell 418–437 Count
after the rising RI BANK bracket. The final cached tap was at
most 1,543 Count after its early endpoint. Both domains' timing
words and the overwritten IMEM image restored exactly.
[Fixture and decoder](../memory.md#pdr1-pi-timing-register-rewrite-before-an-idle-word-read)

| Independent slots | Cached stock | Cached LAT +1 or slow | IMEM stock | IMEM LAT +1 or slow |
| ---: | ---: | ---: | ---: | ---: |
| 0 | +4, +6 | +5, +6 | +3 | +3 |
| 1 | +4, +5 | +4, +5 | +3 | 0 |
| 2 | +3, +4 | +3, +5 | 0 | 0 |
| 3 | +1, +3 | +2, +3 | | |
| 4 | +1, +2 | +1, +2 | | |
| 5 | 0, +1 | 0, +2 | | |
| 6, 8, 12 | 0 | 0 | | |

Each value is the rewrite's effect on load-minus-sham, in CPU
clocks. Domain 1 and Domain 2 RLS gave the same timing in every
phase and tuple. The cached shams all took 36 clocks. The long
IMEM shams added three clocks for the write at each gap. In the
IMEM return-only control, both write targets and the no-write
arm took 362, 361 and 363 clocks at respective phase residues.
The internal taps place the long-body excess before the
post-consumer triplet. These controls support a shared release
interval and measure how much of it is visible from each issuer.

The PST1 archive at the request's two native revisions reproduces
all 168 drained absolute times. Its ares posted cached loads
remain +2 clocks in two stock phases and +1 in two slow phases.
The Mupen posted slow IMEM loads remain −3 clocks in all six
phases. The exact native receipts establish the existing PST1
discrepancy. The new PDR1 evidence comes from original hardware.

Both PST1 holdouts matched all 216 archived timing and value
tuples per selector. The reciprocal PRW1 scope and compact
Default each retained all 72 archived value checks and passed
their timing grades. Compact Default reached test end in
68.862 ms over USB.

The addressed request SHA-256 is
`44840b91676c6585afa95176f3fa94e0b2ec1b881e523e9cbd46aaa116b004a3`.
The scope ROMs, raw packets and signed per-phase comparisons are in
`Accu64Validation/runs/pi-domain-write-release-44840b91676c-scoped/`.

### PDR1 PI write-to-IMEM fetch horizon

On independent direct NTSC SC64 boots, #2509 selectors 6 and 7
passed all 504 visits apiece. Both orders used all six DPC phases.
Their RI BANK opening brackets fell within 418–437 Count of the
rising edge. The last close stamp was at most 933 Count after the
earliest BANK endpoint. The dependent drain read returned RLS 3
in every visit. Both timing domains and the original IMEM bytes
restored exactly.

The table gives rewrite-minus-sham in CPU clocks. The enclosing
interval carries the dependent RLS readback, while the first post
tap and the pre-read tap bracket the earlier fetch behavior.

| Path | Gap 0 first post | Gap 0 enclosing | Gap 1 first post | Gap 1 enclosing |
| --- | ---: | ---: | ---: | ---: |
| Cached target, delay-slot tap | 0 | 0 | +4 | +5 |
| Cached target, first-target tap | 0 | +1 | +4 | +4 |
| Redirect within IMEM, either tap | +3 | +3 | +3 | +3 |
| Straight through IMEM, later tap | +3 | +3 | +3 | +3 |
| Straight through IMEM, immediate tap | +4 | +3 | +3 | +3 |

All paths add three clocks at gaps 2, 3, 4, 6 and 8. At
gap zero both cached paths have zero contrast through the
pre-read tap. The cached target-first path picks up its one
clock in the readback bracket. At gap one the cached
delay-slot path similarly adds a clock during readback.
The immediate straight-through tap sees four clocks at gap
zero, with three remaining at the pre-read cut. The early
contrast follows the path out of IMEM with either MFC0
placement. The cached-return cuts leave the individual
JR and delay-slot fetch contributions unresolved.

The final grade checks both the enclosing clocks and six
internal Count stamps at each realized phase. Independent
register-only scouts reproduced the zero gap-zero cached
contrast before the readback was added. The separate
Domain 2 rewrite and cartridge transfer remain covered by
the original selectors 4 and 5.

The exact ROMs, decoded phase records, calibration packets,
native comparisons and validation receipts are in
`Accu64Validation/runs/pi-write-fetch-horizon-b14dc17def64-scoped/`.
[Fixture and decoder](../memory.md#pdr1-pi-write-to-imem-fetch-horizon)

### PDR1 PI timing-register return and immediate use

Selectors 8 and 9 each passed 432 visits on independent direct
NTSC SC64 boots. All six DPC-relative openings were present.
The RI BANK opening brackets spanned 418–437 Count from the
rising edge, and the last close was within 991 Count of its
earliest BANK endpoint. All saved timing registers stayed
unchanged and the overwritten IMEM words restored exactly.

The table gives LW minus its own NOP control in CPU clocks
for phase residues 0, 1 and 2. Phases 3–5 repeat the timing.
DOM1_RLS, DOM1_LAT and the DOM2_RLS holdout agree throughout.

| CPU execution site | Immediate independent XOR | Immediate dependent XOR | Dependent XOR after one slot |
| --- | --- | --- | --- |
| Warm cached RDRAM | 21, 22, 21 | 22, 23, 22 | 21, 22, 21 |
| Straight SP IMEM | 21, 21, 21 | 21, 21, 21 | 21, 21, 21 |

The cached NOP bodies take 39 enclosing CPU clocks. The
straight IMEM controls take 1082, 1081 and 1083 clocks at
residues 0, 1 and 2. Moving the pre-read MFC0 three slots
earlier shifts that sample by three CPU clocks in cached code
or 90 from IMEM. All other cuts retain their timing. The
one-clock immediate-use effect in cached code disappears
with one intervening instruction. Both IMEM tap placements
give zero dependent-minus-independent contrast.

On the exact scored forward ROM, both selected native engines
complete every visit and reproduce cached DOM1_LAT. Ares
charges 20 clocks for both RLS registers and for all three
IMEM registers. Mupen charges 10 for cached RLS and for the
near-tap IMEM visits, and 12 for the early-tap IMEM visits.
Both show zero immediate-use interaction on their cached RLS
arms. The archive retains the pinned engines, the earlier
PDR1 native trials, and the signed contrasts for every phase.

The final ROMs and raw captures are in
`Accu64Validation/runs/pi-rls-consumer-0ae52bd2f299-scoped/`.
[Fixture and decoder](../memory.md#pdr1-pi-timing-register-return-and-immediate-use)

## DCF1 phase cuts in the 512-line sweep

The [#2415 DCF1 scopes](../memory.md#phase-cuts-in-the-first-512-line-sweep)
run the original store loop at `0x801d016c`. The VI compare at CURRENT 192
is observed with a six-CPU-clock Cause aperture. The worker aligns the poll
with the shared DPC origin and verifies the actual opening and closing Count
halves. The paired windows keep the same store slots, target and victim,
scanout origin and pitch, and enabled refresh. The independent BANK samples
record direction and the uncertainty of the prior edge.

The +48-clock start preserves the original +24-Count setting. The full
sweep starts at +44 through +192 CPU clocks, with one-clock steps around
the initial two-line transition. The two- and eight-line cuts reach the
same quiet service floor in both horizontal windows on the late flank.
Both densities show a phase-dependent quiet duration with a three-clock
dense suffix. By sixteen lines the visible arm incurs a scanout-dependent
cost. The first affected interval is inside the separately launched
8-to-16-line prefix, with the exact first internal VI request still
unresolved by the CPU aperture.

At +164 the provisional reciprocal captures agreed on the sparse
short-service response and differed on the dense response. The short
and long dense responses appeared with the same DPC phase and
Count half. The ROM grades both flanks against separate service bands.
The +164 aperture and the late 32/512-line service movement retain the
individual sparse and dense measurements.

A provisional exact 48-clock early visible flank rejected one valid
+152 sparse visit at 49 clocks. Its closest controls used the same
DPC phase, Count halves and VI-relative opening aperture. The
forward control also had matching RI endpoint words and overlapping
BANK brackets relative to issue. The first discrepancy was at
the closing Count triplet. The final early flank propagates the
six-clock Cause aperture around the 48-clock reference. The closed
16-line duration is checked exactly.

Both final SummerCart64 direct boots on NTSC hardware with an
Expansion Pak passed all 960 visits. The 30 openings cover all six
DPC phases and both CPU Count halves. The independently sampled
BANK edge brackets were 64–67 Count wide. The shorter Cause
aperture bounds the VI-relative start. The BANK samples leave its
relationship to individual RDRAM grants unresolved.

For openings through +120, the visible-minus-closed contrasts
below pool both densities and directions. The end beam was
sampled after the issue loop and SYNC.

| Prefix (cache lines) | Visible minus closed (CPU clocks) | Closed end beam | Visible end beam |
| ---: | ---: | ---: | ---: |
| 2 | −6…+6 | 192 | 192 |
| 8 | −6…+5 | 192 | 192 |
| 16 | +73…+84 | 192 | 192 |
| 32 | +283…+293 | 192 | 192 |
| 496 | +4,884…+4,896 | 202 | 204 |
| 504 | +4,867…+4,878 | 204 | 204 |
| 508 | +4,902…+4,914 | 204 | 204 |
| 512 | +5,028…+5,039 | 204 | 206 |

At the original +48 setting, the visible 512-line dense-minus-sparse
contrast was +6 and +8 CPU clocks, with +6 in both closed runs.
At +164 the final forward sixteen-line visible pair recorded
+130 and +48 clocks of scanout cost for sparse and dense. The
reverse pair recorded +48 for both. Before that aperture the
+152, +156 and +160 pairs used the earlier service. At +168,
+172 and +176 both used the later service. An earlier forward
boot at +164 had the later response in the dense visit instead.

At 32 lines the final +164 pair had −65 CPU clocks of
visible dense-minus-sparse on both boots. At 512 lines the same
launch had +6 and +71. The +168 visible-minus-closed cost reached
5,101–5,106 CPU clocks. By +172 the closed path also changed
between visits. The 508 and 512 closes show where the last visible
beam transition entered the measured train. These observations
retain the four coupled measurements in each opening aperture.

The archived Mupen reference runner stopped before publishing a
DCF1 mailbox. That replay supplies no timing result for this scope.

The scored forward and reverse scope ROM SHA-256 hashes are
`7fafeb1e75d1f3d2081465bdb54988fff3673c4fe971d812fadd72657c6fc11d`
and `cd6f24b6e40b93228c49a54ff1e1953decab3df48cdfb35d69f1f8203c450e4d`.
The addressed request SHA-256 is
`a1c2d19280f6f675ff894ad74f8ac77c0eb1187e2d7c5cfa5aea653e5bdfd0f1`.
The original-console receipts, raw packets and seed are in
`Accu64Validation/runs/dense-512-phase-cuts-a1c2d19280f6-scoped/`.

The unselected #2415 Default row passed in 282.610 ms from USB
dispatch to the test-end marker. The #2415 legacy parameters 0,
1 and 2 passed 16 DWS1, 80 DWS1 and 504 DWT1 visits. The host
suite ran 466 tests with zero failures and 42 skips.

## DWT1 first and second dirty allocation

[DWT1](../memory.md#first-and-second-dirty-allocation-near-a-vi-fetch-window)
uses #2415 profiles 2 and 3. Each direct-SummerCart64 cold boot
passed all 504 visits and supplied 210 comparisons whose sampled
opening brackets intersected. Both openings and closes retain
their Count halves. The two store PCs are `0x801d016c` and
`0x801d017c`. The measured opening bounds across the sweep
span +2562…+2634 Count after VI_CURRENT reaches 192.

The table gives visible minus closed in CPU clocks at two pairs of
relative NOP offsets. The increment from one to two lines subtracts
the independently measured first-line prefix under the same window
and density. Each band includes both boots, visit orders and both
slot densities.

| Relative NOP offsets | First line | Increment from one to two lines |
| --- | ---: | ---: |
| 0 and 4, plus one clock in reverse order | −1…0 | −1…+1 |
| 32 and 36, plus one clock in reverse order | −1…+1 | +30…+36 |

The shift is present in the second-line interval while the first
close stays flat at these offsets. Around the transition, adjacent
settings can fall on different sides across visits. A VI_CURRENT
edge bracket spans 29–32 Count, so the relative NOP walk constrains
the transition without resolving an absolute grant cutoff.
Over the complete sweep the first-line contrast is −1…+25 and the
second-line increment is −10…+39 CPU clocks. The signed ten-line
contrast is +32…+74 CPU clocks. The post-SYNC beam sample reaches
194 in 52 and 54 of 84 visible ten-line visits. The closed
ten-line visits and both shorter prefixes sample 192.

The pinned unified ares parent with SI trials off completes all 504
functional visits on the exact profile-2 ROM. Its ten-line visible
contrast is +73…+184 clocks. The coexistence of a second-line
penalty and a much larger ten-line residual is measurable in the
clean-room scope. The archived instrumented ares handoff reports a
second request waiting for VI and subsequent refresh release in its
1,024-line trace. Individual grant owners and their absolute timing
remain open on hardware.

The unchanged DWS1 full profile passes all 80 visits. Default
passes all 16 visits with 235.066 ms of USB dispatch-to-end time.
The compact raw Count span from the first issue opening to the last
ordered victim read is 117.953 ms, matching the prior late-anchor
runs at the same precision. The host suite ran 194 checks with ten
optional skips.

The profile-2 ROM SHA-256 is
`c4e41a5d96333713322ed3fe192488f530080dd89de9bda4096f07dedf4f2a34`.
Profile 3 uses
`eabe2d813fc220cf48164156fe496e0235c3cc28f6ed24887cf2c4e5d3309d00`.
The two raw packets are
`2701998fc50dc712702aa55d9bf61bb8205ac033cd152ab9692baea31227f373`
and `90ede36226729f2070232106102e242dbac0c1b958c5813e2dffb4abc6e50db7`.
The addressed request SHA-256 is
`cb4767ebdfce508d21892a63f674678c46d6ef45c970d3f0e3f7216bc85c6589`.
The ROMs, signed phase comparisons, raw packets, and pinned ares
receipt are in
`Accu64Validation/runs/c4e41a5d96333713322ed3fe192488f530080dd89de9bda4096f07dedf4f2a34/`.

## DTX1 horizontal window translation

[DTX1](../memory.md#translate-the-horizontal-fetch-window-before-the-next-line)
compares the DWT1 window with both horizontal endpoints shifted 32
dots earlier and the launch shifted 123 Count earlier. The two
direct-SummerCart64 cold boots of #2415 parameter 4 each passed all
336 visits. Compact Default #2522 passed in
170.662 ms from USB dispatch to test
end. Legacy #2415 parameter 1 passed 80 DWS1 visits and parameter 2
passed 504 DWT1 visits.

These are the visible-minus-closed costs in CPU clocks for the
ten-allocation close. Each boot contributes 28 contrasts at each
window position. The beam sample follows SYNC.

| Engine and ROM | Original window | Translated window | Original beam 194 | Translated beam 194 |
| --- | ---: | ---: | ---: | ---: |
| Original N64, two cold boots | 32–73 | 31–75 | 34 | 0 |
| Ares, scored ROM | 73–182 | 71–116 | 21 | 0 |
| Mupen64Plus, scored ROM | 48–81 | 44–81 | 20 | 0 |
| Mupen64Plus, scout ROM | 43–199 | 52–83 | 20 | 0 |

At offsets 32–37 the original console's first allocation contributes
-1–1 clocks across both positions. The separate second
close adds 27–36 clocks of visible excess in the original
window and 24–39 after translation. At offsets 76–81 the
ten-allocation excess is 37–46 before translation
and 31–46 after it. The post-SYNC beam shows that
the translated closes precede the next line. VI contention persists
in that interval.

Both source-pinned emulators reproduced their archived DWT1 raw
packets byte for byte. Mupen64Plus also reproduced the scout's four
large late outliers byte for byte. The translated scout arms lacked
those outliers. The scored ROM's unshifted Mupen64Plus arms did
reach beam 194 with smaller timing costs, so the outliers also depend
on the launch schedule. Ares still shows an elevated pre-transition
cost after translation. The line brackets and RI BANK snapshots
constrain the timing of these effects. Individual grants remain
unresolved.

The qualified ROM SHA-256 is
`3aa85c927e0ea4c3b38d5142ca9c96902ce9cc994035bdf09f603e0dd882ea1d`.
The scoped request SHA-256 is
`f52633dc1d5ff546014acfb26c0468ed6fcc7ca3fdffd438f918f179bbf4ab1e`.
The ROMs, raw packets, decoder output and native build pins are
retained under
`Accu64Validation/runs/3aa85c927e0ea4c3b38d5142ca9c96902ce9cc994035bdf09f603e0dd882ea1d/`.

## DVT1 first passing vertical line

[DVT1](../memory.md#first-passing-vertical-line) shifts the natural
start of a passing VI window through half-lines 196, 198 and 200
during the same dense dirty stream. Separate original-console cold
boots passed all 420 visits each for #2455 profiles 2 and 3. The visits
cover both orderings and both launch ages. The original DSV1 #2455
profile 1 passed all 140 visits. Compact Default #2527 passed in
180.156 ms from USB dispatch to test end on the unselected ROM.

The table gives transition-minus-empty issue time in CP0 Count.
Both arms close on the indicated half-line. Each original-console
range covers 24 matched cuts and each emulator range covers 12.

| Engine | Programmed start line | Following line |
| --- | ---: | ---: |
| Original NTSC N64 | −6 to +7 | +19 to +33 |
| Ares `f029fd5f` | +7 to +33 | +27 to +44 |
| Mupen64Plus `05e3be66` | +16 to +29 | +32 to +42 |

On original hardware the selected issue closes were 1,611–2,389
Count after the surveyed start edge and 659–1,874 Count after the
surveyed following edge. The full prefix sweep includes smaller
differences near the start of the following line. The selected cuts
show the first reproducible excess within that line, with a paired
increase of 15–32 Count from the start-line cut. For those cuts the
transition changes the final drain-to-SYNC interval by zero Count.
At 1,024 allocations the transition still adds 165–241 Count across
both ages and all three starts.

Both emulators completed all visits and passed the phase and data
guards. The exact ROM reported start-line overruns of +33 Count on
Ares and +29 on Mupen64Plus against the upper bound of +12. Each
runtime reproduced its archived DSV1 control packet byte for byte.
That control had a slightly slower early passing 512→1,024 slope
in both emulators, while the separate SM64 92 KiB clear was 120–123
Count earlier. The first-line measurements apply to the DVT1 stream.

The profile-2 ROM SHA-256 is
`f723ec912ad338e12425c8f13cf36f3f80b6540f597ebdde936f9306c5fba8d1`.
The profile-3 ROM SHA-256 is
`6366fd0992db730a7639770610ddd36eaaed3914ce54a11ed45dcb787dee2a19`.
The addressed request SHA-256 is
`9e5011ae7e27b34ff8a70fafa4f99f82c09ebfed0ca63a7324e0b7af23f98e85`.
The ROMs, raw packets, cut comparisons, legacy and compact receipts,
and native source pins are retained under
`Accu64Validation/runs/f723ec912ad338e12425c8f13cf36f3f80b6540f597ebdde936f9306c5fba8d1/`.

### DVT1 odd V_START crossover

Two independent NTSC SummerCart64 direct cold boots each passed all
160 visits at both launch ages and both visit orders. Profiles 4 and 5
start with opposite orders. The code starts at `0x801d0000` with the
first allocating SW at `0x801d029c`. The VI origin remains `0x418000`,
the target `0x406000`, and the victim `0x402000`. All paired openings
matched. The original DVT1 even profiles passed 420 visits each and
DSV1 profile 1 passed 140. The revised #2527 Default scope passed all
seven visits and took 196.398 ms from USB dispatch to test end.
It measures the representative interior 198 cut. The host suite ran
194 checks with ten optional skips.

The table gives issue time relative to the matching empty window in
CP0 Count on both boots.

| Measured cut | V_START 196 | V_START 197 | V_START 198 |
| --- | ---: | ---: | ---: |
| Before CURRENT 198 | −3…+6 | −3…+5 | −4…+7 |
| First CURRENT 198 sample | 0…+5 | −1…+3 | −1…+4 |
| Early charged cut on CURRENT 198 | +25…+32 | +23…+35 | −4…+7 |
| Interior CURRENT 198 | +23…+31 | +23…+30 | −4…+3 |
| Interior CURRENT 200 | +46…+54 | +43…+52 | +20…+25 |

The first 198 close overlaps the separately surveyed VI edge. At the
early charged cut, 197 closes 227–396 Count after that surveyed edge.
At the interior 198 cut, the paired 197-minus-196 difference is
−6…+4, while 197-minus-198 is +25…+31. The first excess for 197
therefore appears on the same line as for 196. The drain-to-SYNC
contrast is zero at all selected cuts, and the complete close-to-SYNC
contrast stays within one Count. The exact VI setup instant within the
scanline remains open.

Both pinned native stacks pass the data and opening checks on the
same ROM and fail the timing verdict. At the interior 198 cut,
197-minus-198 is −3…+6 on Ares `f029fd5f` and zero on Mupen64Plus
`05e3be66`, with the pinned paraLLEl-RSP and Angrylion plugins.

The profile-4 ROM SHA-256 is
`43f8c78ecf393481ea1b2dbbff450fa4915c10bf79e78528644c65ede412f4b0`.
The profile-5 ROM SHA-256 is
`7332d6df016e656c68152fe3fdae65ac1e5d721b9dadbe2a6175b9389d6e4bec`.
The raw console packet hashes are
`0f33148ac05067f30f6237556a046ff03009894227dbf936e65eec4a03f0594f`
and `570f099ff6ae0baa8ee2561cc5b196b6c697363c4181b28e7491ab1416f90505`.
The addressed request SHA-256 is
`4b684ab93e5ae349b3e4d11c4b3923914320fffd589f892390200ef06c173e11`.
The ROMs, raw packets, cut comparisons and native source pins are
retained under
`Accu64Validation/runs/43f8c78ecf393481ea1b2dbbff450fa4915c10bf79e78528644c65ede412f4b0/`.

### DVT1 terminal spacing at CURRENT 198

Two reciprocal cold NTSC SummerCart64 boots passed all 136 visits
each with [profiles `0a` and `0b`](../memory.md#register-only-spacing-before-the-last-allocation).
The complete pairs retain the SW PC `0x801d029c` and the original
dirty target and victim. Both Count halves passed the guarded DPC
phase check. All 68 corresponding ordinary and stamped pairs per
boot overlap in opening age across the two boots. In 20 of those
cross-boot comparisons the observed prelaunch BANK words also match.

The table shows the last SW bracket length in CP0 Count.

| Allocations and programmed gap | Original N64 | ares `a93847b4` | Mupen `5c37f3e0` |
| --- | ---: | ---: | ---: |
| 248, 0 | 30–31 | 31–32 | 31 |
| 248, 32 | 25 | 24–25 | 24 |
| 249, 32 | 24–25 | 24–50 | 24–25 |
| 250, 0 | 30–31 | 65–69 | 31 |
| 250, 16 | 24–25 | 49–54 | 25–68 |
| 250, 32 | 25–65 | 33–53 | 52–53 |
| 251, 0 | 66–69 | 28–29 | 65–67 |
| 251, 32 | 34–37 | 24–25 | 33–35 |

At 248, +32 moves the ordinary close by +24…+29 Count and reduces
the SW bracket by 5–6 Count, with both visits closing before
CURRENT 198. At 251 it moves the SW opening by +29…+33 and
reduces its width by 30–35 Count, while the ordinary close moves
by −2…+6. The programmed delay fits inside the long hold at 251.

At 250 and +32 Count, six stamped visits measure 64–65 Count
while their ordinary counterparts close approximately 40 Count
earlier. In the other two pairs the stamped read is 25 Count and
the ordinary close is 43 Count later. The launch brackets overlap
and the terminal bracket is from an independent visit. Those
outcomes stay observational. The separately polled refresh BANK
transition near 198 appears at +8901…+8965 Count relative to
CURRENT 192. The adjacent-store timing and BANK brackets still
leave the individual refresh and victim grants unresolved.

Both exact Mupen ROMs pass. Ares fails the stable 251 zero-gap
bracket on both orderings. Its first long bracket can move back
to 249 at +32. This distinguishes the measured sensitivity to
added spacing while leaving the effect of correcting ares's
common prefix cost unresolved.

Default #2455 passed at 186.105 ms from USB RUN to test end.
The warm repeat and unmodified profiles 6, 8 and 9 passed.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| `0a` | `4b9fa9e2b854b5ed287e1ffc634a8e593420227e2ae61c08ac8733156414cf86` | `896e42a50980db9359709c4434933e8077c556f470d04c0cdc1ea0ac9461204e` |
| `0b` | `1ec7a6b36ec65d22dfeea90ba65410b849ae55590626897dc940d4a61ea3c9cb` | `118bffe6055bb978038c6dc1ac2df18bed94d3b139615cd8f6d8026956b8ad4f` |

The addressed request SHA-256 is
`1fce101f2553d35673a7343aed459cdd9a72df81099b0604799f478df103f65a`.
The ROMs, packets, scoped and native receipts, and signed
comparisons are archived under
`Accu64Validation/runs/4b9fa9e2b854b5ed287e1ffc634a8e593420227e2ae61c08ac8733156414cf86/`.

## DSR1 paired terminal victim

Two independent direct NTSC SC64 boots of #2467/`0x0b` and
/`0x0c` passed all 1,008 visits each. The 46 strictly matched
interior pairs use the same prefix duration and realized cut
phase with intersecting offer brackets inside +0–66 CPU clocks.
Both victim states have a 57-clock quiet allocation tail and
an 81-clock quiet dwell tail.

| Capture | Interior pairs | Dirty-minus-clean signed tail | Common effective release |
| --- | ---: | ---: | ---: |
| Console forward | 28 | −18 to +16 | +51 to +93 |
| Console reverse | 18 | −10 to +10 | +51 to +93 |
| Pinned ares ard | 14 | −9 to +5 | +59 to +100 |
| Pinned Mupen mhalf | 16 | −7 to +13 | +59 to +100 |

Times are CPU clocks. Release intervals are the intersection of
the projected offer ages plus excess over the matched quiet
control. The console offer brackets are 43–65 clocks wide.
Matching offer time from the end of the first positive BANK
poll to within one CPU clock leaves 29 console pairs with signed
tails from −3 to +2 clocks. Every interior pair allows a common
release. The near-edge contrast remains observational.

The original #2467/`9` and /`0x0a` each passed all 1,680 visits.
The warm #2418 Default control and both cold-only admission
guards passed. The addressed request SHA-256 is
`4ab618f1cecad7088795ecc586d8a4d10c9f24b9d27bbd6bb9d3a905b2877209`.
The forward ROM, raw packets and model comparisons are under
`Accu64Validation/runs/paired-store-refresh-return-4ab618f1ceca/`.

## DSR1 late refresh plateau

Direct NTSC SC64 #2467/`0x0d` and /`0x0e` each completed
1,656 visits and passed the in-ROM timing checks. Both boots
used both BANK polarities, all six DPC-relative CPU opening
phases and reciprocal visit order. The quiet and before-SW
controls retained their exact timings.

| Capture | Phase-qualified floor samples | Excess in CPU clocks | Late plateau samples |
| --- | ---: | ---: | ---: |
| Console forward | 639 | 30–51 | 45 at 30 |
| Console reverse | 638 | 30–51 | 44 at 30 |
| Pinned ares ard | 609 | 19–57 | 19 samples, 19–33 |
| Pinned Mupen mhalf | 628 | 19–54 | 11 samples, 19–33 |

The late samples cover both BANK polarities and both store
endpoints on each console boot. Across the two full late
sweeps, 720 of 1,694 unchanged-prefix samples land at 30
clocks and none falls below it. Delayed prefixes add 51–81
clocks and are excluded from that comparison. The dwell
follows the allocating SW in both the original and the new
scope. The measured plateau survives this dwell and both
reference polarities. Its underlying row or queue mechanism
remains unresolved.

Both native replays used the exact forward ROM and completed
all visits. The ares guest lacked a qualifying late
rising-BANK dwell aperture. Mupen reported a 19-clock excess
against the 30-clock floor. The addressed request SHA-256 is
`3b2b61a79ecdd288991cb648515bbc79b12f192b3dde544cfa78c9c2f86b35fb`.
Exact ROMs, capture packets and native receipts are under
`Accu64Validation/runs/late-store-refresh-plateau-3b2b61a79ecd/`.

## DSR1 preceding-refill placement

Two direct NTSC SummerCart64 boots of #2467 selectors 17 and 18
passed all 1,728 visits each. Both BANK polarities and both visit
orders retain all six guarded DPC opening phases. The terminal
allocating SW stays at PC `0x801a630c` and physical `0x1b84f0`.

| Preceding store | Quiet prefix | Quiet terminal | Near-edge excess floor, zero gap | Near-edge excess floor, 24-clock gap |
| --- | ---: | ---: | ---: | ---: |
| Local refill at `0x1b84e0` | 748–750 | 57 | 30 | 6 |
| Other-region refill at `0x2384e0` | 755–757 | 57 | 30 | 6 |
| Resident store at `0x1b84e0` | 710–712 | 57 | 8 | 0 |

All intervals are CPU clocks, with the explicit gap removed
from terminal duration. The observed floors exclude delayed
prefixes and require the full realized terminal bracket to lie
within +0–106 clocks of BANK. In each polarity and on each boot,
the two refill placements reach their floor at overlapping
realized ages with the same DPC opening phase. The two
placements retain terminal residues 2 and 0 modulo three. The
equal quiet terminal cost holds at both residues. Delayed
prefixes reach an additional 81 clocks and remain in the packet.

The ROM checks each quiet prefix and terminal duration and
the realized cut-to-offer spacing. It grades the refill floor
only for an unchanged prefix with a qualified BANK bracket,
tracks coverage of both spacings on both polarities in both
orders, and checks the resident return in the later aperture.
The equal refill floors across physical regions and their
reduction with the resident store support a refill-dependent
hold across regions. The remaining terminal phase difference
and the alternate placement's device change bound that inference.

The pinned ares and Mupen releases both complete 1,728 visits
of the forward ROM and reproduce the exact quiet timings. Their
zero-gap minima are 19 and 19 clocks for the local refill and
12 and 20 for the other-region refill. Both also return to zero
in places where the 24-clock hardware floor is six. Both guest
rows report a timing miss.

The addressed request SHA-256 is
`8a1d261723bd2c75ca7b6391d2793172006a347a4d5788823eb5f17296036e40`.
The exact ROMs and receipts are under
`Accu64Validation/runs/refresh-penultimate-refill-bank-8a1d261723bd/`.
[Fixture and decoder](../refresh.md#preceding-refill-placement-with-a-fixed-terminal-store)

## DSR1 matched phase before the first eviction

Independent direct NTSC SummerCart64 boots of #2467/`0x15` and
/`0x16` passed all 1,728 visits per order. The three before cuts
within each group opened within four CPU clocks on the programmed
BANK grid. Bounding the cadence from each boot's independent RI
brackets gives a maximum planned-close spread below five CPU clocks.
The fixed SW and restart PCs are `0x801a630c` and `0x801a6700`.

Across 168 non-quiet groups per order, one forward group spans 81
CPU clocks of before-cut excess. The arm that waited opened at least
3.6 CPU clocks later than the two zero-wait arms after accounting
for the possible RI periods. The widest groups that stayed in one
wait state spanned six clocks forward and 30 in reverse. The earlier
admission filter retains 20 and 22 groups with maxima of six and 30,
respectively. The ROM scores common-grid opening and the existing
individual quiet and loaded windows. The spread is observational.

The exact ares and Mupen replays complete both orders with refill
recovery enabled. All 16 remaining before-group spreads above 36
CPU clocks have earlier zero-wait cuts and later waiting cuts across
the independent RI bounds. Disabling recovery exposes a 33-clock
return in the existing loaded window and one admitted 38-clock
spread among already-waiting cuts on each engine.

The addressed request SHA-256 is
`c8b54956c4e23221cce0bbbc37851bebd4af6697e0f30f9a4eaf3510c3a5a406`.
Exact ROMs, packets, native receipts and the phase calculation are in
`Accu64Validation/runs/refresh-pre-eviction-phase-check-c8b54956c4e2/`.
[Fixture and decoder](../refresh.md#matching-the-phase-before-the-first-eviction)

## DSR1 repeated dirty replacements after a clean prefix

Separate direct NTSC Expansion Pak boots of #2467/`0x17` and
/`0x18` passed 1,260 visits each. Both checked 126 quiet visits.
The independent BANK brackets placed another 41 forward and 38
reverse visits on the scored early flank. Every group opened within
four CPU clocks on its common grid. The first SW was at
`0x801a6300`. Every observed SYNC return stamp was eight CPU clocks
after the terminal stamp.

At the +1,696 Count lead and measured opening phase 4, both BANK
directions and both visit orders first showed a refresh delay at
12 lines for the all-clean and eight-clean-then-dirty histories.
The mixed history incurred 13–21 fewer CPU clocks of delay than
all-clean at that cut, and 9–20 fewer at both 16 and 24 lines.
The matched earlier prefixes were exact quiet controls in these
groups. Elsewhere, overlapping BANK brackets admitted different wait
outcomes even at seven lines, before either history evicts a dirty
victim. The first 12-line difference localizes the measured effect
within brackets that leave the exact allocation opportunity unresolved.

The previous phase-matched #2467/`0x15` scope passed all 1,728
visits, and the #2467/`0x02` compact priority-length scope passed
all 32. These are cold on-demand scopes.

Pinned ares `46423a92` passed both exact ROMs. Pinned Mupen64Plus
`7556378d` finished both matrices with clean fixture witnesses and
missed the exact quiet reference by one CPU clock in 78 visits per
order. In the matched +1,696 Count case the native mixed-minus-clean
delays ranged from −33 to +16 clocks on ares and −2 to +22 on
Mupen64Plus.

The addressed request SHA-256 is
`7271df0d4398bb60a996f1fd4d70bf69cacf410aa34db9a832d49935f7e291de`.
Exact ROMs, packets, matching calculations and native receipts are
in `Accu64Validation/runs/bss-dirty-transition-stream-7271df0d4398-scoped/`.
[Fixture and decoder](../refresh.md#repeated-dirty-replacements-after-a-clean-prefix)

## DSR1 independent BANK clock for repeated dirty writes

Separate direct NTSC Expansion Pak boots of #2467/`0x1b` and
/`0x1c` passed 1,094 visits each, with 728 store trains and 366
independent register markers per boot. The original SW PC
`0x801a6300`, cached aliases and eight-clock terminal-to-SYNC
spacing were retained. The previous two store-stream scopes
passed 1,260 visits each, and the compact priority-length control
passed 32. These are cold on-demand tests.

An uninterrupted clock fits each boot. The two period intervals
overlap at 1,972.0013–1,972.0043 Count per opportunity, and each
fit predicts all 510 withheld transition brackets. All six
polarity and residue groups pass the independent old/new cutoff
holdouts in both orders. The raw transition projections are
33.8–37.2 CPU clocks wide. The CPU-visible cutoff projections
are 6.9–19.2 clocks wide. A second sweep concentrated markers
between −19 and −6 clocks. It left some cutoff groups without
verification at both sides of the read threshold and did not
resolve a three-clock absolute aperture. The submitted scope
retains the full offset permutation.

Subtracting launches on the same fitted clock bounds 233 forward
and 247 reverse clean/mixed pairs to within three CPU clocks of
one another. At the +1,696 Count setting and opening phase 4,
the first sampled wait moves between prefixes 11 and 12. At
prefix 12 with prior BANK high, mixed minus clean refresh excess
is −15 clocks forward and −7 reverse. With prior BANK low it is
+22 and +16. All four comparisons meet the three-clock relative
launch criterion. At 16 and 24 lines with prior BANK high, the
contrast changes sign across the two boots, whose absolute
launch apertures differ. The physical transition and register
cutoff bounds leave the precise victim-write opportunity
unresolved. The ROM scores quiet timings and the local early
flank independently of these fitted crossing results.

The addressed request SHA-256 is
`6244018a95f0b708648bd375d43bf91f749670f8da0cdf9c3a7c8fc30f4ec350`.
Exact ROMs, raw timestamps, held-out constraints and the
concentrated-marker experiment are under
`Accu64Validation/runs/dsr1-stream-continuous-clock-6244018a95f0-scoped/`.
[Fixture and decoder](../refresh.md#independent-bank-clock-for-repeated-dirty-writes)

### Bounded DSR1 launch reference

On the earlier #2467/27–28 ROM, all eight native runs exceeded the
existing ±64 Count agreement check between the scheduling grid and
the observed BANK bracket. The first failed shots were +65…+68 Count
off. The error accumulated across hundreds of visits because one
nominal-period schedule spanned a whole BANK block.

Version 15 reseeds the schedule for each adjacent clean/mixed pair.
The new direct-SC64 forward and reverse boots each pass 1,094 visits
in 511 and 516 ms of guest Count. The 364 second shots per boot
project over 8–12 and 10–12 opportunities, respectively, and stay
within −13…+13 Count of their observed BANK bracket across both
boots. The independent clock fit validates all 511 withheld
transition brackets and both read-cutoff outcomes for all six phase
and BANK groups on each boot. It finds 208 and 216 active pairs
within three CPU clocks of relative launch. All 350 active pairs per
order retain a shared scheduling origin and their actual signed
launch separation.

The exact new cartridges also complete and pass on both orders of
ares a121/a125 and Mupen64Plus m123/m125, with the original
±64 Count guard and the same quiet and early-flank timing checks.
The original /23 and /24 streams each pass 1,260 visits, and the
compact /2 control passes 32. Host tests exercise the actual
scheduling predicate through Count rollover at nominal, ±30 ppm,
and ±500 ppm.

The other DSR1 grid users already reseed before each nine-shot
mixed cohort or 21-shot stream cohort. The archived /21 grid and
previous /23–24 streams project at most 280 and 211 opportunities
respectively within a cohort. At ±30 ppm those spans contribute
less than 17 and 13 Count of rate error. Their measured grid
displacement was at most 13 Count. These scopes keep their
existing local scheduling and grading.

Addressed request SHA-256
`0215274335c02a31532f1fb1544e587d4ade5c2e05f2248e63b2b4ca738549b4`.
Exact ROMs, both generations of native receipts, and the clock
audit are under
`Accu64Validation/runs/dsr1-bound-continuous-launch-drift-0215274335c0-scoped/`.

## DSR1 clean store prefixes across two refreshes

Direct cold boots of #2467 `0x1d` and `0x1e` passed all 1,402
visits and 366 independent ROS1 markers each on the original
NTSC Expansion Pak console. Both BANK directions and DPC phases
1 and 4 were checked. Mask controls showed the even donor
clearing at the rising edge and the odd donor at the falling
edge. The marker fit passed all 72 withheld strobe witnesses
per boot. The fitted periods from the two boots spanned
1,972.00492–1,972.00510 Count per opportunity.

In a matched forward case with a rising first strobe, both
arms first collide at allocation 53. Prefix 56 takes 2,848 CPU
clocks with a clean donor and 2,851 with the even bank dirty.
That first wait shifts the predicted second collision from
allocation 132 to 131. At prefix 131 the clean and dirty
arms take 6,560 and 6,644 CPU clocks. In a separate matched
pair at the held-out prefix 144, the same collision migration
predicts the observed 7,261 and 7,294 clocks. The reverse order
also captures the 132-to-131 migration, including the opposite
first BANK direction. The decoder keeps each cut tied to its
own measured opening and strobe slots.

The forward and reverse scopes produced 961 and 1,043 unique
duration predictions, and 435 and 353 unresolved ones at the
scored half-clock resolution. Each observed duration is one
of the discrete predictions for its visit. The finer fractional
fit projects five reverse strobe windows just past a slot
boundary. These are recorded separately with the observed
duration and the neighboring feasible slots in the half-clock
projection.

The existing cold selector zero passed all 1,728 RFH1 visits.
The VSC1 `0x02` and ROS1 clock `0x1b` holdouts passed all 32 and
1,094 visits respectively on the same build. Selector zero
requires the pre-field boot state. A launch from the menu
returned its entry guard before gathering timing samples.

The [fixture and decoder](../refresh.md#clean-store-prefixes-across-consecutive-refreshes)
use a clean-room store loop. The reference game's archived
write/read controls reproduce 3,353/3,310 Count at allocation
131 and 3,377/3,361 at 132. The hardware packets, matched
prefixes, both clock projections and reference replay are in
`Accu64Validation/runs/dsr1-two-refresh-bank-history-8f8dc1373299-scoped/`.

## DFS1 cold full-line store stream

Separate original NTSC Expansion Pak direct boots passed all 112
visits each in #2467 selectors `0x1f` and `0x20`. Every entry
returned in 5 CPU clocks when warm and 55 when cold. The interval
from the first terminal tap to the first post-SYNC tap was eight
clocks. The exact 32-line quiet openings reached the terminal tap
in 1,598 and 1,649 clocks respectively. The shifted controls saw
one independently projected opportunity before the terminal tap.

| Lines | Written back before the explicit flush | Dirty lines still resident | Projected opportunities through drain |
| ---: | ---: | ---: | ---: |
| 32 | 0 | 32 | 0 or 1 |
| 511 | 0 | 511 | 6 or 7 |
| 512 | 0 | 512 | 6 or 7 |
| 513 | 1 | 512 | 6 or 7 |
| 1,024 | 512 | 512 | 16 |
| 4,096 | 3,584 | 512 | 72 |
| 8,192 | 7,680 | 512 | 146 |

The full holdouts open at the same guarded phases and take
576,425–576,589 CPU clocks to the terminal tap across both
orders. The clock fit used 366 separate ROS1 visits per boot,
with 72 strobe constraints withheld and all 72 compatible in
both orders. The projected first strobe intervals in the ROM
were at most two half clocks wide. In the host's fractional fit
the short quiet control's first opportunity was 2,307–2,382 CPU
clocks after the first SW. The shifted control moved it to
754–851 clocks after the first SW.

The aperture for the cold 511-line quiet-lead pair with first
BANK rising and phase 1 overlaps at 2,379.39 CPU clocks from the
opening. Both visits took 25,744 clocks to the terminal tap.
The cold 511-line shifted pair with first BANK falling and phase 4
puts the first opportunity in RCP slot 563 in both boots and
took 25,826 clocks in both orders. Three further pairs overlap
at the ROM's outward-rounded resolution. The 513-line pair
took 25,934 clocks in both orders, the 4,096-line pair differed
by one clock, and the 512-line pair reached adjacent slots
and differed by two clocks. The full holdouts have distinct
first-strobe apertures between the two boots. The decoder
retains each interval and the recorded durations independently.
Its `first_bank` field gives the projected BANK bit after the
strobe. The DSR1 dirty-mask controls identify rising as service
of the even group and falling as service of the odd group.

The first scout used a +512 Count lead for the quiet run.
The scrub and gate setup opened 18–57 Count late on 52 of
those 56 visits. All 56 shifted visits and all stream memory
checks passed. The scored fixture opens at +768 Count for the
quiet run and checks that the strobe interval follows the drain.

The compact #2467/0 cold scope passed 1,728 RFH1 visits. The
#2467/0x02 VSC1 holdout passed 32 visits, #2467/0x17 passed
1,260 dirty-stream visits, and #2467/0x1d passed 1,402 visits
and all 366 ROS1 markers. The cold-fetch #2497/0x1c holdout
passed 924 BCF1 visits. Moving #2842 into the Count-write
overlay preserved all 288 CDI1 visits with the second MFC0
at `0x801a415c`.

The [fixture and decoder](../refresh.md#cold-full-line-store-stream-through-dirty-replacement)
use synthetic stores, seeds and guards. The addressed request
SHA-256 is `27c6fcab8926a43c91821338e651001d8ca404fa8919556d8b2784874d42b267`.
Exact ROMs, the scout and final packets, console receipts and
reciprocal comparisons are in
`Accu64Validation/runs/bss-cold-full-stream-27c6fcab8926-scoped/`.

## DFS1 local launch grid and independent repeats

Both direct cold #2467 orders passed 144 visits on the original
NTSC Expansion Pak console. All 72 warm/cold pairs in each
boot used the preceding visit's fresh BANK anchor for the
second launch. The largest projections were 664 and 665
opportunities. Grid displacements were −13 to +11 Count with
the original 64-Count guard. Each BANK group trained its strobe
clock from 183 separate ROS1 visits and tested all 36 held-out
constraints. The exact quiet, entry, cache, backing-memory and
drain checks passed in both orders.

The earlier cohort could span 5,928 opportunities. The
nominal 1,971.989-Count period alone can displace the old
grid by 65 Count. The host regression exercises periods
from 1,971.948 to 1,972.045 Count with independent poll
offsets through 96 Count and across Count rollover. At the
new cap, divider error contributes at most 40 Count in
that envelope. An over-cap or out-of-guard projection uses
the newly observed BANK anchor.

The table counts forward/reverse visits whose first-strobe
apertures fit within one RCP clock of each other, keeping the
BANK bit, lead, Count half, DPC residue, cut and entry treatment
fixed. The difference is reverse minus forward in CPU clocks
through the terminal tap.

| Lines | Near-phase pairs | Terminal difference |
| ---: | ---: | ---: |
| 511 | 2 | 0 |
| 512 | 2 | 0 |
| 513 | 3 | 0 or +1 |
| 8,192 | 1 | +1 |

Two independent cold repeats within the forward boot at
8,192 lines also have first-strobe separations under one RCP
clock. Their paired terminal times are 576,532 and 576,544
CPU clocks, respectively for first BANK rising and falling.
Both visits in each pair report the same terminal time.
The reciprocal 8,192-line pair takes 576,544 and 576,545
clocks. Every full holdout in both orders has 146 projected
opportunities through drain. Active-body durations remain
observations.

The first pair-local scout preserved every stream trace and
data check. Its larger sample matrix exceeded the 16-bit
clock ordinal range when fit as a single span. Reanalysis
of the same packets verified the two individual BANK fits
and their withheld markers. The scored build uses those
separate fits.

Nominal ares `774be8e1` and Mupen `c06a3eb1` replays
passed both scored selectors at the rates that exposed the
old cohort guard. Mupen also passed both orders with
measured periods of 1,971.94565–1,971.94567 and
1,972.04623–1,972.04626 Count. These replays retain the exact
scope ROMs, EEPROM seed and neutral input wire.

On the same build, compact #2467/0 passed all 1,728 RFH1
visits, VSC1 #2467/0x02 passed all 32 visits, and DSR1
#2467/0x1d passed 1,402 visits and 366 ROS1 markers.

The addressed request SHA-256 is
`7e9f7574a2d4fc018f1578d8a81d570fe52441a03e0f714c1cd7fe187350a450`.
Exact ROMs, scouts, raw packets and pair comparisons are in
`Accu64Validation/runs/dfs-grid-local-anchor-7e9f7574a2d4-scoped/`.
[Fixture and decoder](../refresh.md#cold-full-line-store-stream-through-dirty-replacement)

## DFS1 full-stream crossover and independent prefix cuts

The reciprocal on-demand #2467 `0x23`–`0x2a` captures pass all 144
visits and 366 independent ROS1 markers per boot. The normal menu
path passes and restores the saved VI register profile. A direct
`0x20` boot also passes the original v3 controls. Each active v4
visit takes a fresh BANK anchor before the same cache preparation
and uninterrupted SW loop.

A BANK-0, phase-4 pair at lead 765 reproduces the full-stream
576,523 versus 576,593 CPU-clock terminal split. The first strobe
apertures overlap and both select RCP slot 1578. Both observe 146
refresh opportunities, the same 55-clock entry and two-clock drain,
7,680 evictions and 512 resident dirty lines. Across that pair all
146 projected slot intervals overlap. A separate pair matches the
same first slot and gives distinct second slots, 4207 and 4208.

The 128-line cut is the earliest measured prefix with a large
split at the same unique first slot. Its terminal is 6,508 versus
6,539 CPU clocks. Both visits have two refresh opportunities and
no dirty evictions. Both projected slot intervals are identical
across that pair, with the second allowing 4207 or 4208. The
207-line cuts separate by 48–50 clocks in matched samples, and the
511-line cuts separate by 48 while all 511 lines remain resident.
The shorter cuts give no comparable matched split in these captures.
The intervals leave the first changed grant unresolved. Active-body
durations stay observational alongside the existing exact and bounded
fixture checks.

Addressed request SHA-256
`28058932a1405c30d3169a443d34513cd533ae4e4ae5855b4b46d7288379a838`.
[Raw visits, fractional and signed comparisons, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/dfs-cold-crossover-window-28058932a140-scoped/README.md>)

## VDR2 dirty read recovery during visible scanout

The original NTSC Expansion Pak console passed the 48-visit compact
scope and both 320-visit sweeps from separate SummerCart64 direct
boots. The two sweep orders used guarded CPU/RCP opening phases 1
and 4. The fixed cached LW PCs were `0x801d0060` and `0x801d0168`.
The ROM checked overlapping VI compare apertures across conditions.
All retained visits preserved the RI_REFRESH endpoints and the page,
tag, value and idle-device witnesses. Two warm compact runs had the
same verdict, including after #2522 and after #2413 and #1583.
Those three holdouts passed. Compact guest time was 114.528–114.560 ms.
Warm USB command-to-test-end took 161.689 and 199.993 ms.

The closed and early H-open windows both returned in 36 CPU clocks
for either lead victim. With 12, 36 and 64 clocks between the lead
and successor, the dirty-minus-clean successor cost was +15, +3
and +3 clocks for the same bank and +12, 0 and 0 for the other bank.
The resident successor always took three clocks. At the +984 Count
opening with a 36-clock gap, the lead still took 36 clocks. The
same-bank successor took 79–81 clocks with a clean victim and
79–85 with a dirty victim. The other-bank successor took 66–75
and 69–73 clocks, respectively. The quiet and active comparisons
place the extra delay in the successor at that opening. At
+1016 Count the final cold sweeps instead recorded 72–82 clocks
in the lead response.

The initial scored compact capture and its nearest controls show
why the ROM allows both short-gap responses at +984. A dirty
same-bank successor returned in 58 clocks on one boot and
100 on another. The successor offer phase matched, the Count
apertures overlapped, and the RI_REFRESH endpoints matched. The
initial reverse capture also recorded 36-clock lead returns at
+1016 inside apertures overlapping longer lead returns. The
middle-gap collision and the early recovery are scored on every
applicable arm. Each boundary visit has its own bounded check and
the packet retains the measured interval.

The addressed request SHA-256 is
`f1646bedb722450d4df4b7e8e7cbc9ea7ba8c9a5363fef048bbc3e68072afc23`.
The unselected ROM SHA-256 is
`218e1b7e745ef65add773bc282d4cc8ad63de193ba2202688090bc0e3dccff1e`.
The scoped packets, ROMs, host logs and original-console transcripts
are in `Accu64Validation/runs/visible-line-dirty-read-recovery-f1646bedb722-scoped/`.
The cold Default and same-boot warm ALL landing gate remains with
the merge queue. [Fixture and decoder](../memory.md#single-dirty-read-victim-during-vi-scanout)

## QPR1 quiet dirty-victim successor recovery

Independent original NTSC Expansion Pak direct SummerCart64
boots passed all 828 visits each in #4001 selectors 7 and 8. All
matched reciprocal coordinates returned identical lead and peer
clocks. The unchanged LW PCs were `0x801d0060` and `0x801d0168`.
The guarded DPC reference placed the first opening at phases 1
and 4, covering opposite Count halves. The two profiles used
both original closed-video VI compare ages, +240 and +984 Count.
The prefix agreed with the inferred leading time of 36 CPU clocks
on every visit. The warmed successor took 3 clocks.

The independent idle BANK observations bracketed successive
BANK changes within 2,925–3,063 Count. The guarded per-visit
interval lasted 253–312 Count and had identical BANK endpoints
on every visit, with 414 visits in each BANK state per order.
A BANK read precedes the last deliberate demand-page primer.
The second read follows the closing Count triplet and its
64-Count margin. The observer keeps all intermediate stamps
in registers. The initial scout's RI wait calculation depended
on the final Count tap too soon and stretched that triplet in
302 visits. Restoring the legacy closing barrier and a short
independent separation resolved the cadence on both cold orders.

The ROM grades the following exact idle responses, indexed by
realized peer issue phase modulo three.

| Path | Phase 0 | Phase 1 | Phase 2 |
| --- | ---: | ---: | ---: |
| Fast | 36 | 37 | 36 |
| Row switch | 44 | 44 | 43 |
| Different row in the victim region after a dirty replacement | 47 | 47 | 46 |

For a dirty replacement the exact peer response is the greater
of the idle response for that path and the early completion
constant minus the programmed gap. The constants were 70 CPU
clocks for a different row in the original victim region and
60 for the other region or the exact original victim row. With
the sibling victim they were 60 toward the demand region, 63
for a different row in the sibling region, and 52 for the
exact sibling victim row. The measured quantity is CPU-visible
return time. Individual RDRAM grants remain unobserved. The
VR4300 manual describes dirty-line replacement and deferred
writeback in §§4.9 and 11.3.2.
[VR4300 user manual](https://hack64.net/docs/VR43XX.pdf)

Across the original gaps 12, 36 and 64, the original same-bank
dirty-minus-clean differences remain +15, +3 and +3 CPU clocks.
The exact original victim row gives +5, −7 and −8, while a
different row with the same peer index gives +15, +3 and +3.
The different-row cost persists after the fixed early completion
point. Both placements use the same leading demand and preserve
the written-back victim and read payload.

The compact selector passed 52/52. The exact compact cartridge
retained all functional guards in the source-pinned ares rebuild
and the retained Mupen components. Ares matched 46/52 timings and
Mupen matched 45/52. Both matched all of the original same-bank
timings. At gap 12 the three dirty sibling coordinates took 48,
51 and 40 CPU clocks on hardware and 52, 55 and 45 on each
engine. Mupen also measured 50 CPU clocks for the +240 Count
clean other-bank peer at gap 12, versus 36 on hardware.

The scoped archive is
`Accu64Validation/runs/quiet-same-bank-peer-return-78f8782033eb-scoped/`.
[Fixture and decoder](../memory.md#quiet-dirty-victim-successor-recovery)

## VDR3 visible demand admission edge

[#4001](../memory.md#first-visible-demand-collision) passed both
264-visit prefix sweeps on the original NTSC Expansion Pak with a
direct SummerCart64 boot. The sweeps covered visible and empty
vertical windows, clean and dirty victims, and all six guarded
Count phases at VI line 96. The fixed demand PC was `0x801d0060`.
The reverse ordering with rotated phases exposed each visible
phase to the opposite sampled RI BANK from the forward sweep.
Default passed 64 visits cold and twice warm in 163.685–163.717 ms
of guest time. The warm holdouts #2522, #2413 and #1583 passed.

The final sweeps first recorded a long return at nominal +1010
Count. +1012 and +1014 contained both short and long responses.
In the scouts, the dirty phase-3 visit at +1012 took 37 and 79
CPU clocks with the same `[1014, 1019]` edge-to-open bracket and
identical RI endpoint readings. A clean phase-5 visit at +1016
took 36 or 78 clocks with overlapping brackets and the same RI
readings. Both response paths can occur at the same measured phase
and BANK. The raw visits retain the phase, both edge
stamps, the load response and the closing triplet separately.

The graded early site at +1000 matched its empty-window baseline
on every visit. The +1024 site was inside the delayed group in
both BANK orders and all compact runs. The final hardware visits
took 55–69 CPU clocks there. The ROM accepts 52–76 clocks at that
site and keeps the nearer mixed openings observational. The old
recovery profiles retain their original checks.

Rebuilding ares at `fd0e0b24` and Mupen at `532ffc77` reproduced all
four archived original-ROM packets byte for byte. On the VDR3 forward
scope both passed the scored flanks. At +1012 ares measured 71–80
clocks for dirty victims and 36–37 for clean victims. Mupen took
36–37 clocks for all visible visits there. The same nominal age on
original hardware covered both responses within the captured apertures.

The request SHA-256 is
`0c2b73c3266c34032f1acecc23d4938636bd88190efa3be1c8de2c4f2941e08b`.
The scoped ROMs, packets and comparison records are under
`Accu64Validation/runs/vdr2-visible-admission-edge-0c2b73c3266c-scoped/`.

### VDR4 phase-resolved visible release

Original NTSC direct boots passed #4001 parameters 5 and 6
with 488 visits each. Every clean or dirty coordinate in both
windows sampled both BANK values. The dense Cause samples
bracketed the target compare to two CPU clocks. A separate
Count triplet verified the opening clock and half, with DPC
as the CPU/RCP phase origin. The preceding-line brackets place
the sampler. No multi-field estimate enters the grade.

The empty-window response was exactly 37, 36 and 36 CPU clocks
by opening phase modulo three. At a programmed offset of 2048
CPU clocks, line 96 returned in 65–68 clocks on the two scored
boots. At the same offset the adjacent line returned in 50–53.
Relative to the Cause bracket, the main line-96 return spans
2113–2117 clocks, and line 98 spans 2098–2102. The scorer
checks discrete service candidates inside those envelopes.

The original reverse visit 12 returned in 41 clocks with the
dirty victim, opening phase 0 and BANK set. The fine sweep
reproduced a 41-clock return at 2066–2067 CPU clocks with the
same victim, phase and BANK. The closest reciprocal controls
both opened at 2064–2065 with phase 0, the dirty victim, BANK
set, the same Count half and a 22-Count primer. Their load
returns were 44 and 52 clocks. The earlier compare brackets
overlap and the first difference in the load path is the closing
stamp. The ROM admits the earlier service slot separately near
the trailing edge. The capture leaves its selection condition
unresolved.

The 84-visit Default passed cold and twice warm around #4001
profiles 1 and 2, #2522, #2413 and #1583. The original profiles
3 and 4 passed cold with their exact phase-indexed quiet checks.
Default took about 509 ms in guest time and 575 ms from command
to test end in the warm replay.

The forward scope ROM SHA-256
`85ad5142dbd86ef13c6363a4117d2f6850ecbea57c4584398c168191cd54f857`
identifies the TAS-Mini archive containing the ROMs, brackets and
verification.

### IRG1 read prefixes across consecutive BANK opportunities

The forward and reverse #2518 scopes each captured 231 prefixes
and passed on an original NTSC console with an Expansion Pak and
direct SummerCart64 boot. Every prefix reached the expected ring
pointer with valid Count triplets at DPC-relative opening phase 2.
The compact #2518 run and the existing 32-load scope also passed.
Both reported a 1972 Count period within the existing 1964–1980 band.

At H_SYNC 2047 and nominal +192 Count from the rising BANK midpoint,
both stock loops showed their first three large completion steps
at loads 108, 225 and 342, using one-based load numbers. Those steps
were 117 loads apart. The fourth appeared at 459 or 460 and the fifth
at 575 or 576. The two stock loops both moved the second step to
load 226 with a +175 Count lead, and to load 224 or 225 with a
+209 Count lead. At load 225, the late launch had 132–144 excess CPU
clocks and the early launch had 66–72 after accounting for quiet
cadence and the register bookends. The separate launch conditions
have separate ROM checks.

The +109 Count lead moved the first stall to load 113, directly
after the 16-only branch or its three register-only replacement
slots. Those two arms had identical completion time at load 112.
They added 63–65 clocks above the quiet interval at load 113, with
a difference of at most two clocks between the arms on matched
captures. This comparison found no change in the stalled load due
to the branch opcode. At H_SYNC 3093 the first transition sat near
loads 168–169, between the scored flanks at 167 and 171. BANK
brackets delimit compatible refresh opportunities and leave the
individual RDRAM grants unresolved. The shifted completion steps
localize a phase-dependent loss of load progress across opportunities.

The sealed ares build at `46423a92` and Mupen64Plus build at
`7556378d` reproduced the archived original-ROM packets byte for byte.
The new scopes matched opening phase and returned all rows from both
emulators. Ares missed forward #2518:2 and passed reverse #2518:3.
Mupen64Plus missed both. The forward nominal second step appeared
at load 226 in ares for both stock loops. In Mupen64Plus it appeared
at 226 for the 16-load loop and 225 for the 32-load loop. The raw
traces also retain differences in the first and later step positions.

The request SHA-256 is
`5c5f24fd3d1de0d2cba47ceadb9e1a44db18878854e40663dcc851efa51b177e`.
The exact ROMs, raw packets and paired comparison reports are under
`Accu64Validation/runs/irg1-consecutive-bank-slip-5c5f24fd3d1d-scoped/`.

## DSR1 isolated dirty write and clean successor

The two direct NTSC SummerCart64 boots of #2467/`0x19` and
/`0x1a` passed all 944 visits per boot on an Expansion Pak.
Both used the archived 512-byte seed, quiet pre-field video,
parked SP, enabled refresh, and the in-fixture DPC origin.
Each first SW used PC `0x801a6400`. Both directions reacquired
the BANK brackets on every visit and ran the same matrix in
reciprocal order. The existing `0x02`, `0x15`, `0x17`, and
`0x18` holdouts passed on the rebased ROM.

The single-store quiet close took 40, 39, and 39 CPU clocks
at DPC phases 0, 2, and 4 for both victims. The dirty victim
added exactly 30 clocks to the quiet short pair and 10 clocks
to each quiet padded pair in every phase. The ROM checks
these phase-specific values and the exact late quiet plateau.
Each visit had valid opening and closing triplets, resident
tag checks, and pre-writeback and final backing witnesses.

| Dirty arm | Earlier window, CPU clocks | Later window, CPU clocks |
| --- | ---: | ---: |
| First SW only | 39–40 | 39–40 |
| Short pair | 168–169, 171 | 186–187 |
| Pair with 32 extra clocks | 168–169, 171 | 186–187 |
| Pair with 64 extra clocks | 168–169, 171 | 186–187 |

The diagnostic windows use fitted aperture midpoints of +12–24
and +52–64 CPU clocks from the first SW. Relative to the
short-pair quiet cost, the common earlier shelf adds 58–59
clocks and the later shelf adds 76–77. The earlier window
includes a 171-clock observation for each pair in reverse order.
Those apertures overlap more than one timing regime.
Adding independent issue slots between the two stores left
the absolute close on the same shelves. The single SW took
its quiet time across both windows. The observed divergence
therefore starts between first return and successor return.
The intervals leave the individual outgoing offer and drain
times unresolved.

VI stays programmed for the full boot. A single Count grid
fits the transition brackets in each order, and all 944
withheld post brackets per order intersect the corresponding
projections. The compatible periods overlap at approximately
1972.001–1972.004 Count. The widest projected aperture is
about 17 Count. Individual BANK states disagree with an
alternating-bit model even where Count fits one grid.
The decoder uses Count gaps for indexing and retains those
disagreements. Active shelves remain diagnostic because their
local apertures can straddle the ramp and adjacent shelf.

The sealed ares `46423a92` and Mupen64Plus `7556378d`
references passed both scored scopes. For each dirty pair gap,
the earlier diagnostic window closed at 188–190 CPU clocks on
the references. Their later window contained a range of closing
times across the ramp. Both references reproduced the archived
`0x17` and `0x18` payloads byte for byte.

The scoped ROMs, raw packets, decoder, and exact-build proof
are under `Accu64Validation/runs/dirty-single-write-window-39eb3357c7cd-scoped/`.

## CRC1 CPU request classes at the short SP crossover

The two independent SummerCart64 direct NTSC Expansion Pak cold
boots ran #4025 selectors `01` and `02` in opposite order. Both
passed 208 visits. The CPU return, SP BUSY count, local samples and
backing observations match visit for visit across the two captures.
The forward and reverse ROM SHA-256 hashes are
`ade48564935d7e576d43a358c1d1f3e0d05fcbeabf9aa0d7b191f1e05b46607b`
and `663aef5868a631577f814b827127e849db1380291e6970e3755c4d4c4bbd759b`.
Their raw packet SHA-256 hashes are
`dd06e6ae03c577c81498915cd7566b5dd12ebe77b577b044478335d66c7c836b`
and `559fac9f901e87e402137b1b822b0ce0469d3de3db18467a7a36ce91917418fc`.

The installed CPU release, operation and close PCs are
`0x801ea314`, `0x801ea510` and `0x801ea518`. The phase marker
uses the existing `0x5d8` short SP offer slot and its Cause.IP2
observation spans +102 to +117 CPU clocks from the release store,
including Count quantization and interrupt propagation. The CPU
instruction slots are +81 and +105 clocks. The CPU and SP accesses
start from the same primed row geometry and these results repeat
after swapping A21. The captures retain the rising BANK bracket,
SP and CPU prime apertures, stopped VI with an empty vertical window,
RI configuration, and the terminal DMA cursor.
[Fixture and measurement path](../memory.md#cpu-request-classes-at-the-short-sp-read-crossover)

| CPU operation | Early solo clocks | Early joint Δ CPU clocks / SP polls | Late solo clocks | Late joint Δ CPU clocks / SP polls |
| --- | ---: | ---: | ---: | ---: |
| Uncached LW | 45 | 0 / +1 | 45 | +10 / 0 |
| Clean D-cache miss | 47 | 0 / +1 | 46 | +11 / 0 |
| Hot D-cache load | 13 | 0 / 0 | 13 | 0 / 0 |
| I-cache refill | 59 | 0 / +1 | 60 | +9 / 0 |
| Hot I-cache jump | 16 | 0 / 0 | 16 | 0 / 0 |
| Posted uncached SW | 13 | 0 / 0 | 13 | 0 / 0 |
| Dirty hit writeback | 23 | 0 / +1 | 23 | 0 / 0 |
| Dirty victim and fill | 47 | 0 / +1 | 46 | +11 / 0 |
| Clean hit writeback | 17 | 0 / 0 | 17 | 0 / 0 |

Without CPU traffic, each SP BUSY loop takes two polls. At both
openings, the SP-local visits still see the guard at slot 16 and the
transferred first word by slot 20. These local samples leave the
publication difference inside the intervening four SP slots even
when the BUSY loop distinguishes the contenders. With the late
128-byte incumbent and LW, the CPU delay disappears and the short
packet takes four polls. The late incumbent with SW takes three
polls and preserves the SW's fixed return. The incumbent timings are
retained as observations of those two reference operations.

The separate same-address SP read sees NEW for the early posted
store and explicit writeback, and OLD for both at the late opening.
The dirty victim gives OLD at both openings, even though the fill
matches the clean D-cache miss against the common short SP read.
Known-order controls see NEW with the writer at +20 and OLD with
the writer at +127 CPU clocks. The dirty victim's observer accesses
the victim's different backing row. Its OLD result establishes
a visibility difference under that observation workload.

In the CPU-only readback visits the first dependent new word closes
by +141, +149 and +177 CPU clocks at the early gate for SW,
writeback and dirty victim, respectively. Both tagged halves have
been observed by +185 for explicit writeback and +213 for dirty
victim. The corresponding late two-half bounds are +211 and +237.
Those bounds include the observing loads, which can drain a pending
write. The independent SP and CPU observations distinguish refill
return from write visibility. The external admission clock, first
RDRAM service and exact write completion within the raw intervals
remain unresolved.

The ROM scores the CPU solo bands, the signed joint contrasts, the
SP poll and payload controls, and the known first-visible and
settled-backing values. The late read and refill contrasts are
graded from +7 through +13 CPU clocks and the early contrasts
from −1 through +1. Hot reads, stores and the writeback instructions
require an unchanged joint CPU return at the tested gates. The
compact Default row passed all 52 visits on its own cold boot.
It matched the same visits after warm SRC1 and took 62.861 ms from
the USB run command to the guest's test-end marker.

The maintained SRC1 `1596/02`, MST6 `2433/0B`, cached PGA1
`1507/30` and RWL2 `1477/08` scopes passed 164, 624, 600 and 96
visits respectively. All RWL2 visits had a phase-matched reference
band. The first two open active returns exceeded the archived
sample bands by one and two Count and stayed inside the qualified
guest bands.

The sealed ares `a487` and Mupen64Plus `m487` replays used these same
two ROMs, with the same EEPROM and neutral controller inputs. Both
completed all 208 visits in both orders. Each gave zero late CPU
delay for the cold reads and dirty fill. Ares differed in 26
slot-16 local samples per order. Mupen differed in 36 local samples
per order, and its early SP observation saw the dirty victim's new
word in both layouts. The raw packets and exact build identities,
scoped ROMs, and signed aperture export are retained in
`Accu64Validation/runs/rdram-cpu-request-class-grants-scoped/`.

## DVP1 dirty-victim qword visibility

The row controls read disjoint words at the timed CPU site. A
primed word takes 45 CPU clocks. With the two rows on one device,
the first-selected row takes 53 clocks at release phase 0 or
52 at phase 2, and the row primed last takes 45. Reversing
the primers reverses those roles. All four corresponding reads
take 45 on the separate devices. Thus the same D-cache index has
both a calibrated row conflict and independent warm rows.

Both qwords give the following sampler-visible transitions, in
CPU issue clocks from the release store. Each cell gives the last
visit that saw the new word and the first that saw the old word.
The clean and annulled controls see the old word at every tested cut.

| CPU writer | Release phase 0 | Release phase 2 |
| --- | --- | --- |
| Dirty victim and refill | 58 to 59 | 57 to 58 |
| Dirty hit writeback | 87 to 88 | 87 to 88 |
| Posted uncached SW to the selected half | 98 to 99 | 97 to 98 |

The tested one-clock cuts give the same classification for each
half under both row placements. These are separate DMA visits.
The agreement bounds the split visible at this aperture and leaves
atomic publication of the internal writeback unresolved. The
guest checks the phase-conditioned transitions and confirms both
dirty words in backing RAM after the packet retires.

With the CPU writer idle, the offer-slot interrupt donor falls
at +102…117 CPU clocks. That bracket includes propagation. Both
halves retain the guard at slot 16. The first local word appears
by slot 18 on separate devices and by slot 22 on the conflicting
rows. The solo BUSY cuts give asserted at slots 4 and 10 in both
placements. At slot 18 BUSY has cleared on the separate devices
and remains asserted in the conflict. Slot 24 gives clear in
both placements.

| Solo observation | Independent rows | Conflicting rows |
| --- | ---: | ---: |
| Nominal offer floor | +81 | +81 |
| Acceptance observed by | +125 | +125 |
| First local return bracket | +105…143 | +111…151 |
| BUSY deassertion bracket | +96…143 | +108…151 |

At CPU issue +60, the clean and dirty dependent fills both close
at +96 or +97 CPU clocks. At the dirty fill, the independently
timed slot-16 read still sees the guard at an earliest possible
+105 clocks. The slot-22 read returns the old tag from either
half, and final backing contains both dirty words. Therefore the
dependent fill returns before the old word appears locally in
the SP. The conservative source-offer floor is +81, which leaves
the order of the RDRAM read grant and the CPU closure unresolved.
The +54 controls distinguish the observer path. Slot 22 already
sees the new word on independent rows and still sees the guard
on conflicting rows. Both terminal packets carry the new word.
The optional one-shot taps preserve the observed CPU return and
terminal data in the matched visits.

The copied CPU release, operation and close PCs are
`0x801ea314`, `0x801ea510`, and `0x801ea518`. The RSP entry
and length offer are `0x500` and `0x5d8`. The guarded DPC Count
origin and checked release triplet are the same in full and
compact scope, with stopped VI and enabled refresh.

The first compact qualification exposed an incidental D-cache alias.
Writing report row 135 could evict the annulled private victim after
SP BREAK, publishing the dirty words before the final backing sample.
The same visit in the forward and reverse lists used different
report indices and retained the old backing. The repaired sampler
takes the backing snapshot at its fixed live address before returning
to C, after the existing Count, SP BREAK and cache-tag observations.
The timing bounds and all grades were retained.

Both reciprocal cold selectors pass all 688 visits on the
SummerCart64 NTSC Expansion Pak console. The repaired compact
selector passes 144 visits. The CRC1 `4025/01` holdout passes
all 208 visits and retains the +11 CPU-clock cost at the +105
issue for clean and dirty fills on both parent placements.

Sealed ares `a487` and Mupen64Plus `m487` replays use the exact
reciprocal ROMs and matched EEPROM and neutral controller state.
Each replay completes 688 visits. In each order, both cores fail
152 visibility or marker checks. Ares also fails 18 CPU timing
checks and Mupen64Plus fails 16. The captures, exact inputs,
emulator component identities and original compact failure are in
`Accu64Validation/runs/crc1-dirty-victim-half-publication-eb001ffc023f-scoped/`.

[Fixture and selectors](../memory.md#dirty-victim-qwords-observed-by-independent-sp-reads)

## PSB1 PI buffer service against short SP DMA

#4029 selectors `01` and `02` passed all 644 visits in independent
NTSC Expansion Pak cold captures using SummerCart64 direct boot.
Both power-off intervals were 5.030 seconds. The forward and reverse
ROM SHA-256 hashes are
`2bfb93c2317d1ad425e56283224a83e83f7f23b470912ac3bf82938471cf1a3b`
and `e1bb00e362bf92699d039ee32a0852dd4fe3dced54ccefff2ca8e56a36c33f31`.
The raw packet SHA-256 hashes are
`e4157ec6b993a1e4e4eb9d1c306d19c168b02c4e4c5e798522a1a52705eb69d9`
and `bba0d6f8c22a85248ad27e1e248faf28b5d3bfc3c59d107b42cf1ab8755621cc`.

The fixed CPU WR_LEN, HALT clear and tap instruction PCs are
`0x801ea234`, `0x801ea398` and `0x801ea4e4`. RD_LEN remains at
RSP IMEM `0x5d8`. The matched visits use phase zero relative to
the guarded DPC Count origin. The isolated late PI tap also
retains a phase-two control. Stock refresh remains enabled and
VI is stopped after an empty field. Each visit records its
actual rising BANK bracket and final destination-row primer.
[Fixture and compact path](../memory.md#pi-buffer-publication-against-short-sp-dma)

All time offsets below are CPU clocks from the WR_LEN instruction.
In the PI-only calibration, CART_ADDR reports 126 bytes of aligned
progress and 120 bytes of page-crossed progress at +2323. The first
destination word still contains its guard in the matching data
visit, for both 128 and 256 bytes. At +4585 the 256-byte transfer
reports 256 and 248 bytes for the aligned and page-crossed source,
respectively. The aligned destination's second-buffer word is
still old at the read's opening. Separate aligned visits observe
the new first word by the +2401 dependent close stamp, and the new
second-buffer word by +4648. The first delivery controls therefore
retain the same visible cut for either programmed length. CART_ADDR
describes the observed cartridge cursor, with separate data, status,
raw interrupt and acknowledgement samples.

| Ordered control | SP marker upper edge | Old PI word tap | New PI word close | Later SP release |
| --- | ---: | ---: | ---: | ---: |
| First buffer, SP first | +2317 | +2329 | | |
| First buffer, PI first | | | +2401 | +2526 |
| Second buffer, SP first | +4573 | +4585 | | |
| Second buffer, PI first | | | +4655 | +4806 |

Both row geometries and both cold traversal orders give these
signed gaps. The first-buffer result holds for both programmed
PI lengths. In the SP-first visits, the committed SP-local NEW
sample precedes the old PI word's opening by at least 12 CPU
clocks, using the matched upper Cause bound from the identical
RSP marker path. The CPU data tap begins after that bound. At the
other flank, the PI data is available 125 or 151 clocks before
SP release. The later SP sample still sees its guard.

Near the first-buffer handoff at +2262 CPU clocks, the same-row
SP-only visit sees NEW at local slot 20 and the paired visit
sees OLD. The later slot 28 sees the new qword. The ROM grades
the slot-20 contrast alongside the PI-only staging cuts and
ordered data controls. Near the second buffer at +4482, the
signed PI Cause completion interval versus its isolated sham
is +5…+31 clocks for the same row and +23…+49 for the crossed
row. A later SP release at +4542 gives intervals that overlap
zero in both geometries. The raw data, cursor and Cause bounds
leave the internal grant and first external service order unresolved
at these near cuts.

Cold and warm Default pass 96 visits each. Warm Default follows
the existing compact PTM1 and completes in 82.717 ms from USB
RUN to the guest's test-end marker, against the 200 ms budget.
The existing PIB1, PTM1 `2513/0B`, PDR1 `1443/C5` and outbound
source `2867` holdouts pass 304, 648, 248 and 504 visits, respectively.

The sealed ares `a487` and Mupen64Plus `m487` replays used the
same reciprocal ROMs, EEPROM and neutral controller stream.
Both engines complete all 644 visits in each order. Ares observes
a new PI word at four early paired OLD cuts and fails the
ordered-data grade. Mupen64Plus passes the guest checks and its
raw sparse samples retain differences outside the graded cuts.
The exact native identities, ROMs, console and emulator packets,
and signed observation bounds are retained in
`Accu64Validation/runs/rdram-pi-buffer-service-grants-scoped/`.

## PSH1 SP payloads at the two PI buffer handoffs

#4029 selectors `04` and `05` complete 518 visits each from
independent ROM-direct NTSC Expansion Pak cold boots. The guest
passes the transfer lengths and cursors, old and new qwords,
untouched guards, interrupt acknowledgements, and separated
SP-first and PI-first controls. The 128-byte transfer leaves the
second buffer old. The 256-byte transfer publishes the first
buffer while the second buffer can still return its old qword:
at two matched settings per cartridge alignment in both boot
orders, separate visits capture first NEW and second OLD.
Matched same-row and different-row disjoint controls see only
their own old qwords.

The fixed CPU WR_LEN, SP release and optional tap PCs are
`0x801ea234`, `0x801ea398` and `0x801ea4e4`. The guarded
DPC Count origin and the rising RI BANK and primer brackets
identify the opening, with SP released at +318 CPU clocks
relative to WR_LEN. The resident scalar loop offers RD_LEN at
IMEM `0x5d8`. Separate donors run the same PI transfer and
substitute SET_INTR at that PC. The original-console scout
measured four RSP clocks per taken loop iteration. That cadence
sets the schedule used below.

| PI bytes | Buffer | Cart page | Last OLD donor | First NEW donor |
| ---: | --- | --- | ---: | ---: |
| 128 | First | Aligned | +2340…+2353 | +2376…+2389 |
| 128 | First | Crossed | +2376…+2389 | +2492…+2505 |
| 256 | First | Aligned | +2340…+2353 | +2492…+2505 |
| 256 | First | Crossed | +2340…+2353 | +2492…+2505 |
| 256 | Second | Aligned | +4572…+4585 | +4598…+4611 |
| 256 | Second | Crossed | +4572…+4585 | +4814…+4827 |

The table includes only dry paired visits whose donor matches
in both boot orders. Each interval brackets CPU Cause delivery
in the donor, in CPU clocks after WR_LEN. The measured SP
qwords agree between reciprocal boots. An instruction-count floor
bounds how early the SP can offer RD_LEN. When the separate
local tap sees a transferred tag, the upper SP Cause bound
also bounds acceptance and DMEM publication from above for
that visit. The exact RD_LEN acceptance, RDRAM read and PI
write times remain open at the overlapping cuts, as does the
internal service order.

The independent CART_ADDR taps at +2323 see 126 aligned and
120 crossed bytes of 256. At +4585 they see 256 and 248 bytes.
The paired and isolated PI values agree at those matched taps,
with BUSY set in separate visits. The aligned second-buffer
cut at +4598…+4611 gives a new terminal qword. Its slot-20
local observation still sees the DMEM guard and delivers the
SP marker in +4634…+4647. The dry paired PI Cause interval
there is +4626…+4639. The local tap observes a distinct
visit, and the completed cart cursor cannot establish RDRAM
publication or SP acceptance. No physically matched optional
observer changes the terminal payload. The early aligned
CART_ADDR and BUSY visits at +2323 give a matched PI Cause
shift of −5…+21 CPU clocks against their respective PI-only
controls. The late aligned CART_ADDR and BUSY visits leave the IRQ lower
bound open and retain the observed upper bound.

The sealed ares `a487` and Mupen64Plus `m487` each pass both
518-visit reciprocal ROMs. Ares differs from the console on
two near-cut qwords in each order. Mupen64Plus differs on four.
Both models differ from the console on 21 CART_ADDR or
PI_STATUS samples per order. All differences are outside the
guest's ordered-data controls. The exact ROMs, component
identities, neutral input, EEPROM, raw packets, and decoded
apertures are retained in
`Accu64Validation/runs/psb1-two-buffer-handoff-tag-order-scoped/`.

The original PSB1 `4029/01` scope passes all 644 visits, the
compact Default result passes in 109.749 ms, and the maintained
outbound PRC3 `2867/00` passes all 504 visits through its safe
sink. The reciprocal handoff observations cover the inbound
direction.
