# In-ROM validation audit

The SP DMA, CPU refill, and RDP contention scopes below can pass in the ROM
while their exported measurements differ materially from original hardware.
For example, both selected reference emulators pass all 468 TLP1 visits
without reproducing the two-load and BUSY timing at the slot-108 control.
A cold Default or warm `ALL` pass also leaves these explicit scopes unrun.
[TLP1 qualification](qualification/rdp-raster.md#tlp1-two-uncached-loads-across-sp-read-parcels)

This audit is based on source revision `d8bfdcc2`. It inventories all 345
observation descriptors in the generated 1,325-row policy export and traces
the recent raster, DMA, cache, VI, and AI scopes through their ROM graders,
decoders, and archived qualification. The policy export does not describe
which parameterized paths a batch exercises or which measurements a row
grades. The findings below include gaps in ordinary scored rows and
diagnostic scopes as well as in observation rows.
[Descriptor policy at the audited revision](https://github.com/rcombs/Accu64/blob/d8bfdcc2/tools/data/test_policy.json) ·
[#1510 dispatch](../src/rdp/rdp_raster_footprint.c#L490)

## Implementation status

The Default cases below run bounded versions of their larger capture
workloads. The result rows report a measured value and bounds. The
compact captures also export the samples used by the grader. The compact
raster probes retain the original launch windows and render geometry and
use bounded RDP fills before those windows. The full raster captures check
every pixel.
The broader captures retain their original explicit entry points.

| Default row | In-ROM coverage | Full capture |
| --- | --- | --- |
| #1570 | Early, held, and late CPU loads during SP read continuation. Checks both load apertures and BUSY polls, with dry and ORI controls and independent DMEM and cursor values. | #1536 TLP1 |
| #1571 | Clean and dirty victims with dry, single-parcel, and split outgoing SP transfers. Checks refill and successor apertures, BUSY polls, written-back data, and the mid/final cursor. | #1535 DWC1 and DWB1 |
| #1572 | Nominal VI, `H_SYNC +1`, and `LEAP +128` in progressive mode. Checks one field interval and wrap-local timing against ordinary-line controls. | #1400 `01` VLP1 |
| #1573 | Matched visible NOP and draw with resident and mixed-dirty CPU requests. Checks the extra mixed cost during live raster service and samples color and depth at the draw boundaries. | #1534 MCR1, including isolated I/D refills |
| #1574 | One short AI_LEN aperture at DACRATE 1520 on NTSC. Checks the absolute sample period. | #412–416 absolute sweeps and #421 divider relationship |
| #1575 | Early and late matches under resident and mixed-dirty CPU pressure. Checks raw MI.DP timing and the dirty interaction. Samples color and depth at the draw boundaries. | #1555 VPR1, including mixed-clean pressure |
| #1576 | A CPU handshake and autonomous RSP admission run in both orders. Checks second-read BUSY, drain, service, and the paired drain difference. | #1050, with one additional repeated pair |

The paired memory, refresh, and peripheral-contention rows now grade their
calibrated Count extrema on NTSC with 8 MiB. The CPU-only memory and
refresh-contention Default cohorts sample representative phases in both
orders. Explicit single-row runs retain the full phase sweeps. The serial SP
DMA cohort grades split-page and write-direction differences, and the
no-wire SI test grades first/last burst publication and MI.SI completion.
[Memory](memory.md#access-probes) · [Refresh](refresh.md#explicit-refresh-contention) ·
[Contention](contention.md) · [SP DMA](rsp.md#serial-512-byte-sp-dma-rounds) · [SI](si.md)

RFH1, SWF1, LBP1, and the other #1510 scopes below still need compact
in-ROM timing checks. The #1510 overlay has insufficient room for the
attempted RFH1 and SWF1 graders and needs to be split before those checks
can be qualified. The original functional guards and on-demand captures
are available. The remaining catalog entries below also describe historical
or fixture-dependent observations that still need calibration. The original
#1434 startup DMA profile took about 228 ms in scoped USB measurement.
The absent-RDRAM CPU load cases #1493 and #1494 remain explicit because
an unresponsive bus transaction cannot be timed out by guest polling.
[Default qualification and runtime](qualification/landing.md#compact-in-rom-validation-in-default)

## Priority at the audited revision

The recorded values identify controls worth carrying into the ROM. A compact
case needs its own original-console calibration, measured suite runtime, and
verified recovery before promotion. The audit did not run the console or
establish a sub-200 ms runtime or safety verdict for any proposed compact case.
The source scopes remain useful for choosing controls, phase apertures,
and reciprocal arms.
[Default eligibility](development.md#default-suite-eligibility)

| Workload | Current ROM coverage and gap | Compact case to qualify |
| --- | --- | --- |
| **TLP1 #1536** | Explicit selection. The guest checks opening, residency, IRQ, payload, and completion. The decoder joins the realized openings and reports the signed load, branch, and BUSY differences. | Start at slot 108 with 128- and 320-byte transfers and dry/ORI controls. For overlapping openings and matched RI, the second load takes 10–12 more Count and the worker reports nine more BUSY polls, while the first-load difference stays within ±1 Count. Keep the independent DMEM and cursor witnesses if the selected case has room for them. [Source](../src/sp/sp_two_load_prime.c) · [Evidence](qualification/rdp-raster.md#tlp1-two-uncached-loads-across-sp-read-parcels) |
| **DWC1 #1535** | Explicit selection. The guest checks the cache and successor data, SP completion, and DMA footprint. It leaves the matched clean/dirty refill, successor latency, cursor, and BUSY contrasts to the decoder. | Cross clean and dirty victims at slots 48 and 64. With a warm disjoint successor the 176-byte arm adds three BUSY polls for a dirty victim and the 128-byte arm adds zero. Include the dry and ordered-alias controls where practical and retain IRQ timing separately. [Source](../src/sp/sp_dirty_refill.c) · [Evidence](qualification/rdp-raster.md#dwc1-dirty-refill-during-an-outgoing-sp-continuation) |
| **MCR1 #1534** | Explicit selection. The guest requires live raster overlap, cache state, final color/depth results, and clean IRQ ownership. It does not grade the measured refill or interaction cost. | Use the visible close-spacing draw and NOP pair with resident, I-only, dirty D-only, and mixed dirty treatments. The reported raster-specific mixed interaction is +258…+394 Count, with a tighter same-RI subset on one boot. Preserve the live-raster witness when reducing visits. [Source](../src/rdp/rdp_mixed_refills.inc) · [Evidence](qualification/rdp-raster.md#mcr1-mixed-cpu-refills-during-queued-draws) |
| **RFH1 #1510 `44`** | Explicit selection. The guest checks the CPU group, SP payload, observer setup, and completion. Counts and matched dry differences are exported. | Use the routed three/four-NOP pair with a 200-byte transfer and one cache miss. Descriptor 1 moves from nine to ten BUSY polls on both boots. A 32-byte placement pair can independently exercise the page effect on descriptors three and four. [Source](../src/sp/sp_row_width.inc) · [Evidence](qualification/rdp-raster.md#rfh1-first-cpu-refill-and-sp-page-handoff) |
| **SWF1 #1510 `34`** | Explicit selection. The guest checks payloads, setup, and completion of the local register taps. The FULL and BUSY falling slots are derived from captured samples. | Bracket the FULL change at slot +13 and the queued BUSY change at +42 for the 176-byte, eight-slot-gap arm, with a first-only BUSY control. Sample both sides of each transition through the original local observer. [Source](../src/rsp/rsp_write_full_local.inc) · [Evidence](qualification/rdp-raster.md#swf1-outgoing-sp-queue-release) |
| **LBP1 #1510 `42`** | Explicit selection. The ROM checks the functional guards, while the decoder measures matched local-read delay against the NOP control. | Keep the 200-byte gap-35 delayed arm and a documented neutral control with the same release and initial RI. The hardware delayed apertures are +25…+62 Count over the 64-slot train. Both selected reference emulators center the matched comparisons at zero. [Source](../src/sp/sp_row_edge.inc) · [Evidence](qualification/rdp-raster.md#lbp1-sp-local-reads-at-later-parcels) |
| **VLP1 #1400 `01`** | The default #1400 row grades MMIO-read timing. Its progressive LEAP scope checks programmed/read-back geometry, transition progress, and restoration. The field-period fits, signed LEAP/H_SYNC effects, and wrap-edge timing are computed from the packet. | Keep the full 14-visit, 64-field-per-visit capture on demand. Qualify a short baseline and `LEAP +128` pair for the field delta and wrap-localized change. Check whether the shorter bracket still resolves the effect before reducing the smaller LEAP steps. [Source](../src/vi/vi_leap_period.inc) · [Evidence](qualification/timing-state.md#vlp1-progressive-vi-field-and-leap-timing) |

## Other recent capture scopes

Selectors below are hexadecimal `RUN` arguments. All #1510 selectors are
explicitly selected. The recent SP scopes below end in exact verdicts for
their fixture and behavioral guards, including some opening constraints.
Their main latency or phase contrasts can still differ while the ROM passes.
[Selector definitions](../src/memory/memory_map.h) · [Scope menu](../src/rdp/rdp_second_yield_terminal.c) ·
[Original-console captures](qualification/rdp-raster.md#pcr1-one-cpu-refill-against-an-sp-parcel)

| Workload | Guest verdict and remaining coverage |
| --- | --- |
| **PCR1–3 and SWL1 #1510 `2C`–`2F`** | The guest validates active and dry fixtures. Grade a resident BUSY-count onset across two parcel sizes with closed/visible controls, and a matched uncached LD/LW comparison. Use repeatable anchors on either side of the phase transitions with the actual openings retained. [PCR3](qualification/rdp-raster.md#pcr3-sp-parcel-length-across-vi-launch-phase) · [SWL1](qualification/rdp-raster.md#swl1-uncached-cpu-loads-during-a-single-sp-write) |
| **SWQ1, SWA1, SWT1, SLC1, SSE1, SPA1 #1510 `30`, `39`, `36`, `3C`, `40`, `45`** | Completion and payload/address guards qualify the cuts. Select local FULL and cursor cuts and a matched third-offer or address-order outcome on both sides of a resolved boundary. Grade returned register/data states independently from signed IRQ or slot timing. Preserve the distinct final and early-echo witnesses in SPA1. [Third offer](qualification/rdp-raster.md#swt1-third-outgoing-sp-write) · [Address staging](qualification/rdp-raster.md#spa1-outgoing-sp-address-staging-phase) |
| **RWS1, RWP1, RWE1, RFP1 #1510 `33`, `35`, `38`, `43`** | The captured BUSY, quiet BREAK, and CPU windows pass fixture and payload checks. Grade width/page and short-prefix contrasts at fixed openings. Carry the Count-only/no-poll and matched dry controls into the reduced cases to preserve their meaning. [Row page order](qualification/rdp-raster.md#rwp1-closed-sp-row-page-order) · [Refill prefix](qualification/rdp-raster.md#rfp1-cpu-refill-prefix-during-sp-reads) |
| **SLT1, LTE1, SVW1 #1510 `3B`, `3E`, `47`** | The guest keeps the local BUSY and DMEM observer visits valid and exports their differences. Grade delayed and neutral local tap controls and the SVW1 first-changed BUSY ordinal across closed and shifted scanout with quiet controls. The ordinal measures the poll loop. [Local taps](qualification/rdp-raster.md#lte1-sp-local-read-timing-edges) · [Scanout](qualification/rdp-raster.md#svw1-outgoing-sp-write-phase-under-scanout) |
| **SIM1, SIE1, UPR1, PIE1 #1510 `37`, `3A`, `41`, `46`** | The ROM checks residency, phase, and SP guards. Grade warm-target and one-miss contrasts at matched realized openings, with isolated predecessor and LW/ORI anchors. Avoid using the late PIE1 reverse visits with the pointer-refill effect as a TLP1 reference. [Instruction refill](qualification/rdp-raster.md#sie1-instruction-refill-at-sp-parcel-edges) · [Primed refill](qualification/rdp-raster.md#pie1-primed-instruction-refill-edges) · [Pointer control](qualification/rdp-raster.md#tlp1-two-uncached-loads-across-sp-read-parcels) |
| **HVR1, HRE1, HRP1 #1510 `1D`, `3D`, `3F`** | The guest checks placement, CPU data, and fixture state. Grade representative closed/visible horizontal apertures and predecessor-page/refill-prefix deltas with identical CPU demand. Keep the fixed instruction count and measured beam gates. [Horizontal refill](qualification/rdp-raster.md#hvr1-horizontal-vi-refill-phase) · [Prefix](qualification/rdp-raster.md#hrp1-horizontal-refill-train-prefixes) |
| **PTP2 and SIC1 #1510 `31`, `32`** | The guest checks valid CPU/cache, DMA, and device state and, for PTP2, its raster witnesses. Score selected mixed-pressure contrasts for CPU service, SP progress, and raster progress from their independent observers. [Mixed tile pairs](qualification/rdp-raster.md#ptp2-mixed-sp-and-cpu-refill-pressure) · [SP service](qualification/rdp-raster.md#sic1-sp-service-under-cpu-refills) |
| **Representative earlier #1510 raster scopes** | CRP1, TPD1, IFR1, TEB1, SZS1, DSW1, and DFC1 check functional guards while retaining CPU/raster service curves, phase, and depth-width contrasts. SCA1 and SDC1/2 retain mixed-master progress and drain differences. LPR1/LTS1 and NCC1/NCT1/NCH1/NZF1/SBC1/FSL1 retain recurrence, credit, or publication timing. Prioritize matched short controls from these measurements. Some neighboring profiles already score timing, including LoadBlock clock/page offsets and No-Z CPU read contention. [Raster evidence](qualification/rdp-raster.md#crp1-cached-cpu-pressure-during-mapped-raster-service) · [LoadBlock page grader](../src/rdp/rdp_loadblock_page_offsets.inc) · [No-Z grader](../src/rdp/rdp_no_z_contention.inc) |
| **Cache history #1361, #1362, #1472 `01`** | The archived fourth-line admission and third-row refill scopes retain phase and placement effects. The #1472 WVS1 scope already scores closed warm and dense dirty controls. Its spacing-dependent onset and visible scanout contrasts remain diagnostic. Select reciprocal same-address controls with known phase overlap for those remaining checks. [Writeback evidence](qualification/cache-writeback.md#fourth-line-timing-with-the-first-dirty-index-fixed) · [Refill evidence](qualification/memory.md#short-spacing-third-row-refill) · [WVS1](qualification/memory.md#word-store-victim-spacing) |
| **Sustained DMEM DMA #1501–1503** | The ROM covers data, active-state and terminal witnesses. The host can check timing against independent captures. Qualify the matched CPU Count and common-cut DMA progress, keeping visit order and enough active transfer to observe both cuts. [Placement](qualification/rsp-dma.md#sustained-dmem-dma-cpu-ring-placement) · [Clean](qualification/rsp-dma.md#clean-d-cache-refills-during-wrapping-dmem-dma) · [Dirty](qualification/rsp-dma.md#dirty-d-cache-victims-during-wrapping-dmem-dma) |
| **AAC1 #1402 `04`** | The guest checks guards, handoff LEN, IRQ/ACK, and register state. The successor's physical PCM source requires actual audio output, and the archived capture did not resolve it. An under-budget guest case could grade a separately qualified register-visible handoff contrast. The full scope has a 7.5-second capture dwell. [Source](../src/ai/ai_address_carry.inc) · [Evidence](qualification/ai.md#aac1-ai-successor-address-carry) |

## Observation rows in the catalog

The counts below include selectable and batch rows and count descriptors,
including several result rows backed by one measurement. Observation status
can coexist with failure on a setup or data check. These families account for
all observation descriptors at the audited revision.

| Rows | Count | Audit finding |
| --- | ---: | --- |
| **Memory #900–998** | 99 | Paired absolute costs and treatment-minus-control extrema export without timing bounds. Start with a few current-ROM warm, cold, and dirty contrasts, then add calibrated device interference. Collect current-layout references for the refresh-disabled baseline. The existing landing reference predates refresh suppression. [Fixture and reference history](memory.md#access-probes) |
| **Concurrent peripherals #800–853, #860–889** | 84 | Data and overlap failures can fail the ROM. Timing extrema are observations, including in the reduced default cohorts. Grade stable marginal costs and require their admission witnesses, using the default short cohorts where already run and keeping their reciprocal orders. [Fixture](contention.md) · [Short default qualification](qualification/contention.md#short-default-contention-and-audio-checks) |
| **Refresh contention #1200–1229** | 30 | Enabled/disabled paired extrema export after data, activity and recovery checks. Establish current phase-conditioned absolute and delta bounds. Keep RI observations at device-interval endpoints and treat parity as parity. [Fixture and polling control](refresh.md#explicit-refresh-contention) |
| **RSP/SP #229–232, #276, #282–284, #1048–1049** | 10 | The MEM_ADDR/BUSY observations and retained VI retirement deltas leave repeatable active/idle, register-publication, and matched-phase checks to qualify. #276 also characterizes the out-of-range DMA source. Qualify that case by memory configuration and keep any transaction with an unresolved hang risk explicitly selected. [MEM_ADDR](rsp.md#rsp-side-mem_addr-during-imem-dma) · [Retirement](rsp.md#retirement-with-vi-running) · [Out-of-range source](coverage.md) |
| **SP512 #1517–1523** | 7 | These default rows expose Count intervals from #1038, which already scores per-arm BREAK timing and checkpoint progress. The useful follow-up is an independent signed split-versus-in-page or read/write-versus-read/read contrast, avoiding a duplicate of the existing absolute grader. [ROM scoring and observations](../src/rdp/rdp_end_extensions.c#L3358) · [Evidence](qualification/rsp-dma.md#serial-512-byte-sp-dma-rounds) |
| **AI #412–416** | 5 | Absolute DAC periods are observations. #417 and #421 already score the divider relationship. The full measurement window alone is about 640 ms at nominal NTSC Count frequency. Qualify an absolute period against a short, region-controlled AI_LEN aperture using #421's existing measurement where practical. [Source](../src/ai/ai.c) · [Divider controls](ai.md#dacrate-and-sample-clock) |
| **SI #510–513, #519–529, #588–590** | 18 | Controller replies and EEPROM identity depend on the fixture. READ extrema and EEPROM completion/readiness windows still need fixture-conditioned bounds. Start with a deterministic no-wire or identified-controller aperture and a read-only EEPROM case. #590 already verifies the written bytes by reading back the original block. [SI fixture policy](si-fixtures.md) · [EEPROM](si.md#default-cartridge-eeprom-observations) |
| **Boot #101–138, #140–146, #151–162, #170–171, #182–185, #195–199 and PI header #601–610** | 78 | Launch environment, cartridge identity, and ROM header values are useful diagnostic context. Check stable invariants under a verified boot path or against the built ROM's own header. Keep launcher-dependent Count snapshots, firmware revisions, and intentional header variation observable. [Boot boundaries and existing controls](boot.md) |
| **Memory map #1244–1245, #1247, #1252, #1276, #1279–1280, #1285, #1289–1290, #1293, #1296** | 12 | Promote stable masks or aliases only with their documented chip-select, bus state, and hardware conditions. Some probes can stall a transaction that the CPU has no opportunity to time out. Use a separately recoverable control for batch coverage. [Manual memory-map probes](memory-map.md#run-the-manual-probes) |
| **RAM #1130 and RDP #1125** | 2 | #1130 already checks upper-memory patterns and aliases. Its observation reports the detected coverage. #1125 checks a guarded TMEM readback and fingerprints the inherited 4 KiB on startup. Keep inherited content observable and use a controlled seed for an exact readback test. [RAM](memory.md#installed-ram) · [Startup TMEM](rdp.md#startup-tmem-readback) |

## Qualification boundary

Use the original cold packets as evidence for choosing cases and keep
independent captures for checking the proposed grader. A valid packet, a
functional pass, and agreement between emulators each leave the omitted
timing predicates untested. For a promoted case, demonstrate that replacing
a qualified sample with an out-of-band value changes the ROM's timing
verdict and that an invalid fixture changes the functional outcome. Exercise
the integrated row through Default and explicit selection on original hardware.
Preserve the same timed instruction and data placement, or qualify the revised
fixture before adopting the original ranges.
[Timing scoring](timing-scoring.md) ·
[Placement and calibration](development.md#timing-sensitive-code-and-scratch)

Keep the original manual RDP stall and bus-lock probes explicitly selected.
The measured CPU apertures establish timing for particular machine states and
observer paths. Retain inferred grant order, external audio/video samples,
and cross-capture joins on the host when the guest cannot establish them from
one self-contained run. Qualify and score the underlying guest-visible
samples whenever their observable behavior is repeatable.
[RDP stalls](rdp.md#manual-rdp-tests) ·
[Memory-map risk](memory-map.md#run-the-manual-probes)
