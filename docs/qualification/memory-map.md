# Memory-map qualification

[Qualification overview](../qualification.md) · [Test documentation](../memory-map.md)

## MI INIT and broadcast DELAY

The [scoped #1438 DELAY checks](../memory-map.md#mi-init-and-broadcast-delay)
were qualified on a direct SummerCart64 NTSC console with an 8 MiB Expansion
Pak configuration and four addressed RDRAM chips. Two independent cold
boots per scope retained all four reciprocal pairs. The store changed
MI from `08F` to `00F` immediately after the aligned broadcast `SW`.
The annulled slot left `08F`. Both kept the low field at `0F`.

Both visits to the value aperture read `2B3B1A0B` and independently
matched `28381808` under mask `38381838`. The store visit first saw
`2B3B1A23` in all four slots with write delay 4, then observed the original
profile after the exact wire word `18082838`. The read-only visit began
with the original loader profile. Each value bracket was `00F → 20F → 00F`.
Count stamps accompany the MI and DELAY accesses. Their intervals include
SP instruction fetch and MMIO observation overhead.

The 32-arm bare command matrix passed the unchanged compact path in
45.639 ms from USB command to the test-complete marker. Earlier attempts
that staged DELAY in their comparison visits sometimes stopped publishing.
The final comparison visits keep the loader's DELAY profile throughout.
The earlier transcripts and the complete checksummed final packets are
retained in `Accu64Validation/runs/github-issue-11-98923642-scoped/`.

## Topology-qualified RDRAM TYPE

The opt-in [TYPE checker](../memory-map.md#topology-qualified-rdram-type)
checked both independent direct NTSC SummerCart64 cold boots
retained under `7ca8326d640f27e22596c5391b5643c11908fdd33b9272b0e00e7cbb7f261822`.
Each reported 8 MiB, first device ID `00000000` and manufacturer
`00000500`. All seven TYPE observations across #1244, #1278,
#1279 and #1281 returned `B4190010`. The tagged #1278 broadcast
store preserves that word on both sides of the write.

The two independent JP post-copy packets were checked again for
CRC-32 and MI read-mode restoration. Both reported `B4190010`
and manufacturer `00000500` at all four views, spaced by `0x800`.
One inherited refresh during calibration and the other suspended
it. Both have refresh enabled at the sample. The device ID
readbacks repeat in pairs.

The gated-unicast ROM rebuilt to
`8f085b649da7bdaa734d88a5a5e0310fba1e94872997808415a92cde422eba6b`.
Its version-3 MODE packet retains four reciprocal visits per
selector and passes the existing MI, MODE schedule and scratch
restoration checks on two cold direct SC64 boots and both native replays.

| Gated read source | TYPE in all 16 reads | XOR against N64 |
| --- | --- | --- |
| Both direct SC64 cold boots | `B4190010` | `00000000` |
| Selected ares executable `1488bc69c437` | `B4190010` | `00000000` |
| Selected Mupen core `8e78078066b8` | `B5190010` | `01000000` |

The native packets use lock `f48b11acb7a1`. The 6102 loader's
size mask ignores bit 24. Its later TYPE/manufacturer branch
uses the raw words for the per-device RAS interval decision.
This qualification measures TYPE independently of #1295's
separately gated REF_ROW operation. It applies to the measured
TAS-Mini setup.

The archive `Accu64Validation/runs/rdram-type-8f085b64/` keeps
the verified transcript and packet identities, loaded native
components, independently rechecked JP receipts and TYPE results.

The current baseline `0f28780` and candidate `b3c44d7` each
passed the seven TYPE checks and matched all 873 default outcomes
by ID on separate cold boots. Their loadable ROM data differ only
in the seven displayed revision bytes.


## Canonical SP IMEM doubleword load

The full Accu64 ROM
`783d3102ba1113eab039ef7f6aa37111a0ed340da3f0b1ffb0286f11529dcd85`
was built with libdragon `e356bf3f56f7` and cold booted in direct
SummerCart64 NTSC mode with an Expansion Pak and four neutral pads.
After the complete default batch, `RUN 1299` and `RUN 1298`
used the same CPU instruction slot at `8013DB20`.

Both arms sampled SP_STATUS `00000001` with the RSP halted and
DMA idle. At the patched slot, the uncached IMEM LW returned
`91A2B3C4` from `A4001240`, and the distinct uncached RDRAM LD
returned `2E3D4C5BA4B3C2D1`. The syscall arm completed with
Cause `00000020`, EPC `8013DB20`, and BD clear. The canonical
IMEM LD then published its armed record. The host received neither
the normal result nor a guarded general exception record during
the 8.010-second observation.

The earlier independent idle cartridge with its own exception vector
and three wrapping-IMEM arms also had armed-only terminal records.
On those independent fixtures, selected Mupen `5f70473` returned
the pair of IMEM words. Selected ares held the wrapping-fixture
requests, including idle IMEM. The pure-interpreter Mupen correction
held the reads and passed the 55-group native qualification. Those
receipts have separate ROM provenance. This Accu64 qualification
covers the aligned canonical IMEM request in the observed idle
state. DMEM, mirrors, reset and IRQ delivery remain open.

The archive under
`Accu64Validation/runs/783d3102ba1113eab039ef7f6aa37111a0ed340da3f0b1ffb0286f11529dcd85/`
contains the exact ROM, full baseline and candidate captures,
original USB wire, bounded observation receipt and the previous
independent evidence.

[Fixture and result fields](../memory-map.md#canonical-sp-imem-doubleword-load)

### Current RDK syscall control

On Accu64 `85a794518` with RDK `db6698d2`, the original #1299 cold
selection reached startup without publishing a mailbox. The
interactive control reached `MEMMAPARM` with SP_STATUS `00000001`,
IMEM LW `91a2b3c4`, RDRAM LD `2e3d4c5ba4b3c2d1`, and syscall
instruction `0000000c`. The run produced no completion marker.
The pinned RDK routes code zero into the thread scheduler before
consulting the general exception callback.

Using application code `0x10000` (`0040000c`) preserved both load
controls. The repaired cold selection published `MATCH_EXPECTED`
and an SLX1 packet with Cause `00000020`, EPC equal to the actual
slot at `801178e0`, and BD clear. A separate interactive boot
published the same result and packet CRC. Scorer replay rejected a
wrong EPC, BD set, the wrong ExcCode, an absent exception, and incorrect
SP state or load data. This qualification uses the returning #1299
control. The earlier #1298 and #1300 stall observations retain their
original ROM provenance.

## Canonical SP DMEM doubleword load

The exact candidate ROM
`a7aa3c0c0c1b7e3c4618f866a4a02f7e8c339920c236f76f23082a8f7ff54614`
used libdragon `e356bf3f56f7` on a cold direct SummerCart64 NTSC boot
with an Expansion Pak and four neutral controllers. The companion
syscall reported Cause `00000020` and EPC `8013DD20`, with BD clear.

Manual ID 1300 used that CPU instruction slot. Its uncached DMEM LW
returned `91A2B3C4` from `A4000240`, and the uncached RDRAM LD
returned `2E3D4C5BA4B3C2D1`. The DMEM LD armed at the same slot
with SP_STATUS `00000001` and produced no normal or general
exception result over the 8.010-second host observation.

A separate cold boot of the same ROM rechecked ID 1298 after
sharing the implementation. The IMEM LD had the same tested CPU
slot and SP_STATUS and remained armed throughout its 8.000-second
observation. The syscall control passed in both boots. All 852
existing default outcomes matched by ID. ID 1300 adds one manual
skip to the default batch.

The independent DMEM cartridge used a different seed and returned
`30410203` for LW in 184 Count. Its LD arm also published only the
armed record in the reported eight-second window. On that earlier
ROM, selected Mupen `5f70473` returned `3041020340511213`. The
combined candidate `795c577a` held the load at the issued PC while
Count advanced by 3,134,084. The 184-Count result belongs to the
independent diagnostic. The Accu64 score covers the aligned
canonical address with the RSP halted and DMA idle.

The archive under
`Accu64Validation/runs/a7aa3c0c0c1b7e3c4618f866a4a02f7e8c339920c236f76f23082a8f7ff54614/`
contains the full default comparison, exact ROM, raw USB frames,
bounded observation receipts and independent physical and native
DMEM evidence.

[Fixture and result fields](../memory-map.md#canonical-sp-dmem-doubleword-load)

## Post-boot PIF ROM read service

PRR1 on #1286 passed two direct cold SummerCart64 boots per selector
on an NTSC console with an Expansion Pak. Each parameter 1 boot
completed 312 rows. Each parameter 2 boot completed 624 rows,
covering both traversal orders with refresh enabled and paused.
Compact Default #1286 reported `MATCH 0`.

| Parameter 1 arm | CPU clocks through the dependent-use bracket |
| --- | ---: |
| Two ALU slots | 5 |
| SI_STATUS alone | 27–28 |
| Either ROM address alone | 358–362 |
| Two loads from either ROM address | 710–714 |
| Settled PIF RAM alone | 1,960–2,150 |
| Back-to-back PIF RAM | 4,934–5,114 |
| ROM followed by PIF RAM | 2,318–2,498 |
| PIF RAM followed by ROM | 2,312–2,466 |

The two ROM addresses had the same issue-residue response. Their
single and consecutive closes moved relative to the RAM grid. The
RAM close following ROM stayed on the 48-Count grid and arrived well
before the second RAM close in the RAM/RAM control. The reverse order
closed 354 CPU clocks after the corresponding RAM service edge, a
residue of 66 CPU clocks modulo the 96-clock grid. This distinguishes
the post-boot ROM response from the full PIF RAM transfer and its
31-period successor recovery.

Some matched RAM-containing visits elapsed an additional entire
48-Count period, including visits with refresh paused. The matched
RI windows also exposed occasional small shifts in the observed
PIF anchor. The ordinary ROM grades carry the per-boot SI_STATUS
reference. The RI-window return timings remain observations.

The pinned PIF-boot Mupen reference measured 15 and 25 CPU clocks
for single and paired ROM loads and returned nonzero at both
addresses. Pinned ares returned zero and measured 25 and 45 CPU
clocks. Both comparisons used the same scoped ROM as the console.
These post-startup timings leave the earlier IPL3 Count discrepancy
open.

The final ROMs, raw packets, launcher receipts and calibration
captures are under
`Accu64Validation/runs/pif-rom-read-service-a440ae3dc5ff-scoped/`.
[Fixture and decoder](../memory-map.md#pif-boot-rom-read-timing-after-startup)

### PRR1 horizontal phase guard

During PZF1 qualification, ordinary PRR1 returned at 2,405 CPU clocks
in the residue-47 reverse ROM-to-RAM visit. Its established serial
grid has an edge at 2,402 clocks. The physical packet retained clean
read values, idle SI, and the expected anchor and CPU opening.

A fixed-body crossover measured 18,000 such visits at two horizontal
periods with pixel output stopped. The anchor and return displacements
were one or three CPU clocks. Their fitted recurrence moved from
5,958.377 to 1,972.003 CPU clocks when H_SYNC and both LEAP halves
moved from 3,093 to 1,023. This matches the independent
[PXR1 VI observation](si.md#pxr1-v3-and-pxs1-interrupt-admission).
The matched RI-window and free-running controls did not reproduce the
off-grid return in 1,248 visits.

The ordinary selector now opens from a fresh VI_CURRENT edge with
both windows empty. Two cold boots passed every one of their 312
visits with the existing grade and sampler PCs. Every measured
endpoint was at least 460 Count from its nominal horizontal
boundary. The original failure, crossover, and repaired exact ROMs
are in the PZF1 archive below.

## PCH1 locked PIF word chain

The [#4087 chain](../memory-map.md#locked-pif-word-chain-cadence)
passed 150 visits in each reciprocal order and 150 in cold Default
on the original NTSC Expansion Pak console. The ordinary Default
menu run passed in 179.981 ms from USB command to test end.
Both orders and the Default packet agree on every exact interval and
corrected phase. The three address patterns agree at all six realized
openings. PRR1 #1286/01 and PWS1 #1286/05 passed on the same candidate.

The shared warmed PRR1 prefix takes a settled PIF RAM close after
8,192 Count with idle SI. The branch runway and Count loop produce
successive opening offsets of 16,896–16,901 CPU clocks. The final
close is measured at one fixed PC, so the trace can retain its
absolute grid position and remove the known register-only tail
independently. Closing residue modulo 96 for the four tail-corrected
late-placement responses is 72, 42, 12, 78. The early-placement
residues are 72, 48, 18, 84. The one-read response agrees, and
the six-clock displacement first appears on the second read and
persists through the fourth. The last placement's enclosing
increments are 352, 352 and 352 clocks. The first placement's
increments are 357, 352 and 352 before tail correction.

| Replay perturbation | Visits rejected in each order and Default |
| --- | ---: |
| Add six clocks to first service while preserving the continuation increments | 144 |
| Add six clocks on every continuation | 108 |
| Add six clocks only at the first continuation | 108 |
| Apply m942's matched even-phase single-read displacements | 36, including 18 changed single reads and 18 following increments |
| Shift the closing half by one clock | 144 |
| Remove the early-insertion shift from the response | 54 |
| Add a continuation penalty only on alternating addresses | 36 |
| Shift one settled anchor off the common reference grid | 1 |
| Return a nonzero word or use value | 144 each |
| Change the inherited SI error state | 1 |

The guest grades all 150 enclosing durations exactly, including the
six ALU shams. The first contrast and three continuation increments
are exact for each route and position. The settling and horizontal
apertures use bounded guards. Internal serial service and arbitration
edges remain observational. On the archived PRR1 ROM, m938 agrees
with all 48 matched single-read durations and phases and adds six
clocks to all 48 pairs. The m942 duration set agrees for singles
while every matched closing residue moves by two clocks modulo six.

## PRX1 PIF data reads through a returning register

PRX1 (#4171) passed 458 visits in each expanded direction and 122
visits in each compact dispatch on the NTSC Expansion Pak console.
The cached PIF RAM close fixes the six measured openings at 1,152
through 1,157 CPU clocks. A guarded DPC response identifies the
CPU/RCP residue. The reciprocal scouts placed the RI guard at +256
and +600 Count after the warmed VI_CURRENT bracket. Both RI reads
and the dependent reply stayed within one blank line.

At opening phase `p`, the sham, first PIF and two-PIF control take
14, `371 - p` and `723 - p` CPU clocks through their common closing PC.

| Register read | Excess in register-only or truncated ending | Excess through the second PIF | Excess in reciprocal order, SI class 2 |
| --- | ---: | ---: | ---: |
| SP_STATUS | 22–23 | 24 | 22 |
| SP_DMA_BUSY | 22–23 | 24 | 22 |
| DPC_STATUS | 22–23 | 24 | 22 |
| MI_VERSION | 11–12 | 12 | 11 |

All times are CPU clocks. The register-only and first-PIF-plus-register
endings agree on the register wait when compared at its actual CPU/RCP
issue residue. The compound pair returns on a six-clock lattice. Across
the six gaps, different register waits can reach the same PIF close.
The reciprocal control retains the register wait after the second
PIF, with no following serial observation. These enclosing intervals
constrain the returning data path and leave the exact internal launch
and overlap unresolved. [Fixture and decoder](../memory-map.md#returning-register-reads-between-two-pif-data-reads)

The full class-0 and class-2 physical sweeps match the phase formula
at every placement. The class-0 and class-2 ROM rules grade the
joint timings exactly. Class-1 mixed timing is observational. The
independent register timings, PIF control timings and device/value
checks apply throughout. Phase, horizontal clearance and idle devices
stay explicit witnesses for every visit.

Both pinned emulators `4e588078` and `867299c9` match all 122 compact and
458 expanded timings on the exact selected ROM, with SI close class 2.
This evidence keeps the separate Reset reissue question open.

The warm sequence also passed PCH1 #4087/1, PRR1 #1286/1 and PWS1
#1286/5 and /0x15. Before the cleanup repair, all 146 PWS1 /0x15
measurement rows passed with an inherited VI pending bit. Cleanup
acknowledged that bit and failed the exact restoration check. The
same warm sequence with the repair retained MI pending 0x08 from
entry through restoration and passed the full register snapshot check.
The scoped ROM SHA-256 is
`749fe97dbcc649e11f33d4ec24f57827133f426a25627b01f112620c5d7b87aa`.

## PZF1 post-boot PIF zero-window fetch

Both [#1286 PZF1 orders](../memory-map.md#instruction-fetch-through-the-post-boot-pif-zero-window)
passed all 1,056 visits on independent direct SummerCart64 NTSC
Expansion Pak boots. Each took about 1.95 seconds in the guest.
Every arm covered all 96 realized CPU-clock residues from the
settled PIF RAM anchor. Both boot captures retain the preceding
rising RI BANK bracket, the four Count triplets and the initial
and final SI and MI state. All zero-window checks, marked returns
and RAM and control restoration checks passed.

| Additional zero-window words | Earliest forward return | Earliest reverse return |
| ---: | ---: | ---: |
| 0 | 4,935 | 4,934 |
| 1 | 5,288 | 5,289 |
| 2 | 5,642 | 5,642 |
| 4 | 6,350 | 6,350 |
| 8 | 7,767 | 7,766 |
| 16 | 10,598 | 10,598 |
| 24 | 13,430 | 13,430 |
| 32 | 16,262 | 16,262 |

All values are CPU clocks through the call and common RAM return.
The earliest observed 16-to-32 difference is 5,664 clocks, or
59 serial periods, on both boots. The 0-to-16 difference is
5,663–5,664 clocks. These differences support 354 clocks per added
instruction for the post-boot zero window.

The first eligible modeled return for opening residue `p` and
length `n` is the 96-clock ceiling of `p + 4934 + 354*n` relative
to the anchor. The 0-, 16- and 32-word reverse arms reach the
earliest modeled returns at residues 58 and 59, where the closing
edge advances by one full period. Across both orders every fetch
return lies on the grid. Later visits can take up to two additional
periods in these captures, including in the RAM-only control.
Every signed same-phase contrast is retained separately from the
earliest-return analysis.

Cached ALU calls take nine CPU clocks. Cached calls with one
dependent zero-window LW add 352–358 clocks. The two-LW arm adds
704–715 clocks, with the same 352-clock minimum per LW/use slot
as PRR1. The fetch result supports the 354-clock post-boot rate
in the cited native probes. The pre-boot fetch rate and source of
the BCD1 timing difference remain open.

The initial scout and instrumented setup did not return raw
packets. The instrumented attempt stopped before entering the
warm caller. Draining and acknowledging each direct PIF RAM
store before a subsequent access restored the RAM-only rehearsal
and complete sweep. The old ROMs and transcripts, the corrected
rehearsal, the reciprocal ROMs and packets, raw phase comparisons,
and the legacy holdouts are under
`Accu64Validation/runs/pif-zero-window-fetch-b895c735430a-scoped/`.

### PZF1 exact closing phase

The original two console packets closed on the PIF RAM reference
grid for all 768 fetches per order. Ares `9978296ecc9b` with
`N64_TRIAL_SP_FETCH_RI=1` passed the old grade with all 768 fetches
per order one CPU clock early relative to the grid. The stricter
host decoder passes both original console packets and rejects both
retained ares packets. A host mutation also moves every fetch in a
valid packet one clock early while leaving its return above the
latency floor.

The fixture now acquires a blank VI line after the quiet interval
and checks horizontal clearance for all four Count triplets.
PRR1's matched horizontal-period experiment measured both one-
and three-clock displacement with the pixel type off, so moving
both endpoints away from the horizontal edge makes an exact
serial grade possible without folding those displacements into it.

Both direct SC64 cold boots passed all 1,056 visits with the exact
grade. Both retained all 96 realized phase residues per arm. The
smallest horizontal clearance was 644 Count across all brackets,
697 Count for the anchor close and 742 Count for the call close.
Forward recorded 666, 96 and 6 fetches with zero, one and two
additional serial periods. Reverse recorded 670, 94 and 4.
The earliest 16-to-32-word difference remained 5,664 CPU clocks
on both boots. Each order took about 2.4 seconds in the guest.

The version 2 packets, exact ROMs, old-packet comparisons and
PRR1 and compact Default holdouts are under
`Accu64Validation/runs/pif-fetch-close-phase-57b1fe3db49a-scoped/`.

## PRS1 PIF RAM return stamps

[#4178](../memory-map.md#count-stamps-inside-a-pif-ram-return)
adds an interior Count read to the zero-prefix PZF1 return. The
dependent PIF RAM read establishes the reference. The opening and
closing triplets, a fresh RI BANK bracket and blank VI line clearance
separately check the sample geometry.

On original hardware the cached close is exactly at residue zero
modulo 96 after accounting for the landing gap in every PIF arm.
The cached controls take 5 CPU clocks for the tagged and delay-slot
arms and 7 for the straight-line arm, plus the programmed gap.

| PIF stamp position | Anchor half 0 alternatives | Anchor half 1 alternatives | Common pair |
| --- | --- | --- | --- |
| JR delay slot | (94, 2) or (95, 1) | (95, 1) or (0, 0) | (95, 1) |
| Straight-line MFC0 before JR | (92, 4) or (93, 3) | (93, 3) or (94, 2) | (93, 3) |

Each pair gives the interior phase and the remaining CPU clocks after
removing the programmed gap. The ROM requires the common pair to be
consistent with the recorded Count. A single capture still has
one Count tick of resolution at the interior tap.

The scoped ROMs reject a one-clock-early PIF close in 672 visits
per reciprocal order and 28 in Default. Moving the interior value
one Count early rejects 576 visits per full order and 24 in Default.
The grade accepts an additional whole serial period when moving
the interior and cached endpoints together within the aperture.

The same-ROM ares and Mupen64Plus comparisons retain the early
close across the three landing gaps and match the cached controls.
The emulator's delay-slot phase alternatives include the hardware
position 95 and the one-clock-early position 94, so the emulator
side of the split remains ambiguous. For the
straight-line read, the emulators leave thousands of CPU clocks
between the interior and cached stamps. Hardware leaves two or
three after removing the gap. That difference survives the
landing-gap change and makes the observable placement of the
straight-line stamp an independent emulator discriminator.

## PWS1 posted SP stores between PIF ROM reads

Direct SummerCart64 NTSC Expansion Pak boots passed all 180 visits
in both #1286 orders. The sampler uses the
closing Count triplet of a settled PIF RAM read to set the SI
reference. All anchor closes stayed on the same 96-CPU-clock grid.
The six opening cuts extend from 1152 to 1157 CPU clocks after the
anchor close. Both VI windows are empty. The RI bracket opened
259–261 Count after the upper horizontal-edge tap and closed
within 2,334 Count of the lower tap, with the same BANK and refresh
enabled throughout.

| Independent slots before second LW | NOP at opening phase 0 | Early IMEM or DMEM SW extra | Late IMEM or DMEM SW extra |
| ---: | ---: | ---: | ---: |
| 0 | 719 | 6 | 0 |
| 1 | 718 | 6 | 0 |
| 2 | 723 | 0 | 0 |
| 3 | 722 | 0 | 0 |
| 4 | 721 | 0 | 0 |
| 5 | 721 | 0 | 0 |

Totals and differences are CPU clocks. Subtract the opening
phase from the NOP total. The same-phase store contrast stays
constant across all six openings. Two independent slots recover
the six-clock turn in both banks. The late controls still
complete their stores and leave both guard words intact.
These are data-read observations from the post-boot zero
window. The pre-reset BCD1 instruction-fetch ordering remains
an independent question. Both pinned ares candidates,
`8ad5203be697875f96a92457557bae63d579caa8` and
`d79efa2dc0577f4ca480d90eaa662cb6aed92074`, matched all
180 cells in both orders with `N64_TRIAL_SP_FETCH_RI=1`.

The optional JR delay-slot prototype ran one verified zero
instruction before the marked PIF RAM return. The NOP and
both store arms completed all 96 phase cuts in each order.
The NOP return itself sometimes took an extra 96-clock
period, and the same-phase store differences agreed across
orders at 64 of 96 IMEM phases and 68 of 96 DMEM phases.
The prototype's staircase remains observational. Its ROMs,
patch, raw taps and phase differences are in the same archive.

The compact Default row passed at 31.351 ms. The addressed
request SHA-256 is
`bf9108c309ac9e53f757c0c745ddd83dc737422c16c6855fc8665a83c9d0b4a1`.
The ROMs, raw phase observations, and holdout receipts are in
`Accu64Validation/runs/pif-word-sp-store-turn-f962381bdd29-scoped/`.
[Fixture and decoder](../memory-map.md#posted-sp-stores-between-pif-rom-reads)

### PWS1 fixed-distance store positions

The archived reciprocal scopes used `0x07` and `0x08`. On main,
use `0x0b` and `0x0c` for the same PWS1 visits. The scopes keep the two LW PCs at
`0x8020f188` and `0x8020f1a4` and the closing triplet at
`0x8020f1b0`. Both loads return zero. The SP bank guards, the
RDRAM guards and the original words pass in both orders. The two
blank VI windows and the PIF RAM close retain the same physical
references as the short sweep. The bracket stays inside one line
with automatic refresh enabled and matching RI BANK reads.

| Store position | Either SP bank, extra CPU clocks | KSEG1 RDRAM, extra CPU clocks |
| --- | ---: | ---: |
| Before first LW | 0 or 6 at phase 0, 6 at phases 1–5 | 18 at phases 0–4, 24 at phase 5 |
| Slot 0 | 0 | 12 |
| Slot 1 | 0 | |
| Slot 2 | 0 or 6 | |
| Slots 3–5 | 6 | 18 |
| After both reads and their dependent OR | 0 | 0 |

The NOP interval is `722 − phase` CPU clocks. Add the matching
column to get each absolute interval. The SP recovery boundary
is around slot 2. Both state variants occur with the same timed
PCs and with the same SI opening in each order. When slot 2 costs
a turn, the pre-first phase-zero cut also costs a turn in both
banks. Those 14 timing cells are observational. The ROM scores
the other 124 timing cells and checks data, phase and restoration
throughout. The DPC read-return reference is acquired separately
with quiet video, before the fixture's scanline and SI anchors.
The four qualified boots saw SI anchor residues 0, 3, 3 and 2
relative to the DPC reference in A/B/B/A order. Only the last
boot took the extra turn in all 14 boundary cells. The observed
split is consistent with a relative phase modulo three.

A store immediately after the first LW recovers while a later
store loses a turn at the same second PC. With two slots left
after the store, the short sweep recovers and the fixed-distance
late store loses a turn. The RDRAM control already costs two
turns at the first interposed slot. These intervals constrain
the store-to-demand schedule. They contain no direct observation
of store acceptance or either read-return edge.

Both original short-sweep selectors remain independent holdouts.
The exact ROMs, raw receipts and per-cell table are in
`Accu64Validation/runs/pif-word-store-position-80bf76b419c0-scoped/`.
[Fixture and decoder](../memory-map.md#fixed-distance-store-position-sweep)

### PWS1 SI-to-DPC residue crossover

Eight direct SummerCart64 cold boots each passed 172 fixture
visits and 124 timing-control visits. The first A/B/B/A boots
measured SI anchor close residues 5, 2, 2 and 5 relative to the
DPC reference. Each added six CPU clocks to all 14 boundary
cells at both line ages. The four independent held-out boots
measured 3, 0, 0 and 3 and recovered the turn in all 14 cells.
Those later boots did not sample the displaced state again,
and neither group reached residue 1 modulo three. The ROM
retains the vectors as observations.

The SI anchor issue moved by the selected one to five clocks
from the independent rehearsal stamps. Across the full matrix
each boot saw all six issue residues on its unchanged 96-clock
closing grid. The independent DPC witnesses before and after
the block agreed in phase. The RI aperture opened 259–261
Count after the line tap in the early block and 603–604 in
the late block. Both ages sampled both BANK levels while
keeping each measured interval inside one line with a matching
BANK at its ends. The vector followed the measured closing
residue across these controls. A live transition inside the
aperture and other boot state remain outside this comparison.

Both exact native replays retained all 172 visits. Both add
six extra CPU clocks at SP slot 1 and miss six clocks at RDRAM
slot 3. Ares also adds a turn to the complete boundary vector
at residue 3, where hardware recovers. Mupen's boundary vector
falls at residue 1, without a matching physical sample.

The packets and per-cell data are in
`Accu64Validation/runs/pif-word-store-residue-cf0328a025e1-scoped/`.
[Fixture and decoder](../memory-map.md#si-to-dpc-residue-crossover)

### PWS1 Default posted-store turn

Original NTSC hardware passed all 42 #4010 visits in each of the
two reciprocal cold orders through the common test trampoline.
Both captured the six opening offsets on the same 96-clock SI
grid. The DPC-relative SI anchor close reached residue 0 in the
forward run and residue 5 in reverse. Both sampled both BANK
levels, with each refresh bracket opening 259–261 Count after the
line tap. The absolute and signed intervals, returned values,
guards and restoration all matched. The unselected release ROM
passed the compact USB dispatch in 103.313 ms.

The first full Default run exposed an inherited SI DMA error latch
from earlier busy-rejection tests. The draft rejected status `0x08`
before any timing visit. A matched run of #4010, #501, then #4010
isolated the cached sampler's admission check after the fixture's
entry check was repaired. The final ROM passed all 42 visits on both
sides of #501. Each visit preserved the inherited SI status and
gave the same timing and guard results.

The full cold Default report matched all 1,731 prior verdicts by
ID against the passing `4d175c7c` receipt and added a passing
#4010 row. The suite had 265 expected skips. A same-boot warm
dispatch captured all 42 passing visits with SI_STATUS `0x08`
and DPC-relative anchor close residue 3.

The #1286 holdouts passed 180 visits per selector at `0x05` and
`0x06`, 138 at `0x07` and `0x08`, and 172 at `0x09` and
`0x0a`. The outcomes agreed in reciprocal order for every pair. In these
archived captures, the position pair used `0x07` and `0x08`.
The landed position pair uses `0x0b` and `0x0c`.

Diagnostic replays of #4010 at startup settings 0–3 completed all
42 visits with timing failures only. At every setting, both
emulators add six CPU clocks to SP slot 1 in DMEM and IMEM and
miss six clocks at RDRAM slot 3. Both the absolute readings and
same-offset NOP contrasts show the errors. Mupen also misses six
clocks at RDRAM slot 0 at settings 1 and 2. The replay used the
archived Mupen core and plugin hashes and a rebuild from the
archived Ares source revision. The Ares executable hash differs
from the archived binary. The ROM, packets, and per-visit
comparison are in
`Accu64Validation/runs/pif-posted-store-default-4eea2d3ae02c-scoped/`.

[Fixture and decoder](../memory-map.md#default-posted-store-turn)

### PWS1 independent store cuts

The forward and reverse #1286 scopes each passed 84 visits on
original NTSC hardware. Both cold packets measured SI close class
2. The two demands stayed at `0x8020f188` and `0x8020f1a4`.
The regular phase-zero first demand is nominally 1,153 CPU clocks
after the SI anchor. The two prelude schedules share a nominal
1,154-clock first demand and move the store between its two
preceding slots.

The class-0 scout recorded 722 CPU clocks for both dry preludes,
722 for an earlier SP store and 728 for a later one. Its guest
flagged the draft's expected opening, which was one clock early.
The preserved Count triplets, store readbacks and guards establish
the actual aperture. Both original-console close classes measured
a six-clock step between SP slot 1 and slot 3. Moving the
independent instructions placed slot 2 on the zero side in class 0
and on the six-clock side in class 2. The RDRAM slot-1 and slot-2
cuts both measured +18 at each opening in both classes.

PI_STATUS took 28 CPU clocks at one pair of Count-half openings
and 27 at the other four. The two PI sweeps and both DPC witnesses
identified the same RCP residue before and after each block. The
gate measured all three CPU/RCP classes in each sweep. The physical
SI anchor closed in classes 0 and 2. Both witnesses use CPU Count
and a register-return path through the RCP, leaving the physical
class-1 close unresolved.

The same-boot comparison passed both 84-visit orders in class 2
and gave identical per-cell intervals and signed contrasts. #4010
passed its 42-visit compact control in 118.021 ms from USB RUN to
test end. The existing #1286 selectors `0x09`–`0x0c` passed
their reciprocal holdouts.

The manifest-pinned Ares and Mupen replays each completed all 84
visits in both orders with timing failures. Ares measured class 0
and returned SP slot 2 and the earlier SP prelude six clocks late.
Its RDRAM slots 1–3 were six clocks early. Mupen measured class 1.
The ROM retained its new cut timings as observations and caught
the established SP slot-1 and RDRAM slot-3 errors. Both engines
reproduced those independent errors in the #4010 control orders.

The ROM, raw packets, and archived prediction check are in
`Accu64Validation/runs/pif-store-boundary-clock-5a1d2aca910c-scoped/`.
[Fixture and decoder](../memory-map.md#moving-a-store-across-cached-instructions)

### PWS1 register-store turn

The #1286 register selectors run 146 visits per order on the NTSC direct-boot
fixture. The two loads remained at `0x8020f188` and `0x8020f1a4`, and the
closing Count taps remained at `0x8020f1b0`. The display was stopped after
an empty field. With VI_CURRENT stationary, the sampler acquired a fresh
RI BANK bracket for every visit. The SI RAM close and independent DPC
and PI references identify the physical issue phase at the opening.

Both VI_INTR and halted SP_PC followed the DMEM control. Four independent
instructions before the second load gave zero excess. Two, one, or zero
gave exactly six clocks. At three instructions, the class-0 reverse
crossover gave zero and the class-2 forward crossover gave six at every
opening. At the first load, the immediate predecessor also changed by
six between those classes at phase zero. Openings 1–5 gave six in both
classes. A store after the dependent consumer added zero.

The fourteen marker visits in each order verified the written value in
the same slot as the idempotent write. The ROM checked both zero results,
the interrupt and DMA state, and restoration. The draft with a VI_CURRENT
poll stopped before the first load and was replaced with the BANK-based
aperture. The two unobserved boot packets were reproduced using the
manifest-pinned Ares and Mupen builds. They matched the archived passive
packets byte for byte. On the new scopes both emulators selected
class 0. Both added six clocks at three and four independent slots
for the register writes, where the class-0 console and the emulator
DMEM controls all measured zero. The ROM reported timing failures in
34 visits per Ares order and 36 per Mupen order, including the marker
visits. The findings apply to data requests. Opcode fetch has a separate
fixture.

The raw timing packets, emulator comparisons and held-out PWS1 captures
are in `Accu64Validation/runs/pif-register-to-rom-turn-1ac6f775d878-scoped/`.
[Fixture and decoder](../memory-map.md#posted-vi-and-sp-register-stores-before-pif-data-reads)

## PWR1 RDRAM row priming

Selectors `0x0f` and `0x10` exercise 1,224 visits per order on
the NTSC direct-boot fixture. The guarded DPC and independent
PI_STATUS references identify the SI anchor close class. Every
comparison uses the same one of six openings relative to the
PIF RAM close. The cached sampler prepares the target row and
runs the selected prime after acquiring the blank scan-line
bracket. From the prime through the closing stamps there is
no stack traffic. Equal RI BANK observations exclude a
transition within the aperture.

The direct target read measured 43–44 CPU clocks after a
same-row or other-bank read. The same-bank conflicting
read measured 51–52. A write to that conflicting row added
three more clocks. These controls use the first LW PC and
independently witness the row state.

The slot-zero posted-store excess and the first added delay
where it disappeared were as follows, in CPU clocks.

| Prime | Excess with zero added delay | First cut at zero excess |
| --- | ---: | ---: |
| Same-row read | 6 | +4 |
| Same-bank conflicting read | 12 | +10 |
| Same-bank conflicting write | 18 | +16 |
| Other-bank read | 6 | +4 |

The PIF reply recovered before the independent RAM follower
reached its settled row-hit timing. In SI close class 2, the
conflicting-read PIF contrast was zero at +10 clocks. The
RDRAM follower still took three more clocks than the matched
settled row-hit control. With the conflicting write in SI
close class 0, PIF recovered at +16 and the RDRAM follower
still took two extra clocks. The two reply brackets establish
separate recovery edges. They leave the internal write
retirement instant unresolved.

The ROM checks the absolute dry apertures, the signed
PIF contrasts in measured classes 0 and 2, and the fully
drained PIF controls. It also scores the direct row witness
and the RAM follower in class 2 and at the 0, 8, 16 and 64
clock cuts in class 0. Early PIF and RAM follower timing
in class 1, and the finer follower cuts in class 0, remain
observational. All visits retain the same device, refresh,
opening, and guarded word checks.

Both original-console orders passed all 1,224 visits. The forward
order measured close class 2 and the reverse order measured class 0.
Both PWS1 holdouts `0x0d` and `0x0e` passed 84 visits. Compact
Default passed in 38.096 ms for #1286 and 122.536 ms for #4010.

The pinned Ares and Mupen observers both completed the scope with
timing mismatches. Ares measured a +12-clock slot-zero excess for
all four primes. Mupen measured +6 for all four. With the later
ordering trial, Mupen measured +12 for the two row-hit primes and
+24 for both conflicting primes. The console distinguishes the
read and write conflicts at +12 and +18.

The ROMs, packets, and native comparisons are archived in
`Accu64Validation/runs/pif-store-row-drain-7e6098710102-scoped/`.
[Fixture and decoder](../memory-map.md#rdram-row-priming-before-a-pif-rom-read)

### PWR1 anchor spacing and short store gaps

The `0x11` and `0x12` scopes cover 1,320 visits apiece.
For each of six spacings before the independent PIF RAM read,
the reciprocal calibration captures saw all six
DPC-referenced opening phases. In the same-row dry control the
RI-to-anchor stamp separation moved by the programmed five clocks
across the sweep, within the half-Count uncertainty of the RI stamp.
The anchor closed in class 0 or 2 on each boot and stayed in
that class through all six spacings. Class 1 remains unwitnessed
on original hardware.

At slot zero, the same-row and other-bank primes added six
CPU clocks to the PIF reply at +1 and +2. The contrast was zero
at +3, where the dry return moved one SI turn later. The
conflicting read and write still added six and twelve clocks at
+3. The independent RAM follower was three clocks later than
its matched dry control at +3 for all four primes. In class 0,
the conflicting follower contrasts at +4, +10 and +14 were
+3, −3 and −7 CPU clocks for both the read and write primes.
These compare to the same prime's no-store arm. The console
agreed with the existing separate RAM-return prediction at all
three cuts. The new +1, +3 and +5 follower cuts were also
checked in classes 0 and 2.

The v6 ROM checks the phase-invariant PIF return contrasts
in every class, including +12 clocks at slot 3 for both
row-hit primes. It keeps the RAM follower timing and the
two phase-sensitive row-hit PIF boundaries observational
in class 1. The decoder reports actual per-class timing
coverage and the phases and close classes at each anchor
spacing. All visits continue to check the same physical
aperture, SI state and payload guards.

The archived Ares and Mupen class-1 packets passed the
previous grade with a +6-clock slot-3 contrast for both
row-hit primes. The invariant check rejects 12 visits
from each packet, with both conflicting primes agreeing.
Both scored v6 orders passed 1,320 visits in class 0.
The class-2 calibration uses the same timed layout and
confirms every short-gap prediction before that class was
enabled for the new cuts. The existing `0x0f` and `0x10`
layouts and PWS1 `0x0d` and `0x0e` holdouts are retained.

Exact ROMs, the class-2 calibration and native packets are in
`Accu64Validation/runs/pif-store-anchor-grades-ce4e6dfafb39-scoped/`.

[Fixture and decoder](../memory-map.md#anchor-spacing-and-short-store-gaps)

## PZT1 timer EPC before the PIF RAM return

#1286 PZT1 targets a verified 16-word zero suffix and the
existing two-word RAM marker. Both orders use the settled
last-word PIF RAM read as their SI reference. The timer
deadlines refer to the last cached opening triplet, and
another pair of cached taps identifies the Count half just
before JR. The first handler Count comes from the general
vector's delay slot. RI samples just before launch and
after that first handler tap agree, and the observed
launch and first handler tap fit the same blank line.

Both scored orders passed all 661 visits. They opened
on opposite Count halves at phase 0, and all observed
timer exceptions arrived before the resident return.
The minimum clearances from a VI line boundary for the
opening RI tap and the handler Count were 1,078 and 541
Count respectively.
Both RI BANK values occur in the scored visits.

The coarse captures locate the timer EPC changes within
the suffix. The final schedule brackets word 2→3, 3→4,
and 4→5 with adjacent Compare values over all six opening
cuts. The table gives the first Compare offset that
selects word 3 in the NOP arm, in Count ticks after the
last opening stamp. The orientation is the measured
launch half for opening 0. The halves alternate within
each six-cut group.

| Orientation | Opening 0 | Opening 1 | Opening 2 | Opening 3 | Opening 4 | Opening 5 |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 719 | 719 | 718 | 718 | 717 | 717 |
| 1 | 719 | 718 | 718 | 717 | 717 | 716 |

Both IMEM and DMEM stores in the JR delay slot shift each
transition by three Count ticks, or six CPU clocks. In
each arm consecutive transitions are 177 Count ticks
apart, or 354 CPU clocks. The register sham and the
mid-edge store after returning to resident code match the
NOP threshold. The intermediate scout that used only one
orientation's formula failed at the other orientation's
threshold. The final ROM grades the two cases separately.

The cached NOP stream moves forward two EPC words per
Count tick with a one-word difference between launch halves.
Its first handler Count is three Count ticks after Compare.
The uncached halted-SP control holds EPC at word 10 across
three adjoining deadlines. No interior EPC sets BD. The
handler clears IP7 and resumes the saved EPC. These timings
constrain instruction progress at exception entry in the
post-boot stream.

Pinned ares `8ad5203be697875f96a92457557bae63d579caa8`
and `d79efa2dc0577f4ca480d90eaa662cb6aed92074`
complete all cases with the timer and return witnesses.
Their EPC transitions fall outside the hardware's exact
brackets. Pinned Mupen
`a707d6a90ecf72160b4f23b7a2058a734dda179c` reaches
the marked RAM rehearsal return with an opening one CPU
clock later than the required anchor offset. The ROM
stops the sweep at that phase guard.

The addressed request SHA-256 is
`4ebcfbe4a90507ff7c9b0dfac845feeee039386eb0de1b6865aefed6364d3eb7`.
The reciprocal ROMs, all raw samples, restoration state,
and conditional edge intervals are in
`Accu64Validation/runs/pif-zero-timer-progress-49c9fede9ea4-scoped/`.
[Fixture and decoder](../memory-map.md#timer-epc-before-the-pif-ram-return)

## PZT1 data read to instruction fetch

Both #1286 selectors `0x13` and `0x14` passed 661 visits
on direct NTSC console boots. Each captured 108 adjacent
Compare brackets across both Count halves. The four data
and register edges are at zero-based EPC words 2→3, 3→4,
4→5 and 9→10. The PIF RAM read anchors each six-phase sweep.
At the late edge the first handler stamp stays inside the
same blank line as the late RI read. The launch and handler
observe the same BANK state.

The cached JR is at `0x8020f3d8`. The LW can use either
of the two preceding instruction slots or its delay slot.
Every data arm returned zero. The marked RAM return, the
guarded SP targets, PIF RAM state, and original CPU state
passed their checks.

| Placement of LW | Phase 0 | Phase 1 | Phase 2 | Phase 3 | Phase 4 | Phase 5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Two instructions before JR | 348 | 354 | 354 | 354 | 348 | 348 |
| Immediately before JR | 354 | 354 | 354 | 354 | 348 | 348 |
| JR delay slot | 354 | 354 | 354 | 354 | 354 | 354 |

The table gives the paired EPC displacement in CPU clocks
from the register-only arm. Every row holds at all four
edges. The delay-slot LW costs one complete serial word
turn across all six openings. Earlier slots recover one
six-clock service step at the listed openings. The SP
store control shifts the middle crossing by six clocks.
The two cold orders both measured the first Count half at
phase zero and the other half at phases 1, 3, and 5.

The pinned Ares observer completed the same ROM and
reproduced the relative LW and SP-store shifts. Its
absolute EPC was one or two words farther into the suffix
at the matching deadline cuts. Pinned Mupen reached the
RAM-only marked return one CPU clock late at the opening
and stopped at the exact phase check, before the EPC sweep.
The relative shifts constrain the data-to-fetch turnaround
independently of the absolute exception delivery discrepancy.

The original PZT1 selectors `0x07` and `0x08` also
passed all 661 visits per order. The #1286 compact Default
dispatch passed in 35.057 ms.

The source ROMs, raw packets, archive audits and observer
records are in
`Accu64Validation/runs/pif-data-to-fetch-4f498b6a7b1d-scoped/`.
[Fixture and decoder](../memory-map.md#locked-window-data-read-before-instruction-fetch)

## PZT1 register store to instruction fetch

Both cold #1286 selectors `0x17` and `0x18` passed all 641 visits and
42 middle transition brackets on original NTSC hardware. The forward
sweep measured SI close class 0 and opened in Count half 1 at phase
zero. The reverse sweep measured class 2 and opened in half 0.
The cached JR remained at `0x8020f3d8`. BANK brackets were 30–32 Count
wide. The first handler tap stayed at least 282 Count from the
following BANK edge under the measured period.

VI_INTR and halted SP_PC matched the DMEM positive control. The
delay-slot store added six CPU clocks at every opening. Two slots
before JR it added six at openings 1–3 and zero at openings 4–5.
At opening zero the same placement added zero in class 0 and six in
class 2. The four marker visits per order verified delivery and the
checks covered register, scratch, timer and vector restoration.

The first scout retained its near-BANK observations. The qualified
aperture moves the launch 240 Count earlier by whole SI periods. The
first scored class-0 reverse packet exposed unsigned reduction of a
negative Count distance in the relative grade. Its raw transitions
matched the physical prediction. The repaired grade uses the
nonnegative span and compares the actual Count halves separately.

Both pinned Ares builds reported the absolute middle transition at
words 5→6. The console reported words 3→4. Ares a498 also added a
second six-clock turn for the register delay-slot stores at
openings 2 and 3. The a503 relative displacement matched the DMEM
control in all six openings for both placements. Both pinned Mupen
builds retained every row and delivered their timer exceptions at
the resident return, leaving the middle EPC transition unresolved.
The earlier PWS1 data controls reproduced 36 timing failures per
order on m502 and passed all 146 visits per order on m503.

The earlier #1286 selectors `0x07`, `0x13`, `0x14`, `0x15` and `0x16`
passed their console holdouts. The #1286 compact Default row passed
in 52.513 ms from USB RUN to test end.

The ROMs, raw packets, repair diagnosis and native comparisons are
in `Accu64Validation/runs/pif-register-fetch-edges-3f9cabb38467-scoped/`.
[Fixture and decoder](../memory-map.md#posted-register-stores-before-instruction-fetch)

## CPU opcode fetches and dependent loads in idle SP memory

Standalone ROM
`60eb02658da73a953d36193ab8f839713cc0b0a520e33d9f828f58931cd50b0e`
completed all 192 timed arms on each of two independent cold direct
SummerCart64 boots with an Expansion Pak and pinned libdragon
`e356bf3f56f7`. Each timed call has halted SP and no DMA BUSY or FULL
on both sides. PC, returned values and the authored code, data and
guard hashes agree across both boots. The VI format is off, AI is
disabled with length zero, and PI and SI are idle.

| Location | 128 extra opcodes, N64 Count | ares | Mupen | 64 extra dependent LW minus ALU, N64 Count | ares | Mupen |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cached RDRAM | 64 | 64 | 64 | 31–33 | 32 | 32–33 |
| Uncached RDRAM | 2,107–2,186 | 2,111–2,112 | 2,112 | 1,033–1,079 | 1,039–1,041 | 0 |
| SP DMEM | 1,917–1,922 | 1,342–1,344 | 64 | 895–898 | 640 | 928 |
| SP IMEM | 1,918–1,922 | 1,344 | 64 | 894–897 | 640 | 928 |

Silicon measures about 15 Count per additional opcode in either SP
bank. The long-minus-short SP fetch intervals are shorter by
573–580 Count in pinned ares `841f2315` and 1,853–1,858 Count in
pinned Mupen `7752523d`. The dependent word-load contrast adds about
14 Count per load after subtracting the arithmetic control. Its
signed offsets across the two banks are −258…−254 Count in
ares and +30…+34 in Mupen over 64 extra loads. Both native engines
pass the execution and idle-device checks. The raw Count markers,
per-placement aperture variation, and separate opcode and data
contrasts remain in the packet-backed report.

This qualification uses an idle post-loader guest. The separately
observed retail cold-calibration join and native absent-chip
instruction census motivate the aperture. The full IPL3 pass and
active RSP or DMA traffic retain their separate measurement scope.

Both cold default startup batches matched all 853 outcomes by ID
between main `bd317d3` and candidate `a673393`. Both reproduced
the known #1157 strict −808-byte opening. The default ELFs differ
only in the displayed revision.

The exact cartridge, two raw console wires, both pinned native
packets, signed comparisons and default startup batches are in
`Accu64Validation/runs/60eb02658da73a953d36193ab8f839713cc0b0a520e33d9f828f58931cd50b0e/`.

The original integrated ROM accepted any overlap between its visit
range and the reference band. One integrated DMEM opcode visit took
1,890 Count while other visits reached 1,920 Count. The packet passed.

The phase-scored successor checks each visit in the ROM. It uses the
same Count bands, a guarded DPC origin, and the measured refresh BANK
rise before each call. The cold Default capture retained 192 calls per
boot and sampled all six CPU/RCP phases. Both SP banks took 1,792 CPU
clocks for 64 additional dependent loads after subtracting the ALU
control. The cached and uncached RDRAM controls stayed in their
original bands.

The reciprocal mixed-code captures each passed 128 timed arms. The
same 64-load contrast took 1,725–1,731 CPU clocks with the code in SP
memory, approximately 27 clocks per added load against 28 with
cached RDRAM code. Opposite-bank minus same-bank comparisons ranged
from −6 to +3 clocks with DMEM code and −3 to +6 with IMEM code. Both
orders include zero. This bounds the bank-placement effect over the
whole measured ramp.

Both pinned native reference builds pass the forward mixed-code scope
at 1,728 CPU clocks in every placement. Their cached-code SP loads also
give 1,728 clocks, exactly 64 clocks below both physical Default boots.
Both builds complete the 192 Default calls and fail the timing grade.

The scored ROMs, original grade control, raw captures and request
revision are in
`Accu64Validation/runs/sp-halted-cpu-cadence-8229d7f02190-scoped/`.

[Fixture and decoder](../memory-map.md#cpu-opcode-fetches-and-dependent-loads-in-idle-sp-memory)

### Halted SP narrow-load timing

The original NTSC Expansion Pak console passed all 288 SNL1 visits
in each #4008 cold order. The guarded DPC origin and both Count halves
reproduce every measured duration from the forward scout. The opening
taps are 96–99 Count after the upper BANK bracket. The two uncached
instruction locations give identical timings at the same phase.

| Contrast, CPU clocks | DMEM or IMEM instruction fetch | Warm cached instruction fetch |
| --- | ---: | ---: |
| One load minus register move | 27 | 27 / 28 / 27 |
| Four loads minus register moves | 108 | 111 / 110 / 109 |
| Eight three-load iterations minus register loop | 648 | 679 / 680 / 680 |
| SB before one LBU minus LBU alone | 6 | 6 / 4 / 6 |
| SB in the eight-iteration loop minus the no-store loop | 48 | 47 / 48 / 47 |

The cached entries are listed in DPC residue order 0, 1 and 2, with identical
results in the other Count half. LB, LBU, LH, LHU and LW agree in
each of the first two comparisons. The SB writes the shifted word
`0xe5000000` and leaves adjacent words intact. The initial scout
retains the failed lane-preservation assertion and the observed word.
The revised grade checks the full shifted word as in #1262.

The pinned a352 and m353 baselines both match the register controls,
LW timing and returned data. Each fails 198 of the exact timing
checks. The uncached-code LBU costs 20 clocks in ares and 10 in
Mupen above the register control. With the preceding SB the native
contrast adds two and three clocks respectively, versus six on the
console. The eight-iteration DMEM-code SB/LBU loop is 193 and 432
CPU clocks shorter in the respective native runs. This uses the
post-loader fixture with the archived BCD1 block measurements as
separate evidence.

The Default row passed from the initialized menu in 93.797 ms from USB
dispatch to test end, including overlay loading and cleanup. The #1491
shared sampler holdout passed all 192 visits. The #2842 Count-destination
holdout also passed after its wrapper moved into the Count overlay.

The ROMs, exact packets and analysis are in
`Accu64Validation/runs/halted-sp-narrow-loads-e1207b9a30f7-scoped/`.
[Fixture and decoder](../memory-map.md#halted-sp-byte-halfword-and-word-load-timing)

### Halted SP store and following fetch

Both original-console #4008 cold orders (`4` and `5`) passed 132 visits
with identical timing and data at each of the six launch phases. Their
opening taps were 96–99 Count after the upper rising RI BANK bracket.

| Same-phase contrast, CPU clocks | NTSC console | ares 31e8b11f | Mupen 9d170df1 |
| --- | ---: | ---: | ---: |
| SB or SW over NOP with a register follower | 3 | 2 | 3 |
| Additional cost for immediate LBU to either word | 3 | 0 | 0 |
| Additional cost for LBU after two intervening slots | 0 | 0 | 0 |
| Same-word minus neighboring-word cost | 0 | 0 | 0 |
| Taken minus annulled for eight NOP delay slots | 240 | 240 | 240 |
| ADD.S over NOP for eight taken delay slots | 0 | 15 | 15 |
| ADD.S over NOP for eight annulled delay slots | 0 | 0 | 0 |

The original console and the two pinned native builds agree on the
returned values, full data words and branch-slot witnesses. The original
console takes 27 clocks for an isolated LBU over its matched register
control. The two native builds match that baseline in this fixture.

The scoped ROMs, raw packets and decoder output are in
`Accu64Validation/runs/halted-sp-store-fetch-7b67846b1739-scoped/`.
[Fixture and decoder](../memory-map.md#halted-sp-byte-halfword-and-word-load-timing)

## Halted SP posted-store distance

Both scored #4008 PSDT orders passed all 456 visits on direct SC64
NTSC Expansion Pak boots. The DMEM SW adds three CPU clocks to the
register follower. An LBU or LW adds three more at gaps zero and
one. That extra load cost disappears at gap two. The IMEM SW adds
nine clocks to the register follower and twelve to the zero-gap
load arm. The written word, unchanged neighboring word, and
other-bank operand give the same contrast for each width and gap.

The table gives the extra return clocks of a single SW over its
matching NOP path for each realized phase.

| Store bank and continuation | Two slots earlier | One slot earlier | Directly before JR | JR delay slot |
| --- | ---: | ---: | ---: | ---: |
| DMEM, cached | 3 | 4 | 0 | 0 |
| IMEM, cached | 9 | 9 | 0 | 0 |
| DMEM, DMEM stub | 3 | 3 | 3 | 0 |
| IMEM, DMEM stub | 9 | 9 | 9 | 0 |

The stored word and adjacent guards agree after the closing stamps.
Exact ares `69d6bd36` and Mupen `9d170df1` packets match the
functional data. Both miss the three-clock load interaction at gap
one. Both still charge the store directly before the cached JR and
the delay-slot store when the continuation is in DMEM. The full
guest grades count 252 and 138 timing mismatches per order.

Stock #4008 Default passes the original 288 SNL1 rows and all
456 posted-store rows. The initial USB dispatch took 166.644 ms.
A same-boot dispatch after #1491 took 154.955 ms and retained
the same timing and data outcomes. Earlier SNL1, SNF1 and both
SCT1 holdouts passed their established grades.

The raw packets, exact ROMs, and signed comparisons are under
`Accu64Validation/runs/sp-posted-store-distance-475a21e08da2-scoped/`.
[Fixture and decoder](../memory-map.md#halted-sp-byte-halfword-and-word-load-timing)

## SLL1 CPU store lanes in halted SP memory

[#4071 selectors 0, 1 and 2](../memory-map.md#cpu-store-lanes-in-halted-sp-memory)
ran on the original TAS-Mini NTSC Expansion Pak console with
SummerCart64 direct boot and four neutral controllers.

All 1,176 reciprocal visits and 12 compact visits passed their exact
data checks on TAS-Mini. The full matrix agrees through direct and
uncached TLB aliases. The fixture restored and verified the device
windows and TLB entry.

Aligned SD, SDC1 and full-mask SDL/SDR preserved the trailing word in
both SP banks. Partial SDL masks at offsets 1–3 and SDR masks at
offsets 4–6 wrote both selected words. The whole shifted SP words
differed from the byte-masked RDRAM controls at the relevant offsets.
The two canonical readbacks matched in every visit.

The in-ROM scorer rejected 66 full-mask writes that clobbered the
neighbor, 96 partial masks that lost their second word, and 320
substitutions of ordinary RAM lane handling at a mapped SP destination.
The specific m822 IMEM SD neighbor overwrite failed in eight
expanded visits and one compact visit.

The existing SNF1 #4008/4 holdout passed all 132 visits. The
ordinary-menu compact #4071 row passed in 35.344 ms from the USB command
to test completion.

[Scoped ROMs, exact readbacks, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-local-store-lanes-0aab3e2c54173-scoped/README.md>)

## Cross-bank SP store timing

Both scored #4008 STT1 orders passed all 1,104 visits on direct SC64
NTSC Expansion Pak boots. Both scouts agreed across all six phases.
The realized RI BANK ages covered 96 through 99 Count ticks. DMEM and
IMEM instruction issue gave the same durations and contrasts for each
matched store and follower. All four LW addresses agreed at each gap.

The single-store results are additional CPU clocks over the matching
NOP call. Gaps count intervening instructions before the follower.

| Store bank | Register follower, all gaps | LW gap 0 | LW gap 1 | LW gap 2 |
| --- | ---: | ---: | ---: | ---: |
| DMEM | 3 | 6 | 6 | 3 |
| IMEM | 9 | 12 | 9 | 9 |

One, two, and four consecutive IMEM stores added 9, 18, and 36 clocks
with a register follower and 12, 21, and 39 clocks with a final LW.
The eight-trip IMEM loop added 72 clocks in both follower arms
relative to their own NOP controls.

Pinned ares `eb7ba95c` and Mupen `ab12e638` matched all consumed values,
words, and guards. Both charged twelve clocks for the gap-one IMEM SW
and LW combination and 96 for the store effect in the IMEM loop with
LW. They matched the register loop's 72-clock contrast.

The exact ROMs, raw packets, and native comparisons are in
`Accu64Validation/runs/sp-imem-store-stream-845614147767-scoped/`.
[Fixture and decoder](../memory-map.md#cross-bank-sp-store-timing)

## SP load consumer spacing

Both scored SPU1 directions passed all 864 visits on direct
SummerCart64 NTSC Expansion Pak boots. The two scouts and both
scored directions agree at all six guarded DPC phases, for both
instruction banks and both LW banks. Each comparison retains an
overlapping RI BANK aperture. The guard, data and accumulating
XOR checks pass through the identical closing drain.

These are CPU clocks added by SW over its same-phase NOP
control, per trip. The two eight-trip forms have the same
totals, with the back edge landing either on SW or on its
immediately preceding NOP.

| SW bank | Register follower | Immediate LW consumer | LW consumer after SLL |
| --- | ---: | ---: | ---: |
| DMEM | 3 | 6 | 6 |
| IMEM | 9 | 12 | 9 |

At phase zero the single IMEM SW/LW call takes 614 clocks
with the adjacent XOR and 611 with the SLL first. The
respective NOP calls both take 602 clocks. The eight-trip
SW/LW calls take 2,777 and 2,753 clocks, with matching
2,681-clock NOP calls. The 24-clock loop difference follows
the consumer swap at fixed SW and LW PCs. It is the same
with either branch landing.

Native ares `5a384030` and Mupen `497d7c04` preserve every
word, guard and result signature. Both still add three
clocks to all 24 delayed IMEM SW/LW single shots and 24
clocks to all 48 delayed IMEM SW/LW loop shots in each
order. Ares adds a further clock to some loop shots and
has a few other one-clock differences. The archive retains
the individual residuals, including all branch-landing
pairs, for both engines.

The compact #4008 path passed with all 288 SNL1, 456 PSDT
and 96 SPU1 rows. The cold and post-#1491 warm packets
matched each timed value and result signature. USB
command-to-test-end took 182.709 ms cold and 175.011 ms
warm, both below the 200 ms budget. The raw compact
capture uses the same guarded DPC origin and checks the
opening at both Count halves in the selected residue.
The SP and VI claims restore device state after the test.
Both existing STT1 holdouts matched all 1,104 archived
timing and value tuples in their respective orders.

The addressed request SHA-256 is
`221c267697b9800d77143f02e0b0b76256edee9c8d8a46199aea804be6b1f836`.
The exact ROMs, original-console packets and native comparisons
are in `Accu64Validation/runs/sp-consumer-spacing-221c267697b9-scoped/`.
[Fixture and decoder](../memory-map.md#sp-load-consumer-spacing)

### Fixed IMEM load-consumer endpoint

#4152 CEP1 places three straight-line SW/LW groups at fixed IMEM
PCs. Swapping the independent shift with the dependent XOR selects
none, the first, middle, or last group alone, or all three groups.
The DMEM SW immediately precedes the LW. The IMEM control inserts
one independent slot between SW and LW. Each group uses a distinct
guarded word. HI and LO retain the first two loaded values, and the
accumulated result checks all three.

One independent slot moves from before the three groups to just
before the common SYNC and return, preserving total instruction
count and the three group PCs. The guarded DPC origin identifies
six measured openings, with both halves of the closing Count
determined by the closing triplet. A fresh rising RI BANK bracket
and closing RI read bound the quiet window. See the
[VR4300 User's Manual §4.3](https://hack64.net/docs/VR43XX.pdf#page=95)
for the load-delay condition.

| Three groups, either pad placement | CPU clocks at phases 0 and 3 |
| --- | ---: |
| Store-free control, either bank | 1136 |
| Active DMEM SW then immediate LW | 1154 |
| Active IMEM SW then LW after one independent slot | 1163 |

Subtract one CPU clock at phases 1 and 4 and two at phases 2
and 5. Close-minus-spaced is zero for every individual group and
for all three together. Both pad placements give the same closing
phase and absolute timing. The result excludes a one-clock first-use,
recurring, or last-use penalty in this fixture. The internal issue
event responsible for the older native mismatch remains open.

Reciprocal cold boots and cold and warm Default score all 240
timing cells. The scorer replay rejects a one-clock penalty for
any close DMEM use at all 48 applicable visits. A penalty restricted
to the first, middle, or last group fails 24 visits for each
model. A last-use penalty limited to one pad placement fails 12.
Exact packets, ROMs, and signed comparisons are retained in
`Accu64Validation/runs/sp-consumer-endpoint-cut-52f63508ae67-scoped/`.

## SP store timing after MULTU

Both #4008 STP1 selectors `0x0c` and `0x0d` passed all 480
visits on direct SummerCart64 NTSC Expansion Pak boots. The
independent MULTU, two-MULTU and dependent MFLO/MFHI arms agreed
with the multiply-free group at each store mask, in both orders
and on both Count halves. The in-group multiply-only contrast was
zero in the single group and the eight-group train. The HI/LO
readback verified the product `0x0282174a_83248e38` in every
multiply arm.

Each SW added 3 CPU clocks to DMEM or 9 to IMEM. In a pair,
the second store added the same cost as it did alone. Eight
copies gave a store cost of 24 clocks per DMEM position or
72 per IMEM position. The matched control with MULTU in the
JR delay slot added four clocks once at the end of either length
for every store mask and bank.

| Groups | Destination | Both NOP | First SW | Second SW | Both SW |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | DMEM | 605 | 608 | 608 | 611 |
| 1 | IMEM | 605 | 614 | 614 | 623 |
| 8 | DMEM | 1865 | 1889 | 1889 | 1913 |
| 8 | IMEM | 1865 | 1937 | 1937 | 2009 |

The table gives complete call durations in CPU clocks at RCP
phase 0, covering opening phases 0 and 3. Subtract one clock
at opening phases 1 and 4 and two at phases 2 and 5. Add four
clocks for the return-delay MULTU control. The #1491 sampler
uses the guarded DPC origin and brackets a BANK rise before
opening. Across the two orders, the opening bracket spanned
96–131 Count from that rise. The post-close RI read was within
1,255 Count of the rise, in the same refresh interval at
horizontal total 3093.

The enclosing triplets show where a four-clock contrast becomes
visible at the return boundary. The individual in-group fetch
intervals and SW issue phases remain unresolved. The
original-console totals provide a direct comparison for the
same-length cuts when investigating the earlier emulator trace
disagreement.

The compact Default #4008 row passed in 181.787 ms from
command to test end, below the 200 ms budget. Its SNL1, PSDT
and SPU1 capture passed. Both legacy STT1 and both SPU1 orders
passed and reproduced their archived timing and value tuples.

The addressed request and both scout matrices, exact ROMs,
raw packets and per-visit timings are archived under
`Accu64Validation/runs/sp-imem-store-phase-9b383a8dab23-scoped/`.
[Fixture and decoder](../memory-map.md#sp-store-timing-after-multu)

## Paired CPU reads from halted SP memory

The two #4008 SRP1 orders cover 384 visits each on direct
SummerCart64 NTSC Expansion Pak cold boots. The same absolute
timing table applies to adjacent loads and loads with one
intervening NOP, to the same word and the adjacent word,
and to data in either DMEM or IMEM.

| Groups | Both NOP | First LW | Second LW | Both LW |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 455 | 482 | 482 | 509 |
| 8 | 2135 | 2351 | 2351 | 2567 |

These are enclosing CPU-clock totals at opening phases 0 and 3.
Subtract one clock at phases 1 and 4 and two clocks at phases
2 and 5. The second load adds 27 CPU clocks per group,
the same cost as its slot-matched isolated load. The
interaction is zero in all cells. The eight-group holdout
also reproduces the 30-clock slope per added instruction in
the NOP control. The BCD1 response-spacing pairs motivated this
fixture. The timed calls establish the cost of these specific
LW sequences, while identifying the instructions that produced
the BCD1 trace would require opcode evidence.

Both scout orders and both scored orders agreed on every
clock and value witness. The #1491 sampler's opening bracket
spanned 96–131 Count from the rising BANK edge. The latest
post-close RI sample was within 1,572 Count of that rise,
before the next transition at H_SYNC 3093. The compact
Default row passed in 185.513 ms against its 200 ms
preflight budget. Its selected cold scope reproduced all
288 SNL1, 456 PSDT and 96 SPU1 visits. Both STP1 orders
reproduced all 480 archived timing and value tuples apiece.

The request SHA-256 is
`99224341320baed1163e962afe005bb91e781388dac2b5efe78d8db7d54a8dca`.
The ROMs, raw phase observations, original-console receipts,
and pinned native comparisons are in
`Accu64Validation/runs/sp-local-read-pairs-f033f7fc87ea-scoped/`.
[Fixture and decoder](../memory-map.md#paired-cpu-reads-from-halted-sp-memory)

## SP store turnaround across a CPU branch

The two scouting boots and two scored boots of #4008 SRTD
matched across all 2,496 visits per boot. Each of the four
branch routes has the same exact total for the matched
store position, bank, follower and opening.

| Groups | Register-only sham | LW sham |
| ---: | ---: | ---: |
| 1 | 785 | 812 |
| 3 | 1745 | 1826 |

These are enclosing CPU clocks at phases 0 and 3. Subtract
one clock at phases 1 and 4 and two at phases 2 and 5. The
six openings were 96–99 Count after the late side of the
fresh BANK bracket. The latest scored post-close BANK
read was within 1,243 Count of its early side, below the
2,048-Count guard at H_SYNC 3093.

The SW-minus-sham increment per group is normally +3 clocks
for DMEM and +9 for IMEM. The later SW slot adds another
three clocks for these load followers, for either read bank.

| Store bank | Gap from later SW to LW | Gap from LW to consumer with extra cost |
| --- | ---: | --- |
| DMEM | 0 | 0 or 1 |
| DMEM | 1 | 0 |
| IMEM | 0 | 0 |

The signed interaction after subtracting the straight-line
store increment is zero in every cell. The three-group
holdout reproduces both the base slope and each tested
store increment, including +18 clocks for later DMEM SW
with immediate LW consumption and +36 for the matched IMEM
store. This isolates the exercised redirect and first
follower shapes in halted SP memory.

Pinned native ares a395 and Mupen m393 reproduced all
functional witnesses, the six phase openings, and the
zero branch interaction in both orders. Each ROM flagged
72 timing failures per order. For later DMEM SW with one
gap before LW and one before its consumer, both engines
charged +6 clocks per group where the console charged +3.
The error appears in both single-group read banks and
increases by nine clocks in the three-group other-bank
train. All remaining absolute totals matched original
hardware, including every IMEM-store case.

The phase392 passive BCD1 trace showed 15,205 delay-slot
and 34,373 other IMEM stores issued from IMEM, each with a
39-clock interval to the next instruction in ares. Its
instrumented packet matched the parent byte for byte.
SRTD establishes no redirect contribution in these controlled
sequences and a separate DMEM follower-gap discrepancy.
The elapsed-time gap in the BCD1 boot remains open.

The compact #4008 guest row and six existing selectors
reproduced their archived outcomes. The first compact
USB measurement took 200.545 ms and the exact source-base
control took 202.308 ms. Both returned the same guest
verdict and capture tuples. Guest elapsed Count measured
145.244 ms and 147.661 ms respectively.

The addressed request, exact ROMs, original-console
packets and native runtime attestations are in
`Accu64Validation/runs/sp-redirect-store-turn-a24b0e4a202f-scoped/`.

[Fixture and decoder](../memory-map.md#sp-store-turnaround-across-a-cpu-branch)

## IMEM fetch targets after a pre-branch local store

#4151 PBW1 fixes the CPU SW, branch, delay slot, and common suffix
in IMEM. It compares a straight path and an untaken branch with
taken targets at the ordinary successor or after skipping one, two,
or sixteen words. A register sham occupies the SW PC in the control.
The near targets are adjacent and the far target has the same
alignment within its line as the ordinary successor. Target and
delay-slot signatures check the executed path. See the
[VR4300 User's Manual §4.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)
for ordinary branch delay-slot execution.

| Groups | Early sham | Later sham | DMEM SW minus sham | IMEM SW minus sham |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 665 | 695 | +3 | +9 |
| 2 | 1115 | 1145 | +6 | +18 |

Values are CPU clocks at opening phases 0 and 3. Subtract one at
phases 1 and 4, and two at phases 2 and 5. The later cut adds one
30-clock fetch. At both cuts and both lengths, every branch-minus-
straight comparison is zero in the store and sham arms. The cost
recurs with the second group. The experiment resolves the timing
consequences within this instruction sequence. Acceptance and
retention of an internal sequential fetch remain unobserved.

The guarded DPC origin selects the six opening phases, and the ROM
checks the realized closing phase from the independent closing
triplet. Both cuts remain within a fresh rising RI BANK bracket.
The ROM also checks both SP banks, code fences, path signatures,
and restoration. Both reciprocal cold orders and Default score
all 576 visits. The production scorer replay rejects the reported
SBD1 distance-one native timing pattern at all 72 applicable
visits, a DMEM store penalty appearing at the first skipped
fetch at 72, and a penalty appearing at the second skipped fetch
at 48. Exact ROMs, raw captures, and signed comparisons are in
`Accu64Validation/runs/sp-prebranch-target-window-067ef640b82a-scoped/`.

## Paired halted-IMEM stores followed by paired reads

Both #4008 SRI1 selectors `0x12` and `0x13` passed 384 visits on
independent direct NTSC SummerCart64 Expansion Pak boots. Both orders
reproduced the initial scouts' absolute clocks, measured Count halves,
final load words and memory values cell for cell. The scored ROM's
per-group accumulator confirmed both load values throughout each visit.
[Fixture and decoder](../memory-map.md#paired-cpu-stores-followed-by-paired-reads-in-halted-imem)

| Groups | Consumer | Both shams | Stores only | Loads only | Stores and loads |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | XOR | 1,145 | 1,163 | 1,199 | 1,217 |
| 4 | XOR | 2,765 | 2,837 | 2,981 | 3,053 |
| 1 | MULTU and product stores | 1,163 | 1,181 | 1,217 | 1,235 |
| 4 | MULTU and product stores | 2,837 | 2,909 | 3,053 | 3,125 |

Totals are CPU clocks at opening phases 0 and 3. Subtract one clock
at phases 1 and 4 and two at phases 2 and 5. The #1491 sampler opened
96–99 Count after the upper endpoint of the rising RI BANK bracket
using the guarded DPC origin. The latest post-close RI read occurred
1,812 Count after the lower endpoint, below the 2,048-Count limit
at H_SYNC 3093.

The store pair added +18 clocks per group and the load pair added
+54. The combined excess was +72 clocks for one group and +288 for
four, giving zero store-by-read interaction at each opening. The
just-written and unchanged addresses produced the same timing.
Immediate load use and equivalent independent work also timed
identically for XOR and MULTU. The product-store sequence added
+18 clocks per group across all four masks.

The archived BCD1 audit identified 11,121 groups with the store and
read pattern. Its ares and Mupen pins reached the first timestamp
13,355–13,373 and 14,795–14,813 Count earlier than the matching
original-console packets. The tested fixed-slot composition reproduces
the sum of the isolated instruction costs. The BCD1 first-timestamp
discrepancy remains open. [BCD1 scope](boot.md#cache-work-during-the-loader-pi-transfers)

The 480-visit STP1, 384-visit SRP1 and 2,496-visit SRTD holdouts
matched the archived timing and value tuples. The cold and compact
Default runs each reproduced all 288 SNL1, 456 PSDT and 96 SPU1
visits. The compact dispatch took 202.745 ms over USB and the guest
scope recorded 6,855,904 Count.

The request SHA-256 is
`d0afc303863dc611df726c8f1b79a4977b87093f267be5409087423993ba0151`.
The scored ROMs, per-phase contrasts, BCD1 audit and comparison with the
archived #4008 holdouts are in
`Accu64Validation/runs/sp-paired-store-read-interaction-d0afc303863d-scoped/`.

## Local load followed by a store in halted IMEM

Original NTSC Expansion Pak direct SummerCart64 boots passed
all 576 LRW1 visits per order in #4008 selectors `0x14` and
`0x15`. Both orders agree on the exact clocks and both Count
halves with overlapping BANK brackets. Each pair of sites
was tested at all six DPC-referenced openings. The opening
lands 96–99 Count after the upper rising BANK bracket. The
latest post-close RI read lands 1,255 Count after the lower
endpoint, within the 2,048-Count limit.

| Groups | Preceding LW | ALU | SW only | Primary LW only | Primary LW and SW |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | Off | 695 | 704 | 722 | 731 |
| 1 | On | 722 | 731 | 749 | 758 |
| 4 | Off | 1,685 | 1,721 | 1,793 | 1,829 |
| 4 | On | 1,793 | 1,829 | 1,901 | 1,937 |

Totals are CPU clocks at phases 0 and 3. Phases 1 and 4 subtract
one clock and phases 2 and 5 subtract two. The primary LW adds
27 CPU clocks and the SW adds 9 per group. The signed interaction
is zero at both gaps, whether the words alias or occupy separate
addresses. The preceding adjacent LW adds 27 clocks without
changing this interaction. The dependent SW and the equal-value
independent SW have the same duration. The same-address factorial
checks the old LW result and the distinct new SW value on every
group.

The passive ares and Mupen ledgers each attribute 96 CPU clocks
including instruction fetch to 3,022 adjacent local LW/SW pairs,
with 1,007 immediately preceded by a second LW. The controlled
totals support that local cost. In the distinct #1355/0x24
diagnostic, archived ares and Mupen pins still reach the first
pre-reset Count 12,635–12,701 ticks early across the two
original-console controls. The remaining boot residual is open.

Both SRI1 orders and the original #4008 compact Default check
are included in
`Accu64Validation/runs/sp-local-read-write-turn-c6f375662c23-scoped/`.
[Fixture and decoder](../memory-map.md#local-cpu-load-followed-by-a-store-in-halted-imem)

## SRM1 multiply overlap after halted-SP branches

#4008 SRM1 used selectors `0x14` and `0x15` in the submitted ROM.
Each passed 384 visits on direct NTSC SummerCart64 Expansion Pak boots.
The integrated ROM uses selectors `0x16` and `0x17`. The reciprocal scouts and
scored runs retained the same clocks, Count halves, data words and
route witnesses at each phase. Both scored runs restored the
original IMEM image and guarded data.
[Fixture and decoder](../memory-map.md#integer-multiply-on-the-first-sp-fetch-after-a-branch)

| Groups | ALU or MULTU, no SW | ALU or MULTU, with SW | SW minus sham |
| ---: | ---: | ---: | ---: |
| 1 | 1,415 | 1,424 | +9 |
| 2 | 2,135 | 2,153 | +18 |

The table gives CPU clocks for phases 0 and 3. Phases 1 and 4 take
one fewer clock, and phases 2 and 5 take two fewer. MULTU minus
the matched ALU block was zero for the straight line, the branch
to the sequential successor, the untaken branch and the distinct
taken target. All routes also showed zero change in that contrast
with a pre-branch IMEM store or an immediate dependent consumer.

The #1491 sampler used the guarded DPC origin and opened
96–131 Count after the rising RI BANK bracket. The latest
post-close RI read was 1,364 Count after its early endpoint,
within the 2,048-Count guard at H_SYNC 3093.

The archived BCD1 audit reproduced 11,121 arithmetic-class
instructions immediately after a branch delay slot before the
first timestamp, compared with 11,606 in both game controls.
The passive observer retained its parent BCD1 packet byte for byte.
The requested Mupen revision reached the first Count read
12,683–12,701 Count before the matching console. The controlled
multiply sequence preserves the SP fetch overlap under all four
routes. The BCD1 timestamp gap remains open.
[FXO1 instruction fetch and execution overlap](cpu.md#instruction-fetch-and-execution-overlap)

All 2,496 SRTD, 384 SRI1, and 462 FXO1 holdout visits matched their
archived timing and value tuples. The cold and compact #4008
Default each reproduced 288 SNL1, 456 PSDT, and 96 SPU1 visits.
The compact dispatch took 202.462 ms over USB and 6,832,017 Count
in the guest.

The addressed request SHA-256 is
`09fdf4864a1965736e1bc1406e2cdd53a3c420cc42ade6a2739842c0b55b1c10`.
The scored ROMs, holdouts, raw packets and signed
comparisons are in
`Accu64Validation/runs/sp-redirect-multiply-09fdf4864a19-scoped/`.

## SMX1 sustained mixed groups from halted IMEM

#4008 selectors `0x18` and `0x19` pass 576 visits each on
independent NTSC Expansion Pak ROM-direct boots. The sampled
CPU launches at `0x801a11b0` and returns at `0x801a11b8`, with
the body at `0xa4001100` and operands at `0xa4001f00`. The
scored rows check both product halves and their consumers,
trip count, data, original IMEM restoration, fixed launch timing
and both realized Count halves. The stock compact path keeps
its own guarded DPC Count origin and BANK brackets.

The shared rising-edge interior guard opens a paused and an
enabled arm without changing H_SYNC `0c15` or LEAP
`0c150c15`. VI is stopped and SP remains halted. Independent
idle cuts confirm high BANK before the forecast fall and low
BANK after it. A wider BANK bracket in the scout stopped its
visit before dispatch. The final launcher opens 2,513–2,517
Count after the upper rise stamp and checks the entire projected
fall interval against the hot triplets. Across the scored
captures the earliest and latest projected fall bounds are
+2,652 and +3,098 Count. The paused path reads refresh disabled
outside both ends of the timed call. The guard's post-store
stamp is 194–283 Count after the lower rise stamp. The longest
pause including restoration is 53,620 Count ticks, about
1.144 ms, followed by 45 ms with refresh enabled. The enabled
visits leave refresh on through the same scheduled boundary.

All 288 paused/enabled pairs in each traversal have intersecting
launch brackets. The landing Count delta is exactly
46, 46, 45, 46, 45 and 45 ticks at opening phases 0 through 5.
The quiet slopes below come from the 4-to-16 group difference
at each fixed form, route, delay-slot placement and phase.
The 128-group residuals in the final column use the independent
nominal instruction-cost model in the packet.

| Group | Nominal clocks per group | Paused 4-to-16 slopes | Paused 128-group residuals |
| --- | ---: | --- | --- |
| ALU | 720 | 719.75, 720, 720.25 | +3, +6, +9 |
| Two LW and two SW | 792 | 791.75, 792, 792.25, 792.5 | +3, +6, +9 |
| Same accesses with MULTU | 792 | 791.75, 792, 792.25, 792.5 | +3, +6, +9, +12 |

The table's 128-group residual sets cover each form across both
orders. The product-minus-mixed contrast at 128 groups ranges
from −6 to +9 CPU clocks in the paused visits. Extrapolating
the individual 4-to-16 fits to that length gives residuals
from −56 to +34 clocks because a short-cut change also moves
the fitted slope. The larger 128-group elapsed costs show
no sustained two- or three-clock increment per group. The
boot-time discrepancy before the first #559 Count remains open.

Outer durations differ across orders for 126 paused and 83
enabled visits. In 207 of these pairs the first changed raw
Count segment is between IMEM entry and the terminal stamp.
The other two first change during drain. For example, the
paused 128-group product loop at phase 1 takes 102,226 and
102,232 clocks. Its landing and drain remain 46 and 135 Count
ticks, and the interior changes from 50,931 to 50,934 ticks.
The enabled counterpart's interior stays at 50,929 Count,
and its drain changes from 137 to 135 with a three-clock
outer difference. The changed quiet interior intervals survive
removing automatic refresh. Their finer local service order
remains open. The ROM scores the exact landing and functional
controls and retains the body timing differences as observations.

Both a496 and m496 pass each exact 576-visit scope. Their paused
rows all follow the nominal instruction-cost model. The original
console's quiet residuals remain visible in the reciprocal and
native comparisons. The original #4008 compact scope passes all
288 SNL1, 456 PSDT and 96 SPU1 visits and records 147.279 ms
of guest time. The compact menu reports TIMING_MATCH in 204.963 ms
from USB dispatch to completion. SRI1 and SRM1 retain their
384-visit grades. Exact ROMs, packets, guarded openings, model
identities and interval comparisons are archived in
`Accu64Validation/runs/sp-sustained-mixed-imem-scoped/`.

## PSR1 product stores and return within IMEM

#4008/`0x1a` and #4008/`0x1b` run the same matrix in opposite orders.
The VR4300 calls a synthetic leaf from uncached SP IMEM while the RSP
is halted. The leaf executes MULTU, MFHI, its dependent SW, MFLO, its
dependent SW, and JR with an independent return marker in the delay
slot. The caller loads LO then HI and checks both results on each
return. It also checks the leaf link, the product registers, and the
number of calls. The ROM verifies both memory words independently,
checks the data and code canaries, and checks SP and VI restoration
after the shared cleanup.

All forms use the same addresses and image size. The matrix crosses
multiply and register producers with dependent and precomputed store
sources, and additionally selects each independent store separately.
The store-free register sham starts with the expected words in memory.
Other controls select a fixed J to the same reload address, delay the
first reload by one or two instructions, move JR one instruction past
the second store, or move a store from before JR into its delay slot
after producing LO early. The compact Default row runs the four
multiply-by-store-source cells at each of the six phases.

Cached RAM Count triplets enclose one or four IMEM calls and supply
every Count read. The conversion uses the VR4300 User's Manual
§6.3.3 and the J, JAL and JR instruction definitions describe the
redirect and link semantics. The shared Count gate uses the DPC
origin from guarded entry and verifies the phase at the last
opening stamp. After warming the complete RAM wrapper and its fixed
data lines, the shared BANK poll brackets a fresh rising edge. The
opening lands 320–400 Count later with refresh enabled and empty
scanout. The closing RI sample must still be in the same BANK window,
less than 2,400 Count from the earliest edge bound. The measured data
accesses are confined to SP IMEM. RI and RAM data accesses occur
outside the bracket. [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf#page=164)

The two hardware orders each pass 168 visits. The opening was
357–360 Count after the fresh BANK bracket, and the latest RI sample
was 2,324 Count from the earliest bracket bound. The exact enclosing
durations below are in CPU clocks. Each row repeats at phases 3–5.

| Form | One call, phases 0–2 | Four calls, phases 0–2 |
| --- | --- | --- |
| Principal and equal-length store arms | 977, 976, 975 | 3713, 3712, 3711 |
| Store-free register sham | 959, 958, 957 | 3641, 3640, 3639 |
| One extra instruction before JR | 1007, 1006, 1005 | 3833, 3832, 3831 |

The grade is exact for each visit. The store pair adds 18 clocks per
call in the register arms, and the extra instruction before JR adds
30 clocks per call. The multiply-by-dependence and return-by-dependence
contrasts are zero at every phase in this fixture. The per-phase
contrasts and one-to-four-call differences are retained by
[`tools/check_sp_product_store_return.py`](../../tools/check_sp_product_store_return.py).
The first #1355/24 BCD1 timing discrepancy remains open. The pinned
a498 and m502 replays each match all 168 timings in each PSR1 order.
The compact #4008 packet passes 288 SNL1, 456 PSDT, 96 SPU1 and
24 PSR1 visits. ROMs, raw packets and signed contrasts are archived in
`Accu64Validation/runs/sp-product-store-return-scoped/`.

### PSR1 first and recurrent IMEM returns

Selectors `0x1c` and `0x1d` independently bracket one, two, three
and four calls at all six original phases. Both use the original
JAL, JR, reloads, paired Count triplets and rising BANK window.
The two boot orders agree at all 168 coordinates, including
overlapping RI opening brackets. The 48 common visits also match
the original `0x1a` packet.

The matched single-store visits replace the other store with
an independent ADDU and preinitialize the omitted word. The
multiply sham replaces both stores. The register producers,
link, return count, memory reloads and guards retain independent
checks.

| Form | First-call contribution | Each of calls 2–4 |
| --- | ---: | ---: |
| Register sham or multiply sham | 894 | 894 |
| First store only or last store only | 903 | 903 |
| Both stores before JR | 912 | 912 |
| Final store in the delay slot | 912 | 912 |
| One instruction between the final store and JR | 942 | 942 |

The first-call column subtracts the common `65 − phase % 3`
clock opening term. All other entries are signed differences
of consecutive enclosed durations at the same phase. Either
store adds nine clocks on the first call and on every later
call. Both together add 18 and the four-way interaction is
zero at these apertures. The delay-slot placement has the same
enclosed duration as form 0. The public timing can distinguish
first and recurrent costs. The ownership sequence within each
call remains open.

The production scorer rejects a one-clock first-use shift in
24 visits per order and a recurrent shift starting at call two
in 18. It rejects a wrong two-call endpoint at all six phases
with the first and fourth endpoints retained. Charging both
stores to either slot alone fails 48 visits. The original
24-visit PSR1 Default subset still rejects a first-use shift in
all six applicable visits.

The pinned ares executable and component-identical rebuilt Mupen
bundle retained all 168 functional and phase witnesses. Their
signed CPU-clock errors agree across the six phases at each
prefix length.

| Form | ares error at 1, 2, 3, 4 calls | Mupen error at 1, 2, 3, 4 calls |
| --- | --- | --- |
| Both stores before JR | −1, −2, −2, −2 | 0, 0, 0, 0 |
| First store only | 0, 0, 0, 0 | +1, +1, +1, +1 |
| Last store only | −1, −2, −3, −4 | 0, 0, 0, 0 |
| Final store in the delay slot | 0, 0, 0, 0 | +2, +3, +5, +6 |
| One instruction between the final store and JR | 0, 0, 0, 0 | +1, +1, +1, +1 |

Both shams are exact in both engines. The exact ROM, packets,
decoder and scorer replay are in
`Accu64Validation/runs/sp-imem-return-recurrence-4c509ce9b14a-scoped/`.
The widest closing BANK witness is 2,322 Count from the
earliest edge bound under the existing 2,400-Count limit.
The original compact Default, full PSR1 and redirect-multiply
holdouts passed warm. Compact dispatched in 217.456 and
170.058 ms with the existing Default schedule. The sustained
IMEM holdout passed 576 visits on its separate cold boot.

### RPT1 product stores before a RDRAM return

The two RDRAM aliases of the same JALR wrapper expose different
store costs when returning from the IMEM leaf. Each entry is an
extra CPU clock count over the matched producer without stores.

| Wrapper | HI only | LO only | Both |
| --- | ---: | ---: | ---: |
| Warm cached RDRAM | 9 | 0 | 9 |
| Uncached RDRAM | 9 | 12 | 21 |

Both producers give the same contrasts at each phase and BANK
age. The uncached short and no-store envelopes are 226 CPU clocks
longer than their cached equivalents. That absolute difference
includes the alias entry and exit fetches outside the inner taps.
The first observed return Count already reflects the twelve-clock
LO effect. The exact internal write acknowledgement remains
unobserved. The archived #4057 return-only/product counts were
measured in a different execution environment and remain separate
application observations.

The ROM uses the guarded DPC origin at the hot opening and checks
the realized Count age at the wrapper call tap. The outer triplets
resolve exact CPU clocks and the inner taps retain Count resolution.
Each set of nine arms shares a BANK-age intersection for the same
phase. The guard samples RI before launch and after close with
refresh enabled. The RSP remains halted, VI is quiet, and code,
the destination words, device state and Watch state are restored
or checked by the fixture's cleanup.

Each reciprocal order has 108 visits per alias. Default checks the
first BANK age in 54 visits per alias. The replay rejects an
uncached LO effect lost in 48 visits per full order and 24 in
Default. A four-clock change in the multiply pair is rejected at
all six phases in Default and all 12 phase-age pairs in the full
scope, including when an outer timing change is canceled after
the first returned Count.

### SSR1 short returns from halted SP memory

The two-word JR and return takes 5 CPU clocks from warmed cached
RDRAM. Its SP DMEM and IMEM timings are 62, 61, and 63 CPU
clocks for realized phases 0, 1, and 2 modulo three. Each
duration repeats in the second Count-half phase group. The ORI
delay slot and the NOP control with the preloaded tag agree
clock for clock. An eight-instruction prefix adds 8 CPU clocks
in cached RDRAM and 240 in either SP bank. The final JR stays
in the same position for both prefix lengths.

The ROM grades absolute elapsed time, the matched ORI–NOP and
prefix contrasts, and the signed SP–cached difference at each
realized DPC phase. Each reciprocal order takes 96 visits per
bank, with 48 in Default. The PZF1 dependent data close anchors
launch without supplying the expected closing residue. Checks
use a fresh BANK bracket and the blank VI line aperture. The
pair matches exclude a one-clock SP early closure even if the
tag, the link, and the ORI–NOP difference agree.

The warm control executes #501 before measuring both banks with
an inherited SI DMA-error bit. All subsequent timed SI snapshots
and restoration checks retain that bit. The caller rejects
active or interrupting SI when acquiring the PIF data anchor.

### LSF1 immediate IMEM return followers

#4148 keeps the PSR1 leaf and the two caller reload PCs fixed. It
crosses the leaf's two stores, including the JR delay-slot store, with
a register replacement at each store PC. The return path uses either
both loads, either load alone, or register replacements. With its
first load intact, the next slot uses an independent or dependent XOR,
a load of a distinct word, or a checked store and its register control.
The first load selects the last stored word or a separate word carrying
a different value. See the [VR4300 User's Manual §4.6.5](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)
for the load-result dependency.

| Return slots | Leaf register sham, CPU clocks per call | Leaf stores, CPU clocks per call |
| --- | ---: | ---: |
| Original pair | 894 | 912 |
| Either original load alone | 867 | 885 |
| Both register replacements | 840 | 858 |
| First load and independent XOR | 867 | 885 |
| First load and dependent XOR | 867 | 888 |
| First load and independent LW | 894 | 912 |
| First load and SW, or its slot sham | 876 / 867 | 894 / 885 |

The two separately measured load increments sum to the original pair
increment in both leaf arms. Relative to the independent XOR, the
dependent XOR adds three clocks only when the leaf stores execute.
The effect is the same at both first-load addresses. The independent
LW and SW retain their respective 27- and nine-clock follower increments
across both leaf arms. This resolves the interaction for the enclosed
instruction sequence. It leaves the internal issue and grant edges open.

Two independent reciprocal NTSC cold boots passed all 336 visits each.
Cold and warm Default run the same 336 controls in forward order.
The actual Count openings cover the six phases of the guarded DPC
origin, with the upper RI BANK bracket 357–360 Count before the open.
The final RI read is at most 2,263 Count after the lower bracket.
#4008 /1e, /1f and Default matched the original controls on the same
ROM. The original pair and register substitutions also match 24
legacy visits in each full LSF1 order. The ROM checks the Count
triplets, product and return values, distinct read words, store
target, guard words and cleanup restoration.

The production scorer replay rejects the reported three-clock
pair shortfall at all 12 applicable visits and a lost dependent
XOR penalty at all 24 per packet. It also rejects making the
dependent penalty alias-only and inventing a shared stall for
independent memory followers. Exact ROMs, packets, signed contrasts
and complete verdict checks are in
`Accu64Validation/runs/sp-return-lsu-followers-ba2751c2583c-scoped/`.

### SRC1 IMEM store and return instruction sources

#4154 and #4155 cross the instruction sources of one JR delay-slot SW
and the first target LW. The load reads a distinct IMEM word. Every row
also measures the register shams and immediate and delayed dependent
use. The SW × LW column subtracts the register-only baseline in each
store arm, then subtracts the two load increments. The SW × use column
subtracts delayed use from immediate use in each arm, then subtracts
the resulting sham increment from the store increment.

| Departing instructions | Target instructions | SW × LW, CPU clocks by phase modulo three | SW × use, CPU clocks |
| --- | --- | ---: | ---: |
| Cached RDRAM | Cached RDRAM | +10, +11, +9 | 0 |
| Cached RDRAM | IMEM | 0, 0, 0 | +3 |
| IMEM | Cached RDRAM | +10, +10, +10 | 0 |
| IMEM | IMEM | 0, 0, 0 | +3 |
| Cached RDRAM | Uncached RDRAM | +3, +3, +3 | 0 |
| IMEM | Uncached RDRAM | +3, +3, +3 | 0 |

The immediate-use increment is one clock in both cached-target arms,
zero in both uncached-RDRAM target arms, and zero before a register
sham versus three after SW for IMEM targets. Both homogeneous
fall-through controls match the corresponding JR contrast and
absolute clocks. For this fixture the three-clock dependency
interaction follows the arriving IMEM instructions even when
the preceding SW is supplied from RDRAM. The public timings leave
the internal port grants and load-ready edge unresolved.

Both reciprocal cold orders pass 288 visits per row at all six
guarded DPC phases. The Count triplets preserve half-Count resolution.
The upper rising BANK bracket precedes the opening by 230–234 Count
ticks. The final RI read confirms the same BANK and refresh
configuration within 413 Count ticks of the lower bracket. The ROM checks both distinct data
words, the three guard words, the load and ALU results, the return
marker, SP status and restoration. Both Default rows include the
four crossed routes with 144 visits each. Cold menu dispatch takes
109.053 ms for #4154 and 109.261 ms for #4155. Both pass before and
after #4148 Default, #4149/3, #4150 Default and #4008/0x10 in one
warm session. Those four holdouts also pass.

The production scorer replay rejects a missing target slot in 192
scope checks and 96 Default checks per packet for #4154. It rejects a
missing consumer slot in 96 scope and 48 Default checks per packet
for #4155. The replay also checks removed and invented interactions
and verifies that changes confined to the other contrast preserve
each row's independent verdict.

### SRJ1 uncached RDRAM successor after a delay-slot LW

The guarded IMEM LW adds 27 CPU clocks when the first independent
successor comes from IMEM and 30 when it comes from uncached RDRAM.
Moving the JR and LW instruction fetches between IMEM and uncached
RDRAM leaves that destination contrast intact. Both straight-line
controls have the same absolute timing and LW increment as their
homogeneous JR controls at each phase.

| LW instruction source | Independent successor | Sham by phase modulo three, CPU clocks | LW increment |
| --- | --- | ---: | ---: |
| IMEM | IMEM | 182, 181, 183 | +27 |
| IMEM | Uncached RDRAM | 195, 194, 196 | +30 |
| Uncached RDRAM | IMEM | 188, 190, 189 | +27 |
| Uncached RDRAM | Uncached RDRAM | 201, 203, 202 | +30 |

The three clocks follow incoming instruction service after the LW in
this fixture. This supports a post-load turnaround interpretation.
The Count brackets leave the internal SP operand release and RI fetch
grant times unresolved. The incoming opcode source still affects
absolute timing, as the sham rows show.

The native SRC1 a40 and m40 comparisons reproduced the store-free
uncached-target LW increment of 27 clocks against 30 on the console.
The SRJ1 scorer rejects erasing the corresponding three clocks on
18 load visits in each reciprocal and Default capture. Assigning the
extra clocks to the issuer changes the two crossed routes at six
phases, 12 affected visits. The full and compact paths grade the same
72 observations with exact absolute clocks and exact signed increments.
The controlled opening reference is a bounded rising BANK age at an
exact guarded DPC phase. Unobserved internal timing is diagnostic.

### SRB1 SP bank selection across a cached return

#4156 and #4157 fix the departing JR in hot RDRAM. They cross
the instruction fetch, delay-slot store and following read banks,
with identical instructions and offsets within each gap. The
second gap inserts an independent OR as the first arriving slot.
SW × LW measures the change in delayed-use load cost due to
the store. SW × use measures the change in immediate-minus-delayed
load use due to the store.

| Arrival | SW bank | Independent slots before LW | SW × LW, CPU clocks | SW × use, CPU clocks |
| --- | --- | ---: | ---: | ---: |
| Either SP bank | IMEM | 0 | 0 | +3 |
| Either SP bank | DMEM | 0 | +3 | 0 |
| Either SP bank | IMEM | 1 | 0 | 0 |
| Either SP bank | DMEM | 1 | 0 | +3 |
| Cached RDRAM | IMEM | 0 | +10, +11, +9 by phase modulo three | 0 |
| Cached RDRAM | IMEM | 1 | +9 | 0 |

Swapping the SP instruction or LW bank preserves the absolute
clocks within each store bank and gap. The extra dependency moves
from IMEM stores to DMEM stores when the target starts with the
independent OR. The observable relationship depends on the store
bank and instruction separation. The measurements leave the
internal response and port grants unresolved.

Each row checks code, guards, distinct source and sink words,
ALU results, return marker, halted SP state and restoration.
The six guarded DPC phases apply at the actual opening Count
stamp. The upper rising RI BANK bracket precedes the opening
by 230–234 Count ticks. The post-window RI read confirms the
same BANK and refresh configuration within 392 Count ticks of
the lower bracket on the cold scope runs.

Both reciprocal orders and Default pass all 648 visits per
row. The cold Default menu dispatch takes 182.416 ms for #4156
and 182.577 ms for #4157. Both also pass before and after
#4154 Default, #4155 Default and #4008/0x10 in one warm
session. The two SRC1 captures match the earlier console
timings and data throughout.

The production scorer rejects missing target and consumer
slots at 432 and 216 applicable substitutions respectively
in each packet. It also rejects an assumed three-clock penalty
on every SP arrival in 48 cases and a penalty limited to equal
fetch, store and load banks in 48 cases. Pinned ares and
Mupen64Plus runs reproduce an extra two-clock interaction
on each of the six cached-target phases at zero gap.

### SWT1 store width through a cached return

Both original-console orders give identical absolute timing
tuples for SB, SH, SW and aligned SD at every measured opening.
The register sham takes `155 + 30 × gap − phase % 3` CPU
clocks, where the gap is the number of independent OR slots at
the IMEM target. The store-only excess is nine clocks for an
IMEM destination and three for DMEM, through gaps zero to five.
SD gives the same public delay as SW even on the register-only
return path.

| Store bank | Independent slots before LW | Store × LW, CPU clocks | Store × use, CPU clocks |
| --- | --- | ---: | ---: |
| IMEM | 0 | 0 | +3 |
| DMEM | 0 | +3 | 0 |
| IMEM | 1 | 0 | 0 |
| DMEM | 1 | 0 | +3 |
| Either | 2–5 | 0 | 0 |

Every width follows this same curve. The delayed-use LW adds
27 clocks except for the extra three after a DMEM store at
gap zero. The immediate-use increment follows the entries in
the last column. In both banks, offset-2 SB writes `32876b00`
and offset-2 SH and SW write `7432876b` to the addressed word.
SD writes its upper word `6d96a13c`. The adjacent word
`596babde` survives all widths.

#4162 grades the absolute register-only timings and signed
store cost. #4163 grades both load increments and their
signed interaction. #4164 grades both immediate-use increments
and their signed interaction. All three check both banks'
backing words, the instruction image, return data, SP status
and restoration. The shared RAM and video cleanup preserves
the staged SP DMA addresses. Each gap and phase requires intersecting
RI BANK-age brackets across store widths, banks and shams. The
upper rising edge bracket precedes the opening by 230–234 Count
ticks, and the last RI read follows the lower bracket within 452
Count ticks in the reciprocal scope.
Both reciprocal modes run 576 visits per scoped selection.
Default uses the same 576 visits for gaps zero and one. Cold menu
dispatch takes 182.526, 180.927 and 185.221 ms for the three rows.
Warm Default passes before and after #4155/2, #4156 Default,
#4157 Default and #1262. The three timing holdouts match their
earlier console packets.
Both pinned native replays of #4164 reject SD at IMEM gap zero
and DMEM gap one in all six phases, with valid data.

The independent idle SP_MEM_ADDR scout compares SB at four
lanes, SH at two lanes and SW against a register sham, with
MI_VERSION as a peer. The store paths have identical timing
across the tested lanes and widths. The sampled and settled
SP_MEM_ADDR reads stay zero, including after the setup word
write of `0x118`. This invalidates the scout's initial readback
expectation. Without a recoverable incoming pending address,
the visible readback cannot certify its restoration. The
descriptor captures remain observations.

### PSR1 return-side reload controls

Selectors `0x1e` and `0x1f` cross the original reload pair, two
independent register replacements, and a two-slot reload delay.
Each treatment covers two stores, last store only, the original
delay-slot store and the store-free multiply sham. One, two and
four calls run at each of six phases. The caller and leaf addresses,
JAL, JR and BANK aperture come from the original PSR1 scope.

| Store treatment | Original or late reloads, CPU clocks per call | Register return, CPU clocks per call |
| --- | ---: | ---: |
| Multiply sham | 894 | 840 |
| Last store only | 903 | 849 |
| Both before JR | 912 | 858 |
| Last store in JR delay slot | 912 | 858 |

The first contribution subtracts the existing `65 − phase % 3`
CPU clock opening component. The 54-clock difference recurs each
call. The +9 and +18 store-minus-sham contrasts are the same in
all three return treatments. Moving the two loads later also
preserves their absolute checkpoints. These measurements bound
the public timing of the complete call. Internal overlap within
that interval remains open.

The register return checks both actual backing words after the
timed interval. The original and delayed reload arms also check
the values on each return. All arms retain product, link, call
count, fence, RI and restoration guards.

The two reciprocal direct-SummerCart64 boots each pass 216 visits.
Their exact checkpoints, state witnesses and BANK apertures agree,
including 72 common visits against the original `/1c` packet.
The scorer rejects charging the removed reloads at 72 visits,
making their saving first-call-only at 48, and adding a one-clock
late-reload penalty at 72. Removing the store timing fails 54
visits in each return treatment. The compact PSR1 Default retains
its original schedule. Cold Default passed, and warm Default
matched its 24 PSR1 visits before and after the `/1c` and `/1f`
holdouts. Warm Default dispatched in 210.017 and 179.747 ms.
The final RI read stayed within 2,264 Count of the earliest
BANK bracket, inside the original 2,400-Count limit.

The pinned ares and component-matching Mupen replays retain all
216 functional and phase witnesses. In ares the last-only error
is −1, −2 and −4 CPU clocks at 1, 2 and 4 calls in every return
treatment. The both-store error is −1, −2 and −2 across the same
controls. Mupen's delay-slot error is +2, +3 and +6 with the
original reloads and +1, +1 and +1 with either the later loads
or register replacements. This distinguishes timing sensitivity
to the reload aperture from error that persists without the
loads. The exact ROM and packets are under
`Accu64Validation/runs/sp-imem-return-reloads-770faafe61bb-scoped/`.

### PCP1 call after an IMEM branch-slot store

#4147 runs a CPU caller in halted SP IMEM at `0xa4001100` with
the PSR1 leaf at `0xa4001200`. The caller crosses a taken branch's
store or register delay slot with three target-to-JAL gaps. The
largest gap has a straight-line control with the same executed
instruction count and the same JAL and leaf addresses. See the
[VR4300 User's Manual, §4.2 and §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)
for delay-slot execution and CP0 Count.

| Caller path | Store-free CPU clocks per call | Per call over PSR1 /1e |
| --- | ---: | ---: |
| Gap 0 | 930 | +90 |
| Gap 1 | 960 | +120 |
| Gap 2 | 990 | +150 |
| Equal-length straight line | 990 | +150 |

Every prefix store adds nine CPU clocks per call. The last-only and
two-store leaf arms add nine and eighteen clocks respectively in both
prefix arms, matching PSR1 /1e. All paths use the same
`65 − phase % 3` opening term. The measured interaction and the
gap-2-minus-straight contrast are both zero. These controls vary the
instructions before the leaf and measure the enclosed CPU interval.
The local leaf request phase and address-acceptance edge remain unobserved.

Two reciprocal direct-SummerCart64 cold boots passed 432 visits each.
Cold and warm Default passed all 288 visits at one and four calls.
The guarded DPC origin identifies the six Count phases and the actual
open falls 132–135 Count after the upper RI BANK bracket. The last RI
read reaches at most 2,248 Count after the lower bracket within the
2,400-Count limit. The ROM checks the register results, backing words,
surrounding guards, and restoration. On the same build, both #4008
register-return orders matched their earlier 216-visit packets and
the #4008 Default matched its 24 PSR1 visits.

The production scorer replay rejects a dropped prefix charge in
216 visits per full order and 144 in Default. Charging it only on
the first call fails 144 and 72 respectively. The two historical
ares leaf shortfalls each fail 144 and 96 respectively. Exact ROMs,
signed contrasts, and the complete scorer replay are retained in
`Accu64Validation/runs/sp-return-caller-phase-4258e57374f3-scoped/`.

## Resident CPU store recovery before a local SP load

#4149 and #4150 keep the CPU worker and Count bracket in warm
RDRAM. The worker pairs a register sham or SW in DMEM or IMEM
with a distinct LW at the same PC. The original halted scopes use zero or
one intervening instruction. The running scope retains the zero-gap
quartets while an RSP loop changes no registers and performs no data
accesses after its launch marker. Both layouts cross the target bank
and check an independent or immediately dependent XOR. See the
[VR4300 User's Manual §4.6.5](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)
for the load-result interlock.

| Store bank | Intervening instructions | SW × LW at the three phase residues (CPU clocks) |
| --- | ---: | --- |
| DMEM | 0 | +4, +6, +6 |
| DMEM | 1 | +4, +4, +5 |
| IMEM | 0 | +9, +10, +11 |
| IMEM | 1 | +9, +9, +9 |

The no-load variants finish at 18 CPU clocks with either SW or
sham. The independent quiet LW adds 28, 27 and 27 clocks by
residue. The dependent XOR adds one clock with either store
treatment, so the SW × dependency interaction is zero. Same-bank
and opposite-bank targets have the same timing in every matched
cell. All 144 zero-gap comparisons match with SP halted and with
the disjoint loop running. These timings establish a difference
associated with the store bank in this fixed CPU sequence. Internal
SP port release and CPU load acceptance remain unobserved.

The ROM verifies all six openings against the guarded DPC origin
and checks RI BANK through the closing read. It checks the loaded
value, both banks' guarded words, RSP launch and halt, and device
restoration. The reciprocal scopes and Default grade every timing
cell exactly. The production scorer replay detects removal of
the store-and-load interaction at 96 of 288 halted visits and 48
of 144 running visits. Assigning the DMEM timing to IMEM fails
48 halted and 24 running visits. Applying the interaction only to
same-bank accesses fails 48 and 24. The cold and warm packets,
signed comparisons and scorer replay are retained in
`Accu64Validation/runs/sp-local-launch-resident-a8e842d9f094-scoped/`.

### Resident SW recovery distance with halted SP

The #4149 selectors `/3` and `/4` use a longer warmed RDRAM runway in
opposite visit orders. The independent SW moves earlier while the
distinct DMEM LW, immediate XOR, and return stay at the original PCs.
For each gap and each of the six phases, the ROM requires a common BANK
age across the six store-and-load treatments. It scores the absolute
clocks and the two signed interaction terms.

| Intervening slots | DMEM SW × LW | IMEM SW × LW |
| ---: | --- | --- |
| 0 | 4, 6, 6 | 9, 10, 11 |
| 1 | 4, 4, 5 | 9, 9, 9 |
| 2 | 3, 4, 3 | 7, 9, 8 |
| 3 | 1, 3, 3 | 6, 7, 8 |
| 4 | 1, 1, 2 | 6, 6, 6 |
| 5 | 0, 1, 0 | 4, 6, 5 |
| 6 | 0, 0, 0 | 3, 4, 5 |
| 7 | 0, 0, 0 | 3, 3, 3 |
| 8 | 0, 0, 0 | 1, 3, 2 |
| 9 | 0, 0, 0 | 0, 1, 2 |
| 10–12 | 0, 0, 0 | 0, 0, 0 |

Entries are extra CPU clocks in phase order 0–2 and again at 3–5.
The independent LW retains its quiet cost, and the immediate XOR adds
one clock for every prior store placement. The SW × dependency term is
zero at every measured distance.

Selectors `/5` and `/6` place MULTU before the SW slot and MFLO one
slot after it. The no-load control measures four extra clocks, with the
product checked through both halves of HI/LO. The independent and
dependent load arms retain the original instruction-distance contrasts
at the shifted read residue. Four additional independent slots would
instead reduce the SW × LW term in 38 of the 48 phase comparisons. The
timing resolves the difference between these paths while leaving the
actual store acceptance and local-port release times open.

Default adds the two sides of each all-phase recovery edge and one
arithmetic comparison per store bank to the original matrix. Use
`tools/check_sp_local_resident.py MAILBOX --check` for both packet versions.

## Dependent SP-local CPU accesses by instruction issuer

Standalone ROM
`a42fd11716992eec5c4cf065f12c344cfeeeec3735cabf628332d9402f1c9aa7`
passed all 144 independent data and device checks on each of two
direct SummerCart64 NTSC cold boots with Expansion Pak and four
neutral controllers. The power-off intervals were 5.030 and 5.029
seconds. SP remained halted with BUSY/FULL and raw MI.SP clear.
DPC START, END and CURRENT were stable through each arm with raw
MI.DP clear. Both boots inherited DPC STATUS `0A8`. The two
original prototype captures stopped at setup because the first
guard excluded that inherited state. Both prototype wires and
the final packet's raw entry status are retained.

All table values are signed CPU Count. The SP issuer column spans
the independent DMEM- and IMEM-resident bodies. The last column
subtracts the cached-issuer contrast from the SP-issuer contrast
within each visit and data bank.

| Access, steps, data bank | Cached issuer minus sham | SP issuer minus sham | SP minus cached contrast |
| --- | ---: | ---: | ---: |
| LW, 32, DMEM | +432 | +423…+434 | −9…+2 |
| LW, 32, IMEM | +432…+433 | +430…+434 | −2…+2 |
| LW, 96, DMEM | +1,296…+1,297 | +1,294…+1,298 | −3…+2 |
| LW, 96, IMEM | +1,296…+1,299 | +1,293…+1,298 | −4…+2 |
| SW, 32, DMEM | +98 | +37…+47 | −61…−51 |
| SW, 32, IMEM | +98…+99 | +138…+142 | +40…+43 |
| SW, 96, DMEM | +338…+340 | +141…+145 | −197…−193 |
| SW, 96, IMEM | +338…+339 | +426…+430 | +87…+92 |

The store contrast changes sign with the data bank on both boots.
The LW issuer interaction spans zero. The 192 extra SP-issued sham
opcodes take +2,870…+2,883 Count on N64, +2,008…+2,016 on ares and
+2,879…+2,881 on Mupen. The post-return SYNC bracket is two Count
throughout.

Both selected engines match all functional checks. Ares executable
`e6ce4fd2…` gives +960 Count over 96 loads from all issuers, so its
issuer contrast overlaps hardware while its access increment is
early. Mupen core `9be5ccb4…` gives +1,392 Count with cached
instructions and −1…+1 with SP instructions. Both engines' store
increments stay near zero and miss all 20 store access and issuer
contrasts. These results cover an idle post-loader aperture.
Absent-device data and RDRAM MODE are measured separately.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `3f68fda2eb7fab1503cc4aedba5b005968de12efaf3fc5e15c9a4b50c37fd12a` |
| N64 B | `e151dc484bd7f3b609a6ecfc0379bc69f950a61d5cb134852f92ca3554d0fa35` |
| ares | `0890c2e8c14e40580dff9013bc13a219cba745244bd323552a0404c8998e1b9c` |
| Mupen64Plus | `f7094b4c1d72508686cc9f246df7685d5ab28a47b52380d440c75cfd95a97883` |

The original `60eb0265…` opcode cartridge rebuilds byte for byte.
All 872 default outcomes match by ID on main `99326e6` and final
candidate `aa3d8ff` cold startup batches. Their default ROM bytes differ only
in the displayed revision and header checksum.

The validation archive indexed by ROM SHA-256 contains the exact
ELF and ROM, raw wires, per-visit Count and signed comparisons, the
reference lock `2dd52e38…`, all loaded component pins, and both full
startup transcripts.

#### Integrated ROM verdict

The integrated test places the cached issuer at `1A0200`. A direct
SummerCart64 replay of unchanged `c3c8e2a` measured 317–322 Count for
cached-issuer SW minus sham at 96 steps, in both data banks. The archived
standalone captures measured 338–340 Count at their `025200` issuer.
The integrated SP issuer still measured 142–144 Count for DMEM and
426–431 Count for IMEM. The resulting SP-minus-cached contrasts were
−179…−174 Count and +105…+109 Count, respectively. The ROM uses ranges
of matched visits. That integration used a 96-step cached SW band of
310–355 Count and interaction bands of −220…−163 and +75…+121 Count.

#### Cached issuer residency control

The integrated driver executed a 36-byte `memcpy` while saving the
device witness between guest warmup and measurement. In the linked
ROM, `memcpy` at `8000824C` uses instruction-cache indices occupied by
the guest body at `801A0200`. The resulting instruction refills added
different costs to the sham and SW arms. The standalone binary had
no overlapping call in that interval.

Two sweeps in opposite order on one direct-boot console ROM reproduced
the effect. At 96 steps with DMEM data, the original driver measured
320–326 Count for the cached sham and 316–342 Count for SW minus sham.
Keeping the body in place and filling its lines just before Count
restored 148 Count for the sham and 338–340 Count for the contrast.
Moving the body to `801A1200`, outside the copy routine's cache indices,
also restored 148 and 338–340 Count without the explicit fill.

The integrated wrapper now fills after capturing the setup witness.
Assembler and C checks keep the wrapper and its return path outside
the body's cache indices. The 96-step cached SW band returns to
330–348 Count for DMEM and 330–347 for IMEM. The corresponding issuer
interaction bands are −205…−185 and +79…+100 Count.

[Fixture and decoder](../memory-map.md#dependent-sp-local-cpu-accesses-by-instruction-issuer)

### SP read residue and the adjacent consumer

The original NTSC Expansion Pak console passed all 600 rows in
each #1492 SPR2 scope, `0x3` and `0x4`. Both boots used direct
SummerCart64 launch and the same neutral four-port fixture and
EEPROM seed as the #1491 cadence qualification. A fresh DPC
origin selected the six phases on each boot. The opening
triplet verified each launch and the closing triplet resolved
the elapsed CPU clocks. RI BANK bracketing verified the
opening and the post-return RI sample verified the window.

The table gives CPU clocks above the corresponding nine-clock
sham. Each pair of columns uses the same phase labels for both
Count halves.

| Target | Arm | Phase 0 or 3 | Phase 1 or 4 | Phase 2 or 5 |
| --- | --- | ---: | ---: | ---: |
| DMEM and IMEM | Immediate XOR | 28 | 28 | 29 |
| DMEM and IMEM | Delayed or independent XOR | 27 | 27 | 28 |
| DMEM and IMEM | Chained or independent pair | 54 | 55 | 55 |
| STATUS, DMA_BUSY and DMA_FULL | Immediate XOR | 22 | 22 | 23 |
| STATUS, DMA_BUSY and DMA_FULL | Delayed or independent XOR | 21 | 21 | 22 |
| STATUS, DMA_BUSY and DMA_FULL | Chained or independent pair | 42 | 43 | 43 |

Moving the consumer one slot later removes one CPU clock at
every opening. For a pair starting in phase 1 or 4, the first
LW has the fast single-read timing and the pair still pays the
extra clock. Four fixed issue slots and the first read's stall
give a second opening in the slow residue. At phase 2 or 5 the
first read is slow and advances the second opening out of
that residue. Both second-address dependencies give the same
total. The ROM scores every visit using this timing model.

The raw triplets, RI brackets, original-console results and
replayed emulator comparison are in
`Accu64Validation/runs/sp-halted-load-residue-6023baf86e22-scoped/`.
[Fixture and decoder](../memory-map.md#sp-read-residue-and-the-adjacent-consumer)

The legacy #1492 `0x1` holdout first returned 35 clocks for an
isolated DMEM read whose matched visits took 32. It also
returned a 965-clock DMEM train where the matched visits
took 962. The opening phase and returned words agreed. A
matched diagnostic with identical timed instructions
reproduced the 965-clock train on an unpaced start. All
360 guarded observations matched their predicted timings.
A separate late-BANK control crossed the transition with
matching read timings.

SPR1 version 2 qualifies the warmed interval against a fresh
RI BANK bracket and the independent DPC origin. Every short
arm uses its established timing limits. The ROM checks the
applicable train floor per visit and the packet retains each
individual observation, including the 965-clock train in the
diagnostic. The comparison identifies the unpaced start as
the condition that exposed the miss. The packet gives the
total measured delay across the read sequence.

## First and sustained SP-local CPU word reads

#4012 WRT1 passed all 576 visits in each of three direct
SummerCart64 cold starts on the original NTSC console with an
Expansion Pak and the neutral four-port fixture. Selectors
`0x1` and `0x2` ran in reciprocal order at H_SYNC 3093.
The test pairs warm cached RDRAM and canonical IMEM issuers at the
same six DPC-referenced openings. The first-return observer adds
13 or 14 Count over its register control for both issuers. Replacing
the observer stamps with ordinary instructions leaves the single-read
and quiet 16-read enclosing timings unchanged. The two- and
three-slot schedules and the fixed and dependent forms agree.
[Fixture and decoder](../memory-map.md#first-and-sustained-sp-local-cpu-word-reads)

The forward normal-geometry boot measured these signed CPU-clock
differences against the corresponding register arm. The sustained
columns also subtract the one-read difference.

| Reads | Cached difference | IMEM difference | Cached sustained | IMEM sustained |
| ---: | ---: | ---: | ---: | ---: |
| 1 | +27…28 | +27 | 0 | 0 |
| 16 | +432…433 | +432 | +405 | +405 |
| 96 | +2592…2593 | +2589…2595 | +2565 | +2562…2568 |

With H_SYNC 3093, the 16-read IMEM path finishes before the first
following refresh opportunity. The 2047 control moves an opportunity
inside that path and gives a three-clock increment in affected arms.
At phase 1 in the observed two-slot fixed-address arm, the enclosing
time grew from 5,056 to 5,059 CPU clocks. The first bracket remained
118 Count and the terminal tap moved from 2,527 to 2,528 Count
from the opening.
Across the scouts the 96-read IMEM path showed 0 and +3 clocks at
3093, and 0, +3 and +6 at 2047. The same increment appears with
the data loads replaced by register operations. The terminal
stamp already includes the extra time. The first-return interval
stays fixed at its matched phase in both geometries. The guest
checks absolute timing and the signed contrasts, allowing one
three-clock increment per opportunity that can reach an IMEM arm.

The independent #1492 repeated and single-read holdouts passed all
144 and 240 visits. All 240 single-read timing tuples matched the
archived physical observations at the same opening phase. #1457
passed its 544 within-line, 48 crossing and 144 origin visits.
#4008 passed its 288 narrow-load, 456 posted-store and 96
consumer-spacing visits. The unselected #4012 Default dispatch
passed the full 576-visit matrix in 174.911 ms from USB command to
test completion. The host suite passed with 42 optional skips
across 478 tests.

Exact ROMs, raw WRT1 packets, holdouts and receipt checks are under
`Accu64Validation/runs/github-issue-8-0ef7f4e71e1e-scoped/`.

## CPU branch-likely annulment in SP memory

[SAL1 (#2500)](../memory-map.md#cpu-branch-likely-annulment-in-sp-memory)
passed all 126 visits on each of two independent direct SummerCart64
NTSC Expansion Pak boots, with opposite starting orders. Both boots returned the
expected slot witnesses and passed the instruction, canary and device
checks. The cached, DMEM and IMEM entries were `0x801a0208`,
`0xa4000208` and `0xa4001208`. The RI control setting was
`0x7e3634` with the sampled BANK bit masked. The 63-visit Default row
passed cold and on either side of the original #1491 and SCI1 #1492
warm holdouts. Its USB command-to-test-end time was 68.442 ms.

The values below are the 64-minus-32 Count intervals for each body.
Each column pools the observed endpoints across both boots and both
visit orders.

| Body | Cached RDRAM | DMEM | IMEM |
| --- | ---: | ---: | ---: |
| Single instruction | 16…17 | 479…480 | 476…480 |
| Straight pair | 31…33 | 959…960 | 960 |
| Never-taken BNE | 31…33 | 959…960 | 960…961 |
| Never-taken BNEL | 31…33 | 479…480 | 480 |
| Taken BNEL | 31…32 | 958…960 | 960…961 |
| Never-taken far BEQL | 31…33 | 480 | 480 |
| Never-taken backward BNEL | 31…32 | 479…480 | 479…487 |

In DMEM the never-taken BNEL saved 479…481 Count over 32 extra
pairs against ordinary BNE, and lay within −1…+1 Count of the
single-instruction control. The corresponding IMEM differences
were −481…−480 and 0…+4 Count. The single-pair probe adds
0…1 Count over a single instruction for annulled BNEL in DMEM and
zero in IMEM. An ordinary BNE pair adds 15…16 Count in that probe.
These observations resolve the CPU-visible cost of the nominal
uncached slot. They leave the individual SP bus requests unobserved.

With cached instructions, all three annulled variants suppressed
the slot witness and retained the ordinary branch's throughput.
Both pinned native engines passed all 126 functional visits and
reproduced the forward SP-bank annul contrasts. Their cached
never-taken BNEL increments were 15…16 Count over 32 pairs, versus
31…33 on hardware. At 64 pairs each returned in 36 Count in the
worst timing check, with the qualified absolute band at 65…71.

The independently reproduced startup ledgers retain 626,400 Count
per repeated missing-device pass and 15 Count at each observed
PC+8 transition in both native engines. The five direct-console
receipts span 627,268…627,296 Count for those repeated passes.
The SAL1 idle SP-bank result agrees with the native timing
at the tested aperture. The startup residual remains a separate
timing problem.

The forward scope ROM is
`7d6c550ce297ade9b7130398f48a2a3c90f85b566851efa33219f8693fc8de0c`.
Both ROMs, raw packets, signed comparisons and pinned emulator
reproductions are in `Accu64Validation/runs/` under that digest.
The addressed request SHA-256 is
`ce6b464339bcf7804a16d3e7bccbfe8b6df188ed245221016894629ed079b8a1`.


## Posted SP word-store burst timing

Two independent NTSC direct SummerCart64 boots with an Expansion Pak
pass all 1,536 SWB1 visits per boot. The timed branch and delay-slot
words match exactly between SW and sham. The copied image stays at
`801A0200` and samples Count from warmed CPU instructions. Both
DMEM and IMEM pass the address, settled data and canary checks for
both repeated and sequential destinations.

The pooled signed SW-minus-sham ranges use the actual pairs in
each visit. Through-SYNC CPU clocks use the recorded opening and
closing halves of Count.

| Writes | Issue Count | Through-SYNC Count | Through-SYNC CPU clocks |
| ---: | ---: | ---: | ---: |
| 1–6 | −1 to +1 | 0 | 0 |
| 7 | 0 to +2 | +1 to +2 | +2 to +3 |
| 8 | +4 to +5 | +4 to +5 | +9 |
| 9 | +7 to +9 | +7 to +8 | +15 to +16 |
| 10 | +10 to +12 | +11 | +22 |
| 16 | +30 to +31 | +30 to +31 | +61 |
| 32 | +82 to +84 | +82 to +84 | +165 to +168 |

The increase between 16 and 32 is usually 104 CPU clocks over the
sham's 64 additional clocks, or 10.5 CPU clocks per added store.
One sequential DMEM visit adds three more clocks across the
16-to-32 interval, for 10.6875 clocks per added store.
The dense branch cadence fixes the measured admission knee at the
seventh store for this test. The gap branch samples 1–2 Count with
zero extra NOPs. Four extra NOPs at eight writes reduce the signed
through-SYNC excess by 3–5 CPU clocks. The seven-write gap arms
have zero excess with their fixed extra instructions.

The independent final-word read adds 0–1 Count to the DMEM
read interval at one store and 19–20 Count at 32. IMEM adds
3 Count at one store and 21–23 at 32. Both read paths return
the final tag. The SW-minus-sham SYNC tail is zero throughout.
The read aperture measures CPU-visible data.

Pinned ares and Mupen each complete all 1,536 visits and all
functional witnesses. Both report zero phase-resolved store
excess through SYNC and fail the new timing grade. The exact
reference lock SHA-256 is
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`.
The handoff SHA-256 is
`b97e66da325e5d6e310fff5691d85ab325aec8b412d041338c2366deec453a74`.

The cold original #1492 holdout passes its 144-visit ROM grade
and functional decoder. It reports +98 to +99 Count over sham
at 32 writes and +338 to +341 at 96. The unchanged main and
the pre-fix candidate both timed out during cold VI preparation
with the same result bit and no SCI1 packet. The correction
programs quiet NTSC geometry before the original timed paths.

The scoped ROM is
`1a7444d72c7af4e8eb37db8e59b03983eaefe241e1c658ee2d26be6f8842d526`.
The raw packets, layout proof, source and exact native comparisons
are archived under
`Accu64Validation/runs/46e057467c0e10d79a25f0d88e778e8d6e6e8a3e451ea56e0888a3719d542208/`.
[Fixture and decoder](../memory-map.md#posted-sp-word-store-bursts)


## I-cache collision at a helper return

#1513 uses the #1492 96-step sham at `801A0200`. The independent
helper occupies eight overlapping lines starting at `801A4240`.
Its final JR and delay-slot NOP are at `801A43B8` and `801A43BC`.
The following helper line at `801A43C0` aliases body line
`801A03C0`. The relocated arm installs identical helper words at
`801A5240`. The separate rewarm arm reinstalls the body immediately
after the colliding helper. There are eight alternating-order visits
through the three arms.

On the first scout, the unconditioned first collision measured 348
Count and the other seven visits measured 324. Both controls were
148. The maintained probe runs a preparatory rewarm call through
the helper and wrapper return path before scoring. The ROM scores
320–326 Count for collision and 148 for each control. The archive
keeps the unconditioned raw packet and the original #1492 collision
ROM `39bd502592c9aec8bf125ad6c9be726ad9ff85dd1d41961119cd13ed114d8f79`
as separate controls.

| Source | Collision | Rewarm | Relocated | Collision minus either control |
| --- | ---: | ---: | ---: | ---: |
| N64 A | 324 | 148 | 148 | +176 |
| N64 B | 324 | 148 | 148 | +176 |
| ares `44c67e6` | 320 | 148 | 148 | +172 |
| Mupen64Plus `93e838dc` | 346 | 148 | 148 | +198 |

The pinned native runs use lock
`2f3fe7c4e7d4fd6706ba795fa78b21730128079f3c9d1f643642d28c7d83ad96`
and a capture ROM that selects #1513 directly. All 24 native visits
pass the function and device checks. Mupen64Plus fails collision
timing by +22 Count with both warm controls exact. Ares is −4 Count
relative to these two boots. The prior #1492 fetch ledger
identifies its additional refill at `801A03C0`. The authored probe
grades the matched service cost with fixed layout and a helper
execution signature.

Both console runs used an original NTSC N64 with Expansion Pak,
direct SummerCart64 launch, four neutral controllers and the same
isolated 4 Kbit EEPROM. Power was off for 30.730 and 30.892 seconds.
The #1492 timed body and wrapper retain the same linked addresses
and machine code as main. Both unchanged #1492 runs returned
`MATCH` after #1513 and measured 148 Count for the long cached
DMEM sham.

| ROM or raw packet | SHA-256 |
| --- | --- |
| N64 A ROM | `3f63ccb05bc4339d382835d5b801f7714af1b2fef7e924a4522df8aac67a38a1` |
| N64 B ROM and archive | `56329c4b2e218fe842b2cb36154f759179d2aaea53766fbc534d2a3509e51617` |
| N64 A packet | `a046dbc0280b95888653eedda933ebc683a463a3578ad3e63fd480dc975a3c52` |
| N64 B packet | `e5e4dfe33ed046fcbb132ca45180006af31385f77764f972dab26ea46ede7848` |
| Native capture ROM | `c361918ebf803b2fbc4a7e2c173834a3cd627fd150289ad4018dd940ef564e8c` |
| ares packet | `ad4b8ce7f1ae0ed185a4a567420a89edee16192ed2a7b1730364c4a3cf6d59c6` |
| Mupen64Plus packet | `22cd060859392d38defce6c4ee8f541f6d81605a67b6d6c3822d316141ebcaff` |

[Test and decoder](../memory-map.md#i-cache-collision-at-a-helper-return)

## Phase-conditioned I-cache return collision

The #1513 scout gated the original 96-step body at all six CPU/RCP
openings after a fixed uncached read of the body page. A pair of
Count reads replaced existing NOPs beyond the helper's overlapping
indices. Both rewarm and relocated controls took 128 CPU clocks to
that checkpoint and 296 total. The collision took 473, 472 or 474
clocks to the checkpoint at opening residues 0, 1 and 2, respectively.
The remaining 168 clocks agreed in every arm. This places the full
344–346-clock collision cost before the checkpoint and accounts for
the measured spread with the launch residue. The individual refill
times inside that prefix remain unresolved.

A separate control ROM changed only the last uncached read from
`0xa01a0200` to `0xa01a0a00`. Each paired launch shared the same
CPU/RCP phase and had intersecting RI age brackets. The collision
then took 647, 649 or 648 clocks, an increase of 6, 9 or 6, entirely
before the checkpoint. Both warm controls stayed at 296 clocks and
the tail stayed at 168 in every arm. The unchanged target-row score
rejected the alternate prime. This isolates recent RDRAM row state
as a separate cause of the collision cost.

The exact score passed a second cold boot and two warm invocations.
The #1492 holdout passed between the warm runs. The scoped ROMs and
packets are in `Accu64Validation/runs/redirect-posted-phase-84a728425c60`.

## Absent RDRAM loads from halted SP DMEM

ROM `11401fd9176d4ed78e7502e2d4627ff255a0057fd6905b0a859813e1f050efbd`
passed each of eight arms on two direct SummerCart64 NTSC cold
boots with Expansion Pak and four neutral ports. Each boot
held power off for 5.030 seconds. All LW arms returned the
zero-path checksum and preserved the installed canaries,
code and guards. SP stayed halted with DMA idle. The packet
retains the MI_VERSION gate and raw RI state.

| Engine or visit order | LW minus register-only sham, Count | Native minus hardware, Count |
| --- | ---: | ---: |
| N64, sham first | +2,116…+2,176 | |
| N64, LW first | +2,073…+2,186 | |
| Selected ares | −21…0 | −2,207…−2,073 |
| Selected Mupen64Plus | −22…+1 | −2,208…−2,072 |

Both selected engines passed every functional arm. The small
first-call effects remain visible in the raw return and SYNC
brackets. Both visit orders retain the timing gap. The game-lab
+1,850 Count sample used a different body. The authored timing
bands come from the two cold packets.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `3065ac9a12df62ca7dd420a542e3599342ac29f12f08018746510d2793d714ec` |
| N64 B | `ad23b450eff70b47460cf93d09a2739c037e8df493fbbc59fa1bcf47271d10e7` |
| ares | `8a931e54e79da1d1d203cd3244eefb99c31085c5db857a8b54797ba52213b4aa` |
| Mupen64Plus | `03595456498cc0a3916d4c364b69a349b872999c52a3d7a80c86625f6e88a79c` |

The ROM-indexed validation archive holds both cold wires and
exact native receipts. The two earlier SP CPU timing cartridges
rebuild byte for byte.
[Fixture and decoder](../memory-map.md#absent-rdram-loads-from-halted-sp-dmem)


## Absent RDRAM load-use spacing from SP DMEM

ROM `6351ec7a0516415ff2c12b61c2898fd224caf92752cbc47ca52c6c1fc4d69609`
completed all 16 arms on each of two direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral controllers.
The copied LW remained at `A4000A04`. The two matched
schedules used the same eight-slot cadence. The parent
seven-slot loop retains its own captured timings.

| Engine | Immediate LW minus sham | Spaced LW minus sham | Spaced contrast minus immediate contrast |
| --- | ---: | ---: | ---: |
| N64 | +1,991…+2,044 | +1,885…+1,952 | −155…−63 |
| Selected ares | −22…0 | 0 | 0…+22 |
| Selected Mupen64Plus | −22…+1 | −1…0 | −2…+21 |

Values are CPU Count per 120 loads. Physical immediate LW
took 16,454…16,492 Count and spaced LW 16,333…16,399. The
shams took 14,446…14,468 and 14,446…14,449 respectively.
Spacing resolves part of the hardware load cost. Its remaining
cost and the distinct private loop's cost have separate bounds.
Hardware read `MI_INIT_MODE=00F`, ares `000`, and Mupen
`080` before and after each arm. Raw `MI_INTR` was zero
throughout. All guards and result signatures passed.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `f2706221e1d3e3cdd94602b1aaa4342a5e85af199200d275b03a55d374d5d59b` |
| N64 B | `79e4ee8c76315eb334a489349b75f285bbee926465e66223859a292a5aaccb7e` |
| ares | `0772b95d152bf39199dd8490b2092b2b9b332e33654f83f69dfd7cceb6aa4283` |
| Mupen64Plus | `7624ddd83f99e0183cffd151dff336f388ead5341f9881bb07da668a517b77f5` |

[Fixture and decoder](../memory-map.md#absent-rdram-load-use-spacing-from-sp-dmem)

The pre-change integrated ROM and first SAM1 build both returned
before capture when cold-started directly into the default #1494
scope. Explicit NTSC geometry initialization let the scope
complete all 16 visits and pass its guest checks. Its immediate
contrast overlapped the archived standalone band. Its spaced
contrast was +1,810…+1,863 Count versus +1,885…+1,952 archived.
The integrated capture retained raw MI.INTR `0x08`, while the
archived standalone reads were zero. The timing bands remain
as published and the capture retains this signed residual.


## Absent RDRAM load and MODE timing from SP DMEM

SAM1 uses the NTSC N64 with Expansion Pak, SummerCart64 direct boot,
four neutral controllers and the guarded empty VI window. The
64-group interleaved scope ROM SHA-256 is
`3c0a481d565bb6ac5cb36df97f825510adae72b91b3da7c267c762965b50523c`.
Both independent cold captures completed four arms with identical
masked installed selector readbacks and zero absent readbacks.
The other length and schedule cohorts keep their own raw Count
brackets, canaries and device state.

| DMEM schedule | Absent LW | Gated MODE | Both | Both minus the sum |
| --- | ---: | ---: | ---: | ---: |
| 64 interleaved, two cold boots | +97…+98 | +207 | +319…+320 | +14…+16 |
| 64 grouped | +103 | +192 | +321 | +26 |
| 256 interleaved | +493 | +842 | +1,290 | −45 |
| 256 grouped | +456 | +791 | +1,261 | +14 |

The first three columns are CP0 Count relative to the all-local
arm. The warmed cached issuer at 64 interleaved groups measured
+144 for LW, +192 for MODE and +355 for the combined arm.
On the same 64-group DMEM ROM, pinned ares and Mupen64Plus gave
−640 and −864 Count for the absent LW and zero for the MODE
contrast. Both emulators completed the four functional arms.
The exact native lock SHA-256 is
`c5be23a9d258cb8c07f2db44db0c6e48de253389c419a6031eff0ece90e226ed`.

In discovery the 256-group interleaved mixed-data arm added
2,937–2,985 Count, and its MODE arm added another 807–813.
Both diagnostic boots retained the completed guards for those
intervals. A recorder-free repeated-data-store run later changed
the closing installed-selector reads. The gated no-MODE control
reproduced the change, and the all-DMEM control retained the
original values. The qualified scope confines ordinary SW to
DMEM and keeps those discovery results separate from its timing
comparisons. The discovery archive is indexed by SHA-256
`e6b542b6fa721e4f3012e3288436cdd28174cd7e5920f900e20a554ddc721147`.

[Fixture and decoder](../memory-map.md#absent-rdram-load-and-mode-timing-from-sp-dmem)

### SAM1 MI gate and local store timing

Parameter 9 isolates the two MI_INIT_MODE stores from the
ordinary data path. The original MI pair matches the prior
all-local arm. Replacing the two gate writes with ordinary
DMEM stores increases Count from both issuer locations.

With the cached issuer the MI pair adds approximately
288 Count for 128 commands compared with the register-only
shams. At the NTSC clock ratio this corresponds to about three
RCP clocks of marginal loop time per command. The DMEM pair
adds approximately seven RCP clocks per store on the same
cached path. With the DMEM issuer, instruction fetch and the
interleaved local accesses leave the MI pair within a few Count
of the shams. These numbers characterize the fixed instruction
stream. A continuous train of unspaced MI writes would need its
own measurement.

The ROM scores the absolute loop intervals below, each through-SYNC
tail, and signed differences within each order. The tail is 60 Count
for DMEM and 2 Count for cached code, so the through-SYNC contrasts
match the elapsed contrasts. An unaligned qualification run exposed
small shifts in the DMEM-store and cached no-store intervals. Keeping
the rising RI BANK edge and selecting leads of 384 and 1,792 Count
bounded the opening at both phases. The elapsed loop still varied by
a few Count on visits with the same lead and opening bracket. The ROM
checks each visit against narrow bands that account for that residual.

| Issuer | MI pair | DMEM pair | No store | MI minus no store | DMEM minus no store | MI minus DMEM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| DMEM | 17,705–17,718 | 17,896–17,916 | 17,705–17,718 | −9…+9 | +178…+211 | −211…−178 |
| Cached | 3,490–3,500 | 3,868–3,877 | 3,202–3,212 | +282…+296 | +657…+676 | −386…−369 |

The requested ares `0a5fcfe4` and Mupen64Plus `011f42a1`
bundles pass the functional witnesses and fail the timing row.
Ares and Mupen64Plus put the two cached-issuer store pairs
within one Count of each other. Their cached MI excess over
the register-only sham is 665–667
Count, compared with about 288 on hardware. The DMEM issuer
shows the same missing difference between the store types.
Both original SAM1 selectors were replayed on both bundles
and reproduced the archived baseline counts.

Two original-console cold boots each passed all 24 arms at
both launch leads. The unselected ROM also passed warm menu
dispatch in 67.572 ms. In the two scored cold packets the MI
pair added −1…0 Count over the register-only shams in the
DMEM issuer and +288…+289 in the cached issuer. The DMEM pair
added +189…+196 and +666…+669 respectively. The actual opening
followed the selected lead by 349–350 Count for the DMEM
issuer and 134–135 for the cached issuer.

The unparameterized SAL2 selector and SAM1 parameters 1 and 5
passed their existing guest checks. The retained elapsed Count
for the absent-load arm differed from the earlier scope captures
by +38 for DMEM and +26 for cached. The all-local arm differed
by +1 at each issuer. These legacy contrasts are observations.

The archive is indexed by release ROM SHA-256
`39d66d92155c0e4b5a3dc13d4219b88c194eac715a5459740713b4f03db23c88`.
The parameter-9 scope ROM SHA-256 is
`fe777b6e32aa5f573d390d3af4d18b47f368cc55755c2350b5bccc1240aaf800`.
The scored cold packet hashes are
`714ad12b87b71ccfb29cc81c90d351f5fc15a5fbfa916d9ab670af8dc4fb5241`
and `82bb37cfeacfebf21f6d658a5bfbb78a6dd3ca47a8bcef365f4e0936d22390e3`.

### SP-local store and load order

The two-instruction parameter-10 contrast recovers the
parameter-9 no-gate measurement when both instructions access
DMEM. The paired arm is within five Count of those qualified
DMEM-issuer observations and within two Count of the cached
issuer's 3,205 Count. The first LW, subsequent adjacent SWs, center
SW and three SYNC slots are present throughout the matrix.

Interaction is pair minus SW-only minus LW-only plus the
two-register control. A positive interaction adds time when the
instructions occur together. A negative interaction indicates
overlap in the interleaved stream. The ROM checks the absolute
elapsed intervals, the signed contrasts, and the through-SYNC
tail of 60 Count for the DMEM issuer and 2 Count for the cached
issuer. Every visit scores at its own measured opening.

| Data bank | Issuer | SW excess | LW excess | Pair excess | Interaction |
| --- | --- | ---: | ---: | ---: | ---: |
| DMEM | DMEM | +95…+100 | +862…+866 | +1,055…+1,063 | +93…+101 |
| DMEM | Cached | +236…+238 | +864…+866 | +1,009…+1,011 | −95…−90 |
| IMEM | DMEM | +284…+291 | +860…+864 | +1,150…+1,157 | −3…+6 |
| IMEM | Cached | +283…+286 | +862…+865 | +1,198…+1,200 | +50…+53 |

Values are Count per 64 groups. With the DMEM issuer and DMEM
data, the pinned emulators reproduce the control and the two
isolated operations closely. Their interaction is near zero.
The extra hardware cost appears when SW and LW share the paired
schedule. With the cached issuer and DMEM data, the pinned
emulators are already about 47–48 Count high when both slots are
register operations. Their pair also has less overlap than the
physical console. The fixed adjacent stores remain in the
two-register control, so the remaining cached baseline residual
covers that wider instruction stream.

The archived ares `b9f1847f` and Mupen64Plus `e5fb2c2d`
builds reproduce the preliminary parameter-9 reference
packets byte for byte. The new scope measures the same source
and sink witnesses, elapsed Count and through-SYNC Count on the
emulators and original console. No IPL3 code or RDRAM calibration
is part of this scope.

Both cold boots passed all 64 arms. The warm menu run passed
in 85.139 ms. The first timing pass exposed a five-Count spread
in the DMEM-issuer register controls at the same observed opening.
Their Count tail and device snapshot agreed. The qualified bands
allow for that small loop-time spread and retain the distinct
interaction checks. The existing SAL2 and SAM1 parameters 1 and 9
passed on the same executable measurement paths.

The archive is indexed by release ROM SHA-256
`88fc075bc95766557877f1ffbd3748a61d6864a999bf986653fc07771cf73671`.
The scoped ROM SHA-256 is
`fb7afd555a9bc0fcbe797b11ef7fec7bd14bed27c472bab780ae47b01d3d5d36`.
The scored cold packets are
`fb8d3bf913e1db4ec9308cc396c52092f76651290af4be45ef205f4e4dd4b3a2`
and `8ad7e05a401d3cad44bf318b4fbe26101a07957615ac23b3ca738a40952bc6dd`.

### SFH1 continuing SP fetch

Two reciprocal direct SummerCart64 cold boots on the NTSC Expansion Pak
console passed all 576 visits in each order. All 144 four-way
comparisons per boot share a rising RI BANK age. The guarded DPC origin
sets the CPU/RCP phase, and the two Count triplets recover elapsed CPU
clocks from their opening and closing Count halves.

| Issuer | DMEM minus sham | IMEM minus sham | MODE minus sham | MODE minus DMEM |
| --- | ---: | ---: | ---: | ---: |
| SP DMEM or IMEM | +3 | +9 | +9 | +6 |
| Warm KSEG0 | 0 | 0 | 0 | 0 |

The signed opening-to-close differences are in CPU clocks and hold at
each path, matched phase and matched gap. For either SP issuer, the
sham takes 337–339 CPU clocks at gap zero and each extra word adds 30.
The cached sham takes 20 CPU clocks at gap zero and each extra word
adds one. The dependent DMEM LW returns 15–16 Count after its own tap.
The comparison isolates a CPU-visible cost during continuing fetch.
The taps leave the internal write grant and publication edges unresolved.

The ROM grades every opening, body, closure, ordered and dependent-read
tuple. Single Count taps admit their two-CPU-clock aperture and the
triplet closure is exact. Coherent mutations of either cold packet
reject charging MODE as DMEM on 96/96 SP visits, charging it only on
redirect on 48/48 sequential visits, hiding the IMEM write penalty for
a DMEM issuer on 48/48 visits, and applying the SP penalty to cached
MODE on 48/48 visits. Moving just the dependent return by two Count
fails 576/576 visits. These failures reach the timing result with
signed CPU-clock errors.

The MODE matrix runs on demand using the SAM1 selector preflight and
recovery path. The same ROM passes SAM1 selectors 1 and 5. The earlier
64-group interleaved DMEM receipt measured MODE minus local at +207
Count on the console, −1 on ares and +193 on Mupen64Plus. Those
grouped-stream measurements and the SFH1 single-write comparison
describe different sequences.

[Fixture and decoder](../memory-map.md#continuing-sp-fetch-after-a-posted-write)

### STL1 store train during SP fetch

Each reciprocal direct SummerCart64 cold boot passed 2,160 visits.
Each of the 180 phase-matched cohorts retained a common rising RI
BANK age across all three sources and all four store controls.
The opening Count triplet checks the phase against the protected
DPC origin. A closing triplet resolves exact elapsed CPU clocks.
The remaining single Count samples retain two-clock apertures.

| Matched change | Immediate closure | Downstream closure |
| --- | ---: | ---: |
| Leading DMEM store enabled | +6 | +6 |
| Mapped or absent LW versus DMEM LW | +3 | +3 |
| Immediate dependent ALU versus independent ALU after either external LW | +3 | +3 |
| Immediate dependent ALU versus independent ALU after DMEM LW | 0 | 0 |
| Each later store enabled | +4 | +3 |

The deltas are in CPU clocks. The ALU comparison starts at its own
cut. Each later store is compared with the same prefix and a sham
at that store's slot. One clock of its immediate excess disappears
at the next cut. The result holds with one or two later stores,
adjacent slots or one intervening ALU slot, all three read targets
and both fetch paths. Resolving a branch before the group changes
none of the elapsed or ordered tuples. Internal fetch admission
and store publication remain unobserved.

The on-demand ROM scorer rejects a hidden extra immediate clock on
324/324 affected visits and charging that clock downstream on
396/396 visits per boot. Treating an external LW as local fails
1,056/1,056 visits before any dependency charge, and omitting the
external load-use cost fails 384/384 visits after its cut. Removing
the leading store cost fails 540/540 DMEM-source visits with that
store. A two-Count slip in the separate late DMEM read fails
2,160/2,160 visits. The challenge replays the ROM grader through
numeric timing results and retains the original data guards.

The same candidate repeats the original SFH1 selectors `0x0b` and
`0x0c` and SAM1 selectors `0x01` and `0x03`. On the archived SAM1
ROMs, the fresh m855 replay gives absent-minus-local load contrasts
of −4 and +2 Count over 64 and 256 groups. The console gives
+97 and +493, and archived m862 gives +93 and +382. On archived
SFH1, m855 matches all 576 timings. m862 is one CPU clock late on
288 visits. STL1 measures the intermediate edges in a separate
instruction sequence.

[Fixture and decoder](../memory-map.md#store-train-during-sp-fetch)

### RIP1 store placement and load use

Each reciprocal direct-SummerCart64 cold boot passed 1,554 visits.
All 84 fixed-phase cohorts shared a rising RI BANK age bracket.
The guarded DPC origin and Count halves give exact opening-to-close
CPU clocks. The single Count taps retain two-clock apertures.

| Matched placement or dependency | First affected cut | Signed CPU clocks |
| --- | --- | ---: |
| Leading DMEM store versus sham | After SW, before LW | +4 |
| Leading mapped store versus sham | After SW, before LW | +10 |
| Leading DMEM or mapped store versus sham | After the LW | +6 or +12 |
| Each later DMEM store | Immediately after its slot, then next cut | +4, then +3 |
| Each later mapped store | Immediately after its slot, then next cut | +10, then +9 |
| Immediate consumer versus independent | After the first ALU slot | +3 |
| Consumer after one or two intervening slots | At and after the consumer | 0 |

The three mapped leading addresses give identical timing at every
cut in the placement grid. The same-word arm alone changes the
LW result. The mapped-versus-DMEM difference starts before the LW.
The immediate-consumer excess persists in elapsed time for the
sham, DMEM lead and same-word mapped lead. The later consumer
variants still return the expected data. The common ordered
mapped read returns 36 CPU clocks after its own opening tap.
These apertures locate the CPU-visible differences while leaving
the internal grant and publication edges unresolved.

The production grader rejects pricing the mapped lead as DMEM
before the LW on 90/90 visits and moving the same-word mapped LW
three clocks earlier on 318/318. Pricing a mapped tail as DMEM
fails 456/456, and omitting the extra immediate tail clock fails
324/324. Omitting the immediate consumer cost fails 108/108 and
charging delayed consumers fails 162/162. All 1,554 visits detect
a two-Count late post-read. Stale same-word data and a missing
second tail value produce exact failures on 318/318 and 324/324
visits respectively. Both reciprocal packets were challenged.

The same build passed both 2,160-visit STL1 selectors and all
288 arms of the original SRT1 row. The established grades were
used for those holdouts.

[Fixture and decoder](../memory-map.md#mapped-read-with-a-store-prefix)

### LCS1 external load-use and instruction supply

The reciprocal direct-SummerCart64 cold visits use the guarded DPC
origin and a rising RI BANK bracket. The two Count triplets resolve
exact CPU clocks from opening to return. Single Count observations
grade the body, ordered point and mapped readback apertures. Each
dependent/sham pair shares a phase and a BANK age bracket.
Both boots passed all 2,304 visits. The 1,152 normalized signed
pairs agree between orders, and both original RIP1 selectors
passed on the same build.

| Instruction source | SP DMEM load, immediate consumer | Mapped load, immediate consumer |
| --- | ---: | ---: |
| Hot KSEG0 | +1 | +1 |
| Cold KSEG0 next line | +1 | +1 |
| KSEG1 RDRAM | 0 | 0 |
| Halted SP DMEM | 0 | +3 |

These CPU-clock deltas hold for both the ALU and branch consumers, with
and without the disjoint mapped lead store. A one-slot gap in the ALU
arm gives zero across the matrix. The cold line adds 42–45 CPU clocks
over matched warm code at the cuts after the LW. It adds 43–44 at the
earliest outer closure because that cut's epilogue reaches the cold
line. The immediate dependency survives the added refill cost in this
layout. The results distinguish instruction supply treatments and
leave internal instruction arrival and data-forwarding events unresolved.

The ROM grader rejects treating the cold line as resident in all
576 cold visits per boot. Omitting the positive immediate delta fails
120/120 hot, 120/120 cold and 60/60 SP mapped visits. Applying the
hot mapped-load interlock to the external instruction issuers fails
60/60 SP and 60/60 KSEG1 visits. Applying the immediate cost to
one-slot-spaced cached use fails 96/96. The data grader rejects a stale
consumer signature on 672/672 executed dependent visits. The ordered
readback rejects a two-Count late return on all 2,304 visits.

[Fixture and decoder](../memory-map.md#external-load-use-and-instruction-supply)

### SRT1 installed RDRAM turnaround

[SRT1](../memory-map.md#installed-rdram-store-to-load-turnaround)
passed 288/288 arms on both cold direct NTSC SummerCart64 boots.
All six arms shared a refresh-relative opening bracket in every
group. The full compact Default row took 120.347 ms from USB
dispatch to the test-end marker. The warm sequence passed SRT1,
all 144 #1492 issuer arms, all 63 #2500 arms, and SRT1 again.
The RDRAM used inherited AUTO and refresh settings throughout.

| Gap (instructions) | Pair | Quartet | Final-store contribution | Ordered pair | Ordered quartet |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | +15…+20 | +21…+40 | +2…+20 | +19…+23 | +24…+43 |
| 1 | +25…+35 | +46…+56 | +12…+26 | +28…+38 | +48…+58 |
| 4 | −7…0 | +13…+27 | +18…+28 | −4…+2 | +15…+30 |

Intervals are signed Count per 32 groups, retaining the
per-issuer and per-address pairs in the archive. In the one-group
arm, the loop pair interaction is −5…−2 Count and the ordered
interaction is −3…+1. The train exposes the change with the
SW-to-LW gap and the remaining cost of the two later stores.
The ordered one-group isolated LW is +16…+17 Count. In the
separately archived RMW1 control on Mupen `4f78aa87`, 604/612
loads also added 16–17 Count over its 75-Count sham.

Mupen `3c6e3614`, Mupen `4f78aa87`, and ares `91578fbf`
all complete 288 arms with the code, load and final-word
witnesses intact. Each misses scored timing checks. The Mupen
cores share the console's measured opening bracket for 1/96
and 4/96 comparisons respectively. In the four shared zero-gap
groups, `4f78aa87` is −33…−32 Count on the pair interaction
relative to hardware. Ares shares 96/96 brackets. Its 32-group
pair interaction residual is −42…−30 at gap zero, −35…−25 at
gap one, and 0…+7 at gap four. Absolute and unmatched intervals
stay in the raw comparison.

The addressed request SHA-256 is
`a641ff376c31fd74f99ea6059342e7d031287e97f8c138f796ae9f63a0284abd`.
The exact scoped ROM, both console packets, signed comparisons,
compact controls and pinned native receipts are in
`Accu64Validation/runs/6f124ee9d32e2ce885e0f0509b33e62fa168dc81139e0a1907eddaa0c36ea7d3/`.

During MRD1 integration, warm ALL measured a 71-Count ordered
quartet interaction against the 35–64 Count band in the forward
IMEM peer-load case with a one-instruction gap. The three-store
and isolated-load arms completed earlier than the passing
controls, while the quartet completed later. The loop-only
interaction also missed its upper limit.

The phase survey showed distinct refresh-sensitive windows for
the zero- and one-instruction gaps. A 382-Count common lead
passed the survey but still let the one-gap ordered quartet
reach 66 Count on a separate boot. At 380 Count the one-gap arms
kept at least 9 Count of margin in both menu orders, including
after MRD1. That lead could move the zero-gap ordered quartet
below its band. The fixture uses 380 Count for the one-gap
cohorts and 384 Count for the other gaps, measured from the
closing RI sample, with one lead shared by all six arms of
each comparison. The ROM scores the same bounds on the same
train and issuer instructions.

## Uncached RDRAM opcode timing within a VI line

Two independent direct SummerCart64 cold boots ran ROM
`9e472b44779608ead3ef7962a05a46aab1b449f769d504a8cb67f0a7474a5b25`
from `1ab43d0` with libdragon `e356bf3f56f7`, NTSC, Expansion Pak,
four neutral ports and 5.030 seconds off. Each completed 544
within-line trials and 48 independent crossing trials. Device
idle state, executed results, code guards and refresh restoration
passed throughout. Each section primes its setup and call path
before its first measured opening deadline.

| Tight loop with actual inner opening intersecting +550…+850 Count | N64 cold A inner / outer | N64 cold B inner / outer | Selected and opt-in ares inner / outer |
| --- | ---: | ---: | ---: |
| Visible line 114 | 331–363 / 432–465 | 330–359 / 432–466 | 323–324 / 414–416 |
| Visible line 192 | 315–330 / 408–424 | 315–330 / 408–425 | 323–324 / 414–416 |
| Closed H_START, both lines | 297 / 381–388 | 297 / 381–387 | 297 / 381–382 |

At line 114, overlapping openings put ares 6–40 Count early in the
inner bracket and 16–52 early in the cached outer bracket. The
line 192 envelopes overlap. Selected Mupen returns 297 inner and
381 outer Count throughout the tight sweep, and misses both visible
lines. The warm tight loop takes 9 inner and 13 outer Count on N64.
The equal-slot untaken control takes 297 inner Count with H_START
closed, and also varies with visible phase. The Count-only control
takes 33 inner Count closed and 33–57 visible at line 114.

The independent 64-NOP arms keep H_START closed. All early arms
stay within the selected line. All late arms cross one transition.
The two hardware boots record these inner Count ranges:

| Late crossing | Vertical window | Line 114 | Line 192 |
| --- | --- | ---: | ---: |
| Refresh paused | Closed | 1,072–1,076 | 1,072–1,074 |
| Refresh enabled | Closed | 1,106–1,112 | 1,105–1,111 |
| Refresh paused | Passing | 1,088–1,095 | 1,092–1,098 |
| Refresh enabled | Passing | 1,125–1,133 | 1,129–1,136 |

For same-visit pairs with intersecting actual openings, enabling
refresh adds 31–38 Count with the vertical window closed and 30–43
with it passing. Passing the vertical window with refresh paused
adds 16–25 Count. All early signed counterparts are −1…+1 Count.
Hardware pause brackets are 1,512–3,554 Count. Both ares builds
and selected Mupen miss the late gate-dependent delays. Mupen
also lacks a shared opening bracket in several early cases.
The decoder keeps missing phase overlap separate from signed
measured timing and keeps the crossing grade separate from
the visible within-line grade.

The native comparison used lock `99bc6cf13fac`, selected ares
`e6ce4fd2593f`, opt-in ares `4f6ef2354084` and Mupen core
`e99136f6a711`. The ranges qualify the authored instruction schedule and measured
video apertures.

[Fixture and decoder](../memory-map.md#uncached-rdram-opcode-timing-within-a-vi-line).
The validation archive under this ROM hash retains the raw console
and native packets, loaded component pins, complete splits and
beam brackets, and default startup transcripts.

Full cold startup used main `5d007c0` and candidate `1ab43d0`.
All 872 outcomes match between the exact main repeat and candidate.
The first main boot captured the previously documented #1144
sampling transient in immediate arm 4. The immediate sequential
read returned END/CURRENT/STATUS `270318/270310/0E2`.
The held read reached `270318/270318/062` and FullSync completed.
The archive retains both main captures and the candidate capture.

## Vertical service around a line transition

Two independent direct SummerCart64 cold boots ran the same selected
UIF2 ROM `b30d2f573c132d4389a0f870bfaf14e80383f775f094041daf66d1955201a03d`
from integrated revision `4d36a71d` with libdragon `e356bf3f56f7`.
Both used NTSC, Expansion Pak, four neutral ports and more than 30
seconds off. Each completed all 144 visits and 72 passing/closed
pairs with intersecting cached openings. The projected edge brackets
were 12–29 Count wide and the refresh pause was 2,992–4,142 Count.
The ROM timing scores were 19 and 15 Count, above the four-Count
minimum in both boots.

| Transition | Programmed cut | Short outer passing minus closed | Long outer passing minus closed |
| --- | ---: | ---: | ---: |
| 114 to 116 | −32 | +14…+20 | +15…+18 |
| 114 to 116 | 0 | +19…+22 | +16…+18 |
| 114 to 116 | +32 | −1…+1 | −6…−3 |
| 192 to 194 | −32 | +22…+28 | +22 |
| 192 to 194 | 0 | +24…+26 | +24…+28 |
| 192 to 194 | +32 | 0…+1 | −1…+1 |

The delay is already present in the interval from the cached launch
to the first inner Count stamp. At the early short cut these
launches are wholly before the edge, and the first inner stamp falls
after it. The short body's inner duration is unchanged at the three
cuts in this table. The signed long-body control also retains its
negative late result at 114 to 116. The brackets resolve launches on
both sides of the edge and leave the exact request admission cycle open.

Selected ares and Mupen under reference lock `3173caabde48` completed
all 144 visits and matched all 144 same-arm cached opening brackets
against each console packet. Both recorded zero for the ROM's
before-to-after discriminator. The archive preserves their loaded
binary hashes, reciprocal comparisons, exact ROM and ELF, and raw
Count, beam, device and refresh witnesses.

Plain `RUN 1457` on the same integrated build completed the existing
544 within-line, 48 crossing and 144 origin visits. The linked legacy
wrapper and both copied bodies matched the main build byte for byte.
Both historical UIF1 captures still pass their original decoder
against the original references.

The handoff revision was
`79f43ee3bc661855d68d4cc3400be61c5bf31934d2d49d27c1c5cfa887283003`.
The archive is
`Accu64Validation/runs/730773de42359d93d1cb0698d79f49c3831b61a5f5a9033c831acb7d439ab3c6/`.
[Fixture and decoder](../memory-map.md#vertical-service-around-a-line-transition).

## Count publication across instruction fetch

Two independent direct NTSC SummerCart64 boots of UCP1 ROM
`28116e172b3b0720362eef7af16bc475d6a4c99af2266e439e9d9aad901b8a56`
passed all 108 visits each with an Expansion Pak. The observed
openings share 1,036–1,061 Count from the last live halfline-114
edge across the two boots and all arms. Both Count halves occur
in every fetch and consumer-gap combination. The guarded RI pause
lasts 1,056–1,342 Count. All 216 after-aperture VI reads report line
114 before scanout is reenabled.

Each row below pools the two console boots. Early-minus-late is the
value passed to the first ADDU less the later value of the same GPR.
Entry ends at the first architectural MFC0 value, inner ends at the
second MFC0 value, and return ends at the cached closing stamp.

| Fetch | Intervening instructions | Early minus late, Count | Entry | Inner | Return | Outer CPU clocks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Warm cached | 0 | −1…0 | 2–3 | 2–3 | 2 | 14 |
| Warm cached | 1 or 3 | 0 | 2 | 2–3 | 2 | 13 |
| Cached, cold successor | 0 | −1…0 | 24–29 | 2–3 | 2 | 57–68 |
| Cached, cold successor | 1 or 3 | 0 | 23–29 | 2–3 | 2 | 56–67 |
| Uncached | 0 | −17 | 67–74 | 83 | 18 | 336–349 |
| Uncached | 1 or 3 | 0 | 66–72 | 82–83 | 18 | 333–345 |

Across 72 matched cached pairs, invalidating only the successor
adds +21…+27 Count to entry. The immediate consumer and later GPR
still differ by at most one Count. Every immediate uncached
consumer sees exactly 17 Count less than the later value, and both
values agree after one or three intervening opcodes.

Both reference engines complete 108 visits. Each overlaps all 216
same-arm console openings. There are 77 ares and 59 Mupen comparisons
that also match both outer Count halves. Across the uncached subset
with those matches, ares is 15–23 Count early at entry,
agrees at the inner interval, and adds 16 Count to return.
It reproduces the forwarding split to within one Count.
Mupen is 32–40 Count early at entry, differs by −1…+1 on the
inner interval, and adds 32–33 to return. Its immediate consumer sees
the later architectural value. Signed outer differences for these
same uncached pairs are −7…+1 Count in ares and −8…0 in Mupen.
The two guest timing checks expose the early value and stamp placement
separately.

The fixed launcher starts at cached `80764080`, with its timed body
entered at `80764018` or `A0764018`. The only patched body word is
the first consumer. The original UIF2 selector and packets remain
the vertical control. Its two linked body images and cached wrapper
retain their instruction words after resolving the wrapper's local
prefill addresses.

The scored ROM, ELF, exact packets, phase comparisons and reference
component hashes are in
`Accu64Validation/runs/6e7325ecfc90043234a918e7a7b49107794aad94f3484f7d39e5ea6ccbe76eb5/`.
The rechecked handoff SHA-256 is
`4fcfb0ad914a588f15e873199d4c4142eeb1502f790021c3aa02b5d1ffdd36f5`.

## CCR1 consecutive Count returns from halted SP memory

Both #1457 reciprocal selectors passed all 2,088 visits on independent
direct SummerCart64 NTSC Expansion Pak boots. Both use a warmed SCR1
caller, a fresh DPC Count origin and the same stopped-NTSC horizontal
configuration. The two opening ages are 416–452 and 672–708 Count from
the bracketed rising BANK. All six combinations of CPU/RCP residue and
Count half are represented at each tested entry alignment in both SP
banks. The unchanged SCR1 `0x0c` holdout passed all 864 visits.

The adjacent Count write returns `0/14/29` with the late tap at 74
Count and the first closing stamp at 76 with half zero. At a one-slot
gap they read `14/29/44`, followed by 89 and 91. At a two-slot gap they
read `29/44/59`, followed by 104 and 106. The eight-slot control adds
the same 15 Count per slot. The three entry alignments and the prior
read treatments agree on the new-epoch tuple. Compare and NOP retain
the old Count and both take 120 CPU clocks from the first prior read
to the first adjacent post-slot read.

All 216 independently matched third-read and same-slot NOP controls
per boot agree at the late tap and closing triplet. The measurements
resolve zero net added CPU clocks after the third acquisition in this
schedule. Offline replay rejects `0/14/30` in every one of the 144
adjacent full sequences per boot. The same +1 Count perturbation fails
in 108 more visits that elide the middle read. A shifted epoch, changed
later tap or wrong closing half fails independently. The previous SCR1
scope samples one SP MFC0 through an immediate consumer and a delayed
copy. Its 72 closest zero-seed SP visits do not independently observe
a third acquisition. [Fixture and decoder](../memory-map.md#consecutive-count-acquisitions-from-halted-sp-memory)

## Count publication and the immediate consumer

Two original NTSC SummerCart64 cold boots with an Expansion Pak
and four driven neutral ports passed all 576 SCT1 rows each for
#1457 selectors `0x1c` and `0x20`. Each run covered six realized
CPU/RCP phases, both Count halves, both RAM aliases and both visit
orders. All 72 matched sets in each packet had intersecting
RI BANK brackets. The existing SCR1 and YRF1 cold controls passed.
The separate #1355 cold control retained zero in the IPL3
after-reset ledger.

The table lists KSEG1 with a nonzero Count write. Early and late
are Count ticks from the seed. The closing triplet reports CPU
clocks from that same epoch.

| Gap | Dependent SW or copy early / late | Independent SW or NOP late | Dependent SW close | Independent SW close | Copy close | NOP close |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 0 / 16 | 16 | 504 | 504 | 498 | 498 |
| 2 | 17 / 34 | 33 | 507 | 504 | 501 | 498 |
| 8 | 116 / 133 | 132 | 507 | 504 | 501 | 498 |

With Count retained, the outer KSEG1 duration is measured from
the third opening stamp. At all three gaps the dependent SW
takes 640–642 CPU clocks by phase, the independent SW takes
637–639, the copy takes 634–636, and the NOP takes 631–633.
The exact closes differ by six clocks when a store is added at
the same dependency and by three when a dependency is added at
the same store condition. With a Count write, gap 1 absorbs
the dependency difference while the six-clock store difference
persists. On the warmed KSEG0 alias the dependent arms add one
clock and changing the store condition leaves the close equal.

The supplied SCR1 and YRF1 native packets reproduced byte for
byte on ares `a1f53fbe` and Mupen `3d659517`. Both completed
576 SCT1 rows and failed the guest timing grade. At gaps 2 and 8
both reported the early and late Count two ticks sooner on the
register copy as well as on the dependent SW. From gap 2 to gap 8
the values advance by 99 Count ticks on hardware and both
models. The early offset thus survives removal of the store
while the measured change over those six extra fetches agrees.
Ares reproduces the six-clock store contribution but has a
one-clock dependency contribution at all three write gaps.
Mupen gives a one-clock dependency contribution and equal closes
for a store and its matched arm without a store. These checks
separate the visible effects at the fixed closing stamp.

The `uncached-count-store-turn-c56ceb74f6f1` archive contains the
five scoped ROMs, raw packets, exact handoff and native comparison.
[Fixture and decoder](../memory-map.md#count-publication-and-the-immediate-consumer)

### Halted SP Count consumers

The two direct NTSC SC64 boots of #1457/`0x24` and /`0x28`
each passed 576 SCT1 rows and 72 matched RI BANK groups.
Both SP mappings, all six realized phases and both visit orders
reproduced the same per-phase Count and closing-half expectations.
The ROM ran the unchanged SCR1 setup and recovery. The RAM SCT1,
SCR1, YRF1 and IPL3 Count controls passed.

For all three gaps, the dependent SW and register copy report the
same early Count and all consumers report the same late Count.
The store adds three CPU clocks at the same dependency in either
epoch. In the seeded gap-zero pair the dependent closes are one
CPU clock earlier than their independent controls. The other
dependency contrasts are zero.

The same forward ROM completed 576 rows with all fixture guards
on ares `a1f53fbe` and Mupen `3d659517`. Both match the seeded
Count observations. In the retained arms, the immediate dependent
value is one Count late on six of twelve visits for each consumer,
gap and SP mapping on both models. The discrepancy survives the
register copy. In Mupen, the seeded gap-zero copy closes at 455
CPU clocks versus 451 on hardware, and the NOP at 454 versus 452.
Ares closes the copy at 452 and matches the NOP. These observations
constrain both consumer timing and store turnaround at the fixed
clock cut. Individual opcode fetch grants remain unresolved.

The addressed SHA-256 is
`727c27179ba107125a71d779101ca1c1a7823133a8ffc3afd30bf1f05b91a91e`.
The forward ROM SHA-256 is
`0edfe1df30e335deb33b4ea4982dca1ad3f15b5d8c9c1bb414df7124ae32a1af`.
The captures, pinned emulator receipts and signed comparisons are in
`Accu64Validation/runs/sp-count-consumer-return-727c27179ba1/`.

### Free-running Count branch interval

The original NTSC Expansion Pak console passed all 2,160 CBI1
rows in each of the #1457 scopes `0x2c` and `0x30`. Every
normalized timing value agreed between the reciprocal runs.
The four placements at `0xa4000800`, `0xa4000810`,
`0xa4001800` and `0xa4001810` shared the same timing at each
of the six phases. The independent DPC origin sets the launch
phase of the warm opening triplet. The RI BANK edge bracket,
blanked and stopped VI, and halted DMA-idle SP status checked
the setup in every row.

| Arm | Final SW from opening MFC0 (Count) | Late GPR from opening MFC0 (Count) |
| --- | ---: | ---: |
| Immediate, first SW present | 45–46 | 62 |
| Target 899, 900 or 901, first SW present | 1,005–1,006 | 1,022 |
| Immediate, first SW replaced by ALU | 45–46 | 60 |
| Target 899, 900 or 901, first SW replaced by ALU | 1,005–1,006 | 1,020 |

The final SW agrees with the cold DMEM measurements at zero
and 900 Count. Replacing the first SW with an ALU instruction
moved the outer close three CPU clocks earlier. Exchanging the
two first-store operands left the measurements equal. With a
common successor and the same four NOPs, taking the initial
branch added one 30-clock SP fetch slot relative to falling
through. CBI1 scores the final SW and the late GPR independently.

The loop read advances by 60 Count each trip. Target 930 exits
on a read at 930 or 931 depending on phase. Target 931 takes
another trip in the three phases that read 930. Target 932 takes
another trip in all six phases. The ROM applies the same
first-exit rule to the full sweep.

The ROMs, original-console packets and archived cold comparison are
in `Accu64Validation/runs/sp-count-branch-interval-a9d4c9fdb732-scoped/`.
[Fixture and decoder](../memory-map.md#free-running-count-branch-interval)

### Store spacing after a free-running SP Count read

Both scored direct SC64 cold boots passed all 480 CSS1 rows.
Their phase-normalized observations match each other and the two
reciprocal scouts at all six SCR1 launch phases in both halted SP
banks. The enclosing bracket advances 30 CPU
clocks per added instruction. The final Count observations advance
15 Count per added instruction when that instruction precedes MFC0.
The results below subtract those position changes before pairing
each store with its ALU or register-copy control.

| Gap | First SW minus ALU, CPU clocks | Final SW minus copy, CPU clocks | Early consumer minus late GPR, Count |
| --- | ---: | ---: | ---: |
| Zero | +3 | +4 | −17…−14 |
| First SW to MFC0, 1–3 slots | +3 | +4 | −15…−14 |
| MFC0 to final consumer, 1–3 slots | +3 | +4 | 0 |
| Final consumer to return, 1–3 extra slots | +3 | +3 | −17…−14 |

No gap in the tested range removes the first SW cost. Moving
the MFC0 by one slot changes its early aperture by +2 Count
relative to the first-ALU control after position adjustment.
With two or three such slots the early aperture differs by
+1…+2 Count, and the late GPR differs by +1…+2 Count. The
same effects appear in the register-copy arms. One slot after
MFC0 aligns both kinds of consumer with the late GPR. A slot
after the consumer changes the enclosing cost of the second SW
by one clock while leaving both Count observations fixed.

The ROM checks the joint opening, consumer stamp, late GPR and
enclosing CPU clocks at each realized phase. Both pinned native
references complete the forward scope and fail its timing grade.
They also show agreement between the consumer and late GPR with
a post-MFC0 slot. Ares gives +2 or +3 clocks for the first SW,
and Mupen gives +3 on every matched pair. These reference builds
have a different opening Count interval from the physical console.

The retained traces cover the original CBI1 characterization and
the scored successor under request SHA-256
`fcf8ae5cc3953284761af6cb58f868ea8b748cef142ebd532c1516158628d4b3`.
The evidence is in
`Accu64Validation/runs/sp-count-store-spacing-fcf8ae5cc395-scoped/`.
[Fixture and decoder](../memory-map.md#store-spacing-after-a-free-running-sp-count-read)

### Two stores before a free-running SP Count read

Two direct SummerCart64 NTSC cold boots with Expansion Pak passed all
288 C2S1 rows each. Both scout orders agreed with every scored tuple.
The CSS1 forward and reverse controls each matched all 480 archived
rows. The CBI1 control matched all 2,160 archived rows. Compact
Default #1457 passed.

Each store adds three CPU clocks to the enclosing interval, so both
stores add six at all tested spacings, phases, and instruction banks.
The opening Count has zero interaction in every cell. Below,
interaction is both minus first minus second plus neither. The Count
columns use Count ticks and the closing column uses CPU clocks.

| Slots between stores | Slots before MFC0 | Realized phases | Immediate interaction | Late interaction | Closing interaction |
| --- | --- | --- | ---: | ---: | ---: |
| 0 | 0 | 0, 4, 5 | 0 | 0 | 0 |
| 0 | 0 | 1, 2, 3 | 0 | −1 | 0 |
| 1 or 2 | 0 | All | 0 | 0 | 0 |
| 0, 1 or 2 | 2 | 0, 4, 5 | +1 | −1 | 0 |
| 0, 1 or 2 | 2 | 1, 2, 3 | −1 | +1 | 0 |

The adjacent stores have additive closing cost even when the
Count copies differ by a tick from the additive prediction.
The observed stamps constrain that cost and those publication
edges. The depth of the instruction-response queue remains unmeasured.

Mupen core `eede4613` matched 276 of 288 rows in each order.
The runtime components and packet driver matched the historical
bundle hashes. The rebuilt bundle has a new source-build manifest.
Every mismatch was in the SW/SW arm with no gap at either position.
Mupen added one closing CPU clock at all six phases in both banks.
It also added one late Count tick at phases 1–3 in both banks.
The opening and immediate copy agreed throughout.

The ROMs, original-console packets, signed interactions and
reference evidence are in
`Accu64Validation/runs/sp-count-two-stores-6d9594ebc66c-scoped/`.
[Fixture and decoder](../memory-map.md#two-stores-before-a-free-running-sp-count-read)

### Load and store slopes with instruction issue from halted SP

Original NTSC Expansion Pak direct boots passed all 480 SCS1
visits each in #1457 selectors `0x44` and `0x48`. The two
orders have intersecting BANK apertures for all 480 reciprocal
pairs. The 1-, 4-, and 16-iteration tuples agree at every
phase and placement, including all three interior Count
offsets and the enclosing CPU-clock duration. The caller gates
the opening against the DPC origin and records the realized
Count half and the preceding rising BANK bracket.

The short durations have an enclosing intercept of 632 CPU
clocks at phase zero. Phases 1 and 4 add two clocks to the
intercept and phases 2 and 5 add one. The measured slopes below
are CPU clocks per iteration from the 4- and 16-iteration
cuts. Each also describes the one-iteration duration with that
intercept and phase.

| Input | ALU | LW | SW | LW and independent SW | Dependent copy |
| --- | ---: | ---: | ---: | ---: | ---: |
| DMEM | 210 | 237 | 213 | 240 | 240 |
| Cartridge | 210 | 423 | 213 | 426 | 426 |

An independent SW adds three clocks per iteration in either
data region and at either instruction bank. The load/store
interaction is zero in the short enclosing durations, and
the dependent SW matches the independent SW. The inner Count
can round its odd-clock deltas to different ticks depending
on the half at publication. Every visit measures 150 Count
ticks from the terminal tap to the post-padding tap.

The 64-iteration bodies can exceed their shorter-cut
projection by 0, 3, 6, or 9 CPU clocks. The two scored
orders differ by up to six clocks in the complete bracket
at that length. In the closest changed ALU scout pair, both
visits use IMEM, phase 3, and an identical 417–447 Count
BANK aperture. The interior body measures 6,841 and 6,840
Count ticks, with identical entry and drain intervals and
enclosing durations of 14,075 and 14,072 CPU clocks. The
first difference appears in the interval before the terminal
tap even without a load or store. The two scored cartridge
read/write arms follow the short projection at 64 words in
both orders. The long body durations remain observational.

The 256-byte cartridge span begins at `0xb02eb200` in the
scored ROM and has no PI page crossing. The original console
reported SummerCart64 firmware 2.20.2 and enabled the exact
short cartridge timing grade with the fixture's `0x40/0x12/7/3`
Domain 1 settings. The fixture restores the original settings
after the measured visits.

Both C2S1 holdouts, #1457/0x3c and #1457/0x40, matched
their 288 archived timing tuples. The compact #1457 preflight
passed. The #2842 Count-destination holdout passed all 288
visits after its move into the Count-write overlay, retaining
the second MFC0 at `0x801a415c`.

The addressed request SHA-256 is
`53c56aea09d3b5fb79a01c11ff2d6a80289546e11c957c69f99202614f78101e`.
Exact ROMs, raw packets, reciprocal comparisons and holdouts
are in `Accu64Validation/runs/sp-copy-stream-slope-53c56aea09d3-scoped/`.
[Fixture and decoder](../memory-map.md#load-and-store-slopes-with-instruction-issue-from-halted-sp)

### Runtime PI word slopes

Two independent NTSC direct boots passed all 1,350 PWL1 visits
per order at #4054 selectors `0x01` and `0x02`. All 1,350 pairs
share a rising-BANK age bracket at the realized DPC-relative
phase. The compact Default dispatch passed in 94.513 ms from
the USB command to test end. The stock cold Default report
passed all 1,771 rows with #4054 as the only by-ID change
from the qualified base. The existing #1457/`0x44` SCS1 scope
passed all 480 visits on the same build. All 360 short SCS1
visits reproduced the archived timing exactly.

At `40/12`, the first cart LW adds 213 CPU clocks over ALU at
all three sites. The 4–16 slope is 213 clocks per word in both
SP banks and 213.5 in cached RDRAM. The fitted intercept of
this load-minus-ALU contrast is zero in SP and −1 to 0 clocks
in cached RDRAM. Either single LAT/PWD increase adds 24 CPU
clocks per word, and both add 48. Occasional extra three-clock
SP samples give a 0.25-clock-per-word deviation in the fitted
single-factor slope. LAT `41` adds 1.5 clocks per word in
cached RDRAM and zero in the SP loops over 4–16 trips. The
matched 64-trip page crossing has no repeatable extra cost
resolved above the visit-to-visit deviations.

Pinned ares a498 and Mupen m502 complete all visits with the
functional guards intact and reproduce the LAT/PWD slope
contrasts. At the base tuple, both give 215 CPU clocks per
word for the cached load-minus-ALU interval. Each native
packet has 16 timing misses in the warm 16-trip local SW
control, all one CPU clock early.

The addressed request SHA-256 is
`c7dea1750c648351effca4487f36020db40a7e3e54e5bf37f6cc67cf7d45e26f`.
Exact ROMs, packets, controls and engine identities are in
`Accu64Validation/runs/scs1-runtime-pi-word-slopes-23506997-scoped/`.
[Fixture and decoder](../memory-map.md#runtime-pi-word-slopes)

### Adjacent SP store and cartridge word read

Original NTSC Expansion Pak direct SummerCart64 boots passed all
312 SAC1 visits per order in #1457 selectors `0x74` and `0x78`.
Every reciprocal pair agrees on the enclosing CPU clocks and all
six relative Count intervals, with intersecting BANK launch
brackets. The full closing triplet clears the earliest fitted
refresh opportunity by at least 1,040 Count ticks. The cartridge
words start at `0xb02fee00` and stay in one 512-byte page at the
SCS1 Domain 1 tuple.

| SP issuer and data slots | Extra CPU clocks at 1 trip | Extra CPU clocks at 4 trips |
| --- | ---: | ---: |
| IMEM, SW immediately before LW | 3 | 12 |
| IMEM, SW in a taken branch delay slot before target LW | 3 | 12 |
| IMEM, one or two ALU instructions between SW and LW | 0 | 0 |
| DMEM, LW before an independent SW, with zero or one ALU instruction between | 0 | 0 |

The extra is the combined arm minus the separate LW and SW
arms plus the ALU baseline, calculated at each DPC/Count opening.
The dependent DMEM SW has the same timing as its independent
control at both spacings. The IMEM adjacent excess is already
visible inside the final trip. Its Count difference depends on
the opening half and the length. A whole-tick difference of
one can also appear in the zero-excess controls due to each
arm's Count rounding. The ROM grades the projected offsets
of both taps for each visit and the exact enclosing duration.

Both archived passive ledgers contain 1,007 IMEM-order
adjacencies and 1,008 opposite DMEM-order adjacencies. The
archived `a432Cfinal-24` and `m432Cfinal-24` diagnostic captures
both place the first pre-reset Count 14,171–14,189 ticks ahead
of the two original-console #1355/0x24 captures. The game
ledger and the diagnostic use distinct boot layouts. SAC1
isolates an adjacency cost and leaves the #1355 residual
unattributed.

ROMs, raw packets and matched comparisons are in
`Accu64Validation/runs/sp-adjacent-cart-word-d7cb50439803-scoped/`.
[Fixture and decoder](../memory-map.md#adjacent-sp-store-and-cartridge-word-read)

### Odd PI latency and the next SP-resident instruction

The direct SC64 SOR1 scope at #4055 uses the stock-header ROM
and writes the four Domain 1 LAT settings at runtime. The
same load PC and cart word are used for each geometry. The
intended SP instruction bank runs all six DPC-origin phases.
The other bank repeats the geometry in both Count halves
at a common RCP residue. Both direct boots passed all 1,408
visits with identical durations and intersecting BANK brackets.
The complete closing triplets clear the lower bound of the
next fitted opportunity by at least 1,033 Count. All 88
compact packet aperture and timing pairs match the full sweep.
The compact Default dispatch passed in 110.600 ms from USB
command to guest test end. The SAC1 holdout reproduces all 312
timing tuples from its published reciprocal control.

On the calibrated SummerCart64, an immediate dependent store
or integer use adds three CPU clocks per trip for both
`41−40` and `43−42`. The preceding straight and delay-slot
stores, immediately following independent store, and one-slot
gapped dependent consumers add zero for either odd step. All
cart-load arms add three for `42−40`. The one-trip pair tap
sees the immediate-dependent increase as one or two Count
ticks, with the exact value determined by phase.

Pinned ares a498 and Mupen m502 add three clocks per trip for
both odd steps in all cart-load arms. Both also have an
internal one-Count mismatch in the gapped store-only control
while keeping its enclosing clocks. The hardware's immediate
dependent-use cost would add 1,512 Count to a 1,008-word copy,
consistent with the independent BCD1 LAT +1 observation of
1,491–1,603 Count across the early startup path.

The addressed request SHA-256 is
`a9a140bc27d78883c7966db9e57e2326bab1700150679ed87061529e1ed98e70`.
ROMs, raw packets, aperture comparisons and controls are in
`Accu64Validation/runs/sp-cart-odd-return-a52dec4b-scoped/`.
[Fixture and decoder](../memory-map.md#odd-pi-latency-and-the-next-sp-resident-instruction)

### Cartridge-issued SP loads and the redirect to SP memory

CSJ1 uses #4055 selectors `0x04` and `0x05` for the two
six-phase orders and `0x06` for the two-phase compact crosscheck.
All rows use Domain 1 `40/12/07/03`. Same-PC mapped bodies
contain twelve cartridge words and finish through a common JR
layout. The direct-cartridge tail reloads its target from the
first of four descending DMEM words after four IMEM stores.

The forward and reverse direct-SC64 cold boots each pass all
168 visits and reproduce every reported timing interval.
The 56-visit compact selector reproduces phases 0 and 3.
The rising RI BANK bracket and DPC-calibrated Count phase
match across traversal orders. The forward opening ages are
545–548 Count from the bracket's upper stamp. The VI_CURRENT
echoes stay zero. The first variant is at physical
`0x10312c00`, with mapped entry `0x04000c00` and
4 KiB variant spacing. The DMEM redirect target is
`0xa4000140`.

The console's enclosing clocks at phases 0 and 3 are below.
Phases 1 and 4 take one clock fewer. Phases 2 and 5 take one
clock more. Both load-source banks give the same result.

| Preceding slot | Loads | Jump to cartridge | Jump to DMEM | Load minus matching sham |
| --- | ---: | ---: | ---: | ---: |
| Sham | 0 | 3242 | 2684 | 0 |
| Sham | 1 | 3269 | 2711 | +27 |
| Sham | 4 | 3350 | 2792 | +108 |
| IMEM SW | 0 | 3245 | 2687 | 0 |
| IMEM SW | 1 | 3278 | 2720 | +33 |
| IMEM SW | 4 | 3359 | 2801 | +114 |

The immediately preceding store costs three clocks on its own
and adds six more in the presence of a load. Only the first
load carries the six-clock interaction. The redirect window
from its pre-JR Count tap to the first target instruction is
324 Count for cartridge and 45 Count for DMEM, independent of
the measured loads and store. Moving the redirect to DMEM
saves 558 CPU clocks through the closing triplet. The direct
tail adds 114 CPU clocks over its sham. The matched immediately
dependent JR adds zero over the independent JR.

The requested Ares `19eafc595f96231a295c315aaa8a1d03d5e59baf`
and Mupen `5428b35472342318b54b5de877f54009b27acb28` reproduce
the quiet four-load and DMEM redirect totals in the primary
arms. The one- and four-load DMEM redirects following the IMEM
store are both six clocks early. The direct active tail is six
clocks early on Ares and six to nine early on Mupen. The native
interior Count taps for mapped execution also shift time from
entry into the redirect or return segment while leaving the
enclosing quiet totals essentially unchanged. The direct tail
largely removes that tap displacement and retains the shortfall.
The post-training experiment resolves the local store-to-load
interaction and leaves the rest of the earlier boot residual
open.
Both native builds pass the in-ROM functional and aperture
checks. Their packets retain raw timing because they do not
report the calibrated cartridge identity.

The existing SOR1 compact and forward paths pass 88 and 1,408
visits respectively. Both reproduce all of their archived
timing tuples at matched BANK openings.

The scoped ROMs, reciprocal packets, native receipts and
portable decoder are in
`Accu64Validation/runs/cart-sp-stack-reload-ef86d32a99b-scoped/`.
They address request SHA-256
`ef86d32a99b3acbafa8167d574c47e7997a39e38b0e324e69a55d48937813b22`.

[Fixture and decoder](../memory-map.md#cartridge-issued-sp-loads-and-the-redirect-to-sp-memory)

## Reciprocal VI origin during uncached RDRAM fetch

Two independent direct SummerCart64 cold boots ran ROM
`66b82ba18c4aefdcc0f95cdcb971991bf817b1c5aacfc7a0391ed9b79a395898`
from `f201ed4`, with libdragon `e356bf3f56f7`, NTSC, Expansion Pak,
four neutral ports and 5.030 seconds off. Each completed all 144
origin trials and the existing 544 within-line and 48 separate
crossing trials. Origin readback, code and framebuffer checks pass.

Every signed pair below comes from the same boot, line, requested
delay, and cached Count phase, with intersecting actual inner
opening brackets. The two visits may differ. Multiple matches
can share one trial, and all trial indices and brackets are retained.

| Shifted minus baseline | Matched pairs | Inner Count | Cached outer Count |
| --- | ---: | ---: | ---: |
| Visible line 114, `+180` hex | 61 | −51…−15 | −48…−16 |
| Visible line 192, `−180` hex | 66 | +16…+53 | +8…+45 |
| H_START zero, line 114 | 89 | 0 | −6…+6 |
| H_START zero, line 192 | 75 | 0 | 0 |

The six-Count closed outer excursions at line 114 are in the
outer-start to inner-start span. Phase-matched repeats at the
same origin independently reproduce the six-Count spread.
Line 192 has zero same-origin spread. The scorer requires a
zero closed inner result and uses the repeat spread for the
closed outer control. Visible scores use the sign of each bracket.
The offset-to-scanout-row relationship is inferred from the
programmed geometry. The guest observes VI_ORIGIN and CPU timing.

Exact ares `e6ce4fd2593f` and Mupen core `e99136f6a711` under lock
`99bc6cf13fac` completed all controls. Both pass the closed-origin
grade and miss both visible directional contrasts. Ares gives
zero in both brackets at 114 and −1…+1 inner and 0…+1 outer at
192. Mupen gives zero for both brackets at both lines. The
within-line and refresh/vertical crossing grades remain separate.

[Fixture and decoder](../memory-map.md#reciprocal-vi_origin-controls).
The exact ROM archive contains both raw N64 and native packets,
component identities, decoded Count brackets and signed pairs,
and default startup comparisons.

The complete cold startup gate used `a9fddd7` and `f201ed4`.
Their default ROM payloads match byte for byte after normalizing the
displayed revision and ROM header checksum. All 872 outcomes match
by ID between the third main boot and the candidate. The earlier
main boots record the documented #541 P2 reset response and #1144
mixed-sample transients. Both transcripts remain in the archive.
The second boot's #1144 immediate snapshot shows
`270318/270310/062`, followed by a held `270318/270318/062` and
successful FullSync.

### Exact 48-byte row 13 at matched launch phase

Standalone ROM
`35f56397ee2fde1a93e9b5b752124b9d41465aefc585e3601fe32037ea9e86a6`
ran 336 arms per boot on two direct SummerCart64 cold starts
with NTSC, Expansion Pak and four neutral ports. Both passed the
device, geometry, code and guard checks. Both visited each phase
and Count half at every matched opening age in each reciprocal visit.
The opening-age brackets covered the requested age in 160 and 158
trials respectively. The DPC stayed at `A8` with CURRENT zero.

The uncached 19-word body and its original inner Count sequence match
the earlier physical X7 and direct SC64 cartridges, which reported
264 and 270 inner Count at halfline 114. Their subline opening ages
and Count halves were unobserved. The prior 5% comparison and the
independent four-repeat 16-byte phase ROM retain their original scope.
The earlier Accu64 `66b82ba1` ROM rebuild is byte-identical to its archive.

| Opening age (Count) | H_START | N64 inner Count | N64 cached outer Count | N64 outer CPU cycles |
| ---: | --- | ---: | ---: | ---: |
| +596 | Zero | 231 | 315–322 | 630–643 |
| +596 | Visible | 264–279 | 349–386 | 697–772 |
| +666.5 | Zero | 231 | 315–321 | 630–643 |
| +666.5 | Visible | 264–295 | 365–393 | 729–787 |

The inner measurements are architectural Count readings. The cached
outer bracket encloses the call and return. Its half-resolved duration
is reconstructed from the opening and closing cached Count stamps.
The launch half describes the cached caller. The separate VI_CURRENT
bracket bounds the opening age and the CPU-cycle phase is matched
within each boot. The two ages refer to overlapping observed bounds
at +596 and +666.5 Count.

Both cold runs resolve positive visible-minus-closed timing in the
inner and cached outer brackets. The pooled signed intervals are
+33…+48 inner and +31…+71 outer Count near +596, and +33…+64
inner and +47…+78 outer near +666.5. The visible cached-half
contrasts span both signs in each boot. The delay also appears
in the half-resolved outer CPU-cycle count, establishing elapsed
scanout delay beyond one-Count reporting quantization.

The sealed ares executable `be161b0a` and the quiet-SP-only
relink `bea25664`, under lock `610540fd`, cover both ages and
give the same absolute timing ranges. Each records 231 inner and
315–316 outer Count with H_START zero and 250–251 inner and
341–342 outer Count with H_START visible. The visible shortfall
also appears in the cached outer bracket. The selected Mupen core
`909f7225` passed the functional checks. Its actual opening-age
brackets missed both requested ages on this grid, so its
231 inner and 315 outer Count are retained as unmatched samples.

The ROM-hash archive retains the two cold packets and USB wire,
the separate scout, the original X7 and SC64 receipts, all three
native packets with build identities, the raw Count and VI
brackets, and signed comparisons by age, visit and phase.
The default cold startup gate from `45db286` to `4427bf3`
matched all 873 outcomes on the same console. The default
loaded payload differs only in the displayed revision.

[Fixture and decoder](../memory-map.md#exact-48-byte-row-13-at-matched-launch-phase).

### Row 13 at +749 Count

Two direct SummerCart64 NTSC Expansion Pak cold boots of
`9863008f2563c0dfef256f60aa210a1e4282cdc16c28147e32881a94a7992797`
each passed 504/504 arms with zero launch-phase errors. The +749
Count focus covers all 24 visit, visibility and launch-phase cells
on each boot. The +596 and +666.5 controls also cover every cell.
At +749 the hardware opening comparisons use 77 and 76 focus
samples, respectively, from boots A and B. The edge bracket is
31–33 Count wide on hardware and is retained with each sample.

The exact 19 words match the original `35f56397` cartridge. The
extended profile sets VI_ORIGIN to `0038FA80` and launches the
uncached routine at `A0764000`. The linked cached timing caller
uses the same instructions and addresses as on main. The linked
row 48 and earlier phase/origin probes retain their exact code.

| +749 Count | Inner Count | Cached outer Count | Outer CPU cycles |
| --- | ---: | ---: | ---: |
| N64 closed | 231 | 319–320 | 638–640 |
| N64 visible | 264–299 | 352–390 | 705–780 |
| Selected and candidate ares closed | 231 | 315–316 | 630–632 |
| Selected and candidate ares visible | 250–251 | 341–342 | 682–685 |

The selected ares executable `7a8d6f048e71` under lock
`daf0c6cdefcf5d5a4be3d82813811001a7ca71e5826839ee8f4dfc3c6613c8c8`
and candidate `73608d2`, executable `009c22d3c112` and bundle
manifest `07988a253db7`, produce byte-identical scoped packets.
Each matches all 24 +749 cells against each cold boot, including
the same scheduled delay in every cell.

| H_START | Ares minus N64 inner Count | Ares minus N64 outer Count | Ares minus N64 outer CPU cycles |
| --- | ---: | ---: | ---: |
| Closed | 0 | −5…−3 | −10…−7 |
| Visible | −49…−13 | −48…−10 | −96…−20 |

The native visible deficit persists in the half-resolved outer
CPU-cycle measurement. At +596 and +666.5, hardware retains
231 closed inner Count and 264–279 and 264–294 visible inner
Count, respectively. The archive keeps the complete earlier
controls and the individual signed comparisons.

| Raw packet | SHA-256 |
| --- | --- |
| Console A | `6192eb2c0874f4616d758d5ec85fd0670dd78bc7b4f1d64582486278c7373f28` |
| Console B | `e117d031d16d54868e6665c69d3529031752c7a9a645bb27f91fb08ca7c53676` |
| Selected and candidate ares | `dfd822cc481e29da8c92c06edd9f484d0ca805205a1b5792b18460a4db497b45` |

The archive `4fe52ef5efc106096de8d85aa35c16ae7991dafff572b8faca6af349e91246f0`
retains both ROMs, the ELF, complete USB and native packets, build
receipts and linked code checks.
[Fixture and decoder](../memory-map.md#exact-48-byte-row-13-at-matched-launch-phase)

### Exact four-repeat row 48 at matched launch phase

Standalone ROM
`01abb1b5b62430c3d6e550af606886e23dc7c75b1974478c25ab34d046ad2f3f`
ran 624 arms on each of two cold direct SummerCart64 NTSC boots with
an Expansion Pak. All opcodes, guards, device checks and VI apertures
passed. The DPC stayed at `A8` with CURRENT zero. There were 226 and 221
samples whose observed uncached opening brackets contained the target age.
Both visits on both boots covered all three cached launch residues and
both Count halves in each VI mode at each age.

| Opening age (Count) | H_START | N64 inner Count | N64 cached outer Count | N64 outer CPU cycles |
| ---: | --- | ---: | ---: | ---: |
| +674.25 | Zero | 297 | 381–387 | 762–775 |
| +674.25 | Visible | 330–369 | 447–471 | 894–942 |
| +704.25 | Zero | 297 | 381–387 | 762–774 |
| +704.25 | Visible | 330–368 | 431–469 | 863–938 |

Selected ares `be161b0a` and the detached warm-byte executable
`cf2d580e` produced byte-identical packets. At both visible openings
they measured 323–324 inner Count, 414–416 outer Count and 828–832
outer CPU cycles. Native and physical intervals intersect at the
requested age in all 48 cells per boot when matched by visibility,
visit, launch half and CPU/RCP residue. The VI read bracket bounds
the physical opening age. The half and residue refer to the cached
launch stamps.

| Visible opening (Count) | ares minus N64 inner Count | ares minus N64 cached outer Count | ares minus N64 outer CPU cycles |
| ---: | ---: | ---: | ---: |
| +674.25 | −46…−6 | −56…−31 | −111…−63 |
| +704.25 | −45…−6 | −54…−16 | −108…−33 |

Requiring the same scheduled delay as well gives 4 and 5 of 12 visible
cells at +674.25 on the two boots, and 12 and 10 at +704.25. In those
subsets the inner differences are −39…−6 and −44…−22 Count,
respectively, and the outer differences are −50…−31 and −44…−16.
With H_START zero both ares packets match the 297 inner Count result
at both ages. Selected Mupen `909f7225` also measures 297 with either
H_START mode. It has all 48 actual-opening cells per boot using
different scheduled delays. The selected lock is `610540fd`.

The retained legacy passive trace has 647 CPU cycles between the
two MFC0 instructions in both ares builds and an even opening sample.
At +674.25 the two following uncached NOP fetches take 35 and 36 CPU
cycles. At +704.25 they take 36 and 35. Accounting for the ages of
the two forwarded values gives
`floor((647 + 36)/2) - floor(35/2) = 324` and
`floor((647 + 35)/2) - floor(36/2) = 323`. This explains the legacy
one-Count change. The independent outer-cycle deficit in the new
fixture measures a larger visible fetch-service difference. The
original X7 and direct SC64 row 48 each measured 360 inner Count.

The first current-main startup batch recorded a #1160 outlier in the
16-row color-placement raw DP contrast. It measured −614…−571 Count
against the −600…+125 band. The exact baseline repeat at `078d0dd`
and the candidate at `8cd685f` matched all 873 outcomes by ID.
Their default loadable images differ only in the displayed revision.

The ROM-hash archive retains both USB wires, the three native packets,
exact build and guest identities, the raw legacy forwarding trace,
the signed per-cell comparisons and all three default transcripts in
`Accu64Validation/runs/01abb1b5b62430c3d6e550af606886e23dc7c75b1974478c25ab34d046ad2f3f/`.
The row 13 cartridge rebuilt byte-identically and its cold packet
decodes identically with the shared checker.

[Fixture and decoder](../memory-map.md#exact-four-repeat-row-48-at-matched-launch-phase).

## MI INIT_MODE command readback

Standalone ROM
`a5e1ff1d620d9870fae9678ed93c75b9bac15c75e1792dbdf946c5b94aa46367`
completed all 32 arms on each of two direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral ports. Both
incoming post-loader readbacks were `00F`. Selected ares
read `000` and selected Mupen64Plus read `080` before the
explicit clear. All three then observed `00F` at every
`008F` prime and `20F` when prearming deselect with `200F`.

| Command | Bare write | N64 bare readback | Selected ares and Mupen bare readback | Length-carrying write | Readback on all three |
| --- | --- | --- | --- | --- | --- |
| Zero | `0000` | `00F` | `000` | `000F` | `00F` |
| DP ACK | `0800` | `00F` | `000` | `080F` | `00F` |
| Select | `2000` | `20F` | `200` | `200F` | `20F` |
| Deselect | `1000` | `00F` | `000` | `100F` | `00F` |

All visits read `00F` on the first `108F` restoration.
The real preceding FullSync asserted and cleared raw MI.DP.
CURRENT stayed at END through the matrix, and raw MI.DP and
MI.SP stayed clear. Both selected engines pass the
length-carrying controls and the restoration checks. The
tested command-only writes preserve length 15 on the N64.
The stock IPL3 INIT-consuming transaction remains a separate
observation.

The initial build stalled at a compiler-generated uncached
64-bit DMEM read while exporting the snapshot. The qualified
build reads each snapshot word explicitly. Its disassembly,
raw Count brackets and exact captures are in the ROM-indexed
validation archive.

| Capture | Raw packet SHA-256 |
| --- | --- |
| N64 A | `646bd719624f95147976d6e8d13c562debc205dfe352c3e14096d1d9cac2b4cf` |
| N64 B | `5287868c339869764a5d038612b4f2e8dc73ebe2268568ffc57bc0f93a4f2600` |
| Selected ares | `63ccb79231f8deb8ef104964159529cd08b2a78731249838c4bcda413f4fc388` |
| Selected Mupen64Plus | `406b914e4bef49e4cf0c0cf7bc47a0c36e4f07c02007b13697f3adccffde147e` |

The reference lock is `2f1c1470…`. Main `21f5ed6` and
candidate `ae642cb` matched all 873 default cold outcomes.
The standalone source and decoder updates affect only the
displayed revision and CIC checksum of the default ROM.
[Fixture and decoder](../memory-map.md#mi-init_mode-command-readback)


## MIX1 INIT consumption and RI BANK controls

Both direct SummerCart64 NTSC Expansion Pak boots of #1438 `0x01`
and `0x02` passed all 14 arms. The aligned KSEG1 RDRAM store
consumed INIT and wrote all four words in each visit. The explicit
clear and ordinary store wrote one word. The SP-local store and
both RDRAM load controls retained INIT until cleanup. The ROM
independently graded each word and the set, armed, observed and
restored MI states.

The read-only edge control witnessed a BANK transition in all four
visits while retaining `08F` and preserving the guarded memory.
The equal-cadence RI load, CONFIG load and INIT-consuming SW also
observed changes across the two boots. In every case the XOR of
the two RI_REFRESH samples was either `00000000` or `00010000`.
The raw configuration and all non-BANK fields remain checked.

Compact #1438 passed all 32 legacy command-readback arms in
45.224 ms from USB RUN to the test-end marker. The #2678 `0x30`
repeat map and #2679 `0x01` command-contention holdouts passed.
The forward ROM SHA-256
`002da0aa626546e6613c84b285e09cc77aa18171112d21f4a7919caef814eafd`
identifies the scoped archive.

## Automatic RDRAM MODE readback

Standalone ROM
`54bea05f193b5450d45a3e106b27b8f83850450d86bf5a1b9c7cd2ae3cf736af`
completed on two independent cold direct SummerCart64 boots with
8 MiB, NTSC, four neutral ports and libdragon `e356bf3f56f7`.
Both runs tested four installed devices. All device sentinels
and all 128 saved scratch words verified after restoring the
boot's original automatic commands. RI automatic refresh stayed
enabled. The first absent selector was read without a MODE write.

| Submitted seed | Ascending raw pair decoded on N64 | Descending raw pair decoded on N64 |
| --- | --- | --- |
| 30 | 23→24 or 24→24 | 25→24 |
| 31 | 24→25 | 25→25 |
| 32 | 25→25 | 25→25 or 26→25 |

Neither cold boot had a pair echo among its 88 sweep writes.
The first and second decoded readings differed in 56 and 50 pairs,
respectively. Across both boots, seeds 27–36 differed from both
readbacks on every sweep. The first gated read spans 708–867 Count
after the completed write bracket. At seed 31 approached from 28,
the first code spans 22–25. At seed 31 approached from 34 it spans
25–27. The delayed samples span 24–25 with either predecessor.
The raw words and both read apertures remain in the packet.

Pinned ares `841f2315` and Mupen `7752523d` each echo all 88
sweep pairs and pass the restoration, scratch and idle-state
checks. Mupen enters with MI repeat set. The guest parks it for
the single-write interval, then reads back the original latch.
The decoder qualifies repeatable non-echo seeds from the two
cold references. Individual offsets, read-pair differences and
rare readbacks remain observations.

The fixture measures a quiet post-loader device. The archived
stock 6102 pass and its rare raw second-read outlier are separate
evidence, as is the manual data bit-survival curve.

All 853 default startup outcomes matched by ID between main
`42fd135` and candidate `ee4698b` on cold direct SC64. The
candidate reproduced the known #1157 strict −808-byte opening
from an archived pre-change boot. Both default ELFs differ only
in the displayed revision. The #1157 bounds stay in effect.

The exact ROM, two raw USB captures, pinned emulator packets,
boot command ledger source and startup transcripts are archived at
`Accu64Validation/runs/54bea05f193b5450d45a3e106b27b8f83850450d86bf5a1b9c7cd2ae3cf736af/`.
[Fixture and decoder](../memory-map.md#automatic-rdram-mode-readback)


## RDRAM MODE first access and elapsed settling

Standalone ROM
`7ca8326d640f27e22596c5391b5643c11908fdd33b9272b0e00e7cbb7f261822`
passed the sampler, quiet-state, restoration, and RAM guards on two
independent cold direct SC64 NTSC boots with four neutral controllers
and an Expansion Pak. Each boot has 64 seed-31 arms across four
selectors. The development loader bytes and the rebuilt original
standalone's loadable ELF image match the original qualification.

| Earlier operation | Late aperture from write completion, CP0 Count | Late code after 28 | Late code after 34 |
| --- | ---: | ---: | ---: |
| None | +1,218…+1,357 | 22–25 | 24–27 |
| Gated MODE read | +1,207…+1,344 | 24–25 | 24–25 |
| MI gate only | +1,162…+1,317 | 22–25 | 24–27 |

All 32 matched late-first/early-read comparisons overlap in Count.
The signed difference of their aperture endpoints is bounded by
−149…+126 Count. The gate-only comparisons also overlap throughout.
The original schedule's first aperture covers +648…+785 Count and
repeats the positive 34-minus-28 predecessor effect on every matched
visit. Its third aperture, at +5,247…+5,420, returns 24–25 in both
approaches. The late-first and gate-only schedules retain
predecessor-sensitive response codes at the matched late aperture.
The earlier gated read yields 24–25 on every selector. The Count
brackets encompass the gate and read sequence, so the result
distinguishes the measured schedules without setting an exact
response timestamp or a general rule for later first reads.

Raw bit 28 stays clear at selectors `A3F0000C` and `A3F0080C` and
set at `A3F0100C` and `A3F0180C`. It is independent of the six code
bits. Both pinned engines return seed 31 on every sampled seed-31
read and leave bit 28 clear on all four selectors. All other guest
functional checks pass on the pinned ares `d8fd6432` and Mupen
source `399d537a` captures.

The ROM-indexed archive contains the exact inputs, SC64 wire and
packet data, per-selector and per-visit comparisons, SDK loader
identity, and native component receipts. These results cover
post-loader automatic readback. The stock cold manual calibration
and the original automatic sweep remain separate controls.
The default cold main `87193f8` and candidate `dbd4697` batches
matched all 872 outcomes by ID. Both reproduced the existing #1144
mixed immediate sample with bit `0x08` in the result. The default ROM
bytes differ only in the display revision and header checksum.
[Fixture and decoder](../memory-map.md#first-access-versus-elapsed-settling)


## RDRAM MODE read address control

Version 3 ROM
`32c04d456cb2d6b302156cf26e18ebb5e16a14b069b04a12a05e40cedd116260`
passed 96 seed-31 arms per boot on two independent direct SC64 NTSC
cold boots with Expansion Pak and four neutral ports. The rebuilt
version 1 and 2 fixtures retain their exact loadable images.

| Early operation | Late MODE aperture (Count) | Late MODE code | Outside 24–25 |
| --- | ---: | ---: | ---: |
| None | +1,218…+1,392 | 23–27 | 12/32 |
| MI gate only | +1,162…+1,302 | 22–27 | 18/32 |
| Gated MODE read | +1,207…+1,344 | 25 | 0/32 |
| Gated DEVICE_TYPE read | +1,177…+1,347 | 25 | 0/32 |
| Gated ordinary uncached RDRAM read | +1,207…+1,347 | 25–26 | 2/32 |

Every matched alternate-read bracket intersects the early-MODE
arm's bracket. The DEVICE_TYPE loads returned `B4190010` and the
ordinary loads returned their per-device sentinels. The data show
convergence with a different addressed register and comparable
behavior after a gated ordinary RDRAM transaction. The exact
transaction phase and the effect of ungated ordinary reads remain
open. Bit 28 of the MODE response keeps the same per-selector split
as version 2. Selected ares and Mupen echo seed 31 throughout and
pass the ordinary data checks. The archive under this ROM hash
retains raw command and response words, timing brackets, and exact
native receipts. The original cold manual calibration remains an
independent holdout.
[Fixture](../memory-map.md#first-access-versus-elapsed-settling)


### Reciprocal TYPE and same-chip DRAM holdout

The exact independent reconstruction
`8f085b649da7bdaa734d88a5a5e0310fba1e94872997808415a92cde422eba6b`
passed the schedule, MI and scratch restoration checks in two direct
SC64 NTSC cold boots. Both cover four selectors with two reciprocal
visits per predecessor. After writing seed 31, each of the four
early-operation controls overlaps the late-first Count bracket in
all 32 matched cells across the boots.

| Early operation | Cold A 34-minus-28 code differences | Cold B 34-minus-28 code differences | Late aperture minus late-first, Count |
| --- | --- | --- | ---: |
| None | +2 in seven pairs, +4 in one | +2 in seven, zero in one | |
| MI gate only | +2 in six, +4 in one, zero in one | +2 in all eight | −193…+80 |
| Gated MODE | Zero in all eight | Zero in all eight | −148…+128 |
| Gated DEVICE_TYPE | +1 and −1, zero in six | +1 in one, zero in seven | −163…+129 |
| Gated same-chip uncached LW | +2 in one, zero in seven | Zero in all eight | −178…+129 |

Every late MODE response after early MODE was 25. TYPE led to 25
in 14/16 cells on cold A and 15/16 on cold B. The same-chip LW led
to 25 in 15/16 on A and all 16 on B. The residual DRAM pair at
`A3F0080C` includes code 27, so the checker retains the measured
selector's sparse set `{25, 27}`. At the matched apertures, both
accesses through the MI gate reduce the preceding history even when
the early access addresses TYPE or ordinary RAM. Bit 28 remains a
separate raw MODE check.

On the exact ROM, selected ares executable `1488bc69c437` and
Mupen core `8e78078066b8` under lock `f48b11acb7a1` return 31
in every late arm and pass the restoration and sentinel checks.
Both older version 2 and version 3 hardware pairs pass the updated
decoder. The archive `Accu64Validation/runs/rdram-first-access-8f085b64/`
retains both cold wires and packets, the raw engine replays, and
the signed code and Count comparisons for every cell.

Independent default-suite cold boots of baseline `90f7488` and candidate
`44e8bc7` each completed all 873 tests with identical outcomes by ID. The
loaded payloads differed only in the seven bytes of the displayed revision.


## Installed MODE read and MI gate timing

Test #2504 MRD1 ran on original NTSC hardware with an Expansion Pak,
direct SC64 boot and four neutral controller ports. Two independent
cold boots of the full scope each passed all 80 arms. Each boot
covered both halted SP issuers, launches at +384 and +1792 Count
from the rising refresh-bank bracket, and reciprocal arm orders.
The pre- and post-sweep slot-0 TYPE and MODE were `0xb4190010` and
`0x0600c080`. All MI and scratch guards passed.
[Fixture and capture commands](../memory-map.md#installed-mode-reads-from-halted-sp-memory)

| Arm | Return, Count | Closing readback, Count |
| --- | ---: | ---: |
| MODE LW, adjacent or six-slot opening | 196–197 | 111 |
| DMEM LW, adjacent opening | 195 | 111 |
| DMEM LW, six-slot opening or ungated | 193–194 | 111 |
| Register sham, both openings and ungated | 180 | 111 |
| Same-byte or disjoint-byte SB/LBU | 195 | 111 |

In matched cohorts the MODE load returned 1–2 Count after the local
load with adjacent opening and 2–3 Count after it with the gap. Both
MODE arms took 16–17 Count more than their shams. Moving the opening
changed the MODE interval by at most 1 Count. The local interval
shortened by 1–2 Count, and the sham intervals remained equal.
The 111 Count closing interval contributes zero to every paired
difference. These are differences between fixed instruction
sequences. The whole-bracket timing from the boot-time #1357 sweep
includes a different setup and observer sequence.

Both byte controls took the same time in each matched cohort. The
SB to byte lane 1 wrote the word `0x006c0000` over `0xa90b2c3d`.
The same-byte LBU returned `0x6c` and the disjoint LBU returned
`0x35` from the unchanged word `0x97355de1`.

| Pinned emulator | MODE minus local, Count | Closing readback, Count | SB/LBU return, Count |
| --- | ---: | ---: | ---: |
| ares `91578fbf530d7733cf3fe964cf5e1e23cabe1a92` | −3…−2 | 115–116 | 191–192 |
| Mupen `4f78aa8703cace0738144b2ffffb28f66c855b77` | −9…−8 | 110 | 186–187 |

Each native replay completed all 80 arms and matched the MODE,
local data and restoration checks. Both engines failed the ROM's
timing checks. The exact older #1357 ROM reproduced the supplied
native read-bracket distributions of 131–132 Count in ares and
125 in Mupen. The candidate's #1357 cold holdout passed its
readback and restoration checks against the two archived console
packets.

The compact Default variant passed all 40 arms on a separate cold
boot. Its warm `RUN 2504` returned `TIMING_MATCH` in 67.893 ms from
USB issue to test end. The scoped ROM SHA-256 is
`1338464d60c8765930eb8ae7863efceb230c2dbf46ba9bca7425b1fd5d83ed78`.
The cold packet SHA-256 values are
`53a4ad4d5ecf6b94ecdde33d3f027ea7ff81ee428ff1fae400e724157f73f448`
and `bf997e86d9e17a1a9c0dbbeed3372f89e606285d2820e64a956b776fb64036ca`.
The archive under release ROM hash
`7f0db531d53d677e949cac40b00b85c75e72363ee6510d78626f200078b8d0b1`
retains the ROMs, raw packets, build logs, and native replays.


### MRG1 paired register return gaps

The two reciprocal [#2504 MRG1 scopes](../memory-map.md#register-classes-and-mi-to-load-spacing)
passed all 1,008 visits on independent cold direct SC64 boots.
The data matched across both reads, including TYPE `0xb4190010` and
MANUFACTURER `0x00000500`. Both boots retained all six DPC-relative
cached release phases at each issuer, spacing and arm. The SP opening
tap spacings were 45 and 75 Count. The cached body itself landed in
four resolved phases even with all six release phases present. Signed
comparisons use matched release phase, overlapping RI opening windows
and, for the cached issuer, the same resolved body opening phase.

| Issuer | Register first / pair, Count | Gated local first / pair, Count | Sham first / pair, Count |
| --- | ---: | ---: | ---: |
| DMEM or IMEM | 166–167 / 393 | 163–165 / 387–390 | 150 / 360 |
| Cached | 21–22 / 44–46 | 19–20 / 40–42 | 5 / 12 |

TYPE minus MODE and MANUFACTURER minus MODE were zero in every matched
first and pair interval on both boots and on a584 and m584. On both
SP issuers the adjacent gated local pair took 390 Count. Moving MI
one, two or six slots earlier gave 387. Both pinned engines took
387 throughout the SP local arms. Their SP register pairs took
392 versus 393 on console. Cached local gated-minus-ungated pairs
were 0…+2 Count on console and 0…+1 on both engines. Register-only
shams had zero MI-gate contrast on all three issuers.

The compact row passed all 40 legacy timing arms and 28 MRG1 visits.
Compact USB dispatch measured 86.512 ms. The independent 80-arm MRD1
scope passed its original grade. The exact BCD1 cartridge
`d0aff99ef61d4e4c7fcdd42fb23922e550a92bdf6a59bcc960835884b15f7829`
passed and interior code 8 retained the 1,230-Count slot-0 two-read
bracket. MRG1 grades release, state and data witnesses. Its durations
remain diagnostic while the SP sub-Count aperture remains unresolved.

The addressed request SHA-256 is
`dde92e11b5701be41e01fb33e03c7a2e0f11df9948e7abd7d63371db72014d89`.
The exact ROMs, linked layout, results and native manifests are under
`Accu64Validation/runs/dram-register-return-gaps-dde92e11b570-scoped/`.

### MRP1 paired register spacing and lane selection

Both reciprocal [#2504 MRP1 scopes](../memory-map.md#paired-register-spacing-and-word-lane-selection)
pass 828 visits each. The two Count cuts agree by issuer, spacing,
arm, and phase. The gated MODE pair adds 33 Count on both SP
issuers at either spacing. Each single read adds 16 or 17 Count
according to the release phase. The interaction is consequently +1
or −1 Count at the captured resolution. It supplies no finer grant
timestamp. The six added slots cost 90 Count on either SP issuer
and 3 Count when cached.

| Issuer | Pair spacing in slots | MODE pair | Gated local pair | Ungated local pair | Sham |
| --- | ---: | ---: | ---: | ---: | ---: |
| DMEM or IMEM | 0 | 393 | 390 | 387 | 360 |
| DMEM or IMEM | 6 | 483 | 480 | 477 | 450 |
| Cached | 0 | 46 | 41–42 | 40 | 12 |
| Cached | 6 | 49 | 44–45 | 43 | 15 |

The SP local surcharge stays at +3 Count when the second read
moves independently. Earlier MRG1 reaches 387 Count when it moves
the MI command away from each read instead. The new grade checks
both the absolute first return and the signed second-cut contrast
against the matched sham. The MRG1 grade now checks the corroborated
SP pair totals. Cached MRG1 totals and the MRP1 MI restoration time
remain diagnostic.

At TYPE `0xb4190010`, LW and LWU have the same first and pair
intervals within either gate state. LW returns upper word
`0xffffffff`; LWU returns zero. LBU returns `0xb4` and `0x10`.
LHU returns `0xb419` and `0x0010`. Each narrow read matches the
word timing in its phase, including on the matched SP-local word.
All six release phases, four resolved cached openings and both
45/75-Count SP opening spacings are retained. The 28–31 Count
BANK brackets overlap for every scored contrast. The SP internal
sub-Count opening and individual receiver grants remain unresolved.

Scorer replay rejects 24/24 missing-Count SP register pairs, 24/24
pairs with the gated local surcharge removed, and 36/36 held first
results shifted past the first cut per boot. It also rejects 72/72
shortened TYPE LWU visits, 144/144 incorrect LWU extensions,
72/72 zero-extended TYPE LW visits and 288/288 narrow lane swaps.
Default retains 40 MRD1 and 28 MRG1 visits and adds 96 MRP1 visits.
The reciprocal sweep spends over 292 ms between the first and last
visits alone. The compact row takes 80.719 and 80.681 ms after the
forward and reverse MRG1 runs respectively, including the USB dispatch.

On the exact forward ROM, a887 and m886 preserve the lane values
and the equal LW/LWU timing within each gate state. Both anticipate
the SP register pair by one Count. The gated local excess is +1 on
a887 and 0 on m886, against +3 on the console.

[Scoped ROMs, reciprocal packets and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/dram-pair-turn-and-lanes-84b3f6c01c8e-scoped/README.md>)

### MOP1 posted MI commands and operand use

Two independent direct SummerCart64 boots passed all 1,464
[#2504 MOP1 visits](../memory-map.md#posted-mi-commands-and-operand-use)
in reciprocal order. Every matched cell reproduced the same CPU-clock
count. The DPC-relative release was 926–929 Count after the upper
edge bracket. All 776 loaded-command comparisons per boot had
overlapping BANK intervals. Default passed 28 MOP1 visits and the
40 MRD1, 28 MRG1, and 96 MRP1 controls. The unselected NTSC
Expansion Pak ROM passed the same row in 118.392 ms from USB dispatch
to test end against the 200 ms budget. The compact scheduler visits
only the selected cells.

The table gives exact adjacent MI command minus ALU clocks for
each of the gate-changing MI_MODE, same-length MI_MODE and zero
MI_MASK commands. Values are immediate use / use after one
independent instruction. Both SP banks match on the SP-local cuts.

| Operand and issuer | First cut | Pair cut | Restore cut |
| --- | ---: | ---: | ---: |
| SP word, SP issuer | +3 / 0 | +6 / 0 | +6 / 0 |
| SP word, cached issuer | +1 / +1 | +3 / +1 | +2 or +3 / 0 |
| PI_STATUS, DMEM issuer | | | +6 / 0 |
| PI_STATUS, cached issuer | | | +3 / 0 |
| MI_VERSION, DMEM issuer | | | 0 / +6 |
| MI_VERSION, cached issuer | | | +3 / +3 |
| SP word, uncached RDRAM issuer, benign MI commands | 0 / 0 | 0 / 0 | 0 / 0 |

The cached SP-word restore excess is +3 at release phases 0 and 3
and +2 at phases 1, 2, 4, and 5. The MI command excess is zero for
all sampled separated gaps and no-LW visits. The same excess with
both MI words and with the external PI load rules out a dependency
on gate propagation or the local SP operand alone. The independent
slot changes visibility at the consumer, with a distinct result
for the MI-local operand. The apertures resolve CPU-visible time.
Internal bus grants remain unobserved.

With the disjoint RAM store on an SP issuer, the no-LW control
already adds 18 clocks at the first cut and 27 at the pair and
restore cuts. After subtracting that cost, the adjacent dependent
SP-word case adds another 3 clocks at the first cut and 6 at the
pair and restore cuts. The uncached RAM issuer retained 27 or 30
clocks per RAM store over ALU. RAM timing is observational. The
gate-changing command is excluded from uncached RAM execution
after the scout returned an invalid operand with the gate enabled.

Each full sweep grades 864 exact MI command contrasts. Scorer
replay rejects 120 erased adjacent penalties, 80 penalties limited
to the changed gate, 30 penalties limited to SP-local operands,
60 separated gaps given the adjacent penalty, 54 missing independent
slot effects, and 114 spurious no-LW penalties per boot. It also
rejects 42 one-clock cached shifts and 12 uncached RAM issuer cases
given the SP delay. The compact cohort grades 16 MI contrasts and
rejects 6 erased adjacent penalties, 4 gate-only penalties, and 2
missing independent-slot effects. The existing MRG1 score retains
390 Count for the adjacent gated SP pair and 387 for the separated
or ungated pair. On the earlier exact MRG1 ROMs, archived a894
reports 388 adjacent and 388–389 at gap one, while m894 reports
387 throughout. Both report 392 for the SP register pair, against
393 on console.

[Scoped ROMs, packets and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/mi-posted-local-operand-a70bfe6dcbe2-scoped/README.md>)

### MLW1 posted MI store trains

Both original-console [MLW1 profiles](../memory-map.md#posted-mi-store-trains)
passed all 744 visits. The captures use the shared DPC origin and
fresh rising RI BANK bracket with refresh enabled. The first-cut
absolute clocks match the archived MOP1 single-store controls at
both tested gaps. Zero-action MASK and unchanged MODE produce the
same signed excess at every matched cut.

The table gives added CPU clocks over the ALU sham for trailing
gaps 0 through 4. Phase groups 0/3 and 1/2/4/5 agree internally.

| Stores | Release phases | SP scratch LW | MI_VERSION LW |
| ---: | --- | --- | --- |
| 1 | 0, 3 | 1, 0, 0, 0, 0 | 2, 0, 0, 0, 0 |
| 1 | 1, 2, 4, 5 | 0, 0, 0, 0, 0 | 0, 0, 0, 0, 0 |
| 2 | 0, 3 | 3, 3, 1, 0, 0 | 3, 3, 2, 0, 0 |
| 2 | 1, 2, 4, 5 | 3, 1, 0, 0, 0 | 3, 2, 0, 0, 0 |
| 4 | 0, 3 | 7, 6, 6, 4, 3 | 8, 6, 6, 5, 3 |
| 4 | 1, 2, 4, 5 | 6, 6, 4, 3, 3 | 6, 6, 5, 3, 3 |

The last affected gap agrees for the two read targets wherever
this sweep resolves it. At phases 0 and 3 it moves from gap 0 to
gap 2 between one and two stores. Four stores still add three
clocks at gap 4. The no-load and prefix contrasts are zero,
including that late case. The timings establish a common
gap boundary where it is visible. The final four-store boundary
and internal grant, issue and sample times remain unresolved.

Both pinned native replays reproduce the original /08 raw
packets. Their cached unused-LW controls carry a three-clock
excess at every phase after an adjacent store. MLW1 scores the
realized phase, preserves the unused word through the timing
exit, and grades all absolute ALU controls. The TAS-Mini archive
`mi-latch-store-train-21ff28923bf4-scoped` retains exact ROMs,
raw taps, holdouts, the Default preflight and the scorer replay.

### MWD1 MI write drain boundaries

[MWD1](../memory-map.md#mi-write-drain-boundaries) uses the same
cached LW and exit as MLW1. The nine-clock runway adds exactly
nine clocks to all 120 matched MLW1 controls per expanded run
and preserves their signed excesses. Both NTSC Expansion Pak
cold orders cover 1,440 visits. Every MASK/MODE counterpart
agrees at the corresponding cut and phase.

| Read predecessor | Last affected gap, phases 0 and 3 | Last affected gap, phases 1, 2, 4 and 5 |
| --- | ---: | ---: |
| Two stores | 2 | 1 |
| Three stores | 4 | 3 |
| Four adjacent stores | 6 | 5 |
| Four stores with a hole after store two | 5 | 4 |
| Five adjacent stores | At least 10 | At least 10 |

Both targets give these boundaries through four writes. Each
additional write from two to four extends the observed edge by
two slots. The split train advances that edge by one slot with
the same last-store PC. The four-store MODE and MASK read
contrast remains +3 at gap 4 in every phase. The results support
separate service of the preceding writes within this aperture.

The prefix and full no-LW excesses are zero through four stores
and +1 or +2 with five. The additional time is visible before
the normal read PC even when no LW follows the writes. With
five stores at phases 1, 2, 4 and 5, the two live reads have zero
excess at gap 8 and both show excess at gaps 9 and 10. That
return of the excess leaves the final edge beyond the sweep.
A store issue limit is consistent with the no-LW result. Individual
admissions and exact queue occupancy remain unobserved.

The TAS-Mini archive `mi-train-drain-boundary-799f9fc105ae-scoped`
retains both scout layouts, exact scored ROMs and packets,
the compact Default check, native comparisons and scorer replay.

## Manual RDRAM current and bit survival

On-demand #1504 passed 252/252 arms on each of two independent
direct SummerCart64 NTSC cold boots with an Expansion Pak, four
neutral ports and 5.026/5.030 seconds off. The qualified ROM is
`b012c8d2e48b430a305ce36891e7650590d7d3ef62ce126c19a0a89063e59d5a`.
Both boots reported DEVICE_TYPE `B4190010` and restored selector 2
with the recorded boot command `C640C0C0`. The tested CPU addresses
are `A0501080` and `A0501880`, with shared anchor `A0501040`.
Automatic refresh was active during the entire sweep.

| Manual code | Immediate surviving set bits in preseeded pair | Immediate surviving set bits in pair written under manual current |
| --- | ---: | ---: |
| 0–8 | 0 | 0 |
| 9 | 0–3 | 0–3 |
| 10 | 1–6 | 1–7 |
| 11 | 20–30 | 20–30 |
| 12 | 31–47 | 31–46 |
| 13–18, 24 | All expected bits | All expected bits |

The three authored pairs contain 32, 32 and 48 set bits. At code 12,
complete pairs occurred in 10/24 preseeded readings and 11/24 readings
of words written under manual current. All pairs were exact at code 13
and the higher sampled points. The same was true in all twelve AUTO
control arms per boot. All 504 delayed visits recovered both patterns
exactly, including at code 0. This is evidence for temporary read masking
in this aperture. The stock pre-refresh routine has its own timing and
data patterns.

The preseeded read bracket was +878…+1,106 CP0 Count from the manual
write. The delayed preseeded read was +4,227…+4,455 from restoration.
The whole command-to-restore exposure was 1,908–1,953 Count. All 126
placement pairs per boot had overlapping immediate preseeded-read
brackets. Far minus near varied from −3 to +3 surviving bits across
the immediate data reads and was zero after restoration. Both early
restored MODE reads occasionally returned zero, including one trial in
the first scout where both did while the delayed data were already
correct. The settled MODE sample confirmed output enable in every
qualified visit. Raw MODE, MI/RI and scratch values are retained.

On the scoped same-source ROM
`213aaa3515a26436eb0d2aac55cc1babcb0ab82c4794cd292ebdfb3b9e0b6733`,
ares executable `cf2d580e02a5` and Mupen core `3385d37e4a95`
under lock `a49d2fc7bd84` pass all functional checks and recover both
patterns exactly. Ares first returns set bits at code 10 and is exact
in every visit from 17. Mupen is exact in every visit from 1.
Bit masks and timing remain observations in the decoder.

On the original candidate, both startup batches matched all existing
outcomes except #381. On two exact unchanged-main `c939c9d` runs, its
first one-yield drain bracket was 266,244–266,288 Count. On the original
candidate it was 383,197–383,282 and 383,266–383,350. The earlier
map-overlay build also failed #381. Keeping the quiet SP helper in its
original overlay restored the resident timing-code addresses but left
the failure observable. That comparison blocked the original build.

The ROMs, ELFs, raw USB packets, decoded arms, default comparisons,
native manifests and capture inputs are archived at
`Accu64Validation/runs/b012c8d2e48b430a305ce36891e7650590d7d3ef62ce126c19a0a89063e59d5a/`.
[Fixture and decoder](../memory-map.md#manual-rdram-current-and-bit-survival)

### Single-load widths under manual RDRAM current

Two direct NTSC SummerCart64 cold boots on the Expansion Pak completed
all 640 visits per boot. The scoped ROM SHA-256 is
`ac8251edd70510590bc82d1a07604dc0c4e6beb71d5916d94ea784a613c99338`.
The single load at `A40018B0` opened 180–182 Count after the
closing write stamp. The full opening bracket, relative to the two
write stamps, extended to +318. All 612 load visits on each boot
overlap their independent LW reference at that opening.

| Selector 2 mode | Nonzero reads per boot | Reads with nonzero D[23:16] where covered | Aligned LD on both boots |
| --- | ---: | ---: | --- |
| 8, 9 | 0/108 each | 0/44 each | Both words zero |
| 10 | 24/108 | 0/44 | `00000000 01000000` in all eight visits |
| 11 | 108/108 | 44/44 | Both words contain surviving bits |
| AUTO | 108/108 | 44/44 | `AAAA5555 5555AAAA` |

Selector 1 also returned zero in code 8 and suppressed D[23:16]
in every code 10 read. Its code 10 LD returned `08000000 01000000`
twice on boot A and `00000000 01000000` twice on boot B.
All AUTO lane and extension controls passed. Three first restored
preseeded reads still lacked bits at +4,278…4,282 Count after AUTO.
The repeated reads at +9,142…9,183 Count recovered the exact words
without a rewrite. Both new-write pairs and original scratch
restoration passed. The separately cold-booted word probe matched
all 252 original visits. The first scouts had written the data timestamps
to SP before the sample and used a CP0 Count polling loop. Those
captures remain in the archive. The fixed-slot observer retains its
stamps in registers across the measured load.

The signed load-minus-sham windows are +16…+17 Count for LW and
+16…+52 across the remaining widths, including sparse slower
reads. Both selected emulators finish every visit. Ares LW is +2…+4
Count versus hardware and its other loads are −52…−16 across matched
openings. Selected and staged Mupen are −52…−16 across all loads.
At selector 2 code 10, Ares LB/LBU/LH/LHU expose D[23:16] at
21/44 covered visits, while its LW and LD always suppress that lane.
Selected Mupen returns every bit even at code 8. The staged manual-current
Mupen model suppresses D[23:16] across widths at 9/10 and retains
the other twelve set bits in each word of LD. The hardware's masks
and signed timings remain observations.

Exact ROMs, source, cold and native packets and matched comparisons are
retained in
`Accu64Validation/runs/80a6aa24d7de804d49e919af0a0c0ac96c65be4ac195047d753c0dbbe1743354/`.
[Fixture and decoder](../memory-map.md#single-load-widths-under-manual-rdram-current)

### Rebase after the #381 workspace fix

The exact landed `0912773` ROM passed all 1,047 rows by ID on cold boot
and warm `ALL`. The first manual-MODE rebase shared the SP overlay with
#1505. Two independent cold boots stopped after the startup marker and
produced no suite report. This layout put #1505's runner at `8008EC60`,
overlapping the instruction-cache indices of the loop at `801A6C00`.
The startup captures did not identify the test at the stall.

As a layout control, a separate #1504 overlay moved the #1505 runner
out of those indices. Both cold boots completed, #1504 matched all 252
arms after each warm rerun, and #381 and #1505 matched in every report.
The first warm report recorded the documented #541 port-2 reset
response `0x2`. The next warm `ALL` and three shuffled reports were
clean. The second boot also had clean cold and warm reports.

The shared-overlay failure and separate-overlay control are archived
under `Accu64Validation/runs/` at ROM hashes
`67793e0b3cfcb0505f5643b40977cd994b1c780dd9fb352575f5df8ee130fc8e` and
`a3a51f6f85d7216dc8851660345e8af1f99886d14ae4f368dcfd80c49d098672`.

### Fixed refill-stream instruction placement

#1505 now copies its loop and runner to `801A6C00–801A6DFF` and
`801A6E00–801A6FFF`, respectively. The assembler bounds both code
images. Compile-time checks enforce alignment, adjacency and distinct
indices in the VR4300's 16 KiB instruction cache. The runner refers to
the prefetched code through scratch-relative offsets. The resident
sections and the SP overlay bytes preceding #1505's entry match the
separate-overlay control after normalizing the displayed revision.

The first fixed-runner cold report, second warm `ALL` and all three
shuffles matched `0912773` on all 1,047 existing IDs with no unexpected
skips. The first warm `ALL` hit the documented #1144 mixed sample
`270318/270310/062` and failed. The held sample settled at `270318`.
#381 matched with all nine traces throughout.

On another independent boot, #378, #379, #854, #856, #1022, #1035 and
#1156 failed at cold startup and on warm `ALL`. The #378 and #379 timing
contrasts between visible and blanked VI nearly vanished before #1505
had run. This resembles the earlier failures on unchanged code.
[Visible-VI history failures](../refresh.md)

An independent matched repeat passed cold and warm on `0912773` and
found no visible-VI failures on the unchanged candidate ROM. The
candidate repeat differed at #1431 with result `0x2` on both batches.
The earlier `ffd68a8` main control recorded the same result. The
seven-row failure did not reproduce in either repeat and its trigger
remains unconfirmed. The archive retains all failing reports.

Each of the three fixed-runner boots retained passing targeted #1504
packets with 252 arms and warm #1505 packets with 88 arms. #1505 passed
its original timing bounds, with maximum refresh-off brackets of
10,141, 10,138 and 10,141 Count. #1504 restored selector 2 with the
boot command `C640C0C0` on the first two boots and `C6800040` on the
matched repeat. The exact candidate ROM and the complete results are
archived at
`Accu64Validation/runs/312f1646be82e13b29698aa0303229fac3f09f8504d6f3cdaff686fda2433d7b/`.

### ROM verdict for manual MODE Count brackets

The v3 packet records the ROM's verdict for bracket order, settling and
recovery intervals, and the restoration deadline. On the same original
NTSC setup, `RUN 1504` reported `MATCH` after all 252 arms. The cold
batch and both warm `ALL` batches matched all 1,047 existing outcomes
from `0912773`. #1504 reported its expected on-demand skip in those
batches. #381 matched throughout, and the warm #1505 packet passed all
88 arms within their existing bounds.

The ELF comparison found changes only in #1504's overlay. The ROM,
transcript, and Count boundary checks are retained at
`Accu64Validation/runs/00a78daa71602001db38542c73efd9e1da92b98cdfeac60a51132cc9c80572a5/`.

### Rebase with refill spacing and the frozen END retry

The initial rebase onto `2765f1b` combined the upstream #1505 spacing
sweep with the fixed placement of the refill runner and loop. Its cold,
two warm and three shuffled reports all failed the same
#393 trial with bits `0x50`. The third non-interrupt trial drained in
141,523–142,406 Count against the 134,000 Count ceiling. The matched
`2765f1b` control passed. The live trace had moved from `80126720` to
`80126778`. The fixed workspace at `801A6720` retains the control's
data-cache indices. The test copies the trace for reporting after device
cleanup. The original bounds remain in force.

The initial failing ROM and matched control are archived at
`Accu64Validation/runs/355cccc60cd9180177ed7d5c300addecc17b9b35af259413a950b7d10c96c75e/`.

The repaired branch was rebased onto `fccd429` and tested on the original
NTSC N64 with Expansion Pak, four neutral controller responders, direct
SummerCart64 USB and the pinned libdragon SDK. The rebuilt `fccd429`
control matched the independently captured cold and warm ROM apart
from the Git label and header checksums. The candidate's cold startup,
two warm runs, three shuffles, targeted #1504 run and a final warm
`ALL` matched every one of the 1,047 existing outcomes. #1504 skipped
as intended in the default batches and reported `MATCH` on request.

All eight reports retained nine passing #381 traces and six passing
#393 arms. The #393 drain brackets were 129,263–130,397 Count. The v3
#1504 packet passed all 252 arms. The #1505 packet passed all 88 refill
and 240 spacing arms within the existing bounds. The exact candidate
ROM, transcripts, and per-ID comparison are archived at
`Accu64Validation/runs/fe8a7e7cf9862e8ba11fa33e8f31d2ad81f09c8dca7048c43e7e98e9a3bf034c/`.


## Weak-current word placement and access history

The RMP1 scope (`RUN 1504 00000006`) completed 896 visits on each
of two direct SummerCart64 NTSC Expansion Pak cold boots. The fixed
LW at `A40018B0` samples both words of each pair at physical
`501088/8C`, `501090/94`, `501888/8C` and `501890/94`.
Three seed patterns were crossed with a weak-mode store or register
sham, a replay of the RMM2 setup reads or register sham, and two
reciprocal visits. The automatic-current controls ran in the same
scope. All final MODE, scratch, device and restoration checks passed.

| Manual code and seed pair | Word | Cold A with surviving bits outside D[23:16] | Cold B with surviving bits outside D[23:16] |
| --- | --- | ---: | ---: |
| 9, `AAAA5555 / 5555AAAA` | Both | 0/128 | 0/128 |
| 9, `F0F00F0F / 0F0FF0F0` | First | 9/64 | 1/64 |
| 9, `F0F00F0F / 0F0FF0F0` | Second | 0/64 | 0/64 |
| 9, `FFFFFFFF / 33CC33CC` | First | 64/64 | 56/64 |
| 9, `FFFFFFFF / 33CC33CC` | Second | 0/64 | 0/64 |
| 10, all three seed pairs | Both | 355/384 | 317/384 |

The code-9 all-ones first word retained bits on both pages with either
store or setup history. Across both boots, D[23:16] remained clear in
all 1,536 weak observations. On cold A, one first read after restoring
AUTO was partial. Its repeat recovered the exact backing without a
rewrite. Every second AUTO read and every final backing guard passed.
The results establish a difference between these tested seed words at
the same sampled addresses. Smaller paired differences can reverse
between boots, so the packets retain them as raw signed results.

Measured MODE-close to LW-open is +1,023…+1,071 Count at the early
setting and +1,443…+1,496 at the late setting across both captures.
Weak-store-close to LW-open is +241…+260. The LW brackets span
91…138 Count. For each boot, all 448 setup comparisons and all 448
store comparisons have intersecting MODE-relative LW opening brackets.
When measured from the actual MODE closing stamp, 425/427 setup and
430/434 store comparisons open within 16 Count on cold A/B. The
archived comparison uses historical RMM2 two-load brackets as pair
envelopes and retains the RMW1 single-load control separately.

The selected ares and Mupen comparison under lock
`2261ec23ca20911155f0a5a723dab9c4b0153f0f1ed052daa0af0831813b6ca7`
and staged Mupen under
`6828a7d1d80b3996bb2748639e56df16d8df90554191644aa8b010b23d91620a`
all completed 896 functional visits. Selected ares has 0/384 code-9
and 325/384 code-10 words with surviving bits outside the weak byte.
Selected Mupen returns the full seeded words. The staged model clears
D[23:16] but retains all other seeded bits at both codes. The packet
does not set new bounds on weak response.

The ROMs, raw packets, lock files, signed word and timing comparisons
and layout proof are archived under
`Accu64Validation/runs/c7bb6314aac4e4063ab314ed6f4750393e43c5cbcdf6f8947618f2ec5f568e6a/`.


## D-cache index timing during memory-map validation

The cold NTSC Expansion Pak boot of ROM
`b90c56e7abceaceb45efc95d147217d9f1128aef8029b89549b7c6fa3337ddd7`
measured ID 33 at 2,639, 2,636, 2,636, and 2,636 Count. The previous
memory-map build measured 2,636 in all four samples on the same console.
Both captures used the 16-dirty-line setup with refresh paused after
the bank transition and the refresh readback confirmed. All cache data
checks passed. SP was halted, DPC STATUS was `080` with stationary
cursors, and AI, PI, SI, and VI were inactive at the sample brackets.
The first sample exceeded the previous upper bound by 2 Count. The
bound now includes 2,639 Count. [Memory-map observations](../memory-map.md#original-console-observations)

### Exact openings for title-raster comparisons

The two previously qualified cold SC64 captures for each opcode
cartridge cover all 24 visit, scanout and phase combinations at
each requested opening. An additional direct cold replay of
each original cartridge reproduces full coverage. Row 13 uses
the late profile with original VI origin `0038FA80` and 504
visits. Row 48 uses the original `0038FA80` cartridge with 624
visits. All three boots per row passed the device, aperture,
body and launch-phase checks.

| Row | Opening in master clocks | Visible SC64 inner Count | Visible ares inner Count | Signed ares minus SC64, inner Count | Signed ares minus SC64, outer Count |
| --- | ---: | ---: | ---: | ---: | ---: |
| 13 | 2972 | 264–299 | 250–251 | −49…−13 | −67…−10 |
| 13 | 2996 | 264–299 | 250–251 | −49…−13 | −48…−10 |
| 48 | 2563 | 346–368 | 323–324 | −45…−22 | −56…−15 |
| 48 | 2721 | 330–369 | 323–324 | −46…−6 | −56…−31 |

Closed H_START gives 231 inner Count on row 13 and 297 on row
48 on console and ares at both openings. The detailed report
contains absolute and signed outer CPU cycles, both launch
halves, all three residues and the retained nominal controls.
Each signed interval compares samples from the same visit,
scanout and phase that intersect the requested opening.

The bisection-selected `4f2ed700` executable `fae80ca4…`, the
specified movie executable `0699b833…` from `8025882`, and
candidate `b457903` executable `1b14203a…` produce byte-identical
phase packets on both cartridges. The legacy `35c6e1ce…` guest
reproduces the bisection packet hashes. Both predecessor
executables measure inner Count 250 and 323 at 2996 and 2721.
The candidate measures 251 and 324 at 2972 and 2563. The
passive traces reproduce their respective sealed legacy packets
byte for byte. Legacy elapsed cycles change from 501 to 500
for row 13 and from 646 to 648 for row 48.

The release-gate aperture comparison accepts all 96 matched
groups per row across the original cold boots at the two
openings. The separate legacy elapsed-service condition
accepts the one-cycle row 13 change and still excludes the
two-cycle row 48 change. The X7 and direct SC64 legacy inner
Count controls remain 264/270 and 360/360.

ROMs, USB captures, sealed executable receipts, legacy passive
traces and signed comparisons are in
`Accu64Validation/runs/title-raster-2972-2563-2026-12-10`.
[Fixture and decoder](../memory-map.md#exact-openings-for-title-raster-comparisons)

## UWR1 Count before a warm redirect

Two independent direct NTSC SummerCart64 Expansion Pak boots of
#2516 pass 168 visits and 348 RI-matched comparisons each. The
compact Default row passes at 78.129 ms from USB RUN to test end.
The same build's cold #1528 holdout passes all 504 visits, retaining
the original 196–199 Count launch-to-opening range.
[Fixture and decoder](../memory-map.md#uwr1-count-before-a-warm-redirect)

The caller runs at `0x801d0000`, the shared body at `0x801d82e0`
or `0xa01d82e0`, and the target runway at `0x801d4280`.
The cold boots preserve the link, target, delay and before/after
I-cache tags in all six alignments. The cached outer span is
exactly `14 + runway` CPU cycles. The uncached outer span is
103–106 Count apart from one 110-Count row in the forward-first
boot. The scout repeats that excess in the same gap-three,
runway-five, forward-first cell. It adds nine CPU clocks before
the inner stamp and leaves the measured inner-to-target tail
within its ordinary band. Both raw outliers are retained. The
uncached outer span remains observational.

The table shows Count from the inner stamp to the first warm
target stamp. Gap zero is the instruction immediately before
JALR. Each range covers the six warm-runway alignments.

| Stamp | KSEG0 SC64 | KSEG1 SC64 | KSEG1 ares apin / abeat | KSEG1 Mupen mturn / mbeat |
| --- | ---: | ---: | ---: | ---: |
| Gap zero | 1–4 | 1–4 | 17–20 | 34–36 |
| Gap one | 2–5 | 18–21 | 34–37 | 50–53 |
| Gap two | 2–5 | 34–37 | 50–53 | 67–70 |
| Gap three | 3–6 | 51–54 | 67–70 | 83–86 |
| JALR delay slot | 0–3 | 0–3 | 0–3 | 1–4 |

Moving the stamp earlier adds 33 CPU clocks per uncached opcode
to the hardware tail. The guest scores that tail, the exact warm
caller control and the signed KSEG1-minus-KSEG0 position effect.
The four named emulator builds complete all 168 visits and
retain the guards on the exact forward-first ROM. At gap zero the
ares builds sample 16–17 Count early and the Mupen builds 32–34
Count early on matched openings. The full caller span is within
one Count of hardware in those same visits. This separates the
timestamp offset from total redirect time. The measurements
leave the individual uncached fetch times implicit.

| Capture | ROM SHA-256 | Packet SHA-256 |
| --- | --- | --- |
| Forward-first | `915d1cfc05c43f68f28bace5860e0bc49e6d59276858312ed9c373aad0fd8033` | `ce08cc4bc5e6cd8cfd27bb43ecc03dc62a21da55f1a596fd03313e8c0cf78f16` |
| Reverse-first | `50ac26e69f4a55a0d747affb3ef33dcc6bbdaed560029fa5fba2fb89b74d2076` | `54bef3615bec1fb231924bb1ab29a9c28f1e71b97b50180d0e8c1c58ce8e0106` |
| ICF1 holdout | `12ac116b9b09cc8d62998fcc1e7cb4631ffce2ba170f747d91cce0b5d9037042` | `7a9dbfbe7e74ff449f99ef1076b19c5a1fa9c91c5731636da63da6dba18a1011` |

The archive is indexed by the forward-first ROM SHA-256. The
addressed request SHA-256 is
`25d787fc7510fce8055f180213331819c9d017708360aec3683c44a8552d18d2`.

### Previous-call history at gap three

Two independent 288-visit comparisons repeated the 12-clock excess
at zero-based visits 181 and 243. The first followed the cached
five-slot runway without reinstalling the source. The second
followed the cached zero-slot runway and reinstalled the source.
The 223- and 224-clock rows opened 519 Count after the rising BANK
bracket's upper bound. Every ordinary row opened at 520 Count and
took 211 or 212 CPU clocks by residue. Both predecessor conditions
also produced ordinary visits elsewhere in each run.

The inner-to-close interval stayed at 56 Count. The excess was
therefore visible before the inner stamp. Follow-up ROMs that added
a fixed-record companion produced only the 520-Count opening with
either work-record layout. The matched evidence associates the
excess with the earlier opening. A separate launch control adjusted
the wait by one Count and added two resident instructions to the path
into the outer triplet. It produced 281 visits opening at 519 Count,
all with ordinary timing. For visit 243's predecessor, order and
opening phase, 13 direct-record controls overlapped the slow visit's
BANK bracket and all took 212 clocks. Several reproduced the entire
519–530 Count bracket. The observed opening age alone cannot explain
the excess. Its physical cause remains open.
The guest grades the 112-clock inner-to-close interval in both
profiles and exports the earlier interval for diagnosis.

Source, ROMs, and raw captures are in
`Accu64Validation/runs/quiet-load-checkpoints-dc99fc3f0a90/`.

## MI repeat and RDRAM device selection

#2678 passed the installed CPU scope and the two independently cold-booted
repeat and DMA scopes on NTSC TAS-Mini with an Expansion Pak and direct
SummerCart64 boot. Each repeat capture checked 1,024 SB trials, 11 ordinary
store controls and eight aligned repeat SW/SD controls. Both captures
returned the same byte images and MI readbacks. The 28 SB cases with a
count below the starting byte lane left the window intact. The remaining
cases wrote through that count endpoint with the repeating shifted
32-bit store pattern.

Each DMA capture checked 12 PI and three SP transfers. The PI cursor,
payload and untouched gaps matched independently, including destination
offsets 2, 4 and 6 across the 128-byte boundary. The SP destination bytes
and final cursors matched for lengths 120, 128 and 136 bytes. Both scopes
preserved the other scratch windows. [Scope setup](../memory-map.md#mi-repeat-and-rdram-device-selection)

The selector census read device-ID words `0, 0, 0x10, 0x10` at nominal
selectors 0, 2, 4 and 6 on independent direct boots. The adjacent odd
selectors returned the same ID words. Preflights for physical `009B8900`
and `031B8900` both returned the device-state skip before any ID or high
data write. The register reads did not establish independent selection and
restoration on this console. High CPU, repeat and DMA results remain
unverified.

The pinned ares replay matched both complete installed-map scopes. Pinned
Mupen completed both, but its first repeat footprint disagreement was
count 0 at lane 1. It wrote the SB byte at lane 1, where hardware left the
seed intact. In the PI scope its first disagreement was the cart cursor
for offset +2 and length 126. The destination bytes and DRAM cursor
matched in that arm.

The installed aligned SD controls agree with the shared count points in
#2679's MI command-contention qualification. #2679 separately observed
the live SP completion and the CPU tail read. #2678's Count stamps
bracket CPU issue and drain with other clients quiet. They supply no
additional contention or internal bus-timing verdict.

The addressed request SHA-256 is
`33522f6d3db9679e93a569d4b22b2abf855c6abf4511aaf8acb39d054e1dab11`.
The raw packets, matching ROMs, earlier scouts and native replays are
under
`Accu64Validation/runs/600afaae6e0e242ea07d72d71e104fa5215e01e1d5a629ca7d1a3e1d7df2ca0b/`.

## SCP2 Count publication after a halted-SP store

The SCP2 calibration replayed all 1,056 phase-indexed SPC1
witnesses and matched all 32 overlapping SOR1 control rows.
The exact SOR1 control reproduced the original native result
with the eventual Count one tick later than on the console
in three of six phases. Earlier and closing timestamps and
enclosing clocks match.

An isolated DMEM store adds three enclosing CPU clocks
in each one-trip geometry. With one intervening instruction
before `MFC0 Count`, the store-minus-OR late Count shift is
two ticks at all phases if the next instruction copies Count.
If it copies the unrelated register or begins the ADDIU pair,
the shift is `2, 1, 1, 1, 2, 2` ticks in phase order.
Changing the copied register suffices to change the eventual
value. Moving the untaken branch from slot three to slot five
preserves all measured intervals, as does substituting an
ALU instruction for the earlier Count tap in the SOR1 control.
Both original-console boots pass all 528 visits and agree
at every matched phase. The closing triplets clear the lower
bound of the next fitted refresh opportunity by at least
1,470 Count. All 192 compact visits match the full sweep.

Pinned ares a498 and Mupen m502 run all 528 visits in both
orders. Each misses the late Count destination by one tick on
48 visits. The immediate copy and total durations agree in
those visits. The discrepant geometry is the one-slot store
gap with an independent successor, including the SOR1
control. The 192-visit Default dispatch passes in 176.813 ms
from the USB command to the test-end marker.

The addressed request SHA-256 is
`dfb5264b72157c1a5fa7486ab09f5f5d45845e42f5d9d657f145222625e9640e`.
Exact builds, packets, and the earlier SPC1 and SOR1 checks are
in `Accu64Validation/runs/sp-store-count-publication-ecf25f92-scoped/`.
[Fixture and decoder](../memory-map.md#count-publication-after-a-halted-sp-store)

## SCA1 IMEM loop prefixes and the BANK boundary

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
all 1,176 [#1457 SCA1 visits](../memory-map.md#imem-loop-prefixes-across-refresh-cadences)
per order. All reciprocal age brackets overlap. DPC-relative phase
was resolved by the original outer Count taps, and every local BANK
period fit accounted for its held-out edge. The retained period
intersections over both boots are 2,976.2–2,982.7 Count at horizontal
total 3,093 and 3,937.8–3,948.4 Count at total 4,095.

| Refresh geometry | First tested ALU excess | Where the additional clocks appear |
|---|---:|---|
| 3,093 | 24 iterations | The terminal Count advances by 1–2 and the post-padding interval stays at 150 Count |
| 4,095 | 31 iterations | The terminal Count matches and the post-padding interval takes 151–152 Count |
| 4,095 | 32 iterations | The terminal Count advances by 1–2 and the post-padding interval stays at 150 Count |

Each excess is three CPU clocks in the enclosing measurement. The
31-iteration terminal occurs 3,871–3,874 Count from the lower launch
BANK bracket, before the next fitted opportunity. The padding spans
that opportunity. At the first excess length, forward and reverse
orders observe different sets of DPC-relative phases. The excess
persists at both Count halves. The 64-store holdout reaches +9 CPU
clocks at horizontal total 3,093 and +6 at total 4,095. The 16-iteration
ALU and store controls retain their exact timing.

Both pinned native builds pass the scored checks on the exact
forward cartridge and report zero extra clocks at every prefix and
store cut. The original SCS1 selectors pass all 480 visits per
order, and the original #1457 parameter-zero dispatch passes the preflight.

## SCL1 local refresh clock at SP fetch

Both [#1457 SCL1 orders](../memory-map.md#sp-copy-against-an-independent-local-refresh-clock)
passed all 130 visits on direct SummerCart64 NTSC Expansion Pak
boots. Each fixed horizontal total trained on 147 separate ROS1
markers and checked 36 withheld markers. The independent fits put
each opening-relative refresh opportunity in an interval 0.155–1.198
CPU clocks wide. The fits resolve the opportunity to less than one
RCP clock. Allowing either half of the single landing Count stamp,
25 visits select one modulo-30 fetch slot, 229 select two, and six
select three. The archived slot table retains the complete interval
and duration of every visit.

At horizontal total 4,095, the 31-trip ALU, parked DMEM, and IMEM SW
arms keep the exact terminal tap. Their three-clock excess first
appears in the post-padding tap. The 32-trip holdout carries
the three clocks before the terminal tap. At 3,093, the 24-trip ALU
and parked DMEM excess also occurs before the terminal tap. The
24-trip SW arm reaches six extra CPU clocks in both orders. All
16-trip controls retain the exact entry, terminal, padding and
closing timing.

An IMEM ALU pair at 4,095 and realized phase zero placed the edge
6,899.115–6,900.722 and 6,899.697–6,900.892 clocks from landing.
The enclosing durations were 7,142 and 7,145 CPU clocks. The same
SP-local delay in the parked DMEM copy covers the instruction-fetch
path in both banks. Individual fetch attribution stays unresolved
where the landing-relative apertures overlap. In the 3,093 SW arm,
two reverse-order visits share a modulo-30 slot while their excess
differs by three CPU clocks. The exact guest
grades cover the qualified quiet portions of the path.

Pinned ares `5a384030` and Mupen `497d7c04` passed all 130 guest
checks on the scored forward ROM. Each matched the guarded outcomes
and reported zero extra clocks at every visit.

The exact ROMs, raw packets, fitted slot tables and holdouts are
under `Accu64Validation/runs/sp-copy-local-strobe-e4da1e480c91-scoped/`.

## DCC1 boot-shaped CPU copy cadence

Both #1457 DCC1 orders passed 456 visits on direct SummerCart64 NTSC
Expansion Pak cold boots. Each quiet phase reproduced the four-slot
ALU, LW-only, SW-only and dependent-copy slopes at 120, 147, 123 and
150 CPU clocks per added trip. The early openings were 416–451 Count
after the rising BANK bracket and the late ones were 3,476–3,511.
Across the two apertures, the four-slot copy's signed enclosing
contrast was 0 to +6 CPU clocks.

The short early cartridge prefixes added exactly 366 CPU clocks per
word, including across the seam in the source-offset control. The
three guarded chunks covered all 1,008 cartridge words. Their combined
body brackets were 369,019–369,043 CPU clocks in the early aperture
and 369,033–369,061 in the late aperture. These sums include one
terminal tap per chunk. The long contrasts leave page and horizontal
effects unresolved. The terminal-to-post-SYNC guard retained 59–61
CPU clocks early and 59–65 late, including its uncached instruction
fetches. The first visibility of a store before SYNC is unresolved.

The exact ROMs, raw packets, phase-resolved contrasts, and controls
are under `Accu64Validation/runs/boot-dmem-copy-cadence-2bc2e4f0-scoped/`.
[Fixture and decoder](../memory-map.md#boot-shaped-cpu-copy-loops-in-halted-dmem)

## DCC2 first cartridge word supply

Both #1457 DCC2 orders passed all 432 visits on independent direct
SummerCart64 NTSC Expansion Pak boots. The DCC1 holdouts passed with
the new exact 366-clock grade for all 60 short quiet prefix contrasts.
Every DCC2 matched hardware row agreed exactly across the two boots.

Moving the tap by one or two instructions advanced its own Count reading
by 15 or 30 Count and left the enclosing duration fixed. Both cartridge
store arms measured 366 CPU clocks per added word at LAT `0x40` and 369
at LAT `0x42`. The LAT change added 3, 6 or 12 clocks to the enclosing
interval for 1, 2 or 4 trips. The local-copy and register-only controls
kept their 180- and 150-clock slopes. The terminal-to-post-SYNC bracket
was 30 Count throughout.

At the adjacent tap, the pinned ares and Mupen builds had signed
native-minus-console residuals of +2 and −1 CPU clocks on the first
1→2 cartridge step. Their absolute residuals at 1, 2 and 4 trips
were +1/+3/+3 and +1/0/0 respectively at all six phases, both LATs
and both store dependencies. Either earlier tap cleared every
cartridge residual. The native local-copy residual persists across
tap positions. The five loop PCs and DMEM buffers match DCC1. The
repacked cartridge asset moved from `0x10311440` to `0x10311a40`,
with the same source contents and page offset.

The ROMs, raw packets, matched controls and signed per-phase
comparisons are under
`Accu64Validation/runs/boot-cart-first-word-supply-a48c70379515-scoped/`.
[Fixture and decoder](../memory-map.md#first-cartridge-word-and-the-preceding-count-read)

## SLW1 local SP load and store at a branch

On the original NTSC Expansion Pak console with SummerCart64 direct
boot, #4084 DMEM and #4085 IMEM each passed 288 visits per order and
144 cold Default visits. Forward and reverse agreed on every
enclosing duration, inner Count interval and checked payload.
Both execution banks also agreed. The ordinary Default menu run
took 169.857 ms for #4084 and 181.463 ms for #4085 from command to
test end, including dispatch and cleanup.

The six DPC-relative launch phases occurred 48 times each per bank
and order. In the forward captures, openings fell 416–450 Count
after the rising BANK in DMEM and 416–451 Count in IMEM. All visits
finished before the fitted next BANK turn. The fixed inner Count
lead kept two independent slots before the first LW. Enclosing
phase bias was 0, 2 and 1 CPU clocks, repeated in the other Count
half. At phase zero the register control took 869 CPU clocks on one
trip, the load added 27 and the store added 3. The two together added
30 in either store placement. Each taken transition to the LW from
the delay-slot SW added a further 3 clocks when both data operations
were present. The additional independent ALU increased the step by
30. One final fall-through pad kept the terminal PCs fixed.

The enclosing clocks and both length increments are exact. Entry,
terminal-to-drain and drain-to-return are checked at Count precision.
The phase and BANK checks bound setup and confirm that the timed
window is quiet. The inner endpoint half and the exact bus grant
remain unresolved. All visits check the final load and pointer,
both guards, the entire destination and unchanged source and code.

| Replay perturbation | Rejected per 288-visit order, per bank | Rejected per 144-visit Default row |
| --- | ---: | ---: |
| Substitute the register timing for a local LW or SW | 144 each | 72 each |
| Remove the delay-slot interaction with the following LW | 24 | 12 |
| Drop the extra six-slot ALU from the recurrence | 96 | 48 |
| Shift every first trip by two clocks while preserving slopes | 288 | 144 |
| Apply the archived a931 or m931 DCC2 residuals to the five-slot delay pair | 18 each | 9 each |
| Move only the entry, terminal, or drain Count tap | 288 each | 144 each |
| Corrupt one written word or one canary | 1 each | 1 each |
| Corrupt the final LW result | 144 | 72 |

The archive comparison of a931 and m931 reproduces the DCC2 residuals
on both local and cartridge arms. The same builds match the CPD1
six-slot zero-gap register and store steps, and the corrected
cartridge steps. SLW1 isolates a local branch-delay interaction
with a distinct timing control for each arm. The archive comparison
uses the original DCC2 and CPD1 ROMs. [Fixture and decoder](../memory-map.md#local-sp-walk-across-a-taken-branch)

## SLI1 immediate SP-local store

[#4086 SLI1](../memory-map.md#immediate-sp-local-store-slot-and-count-tap)
passed all 576 visits on each of two reciprocal direct SummerCart64
boots. The fixture preserves the DCC2 local and register controls
for 72 matched visits. The unselected ROM also passed the 144-visit
Default row before and after both Default SLW1 rows. The running
Count phase comes from the shared DPC origin. A fresh rising RI BANK
bracket and the fitted following turn bound each quiet DMEM call.

The console steps are 150 CPU clocks for the register body, 177
with a local LW, 153 with an SW, and 180 with both. Both placements
and both store operands agree at every tested length and phase.
Moving the inner opening tap two SP instruction slots earlier
changes the entry interval by −30 Count and the run interval by
+30 Count. Enclosing, drain, and return intervals
agree across tap locations. The drain is 30 Count, and the return
is 2 Count minus the closing half.

The same scoped ROMs on a934 pass 384 of 576 timings per order.
All 192 misses use an SW in slot two, with or without a preceding
LW and with either store operand. The signed errors for 1, 2, 4,
and 8 trips are −2, −3, −6, and −12 CPU clocks. Entry and drain
agree with the console. Slot three and the register control agree.
The saved m934 DCC2 packets show +1 clock at 1, 2, and 4 trips in
the original immediate local-copy arm. The m934 archive lacks its
executable core for a same-ROM SLI1 comparison.

The enclosing scores are exact in CPU clocks, and all four interior
interval scores are exact in Count. The replay rejects a missing LW
cost in 288 visits, a missing SW cost in 384, and a false penalty for
the later local store following an LW in 96. The corresponding
Default checks reject 72, 96, and 24 visits per dispatch. The old a934
and m934 DCC2 residuals each fail 36 applicable visits per expanded
order or 12 per Default dispatch. Individual inner timestamp halves
and transfer grant times remain observational. The evidence archive
is indexed by `sp-local-immediate-store-26e9a4656ba1-scoped`.

## SBD1 SP store branch distance

[#4088 SBD1](../memory-map.md#local-sp-store-before-a-branch)
passed all 384 visits in each reciprocal order and 96 visits in
cold Default on the original NTSC Expansion Pak console. The
unselected ROM's ordinary Default dispatch passed in 156.061 ms.
Both orders agreed on the exact enclosing clocks, phase, inner
Count intervals and payload. In the forward capture, the openings
spanned 416–452 Count after the fitted rising BANK bracket. The
shared SCR caller gates the opening against the calibrated DPC
origin after warming its scratch image. Refresh stays enabled,
VI stays stopped, and the close precedes the following BANK
turn.

The SW adds three CPU clocks at all four branch distances and
for all four branch outcomes, including the branch two words
after the store. The aligned separate redirect and the other
continuations have equal enclosing brackets and closing phases.
An additional ALU before the terminal cut adds 30 CPU clocks.
The separate redirect executes its target marker and skips the
natural successor marker. The phase-matched no-LW, slot-two
SLI1 holds at +3 and +6 CPU clocks in the one- and two-trip
bridge. SIL2 DMEM and SLW1 DMEM retain their exact grades.

| Replay perturbation | Rejected per reciprocal order | Rejected in Default |
| --- | ---: | ---: |
| Remove the SW cost only at distance two | 48 | 12 |
| Apply a940's two-clock shortfall to distance-two branch arms | 36 | 9 |
| Add a capacity charge to every SW | 192 | 48 |
| Add a separate-redirect charge | 96 | 24 |
| Enclose the later cut with the earlier interval | 192 | — |
| Shift the closing half, terminal or drain stamp | 384 each | 96 each |
| Execute the skipped word, omit the delay marker, or corrupt the store or guard | 1 each | 1 each |

The absolute durations, signed store and branch contrasts, extra
cut, and closing phases are exact. The inner endpoints are scored
at Count precision and the quiet BANK window is bounded. The
individual inner half-cycles and internal fetch and store grants
remain observational.

On the same scored ROM, a940 is two clocks early in the 36
distance-two store arms with a real branch. All three outcomes
exhibit the same shortfall. The branchless controls and the
other distances match. The a945 capacity change moves the
distance-two branch cost to four clocks and makes the store cost
six clocks in the branchless controls and distances three and
four. The branch at distance one still matches the hardware. The
36 and 156 duration misses, respectively, reach the guest result.

The uncached fetch overlay keeps its existing RAM window. The
standalone #1459 row48 test moved to the smaller fetch overlay
and passed its scoped hardware holdout.

## DCC3 odd LAT and queued store

Both #1457 DCC3 orders passed all 576 visits on direct SummerCart64
NTSC Expansion Pak cold boots. Both even-only DCC2 selectors passed
their 432-visit holdouts. DMEM geometry, the physical cartridge
source at `0x10311a40`, the PI tuple apart from LAT, and the early
BANK window match DCC2.

Hardware's adjacent odd-minus-even contrast was 0 CPU clocks at
1, 2 and 4 trips with an independent store. The dependent store
added +3, +6 and +12 respectively. Those contrasts held for both
odd LATs, both Count-tap positions and all six opening phases.
The cartridge slopes were 366/366/369/369 clocks per word for
the independent arm and 366/369/369/372 for the dependent arm.
The local shams, Count halves and terminal-to-post-SYNC intervals
retained their exact DCC2 grades.

The pinned native engines each added a fixed three CPU clocks
only to the independent-store arm with an odd LAT and the
adjacent Count tap. The residual was present on the first trip
and stayed at +3 for the longer prefixes. Moving Count one slot
earlier cleared it. All other enclosing durations matched the
paired console visits.

The packets, ROMs and signed comparisons are under
`Accu64Validation/runs/boot-cart-queued-odd-lat-0caa4c4c9352-scoped/`.
[Fixture and decoder](../memory-map.md#odd-lat-with-a-queued-store)

## SLE1 fitted refresh slots near the end of the IMEM loop

Both [#1457 SLE1 orders](../memory-map.md#fitted-refresh-slots-near-the-end-of-the-imem-loop)
passed 406 visits and 183 separate ROS1 markers on direct
SummerCart64 NTSC Expansion Pak boots. The scoped guest runtime was
about 558 ms per order. The 16-, 31- and 32-repeat no-crossing controls
took exactly 3992, 7142 and 7352 CPU clocks on both Count halves.
The fit uses 147 markers and checks 36 held-out markers. The measured
opening triplets confirm phase 0 and phase 3 in the original SCL1
4095-horizontal IMEM geometry.

Every resolved 32-repeat sample at slot 4678 had zero excess on both
boots and both Count halves. The adjacent slots establish the following
pattern. Both halves of the 31-repeat control also show zero at 4678.
Every observed 31-repeat cell in the table agrees with the 32-repeat
result. Across both lengths, the observed intervals at 4658, one
fetch earlier at the same residue, have zero excess.

| Fitted slot | CPU clocks from opening | 32-repeat excess, phases 0 and 3 |
| ---: | --- | ---: |
| 4677 | `[7015.5, 7017)` | 0 |
| 4678 | `[7017, 7018.5)` | 0 |
| 4679 | `[7018.5, 7020)` | +3 |
| 4680 | `[7020, 7021.5)` | +3 |
| 4681 | `[7021.5, 7023)` | 0 |

At slot 4678, the 32-repeat phase-0 body tap is one Count later and
its padding interval one Count shorter. The enclosing duration and
return remain exact. The corresponding phase-3 split matches the
quiet control. The new scope retains the interior split and the slot
outcome as observations. The original SCL1 grades still apply to
its own launch plan.

In the archived native trials, Mupen phase 0 and ares phase 3 each
produce +3 at 4678. Their fitted intervals overlap same-phase SLE1
hardware visits with zero excess. The overlap preserves the fitted
uncertainty about the exact strobe and fetch request times.

The exact ROMs, raw markers and Count taps, per-phase coverage, and
straddling intervals are retained under
`Accu64Validation/runs/sp-fetch-loop-edge-aef3f69d20a9-scoped/`.

### Slot 4678 and the terminal-to-padding split

The later SCL1 and SLE1 grade uses the refresh history through each
tap. A fitted opportunity during the body can move the terminal tap
even when the padding starts after the opportunity. SCA1 uses the
same whole-prefix rule for its padding check, with its own BANK-based
period brackets. Quiet controls retain their exact grades.

For the 32-trip IMEM ALU body at horizontal total 4,095, slot 4678
requires an exact total of 7,352 CPU clocks and the phase-specific
Count tuple. The original-console phase-zero split is
`(44, 3481, 149, 2)`. The phase-three split is `(45, 3480, 150, 1)`.
The guest proves containment in the half-open slot from the training
constraints. Rounded projections can reach a slot boundary even
when the exact fit lies inside it. Visits that straddle a boundary
retain their observed durations separately.

The production fitter and timing predicate were replayed against
the archived SCL1 and SLE1 marker packets. At the same fitted edge
of 7,017.607–7,018.067 CPU clocks from opening, Mupen `49f11c8b`
reported 7,355 clocks and `(44, 3482, 150, 1)`, which fails the
corrected grade. Mupen `4e7ab158` reported 7,352 clocks and
`(44, 3481, 149, 2)`, which matches the original-console SLE1
passes. A boundary-straddling SLE1 reference remains unclassified
by the slot grade.

Both corrected SCL1 orders passed all 130 visits. The two focused SLE1
orders passed all 406 visits each and exercised two resolved slot-4678
visits per phase per order. Their phase-zero tuples matched the 149-Count
padding split. On the same corrected SLE1 reverse ROM, `49f11c8b`
failed three resolved visits. One had the right enclosing total and
nominal padding split. Two had an enclosing total of 7,355 clocks.
`4e7ab158` passed all three at the identical fitted apertures.

The corrected runs and replay checks are under
`Accu64Validation/runs/sp-loop-quiet-pad-798169a20a96-scoped/`.

## SFI1 one SP-local store across refresh

Both [#1457 SFI1 orders](../memory-map.md#one-sp-local-store-across-the-fitted-refresh-edge)
passed 285 visits and 183 independent ROS1 markers apiece on
direct SummerCart64 NTSC Expansion Pak boots. The same 173-slot
landing-to-terminal path and Count taps run with VI stopped at
horizontal total 3093. The locally fitted edge falls 5030.068–5092.926
CPU clocks after the opening triplet in the crossing visits and
5740.467–5768.890 clocks after opening in the no-crossing controls.
The 38 no-crossing visits per boot cover every slot and both Count
halves. Their exact totals are 5582 CPU clocks for ALU, 5585 with
one DMEM store and 5591 with one IMEM store.

After subtracting the corresponding no-crossing total, the
DMEM slot-166 arm retains six extra clocks on both boots. The
full edge bounds and opening halves for those visits follow. The
nominal slot-166 timestamp is 5069 CPU clocks from opening.

| Order | Lead in CPU clocks | Opening half | Edge from opening in CPU clocks |
| --- | ---: | ---: | ---: |
| Forward | 0 | 0 | 5074.760–5075.719 |
| Reverse | 27 | 1 | 5068.673–5069.169 |
| Reverse | 9 | 1 | 5069.427–5070.008 |
| Reverse | 0 | 0 | 5069.265–5070.124 |

Compare the original modulo-30 candidate windows
`[-1.5, 1.5)` and `[10.5, 12)` with either window shifted by
the measured store cost. For stores more than 60 nominal CPU
clocks before the edge, shifting both windows by 3 for DMEM or
9 for IMEM is consistent with every resolved visit. Both
hypotheses that shift only one window have resolved contradictions.
For the ALU and the stores placed more than 60 nominal clocks
after the edge, the original windows are consistent with all
resolved visits. Bounds crossing a window endpoint remain
ambiguous. Visits near the SW slot include outcomes outside
each of the four simple shift hypotheses. They leave the exact
request ordering and physical ownership unresolved.

The complete edge bounds, raw Count taps, individual residuals,
destination and guard words, reciprocal ROMs and original SCL1
holdouts are under
`Accu64Validation/runs/sp-fetch-strobe-isolation-7b797249e1c7-scoped/`.

### SFI1 focused slot 166

Cold selectors `0x64` and `0x68` each passed all 270 visits on the
original NTSC console with an Expansion Pak and direct SummerCart64
boot. Both orders used horizontal total 3093, the guarded DPC origin,
and opening phases 0 and 3, corresponding to Count halves 0 and 1 at
the same RCP phase. Each order used 183 separate ROS1 markers, including
36 holdouts. Both Count halves reproduced quiet totals of 5582 clocks
for ALU, 5585 for DMEM and 5591 for IMEM. The ROM also checked landing
and terminal timing, the padding and return, and the payload and
destination guard words.

The table gives the quiet-subtracted excess in CPU clocks at the
requested RCP slots. The bounds are CPU clocks from the opening
triplet. Counts include only visits whose complete fitted interval
fell within the listed half-open slot.

| Destination | Slot | Bounds | Excess | Forward visits | Reverse visits |
| --- | ---: | --- | ---: | ---: | ---: |
| IMEM | −2 | `[5067, 5068.5)` | +3 | 10 | 8 |
| IMEM | −1 | `[5068.5, 5070)` | +3 | 5 | 10 |
| IMEM | 0 | `[5070, 5071.5)` | 0 | 11 | 9 |
| IMEM | 2 | `[5073, 5074.5)` | 0 | 7 | 8 |
| IMEM | 3 | `[5074.5, 5076)` | 0 | 8 | 8 |
| IMEM | 5 | `[5077.5, 5079)` | 0 | 4 | 9 |
| IMEM | 6 | `[5079, 5080.5)` | 0 | 3 | 5 |
| DMEM | −1 | `[5068.5, 5070)` | +6 | 1 | 8 |
| DMEM | 3 | `[5074.5, 5076)` | +6 | 2 | 1 |

Every resolved slot had one observed excess per destination across
both orders. Across slots −3 through 4, the observed DMEM excesses
were `3, 3, 6, 3, 3, 3, 6, 0`, consistent with the earlier
inference. IMEM gave `0, 3, 3, 0, 0, 0, 0, 0` in the same range.
The 49 forward and 33 reverse visits whose intervals straddled a
boundary are retained as diagnostics. Slot coverage and excess are
observations. The older Ares and Mupen receipts cover selectors
`0x5c` and `0x60`, where both engines passed the deterministic
checks and showed zero excess.

The raw packets, exact rational bounds, quiet-control indices,
residuals, ROMs and holdouts are archived under
`Accu64Validation/runs/sp-fetch-imem-slots-0a5133711750-scoped/`.

## SHR1 SP store before a warmed return target

#4038 uses the unchanged CSS1 wrapper at `0x801ea000`, the
guarded DMEM ledger at `0xa4000c00`, and a cached suffix at
`0x801ea800`. The two SP entry PCs are `0xa4000800` and
`0xa4001800`, with resident suffixes 64 bytes after each entry.
The two target choices execute the same suffix instructions.
The final candidate store slot is +`0x18` and the primary JR is
+`0x1c` in either SP bank. Its delay slot contains a NOP. The
first Count tap at the suffix and the final cached close give
separate timing evidence. The original NTSC Expansion Pak
fixture stops VI after an empty field and samples a rising
RI BANK bracket with stock refresh enabled and SP halted.

Both reciprocal direct SummerCart64 cold boots passed all 576
scored visits and agreed on every normalized timing tuple. Their
384-Count launch gate gave a combined BANK-to-opening aperture of
416–453 Count, with intersecting brackets for all 288 store and
sham pairs per boot. The cached ALU controls took 280, 282 and
281 CPU clocks at phases 0, 1 and 2, repeating at phases 3, 4 and
5. The resident SP ALU control took 232 more clocks. The SP
suffix's first Count tap has a one-clock-wide aperture. The
cached suffix's first tap resolves the exact CPU half and leads
the closing triplet by eight clocks in every original visit.

| Independent slots between SW and JR | Cached SW minus ALU | Resident SP SW minus ALU |
| ---: | ---: | ---: |
| 0 | 0 | +3 |
| 1 | +4 | +3 |
| 2 | +3 | +3 |
| 3 | +3 | +3 |

The cached first-tap shift equals the enclosing contrast for
every gap and both instruction banks. The additional clock when
one slot separates SW and JR is already present at the first
cached instruction. The resident continuation retains the same
three-clock cost at each position. The post-close ledger checks
the written value separately from the instruction-stream timing.

Moving the store onto the first slot after MFC0 lets its dependent
consumer see a Count value 14 ticks earlier than the later copy
at phases 0, 4 and 5 and 15 earlier at phases 1–3. At the other
three positions the dependent store and later copy agree. Keeping
the preceding MFC0 and changing the SW data dependency leaves
the enclosing SW-minus-ALU contrast unchanged.

PSDT #4008 previously measured three of these store positions in
a DMEM-issued body. The phase-zero cached tuples 56–59 have
275, 275, 279 and 278 clocks. The DMEM-stub tuples 61–64 have
335, 338, 338 and 338. SHR1 extends that comparison to a third
intervening slot, IMEM execution, matched suffix instruction
counts, and a first-suffix observation. The original PSDT tuples
for all six phases are retained with the new evidence.

Compact Default passed its 240 visits cold and after PSDT `4008/06`.
Warm USB dispatch to test end took 85.653 ms. The independent CSS1
`1457/34` boot passed and matched all 480 archived hardware tuples.

The a491 executable SHA-256 is
`9c47f913f569859584555d3f3bb44189121591f4fb39bfcb2513c46de12be5f7`.
The m491 manifest SHA-256 is
`0d307d6ba5c0fc8a98d6f7ee320c8916fcd32115f1b4de2cb8bf762b7673b45a`.
Both exact-ROM reference engines completed all 576 visits in each
direction. Each disagreed on 72 visits. The cached zero-gap and
one-gap cases both cost three CPU clocks in the reference runs.
Their first-suffix taps already show those differences and their
cached suffix costs remain eight clocks. The resident SP runs
agree with the three-clock hardware contrast. On the archived
CSS1 ROM, each reference matches the early and late Count tuples
and closes 168 outer brackets one clock early.

The request SHA-256 is
`d71b59077be5b5b7fd1defbf312916f93459ef9e45dc00dee3973ce69e092e2e`.
The unselected qualification ROM SHA-256 is
`a4b5154274f7b573acc5db824fa29c4b747f7f1493fabfd44343d4e612329739`.
The ROMs, captures and signed comparisons are under
`Accu64Validation/runs/sp-store-hot-return-tail-scoped/`.
[Fixture](../memory-map.md#sp-store-before-a-warmed-return-target)

## SPA1 SP fetch across a paused-refresh horizontal edge

Both [#1457 reciprocal selectors](../memory-map.md#sp-opcode-service-with-automatic-refresh-paused)
passed in independent SummerCart64 direct cold boots on the NTSC Expansion
Pak console. Each ran 72 visits at each horizontal setting. The 30 crossing
pairs sweep a 30-clock grid. Six quiet pairs cover all six DPC-relative
opening phases and both Count halves. Every quiet visit gave its exact
phase-specific duration of 1232, 1234 or 1233 CPU clocks.

The table counts the visits that added exactly three CPU clocks to the
quiet schedule. Every other crossing visit gave zero excess.

| H_SYNC | Selector | Refresh enabled | Refresh paused |
| ---: | ---: | ---: | ---: |
| 3093 | `0x7c` | 4/30 | 2/30 |
| 3093 | `0x80` | 5/30 | 4/30 |
| 2047 | `0x7c` | 4/30 | 5/30 |
| 2047 | `0x80` | 7/30 | 2/30 |

The added clocks first appear between IMEM taps 8 and 16. The
tap-16-to-terminal interval stayed at 180 Count ticks, and terminal to
drain stayed at 150. The rising BANK brackets were 30–34 Count ticks
wide. The longest pause, including restoration, was 23,630 Count
ticks. The independently projected crossing bounds were at most two
CPU clocks wide at H_SYNC 3093 and three at 2047.

Pairs whose bounds lie wholly in the same RCP slot at the same CPU
phase give +3 in both arms at phase 1, slot 0 in both waveforms. At
2047, phase 4, slot 1 also gives +3 in both arms. Two pairs in the
same nominal RCP slot at 2047 give +3 enabled and zero paused. Phase 1,
slot 8 has bounds of 432.000–432.923 CPU clocks enabled and 432.077–433.152 paused
on the reverse boot. Phase 4, slot 2 has bounds of 423.408–424.050
enabled on the forward boot and 423.581–423.647 paused on the reverse
boot. All values are relative to the opening, with slot numbers
taken modulo the 30-clock fetch period. The archive keeps the exact
rational bounds and all boundary-straddling and unpaired intervals.
Version 1 graded the quiet runs and the exact crossing endpoints,
with crossing excess recorded as an observation.

The a496 and m496 native replay bundles both complete the same two
ROMs. Each gives zero excess in all 120 paused crossing visits,
including at the shorter cadence. The original-console result
supports keeping the boot-time horizontal service check active
with automatic row restoration disabled. The differing 2047
slots leave the exact paused response shape open.

The addressed request SHA-256 is
`9a28b05d409568a5f989dbce055ac027b9871eab28d015428ec104fdabf53a35`.
The ROMs, replay manifests, Count and RI records, and exact per-slot
comparisons are under
`Accu64Validation/runs/sp-pause-horizontal-aperture-scoped/`.

### SPA1 exact opening-relative grades

The [version 2 scorer](../memory-map.md#sp-opcode-service-with-automatic-refresh-paused)
passed both new direct cold boots at H_SYNC 3093 and 2047. The ROM
resolved 202 of 240 crossings and the host decoder resolved 214,
with no contradictions. All 48 quiet controls passed. Each resolved
crossing checks the total and the individual Count taps. A three-clock
excess first appears after tap 8 and is present at tap 16, terminal,
drain and close. The projection takes its phase from the guarded DPC
opening and enabled ROS1 witnesses.

The aligned bounds explain the earlier H_SYNC 2047 phase 1, nominal
RCP slot 8 contrast. The enabled interval lies at 21.43–21.83 half
clocks within the `(21, 24]` return window. The paused interval lies
at 20.22–20.59, before the window. The old phase 4 nominal slot 2
comparison still has a boundary ambiguity. The scorer uses closed
enclosures for both projections and leaves a visit ambiguous whenever
a boundary tie admits both timings.

On the final ROMs, a497 and m497 give zero excess on all paused arms
and fail the guest aperture grade in both orders. The full packets
show only aperture failures. The host resolves nine mismatches on
a497 and eight on m497. The experimental a498 and m498 builds pass
both ROMs and have no resolved host mismatches. Applying the stricter
boundary convention to the earlier phase-500 packets yields seven
and nine mismatches on the two parent builds. The all-suppressed
unit mutation preserves the entry, first tap and terminal-to-drain
bookends and fails the resolved grade.

During qualification, SFI1 forward visit 256 failed on its post-body
BANK bracket. The archived passing control and the failing packet
have the same opening-relative entry, terminal, drain and closing
stamps, at 44, 2641, 2791 and 2795 Count ticks. The earliest
divergence is the after bracket. Its width increased from 33 to
115 Count ticks. The old poll loaded its SDK timeout input between
RI reads. The repaired poll preloads the timeout and warms the fixed
scratch routine before the first Count stamp. The same SFI1 visit
passes with its original body stamps and a 32-Count bracket. Both
SFI1 orders complete all 285 visits, with no bracket wider than
35 Count ticks. The original 112-Count limit applies.

The addressed request SHA-256 is
`34bd2a26382d476bbf0de6fe8cb47239e776cfe76acf27b5df758e3592123e54`.
The exact ROMs, raw packets and per-visit grades are under
`Accu64Validation/runs/sp-pause-edge-grade-scoped/`.

### SPA1 phase-selectable launch at H_SYNC 2047

A direct-cold `0x7c` compatibility capture completed the 3,093
waveform. At H_SYNC 2,047, its first paused visit stopped in
launch planning before the first counted instruction. The raw
local witness replay shows that the nominal age of 420 CPU clocks
offers only phases 1, 3 and 5 throughout the forecast. The
adjacent age of 421 offers the requested phase 0. The ROM tries
that adjacent age after the exact-age search fails, then grades
the measured phase and edge with the existing aperture rule.

The repaired forward and reverse scopes each pass both 72-visit
waveforms on the original console. A diagnostic ROM deliberately
selected the adjacent age for the originally blocked paused visit.
That visit reported phase 0, an edge bracket of 839–840 half CPU
clocks, and the exact 1,235-clock crossing. The failing packet,
compiled planning replay, diagnostic ROM and repaired scopes
are included in the [SLP1 qualification archive](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-sustained-slip-d3108a0db2a9-qualified/README.md>).

## SPM1 short SP store across a paused horizontal edge

Eight independent direct cold #1457 boots at H_SYNC 2047 passed all
1,488 short-body visits. At fixed DPC-relative phase 1, the quiet, DMEM
store and IMEM store baselines are 1,234, 1,237 and 1,243 CPU clocks.
The host's independent fit resolved the ordinary window on 427 of
480 register-only crossings. All resolved results agreed.

In selector `9c` with restoration paused, visits 175, 177 and 179
admit a common edge interval of 922 to 567797/615 half CPU clocks
from opening, wholly within one RCP slot. The ordinary window
predicts zero there. The quiet and DMEM arms add zero clocks, and the
IMEM arm adds three. The store instruction is at index 10, two
indices before the fixed fetch. Other resolved pairings include both
signs of IMEM-minus-DMEM. The preceding, coincident and following
positions are retained as separate reciprocal cohorts. The brackets
resolve the timing contrast and leave the exact acquisitions unobserved.

Selectors `a4` and `a5` passed all 360 two-opportunity visits. In both
register-only visits that distinguish the two determinate predictions,
the second edge adds three clocks after the first adds three. Carrying
the first delay into the phase predicts the second stall with restoration
enabled on `a4` and paused on `a5`. The ambiguous cases retain both
Count halves and raw fits.

The first scout exceeded the shared 16-bit witness ordinal at line
65,974. The final internal line field is 32-bit. The original packet,
exact ROMs, separately matched native comparisons, and raw phase
enclosures are in `Accu64Validation/runs/sp-pause-mixed-short-c09b589dcfe2-scoped/`.
[Fixture and decoder](../memory-map.md#one-sp-local-store-across-a-paused-horizontal-edge)

## SPP1 paired SP stores at one horizontal opportunity

[Fixture and selectors](../memory-map.md#paired-sp-local-stores-at-one-horizontal-opportunity)

Twelve independent direct-SC64 NTSC Expansion Pak boots passed
all 6,912 visits. The maximum pause through restoration was 23,418
Count. The guest scores guards, quiet timing and resolved
register-only crossings. The compound timing remains observational.

The DPC-relative Count triplets identify the realized opening.
Independent enabled RI witnesses on either side of the bounded
pause locate the opportunity. Every placement uses the same four
bodies in both directions, with its own matched quiet baseline at
each of the six opening phases and both refresh settings. The
early and late interior taps enclose the opportunity while the SP
remains halted. The scope checks both words, guards, the entire
instruction image, and the restoration before reading the targets.

| Selector | CPU store slots | Refresh | Phase | Sweep offset | Extra CPU clocks, neither / first / second / both |
| --- | --- | --- | ---: | ---: | --- |
| `a6` | 10, 11 | Paused | 4 | 28 | 0 / 3 / 3 / 0 |
| `a8` | 12, 13 | Paused | 3 | 15 | 0 / 3 / 0 / 3 |
| `ab` | 11, 13 | Enabled | 4 | 10 | 0 / 3 / 0 / 3 |
| `af` (DMEM) | 11, 12 | Paused | 0 | 24 | 0 / 0 / 0 / 3 |

For `a6`, the three store arms share a common edge interval
`[89194/97, 624985/679]` in half CPU clocks from opening, wholly
inside slot 306. The register-only aperture straddles a slot
boundary and the ordinary model gives zero throughout. The reverse
visit reproduces all four values at the same requested offset,
with a different set of edge enclosures. The paired stores take
three fewer excess clocks than either single store. In `a8`, all
four arms share slot 298 and the second store contributes zero in
that aperture. The `ab` store arms share slot 294. Other paired
comparisons include +3 from the second store alone, when adjacent
to the first store's slot. In the DMEM case `af`, the three store
arms share slot 304 with an ordinary reference of zero. The pair
adds three over each single store. Its register-only arm opens at
a disjoint edge enclosure. These observations reject a constant
extra charge per store and show the interaction with either
destination bank. The accesses target the two words of the same
aligned eight-byte interval. The CPU stamps leave the internal
grant and service edges unresolved.

IMEM visits measure 0 or 3 extra clocks. DMEM also measures 6 at
some openings with a store at index 12, with either refresh setting.
The reciprocal analysis compares 347 visits with a common closed
slot and resolved ordinary prediction. Of those, 346 give equal
excess in both orders. The remaining first-only DMEM arm at slots
12/13, phase 2, paused offset 14, gives 0 and 3 clocks in the two
orders. Its overlapping enclosures leave the sub-slot edge
unresolved.

The first scout passed 448 visits. Its next enabled witness
exceeded the signed 32-bit absolute half-clock coordinate used to
plan launch. The revised projection uses wide absolute arithmetic
and forms witness offsets on the Count axis before scaling the
small residual. The paused guard and recovery retain their
previous limits. The original ROM and partial packet are archived.

Pinned ares a600 completed both selected scopes. Its excess timing
agreed on the 26 adjacent and 19 spaced visits matched by closed
slot and ordinary expectation. Pinned Mupen m600 reached visit 259
in both scopes and read RI automatic refresh still enabled after
the paused write guard. Its partial packets stop before that
visit's timed body.

The SPM1 short and two-opportunity scopes, SPA1 and SFI1 passed as
independent holdouts. The standard compact #1457 run reported MATCH
in 15,784.245 ms, compared with 15,781.257 ms in the earlier SPM1
qualification. Both console receipts and the initial host-budget
preflight are retained.

The addressed request SHA-256 is
`8cd068e450c5c02174b52097e2620ef85688ad94c65d3d34872aa445d857fecb`.
The scoped ROMs, decoder, raw packets and preserved scout are under
`Accu64Validation/runs/sp-pause-store-pair-8cd068e450c5-scoped/`.

## SPL1 SP loads at a horizontal opportunity

[Fixture and selectors](../memory-map.md#sp-local-loads-at-one-horizontal-opportunity)

Six independent direct-SC64 NTSC Expansion Pak boots passed all 3,480
visits across three reciprocal ranges. The longest paused interval
through restoration was 23,429 Count.

The edge-free arms took exactly 27 CPU clocks above the ALU baseline
for either single LW in either SP bank, and 54 for both adjacent IMEM
LWs. The one-edge sweeps measured 0 or 3 extra clocks above each
body's own quiet total. Both restoration settings include the extra
three-clock turn.

At the programmed 458-clock opening with restoration enabled,
selectors `b4` and `b5` both measured +3 clocks for adjacent IMEM
loads. Their BANK intervals share RCP slot 304 and intersect at
`[1478181/3238, 1480929/3238]` CPU clocks from the opening.
The calibrated ordinary fetch model gives zero there even after
shifting its edge by the quiet cost of one or two reads. This
identifies a change in the mixed timing beyond those fixed fetch
translations. The forward ALU visit has a disjoint edge enclosure.
The measured interval includes the reads and surrounding fetches,
so it leaves the physical grant and data-return instants open.

The guest checks the fixed opening and closing schedule, the loaded
register values and guards in both SP banks, and the edge-free cost.
It scores the existing ordinary fetch shape in resolved ALU visits.
Mixed edge contrasts and ambiguous sub-slot assignments remain
diagnostic.

| Requested age in CPU clocks | Restoration | Comparison | Forward / reverse extra CPU clocks | Common edge in CPU clocks from opening |
| ---: | --- | --- | ---: | --- |
| 393 | Enabled | First IMEM minus first DMEM | −3 / −3 | `[464599/1186, 465321/1186]` |
| 401 | Paused | Both IMEM loads | +3 / +3 | `[90820/227, 474801/1186]` |
| 458 | Enabled | Both IMEM loads | +3 / +3 | `[1478181/3238, 1480929/3238]` |

At 393, the first IMEM load had zero excess and the corresponding DMEM
load had 3 on both boots. At 401, all three fixed fetch translations
also predict zero, as they do at 458. At requested age 487 the adjacent
pair measured 3 enabled and 0 paused on both boots. The two arms'
edge intervals overlap within each boot but have no common
intersection across all four visits. A small phase shift within the
slot remains a possible explanation for the restoration contrast.

Among 285 reciprocal visits with overlapping intervals in the same
closed RCP slot, 277 have the same excess. The remaining eight preserve
the 0-or-3 alternatives and illustrate why the slot alone cannot
establish an exact grade for the mixed crossings.

The SPP1 `0xa6` holdout passed all 576 visits. The parameter-zero
#1457 dispatch reported MATCH in 15,791.750 ms from the USB command to
test completion.

The addressed request SHA-256 is
`70ca21431ca9fb48c5ba024a08c53592e8318c953bb14bde4f16bc638729960d`.
[Exact ROMs, raw capture packets and signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-data-read-70ca21431ca9-scoped/README.md>)

### SPL1 reply-phase grading

Eight independent direct-SC64 boots passed all 4,640 scored visits
across `b2`–`b7` and the reciprocal rotated-opening holdouts
`11a/11b`. The 4,160 crossing visits had zero contradictions in
both the ROM's BANK enclosure and the independent refit. Moving
only the data check six RCP clocks earlier contradicts 52 of the
ROM apertures and 60 of the independent refits. The two holdouts
account for 20 of the independent exclusions.

On the same `b2/b3` images the selected ares and Mupen runtimes
fail the ROM's aperture grade on 14 and 27 visits respectively.
The corrected a740 and m742 runtimes pass `b2/b3` and both
holdouts with zero exclusions. The archived b2 ROM bracket at
physical visit 14 permits three extra CPU clocks. Some of the
named older native counterexamples resolve
only after the narrower independent refit. The ROM retains both
costs for those visits.

The unchanged SPP1 `a6` control passed all 576 visits and the
parameter-zero #1457 compact dispatch reported MATCH.

The scope addresses
`d062e25c15fe337c78ea9c8c0215683231a77714d21a2c45d231d61a75923188`.
[Exact ROMs, captures, native pins and negative check](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-load-reply-phase-grade-d062e25c15fe-scoped/README.md>)

## CHR1 cached CPU read at a horizontal opportunity

[Fixture and selectors](../memory-map.md#cached-cpu-read-at-one-horizontal-opportunity)

All 2,320 visits passed on four independent direct-SC64 NTSC Expansion
Pak boots with reciprocal visit order. The largest refresh pause through
restoration was 23,139 Count. Each target had 416 crossing visits with
half of them in each restoration setting. All 44 I-cache line tags
matched at both checks, and the raw SP_STATUS and MI_VERSION witnesses
were `0x00000001` and `0x02020102` in all four boots.

The quiet column gives CPU clocks over the 146-clock ALU body for
DPC phase groups 0/3, 1/4 and 2/5. The excess column subtracts each
phase-matched quiet body. The two slot columns give the first and last
RCP slots from the opening that enclose an affected observation.
Closed apertures are wholly within one slot, while the possible set
includes intervals that span a slot boundary.

| Arm | Quiet cost by phase group | Observed extra CPU clocks | First–last possible affected slot | First–last closed affected slot |
| --- | --- | --- | --- | --- |
| ALU | 0 / 0 / 0 | 0 | — | — |
| IMEM | 27 / 27 / 28 | 0–4 | 25–36 | 26–36 |
| DMEM | 27 / 27 / 28 | 0–5 | 26–36 | 26–36 |
| SP_STATUS | 21 / 21 / 22 | 0–5 | 25–33 | 26–32 |
| MI_VERSION | 10 / 11 / 11 | 0 | — | — |

Nonzero excess repeated with a common closed interval at slot 27
for IMEM, at slots 26, 34 and 35 for DMEM, and between slots 27
and 31 for SP_STATUS. At requested age 43 with restoration paused,
SP_STATUS and MI_VERSION share slot 28 in both orders of the first
pair. Their common interval is `[−1611/1172, −406/491]` CPU clocks
from the nominal LW slot. SP_STATUS added 5 and 3 clocks and
MI_VERSION added zero in both visits. The exact size still varies
inside the overlapping bracket.

The excess appears in all three SP targets with restoration enabled
and paused. MI_VERSION and the fully cached ALU arm have zero excess
at every sampled opening. The SP timing therefore persists with
opcode supply entirely cached and includes the SP register path.
The exact interface stage and pin state remain unresolved.
The original ROM scored the exact quiet costs,
the zero-excess ALU body, and the cache, data and phase guards.
Its active read contrasts were diagnostic.

SPL1 `0xb4` passed all 580 holdout visits. The unchanged parameter-zero
#1457 dispatch reported MATCH in 15,775.983 ms from USB command to test
completion.

The addressed request SHA-256 is
`def675f59f7bc2b9cec6a4fe79ba1df1c0d0f3ac815bde8a58d1fd8b24346858`.
[Exact ROMs, raw packets, and per-visit apertures](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-cached-horizontal-read-def675f59f7b-scoped/README.md>)

### Shifted phase and demand-slot qualification

All 3,480 visits passed on six independent direct-SC64 NTSC Expansion
Pak boots, including both orders at the second demand PC. The ROM
resolved 2,819 of 3,120 crossings to one cost, including 61 positive
stalls. Another 195 crossings had nonconsecutive possible costs.
The independent fractional BANK fit resolved 2,895 crossings and
excluded none. IMEM and DMEM each had 85 delayed crossings and
SP_STATUS had 107. All three delays appeared in both restoration
settings. MI_VERSION and the ALU had zero excess at every crossing.

The original `b8` and `bb` schedules scored MATCH with the new ROM,
as did the SPL1 `b4` holdout and the compact #1457 row. The compact
dispatch took 15,776.186 ms. Replaying the archived emulator `b8`
packets through the new ROM's aperture rule identifies 16 ares and
17 Mupen exclusions. The fractional refit identifies 20 and 29,
respectively. The result qualifies the timings for this stopped-video
sampler at the two demand PCs.

The addressed request SHA-256 is
`942ba0080b15aa2cacf8171ae04023375a48e1e2fc8b6647a108d9de70a5954f`.
[ROMs, raw packets, and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-cached-horizontal-grade-942ba0080b15-scoped/README.md>)

## CWH1 six-slot cartridge copy

[Fixture and selectors](../memory-map.md#six-slot-cartridge-copy-at-a-horizontal-opportunity)

The reciprocal quiet captures measured 180, 393, 183 and 399 CPU
clocks per trip for ALU, cartridge-LW, DMEM-SW and copy. All three
lengths agreed. Six trips from cartridge addresses `0x1032a000`,
`0x1032a1d4` and `0x1032a1f4` had the same quiet costs. The last
case crossed the page at `0x1032a200` on the fourth load.

The twelve reciprocal sweep captures returned MATCH for 6,816
visits on direct-SC64 NTSC hardware. Eight active or quiet captures
used the final ROM, and six used the earlier, wider scorer.
Applying the final gate to all 5,664 measured crossings yields
2,544 single-cost and 617 ambiguous ROM scores. The other 2,503
retain diagnostic timings. The fractional BANK fit excludes zero
observations within the final supported windows.

Both read-bearing arms showed +3 clocks around relative slot 150,
ahead of the ordinary successor-fetch windows at slot 162. The
reciprocal mid-trip controls also saw +3 at relative slots 130–131,
earlier in the cartridge interval. The DMEM-SW arm saw 23 diagnostic
six-clock delays around its posted-store handoff, and the copy arm
showed three-clock delays around the transition to the next LW.
The raw phase records distinguish these timings from the quiet
399-clock slope. The cartridge request and return edges themselves
remain unresolved by this sampler.

The final SAC1 holdout passed all 312 visits. Compact #1457 reported
MATCH in 15,793.398 ms. The archive retains the wider-model
counterexamples, exact ROMs and projections.

The addressed request SHA-256 is
`e98d8de9cbc901d361ef13846d8662da927c76275f5dd429e0d9b4f355aa3f5b`.
[Console receipts and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-cart-copy-horizontal-e98d8de9cbc9-scoped/README.md>)

### CWH1 cartridge and delay-slot handoff

The focused direct-SC64 scopes retain the guarded DPC Count opening,
its half-cycle, and the independent closed BANK projection. All
final selectors use the cartridge source at `0x1032a400` with PI tuple
`40/12/07/03`. Each reciprocal pair covers both refresh-restore modes
with six-trip visits and 96 phase-matched quiet controls per boot.

Version 6 stopped before the seventh e6 visit when its nominal
1083-clock age had no phase-2 opening in the forecast. Replaying
its BANK evidence gives 252 eligible lines at age 1084. Version 7
uses that adjacent age if needed and preserves the fixed Count
phase and the measured slot rule. The failing ROM and packet
remain in the archive.

The eight v7 selectors passed all 4,544 visits on independent cold
boots. Of 3,776 active crossings, 1,858 had a supported ROM score,
including 390 brackets with multiple admissible costs. The other
1,918 remained diagnostic. The independent fit found no contradictions
in 1,890 supported crossings. The phase fallback was used on 178 visits.

Both original cart arms show three extra CPU clocks at resolved
slots 131, 142, 143 and 150 in the separate return cut. Slots 120–130
are quiet. The adjacent copy shows three at −5 through 0, and the
cartridge-only arm shows three at −1 and 0 with quiet at −2 and 1.
The ALU gap changes the quiet copy slope from 399 to 426 clocks per
trip and reproduces the DMEM-SW six-clock windows at −2 and 2.
SFI1 independently shows two six-clock windows four slots apart,
at −1 and 3 in its own store-turn coordinate.

The archived discovery and held-out captures contain 5,664 physical
crossings with zero exclusions in the supported windows. Replaying
the exact native packets yields 18 ares and 22 Mupen exclusions on
the conservative guest brackets, and 22 and 27 on the fractional fits.
The archive preserves the original v3 d9 failure and the separate
PI-return diagnostics from the gap variant.

The negative ROMs detected 39 handoff visits and eight return visits.
Replacing the transfer cost with zero in the final-packet replay
excludes 39 cartridge-LW, 132 DMEM-SW and 101 copy visits on the ROM
brackets.

The final ROM also passed the 568-visit CWH1 de holdout and the
270-visit SFI1 64 holdout. Compact #1457 reported MATCH in
15,793.342 ms.

The addressed request SHA-256 is
`28ff1bed811de44e33f417eb23c4345b24cdd3231062fa02442ea3cf0dd118f5`.
[Console receipts and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-cart-copy-handoff-grade-28ff1bed811d-scoped/README.md>)


### CPD1 halted-IMEM cartridge copy

Original TAS-Mini boots for #1457 selectors `150` and `151`
each returned MATCH for all 1,824 visits. The guarded DPC
reference measured all six opening residues, with 258 scored
visits per residue per boot. The opening bracket placed
these visits 128–165 Count after the prior rising BANK.

Each boot graded 1,548 exact durations, 72 first-to-repeat
comparisons and 72 short-to-long increments. The timing
grade includes the worker terminal and the separate cached
return and drain stamps. The 252 later BANK-age visits and
24 64-word holdouts per boot retain their data and phase
checks and raw timing. Their crossing durations are
observational.

Replaying the ROM scorer rejected an extra three clocks per
word on all 324 scored copies per order and on all 72
repeat-only mutations. The 72 independent increments also
rejected the same per-word error after startup cancels.
Shifting time from the copy into drain with a constant
final Count failed in all 324 copies per order. The real
quiet terminal-to-drain interval was six Count. The
original CWH1 `d4` holdout passed all 240 visits. Compact
#1457 reported MATCH in 15,803.150 ms.

The addressed request SHA-256 is
`e776e829d264270da9b4bf5ec3a715135a1d5e3d5a2fb16c4fa9ccc6146ddfe7`.
[ROMs, console receipts and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-cart-to-sp-pipeline-e776e829d264-scoped/README.md>)

### CWH1 dense cartridge launch and return

[Fixture and selectors](../memory-map.md#dense-cartridge-launch-and-return-cuts)

Four v8 scout boots and four v9 scored boots each completed all
568 visits. The final v9 ROM graded 1,229 of 1,888 crossings, including
745 cartridge-LW and copy observations. The independent BANK fit
admitted 1,255 scores, including 768 cartridge observations, with
zero contradictions. Every active observation reproduced its signed
cost in the internal Count taps. The matched physical cartridge
source was `0x1032a400` for the scouts and `0x1032a600` for the
scored ROM, both aligned to the same page offset.

Singletons in the one-ALU copy resolve slot 21 and slot 164 at +6
CPU clocks, and 152, 162 and 171 at +3. Slot 162 also costs +3 in the
cartridge-only arm. Moving the LW back by one more ALU shifts the
return aperture by 20 slots. Both two-ALU arms then add +3 at 171,
182, 183 and 190, with no +6 event in either measured PI cut. The
quiet slopes of 453 and 456 clocks per trip account for the full
added instruction fetch in cartridge-LW and copy respectively.

Replaying the scored return rule on the earlier exact Mupen
`d4a4b3e9` packets excludes 10 copy visits on the guest brackets and
11 on the independent fit. The emulator packets retain the PI taps
and source witnesses without a qualifying SC64 identity. The
archive includes those packets and the original v7 reciprocal
controls.

Fresh `e8/e9` controls on v9 passed all 1,136 visits. Compact
#1457 reported MATCH in 15,794.187 ms.

The addressed request SHA-256 is
`ac30535cc47aa6331fea47c11d988e654b90a4ee0b6122078d5237b4bbdd57bb`.
[Console receipts and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-cart-gap-return-ac30535cc47a-scoped/README.md>)

## SMT1 posted SP write-to-read turnaround

[Fixture and selectors](../memory-map.md#posted-sp-stores-followed-by-reads-at-one-horizontal-opportunity)

The first late reverse capture placed the post-group Count tap at
slot 22. At requested age 720, phase 4, with restoration paused,
the ALU tap arrived one Count late while terminal Count and the
outer triplets retained their expected duration. The fitted edge
was 718.5–720.5 CPU clocks after opening. Moving the tap to slot 24
kept its instruction fetch clear of the sweep. The fixed ROM passed
the overlapping edge aperture at that opening, preserving the
465-Count terminal and 1,234-clock outer duration. The first ROM,
failing packet and previous passing windows are retained.

The revised scope passed all 5,760 visits on ten independent
direct-SC64 NTSC Expansion Pak boots. The longest pause through
restoration was 23,310 Count. The edge-free store, read and combined
arms added exactly 18, 54 and 72 CPU clocks. Each arm had 0 or 3
extra clocks across the edge above its matching quiet cost.

| Comparison in a common closed RCP slot | −6 clocks | −3 clocks | 0 clocks | +3 clocks | +6 clocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Four arms at equal openings | 0 | 4 | 61 | 0 | 1 |
| Four arms translated after the first store | 1 | 3 | 20 | 6 | 0 |
| Mixed arm shifted by 18, minus read-only | 0 | 6 | 151 | 2 | 0 |
| Four arms translated after the store pair | 0 | 0 | 33 | 0 | 0 |
| Four arms translated after the first read | 0 | 0 | 37 | 0 | 0 |
| Mixed arm shifted by 54, minus store-only | 0 | 10 | 113 | 8 | 0 |
| Four arms translated after both pairs | 0 | 0 | 25 | 0 | 0 |

In the earliest repeated difference after the 18-clock translation,
the read-only arm requested age 423 and added three clocks, while
the mixed arm requested 441 and added zero. Both captures used
phase 1 with restoration paused. The translated four-visit
intersection is `[289789/686, 93361/221]` CPU clocks from opening.
The forward intervals fit slot 281, while the reverse intervals
include a boundary. The candidate remains diagnostic. The two
read comparisons with overlapping closed slots across both orders
have zero difference under this translation.

At equal requested age 541, the store-only arm added three clocks
and the mixed arm added zero in both orders. The four BANK brackets
share slot 360 and intersect at `[1081/2, 434375/803]` CPU clocks.
This comparison uses the actual equal edge age, before adjusting
for the different instruction history. The full set of translated
comparisons shows how much of that difference follows elapsed
quiet service. Exact request and return stages remain unresolved.

The addressed request SHA-256 is
`424d8ad0322f75f0ff8998af84dcc5ac95748b7fef50462330752526ef1f929f`.
[Exact ROMs and per-visit signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-mixed-turn-424d8ad0322f-scoped/README.md>)

### Closed-slot score and shifted LW pair

The original console packets provide 4,590 single-cost and 690
ambiguous crossings in the fractional BANK fit, with zero exclusions.
The earlier ares and Mupen packets fit all 1,584 crossings per engine.

All 3,456 visits passed on six new direct-SC64 NTSC Expansion Pak
boots with the read pair moved to slots 16 and 17. The ROM resolved
2,583 of 3,168 crossings to one cost, including 202 exact three-clock
stalls. The independent fractional fit resolved 2,796 crossings and
excluded none. Applying the original read placement to each shifted
visit's own bracket excludes 134 crossings. Every shifted
window distinguishes the placements in both orders with refresh
restoration enabled and paused.

The original `be` and `c3` schedules passed all 1,152 visits under
the new score. Compact #1457 reported MATCH in 15,791.257 ms.
A separate `cd` scoring mutation substituted quiet time and its
matching interior tap at the scorer input. It retained all 576 raw
visits and reported the aperture failure on exactly the 31 crossings
whose guest brackets required three extra clocks.

The addressed request SHA-256 is
`56d8e51dbc0339a336a4fb9bc8a39f7fa46a9702af6c948ed9d135fd555a6c90`.
[Exact ROMs, raw packets, model comparison and mutation](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-mixed-grade-56d8e51dbc03-scoped/README.md>)

### SMT1 short store-to-load separation

[Fixture and selectors](../memory-map.md#single-store-and-load-at-short-separation)

All 6,912 visits passed on twelve direct-SC64 cold boots. The single
SW and LW added 9 and 27 CPU clocks in the quiet controls. Their
combined quiet cost was 36 clocks at every measured phase and both
RI settings. The single-operation crossings measured 0 or 3 clocks
of excess.

| Intervening ALUs | Combined crossings at +0 | +3 | +6 |
| ---: | ---: | ---: | ---: |
| 0 | 431 | 86 | 11 |
| 1 | 463 | 65 | 0 |
| 2 | 447 | 81 | 0 |

The earliest recurring translated difference with overlapping BANK
intervals is at programmed age 418, phase 2, with refresh paused.
Both orders measure excess `[0, 0, 0, 3]` for the translated
ordinary, SW, translated LW and mixed arms. The common edge
enclosure is 417.3170–417.3298 CPU clocks from opening.
At programmed age 421, phase 5, with refresh paused, both orders
measure `[0, 3, 0, 6]` over a common 419.9090–420.3493-clock
enclosure. At age 428, phase 0, the same paused comparison
measures `[0, 0, 3, 0]` in both orders.

The individual apertures in these comparisons leave the slot
assignment open. All 47 translated quartet comparisons whose
individual brackets agreed on a common slot had zero residual.
The mixture can show two slots of extra time while the single
treatments show at most one. The interval through the post-operation
tap leaves the internal store, read and successor response times
unresolved. The taken-redirect comparison remains open.

The original `be` holdout passed all 576 visits on the new build.
Parameter-zero #1457 reported MATCH in 15,793.842 ms.

The request SHA-256 is
`c76b3bfa7c4d1b7b82472971f1b54954529a50ae5319b18542e93bcc498edc6d`.
[Exact selector ROMs, raw captures and signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-tight-read-aperture-c76b3bfa7c4d-scoped/README.md>)

### SMT1 taken redirect and straight-turn grade

[Fixture and selectors](../memory-map.md#branch-delay-store-and-target-load)

The eighteen straight IMEM panels passed 10,368 visits on direct
SC64. The new turn grade resolved 7,255 crossings, including
1,105 whose admitted slots reached below zero and three whose
brackets required six CPU clocks. The independent BANK refit
excluded zero observations across the full sweep, including the
earlier ungraded shoulder. Every panel retains both RI settings.

The six fixed-PC control panels passed 3,456 additional visits.
The table counts combined-arm crossings after subtracting each
route's own quiet cost.

| Path | +0 clocks | +3 clocks | +6 clocks |
| --- | ---: | ---: | ---: |
| Straight, IMEM LW | 233 | 31 | 0 |
| Taken, IMEM LW | 215 | 42 | 7 |
| Straight, DMEM LW | 237 | 27 | 0 |
| Taken, DMEM LW | 220 | 35 | 9 |

At programmed age 430, with refresh enabled, both taken orders
in both banks add six clocks over quiet. Their BANK intervals
share 429.069–429.951 clocks from opening. The DMEM straight
and taken treatments give +3 and +6 in both orders there, with
a common enclosure of 429.061–429.536 clocks. Individual
brackets span a slot boundary, so the exact-slot claim remains
diagnostic. Translating the straight IMEM curve by the quiet
branch difference still excludes 34 redirect observations on
their fitted intervals.

The original `be` holdout passed all 576 visits. The parameter-zero
#1457 control reported MATCH in 15,780.077 ms.

On the exact graded `ee/ef` ROMs, pinned ares a667 passed all
non-aperture guards and failed the turn score at 23/18 visits.
Pinned Mupen m667 completed the same visits and failed the turn score
at 19/18. The independent decoder reproduced the guest's verdicts.
The executable, component manifest, ROM and packet hashes are
retained with the native runs.

The addressed request SHA-256 is
`1ad31e740d02abb4d79de5893e02372dda8f3531d36a74424a96010ba24a3ed0`.
[Exact ROMs, physical and native receipts](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-redirect-turn-grade-1ad31e740d02-scoped/README.md>)

### SMT1 immediate load XOR

[Fixture and selectors](../memory-map.md#immediate-sp-load-xor)

All 6,912 visits passed on twelve direct-SC64 cold boots. The
independent turn grade resolved 3,211 crossings. The independent
BANK refit had zero exclusions. The adjacent mixed arm adds
three quiet CPU clocks with the dependent XOR. LW alone and the
one-ALU-gap pair keep equal quiet times with both XORs.

| Left of the LW | Independent visits with +6 clocks | Dependent visits with +6 clocks |
| --- | ---: | ---: |
| No store, both layouts | 0 | 25 |
| Adjacent SW | 14 | 0 |
| SW with an intervening ALU | 0 | 10 |

The first resolved change reproduced in both adjacent orders is
slot 20. The independent curve requires +6 against the same
edge, and dependent visits `106:455` and `107:144` measure +3.
At the second turn, the dependent arm has +3 at slot 47 in both
orders. The resolved `10b:121` visit at proposed double slot 48
measures zero. Later resolved activity moves from slots 64–65
to 66. Slot 54 measures +3 and slot 55 measures zero in their
resolved dependent visits. This leaves a later phase shift and
a changed double-stall shape. The earliest gapped +6 brackets
span slots −1 through 1. The dependent edge remains observational.

The original `ee` and parameter-zero #1457 controls passed.
The compact result returned MATCH in 15,794.339 ms.
The scope addresses
`73f15e5c2040b63def3faaab942e7b780e2b7eee979ed51d3c7d7ebe49e994e3`.
[Exact ROMs, reciprocal comparisons and raw captures](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-load-consumer-strobe-73f15e5c2040-scoped/README.md>)

### SMT1 dependent XOR slot grade

[Fixture and selectors](../memory-map.md#immediate-sp-load-xor)

Two v7 console campaigns establish 85 cells at a fixed SW/LW gap,
arm, realized DPC Count phase, refresh setting, and normalized BANK
slot. Each cell has a singleton physical reference in both campaigns
and both reciprocal directions represented. The conservative guest
bracket resolves 48 and 51 crossings in the two campaigns with all
expected costs matching.

All 6,912 visits passed across twelve version-8 direct-SC64 cold
boots. The ROM graded 28 dependent crossings, including
22 at zero, 5 at +3 and 1 at +6 CPU clocks.
Of those, 19 used paused refresh and 9
used automatic refresh. The fixed adjacent pair confirms +3 in slot
47 at phase 1 and slot 66 at phase 0 with refresh paused. The gapped
LW-only arm confirms +6 in slot 1 at phase 0 with refresh enabled and
phase 1 with refresh paused. The bracket must give a unique calibrated
cost for every possible slot. Other apertures retain their measurements
and ungraded dependent timing. Both the original `ee` and the compact
parameter-zero controls passed.

The narrower phase-specific guest grade resolves one ares crossing
and zero Mupen crossings in the archived Phase 678 diagnostic packets,
with zero misses among those graded. The earlier
pooled-phase discrepancies remain diagnostic.

[Exact ROMs, receipts, decoder and calibration](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-xor-slot-grade-b4fd58b243c6-scoped/README.md>)
address handoff `b4fd58b243c6a779119d14b8ae7ac77af60d884edac998a2da736a2eb6088c9b`.

### SMT1 focused SP load consumer turns

[Fixture and selectors](../memory-map.md#focused-sp-load-consumer-turns)

The four v10 direct-SC64 cold boots passed all 896 focused visits. The
exact BANK certificate graded 3 dependent visits at slot 20
and 4 at slot 48. The original `106`, `10a`, and compact
parameter-zero #1457 controls passed.

At slot 20 with phase 5 and automatic refresh, the immediate dependent
XOR adds +6 CPU clocks after its quiet baseline. The delayed dependent
and both independent XORs add +3. At slot 48 in phase 0 with refresh
paused the original adjacent mixed immediate dependent arm adds zero.
The final ares `112` ROM measures +6 in that cell and returns a timing
failure. Its coarse BANK bracket spans slots 47–48. The exact witness
constraint excludes slot 47 without using the measured timing.

[Exact ROMs, reciprocal boots and native packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-xor-double-turn-f800a0c7e36f-scoped/README.md>)
address handoff `f800a0c7e36f18c7fcd84ca4641810a718cd57f0aa29b71bb4c7c819dfe20827`.

### SMT1 SP load destination and consumer source ports

[Fixture and selectors](../memory-map.md#sp-load-destination-and-consumer-source-ports)

Four reciprocal scout boots resolved 80 phase-5 cells over slots
18–21, both refresh settings, and ten encodings. All 1,840 visits
passed on four scored direct-SC64 boots. The ROM scored 503
crossings with exact BANK certificates and retained 857 ungraded
crossings. The original `106` and focused `112` scopes and compact
parameter-zero #1457 passed.

Both XOR source ports and both register names show the same dependency
contrast. At slot 18 the RAW arm adds +3 CPU clocks and the independent
arm adds zero. At slot 20 the RAW arm adds +6 against +3 for the
independent arm. Every treatment adds +3 at slot 19 and zero at slot 21.
The ADDU pair agrees with the XORs. Enabled and paused refresh agree at
the same certified cells. The final pinned ares packets miss
16 of 66 graded visits.

[Exact ROMs, reciprocal boots, calibration, and emulator packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-consumer-operands-e4bfbd1c1859-scoped/README.md>)
address handoff `e4bfbd1c1859b18b6a598facb647284322c60b4dec191fc113fa5ac195e1180a`.

### SMT1 redirected SP load consumers

[Fixture and selectors](../memory-map.md#redirected-sp-load-consumers)

All 2,304 new visits passed across four scored direct-SC64 boots.
The 109 reciprocal reference cells produced 161 exact grades.
The original `100`, `10a`, and compact parameter-zero #1457 passed.

At age 430, phase 2, enabled refresh, and certified slot 26, the
store/load's dependent-minus-independent excess is zero for straight
and −3 CPU clocks for taken with either data bank. The −3 offsets
the extra +3 quiet clocks of the taken dependent XOR. The
no-store arms certified in the same slot at ages 430–431 give +3 for
straight and zero for taken. At phase 0 with refresh paused, the
quiet-translated slot 46 shows −6 for all
four route and bank combinations with the store present.

[Exact ROMs, controlled contrasts, and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-imem-consumer-redirect-660eeab2a0db-scoped/README.md>)
address handoff `660eeab2a0db32f502aa0713db247a425749436dfd7f21f9186a80fdfcb038c6`.

### SGR1 SP refresh guard readback

[Fixture and selectors](../memory-map.md#sp-refresh-guard-readback)

The two independent direct-SC64 boots passed all 96 visits of
#1457 selectors `118/119`. The two paused reads returned
`0x007d3634` in every phase. Automatic sham reads returned
`0x007f3634`. The write bracket measured 3…4 Count with the
next instruction line hot and 29…33 with it invalidated.
The scoped original `116/117` and compact parameter-zero #1457 passed.

[Exact ROMs, guard brackets, and native comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/smt-refresh-guard-readback-37f081464a9e-scoped/README.md>)
address handoff `37f081464a9e1b60aa6eb7cdd698dca6a769ae3edbc45506416bc3f931cce6f3`.

#### SGR1 phase-matched readback timing

Four reciprocal scouts agreed on the exact hot table.
The two scored boots passed 240 visits and 192 exact grades.
The phase-matched paused excess is 3–4 CPU clocks at zero gap,
1–2 at one Count, and zero at gaps two through four.
Zero-gap RI_SELECT and VI_WIDTH reproduce the RI_REFRESH
timing contrast. The cold first-read phase remains observational.

The same ROM passed the original `116/117` holdouts and compact
#1457. The exact native packets retain correct register values and
fail the hot ordering grade.

[Exact ROMs, signed comparisons, and packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sgr-readback-ordering-grades-0a3c01f9a2a2-scoped/README.md>)
address handoff `0a3c01f9a2a251031ba9b5bd5264e802d0a04e1bdc5e63930f9de79da5a1ea08`.

## SML1 sustained SP instruction and data trains

[#1457 selectors 0x120–0x123](../memory-map.md#sustained-sp-instruction-and-data-trains)
use a no-display 525/3093 waveform and a separately bracketed
launch. Count triplets confirm the guarded DPC phase. Four ROS1
markers on either side constrain each visit's epoch and rate.
Measured Count gaps label rank advances across missed BANK toggles.
The marker fit is local to each train and excludes its elapsed
duration. The enclosing quiet spans agree with 480, 534 and 552
CPU clocks per trip for fetch-only, paired LW and mixed, plus
the exact phase-specific caller and return costs.

In the timing pilot, the original mixed composition excludes 23
of 72 active visits over the two orders when every admitted
trajectory keeps the same local epoch and rate. Moving the second
SW and the LW pair reduces the exclusions to eight of 72. In the
pilot reverse order, the two 10-trip mixed visits at phase 5 have
overlapping one-opportunity brackets at slot 367 or 0 of the
368-slot trip, across the taken backedge. Each adds three CPU
clocks where its conditional set predicts zero. Independent
21-trip closes also show the mismatch.

An exploratory backedge window that admits a pause at slot 367
reduces the original mixed exclusions from 23 to six. The
remaining misses are in 64- and 256-line trains. The supported
ROM checks use the independent quiet and fetch-only/paired-load
models. The mixed timing and its competing trajectories remain
available in the packets.

All four final scopes pass 136 original-console visits per
traversal. The model admits all 256 active fetch-only and
paired-load controls with a common-clock trajectory per visit.
The ROM's conditional sets require positive excess in 121 of
those controls. The final original and shifted mixed schedules
exclude 25 and six of 72 visits respectively. A four-trip cut at
phase 3 produces +3 CPU clocks in both schedules, with the sole
opportunity bracketed at slots 13–14 of the fourth trip. Both
conditional sets admit only zero there.

The existing SPL1 selectors 0x11a and 0x11b and parameter-zero
UIF1 also pass on the relocated-selector ROM.

[Exact ROMs, per-visit conditional sets, and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-mixed-train-closure-26df05a0f282-scoped/README.md>) ·
[Timing pilot](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-mixed-train-closure-f621e831ac46-scoped/README.md>)

### SML1 first-store rotations and the branch seam

All 1,036 visits pass on eight independent direct-console boots,
including 180 exact quiet controls. The active visits record 151
three-clock stalls.

The original-placement ten-trip loop at phase 5 adds three CPU clocks
at each of two independently resolved positions around the third
backedge. Forward selector `124`, visit 11, puts the edge in slot 367.
Reverse selector `125`, visit 108, puts it in slot 0. Both measure
6,006 CPU clocks. Moving the group leaves a stall near the original
seam and produces further stalls at the moved first-store openings
near slots 19–20 and 39–40. The same translated openings can stall
on the first trip, before any loop branch. The fixed seam can stall
in the straight unrolled image, and the late control sees the
three-clock increment as the last trip enters the return.

The ordinary SMT1 sweep includes the instructions preceding the first
SW. At phase 4, the forward read-only and reverse mixed visits each
resolve slot −1. The read-only visit adds zero and the mixed visit adds
three clocks. At phase 5, the read-only and mixed arms both add three
at slot 0. The ALU-only arm also adds three there in the exact forward
visit. At phase 2, the mixed arm adds three at exact slot +14 in both
orders, where the read-only arm adds zero in an overlapping bracket.
The older SMT1 grade reports aperture faults on the diagnostic ROM
because its normal start age omits these early positions.

Transferring these short-run windows into the SML1 mixed model admits
all 288 active visits in the unchanged hardware pilot and relocated
parent, as well as all 288 active visits in the sealed native ares
and Mupen64Plus captures. The isolated-window model excluded 62
hardware visits and 34 emulator visits.
The regrade adds candidate slots −1, 0 and +14 around the first SW
and includes the first entry and the terminal shoulder. A preceding
three-clock cost changes later slot positions. The solver retains
one compatible clock throughout each candidate trajectory.
Long intervals often still admit multiple durations, so these are
host model observations. The ROM checks each rotation visit against
its own edge count and conditional timing set.

[Scoped receipts, exact ROMs, and original and native regrades](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-loop-first-store-rotation-7084f84d3c71-scoped/README.md>)

### SML1 single-store and single-load clusters

All 1,488 visits pass across 12 independent direct boots on an NTSC
Expansion Pak console. The six short scopes check 288 quiet and 528
single-opportunity visits. The six repeat scopes check another 288
quiet visits and 192 each at eight and 64 opportunities. The ROM admits
one duration in 524 active visits. The remaining 388 active visits
retain their conditional sets.

Only adjacent SW/LW produced a six-clock increment in the short
sweeps. In reverse selector `137`, visit 19 resolves slot 20 and the
ROM admits exactly six clocks. Substituting three clocks and the
corresponding closing triplet raises the aperture failure in the
scorer replay. Visit 16 admits zero or six clocks and also rejects
three. The independent-window composition excludes seven short
visits and six repeats. The coupled composition with a single affine
BANK clock admits every captured visit. Omitting carried stalls
excludes 154 of the 384 repeats. A matched console build with carry
removed rejects 26 active visits in `13c` through the aperture
verdict. Corrupting the left store guard in `138` produces one
bad-word visit and the corresponding failed result row.

The absolute Count launcher uses a warmed read-only BANK bracket to
control the short opening. The repeated trips keep the existing
guarded DPC caller. The short profiles take about one second inside
the ROM, and the repeats take 2.31–2.81 seconds. The selectors are
on demand. The existing #1457 parameter-zero control remains UIF1.

[Scoped ROM, captures, affine fits and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-short-store-cluster-c39bef15-scoped/README.md>)

## SLP1 alternating SP trips and horizontal carry

[#1457 SLP1 selectors `0x142`–`0x147`](../memory-map.md#alternating-sp-trips-across-horizontal-opportunities)
use a synthetic VR4300 program in stopped SP IMEM and guarded DMEM
operands. Each waveform passed both traversals of the sustained
matrix. It includes 1, 2, 4, 16, 64 and 256 observed horizontal
crossings in the fetch-only and both mixed arms. The shift from
H_SYNC 3,093 to 3,101 changes the relative phase at the second
crossing. Each measured trip sequence is fixed at launch.

The six original-console scopes passed all 708 visits. The short
reciprocal runs each cover 194 visits and take 1.335–1.341 seconds
inside the guest. The four 80-visit sustained runs take
0.809–0.946 seconds. The ROM grades 155 exact durations. The
scorer replay rejects 155 extra-stall substitutions, 23 omitted
stalls and both reset-per-edge substitutions at the shifted
cadence. The 553 other timing visits retain observations.

At 3,101, forward visit 79 of `0x146` and reverse visit 0
of `0x147` each require two three-clock delays. The visits
cover both guard-relative BANK parities. The original
console reports 8,950 CPU clocks for each. The model that
resets phase at the next edge predicts 8,947. Substituting
the coherent 8,947-clock closing triplet makes both
ROM result rows fail their exact 8,950-clock grade.

The recorded stock-waveform scout resolves the converse
transition. It observes an opening bracket of 1,466–1,468
half CPU clocks for its first edge and 13,383–13,385 for its
second. That visit measures 8,947 CPU clocks. Resetting the displacement
predicts 8,950. With the
carried timing, the second opportunity lies clear of the stall
aperture. The final stock captures retain their own intervals
and avoid grading competing durations.

At H_SYNC 3,101, the earlier local brackets often spanned the
exposure boundary. Moving the four enabled witnesses later
refines the independent edge brackets. At the targeted
opening phase 4, both final qualifying two-edge visits put the
first edge at 1,442–1,445 half CPU clocks. The resulting two
positive increments follow from the measured clock and the
SPA1 fetch exposure windows.

The short scope during calibration records overlapping BANK brackets at
the following long trip's pre-load cut, where both mixed arms
place the prefix timestamp at 751–752 CPU clocks. In two
overlapping post-consumer visits before the store, the independent
arm's prefix timestamp is 837–838 clocks and the dependent arm's is
843–844. Neighboring brackets also admit an earlier displacement.
The ROM retains those mixed apertures without forcing an
instruction-by-instruction attribution. The short register-only
controls retain a three-clock increment in both the enabled and
bounded refresh-paused visits.

Both pinned ares and Mupen64Plus builds pass the short and
two sustained forward profiles of the final ROM. The mixed
sustained timings vary in regions with multiple admissible event
trajectories. In the shifted 256-edge fetch-only holdout,
hardware measures 96–120 extra CPU clocks and the pinned
engines measure 9–21. Their matched first-edge brackets
overlap and their last-edge brackets are disjoint. The 384-master-tick emulator difference in the
earlier 1,007-interval boot observer remains unattributed.

[Exact ROM, console and native receipts, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-sustained-slip-d3108a0db2a9-qualified/README.md>)

## SCE1 uncached control-dependent Count returns

[#1457 selectors `0x166`–`0x16d`](../memory-map.md#uncached-control-writes-and-dependent-count-consumers)
passed both visit orders at three uncached placements and the warmed
cached alias, using the guarded SCE1 DPC opening and RI BANK bracket
on the original NTSC TAS-Mini console.

The eight cold sweeps passed 8,064 exact elapsed, held Count and
publication checks. They also checked 2,688 written epochs and graded
the early Count in 4,032 dependent-consumer visits. Internal execution
and grant placement remain observational.

At phase zero and gap one, the uncached Count and Compare controls
close in 642 clocks for both store consumers and 636 clocks for both
register consumers. The matching NOP arms close in 642/639 and
636/633 clocks. The Count epoch is clock 138 for all four consumers.
A three-clock immediate dependency reappears at gaps two and four
with either control write. One intervening slot after MFC0 makes
the forwarded and held values agree in the gap-one arms. The three
uncached placements agree across the full measured grid.

Coherent replay rejected 144 Count and 144 Compare cases charging
another three clocks at gap one, 3,456 swapped dependent elapsed
results, and 1,872 substitutions of the held value for the forwarded
Count.
Both legacy holdouts passed 1,512 visits. The compact #1457 row passed
in 15,807.095 ms from the USB command to test completion.

[Scoped ROMs, exact tuples, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/uncached-control-dependent-return-2f7058968892-scoped/README.md>)

## SIL1 uncached instruction-word replacement

[#1457 selectors `0x180/0x181`](../memory-map.md#uncached-instruction-word-replacement)
passed 720 visits across reciprocal cold boots on the original NTSC
Expansion Pak console. At distances one and two the patched ORI
executed its old immediate. At distances three through five it
executed the replacement. The backing instruction word held the
replacement after the return in every patch visit. Both immediate
directions and both placements within an 8-byte pair reproduced
the cutover at all six opening residues.

The disjoint-store and preinstalled-tag controls give the two
expected immediate values in 480 exact visits. The ROM checked
the full body and disjoint data image. The DPC reconstruction
and Count triplet independently measured 645, 644 or 643 CPU
clocks according to the opening phase. The rising BANK bracket
was 30–33 Count wide, and the opening was 416–420 Count after
its upper endpoint, with the guarded quiet RI state at closure.

On the same two ROMs, the source-pinned ares and Mupen rebuilds
each executed the replacement in all 96 early patch visits.
Both runs failed the exact guest tag check. Elapsed clocks,
memory readback and all other tags agreed with the console.
C replay independently rejects all 96 unconditional-new and
144 unconditional-old patch counterexamples. All 720 visits
reject a missing SW, a modified neighbor, an inconsistent
closure witness and an extra three clocks.

The two SOA1 return-cut holdouts passed 1,200 visits on the
same candidate. Compact Default reported MATCH for #1457 in
15,809.332 ms.

[Scoped ROMs, pinned comparisons, and C scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/uncached-store-instruction-latch-eaebbd635fde-scoped/README.md>)

## SIL2 instruction replacement during halted SP fetch

[#1457 selectors `0x182`–`0x187`](../memory-map.md#instruction-replacement-during-halted-sp-fetch)
ran on the original NTSC Expansion Pak console with SummerCart64
direct boot and four neutral controllers. The guarded DPC origin
selected each of six opening residues inside the rising RI BANK
interval.

All 6,912 visits passed exact executed-tag, memory and timing checks on
TAS-Mini. The reciprocal orders agree in both SP banks and the RDRAM
control.

At offsets +1/+2 the patched ORI still executed its old immediate.
At +3/+4 it executed the replacement. Every patched instruction
word contained the replacement after drain. The cutoff agreed
across the resolved branch and the straight path. It also agreed
with and without the older disjoint store. In RDRAM, DMEM and
IMEM the older store added 12, 3 and 9 CPU clocks respectively.
The exact address-admission and data-sampling events remain open.

The C replay rejected 1,152 unconditional replacement tags, 1,152
unconditional old tags, 576 redirect-only and 576 older-store-only
cutoff shifts. It also rejected a six-clock excess on 3,456 visits with
the ALU lead-in and a dropped older-store cost on 3,456 visits.

The original SIL1 180/181 holdouts passed 720 visits and the SFH1
#1494/0b holdout passed 576 visits. Compact #1457 passed in 15,804.812
ms.

[Scoped ROMs, raw captures, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-instruction-replacement-2b35380b2f5e-scoped/README.md>)

## SLT1 mixed SP return cuts

[#1457 selectors `0x160`–`0x165`](../memory-map.md#mixed-sp-return-cuts-and-quiet-continuations)
passed six independent cold direct NTSC Expansion Pak boots. The
guarded DPC opening fixed phase 5. Independent RI markers enclosed
the first and subject edges and the rising BANK guard identified
polarity.

The six scopes passed 1,104 visits. The ROM graded 158 exact timings
and logged 946 other timing visits. All visits checked fixture and
data integrity. At stock cadence the slot 15 quiet
continuation retained three extra CPU clocks in the stationary arms,
including the store sham. The displaced arm stayed quiet in the
enclosed window. At slot 17 the enabled dependent continuation retained
the delay. The terminal Count and quiet-suffix Count independently
checked the closing elapsed result. The competing slot 14 results
stay observational where the edge brackets overlap.

Replaying the C verdict rejected 11 stationary/displaced arm
substitutions, 9 delays moved past slot 15, and 4 omitted enabled
delays. It also rejected 158 terminal-only and 67 quiet-tail-only
Count shifts.
The reverse-order two-edge control reproduced the three-clock
single-edge prediction in the one final cell with fully enclosed
bounds. A preliminary forward-order cell also reproduced the
prediction. Other comparisons preserve overlapping or missing
evidence.

The legacy `0x148/0x149` holdouts passed 378 visits.
The compact parameter-zero #1457 result reported MATCH in
15,805.266 ms on the unselected ROM.

[Scoped ROMs, raw data, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-horizontal-mixed-return-phase-28026a6b7133-scoped/README.md>)

## SLT1 paired SP return opportunity

[#1457 selectors `0x176`–`0x17d`](../memory-map.md#paired-horizontal-opportunities-and-ram-restoration)
passed 1,008 original-console visits across eight direct cold boots.
The ROM graded 237 exact durations with the suffix and terminal Count
taps and retained 771 timing observations. Every visit verified SP data
and fixture restoration.

The stock dependent and sham arms added three CPU clocks with RAM
restoration enabled and paused. Reciprocal dependent controls measured
zero at subject brackets [1428, 1432] and [1430, 1432] before the seam,
and at [1449, 1452] and [1448, 1452] after it. The brackets use half CPU
clocks. At H_SYNC 3095 an enabled and a paused dependent visit both
added three clocks with the subject in [1433, 1437]. The first edge moved
earlier, into [3909, 3912] and [3908, 3913], and the overlapping stopped
prefixes stayed quiet. The displaced controls in the same band stayed
quiet. A translated paused sham reproduced the three-clock delay with
its single falling opportunity in [1435, 1437].

The sweep sampled six-clock outcomes between the three-clock interior
and the late quiet plateau. Separate first-edge controls and translated
single-edge visits expose why elapsed time alone leaves the attribution
of the larger delay open. Near the transitions the raw intervals retain
the original observations.

The C replay rejected an omitted stall in 23 visits, including 12 with
restoration paused. It rejected an early onset in 48, a late end in 30,
and an added delay on the interior displaced arm in 7. Each exact timing
visit rejected a wrong suffix or terminal timestamp. Each data visit
rejected both a missing prefix store and an extra subject store.

The original `0x160/0x161` holdouts passed 368 visits. Compact Default
reported MATCH for #1457 in 15,808.012 ms on the same ROM.

[Scoped ROMs, reciprocal comparisons, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-return-paired-opportunity-a88dde2731d4-scoped/README.md>)

## RBS1 BANK visibility, halted IMEM fetch and PI publication

#1457 RBS1 passed 512 visits per independent NTSC Expansion Pak
direct-SC64 boot. The archived runs use selectors `0x12c` and `0x12d`.
The integrated selectors are `0x134` and `0x135`. The scope ran
after ordinary boot with no Reset and automatic refresh enabled.
It took 2.303 and 2.302 seconds inside the guest. The unchanged
SPA1 `0x7c` holdout passed both waveform groups on the same base
ROM.

At the first opening phase, the independently fitted horizontal
edge falls about 421–423 CPU clocks after opening. With the
shorter 315-Count PI launch lead, the final PI word is still old
in a read bracketed by CPU clocks 575 and 624. With the longer
450-Count lead it is already new in the 379–420 bracket,
before the fitted edge. Both physical orders retain the same
three-clock fetch penalty in each of those PI placements and
in the parked control. At the 414-Count lead in that same
phase, active PI suppresses the three-clock penalty and the
matched BANK visitor reports the old side in 16 Count. The
parked BANK visitor sees the new side in 15 Count. The
no-edge controls also contain live-minus-parked fetch increases
of three clocks and BANK read increases of one or two Count.

At the 395-Count lead in the first phase, both boots have
identical PI offer brackets of −785…−783 CPU clocks across
crossing and no-edge visits. The same RAM load opens at +439
clocks from entry. It returns the new word at +564 or +566
with the edge in range and the old word at +488 when the edge
is outside the measured interval. These are data-visibility
observations across different return apertures. The later
crossing return could sample a publication shared by both
visits. The exact PI write slot, internal BANK latch and RI
memory grant remain unresolved.

The final PI drain records raw opening and closing status
and the terminal IRQ before the payload and ACK checks. All
512 active PI visits across both boots saw completed status on
the first post-guard read and preserved every word and guard.
The earlier reverse scout packets recorded the same PI
cohort's drain cutoff and are retained with the observer
layout and recovery changes.

The addressed request SHA-256 is
`1acde2b5e4ea157993c89b1087f2f00a19343d221489eb5486b17ffeb1f2a15d`.
[Fixture](../memory-map.md#independent-bank-sp-fetch-and-pi-publication-cuts) ·
[ROMs, raw observations and held-out fits](</Volumes/TAS-Mini External/Accu64Validation/runs/ri-bank-versus-local-service-1acde2b5e4ea-scoped/README.md>)

### RBS1 live fetch and BANK grades

The revised `0x134` and `0x135` passed all 512 visits per order
on independent NTSC Expansion Pak direct-SC64 boots. The SPA1
`0x7c` holdout passed 144 visits. The legacy parameter-zero #1457
dispatch returned MATCH. The fitted RBS1 reference and core case
remain on demand, outside the 200 ms Default budget.

Each order has 32 live fetch visits. In phase 1, the matched
no-edge lead 530 adds exactly three CPU clocks and crossing
lead 414 loses the parked three-clock stall. The other 30 live
fetch visits enforce the discrete set of zero or three clocks.
The phase-1 BANK tap at crossing lead 414 opens at +425 CPU
clocks, reads the old side in 16 Count with PI live, and reads
the new side in 15 Count with PI parked. The grade allows the
live read's 15- or 16-Count aperture. The other 223 live BANK
and RAM timing apertures remain diagnostic. The 395-Count RAM
marker still records its separate publication observation.

At the neighboring leads, the phase-1 no-edge delay disappears
when the measured offer moves earlier than the three-clock
plateau. Phase 4 admits different fetch responses even with the
same projected offer. Both a755 and m755 failed both candidate
selectors. The guest distinguishes an incorrect sampled BANK
bit from a fetch or aperture timing error. Isolated scorer replays
reject a missing plateau stall, retention of the parked crossing
stall, a partial service step, the parked BANK value substituted
in the live case, and an overlong live BANK read.

[Receipts, neighboring scouts, native packets and scorer replays](</Volumes/TAS-Mini External/Accu64Validation/runs/ri-pi-live-fetch-grade-ca585d4b1db8-scoped/README.md>)

## SIP1 SP instruction and data memory turnaround

The eight #1457 selectors `12c–133` passed 3,424 visits on independent
NTSC Expansion Pak direct boots. This includes 960 quiet visits.
The `128/129` straight and one-taken-branch holdouts passed 272
visits. Parameter-zero UIF1 and the unselected ROM's compact #1457 row
reported MATCH. SIP1 uses the guarded DPC origin and the opening Count
triplet for CPU/RCP phase. The four BANK witnesses place the active
opportunity. The compact row uses its active VI scanline
reference.

The adjacent DMEM SW/LW arm adds three CPU clocks at ROM-certified
slot −1 in phases 1 and 4. Both execution images use the same grade.
The exact witness fit distinguishes rounding artifacts from genuine
slot straddles. The archived native row-87 regrade certifies and
excludes the original a755 zero-excess observations in both images.
The final a755 replay fails a certified /12e visit and its /12c
interval still permits slot 0. The updated receipt records the
per-mode original-console certificates and both native outcomes.
The updated paused IMEM cuts admit adjacent slots. An earlier
paused IMEM packet resolves −1 and records the same three clocks.

At exact slot 0 and phase 2, enabled SW-only adds 6 CPU clocks to DMEM
and 3 to IMEM after subtracting each quiet arm. Adding the adjacent LW
reverses the ordering. The corresponding excesses are 3 and 6. Both
instruction placements give the same values. With restoration paused,
moving only the LW one instruction later returns the mixed arm to the
SW-only ordering. At +14 with restoration enabled, the mixed arm adds
0 and 3 for the two targets, again in both instruction placements.
There are 551 strict execution-bank contrasts with equal
excess in 551. These contrasts hold data bank, treatment,
rotation, phase and realized BANK interval fixed.

The incoming −1 case has more than one contribution. The enabled
DMEM-to-DMEM SW adds 3 at phase 1, with 0 for the matched ALU sham. The
prior ordinary paired-store control also put +3 in the mixed arm at −1
and +14 while its read-only control read 0. Its ordinary phase-5 fetch
adds 3 in both shams and the mixed arm. Together the comparisons support
a target-dependent wait and an interaction with the adjacent read. The
same target and spacing give the same excess in both execution banks.
The internal source of the target-dependent wait remains unresolved.

The long regrade projects the added windows from the decoded SW
schedule and uses ordinary fetch slots on the actual return path. It
keeps one BANK clock through each trajectory. Each set below contains
144 original active mixed visits from the unchanged packets.

| Capture | Legacy excluded | Slot 0 and +14 excluded | −1, 0 and +14 excluded | −1, 0 and +14 unique |
| --- | ---: | ---: | ---: | ---: |
| hardware pilot | 31 | 13 | 0 | 62 |
| hardware relocated | 31 | 17 | 0 | 56 |
| ares | 14 | 13 | 0 | 50 |
| Mupen64Plus | 20 | 15 | 0 | 50 |

The prediction sets are diagnostic. SIP1 grades the quiet duration and
closing splits, the sham curves, and the checked store costs in the
qualified phase. A BANK interval spanning slots admits the union of
their costs.

[Scoped receipts, raw timings and model results](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-incoming-port-turnaround-cc44919b2a04-scoped/README.md>)

### UIF1 crossing launcher layout control

The original SIP1 addition preserves the UIF1 ROM verdict but moves
ten crossing openings outside the decoder's existing 256-Count limit.
The exact-main control and the timed body durations identify the delay
before the first opening stamp. The repair warms its entire launcher
before the line anchor and uses the fresh BANK bracket for either
refresh arm. Restoration takes the live BANK bit alongside the saved
configuration. The final ordinary and +160-byte relocated variants
both pass the decoder and the in-ROM limit on every crossing arm.

[Exact ROMs and matched UIF1 packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-incoming-port-turnaround-cc44919b2a04-scoped/README.md#uif1-crossing-layout-control>)

### MFD1 MI writes and instruction demand

[#2504 selectors `11` and `12`](../memory-map.md#mi-writes-and-instruction-demand)
each check 1,488 visits. Reciprocal NTSC Expansion Pak direct boots
agree on every release-to-close clock. MASK-minus-ALU clocks across the
three Count residues repeat in phases 3–5.

| Issuer and adjacent LW | First cut | Restore cut |
| --- | --- | --- |
| DMEM, immediate SP scratch | +3, +3, +3 | +3, +3, +3 |
| DMEM, unused MI_VERSION | +3, +3, +3 | +3, +3, +3 |
| DMEM, unused SP scratch or immediate MI_VERSION | 0, 0, 0 | 0, 0, 0 |
| Warm cached, immediate SP scratch | +1, 0, 0 | 0, 0, 0 |
| Warm cached, unused SP scratch | +1, 0, 0 | +1, 0, 0 |
| Warm cached, immediate MI_VERSION | +2, 0, 0 | +3, 0, 0 |
| Warm cached, unused MI_VERSION | +2, 0, 0 | +2, 0, 0 |
| Uncached RDRAM, either target and either consumer | 0, 0, 0 | 0, 0, 0 |

Every no-LW visit and every one- or two-instruction gap has zero
MASK-minus-ALU clocks. At the one-instruction gap with an unused
MI_VERSION load, warmed cached code takes 182, 184 and 183 clocks.
Invalidating the successor's line raises these to 226, 226 and 225.
Invalidating the LW's line gives 227, 226 and 225. Both exhibit the
same refill timing with the write and the ALU sham. The SP scratch
and no-LW controls also separate line placement. Index Load Tag
observes the selected line before launch and after close.

The ROM checks the absolute ALU clocks and signed write excess
against the same fixed slots. Each full order rejects erasing 38
measured write excesses, moving the adjacent penalty across a gap
in 76 arms, copying 24 DMEM penalties to uncached RDRAM, omitting
48 refills, and interchanging 16 distinct placement clocks. The
guarded phase and architectural checks also verify the unused
load word and the unchanged MI_MASK state.

The 12-visit selector `13` matches its full-sweep counterparts.
The unselected #2504 Default row passed in 198.668 and 198.885 ms
on two direct console boots. The same build passed the existing
MOP1 `08`, MLW1 `0B`, MWD1 `0E/0F` and MMD1 #2681 `01`
scopes. All four pinned ares and Mupen64Plus builds exercised
the 1,488 new visits and failed the exact timing verdict.

MFD1 demonstrates elapsed time through the first and ordered
readback cuts. The DMEM MI_VERSION result shows the adjacent
effect with an operand outside SP. The uncached RDRAM outcome
constrains the case where every instruction must be fetched.
The held-pending [MMD1 control](timing-state.md#mmd1-mode-and-mask-ordering)
independently observes CPU-visible IP2 publication. The internal
time at which a no-action write leaves a particular buffer remains
outside these observations.

### Independent MI drain and instruction supply rows

On NTSC Expansion Pak hardware with SummerCart64 direct boot, all six
[Default rows](../memory-map.md#mi-writes-and-instruction-demand) passed
cold mailbox capture and normal menu dispatch. Menu times include the
USB command and full test through its end marker.

| Default row | Visits | Menu time (ms) |
| --- | ---: | ---: |
| #2504 Installed register access | 40 MRD1, 28 MRG1, 96 MRP1 | 112.246 |
| #4078 MI write train and drain | 64 MLW1, 72 MWD1 | 118.936 |
| #4079 Warm cached instruction supply | 14 and 52 MOP1, 144 MFD1 | 142.150 |
| #4080 SP instruction contention | 14 and 60 MOP1, 144 MFD1 | 143.631 |
| #4081 Uncached RDRAM instruction supply | 144 MFD1 | 122.931 |
| #4082 Cold instruction refills | 24 MFD1 | 88.105 |

The two full MFD1 orders match all 1,488 original visits each.
The 12-visit selector `13` retains its original clocks and contrasts.
All 456 MFD1 visits distributed across the new Default rows match their
full-sweep counterparts, including those 12 former compact visits.
The relocated MOP1, MLW1 and MWD1 cases agree with the previous
console captures. Each sweep calibrates its own DPC origin, verifies
the Count release and close, and witnesses a fresh rising RI BANK
opening. The cold refill row also verifies the selected line's pre-run
and post-run tags.

The ROM scorer replay rejected the following independent timing errors.
Blank cells indicate components outside that replay.

| Error | Visits with a rejecting check |
| --- | --- |
| Drop the MLW1 train cost | 20 of 64 |
| Treat a split MWD1 train as joined | 2 of 8 split-train visits |
| Drop the MWD1 train cost | 26 of 72 |
| Remove the MOP1 command excess | Cached 3 of 14 paired and 13 of 52 single-load visits. SP 3 of 14 paired and 5 of 60 single-load visits. |
| Remove the MFD1 MASK excess | Cached 7 of 72 and DMEM 12 of 72 contrast checks |
| Shift both MFD1 arms by two clocks | All 72 absolute anchors in each of the warm cached, SP and uncached rows |
| Add three clocks to uncached MASK only | All 72 uncached contrast checks |
| Use warm elapsed timing for a cold line | All 6 cold anchors, across both placements and all three launch residues |

Each injection reached the owning row verdict. Other components of
the same row retained their passing verdicts. The relocated scores use
exact elapsed clocks or exact contrasts. The retained register cohort
keeps its established ranges. The setup checks bound BANK age and
validate state and data. Interior Count taps still span two CPU clocks
and leave individual bus grants and write publication observational.

In the pinned native captures, m909 matches all 216 warm cached absolutes
and contrasts, compared with 108 absolutes and 106 contrasts in m910.
Both match 192 of 216 DMEM contrasts. None of the four archived builds
matches any of the 216 uncached ALU durations. The separate rows expose
these independent behaviors in the guest results.

## SPO1 halted SP opcode fetch with idle VI and DPC state

Both [#1457 reciprocal selectors](../memory-map.md#halted-sp-opcode-fetch-with-idle-vi-and-dpc-state)
passed all 192 visits on independent NTSC Expansion Pak direct boots.
In both SP banks, the added 16 ALU instructions cost exactly 480 CPU
clocks in all four states. The short sham took 302, 304, and 303 clocks
by opening Count phase and the long sham took 782, 784, and 783.
Replacing one slot with `SW` added 4 and 3 clocks respectively. It
changed the sink word and preserved its neighbors.

The active VI brackets stayed within beam positions 8 through 22,
before the visible window at 68. Frozen DPC stayed at command-buffer
offset `0xf8` with the end at `0x240`. The status was `0x162` in both
snapshots. That status includes DMA busy while the mapped range
remains pending. The earlier 64-byte list reached its end during
frozen initialization and could not establish the required condition.

Ares `3ce568116c7d` measured 336 clocks for the same 16 instructions
during vertical blank and DPC freeze, and 480 in both stopped-VI
controls. Mupen64Plus `0f8f4cdbea37` measured 176 clocks with programmed
`H_START`, during vertical blank, and during DPC freeze, and 480 in
the zero-`H_START` control. Both source-pinned rebuilds satisfied the
captured endpoint and phase checks. The frozen DPC buffer and pipeline
busy counters remain diagnostic. The scope establishes stable command
position in the witnessed states and leaves exact arbitration slots
and active transfers to separate fixtures.

STL1 #1494 `0x0d/0x0e` passed both 2,160-visit holdouts. The compact
parameter-zero #1457 row reported MATCH in 15,810.579 ms.

[Scoped receipts and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-fetch-idle-owner-a53027066048-scoped/README.md>)

## SDF1 SP instruction fetch during DMA

[#1457 selectors `0x18a/0x18b`](../memory-map.md#halted-sp-instruction-fetch-during-dma)
each exercise 2,016 visits on the direct-boot NTSC Expansion Pak console.
The same disjoint 320- or 1,536-byte transfer delays the initial Count
instruction in either SP code bank. The 24-instruction prefix adds 480 CPU
clocks to the corresponding eight-instruction case, including under DMA.
The paired BANK intervals overlap at every cut.

| Lead before entry | Direction | 320-byte extra CPU clocks | 1,536-byte extra CPU clocks |
| --- | --- | ---: | ---: |
| Early | Into SP | 84 | 351–354 |
| Early | Out of SP | 63–66 | 318–321 |
| Middle | Into SP | 0 | 63–66 |
| Middle | Out of SP | 0 | 30–33 |
| Drained | Either | 0 | 0 |
| Jump delay slot | Into SP | 93 | 363 |
| Jump delay slot | Out of SP | 75 | 330 |

The cached ALU control returns at 15 clocks even where its post-return
BUSY read still sees the transfer. The cached SP-local LW holds the first
Count tap fixed and shifts the return by 61–81 and 316–350 clocks at the
early cut. The ROM grades openings, elapsed time, first Count and BUSY by
phase. The single Count taps retain two-clock resolution. Internal DMA
retirement and any prefetched response at the jump remain observational.

Each boot rejects 384 instruction-fetch bypasses, 384 delays moved past
the first opcode, 144 charges of the short-DMA cost to the long arm,
192 cross-bank bypasses, 120 false idle BUSY samples, 120 waits on the
cached ALU path, and 72 local LW bypasses in replay of the guest scorer.
Both pinned emulator stacks complete the visits but fail the guest
checks. The matched packets retain their signed phase-specific misses.

SDF1 is a cold opt-in because the early uncached fetch or load can stall
the CPU inside a single SP bus access. The post-return drain deadline
cannot recover a blocked access. The reciprocal SPO1 scopes and the
existing #1457 compact parameter-zero path pass on the same build.

[Scoped ROMs, raw packets, and native comparison](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-dma-uncached-instruction-port-9ff018b99cfe-scoped/README.md>)

## Scalar MI and SP register return lanes

MRL1 uses separate Default rows for MI_VERSION (#4159) and halted
SP_STATUS (#4160). #4160 also checks a known SP DMEM pattern on the same
sampler. Each target has LW, LB/LBU at byte offsets 0–3, LH/LHU at
halfword offsets 0 and 2, and a register-only control. The fixtures use
a fixed warm cached instruction image. Each variant has equal placement
and swaps only the load slots and the dependent-use position. The
isolated read has either an immediate consumer or one independent
instruction between the load and use. The train uses four consecutive
reads to distinct GPRs at the same address and drains their results.
The sampler writes the packet only after the closing Count triplet. The SP status signals and known DMEM word exercise signed
results, and the lane signatures include the first result's upper word.

The RCP-phase entry supplies the DPC origin. The sampler primes with
an aligned LW, observes a fresh rising RI BANK edge with refresh
enabled, and verifies the actual opening against that origin in both
Count halves. VI is stopped after an empty vertical field. The
standard RI refresh geometry keeps the measurement inside the quiet
age range following the edge. The guest and every explicit selector
use the same witness and absolute checks.

| Target | Delayed-use single | Immediate-use single | Four consecutive reads |
| --- | --- | --- | --- |
| MI_VERSION | 28 / 29 / 29 | 29 / 30 / 30 | 61 / 62 / 62 |
| SP_STATUS | 39 / 39 / 40 | 40 / 40 / 41 | 103 / 104 / 104 |
| SP DMEM | 45 / 45 / 46 | 46 / 46 / 47 | 127 / 128 / 128 |

These are CPU-clock window lengths in the three origin-relative
residues. Both Count halves agree. The register control takes 18
clocks in every window. Every narrow form matches its same-phase LW.
Immediate use adds one clock to the matched delayed-use window. The
four-read window adds 33 clocks to the delayed-use MI_VERSION window
and 64–65 to SP_STATUS. The stamps bound load-and-use and train
throughput through the same fixed observer. The individual external
data arrival edge inside the window remains unresolved.

The CPU rules are in the VR4300 User's Manual §3.2.2 and the Chapter 16
load instruction entries for alignment, lane selection and sign
extension, §4.6.5 for the load-use slot, and §6.3.3 for Count. The
manual does not specify the peripheral return cadence.
[NEC VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf)

MRS2 (#4161) tests the SP_SEMAPHORE read side effect separately. The fixture clears the latch before each lane, then performs a word
read first for the held control. The lane returns the
corresponding part of the previous aligned word. An independent LW
then sees the latch set, and an explicit clear returns it to zero.
Cleanup restores the incoming latch value. Equal-valued byte lanes
cannot distinguish permutations of those lanes on a given register.
The distinct DMEM pattern controls lane selection by the fixture.

Both reciprocal cold orders and the Default dispatches bracketing
`#4008/1` passed on original hardware. The BANK bracket was 30–32 Count
wide and the actual stamped opening was 96–99 Count after its upper
edge. Maximum complete USB dispatch times were 124.934 ms for #4159,
126.124 ms for #4160 and 33.701 ms for #4161. The ROM grades all 252
timing visits in #4159, all 504 in #4160, and all 26 functional visits
in #4161 on each invocation. The replay checks extra narrow-read
clocks, common delays across all widths, misplaced lanes, and
semaphore acquisition, old-value return and clearing.

[ROM, raw packets, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/scalar-register-return-lanes-69e53871cced-scoped/README.md>)

## Integer merge and COP1 consumers of one RCP word

MWC1 (#4166) uses the MRL1 phase reference to compare one LW, LWU,
LWL+0 and LWL+1, LWR+3 and LWR+2, or LWC1 at the same fixed hot PC.
LWL+0 and LWR+3 transfer the whole aligned word. The other offsets
merge three bytes into the seeded GPR. The FPR and GPR have distinct
sentinels and register numbers. The instruction immediately after
the load is independent in every arm. The sampler captures the full
GPR and the FPR's low word after the closing Count triplet. It
preserves FPR12 and the guarded callback restores CP0 Status.

The test repeats the schedule from MI_VERSION, halted SP_STATUS, SP
DMEM and a warm cached RDRAM word. RDRAM controls for opcode-specific
cost in the resident CPU path. The SP register uses SIG7 and SIG0
with the RSP halted. DMEM and RDRAM hold `96c38137`, providing
negative input for LW and LWU and distinct bytes for the merge arms.
Both targets preserve their adjacent guards.

| Target | One-load window in DPC-relative residues 0, 1, 2 | Extra clocks over the register sham |
| --- | --- | --- |
| MI_VERSION | 28 / 29 / 29 | 10 / 11 / 11 |
| SP_STATUS | 39 / 39 / 40 | 21 / 21 / 22 |
| SP DMEM | 45 / 45 / 46 | 27 / 27 / 28 |
| Warm RDRAM | 18 / 18 / 18 | 0 / 0 / 0 |

All seven load forms share these CPU-clock windows in both Count
halves. The register sham always takes 18 CPU clocks. The guest
scores the absolute sham and LW windows and each form's signed
difference from LW. It scores GPR and FPR data in every visit.
The measured windows include the fixed successor schedule and
return to the sampler. Individual bus latch and wakeup edges remain
unobserved.

The shared sampler warms its caller and load image and primes the
aligned address before its fresh RI BANK bracket. VI stops after
an empty vertical field. RCP entry provides the DPC origin, and
the fixture checks the actual Count opening in all six phases.
The retention and grading of those witnesses is identical in
Default and both reciprocal orders.

[VR4300 User's Manual, Chapter 16, LL and integer word loads](https://hack64.net/docs/VR43XX.pdf#page=452) ·
[Chapter 17, LWC1](https://hack64.net/docs/VR43XX.pdf#page=592) ·
[Section 6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

The manual leaves LL undefined for uncached addresses. MWC1 covers
only defined accesses and scores the low FPR word from LWC1, whose
high half is undefined with FR set.

Both cold orders passed all 192 visits. Default reproduced every
timing and data tuple on both sides of the #4159–4161 and #4008/1
holdouts. Each holdout matched its previously qualified values and
clocks. The actual openings were 96–99 Count after the BANK bracket's
upper edge. Brackets were 30–32 Count wide. The two Default USB
dispatches took 118.167 and 80.384 ms.

Scorer replay rejects a two-clock early or late non-LW return at
all 144 such visits, a delay common to all widths in 24/24 phase
groups, and an incorrect whole-word result at all 48 partial merge
visits. Incorrect LWU sign extension is distinguishable in the
12 negative-word visits. The positive register words allow either
upper extension. The LWC1 verdict catches a missing FPR write or a
clobbered GPR at all 24 LWC1 visits.

[Exact ROM, raw data, host checks and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/scalar-register-word-consumers-d3bdb4d69613-scoped/README.md>)

## PI CPU ROM read starting halfword

PRL1 (#4167) extends the #1264 halfword-offset check with signed and
unsigned byte and halfword reads and every LWL/LWR byte offset. The
fixture reads the built-in DragonFS payload at KSEG1 `b006c6f0`,
where the adjacent aligned words are `a615c4c2` and `5abbfb70`.
Independent LW reads of both words bracket the sweep. Merge loads
start from GPR `69c413a52b83d7e1` and the ROM checks all 64 result
bits.

For a byte or halfword load at offset 2 or 3, PI starts two bytes
later while the CPU selects the original lane in the returned
word. Thus byte offsets 0–3 select `a6 15 5a bb`. The halfword
offsets select `a615` and `5abb`, with extension set by opcode.

LWL also keeps A1. LWR uses the aligned first word at every offset.
The distinction is visible in both the merge data and the drained
cart-address register.

| Offset | LWL result | PI_CART_ADDR relative to first word | LWR result | PI_CART_ADDR relative to first word |
| ---: | --- | ---: | --- | ---: |
| 0 | `ffffffffa615c4c2` | +4 | `69c413a52b83d7a6` | +4 |
| 1 | `0000000015c4c2e1` | +4 | `69c413a52b83a615` | +4 |
| 2 | `000000005abbd7e1` | +6 | `69c413a52ba615c4` | +4 |
| 3 | `ffffffffbb83d7e1` | +6 | `ffffffffa615c4c2` | +4 |

The sampler runs from a fixed hot RDRAM copy. Before every visit it
seeds the idle PI cart-address register with an unrelated aligned
ROM address. After one CPU ROM load it drains both PI busy bits
before reading the cursor. The selected load is the sole ROM access
in that bracket. The two orders use different markers. The cursor is the
post-transfer readback and follows the selected start by four bytes.
The fixture checks data, cursor and the idle aperture exactly and
restores the prior PI addresses through the PI ownership helper.

[VR4300 User's Manual, Chapter 16, load and merge semantics](https://hack64.net/docs/VR43XX.pdf#page=440)

Both cold orders and both warm Default dispatches passed all 24
visits. The warm dispatches took 49.728 and 24.911 ms and bracketed
passing #1264 and #1265 controls. The same verdict rejects the
aligned-start model for the six scalar +2/+3 cases and both LWL
cases, the shifted-start model for both LWR cases, and stale cursor
readback in every visit. Values at offsets 0 and 1 agree under
both start models.

[Original-console ROM, raw data and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/pi-read-start-lanes-6dbb2f430d2a-scoped/README.md>)
