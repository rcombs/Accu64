# Integrated ROM qualification

[Qualification overview](../qualification.md) · [Test documentation](../development.md)

## Selective MIPS copy containment

Candidate `d24b1e13` on main `f2e868df` uses libdragon
`e356bf3f56f7` with no build-time exclusions. Its tested ROM SHA-256
is `d155ccf4349f769ebd15a5000894ef3ccfbe3897bbf82b125a19f731e0ae527f`.
The original NTSC console used an Expansion Pak, direct SummerCart64
boot, four neutral controllers and an isolated 4 Kbit EEPROM seed.
Cold Default and same-boot warm `ALL` each completed 1,315 rows
with 1,074 passes, 241 expected skips and zero failures. The clean
gate skipped booting the prepared current-main control.

Ten focused scopes passed on the rebased ROM. The relocated and
slowed SDK copy control also passed #1362:2, #1402:0 and #1140:1.
For #1362:2, both ROMs passed all 160 arms with at most 4 Count of
prefix issue lateness. One 45-Count seventh refill in the pre-rebase
control had met its launch deadline. The paired pre-rebase repeat and
the rebased control passed with the existing bounds.
The rebased control's latest #1402:0 offer closed 397 Count after
its due time, within the 1,024-Count allowance. The two #1140:1 NOP
IRQ contrasts were 259–308 and 254–304 Count, within the 100–650
Count band.

The host suite ran 164 tests with nine optional optical skips. The
archive keyed by the tested ROM digest retains both candidates,
the console transcripts and the raw scope packets.

## Beam-store setup and launch

The #1362:4 change in `4a68e06a` was qualified on main `8dd51ed7`
with pinned libdragon `e356bf3f56f7` and no build-time exclusions.
The tested ROM displays the base revision and has SHA-256
`a7d5ffea2ba882f05a141f1e9a2398b4daac36e61baed6bbcecc40ba9fd1c129`.
Cold Default and same-boot warm `ALL` each completed 1,315 rows
with 1,074 passes, 241 expected skips and zero failures. The original
NTSC console used an Expansion Pak, direct SummerCart64 boot, four
neutral controllers and an isolated 4 Kbit EEPROM seed. The clean
gate skipped booting the prepared main control.

Two ordinary cold boots and two cold boots with relocated and delayed
SDK copies each passed all 48 version 15 arms. The 980-byte scratch
worker was identical in both builds. Each store window opened
131 CP0 Count after the line-104 detection stamp. The first cold
store took 24–25 Count and the paced copy took 23–24 Count in all four
captures. The ordinary build also passed profiles `1362:1`, `1362:2`,
`1362:3`, `1362:5` and `1362:6`. The host suite ran 164 tests with
nine optional optical skips. The archive keyed by the tested ROM
digest contains both ROMs, the USB transcripts and raw scope packets.

## EEPROM cartridge swap with main-suite capture identity

The candidate `195b85a2` was built on main `8dd51ed7` with libdragon
`e356bf3f56f7` and an empty build-time exclusion list. Its ROM SHA-256 is
`2671677e3c1efd8b5d4ec883f40b7f214aa2bb2d4624369fb184b31ac0d87b8c`.
The original NTSC N64 used an Expansion Pak, direct SummerCart64 boot,
four neutral controller responders at 900 cycles, and an isolated 4 Kbit
EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,322 rows with
557 exact matches, 145 timing results, 63 combined exact and timing passes,
308 observations, one expected fault, and 248 expected skips. Both batches
had zero failures and zero unexpected skips, and their verdicts matched by
test ID. #588 reported 64 EEPROM blocks in both runs. #589 measured
42,367 and 42,414 Count, and #590 completed verified writeback in 77,877 and
77,899 Count, cold and warm respectively. The gate skipped booting the
prepared main control. All 172 host tests passed.

The validation archive under the candidate ROM hash contains the exact ROM,
the prepared main ROM, the EEPROM seed, and the complete USB transcripts.

## Library-independent timing fixtures

The candidate on main `901b88c5` uses libdragon `e356bf3f56f7`
with no build-time exclusions. The tested ROM SHA-256 is
`5907ba9ae7b06e292e9d997d1e4e26b0857260cf9ad8bc82c45780a832e72adb`.
It predates the commits and displays the base revision. The committed
build reproduces the tested ROM when built with that displayed revision.

Cold Default and same-boot warm `ALL` each completed 1,315 rows with
1,074 passes, zero failures and 241 expected skips. The original NTSC
console used an Expansion Pak, direct SummerCart64 boot, four neutral
controller responders and an isolated 4 Kbit EEPROM seed. IDs 1157, 1464
and 1465 matched at 0 ppm in both batches. Both #1157 traces passed the
strict timing checker. The clean gate skipped the full-suite control.

All 16 targeted profiles passed on original hardware. This includes
the #1362 sustained-refill, spacing, beam-copy and beam-store captures,
the three #1163 scopes, the eight #1487 joint scopes and the #1466 size
comparison. JRA7 passed all eight absolute comparisons. Two cold #1466
captures each passed 160 arms with zero late cuts. The earlier scoped
runs for the other subsystems carry forward because the final #1466
revision changed only the shared LoadBlock overlay.

The host suite ran 164 tests with nine optional skips. The validation
archive named by the tested ROM digest contains the complete transcripts,
raw scope packets, original ROM and final committed build.

## EverDrive cartridge ROM probe relock

Candidate `61236867` on main `fb068c78` uses libdragon `e356bf3f56f7`
with no build-time exclusions. Its ROM SHA-256 is
`1e56d365bcfefe28df3a919761d4ac19aa54674ef3472f6a18e2dc9e34e4220e`.
Cold Default and same-boot warm `ALL` each completed 1,315 rows
with 1,074 passes, zero failures and 241 expected skips. The original
NTSC console used an Expansion Pak, direct SummerCart64 boot, four
neutral controller responders and an isolated 4 Kbit EEPROM seed.
ID 1292 matched in both batches. ID 1157 reported `TIMING_MATCH`
at 0 ppm in both batches and both raw traces passed the strict checker.
The clean gate skipped booting the prepared current-main control.

The host suite passed with nine optional skips out of 164 tests.
Mocked PI checks exercised the V3 register window with USB unavailable,
X-series registers, and the recovery and rejection paths. Verification
of the relock on a physical EverDrive V3 remains pending. The tested
ROM, full console transcripts and mock checks are in the qualification
archive named by the ROM digest.

## Matched-END final fetch observer

Candidate `1c9884e6` on main `0e92f114` uses libdragon
`e356bf3f56f7` with no build-time exclusions. Its ROM SHA-256 is
`3bf9453f9aa48b20e5b594abee5a03f9e2ed3c92f0c4ab7c02099454149d23e7`.
Cold Default and same-boot warm `ALL` each completed 1,315 rows
with 1,074 passes, zero failures and 241 expected skips. The original
NTSC console used an Expansion Pak, direct SummerCart64 boot, four
neutral controller responders and an isolated 4 Kbit EEPROM seed.
Both #1157 rows reported `TIMING_MATCH` at 0 ppm and both raw traces
passed the strict checker. The largest visible NOP fetch bracket
endpoint was 819 Count against the original 875-Count limit. The
clean gate skipped booting the prepared full-suite control.

The final offer warms its scratch image before the scheduled SP
snapshot and observes END, terminal CURRENT, raw MI.DP and ACK in
the same image. Polling and scoring retain the original bands. The host
suite passed with nine optional skips out of 164 tests. The tested ROM,
complete console transcripts and decoded #1157 traces are in the
qualification archive named by the ROM digest.

## Indexed writeback and matched-END draw retake

The #34 timing window keeps its 3,249–3,255 Count limits. On original
NTSC hardware, the unprimed diagnostic reached 3,256–3,258 Count after
adjacent-page writes at fixed launch phase. Eight uncached reads from
the adjacent page before the timing window held all 512 primed sweeps
to 3,249–3,254 Count across both refresh-bank polarities, all six observed
launch phases, and four preceding traffic patterns.

For #1157 the visible draw pair can be retaken when the halted cursor
also advances 160 bytes and the original draw timing and cursor-bracket
guards pass. The NOP pair keeps its independent score. Both changes are
qualified on NTSC. Retesting on the original PAL EverDrive setup remains
pending.

Candidate `644daa4d` on main `83605e52` was built with libdragon
`e356bf3f56f7` and no build-time exclusions. Its ROM SHA-256 is
`cbc8788c3b804fcee5690444f52c3031cd7807747228d72da7ddcec0912d561f`.
The original NTSC console had an Expansion Pak, a SummerCart64 in
direct boot mode, four neutral controller responders and an isolated
4 Kbit EEPROM. Cold Default and same-boot warm `ALL` each completed
1,414 rows with 1,157 passes, 257 expected skips and no failures or
unexpected skips. Both runs reported 3,249 Count for #34 and 0 ppm for
#1157. All 180 host tests passed. The clean candidate gate skipped
booting the prepared main ROM. The qualification archive under the
candidate digest retains the ROMs, metadata and full reports.

[Indexed writeback fixture](../cpu.md#d-cache-index-writeback-and-invalidate-timing)

## Capture identity

Candidate `d9044777` on main `eeacdc16` uses libdragon `e356bf3f56f7`
with no build-time exclusions. Its ROM SHA-256 is
`6c4c21a72a9b6ae1c4c0a25d3254a509ecf6567209fa4ec25c5d1f35ef82c0cc`.
Cold Default and same-boot warm `ALL` each completed 1,315 rows with
1,074 passes, zero failures and 241 expected skips. Both used an original
NTSC N64 with an Expansion Pak, direct SummerCart64 boot, four neutral
controller responders and an isolated 4 Kbit EEPROM seed. IDs 1464 and
1465 reported `TIMING_MATCH` at 0 ppm in both runs. The clean gate
skipped booting the prepared current-main control.

The native optical summary matched the USB identity in both generations,
including ROM header CRCs `F8237008 / AD5D556A`, 8 MiB of RDRAM, four
N64 controller responses and SummerCart64 firmware 2.20 revision 2.
Captured result pages and the timing-detail page also matched USB. All
164 host tests passed with the optional optical dependencies installed.
Independent Data Matrix round trips recovered the suite and trace
identity fields. The tested ROM, USB reports and native captures are in
the archive named by the ROM digest.

## Paced LoadBlock scratch observer

Candidate `967bbd61` on current main `7dd515b5` uses libdragon
`e356bf3f56f7` with no build-time exclusions. Its ROM SHA-256 is
`2c698f19d325e1da42899370c78e9f151c1848dfe6a55e1f7a1afeb7ad8e9ba1`.
Cold Default and same-boot warm `ALL` each completed 1,310 rows with
1,069 passes, zero failures and 241 expected skips on an original NTSC
N64 with an Expansion Pak, direct SummerCart64 boot, four neutral
controller responders and an isolated 4 Kbit EEPROM seed. IDs 1464
and 1465 reported `TIMING_MATCH` at 0 ppm in both runs. The clean gate
skipped booting the prepared current-main control.

ID 1464 now warms its copied instruction image and fixed scratch before
START and assembles the report after the FullSync interval. In three
pre-rebase cold scope captures, all 32 arms per boot passed the existing
v4 reference and the second cursor bracket closed at most 19 Count
after its target, within the 128-Count allowance. The rebased host suite
passed with nine optional skips out of 162 tests. The tested ROM and
full console transcripts are in the archive named by the ROM digest.

## Copied graphics wrap image

Source `4d3867f8` on current main `2feaf1b2`, with the pinned SDK and no
build-time exclusions, uses ROM SHA-256
`a86ad15c96077b9d4d48000b1b9aee65f240226ae22db2c823d72d3f45d6631e`.
Cold Default, same-boot warm ALL and the shuffled full suite each complete
1,310 rows with 1,069 passes, zero failures and 241 expected skips.
Repeated #1145/#1151 runs also pass. The complete wrap measurement executes
inside a copied, self-warming assembly image; the bespoke call-graph checker
and its linked-placement scaffolding are removed. All original timing bounds
are retained. The summary, multicolor results and timing-detail screenshots
are refreshed from the same boot and verified against USB reports.
[Placement, measured ranges and evidence](graphics-wrap-image.md)

## Remaining nemu64 coverage

Source `e0b29cdd` on current main `c2661bdd`, with pinned libdragon `e356bf3f56f7`
and no build-time exclusions, uses ROM SHA-256
`5315bb3d8a2eb93a4f26ce06553f546828d72f727a326918685ece5ba09a9cc6`.
Original NTSC N64 cold Default and same-boot warm ALL each complete 1,310 rows
with 1,069 passes, zero failures and 241 expected skips. All 53 added default
rows match. The shuffled full suite also passes, and all fifteen new long
stress rows pass explicit runs with 44,894,785 scored comparisons.
The graphics tail preparation repair retains all existing timing limits.
The README summary/results pair and test-24 timing image are refreshed from
the same boot and verified against USB reports.
[Detailed coverage, controls and retained evidence](nemu-completion.md)

## Paired LoadBlock observer

The candidate `2bbb40ea` was built on `bf56c636` with libdragon
`e356bf3f56f7` and no build-time exclusions. Its ROM SHA-256 is
`66d7a972c9c7a28da3ae7a76e8f3ddbb51e7ad2cf7a968ed43e9849643961e54`.
Cold Default and same-boot warm `ALL` on an original NTSC N64 with
an Expansion Pak, direct SummerCart64 boot, four neutral controller
responders and an isolated 4 Kbit EEPROM seed each completed 1,205
rows with 979 passes, zero failures and 226 expected skips. IDs 1464
and 1465 reported `TIMING_MATCH` at 0 ppm in both batches. The clean
gate skipped booting the prepared current-main control.

The paired observer keeps live timing state in fixed scratch and
updates per-arm reports after FullSync. The linked 4 KiB instruction
cache fill covers the entire compiled trial, including polling and
return. The host suite passed with seven optional skips out of 131
tests. The original-console reports and tested ROM are retained in
the qualification archive named by the ROM digest.

## Instruction and short-DMA matrices

The candidate based on `b5de9966`, with libdragon `e356bf3f56f7` and no
build-time exclusions, has ROM SHA-256
`c033d8655865b3b2a9b6d6be649f78132aaa2c94298b7446085fc08b1a2c94ae`.
Cold Default and same-boot warm `ALL` each completed 1,205 rows with
979 passes, zero failures and 226 expected skips on the original NTSC
N64 with Expansion Pak, direct SummerCart64 boot, four neutral responders
and an isolated 4 Kbit EEPROM seed. All 115 added instruction/DMA rows
match in both batches. Existing ID 1465 retains its original bounds and
now prefills its complete compiled measurement path on every visit.
The clean gate skipped booting the prepared current-main control.
[Coverage, silicon controls and retained evidence](instruction-semantics.md)

## Independent Exact and Timing landing

The integrated candidate uses source `c8631e8d8ed6638e3a061a7f914ff3fe32c82027` rebased onto
current main `8092b2c9073aaa901868647b331b8671d1f92398` with pinned libdragon `e356bf3f56f7`
and no build-time exclusions. Its ROM SHA-256 is
`0a87577b5baa9e6e6fd44f4c7930435aff2f192169c38c39e8841930bd515c84`.
Original NTSC hardware used an Expansion Pak, direct SummerCart64 boot,
four neutral controller responders and an isolated 4 Kbit EEPROM seed.
Cold Default and same-boot warm `ALL` each completed 1,090 rows with
864 passes, zero failures and 226 expected skips. Both have
415 Exact matches and 63 overlapping Exact/Timing rows.
Timing reports 208 in range cold and 208 warm; observations total
303 cold and 303 warm. Each has one expected fault. Overlapping
assessments count only once in the overall pass total.

MTC1 (`RUN 1510 0000000a`), MTV2 (`RUN 1510 0000000b`) and SFR1
(`RUN 1467 05000000`) also pass their functional and timing checks.
SFR1 retains its original bounds, forty visits and allowance for one
qualified late bare IRQ. The first CURRENT observer in an earlier
candidate spanned 38–70 Count, versus 2–35 in the matched main control.
Explicitly prefilling the complete fixed sampler before each visit gives
2–35 Count in the final packet. IRQ-minus-CURRENT and prefix contrasts
compare independent observer trials and now report Timing; per-run state,
ACK freshness and command guards remain functional. No bound was widened.

The clean final gate skipped booting the prepared main control under the
runbook rule. Earlier same-lease controls, the failing packets, and their
source revisions remain in the archive. The final native summary, all
14 multicolor result pages (29–42), and ID 24 timing-detail packet
match their USB generations. Nearest-neighbor 2× scaling preserves every
packet; all three scaled framebuffers were visually inspected and replace
the README and timing-detail screenshots. The shared verifier handles
mixed results and the multicolor pager.

The host suite ran 124 tests successfully with seven optional skips.
Build and whitespace checks pass at the commit boundaries. The final
qualification archive, named by the candidate ROM digest, retains the
ROM, matching main control, EEPROM seed, complete USB transcripts, raw
SFR1 packet, native and scaled PNGs, verification metadata, source series,
ELF and build/host logs. Documentation and displayed-revision-only rebuilds
reuse this hardware gate after loaded-code equivalence verification.

## PAL refresh cadence and optical diagnostics

The integrated ROM displays `98b02a13` and has SHA-256
`3c1dab4a92dc9e48166c8a84c9adff7a45c6b925f8c1ba26e0ca70144671eb8d`.
It was built on `b462c3ca` with libdragon `e356bf3f56f7` and no
build-time exclusions. The original NTSC N64 used an Expansion Pak,
direct SummerCart64 boot, four neutral controller responders, and an
isolated 4 Kbit EEPROM seed. Cold Default and same-boot warm `ALL` each
reported 1,090 rows with 415 exact matches, 145 in-range timings, 303
observations, one expected fault, and 226 expected skips. The outcomes
matched by ID and both runs passed the strict reset VI check. The gate
skipped booting the prepared main control. The ROM, control, ELF symbols,
and USB reports are archived under the integrated ROM hash.

The earlier PAL diagnostic ROM `CRC 02AF6C04` exported all 109 result
pages and all 11 automatic traces in the December 13 capture. At 3155,
#1010–1017 and #1038 passed their existing bounds in Default. Both
3155 A/B arms passed #1038 and both 3093 arms reproduced `0x2a00`.
#1157 passed with terminal CURRENT and DP IRQ brackets for all arms.
The sole PAL difference was #193, which also occurred on earlier boots.
The entry snapshot already had SI_STATUS bit 3 set. Both EEPROM
operations passed and #588 identified 64 blocks.

## Short SP DMA control-register interlock

The integrated ROM SHA-256 is
`e034ad8eece807e8d4f420e068345f00d6fc4c1ab364240291678447249e7956`.
It uses source `78087f24`, libdragon `e356bf3f56f7` and an empty
exclusion list. Cold Default and same-boot warm ALL completed 1,086
rows each with identical verdicts by ID. Each batch has 417 matches,
145 timings in range, 300 observations, 223 expected skips and
one expected fault. Both original #1157 timing checks pass. The
host suite ran 120 tests with seven skips.

On this integrated revision the independent DSV5, DSV6 and SBR1
selectors complete 1,200, 944 and 456 visits respectively with
no failed guards. The old DSV worker images, DSV5 CPU-read driver,
and #1508 address-release and retirement drivers retained their
linked addresses and bytes.

[Scoped hardware and emulator comparisons](contention.md#short-sp-dma-control-register-interlock)

## Short SP DMA word and BUSY retirement

Integrated ROM SHA-256
`a36341923c2f1d586573b9a7dce60fd7a7add5be58eabe47e2ecc108d5a070b9`
uses source `c7020afa`, libdragon `e356bf3f56f7` and an empty
exclusion list. Both cold Default and same-boot warm ALL on direct
NTSC SummerCart64 complete 1,086 rows with identical verdicts by ID.
Each has 417 matches, 145 timings in range, 300 observations,
223 expected skips and one expected fault. The #1157 original timing
decoder passes both reports. The host suite ran 120 tests with
seven skips.

The previous DSV5 1,200-visit selector and #1508 280-visit address
sweep each pass on the preceding layout-fixed revision. The final
ELF retains the original DSV4/5 worker images, #1508 address
runway, warmed CPU release, and address-spacing driver at their
previous addresses with identical machine bytes.

[Scoped hardware and native observations](contention.md#short-sp-dma-word-and-busy-retirement)

## PSG1 pre-offer RSP signal aperture

The integrated ROM displays `3e3e796` and has SHA-256
`4e23546d0d248d47c7ae06d3ca04b874a57ad4cbc963027505329c3e5647fd79`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list. On
direct SummerCart64 NTSC with an Expansion Pak, cold Default and
same-boot warm `ALL` both completed 1,086 rows. Each recorded 417 exact
matches, 145 timings in range, 300 observations, 223 expected skips
and one expected fault. Both batches pass the strict #1157 decoder.
The host suite ran 120 tests with seven skips.

The initial PSG1 ROM failed #383 in both generations. The same-lease
upstream main `f7d9143` passed all rows twice. In the first 8,192-loop
wait arm, the original candidate's closing terminal CURRENT stamp
was within 100 Count of main, while the raw DP and SP edges both
arrived about 99,000 Count later. The SIG1-to-SP interval was
366,558–367,081 Count, compared with 268,027–268,139 on main.

In the cold candidate, the work timestamp at `0x801312c4` and the
poller's repeatedly written stack word at `0x807f92c8` use D-cache
index `0x12c`. In the earlier DSV5 build, the bypass arm instead
aliases the repeatedly read DP stamp at index `0x129` and logs a
late raw DP edge. The fixed layout puts the work timestamp, poll
state and trace on distinct lines in one scratch view. Copying the
completed work timestamp into the report after the aperture removes
the report array from the polling loop. The original timing limits,
RSP work and command list stay in use. The affected wait interval
returns to 267,887–268,109 Count across the two full batches.

[Scoped qualification](contention.md#pre-offer-rsp-signal-aperture)

## Count labels and mapped command publication

The integrated ROM displays `b68f673` and has SHA-256
`63c1c7c1b05ca96bb8317dc4bd7e1a5ad60cfcfa126c1c449f0eef9b29c81817`.
The build uses libdragon `e356bf3f56f7` and an empty exclusion list.
Its source extends the qualified DSV4 branch based on `f7d9143d`.
Direct SummerCart64 used the original NTSC N64 with Expansion Pak,
four neutral ports and the isolated 4 Kbit EEPROM.

Cold Default and warm ALL each completed 1,086 rows with identical
outcomes by ID. Both gave 417 matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips. The strict
#1157 timing and #1163 chronology checks passed in both reports.
The host suite ran 120 tests with seven skips.

The new overlay section is ordered after the earlier DSV buckets.
Compared with the qualified DSV4 ELF, the installed CPU worker,
its tap program and the RSP program keep their bytes and link
addresses. The retained layout proof records each image digest.

[DSC1 direct-console and native results](contention.md#count-labels-and-mapped-command-publication)

## Wide IMEM relocated source

The unconfigured ROM displays `f1d4140` on main `f7d9143d`
and has SHA-256
`e61cd8cb10361331f15da19180ea7e8f2913cd45a397c5aff81d495a84baf00b`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 boot used an original NTSC N64 with Expansion
Pak, an isolated 4 Kbit EEPROM image, and four neutral ports with
the approved 900-cycle controller setting.

Cold Default and the same-boot warm `ALL` each reported 1,086
rows with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. There were no
unexpected results or changed verdicts. The batches differed in
46 timing rows and 92 observations. The original #1157 timing
bands passed on both. Host tests ran 120 cases with seven skips.

Both cold [WIS4 source-phase scopes](graphics-scheduling.md#wide-imem-source-phase)
and the fresh WIS3 original-source control qualified all 432
visits each. The archived WIS3 and candidate scratch instruction
images match byte for byte. The validation archive is keyed by
the unconfigured ROM SHA-256 and retains the scoped ROMs,
transcripts, packets, and native receipts.

## Wide IMEM one-Count refill and cursor sweep

The unconfigured WIS3 ROM on main `f7d9143d` has SHA-256
`89340dfc0fd82980f40d7024c546bb5fb7a3a7a0d04727c3ded94511a392f207`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 boot used NTSC with an Expansion Pak,
four neutral ports at the approved 900-cycle setting and
the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows with
zero failures, unexpected skips or verdict changes.
Forty-nine timing rows and 94 observations varied. The
original #1157 timing bands passed in both batches. Both
scoped cold WIS3 boots passed 432 visits, and a separate
WIS2 cold holdout passed all 372. The RSP issuer and the
prior sampled CPU images match their archived bytes. The
dense CPU image uses the same scratch launch and demand
instruction addresses. Host checks ran 120 tests with
seven skips.

[Cold scoped results and acquisition-fit comparison](graphics-scheduling.md#wide-imem-refill-and-cursor-phase-sweep)

## Standard-scale VI service on two halflines

The scored ROM displays `c6e797a` and has SHA-256
`f8123b6c22dde3e037a06d5bbfc455017980c243ff01b1a58dafe8399f5c5d40`.
It uses base `f7d9143d`, qualified ZVB1 source `7e3007f0`,
libdragon `e356bf3f56f7`, and an empty test-exclusion list.
Cold Default and same-boot warm ALL each passed 1,086 rows
on an NTSC N64 with Expansion Pak and direct SummerCart64
launch. They had zero changed verdicts, failures, or
unexpected skips. The host suite ran 120 cases with seven
optional skips.

[Scoped hardware qualification](memory.md#standard-scale-vi-service-on-two-halflines)

## Later-field VI H_START observations

The regular ROM displays `bef7218` and has SHA-256
`6786fbee7830f3a51063878c08e3fc61d0155c8772bcaf911ed116543fd25bd3`.
It stacks on the qualified VHS1 profile at `d1ea60b3` and uses
libdragon `e356bf3f56f7` with an empty exclusion list.
Direct SummerCart64 boot used an NTSC N64 with an Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM seed.
Cold Default and warm ALL both completed 1,086 rows. Their
417 exact matches, 145 timing matches, 300 observations, one
expected fault and 223 expected skips agreed by ID. The host
suite ran 120 tests with seven optional-seed skips.
[Scoped hardware captures](memory.md#field-persistence-after-an-h_start-close)

## VI H_START transition scope

The measured regular ROM displays `42b4475` and has SHA-256
`52c4ef0e305b82df582c48641249ef8e53e2faf190193134e4c68c54d40bedd6`.
It is based on `f7d9143d` and uses libdragon `e356bf3f56f7` with
an empty build-time exclusion list. One direct NTSC SummerCart64
boot with an Expansion Pak, four neutral controllers and an
isolated 4 Kbit EEPROM ran cold Default and same-boot warm
`ALL`. Both finished 1,086 rows with 417 matches, 145 timings
in range, 300 observations, one expected fault and 223 expected
skips. All verdicts agreed by ID. The final linked ROM differs
in its displayed revision, with identical loaded code and
data elsewhere. The 120-case host suite passed with seven
optional-seed skips.
[Scoped hardware captures](memory.md#mid-field-h_start-close-and-reopen)

## Cold and dirty byte-copy gate crossing

The candidate extends the qualified TBC3 branch at `2ee579d8`
above main `f7d9143`. The integrated ROM uses libdragon
`e356bf3f56f7` and an empty build-time exclusion list.
Its SHA-256 is
`9c19bc2cb935668335fc2b52081955334dc94981f2d96f40cf2c65b27627c90b`.

Direct NTSC SummerCart64 startup with an Expansion Pak and same-boot
warm ALL each completed all 1,086 IDs with identical verdicts
and zero unexpected results. Both passes retain the strict RDP
fetch timing checks. Two independent
[TBC4 cold boots](memory.md#cold-and-dirty-byte-copy-gate-crossing)
and the original TBC3 selector passed on the same build. All 120
host tests completed with seven optional skips.

## Warm TLB byte-copy line-rate scope

The candidate extends TBC2 at `465fff3c` above main `f7d9143`.
The scored ROM uses libdragon `e356bf3f56f7` with an empty
build-time exclusion list. Its SHA-256 is
`61864372721302ac339a6ef7269c69470276c51cdb6a3044c9ee394d6aa2c7a2`.

A direct SummerCart64 cold boot on the NTSC Expansion Pak console
and the same boot's warm ALL each completed 1,086 IDs with identical
verdicts and zero unexpected results. Both passes retain the strict
RDP fetch timing checks. The two independent
[TBC3 captures](memory.md#warm-byte-copy-line-rate-sweep) and the
original TBC1 and TBC2 control scopes use the same build. The host
suite completed 120 tests with seven optional skips.

## TLB byte-copy line-boundary scope

The candidate based on `f7d9143` uses libdragon `e356bf3f56f7`
and an empty build-time exclusion list. The scored ROM SHA-256 is
`994d87bfd7b747bca864f608af32ec2d3cdcb108ab79c3f37afbb7d8d48f38ca`.
Original NTSC hardware with an Expansion Pak booted it directly
from SummerCart64 with four neutral ports and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm ALL each completed all 1,086 IDs.
Every verdict agreed and both batches had zero unexpected results.
All 120 host cases completed with seven optional skips. The two
independent [TBC2 captures](memory.md#short-line-boundary-sweep)
and the original TBC1 scope also passed.

## RAP1 predecessor age and pending-wrap entry

The scored ROM displays `ee3b54c` and has SHA-256
`e97fe775c9dac8146a2d371c6fa71154dc8a147b30987189a29c29337da6fa5a`.
It is based on main `f7d9143` and uses libdragon `e356bf3f56f7` with
an empty build-time exclusion list. Direct SummerCart64 boot used
the original NTSC N64 with Expansion Pak and four neutral ports.

Cold Default and same-boot warm ALL each completed 1,086 rows with
zero unexpected failures or skips and identical verdicts by ID.
The independent #1157 timing checks passed in both batches. The
host suite ran 120 cases with seven skips.

The first integrated cartridge reported #1431 setup 1 on cold
Default. Its warm batch and both exact-main batches passed #1431.
Setup 1 is the entry device check before the first pending-wrap
trial. The specific busy device remains unresolved.
The repaired ROM gives the existing idle conditions a bounded
settling interval before VI alignment. The three installed #1431
poll programs, the #1362 version 12 program and the RAP1 program
compare byte for byte against the first integrated cartridge.
The repaired cold Default and warm ALL both pass #1431.

[Scoped measurements](memory.md#rdram-page-history-by-predecessor-and-age)

## DLA1 START address and matched-END cursor phase control

The first DLA1 link
`5cb42f1d7d9fc500d9d0837a94032a21fe96fdd63c217f3a7d32ea865dca5d3e`
passed both the scoped cold boots and Default. Its warm #1157
returned cursor result `0x400`. The active draw cursor advanced
from +2,768 to +2,928 bytes across the final END observation.
The halted cursor stayed at +4,416. This moved the signed contrast
from −1,648 to −1,488 bytes with the two post-END apertures at
+1…19 and +1…17 Count. The raw IRQ, terminal timings and all
other #1157 checks passed. Current main `f7d9143d` passed Default
and warm `ALL` in the same lease.

Two archived pre-change runs captured the same 160-byte advance
and −1,488 contrast with intersecting +2…17 and +2…18 Count
post-END apertures. The final control retains the original
observations and takes one fresh draw pair only for that specific
visible phase crossing. The new pair uses the same learned END
schedule and the original scoring bounds. The trace retains both
pairs and all their raw apertures.

The first cursor control passed Default and warm `ALL`. Its third
targeted rerun saw the same advance from +2,768 at the penultimate
cut to +2,904 before the final END and +2,928 afterward, while the
halted arm still read +4,416. The final control uses the penultimate
active cursor as the phase anchor and records the intermediate
pre-END sample.

The integrated ROM with the refined control is
`4b0060a8879b0b2289acaab301c305f57bbb6ab79640f759f9767b0537a1d196`.
It uses DLA1 in `1ade281e`, the cursor repeat in `c0549fd1` and
`f5d053e0`, and libdragon `e356bf3f56f7` with an empty exclusion list.
The linked CPU and RSP instruction images match the original DLX1
and both DLA1 links. The #1157 measured helper addresses and sizes
match across the two DLA1 links, with relocated SDK call targets.
The host suite ran 120 tests with seven skips.

The final cold Default and same-boot warm `ALL` each passed all
1,086 rows with identical verdicts. Ten warm `RUN 1157` commands
also passed the strict decoder. No final capture triggered a
cursor repeat. Host replay of the two observed outliers verified
that both require a fresh pair to pass the original bounds.
The final integrated DLA1 holdout passed 720/720 visits and
reproduced the intermediate and settled states.

[DLA1 measurements and archive](contention.md#dpc-start-address-and-start_valid-at-the-rsp-launch-edge)

## DSE2 empty-END to SP release spacing

The integrated ROM `414d49f6626639882922f07b8bd92ff1f86816b93c1fc213cd71fc3c3d9079a3`
uses the DSE2 code in `2007dd65` and libdragon `e356bf3f56f7`
with an empty exclusion list. The ROM displays its pre-commit source
base `7351d94`. The branch is based on upstream main `f7d9143d`.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
223 expected skips and one expected fault. The two runs agree
on every verdict. The strict #1157 decoder passed both. The host
suite ran 120 tests with seven skips. The DSE1 worker and timing
helper addresses and bytes match the previous linked build. A
separate direct cold DSE1 holdout completed 832/832 visits and
reproduced all original tap values and marker classifications.

[DSE2 measurements and archive](contention.md#empty-dpc-end-to-sp-release-spacing)

## DSV5 short SP DMA eligibility

The integrated ROM `34c902c7d7dbaec783cac22fcf2af3c58bf345c3502109ca4098e354513e5a83`
uses the qualified DSV4 base on main `f7d9143`, the fixed #1505
refresh-restoration scratch location and libdragon `e356bf3f56f7`.
The build uses an empty exclusion list. Cold Default and same-boot
warm `ALL` completed 1,086 rows each on direct SummerCart64 NTSC.
Each batch had 417 exact matches, 145 timings in range, 300
observations, 223 expected skips and one expected fault. All verdicts
agree by ID. The #1157 original timing decoder passes both reports.
The host suite ran 120 tests with seven skips.

The retained DSV4 selector on this ROM completed 1,808 visits with
zero guard flags. Both read paths retain the separate-page START
and shared-page END split at each of the four programmed cuts
+223 through +226. The holdout records eight END-before-BUSY samples
and 16 local-publication-before-END samples with the original
apertures. The linked CPU and RSP worker images have identical
addresses and machine bytes to the original DSV4 qualification.

[DSV5 timing and exact capture identities](contention.md#short-sp-dma-eligibility)

## Independent command-data and CURRENT apertures

The integrated ROM displays `880cc45` and has SHA-256
`5dbf2b78175ec02818ea658148e286d73d8f163b63f949519287b549335315cd`.
It uses libdragon `e356bf3f56f7` with an empty build-time
exclusion list. Validation used direct SummerCart64 boot on NTSC
with Expansion Pak, four neutral controller ports and an isolated
EEPROM seed.

Cold Default and warm `ALL` each completed all 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Every verdict matched and
the strict #1157 decoder passed both batches. The host suite ran
120 tests with seven skips. Two direct DSV4 cold runs completed
1,808 visits each. The linked DSV3 holdout completed 1,816.
[Scoped qualification](contention.md#independent-command-data-and-current-apertures)

## SP-first handoff across a shared source page

The integrated ROM displays `3234492` and has SHA-256
`4d2fa22377e25e4364f03a06fe40f5e39e52c59d8a957ae0c8221391c6939a70`.
It uses libdragon `e356bf3f56f7` with an empty build-time
exclusion list. Validation used direct SummerCart64 boot on NTSC
with Expansion Pak, four neutral controller ports and an isolated
EEPROM seed.

Cold Default and warm `ALL` each completed all 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Every verdict matched and
the strict #1157 decoder passed both batches. The host suite ran
120 tests with seven skips. Two cold DSV3 runs and the linked
DSV2 holdout each completed 1,816 visits.
[Scoped qualification](contention.md#sp-first-handoff-across-a-shared-source-page)

## Quiet SP/DPC readiness crossover

The integrated ROM displays `4cb8366` and has SHA-256
`a9ffec6b6c923ee566a0b2c39f4d3c5e012fc164ee279a478664206c76bc49c6`.
It uses the pinned libdragon `e356bf3f56f7` SDK with an empty
build-time exclusion list. Validation used direct SummerCart64
boot on NTSC with Expansion Pak, four neutral controller ports
and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed all 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Every verdict matched and
the strict #1157 decoder passed both batches. The host suite ran
120 tests with seven skips. Two direct DSV2 cold runs completed
1,816 visits each. The unchanged DSV1 selector completed 1,104.
[Scoped qualification](contention.md#quiet-spdpc-readiness-crossover)

## First mapped command capture around DIP2

The integrated ROM displays `48d292f` and has SHA-256
`1a18fad12e650b28f3ae5c1f477870ba344aeab2cbb5687ff1ddd64d1b5d36cc`.
The pinned SDK is libdragon `e356bf3f56f7` with an empty build-time
exclusion list. Validation used direct SummerCart64 boot on NTSC
with Expansion Pak, four neutral controller ports and an isolated
EEPROM seed.

Cold Default and warm `ALL` each completed all 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Every verdict matched and
the strict #1157 decoder passed both batches. The host suite ran
120 tests with seven skips. Two direct DSV1 cold runs completed
1,104 visits each. The unchanged DIP2 selector completed 1,368.
[Scoped qualification](contention.md#first-mapped-command-capture-around-dip2)

## SP offer crossover around the DIP1 DPC pair

The integrated ROM displays `dc39fe6` and has SHA-256
`b9fd43d76cb680e01ef7ff8921745a1d425ee63e912a3393bbe7203916d607a7`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. An original NTSC N64 with Expansion Pak booted directly from
SummerCart64 with four neutral controller ports and an isolated
EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. All verdicts agreed by ID.
The strict #1157 timing decoder passed both runs. The host suite
ran 120 tests with seven skips. Two DIP2 cold boots completed
1,368 visits each. The linked original DIP1 holdout completed
all 1,280 visits and reproduced all 12 source-word splits.
[Scoped qualification](contention.md#sp-offer-crossover-around-the-dip1-dpc-pair)

## Short SP publication behind mapped DPC

The integrated ROM displays `29e591d` and has SHA-256
`4846e756d3c75c2ee9f150026d734912d6629b87c2463eff5fc543c3df1c2c56`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The direct SummerCart64 launch used an original NTSC N64
with Expansion Pak, four neutral ports and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows with 417
exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. The #1157
timing decoder passed both batches. The host suite ran 120 tests
with seven skips. Two independent DIP1 cold boots completed 1,280
visits each, and the original linked INC1 holdout passed all 984.
[Scoped qualification](contention.md#short-sp-publication-behind-mapped-dpc)

## RDRAM incumbent and follower readiness

The integrated ROM displays `013737a` and has SHA-256
`aedf6a8e874d506111cc9f4a128c1f9157f298546204b9c9566bead742564575`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The direct SummerCart64 launch used an original NTSC N64
with Expansion Pak, four neutral ports and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows with 417 exact
matches, 145 timings in range, 300 observations, one expected fault
and 223 expected skips. Verdicts agreed by ID. The #1157 timing
decoder passed both batches. The host suite ran 120 tests with
seven skips. Two independent scope boots each passed 984 INC1
visits, two bridge boots each passed 144 known-order calibration
visits, and the previous late-order holdout completed 576 visits.
[Scoped qualification](contention.md#rdram-incumbent-and-follower-readiness)

## Post-grant RDRAM page witness

The integrated ROM displays `69dcc97` and has SHA-256
`614e5a3ce293c98de677c8fdee2b493c9af58df76c8d29cba929a1fcd0811d64`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The direct SummerCart64 launch uses an original NTSC N64 with
Expansion Pak, four neutral controllers and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows. Both report
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Verdicts agree by test ID.
The independent #1507 read/read scope completed 1,248 visits. The
host suite ran 120 tests with seven skips.
[Scoped qualification](contention.md#post-grant-rdram-page-witness)

## Command word visibility and SP owner completion

The integrated ROM displays `ef16a3e` and has SHA-256
`015e448721196c937cc3bc005d375c19842f4eb959ccb948b63a8971b4a51c14`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. The direct SummerCart64 launch uses an NTSC N64 with Expansion
Pak, four neutral controller ports and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows. Both report
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Each test ID retains its
verdict. The host suite ran 120 tests with seven skips.
[Scoped qualification](contention.md#command-word-visibility-and-sp-owner-completion)

## First-qword RDRAM publication

The integrated ROM displays `174ea21` and has SHA-256
`5bd6a7675a1895723a97096ecc45714b7f7b9037f99d844e5548f4ef0d2754e0`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. The direct SummerCart64 launch uses an original NTSC N64 with
Expansion Pak, four neutral controllers and an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows. Each run
reported 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. The runs agreed by ID.
The host suite ran 120 cases with seven skips.
[Scoped qualification](contention.md#first-qword-publication-and-rsp-launch)

## Paired RDRAM grant-order observations

The integrated ROM displays `a80aea9`, is based on `f7d9143` and has
SHA-256 `cbe2b99c0e8486658075e6e0052b0b824e647cddd8ec8f289bd1b59a972fb31e`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
An original NTSC N64 with an Expansion Pak booted directly from
SummerCart64 with four neutral controllers and an isolated 4 Kbit
EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. #1507 remained
on demand in both generations. The host suite ran 120 cases with seven
skips. The [scoped measurements](contention.md#paired-cpu-sp-and-mapped-dpc-publication)
retain signed timing and both-pending observations separately.

## SAM1 absent-load and gated MODE timing

The integrated ROM displays `cf3aeec` and includes the cold
SAL2 VI setup fix. It is based on upstream main `f7d9143d` and
uses libdragon `e356bf3f56f7` with an empty exclusion list.
Its SHA-256 is
`549b34dc2c1ef7cf6a0cc9887be25bf724949f50b18a67a2d4ed4b210e92d06d`.

The direct NTSC SummerCart64 cold Default and same-boot warm `ALL`
each ran 1,086 rows with 417 matches, 145 timings in range,
300 observations, one expected fault and 223 expected skips.
There were zero verdict changes, 44 changed timing rows and 105
changed observations. The independent #1157 timing check passed
both batches. Host tests ran 120 cases with seven skips.

Both cold SAM1 repeats and the four additional schedule, length
and issuer cohorts passed their guest checks. The final build
keeps the qualified SAM1 images byte-identical and changes one
legacy SAL2 call instruction to initialize NTSC sync before
blanking. The timed SAL2 wrapper and bodies keep their original
addresses and bytes. The standalone timing residual is recorded
with the [scope qualification](memory-map.md#absent-rdram-load-and-mode-timing-from-sp-dmem).

## Mapped SP source placement

The unconfigured MSL1 build on main `f7d9143d` has SHA-256
`ec22a9c45412fd5f2a8e79e5ff1a37616083832b221d4d67e1485f847feb22ae`.
It was built with libdragon `e356bf3f56f7` and no build-time
exclusions. The direct SummerCart64 runs used NTSC with an
Expansion Pak, four neutral ports on the approved 900-cycle
receiver, and the isolated 4 Kbit EEPROM seed.

Cold Default and the same boot's warm `ALL` each completed
1,086 rows with zero failures, unexpected skips or verdict
changes. Forty-five timing rows and 107 observations varied.
The #1157 decoder verified its original timing bands on both
full-suite captures. The original #1157 opening, the shared
#1507 scheduler and the RSP scalar read program retain their
linked addresses and bytes. Host checks ran 120 tests with
seven skips.

The first validated build on `bd48f956` completed 1,082 rows
per full-suite batch with zero failures, unexpected skips or
verdict changes. Both layouts passed two independent cold
MSL1 captures of 608 visits each.

[Scoped captures and signed cursor results](rdp-commands.md#sp-source-placement-at-the-first-mapped-fetch)

## Single CACHE 0x19 publication during an RSP refill

The integrated ROM displays `d77ebdb` and includes the qualified DLR2
prerequisite on main `f7d9143d`. Its SHA-256 is
`b23650ca9111642cde7cb83a607aea70fbe53d33424263bbbee55e59a27f3b16`.
It uses libdragon `e356bf3f56f7` with no test exclusions. The direct
SummerCart64 validation used an NTSC N64, Expansion Pak, four neutral
controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows,
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero verdict changes, 46
changed timing rows and 99 changed observations. Host tests ran 120
cases with seven skips.

Both [DLR3 cold scopes](graphics-scheduling.md#one-cpu-writeback-during-the-late-rsp-refill)
passed 72 visits. The same-build DLR2 holdout passed 96 visits, including
the eligible archived crossover. The archive named by the integrated ROM
hash includes the exact cartridges, raw packets, pinned native replays
and full console transcripts.

## Paired CACHE 0x19 placement during an RSP refill

The integrated ROM displays `8f30ebd` on main `f7d9143d` and has
SHA-256 `f08bc522635724688b8fb0a316ef1e3af3755c1f65179c23968e326c71cac9b4`.
It uses libdragon `e356bf3f56f7` with no exclusions. The direct
SummerCart64 boot used an NTSC N64, Expansion Pak, four neutral
controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` completed 1,086 rows each
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero verdict changes, 53
changed timing rows and 92 changed observations. The independent
#1157 timing checks passed both batches. Host tests ran 120 cases
with seven skips.

Two [DLR2 cold scopes](graphics-scheduling.md#adjacent-hit-writebacks-around-the-128-byte-offset)
passed all 96 visits each. A separate same-build DLR1 cold boot
passed all 80 visits and both eligible +2,208 Count crossover checks.
Both installed timing images are byte-identical to the archived
DLR1 image.

## CPU publication around an RSP refill

The scored integrated ROM displays `ed2aac6` on main base `f7d9143d`
with the qualified DSS3 stack at `d98f4ee`. Its SHA-256 is
`5f7add8d302e4cb71f47b2fb01626f5725cc21e69ede31ff7cfdbeb82024c31e`.
It uses pinned libdragon `e356bf3f56f7` and an empty build-time
exclusion list. Direct SummerCart64 boot used an original NTSC N64,
an Expansion Pak, four neutral controllers and an isolated 4 Kbit
EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows,
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. Both had zero verdict
changes and passed the independent #1157 timing decoder. Host tests
ran 120 cases with seven skips. Independent cold boots verified
the new DLR1 scope twice and the existing DSS3 selector once.

[DLR1 captures](graphics-scheduling.md#cpu-publication-around-an-rsp-refill)

## Serial startup DMA after a late horizontal close

The scored ROM displays `8556a8bc` and has SHA-256
`548ab1b5f87468bea7533906282b10bcc58fa7676e9a7840d33f584e984b5dcd`.
It uses base `f7d9143d`, the DSS2 profile from `6c9d8d76`,
libdragon `e356bf3f56f7`, and an empty exclusion list.
Original-console validation used direct SummerCart64, an
NTSC N64 with Expansion Pak, four neutral ports and an
isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm ALL each passed 1,086
rows with zero changed verdicts, failures, or unexpected
skips. The host suite ran 120 tests with seven optional
skips. [Scoped hardware qualification](graphics-scheduling.md#serial-startup-dma-after-a-late-horizontal-close)

## Short transfers after the empty startup END

The regular ROM displays `9786404` and has SHA-256
`3bf55ee98f387e6dfc41baaaf34d7a8e8674fb67ef67ab47f4698f4f116e84bb`.
It uses base `f7d9143d`, libdragon `e356bf3f56f7` and an
empty build-time exclusion list. Direct SummerCart64 used
an NTSC N64 with an Expansion Pak, four neutral ports and
an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL passed all 1,086 rows. Each
returned 417 exact matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips.
All verdicts agreed by ID. The host suite ran 120 tests
with seven optional seed skips.
[Scoped hardware qualification](graphics-scheduling.md#short-transfers-after-the-empty-startup-end)

## Uncached Count publication scope

The candidate extends `1789a8a7`, the qualified UIF2 branch above
main `f7d9143`. The integrated ROM uses libdragon `e356bf3f56f7`
with an empty build-time exclusion list. Its SHA-256 is
`6e7325ecfc90043234a918e7a7b49107794aad94f3484f7d39e5ea6ccbe76eb5`.

Direct NTSC SummerCart64 cold Default and same-boot warm ALL with
an Expansion Pak each completed all 1,086 IDs. Both batches had
zero unexpected results, identical verdicts and all strict #1157
timing checks. Two independent
[UCP1 cold boots](memory-map.md#count-publication-across-instruction-fetch)
passed all 108 arms on the same build. The host suite ran 120 cases
with seven optional skips.

## Uncached fetch vertical edge scope

The integrated ROM displays `4d36a71`, is based on `f7d9143` and has
SHA-256 `730773de42359d93d1cb0698d79f49c3831b61a5f5a9033c831acb7d439ab3c6`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
A direct SummerCart64 cold boot used an original NTSC N64 with an
Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. Both had zero failures or unexpected skips,
and all verdicts matched by ID. The #1157 signed timing checks passed in
both batches. The host suite ran 120 cases with seven skips.

[Scoped #1457 qualification](memory-map.md#vertical-service-around-a-line-transition)

## Crossed mapped FIFO START and leading NOPs

The integrated ROM displays `6c85a6d` and includes the qualified RFB1
chain on main `f7d9143d`. Its SHA-256 is
`bb3f29559f8725eb807d38bf03d4c9a5bbbba1787953a532a105a35c6ecaf5dc`.
It uses libdragon `e356bf3f56f7` and an empty test exclusion list.
Direct SummerCart64 validation used the NTSC N64 with an Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero verdict changes, 46
changed timing rows and 93 changed observations. Host tests ran 120
cases with seven optional skips.

Both [RFB2 cold scopes](rdp-raster.md#crossed-start-and-leading-nops-in-the-mapped-fifo)
passed 84 visits each. The separate same-build cold RFB1 and RFC1
scopes passed all 108 and 680 visits respectively. The archive named
by the integrated ROM hash contains the raw
and decoded packets, ROMs, observer layout receipt, exact emulator
inputs and complete console transcripts.

## RFB1 mapped FIFO fifth and sixth bursts

The integrated ROM displays `da058ca` on upstream main `f7d9143d`
and the qualified RFS1 stack. Its SHA-256 is
`a4540879f430717d66b63aa206a50f11a6d9bdaf73837dfb3c2b337fb0593e9c`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list.
The direct SummerCart64 boot used an NTSC N64 with Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. The suites had zero verdict changes,
48 changed timing rows and 103 changed observations. The #1157
timing checks passed both batches. Host tests ran 120 cases with seven skips.

Both [RFB1 cold captures](rdp-raster.md#mapped-fifo-fifth-and-sixth-bursts)
completed all 108 visits, and the original RFC1 scored 680/680 in
a cold holdout from the same build. RFB1 follows the existing overlay
code and data. The linked RFC1 and RFS1 routines, tables and shared
observer match their prior qualified bytes and addresses. The scoped
and integrated builds have identical loaded code and data apart from
the displayed Git revision.

## RFS1 first-span launch and second-row entry

The integrated ROM displays `5d59a92` on main `f7d9143d`, with
SHA-256 `b28f2e547b61f8209389f309153237d2ad199382116bf0e6643fa4c291b1a440`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list.
The direct SummerCart64 boot used an NTSC N64 with Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. The suites had zero verdict changes,
44 changed timing rows and 99 changed observations. The #1157 timing
checks passed both batches. Host tests ran 120 cases with seven skips.

Both [RFS1 cold captures](rdp-raster.md#first-span-launch-and-second-row-entry)
passed all 176 visits. The same-build RFC1 holdout passed all 680
visits with the original score. Two intermediate builds exposed
an RFC1 frontier miss at +176 Count and reached the expected plateau
at +208. Three exact pre-change RFC1 boots passed. The final layout
places the RFS1 dispatch and data beyond all existing RFC1 code and
data. The linked RFC1 setup, grading, and copied observer were
verified byte-identical at their original addresses, and the final
holdout passed both previously missed cuts.

## RFB2 first scanout pause

The integrated ROM displays `12ea9ab` and has SHA-256
`a36446582a2f1879bbb1476c1ae2e0a043807a6dd0b787784818d5a3bca88f1c`.
It uses main base `f7d9143d`, pinned libdragon `e356bf3f56f7` and an
empty exclusion list. Both direct NTSC SummerCart64 batches completed
1,086 rows with 417 exact matches, 145 timings in range, 300
observations, 223 expected skips and one expected fault. Cold Default,
same-boot warm `ALL` and both strict #1157 timing checks passed.
The host suite ran 120 tests with seven skips.

The first integrated ROM at
`359d4a083667a07e5d2d902b56246fe52b11adddc6d20f5e5295e53c08d80d93`
reproduced the graphics producer clock #383 failure in both batches.
Same-lease main passed twice. The failing 8,192-loop wait kept the
closing terminal CURRENT stamp within 100 Count of main, while the
raw DP and SP completion moved about 99,000 Count later. The cold
work stamp at `0x801312c4` aliases the poller's repeated store at
`0x807f92c8` at VR4300 D-cache index `0x12c`.

The qualified fixed-workspace change from PSG1 puts the trace, poll
state and work stamp on distinct lines in one scratch view, then
copies the stamp to the report after the measurement. The SIG1-to-SP
bracket returns to 267,887–268,109 Count across the fixed cold and warm
batches, compared with 366,535–366,958 on the first ROM and
268,028–268,158 on main. The original timing limits and RSP/DPC work
stay in use. Both linked RFB2 observer images match the original
704-byte RFB1 body.

[Scoped qualification](rdp-raster.md#first-scanout-pause-with-parked-sp)

## Long mapped fetch with open and closed scanout

The integrated ROM displays `afcfaa3` and has SHA-256
`1db23c1864574566dfd48b54e4bde2081e78d9d87d246acfefc1d1d7b44e450e`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. An original NTSC N64 with Expansion Pak booted the cartridge
directly from SummerCart64 with neutral input on four ports and
an isolated EEPROM seed.

Cold Default and warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. All verdicts agreed by ID.
The strict #1157 timing decoder passed both batches. The host
suite ran 120 tests with seven skips. Both RFB1 cold boots passed
160 visits each, and the original linked RSC1 holdout passed all
48. [Scoped qualification](rdp-raster.md#long-mapped-fetch-with-open-and-closed-scanout)

## RSC1 staggered mapped fetch

The integrated ROM displays `ed25675` and has SHA-256
`aad49862072737522f4c78de056c791a609b74868567d7d6233734e91f45bd8e`.
It uses main base `f7d9143d`, the qualified RFC1 stack,
pinned libdragon `e356bf3f56f7` and an empty test-exclusion list.
Original NTSC qualification used direct SummerCart64 boot,
Expansion Pak, four neutral controllers and an isolated EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. Verdicts agree by test
ID and both batches pass strict #1157 timing. Host tests ran
120 cases with seven skips. The final ROM also passes 680 RFC1
visits and the 48-visit RSC1 smoke. The paired RSC1 comparison
ROM passes 48 visits on each of two independent cold boots.

The initial gate exposed a cold #1431 difference and a warm
#1157 cursor step. The #1431 diagnostic completed its warmup
and all 20 trials after idle entry. The revised overlay pins
the previous #1431 addresses and installed poll image. The #1157
active cursor advanced a 160-byte command within overlapping
final observation apertures. The bounded retake preserves the
first observations and the same learned deadlines and timing
bands. The final compile also retains the independently observed
RFC1 final-qword transition at +176 and its exact +208 control.
The archive preserves the earlier candidate and comparison
transcripts, including the incomplete main cold USB report.

[Scoped qualification](rdp-raster.md#staggered-cpu-and-rsp-mapped-fetch-observations)

## RFC1 mapped FIFO credit and first-row color

The scored ROM displays `1118af9` and uses main base `f7d9143d`
with the qualified RDS1 stack at `dbf1a8f`. Its SHA-256 is
`e10ceeff2195882b4c2d1e4a0e5054fccaaaec41e616f40ffa6b2d19975eb79e`.
It uses pinned libdragon `e356bf3f56f7` and an empty build-time
exclusion list. Direct SummerCart64 boot used an original NTSC
N64, an Expansion Pak, four neutral controller ports and an
isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. All verdicts agreed
by ID. Both batches passed strict #1157 timing checks. Host
tests ran 120 cases with seven skips.

Two independent cold runs each passed 680 RFC1 visits and a
separate direct boot passed all 694 visits of the same-build
RDS1 holdout. The complete transcripts are in the archive.

[RFC1 qualification](rdp-raster.md#mapped-fifo-credit-and-first-row-color)

## RDS1 mapped triangle and command frontier

The scored ROM displays `f9f7757` and has SHA-256
`7fda00f91f02533d1697bd9c928b6bb3894ef607d0d2650e9eb4ba829e9fd30e`.
It extends qualified R0EA at `e7e6ed83` above main `f7d9143`, using
libdragon `e356bf3f56f7` with an empty build-time exclusion list.

Cold Default and same-boot warm ALL each completed 1,086 IDs on
the original NTSC Expansion Pak console with identical verdicts
and zero unexpected outcomes. Both strict #1157 timing checks
passed. Two independent [RDS1 cold boots](rdp-raster.md#mapped-triangle-and-command-frontier)
passed all 694 visits. The original R0EA selector matched its
archived pixels in all 64 visits. Both historical #1432 packets
pass their original handoff decoder. The host suite ran 120 tests
with seven optional skips.

## R0EA donor word and traversal control

The scored ROM displays `06937bf` and has SHA-256
`6ab107821ae33f759774aa6bbcd12313ecc195dc054b527485e738c259cb88bd`.
It extends qualified R0E9 at `1c044655` above main `f7d9143`, using
libdragon `e356bf3f56f7` with an empty build-time exclusion list.

The original NTSC Expansion Pak console completed all 1,086 cold
Default and same-boot warm ALL rows with identical verdicts and zero
unexpected outcomes. The strict #1157 timing checks passed in both
batches. The original R0E9 selector completed all 64 visits with
ordered pixels identical to both archived boots. The linked R0E
observer and the existing LoadBlock and refill timing images match
the R0E9 ELF byte for byte. The host suite ran 120 tests with seven skips.

[Scoped R0EA captures and native comparison](rdp-raster.md#donor-word-and-traversal-control)

## R0E9 pixel-level RGB source control

The scored ROM displays `5641099` and has SHA-256
`42f3b7637eff11bf84fc1aed870aee3149c2407c7fc0c0c8a2844061457f3ae2`.
It is based on qualified R0E8 at `ed35121a` above main `f7d9143` and
uses libdragon `e356bf3f56f7` with no build-time exclusions.

The original NTSC Expansion Pak console completed all 1,086 cold
Default and same-boot warm ALL rows with identical verdicts and zero
unexpected failures or skips. The strict #1157 timing checks passed in
both batches. The existing R0E8 scope completed all 128 visits. Its fixed
R0E observer, the #1464 LoadBlock bodies and the #1527 refill body match
the R0E8 ELF byte for byte. The host suite ran 120 tests with seven skips.

[Scoped cold captures and matched pixels](rdp-raster.md#pixel-level-rgb-source-control)

## R0E8 image-read control

The scored build uses libdragon `e356bf3f56f7` with no build-time
exclusions, based on qualified R0E7 at `d1f46a6` above main
`f7d9143`. Its SHA-256 is
`585cf74bc2026de896d893dca667e46203376726fd9ac08685d05981c74a3c84`.

The original NTSC Expansion Pak console completed all 1,086 cold
Default and warm ALL rows with identical verdicts and zero unexpected
failures or skips. The strict RDP fetch checks pass in both transcripts.
The two cold [R0E8 captures](rdp-raster.md#image-read-enable-at-matched-color-origins)
and the preserved R0E7 control use the same build. The host suite
completed 120 tests with seven optional skips.

## R0E7 color origin phase

The scored ROM displays `c975a13` and has SHA-256
`cae14f7919fccfc877948bbd98a0ca7712f2a55b33dda215456ba64dbc40937d`.
It extends `6ee18cba` on main `f7d9143d` and uses libdragon
`e356bf3f56f7` with an empty build-time exclusion list. SummerCart64
booted the original NTSC N64 directly with an Expansion Pak, four
neutral ports and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm ALL each completed 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. Both passed #1157's
signed timing checks. There were zero changed verdicts or unexpected
skips. The host suite completed 120 cases with seven optional skips.

Two independent cold runs passed 144 R0E7 visits each. The R0E6
control passed all 64 visits and overlaps the launch and arrival
brackets of both of its archived cold runs.
[Scoped qualification](rdp-raster.md#rgba16-color-origin-phase-in-resident-0e-draws)

## R0E6 framebuffer origin and screen X

The scored ROM displays `e4f3bcd` and has SHA-256
`e157919ba4dd514c59cfd41627d848a4cf9c2a66585fff6c300e00bb430d8734`.
It extends the qualified R0E5 branch on `f7d9143d` and uses
libdragon `e356bf3f56f7` with an empty build-time exclusion list.
The original NTSC N64 used direct SummerCart64 boot, an
Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM.

Cold Default and warm ALL both completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. All verdicts
agreed by ID. Both batches passed #1157's independent signed
timing checks. The host suite completed 120 cases with seven
optional skips. Separate cold boots passed both 64-visit R0E6
runs, all 64 R0E5 holdout visits and all 20 #1431 visits.

The initial ROM `da973f9d…` reported #1431 setup 1 on cold Default.
Its warm run and both current-main runs passed that row. The
entry code and installed poll images matched the prior qualified
R0E5 build. A diagnostic cold boot passed with PI clear and SI
idle at entry. The busy member of the original tuple remains
unobserved. The scored ROM gives the existing idle conditions
time to settle before the VI alignment, keeping the installed
poll images and timing checks. The archive retains the initial
failure, diagnostic and exact-main comparison. Main's warm
#1157 batch separately saw a final draw cursor difference of
−1,488 bytes, 32 bytes outside the existing band.

[Scoped qualification](rdp-raster.md#framebuffer-origin-and-screen-x-in-resident-0e-draws)

## Color-word alignment in resident 0E draws

The scored ROM displays `29211ba` and has SHA-256
`a51abf95ff853097194e920f70fe3f447c1f5f92212f2ac655b29791bf45459c`.
It uses base `f7d9143d`, the qualified R0E4 source, libdragon
`e356bf3f56f7`, and an empty test-exclusion list. Cold Default
and same-boot warm ALL each passed 1,086 rows on an NTSC N64
with Expansion Pak and direct SummerCart64 launch. The test
verdicts agreed by ID with zero failures or unexpected skips.

The resident small-data bytes, #1505 refill runner and instruction
bodies, and #1464 completion sampler match the qualified R0E4
layout. The host suite ran 120 cases with seven optional skips.
[Scoped hardware qualification](rdp-raster.md#color-word-alignment-in-resident-0e-draws)

## Intermediate CURRENT in no-Z 0E draws

The regular qualification ROM displays `3446b2c` and has SHA-256
`bd1e6d2d02b992f8bc72f799b350d3ff0db15305d006a8996526d89fc8350219`.
It uses base `f7d9143d`, libdragon `e356bf3f56f7`, and an
empty build-time exclusion list. Cold Default and same-boot
warm `ALL` on an NTSC N64 with an Expansion Pak each
completed 1,086 rows. Both had 417 matches, 145 timings in
range, 300 observations, one expected fault and 223 expected
skips. All verdicts agreed by ID. The host suite ran 120
cases with seven optional-seed skips.

The initial link pulled the combined RDP, AI and video claim
helper into the resident image, moving the #1464 sampler from
`80084320` to `800842C0`. Cold and warm both reported a
scheduling difference for #1464. The same-lease current main
passed both batches. The initial candidate's separate #1464
packet closed the +768 cut at target +131 Count, three Count
past the existing aperture. The split claims keep the combined
helper in the LoadBlock overlay. All four trial bodies and
the completion sampler at `80084320` match current main
byte for byte. Both corrected integrated batches passed #1464
with the original calibration. Linked content in the final ROM
differs only in the displayed revision.
[Scoped hardware results](rdp-raster.md#intermediate-current-in-no-z-shade-and-texture-draws)

## Equal-word 0E scanline crossover

The regular ROM displays `9d676b4` and has SHA-256
`fa5d7ce5f6cc536ad126a46feeaf422fa7f4d5bfd4f35a79ca8b5f9485d589d0`.
It stacks on R0E1 at `65561a16` and uses libdragon
`e356bf3f56f7` with an empty exclusion list. Direct
SummerCart64 boot used an NTSC N64 with an Expansion Pak,
four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL each passed all 1,086 rows.
Both had 417 matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips.
All verdicts agreed by ID, including #1464. The #1464
completion sampler remains byte-identical at `80084320`.
The only linked trial changes there are call addresses
for the unchanged cache writeback helper. Host checks ran
120 cases with seven optional seed skips.
[Scoped hardware results](rdp-raster.md#equal-word-coverage-across-different-scanline-counts)

## Offered length for aligned and tapered 0E draws

The initial ROM `11b19a8f6cc18c8324b115e06ddf5c279d0d9fbdefdf87b5007e75fc83c9560a`
passed cold Default and reported #1505 short-refill timing
bit `0x80` in warm ALL. Current main passed both batches in
the same console lease. An exact-candidate targeted rerun
and eight targeted main reruns all passed. The failed warm
run retains the result row, with its individual timing
samples unavailable.

Three new RDP tables initially grew resident small data
by 32 bytes and moved #1505's refresh-save word from
`80062828` to `80062848`. Placing the tables inside the RDP
overlay restores resident small data byte for byte and
returns the word and linked refill runner to the previous
layout. The timed refill bodies and the #1505 score keep
their original bytes and bands.

The corrected ROM
`fac9f7a83bfe43be43696ca1fccc97d41abdc51992b76f2df3ae657dec30b274`
passed all 1,086 rows in cold Default and warm ALL with
zero changed verdicts or unexpected skips. The qualification
ROM was built with libdragon `e356bf3f56f7` and no test
exclusions. The archive retains the original and corrected
full-suite transcripts and the linked layout comparison.

[Scoped hardware results](rdp-raster.md#offered-length-for-aligned-and-tapered-0e-draws)

## JRA7 absolute checks and JRA8 SP overlap

The measured regular ROM displays `6688b91` and has SHA-256
`2b5946b848e16cb10fdc6e692d910b82a78633239609247dfae10cf4d7d14957`.
It stacks on `cd60c1ce` and current main `f7d9143d`. It uses libdragon
`e356bf3f56f7` with an empty exclusion list. SummerCart64 booted the
original NTSC console directly with an Expansion Pak, four neutral
controllers and an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL each completed 1,086 rows with 417 exact
matches, 145 timings in range, 300 observations, one expected fault
and 223 expected skips. There were zero changed verdicts and zero
unexpected skips. Both batches passed the strict #1157 timing
decoder. The host suite completed 120 cases with seven optional skips.

Two scoped cold boots each passed 480 JRA8 visits. A separate cold
run of the original JRA7 selector passed all 800 visits and all
eight absolute checks against the two original cold references.
[Scoped qualification](graphics-scheduling.md#absolute-jra7-timing-and-the-late-row-sp-comparison)

## JRA7 color publication within one held triangle row

The measured regular ROM displays `db76d35` and has SHA-256
`9b80c3eaae0748873eaa24d3cf1781809d577066ccde48ec8e2be4e2e79b75c4`.
It stacks on the qualified JRA6 scope at `a7c98ad0`, based on
`f7d9143d`, and uses libdragon `e356bf3f56f7` with an empty
exclusion list. The original NTSC console used SummerCart64
direct boot, an Expansion Pak, four neutral ports and an
isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL both completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. There were zero changed
verdicts or unexpected skips. Both batches passed the original
#1157 signed timing checks. The 120-case host suite completed
with seven optional skips. Two cold JRA7 runs passed 800 visits
each. A separate cold boot passed all 792 JRA6 visits.

[Scoped qualification](graphics-scheduling.md#two-color-words-in-one-held-triangle-row)

## On-demand CPU-origin SP DMA progress

The integrated ROM displays `a652459` and has SHA-256
`1a7ec477cb13e30e0293f7771f107d1475024544896ac95f311c61d9d0e78440`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. It booted directly from SummerCart64 on the original NTSC
Expansion Pak console with four neutral ports and isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero changed verdicts,
46 changed timing rows and 101 changed observation rows. The #1157
signed timing decoder passed both generations. A separate cold run
of the original JRA1 selector passed all 160 visits. Two cold JRA2
runs passed all 192 visits each. Host tests completed 120 cases with
seven skips.

[Scoped qualification](graphics-scheduling.md#cpu-origin-sp-dma-progress)

## On-demand mapped RDP, CPU and SP arbitration

The integrated ROM is based on and displays `f7d9143`. Its SHA-256 is
`3b6103c75b0e3687c567b5405ea639774c1d63dcd71aaaf3fc728c86973fb91d`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The original NTSC console used direct SummerCart64 boot, an
Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. There were zero changed
verdicts, 44 changed timing rows and 96 changed observation rows
between cold and warm. Both #1157 traces retained their prior signed
hardware checks. The original #1487 selection completed 16 scored
and two warmup visits in a separate direct run. Host tests completed
120 cases with seven skips.

The ROM-indexed archive contains the transcripts, layout verification,
scope packets and both selected native replays.
[Scoped qualification](graphics-scheduling.md#cpu-and-sp-arbitration-during-a-mapped-textured-list)

## JRA3 CPU refill prefixes

The measured regular ROM displays `dc44f0a` and has SHA-256
`56727ae311451c3c9227a200bc008efc1d74d93f9621d97fca32292e830c70b1`.
It uses libdragon `e356bf3f56f7` with an empty build-time
exclusion list. A direct-boot SummerCart64 on an NTSC N64
with an Expansion Pak, four neutral ports and an isolated
4 Kbit EEPROM seed ran cold Default and same-boot warm
`ALL`. Both completed 1,086 rows with 417 exact matches,
145 timings in range, 300 observations, one expected fault
and 223 expected skips. All verdicts agreed by ID. The final
ROM changes the displayed revision in otherwise identical
loaded code and data. The 120-case host suite completed with
seven optional-seed skips.
[Scoped qualification](graphics-scheduling.md#cpu-refill-prefixes-after-the-early-tap)

## JRA4 CPU refill tails with later END offers held back

The regular ROM displays `587892c` and has SHA-256
`c562fec44379d765b2230812d6a13526940a8473a09f76ffa0fa20eebff09efa`.
It stacks on the qualified JRA3 scope at `078ac42e` and uses
libdragon `e356bf3f56f7` with an empty exclusion list.
Direct SummerCart64 used an original NTSC N64 with an Expansion
Pak, four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL both completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. All verdicts agreed
by ID, and the original #1157 signed timing checks passed for
both generations. The 120-case host suite had seven optional
seed skips.
[Scoped qualification](graphics-scheduling.md#cpu-refill-tails-with-later-rdp-offers-held-back)

## Short LoadBlock TMEM ownership

The scored ROM displays `700921b` and has SHA-256
`cd45c3d806e6b31085956fd97cb12d70d92d84ab7c8a107c58bc6d81bec62201`.
It is based on main `f7d9143d` and uses libdragon `e356bf3f56f7`
with an empty build-time exclusion list. SummerCart64 boots the
NTSC console directly with an Expansion Pak, four neutral
controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm ALL each pass 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. There are zero changed
verdicts and zero unexpected skips. Both pass #1141, #1464, #1465
and the separate #1157 signed timing checks. The host suite
completes 120 cases with seven optional skips.

Two independent cold boots pass all 504 TMS1 visits each. A
separate cold boot passes all 32 original #1467 visits.
[Scoped qualification](rdp-texture.md#short-loadblock-owner-and-counter-apertures)

## Reciprocal mixed-depth cadence and a fixed live-refresh aperture

The scored ROM displays `7c2beec` and has SHA-256
`9034fbf7aea5b5a3d65c576c38dd5bd0853a4b64eb33796080f98eff35aa4da1`.
It builds on the qualified DTP4 branch on main `f7d9143d` with
libdragon `e356bf3f56f7` and an empty exclusion list. Original hardware
used an NTSC N64, Expansion Pak, direct SummerCart64 boot, four neutral
controllers and an isolated 4 Kbit EEPROM seed.

The earlier candidate failed #1505 with short-refill bit `0x80` in
cold Default. Its warm ALL and both same-lease main batches passed.
Two scoped cold boots of that candidate measured an enabled-refresh
adjacent-interleaved spaced cost at the existing 1,280 Count lower
limit. The unchanged-main control measured 1,281 Count. The in-batch
diagnostic passed and left the specific failing cold arm unresolved.

The corrected NTSC short enabled-refresh arms anchor to an observed
RI bank transition. The final scoped RFS1 packet has 88 stream and
240 spacing arms, with live short visits opening 1,195–1,199 Count
after the edge. The at-limit control now measures 1,296–1,298 Count
with unchanged bounds. Both copied stream bodies are byte-identical
at their existing scratch indices.

The final cold Default and same-boot warm ALL each complete 1,086
rows, with 417 matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. All verdicts agree by
ID, including #1505, #1527 and the strict #1157 timing controls.
The host suite completes 120 cases with seven optional skips.
Two independent DTP5 runs pass 32 visits and both warmups each.
The original DTP4 selector passes 16 visits and both warmups
on a separate cold boot of the same build.
[Reciprocal placement qualification](graphics-scheduling.md#reciprocal-placement-with-mixed-depth-cadence)

## Mixed-depth cadence and the SI timing preflight

The scored ROM uses libdragon `e356bf3f56f7` with no build-time
exclusions, based on DTP3 at `b5040717` above main `f7d9143`.
Its SHA-256 is
`2ce9e7c5e1577a7d548e2c750df46391d0b23f9aecc4c2acaba106f59f612629`.

The initial build's cold batch skipped #531 with `0x402`, an
unsupported P2 INFO type. P2 responded in the surrounding rows and in
warm ALL. The same-lease main cold and warm batches both passed #531.
The timing fixture now confirms an unsupported type before skipping.
The original READ timing bands remain in use. The final build measures
43,709 and 43,699 Count on #531 in cold Default and warm ALL.

Both final batches completed all 1,086 rows with identical verdicts
and zero unexpected results. The strict RDP fetch timing checks pass
on both. All 120 host cases completed with seven optional skips.
The scoped [mixed-depth qualification](graphics-scheduling.md#mixed-depth-cadence-with-matched-coverage)
and the preserved DTP3 control use the same build.

## Long textured color and Z placement

The scored ROM displays `b4f4ad9` and has SHA-256
`2bec3b8484388d46e937c670ebfd6e93ebf30aceb37f24ced80d019bd06eba97`.
It extends the qualified DTP2 branch `cf0b4efc` on main
`f7d9143d`, with libdragon `e356bf3f56f7` and an empty build-time
exclusion list. SummerCart64 boots the NTSC Expansion Pak console
directly with four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL both pass all 1,086 rows with 417 exact
matches, 145 timings in range, 300 observations, one expected fault
and 223 expected skips. There are zero changed verdicts and zero
unexpected skips. Both batches also pass #1141, the original
paced-load controls and the separate #1157 signed timing checks.
The host suite completes 120 cases with seven optional skips.

Two independent cold DTP3 runs each pass all 64 visits and two
warmups. The original DTP2 selector passes its separate cold
32-visit control and two warmups.
[Scoped qualification](graphics-scheduling.md#reciprocal-color-and-z-placement-in-the-long-textured-tail)

## First-half resident texture in the long post-SP tail

The scored ROM displays `40cefb3` and has SHA-256
`d125add5309d57e78f28b93ced5869f82182bd6fa65bd9b16fb1fc08b4a3de29`.
It extends the qualified DTP1 scope on `f7d9143d` and
uses libdragon `e356bf3f56f7` with an empty build-time
exclusion list. An original NTSC N64 with Expansion Pak
booted directly from SummerCart64 using four neutral
ports and an isolated 4 Kbit EEPROM seed.

Cold Default and warm ALL each completed all 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. The verdicts agree
by ID. Both batches passed #1141 and the independent #1157
signed timing checks. The 120 host cases completed with
seven optional skips. The two DTP2 cold boots and separate
cold boots of the original and DTP1 selectors each passed
all 32 visits and both warmups.

[Scoped qualification](graphics-scheduling.md#first-half-resident-texture-in-the-long-post-sp-tail)

## On-demand long texture-preload and depth crossover

The integrated ROM displays `7ebceb6` and is based on `f7d9143`.
Its SHA-256 is
`eae3f7a872354f1efececf5fac1abe34235ac01b5de64ccf28f6977cc2eb92f8`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The original NTSC Expansion Pak console booted directly from
SummerCart64 with four neutral ports and isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero changed verdicts,
47 changed timing rows and 97 changed observations. Both generations
passed #1141 and held the #1157 timing bands. The original #1486
selector passed its 32 visits and two warmups. Both fixed-record
DTP1 boots passed all 32 scored visits and two warmups each.
Host tests completed 120 cases with seven skips.

[Depth and texture-preload qualification](graphics-scheduling.md#long-preloaded-texture-crossover)

## Zero-width edge service by height

The integrated ROM displays `a561de1` on main `f7d9143d` and has
SHA-256 `1b2758b4d3923294a353184e3b16fa7d81f24aa3715325c9bb1eb5e1079cf9f8`.
It uses libdragon `e356bf3f56f7` with no exclusions. The direct
SummerCart64 boot used an NTSC N64, Expansion Pak, four neutral
controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. The suites had zero verdict
changes, 50 changed timing rows and 95 changed observations. The
original stopped-VI #1140 and #1157 timing checks passed in both
batches. Host tests ran 120 cases with seven skips.

Both [ZWE1 cold scopes](rdp-raster.md#zero-width-edge-service-by-height)
passed all 48 arms. A separate same-build BVS1 direct cold boot passed
all 16 arms. The archive keyed by the integrated ROM retains the
exact scoped builds, raw physical and native packets and suite logs.

## Compare-only Z blending under AA0 scanout

The unconfigured ROM displays `f650719` on main `f7d9143d`
and has SHA-256
`b00eee0f259e0b7f73c14c61597b1fa5d3de15250b39dac24e2bfb5e81dfc6c8`.
It uses libdragon `e356bf3f56f7` with no exclusions.
Direct SummerCart64 boot used an NTSC N64, Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed
1,086 rows with 417 matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips.
There were zero verdict changes, 43 changed timing rows
and 101 changed observations. The stopped-VI #1140 row
matched and the #1157 timing bands passed in both batches.
Host tests ran 120 cases with seven skips.

Both [BVS1 cold scopes](rdp-raster.md#compare-only-z-blending-under-aa0-scanout)
passed all 16 arms. The archive keyed by the unconfigured
ROM SHA-256 retains the scoped ROM, firmware and reference
build identities, raw packets, decoder and suite reports.

## Shaded 0D image-read and Z under AA0 scanout

The unconfigured ROM displays `5636727` on main `f7d9143d`
with the #1140 scanout scope. Its SHA-256 is
`28e4336af14c2b3ce55026f18d4766781e37a2107a093061131c2bb863df72ed`.
It uses libdragon `e356bf3f56f7` with no exclusions.
Direct SummerCart64 boot used an NTSC N64, Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and warm `ALL` each completed 1,086 rows with
zero verdict changes. There were 45 changed timing rows and
97 changed observations. The #1157 timing bands passed
both batches. Host tests ran 120 cases with seven skips.

Both [shaded cold scopes](graphics-scheduling.md#shaded-0d-image-read-and-z-under-aa0-scanout)
passed all 48 visits. The original blank far-clear #1433
profile passed 48 visits on a separate cold boot. The #1140
AA0 holdout passed all 16 arms on the combined build, and
the stopped-VI #1140 row matched in both integrated batches.
The archive keyed by the unconfigured ROM SHA-256 retains
the scoped ROMs, layout verification, raw and decoded packets,
and exact selected emulator receipts.

## Compare-only Z blending under AA0 scanout

The unconfigured ROM displays `f650719` on main `f7d9143d`
and has SHA-256
`b00eee0f259e0b7f73c14c61597b1fa5d3de15250b39dac24e2bfb5e81dfc6c8`.
It uses libdragon `e356bf3f56f7` with no exclusions.
Direct SummerCart64 boot used an NTSC N64, Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed
1,086 rows with 417 matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips.
There were zero verdict changes, 43 changed timing rows
and 101 changed observations. The stopped-VI #1140 row
matched and the #1157 timing bands passed in both batches.
Host tests ran 120 cases with seven skips.

Both [BVS1 cold scopes](rdp-raster.md#compare-only-z-blending-under-aa0-scanout)
passed all 16 arms. The archive keyed by the unconfigured
ROM SHA-256 retains the scoped ROM, firmware and reference
build identities, raw packets, decoder and suite reports.

## On-demand texture-source row history

The integrated ROM displays `709ddd1` and is based on `f7d9143`.
Its SHA-256 is
`4a74c59c7400185f04bb2d72f40a2e1408c3cc4a1c6fae308008d5b2b8dc9440`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. The original NTSC Expansion Pak console booted directly from
SummerCart64 with four neutral ports and isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero changed verdicts,
46 changed timing rows and 102 changed observations. #1464 and #1465
matched in both batches and #1157 retained its signed timing bands.
Cold selector zero of #1483 passed all 32 scored and two warmup visits.
Both TRH1 boots passed all 32 visits. Host tests completed 120 cases
with seven skips.

[Texture-source row qualification](graphics-scheduling.md#texture-source-row-history-before-a-common-suffix)

## Long post-SP depth-history alias

The integrated ROM displays `29a2ebf`, is based on `f7d9143` and has
SHA-256 `703e8da4a687709dd54449c45a538bd7366c158983ffcd353e896f291a3f23b4`.
It was built with libdragon `e356bf3f56f7` and an empty build-time
exclusion list. An original NTSC N64 with an Expansion Pak booted it
directly from SummerCart64 with four neutral controllers and an isolated
4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. The host suite
ran 120 cases with seven skips. Two independent cold boots of the
mailbox ROM passed all 32 measured visits and both warmups. A separate
cold boot passed all original #1486 timing checks. The
[scoped qualification](graphics-scheduling.md#gpu-color-writes-across-the-depth-buffer)
retains signed timing and pinned native comparisons.

## Retained lower RDP successor END extensions

The integrated ROM displays `a3bf465`, is based on `f7d9143` and has
SHA-256 `8acf043973687fd6131dfcd660488c542c6a3370cb50a24176ca06ce5bc1a627`.
It was built with libdragon `e356bf3f56f7` and an empty build-time
exclusion list. An original NTSC N64 with an Expansion Pak booted it
directly from SummerCart64 with four neutral controllers and an isolated
4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. Original #1163
reported `MATCH` and its host chronology checker passed all eight visits
in each generation. The host suite completed 120 cases with seven skips.

Two independent cold boots of the RSE1 mailbox ROM passed all 12 visits
per boot. See the [scoped chronology and native comparison](rdp-commands.md#end-only-updates-of-a-retained-lower-successor)
for the signed offer brackets and the separate publication witnesses.

## Explicit I-cache fill service and refill guard placement

The scored integrated ROM is
`25d8676b18247473ef0520955cd6a14c62b6b5eff784461375421ec01aad486b`.
It uses main `f7d9143`, libdragon `e356bf3f56f7` and an empty
build-time exclusion list. Cold Default and same-boot warm `ALL` on
direct SummerCart64 NTSC each completed 1,087 rows with 417 exact
matches, 145 timings in range, 300 observations, one expected fault
and 224 expected skips. #1528 is on demand. #1157 passed both
original timing checks. Host checks ran 120 tests with seven skips.

The initial Fill I integration exposed #1505's short-stream timing
flag on cold Default. Same-lease main and the initial warm run passed.
The linked refresh-restoration word had moved from physical `0627F8`
to `062838` across a 2 KiB address boundary. The revised build keeps
that word at scratch address `1A67F8`, with the original within-page
offset. It initializes the word before the fixture can pause refresh.
The assembly timing loops and timing bands are unchanged.

Standalone raw captures of main, the initial candidate and the fixed
build passed all 88 stream and 240 spacing arms. The fixed build also
passed the 96 #1527 refresh visits. The original failing startup batch
exposes the aggregate short-stream flag. The targeted reruns do not
identify which initial sample crossed its band. The archive retains
both full gates and the three runner layout disassemblies.

[Fill I qualification](cpu.md#explicit-i-cache-fill-service)

## D-cache TLB aliases and the reverse RDP placement cut

The acceptance ROM is based on `f7d9143d` and has SHA-256
`91cef53eb7729177d06a1fedc87cc1e3283a13178af39c915ef32ae933c38d8d`.
It uses libdragon `e356bf3f56f7`, without build-time exclusions.
Original NTSC hardware used an Expansion Pak, direct SummerCart64,
four neutral ports and an isolated 4 Kbit EEPROM seed.

The first integrated ROM's only cold difference was #1160's reverse
16-row color placement. The CURRENT bracket was −1,757…−1,674 Count
inside its original band. Raw DP straddled the −600 lower
cutoff at −617…−573 Count. The warm capture returned −296…−253 for
raw DP. The main controls returned −442…−400 cold and −350…−307
warm. The DP-after-CURRENT contrast stayed similar across the four
captures. The draw, guard and interrupt observations matched.

The correction retains the initial observation and allows one fresh
color/base pair in reverse order if only that lower raw DP bound is
straddled and CURRENT is in band. The fresh pair must pass the full
original timing and functional checks. USB exports its raw brackets
when the retry is used.

Cold Default and same-boot warm `ALL` each completed 1,087 rows with
417 matches, 145 timings in range, 300 observations, one expected
fault and 224 expected skips. All shared verdicts match current main.
The final #1160 raw DP brackets were −227…−184 and −258…−215 Count,
so neither final run needed the retry. The #1157 signed timing checks
passed in both runs. The host suite ran 120 tests with seven skips and
no failures. The final scope matched in 96 arms on each independent
cold boot and on both exact reference stacks.

[Scoped alias results](memory.md#cacheable-tlb-aliases-with-different-virtual-bit-12)

## Reserved KSU data-load recovery

The landing ROM displays `ac846de`, is based on `f7d9143d`, and has
SHA-256 `a59dc8d67d302b889f77725640644992479c07ed268da756ecc665fa123a6758`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
An original NTSC N64 with an Expansion Pak booted it directly from
SummerCart64 with four neutral ports and an isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,087 rows.
Both report 418 matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. All outcomes agree by ID.
The #1157 signed timing check passed in each batch. The host suite ran
120 tests with seven skips and no failures.

Two independent cold scope boots returned the expected data fault and
recovered. The original handoff's exact ares and Mupen64Plus stacks
passed the same scoped ROM. The archive keyed by the landing ROM
SHA-256 retains the raw packets, ELF, ROMs and complete USB transcripts.

[Scoped exception and restore results](cpu.md#reserved-ksu-on-a-cached-data-load)

## Cached SP word stores and original cold issuer setup

The scored ROM displays `fccb0af` and has SHA-256
`46e057467c0e10d79a25f0d88e778e8d6e6e8a3e451ea56e0888a3719d542208`.
It is based on main `f7d9143d` with libdragon `e356bf3f56f7`
and an empty build-time exclusion list. The original NTSC N64
used an Expansion Pak, direct SummerCart64 boot, four neutral
controller ports and an isolated 4 Kbit EEPROM seed.

The legacy #1492 selector timed out while preparing quiet video
on both the first candidate and unchanged main. Each cold mailbox
reported the same setup result with no SCI1 payload. The corrected
legacy scope explicitly programs NTSC sync timing before crossing
the empty field. It passes all 144 visits and returns +98 to +99
Count for cached 32-store pairs and +338 to +341 for 96-store
pairs. The original installed bodies and timing bands still apply.

An earlier warm ALL exposed the #1431 device-entry result and a
#1157 final cursor excursion. Unchanged main passed both batches
under the same lease. The #1431 control waits for inherited
activity to settle before the empty VI fields. In the #1157
miss, the active cursor advanced by 160 bytes and the idle
cursor stayed fixed across the last END. The signed difference
moved from −1,648 before the offer to −1,488 after it, with
intersection at 67,599–67,612 Count for the after-cursor reads.
The new retry requires that transition and a failure confined
to the final cursor grade. It keeps the original brackets,
repeats the two draw visits on the same learned schedule, and
uses the original bounds on the new pair. Both final batches
meet the cursor bounds on their first draw pairs.

Two independent cold runs pass all 1,536 SWB1 visits each. The
hardware packets, full signed sweep, pinned native receipts and
exact source are stored with the scored ROM.
[SP burst qualification](memory-map.md#posted-sp-word-store-burst-timing)

Cold Default and same-boot warm ALL each complete all 1,086 rows,
with 417 matches, 145 timings in range, 300 observations, one
expected fault and 223 expected skips. Both batches pass the strict
#1157 timing comparisons. The host suite completes 120 tests with
seven optional skips.

## SI RD64B short result copy

The unconfigured ROM displays `7861bf3` on main `f7d9143d`
with the SST2 prerequisite. Its SHA-256 is
`a029e4665b605604903cf7d6bf0a8b46d3c950d3860275543ed919d20b424354`.
The build uses libdragon `e356bf3f56f7` with no exclusions.
Direct SummerCart64 boot used an original NTSC N64 with
an Expansion Pak, four neutral controllers, and an isolated
4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086
rows with 417 matches, 145 timings in range, 300 observations,
one expected fault, and 223 expected skips. There were zero
verdict changes, 39 changed timing rows, and 100 changed
observations. The #1157 timing bands passed in both batches.
Host tests ran 120 cases with seven skips.

Both [SST3 cold scope runs](si.md#repeated-rd64b-with-a-short-cpu-copy)
passed all 144 visits. A separate cold boot of the existing
SST2 selector passed all 288. The archive keyed by the
unconfigured ROM SHA-256 contains both scoped ROMs, raw
scope packets, ELF and exact emulator receipts.

## SI RD64B ordinal and idle dwell

The unconfigured ROM displays `e8daa5c` on main `f7d9143d`
and has SHA-256
`8052293aca96889b5fea4a43bf5d513c0b2a1446c7955f66a0fd3174b4eb59e6`.
It uses libdragon `e356bf3f56f7` with no exclusions.
Direct SummerCart64 boot used an original NTSC N64 with an
Expansion Pak, an isolated 4 Kbit EEPROM image and four neutral
ports with the approved 900-cycle receiver setting.

Cold Default and the same-boot warm `ALL` each reported 1,086
rows with 417 matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. There were no
unexpected results or changed verdicts. The batches differed
in 46 timing rows and 102 observations. The #1157 timing
bands passed in both batches. Host tests ran 120 cases with
seven skips.

Both [SST2 cold scope runs](si.md#repeated-rd64b-idle-dwell)
passed 288 visits and the fresh SST1 control passed 14.
The archived SST1 scratch image matches the candidate image
byte for byte. The validation archive is keyed by the unconfigured
ROM SHA-256 and retains the scope ROMs, raw wire frames,
native receipts and paired timing contrasts.

## Steady SI RD64B streaming

The unconfigured ROM displays `f7d9143` and has SHA-256
`e9c392b9123bdfbb6ddc87771f09081340c7f208f8025d7573d6ece9a9287570`.
It uses libdragon `e356bf3f56f7` with the build-time exclusion list empty.
An original NTSC N64 with an Expansion Pak booted it from SummerCart64 in
ROM-direct mode with four neutral controllers and an isolated 4 Kbit
EEPROM seed.

Cold Default and the same-boot warm `ALL` each completed 1,086 rows with
417 matches, 145 timings in range, 300 observations, one expected fault,
and 223 expected skips. There were no changed verdicts. The two batches
differ in 41 timing rows and 100 observations. The normal rapid-read
and publication/reset cases #551–558 matched on both batches. There
were no unexpected results, so the gate skipped booting the prepared
main ROM. Host tests ran 120 cases with seven skips.

The two independently cold-booted [SST1 scope captures](si.md#steady-rd64b-streaming)
passed all 14 arms each. The archive under the unconfigured ROM's SHA-256
contains the exact tested ROMs, ELF and instruction-layout checks, cold and
warm transcripts, and the raw scope packets with the signed comparison.

## Posted PIF data-read return aperture

The integrated ROM displays `1edea23`, is based on `f7d9143` and has
SHA-256 `dec8aa413bdd80fc6e032da923a5d8a48d14668c6fc110d9e304d47a2ccc6bcc`.
It was built with libdragon `e356bf3f56f7` and an empty build-time
exclusion list. An original NTSC N64 with an Expansion Pak booted it
directly from SummerCart64 with four neutral controllers and an isolated
4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. #1266 matched
in both generations. The host suite ran 120 cases with seven skips.
Two independent cold boots of the mailbox ROM passed all 42 version 5
arms. The [scoped qualification](si.md#posted-pif-data-read-return-aperture)
retains the signed timing and exact native comparisons.


## AIS2 empty-FIFO divider and bit-19 readout

The scored ROM displays `501f708` on main base `f7d9143d`
with the qualified AIS1 fixture at `cca56a57`. Its SHA-256 is
`758767edfc650ad147baae0dc034285266132b8427c7f5ab7aa3b0858d116a8e`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list.
The original NTSC N64 uses direct SummerCart64 boot, an
Expansion Pak, four neutral ports and an isolated 4 Kbit seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows
with 417 exact matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. All verdicts agreed
by ID and both #1157 timing checks passed. Host tests ran 120
cases with seven skips. The new AIS2 scope passed two direct
cold boots and AIS1 passed a separate same-build cold boot.

[AIS2 raw captures and comparisons](ai.md#divider-and-bitrate-readout-with-an-empty-fifo)

## Idle AI_STATUS readback

The unconfigured ROM displays `6300145` on main `f7d9143d`
and has SHA-256
`bece3d3d34c9b2251741192acb73c430a45ffac9bf243b7fe562c034f72dbfc4`.
It uses libdragon `e356bf3f56f7` with no exclusions. The
console used SummerCart64 direct boot, NTSC, an Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows.
Each had 417 matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. There were zero
verdict changes, 43 changed timing rows and 97 changed
observations. The #1157 timing bands passed both batches,
and #128 reported `01180000` in both. Host tests ran 120
cases with seven skips.

Both [AIS1 cold scope runs](ai.md#idle-ai_status-readback)
passed all 140 brackets. The validation archive keyed by the
unconfigured ROM's SHA-256 retains the exact timed inputs,
console packets, legacy controls and pinned native receipts.

## Idle AI refill across a scanline

The integrated ROM displays `83a29df` and includes the AIG1 and AIF1
prerequisites on `f7d9143d`. Its SHA-256 is
`f06e2d59e5bc99d294f24dc9acc753975913922edd5e0815b8f743bc156ac797`.
The SDK pin is `e356bf3f56f7` with no test exclusions. Qualification
used direct SummerCart64 boot, the original NTSC N64 with an Expansion
Pak, four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows,
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero verdict changes,
42 changed timing rows and 98 changed observations. #1402 passed in
both batches. Host tests ran 120 cases with seven skips.

Two independent [AIF2 cold scopes](ai.md#idle-refill-across-a-scanline)
passed 88 visits per boot. The original AIF1 selector passed 216 visits
on a separate cold boot. The archive named by the integrated ROM SHA-256
contains the exact scoped ROMs, captures, gate transcripts and signed
native comparisons.

## Idle AI refill waveform

The integrated ROM displays `a352886` on main `f7d9143d` and has
SHA-256 `9db6feba2185e63460de306d5ca8b49132d9cce01f0dd4fddd9837f162d2859c`.
The libdragon pin is `e356bf3f56f7` with no test exclusions.
The direct SummerCart64 boot used an NTSC N64, Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` completed 1,086 rows each
with 417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. There were zero verdict changes, 44
changed timing rows and 101 changed observations. The original
#1402 and independent #1157 timing checks passed in both batches.
Host tests ran 120 cases with seven skips.

Two independent [AIF1 cold scopes](ai.md#opening-len-and-the-first-two-refill-beats)
passed all 216 visits per boot. A separate cold boot of the same-build
AIG1 selector passed all 12 visits. The archive named by the integrated
ROM SHA-256 retains the captured packets, gate transcripts and signed
native comparisons.

## AI promotion during paced graphics

The scored ROM displays `8692bd7`, is based on `f7d9143d` and has
SHA-256 `f739edcc304118b77c71a65bb5916290018c8f11277dac58ec60ec237a887629`.
It was built with libdragon `e356bf3f56f7` and an empty build-time
exclusion list. Direct SummerCart64 boot used an original NTSC N64
with an Expansion Pak, four neutral controller ports and an isolated
4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. #1402 passed
in both batches, and the independent #1157 decoder passed both timing
checks. The host suite ran 120 tests with seven skips.

[AI scope and physical comparisons](ai.md#first-fifo-promotion-during-paced-graphics)

## Short-DMA SP_PC observations

The integrated ROM displays `a71cc70` and has SHA-256
`a550f9813d31a68385981fa7c73ff3f0ab0dd8ccea7a891e21134246cf3515d1`.
It was built from main `f7d9143d` with libdragon `e356bf3f56f7` and
empty exclusions. The original NTSC Expansion Pak console booted
directly through SummerCart64 with four neutral ports and an isolated
EEPROM seed.

Cold Default and same-boot warm ALL each produced 1,086 rows with 417
matches, 145 timings in range, 300 observations, one expected fault
and 223 expected skips. All verdicts agreed by ID. Both batches also
passed the #1157 timing and #1163 chronology checks. Host tests ran
120 cases with seven skips.

The SPC1 profile passed all 2,160 visits in each of two independent
cold boots. The same-build SDB1 profile passed all 1,872 visits on a
third cold boot. The #1508 legacy overlay prefix retains its bytes
apart from the table pointer to the new dispatcher. Its CPU sampler
and original RSP template retain their linked addresses.

[Original-console and native comparisons](rsp-dma.md#cpu-sp_pc-readback-while-running-and-at-break)

## Manual RDRAM word placement

The integrated ROM was built from `9cd8f900` with libdragon
`e356bf3f56f7` and empty exclusions. Its SHA-256 is
`c7bb6314aac4e4063ab314ed6f4750393e43c5cbcdf6f8947618f2ec5f568e6a`.
Direct SummerCart64 used the NTSC Expansion Pak console, four neutral
ports and the isolated EEPROM seed.

Cold Default and same-boot warm ALL each completed 1,086 rows with
417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID. Both reports
passed the #1157 timing and #1163 chronology checks. The #1505 and
#1527 verdicts were unchanged. The 120 host tests completed with
seven skips.

The existing installed observer instructions and the complete
`sp_probes` overlay have the same bytes as the qualified load-width
build. The new stackless observer uses the original LW PC. The RMP1
scope completed all 896 visits on each of two direct cold boots.
The linked RMW1 and RMM2 scopes also completed all 640 and 252
respective holdout visits on independent cold boots.

[Manual-current placement results](memory-map.md#weak-current-word-placement-and-access-history)

## Manual RDRAM load widths

The integrated ROM displays `7fb74a3` and has SHA-256
`80a6aa24d7de804d49e919af0a0c0ac96c65be4ac195047d753c0dbbe1743354`.
It was built on `f7d9143d` with libdragon `e356bf3f56f7`
and an empty exclusion list. Direct SummerCart64 used the NTSC
Expansion Pak console, four neutral ports and the isolated EEPROM.

Cold Default and warm ALL on that ROM each completed 1,086 rows with
417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. Outcomes agreed by ID. The #1157
timing and #1163 chronology checks passed in both reports.

The scout build had a cold #1505 short-refill timing failure
(`0x80`) and matched on the warm run. Same-lease main passed both
runs. The original scope selection moved resident targets in its
overlay by 32 bytes. Using profile 5 preserves the entire
`sp_probes` overlay from main byte for byte. #1505 and the
independent #1527 matched in both final reports with their existing
bands. The archived scouts and overlay digests retain the
comparison. The on-demand load-width scope completed all 640
visits on two independent cold boots.

[Manual read-width results](memory-map.md#single-load-widths-under-manual-rdram-current)

## Default RDP ownership, SP BREAK and refresh checks

The landing ROM displays `74849bd`, is based on `bd48f95` and has
SHA-256 `176ef878fed5a2c064361178f6dec9957f3d6e66c9a8cf4c36d648f883d76f0c`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 boot used an original NTSC N64 with an Expansion Pak,
four neutral controller ports and an isolated 4 Kbit EEPROM seed.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 exact matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All verdicts agreed by ID, including
#380, #1505 and all four additions. All 120 host tests passed.

The first rebased ROM exposed a #380 construction miss at 8,010 Count
cold and 8,009 warm against the 8,000-Count upper limit. Same-lease main
controls passed. The arithmetic-only and aligned-writer trials also
missed. Priming 16 cache lines before the timed run brought the first
active arm to 7,495 Count in both final batches with the original
writer and bounds. The first primed candidate passed #380 and reported
#1505 short-refill timing bit `0x80` in warm `ALL`. The final revision
uses independent entry points for #1505 and #1527. Both matched throughout
the final gate with their existing timing bands. The validation archives
retain the superseded receipts and the same-setup main comparisons.

### Initial qualification before the rebase

The candidate is based on `be50605` and uses libdragon `e356bf3f56f7`
with an empty build-time exclusion list. The scored ROM SHA-256 is
`0d6230fa57ff9724016d5d054f8a05e4797039ae274f90d8218e6428e4993e89`.
An original NTSC N64 with an Expansion Pak booted it directly from
SummerCart64 with four neutral controllers and an isolated 4 Kbit
EEPROM seed.

Cold startup and warm `ALL` each reported 1,086 rows. IDs 1163 and
1525–1527 reported `MATCH` in both batches. All results agreed by ID,
with zero failures or unexpected skips.

A second cold boot, two warm `ALL` reruns and shuffles with seeds
1, 3735928559 and 1 reproduced every verdict. Standalone runs of all
four rows passed. The host decoders verified #1163's interrupt and
paint chronology and the complete #1525–1527 packets, which contain
8, 180 and 96 visits respectively. Host tests ran 111 cases with three
skips. The validation archive is keyed by the scored ROM SHA-256.

[Coverage and fixture details](../coverage.md)

## EEPROM cartridge swap after the optical output landing

The candidate `1feb2179` was built on main `bd48f956` with libdragon
`e356bf3f56f7` and an empty build-time exclusion list. Its ROM SHA-256 is
`25d0ac205d48f6ee6f544f2bef0f7f6681c39408964337a1709824f7d92d632a`.
The original NTSC N64 used an Expansion Pak, direct SummerCart64 boot,
four neutral controller responders at 900 cycles, and an isolated 4 Kbit
EEPROM seed.

Cold startup and warm `ALL` each reported 1,089 rows with 413 exact matches,
145 timings in range, 300 observations, one expected fault, and 230 expected
skips. Both runs had zero failures and zero unexpected skips. Their outcomes
matched by test ID. #588 detected 64 EEPROM blocks, #589 took 42,576 and
42,529 Count, and #590 completed verified writeback in 78,024 and 78,098
Count, respectively. The gate skipped booting the prepared main control.

The validation archive under the candidate ROM hash contains both ROMs,
the EEPROM seed, the complete USB transcripts, and the checked result.

## Packed optical reports and USB progress

The scored candidate displays `ad68df7` and has SHA-256
`fb46269635935b211a9d96d335508f9cdcfd2a20e8350027ec4e51ffb4da9b7b`.
It was rebased onto `be50605` and built with libdragon `e356bf3f56f7`
and an empty build-time exclusion list. The original NTSC N64 used an
Expansion Pak, direct SummerCart64 boot, four neutral controllers with
the approved receiver at 900 cycles, and an isolated 4 Kbit EEPROM seed.
The prepared main ROM has SHA-256
`ec6d15ee69f5093fe5f4900a27a8fa1fbb1c18c2d1e12ef56a6f3ca5ac093937`.

Cold startup and same-boot warm `ALL` each completed 1,082 rows with
413 exact matches, 145 timings in range, 300 observations, one expected
fault, and 223 expected skips. Both batches had zero failures and zero
unexpected skips, so the gate skipped booting main. At #1025, the
separated-minus-independent upper bound in the previously affected
tight-poll arm was 34 Count cold and 33 Count warm against the existing
96-Count limit. A separate pre-rebase control moved only the trial table
away from the stack's data-cache indices. It narrowed the two affected
windows from 101 and 85 Count to 34 and 33 Count using the original
polling instructions. The landed observer keeps its running timestamp
and DMA flags in registers until polling finishes.

All 120 host tests passed. The video decoder recovered and verified all
108 pages from the archived capture. The warm USB framebuffer summary
matched the batch counts, its packed hue screen matched all 140 rows on
pages 43–56, and the `RUN 24` detail matched the timing row in generation
3. The verifier checked the native pixels and the 2× screenshots.

The validation archive under the candidate SHA-256 contains the exact
tested ROM, the prepared main ROM, the complete reports, and the native
and scaled framebuffers with their checksums.

## Cached refill after one RSP source beat

The unconfigured WIR1 build on main `bd48f956` has SHA-256
`30941e78c081464adf452812e49833d547789efd8130fafd779372300f66a489`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
On the original NTSC N64 with an Expansion Pak, direct
SummerCart64 boot used four neutral ports with the 900-cycle
receiver and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each completed 1,082 rows with
zero failures, unexpected skips or changed verdicts.
Fifty-one timing rows and 99 observations varied between
the batches. Both independent cold WIR1 boots passed all
48 visits. The existing wide IMEM sampler images through
WIA1 compare byte for byte with their qualified ELF.
The new demand and its Count and dependent-consumer
instructions fit in one line at the fixed scratch address.
Host checks ran 120 tests with seven skips.

[Scoped captures and signed timing results](graphics-scheduling.md#cached-refill-after-one-rsp-source-beat)

## Queued AI and wide IMEM DMA at one cached refill

The unconfigured WIA1 build has SHA-256
`248f907da4a5432e51f04ce6a5d132f27bb6ef2efd371751f83b0d2212978f2d`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral
ports with the approved 900-cycle receiver, and the isolated
4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows without
verdict changes, failures, or unexpected skips. Fifty-four timing
rows and 105 observations varied. Both cold WIA1 scopes passed
320 visits. The wide IMEM RSP program and original CPU sampler
images, including WIS2 and WIX2, remain byte-identical. The new
sampler's Count, LW and dependent consumer fit in one I-cache
line at the fixed installed address. Host checks ran 111 tests
with three skips.

[Cold scoped captures and signed timing comparisons](graphics-scheduling.md#queued-ai-and-wide-imem-dma-at-one-cached-refill)

## Fixed-scratch RDP opening timing

The ROM built from `1c91783` on main `813c0e6` has SHA-256
`8d1c44c90b7450885e5786c55e179d87064d5bee1083cf744ec87740de06aa59`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion list.
The original NTSC N64 used an Expansion Pak, direct SummerCart64 boot,
four neutral controller ports with the approved receiver at 900 cycles,
and an isolated 4 Kbit EEPROM seed.

Cold startup and same-boot warm `ALL` each completed 1,082 rows with
413 exact matches, 145 timings in range, 300 observations, one expected
fault, and 223 expected skips. Both batches had zero failures and zero
unexpected skips. #1153, #1157, and #1505 matched in both batches, and
the #1157 decoder verified the original timing bounds on both traces.
The gate skipped booting the prepared main control after both passes.
Host checks ran 111 tests with three skips.

The validation archive under the candidate SHA-256 contains the exact
tested ROM, the prepared main ROM, both full console reports, the
decoded #1157 traces, and the build and receiver provenance.

[RDP measurement](../rdp.md#command-fetch-and-raster-work-under-the-same-sp-dma) · [Placement guide](../development.md#timing-sensitive-code-and-scratch)

## Wide IMEM single-read cursor sweep

The unconfigured scored ROM has SHA-256
`57469596820c877352f7ce10e2cc48d9b70785c0fd7bd2c863680c176d4519bf`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Fifty-four timing rows and 111 observations
varied. Two independent cold WIS2 runs passed all 372 visits
each. The installed CPU sampler and the original resident
RSP program retain their WIS1 machine words. Host checks ran
111 tests with three skips.

[Cursor progress, page crossing and IP2 brackets](graphics-scheduling.md#wide-imem-single-read-cursor-sweep)

## Wide IMEM with one cached CPU demand

The unconfigured scored ROM has SHA-256
`9367a2acf12896956b8692a1daba3d2eaa4e1674802695cbac988119aebff451`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Fifty-eight timing rows and 107 observations
varied. Two independent cold WIS1 runs passed 320 visits apiece.
A separate cold WIC4 run on the same build passed 200 visits.
The original resident RSP program and its WIO1, WIC1/WIC2 and
WIC3/WIC4 CPU sampler templates retain their qualified machine
words. Host checks ran 111 tests with three skips.

[Single-demand apertures and signed comparisons](graphics-scheduling.md#wide-imem-with-one-cached-cpu-demand)

## Wide IMEM with per-access close timing

The unconfigured scored ROM has SHA-256
`8c6131bdaba73c626d06f5630f5d76e12c1fe26c825d16893e033fca5408fb42`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Forty-eight timing rows and 111 observations varied.
Two independent cold WIC4 runs passed 200 visits each. The original
WIC3 selector passed 200 visits on a separate cold boot of the same
build. The installed demand PC remains `802721F4`. Each recorder uses
the same compiled sampler with one delay-slot word patched for WIC4.
Host checks ran 111 tests with three skips.

[Individual close intervals and opening control](graphics-scheduling.md#wide-imem-with-per-access-close-timing)

## Wide IMEM with a faster cache cadence

The unconfigured scored ROM has SHA-256
`0917a2295aa775745d1e63fc61bc4b4a09be48eb49b8a841fea6d0bfed5441f5`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Forty-nine timing rows and 108 observations varied.
Two independent cold WIC3 runs passed 200 visits each. The original
WIC2 selector passed 136 visits on the same build. The resident
RSP issuer and the WIO1 and WIC2 sampler templates retain their
qualified machine words. Host checks ran 111 tests with three skips.

[Actual openings and native cache-event gaps](graphics-scheduling.md#wide-imem-with-a-faster-cache-cadence)

## Wide IMEM with cached write allocation

The unconfigured scored ROM has SHA-256
`ae562eac31693b5a94844058553f7a15d69a7dc3db6baa04a04e4fdfb1a02cb6`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each completed 1,082 rows with zero
changed verdicts. Fifty-one timing rows and 106 observations varied.
Both independent cold WIC2 runs passed 136 visits. A separate cold
WIC1 run on the same build passed 88 visits. The resident issuer
and WIO1 and WIC1 sampler templates retain their qualified instruction
words. Host checks ran 111 tests with three skips.

[Write-allocate and load-refill comparisons](graphics-scheduling.md#wide-imem-with-cached-write-allocation)

## Wide IMEM with cached CPU data accesses

The unconfigured scored ROM has SHA-256
`5df894816f7fde685f139819eeb59d7a782a3c1fccd15e2be9df55fa539b59f3`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
The direct SummerCart64 run used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each completed 1,082 rows with no failures
or changed verdicts. Fifty timing rows and 111 observations varied.
Two independently cold WIC1 scopes passed 88 visits each. WIO1 passed
all 56 visits in a separate cold boot on the same build. The WIM1
resident issuer and WIO1 sampler instruction words match the previous
qualification. Host checks ran 111 tests with three skips.

[Cache and interrupt comparisons](graphics-scheduling.md#wide-imem-with-cached-cpu-data-accesses)

## Wide IMEM register-only observer

The unconfigured scored ROM has SHA-256
`aaf23df00088e0af56b04963bde458ceaf9aa4ce6b7581dd8dfbe8f3c649be21`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions. The
direct SummerCart64 run used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each passed 1,082 rows with zero changed
verdicts, including 51 timing rows and 108 observations whose samples
varied. Both independently cold WIO1 scopes passed all 56 visits.
The original WIM1 scope passed 32 visits in a separate cold run on the
same build. The RSP issuer bytes are identical to the original
qualification. Host checks ran 111 tests with three skips.

[Register-only and logging observer comparisons](graphics-scheduling.md#wide-imem-register-only-observer)

## Single-row wide IMEM progress

The unconfigured scored ROM displays `813c0e6` and has SHA-256
`6aa6331f470b85b59a26ddf10801ad1cdd2fc715c1507d2c701240dba3fde937`.
It uses pinned libdragon `e356bf3f56f7` with an empty exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each passed 1,082 rows with zero changed
verdicts. Two independent cold WIM1 runs passed 32 visits each. A
separate cold run passed all 12 original #1434 serial DMA and
predecessor controls. The original linked RSP code is byte-identical.
The original CPU routine retains its address and has two GP-relative
state relocations. Host checks ran 111 tests with three skips.

[Wide-row offer, cursor and retirement brackets](graphics-scheduling.md#single-row-wide-imem-progress)


## Startup SI reset with an addressed absent port

The scored ROM displays `528d6ea` and has SHA-256
`95057fa142f8edeabee746266625508cff7254835707e0d8a5508c077b54f0b3`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak and the isolated 4 Kbit
EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips or changed outcomes. Two independent cold
scoped boots passed 28 visits with P4 addressed and absent. The legacy
four-present scope passed 24 visits on a separate boot. Linked startup
reset and EEPROM interrupt measurement code retain their original bytes
and addresses. Host checks ran 111 tests with three skips.

[Hardware and Mupen timing](si.md#late-reset-with-an-addressed-absent-port)

## Cold-run scope mailbox

The scored ROM displays `5c508cd` and has SHA-256
`5334950893a6eeea920fb04abd64593137d134f19ac824ca311faf7672e03c02`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The console was an NTSC N64 with Expansion Pak, direct SummerCart64,
four neutral ports, and the isolated 4 Kbit EEPROM seed.

The unconfigured ROM reported 1,082 rows in both cold startup and warm
`ALL`, with zero failures, unexpected skips or changed outcomes. Host
checks ran 111 tests with three skips.

Each of three configured ROMs was tested on two independent cold boots.
Each boot used the normal countdown, received no USB command and published
a CRC-checked raw scope packet. Linked timings used the same measured
instruction bytes and addresses as the original scopes.

| Scope | Visits per boot | Result and original-packet comparison |
| --- | ---: | --- |
| #589 SED1 | 240 | Both passed, with matching replies and unchanged EEPROM. Short-gap READ raw IRQ took 29,722–29,827 Count across the two boots, versus 29,721–29,837 in the original pair. |
| #1508 SDB1 | 1,872 | Both passed. The first BROKE read was `0x47` in 47 of 48 DMA visits and `0x43` once. The original pair returned `0x47` in all 48. |
| #1508 SDB2 | 2,304 | Both passed. The first BROKE read was `0x47` in all 96 DMA visits. The original pair returned `0x47` in 94 visits and `0x43` in two. |

Every #1508 read aperture overlapped the respective original aperture
at the same measured launch label. Raw state and signed Count comparisons
are retained per visit. The scope envelopes retain the separate guest
verdict, including timing mismatches on sealed native builds.
Seed-matched SED1 ran on both emulator cores without rebuilding device code.
The ares host packet frontend was linked with an EEPROM attachment for
this scope and used the same sealed device objects.

[Cold-run scope selection and extraction](../development.md#cold-run-scope-mailbox)

## Short-DMA BREAK boundary across VI widths

The scored ROM displays `91b4f07` and has SHA-256
`b1082ab65385e826e9793e8bf41fdabd04bdd4359a0c475809e1e8b7246b6a35`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports,
and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips or changed verdicts. Two independent cold
scope runs passed 2,304 SDB2 visits and all four older #1508 scopes
each. The CPU sample routine and the authored RSP program retain their
linked instructions. Host checks ran 108 tests with three skips.

[Hardware and ares timing](rsp-dma.md#short-dma-break-boundary-across-vi-widths)


## Read-only EEPROM CPU interrupt delivery

The scored ROM displays `12c9e85` and has SHA-256
`7a221c2344a4a213312cac785247112a151618ba902e0c4d25884d0235cadb8b`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports,
and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips or changed verdicts. Two independent cold
scope runs passed 240 SED1 visits and 144 SIS1 visits each, with
unchanged EEPROM contents. Both boots also passed the #586/#587
waits and completed the default #589 observation. The existing SI
and EEPROM timed bodies retain their linked addresses and bytes.
Host checks ran 108 tests with three skips.

[Hardware and reference timing](si.md#cpu-irq-delivery-for-read-only-eeprom)


## First CPU STATUS after short-DMA BREAK

The scored ROM displays `c6f3db1` and has SHA-256
`4c2ddabdfbb60824244bfa987a08f7d92393490288762f57a931a8b2b99d08d6`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports,
and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips or changed verdicts. Two independent cold
scope runs passed 1,872 visits each and all three prior #1508 scopes.
The prior #1508 timed bodies retain their linked addresses and bytes.
Host checks ran 108 tests with three skips.

[Hardware and reference timing](rsp-dma.md#first-cpu-status-after-short-dma-break)


## Startup SI preparation and EEPROM pacing

The scored ROM displays `4938186` and has SHA-256
`f88015812ecfbf40144c5e3c62dcf29f1d729e2f98786f2439b6503a1d8c9410`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports,
and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures,
unexpected skips or verdict changes. Both independent cold scope runs
passed each 24-visit controller case and the 144-visit EEPROM case.
The original SI timing, burst and EEPROM bodies retained their linked
addresses and bytes. Host checks ran 108 cases with three skips.

[Hardware and native timing](si.md#startup-si-reset-and-read-only-eeprom)


## Posted PIF address phase sweep

The scored ROM displays `4eb1497` and has SHA-256
`95658220ac9f7ba117eb9d1c3ad3c33125532ab3466c8fe6c6aa61064455962e`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The direct SummerCart64 NTSC console used an Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures
or unexpected skips. Two separate cold boots passed all 504 version 4
visits, all three older scopes, and the standalone #559 and #1266
controls. The older #559 timed routines retain their linked PCs and
instruction bytes. Host checks ran 108 cases with three skips.

[Hardware and native timing](si.md#posted-pif-address-selection-across-cpu-and-rcp-phases)


## Zero-command PIF control-word reads

The scored ROM displays `d4d42af` and has SHA-256
`697a7bef6023497c32af650454e50328e00e0615e0a8edd9574fe856874d4e1b`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The console used direct SummerCart64, an NTSC Expansion Pak, four
neutral ports and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures,
unexpected skips, or changed verdicts. The two cold scope captures
each passed 48 version 3 arms, 110 version 2 arms, the original
74-arm sweep and the separate #559 and #1266 controls. The version 1
and 2 timed routines and the legacy timed routines keep their linked
addresses and bytes. Host checks ran 108 cases with three skips.

[Hardware and reference timing](si.md#direct-reads-after-a-zero-command-pif-control-word-write)


## First cached access with refresh and vertical gates

The scored ROM displays `8be8e6f` and has SHA-256
`3dd9542ed351bdfb87033bcdf1de3495fc3a3e81edd8667bd9c747fe0526c8f0`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The original console used direct SummerCart64, an Expansion Pak,
four neutral ports and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures,
unexpected skips, or changed verdicts. Two reciprocal cold scope boots
passed all 240 gate arms, 96 version 11 arms and 48 version 10 arms
each. Only the cache-victim overlay differs from the baseline. The old
copied bodies and the reused first-access instruction slots retain
their exact bytes. Host checks ran 108 tests with three skips.

[Hardware and reference timing](memory.md#first-access-refresh-and-vertical-windows)


## PIF read history and one-shot SI completion

The scored ROM displays `82dbd9a` and has SHA-256
`14100c16cbb65785658b5afd003c3c424bfb2a3c175bb594feb500d1c43cb926`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The linked old #559 owner trial, waiter, and six-offset timed body and
the #1266 timed body retain their addresses and bytes. The newly added
late section order leaves the baseline load image unchanged by itself.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures,
unexpected skips, or changed verdicts. Two reciprocal direct SummerCart64
cold boots each passed all 110 new on-demand arms, all 74 six-offset
arms, and the unparameterized #559 and #1266 controls. The NTSC console
used an Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM
seed. The host checks ran 108 cases with three skips.

[Hardware and reference timing](si.md#pif-read-history-and-one-shot-completion)


## Fixed-layout first cached access

The scored ROM displays `3556bae` and has SHA-256
`b02efc3b19d337ccc479d549968c97200be50ec8138b2a765fb49f6eba8b9c03`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
The candidate build preserves the scored load image and cartridge overlays
apart from the displayed Git revision and its associated header checksum.
The N64 used direct SummerCart64, an Expansion Pak, four neutral ports,
and an isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero failures,
unexpected skips, or changed verdicts. Both reciprocal scope boots passed
96 version 11 arms and 48 version 10 arms. Only the cache-victim overlay
differs from the baseline build. All eight original copied #1362 bodies
retain their bytes. Host checks ran 108 tests with three skips.

[Hardware and reference timing](memory.md#first-cached-access-after-the-beam-bracket)


## Direct PIF reads during a posted write

The scored ROM displays `2b9999b` and has SHA-256
`973d65e23ae1339e581efdc5cfe1886c337d589f599e4b7cc894734bf87eeb7d`.
It was built on `be2f82b` with libdragon `e356bf3f56f7` and an
empty build-time exclusion list. Qualification used direct SummerCart64
on the NTSC Expansion Pak console with four neutral controller ports
and the isolated 4 Kbit EEPROM seed.

Cold startup and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips, or changed verdicts. Both reciprocal cold
scopes passed all 74 timing and data arms. The original #559 and #1266
passed on both boots. The linked legacy #559 trial and wait routines
and the #1266 posted-write routine retain their original addresses and
bytes. Host checks ran 108 tests with three skips.

[Hardware and reference timing](si.md#direct-pif-reads-during-a-posted-write)

## EEPROM cartridge swap and phase-assisted optical recovery

The candidate `c8d9986` and main `be2f82b` were built with libdragon
`e356bf3f56f7` and no build-time exclusions. Both ran on the same original
NTSC N64 with an Expansion Pak, direct SummerCart64 boot, four neutral
controller responders at 900 cycles, and an isolated 4 Kbit EEPROM seed.

| ROM | SHA-256 | Rows per batch |
| --- | --- | ---: |
| Main | `cafa70c082d1799813b2de2c9f83bb50eb583fbd484f864b4ee45c9d59bea8e3` | 1,082 |
| Candidate | `afc429416899661fd83e4be20e0ffe939897f6fd25724a4421d035662af409fb` | 1,089 |

The first rebased ROM ran the tests and stalled while serializing the report.
The seven additional rows reduced the IMEM refresh trace's stack reservation
to 2,872 bytes. The 2,904-byte trace could overwrite the first result rows
when #1045 ran. The harness now reserves at least the full trace size, and
#1045 passed in the candidate's cold and warm batches.

The first fixed cold batch reported a no-response flag on port 2 in the
seventh trial of #558. The same ROM passed #558 on the warm batch and on a
fresh cold boot. Its compiled SI test object matched main before linking.
The repeat's cold batch recorded #544 as an observation because one reset
completion bracket, 76,596–76,613 Count, straddled the 76,610 lower bound.
All four controllers responded in that test.

Both ROMs reported zero failures and zero unexpected skips on the repeated
cold and warm comparison. All 1,082 shared warm outcomes matched by ID.
The cold comparison had the single reporting difference for #544 described
above. The seven extra rows, #591–597, are on demand.
The verified framebuffer captures contain the warm summary, 140 results
on optical pages 43–56, and the timing detail for #24.

The host suite passed all 125 tests, and all 35 rebased commits built. The
optical decoder recovered all 108 pages of the recorded 1080p report and
matched the verified reference. A separate run using one opposing-phase
pair per screen recovered 102 pages with averaging and 103 with the
carrier-based color estimates. The extra packet was page 49 and passed its
CRC. The color estimates were calibrated from the captured pixels and
checksummed packets.

The validation archive under the candidate ROM hash retains both ROMs,
the full per-ID comparisons, the raw controller reply, the verified
USB framebuffer captures, and the optical clip and decoder results.

## Beam-snapshot first-store apertures

The scored ROM displays `74f95f0` and has SHA-256
`8c6b677d5c6cf57ed7b0c159dda8559026d3c9c16b313c1a526dabf764718186`.
It was built from `6f0cc2d` with libdragon `e356bf3f56f7` and an
empty build-time exclusion list. The NTSC N64 used an Expansion Pak,
direct SummerCart64 boot, four neutral ports, and the isolated 4 Kbit
EEPROM seed.

Cold startup and warm `ALL` each report 1,082 rows with zero failures,
zero unexpected skips, and zero changed outcomes. Only the cache-victim
overlay differs from the baseline build. The seven copied #1362 bodies,
including the original version 9 beam-copy caller, match byte for byte.
The two reciprocal scope boots each pass the 48 new store arms and the
72 copy and 160 prefix-spacing control arms. Host checks ran 108 cases
with three skips.

[Hardware and reference timing](memory.md#first-store-in-the-beam-snapshot)

## I-cache index-invalidate and dispatcher stack

The scored ROM displays `740c8c1` and has SHA-256
`27ca7e81f88d83086c85f491b8e9a8ab2f8175a904370591c827c5594fb75155`.
It uses the pinned libdragon `e356bf3f56f7` and the empty exclusion list.
The original NTSC N64 used direct SummerCart64, an Expansion Pak,
four neutral controller ports and a dedicated 4 Kbit EEPROM seed.

The earlier candidate enlarged the common `run_range` frame from 152
to 160 bytes. It failed #1464's scheduling check in all six batches.
The same-lease exact `main` ROM passed #1464 across the corresponding
batches, with every other shared verdict matching. The final dispatcher
combines the new scope with the adjacent quiet-bus range, so it retains
the 152-byte frame and all #1464 trial and completion-observer bytes.
The failed cold replay closed the +768 Count cut +170…+183 Count after
its target. The corrected cold replay of the same arm closed at
+46…+58 Count and completed all 32 visits with the original bounds.
The new scope records raw MI and requires an idle PI while CPU delivery
is masked, including when a completed transfer leaves MI.PI pending.

The final cold startup, two warm `ALL` rounds and three shuffled rounds
matched all 1,081 shared outcomes. Each reported 1,082 rows including
the expected on-demand skip for #1524. The same post-suite boot and a
separate cold scope both passed all 48 new arms. #1464 passed the
post-suite raw packet checks. Host tests ran 108 cases with three skips.

[Hardware and reference timing](cpu.md#i-cache-index-invalidate-timing)

## PAL timing diagnostics and optical traces

The qualified ROM displays `989fa5c` and has SHA-256
`df2e8e7a53dd9c5962a1165a8e99c60ce5492cc180e8d686884b71d1e3a3b6ff`.
It was built on `aae73ce` with libdragon `e356bf3f56f7` and an empty
build-time exclusion list. The original NTSC console used an Expansion Pak,
direct SummerCart64 boot, four neutral controller ports, and an isolated
4 Kbit EEPROM seed.

The cold startup and warm `ALL` each reported 1,081 rows, with 413 exact
matches, 145 in-range timings, 300 observations, one expected fault,
and 222 expected skips. Both had zero failures and zero unexpected skips.
All 1,074 shared outcomes matched the corresponding `main` batches.
The seven additional rows recorded the #1038 release-to-IP2 intervals.

The first candidate `edc5139` failed #1157's opening cursor check in both
batches at −848 bytes. The corresponding `main` readings were −768 and
−784 bytes. The seven new observation descriptors had moved the RDP
measurement by 128 bytes. Making the descriptors resident moved
`measure_fetch_dma` back to `80092800` and its caller to `80095854`.
The final ROM measured −768 bytes in both batches with the original bounds.

The warm summary and first results page matched the generation 2 USB
report. The timing and `SHOW 524` framebuffers matched generation 3.
The archive under the qualified ROM hash contains both candidate ROMs,
the baseline, ELF files, and the complete captures and comparison.
Host checks ran 108 tests with three skips. PAL timing calibration
still requires an original PAL console.

## Intermediate SP DMA address spacing

The qualified ROM displays `1371c5c` and has SHA-256
`8a80507243a7797c28aad7b4705ead8f2ba18439c53396ab12ba8cd0bb48531f`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. The original NTSC console had an Expansion Pak, direct
SummerCart64 boot, four neutral 900-cycle controller ports and a
separate 4 Kbit EEPROM seed.

The cold startup, two warm `ALL` rounds and three shuffled rounds
matched all 1,074 default outcomes by ID. There were no failures or
unexpected skips. The three post-suite #1508 scopes passed 672 legacy,
152 endpoint and 280 intermediate arms. An independent cold scope
passed all 280 intermediate arms. Its 152 endpoint values matched the
original console packet for ROM `2f0ae360`. The linker and ELF
comparison retain the legacy 3,760-byte response body, the spacing
RSP image, the timed CPU release body and all 48 unrelated overlays.
Host checks ran 103 tests with three skips.

[Hardware and selected reference replays](rsp-dma.md#intermediate-address-write-spacing)

## Scoped raster service by footprint and burst

ROM `597295ca3f8ea1b72629734f80460a3c88bff70aeb04fa5aa3070c4de2028108` displayed
`3d60e3d`, with source `50c052c` based on `759027b`,
libdragon `e356bf3f56f7` and the empty default exclusion list.
Cold startup, warm ALL and SHUFFLE 1 matched all 1,074 existing
verdicts. The two cold boots each passed all 16 raster-service
arms. The full-suite boot also passed the original 32-arm #1510
scope and the 64-arm halfword-cadence scope.

The prior #1510 overlay measurement bytes and addresses match
main. Outside the scoped overlay, its original-width selector
and displayed Git revision are the only loaded byte differences.
The archive holds the two calibration builds, exact scored ROM
and ELF, full transcripts and pinned native packets. Host checks
ran 103 tests with three skips.

[Raster timing and signed comparisons](rdp-raster.md#fixed-phase-shaded-raster-service)

## Recorded observations in the pass total

Candidate `2027773` was rebased onto `0c8b597` and built with libdragon
`e356bf3f56f7` and an empty build-time exclusion list. The original NTSC
N64 used an Expansion Pak, direct SummerCart64 boot, four neutral
controller ports, and an isolated 4 Kbit EEPROM seed. Power was off
for 30.665 seconds before boot.

| ROM | SHA-256 |
| --- | --- |
| Tested candidate and archive | `503ce75fabdd840765be0c4f4652d1f4af2af540d85edd4e84b6cb249399c725` |
| Prepared main baseline | `64ca84259f6f9e185f1b5034813a7686a547242739680811a5eec5aaf3cd81e9` |

Cold startup and warm `ALL` agreed on all 1,074 verdicts by ID. Each
reported 413 exact matches, 145 in-range timings, one expected fault,
293 observations, and 222 expected skips. Both had zero failures and
zero unexpected skips, so the main ROM stayed unbooted.

The warm menu displayed 852 passed and 0 failed, including all 293
recorded observations. The summary and first results page matched the
generation 2 USB report. The timing detail for `RUN 24` matched
generation 3. The published screenshots use the verified USB framebuffers
scaled 2× with nearest-neighbor sampling. Host checks passed with three skips
out of 103 tests.

## Short SP DMA address-write spacing

The direct-console run tested ROM
`2f0ae3601f8f3a69c1bb63befa062433c6fc12268a28ef7c4eb01533aecdcf4a`,
displaying `0dfff5a` and built with `fbeb221` and libdragon `e356bf3f56f7` and an empty
build-time exclusion list. The cold default, two warm `ALL`
runs and three shuffles each matched 1,074 existing outcomes by
ID. All six reports passed the default-suite checker. Both the
independent cold scope and the post-suite scope passed all 672
legacy arms and all 152 paired address-spacing arms.

The preceding build shifted resident reporting code by eight bytes and
returned two #1431 misses and one #1137 miss. Exact current main
passed the same six-batch sequence under that lease. The final
selector fits its original 384-byte range. All other resident bytes
match main apart from the displayed revision. The map overlay has
one changed assert line number. All 47 other unrelated overlays
match byte for byte. The final run passed #1431 and #1137 in every
batch.

The legacy #1508 overlay retains its original 3,760 bytes from
`0x80080030` through its CPU timing body. The host suite ran 103
tests with three skips. The archive indexed by the tested ROM hash
contains the complete USB transcripts, exact ROM and ELF, physical
and emulator packets, release-phase comparisons and layout proof.

[Paired hardware and emulator results](rsp-dma.md#paired-address-write-spacing)

## Sustained dirty-refill response

The ROM displayed `f6fdeed` and included the sustained profile
from `6bc87ea`, using pinned libdragon `e356bf3f56f7` and an
empty build-time exclusion list. The exact scored ROM and archive
SHA-256 is `9d68489b6b094716a86e1f412f25df726d619735bef8dbb8b53fc5c10bdad832`.

The cold default, both warm `ALL` runs and three shuffles all
matched 1,074 existing verdicts by ID. The post-suite and independent
cold scopes each passed 1,152 isolated and 240 sustained #1362
arms. The existing four copied timing bodies retain their bytes
and addresses. Host checks ran 103 tests with three skips.

An early scout let the eight dirty refills run past the planned
primary deadline by 40–80 Count. Moving the burst earlier restored
the common primary opening. The scout packet and the actual
prefix-return ages from both qualified runs are retained.

[Hardware and reference timing](memory.md#sustained-dirty-refill-control)

## Dirty-prefix spacing and first-END retry

The version 8 #1362 measurement uses pinned libdragon
`e356bf3f56f7` and the default build with an empty exclusion list.
The final scored ROM displays `2fdef9f` and includes the #1137 retry
change in `3b42eed`. Its SHA-256 and archive key are
`801f181b884e6f663efee50c79ed4acc55bada738cd9ca3bbdb409948a6dbddc`.
Measurement used direct SummerCart64 boot, NTSC N64 with Expansion
Pak, four neutral controllers at the 900-cycle receiver setting,
and an isolated 4 Kbit EEPROM seed.

The cold default, two warm `ALL` reruns and three shuffles each
matched all 1,074 verdicts by ID, with zero failures or unexpected
skips. Post-suite #1137 passed, along with 1,152 isolated, 240
sustained and 160 spacing arms of #1362. The separately scoped
boot also passed all 160 spacing arms. Host checks ran 103 tests
with three skips.

The spacing scouts retain a run with overlapping I-cache indices
and a run where warming after the VI anchor missed the fixed
deadlines. The measured prefix uses a disjoint fixed scratch
address and warms before the anchor. The assembly, launch observer
and return-path indices are checked in the build.

The #1362-only candidate passed its own profiles but missed #1137
in one shuffled batch. Its frozen trial sampled a prefix at +8 to
+49 Count after END. The retry reported CURRENT `270118`,
STATUS `168` and MI.DP clear at +167 to +209. Its closing stamp
exceeded the qualified +192 limit. The six same-lease `main`
batches passed and retained successful earlier retries. The
maintained #1137 observer now follows the prefix in warmed registers
before publishing either sample, with the same qualified limits.
The RDP overlay comparison limits changed bytes to the original
#1137 function extent. The first warm `ALL` captured the later state
`270118/160` with MI.DP clear at +96 to +137 Count.

[Hardware and reference timing](memory.md#dirty-prefix-spacing)

## Beam snapshot copy and AI handoff

The scored ROM displays `68488ab` and contains the copy profile from
`7bbf3ab` and the reciprocal timing check from `2606881`. It uses
pinned libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Its SHA-256 and archive key are
`9d2e86ea207b324c0887022453ef89f4aaea1ffd0b17be563286944e2cea2ed9`.
The original NTSC N64 used an Expansion Pak, direct SummerCart64
boot, four neutral ports at the 900-cycle receiver setting and an
isolated 4 Kbit EEPROM.

The beam-copy-only build retains the original sustained C sampler
byte for byte. The scored build retains all six existing copied
cache bodies at their measured scratch addresses. All other overlays
match byte for byte. The build checks the new copied caller and the
warmed SDK copy instructions for disjoint I-cache indices.

The first integrated gate exposed one 37-Count seventh refill in
the older spaced profile. Exact `main` reproduced this family of
misses at 29, 31 and 35 Count in three of twelve scoped repetitions.
The eighth refill returned in 24 Count in each miss, and the primary
and next-demand gates held. The revised grade accepts the observed
isolated seventh delay only with an ordinary eighth refill and an
ordinary seventh refill in the reciprocal phase sweep. It requires
the same arm geometry, recent or aged class, overlapping measured
beam phase and equal sampled AI_LEN. The raw packet keeps the PCM
ages for separate comparisons. The final cold boot exercised the
new check on a 29-Count delay and matched the result row.

The first full sweep of the final ROM reported #558's port-2
no-response flag in trial 5 of the cold batch. The receiver decoded
and sent 16 resets on that port and 17 on ports 3 and 4.
Every later batch in that boot passed #558. All four post-suite
#1362 profiles passed. The linked SI overlay and its grade are
byte-identical to `main`. The same-lease `main` baseline passed all
six batches. A separate cold boot of the unchanged scored ROM passed
all 1,074 rows in each of six batches with no changed verdicts. Its
post-suite version 4, 7, 8 and 9 scopes passed 1,152, 240, 160 and 72
arms, respectively. The host suite ran 103 tests with three skips.

The post-suite version 7 and 8 captures both preserve the medians
from the preceding `main` qualification of 132 and 84 Count from
the line-104 closing stamp to the first AI submission stamp.

[Hardware and reference timing](memory.md#beam-snapshot-copy-before-ai-submission)

## Terminal raster read cadence and placement

The candidate retained the 8,440 original #1510 overlay bytes from
`80080030` through the producer at their original addresses. The
layout-preserving ROM displayed `c092311` and includes the new
cadence profile source in `2a7bea2`. It was based on `c092311`,
using pinned libdragon `e356bf3f56f7` and an empty build-time
exclusion list. The exact qualified ROM and archive SHA-256 is
`16f40d4bffd0dd9f3da213222061d86fcc7010e199269dcaec9026b32ba0e21c`.

The integrated cold startup, two warm `ALL` runs and three
shuffles each matched the 1,074 default verdicts by test ID, with
zero failures and zero unexpected skips. Both the post-suite
scope and a separate cold boot passed all 64 cadence arms and all
32 legacy arms. They also retained matching command and render
hashes between profiles. Host checks ran 103 tests with three skips.

A pre-landing build let the compiler inline the original #1510
entry into the profile selector. Its scoped hardware results passed.
The final selector preserves the original function boundary and
observer, deadline and RSP program locations, with byte-equivalence
verified against main. The new halfword and sham bodies share an
aligned fixed-RAM address.

[Signed hardware and emulator brackets](graphics-scheduling.md#cpu-halfword-read-placement-and-cadence)

## RSP execution under CPU foreground work

The candidate ROM displayed `bff5238` and included the final aperture
source in `90b290d`. It was based on `74915c9e`, with pinned libdragon
`e356bf3f56f7` and an empty build-time exclusion list. The original NTSC N64 used an
Expansion Pak, direct SummerCart64 boot, four neutral controller
ports with the 900-cycle receiver, and isolated 4 Kbit EEPROM.
The full-suite boot followed 30.787 seconds powered off.
The scored ROM and validation archive SHA-256 is
`3a676fa840a1a0f916c067f80ec70d8508669c071316e4155abf622902c7b658`.

The cold default run, two warm `ALL` runs and three shuffles all
returned 413 matches, 145 timings in range, one expected fault, 293
observations and 222 expected skips. All verdicts match by ID. The
new expected skip is #1516, which ran separately on the startup boot
and after the full-suite boot. The post-suite #398 and #1137
checks also passed. Host checks ran 103 tests with three skips.
The published cartridge has the same IPL3, loaded images and
cart overlays apart from the displayed source revision.

### Existing timing observers

The first candidate archive `17e36bcc009abde809c841c90f19fac90cfc88df261e1c369c473187183f8b5f`
retains a #398 failure in the first taken/early-poll visit in all six
batches. At a matched launch age of +63 to +64 Count that visit saw
14,872 to 15,000 bytes versus 26,672 on the same-lease main ROM.
The later visits retained the physical taken-versus-linear contrast
and all drain/ACK checks. The maintained test primes the stopped-VI
observer with the identical first workload and trace slot, checks the
primer's terminal witnesses and retains its raw values. The scored
wait/poll arms still use the existing +1,024 to +3,328-byte band.
That earlier gate also captured one missing port-2 reset response in
#558. The receiver counters and unchanged #558 grade are retained.

Archive `52d63dbb809eb4d458bc3711911c47bb11966cd5734e111594a54169490b86f2`
retains an additional #1137 first-sample miss at `2700A8/1E8`
in the sixth trial after a 23-Count observer entry delay. The main
ROM `c8faba7457550ee7010a44fc75eff3fb5e374ea1991961799d3000e10dd02112`
lands at `270078/1E8` after four Count in all three same-lease
batches. Both have the same offered END, IRQ ordering and render
checks. A retry trial observed `270118/1E0` at +195 to +239 Count
and still failed the original pair check. The register-only aperture
warms the instruction lines and holds the Count stamps until all
four reads complete. Its calibrated pad restores the opening to
+7 or +8 Count from the END-write lower stamp, and the independent
cold scope captured `270078/1E8` in all six trials.

[Timing intervals and exact native packets](rsp-execution.md#resident-rsp-deadlines-under-cpu-foreground-work)

## EEPROM cartridge swap and packed auto-pager

Candidate `5da1066` and main `bdbaafb` used direct SummerCart64 on the
same NTSC N64 with Expansion Pak, four neutral controllers, the verified
900-cycle receiver and the same isolated 4 Kbit EEPROM. Both builds used
libdragon `e356bf3f56f7` and the default test selection. The rebuilt main
ROM matched the one in the indexed-writeback qualification archive. That
archive verifies that the scored main ROM and the rebuilt ROM load the
same code and data apart from the displayed revision.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `b075921df95907ef05c27ab4aa831611759e69eadf7059679dec9b91ad2b4357` |
| Candidate and validation archive | `8f6232642cc8828be556c39e0e985c8189cceeb1d7f7fd6f71cb5b72d18853f4` |

The candidate's cold startup and warm **ALL** each completed 1,080 rows
with zero failures and zero unexpected skips. All 1,073 shared outcomes
matched main by test ID in both batches. The seven additional EEPROM rows
(`591–597`) were skipped as on-demand tests. EEPROM identity, read timing
and quick writeback (`588–590`) returned observations in both batches.

The initial comparison on `f7bc53e` found a repeatable test 383 failure
in both candidate batches. The short producer wait took about 367,000
Count after SIG1 on its third repeat. Main passed that arm. Moving the
producer's live poll state to the existing fixed graphics workspace
brought the candidate back into range on the original console with the
same timing bounds. The original failing reports and their main controls
are retained under ROM
`6753151ce2def48a993e42985d9b9b8a3aeb770e2c0f815f82f1862f28e233dd`.

The first two auto-pager captures decoded 140 results each and matched
USB generation 2. The warm summary and the timing detail from **RUN 24**
also matched their USB generations. The archive retains the exact ROMs,
complete transcripts, comparison and native framebuffer captures.

## Summary screen and build identifier

Candidate `fcce7a6` was based on `bdbaafb` and built with libdragon
`e356bf3f56f7` and an empty build-time exclusion list. It ran on an
original NTSC N64 with the Expansion Pak, direct SummerCart64 boot,
an isolated 4 Kbit EEPROM seed, and four neutral controller ports.
The receiver reported `JY:STATE 900 900 900 900`. The console was
powered off for 31.223 seconds before boot.

| ROM | SHA-256 |
| --- | --- |
| Tested candidate and archive | `3d61d9e2f331c98d508f449daede8fb880169b8bc957d918bd58c1a9f1cea968` |
| Prepared main baseline | `b075921df95907ef05c27ab4aa831611759e69eadf7059679dec9b91ad2b4357` |

The cold Default and warm `ALL` batches each reported 413 exact matches,
145 timings in range, one expected fault, 293 observations, and 221
expected skips. Both had zero failures and zero unexpected skips, so
the main baseline stayed unbooted.

The warm summary and first results page matched the generation 2 USB
report. The timing detail after `RUN 24` and the detail selected by
`SHOW 524` matched generation 3, including the repeated `REPORT`.
The optical summary decoded to `Git fcce7a6`, matching the displayed
build identifier. The README images and timing detail use the verified
320×240 USB framebuffers scaled 2× with nearest-neighbor sampling.
Host checks ran 103 tests with three Data Matrix checks skipped.

## First indexed writeback visibility to RSP DMA

The candidate and rebuilt main `f7bc53e` use direct SummerCart64
on the same NTSC Expansion Pak console, the four-port 900-cycle
receiver, the isolated 4 Kbit EEPROM and libdragon
`e356bf3f56f7`.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `17e2595c16072f9fd254d1bf35111656f85cd6efc2c4cd5dae393079da01d1cf` |
| Scored candidate and archive | `6dab40bc4872f524b9076c54df072e6e987167111a9465c3beb8e30d93a3375b` |

The cold startup, both warm ALL runs and three shuffles match
all 1,073 current main verdicts. The candidate's full-suite
power-off interval is 30.679 seconds. The original spacing,
phase, fixed-first-index and Count-half profiles pass alongside
the new publication scope. The first standalone attempt times out
waiting for USB startup records. A fresh direct boot using framed USB
captures the scope successfully. Host checks run 103 tests with three
skips.

The first candidate used a new selector entry, increasing resident
rodata by 16 bytes and moving resident data by 32 bytes. Its #398
taken-branch arm sampled 14,488–15,000 bytes at the first active
poll, versus 26,672 on rebuilt main. From the following two coherent
checkpoints the rejected ROM sustained 6.94–7.12 payload bytes per
Count and main sustained 8.42–8.62. The rejected ROM missed #398 in
all six batches. Main passed in the same lease. The selector now
extends the existing comparison by one immediate byte and leaves the
linked #398 overlay and all three copied #1361 runners byte-identical
to main. The rejected run and same-lease comparison are in archive
`7a943272fae0378ac47379e53a9b9622fca294a2bed2d4bf9726f81a073cb06d`.

The layout-preserving resident build `37c8598a` passes all default
batches and the publication scope. Adding observer call sites inside
the legacy translation unit changed the compiler's preparation and
return paths. The new observer now compiles separately. The ordinary
legacy measure and VI setup keep their original instructions. In the
final image the recalibrated post-measurement scorer shifts three
helper entries by one word. The two sweep entry addresses, the copied
runners, and the generated CACHE instruction addresses are fixed.

The `37c8598a` gate also found one +18 Count legacy visible four-NOP
pair. Eight phase sweeps on exact main reproduce +18 and +24 Count
outside its old +19…+23 band, with intersecting apertures and passing
data checks. The maintained original-phase grade includes those two
endpoints. The source proof and the exact raw packets are archived
with the final ROM.

[Cold and native publication captures](cache-writeback.md#first-dirty-line-visibility-to-rsp-dma)

## Idle RSP release phase at fixed mapped END

The test uses direct SummerCart64 on the NTSC Expansion Pak
console, four neutral controller ports with the 900-cycle
receiver, the same isolated 4 Kbit EEPROM and libdragon
`e356bf3f56f7`. The default gate uses current main `6de11b1`.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `ac10a701981b74de1d7e3d03d27d6405f73c95b1fadd9692132a2f9b911c42ea` |
| Scored candidate and archive | `66816d2086a3342b64f32d8687daace029be0901ba496376edb302e82c70a852` |

The exact-ROM deployer run matches all 1,073 prior main verdicts
in the cold startup, two warm ALL and three shuffled batches.
The measured power-off interval is 30.785 seconds. The
original progress scope, parcel scope, late parcel scope and
new release-phase scope pass after the default batches.
Host checks ran 103 tests with three skips.

An earlier direct-USB run matched the cold verdicts and delivered
804 warm rows before the capture deadline. The retained warm
report ends during #1143 diagnostics. The subsequent deployer
run uses the same ROM. Both earlier profile decoders and the new
decoder accept the final post-suite packets.

The first release sweep visited all 32 phases but the
before/after signal visits landed at different END-to-release
intervals. The final scheduler aligns the END phase before
stepping release, yielding intersecting bounds for every
observer pair on both independent cold boots.

[Cold and selected native comparisons](rdp-commands.md#idle-rsp-release-phase)

## RI bank progress observer slots

Main `b6dfe91` and the candidate used direct SummerCart64 on
the same NTSC Expansion Pak console, four neutral controller
ports, the 900-cycle receiver, the isolated 4 Kbit EEPROM and
libdragon `e356bf3f56f7`.

| ROM | SHA-256 |
| --- | --- |
| Exact main | `1a8d8a71094e59f32b966d456bb56edeaaecc921cf232b79ff6b79364d04c964` |
| Scored candidate and archive | `3d649c5873339873573be2f43cb5921cfc825a00dcb90aa66696e8ea285dabf0` |

The candidate repeat and exact main match all 1,073 verdicts in
each of the cold startup, two warm ALL and three shuffled batches.
The repeat's power-off interval was 30.779 seconds. The
three post-suite #1230 selections passed, including the stock
test, the eight-visit short/long progress scope and the ten-visit
observer-slot scope. The original bracketed and post-only bodies
are byte-identical to main. Host checks ran 103 tests with three
skips.

The first candidate sweep recorded a port-2 reset reply failure in
#544 and a port-2 no-response flag in trial 7 of #558, in separate
shuffles. In each batch the controller board decoded and sent one
fewer reset for port 2 than for ports 3 and 4. The linked reset
test bodies are identical in the candidate and main. The archive
retains both failures, the #558 PIF readback, receiver counters,
the exact main comparison and the unchanged-ROM repeat.

An earlier selector implementation shifted parts of the resident
SDK by 32 bytes. The original console #398 taken-branch arm showed
15,000 payload bytes at the first active poll instead of main's
26,672. Its next coherent checkpoints span 6.96–7.11 payload bytes
per Count, versus 8.44–8.61 on main. The aligned selector restores
the linked SDK layout and the original #398 code addresses and
bytes. #398 passed all six batches in both aligned sweeps. The
earlier failure and exact-main control are archived under ROM
`10c42af5217d25af7f9d1cd5191d7cda70db6215aca9f22f721274c5ed159452`.

[Independent cold and native comparisons](timing-state.md#per-poll-observer-slots)

## Short RSP DMA and indexed-writeback cuts

Main `c21e287` and the candidate used direct SummerCart64 on the
same NTSC Expansion Pak console with four neutral controller
ports, the 900-cycle receiver, the same isolated 4 Kbit EEPROM
and libdragon `e356bf3f56f7`. The candidate's full-suite power-off
interval was 30.752 seconds.

| ROM | SHA-256 |
| --- | --- |
| Current main | `cb638df52a1898ad7286bda43b330f38df5c6717c13d5c9b7159df7425fc69bd` |
| Scored candidate and archive | `14eecde9528aabfb9ce379598fcc29a59132a0784ae9e3b713cfe753208751a4` |

The cold startup, both warm ALL runs and all three shuffles match
the rebuilt main ROM's archived outcomes across 1,073 rows per
batch. All three post-suite scopes pass their guest and decoder
checks. Host checks ran 101 tests with three skips.

| Post-suite packet | Visits | SHA-256 |
| --- | --- | --- |
| #1468 short-read cuts | 468 | `ab6767d079d5100afe2bd668d57347e901b78193e08c37e62b9654fb4b6e447d` |
| #1468 legacy RSP | 420 | `0332395a56ed39d0ecbd12252a1a9a05ab559767bd4c36fe57ae2e67ac35a0f4` |
| #1508 response | 672 | `33238229eb7c96a319670dd780350435d62ca9d2f5b221dd9bb7f176d96195ea` |

The legacy CACHE and RSP programs are byte-identical. The
existing selector range preserves the 48 other overlays byte
for byte. Resident differences are confined to the displayed
revision and the selector bound. An initial scout with a separate
selector entry reported one #1431 failure. Its raw #1431 details
were unavailable after startup. Exact main passed its separate
cold boot and six targeted #1431 visits. #1431 passes all six
batches of the layout-preserving candidate.

[Independent cold and native comparisons](memory.md#independent-rsp-short-read-cuts)

## Pending-wrap snapshot cadence

Main `a86ac97` and the candidate used direct SummerCart64 on the
same NTSC Expansion Pak console, four neutral controller ports with
the 900-cycle receiver, the same isolated 4 Kbit EEPROM and libdragon
`e356bf3f56f7`. The complete candidate run used a 30.814-second
power-off interval.

| ROM | SHA-256 |
| --- | --- |
| Current main | `6fd9d62009cdf26d11dd1dc01ee6227179f06b39eb8ea7383277982942a1d5f8` |
| Scored candidate and archive | `6fba4e77ce1fef1571a2c1b4c6b2bcfa7438a249efd532da2c15a5cfd6e05b03` |

The cold startup, both warm ALL runs and all three shuffles match
the archived byte-identical main ROM across 1,073 outcomes per
batch. Both legacy fixed-target scopes and all four cadence profiles
pass their 20 numbered visits after the shuffles. The default and
legacy fixed-target observer bodies and the PI overlay are
byte-identical to main. Host checks ran 101 tests with three skips.

[Independent cold boots and native comparisons](rdp-commands.md#alternating-snapshot-targets)

## Fixed-placement ordered-read phases

Main `da232fc` and the candidate used direct SummerCart64 on
the same NTSC Expansion Pak console, four neutral controllers
with the 900-cycle receiver, the same isolated 4 Kbit EEPROM
and libdragon `e356bf3f56f7`. The candidate's full-suite
power-off interval was 30.774 seconds.

| ROM | SHA-256 |
| --- | --- |
| Current main | `0bb445337b0ab5ae477cb9c4fc52bedca68720e7331af109679cbe78cc8f8b2d` |
| Scored candidate and archive | `154378ce453a1381b24bb2841eb278cbed4c189e24d199f3e6447d3b9efdb519` |

The candidate passed cold startup, both warm ALL runs and
all three shuffles. All 1,073 outcomes per batch match the
archived byte-identical main ROM by ID. The original #1468
passes all 1,296 arms and the new scope passes 768 arms after
the shuffles. The #1361 and PI overlays are byte-identical
to main. The maintained phase profile keeps the archived
beam poll, Count wait loop and timed CACHE body opcodes.
Host checks ran 101 tests with three skips.

| Post-suite packet | SHA-256 |
| --- | --- |
| Legacy #1468 | `b1141f1dfb3cdeb0902ff1aa5ef42452b761058717f2c8cd42a4e33357c36374` |
| Ordered phases #1468 | `6d315fcac0fe8a2070d4a068f04916fb58f417cbd683ff56b16a3cc52dc690d0` |

[Independent cold boots and native comparisons](cache-writeback.md#one-clock-openings-at-fixed-writeback-placement)

## CP0 Count write visibility

Main `9b393fd` and the candidate used direct SummerCart64 on the
same NTSC Expansion Pak console, four neutral controller ports
with the 900-cycle receiver, the same isolated 4 Kbit EEPROM
and libdragon `e356bf3f56f7`. The complete candidate run used
a 34.976-second power-off interval.

| ROM | SHA-256 |
| --- | --- |
| Current main | `377c52c026b17bb0d596ef3c15dbd108deb0420a6f27221369781724895fd5a8` |
| Scored candidate and archive | `5efd5f120b3f7d144e18c40183b805d7fd65879edc1d4fa64cc6057c523cf6c1` |

The cold startup, both warm ALL runs and all three shuffles
match the archived byte-identical main ROM across 1,073 rows
per batch. Both #1512 profiles pass after the shuffles. The
legacy packet covers all 168 cohorts and all 1,728 seeded
openings are written +5 at half 0. The visibility packet
completes all 1,152 visits with 1,015 usable phase pairs.
The legacy warmed #1512 program and the #1514 overlay are
byte-identical to main. Host checks ran 101 tests with three
skips.

| Post-suite packet | SHA-256 |
| --- | --- |
| Legacy #1512 | `98b5e55e9cb4f749958beb5333410a9e3e8f8715aaa4db25f974b33b962b5d62` |
| Visibility #1512 | `258501b61720dc44999d3a02069c9d7fe59487e8e6a4630b98e4efc1743d6838` |

The initial packet-level capture stopped during export of the
#797 details. Its 532 complete result rows agree with main.
The official deployer captured the complete qualification on
the same ROM. The archive retains both captures.

[Cold console and exact native observations](cpu.md#cp0-count-visibility-after-mtc0)

## Posted-store prefixes at matched DPC openings

Main `47eb35f` and the candidate used direct SummerCart64 on the
same NTSC Expansion Pak console, four neutral controllers with the
900-cycle receiver, the same isolated 4 Kbit EEPROM, and libdragon
`e356bf3f56f7`. The candidate's full-suite power-off interval was
30.681 seconds.

| ROM | SHA-256 |
| --- | --- |
| Current main | `93404dbaae887839ad99f2aa4c2b3d1af8a9df30b2eb8bd9a638493840171d6e` |
| Scored candidate and archive | `dedc407b112744a3b27041040521c920ffbe5e492a838d678a8c0982fcba728e` |

The candidate passed the cold startup, two warm ALL runs, and
three shuffles. All 1,073 outcomes in each batch match the
archived byte-identical main ROM by ID. Both #1514 profiles
pass after the shuffles, with 216 legacy and 648 prefix visits.
The original warmed #1514 code and the PI overlay are
byte-identical to main. Host checks ran 101 tests with three
skips.

| Post-suite packet | SHA-256 |
| --- | --- |
| Legacy #1514 | `1f748a7788ee0684238773f610a175d348a7e5ea74ad7772558ed1e2521262da` |
| Prefix #1514 | `8e224ecbc8170b375fcbd2f93a6a2aa51467bd9def6265d06be7b75147dfbba9` |

[Independent cold boots and pinned emulator comparisons](rdp-commands.md#store-count-prefixes-at-the-same-opening)

## Device-driven second graphics yield

Main `86c24fd` and the candidate used the original NTSC Expansion
Pak console, direct SummerCart64, four neutral controllers with the
900-cycle receiver, the same isolated 4 Kbit EEPROM, and libdragon
`e356bf3f56f7`.

| ROM | SHA-256 |
| --- | --- |
| Current main | `e49211c796fd87bbe00ab6ae324a763d25c41070c6d499d540f0082fbfb29be4` |
| Scored candidate and archive | `599818e6a1158af36ee3e1899cd55db786323303cd7f31091881f06d6218962f` |

Both ROMs passed cold startup, two warm ALLs, and three shuffles
on the final comparison. All 1,072 shared outcomes agreed by ID.
The additional #1515 row is on demand. The separate #1475 replay
passed all 46 arms and the #1515 replay passed all 12. The linked
#1475 overlay is byte-identical to main. Host checks ran 101 tests
with three skips.

An earlier sweep with the exact candidate recorded port-2 reset
reply bitmap `0x2` in its last seed-1 shuffle. The first seed-1
shuffle passed. Main passed all six batches. The #544 reset path
has identical compiled code and addresses in both builds. The SI
overlay's sole relocation is in EEPROM timing. The same reset
bitmap was previously observed on the
[earlier main fixture](contention.md#short-default-contention-and-audio-checks).
The exact-ROM repeat passes all six #544 occurrences. The receiver
logged 151/103/103/103 decoded reset commands and the same numbers
of sent replies over the six batches. The first failing reply's
wire contents remain unobserved. The archive retains that initial
failure, both main comparisons and the passing repeat.

[Cold event-profile packets and signed replay comparisons](graphics-scheduling.md#audio-slots-driven-by-device-events)

## SP DMA issue and late parcel retirement

Main `d01c9ce` and the candidate used direct SummerCart64 on the
same NTSC Expansion Pak console, libdragon `e356bf3f56f7`,
four neutral controller ports with the verified 900-cycle receiver,
and the same isolated 4 Kbit EEPROM. The candidate's full-suite
power-off interval was 31.313 seconds.

| ROM | SHA-256 |
| --- | --- |
| Current main | `cd0d6233cbd513e49761dcc92b57788f2823adbf47cafb621cfd62e6a7e5b92c` |
| Two independent scoped cold boots | `51e6b2fbc3ea69bc89d5d5b25a844f640f5231196160ab74058fd6a12fa285d5` |
| Scored integrated ROM and archive | `2f373c0716e48165740c49d8042784cf2d09f1a45078d5b3a5aeb407ead3a197` |

All 1,072 outcomes match current main by ID in the final cold
batch, two warm ALLs and three shuffles. There were no failures or
unexpected skips. All three scoped #1507 profiles pass after the
shuffles. The new profile also passes 776/776 on both independent
cold boots. Host checks ran 101 tests with three skips.

The first argument-routing build moved #1443's overlay code and
failed its raw PI timing check. Routing the selector through the
existing aligned selector table restored the main PI overlay
byte for byte. The next candidate passed #1443 in all six batches
and reproduced #1431's earlier 16-arm symptom. Fresh scoped
packets and the archived comparison locate that timing shift
before successor entry. The calibrated lower bounds include those
measurements and the remaining #1431 timing checks are unchanged.

The archive retains both main comparisons, the superseded
candidate results, signed native comparisons, final console
transcripts and the loaded-byte equivalence check for the final
Git revision.

[Parcel and timing captures](rdp-commands.md#rd_len-issue-and-late-parcel-retirement)

## Indexed writeback at reciprocal Count halves

The exact `db6f166` baseline ROM
`6d58ad73582cbf5cfe68bc1e1a1a800fe929644089e7fc3158b0877b58f66c5b`
and the scored ROM
`7e28c35c3b99bd8f0b84707d0d8e037fb7911770c6ca72086079df522b64f467`
used direct SummerCart64 on the same NTSC Expansion Pak console,
four neutral controller ports, the 900-cycle receiver and the same
isolated 4 Kbit EEPROM. The build used libdragon `e356bf3f56f7`.
Only the map and indexed-writeback overlays differ. The two existing
copied assembly runners are byte-identical.

All 1,072 default outcomes match by ID in the cold batch, both warm
ALL runs and the three standard shuffles. The existing launch-phase
and fixed-first-index scopes both match. The new Count-phase profile
matches after the suite and on two independent cold boots. Host
checks ran 101 tests with three skips.

The legacy 400-arm replay after the shuffles records +18 Count on
the second visible four-line/four-NOP ordered-read pair and +24 on
the corresponding SYNC pair, one Count below and above its existing
limits. A fresh candidate boot passes four of five scoped repeats.
The fifth reproduces both outliers, including all of their relative
Count stamps. Exact main passes three of five repeats and records
three +24 outliers in the visible four-line/four-NOP ordered-read
case. The legacy packets retain their failing grades and complete
device and functional checks.

The new controlled half-phase scope independently measures +18 to
+24 Count for the visible SYNC issue contrast, with both varying
elapsed CPU clocks and endpoint rounding inside intersecting beam
apertures. Its half-phase stamps are separate from the legacy
measurements. The legacy packets leave the precise cause of the
candidate's individual +18 ordered-read sample unobserved. No
legacy timing limit was changed.

[Cold packets and pinned emulator contrasts](cache-writeback.md#reciprocal-count-halves-and-cp0-register-dependencies)

## Indexed writeback with the first dirty line fixed

The main baseline was `64c39bb`. Its exact rebuilt ROM
`c5e4724fb842a4cddf538fe33a1cef6f1422022355d48cfc39ce00e0263de7c1`
matched its preceding qualification image and passed a fresh cold
run on the NTSC Expansion Pak console. The runs used the same
direct SummerCart64 setup with four neutral responders and an isolated
4 Kbit EEPROM. The SDK was pinned to `e356bf3f56f7`.

The initial `3b8129e8…` candidate passed the original 400-arm,
phase-sweep 320-arm and fixed-first-index 320-arm #1361 profiles.
Its only cold default difference was #1160's forward four-row
list-placement CURRENT bracket of −128…−47 Count. The original
upper limit is −50. Raw DP was within range at −189…−123 Count,
and the five warm and shuffled batches passed. The matching
`64c39bb` cold repeat observed −300…−220 with the original grade.
The two initially changed overlays were the map and indexed
writeback overlays. The RDP overlay and #1160's placement
pointers were byte-identical. Prior qualification also recorded
brackets straddling the same CURRENT limit.

The #1160 correction retains the first bracket. If it straddles
only the upper CURRENT bound on the forward four-row list case
with an in-range DP bracket and clean functional checks, the
guest takes one fresh guarded base/list pair. That pair must
meet both original timing limits. Disjoint intervals and other
arms keep their existing verdict. The raw retry brackets, if
used, appear in the USB transcript.

The scored ROM and capture archive use SHA-256
`1eb3ae8d81432a017de2c48fee635246df83e394cc78ddc4a0579d298947e59c`.
It matched all 1,072 exact-main outcomes in the cold default batch,
two warm ALL runs and the three standard shuffles. The existing
400-arm and phase-sweep 320-arm #1361 results both matched again.
The new scope passed after the full comparison. In the six accepted
default batches, the first #1160 bracket met the original limits.
The retry path was unexercised in those captures. Host checks ran
101 tests with three skips.

[Scoped and native measurements](cache-writeback.md#fourth-line-timing-with-the-first-dirty-index-fixed)

## Seeded narrow shade-blend landing

The comparison used current main at `699b4c4`, libdragon `e356bf3f56f7`,
an original NTSC N64 with Expansion Pak, direct SummerCart64 launch,
four neutral controller responders, and the same isolated 4 Kbit EEPROM.

| ROM | SHA-256 |
| --- | --- |
| Main rebuild | `e0226628d82e7f7de91ec7c0468456ab0ba68f3621e032a6361f8332d5602677` |
| Main as captured | `7d9358158855ba87a8009072bd4b1b4f564a4075949a5eda275ae9331b62165f` |
| Seeded #1152 candidate at `97f5569` | `b80d27d2732f5750263670655e7f05f2057954c04ddb276ed6b31b2e86bcdd05` |

The rebuilt main image matched the archived #1505 landing image byte
for byte. The archived hardware capture used the same loaded code and
overlays and displayed an earlier Git revision. All 1,072 cold default
verdicts matched by test ID, including all eight #1152 scratch readbacks
and both distinct force-blend color witnesses on the seeded candidate.

The USB summary and results images matched generation 1. The timing
detail matched generation 2, with #24 measuring 129 Count in its
129–130 Count band. The validation archive under the candidate ROM's
SHA-256 retains both cold transcripts, ROMs, comparison and PNGs.
[Seeded #1152 trial qualification](rdp-raster.md#explicit-memory-color-inputs)

## Short refill timing across an RI refresh edge

The candidate used pinned libdragon `e356bf3f56f7`, direct
SummerCart64 on the NTSC Expansion Pak console, four neutral ports
and the verified 900-cycle controller receiver. Main was
`9799e2b`. Its rebuilt ROM was byte-identical to the archived
landing image, whose prior cold capture differs only in the
displayed source revision and cartridge CRC. The same console,
launch mode, receiver and isolated 4 Kbit EEPROM were used.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `66ea1d0ccebea9fe2b87881f31b61a606cba1352f3ef7cae5f2d8330fb327daa` |
| Main as captured | `2d84f7ada4078f14b9c14afbea4ed9c0f67e5d116a6bc536ec60c8081de581e0` |
| Calibration ROM | `65eb5c684476dd473f31628cf3263a549aa474bc98863e009436cd6076907be9` |
| Scored ROM and capture archive | `7d9358158855ba87a8009072bd4b1b4f564a4075949a5eda275ae9331b62165f` |

All 1,072 outcomes matched main in the candidate's cold default,
two warm ALL runs and three standard shuffles. #799 completed 128
samples in every batch. Default #1505 passed in each batch, and its
targeted raw replay retained 88 stream and 240 spacing passes. The
short profile matched on two independent cold boots and after the
full comparison. The host suite ran 101 checks with three skips.
The archive retains the layout comparison, both full USB records,
exact ROMs, raw #1505 packets and pinned emulator replays.

[Refresh phase and exact captures](cpu.md#four-word-refill-spacing-across-a-refresh-edge)

## Long RI bank progress and #1023 raster-tail guard

The comparison used main `2ebbb69`, libdragon `e356bf3f56f7`,
direct NTSC SummerCart64, Expansion Pak, four neutral controller
ports, the verified 900-cycle receiver and the same isolated
4 Kbit EEPROM.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `f827fe47670e0b1a30c20f6d8a85d67f7bec47bb878e2240244145481cff6ec5` |
| First launch-matched scope and pre-repair gate | `956b661b168c27ff546e0824a7135de625a33ca84cd549467907422d8933d366` |
| Repaired gate and capture archive | `2d84f7ada4078f14b9c14afbea4ed9c0f67e5d116a6bc536ec60c8081de581e0` |

The new scope and #1023 share the memory overlay. The #1023
MMIO sampler moved in that overlay while its resident timed
CPU loops kept their addresses. All three pre-repair shuffles
found the same active-window guard failure. In the first
CPU-parked visit the SP was busy, DPC CURRENT had reached END,
DPC status was `060`, and raw MI.DP was clear at both edges.
The separately sampled admission probes still saw incomplete
CURRENT with both DMA engines busy. The corrected bandwidth
check recognizes the observed raster tail. The underlying
timed instruction sequences, independent admission observations
and signed bandwidth limits are retained. The repaired first shuffle
reproduced both original failing-edge records byte for byte and
passed the new guard.

All 1,072 outcomes matched main in the cold batch, two warm ALL
runs and three shuffles. #799 completed all 128 samples in every
batch and again on demand. Stock #1230 passed both H_SYNC settings
in all six batches, and its targeted progress scope passed.
Host checks ran 101 tests with three skips. The archive retains
the pre-repair failures, complete paired transcripts, raw captures,
and the exact replay hashes.

[Matched hardware and emulator RI captures](timing-state.md#launch-matched-512-edge-ri-progress)

## Four-line indexed writeback launch phases

Main `047fc4b` and candidate `29eb224` used the pinned
libdragon `e356bf3f56f7`, direct SummerCart64 NTSC, Expansion Pak,
four neutral ports with the verified 900-cycle receiver and the same
isolated 4 Kbit EEPROM.

| ROM | SHA-256 |
| --- | --- |
| Exact rebuilt main | `14c80e04b37e3fc8ae7da118635da51be40af409db5da304fe9690d1e0201d48` |
| Main's clean full-suite archive | `c3ba746af2daa02782f0fd9b804e18389feb30fe53423a9f6cd3bc4d98cb7b0d` |
| Reciprocal phase calibration | `9f5a06dd16448c189396ed708785773f589b743b2fbc66821ee428c8a9377358` |
| Scored candidate and archive | `1af402c71a092e6beea8baa80ebef7b70e259637f68c7ce1e01ad7aef87db6c4` |

All 1,071 outcomes matched by ID in the candidate's cold default,
two warm ALL runs and three standard shuffles. The targeted legacy
400-arm #1361 and the new 320-arm phase profile matched. The assembly
runner object is byte-identical to main. The only changed overlays
are #1361 and the USB argument selector. Host checks ran 101 cases
with three skips.

One calibration boot reproduced the documented #1431 16-arm
failure. The second calibration and the scored cold startup
passed #1431. The #1431 overlay is byte-identical to main. Exact main passed #1431 on startup
and in its scoped replay. Its legacy #1361 rerun logged one +24
Count original-phase issue result, one above the existing upper
bound. The #1361 original scorer remains unchanged. The archive
retains both first-score and final phase captures.

[Phase sweep, exact packets and signed comparisons](cache-writeback.md#four-line-launch-phase-sweep)

## Shaded RSP offers with matched depth rejection and placement

Main `8624764` and candidate `ea9d6d9` used libdragon
`e356bf3f56f7`, direct SummerCart64 NTSC, Expansion Pak, and four
neutral ports with a verified 900-cycle receiver. Both used the same
isolated 4 Kbit EEPROM.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt and replayed main | `4ca07704cb3d0e4fca59aaa505a8e960d4d5e02dc694935107f94a227c34d523` |
| Clean revision-equivalent main | `be924ef227a3f107d47ff222afe81a88750e648bbd5c643ee8b107430991abd3` |
| Reciprocal #1433 calibration | `fe2292636584962d224dc8a97c767057e6f78d645c4b3eee3b0664cd9b8e1bc0` |
| Scored candidate and archive | `c3ba746af2daa02782f0fd9b804e18389feb30fe53423a9f6cd3bc4d98cb7b0d` |

The exact main replay passed all four prior #1433 profiles. Its default
run found the #1137 prefix retry at `270118/1E8` with raw MI.DP clear
on the frozen arm. The first observation was `270040/1E8`. The retry
opened at +168 and closed at +208 Count from the first END write
opening. The new bounded retry check retains this prefix-to-later
transition and checks END and MI.DP as before.

All 1,071 outcomes matched the clean baseline by ID in the scored
candidate's cold default, two ALL runs and standard three shuffles.
The targeted run passed every #1433 profile and #1137. Host checks ran
101 tests with three skips. The archive retains raw timing packets,
test binaries and build provenance, clock brackets, and the exact
scoped native comparisons.

[Shaded offer measurements](graphics-scheduling.md#shaded-offers-with-depth-rejection-and-relocated-depth)

## Pending-wrap warmup export

Main `df452a3` and candidate `8184e58` used the pinned libdragon
`e356bf3f56f7`, direct SummerCart64 NTSC boot, Expansion Pak,
four neutral controllers and the same isolated 4 Kbit EEPROM.
Both candidate boots verified the controller receiver's 900-cycle
setting.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `f8143b83cb0872072a1aa3fba3b9b013175ac635d3bb51a2f03c4a39a5d584b8` |
| Revision-equivalent main as captured | `fe3f5afbe0e472ca168ecdc0978248577e2306f5067f4f73c794bb85c3c07542` |
| Candidate and validation archive | `be924ef227a3f107d47ff222afe81a88750e648bbd5c643ee8b107430991abd3` |

The rebuilt main differs from the captured ROM only in the
displayed revision and CIC header CRC. All 1,071 outcomes
matched by ID across the candidate cold default, two warm ALL
runs and three standard shuffles. Both cold boots exported
the warmup for #1431 and #1511 and passed all 20 numbered arms
in each profile. The host suite ran 101 tests with three skips.
The archive retains the raw warmup packets, the pinned native
comparison and the observer and stack layout check.

[Warmup packet and native primer comparison](rdp-commands.md#drained-wrap-warmup-record)

## Intermediate repeated SP progress under mapped RDP fetch

This landing compares main `4ef19cc` and candidate `f91abc4`
with libdragon `e356bf3f56f7`, Expansion Pak, direct SummerCart64
NTSC launch, four neutral controllers and an isolated 4 Kbit
EEPROM. The fresh exact-main run authenticated the current
900-cycle receiver setting.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt and replayed main | `60976b61a05f678cb81477f0fb32505cc167048b6c12898ddc995cca36ef3c88` |
| Clean revision-equivalent main | `56329c4b2e218fe842b2cb36154f759179d2aaea53766fbc534d2a3509e51617` |
| Gated #1507 ROM and archive | `fe3f5afbe0e472ca168ecdc0978248577e2306f5067f4f73c794bb85c3c07542` |
| Separate #1152 repair trial | `d772744cd17c91b4335cc764a91a2be1636229030dd3b5b77e9fd45cac34c673` |

All 1,071 outcomes in the final cold default, two warm ALL runs
and three standard shuffles matched the clean main transcript.
The clean archived main differs from the rebuild only in the
displayed revision and cartridge CRC. The latest exact main cold
and warm replay retained the previously documented #1431 failure
with 16 failing arms. Both #541 and #1152 passed that replay.

The first scoped #1507 qualification passed the target and
returned the documented port-2 reset reply failure at #541 in
its cold default batch. It also reproduced #1152's unseeded
force-only whole-surface tuple `D44CA16D/73817381/03870381` from
the archived `6876e2d2…` qualification. The
independent #1152 trial recognized that exact tuple and preserved
the existing depth, guard and timing checks. Its last seed-1 shuffle
reproduced the previously documented #1137 schedule failure. The
first-extension read returned `270078/1E8` and opened 71 Count
after the END-write opening. It took 43 Count and closed at +114
against the +96 gate. That repair remains separate from the
#1507 landing. The SI overlay remained byte-identical to main.
The archive retains the first cold run, clean #1507 gate, exact
main replay and separate repair trial.

[Scoped raw timing qualification](rdp-commands.md#intermediate-repeated-sp-and-dpc-apertures)

## Fixed I-cache redirect collision

Main `aec273d` and candidate `41ee41e` were built separately with
libdragon `e356bf3f56f7` and the default suite. The console used
direct SummerCart64 NTSC boot, Expansion Pak, four neutral controllers
and the same isolated 4 Kbit EEPROM.

| ROM | SHA-256 |
| --- | --- |
| Rebuilt main | `1890505a1e8adc84c609162f1c8cb192af52ea6558213309aeb0ac9e98ffef14` |
| Byte-equivalent main as captured | `8a716d9671eca6e55db0d7c43c0542969790947dd2e3d0aecea8c1ae1dcf5a95` |
| Candidate and validation archive | `56329c4b2e218fe842b2cb36154f759179d2aaea53766fbc534d2a3509e51617` |

The archived baseline differs from the rebuilt main only in the
displayed Git revision and CIC header CRC. All 1,070 existing
outcomes matched by ID across the candidate's cold default, two
warm ALL batches and the three standard shuffles. Each candidate
batch had 413 matches, 145 timings in bounds, 293 observations,
one expected fault and 219 expected skips. #1513 is the added
on-demand row. The two independent conditioned boots passed
the collision, rewarm and relocated arms, followed by the
original #1492 profile. The host suite ran 99 tests with three
skips.

[Targeted timings and raw packets](memory-map.md#i-cache-collision-at-a-helper-return)

## SM64 batch landing on the mapped SP baseline

The batch at `adbfe47` was rebased on main at `f06610b` after the
mapped SP progress change. Both builds used the pinned libdragon
`e356bf3f56f7` and `LC_ALL=en_US.UTF-8` for the qualified overlay order.
Original-console runs used the same NTSC N64 with an
Expansion Pak, SummerCart64 v2.20.2 in direct boot mode, four neutral
Teensy controller responders with the 900-cycle INFO wait, and the same
isolated 4 Kbit EEPROM image
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.

| ROM | SHA-256 |
| --- | --- |
| Current main rebuild | `70c0aacdb854540457d1e46f9ae19a9dc18b2d05194ac933f8135d481e0e317c` |
| Archived main capture | `69346d6f61a50f97d74fe6b0ee914425821cb0579bd8ddd4cf525a670df5bfda` |
| Rebased batch and framebuffer capture | `d33f78ca81d27c45364156e79c634bd97e8eb84a65002f4b3da656c631a3a8d3` |

The archived main ROM differs from the main rebuild only in the displayed
revision and cartridge checksums. The candidate's cold startup, two warm
`ALL` batches, and the first two shuffles matched all 1,068 shared outcomes
by test ID. These batches had 413 matches, 145 timings in bounds, 293
observations, one expected fault, and 218 expected skips. The two added
default rows, #1346 and #1512, are on-demand. There were no unexpected
skips.

The final `SHUFFLE 1` failed #1137 with schedule bit `0x2`. On the
candidate's second boot, the first seed-1 shuffle and the second of
two targeted `RUN 1137` commands returned the same verdict. Their
first-extension observers closed at 104, 104, and 103 Count from the
start of the END write bracket against a 96-Count limit. All three
captured CURRENT/STATUS `270078/1E8` and matching pixel hashes.

The [earlier exact main `010f528`](rdp-commands.md#fixed-early-and-late-polling)
returned the same bit in both seed-1 shuffles, with the observer
closing at 101 Count. Exact main `2765f1b` returned it on a warm
`ALL` at 112 Count. In these traces the observer starts late after
the write barrier. The register reads themselves take 42–43 Count.
The first-extension timing instructions and their addresses match on
`f06610b` and `adbfe47`. The archive retains the original failures.

A separate boot of the exact `f06610b` rebuild matched #1137 in all
ten batches. This included two targeted reruns and two additional
shuffles, `149248` and `318824`, that retained the candidate's seed-1
predecessors #507 and #949. The #1137 failure is recorded as a
pre-existing scheduling outlier based on the matching earlier main
traces. The current-main first seed-1 shuffle also recorded one
#541 port-2 reset reply failure with bitmap `0x2`. All other current-main
batches and both candidate boots passed #541.

The original-console scoped checks matched for all six recovered probes
and their original profiles, as well as for the newly rebased #1507
control with 988 visits. `RUN 524` returned its USB observation.
The native 320×240 framebuffer summary and results matched the
generation 1 USB report, and the generation 7 timing detail matched
`RUN 24` at 130 Count within 129–130. The checked-in PNGs use 2×
nearest-neighbor scaling.

All eight rebased commits built with the pinned SDK. The host suite ran
99 cases with three skips. The archive under the candidate SHA-256
retains both ROMs, full transcripts, per-ID comparisons, scoped packets,
and native and scaled framebuffer images with verification metadata.

## Recovered SM64 test probes

The rebased candidate at `6c5662a` and main at `061abbd` used the
pinned libdragon `e356bf3f56f7`, an original NTSC N64 with Expansion
Pak, direct SummerCart64 launch, four neutral controller responders,
and the same isolated 4 Kbit EEPROM image. The captured main ROM and
the landed image differ only in the displayed revision and derived
cartridge checksums.

| ROM | SHA-256 |
| --- | --- |
| Current main | `cf312c1785b97eda052ff77825ccaaec3ce4e913e7962151b45db67f47361f68` |
| Current main as captured | `739ef34aff36eb5bd237f77bf078798051b6d4cde62a172457690bf6ecc14196` |
| Combined candidate | `5e0a68621cdc4c424b6cc7af1d59fb3a21ec80b89e78b44a6703b715183c6f59` |

The cold startup, two warm `ALL` batches and three standard shuffles
matched all 1,068 existing outcomes by ID. Each candidate batch had
413 matches, 145 timings in bounds, 293 observations, one expected
fault and 218 expected skips. The two extra rows are on-demand #1346
and #1512. USB reruns also completed for #24 and #524.

| Targeted run | Completed arms |
| --- | --- |
| `RUN 1504 00000004` reciprocal current routing | 4 routing and 24 partial-current observations |
| `RUN 1346` cached work after SP completion | 128 per run |
| `RUN 1473 00000001` KSEG1 page dwell | 72 |
| `RUN 1492 00000001` SP read phase | 240 per run |
| `RUN 1512` Count-write phase and rollover | 2,016 across 168 cohorts |
| `RUN 1433 00000002`, `00000003`, and `00000004` shaded profiles | 48 per geometry |

The guest returned `MATCH` for each row and completed the original
#1433, #1473, #1492 and #1504 profiles as controls. Both #1346 runs
measured 2,646 CPU clocks for all primed arms. Every cold cohort’s
median bracket intersected 3,733–3,734 CPU clocks. The initial #1492
run used Count residue 1 for the long DMA_BUSY read. The repeat
after #1512 and the shaded RDP runs used residue 2 and preserved the
same phase-relative timing verdict. The page-dwell probe measured
17–18 Count in the same-page arms and 21–22 Count in the adjacent-page
arms.

The separately built diagnostic ROM
`cb01ca567466a8ed436195dad48998f6130146fe76af740b915cec4862584b02`
replayed all 1,048 IDs in the earlier manual-routing order and all
1,047 in the earlier page-dwell order before appending newer IDs.
#539 was in bounds at 77,629 Count in its old order. #1026 and #1144
matched in the page-dwell order.

The diagnostic ROM also returned #1431 `DIFFERENT 0x10` in all five
batches, the same 16-arm symptom documented for the framebuffer
qualification below. Its second warm batch returned #544
`DIFFERENT 0x2`, the same signature as the earlier page-dwell main
control. Both rows matched in all six full batches on the combined
candidate.

The archive under the candidate SHA-256 retains both ROMs, the main
equivalence receipt, full transcripts, scoped packets and per-ID
comparisons. The host suite ran 99 cases with three skips.

## USB framebuffer screenshots

Main at `9653070` and the framebuffer candidate used libdragon
`e356bf3f56f7`, an original NTSC N64 with Expansion Pak, direct
SummerCart64 launch, four neutral controller responders, and the same
isolated 4 Kbit EEPROM image.

| ROM | SHA-256 |
| --- | --- |
| Main | `2865b9a486f090e8a2e8cf370a365dc7b6eb1d708fb5e542530a19ea199cfe36` |
| Framebuffer capture | `739ef34aff36eb5bd237f77bf078798051b6d4cde62a172457690bf6ecc14196` |

The two cold default batches matched all 1,068 outcomes by test ID.
Each recorded 413 exact matches, 145 timings in bounds, 293
observations, one expected fault, and 216 expected skips.

The first rebased build moved resident code and data. It failed #1151
when the first accepted successor sample spanned +79,912 to +80,828 Count
after the final SP interrupt. The main sample spanned +75,533 to
+76,479. Moving the live trace and poll state to `0x801FB290` and
`0x801FBF60` in the fixed yield workspace restored the candidate to
+76,034 to +77,018, within the existing +74,000 to +77,500 Count band.
#1145 matched throughout. An additional cold boot, targeted `RUN 1151`,
warm `ALL`, and `SHUFFLE 1` kept the #1151 brackets between +76,017
and +77,095 Count.

The first repeatability boot followed an interrupted shared console
session and reported #1431 `DIFFERENT 0x10` in its cold, warm, and shuffled
batches. The cause of that miss remains undetermined. After the console
fixture was authenticated, both ROMs passed their cold batches and the
same targeted #1431 and #1511 sequence. Each produced four raw packets
with 80 arms, a maximum poll lateness of 5 Count, and all scored
observations within the existing bands.

The final warm `ALL` and `SHUFFLE 1` matched all 1,068 main verdicts,
including #1431. That repeat cold boot reproduced the earlier #1152
force-only color mismatch `DIFFERENT 0x40` with the exact
`D44CA16D/73817381/03870381` surface hash and pixel pairs. The same
scoring code reported that tuple before the USB change, in generation 2
of the archived `6876e2d2…` qualification. The warm and shuffled
suites passed #1152.
[Earlier narrow shade-blend result](memory.md#rebased-default-and-targeted-qualification)

SummerCart64 deployer v2.20.2 saved the native 320×240 PNGs. The summary
and first results page matched the generation 1 report. The timing
detail matched generation 2 after `RUN 24`, which measured 129 Count
in its 129–130 Count band. `SHOW 524` selected its detail screen
without changing the generation, and `REPORT` returned the same
generation 2 results after the captures. The checked-in images use
2× nearest-neighbor scaling.

The screenshot ROM displays `6d02568` and includes the polling-placement
fix recorded in `90bed46`. The clean rebuild at `e5d43a4` changed only
the displayed revision in the resident and overlay sections. The
validation archive under the framebuffer ROM's SHA-256 retains both
ROMs, complete transcripts, diagnostic packets, and the native and
scaled captures in `usb-framebuffer-landing/`.

## Indexed writeback spacing and pending-wrap observers

Current main at `ad67912` and the full candidate stack at `6816354`
used the pinned libdragon `e356bf3f56f7`, original NTSC N64 with
Expansion Pak, direct SummerCart64 launch, four neutral controller
responders, and the same isolated EEPROM image. The byte comparisons located every rebuild difference in the
displayed Git revision and derived cartridge checksum for both
the archived main image and the candidate that qualified #1361.

| ROM | SHA-256 |
| --- | --- |
| Current-main hardware baseline | `17a927189258fadad7d8056d66856cbf9738bc2280c75b83db9f0c63ead3da44` |
| Current-main rebuild | `0772b001aa15f06fb74f10b10baf4f9ab71c31559ea46bfa1ba41726f205d56b` |
| Landing candidate | `4c1c284deb5c9f320cf8b468f1971afc556ee7b054e1efbc6c6ecff9bb4287d6` |

The landing ROM matched all 1,066 shared test IDs in both the cold
startup and warm `ALL` batches. Each candidate batch recorded 413
matches, 145 timings in bounds, 293 observations, one expected fault,
and 216 expected skips. The two additional rows are the on-demand
#1361 indexed writeback test and #1511 late-poll observer. Both passed
their targeted runs with complete raw packets. #381, #1025, and the
reworked #1431 matched on both full runs. USB selection also completed
for #24 and #524.

OBS returned a 1×1 placeholder on the screenshot attempt. The README
kept its earlier verified captures for that landing. The landing archive
under the candidate SHA-256 retains the ROMs, full USB transcripts,
per-ID comparisons, and scoped raw packets.

[Indexed writeback phase qualification](cache-writeback.md#fixed-vi-interrupt-phase)
· [Pending-wrap observer qualification](rdp-commands.md#fixed-early-and-late-polling)

## ROM verdicts and timing placement on current main

Unchanged `main` at `010f528` and the rebased candidate used libdragon
`e356bf3f56f7`, an original NTSC console with Expansion Pak, direct
SummerCart64 launch, four neutral controller responders, and matching
isolated EEPROM images. Each ROM had its own console lease and used the
full default test selection.

| ROM | SHA-256 |
| --- | --- |
| Main | `bc0bcf73ff5478bfbce2b046bbf611cd00849e50ea4ee7fe471ec16840c70bc7` |
| Qualified candidate | `17a927189258fadad7d8056d66856cbf9738bc2280c75b83db9f0c63ead3da44` |

The candidate's cold startup, two warm `ALL` runs, and shuffles
`1`, `3735928559`, and `1` matched all 1,066 baseline outcomes by
ID. Each batch had 413 matches, 145 timings in bounds, 293
observations, one expected fault, and 214 expected skips. A separate
cold and warm run also matched the baseline.

The scoped #1440, #1443, #1492, and #1157 reruns passed. All four
#1443 packets passed the strict host replay with the original
bounds. The #1440 and #1492 packets passed their timing decoders.
#24 measured 130 Count in its 129–130 Count band, and #524 returned
the expected observation.
[PI launch-phase controls](contention.md#integrated-pi-launch-phase)

The clean build at `9f29e7a` differs from the qualified ROM in the
displayed revision and the derived cartridge CRC. The PI asset and all
overlay bytes have the same placement and contents.

OBS returned a 1×1 placeholder during the run, so qualification used
the cartridge's USB reports and the checked-in screenshots were retained.

The exact ROMs, ELFs, complete USB transcripts, raw packets and
per-ID comparisons are indexed by the qualified ROM SHA-256 in
`rom-verdicts-layout-landing/` on the validation drive.

## SP row and CPU issuer observer controls

ROM `b85e9b6e0737682c07f235ad94ef58b39dfdfd1dbff04350f53f70c1284fcc78`
matched all 1,066 outcomes from `c3c8e2a` on cold startup and warm
`ALL`. Both used the original NTSC console with Expansion Pak, direct
SummerCart64 launch, and four neutral controller responders. The scoped
#1440 and #1492 tests passed before and after warm `ALL`. The neighboring
#1491, #1493 and #1494 passed their scoped runs.

#1440's 256×8 STATUS brackets lay within 2,349–2,482 Count in both
packets. Every bracket overlapped the integrated timing band and every
256×8 minus one-row contrast passed. #1492 measured 148 Count for the
cached 96-step sham with DMEM data in both packets. Its cached 96-step
SW-minus-sham contrast was 338–339 Count across both data banks.
[Row observer controls](rsp-dma.md#matched-status-sampling-cadence) ·
[Cached issuer controls](memory-map.md#cached-issuer-residency-control)

The ROM-hash archive contains the diagnostic and final images, the
complete USB transcripts, raw packets and comparison in
`sp-observer-controls/`.

## ROM verdicts and timing placement

The default comparison used `main` at `c3c8e2a`, libdragon
`e356bf3f56f7`, the original NTSC console with Expansion Pak,
direct SummerCart64 launch, four neutral controller responders,
and identical isolated EEPROM images.

| ROM | SHA-256 |
| --- | --- |
| Main | `1279cddca199d14ada0c4741762ea72f4b217cdfdaf0308be65ae5bdd056c3b1` |
| Per-visit SP issuer control | `13ba17ce09731d874d29fac63809e892ae095751b696aabc8b45d5487fbc278c` |
| Cold repeat before the SP CPU range replay | `7839144b21152da689c096cbf275f495606d9bd73633063cd45c1c6f48cf78e2` |
| Final | `3dc3b7d73d0597c19ffdcf92f455ad1e71b247fad03748c7e4ef22580544b353` |

The final ROM matched all 1,066 baseline outcomes by test ID on
cold startup, warm `ALL`, and `SHUFFLE 3735928559`. Each batch had
413 exact matches, 145 timings in bounds, 293 observations, one
expected fault, and 214 expected skips. The targeted #1137, #1491,
#1492 and #380 reruns passed. Both SP CPU packets passed the execution
and timing replays, and #1157 passed the strict timing replay in all
three full batches.

The five warm and shuffled batches on the per-visit control matched all
1,066 `main` outcomes. Its cold batch returned the documented #1160
four-row list-placement result `0x100`. The CURRENT contrast was
−74…+7 Count against the original −700…−50 band. Both warm `ALL`
runs, all three shuffles, and the preceding candidate's cold batch
passed #1160.

The next cold repeat passed #1160 and reported #1137 result `0x2`.
Its immediate observer bracket closed at +110 Count against the
original +96 limit. #1137 matched on the warm `ALL` and shuffle. The
warm and shuffled outcomes matched all 1,066 baseline IDs. The final
build changes only the on-demand SP CPU opcode grader from this repeat.

An earlier observer placement moved #1157 by 32 bytes. The NOP contrast
lower bounds in one visible visit moved to 419–421 Count for terminal
CURRENT and 416–417 Count for raw MI.DP, below the 425-Count lower
limits. The rebuild aligns the observer to 128 bytes and links its
report callback after timed code. #1157 passed its original strict
bands in all six batches of the per-visit control and the scoped rerun.

The prior snapshot returned the documented #1431 code `0x2` on one
boot and the documented #541 port-2 reset result `0x2` in one shuffle.
An independent boot of that identical ROM passed both tests cold and
on two targeted reruns of each. Both #1431 raw packets passed the
schedule, cursor, data and timing replay. The archive retains the
outliers.

The scratch relink displaced the I-cache wrappers and the #1157 and
#380 observers. The linked #1453–1457 wrappers remained outside the
target indices, including the code executed after the calls.
The shifted ROM `5db294057f95…` matched all 1,066 baseline IDs on
cold startup. Targeted #1453–1457, #1157, #380 and #1024 all reported
`MATCH`. The #1157 decoder independently confirmed its signed timing
bands. The linked #380 observers retain the same placement in the
final build. The retention callback also runs if #380 skips during
setup, so the next USB report contains no stale receive-queue traces.

Both optional #1162 ROMs completed a cold default suite and a scoped
rerun. Their only differences from the main baseline were the
replacement of #1157 by #1162. Both reported `MATCH` and passed the
strict host replay, including the Z-update interaction in mode 2.

| Optional ROM | SHA-256 |
| --- | --- |
| Mode 1 | `0d2d7c9bca059b0b046dea82f695467b7cc31f192c25eb43b848b6e5be9e35ba` |
| Mode 2 | `278b08d0e6a9055555e562568168fa58d7b4ec9dc2bf573f0f76f47c2ad80d16` |

The final SHA-256 directory on the validation drive retains the ROM,
ELF, complete USB transcript, raw packets and per-ID comparison in
`rom-verdicts-and-layout/`. Its index links the baseline, shifted-link
control, optional ROMs, and earlier measurements.

## Startup splash and 32-Count LoadBlock observer

Independent cold boots of `main` at `67cd83d` and two cold boots of the
candidate at `c2a569b` used libdragon `e356bf3f56f7`, the same original
NTSC N64 with Expansion Pak, direct SummerCart64 USB launch, and four
neutral controller responders. Both uninstrumented candidate runs
matched all 1,015 baseline outcomes by ID.

| ROM | SHA-256 | Exact matches | Timings in bounds | Observations | Expected fault | Skips |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Main | `c562467142279bb8ca4aaa13b0217968d2fda3b82f7a49de33f7830f0265a1db` | 412 | 145 | 284 | 1 | 173 |
| Candidate, both boots | `febcee18330bc908d388a3e40ddeaa5abdfc0e24e9b32568e8700d5fa7f817de` | 412 | 145 | 284 | 1 | 173 |

Two separate cold full-suite calibration boots captured the version 3
#1464 packet after the test's measurements. Both packets passed the
schedule, cursor and data checks. The four version 3 terminal bands
are narrower than the version 2 bands for their respective observers.

| Repeated minus single | Calibration A, Count | Calibration B, Count | Version 3 band, Count |
| --- | ---: | ---: | ---: |
| 2,048 bytes, NOP | 4,596–4,764 | 4,593–4,763 | 4,700–5,150 |
| 2,048 bytes, PipeSync | 5,069–5,234 | 5,041–5,234 | 4,990–5,310 |
| 3,200 bytes, NOP | 10,062–10,196 | 10,032–10,132 | 9,900–10,350 |
| 3,200 bytes, PipeSync | 10,607–10,735 | 10,606–10,736 | 10,500–10,900 |

The ROM scores whether the median bracket overlaps each band. An early
uninstrumented build missed the #1137 schedule while raw MI.PI was set.
The splash now acknowledges a completed startup transfer when PI was
clear on entry. #1137 passed on both uninstrumented holdouts with MI.PI
clear. The first instrumented calibration boot reported a #1144 miss.
The second calibration and both uninstrumented holdouts passed #1144.

The validation archive under the uninstrumented candidate SHA-256 retains
the ROMs, full USB transcripts, raw calibration packets and comparison
in `startup-splash-observer-landing/`.

## Standalone fixture migration

Independent cold boots of `main` at `b1e16be` and the rebased candidate
at `05789d0` used libdragon `e356bf3f56f7`, the same original NTSC N64
with Expansion Pak, direct SummerCart64 USB launch and four neutral
controller responders. Both ROMs ran the full default batch.

| ROM | SHA-256 | Rows | Exact matches | Timings in bounds | Observations | Expected fault | Skips | Complete USB report |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | `3ce0b7a27613a3c5a520f13ba0f59796e1108d137273a88e7f034fc18dfade32` | 910 | 383 | 145 | 284 | 1 | 97 | 107.617 s |
| Candidate | `1e61860b7e559f49bb654ba28fd220cead322cfdacf05c95d2bf7d9243a536c7` | 1,014 | 412 | 145 | 284 | 1 | 172 | 115.088 s |

All 910 existing outcomes matched by ID. All 29 added default checks
matched, and the 75 added on-demand rows skipped as intended. Timings
are measured from power-on. In a separate on-demand timing batch, the
eleven checks selected for the final promotion each reached their USB
report within 1.7 seconds. The longer #1407, #1418, #1433 and #1437
sweeps matched in the same batch and remain on demand.

The initial candidate and an instrumented repeat both failed #1405,
#1462 and #1463 cold. At #1405, the original 192-Count target redirected
the last eight texels on the cold repeat. The revised 288-Count arm
checks the same complete-upload outcome at a later append. The SP
tests now establish a blank NTSC field before starting their DMA.
All three checks passed in the final default batch and in USB reruns.

The validation archive under the candidate SHA-256 retains both full
transcripts, the ROMs, the row comparison and the diagnostic captures
in `migration-landing/`. OBS did not respond to the screenshot preflight.

## Single-ROM landing and screenshots

Independent cold boots of `main` at `dd5c328` and the rebased candidate
at `cc5d34d` used the pinned libdragon SDK, the same original NTSC N64
with Expansion Pak, direct SummerCart64 USB launch and four neutral
controller responders. Both ROMs ran the full default batch.

| ROM | SHA-256 | Rows | Exact matches | Timings in bounds | Observations | Expected fault | Skips |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | `9f1ad1a54069e7e8b6f44a3315aed93ea801ba3a2d0c7171954997514a2d136f` | 873 | 373 | 145 | 284 | 1 | 70 |
| Candidate | `54c0f7bec31580509d9944f7a41d2f877553c62cf61049395e72fd01f2008df1` | 910 | 383 | 145 | 284 | 1 | 97 |

All 873 existing outcomes matched by ID. The ten added default checks
matched, and 27 added rows skipped as intended. Both ROMs passed #541.
The candidate also completed USB reruns of #24 and #524. This run's
screenshots show the candidate startup summary, results page 1 of 91 and
the timing detail for #24. All three optical packets matched their USB
generations, including the summary counts and the values of each visible
result. The validation archive under the candidate SHA-256 retains both
complete transcripts, the ROMs, and the optical verification.

## Single-ROM startup build

The root build now packages the full suite with its instrumented IPL3.
The executable sections, overlays and IPL3 bytes match the preceding
default ROM. Only debug symbol data and the header checksums differ.

On the same NTSC Expansion Pak console with direct SummerCart64 and
four neutral controllers, the preceding ROM completed the full report
in 107.876 seconds from power-on. The rebuilt ROM completed its repeat
in 107.629 seconds. All 910 outcomes matched by ID, including the 873
pre-branch outcomes. The initial rebuilt run recorded the previously
observed port 2 reset-response result `0x2` at #541. The previous ROM and
the rebuilt repeat both passed #541 with the existing timing bounds.

All eleven startup and cadence packets passed their host checkers.
`RUN 1360` matched on demand and left the short #1353 packet byte-identical.
The rebuilt ROM SHA-256 is
`8fb58fd74dfdff50d894b5ddc12fb509dd7f2f2e21dc75999e0d1a50bef9f3d5`.

## Consolidated ROM build

The root build replaced seven standalone fixture builds. The default
ROM ran cold through direct SummerCart64 on the same NTSC Expansion Pak
console with four neutral controllers. It reached the first report marker
103.603 seconds after power-on and completed the report at 107.611 seconds.
All 910 outcomes matched the preceding default by ID, including all 873
pre-branch outcomes. The resident loadable ELF segments were byte-identical
to the preceding default. The only overlay differences were three source
line numbers on a cache-probe assertion path.

Eight standalone cold controls from the earlier build passed their packet
checks on the same console. Each DPC arm differed in one loaded RSP opcode.
The Count reset and retain ROMs differed in one IPL3 instruction and the
header CRCs.
Production and reset waited for the deadline. Retain inherited a Count
above the deadline and proceeded immediately. The cold VI cadence packet
covered 4,352 callbacks and twelve Joybus anchors.

The consolidated default ROM SHA-256 is
`cfd9e4df782eaedf5a6649ad8ed12a51f10dde365aea01265c2e0e66b6689c4a`.

## Default suite timing with SDK compression

The default build uses libdragon's normal ELF compression level 1.
Packaging with compression preserved the exact linked ELF from the
short-cadence qualification. One cold direct SummerCart64 boot of each
ROM on the same NTSC Expansion Pak console used four neutral controllers.
Times start at the power-on relay command and end at receipt of the
specified USB result marker. They exclude upload and the power-off wait.

| ROM | Catalog rows | Non-skipped | First result marker | Complete report |
| --- | ---: | ---: | ---: | ---: |
| Pre-branch `25004ef` | 873 | 803 | 103.485 s | 107.509 s |
| Current default | 910 | 813 | 103.841 s | 107.849 s |

All 873 existing outcomes matched by ID. Ten new rows ran by default.
Twenty manual RDP rows, six cache-victim rows and the full cadence row
were available on demand. The decoder checks also passed for the short
VI cadence, first-retrace SI, Count, pre-clear RDRAM, and all three MODE
packets from the compressed ROM. Its SHA-256 is
`b8298bc926cc3a6e7d0ee836a92181f23e76e1936b0bc6975b1f95558f5a7146`.

## Startup tests in one default ROM

The final 909-row ROM ran cold on the NTSC Expansion Pak console through
direct SummerCart64 with four neutral controllers. All ten startup and
Count rows matched, their raw packets passed the independent checkers,
and all 899 existing outcomes matched by ID against a fresh cold baseline.
The preceding image also matched all 899 outcomes on a cold boot and
a shuffled rerun. The final image assigns a separate report code to
startup fixtures unavailable on the selected launch path.

The NOP, canonical START and alias all began with START, END and CURRENT
at `0x1A0000`. The phase and mailbox packets shared both initial controller
reads and their SI brackets. The phase packet contained 4,352 VI callbacks
and 12 Joybus anchors. Its late 256-field spans gave 783,525.512–783,525.543
Count per field. In the regular Count test, the write-zero arm released at
4,098 Count after waiting at the 4,096 deadline, and the retain arm passed
the guard at 8,215 Count without waiting. The pre-clear packet passed its
image, mapping and clear controls. All three MODE schedules passed their
functional checks across four selectors.

ParaLLEl N64 `ea21ee2` with the documented batch exclusions ran the combined
startup through the results screen. The phase, mailbox, Count and pre-clear
rows matched. The three DPC arms timed out polling for RSP BREAK, even
though the PC had reached the instruction after BREAK between arms.
RI_SELECT was already `0x14` at Stage 1 entry, so the MODE rows reported
that a fresh calibration record was unavailable.

An independent build at the same Git revision reproduced the final ROM
byte for byte. Its SHA-256 is
`007519354d26b65c68184aa0e255bbe03e0f1bbbfdf20aa79b28da26f3e42e72`.

## Integrated startup, Fill4 and cache-victim probes

The default ROM built with libdragon `e356bf3f56f7` reported
899 rows on a cold direct SummerCart64 boot and on a shuffled
rerun. The same NTSC console, Expansion Pak and four neutral
controllers ran a fresh 873-row baseline. All 873 existing
outcomes matched by ID in both comparisons. The added rows
were the 20 manual RDP cases and six on-demand cache cases.

The first cache phase integration missed its 8-Count launch
limit. An early preparation change alone still left a visible
arm late. Moving the uncached packet writes beyond the timed
launch let all 1,344 arms complete. The observed launch offsets
were 2–4 Count after the target.

An intermediate cold build returned bit 7 in #1137. Its prefix
retry closed 214 Count after END and saw CURRENT `270118` with
STATUS `1E8`. The corrected observer takes its retry samples
before writing the offer to the report. The existing 128- and
192-Count limits and register checks apply. The row passed a
scoped cold boot and eight targeted reruns, then matched in
the final cold and shuffled full-suite runs.

All 19 Fill4 variants matched their standalone functional
references, and the manual #1109 case matched on its own cold
boot. All six cache rows passed their packet checks. The ten
startup profiles passed their functional checks, with production,
development reset and development retain controls for boot Count.
The boot phase and first-Joybus packets matched byte for byte
when retrieved again after a result-row rerun.

The first integrated MODE settling boot started the early-read
case around 8.63 million Count after IPL3's reset. An exact
standalone repeat started at 6.66 million and returned code 25
after the early MODE read on all four selectors. A matched
standalone wait control shifted the case from 6.68 to
8.70 million Count. Both arms observed code 26. An exact repeat
of the standalone access ROM also returned code 26 outside its
historical reference. The integrated settling and access
profiles produced code 26 with per-read Count apertures that
matched the earlier measurements. For each integrated profile,
the third cold boot passed the readback comparison against its
first two cold boots. The historical reference packets and
checks were retained.

The final default ROM SHA-256 is
`cc367f288949c8c32b100b739e8375b6c16e338eb4de8066b63e8f8caf9ffebb`.

## Wide integer, control flow and SI polling

Independent cold boots used the pinned SDK, an NTSC N64 with Expansion
Pak, four neutral controllers, and SummerCart64 direct boot. Both ROMs
ran the full default batch. The candidate at `3322dba` was based on
`main` at `5bfe641`. Builds after rebasing onto `d015b41` reproduced both
tested ROMs byte for byte using the original build labels.

| ROM | SHA-256 | Rows | Exact matches | Timings in bounds | Observations | Expected fault | Skips |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | `7cf1e5f50abb619dcd74b9a924faebcd944f783bbd8cb74ebadb4380fba4e9ad` | 853 | 354 | 145 | 284 | 1 | 69 |
| Candidate | `6634881b171fbd3036e270c006fa68dcf1bbd2b74e32eee54ecce8c01389a32e` | 872 | 373 | 145 | 284 | 1 | 69 |

All 19 new rows matched. All 853 existing verdicts and skip reasons
matched by test ID. The linked BREAK in ID 1 moved with the code and
reported the expected exception and cleanup on both boots. USB reruns
of IDs 24 and 524 also returned on both boots. That run's screenshots showed the
startup summary, results page 1 of 88 and the timing detail for ID 24.
All three optical packets matched the corresponding USB records.
[CPU fixtures](../cpu.md#wide-integer-and-control-flow-checks) · [SI fixture](../si.md#si-completion-during-cpu-polling)

## Numeric test order

The numeric-order captures use ROM
`bd9c6591d16b87173521438355b27592f27ecb73cd49797e95b79d11b708046f`
(source `7640017`, libdragon `e356bf3f56f7`). An independent cold boot
of `main` at `7eda99f` used ROM
`3d951845cea8e8ee44b6651ccc4253ea39dcdcc6eb1fb1c6fc56345b2518a795`.
Both used the same NTSC N64 with an Expansion Pak, four neutral
controllers, and SummerCart64 direct boot. All 850 outcomes matched by
ID: 354 exact matches, 145 timings in range, 284 observations, one
expected fault, and 66 default skips. The candidate report lists IDs in
ascending order. The results capture showed page 23 of 85 (IDs
#312–321) with complete test titles. USB reruns of #24, #524 and #1157
completed with expected results. All three optical packets matched
their USB reports.

On the candidate's cold run, #15 matched with incoming BadVAddr
`FFFFFFFF` and used its own seed `A0123457` for the guarded exceptions.
An intermediate build placed #1153's wait code on the same
instruction-cache lines as its timed loop. Inlining that wait restored
#1153 on the final ROM. #1157 passed the strict host timing checker on both
cold runs and on the candidate's targeted rerun with the existing bounds.

## Independent recovery and reserved test memory

The captures use ROM
`3d951845cea8e8ee44b6651ccc4253ea39dcdcc6eb1fb1c6fc56345b2518a795`
(`bbff91f`, libdragon `e356bf3f56f7`) on an NTSC N64 with an Expansion
Pak, four neutral controllers and SummerCart64 direct boot. The 850-row
cold batch recorded 354 exact matches, 145 timings in range, 284
observations, one expected fault and 66 default skips. The results image
shows page 13 of 85 (IDs #710–719). USB reruns of #24, #524 and #1157
completed with expected results. All three optical packets matched their
USB reports.

A separate cold boot under the same setup used `main` at `c727ff2` with
ROM `3680297309307b606947307244479ce6aaad6d35315c70cbfe222c93f5e2c696`.
The comparison covered all 851 baseline IDs. The candidate retired #2,
and #1 reported the expected breakpoint at its new instruction address.
On this boot, `main` recorded #1155's second-arm END-to-DP bracket at
149–231 Count against its 88–224 band. The candidate recorded 124–150
Count for that arm and matched all other retained result outcomes.

The landing ROM's two cold captures and two targeted #1157 reruns matched
the launch phase, scanout origin and SP DMA source across each visible NOP
pair. The largest final END-to-CURRENT active-minus-idle bracket was
707–865 Count. The host ceiling for that bracket is now 875 Count.
The guest's END schedule and the other host timing bands keep their
existing limits. The cold captures and targeted reruns all pass the host
checker with that calibration.

## Overlays with the numeric test registry

Main at `0982dfd` and the rebased overlays each completed an independent
cold startup on the same NTSC N64 with an Expansion Pak, four neutral
controllers, SummerCart64 direct boot, and libdragon `e356bf3f56f7`.
Both reported all 853 rows in ascending ID order with zero unexpected
results. The per-ID comparison found only the expected #1 BREAK address
relocation from `80014DCC` to `800812A0`. #1144 matched on both boots.
#1157 passed the strict host timing check on both boots.

| ROM | SHA-256 |
| --- | --- |
| Main | `e335c1faef1bee5011bcd5b3c7556418cedda48acd7db81fc80d605910f74a62` |
| Rebased overlays | `cce8f8ec56c2e6c04e41590ddc2133a39a34f99e284759e3119990cb201d6556` |

After rebasing onto `13e2b94`, both rebuilt default ROMs had byte-identical
loadable segments after substituting the displayed Git revision. The
packaged overlay bytes also matched the tested ROM.

## Overlays rebased onto heap-free main

The all-resident control rebuilt byte for byte as
`3d951845cea8e8ee44b6651ccc4253ea39dcdcc6eb1fb1c6fc56345b2518a795`.
The default ROM sources were the same at `03a80e8` and `f734e21`.
Both overlay builds completed all 850 rows on an NTSC N64 with an
Expansion Pak, four neutral controllers and SummerCart64 direct boot.
The cold outcomes matched the all-resident control, with the expected
BREAK instruction moving from `80014DCC` to `800812D0`. Both warm grouped
shuffles matched their respective cold outcomes.

The rebased build includes main's #1024 fix, which polls only MI.SP once
SI is acknowledged and the fixed checkpoints are complete. The SP
completion brackets on both arms were within the original limits. #1160
matched in both batches and on an individual rerun before the alignment
change. Its earlier cold excursion did not recur.

#1040's four-instruction observer linked at `800939F0` before the change
and at `80093A00` afterward. Starting in the first half of a 32-byte
instruction-cache line reduced the first idle aperture from 37 Count
to 15 cold and 16 warm. The two cold samples both started at +199
Count, and DMA BUSY and FULL were clear around the read. The previous
overlay build based on `9f9c516` had placed the same probe at `80093FF0`
and recorded 41 Count. The #1040 limits stay at their qualified values.

The initial alignment moved #1157's observer code by 32 bytes. Its first
matched END offers moved from +2,145–2,147 to +2,175 Count, with the same
VI line, origin, SP source and relative opening sample apertures. The first
blank draw opening showed −808 bytes of cursor progress difference in both
batches, eight bytes beyond the original lower bound. Both pre-change
batches passed the original bound.

Handling an incomplete #1040 trial before entering its scoring path let
the aligned probe fit without moving #1157. The final probe starts at
`800939E0`, and the RDP overlay bytes from #1157's observer at `80094060`
onward match the pre-change ROM. On cold boot, grouped shuffle and
`RUN 1157`, the learned END returned to +2,141 Count and the blank-draw
opening returned to −728 bytes. All three passed the original #1157
bounds, and #1040's first idle aperture was 16 Count.

The final cold batch had one #1144 mismatch. In a settled trial, the
immediate END sample caught the old CURRENT with DMA_BUSY clear. The
held sample reached the new END and FullSync completed. The same
mixed sample occurred in an all-resident shuffle in the immediate arm.
#1144 ran before the changed #1040 code in the cold batch, and its
instruction bytes match the pre-change overlay. The grouped batch
matched #1144 and had zero unexpected guest results.

| ROM | SHA-256 |
| --- | --- |
| Rebased control | `eb5b221e81d3070b4879e3293ff9272203e47d78335214e808238ef3bde12a90` |
| Initial alignment with the #1157 timing miss | `916a0b03b73b8874db6dd23602eeb55dfb12e720badf36ff6d59f66e955e0139` |
| Alignment preserving the #1157 layout | `35f2f85088fef67bf89625cc62446157c3ccf3c98392a86f32da3324191f9385` |

## Overlays rebased onto the summary skip labels

The build based on `9f9c516` reported 849 rows on a cold SummerCart64
direct boot and a warm `SHUFFLE OVERLAYS 1`. All three ERET cases ran
from the CPU overlay and matched. The two on-demand cases were run
individually over USB.

The cold and grouped batches both flagged #1024 and #1040. In #1024
the SP completion bracket in the idle-AI arm ended at 79,127 and
79,163 Count, above the 76,000 limit. The all-resident summary capture
`5ba1fff45167adef92b1331b27c98fa79fc623084ee9239298cc7b319ae470ed`
also flagged #1024, in the active-AI arm. In #1040 the first no-DMA
DMEM read took 41 Count in both overlay batches against a 40 Count
limit. #1160 missed its four-row list-placement CURRENT band on the
cold run by six Count and matched in the grouped run. The all-resident
capture matched #1040 and #1160.

The invalid-directory ROM displayed `Overlay load error` in the summary
header and counted 783 unexpected skips and 66 default skips. USB
reported one load error and distinguished it from 782 aborted rows.

| ROM | SHA-256 |
| --- | --- |
| Rebased overlays | `95af5d49641b5d2933f58121978dd34120d99c4c4b9d202d01c2f5da44a97060` |
| Invalid overlay directory | `ba85a43887666ce777981c0f8ffe43993232b77500dd78479a27a02ed3f439f9` |

## Boot overlay and load errors

The eleven-overlay ROM ran all 844 catalog rows in an ordered cold boot and
a warm `SHUFFLE OVERLAYS 1` on the NTSC N64 with an Expansion Pak and
SummerCart64 direct boot. Both batches had zero unexpected results. The
entry and `main` snapshot markers matched, and ID 182 identified the cart.

A diagnostic ROM with one byte changed in the overlay-directory magic
displayed `Overlay load error` in the summary. The USB report identified
test 100 and overlay group 11. It recorded one load error, 779 rows
skipped because the batch stopped, and 64 normal skips. A targeted
`RUN 24` reported its own load error.

| ROM | SHA-256 |
| --- | --- |
| Ordered cold and grouped shuffle | `4ca8c9a535663a7c5520d2bef0de20bfd3df64a21f0878973d9673752ae8ca0d` |
| Invalid overlay directory | `2387b586496408e5bad23054af90f624ebebb33ae4bba17013afb403949dd330` |

## Ten fixed-address test overlays

The 763 overlay-backed rows preserve the default 844-row catalog,
including its order and labels. On an NTSC N64 with SummerCart64
direct boot, the ordered cold batch and warm seed-1 shuffle had
zero unexpected results. After switching groups, targeted runs
reproduced the CPU BREAK at `8008126C`, its cleanup sentinel,
the Count timing result, and the RAM observation. Both cold
reports before and after the migration exported the same 406
trace record families.

| Boot | ROM SHA-256 |
| --- | --- |
| Ordered cold, warm shuffle and targeted reruns | `dd75b7b2c95ce15dde2cf7519c4acc0ae869ea05b8e83f1ce0caee2f8d126544` |
| 4 MiB cap and targeted reruns | `701152d08f30f7de246ba9a138b904142bb8502f3a37b5d4357c9975304eb706` |

The 4 MiB ROM capped the SDK and stack at base RDRAM with the
Expansion Pak installed. It had zero unexpected results and 21
documented Expansion Pak skips. All 79 host tests passed.
[Overlay and RDRAM layout](../development.md#test-overlays)

### Lower heap extent control

Two focused 4 MiB-cap ROMs held 16 KiB allocations until malloc
returned no space, checked both ends of each block, then freed
them. The second ROM added a heap extent at
`0x8013E000–0x8019FFFF` before using the SDK's existing extent
above scratch. Both ROMs leave the scratch arena in place.

| Heap layout | Cold blocks (lower + upper) | Warm blocks (lower + upper) |
| --- | ---: | ---: |
| SDK extent | 0 + 82 | 0 + 72 |
| Lower and SDK extents | 24 + 83 | 13 + 83 |

The 392 KiB lower extent held 384 KiB of allocation payload
on the cold run. Total payload capacity increased by 400 KiB
cold and 384 KiB warm in this control. The production ROM
continues to use the existing heap layout.

The control and two-extent ROM SHA-256 values are
`780a5b33a87b4145064607aa220c9c042555ea633b872445caa302a257b58245`
and `d6970c5cb6ad21411cc5dc0e96a4a8d500241a0ee08a5636537297ce4f1d0a80`.
The ROMs, source, and USB reports are archived by ROM SHA-256
under `Accu64Validation/runs`.

## Fixed-address CPU and RAM overlays

On an NTSC N64 with SummerCart64 direct boot, the overlay ROM
`898de787810211b3917f27d777fcebfce271af3c9194b6c635f4509df7b302a1`
reported all 844 rows without unexpected results in the ordered
cold boot and warm seed-1 shuffle. Targeted runs switched between
#1130 and #24 in both directions. The CPU BREAK issued at
`80180458` inside the overlay, and the cleanup sentinel matched.
The 4 MiB-cap ROM
`7d585a66a784e60a45ba3f004dbe69c228866e72e11a29df36bcb836ac4f5d24`
also matched with the 21 documented Expansion Pak skips. An
invalid overlay entry in a diagnostic ROM reported a load error
and the next CPU test reloaded successfully.
[Overlay layout](../development.md#test-overlays)

## Shared arena console capture

The shared-arena validation used an NTSC N64 with an Expansion Pak,
four neutral controllers, and SummerCart64 USB direct boot. The
console was off for 5.030 seconds before booting source revision
`8d6b7da` with libdragon `e356bf3f56f7`. The captured ROM SHA-256
is `f25e3b4c8d73567f99f3b07ecca84e19a5f26c9b0973195755bffd8b9d775d8d`.

The summary shows 352 exact matches, 145 timings in range,
282 observations, one expected fault, and 64 documented skips.
The two missing observations shown on screen are the manual
SI ROM-DMA probes #1289 and #1290.

The 844-row cold batch, two warm `ALL` batches, and warm
`SHUFFLE 1`, `SHUFFLE 3735928559`, and `SHUFFLE 1` batches
had zero unexpected results and identical scored outcomes.
The targeted `RUN 24` and `RUN 524` USB round trips also matched.
The corrected cold summary and results, ID 24 timing detail, and
warm results page decoded to the corresponding USB packets.
All 79 host tests passed. The USB transcript SHA-256 is
`700cffbd5ba6c854f14c6002740dc23c96452bee039768fea962c89d0b0b33c0`.
The ROM and capture evidence are archived by ROM SHA-256 under
`Accu64Validation/runs`.

## Reserved RDRAM across batch orders

The arena changes based on `c7f7ae4` ran on an NTSC N64 with an
Expansion Pak, four neutral controllers, and SummerCart64 USB
direct boot. Each batch reported 843 rows.

| Boot and batch | Unexpected heap-fixture failures | Other unexpected results |
| --- | ---: | --- |
| Ordered cold | 0 | #1137 |
| Ordered warm `ALL` | 0 | #1137 |
| Seed-1 cold shuffle | 0 | #1147 |
| Seed-1 warm shuffle | 0 | None |

All 19 rows affected by heap layout in the earlier warm runs
passed in each batch. The four IMEM acquisition failures from the
earlier cold shuffle completed. #1035 used physical `0x400000`
throughout and passed both CPU and VI contention checks. A placement
control at `0x3C0000` with the same arena CPU buffer measured a
CPU contrast outside the calibration for that source address.

Both ordered #1137 traces captured CURRENT at `0x270050` with
STATUS `0x1E8` during the first extension. The check expected
`0x270078` at that observation. Pixels, guards and final completion
passed. In the cold shuffle, one #1147 force-only arm differed in
the color surface while its depth and guards matched.

The ordered and seed-1 shuffle ROMs were archived under SHA-256
`471b9c821a2fe170e9446bee9127b807dd7fef39e6a4dc7b458c1eec851ec68a`
and `ff04d8ad0f012a0e85e9d9a5387bf12c8c4297a6b546a6d7a52aef22ab09583d`,
respectively. All 79 host tests passed.

The 4 MiB-cap ROM
`cd56bf0998f0745580c55cbb008da677777ed86b1ef11f4f9ab3d4cd8dc825cf`
used the same console with the Expansion Pak installed. The entry
shim limited the SDK to base RDRAM and moved its stack there. The
843-row cold batch recorded 21 expected Expansion Pak skips.
The compact beam cases #854–857 and 64-row IMEM case #1046 passed.
#1137 was the sole unexpected result.

## Shared scratch arena and fixed Expansion Pak workspace

The linker reserves 1 MiB at physical `0x1A0000–0x29FFFF` and
ends BSS at `0x802A0000`. Compared with the preceding shared-buffer
layout at `0x8036FEA0`, this gives the Jumper Pak heap about another
832 KiB. With the Expansion Pak installed, the heap excludes
`0x3B6000–0x7EFFFF` and the CPU read page at `0x335000–0x335FFF`.
The top 64 KiB remains available to the SDK stack.

The 4 MiB qualification ROM
`77f7dbc71b0aac5a588771b84dd39621fa314357a75c33772424e71e4f726c99`
ran on the NTSC N64 with the X7 and four neutral controllers. An
entry shim capped the SDK memory flag and moved the stack to the
corresponding base-RDRAM address. IDs 107 and 160 both recorded
`0x00400000`, and the entry stack pointer was `0x803FFFF0`.
The 823-row cold run, warm `ALL`, and targeted reruns of #1046
and #387 completed. The only differences were the known X7 boot
VI-format result #139 and, after boot, the cartridge-write result
#1292. The menu handled the warm and targeted USB commands.

#1046 retained the same early and late instruction tags as #387
and drained exactly 64 full-width rows from the arena. #387
reported the Expansion Pak skip. The beam tests #854–857 used 40
rows at the calibrated addresses and stayed inside their existing
bands. #378–380 returned to their existing bands when their color
surface crossed the 2 MiB boundary at the corresponding offsets
within each MiB.

The new #1133 placement keeps the upper surface at `0x260000`
and allows the lower depth surface to cross 2 MiB. Two visits in
each of the cold and warm batches gave color-only CURRENT
contrasts of −709 to −531 Count for four rows and −1,479 to
−1,267 for 16 rows. The respective raw DP contrasts were −302
to −206 and −303 to −152. The Z-only and all-upper controls
stayed within their established bands. For #1023, the relocated CPU
read buffer produced −117 to −114 loads and −25,992 to −24,496
payload bytes per paired window. The CPU band is specific to that
layout. The DMA band remains at its calibrated endpoints.

The initial full Expansion Pak ROM
`3c31cb4660acca4de9dd3313c57737159b711d933aba3ce65ab7f2d75a4e0566`
completed both the cold and warm 823-row batches. The large DMA fixtures
ran from fixed addresses in both batches. Targeted runs of #1036 and
#1037 also passed, preserving the paired CPU read addresses at
`0x335840` and `0x535840`.

That run showed that the RAM coverage probe could no longer reach the
Expansion Pak through the heap. #1130 now checks the entire 4,032 KiB
of reserved Expansion Pak RAM with complementary address patterns.
Focused cold, warm and targeted checks recorded `0xF0` with 8 MiB and
zero with the 4 MiB cap. The same runs verified the early arm of #380
at half-line 516 and retained the original completion bounds.

The final Expansion Pak ROM
`2682b3020b8dea351eb9dbb13ef9940766ad27579622da88ace0572eaef3f701`
completed the 823-row cold run and targeted reruns of #1044 and #1045.
The short-write observer now brackets the payload reads in the same
poll that identifies the DMA row. All six #1044 trials and eight #1045
trials recorded valid samples at rows 4, 128 and 250, with the original
terminal and IRQ checks. #1130 recorded `0xF0`. The only difference
was the known X7 boot VI-format result #139.

## Shared RSP and refresh contention workspace

The refresh contention buffer uses physical `0x2B6000–0x2C6000`
inside the RSP progress source. Its former slot began at `0x356000`.
Both placements are in the upper base-RDRAM device and have the same
low 17 address bits. The other 42 fixed fixture addresses were identical
in the linker maps. The end of the static image moved from `0x8037FFA0`
to `0x8036FEA0`, making 64.25 KiB available to the heap.

The default control and candidate started from source `b2ad033` and used
libdragon `e356bf3f56f7`. The NTSC N64 had an Expansion Pak, an EverDrive-64
X7 running over volatile USB, and four neutral controllers. Each report had
822 rows. The candidate completed a cold boot, `ALL`, `SHUFFLE 1` and
`SHUFFLE 3735928559`. The control completed the same first three runs.
All five refresh groups (1200–1229) reported 64 samples per group.
The USB samples independently reproduced the reported extrema.
The CPU pointer chase, both SP DMA cursors and RDP command cursor matched
their respective placements. In the three matched runs, the only change
in verdict was ID 1140, which passed in the candidate after a failure in
the cold and `ALL` control runs. Both ROMs reproduced the X7 startup
format difference at ID 139 and warm-run fixture failures and resource skips.

| Default ROM | SHA-256 |
| --- | --- |
| Control | `38091413a864395f01cc3bc19642030ab183d65764893f53b6173220635ffe2e` |
| Shared buffer | `90e9116b5f74aa96d92de146379f0f167c2363353ef45ed13242f0071523588a` |

Matched diagnostic ROMs capped libdragon at 4 MiB before runtime startup
with the Expansion Pak still installed. Each cold report showed
`0x400000` bytes, an entry stack pointer of `0x803FFFF0`, and no expansion
region allocations. All five refresh groups completed on both ROMs.
Both diagnostic ROMs used two menu framebuffers and stopped answering USB
commands after the cold report. The control skipped ID 1043 for lack of
allocation space, and the shared-buffer candidate passed it.

| 4 MiB cap, two menu framebuffers | SHA-256 |
| --- | --- |
| Control | `c82c0029f94660b5d02a0bbe0b92b69d7d3b21c37d5c14c9f82685400fa82a12` |
| Shared buffer | `c23688cb295a7fc7c39bbae9c75b0e84a4d5b095d8a5a1909e564faaabd6092d` |

The capped trial with one heap-allocated framebuffer also timed out after
its cold report. A startup probe reached display initialization with the
heap break at `0x803E2000` and its limit at `0x803F0000`, leaving 56 KiB
above the break. The probe stopped before display initialization returned.
The final 4 MiB path borrows the memory-test scanout at `0x19ED80` for its
150 KiB menu framebuffer. The runner parks VI before the memory tests use
that buffer.

With the borrowed scanout, the 4 MiB-capped candidate completed a cold
boot, `ALL`, and both shuffled orders. Each run published all 822 rows,
completed all five refresh groups, and reported 14 or 15 resource skips.
ID 139 recorded the X7 startup format difference. Warm runs reproduced
the X7 ROM-write difference at ID 1292. The RAM cap exercised the suite's
base-RAM allocation and stack behavior with the Expansion Pak installed.

The final default ROM also completed a cold boot, `ALL` and `SHUFFLE 1`.
All 15 refresh cohorts passed the USB replay. Against the matching
default control, ID 1140 passed in the cold and `ALL` runs, and the
other verdicts matched in all three runs.

A capped video diagnostic sampled 16-bit VI scanout at `0x19ED80` with
the horizontal and vertical windows enabled. The summary and the detail
page after `RUN 24` decoded from that framebuffer and matched the USB
results. OBS returned a 1×1 placeholder, so the video check used the live
framebuffer and VI registers.

| Final ROM | SHA-256 |
| --- | --- |
| Default | `2fa6891a5302abaa7dcc8223073c94df688a3a92f4f028d42254ef3d70902800` |
| 4 MiB cap | `ad6c4739bc5b799a9ed3e6dbe70c24193e636ca61ae0d6e09ec0d3284c1b982b` |

## Seeded COPY16 and startup TMEM landing

ROM SHA-256 `6626490534c0e30773daa1ee51166795222911c7a28c85ecae8a5f0bca9b8a33`, source `b208203`,
ran on six NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Each 675-row boot batch had
246 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and
21 planned skips. #1125 captured all 2,048 halfwords with intact
guards each time. Its USB rerun reproduced the retained bytes and
fingerprint. #1110 and #1111 verified all eight COPY16 output pixels
at both checkpoints. #1102, #1103, #1105 and #1107 passed on
individual cold boots. The straight arms of #1102 and #1103 both
returned seed-A tag 107 at the first pixel, outside the short upload.

The three checked-in optical screenshots came from the first boot.
Their packets matched USB generations 1, 1 and 2. The #24 round
trip measured 130 Count and #524 reported all four controllers.

### D-cache index timing

Before calibration, ROM `e0c2417f557c9c9358e53afc1262fb0f209ab0e1ed1fe69ab1004cb3edfc7dde`
measured #33 at 2,636–2,637 Count across two cold boots and a
targeted rerun. All cache data and quiet-device checks passed.
DPC STATUS settled at `080` with stationary cursors after the
startup copy. The two earlier current-main controls had STATUS
`0A8` and measured 2,635–2,636 Count. The timed sweep and scratch
addresses matched between ROMs. The upper bound now includes
2,637 Count for the 16-dirty-line case.

| Targeted tests after boot | Startup TMEM fingerprint | USB wire SHA-256 |
| --- | --- | --- |
| #24, #524, #1125, #1110 | `C7BEDDD2` | `b3eb2d43f623db1547e839e45465bd91843bb227f94e39569b008fa66d2b52e3` |
| #1102 | `6D4C941C` | `a181c804434365c61faa23b6fea624c661fa76f79cdf9497972cc046b8bf4278` |
| #1103 | `C88987E5` | `047eb0b143211b3fa0ee93c13ed311359540801e55ddd40356729b7064689509` |
| #1105 | `FAFC2E79` | `fc5753b6e66d25e4eba0cd7e60ddcc084ab638d5f447abc348be6342e8b8237d` |
| #1107 | `FABC668F` | `ef83f052ec4de1efa7e22c9079bd116d04cd095be31964b6eb99e055c6dbf5b3` |
| #1111 | `294B55E0` | `f1dad31630267161b4a0db7948b16a8a0cb572300ec7d28f6b17694542f4240e` |

The tested source, exact ROM, optical captures, USB packets and
the two pre-calibration captures are archived by the tested ROM
SHA-256. The landing ELF matches the tested loadable segments
apart from the displayed source revision.
[Fixture](../rdp.md#startup-tmem-readback)

## Fidelity holdout console runs

Source `0816171` and the pinned libdragon SDK produced ROM SHA-256
`a86bd3bdc9eff787405785b5ec0075758a8594478a43447c06f48c09a26aed19`.
Three independent cold boots used the NTSC N64, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Each 648-row boot batch
had 231 exact matches, 143 timings in range, 262 observations, one
expected fault, the known EverDrive exception at #139 and ten planned
skips. Each boot then ran #1231 and #1112 over USB and selected one
COPY16 arm last.

| Last test | USB wire SHA-256 |
| --- | --- |
| #1110, seed A | `62fbbe44401970c9692303e7de8d90484b789411e110447b6d9b7bbf9fd9627d` |
| #1111, seed B | `fd5aedaef2f42910f97898c4906d30ef2c09424df6891019cc97ffc9a1a0d14b` |
| #1104, unseeded | `62f48911f967442702b6b01c8f34d496e7769b55967bdf6343570e581e4608f2` |

The unseeded run produced the tracked summary, first results page and
#24 timing detail. The three optical packets matched USB generations
1, 1 and 2. The #24 round trip measured 130 Count and #524 reported all
four controllers. Captures, the exact ROM and verification scripts
are archived under the ROM hash on the Accu64 validation drive.

## Fixed RDRAM fixtures and size-optimized C

Source `82eecc2` was built with the pinned SDK and checked on the NTSC N64
with an Expansion Pak, EverDrive-64 X7 and four neutral controllers. ROM
SHA-256 `6434f9b77b3b20c8e3c647689a50c5ccb5e40c7fa6a53740551297dd21ba7ccb`.
The ROM shares the contention RDP target with the silent PCM fixture,
retains the other fixture addresses from main, and compiles all Accu64 C
sources with `-Os`. The heap starts at `0x8037b640`.

The cold batch, two `ALL` reruns and three shuffled orders completed 643
rows each with identical verdicts. Each batch recorded 228 exact matches,
143 in-range timings, 262 observations, one expected breakpoint and eight
planned manual skips. The known X7 boot-format difference at ID 139 was the
only exception. USB `RUN 24` measured 129 Count in its 129–130 band and
`RUN 524` observed all four controllers. Independent checks reconstructed
30 refresh cohorts, 54 IMEM cursor samples and 54 graphics-yield drain
brackets. The drain brackets spanned 266,073–266,273 Count.

The main ROM and the initial fixed-fixture ROM both produced black video
for the entire 32-second observation after `ALL`. The RSP IMEM retire
(398) and branch (399) probes left the VI pointing to their scratch
framebuffer with its interrupt line set to 1023, beyond the end of the
menu field. With VI
cleanup restored, OBS decoded the corresponding menu batch on the first
or second sample after every warm report. After the first `ALL`, 72
samples over 33 seconds showed the summary and ten successive results
pages without a blank sample.

The summary, first results page and ID 24 timing detail were captured in
OBS during a separate run of this ROM. Their optical packets matched the
USB results for generations 1, 1 and 2. ID 24 measured 130 Count in the
screenshot run.

The pre-correction ROM measured 9,008 cycles at dirty LD test 711 during
the second `ALL`. Earlier phased holdouts also measured 9,008. The fixture
restores the previously qualified upper bound of 9,009 cycles and adjusts
the paired LDC1–LD bound to match the absolute endpoints. The same assembly
and operand, writeback and timestamp checks run in both ROMs.

Final USB text SHA-256
`2c5416e4f3324e09e4bd80a2514e8be00e3b1de99a9f45a50ca5a4a254bc7fa9`.
Final raw USB SHA-256
`e47e9c76c16eb8ebf19728dac52524a7d2221564e0d8e0ef60dff8d2b6226370`.

## Repeated and shuffled batches

Source `c131981`, based on `a9d15cd`, was checked on the NTSC N64 with
an Expansion Pak, EverDrive-64 X7 and four neutral controllers using the
pinned SDK. The ROM SHA-256 is
`fe8060407649a40e1c0e32281053667aafc36c4f317602dbda5d59822bf2fe48`.

The cold batch, two ordered reruns, and three shuffles finished with 643
rows each. The USB sequence after startup was `RUN 24`, `RUN 524`,
`SHUFFLE 1`, `ALL`, `ALL`, `SHUFFLE 3735928559`, and `SHUFFLE 1`.
All six full batches had 228 exact matches, 143 timings in range, 262
observations, one expected breakpoint and eight intentional manual skips.
The established X7 boot-format difference at 139 remained. All six full
batches agreed by test ID. Individual timing and observation samples varied.

The tracked summary, first results page and ID 24 detail passed visual
inspection. Their optical packets matched USB generations 1, 1 and 2.
ID 24 measured 129 Count in its 129–130
band and the targeted ID 524 run observed all four controllers. The raw
receipts independently verified 30 refresh cohorts and
54 IMEM cursor samples. The 54 graphics-yield
drain brackets spanned 266,042–266,211 Count.

An initial rebase still reproduced missing visible VI fetch after a warm
run. Stopping active scanout during vertical blank and restoring menu
scanout through a blank field preserved fetch in later batches. The
menu now keeps processing USB while it waits for a free framebuffer.
Warm paired case 753 reached 4,189 cycles and SW dirty case 719 reached
9,007 cycles in landing controls. The bounds include these measurements.
The failed controls and optical retry are retained with the qualification.

Final USB text SHA-256
`759e680a3c37e213c913552dcd063083d6f6e8ca193b8bbae9a125deb4ea963c`.
Final raw USB SHA-256
`0b065dfd7e53c72f4ac88bcd1d3a28d49c33ebdea750560af0cd41274365ec84`.

### Pre-rebase controls

This audit used the NTSC N64 with an Expansion Pak, EverDrive-64 X7 and
four neutral controllers. The unchanged ROM `92ee0eff3dd48e2a20471f66dfafebd5301457bfec8b268427ed23d69a60a21f`
reported 378 and 379 as timing tests at startup and as unscored observations
on both `ALL` reruns. An initial `SHUFFLE 1` also reproduced the loss of
visible-VI throughput at 854, 856 and 1022 and a P1 reset result that differed
from the detected controller presence.

Suspending menu scanout and switching H_VIDEO during vertical blank gave
the paced FullSync fixture a consistent contrast. ROM
`72043c7cf21470eb8e9e1b0ce4bcb129327a11d60a0925b98db4c05aa687d40c`
kept both paced rows in range through the cold run, two `ALL` commands,
and shuffles with seeds `1`, `3735928559`, and `1` again. The measured
contrasts were 175,589–175,775 and 124,995–125,056 in quarter-Count
units. The P1 reset case at 540 and controller-dependent overlap case
at 389 still differed in shuffled runs. [Retained FullSync brackets](../../tests/fixtures/paced-blanking.json)

The additional INFO preflight resolved both controller cases in the six
batches of the more heavily conditioned ROM
`c45b67ca2a8a0dd0a79f7ee63e9a6a0a8516d3aaa52b1e2c97a4f2d99d2bba84`.
That ROM also tested a longer cache sample set and explicit per-fixture
VI field setup. Its SW dirty timing reached 9,013 cycles and its paired
contrast reached 3,619 cycles. Both failures are retained in the audit
transcript (`d88e1d34ff58d225f0933eb4679a0b3c0d69c31c4a7f698657043711e4c97cec`).
A holdout with the earlier cache and VI setup and the new INFO preflight
still lost visible VI fetch in the second shuffled order. The fixture now
starts from a full field with vertical fetch disabled. The SW dirty bound
includes the observed 9,013 cycles and the two associated contrast bounds
cover the new endpoint. The eight-sample dirty cohorts and their matched
controls score the same instruction sequences.

The final ROM `a4eda9d72f9d3b2c3591d518ef778a7e4dfa256dba0d080a113bd151b43ad13a`
completed 643 rows in each of six batches with zero changed outcomes.
The sequence was a cold startup, two `ALL` commands, then `SHUFFLE 1`,
`SHUFFLE 3735928559` and `SHUFFLE 1`. Each batch had 228 exact matches,
143 in-range timings, 262 observations, one expected BREAK and eight
manual-test skips. The known X7 boot-format difference at 139 remained.
Individual timing and observation values varied. The six SW dirty medians
were all 9,012 cycles, and the paced FullSync medians independently
reconstructed from the USB brackets. The console powered off and the
neutral controller fixture was restored after the audit.

Final USB text SHA-256
`d270e46a1816704a0a3c7152dfbf533215e414407712181abd9ba6d48d0b68ea`.
Final raw USB SHA-256
`2d1712226f620285a81d72ca91fbcd3a9401be52709d3256b80378ffd3ed414c`.

## Legacy ROM CRC compatibility

The CRC and video decoder commits (`d39e524`, `27c618a`) were checked on
the NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral controllers.
ROM SHA-256 `0bcd0fa50775f78f65a1fb9e199be20588e757760c81c2a8f279dd4b2c78f3e1`;
CRC1/CRC2 `6E523B9C` / `3B945EF2`. Clearing those eight header bytes
reproduces the preceding qualification ROM, `4fdf7e75…99d725`, exactly.

After 5.025 seconds powered off, the full batch completed 561 tests:
197 exact matches, 130 timings in range, 231 observations, and one expected
breakpoint. Only the established X7 boot-format difference (139) and early
controller-fixture INFO timing (539) remained. There were no skips, missing
observations, unexpected faults or pending rows. USB reruns of 24 and 524
completed, and all three refreshed screenshot packets matched their USB
generations. The report transferred in 0.289 seconds. The successful capture
used a 125-second report window; the initial 35-second attempt
received no report. The console was powered off and the neutral fixture
restored after each attempt. This verifies X7 boot compatibility; the older
EverDrive's CRC warning still needs confirmation on that device.

## Data Matrix photo mode

Photo mode was integrated on top of `b2da612` using the
[pinned libdragon SDK](../development.md#build-locally), with full startup batches and no
excluded test IDs. ROM SHA-256
`92309c083472bb32adbe17f2a3cc1686b607e245f34b64fc4940174a2d1ba6e7`.

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted this ROM
from volatile USB after 5.030 seconds powered off. The Teensy fixture
provided neutral input on all four ports. The full batch completed **553
rows**: 197 exact matches, 122 timings in range, 231 observations and the
expected breakpoint. The X7 VI-format difference at ID 139 and the replay
board's early port 2 INFO timing at ID 539 were the only exceptions.
ID 539 measured 77,415 Count against its unchanged 77,570–77,826 range.
There were no skips, pending rows, unexpected faults or missing observations.

### Controls and screenshots

Controller movies exercised C-right on the summary, right twice to enter
and advance result pages, C-right to restore the regular view, and left to
return to the first result page. Photo mode held each page while paused.
The regular list and timing views put the guides at y=145, 156 and 167,
below the last result row and above the binary grid. All six corrected
640×480 captures were visually inspected, including the guide spacing.

The ordinary summary, results page 1 and CPU 24 detail packets decoded with
the existing optical-grid reader. The photo summary and result pages 1–2
decoded with ZXing-C++ from both the raw OBS frames and the corrected images.
Every decoded generation, summary count and result field matched USB.
The summary and result screenshots show generation 1; the timing detail
shows generation 2. USB reruns of CPU 24 and SI 524 both completed and
published complete 553-row reports.

The cold USB report contained 50,674 text bytes and transferred in
0.256 seconds. `tools/check_text.py --rows 553
--allow-everdrive-boot 139` reports only the previously documented ID 539
fixture timing on all three generations. The saved verifier independently
requires that exact exception set and checks every screenshot packet.
No test expectations were relaxed. The queue completed normally after
powering off and restoring `ed-neutral.m64`.

### Retained evidence

[Provenance and decoded packets](../photo-mode-validation.json) record the ROM
and screenshot hashes, source and SDK revisions, batch counts, fixture
exceptions, USB round trips and the durable archive location. The archive
under `~/Library/Developer/Accu64Validation/runs/92309c083472bb32adbe17f2a3cc1686b607e245f34b64fc4940174a2d1ba6e7/`
contains the ROM, ELF, raw USB text and wire stream, original and corrected
captures, controller movies, capture runner and verifier.

All 16 host tests pass, including independent C-encoder/ZXing round trips,
synthetic rotation, perspective, blur, localized damage and CRC rejection.
This qualification covers console video capture frames; camera photographs
of physical displays and emulator comparisons were not qualified here.

## Default cartridge observations and cartridge write probe

Cold boots of main at `1c988d8` and the scoped candidate at
`cab50a4` used libdragon `e356bf3f56f7` on the original NTSC
N64 with an Expansion Pak, direct SummerCart64 launch, four neutral
controllers, and the same isolated 4 Kbit EEPROM image.

| ROM | SHA-256 | Results | Unexpected results |
| --- | --- | ---: | ---: |
| Main | `a5ba3407e1076a8b24ebcb95db98789064129d194ebc7c393c18b35869924bba` | 1,051 | 0 |
| Candidate | `0ce28f2aa08d0ce24857db22e68dae51118af922169ff32075edc828e146689f` | 1,064 | 0 |

All 1,051 shared outcomes matched by test ID. Test 1292 wrote
its tag to the reserved ROM location at `0xB0100F00` and read back zero.
The candidate observed 64 eight-byte EEPROM blocks. The single
read took 42,642 Count and the verified writeback took
78,200 Count. All ten cartridge header observations matched the
packaged ROM bytes.

The validation archive under the candidate SHA-256 contains both ROMs,
the full USB transcripts, and the per-ID comparison.

## Split SP write and mapped command fetch

The integrated CWW1 ROM
`680e334c729fd4f579e3823f50a9ac2bac142cc09b990b9f4db4f4b0ba5431cc`
completed cold Default and warm `ALL` on the NTSC N64 with Expansion
Pak and direct SummerCart64 boot. Both batches produced 1,086 rows
with identical verdicts and no unexpected results. The #1157
matched-END raw check also passed in both. The linked PGA1
command-word selector passed 288 of 288 visits on a separate cold
boot. Both cold CWW1 runs passed 832 of 832 visits. The archive
under the integrated ROM hash holds both scope ROMs, each console
packet, the full suite transcript and the pinned native comparisons.
[Command fetch qualification](contention.md#command-fetch-during-a-176-byte-sp-write)

## Split-writer command placement

CWW2 uses the CWW1 parent `91c1a53b` on current main `f7d9143d`.
The scored source is `4b8136bc`, built with libdragon
`e356bf3f56f7` and an empty `ACCU64_SKIP_TESTS` list.

The final integrated ROM completed 1,086 rows in each of cold Default
and warm ALL on one direct NTSC SC64 boot with an Expansion Pak.
Both batches have zero failures, zero unexpected skips and identical
verdicts by ID. The strict #1157 decoder passes both generations.
The same-setup main fallback was unnecessary.

The original CWW1 scope on the final linked ROM passes all 832 visits
on an independent direct boot. Its copied grant CPU and RSP images,
first-grant images and retirement sequence compare byte-for-byte with
the qualified parent.

| Artifact | SHA-256 |
| --- | --- |
| Integrated ROM | `ad76a67e98ceed061cd75ee59f729d672e73417a63585587d5ffc97a3f4e7de5` |
| CWW2 scope ROM | `34ca07f67006ba4524b371b8d3a796444485ced75bf3e2c30d2cf02c559337a7` |
| CWW1 holdout ROM | `98ced73a813c88726b52879a0c6fc627b39d1ac386b7387d83be6bdd78ea563e` |
| ELF | `2eeabc019e559eeb5f2c3d09d2656f3d22511bae75d642b09ff55d30b950d024` |
| Cold and warm transcript | `85776554e8c9bb016b1c5373166dc72a702977d508d2d81ed4239f16f698e1ba` |

[Command placement scope](../contention.md#command-placement-during-the-split-sp-writer)

## CPU SP_DRAM_ADDR sample aperture

The integrated DSA1 build at source `420ab7bb` completed 1,086 rows
in cold Default and 1,086 in same-boot warm ALL on direct NTSC
SummerCart64 with an Expansion Pak and four neutral controllers.
Both batches had zero failures and unexpected skips, with zero
changed verdicts across the two reports. The prepared main ROM
was available under the baseline rule. The original #1156 and
#1157 scored MATCH and #1157 passed its signed timing decoder in
both batches. The host suite ran 120 tests with seven skips and
no failures.

The retained DSV5 selector on this integrated build separately
passed all 1,200 visits and kept the +198 parked/mapped cursor
contrast. The compiled CPU and RSP worker images matched the
qualified DSV5 ELF at their original linked addresses.

| Evidence | SHA-256 |
| --- | --- |
| Integrated ROM | `6f39081481e4ddb63f79537eb15150780d32b174a1c314a3a751193da5373ff5` |
| Main ROM | `5f05f68657716e9c4e35d66bbbd176c3443890171fbd8a9b76eb6d2a3489c7b1` |
| Cold and warm USB transcript | `10460e126a5287b47a3b576134a91828e22d44a51766a1985b94aff0519ed86e` |
| Retained DSV5 selector ROM | `ac1804ec687bf5f9c7d5f035a10ac6932d4674cfd6fde574dd8df1c357b5e214` |

[Two cold DSA1 captures and native comparisons](contention.md#cpu-sp_dram_addr-sample-aperture)

## Pre-release empty DPC END crossover

The DSE1 integrated ROM uses code revision `c9de4b77` on the qualified
DSA1 base `8551c7a8` and upstream `f7d9143d`, with libdragon
`e356bf3f56f7`. Its SHA-256 is
`df74f265447738356e3cb5e80c47f3bf6b9422a8a255f99092b10b6de81ae26d`.
Original NTSC hardware booted directly through SummerCart64 with an
Expansion Pak, four neutral controllers and an isolated 4 Kbit EEPROM.

Cold Default and same-boot warm `ALL` each completed 1,086 rows with
417 matches, 145 timings in range, 300 observations, one expected
fault and 223 expected skips. All outcomes agreed by ID. The #1157
signed timing decoder passed both batches. The host suite ran 120 tests
with seven skips and no failures.

Two DSE1 scopes passed all 832 visits each. The retained DSA1
selector completed all 1,648 visits on the rebuilt ROM. It preserved
all eight +198 terminal/prior pairs with either CPU read body.
The three linked worker images and their addresses match the qualified
DSA1 ELF. The archive keyed by the integrated ROM SHA-256 retains both
cold packets, the retained selector and both native reference packets.

[Scoped DSE1 observations](contention.md#empty-dpc-end-at-the-sp-cursor-aperture)

## CPU DPC response and incumbent launch

The integrated ROM SHA-256 is
`655e35a3b761f51660267b8db7173fe33d201692f27267eefb2c8f548ab1c047`.
It uses libdragon `e356bf3f56f7` with an empty exclusion list.
Cold Default and same-boot warm `ALL` on direct SummerCart64 each
completed all 1,086 rows. Each batch recorded 417 exact matches, 145
timings in range, 300 observations, 223 expected skips and one expected
fault. Both reports pass the independent #1157 timing check. The host
suite ran 120 tests with seven skips.

The linked INC1 and DIP1 workers and their launch and completion
helpers retain their original executable addresses and bytes. Cold
selector reruns pass all 984 INC1 and 1,280 DIP1 visits.
[DLX1 scoped qualification](contention.md#cpu-dpc-response-before-an-incumbent-launch)

## Medium SP single-row visibility scope

The integrated ROM at source `ce29762d` on main `f7d9143d` completed
1,086 rows in both the cold Default and same-boot warm ALL batches on
direct SummerCart64 NTSC with an Expansion Pak and four neutral
controllers. Both batches have zero failures or unexpected skips and
the per-ID comparison has zero verdict changes. The original #1156
scored MATCH and #1157 passed its signed timing checker in both
batches. The original #1156 CPU and RSP routines have identical linked
addresses and bytes in the candidate and main ELFs. The prepared main
ROM was available in the lease under the baseline rule. The host suite
ran 120 tests with seven skips and no failures.

| Evidence | SHA-256 |
| --- | --- |
| Integrated ROM | `30e16a0ec452e078e3cf7be8a9506c042496244c0867f85264a4b72b8d171d67` |
| Main ROM | `5f05f68657716e9c4e35d66bbbd176c3443890171fbd8a9b76eb6d2a3489c7b1` |
| Cold and warm USB transcript | `6dea1fe7ea100795c707b468f713bfb7dbd17a2a7db6f8baa6f02c566b26bbed` |

[Two cold MRH1 captures and scoped comparisons](rsp-dma.md#medium-single-row-sp-dma-visibility)

## Mapped incumbent readiness and parcel continuation

The integrated NTSC Expansion Pak ROM passed all 1,086 cold Default
rows and all 1,086 warm ALL rows with identical verdicts and zero
unexpected skips. The strict #1157 decoder accepted both full reports.
Each new scope has two direct SummerCart64 cold captures, and the
original INC1 and MRH1 selectors each have a cold control on the same
integrated ROM.

| Input or receipt | SHA-256 |
| --- | --- |
| Integrated ROM | `04f78cc9bfdb3fc02c740c8f0a08a2a2a8f99afea52ee0b8604c8713f9d687e1` |
| ELF | `a797fb960c2fbade392d06128e21eeff43df4181dd1790fa52dc0a80bc96c3bc` |
| Cold Default and warm ALL USB transcript | `5bcb7c10003174e7446b9fb0da0c95e7a513ec0d3e903a7160e3bfbb24f9ad01` |
| Addressed request revision | `dce86b5929cb668093c3b9395a4f465a502e59171517afd36fce34f1aebe97a9` |

[INC2 signed comparisons](contention.md#reciprocal-mapped-incumbent-readiness) ·
[MRC1 parcel observations](rsp-dma.md#mapped-current-progression-across-the-medium-sp-read)

## CPU DPC register response scope

The integrated ROM at source `77f8b8d2` completed 1,087 rows in cold
Default and same-boot warm ALL on direct SummerCart64 NTSC, with an
Expansion Pak and four neutral controllers. The prepared main
`f7d9143d` completed 1,086 rows in each batch. There were zero
unexpected results and zero verdict changes among shared IDs.
The deliberate on-demand omission of #1528 was the only per-ID
difference between main and the candidate.

The in-lease helper loaded its host checker before #1528 was added
to the on-demand list, so it captured main after flagging the new
expected skip. Checker `f986cd29` verifies all four original batches
on the exact acquired ROMs. The archive retains the helper report
and the corrected verdict in `landing/landing-rechecked.json`.
The host suite ran 120 tests with seven skips and no failures.

Both candidate #1156 rows scored MATCH and #1157 passed its signed
timing checker in both batches. The legacy #1156 CPU routine stayed
at its original address with two relocated data address operands.
Its RSP image and the #1157 CPU opening image are byte-identical at
their original addresses.

| Evidence | SHA-256 |
| --- | --- |
| Integrated ROM | `24f9b8e110273368b1b35778f99939e7b952bf263991828b562db65caf4256ce` |
| Main ROM | `5f05f68657716e9c4e35d66bbbd176c3443890171fbd8a9b76eb6d2a3489c7b1` |
| Candidate cold and warm USB transcript | `cb02cc690c035d5747d371f019a8bf5519e6590c220acc963fab7a91b3c16b57` |
| Main cold and warm USB transcript | `7a043e38ede944dbcfd0d6f396344174c834210d3973e1e3d7c66f7f25fdc1ed` |

[Two cold DCR1 captures and native comparisons](rdp-commands.md#cpu-response-to-a-dpc-current-read)

## Lower successor during predecessor fetch and paint

The integrated NTSC Expansion Pak ROM passed 1,086 cold Default
and 1,086 warm ALL rows with identical verdicts and zero unexpected
skips. The legacy #1163 chronology and #1157 strict timing checks
passed on both generations. Two independent direct SummerCart64
boots completed the new RSE2 scope, and the original RSE1 selector
completed a cold rerun on the same integrated ROM.

| Input or receipt | SHA-256 |
| --- | --- |
| Integrated ROM | `a9b25feb0b556438c50ea4c7a8d6f19fb8a706ce1d37d3c1bf4549c3ed009290` |
| Integrated ELF | `e757d80c2c3614163b9acbdc3b065ff8a3340d010299f9ead24d70347267f9db` |
| Cold Default and warm ALL transcript | `6d1ee87d08696607e3703e9bfbb2d99c6a42ae83845230b5645b4a643e8db981` |
| Addressed request | `e486572c3ce3b18381b802a6fe523bc135b1489212b599f37c024a60d5a94051` |

[Scoped and native qualifications](rdp-commands.md#lower-successor-during-predecessor-fetch-and-paint)

## FIFO-sensitive lower successor

The RSE3 integrated source is `fc97b5c5` on the qualified RSE2
parent `41296de8` and main `f7d9143d`. It uses libdragon
`e356bf3f56f7` and an empty `ACCU64_SKIP_TESTS` list. The original
#1163 runner and the RSE1/RSE2 installed sampler retain their linked
instruction bytes.

The NTSC Expansion Pak direct SummerCart64 boot completed 1,086
rows in cold Default and 1,086 in the subsequent warm ALL. Both
had zero failures and unexpected skips, with identical verdicts by
ID. The strict #1163 chronology and #1157 timing decoders passed
both generations. The same-setup main fallback was unnecessary.

| Artifact | SHA-256 |
| --- | --- |
| Default ROM | `a064abc3d067d8ed228b460e2d542a7c7089b365ac4d4537f37e3df8c56f0a26` |
| RSE3 scope ROM | `b2ec381f7c2ff33d2bf159a42d7b6a07b65af71ae7c3ceb6451a52cc909a0ac8` |
| ELF | `e94847ad7256d564f1cab90b6bf249b537257573758bf2a0c8b8e4bc2c1d953a` |
| Cold and warm transcript | `82b461244aa8221729a0f209ccd7eb9e481d33bf5d7c023fb52d8b5db4541066` |

[Scope and timing protocol](../rdp.md#successor-start-and-the-first-fifo-fetch)

## Textured depth placement and footprint

The integrated ROM SHA-256 is
`bcf89afbaa4b1f92b82bc2c0fe00c11732e5fd1458de06a5726c0744514676cc`.
It uses main `f7d9143d`, libdragon `e356bf3f56f7` and an empty
exclusion list. Direct SummerCart64 boot used an original NTSC N64,
Expansion Pak, four neutral controllers and an isolated EEPROM seed.

Cold Default and same-boot warm ALL each completed 1,086 rows.
Each batch recorded 417 exact matches, 145 timings in range, 300
observations, 223 expected skips and one expected fault. All verdicts
agree by ID. The independent #1157 timing decoder passes both batches.
The host suite ran 120 tests with seven skips.

The #1477 overlay and the original #1510 shaded sampler and worker
retain their original linked addresses and bytes. Both published
RSV1 console packets revalidate with the retained decoder.
[Textured depth scope and signed hardware comparisons](rdp-raster.md#textured-depth-placement-across-draw-footprints)

## Narrow textured spans and split FullSync

The rebased TNZ1 candidate uses main `f7d9143d` and the qualified TZF1
source `f9c79fbd`. The integrated binary was built from `e4f8666e`
with libdragon `e356bf3f56f7` and an empty `ACCU64_SKIP_TESTS` list.

On the NTSC Expansion Pak console with direct SummerCart64 boot, both
cold Default and warm ALL completed 1,086 rows with zero failures,
zero unexpected skips and identical verdicts by ID. Both reports also
pass the strict #1157 timing decoder. The previously qualified #383
repair protects the live producer work stamp from the relocated data-cache
conflict. #383 and #1505 pass in both batches. The same-setup main
fallback was unnecessary.

The final candidate passed 448 narrow-span visits and 32 wide
FullSync-offer visits on each of two other cold boots. A separate cold
boot retained the original 256 TZF1 visits and all original timing
directions. The linked runtime samplers used by TZF1 and the original
shaded-raster scope retain their machine bytes.

| Artifact | SHA-256 |
| --- | --- |
| Default ROM | `cccf8a96dbdc97da50124cf834294b21154979d819ea5cec861f16c6c6923480` |
| TNZ1 scope ROM | `171e3f868d71c4f729987c80d86e0191e3f76f3cb2efd7fc70cdda871941bcab` |
| TZF1 holdout ROM | `c6352d72e10399596afa5403506de0f0a97a4debcc485644ceac6fed068601bc` |
| Shared ELF | `d54340b3aa6b3d0820b91593d2bb8e066a76790e31d4cde079b04fedf5f00cf8` |
| Full cold and warm transcript | `1f6d44ed24502be3f85f7f163a8d5a4e01fac5120ebe4d6ea195052bf52c577c` |

[Scope and signed hardware observations](rdp-raster.md#narrow-textured-spans-and-split-fullsync)

## Shaded edge-word footprint

The final TEW1 build displays `5251a766` and has SHA-256
`1090fd45550e92d9b6e7aca6d40081910844426eed070c457983328369cac5af`.
It uses libdragon `e356bf3f56f7` and no build-time exclusions.
The reference console was a direct-boot SummerCart64 NTSC Expansion
Pak setup with the approved neutral four-port receiver and isolated
EEPROM seed.

Cold Default and warm ALL each completed 1,086 rows with zero
unexpected skips, failures or changed verdicts. The strict #1157
timing and #1163 chronology checks pass both reports. The complete
transcript SHA-256 is
`d49c3587e71b58697711495c3212c3df47e2074a89e5c5bc08ddf09c0c2473d9`.
Host tests ran 120 checks with seven skips.
[TEW1 console timing and reference packets](rdp-raster.md#shaded-span-edge-words-at-fixed-coverage)

A separate direct cold boot passed the original TNZ1 holdout with
448 matrix and 32 final-END visits. Its packet SHA-256 is
`5369890510a0eefecc13e43aaef878a8171d5870c5ac60c3f454ec15a5b61cb3`.

## Shaded edge inset with AA and image reads controlled independently

The integrated ROM displays `cacce6ea` and has SHA-256
`e8df7cdec2721fe507e0ae49c4bb90fcad19b1147103f9417455ec07617faf09`.
The source extends qualified TEW1 at `9318cb31`, based on main
`f7d9143d`. The build uses libdragon `e356bf3f56f7` and empty
exclusions. Validation used direct NTSC SummerCart64 with Expansion
Pak, four neutral ports and an isolated 4 Kbit EEPROM.

Cold Default and warm ALL completed 1,086 rows each. The outcomes
match by ID, with 417 matches, 145 timings in range, 300 observations,
one expected fault and 223 expected skips. Both generations pass
the strict #1157 timing and #1163 chronology checks. The host suite
ran 120 tests with seven skips.

The linked TEW1 holdout passed all 96 visits. The linked TNZ1
holdout passed all 448 matrix and 32 split-offer visits. They
preserve the archived command, texture and surface witnesses.
The layout check against the qualified TEW1 ELF verifies the
byte-identical timed samplers and their link addresses.

[TEW2 console timing and native packets](rdp-raster.md#shaded-edge-inset-with-aa-and-image-reads-controlled-independently)

## Resident RSP vector issue timing

The RVI1 integrated ROM displays `39ab52a6` and has SHA-256
`6910f839fca1a6da92fa8565ad5120db797c571226a735bcca443c92c86017fe`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion
list. The NTSC Expansion Pak console booted directly from SummerCart64
with the approved four-port neutral receiver and isolated EEPROM seed.

Cold Default and warm ALL each completed 1,086 rows with zero
unexpected skips, failures or changed verdicts. The additional #1157
timing and #1163 chronology checks pass both generations. The
complete text transcript has SHA-256
`f451e4f28cb028a9753f3e740eb3b99c4db5ee4de027b4f9fed8301ab56f61d0`.
Host checks ran 120 tests with seven skips.
[RVI1 console apertures and pinned native comparisons](rsp-execution.md#resident-vector-issue-and-local-dependencies)

The original scalar #1516 mailbox still passes 640 launches on a
separate direct cold boot. The raw RSF1 packet SHA-256 is
`15a9baf4861b1d946b02547d9512415f325b7d04366262bcb80657b988ee22eb`.

## Resident vector issue with mapped DMA

The integrated RVD1 ROM displays `08f4c077` and has SHA-256
`a83dcd5fba801cd0c0821dcfe877483a7d3486d729435e19a4422321b11d591c`.
This source extends the qualified RVI1 branch based on `f7d9143d`.
The build uses pinned libdragon `e356bf3f56f7` and empty exclusions.
It booted directly on the original NTSC SummerCart64 setup with
Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM.

Cold Default and warm ALL finished all 1,086 rows with identical
verdicts by ID. Each had 417 matches, 145 timings in range, 300
observations, one expected fault and 223 expected skips. The strict
#1157 timing and #1163 chronology checks passed in both batches.
The host suite ran 120 tests with seven skips.

The linked RVI1 holdout passed all 96 deadline groups, and each
interval intersects the archived physical RVI1. The original RSF1
holdout passed all 640 visits. The copied RVI1 and RSF1 assembly
images match the prior ELF byte for byte at their installed
addresses.

[Scoped RVD1 and native qualification](rsp-execution.md#resident-vector-issue-with-mapped-dma)

## Combined RDRAM current and RSP execution landing

Cold Default and same-boot warm ALL on NTSC direct SummerCart64 each
completed 1,086 rows with identical verdicts. The #1157 timing and
#1163 chronology checks passed in both generations. The host suite ran
120 tests with seven skips.

The combined archive is indexed on the qualification host by ROM SHA-256
`873f337ad6716ef7eba9fd6150f559652fb567177e0779da8613974715fecf88`.
The exact combined ROM completed 2,160 SPC1 visits and 1,664 RVD1 visits
with zero guest flags. RMP1 completed 896 visits on the earlier combined
build before the SPC1-only scoring correction.

One SPC1 late STATUS read on that earlier build saw HALT, BROKE, and
DMA_BUSY together. The settled status, payload, cursor and interrupt
guards all passed. The final scope treats the early BUSY bit as a raw
observation while requiring the same settled DMA retirement and worker
state.

## Paired 72-byte SP BUSY and tail scope

The independent [MRH2 hardware scope](rsp-dma.md#paired-busy-and-tail-publication-for-72-byte-reads)
passed 312 visits per cold boot. The new linked MRH1 holdout passed all
1,406 visits and the #1505 refill-edge holdout passed all 328 visits.
The integrated ROM has SHA-256
`0d636b7a1a07d01fda8909cadf604b76d49125825bc1cb9adfa0f64bfb7d1a95`.
Both 1,086-row candidate batches pass the original #1156 and strict
#1157 controls. Their sole outcome difference against both same-lease
main batches is test #383's long output-wait interval. The failure
persists with VI stopped after alignment. The trace retains normal
producer and command-fetch brackets and a late raw DP completion.
The integrated landing gate remains blocked on this build.

## Combined device and timing scopes

The combined direct SummerCart64 ROM SHA-256 is
`5f274ce59996f5f8f97a07a9044a16c23ab3a379f050481cd38f41586c4b67f1`.
It passed cold Default and warm ALL with 1,090 rows in each. Each
generation preserved all 1,086 shared verdicts from the prior main
ROM. The new KSU row passed and the three new on-demand rows reported
their expected batch skips. The strict #1157 timing and #1163
chronology checks passed for both generations. The host suite ran
120 tests with seven skips.

The initial combined ROM exceeded its result-table capacity by one
startup row. After correcting capacity, a boot with progress markers
completed the tests and stalled at the first result page. The linked
IMEM refresh trace was 2,904 bytes in a 2,856-byte stack reservation.
The final build checks catalog capacity at link time and reserves at
least the full trace size without changing the fixture's timed code
or scoring. Tests #383 and #396 passed in both final generations.
The combined archive retains the failed progress trace, the exact
prior main control, and a manifest of the original topic tips.

## Empty END before the first data qword

The unconfigured scored ROM displays `813c0e6` and has SHA-256
`836d9d35389782e60c5218e8a3f3c7cb3b8fc0514d11bc0eafea5bfc68a51980`.
It uses pinned libdragon `e356bf3f56f7` and an empty test exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each passed 1,082 rows with zero changed
verdicts, including the original #1146 sweep. Two independent cold
EST1 boots passed all eight visits each. The original #1146 RSP bytes
and the CPU timing routine addresses match main. The CPU routine
has only GP-relative state relocations. Host checks ran 111 tests
with three skips.

[Launch, acceptance and fetch brackets](graphics-scheduling.md#empty-end-before-the-first-data-qword)

## Single donor victim visibility

The unconfigured scored ROM has SHA-256
`1093e3eb86a5642b17d0304ec198fb948b41490496630a22eb26b25e2f69e5e7`.
It uses libdragon `e356bf3f56f7` with an empty build-time
exclusion list. Direct SummerCart64 used NTSC, an Expansion
Pak, four neutral ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with
zero verdict changes. Fifty timing rows and 106 observations
varied. Two independent cold SRV1 captures each passed all
210 visits. The original six-LW sampler and RSP program
retain their qualified instruction addresses and words.
Host checks ran 111 tests with three skips.

[Single-LW visibility and independent cursor brackets](rsp-dma.md#single-donor-victim-visibility)

## Within-draw RDP surface publication

The scored ROM displays `813c0e6` and has SHA-256
`47dcbe3dd1a0148ed303d6e171cf6b0e8c7adc4d0d3dd783e7cb286f3a8b804a`.
It uses libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral ports
and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` each reported 1,082 rows with zero
failures, unexpected skips or changed verdicts. Two independent
cold RWP1 scope boots each passed 36 visits. All 32 original functions
in the #1477 overlay retain their original bytes and linked addresses.
Host checks ran 111 tests with three skips.

[Physical aperture and native comparisons](graphics-scheduling.md#within-draw-surface-publication)

## Uncached halfword and word return during raster work

The unconfigured scored ROM displays `a9db3de` and has SHA-256
`6ec223115c6894b6f75096b3a6b41d344239a05cd10f3accff55483f64e0ceac`.
It uses pinned libdragon `e356bf3f56f7` and an empty exclusion list.
On the direct SummerCart64 NTSC Expansion Pak setup with four neutral
ports and the isolated 4 Kbit EEPROM seed, cold Default and warm
`ALL` each passed 1,082 rows with zero changed verdicts or unexpected
skips. Two separate cold RWL1 boots passed 96 visits each.

The previous 39 second-yield overlay functions retain their linked
addresses and bytes. The three timed bodies each fit one 32-byte
I-cache line. Host checks ran 111 tests with three skips.

[Raw apertures and signed timings](graphics-scheduling.md#uncached-halfword-and-word-return-during-raster-work)

## Exact opcode row 13 at +749 Count

The scored suite ROM displays `813c0e6` and has SHA-256
`4fe52ef5efc106096de8d85aa35c16ae7991dafff572b8faca6af349e91246f0`.
It uses libdragon `e356bf3f56f7` with an empty build-time exclusion
list. Cold Default and warm `ALL` both reported 1,082 rows and zero
failures, unexpected skips or changed verdicts. Host checks ran
111 tests with three skips.

The extended #1458 profile passed 504/504 visits per cold boot.
Both archived row 13 and row 48 packets from each original boot
pass the maintained decoder. The layout receipt pins both cached
timing callers and their opcodes, plus the complete linked row 48
and neighboring phase/origin code.

[Phase qualification and native results](memory-map.md#row-13-at-749-count)

## Dry IMEM refill after an uncached predecessor

The unconfigured scored ROM has SHA-256
`5390e3f0771b0467132bc9fb8321758c4b6ebe2ee74d8cae18095812da1d46a5`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Fifty-three timing rows and 103 observations
varied. Both cold WIX2 runs passed all 168 visits each, and the
original WIX1 selector passed 96 visits on a separate boot of
the same integrated build. The existing sampler templates and
resident RSP program retain their WIX1 machine words. The WIX2
timed LW and both Count instructions are unchanged at the same
installed addresses. Host checks ran 111 tests with three skips.

[Address and predecessor timing comparisons](graphics-scheduling.md#dry-imem-refill-after-an-uncached-predecessor)

## Dry IMEM refill address crossover

The unconfigured scored ROM has SHA-256
`37542f716bd6dc5456abc67707903dd89129a318e313006491645870790dfd3d`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Direct SummerCart64 used an NTSC Expansion Pak, four neutral
ports and the isolated 4 Kbit EEPROM seed.

Cold Default and warm `ALL` both completed 1,082 rows with zero
verdict changes. Fifty-five timing rows and 107 observations varied.
Two independent cold WIX1 runs passed all 96 visits each, and the
original WIS2 selector passed all 372 visits on a separate cold boot
of the same build. The installed CPU sampler and original resident
RSP program retain their WIS2 machine words. Host checks ran 111 tests
with three skips.

[Refill timings and phase-matched address contrasts](graphics-scheduling.md#dry-imem-refill-address-crossover)

## Linked older timing scopes

The combined ROM SHA-256 is
`a4baae849b5915a03173275b0b22c69dee9b793ffa816c7cf04e674f4f01de52`.
Cold Default and warm ALL each preserve all 1,090 prior-main verdicts.
The strict #1157 timing and #1163 chronology checks passed in both
generations. The host suite ran 120 tests with seven skips.

Running the selected scopes on the combined link gave 168 passing
WIX2 visits, eight passing EST1 visits and 96 passing RWL1 visits.
The original hardware packets remain the per-phase references.
The copied WIS2 and WIS3/WIS4 CPU sampler images compare byte for
byte with the previous main build.

The RWL1 packet has seven samples outside the two archived boots'
phase-matched observational bands. Comparing those two original
boots directly produces 25 and 26 such deviations. The new packet
retains those signed differences, including a 27-Count closed
painting LHU. The existing guest timing and device-state checks pass.

## COPY rectangle footprints and legacy warm-state controls

The unconfigured scored ROM SHA-256 is
`ce4c1f2f22fb6c1e1804351839b0278aa813be2d99698af7700ca2a9bea6687f`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.

Cold Default and warm ALL each passed 1,090 rows and preserved
all prior-main verdicts. The strict #1157 timing and #1163 chronology
checks passed in both generations. The host suite ran 120 tests
with seven skips.

The two COPY32 and two COPY16 cold scopes each passed 64 visits.
After warm ALL, the original #307 and #308 passed the calibrated
mask and patterned-word checks. Both explicit #1137 I-cache modes
passed all six visits and reported their selected modes.

[Physical packets, masks and bracket ranges](rdp-raster.md#copy-rectangle-footprint-and-packing)

## Shaded-edge framebuffer lane crossover

The scored direct-SummerCart64 NTSC Expansion Pak ROM has SHA-256
`2beaa0adec93e53115dd47ea79aaeb528f7d5acaddca5d7d55bcab59db9d4a5f`
and uses libdragon `e356bf3f56f7` with empty exclusions. Cold Default
and warm ALL each preserved all 1,090 exact-main verdicts. Both batches
passed strict #1157 timing and #1163 chronology. Host checks ran 120
tests with seven skips. Both TEW3 cold packets passed all 136 visits
and their linked TEW2 anchor.

The first integrated ROM `984a65f2…` passed both TEW3 captures and the
warm suite. Its cold #1431 reported setup `0x2`, the empty-field
alignment path, before any pending-wrap trial. The exact prior-main
ROM passed both batches under the same console lease. The two #1431
overlays are byte-identical before the repair.

The repaired ROM uses the shared quiet NTSC setup. It initializes the
sync geometry with video off and observes a complete empty field before
stopping. The three installed pending-wrap observers compare byte for
byte, and the original timing bands still apply. Both #1431 and #1511
passed 20 visits in independent cold mailbox runs of the repaired link.

[Scoped hardware and emulator results](rdp-raster.md#shaded-edge-raster-x-and-framebuffer-lanes)

## Live-DPC mid-field VI transitions

The direct SummerCart64 NTSC Expansion Pak qualification used ROM
`9b697731ec735e64d319876a4b1143ff42e6d0593ab6b24b87ca2ed200c6ebad`,
libdragon `e356bf3f56f7` and an empty build-time exclusion list.
Cold Default and warm ALL each passed all 1,090 rows and preserved
every prior-main verdict. Strict #1157 timing and #1163 chronology
passed for both generations. Host checks ran 120 tests with seven skips.

Independent cold VDT1 captures passed all 56 visits. The VHS1,
resident 0E and three pending-wrap sampler images retain their previous
linked addresses and bytes. The VDT1 source image, installed PCs,
exact native components and raw console brackets are retained in
the qualification archive.

[Physical and native comparisons](rdp-raster.md#mid-field-vi-writes-with-live-dpc-traffic)

## VI CPU grant cadence and controller timing preflight

The qualified build `09daa85` uses libdragon `e356bf3f56f7`
without build-time exclusions. Its ROM SHA-256 is
`7978997605696b1e07ddec7baf0d06a65f25091ab055cd4e59daa97067937ba4`.
The two cold VGC1 direct SummerCart64 boots each passed 54 visits.
The independent VHS2 selector passed all 288 visits. The
[phase-matched results](memory.md#vi-grant-cadence-with-the-same-cpu-address-sequence)
include the original 64-read control.

The calibration build returned a single `0x402` unsupported
P2 INFO preflight in warm #526. P2 responded in adjacent
observations and both batches of the same-lease main rerun.
The read-window observations now share the confirmation
logic used by the scored controller timing cases. #526 measured
43,764 and 43,719 Count in the final cold and warm batches,
respectively. All 1,090 rows in each batch match prior-main
verdicts with zero unexpected skips. The strict #1157 timing
and #1163 chronology checks pass on both generations. Host
checks ran 120 tests with seven optional skips.

## Frozen command words in the pending wrap

The qualified NTSC direct SummerCart64 ROM displays `2a39581`
and has SHA-256
`ceed51aa20612da491d67af38a44391cdd608fe0b36e06ce2e72a6a40bdde33b`.
It uses libdragon `e356bf3f56f7` with no build exclusions.

The extended #1431 scope passed all 20 visits on each of two
independent cold boots. The original #1431 and #1511 selectors
each passed all 20 visits and their original timing grade in separate
cold boots. The three installed wrap observer images compare byte
for byte against main. [Scoped console and native results](rdp-commands.md#frozen-command-word-retention-in-the-pending-wrap)

Cold Default and warm ALL each passed all 1,090 rows with zero
changed verdicts against main. Strict #1157 timing and #1163
chronology passed both batches. The host suite ran 120 tests
with seven optional skips.

## Live VI transition with remaining draw work

The scored ROM displays `ef8c8b3` and has SHA-256
`4d444de104e154a0eeda48a6687c82bdec5f3a953fcbb6b353c3fb399125d2d9`.
It uses libdragon `e356bf3f56f7` with no build-time exclusions.
Two cold direct SummerCart64 boots passed all 64 VDT2 visits each.
A third cold boot passed all 56 VDT1 holdout visits. The VDT1
installed observer contains the same bytes as the main image
and VDT2 uses its original write and poll PCs.

Cold Default and warm ALL each passed all 1,090 rows and
matched every prior-main verdict. Strict #1157 timing and
#1163 chronology passed both generations. Host checks ran
120 tests with seven optional skips.

[Phase-matched console and native results](rdp-raster.md#live-vi-writes-with-12-and-24-textured-draws)

## Held-closed CPU service with a latched DPC PIPE_BUSY

The integrated ROM displays `51661d3` and has SHA-256
`c005ece2397f6fe073ac3e93a218575353c81ef71ab28fad9f999414309e0d82`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list.
Cold Default and warm ALL on direct NTSC SummerCart64 each
completed 1,090 rows. Both recorded 418 matches, 145 timings in
range, 300 observations, 226 expected skips and one expected fault.
Both generations preserve the prior-main verdicts and pass strict
#1157 timing and #1163 chronology. The host suite ran 120 tests
with seven optional skips.

Both independent VGD1 cold scopes passed 12 arms. The original
VGC1 held-closed witness passed its 54-arm replay. The original
installed H_START, cadence and VI service images retain their
machine bytes. The archive verifies the final documentation-only
rebuild against the loaded content of the qualified ROM.

[Phase-matched console and native results](memory.md#idle-kseg1-read-service-with-an-empty-dpc-range)

## Textured right-edge memory word

The integrated ROM displays `19363a2` and has SHA-256
`ba37d8f07c6f8eba2d53a4717c258f79dc359124561e1f7e9098ee1f9919b1d4`.
It uses libdragon `e356bf3f56f7` and an empty exclusion list.
Cold Default and warm ALL each completed 1,090 rows on direct
NTSC SummerCart64. Both recorded 418 matches, 145 timings in
range, 300 observations, 226 expected skips and one expected
fault. Both preserve every prior-main verdict and pass strict
#1157 timing and #1163 chronology. The host suite ran 120 tests
with seven optional skips.

Both cold TEW4 captures passed 72 visits. The separate TNZ1
holdout passed 448 matrix and 32 offer visits. The TNZ1 reference
comparison finds one raw IRQ bracket outside archived boot B,
matching boot A's original observation at the same geometry.
The ordinary raster, footprint and narrow-offer sampler images
retain their machine bytes. The new sampler keeps mapped END at
`801A80D8`. The final documentation-only rebuild retains the
qualified loaded code and data with its new displayed revision.

[Console and native edge-word comparisons](rdp-raster.md#textured-right-edge-boundary)

## Textured edge service versus height and list length

The integrated ROM displays `bb39fc1` and has SHA-256
`652a33c2deca518a5aed545ab376185fc864c7ea2d7c046734d74ff08682a715`.
It uses the pinned libdragon `e356bf3f56f7` SDK with no exclusions.
Cold Default and warm ALL each complete 1,090 rows on direct
NTSC SummerCart64. Each records 418 matches, 145 timings in
range, 300 observations, 226 expected skips and one expected
fault. Both preserve prior-main verdicts and pass strict #1157
timing and #1163 chronology. The host suite ran 120 tests with
seven optional skips.

Both TEW5 cold boots pass 132 visits. The linked TEW4 holdout
passes 72 visits and retains the original sampler bytes. The
TEW5 short lists reproduce the archived TEW4 command and surface
witnesses and overlap all corresponding launch and endpoint
brackets. The original footprint, raster-service and narrow-offer
sampler bytes match the baseline.

[Signed span-height and command-list comparisons](rdp-raster.md#textured-boundary-timing-versus-draw-height)

## Mixed Exact and Timing reporting

The reporting update based on `125bfa868ae1c812be1e8688194529247beff089`
was checked on original hardware with ROM SHA-256
`41f7808a88e7cffd619648d91cd48153cabfef0df9bf86ac43fb2cea41014e11`.
The integrated default suite used SummerCart64 direct boot, four neutral
controllers and the standard 4 Kbit EEPROM fixture. All 1,090 rows completed:
864 passed, zero failed and 226 expected skips, with no unexpected skips
or missing observations. No baseline run was needed under the clean-candidate
rule. This records development validation, without claiming a rebase or landing.

The summary retained **Exact** and reported 418 exact matches, 150 in-range
timings, 300 observations and one expected fault. IDs 699 and 796–799 each
contributed an exact match and an in-range timing; their five overlapping
assessments counted only once each in the overall total. Timing bounds were
unchanged. The summary, packed results and `RUN 24` timing framebuffer packets
were checked against their USB generations; the summary was visually inspected.
The run retained the ROM, EEPROM fixture, complete USB transcript, launch
metadata, native framebuffers and packet-verification metadata by ROM digest.
Host validation passed 122 tests with seven platform-dependent skips.

## Suite-wide behavior and timing audit

The follow-up audit based on `125bfa868ae1c812be1e8688194529247beff089`
uses ROM SHA-256
`c566ff5efcd5db85d3161fac6090065734694e0dc3e546a5cff96c7ca2efc3c3`
and the pinned libdragon `e356bf3f56f7` SDK. Cold Default and warm ALL on
original NTSC hardware with SummerCart64 direct boot, four neutral
controllers and the standard 4 Kbit EEPROM fixture each complete 1,090
rows: 864 passes, zero failures and 226 expected skips. Each records 355
plain matches, 63 exact matches with timing, 145 other timings, 300
observations and one expected fault. Exact therefore totals 418 and Timing
208; the 63 overlapping assessments count once each overall. This adds 58
mixed rows beyond the first reporting update, using the existing Exact
section. No timing bounds or statistical acceptance rules were widened.

The final ROM also passes twelve consecutive explicit runs of ID 39,
two of ID 384, TMS1 (`RUN 1467 04000000`), producer offers
(`RUN 1433 0000000c`) and wrap remaining-work (`RUN 1437`).
The pre-audit reporting ROM also passes twelve consecutive ID 39 runs.
ID 39 grades in an after-cleanup callback; its entry wrapper restores its
stack before tail-calling the original measurement function. The compiled
828-byte measurement function and relocation records match the pre-audit
source exactly. The census uses a fixed live scratch workspace, and the
TMEM observer explicitly prefills its complete warm instruction path.
Affected cohorts finish measurement before calling reporting helpers.

Earlier extended checks completed 49 on-demand selections. Two failures
were investigated: the TMS1 observer pacing failure is fixed and passes on
the final ROM; the depth-history prime failure (`RUN 1486 00000008`, raw
`BAD_PRIME=8`) also reproduces on the pre-audit reporting ROM
`41f7808a88e7cffd619648d91cd48153cabfef0df9bf86ac43fb2cea41014e11`.
The optional VI service selection `RUN 1509 00000001` times out on both
that pre-audit ROM and an audit candidate. These two optional-scope issues
remain unresolved and are not included in the clean default-suite result.

Host validation runs 122 tests successfully with seven optional skips. The
build and whitespace checks pass. The native summary packet agrees with
USB batch 2 and was visually inspected. The ROM, EEPROM fixture, complete
USB transcripts, summary framebuffer, source patch including new files,
host logs and investigation captures are retained by ROM digest. This is
development validation; it does not claim a rebase or landing qualification.


## Controller access and optical diagnostic exports

The final candidate built from `665eb877` plus the diagnostic-access and PI
launch-epoch fixes has ROM SHA-256
`fe83b1644475a70a53bddd74fb50665e76b5784aaadfcd05514c6eb44abfa1d1`.
It used libdragon `e356bf3f56f7`, the original NTSC console with Expansion Pak,
direct SummerCart64 boot, four neutral controller responders, and an isolated
4 Kbit EEPROM image.

Cold Default and same-boot warm `ALL` each completed 1,090 rows with
352 matches, 63 overlapping Exact/Timing matches, 145 other in-range timings,
303 observations, 226 expected skips and one expected fault. Both passed
with zero failures and zero unexpected skips. The prepared baseline was
not booted under the clean-candidate rule.

On the export-only precursor, SHA-256
`418c267b53ccc30db87f8af0a6bc9b44a1a4b4aa5e66cc6e55413837375c808d`,
recorded controller input exercised all four catalog settings and selected
#419's idle scope from its variant menu. The same menu exposes named profiles,
numeric scopes and register addresses without controller text entry. USB
framebuffer captures were decoded independently and compared with USB data:

| Export | Bytes | Comparison |
| --- | ---: | --- |
| #419 idle scope | 4,160 | First/last chunks and whole-capture CRC |
| #1010 text diagnostics | 1,168 | Complete reassembly and CRC |
| #1038 refresh comparison | 17,439 | First/last chunks and whole-capture CRC |
| #1497 raw capture | 861,064 | First/last chunks and whole-capture CRC |
| Cold #1508 scope `00000007`, including ASMB header | 198,636 | First/last chunks and whole-capture CRC |

The host suite ran 128 tests: 125 passed and three optional Data Matrix tests
were skipped without zxing-cpp. Its checks include large binary reassembly,
text windows beyond 64 KiB, and menu/USB selector agreement. Version 1 optical
trace decoding remains covered alongside the version 2 encoder.

The precursor missed #1443's PI timing bounds by 18 and 22 Count in the
full cold and warm suites, while the unchanged baseline passed. A cached
return-address reload moved the epoch after the detecting VI read. The
final assembly helper captures Count before branching, storing the stamp
and returning. Four scoped reruns passed all 216 timing brackets, including
a repeat after the phase, audio and cause profiles. Those profiles completed
144, 96 and 192 trials respectively with no failed checks. The timing bounds,
grader and 24-Count launch delay are unchanged.
[Cause and matched measurements](contention.md#cache-independent-vi-launch-epoch)

This validates the changes on the stated base; it does not claim a rebase
or merge onto a newer main revision.

Exact ROMs, ELFs, the source patch, complete suite transcripts, raw packets,
controller recordings, and optical comparison metadata are archived in
`export-parity-01a26ff4/` on the validation drive.

## Whole-output optical compression and format selection

The follow-up candidate uses ROM SHA-256
`60bc21b161147d8e9ac6bbb641fadee99b4f32976a8f3cf96cc7234d0e1a3203`,
built on the same base with libdragon `e356bf3f56f7`. The original NTSC
console, Expansion Pak, direct SummerCart64 boot, four neutral controllers
and isolated 4 Kbit EEPROM fixture are unchanged.

Cold Default and same-boot warm `ALL` each complete 1,090 rows with zero
failures and zero unexpected skips. The prepared baseline is not booted
under the clean-candidate rule. Host validation passes all 132 tests,
including actual Data Matrix photo and FFmpeg video round trips, with no
optional skips. The ROM CRC and whitespace checks pass.

AT64 version 4 compresses each complete export before splitting it into
136-byte transport chunks. Its 32 KiB history spans records and screens.
Native binary reports remain binary and text diagnostics reconstruct the
original text. Hue is the default; C-right cycles through Hue, Mono and
Data Matrix in both normal and cold-mailbox views. Encoding state is freed
before running hardware tests.

The transport precursor, ROM SHA-256
`a8a3211451957f49e6c9ddb073b0316b0218d901fe7f4119b62e739ff64ab4ab`,
was exercised with recorded controller input and native USB framebuffer
captures. All Hue screens were decoded, reassembled, and compared byte for
byte with the USB export:

| Export | Original bytes | Encoded bytes | Hue screens |
| --- | ---: | ---: | ---: |
| #1010 text diagnostics | 1,168 | 316 | 1 |
| #1497 raw capture | 861,064 | 108,825 | 58 |
| Cold #1508 scope `00000007`, including ASMB header | 198,636 | 47,450 | 25 |

Both ends of each encoded stream also match the Mono and Data Matrix
frames. Mode switching and autoplay work in normal and cold viewers.
These checks validate framebuffer content and controls; they do not measure
camera or display reliability. The final build adds redraw-cache guards
and the RSP launch correction described below. Host tests cover sequential
reads, repeated redraws, backward seeks, reads larger than the cache,
incompressible fallback and large uncached streams.

Intermediate builds exposed a cold first-launch problem in #1025: the
Count-to-SP-release bracket included an instruction fetch and grew to
57–59 Count, moving a paired contrast up to six Count outside its existing
bounds. Preserving the precursor's code placement did not solve it. The
final 32-byte aligned CPU helper keeps the opening Count read, SP release
and closing Count read in one I-cache line and stores the width afterward.
Three explicit #1025 runs on the final ROM pass with all launch brackets
one or two Count wide. The RSP programs, polling cadence, timing bounds
and contrast checks are unchanged. #1443 also passes its original timing
bands on the final ROM, retaining the earlier PI launch-epoch correction.

Exact ROMs, ELFs, source including new files, USB transcripts, controller
recordings, all optical frames and failed intermediate controls are retained
in `export-parity-01a26ff4/whole-stream-60bc21b16114.tar.gz` on the
validation drive. This records development validation on `665eb877` plus
the archived changes; it does not claim a rebase or merge.

## Generic controller parameter forms

The parameter-form follow-up uses ROM SHA-256
`d4a0d34d9816538873793f08279a3f14be17d19a3565713a0698783667e5ed98`,
with libdragon `e356bf3f56f7` and the same original NTSC console, Expansion
Pak, SummerCart64 direct boot, neutral four-port controller fixture and
isolated 4 Kbit EEPROM seed.

The shared schema in `run_options.h` describes named choices, bounded
numeric fields with units, conditional bounds and profiles enabling subsets
of fields. The renderer and input handler have no test-specific branches.
#1467 now declares observer read order, END reference and delay separately;
short TMEM, FullSync and freeze are named profiles, with a separate freeze
observer. Packing happens only when queuing the ordinary RUN command.
Controller text entry is not involved.

Recorded controller input on the final ROM exercised choice changes,
second-END delay bounds, maximum selection, decimal-place editing,
cancellation, reopening the form, first-END clamping and all short profiles.
The chosen CLOCK/TMEM, second-END, 896-Count settings produced selector
`03010380` in the 6,992-byte USB report; all functional checks passed.
Editing profiles and backing out left that retained capture unchanged.
Native USB framebuffer screenshots were visually checked. Existing #1443
profile entries remained accessible.

Host validation passes all 132 tests without skips. It checks encoding of
all 67,069 supported #1467 combinations against the USB validator, range
changes, inactive fields and an unrelated synthetic schema with sparse
choice values. Cold Default and same-boot warm ALL each complete 1,090 rows
with no failures or unexpected skips. The prepared pre-form baseline is not
booted under the clean-candidate rule. No test programs, scoring rules or
timing bounds changed in this follow-up. The main frame remains 24,632
bytes, with result rows at offset 56 and the dynamic reservation at 2,904
bytes. ROM CRC and whitespace checks pass.

The exact final ROM, ELF, EEPROM seed, source including new files, host
checks, complete suite transcripts, controller recordings and native
screenshots are archived in
`export-parity-01a26ff4/parameter-forms-d4a0d34d9816.tar.gz` on the validation
drive. This is development validation on the existing base and changes;
it does not claim a rebase or merge.

## Test-owned parameter schemas

The ownership follow-up uses ROM SHA-256
`4317893330226a411e04805a1040e10288eaefbff6aa2b385b83c81dca850e4f`
with libdragon `e356bf3f56f7` on the same original NTSC console, Expansion
Pak, direct SummerCart64 boot, neutral four-port fixture and isolated
4 Kbit EEPROM seed.

Test-specific fields, labels, limits and profiles now live in
`rdp_load_pipe_status.c`, referenced by `.options` in its `ACCU_TEST_TABLE`
entry. The common form engine has no test-ID registry or test-specific
declarations. Schema IDs were removed; dispatch uses the selected test
descriptor. `accu_test` descriptors are now 24 bytes, and registry generation,
resident overlay catalogs and runtime overlay validation use that layout.
Catalog generation retains each schema and all its dependencies in resident
storage, alongside optional reporting callbacks.

Host validation passes all 135 tests without skips. New coverage checks
that reporters and schemas coexist in a resident catalog, schema choices
and labels stay resident transitively, absent schemas remain optional,
and invalid schema linkage is rejected. Exhaustive checks of all 67,069
selector combinations still pass through the actual test table's pointer.
The final ELF places the schema, fields, choices and limits in resident
`.rodata`; the main frame remains 24,632 bytes with rows at offset 56 and
the dynamic reservation at 2,904 bytes.

Recorded controller input on the final ROM repeats the form checks and
produces selector `03010380` with all functional checks passing. The form
remains accessible after running #1025, which replaces its measurement
overlay. Explicit #1025 and #1443 runs pass their original timing bounds.
The capture runner's post-run assertion initially examined earlier PENDING
reports; offline checking of the saved final report confirms both scoped
timing results pass. The original assertion failure and corrected evidence
check are retained.
Cold Default and same-boot warm ALL each complete 1,090 rows without
failures or unexpected skips. The prepared pre-ownership baseline is not
booted under the clean-candidate rule. No timing bounds were changed.

The developer documentation and AGENTS.md define the test table as the
sole registration point connecting common code with individual test IDs.
The exact ROM, ELF, EEPROM seed, source, residency proof, controller
recordings, screenshots and complete transcripts are archived in
`export-parity-01a26ff4/test-owned-schemas-431789333022.tar.gz` on the
validation drive. These are development checks on the existing base and
changes, without a rebase or merge claim.

## Descriptor-owned harness policies

The follow-up common-code audit moves runner preparation, batch eligibility,
FAST classification, catalog settings, numeric scopes, named aliases,
startup and fault services, stack requirements, retained capture access,
result labels, trace actions and qualified overlay placement rules into
metadata referenced by the owning `ACCU_TEST_TABLE` entries. Shared code
consumes descriptors and generated indexes rather than naming individual
tests. The build also exports descriptor properties for portable host
report checks.

The migration audit compares all 1,094 compiled registrations with the
pre-refactor ROM: names, observation/on-demand/Expansion Pak properties,
runner flags, all 54 numeric selector definitions, all 14 named variants
and automatic trace order match. The generated stack reservation remains
2,904 bytes; the main frame remains 24,632 bytes with result rows at offset
56. All 142 host tests pass without skips, including exhaustive selection
of all 67,069 load-status combinations, metadata residency, service/storage
deduplication, table-driven linker placement and the common-dispatch ID guard.

An initial candidate exposed two under-aligned SI wait entry points as
faults in #586 and #587, plus a cold-batch lower-bound miss of 16 Count in
#1431. The matched pre-refactor baseline passed both full batches. Explicit
word alignment fixes the SI routines, and the overlay generator now aligns
all executable input sections to words. Comparing the initial and aligned
controls shows that only the SI overlay changed; the resident ROM prefix
and every other overlay were byte-identical. Both scoped cold #1431
controls pass, and the aligned candidate passes both full batches. The
original failed candidate and matched controls are retained as evidence.
No acceptance bounds were changed.

The final ROM has SHA-256
`69b5e6cda85711d82f8915ed27e6aacbe8dc8f06878ea5e1e0ee52cfcac51933`,
built with the pinned SDK on the existing `665eb877` base and the preceding
export/UI changes. Cold Default and same-boot warm ALL each complete
1,090 rows with no failures or unexpected skips on the original NTSC
console with Expansion Pak, direct SummerCart64 boot, the approved
four-port controller receiver and an isolated 4 Kbit EEPROM seed. Under
the clean-candidate rule, the prepared pre-refactor baseline is not booted
again for this final build. These are development checks without a rebase
or merge claim.

The controller/USB audit also exposed a pre-existing cleanup bug in #1507's
`parcels` profile: a subsequent `SHOW 1467` rendered no new frame and a
pending screenshot prevented further USB commands. Matched short controls
reproduce this on both the pre-refactor baseline and the descriptor-policy
precursor. No incomplete screenshot frame reached the host, and a follow-up
REPORT was not received by the ROM. The profile registered several cleanup
callbacks even though `accu_on_cleanup` retains only the last one, dropping
RDP, SP and video restoration when adding interrupt-mask cleanup.

The correction stays in the owning mapped-SP test group. One callback
combines device/video and interrupt-mask restoration; late-parcel and
release-phase callbacks also restore their signal state. Each is registered
before preparation can exit early. A native regression test executes the
actual preparation prefixes and cleanup callbacks for all three profiles,
checking that mask registration cannot discard device/video restoration.
The corrected transition passes without a screenshot retry. The corrected
ROM changes only the mapped-SP overlay relative to the precursor; its
resident image and all other overlay images are byte-identical. The full
cold/warm results above cover this corrected ROM. No timing bounds changed.

On the corrected ROM, all 14 named variants and sampled numeric selectors
pass, invalid selections are rejected without running hardware, and catalog
visibility follows both the controller menu and `CONFIG`. Explicit `parcels`,
late-parcel (`00000004`) and release-phase (`00000008`) runs each leave the
next options menu usable. The complete original variant sequence now reaches
the form, whose controller fields again produce selector `03010380` with
passing functional checks. Cancellation retains the raw capture, the form
survives replacement of its overlay, and explicit #1025/#1443 runs pass their
unchanged timing bounds. Boot #1350's retained bytes remain identical after
another test runs.

The custom collector then received only the beginning of a USB result
report, stopping at #415 while preparing export validation. That incomplete
report and the original runner failure are preserved. The completed
controller checks and earlier complete timing reports were recovered from
the saved transcript; the export comparison is repeated in a fresh boot.

The fresh final-ROM export run passes without report recovery or retries.
Complete Hue reconstruction matches the USB bytes for the 1,168-byte text
trace, 17,433-byte cadence trace and 861,064-byte raw capture (58 Hue
screens). Mono and Data Matrix endpoints decode successfully, and their
sampled packet payloads match the corresponding Hue packets. The
23,016-byte edge trace also passes its sampled screen/mode checks. These
checks use native USB framebuffer captures.

The exact final ROM, ELF, EEPROM seed, source snapshot, generated metadata,
parity audit, complete reports, controller recordings, framebuffers,
optical comparisons and failed intermediate/matched controls are archived
in `export-parity-01a26ff4/descriptor-policies-69b5e6cda857.tar.gz` on the
validation drive. The archive includes the incomplete-report collector
failure as well as the successful final runs.


## Descriptor policies and export parity: rebased landing

The tested source is `9d83472734c7f8766ae00e92b6281962d77ce969`, rebased onto
current main `16ee86487cb632a7dfa12d1a7726c787a1196718` with libdragon
`e356bf3f56f7` and no build-time exclusions. Its ROM SHA-256 is
`213a2d91c1517db83d1da93e3e618c26616ad89371f44bbed926c355681244db`.
Original NTSC hardware used an Expansion Pak, direct SummerCart64 boot,
the approved four-port neutral controller receiver and an isolated 4 Kbit
EEPROM seed. Cold Default and same-boot warm ALL each complete 1,242 rows:
1,016 passes, zero failures and 226 expected skips. Each has 567 Exact
matches, 208 in-range Timing assessments, 303 observations and one expected
fault; overlapping assessments count once in the pass total. Both preserve
the strict reset-VI checks. The matching current-main ROM was prepared but
not booted under the clean-candidate rule.

An earlier rebased candidate above `c73c0952` passed cold but missed #1443's
warm lower bound by one Count. The matched main control passed both batches.
The candidate's shortened VI-edge helper timestamped three CPU instructions earlier
than the qualified warmed wait/return sequence. The final helper preserves
that sequence while replacing the cached return-address load with a NOP,
and prefills the complete polling and positive-exit path before observing
the line. The epoch precedes cached state accesses. No acceptance band or
launch delay changed. On the preceding `9ac86c81`-based checkpoint, twelve
repeated default raw captures and the phase, audio and cause variants pass
their existing host checks. The final source retains that PI epoch helper;
#1443 reports 0 ppm in both final full batches.

The newly integrated main prepares the complete 1,024-byte RSP branch-trial
path and checks its cache indices and call graph at build time. This
supersedes the precursor's narrower launch helper. The candidate uses
that upstream measurement path and keeps #1025's original bounds. It also
preserves main's guard against advancing a pager before presenting a
requested frame, together with compressed-trace paging.

All 1,246 compiled registrations preserve main's names, observation,
on-demand and Expansion Pak properties. The added semantic runner policies
match main, and generated stack storage remains 2,904 bytes. Newly rebased
IMEM and LoadBlock selectors are registered through their owning tables.
The host suite passes all 157 cases without skips, including all 67,071
load-status combinations and a synthetic parameter schema. Every ordered
commit boundary builds.

Fresh cold boots of the same `9ac86c81`-based checkpoint exercised the
controller form's Restart offer and Resident producer choices. They produce
RDO1 (252,364 bytes, Timing 13 within 11–16)
and RFO1 (216,548 bytes, Exact match), respectively; both raw packets pass
their host checks. The native parameter screens were visually inspected.
The earlier development records above retain the complete named-variant,
all-mode optical/USB byte comparisons and large raw-export qualification.

The final native summary, multicolor result pages and #24 timing detail
match their corresponding USB generations. Their nearest-neighbor 2× PNGs
were verified and visually inspected, and replace the documentation images.
The archive `export-parity-01a26ff4/landing-213a2d91c151.tar.gz` retains the
exact candidate and main ROMs/ELFs, source snapshots, seed, all transcripts, raw controls,
controller captures, native/scaled screenshots and verification metadata.
It also retains the failed PI candidate and unsuccessful transport attempts.
Subsequent documentation, screenshot and displayed-revision changes reuse
this gate after checking all loaded section addresses, sizes and bytes:
only the revision string changes. ROM header CRCs and the compressed
representation change accordingly.


## Compact in-ROM validation in Default

ROM SHA-256
`a3be4c6a837b73f9edddd6dffbe909e4dc1b261104335b5640535853875c84b5`
was built from `e64aad8307aad35bf4397d9117a81d681ed313e9` above
`251c9d0ddf0528dcdeddd867e2eda8e861765c07` with libdragon
`e356bf3f56f7`. The original NTSC console used an Expansion Pak, direct
SummerCart64 boot, four neutral controllers and an isolated 4 Kbit EEPROM.
Cold Default, same-boot warm `ALL` and `SHUFFLE 1` each completed 1,348
rows with zero failures and 249 expected skips. All 16 promoted rows
ran in each batch and took 7.7–185.1 ms in the shuffle. The #1038 serial
SP DMA result retained its timing verdict in all three orders. The host
suite passed all 168 tests, including optical tests.

Times below use the original console's shuffled USB progress brackets.
They include overlay loading, setup, measurement, grading and cleanup for
the selected case. For refresh, the measured row is the one that collects
the entire shared cohort.

| Case or cohort | Elapsed (ms) |
| --- | ---: |
| #1570 SP two-load publication | 168.9 |
| #1571 SP dirty-victim write continuation | 184.8 |
| #1572 VI field period and LEAP | 155.6 |
| #1573 RDP mixed dirty refill | 172.0 |
| #1574 AI absolute sample period | 72.7 |
| #1575 RDP vertical-edge MI.DP timing | 103.8 |
| #1576 SP wrapping DMA admission | 192.7 |
| #1212 SP-read refresh | 176.2 |
| #1218 SP-write refresh | 149.7 |
| #1224 RDP-fill refresh | 147.6 |

The earlier candidate
`80b9df4552f13364faba63658874fd042f2fa8a1ed7a131586d7be2908678774`
exposed first-operation variation in the new writer extrema. Its matched
main boot had SP-write deltas of +301 and +302 Count for the first
cold and warm pairs and +98 Count for the first shuffled pair. The
remaining shuffled pairs spanned +382…+418 Count. The first RDP pair on
main measured +516 Count cold and warm and +400 Count shuffled, followed
by +394 Count in every later pair. Each matched main batch completed
1,341 rows with zero failures and only expected skips. The two writers
now complete and verify a
refresh-enabled priming operation. Their Default cohorts keep both orders
at phase 12. The SP-read cohort keeps phase 8 and phase 12 for its long
and short regimes. Each explicit run retains the 16-phase sweep. The
host checker reconstructed the typed extrema from all three final
receipts.

Scoped replays on pinned Mupen build `53d43052b429` produced guest-visible
failures for six of the seven compact cases on the preceding revision.
For example, #1572 measured 0 Count for the wrap-local contrast against
a 100–145 Count band. The native receipts and independent scoped
original-console packets are archived under `80b9df4552f1`. The two
ROM-indexed validation archives retain the corresponding ROMs, builds,
source bundles and synchronized USB reports.

Controller selection of #1570 produced the same 2,640-byte TLP1 packet
over USB and the optical trace viewer. The optical identity also matched
USB, and the reconstructed packet SHA-256 is
`910ef81bb716e40fadbf7a941913394b59cd382328beea339ee68379debb2f67`.
The synchronized cold boots waited for the SummerCart64 deployer's
`[Debug]: Started` before power-on.

## SP DMA_BUSY poll trains and phase-fixture repairs

Candidate `e24720f4` on main `29fcd5c4` used pinned libdragon
`e356bf3f56f7` with an empty test exclusion list. The tested ROM SHA-256 is
`34b1a4c712882cc7c0999c29f951b6b2981840c46d925e3a4e7ac19b21c5c63e`.
The NTSC console used an Expansion Pak, direct SummerCart64 boot, four
neutral controllers and an isolated 4 Kbit EEPROM. Cold Default, same-boot
warm `ALL` and `SHUFFLE 1` each completed 1,383 rows with zero failures
and 256 expected skips. The clean gate skipped the prepared main baseline.
In a warm focused repeat, #2410 took 111.08 ms and reproduced all 586
scoped tuples with intersecting release and marker brackets.
[SBT1 qualification](rsp-dma.md#sbt1-sp-dma_busy-poll-trains)

The initial integrated gate found a shuffled #1596 phase mismatch and a
cold #1512 coverage miss on the exact main baseline. #1596 now matches
the refresh bank at the beam-aligned launch. It passes 16 focused repeats
and all 512 full-scope visits. #1512 retains its original minima and phase
labels and can reacquire deficient cohorts within a fixed budget. It
passes all 64 focused repeats; each collected the required cohorts on
its first pass. The host suite ran 170 tests with nine optional skips.
The initial and final transcripts, focused packets and source are archived
with the scoped SBT1 cartridge.

## RI_LATENCY continuation window

Candidate `3269471e` on main `5f004629` used libdragon `e356bf3f56f7`
with an empty test exclusion list. The tested integrated ROM SHA-256 is
`f272457088a31f9450c636fd79443f384932e487b82eed3bba0500ebde203152`.
The original NTSC console used an Expansion Pak, direct SummerCart64
boot, four neutral controllers and an isolated EEPROM seed. Cold Default,
same-boot warm `ALL` and `SHUFFLE 1` each completed 1,383 results with
zero failures and 256 expected skips. Both explicit #2406 profiles passed
on the same warm boot, with 300 and 624 visits. The two independent cold
continuation packets passed 624 visits each. The host suite ran 170
checks with nine optional skips. The archive under the scoped ROM digest
retains calibration and scored packets, integrated transcripts and source.
[RLD1 continuation qualification](contention.md#ri_latency-continuation-window)

## CI SP and refresh contention repairs

GitHub Actions run [50240074464](https://github.com/rcombs/Accu64/actions/runs/50240074464)
built candidate `d7a37cdc` on main `c894adc5` with pinned libdragon
`e356bf3f56f7` and no test exclusions. The tested ROM SHA-256 is
`59d8e1046c030076ba5452d8848ff2813583956b3cf5f050ac1c984ad3956c61`.
On the original NTSC console with an Expansion Pak, direct SummerCart64
boot, four neutral controllers and an isolated 4 Kbit EEPROM seed,
cold Default, same-boot warm `ALL` and `SHUFFLE 1` each reported
1,383 rows with zero failures and 256 expected skips. Both #2406 profiles
passed packet checks with 300 and 624 visits.

The prior main CI ROM failed #1508 and #1576 in all three orders
and #1228 in `SHUFFLE 1`. The repair fixes the #1508 launch phase,
writes #1576 timed samples directly to their destination, and moves
the #1228 short-cost sample away from the launch-phase boundary.
The existing bands and payload checks remain in use. All three rows
passed every full batch on the repaired CI ROM, which is archived
with the USB reports and scope packets under its ROM digest.

## CSW1 clean word-store return

Candidate `1107cb96` on main `219ab04f` used pinned libdragon
`e356bf3f56f7` with no exclusions. The integrated ROM SHA-256 is
`2f6cf018c7157903ee64cd41f6e793b17bc2dbd39e736a6a819cfbd4d7df216d`.
Qualified on original NTSC hardware with an Expansion Pak, direct
SummerCart64 boot, four neutral controllers and an isolated 4 Kbit
EEPROM seed.

Cold Default, warm ALL and SHUFFLE 1 each reported 1,386 rows with
256 expected skips and zero failures. All 1,385 existing verdicts
match the archived exact-main qualification. The focused #2419
repeat passed 216 visits and took 125.46 ms between guarded progress
markers. The host suite ran 170 checks with nine optional skips.
[CSW1 calibration](cpu.md#csw1-clean-allocating-sw-return-phase)

## ICL1 closed-line instruction refill

Candidate `f5b714c0` on main `b610d4ad` used libdragon `e356bf3f56f7`
with no test exclusions. The tested ROM SHA-256 is
`ba33aadb5674c0c511df58d2a53ef2812853fe0899fa7ff0eba3545c5d331e72`.
On the original NTSC console with an Expansion Pak, direct SummerCart64
boot, four neutral controllers and an isolated 4 Kbit EEPROM, cold Default,
warm `ALL` and `SHUFFLE 1` each completed 1,384 rows with zero failures
and 256 expected skips. The clean gate skipped the prepared main baseline.

The focused #2414 repeat took 140.87 ms from runner entry to cleanup
completion, including overlay handling, and passed all 128 visits.
The existing IDL1 #1513:2 profile passed all 488 visits on the same
warm console boot. The host suite ran 170 tests with nine optional skips.
[ICL1 scope qualification](cpu.md#demand-i-cache-refill-across-a-closed-vi-line)

## Combined ICL1 closed-line and IVP1 page-prime qualification

Candidate `3c8900f9` on main `03e3c64c` used the pinned libdragon
`e356bf3f56f7` and the empty test-exclusion list. Its integrated
ROM SHA-256 is
`25d95c0580c1034eb40ec4323761068a89f94385ac61bbfe5451970bd039d2db`.
The NTSC console used direct SummerCart64 boot, an Expansion Pak,
four neutral controllers and an isolated 4 Kbit EEPROM seed.

Cold Default, warm ALL and SHUFFLE 1 each reported 1,388 rows with
zero failures and 256 expected skips. All 1,386 existing verdicts
agree with the archived exact-main qualification. The focused
IVP1 run passed 288 visits in 62.92 ms between progress markers.
The same console session also passed the 128-visit ICL1 and
488-visit IDL1 holds. The host suite ran 170 tests with nine
optional skips. [IVP1 cold scope](cpu.md#ivp1-i-cache-victim-and-last-rdram-page)

## SP publication across CPU prime rows

Candidate `a9338430` on main `c894adc5` used libdragon `e356bf3f56f7`
with an empty test exclusion list. The tested integrated ROM SHA-256 is
`76799a4c9f4eaea552fe8b1891aae0bb617011fe9bcae181613b687f7e415501`.
The NTSC console used an Expansion Pak, direct SummerCart64 boot, four
neutral controllers and an isolated EEPROM seed. Cold Default, warm
`ALL` and `SHUFFLE 1` each completed 1,384 results with 256 expected
skips and zero failures. The warm #2411 repeat took 126.34 ms and
matched all 588 cold tuples. The first interactive run after cold startup
took 128.28 ms including overlay load. The #2410 baseline also passed in
all three orders. [SBQ1 qualification](rsp-dma.md#last-cpu-prime-and-sp-publication)

The initial landing attempt exposed a #1589 timing miss. The same-lease
main batches passed. Focused exact-main replays reproduced the original
9,058-clock dirty walk twice, and the original candidate reproduced it
seven times. The repaired grade passes all 34 focused runs, including
two reproductions at the matched forward phase-2 aperture. The compiled
SBQ1 overlay is identical between the initial and repaired integrated
builds. The host suite ran 170 checks with nine optional skips.
[ADR1 aperture evidence](cpu.md#adr1-phase-2-long-walk-calibration)

## Sustained word stores and adjacent dirty-replacement calibration

DWS1 and the ADR1 repair were tested together at `bcbf41bc` on
main `b610d4ad` with libdragon `e356bf3f56f7` and no test
exclusions. The integrated ROM SHA-256 is
`71dac87833e99fc62b369be039d0ebcf15a5d86175f2b94098ba0bf710aad673`.
Cold Default, warm ALL and SHUFFLE 1 each reported 1,384 rows,
zero failures and 256 expected skips on the same original NTSC
console with a direct SummerCart64 boot and Expansion Pak.
The focused DWS1 repeat took 161.58 ms and completed 16 visits.
The original #1472 WVS1 control passed all 160 visits. The host
suite ran 170 checks with nine optional skips.
The final #1589 run passed all 32 focused repeats of 420 visits,
alternating the #1588 predecessor with back-to-back #1589. The
9,058-clock value was retained in the intermediate packet.

DWS1 adds a Default check for continuous cached stores during
scanout and a cold reciprocal profile through D-cache index wrap.
The initial integration passed cold Default and warm ALL. Its
reordered run measured a late-minus-early change of −22 Count at
1,024 lines against an upper bound of −23. Default may use different
eligible scanlines, so it includes the measured beam-edge bracket
uncertainty in this check and still requires a negative change.
The full profile uses the fixed line and its original timing bounds.

The matched baseline also reproduced a warm #1589 dirty-walk
contrast of +4,256 CPU clocks against +4,249…+4,255. A focused repeat
of the first combined candidate reproduced the 9,058-clock result
at phase 1, overlapping the earlier phase-2 capture. The
[ADR1 aperture calibration](cpu.md#adr1-long-walk-refresh-aperture)
now uses the common measured opening and the same clean and RI
endpoint guards. The timed sampler is shared by both grades.

[DWS1 fixture qualification](memory.md#sustained-dense-word-stores-under-scanout)

## Mixed record stores and clean-fill index preparation

The first integration of OMS1 and DWS1 changed the clean-fill maximum
at #911 to 1,153–1,154 Count in cold Default, warm ALL and SHUFFLE 1.
The exact current-main controls returned 1,136–1,139 in the same three
orders. The 64-line ring starts at `0x80206000`. In the first integrated
ELF, the refresh pause bookkeeping at `0x8007A1AC` and `0x8007A1CF`
shared the ring's D-cache indices. The earlier layout placed them at
`0x80079FCC` and `0x80079FEF`. A hit invalidation in the clean-miss
preparation left the aliased tags for the measured loads to replace.

The correction writes back and invalidates each selected index before
installing the test tag. The timed dependent load instructions stay at
their existing addresses. The #911 timing bounds stay at 1,120–1,152
Count. A separate RDRAM row-prime experiment measured 1,158 Count in the
standalone sweep. [VR4300 User’s Manual, chapter 16, CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

In the standalone sweep, the unchanged candidate measured 1,160 Count
and the index-cleared control measured 1,139. Both ROMs put the refresh
state, stack, ring and load worker at the same addresses. Within that
worker only the cache preparation opcode changes, at `0x8008CEFC`.
The matched control ROM SHA-256 is
`d2c941c8085f9a926ddaa3e8158872a102be3b3102e7bb4b402f48a4fbf023e7`.

The final integrated ROM SHA-256 is
`216c1c9966cf4ac9c632a17ec406020d98756c32ad0a3bb171b195d96b739d29`.
It was built from `e9b02558` on main `396f0164` with libdragon
`e356bf3f56f7` and an empty test-exclusion list. The NTSC console
used direct SummerCart64 boot, an Expansion Pak, four neutral inputs
and an isolated 4 Kbit EEPROM seed.

Cold Default, warm ALL and SHUFFLE 1 each completed 1,390 rows
with zero failures and 256 expected skips. All 1,388 existing
verdicts match the exact main controls. The corrected #911 maximum
was 1,137–1,138 Count. The compact OMS1 run completed eight visits
in 168.96 ms between progress markers. Three full warm OMS1
captures passed 108 visits each. The focused DWS1 and WVS1 controls
passed all 80 and 160 visits, respectively. The host suite ran
170 checks with nine optional skips.

[OMS1 cold qualification and native references](memory.md#oms1-mixed-record-stores)

## Count rollover and compact VI repairs

The repair-only candidate includes the previously qualified
#1581 and #1593 rollover handling, the #305 worker cleanup that
repairs #1596, and the matched #2415 late dense-store aperture.
It also applies continuous Count phase to #1579, #1589 and #2419.

The reciprocal forced-Count control uses six starts per test.
Five starts cross rollover in both ROMs. The original grade
fails five #1579 runs, four #1589 runs and four #2419 runs.
All three complete their functional samples. The repaired ROM
passes all 18 result rows and 5,736
samples. The decoders reconstruct the continuous phase from the
packet origin and retain support for the earlier packet layouts.
#1579 corrects the observed phase used for matching. #1589 and
#2419 also gate the timed body relative to the same Count origin.

OHC8 (#2417) keeps the reciprocal fields and the original line
spacing. It moves the clean cuts on half-lines 304, 352 and 412
earlier, using the response measured in the line/age crossover.
At half-line 352, the old cut reaches +0…+8 Count in six scoped
runs. The revised cut reaches +8…+19 in 16 scoped runs, with 12
at or above +16. The whole sweep measures +20…+27 Count and all
16 runs pass the existing +16…+32 grade. Runner progress brackets
span 151.80–168.17 ms. The original cold miss and the earlier
compact layout remain available as comparisons.

The before-and-after ROMs, raw packets and analysis are under
`Accu64Validation/runs/301267e46cff84453d0fb59515a20c5feb7a33fdd9208e5d10a31320094134cc/`.

The repair-only ROM was built from `9a48fe49` on main `8f175d57`.
Cold Default, warm `ALL`, `SHUFFLE 1` and `SHUFFLE OVERLAYS 1`
each pass 1,401 result rows with the same 257 expected skips as
the exact main baseline. The ordinary shuffle resolves the
baseline #1596 dry-poll failure. The post-suite scoped replays
also pass #1579, #1589, #2419 and #2417. The overlay-order
progress bracket for #2417 is 152.06 ms. The host suite runs 172
checks with nine optional skips.

[Scope selection and open coverage gaps](../validation-audit.md#implementation-status)

## Pending-wrap cadence and Count phase controls

The #1431 phase-walking observer keeps the average interval at 192
Count with seven 193-Count steps and one 185-Count step. Two original
console boots complete 200 phase-walk visits within the existing timing
bands. The reciprocal fixed-cadence comparison shows that a constant
191-Count poll enters the successor about 2,200–2,600 Count earlier
than the 192-Count observer despite issuing more polls. The 193-Count
observer also enters earlier. Opening CURRENT, the offer brackets and
the settled color and depth checks match. The fixed early and late
observers remain available for comparison.

A warm #1588 packet retained all 120 measured bodies and flagged a
missing phase match. For the single-refresh half-one cell, the age
brackets overlap at +181–208 Count. The adjacent schedule occupies
residues one and two, and the separated schedule occupies residue
zero. The repaired sampler selects both the Count half and residue
from one origin at the same load addresses. Sixteen focused captures
match all three residues in each required cell and reproduce +2 CPU
clocks for one RI port and +2–3 for two ports.

The #2364 dry control uses the same phase gate and six-stamp decoder.
All six phases measure 25 CPU clocks on the original console and the
sealed Mupen reference. The in-ROM checks also translate the measured
stamps to exercise wrap before the opening and within the bracket.

The integrated ROM SHA-256 is
`cb1d753e1388ed2ed5dba4a48da2a227b1b530fb7015e9593cc2e4af79790297`.
It was built from `2c256d1abfa7b0ef996fbdc0c1aa8495fa473d60` on main
`4db0af72` with libdragon `e356bf3f56f7` and an empty exclusion list.
Cold Default, warm `ALL`, `SHUFFLE 1` and `SHUFFLE OVERLAYS 1` each
pass 1,402 rows with 257 expected skips. All 1,401 pre-existing
verdicts match archived main by ID in every order. The targeted
phase-walking, fixed early, late, RI and Count packets also pass.
The host suite runs 173 checks with nine optional skips. The exact
ROM, ELF, raw packets and comparison are in the validation archive
under the ROM hash. The separate #2429 experiments are retained in
`Accu64Validation/research/drp1-rpw1-physical-2026-12-18`.
