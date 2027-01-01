# CPU qualification

[Qualification overview](../qualification.md) · [Test documentation](../cpu.md)

## VR4300 revision and errata

Candidate `7b168658` on main `3aba06e2` was built with libdragon
`e356bf3f56f7` and an empty `ACCU64_SKIP_TESTS` list. The tested ROM has
SHA-256 `c1ac01d697249ef77e3f1ae79575fe5b563d5b477cc6cf0ba2e11e2fe2726717`.
On the original NTSC console, cold Default and same-boot warm `ALL` each
reported 1,354 rows with 249 expected skips and zero failures or unexpected
skips. The run used an Expansion Pak, SummerCart64 2.20.2 direct boot,
four neutral controllers, and an isolated 4 Kbit EEPROM seed. Both USB
`IDENT` lines reported `PRId=0x00000B22` and `FCR0=0x00000A00`. Tests 1614–1617
and 1809 matched in both batches. The clean gate skipped booting the prepared
main control. The host suite ran 170 tests with four optional skips. The
`Accu64Validation/runs/c1ac01d697249ef77e3f1ae79575fe5b563d5b477cc6cf0ba2e11e2fe2726717-vr4300-landing/`
archive retains the ROMs, source revisions, EEPROM seed, and USB transcripts.

ROM `54584c852893c3142dd5997ce2883f78b971cf042b48d99c32e95bc08090bd1f`
was built from `75d855d8` with the revision and errata changes and
libdragon `e356bf3f56f7`. The NTSC console used an Expansion Pak,
SummerCart64 2.20.2 direct boot, four neutral controller ports, and an
isolated 4 Kbit EEPROM seed. USB `IDENT`, the optical summary, and boot
rows 171–172 reported `PRId=0x00000B22` and `FCR0=0x00000A00`.
The cold Default and same-boot `SHUFFLE OVERLAYS 00430430` runs each
completed 1,345 rows with 264 expected skips and zero failures or
unexpected skips. Reverse-order targeted reruns took 16.8–51.2 ms per
new row, measured from the USB command through `PROGRESS TEST END`,
including setup, overlay load, grading and cleanup.

With a dividend of 101 and a divisor of `0x7FFFFFF800000003`, test 1616
observed LO = 0 and HI = 101. Interpreting the divisor as a signed 35-bit
value would yield LO = 33 and HI = 2. In the two divisor-sign-mismatch
arms, divisors `0x00000000FFFFFFFD` and `0xFFFFFFFF00000003` gave LO
of −1431655765 and +1431655765 respectively, with HI = 102 in both
cases. The follow-up cold scope verified both anomalous quotients before
the generalized model was added.

The 7,156-case NTSC discovery capture (`DVS1`, SHA-256
`0a930da0e9b49e11843d346a990d5019adc85f27898ca7adda4196adb2fa0b22`)
recorded 3,578 matching-sign divisors and 3,578 sign mismatches. Ordinary
signed division by the complete divisor explained every matching-sign
case. Truncating the divisor to a signed 35-bit value missed 438 of those
cases. In the sign-mismatch group, 3,398 quotients had magnitude
`0x55555555` and 180 differed from it.

The 67-bit carry recurrence predicted every LO and HI in that NTSC sweep
and all 3,456 signed cases in each of two matching PAL captures on PRId
`0x00000B22`. Those captures include 256 independently seeded malformed
divisors and show other quotients beyond the alternating pattern. In the
NTSC sweep, changing the recurrence to a 64-, 66-, or 68-bit partial
remainder missed 1,400, 360, or 180 results respectively. The result row
grades both registers against the 67-bit recurrence.
[CrystalWorlds divider description](https://crystalworlds.media/n64-emulation-tab.js) ·
[CrystalWorlds console captures](https://crystalworlds.media/downloads/n64-tests/n64-test-cartridges.zip)

The separately seeded NTSC holdout (SHA-256
`2bbd95a425101a1df48c057e1093c33050778a5d5c1a04085daa0cb50fab6a26`)
ran 2,048 new operand pairs with Status.KX clear and set. All 4,096 HI/LO
pairs matched the model frozen before the capture was opened, and each
pair returned the same answer in both KX settings. The alternative 64-,
66-, and 68-bit recurrences missed 912, 584, and 352 results respectively.
The C scorer replayed all 11,252 NTSC discovery and holdout results on
the host with exact agreement. The compiled scorer also passed all 12,291
guest checks in a fresh cold mailbox run of the KX holdout (ROM SHA-256
`6b1ccf86505297836d97a85f205b25835608f5c6691ba2367b7519dcfcb03065`).
All 4,096 raw results matched the earlier holdout byte for byte. The guest
logged 55.4 ms for sampling and grading. The full cold run of the rebuilt
model ROM stopped before power-on when the SummerCart64 USB debug link
failed to open. The earlier full cold and reordered run numbers above
apply to the predecessor ROM.

The load-interlock test measured 34 Count ticks for every spaced arm.
Matching integer load destinations, matching FP load destinations, a
dependent `ADDU`, and matches in either `LUI` register field added eight
Count ticks across sixteen pairs. The distinct-destination, mixed GPR/FPR,
and GPR-zero controls added zero. A separate direct boot of the
development ROM and the final ROM's targeted USB rerun reproduced the
interlock verdict and both visit sequences.

All 288 multiply pairs matched on this PRId, including the taken-branch
delay-slot and target pairs. Qualification of the required corrupt result
on PRId `0x00000B10` remains open.

## CP0 Count visibility after MTC0

Two independent direct SummerCart64 cold boots of ROM
`5efd5f120b3f7d144e18c40183b805d7fd65879edc1d4fa64cc6057c523cf6c1`
on the NTSC Expansion Pak console pass all 1,152 visits each.
They use libdragon `e356bf3f56f7`, four neutral ports and the
900-cycle controller receiver. The warmed profile starts at
`80082000`. The MTC0 or NOP slot is at `800827B0` and the
stable MFC0 pair starts at `800827DC`. The original #1512 warm
program at `80081000` is byte-identical to main.

| NOP slots after MTC0 | First MFC0 minus written | Following MFC0 minus written |
| ---: | ---: | ---: |
| 0 | 0 | 0 |
| 1 | 0 | 0 |
| 2 | 0 | 1 |
| 3 | 1 | 1 |
| 5 | 2 | 2 |
| 8 | 3 | 4 |

The fixed stable pair starts at written +4, half 1, for every
seed and gap. With a NOP in the gate, its first stamp reads
pre +8 and keeps the pre-gate half. Both old #1512 console
packets also retain written +5, half 0, at the later read
opening for all 1,728 seeded visits per packet.

The quiet LW pairs resolve both endpoint phases for 1,013
and 1,016 visits. Each gap covers all three pre-write device
residues and both incoming Count halves with and without a
write. The elapsed residue is 1 for all 513 qualified NOP
visits and 2 for all 1,516 qualified write visits. The extra
elapsed clock modulo three follows the write even though
the first observable MFC0 already returns the new seed. This
aperture measures a residue and cannot distinguish additional
delays that differ by whole three-clock periods.

Under reference lock `6515ba671133`, all four native replays
complete the 1,152 visits with their device and data guards.
Selected Mupen sees written +1 at the adjacent MFC0 and
written +6 at the stable endpoint, with either half. It
resolves no quiet-read phases. The detached independent
phase option resolves every visit and gets residue 1 on
both paths. Enabling its half-reset option gives half 0
at the stable pair while keeping the same +1/+6 labels
and phase residues. Selected ares also gives +1/+6, with
stable half 0. Each ares path reports an equal split of
elapsed residues 0, 1 and 2, including the NOP path.

| Packet | SHA-256 |
| --- | --- |
| Cold SC64 A | `6abba369e5df384806e67afae1ab4a2a731da9f18777beb999529feaea89a997` |
| Cold SC64 B | `4d5597e00858127347abee7a64633714aeda3b9ec78e071f4c0668e5ccaf66bd` |
| Selected Mupen | `819313b9a81236bb69a9debdd61a3a0622e33b577fb5f872be480ee138a1e87e` |
| Detached Mupen independent phase | `c2b37a0004342d210ffc2865cd0637ca727375c065a3f6608d80161baef56ad7` |
| Detached Mupen independent phase and half reset | `0519e1bdfdaef30580d3801d82d375caa09081723f323284aec7c1a90fa2882b` |
| Selected ares | `ddea89e5d8baffe2b5eee3fd79bc5fc13f4cac3acaf3c8e3d93efecaff54afdf` |

The archive under the ROM hash keeps the early scoped packets,
the raw phase witnesses and the exact native component receipts.
[Fixture and decoder](../cpu.md#count-visibility-immediately-after-mtc0)

## MI interrupt recognition and nested RI

Standalone ROM
`8211340dd41ec85f4a6fad8f1f95affbe419aec70de7dc1da77c50d1510d03ff`
passed on two cold direct SummerCart64 NTSC boots with an
Expansion Pak, four neutral controllers and libdragon
`e356bf3f56f7`. Each boot ran 128 asynchronous VI arms
and both synchronous controls. The VI interrupt compare
lines were 102 through 132 in steps of two. Eight cached
NOP lead-in lengths changed entry timing to the same
two-word loop at `8000EEC0`.
[Fixture and decoder](../cpu.md#mi-interrupt-recognition-in-a-cached-branch-loop)

| Cold boot | Branch | Delay slot |
| --- | ---: | ---: |
| 1 | 67 | 61 |
| 2 | 64 | 64 |

Both entry records saw raw MI `08` and EPC `8000EEC0`.
For a branch cut, Cause moved from `00000400` to
`00000428`. For a delay-slot cut, it moved from
`80000400` to `80000428`. Thus the nested RI delivered
ExcCode 10 with the original EPC and BD while EXL was set.
The watchdog did not fire. MI.VI cleared on ACK and the
general vector, MI mask and CPU Status restored.

| Cut | Enable stamp to first entry (Count) | First entry to nested RI (Count) | MI read aperture (Count) |
| --- | ---: | ---: | ---: |
| Branch | 8,595–53,359 | 103–176 | 6–71 |
| Delay slot | 8,595–53,357 | 103–176 | 6–71 |

Each entry timestamp comes from the vector jump's
delay slot. The MI read has its own later Count bracket.
Compare-line and lead-in results remain per-arm observations.
The coverage check requires both cuts across the sweep.

The direct and delay-slot SYSCALL controls retained
Cause.BD and EPC through nested BREAK. The earlier hardware
SYSCALL/BREAK and TLBL/RI receipts remain independent controls
in the ROM-indexed archive. The original game's first
interrupt source is still open.

Same-ROM ares executable `c2f77240a7e0` observed 67 branch
and 61 delay-slot cuts. Mupen core `5156cb4d0d40` observed
128 branch cuts. Both retained the observed outer frames
and passed both synchronous controls. Mupen misses the
asynchronous delay-slot coverage check for this schedule.

## VR4300 ERET with software-set EXL and ERL

Two independent cold NTSC N64 boots used SummerCart64 direct boot,
four neutral ports, an Expansion Pak and libdragon `e356bf3f56f7`.
ROM SHA-256
`c009121a7cf4fb15154afd5c5be86869cf70f4c7504cbd9cd1e5775b6235b214`
uses the existing FAST and batch-skip settings to shorten the USB
reports. It retains the BREAK and cleanup controls, IDs 36–38 and
flashcart observation. Each boot first runs ID 36 in the batch,
then selects all three cases through the normal USB `RUN` command,
in reciprocal order. The first boot repeats EXL after both ERL arms.
All nine observations match. [Fixture](../cpu.md#eret-return-targets-and-cached-reservations)

| ID | Status before | Selected target | Status after |
| --- | --- | --- | --- |
| 36 | `0000FF02` | EPC `80085654` | `0000FF00` |
| 37 | `0000FF06` | ErrorEPC `8008565C` | `0000FF02` |
| 38 | `0000FF04` | ErrorEPC `8008565C` | `0000FF00` |

EPC and ErrorEPC retain their programmed values, and the
following-store guard reads `7904DCA1` in every arm. Ordinary
cached SC returns 1 and stores `2D70`. The SC across ERET
returns 0 and leaves that word intact in both aliases. Both
neighboring guards survive. Restored Status with delivery still
masked reads `241014E0` in the startup batch and `241094E0`
in each targeted run.

The unfiltered FAST cartridge also passed ID 36 on its first
cold batch. Its next full USB report exceeded the capture
deadline. The scoped profile changes the two linked target
immediates in the ERET routine. All other instruction words
match the unfiltered routine.

On the exact scoped ROM, pinned ares v21 `214dd02e` and
Mupen64Plus v29 `171dd570` both publish ID 36 as MATCH and
37–38 as on-demand skips. A separate native harness links
the same probe and runs it directly. Ares passes all three,
while selected Mupen's pure interpreter matches the normal
packet and stops at the first ERL ERET. The earlier independent
SC64 and patched-Mupen receipts are archived separately.

| Console capture | Raw wire SHA-256 |
| --- | --- |
| Cold A | `d09a272bcb86c946280378a6ab1d0f8ae04372ffdd476d7eb9d7196e10cbb07e` |
| Cold B | `7abb259fabd57dfe1ab298044b610440ae356338d7bf15c42bacf7480abb58f5` |

The archive indexed by the scoped ROM hash retains both wire
captures, decoded fields, source, skip list and native receipts.

## Branch demand with matched refresh and VI windows

Two independent cold NTSC N64 EverDrive-64 X7 boots with an Expansion Pak
ran standalone ROM
`f38331a5344e43b105be409c7a4870bbd1dda40d9b0039dee02c6233836be7e6`
with libdragon `e356bf3f56f7`. Both passed all 208 empty-queue and 48
silent-PCM demand checks, including 104 refresh pauses at 2,804–3,222 Count.
Each pause was followed by at least 45 ms with refresh enabled.
[Fixture and decoder](../cpu.md#branch-demand-with-matched-refresh-and-vi-windows)

The following bounds pool both visits on both cold boots. Near uses
requested offsets −48 through +12 Count from the projected VI 116
edge. Far uses −168 and +168. Warm demand took 3–4 Count in all modes.

| Automatic refresh | Vertical window | Near cold (Count) | Cold at −12 (Count) | Far cold (Count) |
| --- | --- | ---: | ---: | ---: |
| Enabled | Passing | 25–92 | 78–84 | 25–29 |
| Paused | Passing | 25–55 | 41 | 25–29 |
| Enabled | Closed | 25–65 | 52–62 | 25–26 |
| Paused | Closed | 25–27 | 25–26 | 25–26 |

At −12 Count, enabling refresh in the closed-window arm added +27
to +36 Count. Opening the vertical window while refresh was paused
added +15 to +16 Count. These are within-visit cold differences with
H_START zero throughout. At −24 the measured differences varied
more widely. That phase sits near a steep timing change, so the
archive retains the raw Count and VI_CURRENT brackets and all signed
per-phase comparisons.

With silent PCM active and refresh enabled, cold demands ranged
from 25–31 Count on boot A and 25–97 on boot B. Eight of the 48
cold trials bracketed an eight-byte AI_LEN decrement. In the 97-Count
trial, AI_LEN advanced 3,728→3,720 while VI_CURRENT advanced 178→180.
The LEN change was bracketed at −13 to +113 Count from demand start,
which began 2,965–3,010 Count after the directly observed previous
beam edge. The same requested phase on boot A took 26 Count, with
the same LEN change and a 2,950–2,996 Count beam age. This is a
coincident beam and descriptor observation with overlapping
apertures. The separate silent-AI cartridge remains the independently
qualified phase comparison.

Selected ares `61d2149d` and Mupen `6a72aebb` pass the functional
checks. Both measured 27–28 Count for every cold mode and missed
the −12 Count timing contrast. Component provenance is in each
native receipt.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `ae78f7eb55ed516e61087ae2e2502f27158fe72f4bee24aacddd2b5dab7b55e3` |
| N64 B | `1f930d614f610a79c9341e0236a0648d72d97fe77f76856a64970e88481b6233` |
| ares | `a523b03f02b295402a41eceeb98e3a4ad8be6daf53fc5b53e460c4aafa62b2e0` |
| Mupen | `b78a5e9ddd305cfd9b014612924e51eb4b69f3c1660aec4fd4a77654e8dfa19c` |

The validation archive is indexed by the standalone ROM SHA-256.

## Empty AI queue demand near a VI line transition

Two independent cold NTSC N64 EverDrive-64 X7 boots used the same
standalone ROM, SHA-256 `3431ad0ad52bd03c4b179b15f098cd59277fbeac6a989ca6305b8aef4bd04b5a`,
built with libdragon `e356bf3f56f7`. Each run passed the device,
VI geometry, empty LEN and return signature checks for 696
demands. The fixture uses the Expansion Pak and keeps the AI
queue empty and H_START zero for every measured demand.
[Fixture and decoder](../cpu.md#empty-ai-queue-demand-near-a-vi-line-transition)

The table pools the two sweep directions and both playback
histories within each engine. The cold window and signed
cold-minus-flank columns use the requested −36 Count phase.
Flanks use the first and last phase from the same sweep.
The last column preserves the projected edge aperture across
these −36 Count cold demands. Warm uses the entire sweep.

| Engine | VI transition to | Warm Count | Cold phase −36 | Cold minus either flank | Cold start from projected edge |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 | 116 | 3 to 4 | 79 to 91 | +50 to +62 | -10 to +18 |
| N64 | 120 | 3 to 4 | 79 to 89 | +50 to +60 | -10 to +20 |
| N64 | 168 | 3 to 4 | 76 to 85 | +47 to +56 | -10 to +19 |
| ares | 116 | 3 to 4 | 27 | -1 to +0 | -11 to +14 |
| ares | 120 | 3 to 4 | 27 to 28 | -1 to +1 | -12 to +14 |
| ares | 168 | 3 to 4 | 27 to 28 | -1 to +1 | -12 to +14 |
| Mupen | 116 | 3 to 4 | 27 to 28 | -1 to +1 | -32 to -26 |
| Mupen | 120 | 3 to 4 | 27 to 28 | -1 to +0 | -32 to -26 |
| Mupen | 168 | 3 to 4 | 27 to 28 | -1 to +1 | -32 to -26 |

N64 no-playback sweep peaks were 79 to 91 Count across the three
lines and both orders. The two flanks measured 29 Count.

N64 after-silence sweep peaks were 76 to 91 Count across the three
lines and both orders. The two flanks measured 29 Count.

At requested phase −36, after-silence minus no-playback was
-9 to +12 Count over the matched line and direction pairs.

The earlier silent-AI ROM reproduced three empty-queue tails
on both cold boots. Their absolute cold values were 69 Count
at VI 114→116, 93 at 118→120, and 80 to 85 at 166→168.
The new fixture finds the slowdown at all three targeted line
transitions in both queue histories. Its projected phases
include the observer's MMIO latency. The responsible service
and its exact timing on the bus remain unmeasured.

Selected ares `61d2149d` and Mupen `6a72aebb` pass the
functional checks and miss the optional +40 Count phase contrast.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `6f9b77ca1b7f8394263745a2d072b357d9f045886b7577881f14a1eeda64e022` |
| N64 B | `6028442ef7ddf11c73ff876aae7412234734472decc06f2a68b0097f6cd6fb42` |
| ares | `529a2704baeb62239a827eafae0c22ee288876fb4e4c4dec9bf1a242ce270ba1` |
| Mupen | `fb293895b0fd3144273f4840d9fdbf1ea8d47456d1ff4c818881f70872d16dc4` |

The validation archive is indexed by the standalone ROM SHA-256.

### Buffered successor before predecessor DP

The startup decoder now scores two distinct successor CURRENT
samples (+8 and +48) while raw MI.DP is clear, then checks CMD_BUSY
when the predecessor raises raw DP. The original two cold captures
pass all three checks on every active trial. Old-DP STATUS is
`0C0` or `0E8`. GCLK, PIPE_BUSY, and signed Count brackets remain
measurements.

Two more cold boots use the relocated ROM
`1681457f19b5a937da03464db09a639e2479ebd194c59237cf4e6b4b7324f235`.
The DMEM/IMEM sources move to `066000`/`067000`, and old/new
lists to `067F80`/`067FC0`. All 12 active trials retain both
early CURRENT samples and report `0C0` at old raw DP.

The matched relocated no-successor ROM
`17df94ef3a73c991bd0c0375d61998a4223cfd51a8c5ab67daa6a98d975db446`
runs both DMA stages and the same producer schedule with the DPC
START and END writes replaced by NOPs. It reports `080` at all
12 active predecessor interrupts and a separate SP BREAK. Both
cold boots retain the payloads, frame guards, and no fresh DP
through the post-BREAK observation.

The exact-ROM stock ares receipt misses both early CURRENT
witnesses and CMD_BUSY in all six active arms. The scoped prefetch
receipt recovers both CURRENT samples in all six and sees
CMD_BUSY at old raw DP in one. The other five read `080`.

| Raw packet | SHA-256 |
| --- | --- |
| Relocated N64 A | `0be510eb0736567cc32fac60f93b7b956949f5ae98ed534b87b5f349f2bdd626` |
| Relocated N64 B | `0f42fab8cbac8515569bc150047e990c611a4f874b42294846b8e646d564eed2` |
| No successor N64 A | `48dcbc492a9a3c388df546f4b2ecfb7baaafe81610ae763f66a744f8acc131cd` |
| No successor N64 B | `5f321f998cd919278a91b69b6607a610b3e1f46f9238aabd45b5151d83ef7ef0` |

Both holdout ROMs, raw packets and the compact ares receipt are
archived under the relocated ROM SHA-256.

## Instruction-cache demand with silent AI

Two independent cold NTSC N64 boots passed the geometry, return
signatures, quiet-device, PCM guard, and descriptor drain checks.
Each boot used libdragon `e356bf3f56f7`, the Expansion Pak, and an
EverDrive-64 X7 volatile upload. The tested ROM SHA-256 is
`53e222ef0b0c91e6e85571e497a9f9ec21bbc13d9a987c9e4717ce07e888ffd2`.
The standard Accu64 and previous demand fixtures remain separate builds.
[Fixture and decoder](../cpu.md#branch-demand-with-silent-ai-dma)

Both arms use VI_CONTROL `13016`, H_START zero and AI_DACRATE
`05F0`. The enabled-empty queue and silent active queue use the
same caller and target slot. Each mode measures 96 cold/warm pairs
across four rotated, reciprocal sweeps. The guest observes an
earlier LEN decrement to schedule the active demand and separately
brackets the length reads around the timed window.

| Exact-ROM run | Empty cold Count | Active cold Count | Active cold brackets with 8-byte decrement | Cold Count in those brackets | Active cold minus matched empty cold |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 A | 25 to 93 | 25 to 52 | 29 | 25 to 52 | -68 to +27 |
| N64 B | 25 to 93 | 25 to 53 | 29 | 25 to 53 | -68 to +28 |
| ares | 27 to 28 | 27 to 28 | 27 | 27 to 28 | -1 to +1 |
| Mupen | 27 to 28 | 27 to 28 | 22 | 27 to 28 | -1 to +1 |

Warm demand measured 3 to 4 Count in every arm. The enabled-empty
N64 controls include isolated longer reads at 69, 80, 93
Count on boot A and 69, 85, 93 on boot B. Both active
sweeps also recorded a 33-Count demand without a bracketed decrement.
The raw results retain those samples separately.

| Boot | Visit | Requested phase | Active cold Count | Active minus empty cold | Observed LEN decrement aperture from demand start |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 A | 1 | -40 | 52 | +27 | -15 to +99 |
| N64 A | 4 | -16 | 37 | +8 | -13 to +84 |
| N64 B | 1 | -40 | 53 | +28 | -15 to +99 |
| N64 B | 4 | -16 | 38 | +9 | -14 to +84 |

These are the matched tails that pass the optional check. It asks
for one cold sample with an observed 8-byte decrement and a signed
excess of at least +8 Count in both absolute cold time and
cold-minus-warm penalty. Selected ares `61d2149d` and Mupen
`6a72aebb` passed the functional controls and missed this contrast.
The apertures describe AI_LEN visibility to the CPU. The underlying
bus-grant time remains open.

The earlier standalone ROM
`43bc5e979eca7ca2da529bb371a5366b0311f698745dec2aa768c9444398a06f`
measured two 35-Count active cold demands at requested phases -16
and -8, with an 8-byte decrement in both apertures. The reordered
fixture retains its own requested phases, absolute apertures, and
idle sample distribution.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `0944dcd101cb863cbac66424259aaf0981038a77fa860565bf289a93abb6e1a6` |
| N64 B | `b79223edb80d81ff3d434eafb55946e548af5a0f0f7a9f818eb891ad8f3d4a16` |
| ares | `bb6f8c4ae0fd9c43008b1af2f8a51b69afd6eb96be36914f1de6c6bb96c185ad` |
| Mupen | `684c68a0080fbd3a0262b65f386f2c580e95d8342f5fc5d220643a1c46419565` |
| Earlier N64 | `b86fd806e3f902e03f183b4b0e6f11c40103a162592defceb19bf95d4d6a2407` |

The validation archive is indexed by the tested AI demand ROM SHA-256.

## Instruction-cache demand during scanout

The standalone phase cartridge passed its geometry, beam, device-state
and return-signature controls on two independent NTSC N64 cold boots.
Both used the Expansion Pak, EverDrive-64 X7 and libdragon `e356bf3f56f7`.
The tested ROM SHA-256 is `510511eb7add8f046df3275c8abc8db2228ddb943ef0653857ad12a577678e62`.
The standard Accu64 image matches the earlier #39 qualification's
loadable segments apart from the revision label.
[Fixture and decoder](../cpu.md#branch-demand-during-ntsc-scanout)

The sweep retains width 320, height 240, RGBA16 AA0 when enabled,
V_SYNC 525, H_SYNC 3093, and the original physical surface and
instruction addresses. Each mode measures 256 cold/warm pairs across
slots 0 and 7, two selected beam lines, and delays of 64 to 2,710
Count after the first new-line read. N64 edge brackets span 26 to 29
Count. Warm times are 3 to 4 Count in every N64 mode.
Other devices had no DMA or command work. The ready packet retains
raw VI registers and parity, Count timestamps, and device snapshots.

| Boot | Format-off cold | Closed-window cold | Visible cold | Visible cold minus closed cold | Visible penalty minus closed penalty |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 A | 25 to 61 | 28 to 29 | 28 to 53 | -1 to +25 | -2 to +25 |
| N64 B | 25 to 62 | 28 to 29 | 28 to 53 | -1 to +24 | -2 to +25 |
| ares | 25 to 28 | 25 to 28 | 25 to 28 | -1 to +1 | -2 to +2 |
| Mupen | 27 to 28 | 27 to 28 | 27 to 28 | -1 to +1 | -2 to +2 |

All values are CP0 Count. Visible cold-minus-warm on the N64 was
+24 to +50. Visible exceeded the closed-window maximum in
37/256 and 33/256 cold pairs on the two boots.
Format-off had isolated longer reads (3/256 at 39 to 61
and 5/256 at 39 to 62 above 29 Count). That arm has no
beam anchor. The visible contrast uses the enabled closed aperture
at the same requested beam and delay as its comparison.

| VI_CURRENT | Slot | Peak visible excess, boot A | Peak visible excess, boot B | Nominal delays with both contrasts at least +8 on both boots |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 0 | +25 | +22 | 5 |
| 100 | 7 | +20 | +24 | 4 |
| 320 | 0 | +23 | +20 | 5 |
| 320 | 7 | +19 | +22 | 5 |

The two pinned engines ran the identical phase ROM. Both decoded
every pair and missed the large visible excess. The +8 Count
coarse tail check passed every hardware line and slot. The phase
grid and time brackets remain measurements of the observer schedule.
They leave individual VI grant times open.

The earlier reference ROM
`358b5a74d630f9a710c3cbd78163132370fb7d571f89f5820d804f10ba45ba38`
measured 13 of 64 visible cold demands at 38 to 47 Count. Its two
quiet modes measured 25 to 26 Count. The new beam-anchored sweep
has a 28 to 29 Count closed-aperture baseline. The archive retains
both schedules and the original native receipts.

| Evidence | SHA-256 |
| --- | --- |
| N64 A raw packet | `41cf673a2c17d820199d633a8a23967537b992aae68924e7f7288af169c8e521` |
| N64 B raw packet | `5d8fe63cc608e3d40fdf01fc3ca22777651e7241cffd4c9908f3231fb8e508f9` |
| ares raw packet | `d1107e8fe9fd41ebd8a65e1d1f5cda1b1a71063734f45a1dd30b9b325d591365` |
| Mupen raw packet | `bd12171a783c1d59585e40fb5b1faf0fe8de8232676b4702307cef8e058b75db` |
| Earlier standalone N64 packet | `6db931d47d6fe2c70dd0a24d02fe975d896011c3c9f6610ec12aa7667d45e23e` |

The validation archive is indexed by the tested phase ROM SHA-256.

## Instruction-cache branch demand

ID 39 returned the slot-specific signatures for all 128 cold/warm
pairs across two independent NTSC N64 cold boots and targeted
`RUN 39` commands. Both used the Expansion Pak, EverDrive-64 X7,
four neutral controllers and libdragon `e356bf3f56f7`. The tested
ROM SHA-256 is `8f307f165b3d7b0c2799f72181841602e3871b468f2f24191132fdca8aaf72a1`.
[Fixture and raw records](../cpu.md#instruction-cache-demand-fetch)

All samples branch from Count code at `80084660` to the fixed
physical line `0037FE60`. SP was halted. DPC status remained
`80` with START/END/CURRENT `270000/271770/271770`.
AI was disabled with zero length and no FIFO activity. PI and SI
were idle, and VI_CONTROL was zero. The raw AI_STATUS words
varied outside the scored activity bits.

| Entry byte offset | Warm Count | Cold Count | Paired cold minus warm |
| ---: | ---: | ---: | ---: |
| 0 | +3 to +4 | +25 to +26 | +22 to +23 |
| 4 | +3 to +4 | +25 to +26 | +21 to +22 |
| 8 | +3 to +4 | +25 to +26 | +22 |
| 12 | +3 to +4 | +25 to +26 | +22 |
| 16 | +3 to +4 | +25 to +26 | +22 to +23 |
| 20 | +3 to +4 | +25 to +26 | +22 |
| 24 | +3 to +4 | +25 to +26 | +21 to +23 |
| 28 | +3 to +4 | +25 to +26 | +22 |

The first integrated calibration saw +21 to +23 over the same
eight slots. Warm and cold Count reads independently round
to adjacent ticks, so the gate uses the observed paired spread.
The separate libdragon reference ROM
`7f6dbee1e868bcca7bbcde6a8ccd98de0d75dc72dcf0ac6ef8991b7960da4557`
measured +22 across the line with one +23 at offset 0. On that
exact reference ROM, selected ares `61d2149d` measured +21 to +22
at offset 0 and +23 to +25 elsewhere. Mupen `6a72aebb` measured +24
to +25 for all slots. These comparisons characterize the tested
quiet-bus demand schedule. The sequential refill cases remain
independent.

Both targeted #1140 reruns passed. Existing fixed snapshots now
tighten the lower bound when they show unfinished fetch or raw DP
clear, with the same timing limits. The second cold batch still
flagged #1140's coarse upper fetch bracket at 1,769 Count. Its
fixed sample had already shown CURRENT at END and raw MI.DP set
by 1,514 Count. The only earlier startup outcome difference was at #1140.
The host suite ran 78 tests with three skips. All eight diagnostic
build combinations linked within their previous RAM budget.

| Evidence | SHA-256 |
| --- | --- |
| First final cold boot and targeted USB | `db6778a214e404a5efb93ed741a7a09c8001aa8b7503433355e5fe215dcb4001` |
| Second final cold boot and targeted USB | `ac2e66387d763cc5d91084ba276d3f9e2f0d77e9155d538f7e37fb94448d5383` |
| Standalone N64 packet | `4c30763f7c6800371ddf9cd97a38ba9020d8cdb52c8eabd0328fab07ec341e8c` |

The validation archive is indexed by the tested ROM SHA-256.

## Paired FR modes for COP1 packing

ID 699 matched on two independent NTSC N64 cold boots and
their USB reruns. The scored ROM SHA-256 is
`b02282cbe8975150e391391b5c95cbdccc30e82ef69fc0953c224e6147994f81`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The two batches
and two targeted runs produced 320 distinct measurements.
[Fixture](../cpu.md#paired-fr-modes-for-cop1-packing)

| Hot packing contrast, CP0 Count over 64 rows | FR=0 | FR=1 |
| --- | ---: | ---: |
| Adjacent LWC1 to MUL.S minus one NOP | +31 to +33 | +31 to +33 |
| Adjacent MUL.S to TRUNC.W.S minus one NOP, both multipliers | +31 to +33 | +31 to +33 |
| Adjacent TRUNC.W.S to MFC1 minus one NOP, both inputs | +31 to +33 | +31 to +33 |
| Finite minus power-of-two multiplier, at both gaps | +95 to +97 | +95 to +97 |
| Finite minus zero conversion input, at both gaps | −1 to +1 | −1 to +1 |

Every FR=1 minus FR=0 pair was within −1 to +1 Count.
The guest scores each dependency at +28 through +36, the
multiplier at +90 through +102 and both the conversion
and paired mode contrasts at −4 through +4 Count. All
packed words, inputs, guards, donor words, product and
FCSR readbacks passed in both modes. Status read
`241014E1` on entry and after restoration, with
`201014E0` and `241014E0` during the two measured modes.
FCSR restored to `01000E00` and all ten full-width FPR
snapshots matched bit for bit.

The original #797 control still matched in both batches
and in both separate USB runs. Its linked instruction slots
and NOP positions were verified against the preceding
qualification ELF with only the even-register substitutions.
Both 809-row batches reproduced every earlier outcome.
The SP I/O snapshot now stores the published Count offsets
directly to fit the fixed layout. #1034 still emitted all
780 records and passed in both batches. All eight build
configurations built and the host suite ran 75 tests with
three skips. Qualification used raw USB.

The first two calibration boots with odd FPR operands
returned no USB packet. An instrumented boot completed
the preceding tests and last reported entry into #699.
The even-register calibration passed before the timing gates
were enabled. Its ROM SHA-256 was
`6158843ec4d5edde102c3e0731eae818381fd78b6b263069516b935873cb4eac`.
The motivator was the passive ares trace of 350 FR=0 matrix
conversion entries and a byte-identical game replay with both
tested timing variants. The comparison uses a separate ROM
and provides context for the standalone silicon measurements.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `4fe7902ac305b11a0eb8af6502eeca141bccdf3c4666d06d4f7082fd95673d5a` |
| Cold boot B and USB selections | `6bb2e3e8faa9a1e472af4d5b95a1403628df7be2012b19e121177b814f119513` |
| Even-register calibration wire | `7cb02cce9e549f91b7da34b2e2193289185510b67de4dd4291cf77e1c38124ff` |
| Title FR trace receipt | `fc8ff39a144f21c4c69d901fe84108ab7fe0205ba7c15b9932179122d8d00e48` |
| Title timing replay receipt | `9c9f24ae87fc49a915c6fedfc65251bf2f6ae4aa88ed1401a5301c3a056b9449` |

The exact ROM, original captures and verified signed
measurements are archived by ROM SHA-256 under
`Accu64Validation/runs`.

## VR4300 floating-point conversion exceptions

The 710-row ROM built with the pinned SDK had SHA-256
`bee56c5a4be9f93fbb7221f1141de3a5863e4cf25b6c99db6ed2932e9c7fdb24`.
An NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral
controllers matched #16–18 on a cold boot and in individual USB
reruns. The boot batch recorded 275 exact matches, 265 observations,
145 timings in range, one expected BREAK, the known #139 EverDrive
difference and 23 planned skips. USB #24 measured 130 Count and #524
detected all four controllers. The summary, results and #24 detail
optical packets matched USB generations 1, 1 and 2. The captured
ROM carries the build label `eda8c55`. The landed ELF's loadable
segments match apart from that label.

The finite out-of-range inputs and all nonfinite operands trapped
at `TRUNC.W.S` with CP0 ExcCode 15 and FCSR Unimplemented
Operation set. The destination sentinel survived every trap. In
#18, masked conversion of 37.625 returned 37 with FCSR `00001004`.
Enabling Inexact trapped with FCSR `00001080`.

The selected ares and Mupen64Plus pure-interpreter builds completed
the same ROM's batch and matched #16–17. Ares matched #18.
Mupen64Plus returned `0x720`, with an FCSR mismatch when masked
and trap, FCSR and destination mismatches when enabled.

The integration control ROM `dad05bfddaf4d56df8d119a58ae4588d2a5ac0d6901d17474a141611dee8ab5e`
recorded one #1137 immediate read at `270028/1A8`, with END at
`270310` and raw MI.DP clear. That read came before the calibrated
`270078/1E8` pair. The landing ROM retains the immediate read and
resamples once if it sees that early pair. On the landing boot
and targeted rerun, all 12 trials already observed `270078/1E8`
on their immediate reads. Ares and Mupen64Plus retained their
#1137 mismatch codes, `0x8080` and `0x8088`, on both ROMs.

The ROM, USB capture, optical captures and emulator reports are
stored by ROM SHA-256 on the validation drive.
[Fixture](../cpu.md#cop1-conversion-exceptions) · [Result format](../results.md#text)

## VR4300 BadVAddr startup and retention

ROM SHA-256
`1cf7bdb92867b523049be63b6189d4df32bf22b42f3b23c70b789453b5c9b42e`,
source `d7396cf`, passed two independent cold NTSC N64
boots via an EverDrive-64 X7 volatile USB upload and the
libdragon loader. Both used an Expansion Pak and four
neutral controllers. Each 701-row batch and its #15
rerun recorded 266 exact matches, 265 observations, 145
timings in range, one expected BREAK, the known X7 #139
difference and 23 planned skips. OBS was unavailable.
[Fixture](../cpu.md#badvaddr-startup-and-retention)

The linked `MFC0 BadVAddr` at `80046174` is the fifth
instruction at application ELF entry, immediately after
saving the first Count. It precedes the BSS scan and
libdragon runtime. The physical captures each recorded
loader RA `807FFAAC`, DMEM metadata `00010000`, SDK
reset flag zero and inherited VI_CONTROL `00013002`.
The cold native runs used the locked NTSC PIF image and
libdragon ELF loader. They recorded the same RA,
metadata and reset flag with VI_CONTROL `00000000`.

| Boot path and CPU mode | ELF entry #140 | Main #170 | Ordinary BREAK #1 | Retention #15 |
| --- | --- | --- | --- | --- |
| N64 X7, both cold boots | `FFFFFFFF` | `FFFFFFFF` | `FFFFFFFF` | Match |
| ares v20, selected cold PIF | `00000000` | `00000000` | `00000000` | Missing Watch |
| ares v20, Watch trial | `00000000` | `00000000` | `00000000` | Match |
| Mupen64Plus v27, selected cold PIF | `FFFFFFFF` | `FFFFFFFF` | `FFFFFFFF` | Missing Watch |
| Mupen64Plus v27, Watch trial | `FFFFFFFF` | `FFFFFFFF` | `FFFFFFFF` | Match |

All #1 captures reported Cause `00000024` and EPC
`800142B0`. The startup difference was already present
at ELF handoff. The observations leave pre-IPL3
BadVAddr open.

In #15 the misaligned LW delivered AdEL at `80046140`
and wrote BadVAddr `A0123457`. BREAK at `8004614C`
and Watch at `80046158` retained that value during the
trap and after recovery. The watched word stayed
`E0082A67` and its guard stayed `4D217ACD` on both
cold boots and their targeted reruns. The reruns entered
#15 with the previous seed still in BadVAddr.
The Watch-enabled engines reproduced both retention
checks. The selected engines seeded and retained through
BREAK, then wrote the replacement word because they
delivered no Watch. Their only failure bit was `0x08`.

Native captures used lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The ares packet host changes extended export collection.
The selected run linked the sealed machine objects and
the trial substituted the CPU object from the rebuilt
`69bb90aa…` Watch executable. Mupen used the selected
components or the verified Watch core with its opt-in enabled.
The earlier `e3b45c68…` receipt established the #1 difference
at EPC `80013D34`. The new ELF-entry observer locates the
difference earlier within the loaded guest.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 cold boot A USB | `13204db30a6a54049b65c59a55cb082727db7fc406758fd98781bd2d6c8ec002` |
| N64 cold boot B USB | `3a7d37030eb54891d85d99ea499b29aeaa4bbb037e7a031b7b35db57136fdd6c` |
| Selected ares trace | `ff034ca7b26e942fdec1e20a2cef49dcd7b4cb2391e4700fa7e0af14952c09d4` |
| Watch-enabled ares trace | `99fddf826b960d77087d6a9d69699ad500f5a694418df08158ec9712fcea051a` |
| Selected Mupen trace | `9dec2425b63136a07ab4f096cbafc45bf0ba468663f44f5c45bd8bdd4870aee3` |
| Watch-enabled Mupen trace | `dbd841f3684ff7cd9a7a090659e6d6621dcab271b82b3e646c0c94e36cf41d34` |

The exact ROM, USB packets, raw native exports and verifier
are archived under the ROM SHA-256.

## VR4300 WatchLo exceptions and RSP bypass

ROM SHA-256 `e3b45c684001fe7babfb650943843fd8fe8f67fdb1cc5609ac95c78f0f256031`,
source `1df54a9`, passed all eight WatchLo arms at startup and
on targeted reruns on two independent cold NTSC N64 boots
with Expansion Pak, EverDrive-64 X7 and four neutral
controllers. Each 697-row report recorded 264 exact matches,
145 timings in range, 263 observations, one expected BREAK,
the known X7 #139 difference and 23 planned skips. The wire
packets and the linked watched instructions were verified.
OBS was unavailable, so qualification used raw USB.
[Fixture](../cpu.md#watchlo-physical-address-exceptions)

| IDs | WatchLo | N64 Cause / EPC | Side effect |
| --- | --- | --- | --- |
| 3–4, cached and uncached read | `00081542` | `0000005C / 8004A710` | The preceding store committed `2397B149`. The watched load stopped at LW. |
| 5–6, cached and uncached store | `00081541` | `0000005C / 8004A738` | The preceding load returned `4D6729BA`. The store left the cached and backing words unchanged. |
| 7, direct SP store | `04040011` | `0000005C / 8004A738` | HALT stayed set, SIG7 stayed clear, PC stayed `F00`. |
| 8, delay-slot SP store | `04040011` | `8000005C / 8004A758` | BD set and EPC named the branch. HALT and PC stayed at their entry values. |
| 9, SP store under EXL | `04040011` | `0000005C / 8004A7C0` | The protected store released HALT and set SIG7. Watch arrived at the first instruction after clearing EXL. |
| 14, RSP self-HALT | `04040011` | Zero CPU traps | The internal MTC0 halted the RSP at PC `F20` with marker `7BD1` and MI.SP clear. |

In #9, SP_STATUS changed from `00000001` to `00004000`
while CPU EXL was still set. Cause bit 22 stayed clear in that
sample and on exception delivery. The instruction at the
reported EPC would have advanced the progress witness from
2 to 3. Hardware retained 2. After CPU WatchLo disarm, the
RSP completed its private work and halted at `00004001`
with marker `7BD1`.

The first calibration placed the RSP fallback branch
immediately after its HALT write. Its following #14 missed
the marker and stayed at PC `F20` with HALT clear on silicon. Moving the fallback past four NOPs
separated it from HALT. The corrected #14 passed on both
silicon and the two pinned emulators.

Both selected ares v20 and Mupen64Plus v27 read WatchLo
back correctly and delivered zero Watch traps in IDs 3–9.
Their watched RDRAM stores updated the word, and the direct
and delay-slot SP stores released HALT and set SIG7. In #9
they reached phase 3 after clearing EXL. Their BREAK recovery
control and #14 passed. The ares capture extended only the
host export limit and used the selected machine objects.
The independent source diagnostic `bae2012d…` provides
precedent for the SP behavior. Its physical packet SHA-256
was `9834dee8019c2d7bb1d789cd21f3739f84d5c444863f7437a66204a076c4afa2`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration USB | `64962f7bef1c747f6a8abc0fa53a433fadc50122b54ed915c7901a899d80497b` |
| Qualified boot A USB | `ef1ae5d6e600b4b67ec33d9c3ad6437187d9d90bc6dea634e111508b323608e9` |
| Qualified boot B USB | `7d0f6c3f4ff8767a81bed2a7ae76f058ee83e60b0fb924d2bb65e3fa254bd35c` |
| Pinned ares v20 Watch trace | `88c8156a0e9954431f1f7269bb21d343af18c470a344d04b46b9d13ae253d104` |
| Pinned Mupen v27 Watch trace | `892b61c10127a5c9e2483cf652ef9f35c0758967dd1982c964545cc818b271c0` |

The ROM, console captures, linked instruction checks and
exact-component native receipts are archived under the
qualified ROM SHA-256.

## Clean refills across 2 KiB RDRAM pages

ROM SHA-256 `acdc7ed897f98b27ad71e03f667e837fab5fdbb013fabf385e8ee82fe354a5f6`,
source `07ceba6`, ran on three NTSC N64 cold boots with
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
IDs 798 and 799 matched in all three 689-row batches and all
targeted reruns. All 1,536 scored samples passed the data and
idle checks. The earlier calibration used the same paired
controls with timing scoring disabled.
The boots were qualified over raw USB. OBS was unavailable
for a fresh optical capture.
[Fixture](../cpu.md#clean-refills-across-2-kib-rdram-pages)

Boots A and C each recorded 256 exact matches, 145 timings in
range, 263 observations, one expected fault, the known X7 #139
difference and 23 planned skips. Boot B reported a response
difference in port-2 INFO case #536, bitmap `0x02`. The
targeted #536 run on boot C recorded 42,844 Count in range.
All three refill packets are retained.

Each sample reads 64 lines. All entries below are signed CP0
Count ranges. The four layout columns subtract that layout's
hot arm. The final column subtracts the sequential crossing
excess from interleaving the exact same addresses.

| Mode | Load | Within page A | Within page B | One crossing | Interleaved | Interleaved minus crossing |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Refresh enabled | LW | +1,059 to +1,196 | +1,059 to +1,091 | +1,063 to +1,103 | +1,295 to +1,330 | +193 to +267 |
| Refresh enabled | LWC1 | +1,059 to +1,184 | +1,059 to +1,089 | +1,063 to +1,100 | +1,295 to +1,336 | +196 to +269 |
| Quiet | LW | +1,069 to +1,108 | +1,059 to +1,080 | +1,063 to +1,084 | +1,295 to +1,327 | +224 to +244 |
| Quiet | LWC1 | +1,069 to +1,109 | +1,059 to +1,168 | +1,063 to +1,083 | +1,295 to +1,308 | +225 to +233 |

The single-crossing contrasts are smaller than the sample spread.
The measurement depends on which within-page control is used.
The raw record keeps both signed differences.

| Mode | Load | Crossing minus page A | Crossing minus page B |
| --- | --- | ---: | ---: |
| Refresh enabled | LW | −106 to +18 (median +3) | −3 to +18 (median +4) |
| Refresh enabled | LWC1 | −96 to +29 (median +4) | −2 to +17 (median +4) |
| Quiet | LW | −26 to +14 (median −6) | −16 to +25 (median +4) |
| Quiet | LWC1 | −26 to +14 (median −6) | −105 to +24 (median +4) |

The scored medians cover the four cold-minus-hot costs and
the added interleaving cost. The crossing contrasts with the
two within-page controls remain signed observations.

| Pinned engine | Load | #798 within page A | #798 interleaved minus crossing |
| --- | --- | ---: | ---: |
| Mupen64Plus v27 | LW | +1,503 to +1,534 | −1 to +2 |
| Mupen64Plus v27 | LWC1 | +1,503 to +1,531 | −2 to +2 |
| ares v20 | LW | +1,503 to +1,534 | −2 to +1 |
| ares v20 | LWC1 | +1,503 to +1,531 | −1 to +1 |

Both pinned engines completed #798 with correct data and scored
`0x0027CF00` on Mupen and `0x0027CF00` on ares. Mupen reported
`SETUP RI_EDGE_TIMEOUT` in #799 with zero samples
(9,377 Count against a 9,375-Count RI edge limit).
The 79 legacy quiet-window cases likewise report
the RI edge timeout witness in this exact native boot.
Ares rejected #799 at setup with AI busy bit 3 in the shared
device guard and zero samples. Its #798 run completed with
the harmless zero-byte AI BUSY latch filtered by the normal
probe. The ares host export extended the collection bound
with the selected machine objects.

| Source | Raw SHA-256 |
| --- | --- |
| N64 calibration USB | `523842e04118d28e87d6b7c2dc54803c749d225d1f4fab7ffbf5334f4a4fa9e5` |
| N64 scored boot A USB | `dc4b1fe36a5bed34be1b91a68bf774ce13339c2e0b530ae8888096df0f58c684` |
| N64 scored boot B USB | `04b845ddad345f3ca89d4c633cae9ddbe90d0f7ab3399cb4216c0e1769fc0ce3` |
| N64 scored boot C USB | `c992d4b511c582c5705dae0e9814909da8c6e33baeeb4f4e848edc759725aa77` |
| Pinned Mupen v27 refresh-enabled trace | `dc4c0bc1613e517b24cefe473d5a4b94eac3d04ac15b0eea1840c339160d375a` |
| Pinned Mupen v27 quiet setup trace | `b6d383329c920e4433bd4721a8a3c65a152bd56e36a6d62d819f43304fcaa9dd` |
| Pinned ares v20 refresh-enabled trace | `7e0f0f97bf286f22e6aefb363126f3796f5c9312f92055141f65c3a4de7c74f7` |
| Pinned ares v20 quiet setup trace | `4f910a5eabd6a744c9f8cf8ec206df9e18c8392e1498519d7519c74ac178ebaf` |

The exact ROMs, raw captures, signed per-visit ranges and native
median deviations are archived by the scored ROM SHA-256.


### Sustained four-word clean refills

ID 1505 ROM
`ec1d0910ee05d43de2dd820ed554111f4ce7c3a33a65a964b432858b173d78e3`
ran on direct SummerCart64 NTSC with Expansion Pak and four neutral
ports. The timed body was copied to cached `801A6C00`. Its four
LW offsets are `44`, `60`, `7C` and `98` in either template.
Both consumer templates read the same words in each layout. The 65,536-line cold stream starts at physical
`500000`. The resident arm repeats 256 warmed lines for the same
loop length. The full loop timing includes dependent arithmetic.

| Observation | CPU Count |
| --- | ---: |
| 65,536 lines, resident, immediate | 1,474,561 |
| 65,536 lines, resident, spaced | 1,343,489 |
| 65,536 lines, cold minus resident, immediate | 1,094,425…1,094,457 |
| 65,536 lines, cold minus resident, spaced | 1,127,939…1,127,980 |
| 65,536 lines, immediate minus spaced refill excess | −33,550…−33,483 |
| 256 lines, off minus on refill excess, immediate | −63…−46 |
| 256 lines, off minus on refill excess, spaced | −70…−36 |
| 64 adjacent lines, paused interleaved minus ordered, immediate | 232…234 |
| 64 adjacent lines, paused interleaved minus ordered, spaced | 186…187 |
| 64 nonadjacent lines, paused interleaved minus ordered, immediate | 232…236 |
| 64 nonadjacent lines, paused interleaved minus ordered, spaced | 184…189 |

The 256-line and 64-line cases capture the refresh pause separately.
Each hardware pause stays within 1,455–10,141 Count and is followed by
at least 45 ms of recovery. The paused adjacent and nonadjacent
interleaves retain an added refill cost with either consumer schedule.
The distinct cold-minus-resident difference for page order is
scored with refresh paused. The enabled cases score the ordered
and interleaved costs independently and export their signed
difference. A calibration boot of the first scored version measured
261 Count with refresh enabled against its provisional 260 limit.
The two contributing refill intervals passed their bands. This
comparison used independently sampled refresh phase. The archive
retains the failing capture and raw phases.

Both pinned emulators ran the same scored ROM through the standard
controller menu. They passed all 88 functional arms and report
timing bits `0x3C0`. The resident periods match physical hardware
exactly. With the immediate consumer, Ares reports 1,507,328 Count
of cold-minus-resident excess and Mupen reports 1,540,096. The
spaced consumer gives 1,540,096 in both. The signed immediate-minus-
spaced refill interaction is −32,768 in Ares and zero in Mupen.
Both report zero refresh and page-order contrasts. The measured
durations and exact component identities are in the native receipts
under lock `a49d2fc7bd84`.

Four independent cold starts and two clean targeted reruns pass all
88 arms. Each of the four full cold suites matches all 1,046 shared
outcomes on unchanged main `ce19f50`. The original #798 and #799
instruction bodies have identical machine code. A fresh seed-9
shuffle also scores #1505 successfully before the LoadTile tests.

The two ALL runs and three documented warm shuffles reproduce the
same existing outcomes on main and the candidate. #1412 fails with
bit `0x4` on the first warm ALL, followed by busy-device failures
and skips. The affected runs report DPC `0C0` and #1505 rejects
the setup with bit `0x1`, with zero timed arms. In the fresh seed-9
shuffle #1413 encounters the matching legal-back failure. A
separate targeted #1413 launch on unchanged main reproduces bit
`0x4`. Those failures and skips remain in the transcripts.

The ROMs, ELFs, raw and decoded packets, source, build pins and console
transcripts are in
`Accu64Validation/runs/ec1d0910ee05d43de2dd820ed554111f4ce7c3a33a65a964b432858b173d78e3/`.
[Fixture and decoder](../cpu.md#sustained-four-word-clean-refills)


## COP1 packing single-edge holdouts

ROM SHA-256 `82e7e2176e69d8a54ee1222434bec8eb76ed2dc57b638bdf6296cfb55fb733b3`,
source `02d74d9`, passed two NTSC N64 cold boots with
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
Each 687-row batch recorded 254 exact matches, 145 timings
in range, 263 observations, one expected fault, the known
EverDrive #139 difference and 23 planned skips. IDs 796 and
797 matched in both batches. ID 797 also matched in both
targeted reruns.
Both boots were qualified over raw USB. OBS was unavailable
for a fresh optical capture.
[Fixture](../cpu.md#single-edge-packing-holdouts)

All 768 scored trials passed the individual output, input,
guard and alias writeback checks. The packed-word hash was
`985944E5` except in the ordinary finite conversion arm, which
produced `886D44E5`. The expected multiply words were checked
separately. The linked loop verifier confirmed 60 slots
with identical non-NOP encodings across all distances for
each edge. Every sample packs 64 rows.

| Hot edge, Count | N64 adjacent minus six | N64 one minus six | Mupen v27 adjacent minus six | ares v20 adjacent minus six |
| --- | ---: | ---: | ---: | ---: |
| LWC1 to MUL.S | +31 to +33 | −1 to +1 | −1 to 0 | +31 to +32 |
| Power-of-two MUL.S to TRUNC.W.S | +31 to +33 | −1 to +1 | 0 | 0 |
| Finite MUL.S to TRUNC.W.S | +31 to +33 | −1 to +1 | 0 | 0 |
| Zero TRUNC.W.S to MFC1 | +31 to +33 | −1 to +1 | 0 to +1 | 0 to +1 |
| 37.625 TRUNC.W.S to MFC1 | +31 to +33 | −1 to +1 | 0 to +1 | 0 |

The hot operand comparisons use the same instruction words at
each distance. The multiplier pair retains the same fixed-point
output. The conversion pair checks integer results of 0 and 37.

| Intervening instructions | Finite minus power-of-two MUL.S, Count | 37.625 minus zero TRUNC.W.S, Count |
| ---: | ---: | ---: |
| 0 | +95 to +97 | −1 to +1 |
| 1 | +95 to +97 | −1 to +1 |
| 6 | +95 to +97 | −1 to +1 |

With only the first input load missing and output lines hot,
the adjacent-minus-six contrast was −36 to +39 Count,
with a median of −1 Count. The one-minus-six contrast was
−29 to +47 Count. The signed clean-minus-hot,
dirty-minus-clean, input-miss and operand contrasts for the
other arms remain in the raw records. Refresh-sensitive
cache contrasts are observations. The score covers the five
hot dependency cases and both hot operand comparisons.

Pinned Mupen64Plus v27 and ares v20 scored `0x00003F00` and
`0x00003E00` on the same ROM, with the data checks passing.
The ares host export used the selected machine objects with a
longer packet collection limit. The archive retains signed
native median deviations from hardware for every arm. Both
pinned builds kept their #796 score. The ares #700–796 rows
matched its previous export. On Mupen, 48 earlier refresh
timeouts changed by at most six Count and kept the same result
classification.

The final calibration used the same loops and ordinary finite
operand with timing scoring disabled. Two earlier calibration
ROMs used a subunit input. The first exposed overlap of I-cache
indices between the cache preparation and the timed conversion
body. Warming I-cache after preparation removed that artifact.

| Source | Raw SHA-256 |
| --- | --- |
| N64 initial calibration USB | `350147eb57025d575443f8aad168095444f78b8402ba59ee3d3a37cf5028241e` |
| N64 warmup-order control USB | `5ee97b353491f28fe3bca8604a362e7b1a1ef111ee0fd71f282176ed74bf471a` |
| N64 final calibration USB | `19a710e5fddf95a5757c819695bec1754078c9afc617981a905d595982220d7a` |
| N64 scored boot A USB | `55b580720d56318f1e8917f1a7882f51f863e673f4068fea6c837bc009794cad` |
| N64 scored boot B USB | `05f89575660d3ebeaee7ac0944e37c1bad36be281dd59847a94e97d3b947998e` |
| Pinned Mupen64Plus v27 trace | `65f5c44d4e76d6f22127c23de7933ca50feebe18c1d167b99e7fdf8a7cd284aa` |
| Pinned ares v20 trace | `c6508f238117f63554a68c787f01a4a8bd21f58d638a692801ebd55354a2eb1e` |

The exact ROMs, batch and targeted USB packets, signed comparisons,
native build pins and linked instructions are archived by the
scored ROM SHA-256.

## Mixed COP1 matrix packing

ROM SHA-256 `85112215e2b80b738f66e67d3ea52246ea16f7db51e05630bb6d0e7f074a41fd`,
source `829f6c3`, passed two NTSC N64 cold boots with
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
Each 686-row batch had 253 exact matches, 145 timings in
range, 263 observations, one expected fault, the known
EverDrive #139 difference and 23 planned skips. ID 796
matched in both batches and both targeted reruns.
Both boots were qualified over raw USB. OBS was unavailable
for a fresh optical capture.
[Fixture](../cpu.md#mixed-cop1-matrix-packing)

All 192 trials on the scored ROM produced the same packed
output fingerprint `C32E4D25` and passed the input, guard,
donor writeback, FCSR and idle-device checks. One preceding
cold calibration boot and targeted rerun used the same
assembly with timing scoring disabled. Each sample packs 64
rows. RDRAM refresh stays enabled.

| Contrast, Count | N64 | Mupen64Plus v27 | ares v20 |
| --- | ---: | ---: | ---: |
| Tight minus spaced, hot | +351 to +353 | 0 to +1 | 0 |
| Tight minus spaced, clean alias | +173 to +274 | −1 to +1 | −1 to +1 |
| Tight minus spaced, dirty alias | +180 to +291 | 0 | 0 |
| Clean alias minus hot, tight | +2,729 to +2,801 | +3,007 to +3,008 | +2,975 to +2,976 |
| Clean alias minus hot, spaced | +2,848 to +2,909 | +3,007 to +3,008 | +2,975 to +2,976 |
| Dirty minus clean alias, tight | +371 to +433 | +380 to +381 | +220 to +221 |
| Dirty minus clean alias, spaced | +333 to +436 | +380 to +381 | +220 to +221 |

The N64 hot anchors were 2,178–2,179 Count tight and
1,826–1,827 spaced. The linked instruction words confirm that
the schedules differ only in the order of the four COP1
instruction types. The alias contrasts include both input
refills and output write allocation.

The exact-ROM pinned comparisons passed all data checks and
returned `0x00018F00` for Mupen64Plus v27 and `0x0001EF00` for
ares v20. Both missed the three schedule contrasts. The ares
host export extended the packet collection limit with the
selected machine objects. The archive contains the individual
samples, reciprocal pairs and signed native median deviations
from the N64. The game measurements motivated the workload.
The timing bands came from the standalone console runs.

| Source | Raw SHA-256 |
| --- | --- |
| N64 calibration USB | `af671bbf657747a95914117b5b077452be43d52da31e17ca0f26bfbd2802dfab` |
| N64 scored boot A USB | `fc07dad9272f52e1e5f7fb068506a6cb61c3c4bb01060f5276449111b52d01f3` |
| N64 scored boot B USB | `6d598e063b2cadfa2dc84acb198ff6da6dc8103c81c999a0b47c06421890f0fc` |
| Pinned Mupen64Plus v27 trace | `c51df0cccd691450c7e9a98aca1fb7e99e3853ccbc236cb71ee267b02d320098` |
| Pinned ares v20 trace | `4b113cecb30ee9da7f11b7623bda9707dc026cf6d2e66f55a20c3603fe0ed97d` |

The exact ROMs, USB captures, native component pins, disassembly
and original timing receipts are archived by the scored ROM SHA-256.

### CPD1 dirty victims in packing prefixes

Two independent NTSC direct SummerCart64 boots of #796/1 and /2
and a reordered warm dispatch pass 720 visits each. Every dispatch
has 240 cache trios with a common DPC-relative phase and overlapping
RI BANK opening intervals. The copied tight and spaced bodies start
at `0x801ea2b0`. Input and output targets start at `0x801bc400`
and `0x801bc800`, with matching donors 8 KiB higher. The worker
retains four pre- and post-window D-cache tags, checks the original
operands and packed words, and verifies donor publication and the
untouched trailing rows.

At the early gate, the paired dirty-minus-clean span is +3, +15,
+39 and +87 CPU clocks for 1, 2, 4 and 8 rows. Both schedules
give exactly those values at all six phases on every qualified
dispatch. The +12-clock increment covers the extra input and
output misses together. The later gate retains the +3 and +15
short cuts, then spreads the 4-row contrast to +15…52 clocks
tight and +20…73 spaced across the two cold boots. The 64-row
cold contrasts are +726…823 clocks early and +748…833 late across
the two schedules. The packet retains the bank state after the close as an endpoint
witness. Individual refresh events remain unobserved.

The cold and warm #796 Default rows preserve all 48 legacy CPK1
visits and the hot 4,357 and 3,653 CPU-clock anchors. The new
72-visit compact subset also passes on its own. Complete warm
Default dispatch takes 167.680 ms before the holdouts and
145.593 ms after. The #699, #797 and #764 controls pass.

The pinned Mupen interpreter `6e875f36` completes both scoped ROMs
with zero fixture flags and exact hot timings. At eight early-gate
rows its dirty-minus-clean span is 102–103 clocks tight and
106–107 spaced. Its tight clean spans match hardware, while its
tight dirty spans take 15–16 extra clocks. Its spaced clean spans
are 24 clocks early and its spaced dirty spans are 4–5 clocks early.
These signed errors precede the later refresh aperture.

The ROMs and raw packets are retained in
`Accu64Validation/runs/cop1-pack-dirty-contrast-7a348e969b5e/`.
Addressed request SHA-256
`7a348e969b5e1d58c80bc1c3a2f15481ba299aa8e5a6fb9831ff3a402d9d3895`.
[Fixture and decoder](../cpu.md#refresh-gated-packing-prefixes)

### CPS1 independent COP1 victims

Two independent NTSC Expansion Pak direct SummerCart64 boots and
a warm reverse replay pass 384 visits and 96 matched quartets each.
Every quartet shares the DPC-relative opening residue and overlaps
the RI BANK opening bracket at the 192-Count gate. The bodies open
at `0x801ea2b0` with the original two planes and donor aliases.
The one-row pre-store cut retains the output tag and backing
sentinels and checks the converted operands before examining the
output donor with an explicit flush.

| Cut | Input dirty | Output dirty | Both dirty | Interaction |
| --- | ---: | ---: | ---: | ---: |
| One row, before first SW | 0 | 0 | 0 | 0 |
| One row, through SYNC | +3 | 0 | +3 | 0 |
| Two rows, through SYNC | +6 | +9 | +15 | 0 |
| Four rows, through SYNC | +12 | +27 | +39 | 0 |

Each entry is a signed CPU-clock contrast against the all-clean
arm, or the difference of differences in the interaction column.
Both schedules give every result at all six phases. The absolute
one-row pre-store span is 95–96 clocks tight and 87–88 spaced.
The first input-victim difference is between that cut and the
one-row SYNC close. The isolated output-victim difference first
appears with a second row. The measured cuts leave the precise
instruction and moment of write-buffer drain unresolved.

Cold and warm Default #796 pass with 48 CPK1, 72 CPD1 and 24 CPS1
visits. The original hot CPK1 spans and digest remain exact.
Compact #796/6, the original CPD1 reverse and compact scopes, and
#699, #797 and #764 also pass. The complete Default dispatch
takes 198.074 ms before those warm holdouts and 175.303 ms after.

ROMs, receipts, per-phase contrasts and rebuild details are at
`Accu64Validation/runs/cop1-pack-split-victim-2897230f8008/`.
Addressed request SHA-256
`2897230f8008c557e2fd2dff3e5c74050805ae1ceb0ed29a42e475a861c3d9c8`.
[Fixture and decoder](../cpu.md#independent-input-and-output-victims)

## Fixed-layout mixed COP1 memory and arithmetic issue

CMX1 runs at #797 parameter `00000001` with scanout stopped and
`00000002` with visible NTSC RGBA16.
Two ROM-direct SummerCart64 cold boots per mode on the NTSC N64
with Expansion Pak passed all 288 arms per boot. Each arm times 64
iterations and keeps the issue-close and post-SYNC Count separately.
The fixed image placed opening Count at `801AB700`, the load at
`801AB710` and the store at `801AB724`. Both #796 packed workers and
the legacy #797 worker kept their linked addresses and bytes.
[Fixture](../cpu.md#mixed-memory-and-arithmetic-issue)

| Stopped-scanout issue contrast in Count | Two SC64 boots | Pinned ares | Pinned Mupen64Plus |
| --- | ---: | ---: | ---: |
| Hot direct, adjacent, connected minus independent | +32 | +0 | +0 |
| Hot direct, one gap, connected minus independent | +0 | +0 | +0 |
| Hot direct, one gap minus adjacent, independent | +0 | -32 | +0 |
| Hot integer, adjacent, connected minus independent | +32 | +0 | +0 |
| Hot COP1 bridge, adjacent, connected minus independent | +0 | +0 | +0 |
| Direct adjacent connected, clean minus hot | +2780…+2808 | +2976 | +3008 |
| Direct adjacent connected, dirty minus clean | +1312…+1373 | +1142 | +1206 |

The stopped-scanout verdict grades the hot within-visit contrasts.
The cold cache and visible-scanout timings retain signed observations.
For the visible direct adjacent hot contrast, all 16
physical pairs with intersecting opening brackets measured
+32 Count. The visible launches opened
2…34 Count
after the halfline-192 edge bracket. The physical and native raw
packets retain the bracket endpoints and the untouched backing guards.

The exact-ROM sealed native runs used reference lock `21e22a1eb228d5d17a8f0e47603c53686044d368e7e7db67a56e14110ef28dbe`.
Both passed every functional witness and measured zero against the
stopped-scanout +32 Count dependency check. The stopped ROM is
`2f717a3b7404be33d6933c91cdd8a54123ca2ddc7d0b8d78fcc936d5cd0b2976` and the visible ROM is `0466ef6e3a7848d43c4c3f9a2d6cfd9e23f2e804c348b83410b4b2db7b11d79a`.
Both 1,090-row Default batches passed on the parent cartridge
`9fc9f4afea1b52693e807fb215c1f5ea536a2530f99b9f2c04857db7c7fd29ae`. The run archive indexed by that digest contains
the ROMs, ELF, raw packets, signed comparisons and full USB transcripts.

## Integrated LW, SP DMA, and COP1 timing

The timing tests were integrated on top of `5a07edf` and built with the
[pinned libdragon SDK](../development.md#build-locally). The tested ROM SHA-256 was
`533eb2e92952e599eb94b1914e3e965dca81a40108b92b973556001fd62159cf`.

### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile memory. The pictured cold boot used a 5.025-second
power-off interval. The controller fixture supplied neutral input on
ports 1 through 4. The pictured batch completed all 362 rows with
177 exact matches, 108 timing results in range, 75 observations and
the expected breakpoint. ID 139 recorded the known EverDrive
`VI_CONTROL = 0x00013002` difference. The long SP DMA, COP1 and LW
timing families passed on both cold boots.

The first boot of the combined ROM skipped the existing adjacent DAC divider
test (ID 417) when its entry guard saw AI still busy. The pictured holdout
matched that test at cold boot and on its targeted USB rerun.

### LW refill calibration and holdout

Three independent cold boots used calibration ROM SHA-256
`e73fd0139c2399cef89300cecdc16fdc15db8056770634a4acba5733078ad7b8`.
The absolute bands cover both that ROM's boot medians and the full
per-visit spread in the original physical packet. Contrast bands
subtract the absolute endpoints in the same combinations as the
measurements. Updating the bands left the calibration build's linked
executable code byte-identical. An independent holdout passed before
integration with current main. The pictured boot tested the integrated ROM.

The table converts the reported half-Count values to Count. Absolute
values and contrasts are independent twelve-repeat measurements.
The final column gives the signed deviation from the band midpoint.

| Row | Boot 1 | Boot 2 | Boot 3 | Band | Integrated boot | Deviation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 781 LW isolated cold | 30 | 30 | 30 | 30 | 30 | 0 |
| 782 LW isolated hot | 9 | 9 | 10 | 9 to 10 | 9.5 | 0 |
| 783 LW ordered cold | 3,106.5 | 3,106 | 3,106.5 | 3,106 to 3,142 | 3,106 | −18 |
| 784 LW ordered hot | 899 | 898 | 898.5 | 898 to 899 | 898 | −0.5 |
| 785 LW interleaved cold | 3,490 | 3,488.5 | 3,489.5 | 3,486 to 3,515 | 3,487 | −13.5 |
| 786 LW interleaved hot | 899 | 898 | 899 | 898 to 899 | 898.5 | 0 |
| 787 LW dependent cold | 3,109.5 | 3,110 | 3,110 | 3,108 to 3,125 | 3,110 | −6.5 |
| 788 LW dependent hot | 962 | 962 | 962 | 962 to 963 | 963 | +0.5 |
| 789 LW isolated cold-hot | 21 | 21 | 21 | 20 to 21 | 20 | −0.5 |
| 790 LW ordered cold-hot | 2,207.5 | 2,208.5 | 2,208.5 | 2,207 to 2,244 | 2,211.5 | −14 |
| 791 LW interleaved cold-hot | 2,588 | 2,588 | 2,589.5 | 2,587 to 2,617 | 2,589.5 | −12.5 |
| 792 LW dependent cold-hot | 2,145 | 2,145 | 2,146 | 2,145 to 2,163 | 2,148 | −6 |
| 793 LW interleave effect | 383 | 379 | 381 | 343 to 410 | 377 | +0.5 |
| 794 LW hot follower effect | 64 | 65 | 64.5 | 63 to 65 | 63 | −1 |
| 795 LW cold-hot follower effect | −60.5 | −60.5 | −60.5 | −99 to −44 | −62.5 | +9 |

Across calibration and holdout cold boots, the isolated excess was
40–42 CPU clocks and the ordered excess was
34.49–34.55 CPU clocks per line.
The interleave effect was +377 to +383 Count.
The hot follower cost was +63 to +65 Count, and its effect on cold
excess was −62.5 to −60 Count.
All five targeted LW reruns stayed in range.
[Schedule and fixture identities](../cpu.md#lw-refill-history-and-load-use-timing)

### Same-ROM Mupen comparison

The pinned Mupen v21 executable components ran the same integrated ROM.
The isolated excess was 48 CPU clocks and the ordered excess
was 47.01 CPU clocks per line. The interleave effect was
−1 Count, −377.5 Count from the band midpoint. The hot
follower cost was +63.5 Count and stayed in range. The effect on cold
excess was zero, +71.5 Count from its band midpoint.

### USB and optical verification

The pictured cold boot sent 24,460 bytes of text in 0.120 seconds.
USB reruns of IDs 24 and 524 returned complete batches. ID 24 measured
129 Count, and ID 524 recorded all four controllers. The targeted
LW timing reruns returned complete batches. The three corrected
640×480 screenshots agreed with the USB reports for the cold-boot
summary, first results page and batch 2 timing detail.

## Earlier COP1 qualification

The following COP1 measurements and emulator comparisons used the
345-row ROM with SHA-256
`e83c9048369dc36c78025c9477bec8ca59f0e57b16107ae6707fef622a0bc4da`.

All 81 new rows passed at cold boot and in the full USB rerun. Each timing
row also verified its data controls. These cache spreads cover the cold
batch and the runtime full batch. The table converts the raw half-Count
fields to Count and preserves the sign of offsets from the midpoint.

| Measurement | Observed Count | Offset from center, Count |
| --- | ---: | ---: |
| Hot loads and stores | 258 to 259 | −0.5 to +0.5 |
| Invalid loads | 2,411 to 2,450.5 | −29.5 to +10 |
| Clean-conflict loads | 2,440 to 2,443.5 | +10 to +13.5 |
| Dirty-conflict loads | 4,549 to 4,555.5 | −2 to +4.5 |
| Invalid stores | 2,725.5 to 2,734 | −2.5 to +6 |
| Clean-conflict stores | 2,710 to 2,727.5 | −7 to +10.5 |
| Dirty-conflict stores | 4,540 to 4,555.5 | −13.5 to +2 |
| COP1 minus integer, hot | −0.5 to +0.5 | −0.5 to +0.5 |
| COP1 minus integer, invalid | −15.5 to +15 | −15.5 to +15 |
| COP1 minus integer, clean conflict | −7 to +2 | −7 to +2 |
| COP1 minus integer, dirty conflict | −27 to +28.5 | −27 to +28.5 |

The independent arithmetic arms took 2,048, 4,096, 28,672, and 28,672
Count above NOP for ADD.S, MUL.S, DIV.S, and SQRT.S respectively. Each
dependent chain added 960 Count. All eight contrasts had zero deviation.
[CPU test schedules and physical references](../cpu.md)

The selected Mupen v21 build completed the same ROM. All COP1 data
controls passed. It reported zero for all eight arithmetic contrasts and
timed hot COP1 memory operations within the integer control bands. For
the invalid LW and LWC1 arms it measured 3,267 and 258 Count, respectively.
The LWC1-minus-LW dirty-conflict contrast was −4,278 Count. Those results
reproduce the missing COP1 cache timing and the inflated absolute integer
refill timing seen on the standalone guest.

The selected ares v14 packet runner timed out during the DAC checks in
the full ROM. A diagnostic ROM built with
`ACCU64_SKIP_TESTS='412 413 414 415 416 417'` completed with SHA-256
`afe0545b33d6d9f976b7b630cc360fc80354164c6e9d3b7177dbffc39b87378f`.
On that ROM all COP1 data controls passed. The four hot COP1-minus-integer
contrasts were +64 to +64.5 Count, and clean-conflict LW and LWC1 measured
3,267 and 3,266.5 Count. All four independent arithmetic costs agreed
with the N64 ranges. Each dependency contrast was zero, a signed
deviation of −960 Count.

## Four-word refill spacing follow-up

ID 1505 ROM
`d7d3b4e215cdaa1c58748ab104000871c8ed879cb709d6260584dca50bed2fa8`
adds 240 paired observations to the existing 88 stream arms. The
library is pinned at `e356bf3f56f7`. The cartridge measures a direct
continuation and nine instrumented gaps, with refresh enabled and VI
stopped after an empty field. Visits reverse in the same test.

The issued second load uses physical `500800` after either
`5007F0` across the 2 KiB boundary or `500810` on the same page.
The return-to-request age starts at the Count following the dependent
consumer of the primary load. The direct continuation stamps only
the outer bounds.

Three independent cold boots on direct SummerCart64 NTSC with an
Expansion Pak and four neutral ports passed all 240 spacing observations
and the original 88 stream arms. One used cold USB selection and two
ran the default batch. The cold boots measured these intervals
at the matched second address.

| Return-to-request age | Same page after a refill | Crossing after a refill | Paired crossing minus same |
| ---: | ---: | ---: | ---: |
| 1–2 Count | 19 | 22–23 | +3…+4 |
| 13–14 Count | 19 | 22–44 | +3…+25 |
| 61–62 Count | 19 | 22–23 | +3…+4 |
| 65–66 Count | 18–19 | 22–23 | +3…+5 |
| 125–126 Count | 18–19 | 22–23 | +3…+5 |

The direct continuation takes 41 Count for the same-page pair
and 44–45 for the crossing pair over both loads. On the longest measured
age the same-page cold-primary interaction is −4…−3 Count against the
resident-primary controls. The resident demand itself takes 2 Count.
The physical page advantage persists through the largest tested age.
The guest scores measured gap and resident controls plus the signed
matched-destination medians in three age groups. The packet retains
each visit and the independently phased ascending same-page pair.
The 43- and 44-Count crossing observations remain in their raw cohorts.

Selected ares executable `cf2d580e02a5` and Mupen core `3385d37e4a95`
under lock `a49d2fc7bd84` complete the data and register guards on this
ROM. Their cold second loads take 25 and 25–26 Count respectively.
The matched-destination placement contrast is zero in ares and within
one Count of zero in Mupen. Both report the spacing timing bit `0x400`.
The archive binds the working ares and Mupen frontend/plugin identities
and raw packets to this ROM.

The fixed probe buffer preserves the heap boundary at `80329568`.
The unchanged `0912773` baseline and the final fixed-buffer cold and
warm repeat agree on all 1,047 verdicts. A separate run completed
both `ALL` and all three documented shuffles. #1505 matched on
each run, including a targeted rerun. The repeatability transcript
retains the documented #558 cold controller outlier and #1144
warm cursor outlier. Both match earlier unchanged-code observations.
Earlier candidate timeouts and their baseline comparisons are archived
separately from the passing fixed-buffer qualification.

## Bank-synchronized refill-stream refresh pauses

ID 1505 now waits for a transition of the RI refresh bank bit and lets
the in-flight refresh settle before clearing the enable bit. The gate
samples RI again after settling. An edge timeout leaves refresh enabled
and fails the pause arm.

The `38c5d8e` baseline and `8e69c28` candidate ran on original NTSC
hardware with an Expansion Pak, direct SummerCart64 boot, four neutral
controller ports and 5.030 seconds powered off. Cold startup and warm
`ALL` matched by ID on all 1,050 outcomes with zero unexpected skips
or other regression flags. #1505 matched in all four reports.

The candidate's warm #1505 packet passed the decoder checks across 88
stream arms and 240 spacing arms. Its 40 refresh pauses spanned
1,453–10,140 Count. The ELF comparison found identical section addresses
and sizes, with changes confined to the refill runner and the displayed
Git revision.

The baseline ROM was
`6ce45650293ed41ef804d0c00fda23981d6f4474c7b7420693fcfb01011a5b57`.
The candidate ROM, both USB transcripts, refill packets and per-ID
comparisons are archived in
`Accu64Validation/runs/9c6a908490df34599d3cdce3a2824ebada7632f7844bcbf1c1aa44ceba78d352/`.

## Four-word refill spacing across a refresh edge

Two cold direct SummerCart64 boots of
`7d9358158855ba87a8009072bd4b1b4f564a4075949a5eda275ae9331b62165f`
passed 168 scoped arms each. The original NTSC console used an
Expansion Pak, four neutral ports and an isolated 4 Kbit EEPROM.
The relay-command off intervals were 30.689 and 30.660 seconds.
H_SYNC was programmed to the inherited direct-boot value `07FF`
and the display apertures were empty. The measured bounded
refresh gate spanned 340–2,186 Count. All 144 cold and 24 resident
live/paused comparisons across both boots have intersecting
opening-age brackets.

Each phase below contains 24 cold pairs per boot. Column ranges
cover both cold boots and both physical placements. Deltas
are signed live minus paused.

| Launch target from preceding edge, Count | Cases with a bank change, per boot | Four-line delta, Count | First-word delta, Count | Live first-word interval, Count |
| ---: | ---: | ---: | ---: | ---: |
| 384 | 0 / 24 | −1…+1 | −1…+1 | 18–23 |
| 1712 | 16 / 24 | −3…+41 | −3…+41 | 18–59 |
| 1832 | 21 / 24 | −1…+25 | −1…+25 | 18–43 |

Paused cold first-word intervals were 18–23 Count. Resident
first-word intervals were 2 Count and the full resident slice
took 46 Count in both refresh modes. Measured first-return to
next-request ages were 10, 28, 55, 59–60, 64 and 118 Count.
At a 64-Count demand gap in the 1712-Count launch cohort,
the same-page slice adds 29–34 Count and the crossing slice
adds 23–28 Count, with the delay concentrated at line four.
At the 1832-Count launch these same settings add 0–1 Count in
either placement. Some bank changes overlap no resolved extra demand service.
The sampled parity and time brackets do not establish an event
count or the fraction of retail checksum requests that wait.

The staged ares bundle `629d3d4` ran the same ROM under reference
lock `6515ba671133f9206349a5f389a1b53864cb8c44435bb851d0836975034c87a4`.
The staged, 22/27 RCP-clock and admission-aligned service modes
used a single executable with SHA-256
`211241c7e229f4c21e7c692ff07630db732bdbbb48ecf2f2c63614141eb9f240`.
All retained the same diagnostic RI bank clock. Each completed 168
visits and reported timing bits `0x60`. The late four-line signed
deltas across the variants were −1…+2 Count, with first-word
deltas −1…+1. All three observed 16/24 bank changes at the
1712-Count launch target. The diagnostic clock exposes the change
in the RI word and does not charge refresh contention to CPU
requests. These captures show which service is missing from the
experiment without fitting the stock checksum timing.

The archive keyed by the scored ROM SHA-256 under
`Accu64Validation/runs` retains the raw USB packets, the pinned
emulator packets and options, and the sampled ages used in the
signed comparisons.

[Scope and decoder](../cpu.md#four-word-spacing-across-an-ri-refresh-edge) · [Integrated verification](landing.md#short-refill-timing-across-an-ri-refresh-edge)

## I-cache index-invalidate timing

The graded ROM `27ca7e81f88d83086c85f491b8e9a8ab2f8175a904370591c827c5594fb75155`
displays `740c8c1` and uses libdragon `e356bf3f56f7`. Direct SummerCart64
NTSC cold boots used an Expansion Pak, four neutral controller ports at
900 cycles, and a dedicated 4 Kbit EEPROM seed. Both graded scopes
passed all 48 arms. The cold and post-suite packet SHA-256 values are
`a17c3d008f5bd7ed07095cc2c21e1ec4714f1349328ee576c7fe586d16366d95` and
`c0156686066b2e6ab08f84b5f3bc6ff4ce22effaa2ad69f886361fee8e131419`.

The following ranges are in CP0 Count. Valid and invalid target tags,
both VI modes and reciprocal visits fit the same bands.

| Sweep | Sham | CACHE 0x00 | CACHE minus sham |
| --- | ---: | ---: | ---: |
| 511 indices disjoint from the loop | 1,022–1,023 | 2,300 | +1,277…+1,278 |
| 511 indices including the loop | 1,022–1,023 | 2,322 | +1,299…+1,300 |
| Full 512 indices | 1,024–1,025 | 2,326–2,327 | +1,301…+1,303 |

At equal iteration count, including the timed line adds +21…+23 Count
after subtracting the sham. The loop line is valid at the end of each
sweep. Its cached address is `801D0000`, the untimed wrapper uses
`A01D0040`, and the target starts at `801DC000`. The assembler constrains
the timed body to one 32-byte line, and the linker bounds the complete
copied image. The archive retains the machine-word comparison and the
whole pre/post tag maps.

The first full matrix scout measured 258–271 Count across the uncached
beam polling bracket, with the cached loop beginning +100…+101 Count
after its closing stamp. The scout's provisional 256-Count aperture
rejected all closed-VI arms. The scored code allows the measured
polling interval, checks pairwise bracket intersection with H_START
closed, and grades the loop only between its two cached Count reads.

Exact ares `51d998c6` and Mupen `ea7cad05` under lock
`be7612a3506ac02d65c32b52f07ce2e4358021987834118ba09f841d15fc9b5f`
each pass the tag, device and sham controls. Their disjoint
CACHE-minus-sham differences span −1…+1 Count, and the full-loop CACHE
samples are 1,048–1,049 Count. Each matches 24/48 timing arms.
The archived signed residuals compare each visit with both physical
packets. The stock engine-load trace from the motivating observation
measures the entire OS call. The authored loop retains its own bounds.

The ROMs, signed comparisons and raw records are archived under
`Accu64Validation/runs/27ca7e81f88d83086c85f491b8e9a8ab2f8175a904370591c827c5594fb75155/`.

[Fixture and decoder](../cpu.md#i-cache-index-invalidate-timing)

## One I-cache index restart across RI refresh

IRE1 #1524 ran on direct SummerCart64 NTSC cold boots with an
Expansion Pak and four driven neutral controller ports. Selectors
`1` and `2` each captured all 624 arms. The compact selector `3`
captured 144 arms. The same ROM build passed the 48-arm #1524
traversal and the compact and full #2473 IRP1 holdouts.

The scope measures entry to the same warmed one-line #1524 body
and the subsequent single CACHE or sham iteration. Both launch
aliases use the same physical MFC0 and JALR instructions. The cached runner dates
its opening at CPU/RCP phase 0 or 3 from an idle DPC Count origin.
With a fixed body-page primer, the quiet uncached launch took
67 or 68 Count from the opening triplet's closing stamp to the
first body stamp, according to the opening half. The corresponding
cached launch took 3 or 4 Count.

| Quiet route | ALU sham | Disjoint CACHE | Self CACHE |
| --- | ---: | ---: | ---: |
| Cached | 17 | 22 | 65 |
| Uncached | 210 | 216 | 258 |

The table gives CPU clocks from the final opening stamp to the first
closing stamp, with both halves recovered. At the cached +8 Count
cut, the self restart takes 92–120 CPU clocks across the three
final captures. All three arms retain the quiet cached launch
stamps. The early and late crossover
cuts vary in the observed overlap with refresh. The ROM scores the
separately exercised interior cut and quiet flanks.

The first complete sweep found that a neighboring BANK change
could arrive one cadence slot later while the confirmation still
recorded the change in the timed opportunity. The later confirmation
is placed at +480 to stay clear of the latest uncached return.
The scorer checks the observed adjacent cadence alternatives and
retains both the pre-launch bracket and post-launch observations.
The brackets date BANK visibility. The effects on service are
inferred from the matched cached, uncached and CACHE-operand
comparisons.

All four historical native packets reproduced byte for byte on the
exact older `asp` and `mport` bundles and the updated ares
`5b9bf4bc` and Mupen `3a3d62a7` bundles. The historical stopped
full-sweep arm brackets launch at 67–68 Count on the console and
84 Count on all four native runs. Only updated Mupen reached
2,359 Count for the historical body, corresponding to the
archived 131-master-tick denied restart fetch. The current
phase-settled traversal returns 2,326 Count on hardware and
2,326–2,327 on the updated native builds for that arm. Their
BANK-relative launch brackets intersect the hardware bracket
of +348…+590 Count.

In IRE1 both updated models matched the console's 67–68 Count
quiet uncached entry. They took 66 CPU clocks in the quiet cached
self path, which the console closes in 65. Their cached +8
restart was longer than their quiet self control. The older
wrapper's one-fetch launch difference did not carry over to the
controlled, page-primed launch.

The `index-restart-refresh-entry-17b4dd82b9b5` archive retains the
ROMs, raw packets, cadence scouts and native receipts.
[Fixture and decoder](../cpu.md#one-i-cache-index-restart-across-ri-refresh)

## DMT1 D-cache maintenance timing

Default #2423 addresses handoff SHA-256
`eebc37b6dcc1283f5d6677d3b9171a9f1f4eeb83232f5e3c31e6847ba2b37f9b`.
Both direct NTSC SummerCart64 cold boots of
`e57cdd0798dfa9e00df17d81eb4d4ad217baee1248939f941845c89efe3feec8`
pass all 648 visits. The 324 CACHE/NOP pairs agree on every measured
CPU-clock interval and consumed TagLo across both boots. Their raw
packet SHA-256 values are
`48ff6581beb70f25e89825ab65991dafebccd8d8e5d6eceb97df60a8489a7838`
and `13d5d62562ef9d6a9642cb673ef1281db881cc0a5b439a7285872cc0c7b287d7`.
[Fixture and commands](../cpu.md#d-cache-maintenance-timing)

| Operation | Matching line | Invalid line | Different tag |
| --- | ---: | ---: | ---: |
| One Hit Invalidate D | +6 | +4 | +4 |
| Sixteen Hit Invalidate D operations | +96 | +64 | +64 |
| One Index Load Tag D | +5 | +5 | +5 |
| Sixteen Index Load Tag D operations | +80 | +80 | +80 |

The table gives CPU clocks above the equal-length NOP controls.
Stopped VI and enabled VI with H_START closed agree. The invalidate
delta stays the same in a taken branch delay slot and after four
disjoint warm SWs. The store burst increases its sham from 34 to 37
clocks. The tag consumer returns the sampled tag with one, two and
four independent slots before MFC0 TagLo. Each schedule, including
the no-consumer control, adds five clocks for Index Load Tag.
[VR4300 CACHE operations, ch. 16](https://hack64.net/docs/VR43XX.pdf#page=402) ·
[VR4300 minimum TagLo spacing, Table 19-1 note b](https://hack64.net/docs/VR43XX.pdf#page=621)

An ordinary load prepares the clean matching or alternate line,
encoded as raw state `0xc0` by Index Load Tag. The preserved scout
first established that encoding and the timing bands. The qualified
ROM scores tag semantics, reconstructed clock phases, backing words,
and the paired timing. In the HRE1 post-primer sequence, the extra
invalidate targets the line just loaded by the cached primer. DMT1
resolves that matching operation's three-Count cost independently
of the stores and the next VI poll's phase.

Both selected native references complete all 648 visits with clean
functional guards under lock
`e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`.
Both match the 34/37-clock sham and report zero CACHE-minus-NOP
clocks for the individual operations and the trains. The ROM records
a 96-clock shortfall on the 16-hit invalidate train.

The first full-suite integration exposed #1462's quiet self-HALT at the
entry to its NOP landing pad and a one-clock miss in #1589's 128-load
paired score. The exact pre-repair integrated ROM is
`f0a9e8e18e89c20a11ee8be0df4d8e1872cee53914228d2f1cbeacfbc8e38b47`.
The landing-pad correction keeps the exact BREAK PC. The dirty-replacement
correction permits +4,256 clocks when the matched clean control is 4,801
and the ordinary dirty band ends at 9,057. A 9,058-clock dirty sample
requires the calibrated RI condition and a 4,802-clock clean control.
The older score reports an equally large absolute miss before it reports
a signed miss, which identifies the 4,801/9,057 pair from the full-suite
verdict. The raw intervals from the isolated replays and the full-suite
diagnostic build give lower signed contrasts.
[SP HALT evidence](rsp-dma.md#running-sp-interrupt-and-break-during-queued-dma)

The repaired full-suite ROM
`47dac523254af2b819c51309279fb4cb0f9235bb2734be35b077695282878528`
passes all applicable checks in cold Default and warm ALL. Each batch
contains 1,391 rows and 256 expected skips. After #2420, #2423 passes
all 648 visits in 101.77 ms including overlay load and cleanup. Its
linked overlay is byte-identical to the calibrated scope's base ROM.
The console transcripts, packets, ROMs and source bundle are archived in
`Accu64Validation/runs/e57cdd0798dfa9e00df17d81eb4d4ad217baee1248939f941845c89efe3feec8/`.

## HCM1 hit D-cache writeback and I-cache invalidate

Two direct SummerCart64 NTSC cold boots with an Expansion Pak and
four neutral ports passed 104 #2508 visits each. Each boot runs the
full matrix at two BANK-relative launch ages and in reciprocal order.
The compact Default matrix has 28 visits. It passed the separate
cold scope and took 62.016 ms in a warm USB dispatch.
[Fixture and commands](../memory.md#hit-cache-maintenance-in-stopped-vi)

| 0x19 operand | NOP loop | CACHE loop | CACHE uncached-read tail |
| --- | ---: | ---: | ---: |
| One invalid, clean or mismatched dirty | 2–3 | 4–5 | 21–24 |
| One matching dirty | 2–3 | 8 | 24–25 |
| 25 invalid, clean or mismatched dirty | 50–51 | 100–101 | 21–23 |
| 25 with one matching dirty at the end | 50–51 | 104 | 24–25 |
| 25 with four adjacent matching dirty | 50–51 | 112–113 | 35–36 |
| 25 with four spaced matching dirty | 50–51 | 112–113 | 20–21 |

All values are CP0 Count. The loop bracket ends at the first Count
stamp following the four-instruction train. The SYNC bracket takes
one Count in all arms. The adjacent-minus-spaced issue difference
spans −1…+1 Count. The adjacent ordered-read tail
is 14–15 Count higher. All matching dirty backing words
published. All resident D-cache operands retained their recorded
tag, including the matching dirty hits.

The 13-step 0x10 sham takes 26–27 Count. Invalid and
mismatched operands take 59 Count, and matching operands
take 72. Only matching active operands lose validity. Priming
the target backing page with an ordered read after the tag stores
reduces measured cold successor fetches to 24–25 Count.
Matching sham successors stay resident and take 2–3 Count.

Pinned ares `91578fbf530d7733cf3fe964cf5e1e23cabe1a92` and
Mupen `4f78aa8703cace0738144b2ffffb28f66c855b77` complete
all 104 functional visits and fail timing. They run the nonwriting
D-cache and I-cache sweeps at essentially NOP speed. The ares
adjacent dirty loop takes 131 Count and its read tail
17–18 Count. The aggregate can overlap the console's adjacent
result while the issue and read stages differ. Mupen's dirty
writeback loop stays within one Count of the sham.

The #2423 DMT1 and #1524 indexed I-cache holdouts passed all
648 and 48 visits on the calibration build. The final ROM changes
only the appended #2508 overlay and its directory sizes, preserving
the resident ROM and all earlier overlay payloads byte for byte.

The full scope ROM SHA-256 is
`34ecc693a1f7e5d79eb0594d66f4f39e9e7e6728e176957c2744c8e1a251e678`.
The original-console packet hashes are `fab74592094391da7fea167c617df00a55da295faf832eb870f0f4c83d2a4e07`
and `90d3ce38db9d74b9b61fcd37c3e6aa9355ac715266f564ea0a76b28c64f01588`. The archive under release hash
`9d787224e5e25b0bfa2d8003c25a2bbf0d6016fddc135a41b7a27f7c403bcf64`
retains the ROMs, raw packets, native manifests and holdouts.

## HWI1 hit writeback invalidate D

Two direct cold NTSC Expansion Pak boots of #2508 parameters 6 and 7
passed 78 visits each. Both launch ages and both Count halves were
observed in each boot. Opening came 389–391 and 1,541 Count after the
right endpoint of the rising BANK bracket. Refresh stayed enabled
and the BANK word stayed unchanged from the edge through the read.
The original HCM1 grades stay in effect.
[Fixture and decoder](../memory.md#hit-writeback-invalidate-d-lookup-and-cadence)

| Operand stream | NOP | CACHE 0x19 | CACHE 0x15 |
| --- | ---: | ---: | ---: |
| One invalid or mismatched dirty | 5 | 9 | 9 |
| One matching clean | 5 | 9 | 11 |
| One matching dirty | 5 | 15 | 15 |
| Five invalid or mismatched dirty | 21 | 41 | 41 |
| Five matching clean | 21 | 41 | 51 |
| 25 invalid or mismatched dirty | 101 | 201 | 201 |
| 25 matching clean | 101 | 201 | 251 |
| 25 matching with the last line dirty | 101 | 207 | 255 |
| 25 matching with four adjacent or spaced dirty lines | 101 | 225 | 267 |

These are CPU clocks from the opening stamp to the loop-exit stamp.
Matching dirty lines have the same extra issue cost in both opcodes.
With 25 clean hits, `0x15` adds 50 clocks over `0x19`. The paired
post-SYNC read differs by −1 to +1 clock between opcodes. Both
opcodes retain the longer drain after four adjacent dirty lines.
Those reads take 69–70 clocks, versus 41 for four spaced dirty lines.
All backing and tag checks pass. Only matching `0x15` lines lose
validity.

Both selected native engines reproduce the `0x19` issue timings and
pass every phase, backing and tag check. With `0x15`, ares and Mupen
both finish the 25 invalid and clean lookups in 101 clocks. Ares uses
45 clocks for one dirty hit and 261 for four dirty hits in the long
train, with 35–36 clocks after SYNC. Mupen uses the NOP issue times
for those arms. The host comparison retains both independent visit
orders and the signed per-cohort differences.

The exact ROMs, raw captures and native receipts are in
`Accu64Validation/runs/hit-wbinv-lookup-c8feae7bff95-scoped/`.

## DVR1 SP lead, dirty eviction and isolated writeback

Four independent NTSC SummerCart64 direct boots of #2680 parameters 3,
4, 6 and 7 pass all 1,680 visits apiece. Forward and reverse orders
agree in all three demand phases. Default #2680 passes at 159.130
and 153.174 ms between completion markers with the original MWB1
checks and the compact DVR1 cohort enabled. The full MWB1 forward
and HWP1 #2508/2 holdouts pass. Parameter 5 captures the compact
phase 1 rows separately.

| Demand phase | Eviction first quiet lead | Extra prefix clocks at prior lead | Isolated dirty Hit Writeback MI first quiet lead | Extra MI clocks at prior lead |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 45 | 2 | 34 | 2 |
| 3 | 45 | 1 | 35 | 1 |
| 5 | 46 | 2 | 34 | 1 |

The lead measures programmed CPU clocks from the SP length store
to the fixed demand PC. The Count brackets and the guarded DPC
origin audit each realized opening after a rising RI BANK edge.
The eviction prefix gains up to 33–35 clocks equally with clean
and dirty victims. The warm successor preserves that equality.
The immediate MI successor is 18 or 20 clocks later with a dirty
victim. With Hit Writeback D the clean/dirty prefixes stay 8/14
clocks across the sweep, while the isolated dirty MI return gains
up to 22–23 clocks from SP overlap. Both cursor replays report the
terminal source position. These results localize the visible split
to the successor and leave fractional retry eligibility unresolved.

The exact ROMs, decoded pairs and qualification receipts are in
`Accu64Validation/runs/dirty-victim-retry-phase-7bddd313719e/`.
The addressed request SHA-256 is
`7bddd313719ed19ad18c12c122ca53c6f1ffbb931c8e04e8277e90d545b4b54d`.

## DVR1 local-memory and terminal SP BUSY release

Both reciprocal [#2680 DVR1 release selectors](../memory.md#sp-local-memory-at-terminal-dma-release)
passed 2,268 visits and 1,020 dry-to-active comparisons per order
on the NTSC Expansion Pak console via SummerCart64 direct boot.
The guarded DPC Count origin covers six tap phases. The worker
warms the fixed image, brackets a rising RI BANK transition, primes
the selected page and captures the offer and read stamps. The BANK
age brackets span 416–434 Count ticks at the gate and overlap for
matched cuts.

The first and last DMEM words and the untouched IMEM word all
first return at dry speed at the same sampled cut where SP_DMA_BUSY
and the DMA_BUSY bit in SP_STATUS both become clear. The cuts are
45 / 45 / 46 clocks for the 128-byte descriptor, 74 / 73 / 74 for
256 bytes, and 53 / 52 / 53 with the 128-byte displaced primer, by
the three RCP phases. Each result holds in both Count halves. At
gap one the two DMEM words already return valid payload and the
IMEM word returns its seed. The measured return spans of all
three local-memory reads still carry the DMA delay.

The 08 publication holdout reproduced all 2,310 archived visits.
The 05 compact capture passed 30 phase-1 visits, and the normal
#2680 dispatch passed. The pinned ares `b3ad5866` and Mupen64Plus
`34018f75` reproductions of the two earlier publication ROMs
matched all four archived mailboxes byte for byte.
[Scoped ROMs, hardware captures and replay evidence](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-local-release-vs-busy-86ca4a6bd0a5-scoped/README.md>)

## DVR1 second and third continuation edges

The [#2680 continuation profiles](../memory.md#peripheral-return-at-the-second-and-third-sp-dma-parcels)
passed in reciprocal orders with the stock 8 MiB ROM on the NTSC
Expansion Pak console via SummerCart64 direct boot. The 256-byte
sweeps pass 2,304 visits per order and the 384-byte sweeps pass
2,160. The guarded DPC Count origin covers both Count halves at all
three RCP phases. Gate BANK brackets span 416–434 Count ticks and
overlap for matched cells. The fixed-PC issue replay verifies the
tap gap. The audit checks cached instruction tags after closing.

The peripheral delay starts at the same cuts where SP_DRAM_ADDR
first exposes the next parcel. The delay ends nine gap clocks
later on both SP_DRAM_ADDR and VI_WIDTH. Moving the second block
to the opposing page changes the reported cursor by `0x780`.
All matched return spans agree. Both lengths give the same
second-parcel curve, and the third-parcel rising and falling edges
move 28–29 clocks later. MI_VERSION matches its dry control in
the sampled continuation windows.

The 20, 08 and 0c holdouts match the parent console results. The
compact 05 capture and normal #2680 dispatch pass. The current
stock build has 96 overlay bytes available before the scope
record. All four requested native replays on the earlier
diagnostic parent ROMs match the archived mailboxes byte for byte.
[Stock ROMs, receipts and phase pairs](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-continuation-edges-62a3f5001757-scoped/README.md>)

## DVR1 posted SP address store and DMA launch

The two reciprocal [#2680 launch-only scopes](../memory.md#posted-sp-address-store-and-dma-launch)
passed 1,296 visits and 324 timing triplets per order on independent
NTSC SummerCart64 direct boots. The guarded DPC origin, six realized
tap phases, rising RI BANK brackets and separate Count-only issue
visits matched across all three treatments. The last Count stamps
landed by +551 Count from the earliest possible BANK edge. Both
dry arms left the whole DMEM guard interval intact and subsequently
copied the expected payload when the untimed check consumed the
staged descriptor. The active replay copied the same payload.

| Register and gap in CPU clocks | SP_DRAM_ADDR store minus NOP | RD_LEN DMA minus SP_DRAM_ADDR store |
| --- | --- | --- |
| MI_VERSION, 1 | +9 / +8 / +9 | 0 / 0 / 0 |
| VI_WIDTH and SP_DRAM_ADDR, 1 | +6 / +4 / +6 | +3 / +3 / +3 |
| VI_WIDTH and SP_DRAM_ADDR, 11 | 0 / 0 / 0 | +3 / +3 / +3 |
| VI_WIDTH and SP_DRAM_ADDR, 13 | 0 / 0 / 0 | +2 / 0 / +1 |

Each triplet repeats across both Count halves. The earlier pinned
ares a695 and Mupen m697 register packets replayed from their
archived receipts. On the new ROMs the same builds preserve all
setup, issue, value and terminal guards. They disagree on 252
and 218 return clocks per order, respectively. Both measure zero
DMA-minus-store on VI_WIDTH and SP_DRAM_ADDR at gaps 1 and 11.
The address store already accounts for the early MI_VERSION delay
within this fixture. The later external-port excess follows RD_LEN.

The addressed request SHA-256 is
`77acc2dfc1f8f68f763b832e90ca2d20cf26d75af6c5e63c7fdbe5116a8ae136`.
[Scoped ROMs, raw captures and signed contrasts](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-launch-only-store-77acc2dfc1f8-scoped/README.md>)

## DVR1 idle DPC reply during SP DMA

Both [#2680 DPC reply selectors](../memory.md#dpc-status-reply-across-sp-dma)
passed all 2,112 visits on independent NTSC SummerCart64 direct
boots. Each order supplies 792 phase-matched triplets across the
two descriptor lengths and 264 joined comparisons across DPC_STATUS,
VI_WIDTH and SP_DRAM_ADDR. The three ports have identical return
clocks at every matched cut. DPC_STATUS retains `0x00000080` and
VI_WIDTH retains zero. The independent SP cursor sees the second
128-byte parcel on phases 1 and 4 at gap 22 and on all phases
at gap 23.

The address-only store adds 6 / 4 / 6 CPU clocks at gap 1 over
NOP. Both active lengths add another three. For the 256-byte read,
the DMA-minus-store delay at gaps 26–32 repeats the phase-specific
128-byte delay at gaps 8–14. The matched 128-byte visits at gaps
26–32 have zero excess. Both Count halves agree. A common response
delay accounts for the three devices' samples, with the internal
DPC value sampling instant still unresolved.

The guarded DPC Count origin, final I-cache tag audit and
Count-only issue visit qualify each opening. RI BANK age brackets
at the gate lie within 416–434 Count on both boots. The last
timed Count stamp closes by +554 Count from the earliest edge.
All established #2680 grades used for the holdouts pass.

The addressed request SHA-256 is
`e6b449ff5d31dda1b8308c7cd954ddb5ef301d1f0166a082bf25cbf8c56c6bee`.
[Scoped ROMs, captures and joint phase contrasts](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-launch-reply-e6b449ff5d31-scoped/README.md>)

## DVR1 SP DMA launch across descriptor lengths

The [#2680 length scopes](../memory.md#sp-dma-launch-across-descriptor-lengths)
passed 1,188 visits and 528 signed triplets per order on direct
NTSC Expansion Pak cold boots. The guarded DPC Count origin,
fresh rising RI BANK brackets and Count-only issue replays match
across all four lengths. The warmed instruction audit passed, and
the ROM graded exact absolute spans, observed values, and the full
payload and terminal state separately.

The 8-, 120-, 128-, and 136-byte transfers reproduce the same
VI_WIDTH timing at every sampled gap and phase. At gaps 1, 6 and
8, a descriptor launch adds three CPU clocks over the address
store. At gap 13 the extra clocks are 2 / 0 / 1 in phase order,
and by gap 14 all phases are at the address-store value.
MI_VERSION has zero excess over that store at every cut. Both
cursors advance by the exact requested length, and RD_LEN settles
at `0xff8` with SP halted and idle.

The 26/27 launch and 08 publication holdouts match their archived
spans. The guarded phase-1 compact 05 capture and normal #2680
dispatch pass. An offline regrade of the exact /26 and /27
mailboxes for a717 and m717 reproduces all 108 triplets per tap
per order, with no timing overrides.
[Scoped ROMs, signed triplets and archive regrade](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-launch-width-c260920e8ff1-scoped/README.md>)

## DVR1 partial-packet local-memory release

Both [#2680 local-release width selectors](../memory.md#sp-local-release-by-descriptor-length)
passed 2,016 visits and bracketed all 72 edges per order on
independent NTSC SummerCart64 direct boots. The worker keeps the
guarded DPC Count origin, warmed `0x801a6380` load and rising RI
BANK aperture. Each length and cut has an independent same-gap
NOP and Count-only issue witness. The compact row retains the
existing phase-1 DVR1 scope.

At 120 bytes, BUSY clears at gaps 44 / 43 / 44 CPU clocks and
the separate DMEM and IMEM cuts first return at dry speed at
45 / 45 / 46. The 128-byte arm has the same local-memory clocks
and BUSY clears at 45 / 45 / 46. At eight bytes both edges are
24 / 24 / 25. At 136 bytes they move to 53 / 52 / 53. Each
triple repeats in the second Count half. The gap-one address-only
store adds 6 / 4 / 6 clocks for all three taps, while the local
DMA-minus-store increment is +19 to +20 clocks for eight bytes,
+40 to +41 for 120 or 128, and +48 for 136.

The initial scored ROM inherited the +576 Count register cutoff.
It rejected the 136-byte final-DMEM gap-one visit at +577 Count
in both orders. The 84-clock response and payload match the
broad scout. The local fixture uses a +768 Count cutoff within
the quiet BANK interval. The #2680/0c, /0d and /2a holdouts and
normal #2680 dispatch pass their established checks.

The addressed request SHA-256 is
`2b633d818068e1aadaf75d83b72d29d4401b8cf1603d1ef38ff46c279ae732df`.
[Scoped ROMs, release brackets and guard disposition](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-local-release-width-2b633d818068-scoped/README.md>)

## DVR1 local release on odd and even DMA beat counts

Both [#2680 beat-count pairs](../memory.md#sp-local-release-at-odd-and-even-beat-counts)
passed on direct NTSC Expansion Pak cold boots. Each short order
passed 2,214 visits and each long order passed 2,286. Every order
brackets 72 edges on consecutive cuts. The guarded DPC Count
origin covers all six phases. Opening RI BANK brackets span
416–434 Count ticks and overlap in the matched controls. The
last closing stamp is +579 Count from the earliest possible BANK
rise. The Count-only replay, instruction tag audit and terminal
payload checks pass throughout.

The 8/16, 24/32, 120/128 and 136/144-byte pairs share their local
return curves at all matched cuts. BUSY clears one or two clocks
earlier than the dry IMEM cut at 24 and 120 bytes. It clears at
the dry IMEM cut at the other widths. The eight-byte source shift
preserves both edges and the matched read clocks at 24, 32 and
120 bytes, while the terminal DRAM cursor moves eight bytes.

The reciprocal 2c/2d holdouts match their archived results.
The compact guarded phase-1 scope and normal #2680 dispatch pass.
The requested sealed a724 and m725 archive regrade reproduces
their original BUSY and local-return disagreements in both orders.
[Scoped ROMs, per-phase edges and native regrade](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-local-release-parity-6d4181d5ff9e-scoped/README.md>)

## DVR1 SP local read through DMA launch

Both [#2680 launch-crossing selectors](../memory.md#sp-local-read-through-dma-launch)
passed all 1,944 visits on separate direct NTSC Expansion Pak cold
boots with the four-port neutral controller setup. The descriptor
primer, fixed warmed load and Count-only issue replay share the
guarded DPC origin. All six opening phases matched. The rising BANK
opening brackets span 416–434 Count ticks with the final closing
stamp at most 574 Count ticks from the earliest possible rise. The
reciprocal traversals agree at every cut. The `0x30` and `0x31`
holdouts reproduce their archived clocks, returned values and
terminal cursors.

At 128 bytes and read phase 0 the gap-plus-IMEM span is 78 at
gap 1 and 76 at gaps 31 and 43. The early blocked span crosses
to the later one at gap 9 for launch residues 0 and 1 and at
gap 10 for residue 2, with the same transition 18 clocks earlier
in the 32-byte endpoint. The sealed `a728` and `m730` packet
regrade gives 77 at both gap 1 and gap 43 in the original `0x2c`
grid. The compact phase-1 scope and normal #2680 dispatch pass.

The addressed request SHA-256 is
`37da63dd70e5e219a8905db070b4ce22829505bf59a0e66848b94a193ad14933`.
[Scoped ROMs, raw captures and comparison by launch residue](</Volumes/TAS-Mini External/Accu64Validation/runs/dvr-local-launch-crossing-37da63dd70e5-scoped/README.md>)

## HWP1 prior-page writeback and ordered read

The #2508 parameter 2 matrix holds the final dirty writeback and
the 25-probe code layout fixed. It crosses the earlier dirty-hit
distance and placement with the ordered read page and the delay
before that read. Two independent direct SummerCart64 NTSC cold
boots with an Expansion Pak and four neutral ports passed all 80
arms at two BANK-relative launch ages with reciprocal ordering.
The established HCM1 parameter 1 passed its 104-arm holdout and
the compact Default row passed a warm USB dispatch in 62.776 ms.
[Fixture and commands](../memory.md#prior-page-writeback-and-ordered-read)

| Earlier dirty-hit history | Issue | Immediate final page | Immediate displaced page | Delayed final page | Delayed displaced page |
| --- | ---: | ---: | ---: | ---: | ---: |
| NOP sham | 50–51 | 21–22 | 21–22 | 21–22 | 21–22 |
| Final only | 103–104 | 23 | 28–29 | 18 | 23–24 |
| Adjacent | 106–107 | 26–27 | 31–32 | 18 | 23–24 |
| Spaced, same page | 106–107 | 19–20 | 25 | 18 | 23–24 |
| Spaced, other page | 106–107 | 25 | 30 | 18 | 23–24 |

Values are CP0 Count. SYNC takes one Count. The delay between its
ending stamp and the read opening stamp is 1–2 Count in the
immediate case and 17–18 Count with the additional ALU instructions.
At the same eight-probe distance, moving the earlier write to the
other page changes issue by at most one Count and adds 5–6 Count to
the immediate read across both read pages. With the added delay,
active histories converge at 18 Count on the final page or 23–24
on the displaced page. The persistence of the read-page difference
after the delay separates it from the transient prior-write effect.
The measurement brackets show where that effect appears in the
instruction sequence.

The sealed experimental ares build at
`60ed3f60acd3ede6fc1a86ae237ae9429341d3b1` and Mupen core at
`b2c425a6627509f59bcacbdb817c4ce79a4c4ace` complete all 80 arms
with correct backing data, D-cache tags and BANK checks. Both fail
the ROM's timing verdict. Ares adds nine Count to issue when the
spaced write changes page and leaves the immediate-read times
overlapping. Mupen's spaced issue counts overlap on both pages,
but the immediate read already runs at its delayed cost. Its
adjacent issue takes 110 Count. The emulator comparison boots
the Accu64 scope ROM directly.

The scoped ROM SHA-256 is
`75b165df301430b5852e0ef264e745511508afeb6f28e0e4349432928f16856c`.
The raw console packet hashes are
`8cf7c375702e7cf1c4f1bec78949270a50234664d2db708406c9b14f57b63518`
and `56cc0d8a726e8638139fbecbaef75d72637ecdbf251e929b9aa2615b3db5b45c`.
The console and emulator packets, ROMs and receipts are archived in
`Accu64Validation/runs/5d35900c888f52dd23e2f21e667a58e565145282a488aba9c3eb38188ae6e60a/`.

## HWF1 hit writeback and sequential refill

Both original NTSC Expansion Pak cold boots of #2508 parameter 3
passed all 1,536 visits. All corresponding RI opening apertures
overlap across boots, and all follower intervals agree. The
late-page comparisons include 432 matched groups per boot. Compact
Default #2531 passed all 192 visits in its standalone scope and
took 156.346 ms from USB dispatch to test end on the unselected
ROM. Warm order `2508 2531 2526 2531` passed, with the two #2531
visits taking 149.509 and 153.995 ms. The older #2508 profiles 0,
1 and 2 passed 28, 104 and 80 visits, respectively.
[Fixture and capture commands](../memory.md#hit-writeback-d-at-a-sequential-i-cache-boundary)

The values below are CPU clocks from opening to the first cold
successor stamp. With a warm follower, the NOP, clean and dirty
single-hit spans are 22, 26 and 32 clocks in both regions.

| Operation | Writeback slot | Same-region data | Independent-region data |
| --- | ---: | ---: | ---: |
| NOP | All | 65–66 | 65–66 |
| Clean | All | 69–70 | 69–70 |
| Dirty | +20 | 104–105 | 96–97 |
| Dirty | +24 | 105–106 | 97–98 |
| Dirty | +28 | 75–76 | 75–76 |

The same-region late probe distinguishes the order at +24 and
+28. After the dirty +24 cold arm, the code page reads in 35–36
clocks and the data page in 43–44. After +28, the code page reads
in 46 and the data page in 35–36. The NOP leaves the code page fast,
and deliberately priming the data page reverses the NOP control's
page classes. Together the probes are consistent with the writeback
before the cold refill at +24 and after it at +28. With independent
regions both pages read in 35–36 clocks for these dirty arms. The
dependent immediate data read at +24 takes 43 clocks in the same
region and 35–36 in the independent region. The unrolled three-hit
train at +24 takes 129–130 clocks through the cold follower in the
same region and 121–122 in the independent region, with a 52-clock
warm span in both. The measurements expose page state and CPU-visible
delay. They leave the exact individual grant ticks unresolved.

All four emulator runs complete the functional guards. Sealed
Ares `b470ab74` takes 116–118 clocks at +24 and 117–119 at +28
in the same-region dirty cold case. Its delayed I and D probes
both take 35–36 clocks in both cases. Sealed Mupen `f7dacae6` and
the byte-matched rebuilt trace candidate `c42a473d` take 75–76
clocks at both slots and leave the data page fast at +24. The
rebuild of Ares trace source `a346a0d2` matches the archived source
attestation and has different binary hashes. With the archived
trial options it measures 119–121 and 120–122 clocks at those
slots and keeps both late probes in the fast band. All four
emulator runs fail the original-console timing verdict.

The three archived game observer runs take 169 Count through the
25-probe maintenance interval. The corresponding logged Ares and
Mupen traces take 172 and 163 Count and motivate the separate
Accu64 fixture.

The scoped ROM SHA-256 is
`5aed8f8530224fb7687e0db5b221681bbcd131ad1cadaec3d0e8b349b889dd93`.
The two scored raw packets are
`c46d42d0b4527a58dff601c1e703e2ecdca527b5ff69a7bd36456bc34ba9ea33`
and `e88f09f1ae5f642a59f34ce41ccdfba21c1b3747e1220e8babb35db056fe64bc`.
The addressed request SHA-256 is
`ed5cb12372b7407b4a387a7e3c806a8ff8cf9ef8a018e331fa0d07803c6fa9e4`.
The ROMs, packets, signed comparisons, and emulator build identities
are retained in
`Accu64Validation/runs/5aed8f8530224fb7687e0db5b221681bbcd131ad1cadaec3d0e8b349b889dd93/`.

### Rebased HWF1 and the #1026 controller-fixture incident

The rebased guard repair passed both 1,536-visit cold HWF1 scopes
and the 192-visit compact scope. Compact #2531 recorded 22 CPU clocks
in 131.259 ms from USB dispatch to test end. The warm #2501, #2531,
#2508 profile 3, #2501 sequence preserved the same 96-byte CRT1
packet on both visits.

The earlier integration gate recorded one #1026 timing failure.
All four controller replies and the SI acknowledgement passed.
The raw MI.SI edge was 231 Count (4.93 µs) later than another arm
with the same RD64B offer bracket. The known J2 lost-HIGH fault
can still yield a valid READ through recovery. Reanalysis of two
confirmed lost-HIGH READ waveforms found replies starting 0.23–0.26 µs
later than the clean capture. The earlier physical INFO comparison
showed a 240-Count completion split, consistent with a small reply
shift crossing a PIF polling threshold.

The exact-ROM replay passed. Two targeted arms matching the failed
AI_STATUS and overlapping both SI offer and DP IRQ brackets took
55,984–56,011 Count from offer to raw MI.SI. The failing arm took
56,223–56,249. The original failure lacks per-port wire timestamps
and recovery counters, so the specific P2 event remains unconfirmed.
The maintainer returned HWF1 to the merge queue under the
[controller-fixture guidance](../development.md#known-controller-fixture-defect).
The original failure and the ±200 Count paired bounds are retained.
The rebased evidence and resubmission are in
`Accu64Validation/runs/f5c01c09d1da7f7ef0a1d69a9441a972e47bf98f321912ec0c0bfbe04878f6ac/`.

## Explicit I-cache fill service

The #1528 scope `6afff804c6d72e5fe1f0913a3933d0ee06f9c4eba322ed291647a076dd5668ab`
comes from integrated ROM
`25d8676b18247473ef0520955cd6a14c62b6b5eff784461375421ec01aad486b`.
The equivalent committed code revision is `7f80f1d7` with libdragon `e356bf3f56f7`.
Two independent direct SummerCart64 cold boots with NTSC and an
Expansion Pak passed all 504 visits each. The raw packets are
`f85ce42900ef183e7a06303b563c7569fb6afe608449f5d5fda56d8889433577`
and `036698417b23f4a44b7d9e4d2a8df935ef65655fe504721461def808b2976656`.
The handoff SHA-256 at intake and before qualification was
`a9aab41b4f3d0526655757ae7c9fc7587ef6389e2e1c3700a7f29fa96ad653d0`.
The appended DSV2/DSV3 evidence was read at revision
`86406e6916a38a884512712da99d51a3269d642d7b90942a6dec49fcbca58550`.
The single-fill and repeated-target controls already cover the added request.

| Fills | NOP | Lower fill band | Lower fill minus NOP | Full fill range, both schedules |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 2–3 | 28–29 | +25…+27 | 28–38 |
| 2 | 4–5 | 52–53 | +47…+49 | 52–83 |
| 4 | 8–9 | 100–101 | +91…+93 | 100–127 |
| 8 | 16–17 | 196–197 | +179…+181 | 196–238 |

All values are CP0 Count. The lower band contains 243/252 fills on each boot. Every visit cohort reaches the
band. The same lower band holds for invalid, resident and conflicting
tags and for repeated and successive target lines. Relative to the
NOP slope, the band adds 22 Count per further fill. The first fill
has a 26-Count nominal surcharge in this loop. The retained longer
samples were taken with refresh enabled. The test leaves individual
sources of that variation unresolved.

The exact selected engines under lock
`514813b7e2eaa3c589c68720af3106f1483f7c667ce05c6a19f953c8a84efee7`
complete all 504 visits and reproduce the tag, instruction-value and
backing checks. Ares takes 24 Count for one fill and 188–189 for eight,
4–5 and 7–9 Count early relative to the physical lower band.
Mupen takes 2–3 and 16–17 Count, within the corresponding NOP spans.
The two archived DSV4 Mupen locks `c928ee46` and `c358355b`
produce the same raw packet as the current selection.
The recorded launch-to-entry intervals are 196–199 Count on the N64,
212–215 on ares, and 228–251 on Mupen. Mupen also fails the launch
guard. The signed comparisons retain those apertures and join visits
by programmed opening. This scope measures the quiet request path
and leaves ordering against a pending SP read unmeasured.

The appended handoff's archived 44-cycle Mupen candidate, core
`cb140a938db126834e54cb57254d037d60f147cc1a4410b57fc6fd0e2061f352`,
preserves the instruction and tag witnesses. It measures 24–25,
48–49, 96–97 and 192–193 Count for 1, 2, 4 and 8 fills. The
per-fill slope matches the physical lower band. The fixed residual
is 3–5 Count early for every burst length, including the single-fill
control. Its launch-to-entry interval remains outside the physical
range. The archived comparison retains the full timing tails.

The ROM, ELF, exact reference identities, raw packets and signed
comparisons are archived under
`Accu64Validation/runs/25d8676b18247473ef0520955cd6a14c62b6b5eff784461375421ec01aad486b/`.

[Fixture and decoder](../cpu.md#explicit-i-cache-fill-timing)

## Reserved KSU on a cached data load

ID 1529 matched on two direct SummerCart64 cold boots of an original
NTSC N64 with an Expansion Pak. The automatic scope ROM is
`9c7a1eb64357f5663f3a52e666da0903ceeb63c657e1c504067ce4677bc8d190`
and the hardware packets are
`f44c623e2d05de73f2ffa980cdc1e1c6dfa8e95a747a04dd9fcfab978a5cff74` and
`fc84cfaaba14f2e09772f343b2dcb12ec0c1626bc62c38d20866313c89e864c0`.

| Status.KSU | Exception | EPC | BadVAddr (32-bit) | Destination | Continuation |
| --- | --- | --- | --- | --- | --- |
| 0 | None | — | — | `FFFFFFFF913B5EC7` | Reached |
| 3 | AdEL, ExcCode 4, BD clear | `04200034` | `801A5004` | `000000006754A219` | Skipped |

Status, EPC, the TLB staging registers and the backing guards matched
their controls on both boots. TLBWI cleared masked VPN2 bits of the
power-on slot's EntryHi on restoration. The packet retains both raw
entries and the check requires all unmasked VPN2, ASID, region, mask,
and EntryLo bits to agree.

The same ROM matched on ares and Mupen64Plus with handoff lock
`a55ede415ca17bfeac55ce6b36a0cd8eb4bb2ad618d8f04e2c16d9465df763b6`.
The full DMFC0 BadVAddr was `3FFFFF00801A5004` on the N64,
`FFFFFFFF801A5004` on ares and `00000000801A5004` on Mupen64Plus.
The fault check uses the 32-bit accessed address with UX, SX and KX clear.
The raw upper bits remain available in the decoder.

The handoff reviewed before qualification has SHA-256
`c2a9a654c7f417e15a286f0f9e8b67eee16b8b6ce493503674c80896c38e88c7`.
The ROM, captures and reference receipts are archived under
`Accu64Validation/runs/a59dc8d67d302b889f77725640644992479c07ed268da756ecc665fa123a6758/`.

[Fixture and decoder](../cpu.md#reserved-ksu-on-a-cached-data-load)

## Nested branch-delay faults during an MI.SP transition

NBI1 (#1532) passed all 402 visits on each of two direct NTSC
SummerCart64 cold boots with an Expansion Pak. Both nested
branch-likely paths land on the same AdES instruction, with BD
clear and EPC `801A82A0`. The seed AdEL frame,
BadVAddr `801A9456`, the GPR and memory markers,
SP completion, and the restored state all passed their checks.

At 64 RSP NOPs both visit orders on both consoles recorded
Cause.IP2 clear on the first observation and set on the second.
Independent raw MI.SP taps showed the same change. The full
apertures below are relative to the CPU's actual clear-HALT
store bracket, in CP0 Count.

| Observer | First, clear | Second, set |
| --- | ---: | ---: |
| Cause.IP2 | 24–27 | 130–132 |
| Raw MI.SP | 24–32 | 129–138 |

The reciprocal masked controls keep raw MI.SP set and both
Cause.IP2 samples clear. The continuously pending controls
keep both bits set. The table counts timed-sweep pairs where each
raw MI and Cause aperture intersects and the two observers
agree. It excludes the held controls.

| Capture | Visit | Both set | First clear, second set | Both clear |
| --- | ---: | ---: | ---: | ---: |
| cold-a | 1 | 5 | 31 | 22 |
| cold-a | 2 | 5 | 29 | 23 |
| cold-b | 1 | 5 | 31 | 22 |
| cold-b | 2 | 5 | 32 | 22 |
| ares | 1 | 4 | 30 | 23 |
| ares | 2 | 4 | 30 | 23 |
| mupen | 1 | 8 | 32 | 25 |
| mupen | 2 | 8 | 32 | 25 |

All raw rows retain software and device pending state. Near a
crossover the read intervals can overlap while returning
different values. The packets preserve these pairs and openings
without assigning an ordering inside the overlapping intervals.

The same candidate passed 1,317 rows at cold Default and 1,317
at warm ALL, with zero changed outcomes. The controller rerun
followed a separate USB test. The independent #1441 holdout
retained both recognition cuts and passed all 130 arms.
Complete and forced-incomplete
optical captures matched USB byte for byte.

## MI.SP assertion around a JR delay-slot SC

JSI1 (#1533) passed 892 visits on each of two cold original
NTSC SummerCart64 boots with an Expansion Pak. The same JR and
SC run at `801AA1C4` and `801AA1C8`. A BREAK
at `801AA048` seeds BD clear before each visit. The TLB
probe finds no match for virtual page `0420A000` with ASID `9C`.

| Target | Initial EXL | Vector | ExcCode | BD | EPC | BadVAddr | EntryHi |
| --- | ---: | --- | --- | ---: | ---: | ---: | ---: |
| Aligned | 0 | Refill | TLBS (3) | 1 | `801AA1C4` | `0420A0E0` | `0420A09C` |
| Aligned | 1 | General | TLBS (3) | 0 | `801AA048` | `0420A0E0` | `0420A09C` |
| Misaligned | 0 | General | AdES (5) | 1 | `801AA1C4` | `0420A0E2` | `0420A09C` |
| Misaligned | 1 | General | AdES (5) | 0 | `801AA048` | `0420A0E2` | `0420A09C` |

The faulting SC preserved its store source and the guarded word.
Both mapped controls executed ERET after BREAK. Without another LL
the SC returned 0 with unchanged memory. With a fresh LL it returned
1 and wrote `00005A21`. The initial SC succeeded in both cases.
[The separate 1644 experiment](instruction-semantics.md#consecutive-conditional-stores)
isolates its effect on LLBit from that of ERET.

With 32 NOPs before RSP BREAK, both boots and both orders
saw Cause.IP2 and raw MI.SP go from clear to set in all four fault
arms. These sample bounds use the measured clear-HALT store
bracket and are in CP0 Count.

| Arm | Cause before JR | Cause in vector | Raw MI before JR | Raw MI in vector |
| --- | ---: | ---: | ---: | ---: |
| tlbs | 18–21 | 42–45 | 19–27 | 42–51 |
| tlbs_exl | 18–21 | 42–45 | 18–27 | 42–51 |
| ades | 18–21 | 42–45 | 18–27 | 42–51 |
| ades_exl | 18–21 | 42–45 | 18–27 | 42–51 |

Both cold packets also contain qualifying before and after edges
in every reciprocal arm. With MI.SP held, the masked controls
retain raw MI.SP while Cause.IP2 stays clear. The pending
controls keep both bits set. Sampling raw MI before JR can move
the later issue stamp. The analysis uses the independent
raw-post visit for comparison with the exception sample.

Cold Default and same-boot warm ALL passed 1,318 rows each
with zero changed outcomes. On the integrated cartridge NBI1
retained all 402 controls and its matched transitions. The
controller selection and USB command passed. Complete and
forced-incomplete USB and optical exports were byte-identical.

An earlier controller repeat exposed that Context and XContext
share a PTE base. The corrected cleanup writes XContext before
Context, as in the existing TLB tests. Both raw VPN fields stay
in the packet and the controller repeat verifies the full writable base.

The pinned ares replay passes all 892 visits. The pinned Mupen
replay retains the seed VPN2 on 444 AdES visits. It
preserves ASID `9C`, class, BD, EPC, BadVAddr, and the SC
result and memory. The raw IRQ timing remains separate.

### Short-row END replay control

The first integration opened #1156's last parked offer +215 and
+211 Count late on the cold and warm runs. The main ROM's two
replays opened at +6 and +6 Count. The earlier DPC snapshot
had already finished hundreds of Count before the offer. The
revised anchor retains that snapshot in registers and publishes
it after the END offer and post-offer sample. The replay allowance
stays at 48 Count. The two final opens were +5 and +5 Count.
The separate #1157 signed timing checks passed in both final batches.

The first cold #1022 median SP delta was -27,560 bytes.
The original lower bound of −27,500 bytes and the #1022 implementation
were unchanged. The two final passes measured
-26,824 and -26,696 bytes.

## #1456 direct-boot refresh window and demand edge

The unchanged IRF1 cartridge
`309775c2c42a109863958070ebd0ada4b64ac502b0f5f9fe371f644acee4c8cb`
completed 208 empty-queue and 48 PCM observations per independent
NTSC Expansion Pak SC64 cold boot. Both boots verify 104 RI
restorations. Pause intervals span 2,793–3,215 Count. The default
IRF1 procedure, original decoder's fixed −12 check and all
off-window controls remain in place.

| Cold I-fetch at nominal −12 | Older EverDrive, Count | Direct SC64, Count |
| --- | ---: | ---: |
| Vertical passing, refresh enabled | 78–84 | 86–91 |
| Vertical passing, refresh paused | 41 | 46–53 |
| Vertical inverted, refresh enabled | 52–62 | 29–68 |
| Vertical inverted, refresh paused | 25–26 | 26–29 |

The isolated vertical contrast with refresh paused is +17…+27 Count.
One −12 inverted-window visit has only +3 Count of refresh contrast.
The adjacent zero cut isolates +14…+30 Count of refresh contrast
across the four matched visits. The window decoder keeps the −12
sample and checks separate vertical and refresh effects over the
−12, 0 and +12 cuts with intersecting realized projected openings.
The EverDrive and direct-boot probes use different instruction
targets and scanout origins, so the absolute change includes
fixture placement.

IRF2 cartridge
`b49600f9bd28138df0f76d48578d58167a75a16b75f156cb6634f4abd67c8978`
completes 260 observations on each of two independent SC64 cold boots.
At nominal −12 the visible I-fetch is 4–8 Count shorter than the
closed-H_START passing-window control across four observed-edge
matches. At nominal zero, passing-minus-inverted clean D-load
time is +12…+26 Count across projected matches and +12…+22
across observed matches. Both far I-fetch controls put the
horizontal contrast within one Count.
At nominal −12 two D-load pairs show a vertical contrast and
two are equal. The first two cold captures, before the menu
correction, also retained one sign reversal at that offset.
Both native reference stacks complete 260 observations and
lack the measured edge effects. RI remains
enabled throughout IRF2. The first following VI transition is
bracketed to 28–54 Count on hardware. The raw packets retain the
preparation of the previous recorded demand and the reader's
separate Count open and close.

The unified cartridge passed 1,318 rows at cold Default and
1,318 rows at same-boot warm ALL, with zero changed outcomes.
The first corrected menu build reported 18 #1431 failures in its
cold batch. The matched main and the isolated and prior-suite
diagnostics passed #1431. The full replay uses the identical
cartridge and keeps the first anomaly alongside the passing
transcripts. The failing guard in the original cold run remains
unresolved.
The 165 host tests passed. The standard IRF1 rerun and the IRF2
parameter both pass through USB. The controller rerun's optical bytes
match USB, as does the independent forced-incomplete mailbox.

[Profiles and decoder](../cpu.md#direct-boot-refresh-window-and-visible-refill-edge)

### Dependent descending cache triples

The [DCT1 #797:3 profile](../cpu.md#dependent-descending-cache-triples)
runs a fixed 32-record LW/LWC1/LWC1 loop under visible NTSC AA0 and
an enabled empty vertical window. Descending and ascending use the
same touched lines and warmed code. Both include the cached spill
and reload and both dependent scalar addresses. The four cache
treatments verify all 96 tag identities and backing words.

Both independent direct NTSC SummerCart64 cold boots passed all
32 visits. All 84 signed comparisons in each boot use intersecting
measured launch apertures. Every resident issue interval was
306 Count. An additional Count spans the ending SYNC in every
qualified hardware visit. For 32 descending records the observed
issue times were:

| Cache treatment | Empty vertical | Visible AA0 | Visible minus empty |
| --- | ---: | ---: | ---: |
| Resident | 306 | 306 | 0 |
| Clean alias | 1,975…1,977 | 2,334…2,342 | +359…+366 |
| One dirty line per record | 2,410…2,411 | 2,921…2,934 | +510…+523 |
| All three alias lines dirty | 3,407…3,412 | 3,894…3,908 | +482…+497 |

Across visible visits the signed descending-minus-ascending
range was −7…+1 Count with clean aliases, 0…+37 with one dirty
line per record, and −13…+9 with all three dirty. The native stacks
both passed all 32 functional visits. Selected ares measured
322 Count resident and 3,250 Count for visible one-dirty
descending. Selected Mupen measured 290 and 3,266 respectively.
Both gave zero visible-minus-empty cost for clean refills and
+1,330 Count with three dirty aliases, versus the hardware
ranges above.

The scope ROM SHA-256 is
`75a8d04b87b69d0b7266a3e19f8c33743c3432006d184d145b89b63bf5eaa282`.
The integrated candidate SHA-256 is
`a90576ee42029c0aba0703627465e31c5e83633626aacaaac9d255c061d7af9d`.
It was built at `e86353b5` on main `73430988` with libdragon
`e356bf3f56f7` and the empty exclusion list. The archive retains
both cold raw packets, exact native components, the early TagLo
verification and the signed timing comparison.

Cold Default and same-boot warm ALL each passed 1,318 rows without
failure, unexpected skip or changed verdict. All 165 host tests
passed. The controller-selected 30,928-byte payload and deliberately
incomplete 1,108-byte cold mailbox both matched the USB originals.
Existing CMX1 passed all 288 visits on the integrated ROM.

## Repeated I-cache demand fills

The on-demand [IDR1 #1513:1 profile](../cpu.md#repeated-i-cache-demand-fills)
scope ROM is `2481185f6acce7ab4615cfedc843145c168bbbb5543a182f16d8f9c8e60c36e0`, selected from candidate ROM
`46b2366b2c3a097a8528e960886b80fe16976f95e344e7688f0f649f6f87cb48` at code revision `c3e2c13` with libdragon
`e356bf3f56f7`.
Both 30-second-off direct SummerCart64 NTSC Expansion Pak
boots passed all 96 visits and the timing grade. The addressed handoff
revision is `3392c6f751af8f4a5c29f392318bcf1354e285a67b150f6cd82ea9ee4ee07fe8`.
The raw packets are
`aa80d1aaa428a0c0e331c84e4df480e098ad5d54d03c799803f6fc01cd5021ba` and
`09335ca8fcb395a44e1fd1e950c93b158a5f2d61492a6d8f67dd668edb82ddb2`.

The warm pairs took 7 Count for one pair and 89–90 for sixteen.
Visible openings were 228–229 Count after the later
halfline-192 stamp, with 28–30 Count edge brackets.
The table uses signed collision minus its relocated warm control,
paired within each reciprocal visit. The last column subtracts
the one-pair penalty from the sixteen-pair penalty in the same
entry, placement and scanout cohort.

| Scanout | Separation | One pair | Sixteen pairs | Excess for 15 more pairs |
| --- | --- | ---: | ---: | ---: |
| Stopped | `24000` | +50 | +799…+837 | +749…+787 |
| Stopped | `80000` | +46…+47 | +703…+738 | +656…+692 |
| Visible AA0 | `24000` | +50…+51 | +885…+895 | +834…+844 |
| Visible AA0 | `80000` | +46…+48 | +858…+883 | +811…+837 |

At sixteen pairs visible scanout adds +49…+96 Count of
collision cost at separation `24000` and +128…+180 at
`80000`. The entry effect changes with placement and scanout.
All offsets and signs are retained independently in the packet.

The exact reference stacks under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
pass the returns, setup and backing guards on all 96 visits each. Ares reports a sixteen-pair visible-minus-stopped
contrast of −2…0 Count and Mupen −2…+1. Their maximum timing-grade
misses are −196 and −117 Count respectively. Ares prices the nonzero
entry byte by about 80 Count across the sixteen stopped-VI pairs at
either address separation. Mupen's corresponding difference is
0…2 Count. The hardware differences vary by entry and placement,
and bracket widths limit attribution to individual RDRAM events.

Both landing batches produced 1,318 rows and zero unexpected
outcomes. All 165 host tests passed. The controller, USB and optical paths agreed on the
completed 6,080-byte export and the
824-byte incomplete cold mailbox. USB also
verified the legacy IRC1 run. ROMs, source, signed comparisons,
packets and complete receipts are under
`Accu64Validation/runs/2481185f6acce7ab4615cfedc843145c168bbbb5543a182f16d8f9c8e60c36e0/`.

## Cached COP1 load spacing

The [CLS1 #797:4 profile](../cpu.md#cached-cop1-load-spacing) uses scope
ROM `ead108778aad005ac43cad6a85927f25a922a400ff65e0c98e6cfe1ee92ee198` from candidate ROM
`95e68f7ec81a4a3fbbde450b0820bf8f44da9e0405aa9c521082900cdff1ac76`. Code revision `85cb136`
uses libdragon `e356bf3f56f7`. The two direct SummerCart64 NTSC
Expansion Pak boots independently passed all 96 visits after
30 seconds powered off. Their raw packets are
`66578f186f4872ce5944bf347cb5e70559aae2904b40773837d7d57b31e46ca2` and
`0d2cdcab1759805e5192e3fdc2c4c080cbcfd9337364946be99d01f4111796ea`.

The table gives signed adjacent-minus-spaced CP0 Count after 32
iterations. Each value pairs visits with the same operand addresses.
The ranges span both line placements and both reciprocal orders.

| Cached operation | Operations per body | N64 | Ares | Mupen |
| --- | ---: | ---: | ---: | ---: |
| LWC1, distinct FPRs | 2 | -1…+1 | +15…+16 | -1…+0 |
| LWC1, distinct FPRs | 4 | -1…+1 | +47…+49 | +0…+1 |
| LWC1, same FPR | 2 | +15…+17 | +15…+17 | -1…+1 |
| LWC1, same FPR | 4 | +47…+49 | +47…+48 | +0…+1 |
| LW, distinct GPRs | 2 | -1…+1 | -1…+0 | -1…+1 |
| LW, distinct GPRs | 4 | -1…+1 | +0…+1 | +0…+1 |
| LW, same GPR | 2 | +15…+17 | +0…+1 | +15…+17 |
| LW, same GPR | 4 | +48…+49 | -1…+1 | +47…+48 |
| LWC1 then independent SWC1 | 2 | -1…+1 | +15…+16 | -1…+0 |
| SWC1 then independent LWC1 | 2 | +15…+17 | +16 | -1…+0 |

The hardware's one-iteration resident body takes 7 Count for both
load paths. An invalid first line raises the
earliest LWC1 bracket to 25 Count and the earliest LW bracket
to 25. The independent warmed operands retain valid tags.
Individual cold samples reach 26 Count with refresh active,
and CLS1 retains them separately from the lower-band grade.
Ares and Mupen preserve all 96 functional visits on the same ROM.
The signed results expose a surcharge on adjacent independent
LWC1 in Ares and a missing surcharge for same-FPR LWC1 in Mupen.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The addressed handoff SHA-256 is
`f05271f6986ea1257f64fafc561fef2de82865c1bc9f3a61b326ea3a54ac21cd`.

Cold Default and warm ALL each completed 1,318 rows without
unexpected outcomes. All 165 host tests passed. The controller
and USB paths matched all 12,040 optical payload bytes,
and the deliberately incomplete cold mailbox matched all
324 bytes. USB also ran the 32-visit DCT1 control.
The initial landing candidate had a single 21-Count early timing miss
in warm #1431. The same-lease baseline passed. The corrected CLS1 build
passed the full repeat. Independent #1431 scopes passed all 20 visits per
ROM and matched every command and cut signature. The corrected candidate's
live-linear entry and raw DP brackets shifted about 190 Count earlier
than main. Both post-admission intervals overlap. The timed overlay body
and scratch addresses match between the ROMs. The evidence locates the
scoped live-linear shift before successor entry. The original warm miss
is retained separately.

The scope, ELF, raw packets and signed comparisons are under
`Accu64Validation/runs/ead108778aad005ac43cad6a85927f25a922a400ff65e0c98e6cfe1ee92ee198/`.

### Cycle-level cached spacing and quiet first miss

The 192-visit #797:4 packet covers a two-iteration and a 32-iteration
resident bracket at the original issue PCs. The spaced spans are
25 and 355 CPU clocks. The same-destination pairs add 2 or 32 clocks,
and the four-load sequences add 6 or 96. The independent SWC1 followed
by LWC1 adds 2 or 32 clocks at the same two lengths. Both reciprocal
visits score each warmed arm separately.

The original cold grade used the earliest of the samples. The
quiet-row sweep fixes the refresh aperture and observes both Count
halves at each of the three DPC-relative residues. The one-iteration
spaced LW and LWC1 cases both take 49, 50 and 49 clocks. The adjacent
cases both take 50, 51 and 50. The additional clock is visible by the
end of the eight-slot body, including its loop control. The guest
scores every cold visit at the selected phase.

The calibration and reciprocal qualification packets are archived
with the [DLR1 phase controls](#dlr1-quiet-train-checkpoints).

## Dependent triple issue and writeback

The [DTI1 #797:5 profile](../cpu.md#dependent-triple-issue-and-writeback)
uses scope ROM
`a06320d5fb4012a0d0de678f1334134e8af80e11944e968dbad8213599efb16a` from candidate ROM
`857b44e0c0782244bb0e63bdd55af52ba13fdb5db209951d7da7a4b6097e2458`. Code revision `9f4b247`
uses libdragon `e356bf3f56f7`. Two 30-second-off, direct
SummerCart64 NTSC Expansion Pak boots passed all 184 visits each.
Their raw packets are
`b44f012dcde1dfa1d2fe1454bd40f04d69b53a100bd965a7b1fd1d0f2663148d` and
`8cb72bb420c56b71b2880612a59363539e0094d2aa52be078c3c07887480c434`.

The adjacent resident loop takes 338 Count on hardware
for 32 records. The table gives signed issue timing after spacing
minus the adjacent schedule, paired within each visit, scanout
condition and address direction.

| Spaced edge | N64 resident | N64 clean, empty V | N64 clean, visible | Ares resident | Mupen resident |
| --- | ---: | ---: | ---: | ---: | ---: |
| LW to independent SW | +0 | -47…-45 | -17…-1 | -16 | +0 |
| SW to same-address LW | -16 | -46…-45 | -16…+8 | -16 | -16 |
| LWC1 to MFC1 | -16 | -49…-47 | -16…-1 | -16 | +0 |
| All three edges | -32 | -95…-92 | -17…-2 | -48 | -16 |

Invalid indices minus clean aliases give -1…+1 Count with
empty V and -15…+15 with visible scanout across the matching
gap schedules. With just one aliased operand per
record and the adjacent schedule, first-only misses cost +583…+706
Count relative to resident and last-only misses cost +535…+650.
Visible-minus-empty costs +317…+333 Count for adjacent clean aliases.

The writeback table uses only visible visits and subtracts the
matching all-clean-alias issue span. One dirty victim means one
per record. First, middle and last refer to issue order in both
address directions.

| Dirty victims | N64 | Ares | Mupen |
| --- | ---: | ---: | ---: |
| First | +560…+584 | +704 | +688 |
| Middle | +569…+589 | +704 | +704 |
| Last | +575…+603 | +744 | +744 |
| All | +1536…+1557 | +2152 | +2136 |

Refill and writeback contrasts have larger spreads than the
resident issue measurements. The packet preserves the separate
Count stamps before and after SYNC so the comparison can retain
issue and drain independently.

Both exact emulator references passed all functional guards with lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`f275a514b310b5f731719d4a61c2af2712f0f9611f901e2ac4f285a1f1cba943`.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes. All 165 host tests passed. The 36,148-byte
controller-selected export and the 344-byte incomplete
cold mailbox matched USB. The same ROM passed the original 32-visit
DCT1 scope. Source, raw packets and signed comparisons are under
`Accu64Validation/runs/a06320d5fb4012a0d0de678f1334134e8af80e11944e968dbad8213599efb16a/`.

## Triple replacement timing

[DTR1 #797:0x10](../cpu.md#triple-replacement-timing) passed all
108 visits on each of two independent direct SummerCart64 NTSC
Expansion Pak boots. Both used scope ROM
`1be898045284be3fe53cd2432eaeaa774d2b2bbf9a647d8aee4baf48a7932308`.
The raw packet hashes are
`3b50a941ef3ff9d4ca1aa969a26a273766e7e3646b928817df207d81dc81918d`
and `252024a428c304035a36ea6484e95f4a314375cea508a41aade8a52162439909`.

The last deliberate RDRAM read before the train was the leading guard
at physical `0x1bc1bc`. Demand and alias began at `0x1bc1c0` and
`0x1be1c0`. The worker loop, middle LWC1, adjacent final LWC1 and final
MFC1 were at `0x801af800`, `0x801af81c`, `0x801af83c` and
`0x801af840`. The final LWC1 advances by one slot in its spaced arm.
The sampled RI edge brackets were at most 30 Count wide. The union of
realized opening-age brackets was +291…325 Count in the forward pass
and +547…581 in reverse. The latest possible post-SYNC age was 1,416
Count. VI passed halfline 192 before the RI poll and read 194, 196
or 198 after the train, with a live H window and an empty V window.
The quiet DPC sampler anchored all three CPU opening phases. Each
phase and treatment had identical reconstructed CPU clocks across
the two RI ages and two independent boots.

| Treatment | Adjacent CPU clocks | LW to SW spacing delta | LWC1 to MFC1 spacing delta |
| --- | ---: | ---: | ---: |
| Resident | 172 | 0 | −8 |
| First clean | 460…461 | −2…−1 | −2…−1 |
| Last clean | 436…437 | 0 | −3…0 |
| All clean | 1,010…1,012 | −24…−21 | −23 |
| First dirty | 1,203…1,205 | 0 | −3…0 |
| All dirty | 1,663…1,664 | 0 | 0 |

The table combines three exact phase rows for display. The ROM grades
every row against its own phase, with absolute clocks and signed
replacement deltas. In the adjacent schedule first-only, last-only,
and all-clean replacement add +288…289, +264…265, and +838…840 clocks
over resident. First-dirty and all-dirty add +192…195 and +652…654
over all-clean. The two COP1 dependency slots on the warm path
come from the instruction schedule. External memory time and SClock
alignment follow the controlled console measurements. The separate
post-SYNC stamp was four Count after the issue close in every visit.
[VR4300 manual §4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§7.5.6, COP1 timing](https://hack64.net/docs/VR43XX.pdf#page=230) ·
[§11.3.2, replacement and SClock alignment](https://hack64.net/docs/VR43XX.pdf#page=280)

The scout preserved the same timing values but could evict dirty
aliases belonging to the unmeasured tail during capture bookkeeping.
The failing first-dirty checksums identified backing updates in records
24–31. The final worker prepares only the eight measured records
and still compares the full backing and guard ranges. The original
32-record DTI1 and the later-load RSO1 profiles passed their independent
184- and 164-visit cold controls on the same executable. The compact
Default #797 single-edge preflight passed with 5,189 Count. Its 246 ms
host command-to-test-end interval includes report transport.
The host suite ran 431 tests with 42 optional skips.

The addressed handoff SHA-256 is
`fcfceb81c5d603713eed4f743671b966ce0b0860e640daba26a7c7507b224014`.
The ROMs, scout failure, request and raw packets are under
`Accu64Validation/runs/triple-replacement-timing-score-fcfceb81c5d6-scoped/`.

## Demand I-cache refill locality

The [IDL1 #1513:2 profile](../cpu.md#demand-i-cache-refill-locality)
uses scope ROM
`7cae796cdb55fb9fb8ac97e40f180cc10103c4e9dc12e042a9c9fe3615e9ec32` from candidate ROM
`8f00f22237ea953694f1688434659456ed16f6196ccd26e8e67dfd6be6430294`. Code revision `0895dbd`
uses libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 488 visits each.
Their raw packet hashes are
`7600ba1d5e679b5766929fa4cbe2943cdf0958000e2576d65a999855364389c3` and
`fed01c138bfde1c77a3ffd9502008c783961a8ee9a5af0548b61c2350aaa297f`.

The signed Count values subtract the relocated span from the
colliding span in the same reciprocal visit, with VI stopped.

| Physical placement | 1 pair | 2 pairs | 4 pairs | 8 pairs | 16 pairs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original near | +51 | +100 | +200…+201 | +400…+401 | +800…+801 |
| Original far | +47 | +90…+92 | +179 | +354…+356 | +707 |
| 10000, same 1 MiB region | +50…+51 | +100…+101 | +200…+201 | +400…+440 | +801…+828 |
| 10000, across 1 MiB boundary | +47 | +90…+92 | +178…+180 | +355…+381 | +707…+740 |

At one pair, the following values subtract the enabled empty-V
penalty from the visible penalty in intersecting beam-opening
apertures. Age is the programmed offset from the later edge stamp.

| Age in Count | Original near | Original far |
| ---: | ---: | ---: |
| 0 | +17…+35 | +17…+27 |
| 8 | +16…+27 | +21…+34 |
| 16 | +16…+21 | +13…+26 |
| 24 | +10…+20 | +13…+19 |
| 32 | +1…+3 | +2…+11 |
| 40 | +3…+4 | -1…+4 |
| 48 | +0 | -1…+0 |
| 224 | +0…+1 | -1…+0 |
| 768 | +0…+8 | +0…+8 |

The visible service effect is concentrated in early apertures.
The packet carries Count and VI_CURRENT brackets for the demand
and the programmed H_START window. These observations bound the
timing effect of scanout on this stream.

The stopped prime comparison subtracts the sham alias penalty
from the one-pair prime alias penalty. Every prime uses offset
`500` within its chosen 2 KiB page. Raw load Count, return values,
and return-to-demand intervals are retained.

| Prime page | Original near | Original far |
| --- | ---: | ---: |
| A page | -4…-3 | -4…-3 |
| B page | -1 | -1…+0 |
| Unrelated page | -1…+0 | +0 |

Both pinned engines passed all 488 functional visits. The
original near sixteen-pair stopped contrast was +688…+689 Count
on Ares and +768 on Mupen. The matched locality-dependent
slopes and early beam contrasts remain timing residuals.

The first timing-grade build reproduced a 704-Count cross-boundary
sixteen-pair minimum in both interactive selections. The two warm
observations used identical helper addresses and opening brackets that
overlap the cold captures. The calibrated grade includes that minimum,
with the same one-Count margin as the other stopped timing bands.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`d84eb6198c00c31de266466b9bdbf8dc50de998c546a8e17bf2c2ffa7572697f`.

Cold Default and warm ALL both completed 1,318 rows and zero
unexpected outcomes. All 165 host tests passed. Complete controller
and optical export matched the 47,872-byte USB
packet, and the deliberately incomplete cold mailbox matched
all 1,184 bytes. The legacy 96-visit IDR1 profile
passed on the same cartridge. ROMs, source, raw phase and prime
observations and signed comparisons are archived under
`Accu64Validation/runs/7cae796cdb55fb9fb8ac97e40f180cc10103c4e9dc12e042a9c9fe3615e9ec32/`.

## Cached COP1 load to arithmetic spacing

The [CLA1 #797:6 profile](../cpu.md#cached-cop1-load-to-arithmetic-spacing)
uses scope ROM
`af94f0299f779d3abf4879c5936fa293f9f09180b4279c1a2b243e6e44733b5b` from candidate ROM
`1a2eafaf47b736fcbd6a04c948996a97413d3050c6d07cc326ea80bf3884554c` at source revision `16cc018`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 88 visits each.
Their raw packet hashes are
`2bf0274cfab24f2c82f0ccc833b1eed2f597c5ec9031a52f685c1f19f3eab3a0` and
`4f66272384f8d7255a56867c1b6cd56f5d4f7fa06026f3c08227f4f3f9e36c01`.

Both cold boots measured zero adjacent-minus-spaced cost when
MUL.S used a preloaded operand or the first of four loaded registers.
Using the last loaded register added 32 Count across 64 iterations,
exactly one CPU clock per iteration, for both MUL.S and ADD.S
with either right operand. Both load-only controls measured 321
Count in both schedules. Spaced spans measured 353 Count for
MUL.S with 65,536.0, 449 with 2.5, and 385 for ADD.S with either
operand. Both Count half-phases occurred on each boot.

The sealed Mupen stack matches all 44 signed pairs and all 88
absolute durations. The sealed ares stack adds 32 Count to
adjacent-minus-spaced MUL.S when the input is independent of
the final load. It also measures every four-load spaced case
96 Count above the physical result, including the load-only control.
Both engine packets retain all 88 visits and pass every functional check.

`801AB700` opens the Count bracket, `801AB720` starts the load
slots, `801AB734` holds the arithmetic, and `801AB748` closes the
bracket. Each visit checks the four instruction-cache and four
operand tags before and after timing. The two cold captures also
reproduce both calibration captures' 44 pairs exactly.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes. The original #796 and #797 timings passed in both
batches. Host tests completed 165 cases with four optional scanner-dependent
skips. The same cartridge passed the independent 96-visit CLS1 control. Controller selection and optical export
matched the complete 12,812-byte USB packet. The deliberate
one-row incomplete cold profile matched all 348 exported bytes.

The exact reference lock is `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The addressed handoff SHA-256 is `0253720e2e41c46a62c0dfab390ef38b542c31b7bbb9b4b1e5dac9e0127c9fc0`.
The scoped ROM, ELF, raw packets, and signed comparison are under
`Accu64Validation/runs/af94f0299f779d3abf4879c5936fa293f9f09180b4279c1a2b243e6e44733b5b/`.

## Consecutive refill spacing and overlap

The [RSO1 #797:7 profile](../cpu.md#consecutive-refill-spacing-and-overlap)
uses scope ROM
`e3495b8c0fb680b37fc252c7d99a6b33e64cc4cd5ffce69cd39324ecc099a436` from candidate ROM
`19a66ea6ea467727f69c7b8ae65332e4c78c7df0a6f7afffc3b5e3902f60d212` at source revision `3a37c48`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 164 visits each.
Their raw packet hashes are
`d194d5f19d5821216ff65c225d0f56e30d6d7b07027ae6f25ce6b7bdc41e4e19` and
`f440bf58fed480ac618fb4128990691b1f6955589629a3faf9b44cf93dce059d`.

With empty V and the dependent consumer, advancing the final load eight
slots gives -45…-44 Count for three clean replacements, -23…-22 for
middle/last replacements and -24…-23 for last-only. The warm reference
gives -16 Count. Three clean replacements with the preloaded consumer
give -1…+1 Count at eight slots, and +45…+46 and
+45…+46 Count at one and four slots. With one dirty middle victim the dependent
contrast is +97…+99 Count, and with middle and last dirty it is
+4…+5 Count. All differences use each visit's zero-slot reference.

Visible all-clean replacement gives -97…-71 Count at the early beam
gate and -62…-28 Count at the later gate. The corresponding cold tail-load
differences are -1…+0 and -16…-15 Count. The tail measurement is a
demand completion bracket on the following cache line. Its timing can
depend on the beam at that demand as well as on preceding memory work.

The sealed ares and Mupen packets both pass all 164 visits' functional
checks. Their empty-V three-clean eight-slot contrasts are +0 and +0
Count, respectively. Their middle-dirty contrasts are +128 and +128.
The signed comparison file retains actual native/physical aperture
intersections for each matched-arm comparison.

The initial scouts left an unrelated valid tag at the tail probe index
in eight visits per cold boot. Both corrected calibration boots and
both scored boots verified every tail index invalid before timing.
Preparation installs the intended tail tag and then invalidates it
before the beam gate. The early packets remain in the archive.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes and zero verdict changes. Host tests completed
165 cases with four optional scanner-dependent skips. The original
184-visit DTI1 scope passed on the same cartridge. Controller selection
and optical export matched the complete 36,168-byte USB packet. The
deliberate one-row incomplete cold profile matched all 372 exported
bytes.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`d2b1855eca2739a2808d35ffdcd57b3ef56ede184f3a8cc29a63bf0f8808a94d`.
The scoped ROM, ELF, raw packets and signed comparison are under
`Accu64Validation/runs/e3495b8c0fb680b37fc252c7d99a6b33e64cc4cd5ffce69cd39324ecc099a436/`.

## Grouped conversion interlocks

The [GCI1 #797:8 profile](../cpu.md#grouped-conversion-interlocks)
uses scope ROM
`c427d3a84e0660f9b2a5014f4b5e82ebd449b42f66aa181379392edd5a1fe0c9` from candidate ROM
`56322b900d03f139c4ca65cc10a9f7551ebc9f653b6e2cfd5c30822fe96ba93b` at source revision `bc7e75d`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 60 visits each.
Their raw packet hashes are
`c3c22af4cf6c20f76014ece90604f4567d0d164645205af8a3d60a67a304b4ff` and
`4be4d7ae26eb3d620e911bd83333e744569f2005b81f22d82dd2546264a8597b`.

The copied tight and grouped warm loops take 2179 and 1827
Count, with the same packed hash as #796. Moving the NOP from the tail
to any of the four group boundaries preserves the unrounded CPU-clock
span. Moving it immediately after the first TRUNC.W.S saves 31–33 Count
over 64 packs. The phase stamps resolve this to 64 CPU clocks, exactly
one CPU clock per iteration for both mixed and even-only FPRs. The other within-train moves preserve the unrounded
span. Every relocation arm executes 37 instructions per iteration.

The isolated MUL.S → TRUNC.W.S and TRUNC.W.S → MFC1 pairs have zero
adjacent-minus-spaced CPU clocks for preloaded operands. Reading the
producer's destination adds 64 clocks over 64 iterations to each
adjacent pair. The two sealed engines match these isolated contrasts
and the tight warm span. Their absolute grouped spans are 1923
Count for ares and 1795 for Mupen. Both engines measure zero
CPU-clock contrast for the NOP after the first TRUNC.W.S relative to
the tail position. Ares also saves 64 clocks when the NOP moves to
the load-to-multiply boundary or inside the load train. Hardware
measures zero change at those positions. Both engines pass all 60
functional visits.

The runner checks every input and output line's data-cache tag,
all timed instruction tags, the packed output and FCSR. Both cold
boots exercise both Count half-phases. The grading bands permit
the corresponding Count rounding of the measured CPU-clock spans.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes and zero verdict changes. Both original #796
and #797 timings pass in each batch. The 88-visit CLA1 profile
passes on the same candidate. Controller selection and optical
export matched the complete 10,944-byte USB packet. The deliberately
incomplete cold profile matched all 388 exported bytes. Host tests
completed 165 cases with four optional scanner-dependent skips.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`b9f7eb81f3b05a8b22635fcef3799505c97e03f791c1bf352f4cb7ca8bd6708e`. The cartridge, raw packets and signed comparisons are
under `Accu64Validation/runs/c427d3a84e0660f9b2a5014f4b5e82ebd449b42f66aa181379392edd5a1fe0c9/`.

## COP1 refill recurrence phase

The [RRP1 #797:9 profile](../cpu.md#cop1-refill-recurrence-phase)
uses scope ROM
`f8778ea974d5e686aceae468ac09a07051b59124ee0865b69ec0feb67039d766` from candidate ROM
`f6c2eb7c10469f2c3aed89f149698ac0ff3528737c4b8057d4e3b4148d7ba8ef` at source revision `6ceff67`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 360 visits each.
Their raw packet hashes are
`221c899191734a89cd118362a6cbade058652b99ddfbee5164dd80e3f12f6b7a` and
`1bac34f2237ff4044bef8a1052c11884f276689370042f63524cccb8da7be93e`.

With preloaded MFC1 and three clean misses, advances 1 and 4 add
45…47, 45…47 Count respectively after subtracting the warm
contrast at zero or three recurrence NOPs. At one, two, four or five
recurrence NOPs those same advances add -1…4, -1…4
Count respectively. At zero advance with a final-line miss, the raw
dependent-minus-preloaded interval is 24…25
Count at zero or three recurrence NOPs, 1…2
with two or five NOPs, and 0…1 across the
single-record control. These are launch-overlapping Count contrasts.
The recurrence sweep resolves an accumulated timing effect without
assigning an RDRAM request phase to individual loads.

Both sealed engines retain all 360 functional visits. Ares measures
16, 16 Count for the warm-subtracted
advances 1 and 4 across the recurrence sweep. Mupen measures
0…1, -1…1. Both miss the hardware
warm timing grade in at least one cell. The raw packets retain the
following-demand, SYNC and total Count brackets.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes or verdict changes. The original RSO1 profile
passed all 164 visits on the same candidate. Controller selection,
USB and optical export agreed on the complete 82,168-byte packet.
The deliberately incomplete cold profile matched all 380 mailbox
bytes. Host tests completed 165 cases with four optional
scanner-dependent skips.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`09c47d9e4c02d7da680130b52670286907616ae797f04d0253e65e1602723f9a`. The cartridge, raw packets and signed comparisons are
under `Accu64Validation/runs/f8778ea974d5e686aceae468ac09a07051b59124ee0865b69ec0feb67039d766/`.

## Integer refill recurrence

The [IRR1 #797:10 profile](../cpu.md#integer-refill-recurrence) uses
scope ROM `73d9fb51c14758b53301fb18acc0f6d8421beac1b0e240b57ec876c48834bba6` from candidate ROM
`22ee568af2e66822e8d4a8c6798887940910b602baef4f4279133f4857167be5` at source revision `6019890`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 144 visits each.
Their raw packet SHA-256 values are
`ddb781fc1a1044f38019fc41ec070f204a7d29897d43f86ad3038b1112c2c706` and
`d7893660e3f91cc7bf251d1adb4cbe60e34e0211e55b4143313dfcb43b2cb603`.

The warm-subtracted one-slot advance penalty survives in the integer
variant. At zero and three recurrence NOPs it adds 43…47 Count
over 32 records and 11…13 over eight. At one NOP it stays
within -1…+2 Count at both lengths. The LWC1 arm with an
integer final move shows the same three-slot pattern. These runs show
that the effect persists without a timed LWC1 or MFC1, and the shorter
train shows a smaller penalty. The test holds the cache preparation
and issue geometry fixed while measuring the full train interval.
Physical demand and alias addresses are 0x1bc1c0 and 0x1be1c0. The
loop runs at cached PC 0x801ab840. Both are shared with RRP1.

All 144 visits on each sealed engine preserve the functional witnesses
and overlap the raw hardware opening brackets. With integer loads, ares
gives zero and Mupen -1…+2 Count across the matrix. The original
preloaded MFC1 arm gives ares 16 Count over 32 records at all three
recurrences, including one NOP, and 4 over eight.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original 360-visit RRP1
scope also passes on this candidate. Controller and USB selection both produce a
32,920-byte packet. The optical export matches the USB bytes
and identity on the same visit. The deliberate one-visit cold mailbox
exports all 380 bytes on both channels. Host tests run 165 cases with
four optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `ed07e5032b3d9b19782942f42e9884d43a5b9ce7f1c3f6676ca2764fa492e6bb`.
The raw captures and signed comparisons are under
`Accu64Validation/runs/73d9fb51c14758b53301fb18acc0f6d8421beac1b0e240b57ec876c48834bba6/`.

## Independent conversion throughput

The [ICT1 #797:11 profile](../cpu.md#independent-conversion-throughput) uses
scope ROM `34fd83a4adfb0f30aca495e5758588a1bc7ba87eddffa26d007d697e45469ab9` from candidate ROM
`8cf1ad7bbbfe650ae513466b8e706eb53268bd0b278ac000c48d5f7bbae96411` at source revision `18d1e33`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 50 visits each.
Their raw packet SHA-256 values are
`5f8d98126034a977561cf96f89cb94dbf196744e597561f37baf5b0eefbe2a4d` and
`fe3a2d7343f36c5b380edeb482f8753db81694a967764bd609e48283abc78bc4`.

Each additional independent conversion adds 256 CPU clocks over
64 iterations when it replaces a NOP, or four clocks per iteration.
The selected ares and Mupen builds agree with both console boots at
all six train lengths. Moving the tail NOP inside the independent
four-conversion train changes zero clocks at all three boundaries.

The grouped arm saves exactly 64 CPU clocks with a NOP immediately
after the first conversion, for both mixed and even-only FPRs.
The second and third placements save zero. Precomputing the products
and replacing the multiply slots with NOPs preserves this exact result.
Both sealed engines report zero for every internal placement even
though all 50 visits pass their witness checks. The precomputed arm
retains the operand loads, MFC1 transfers and the packing tail, so
their individual contributions remain open.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original 60-visit GCI1
scope also passes on this candidate. Controller and USB selection
both produce a 9,144-byte packet. The optical export
matches the USB bytes and identity on the same visit. The deliberate one-visit cold mailbox
exports all 388 bytes on both channels. Host tests run 165 cases with
four optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `9ff60d32cbf06eca222f69c59e153502e64de8ad137785488c61a4b01a07d661`.
The raw captures and signed comparisons are under
`Accu64Validation/runs/34fd83a4adfb0f30aca495e5758588a1bc7ba87eddffa26d007d697e45469ab9/`.

## Conversion boundary subtractions

The [CBS1 #797:12 profile](../cpu.md#conversion-boundary-subtractions)
uses scope ROM `15fb68bc84c0ca4dd0b18b193010247b381d1e60c6d465ce2a8e5b418d032f5f` from candidate ROM
`37625522d6f9f6cb02e0a1a62ebc63eab6fe48759128ed22c136608fc1e6ce1a` at source revision `8ad76b4`
with libdragon `e356bf3f56f7`. Two 30-second-off direct SummerCart64
NTSC Expansion Pak boots pass all 28 visits each.
Their raw packet SHA-256 values are
`3e5467547ac06585bb3f797ebe0297e7c09ce784d16d4d80584c6c728d9e1d81` and
`b146e2f98bea566f7f7f78739d41efe88cbf2aebaeadddb8361ffc9dcd26f334`.

Moving the tail NOP to immediately after the first conversion changes
both console boots from 3,461 to 3,397 CPU clocks over 64 iterations.
The saving survives removal of the timed LWC1s, MFC1s and packing,
including when all three are removed together. Swapping only the first
two conversions gives 3,461 clocks at either placement. The result
depends on conversion order in this layout. The swap changes both
the operand and register pair at the first slot, so their contributions
remain unresolved. Both sealed emulators report zero for every signed
placement change while passing all 28 functional visits.

Cold Default and warm ALL each complete 1,318 rows
with zero unexpected outcomes or verdict changes. The original
60-visit GCI1 and 50-visit ICT1 scopes pass on this candidate.
Controller and USB selection both produce a 5,184-byte CBS1 packet.
The optical export matches the USB bytes and identity on the same
visit. The deliberate one-visit cold diagnostic exports all
388 bytes on both channels. Host tests run 165 cases
with four optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `65e1ab391b7301f672cbd61b44fc8e0c780baa98b345181a2a902842d0d2a97e`.
The raw captures and signed comparisons are under
`Accu64Validation/runs/15fb68bc84c0ca4dd0b18b193010247b381d1e60c6d465ce2a8e5b418d032f5f/`.

## Integer refill pair phase

The [IRP1 #797:13 profile](../cpu.md#integer-refill-pair-phase) uses scope ROM
`f27f33b414a20c0addbd45ee3eb5a1b8bfb53ccc8ae84c520ec9524ead0ab67a` from candidate ROM
`f2518628711e9167b8db4b7fd022505262f885ea9cb30aea747705bfee3e4529` at source revision `44bfdcb`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 180 visits each.
Their raw packet SHA-256 values are
`b15af06e7279a7c7c771200adb5b0429e4218a19487ad226957905365d31fd92` and
`8fc5349948164225f102fe571a2c87d2d15c4bc545960979c111f400241058aa`.

At recurrence 1 with 32 records, advancing the final LW one slot
gives -23…-21 Count for the first/final miss pair and
+22…+24 Count for the middle/final pair after subtracting
the matched warm change. With eight records the corresponding
differences are -6…-5 and
+4…+6 Count. The other 32-record comparisons stay
within -1…+2 Count. In the affected recurrence, the earlier miss's
position determines the sign.

The one-record sweep keeps the same spill and following cold LW.
Its warm-subtracted move stays within -2…+2 Count across all
six final-LW positions with the backedge falling through. This
leaves the roles of the taken redirect and refill history across
records unresolved. The absolute one-record issue intervals with
two misses are 56…59 Count on the console and
66…67 on the selected engines. Both engines pass all 180 visits and
overlap every cold opening bracket. Their corresponding
32-record recurrence-1 pair contrasts stay within -1…+1 Count.

The guest holds IRR1's cached PCs and physical addresses.
Sixteen matched warm visits reproduce its tag, payload and
following-demand witnesses.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original RRP1 and
IRR1 controls pass. The controller, USB and optical exports agree
on the 41,128-byte packet. The deliberate one-visit cold export
matches all 380 mailbox bytes. Host tests run 165 cases with
4 optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `847704a40fc6905336c6b3e8b13cf92018db12db7c80cbafc342f0daddde06b1`.
The ROM, packets and signed comparisons are under
`Accu64Validation/runs/f27f33b414a20c0addbd45ee3eb5a1b8bfb53ccc8ae84c520ec9524ead0ab67a/`.

## Conversion operands and FPRs

The [COV1 #797:14 profile](../cpu.md#conversion-operands-and-fprs)
uses scoped ROM
`09e02b02218401a21140240600dc92ba75491faec15589ec3cddb24973f7d547`.
Both 30-second-off direct SummerCart64 Expansion Pak boots passed all 64
visits. The timed loop and Count bracket PCs match CBS1. The cached body
starts at `0x801ab7a0`.

Both reciprocal visits on both boots give the following CPU clocks over
64 loop iterations.

| Arm | Tail NOP | NOP after first | Signed difference |
|---|---:|---:|---:|
| Four conversions, original destination order | 3,461 | 3,397 | −64 |
| Four conversions, first two destinations swapped | 3,461 | 3,461 | 0 |
| Four equal values, either sign and exactness | 3,461 | 3,397 | −64 |
| Two conversions, f0→f1 | 2,949 | 2,885 | −64 |
| Two conversions, f0→f2 | 2,949 | 2,885 | −64 |
| Two conversions, f4→f2 | 2,885 | 2,885 | 0 |
| Two conversions, f2→f0 | 2,885 | 2,885 | 0 |

All four combinations of source-register order and preloaded value order
agree within each destination order. Swapping the destination fields alone
reproduces the original CBS1 first-pair swap. The three additional
two-conversion pairs all use f8 then f9 and preserve both source values,
the instruction slots and Count brackets. Only the pair writing f0
first saves a clock per iteration when separated. That matches the
unused-FT hypothesis for these three pairs, using normal TRUNC.W.S
encodings. Each visit checks the active results and inactive FPR
sentinels.

The 52 timing visits that preceded the F0 crossover have the same
whole-clock results and FCSR values on both amended boots.
Sealed ares and Mupen under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
pass all 64 visits on the exact ROM. Both give 3,397 clocks for every
four-conversion placement and 2,885 for every two-conversion placement.

Addressed request SHA-256
`79cac5b393520c0be705fed892f913386117907bb91edc84a2ef07d541dde008`.
Raw Count triples, signed comparisons and loaded component identities
are in `Accu64Validation/runs/09e02b02218401a21140240600dc92ba75491faec15589ec3cddb24973f7d547/`.

The amended candidate's cold Default and warm ALL each complete 1,318
rows with zero outcome changes against the qualified main base. Host
tests run 165 cases with four optional scanner-dependent skips.

## Integer refill and backedge

The [IRB1 #797:15 profile](../cpu.md#integer-refill-and-backedge)
uses scoped ROM
`c9d0f3e1f4971ff07e15a3de370939ee2cbed9cb3b434733b51f3bc8e989904d`.
Both 30-second-off direct SummerCart64 Expansion Pak boots passed all
180 visits. The larger copied image starts `0x4000` bytes above IRP1
at the same I-cache indices. The spill, demand, alias and observer
addresses match IRP1.

The signed numbers below are CP0 Count over the issue interval. Comparisons
use intersecting measured opening brackets within each reciprocal visit.

| Control | Direct SC64 across both boots |
|---|---:|
| First-load offset +4 minus +0 after warm subtraction, first-only miss | −2 to +2 |
| Register minus SW/LW with matched warm period, first-only miss | −49 to −46 |
| Register minus SW/LW with matched warm period, last-only miss | −1 to +2 |
| Fall-through minus taken after warm and single-miss subtraction | −2 to +2 |

The register-only control uses one additional recurrence NOP to
match the observed warm period of the SW/LW control within one Count.
Across 32 records, its first-only miss saving is about three CPU clocks
per record. This offset and spill crossover places the excess with the
immediately following spill in this schedule. The two-record and
32-record branch comparisons leave no resolved redirect effect in
the pair interaction at the available Count resolution.

Both pinned emulators pass all 180 visits. Mupen gives −17 to −15 Count
for the comparable first-only, warm-period-matched spill contrast.
Ares gives a longer SW/LW warm period that misses the one-Count
matching criterion, so its absolute stamps and same-recurrence
contrasts are retained separately. The selected reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

Addressed request SHA-256
`50030229c4ac661f9a47f8dc2cc2567df7d14d2a41c56567117eb1c63ddad0ff`.
Raw captures, loaded component identities and signed Count comparisons are in
`Accu64Validation/runs/c9d0f3e1f4971ff07e15a3de370939ee2cbed9cb3b434733b51f3bc8e989904d/`.

Cold Default and warm ALL each complete 1,318 rows with zero outcome
changes against the qualified main base. Host tests run 165 cases with
four optional scanner-dependent skips.

## VHC1 VI handler cache displacement

[VHC1](../cpu.md#vi-handler-cache-displacement) passes all 20
treatment groups and all 20 intact repeats on each of two
independent direct SummerCart64 NTSC cold boots. The addressed
request SHA-256 is
`621a543dab9734f48b616cec1cb23ec9fc0b8dce7a61789fde4dd8cdbce96d61`.
The scope ROM SHA-256 is
`35adbca4128d33df80670bf6e630171ae9acf41fda831d0f3f6f378ac8084e3b`.
The raw packets are
`9877ac0983f66cab8220dd26b7eea465452318b9a3046d931b8da1daf59c9f96`
and `d3ba13c8276e72713afd571ba6e26a6768a0219f95d8e313b78257b76a58be10`.

The fixed vector reaches the handler at `0x801a4400`, with
dispatch at `0x801a4460`, the Count wait at `0x801a6240`, stack
at `0x801b0800` and warm continuation at `0x801a6280`. All
treatments and repeats share +29…58 Count for interrupt enable
relative to the 508→510 beam bracket. The handler sees halfline
514 in each visit. Both boots preserve the expected cache tag
and dirty backing witnesses and restore all saved registers.

From vector entry to the first instruction after ERET, warm
service is 91–92 Count. Displacing I adds +238…+239 Count,
displacing clean D adds +539…+541, and displacing both adds
+790…+792. The paired combined-minus-isolated interaction is
+11…+14 Count through return. Entry through dispatch gives
−18…−16, followed by +23…+25 in the second block's data
measure. Dirty D victims add +422…+424 Count over clean
I+D. All intact repeats return to 91–92 Count.

Both selected stacks pass the functional and placement witnesses
under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares with the verified extended capture frontend gives +259
Count for I-only, +502 for clean D-only, +12 for the interaction
and +423 for dirty-over-clean. Mupen gives +267…+269,
+657…+659, −2…+2 and +302…+303 respectively. Timing remains
diagnostic.

The integrated ROM from `ed2c0f74`, SHA-256
`de578af9692604e8ff8bdd912c4771e1912eef06ccf659cd810b9e0be9f7c716`,
passes 1,336 rows each in cold Default and same-boot warm ALL,
with 261 expected skips and zero inherited verdict changes.
The host suite ran 166 tests with nine optional optical skips.

## DVO1 shared DP and VI dispatch

[DVO1](../cpu.md#shared-dp-and-vi-interrupt-dispatch) passes all
48 visits on each of two independent NTSC direct SummerCart64
cold boots with an Expansion Pak and the standard four-port
receiver. The addressed request SHA-256 is
`43d5071728ca1864c4332e3fe24b7775793ed8df2d3de91504bea91e1611bb26`.
The scope ROM SHA-256 is
`04b25281bafc2b02c9bdf491278c32cc3313987ad2ecd9deeca8119b4650d2f1`.
The raw packets are
`ff63d12e4c8e9d34cdc02ce5c5df333e5b66bed39064487651e70f5c048be7df`
and `bba560e8206fbdc8a025a92a116f1a9cffb7ebb8180333988ec56c4247d44100`.

The early DP vector precedes VI by 15,654–15,682 Count. With
the shared handler initially displaced, VI entry to first return
takes 80 Count after a delivered DP and 634–635 with DP masked.
The paired difference is −555…−554 Count. With warm tags,
early DP changes the same interval by 0…+2 Count. The held
visits see both bits pending before CPU unmask. In the second
near-compare warm visit, DP interrupts the post-VI work and
adds +102 Count to the paired VI-entry-to-post-close interval,
with no change in the first return interval.

The first near-compare warm visit orders DP before VI on both
hardware boots and observes it inside the post-VI body on both
selected reference stacks. Its masked offer apertures overlap across
machines. The raw DP offer-to-assertion brackets are +109…+178
Count later in ares and +139…+185 later in Mupen, comparing
each engine against both hardware boots. In the second near-compare displaced visit, DP is already
visible when VI reads MI. The console's entry-to-first-return
contrast against the masked control increases by +108…+113 Count.
Ares and Mupen give 0 for this contrast. The packet retains the
MI and ACK stamps for further localization. In the third
near-compare case, VI delays the live END offer past the post-VI
work. The corresponding masked visit has a different actual
offer aperture and is kept separate in the comparison.

Both selected stacks pass all 48 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
With the tested overlay's exact ROM, the early displaced
entry-to-return contrast is −543 Count in ares with the
verified extended capture frontend and −645…−643 in Mupen.
The previous VHC1 fixed handler and runner match their
qualified bytes. The scope retains signed timing for diagnosis.

The integrated ROM from `5b0afebe`, SHA-256
`8c78dbc7574387417ba4600505e90e1e70ee8faa5d25738e7c6fcc4d99bb91cb`,
passes 1,337 rows in cold Default and same-boot warm ALL,
with 262 expected skips and zero inherited verdict changes.
The host suite ran 166 tests with nine optional optical skips.

## CTR1 Count in a jump delay slot

Two cold direct SummerCart64 boots per profile passed all 88 visits of
[CTR1](../cpu.md#count-in-a-jump-delay-slot). The console was NTSC with
an Expansion Pak, four neutral controllers and an isolated 4 Kbit EEPROM
seed. Each boot followed at least 30 seconds powered off. VI was stopped
after crossing a field with empty scanout. The refresh-enabled test
(#1556) kept RI enabled throughout. The explicit guarded test (#1557)
resumed refresh after at most 1,284 Count and retained at least 45 ms of
enabled recovery before the next visit. Its full guest body ran in
about 3.98 seconds. The refresh-enabled body took 23.21 ms on each cold
scope boot.

The table reports signed displacement-minus-sham CP0 Count, matched
by route, consumer, effective Count half and reciprocal visit. Each
engine reproduces the same ranges in both refresh modes.

| Run | Route | To immediate consumer | To delayed value | Delayed value to closing stamp | Enclosing |
| --- | --- | ---: | ---: | ---: | ---: |
| Direct SC64 | First word, midline or sequential crossing | +25…+26 | +25…+26 | 0 | +25…+26 |
| ares | First word | −1…0 | +21 | 0…+1 | +21…+22 |
| ares | Midline | −1…0 | +23…+24 | 0…+1 | +24 |
| ares | Sequential crossing | +21 | +21 | 0…+1 | +21…+22 |
| Mupen | First word or midline | 0 | 0 | +24 | +24 |
| Mupen | Sequential crossing | +22 | +22 | 0 | +22 |

The warm-minus-sham timing contrasts are zero on original hardware.
There the displacement adds 50–51 VR4300 clocks to the enclosing
interval, and the immediate register and hot-store consumers already
reflect the added time within one Count of rounding. The grade checks
the enclosing contrast at +25…+26 Count and requires the cold-induced
increase through the immediate consumer to agree with it within one
Count. It also checks the warm absolute opening and enclosing times,
the immediate-minus-delayed value at −1…0 Count, and the delayed
value to closing stamp at 1 Count. The same-line sequential arms
qualify the warm and sham paths while leaving the retiring code resident.

The exact scoped ROMs are
`894b1c6dfc448327499a01f5dbb1c271672f87c82b50817f6e14c01b92ff35de`
and `786606d38c7280b302e6f718e4445bee61c0bd76704b4ead677ad6ab7403aa99`.
Both reference engines pass all cache, data and phase guards and miss
the in-ROM timing verdict on each ROM. ares replays use the selected
device objects and the verified extended packet frontend. Mupen replays
use the selected core, paraLLEl-RSP and Angrylion. The reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The archive keyed by the refresh-enabled scope ROM retains exact binaries,
all four console packets, native receipts and the individual signed cuts.

The integrated ROM SHA-256 is
`ab2320e70cdd4763980774636cf6a7daae586dccc9cef44e3842c5e5b2ca38cc`.
Cold Default, warm `ALL` and `SHUFFLE 1` each completed 1,341 rows with
no failures or unexpected skips. #1556 scored `TIMING_MATCH` in each
batch and in the targeted USB rerun. The runner's start-to-end progress
bracket for that rerun, including overlay load and cleanup, was 25.49 ms.
The guest body through cleanup was 23.21 ms. The case has no retries
and keeps RDRAM refresh enabled. The guarded case stays on demand.

The inherited #1038 serial DMA row reports `MATCH` instead of
`TIMING_MATCH` when one of its observations fills the shared cache
first in the shuffled batch. The Dec. 14 direct-console qualification
for ROM `5315bb3d8a2eb93a4f26ce06553f546828d72f727a326918685ece5ba09a9cc6`
documents the same order-dependent reporting behavior. The #1038
reporting code is identical on the tested base and candidate. Cold
Default and warm `ALL` retain all inherited verdicts.

## CTS1 delay-slot Count and the successor line

Two independent original NTSC SummerCart64 cold boots pass all 96
visits. Their signed successor contrasts span the same ranges,
with 120 within-boot comparisons at matched opening ages.
The fixed `JR` at `0x801a6224` and hot stack word at
`0x801b1d00` stay the same across the matrix. The compact
Default case takes 55.445 ms over USB including setup and cleanup.
[Fixture and replay](../cpu.md#resident-jr-target-and-displaced-successor)

With the target resident, the table compares a displaced successor
against the run with both lines resident. Values are signed CP0
Count unless the column gives CPU clocks explicitly. The
immediate column uses the register-copy arm. The independent hot
stack load returns its expected word in every visit and produces
the same slot and crossing contrast.

| Target byte | Architectural slot | Immediate copy | Successor stamp | Enclosing CPU clocks |
| ---: | ---: | ---: | ---: | ---: |
| +16 | 0 | 0 | +25…+26 | +50…+51 |
| +24 | 0 | 0 | +25…+26 | +50…+51 |
| +28 | +25…+26 | 0 | +25…+26 | +50…+51 |

At +28 with the successor resident, displacing the target itself
moves the immediate copy by +25…+26 Count. Displacing the successor
as well adds another +21…+22 Count to the architectural slot and
crossing stamps while the immediate copy moves 0…+1. This separates
the first target refill from the successor effect even when both
lines are cold.

The first candidate's cold Default and warm ALL both exposed a
+48 Count slot contrast at +28 with both lines cold and the
stack load selected. The enclosing increase was 95 CPU clocks
in each case. The slot and successor stamps still stayed exactly
one Count apart. The final score checks that local interval at
+28 alongside the phase-paired successor, enclosing-cycle and
immediate-copy checks. Both reproducing packets are archived.

Under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`,
Ares matches all 96 initial apertures on both boots and passes the
cache and data guards. It leaves the architectural slot and
immediate copy unchanged at +28 and adds +21…+22 Count from the
opening through the successor stamp. Mupen retains all 96 raw
visits on the bounded fallback, with a static RI bank and no
phase matches. Its slot and immediate contrast at +28 are zero
and its successor contrast is +22 Count. Thus the missing
architectural slot shift is separate from a change to the
immediate value.

The scoped ROM SHA-256 is
`3e2532734e600cbb1b715873da312861b60b24395a6697862bfe6e49206a0e6e`.
The two physical packet SHA-256 values are
`30bd317435438a170a50e4df13cf5db47abce00b3ac629a44869459bb59a4283`
and `8f7730cbc5cfad5857da47016c4ddb3034802cb2403acce88a949e8e8b608461`.
The original refresh-enabled CTR1 holdout passes all 88 visits on
the same build. Its packet SHA-256 is
`e1cfb2e3283fdd95413987a33800e351f31b04e56fc6a03638398a8cbecc7e24`.

Cold Default and warm `ALL` each returned 1,442 verdicts with
257 expected skips. All 1,441 inherited verdicts matched the
qualified `main` run, and #2465 scored `TIMING_MATCH` in both.
A separate cold boot replayed #2465, #1556 and #1710 in that
order. All three scored `TIMING_MATCH`.

The exact request revision
`ae994924a3982a48d3332584626297d76e2d961c0ce956f9260cc6e78a37524b`,
the ROMs, ELF, raw receipts and signed contrasts are preserved in
`Accu64Validation/runs/3e2532734e600cbb1b715873da312861b60b24395a6697862bfe6e49206a0e6e/`.

## PWI1 posted words before a demand I-cache refill

Two independent direct NTSC SummerCart64 boots pass all 72
visits of #2466. Each boot supplies 36 phase-matched comparisons.
All corresponding openings overlap across boots. Their enclosing
times differ by at most one CPU clock. The compact Default case
takes 64.537 ms over USB including setup and cleanup.
[Fixture and replay](../cpu.md#posted-words-before-a-demand-i-cache-refill)

The opening-to-delay-slot interval stays at four CP0 Count. The
table reports enclosing Count after subtracting each cell's
phase-matched zero-store control. The interaction subtracts the
warm-successor posted effect from the cold-successor posted effect.

| Cached `SW` at target +28 | Posted words | Warm successor | Cold successor | Interaction |
| --- | ---: | ---: | ---: | ---: |
| Hit | 2 | 0 | +14 | +14 |
| Hit | 4 | 0 | +30…+31 | +30…+31 |
| Clean allocation | 2 | +14…+15 | +14…+15 | −1…+1 |
| Clean allocation | 4 | +30…+31 | +30…+31 | −1…+1 |
| Dirty-victim allocation | 2 | +14…+15 | +14…+15 | 0…+1 |
| Dirty-victim allocation | 4 | +30…+31 | +30…+31 | −1…+1 |

With the cached store hitting and the successor cold, two to four
posted words adds +16…+17 Count. The enclosing absolute bands for
zero, two and four stores are 32…33, 46…47 and 63…64 Count.
With zero posted words, the cold instruction line adds +25…+26
Count whether the data store hits or allocates. With a data
allocation the posted cost is present in the warm-successor arm
and the extra instruction refill stays at +25…+26 Count. The dirty
victim backing word is verified before explicit writeback of the
demand line. The dirty and clean allocation arms give overlapping
elapsed bands. Individual write-buffer retirement times remain
unresolved.

The two reference stacks use lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Ares matches all 72 openings against each boot and passes all
functional guards. In the isolated cold I-cache arm it records
29, 29 and 33…34 Count for zero, two and four words. Its signed
emulator-minus-console differences are −4…−3, −18…−17 and
−31…−29 Count. Mupen returns 29 Count in all three arms. Its
static RI bank leaves all 72 visits unanchored, and it passes the
other raw guards. The Mupen values are within-run observations.

The scoped ROM SHA-256 is
`648e4d12a9b2ce2315c2c2194d87af02cdf0c90fb6e12101752eab4c7eb861ab`.
The physical raw packet hashes are
`1b68d2dba14b18c4cb0f32f9569711b2ef4c66e021ab6490ff1cd8c1d232bc7a`
and `24b5954adefd69d4215bbf78f198f6c01dfaa25a94d345bcfb061d309edf8514`.
The exact handoff revision
`0052be7fab1e05d5ade4fd57aab44a76e8613161d845236a15545bf4b41b6609`,
ROMs, ELF, receipts and signed comparisons are preserved in
`Accu64Validation/runs/648e4d12a9b2ce2315c2c2194d87af02cdf0c90fb6e12101752eab4c7eb861ab/`.


The unprofiled ROM
`32c7357668f79e20023e8d352ac0562eff419aa8076f7d63889b604d36dc8e51`
passes cold Default and warm `ALL` with 1,443 rows and 257 expected
skips in each batch. PWI1 adds the only verdict change relative to
the qualified `main` run. The cold replay of `2466 2465 2464 1556`
passes all four timing rows. Host checks ran 181 tests with ten
optional skips.

### Phase-conditioned PWI1 timing

The six-opening scout measured 216 visits. The two Count halves and
reciprocal orders agreed at each CPU/RCP residue. Hold the posted-store
count fixed and compare warm and cold successors after the same data
allocation. Every comparison adds 51 CPU clocks for either a clean or
dirty victim, including the zero-store controls. Earlier comparisons
between different opening residues could give 50 or 52 clocks.

| Effect | Launch residue 0 | Launch residue 1 | Launch residue 2 |
| --- | ---: | ---: | ---: |
| First data allocation, zero posted words | 45 | 45 | 44 |
| First cold instruction fill, zero posted words | 51 | 51 | 50 |
| Extra cost of two posted words on the first cold path | 28 | 29 | 29 |
| Extra cost of four posted words on the first cold path | 61 | 62 | 62 |
| Cold instruction fill following data allocation | 51 | 51 | 51 |

The hot-store, hot-successor control takes 14 clocks even with four
posted writes. The guest now requires each absolute duration implied
by the table and checks the eight-clock opening-to-delay-slot interval
separately. The instruction after the warm landing resolves the
delay-slot Count half at its original instruction address.

A second cold boot passed all 216 visits with the exact score and
adjacent landing witness. All measured durations matched the scout
cell by cell. Two warm replays also passed, taking 78.055 and 79.633 ms
from USB dispatch to test end. #2465 passed in the same warm session.
The ROM and packets are in
`Accu64Validation/runs/redirect-posted-phase-84a728425c60`.

## ZSU1 signed-zero COP1 and SWC1

[ZSU1](../cpu.md#cop1-signed-zero-store-use) measures 64 iterations of
eight independent operations from warm cached code. The empty body and
the store-only body both take 2,244 CPU clocks. The results below give
CPU clocks above the empty body for each full train. The dense train
and the independent-store train agree for each operand class.

| Operands | Dense or independent SWC1 | Immediate dependent SWC1 | Two-NOP dependent SWC1 |
| --- | ---: | ---: | ---: |
| MUL.S, 1.5 and 2.5 | 2,048 | 2,560 | 2,048 |
| MUL.S, either signed zero or ±1 | 512 | 1,024 | 512 |
| ADD.S, 1.5 and 2.5 | 1,024 | 1,536 | 1,024 |
| ADD.S, either signed zero | 512 | 1,024 | 512 |

The signed-zero multiply takes two CPU clocks per operation including
its issue slot. The ordinary multiply takes five. Either source can
supply the zero, and the two-zero and zero-times-±1 controls have the
same cost. ADD.S moves from three clocks to two when either input is
zero. An immediately dependent cached store adds one clock per
operation in every arithmetic class. The same-value independent store
and the two-NOP dependent store incur no additional delay. The closing
stamp to post-SYNC stamp spans four Count in every visit.

The ROM grades exact elapsed times and signed operand and store
contrasts in CPU clocks, including the opening half phase and both
reciprocal orders. The post-SYNC check expresses its four-Count interval
in the same half-Count unit as the other checks.

Two original NTSC SummerCart64 cold boots passed all 520 functional and
timing visits on scope ROM
`8a65b0db8a14c83223eae615cebc46015dd7dbf8104678a0e570bda903c6cf3b`.
The timed guest body through cleanup took 130.52 ms on both boots.
The full packet retains operand order, FCSR, all result and store
words, cache tags and signed visit comparisons.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares and Mupen pass all 520 functional visits and miss the timing
grade. Both count the ordinary and signed-zero MUL.S trains equally
when the other source is 2.5, and both miss the +256 Count immediate
store contrast. ares charges an additional 224 Count in the spaced
store schedule against its own independent-store control. The scope
archive retains the exact reference binaries or component identities,
the two physical packets and the signed comparison.

The integrated ROM `0e16f9ba76536cb61d6f22532f642357d879650b8136deaa65886a8d9d091230`
was built from `ef616e9eaac40934a411a11fff757aef83f0a388` over main
`8099593ea067c76bcd0ee2c6c8698fc68bd07abf` with the pinned SDK
`e356bf3f56f7` and an empty skip list. Direct-SC64 cold Default, same-boot
warm `ALL` and `SHUFFLE 1` each completed 1,354 rows, with 249 expected
skips. The cold #1443 miss of −3 Count matches the independent cold
main receipt, and warm `ALL` passes. No inherited verdict regressed.
The original #775 timing verdict is preserved.
ZSU1 runs within #775 by default on NTSC, with the original multiply
comparison first. The targeted case took 151.90 ms including
overlay load and cleanup (136.59 ms for ZSU1 by guest Count).
The copied 1,280-byte timing image and its scratch addresses match
the earlier cold scope. On the maintained #775 mailbox ROM, both
pinned native stacks pass 520 functional guards and reproduce the
timing misses from the original scope.

The original-console main comparison ran `7b168658`. The published
revision `8099593ea067c76bcd0ee2c6c8698fc68bd07abf` changes only the displayed revision in
loaded ROM contents. The host suite ran 170 checks with
9 optional skips.
The rebased shuffle retains the inherited #1038 timing verdict and
the #1157 cursor grade.

The earlier candidate against `251c9d0d` had a shuffled #1157 miss when
the active DPC cursor advanced by one 160-byte command at its closing
read. The exact previous main run passed at the same shuffle seed,
which orders the larger candidate registry differently. In each base
comparison the three #1157 timing helpers have the same bytes and
addresses in main and candidate. Both earlier transcripts are retained.

The first rebased candidate measured +335 Count in warm #871
against its +330 upper bound. The same-lease main control measured
+165, and 48 targeted runs on exact main measured +75…+290. Two
independent warm original-console records of the unchanged profile,
archived as `d30272cfccc1` and `a9ce3641449f`, measured +356 and +363.
The combined candidate uses +380 for the existing #870–871 grade.
The profile executes the original measurement and functional guards. The
same-lease main also recorded 796 Count in #1573 against its 800
lower bound.

A standalone #1558 registration on the newer base moved the resident
data and BSS by 96 bytes. In both full batches it measured +465 Count
for #1229 with an upper bound of +420 and missed #1443's PI band by
two Count. Its exact main control measured +419 for cold #1229 and
missed #1443's PI band by three Count. Running ZSU1 through the
existing #775 registration preserves main's resident addresses,
the #1443 overlay bytes and the #1229 sampling routine. Their
existing bounds remain in force. The independently captured #1443
packet locates the −2 Count miss in the blank, aligned first block
of visit 1. The bracket is 36,458–36,501 Count, with 36,460 as the
lower limit. Payload, guards and final cursors agree.

The reordered run measured −249 Count in #822, against its −245
lower bound. Exact main at the same seed measured −236 Count.
An earlier pre-grade boot of the same sweep, archived as
`d30272cfccc1`, returned −252 Count. The result retains its original
bound and is reported with both main controls.

## CMR1 mixed COP1 result interlocks

Two independent NTSC SummerCart64 ROM-direct boots of
`f114b8481c931d86f9c751f9e4a3c8d8397e9a923b530cb1e0acfc3cbbfc3460`
pass all 720 visits each. The raw packet SHA-256 values are
`450a805e1817768ecf6f040eb666831bcfc520bbe6b5830da706a26457bc8f37`
and `e8500253b72f9dd0acf6cd4ae545b8a236b858e785b9733fae31bf5b76db2330`.
Every visit passes its data, tag, FCSR and branch checks.
The signed contrasts agree for both Count halves and visit orders.
The final SYNC stamp is one Count after the last close stamp.

| Pair or result case | Independent, CPU clocks over 512 | Adjacent minus independent |
| --- | ---: | ---: |
| ADD.S→MUL.S or MUL.S→ADD.S, either source | 7,170 | +256 Count |
| SUB.D→SDC1 or MOV.S→ADD.S | 5,122 | +256 Count |
| ADD.S→equal-numbered GPR read | 5,122 | 0 |
| C.EQ.S→BC1T/F, both taken | 3,586 | 0 |
| CVT.W.S→MFC1, all five inputs | 6,146 | +256 Count |
| CVT.S.W→MOV.S, zero / nonzero | 4,610 / 6,146 | +256 Count |
| SQRT.S/D→MOV.S/D, ordinary / signed zero | 18,434 / 33,282 ordinary, 4,610 zero | +256 Count |
| SUB.S/D→MOV.S/D, zero source / cancellation | 4,610 / 5,122 | +256 Count |

One moved NOP removes each positive contrast. The single-pair
visits resolve the same cases as one extra CPU clock. The empty
body takes 10 clocks for one pair and 4,098 for 512. Against that
overhead the five CVT.W.S operands all take five issue clocks
before the MFC1 consumer. CVT.S.W takes two for integer zero and
five for 1 and 12,345. Square roots of +0 and −0 retain their
sign bits and take two issue clocks in both formats. A zero
SUB source takes two, while cancellation of nonzero values
takes three. The 37.625 conversion returns 38 with the FCSR
inexact cause and flag. [VR4300 manual §7.5.6](https://hack64.net/docs/VR43XX.pdf#page=230)

On reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares and Mupen each complete all 720 functional visits. Both
report zero for every adjacent-minus-independent contrast.
Ares matches the five-clock independent CVT.W.S rate, while
Mupen takes one. Ares charges the ordinary SQRT.D rate to its
signed-zero cases. The archive preserves the exact component
receipts and matches every reference row to both console boots
at the same Count half.

Cold Default, warm `ALL` and `SHUFFLE 1` each ran 1,356 rows
with 249 expected skips. #1578 passed every batch. The complete
targeted case took 75.60 ms including overlay load and cleanup.
Its captured guest interval was 72.90 ms. The guarded cleanup
restores FCSR and VI. The suite records the existing #817 timing
miss with its original grade. The separate ZSU1, GCI1, ICT1
and CBS1 replays preserve their original verdicts and complete
520, 60, 50 and 28 raw visits respectively.
[Fixture and decoder](../cpu.md#cop1-result-interlocks-across-opcodes)

## MDU1 VR4300 multiply and divide timing

[MDU1](../cpu.md#vr4300-multiply-and-divide-operand-timing) adds all twelve
multiply and divide encodings to the existing #777 warmed timing test.
Its 372 operand pairs each run six schedules in both reciprocal orders,
plus twelve matched arithmetic-free controls per schedule and order.
Every cold packet contains 4,608 visits. The two calibration captures
agree on every reconstructed CPU-clock interval despite alternating
Count halves. The ROM grades the calibrated absolute intervals and
the signed intervals against each corresponding control.

The measured integer costs match the NEC VR4300 manual's whole-pipeline
timings. Its COP1 timing sections predict the ordinary rates, the
finite two-clock cases, and the immediate-use interlock. The raw
records independently test the exact operand boundaries and count
the effect of an immediate MFC1 or DMFC1 in this layout.
[NEC VR4300 manual, Table 3-12](https://hack64.net/docs/VR43XX.pdf#page=76) ·
[Section 7.5.6, FPU execution time](https://hack64.net/docs/VR43XX.pdf#page=230) ·
[Table 7-14, COP1 timing and interlocks](https://hack64.net/docs/VR43XX.pdf#page=233)

The dense body issues 128 operations per visit. Subtracting the
147-clock empty body gives the following signed CPU-clock costs.
The final column includes each opcode's one issue clock.

| Opcode | Dense minus empty, CPU clocks per batch | Effective CPU clocks per issue |
| --- | ---: | ---: |
| MULT, MULTU | +512 | 5 |
| DMULT, DMULTU | +896 | 8 |
| DIV, DIVU | +4,608 | 37 |
| DDIV, DDIVU | +8,704 | 69 |
| MUL.S | +128 or +512 | 2 or 5 |
| MUL.D | +128 or +896 | 2 or 8 |
| DIV.S | +128 or +3,584 | 2 or 29 |
| DIV.D | +128 or +7,296 | 2 or 58 |

All tested integer operand widths, source orders, signed extrema, zero
divisors and signed minimum divided by −1 retain the corresponding
integer timing in all six schedules. The immediate MFHI and MFLO arms
and the four-instruction spaced controls have identical matched costs.
Replacing four matched NOPs with independent ADDIU operations leaves
the added arithmetic time unchanged in this aperture. The dependent
final reads close before the Count triplet.

For MUL.S and MUL.D, either signed zero or an exact power of two in
either source selects the two-clock path. The neighbors of one and
mixed significands stay in the ordinary band. This reproduces the
MUL.S issue result from the independently published #775 signed-zero
scope. For DIV.S and DIV.D the two-clock path appears with either sign
of a zero numerator. Division by ±1 or other tested powers of two,
equal nonzero operands, and exact or recurring nonzero quotients
stay in the ordinary band.

An immediately dependent MFC1 or DMFC1 adds one clock per operation
relative to the matched independent register. Four intervening
instructions absorb that dependency in this schedule. The raw report
keeps full FCSR and the actual HI/LO or COP1 result witnesses.
Finite, nontrapping COP1 timing is measured here. Timing of
NaN, infinity, subnormals, zero divisors and exception delivery has
no qualified bound from this sweep. #1802–1803 retain the independent
functional exception observations.

### Single-operation issue to use

The same test also measures 28 representative operand pairs in six
short schedules and both orders. This adds 480 visits with controls.
The opening Count stamp is four scheduled clocks before issue. The
immediate-use body then issues one arithmetic instruction, reads its
result into a GPR, uses that GPR, and takes the closing stamp. The
table gives the measured interval from issue to that stamp. The
arithmetic-free immediate control takes three clocks in the same
coordinates. The issue-only body closes at the same PC. Its final
dependent architectural read occurs after the timestamp triplet.

| Opcode | Immediate issue to close, CPU clocks | Issue-only, CPU clocks |
| --- | ---: | ---: |
| MULT, MULTU | 7 | 7 |
| DMULT, DMULTU | 10 | 10 |
| DIV, DIVU | 39 | 39 |
| DDIV, DDIVU | 71 | 71 |
| MUL.S | 5 or 8 | 4 or 7 |
| MUL.D | 5 or 11 | 4 or 10 |
| DIV.S | 5 or 32 | 4 or 31 |
| DIV.D | 5 or 61 | 4 or 60 |

The HI/LO transfers introduce no resolved wait beyond the delay
seen by independent instructions. For COP1, transferring a preseeded
independent FPR produces the issue-only interval, and transferring
the operation's result costs one additional clock. The dependency
cost disappears with four intervening slots. The measured end point
includes the transfer and first GPR use. Internal result publication
during the shared issue stall remains unresolved. The dense and one-operation paths grade the three-clock
drain against the observed closing half phase.

Both calibration boots reported the same CPU-clock elapsed and
signed contrasts for all 5,088 visits. Raw Count endpoints and their
half phases are retained. The scored ROM warms only the instruction
lines that contain the timing windows. The producer, consumer and
Count stamp PCs within each pair are fixed in scratch.

With reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares preserved all 5,088 functional observations. It matched 3,864
of 4,464 signed batch contrasts and 206 of 336 signed single-operation
contrasts. It reproduced the integer timing and missed the immediate
COP1 transfer wait and several operand-dependent COP1 classes.
Mupen matched 400 batch and 60 single-operation contrasts. Its
integer bodies advanced with the same elapsed clocks as their
arithmetic-free controls. In 636 visits it returned FCSR zero where
both consoles returned `0x1004` for an inexact result. The result
bits still matched. The archive includes exact native packets,
component pins and the independently joined signed results.

The manual's documented timing classes predicted all 4,464 signed
batch contrasts and all 336 signed single-operation contrasts in the
independent cold holdout. The measured issue-to-close intervals also
fix the contribution of the fixture's result transfer and first GPR
use. The new development guidance makes these documented predictions
the starting point for subsequent test designs.

The scored holdout used ROM
`ac4fad3115d7eb4b52c4fbaf9e4f46c61cd623413fe59f400fa72a5ce4ce01d3`.
All 5,088 visits passed in 174.06 ms of guest time. An earlier holdout
had a cold instruction fetch at the final drain stamp in spaced
single-operation arms, while its measured issue intervals agreed.
The final prewarm covers that stamp as well as the measurement
window. The timed instructions and their scratch addresses match
the calibration images.

Cold Default, warm `ALL`, and `SHUFFLE 1` on the integrated
ROM each completed 1,354 rows with 249 expected skips. The
existing #775 and #777 results passed in every batch. The complete
`RUN 777` took 196.63 ms with an overlay transition from group 61
to group 2. MDU1 itself took 174.06 ms by guest Count. The host
suite ran 170 checks with nine optional skips.

The full-suite comparison used candidate source
`a0352bfe49191b9bdf73f7e6a7c3c26b048ea4f0` and exact main
`fdb9845c90bf62c8efe4be1a7aa5738c24c55adf` in the same console
lease. The candidate's cold #817 result of +75 Count against
an upper limit of +64 also occurred on exact main under the
focused #817 repeat. Its warm #1443 result of −3 Count equals
the same-lease warm main result. The candidate's cold #1443
result of −3 also matches the independently archived cold main
`8099593e` in the #775 qualification. The #817 and #1443
overlay contents and load destinations are identical to current
main. The inherited misses keep their existing timing grades.

The addressed handoff SHA-256 is
`966bf358cdf75c1247182cce92252ec4feecf495837b9981a4032c69df76607d`.

## Cross-bank cached load issue

[CLX1](../cpu.md#cross-bank-cached-load-issue) runs in Default through
the existing #764 instruction baseline. The original NOP timing
comparison runs first. #797 retains its original timing comparison
and #797:4 retains the independently selectable CLS1 mailbox.
The first scored cartridge used manual-derived expectations from
the NEC VR4300 User's Manual, seventh edition.
[Load interlock, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[COP1 issue and dependency timing, §7.5.6 and Table 7-14](https://hack64.net/docs/VR43XX.pdf#page=230)

Each original-console boot completed 86 visits, including 78 scored
warm intervals and eight single clean misses. All warm intervals
matched the prediction exactly across two cold boots on scope ROM
`0a4b5e62c65fc7905fe17bb10aa7638bb0d55a94acdd225be3bc59785e140eb3`.
The 512-iteration independent pairs took 2,305 Count in both schedules
and both line placements. Equal numeric register indices across
the two banks preserved that timing. The true GPR base dependency
took 2,561 Count adjacent and 2,305 Count spaced for both integer
and COP1 consumers. The one-iteration controls agree after half-Count
reconstruction. The clean second miss added 16–18 Count, or 33–34
CPU clocks. Its adjacent-versus-spaced interaction was −1…0 CPU
clocks across four reciprocal pairs per direction.

The fixed composition took 3,585 Count with ADDIU after load
two or three, and 3,329 Count with ADDIU after load four.
Both earlier schedules place the final LWC1 directly before MUL.S.
The after-four schedule supplies one independent slot to absorb
the load-use delay. The pointer loads, load order, raw operands
and product are identical across all three placements.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both native references preserve all 86 functional visits.
Ares adds +256 Count for each adjacent independent mixed-bank
train and for the independent LWC1/LWC1 control. It ties all three
synthetic ADDIU placements, so the game's after-three divergence
remains a separate holdout. Mupen reproduces the
composition and independent pairs but misses the +256 Count
true-base contrast from LW to LWC1. Its LW→LW base control agrees
with hardware. The final native cold returns add 47 CPU clocks to
their warm one-shot controls. The archive retains the exact
reference component pins and all signed packets.

The initial scored #797 integration matched every manual prediction
on two cold boots. The 251.43 ms complete #797 run exceeded the
Default budget for the combined case. An intermediate #733 entry's
existing RI guard stopped both native references before they could
export CLX1. The #764 entry passed the original NOP timing and
exports all 86 visits on both references. The 608-byte scratch image
at `0x801ab600` is identical across the initial and final builds.

The full candidate completed 1,354 rows with 249 expected skips in cold
Default, warm `ALL` and `SHUFFLE 1`. #764 and the original #797
kept their grades in all three batches. The complete targeted #764
run took 51.82 ms, including overlay load from group 61 to group 2.
CLX1 itself took 31.20 ms by guest Count. The original #797:4 CLS1
control independently passed all 96 visits. The host suite ran 170
checks with nine optional skips.

The full-suite candidate `3cc43de9` and exact main
`3a96c2be99622f7b53b695ea99e711630cf74b28` use the same pinned
SDK and controller seed. The candidate's warm #822 result was −250
Count against the −245 lower limit. The same-lease main warm result
was −222. The pre-grade original-console archive `d30272cfccc1`
already recorded −252 on the same measurement loop. The candidate's
warm #1443 result of −2 Count is within the previously recorded
original-console variation. The preceding main qualification
`ac4fad3115d7` observed −3 on the ROM with the same loaded contents
as this main baseline. The #822 and #1443 overlay bytes and load
destinations match current main.

The addressed handoff SHA-256 is
`d9281b41047e7079eac44dee623c7884e172dee939a3342ead3577d75a94bb4a`.

## SRU1 single cached refill and independent arithmetic

[SRU1](../cpu.md#load-use-interlocks-across-one-refill) runs as #1579
in NTSC Default. Both direct SummerCart64 cold boots of
`1a2be28aeeb13a425502e19ce12d41bd9b5e661f071dd06443bb63dbace2b404`
pass 320/320 visits and the in-ROM timing grade. The packet SHA-256
values are `ea7e327bd30f77bee31f0247ca0dbdcad2037c7e7b2150912a0882bf8702befd`
and `dc410ec0ba8ba82b03c2b3572415adca3055c4ba2c0391ce02319692be7bf268`.
Their openings fall 266–268 Count from the upper RI edge bound and
296–300 from the lower bound.

| Comparison | Warm CPU clocks | Phase-matched cold CPU clocks |
| --- | ---: | ---: |
| Independent or one-slot-separated load use | 8 | 41–42 |
| Immediate LW→ADDIU or LWC1→MFC1 minus independent | +1 | +1 |
| One-slot-separated dependent use minus independent | 0 | 0 |
| MUL.S before LW minus MOV.S before LW | +4 | +4 |
| MUL.S after LW minus MOV.S after LW | +4 | 0 |

The immediate use's signed raw Count difference is 0 or +1 at
the two sampled halves. The cold multiply-before difference is
+2 Count, and multiply-after is 0. The warm four-clock cost also
shifts the load phase in the multiply-before arm. Comparing at
the bracket opening alone gives +3…+5 CPU clocks. The retained
decoder shows both comparisons and retains the absolute intervals.
[VR4300 manual §4.6.4–5 and Figure 4-17](https://hack64.net/docs/VR43XX.pdf#page=109) ·
[§7.5.6 and Table 7-14](https://hack64.net/docs/VR43XX.pdf#page=233)

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both engines complete all 320 visits with their data and cache guards.
Both expose a static RI bank bit, so the guest reports a missing phase
anchor. The unaligned raw captures report a cold immediate LW use
contrast of zero for ares and one CPU clock for Mupen. Both report zero
for the immediate LWC1 contrast and charge four extra clocks for MUL.S
on each side of the miss.

Cold Default, warm `ALL`, and `SHUFFLE 1` each completed 1,357 rows
with 249 expected skips. #1579 passed in all three batches. The
complete targeted run took 66.03 ms including overlay load and
cleanup. The corresponding guest interval was 63.80 ms. The host
suite ran 170 checks with nine optional skips.

The cold candidate recorded the known #1443 PI timing outlier at
−2 Count. Same-lease exact main `7aa8944a` reproduced the outlier
at −3 Count in warm `ALL`. The timed launch and raw interrupt
poll are at the same addresses and have the same bytes in both
ROMs. Earlier original-console cold comparisons also observed
−3 Count with this calibration.

The addressed handoff SHA-256 is
`5d64f6abdcc456ed9b1e7c89ef5b34b22f8b9b9af7bf0bbe5813fdafb4ee9f8b`.

## DPH1 dirty refill return and page handoff

[DPH1](../cpu.md#dirty-refill-return-and-page-handoff) runs as #1580
in NTSC Default. Two independent direct SummerCart64 boots of
`1fc12922266f180f719a6e14693e9b4113d11ebc6922613e05b51c000e14d2e6`
passed all 768 visits and the in-ROM timing grade. The raw packet
SHA-256 values are `d4eea4e0e230c2f749cff5a2c940af04401bd5d9b254a22327c91b7adb6045e5`
and `647c12ba04955f07128c3505af0b3136eee7c7a79fa0ff24950dc60e0f3b774a`.
Each boot has 384 intersecting pair/prefix RI apertures. The
openings are 274–279 Count from their upper RI edge bound and
304–311 from the lower bound. Both VI_CURRENT witnesses are zero.

The first miss takes 34–35 CPU clocks. The phase-matched change
from dirtying its victim is zero at every gap. The second miss's
victim-page minus demand-page contrast is +7…+8 CPU clocks
(+3…+4 Count) with a clean first victim and −11…−10 clocks
(−6…−5 Count) with a dirty first victim. The sign holds
through the 48-clock gap.

| NOP gap | Second miss, demand page, CPU clocks | Second miss, victim page, CPU clocks |
| ---: | ---: | ---: |
| 0, first victim dirty | 70–71 | 60 |
| 12, first victim dirty | 58–59 | 48 |
| 24, first victim dirty | 46–47 | 36 |
| 32–48, first victim dirty | 44–45 | 34–35 |

The decline from the first dirty victim ends between the 24-
and 32-clock gaps. Dirtying the second victim at gaps 0 and 12
leaves the first two intervals at their single-dirty values.
The extra cost appears at the trailing miss. It adds +28…+29 CPU
clocks (+14…+15 Count) with the second demand on the demand page,
or +21 clocks (+10…+11 Count) with it on the victim page.
[VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)

On reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both engines complete all 768 visits and agree with the data,
tag and CPU phase guards. Their static RI bank bit fails the
physical anchor. In the resulting unaligned raw intervals,
both take 48 CPU clocks for the first miss and give zero page
contrast. At gap zero, ares and Mupen take 71 and 72 clocks for
the dirty second miss on either page. Both reach 48 by gap 24.

Cold Default, warm `ALL`, and `SHUFFLE 1` on the candidate each
completed 1,358 rows with 249 expected skips and passed #1580.
The targeted runs took 127.20–127.33 ms including overlay load
and cleanup. The guest intervals were 124.12–124.94 ms. The
184-visit DTI1 and 164-visit RSO1 holdouts both passed their
original timing grades. The host suite ran 170 checks with nine
optional skips.

The candidate's #1556 cold-refill outliers were +43…+45 Count and
same-lease exact main `fd83f2be` reproduced +45. The #1556 overlay
is byte-identical across the two builds. The candidate also recorded
the previously measured #1443 PI outlier of −3 Count and #822
mixed-device outlier of −249 Count. The warm #870 short SI case gave
−283 Count. The same pre-grade #870 sweep in original-console archive
`973d65e23ae1` reached −303 Count with its existing workload.

The addressed handoff SHA-256 is
`b9634fa89453c2f9d9745e900780802ecb14e1b18e4945e4e6318aa66f93226b`.

## LRS1 load-return and resident store spacing

[LRS1](../cpu.md#load-return-and-resident-store-spacing) is the
Default NTSC companion to IRB1. Two independent direct
SummerCart64 cold boots of
`b7974a90dbec282a414b216e5111c7b6231a57c854b07cc2ecce8657b8e23e0e`
passed the ROM's grade and all 544 visits each. Their raw packet
SHA-256 values are `8ee8570e240cd706dc25dbedc4106bea0c5d878c12562d9526e309a80309ebbd`
and `41b5f406b74eadd9cf285d8f19a287e7118507ff834e16ba0f1f862fa674e7e3`.
Each boot has 304 signed comparisons with intersecting RI
apertures. Openings lie 275–279 Count from the upper RI bracket
and 305–311 from the lower bracket. Both beam witnesses are zero.

The warm one-shot ALU, resident LW and resident SW brackets
take 16 CPU clocks. The same-address SW/LW bracket takes 17.
The cold ALU bracket takes 49–50 clocks with either LW or LWC1
as the lead. The warm Default run exposed the 50-clock phase
before the original absolute grade covered it. Two separate
816-visit cold calibrations of `86458f2269f7cfdb5e32f01e7d05c741b8b5faab1be5f5ddea3abe5d06c8c58a`
crossed all six phases and reproduced the same absolute envelopes
and signed checks. The recalibrated scoped ROM
`2751c7dd0f0aa4ae92e8752c115d5bc6b4908e68954194024ff7f222e461139b`
passes all 544 visits with packet SHA-256
`7951022f3c579ac69da4860488a66f0b680fe45b63b6f26d2b26dea4c09e85b9`.
The two grades use byte-identical fixed workers.

The table shows the residual for either independent
resident LW or SW relative to the register ALU, after subtracting
each arm's warm time. Values are CPU clocks.

| Independent slots before the operation | One shot, LW or LWC1 | 32 LW records, tight | 32 LW records, one recurrence NOP |
| ---: | ---: | ---: | ---: |
| 0 | +3 | +96 | +96 |
| 1 | +2 | +48…+50 | +94…+95 |
| 2 | +1 | +1…+2 | +47…+48 |
| 3 | 0 | 0 | 0 |
| 4 | 0 | 0 | 0 |

The isolated SW-plus-LW control adds one warm CPU clock and
leaves the warm-subtracted excess identical to SW alone at
both tested gaps. The two recurrences produce different
32-record interactions, including a −31…−30-clock residual
from adding the reload at gap zero in the tight train and
+15…+16 in the spaced train. The isolated hit/miss comparison
locates the effect at a following cache user even without a
reload. [VR4300 manual §3.2.1 and Table 3-1](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[§4.6](https://hack64.net/docs/VR43XX.pdf#page=106)

Both reference stacks under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
preserve all 544 data, tag and Count-half witnesses. Their RI
bank bit is static and the guest reports the missing phase
anchor. The unaligned raw ares intervals show a one-clock
warm cost for the adjacent SW and a warm-subtracted −1.
Mupen adds one cold clock for adjacent resident LW or SW
after an integer miss, and gives zero after a COP1 miss.
Both have zero excess at gaps one through four in these
one-shot controls.

Cold Default, warm `ALL`, and `SHUFFLE 1` each passed #1581
with 1,359 rows and 249 expected skips. Targeted `RUN 1581`
took 168.76 ms including overlay load and cleanup, with a
166.37 ms guest interval. The 184-visit DTI1 and 180-visit IRB1
controls passed their independent grades. The host suite ran
170 checks with nine optional skips.

The same-lease baseline used exact main `1df5ceda`. It
reproduced the candidate's #817 mixed-device timing deviation
within one Count and reproduced the #1556 target-refill outlier
at +44 Count. The shuffled #822 result was −254 Count. The
earlier direct-console qualification of #1580 recorded −249
Count for this check.

The candidate warm batch recorded a −231 Count grade deviation
on #1575. The scored upper edge of −11,001 lay inside the
exact-main interval of −11,271…−10,745 Count. The two upper
edges differ by one 256-Count poll. The #1575 overlay is
byte-identical across the two ROMs. Each exact ROM then
passed 16 focused repeats with all VPR1 witnesses intact.
A later [compact calibration](rdp-raster.md#compact-mixed-dirty-interrupt-timing)
covers the independently observed endpoints.

The addressed handoff SHA-256 is
`c3679b5a1a5f4ff7e067ad8969d3a18480edd4a7ce24887b2c14eb3389784aa1`.

## ADR1 adjacent dirty replacement cadence

[ADR1](../cpu.md#adjacent-dirty-replacement-cadence) uses the fixed
cached LW at `0x801a62a8`, demand page `0x1bc000` and victim page
`0x1be000`. The prepared tags share D-cache indices. The loop visits
1, 2, 4 or 16 lines at 16- and 64-byte stride. The paced branch adds
64 cached instructions between loads. Both schedules issue the same LW
at the same PC after the same read-only RI marker and demand-page prime.
VI crosses a closed vertical field and stops. The test uses base RDRAM
and restores video through the guarded runner. It leaves refresh enabled
and checks that PI, SI, AI, SP and DP are idle.

The two calibration boots each complete 420 visits, including the
128-line tight control, with every tag, data, phase and RI witness.
Every eight-arm aperture overlaps within the selected CPU-clock
residue and Count half. The warm one-LW window is six CPU clocks.
A single cold LW takes 39–40 including four loop slots and the
Count runway, or 33–34 clocks above that resident control.

| Prefix loads | Tight dirty minus clean, CPU clocks | Paced dirty minus clean, CPU clocks |
| ---: | ---: | ---: |
| 1 | 0 | 0 |
| 2 | +33 | +10 |
| 4 | +99 | +28 |
| 16 | +495 | +136 |

The signed penalty is identical at both physical strides in every
compared short cohort. By load two, the penalty is already exposed
by the loop. The resident spacer cuts that penalty and leaves
a residual at both strides. The final SYNC bracket is two CPU clocks
from the last closing Count read in every visit, including the warm
control. It leaves the location of writeback within the preceding
train and closing instructions unresolved. The in-ROM grade checks
the absolute return and SYNC brackets, common phase and RI ages,
dirty-minus-clean at the 16-byte stride and its change at 64 bytes.

The independent 128-line tight walk keeps the original four-slot
addressing and loop shape. Calibration gives 4,801–4,802 CPU clocks
through loop return for clean and 9,051–9,056 for dirty. A
subsequent scored boot reached 9,057 on a valid phase-4 visit.
The grade includes that observed extent and the corresponding
+4,255-clock signed value. The short bands remain fixed across
all four observations. Installed assembly bytes are identical
across the calibration, first score and final grade ROMs. The dirty
post-SYNC stamp falls at 4,529–4,532 Count from the opening stamp.
The older external guest `6a36d5b5…` measures 4,531–4,571 Count
for dirty LW across two cold boots. Its address, launch and stamp
placement differ. The archive retains both historical receipts and
their embedded raw packets as a separate comparison.

Both final direct SummerCart64 cold boots pass all 420 visits
and the in-ROM grade. The exact cold scope ROM SHA-256 is
`5f720dd04170f69db315d8c87aa318f463a328a7fe874f3660b1b79dfeecd9e7`.
Packet SHA-256 values are
`67dbe319b1c5ed4f323e88f7b2e00072b717b13b3791edee5bc1b686d18711a7` and
`21121ee58489063fc1aa0f51153ee7e3d0cb2aa8db2e9af0200fb9c63c0e5871`.
The guest intervals are 108.83 and 109.02 ms.

The selected reference lock is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.
Both references complete 420 visits with all data and cache-tag guards.
Ares matches the one-load and paced controls and the tight 64-byte
short prefixes. With the 16-byte tight stride its signed values are
+36…37, +103…104 and +505…506 clocks at loads 2, 4 and 16. Its
16-load grade reports +506 against +495. Mupen's BANK bit stays
stationary. Its unanchored one-load window takes 53 clocks and
its tight 16-load dirty-minus-clean contrast is +300 at both strides.

The integrated ROM SHA-256 is
`14ac58816a37c343f5940472e1282c41f576e266f41013fab4ffdd37a45e1393`.
Cold Default, same-boot warm `ALL` and `SHUFFLE 1` each return
1,367 rows with 252 expected skips. DPH1, RRE1 and ADR1 match
in all three orders. Targeted `RUN 1589` takes 111.02 ms
including overlay load and cleanup, with 108.62 ms measured
by guest Count. The host suite runs 170 checks with nine
optional skips.

Exact main `f5bdacdb` runs the three corresponding batches in
the same console lease with 1,366 rows and 252 expected skips.
It reproduces the −2 Count #1443 deviation and the 43 Count #1556
timing outlier. The candidate's 44 Count #1556 cold result also
appeared in the immediately preceding RRE1 qualification.
The linked DPH1, RRE1 and #1556 sampler templates are byte-identical
and the PI payload starts at the same aligned ROM address.

The candidate warm #1217 maximum is 346 Count against the existing
375–470 band. At phase 8 in reverse order the disabled completion
is [7,377, 7,616] on both ROMs. The enabled bracket is
[7,593, 7,855] on the candidate and [7,779, 8,016] on exact main.
The enabled launch ages [779, 807] and [756, 785] intersect, as
do the completion brackets. Both visits return the same cursor
and parity. The sampler remains at the same PC with a relocated
console-type load. The record retains the different upper-edge
grades and the actual Count apertures.

The 24 focused exact-main cohorts use the original expanded SP read
probe and the same ROM. Recomputing the compact reduction from its
phases 8 and 12 gives maxima of 400–410 Count. Twenty-eight
enabled phase-8 visits share the candidate's RI snapshots, raw
parity and final cursor with overlapping launch brackets. All
28 completion brackets intersect the warm candidate bracket.
A separate cold candidate boot repeats the same enabled completion
bracket and scores a 356-Count compact maximum. Its eight focused
expanded replays yield compact reductions in the same 400–410 Count
range as exact main. The two compact upper-edge deviations fall
within a single completion poll. The existing #1217 grade remains
in force.

The addressed handoff SHA-256 is
`6047f73a1db972f8652e369cabecce214fc06fb942473d25e01ff28c160d462b`.

### ADR1 blank VI geometry

Parameter `2` passes all 288 visits on each of two independent direct
SummerCart64 NTSC boots. The matched quiet apertures use the DPC response
origin, a fresh rising RI BANK bracket and an enabled, high BANK snapshot
after SYNC. Each scored close is at most 864 Count from the earliest
edge bound. The independent post-window poll sees 254 falling edges on
each boot. Its other visits retain the timeout stamps. Both boots
deliver all 288 zero-clock video contrasts at matched openings.

| Tight prefix | Clean loop return | Dirty loop return |
| ---: | --- | --- |
| 1 | 39 / 39 / 40 | 39 / 39 / 40 |
| 2 | 76 / 77 / 77 | 109 / 110 / 110 |
| 4 | 151 / 152 / 152 | 250 / 251 / 251 |
| 16 | 601 / 602 / 602 | 1096 / 1097 / 1097 |

These are CPU clocks by DPC-relative phase modulo three. Both Count
halves follow the same pattern, with a two-clock final SYNC bracket.
Running the blank beam with either scale setting gives the same
pattern as stopping it. The unchanged Default scope passes 420 visits
on the candidate, including the separate 128-line clean control at
4,801–4,802 clocks. Parameter `2` takes about 242 ms by guest Count
on each boot. The original parameter `1` checkpoint replay passes
all 192 visits.

The handoff's ares and Mupen builds complete all functional witnesses.
With zero scales, both return the 16 clean loads in 818 clocks,
+216…217 above matched console visits. At normal scales and 16 dirty
loads, the signed differences are −68…−67 clocks on ares and −23…−22
on Mupen. With the beam stopped, the ares two-load dirty difference
is 0…+1 clock and Mupen matches every opening. Each comparison uses
the same prefix, phase, victim and video mode with intersecting
RI-edge apertures. The long walk crosses refresh opportunities and
remains an independent control. Native long clean timings are
6,570–6,577 clocks on ares and 6,573–6,578 on Mupen.

Scoped ROM SHA-256
`685d1e17f3fbd7ffb714fad6d734e32b0bdac3d62f758de550a9acc6ea644423`.
Cold packet SHA-256 values are
`a0dc5e6eeb6f91634e8908db7dba1009c414fee65cb3c6dc97a7eec0c03495a2`
and `c2db0577632b6c833eb7083abf95e90864e9d27a10194a7fd7587a88b2c59c18`.
Addressed request SHA-256
`bd8b31d7601b57b1d422b449f4b7926110a32b66d08d5c1ece2283ae66591067`.
[Raw format and fixture](../cpu.md#adjacent-dirty-replacement-cadence)

### ADR1 phase-2 long-walk calibration

The SBQ1 integration exposed a warm #1589 long dirty walk of 9,058
CPU clocks against 9,051–9,057. The same-lease baseline batches passed.
Focused replays on exact main `c894adc5` reproduced the excursion twice
in 26 runs. The unrepaired candidate reproduced it seven times in 16
runs. Every excursion had zero data, tag, phase or device guard flags.
The captured forward phase-2 visit brackets the launch at 273–303
Count after the RI edge. Both dirty endpoint witnesses read `0x7e3634`.
The clean comparison takes 4,802 CPU clocks, giving a +4,256-clock
penalty. Trials shifting the launch by −96, +6 and +96 Count retain the
clean behavior and reach 9,074 clocks in the dirty walk.

The grade accepts the observed extra clock in the witnessed forward
phase-2 cohort with the same 4,802-clock clean control and clear endpoint
BANK bits. The original launch and the exact 1,344-byte copied
sampler are used on both sides of the calibration. The repaired ROM
passes 34 focused runs, including two visits with the reproduced
9,058-clock result and +4,256-clock contrast. The raw records and
exercised layout control accompany the [SBQ1 qualification](rsp-dma.md#last-cpu-prime-and-sp-publication).

### Two-load spacing checkpoints

Parameter 1 shifts a fixed 64-slot budget around the second demand
and compares each Count-tapped path with the corresponding NOP path.
The first tap follows the first demand and the last tap is in the
loop-back delay slot. Both taps have the same time in the clean and
dirty treatments at all six opening phases. The NOP control has the
same second-load return and SYNC endpoints as the tapped path.

| Slots before / after | Clean at loop return | Dirty at loop return | Dirty penalty |
| --- | --- | --- | --- |
| 4 / 60 | 81 / 80 / 82 | 109 / 110 / 110 | 28 / 30 / 28 |
| 16 / 48 | 93 / 92 / 94 | 109 / 110 / 110 | 16 / 18 / 16 |
| 32 / 32 | 108 / 108 / 109 | 118 / 119 / 119 | 10 / 11 / 10 |
| 64 / 0 | 141 / 140 / 142 | 151 / 150 / 152 | 10 / 10 / 10 |

Table entries are CPU clocks in CPU/RCP phase-residue order. At 4 and
16 slots, the dirty train returns at the same absolute clock even
though the second demand reaches the interlock 12 clocks later in
the 16-slot arm. With 32 or 64 slots before the second demand, the
extra time stops shrinking at about 10 clocks. The penalty is already
visible at the second return and is unchanged across the remaining
slots and SYNC. This is consistent with the next demand waiting for
an earlier dirty victim to clear a shared resource, plus a residual
cost once the time available for overlap is used. The checkpoints
locate exposed latency without identifying the internal handoff.

The first checkpoint scout also exposed a long-walk entry with the
first beam sample already at line 2 and a one-Count compare bracket.
The closest passing visit at the same six-phase position returned
the same 4,801 clocks and observed the beam at 0 before launch and
4 after the walk. Starting the empty-window VI inside the sampler
after warming and tag inspection restores the pre-compare witness
with the established long-walk timing grade.

The first failure packet and both scoped verification boots are
retained in `runs/7916145d3ec87bdb0cda078013d844a8ece29f8777cc03ec64f80d9580a8ff9c`.

### ADR1 refresh collision in the long walk

Original NTSC Expansion Pak direct boots of #1589/`3` and /`4`
passed all 612 visits per order. The quiet scorer applied to 379
visits in each order, including both far-control streams at all six
DPC-relative phases. The full sweep takes 738–739 ms by guest
Count. Default retains the compact clean and dirty cadence
comparisons and the unchanged 128-line timing grades.

At the original launch age the dirty walk follows the quiet
recurrence through 80 loads. The first delay at 81 loads is 58–59
CPU clocks in both visit orders, and remains 58–59 through the 128
load cut. At +16, +24 and +32 Count the first delayed return is
at prefix 80 for every phase. At +8 Count the boundary includes
both 80 and 81. The clean walk follows the quiet recurrence
throughout. The drain adds the same two clocks after the closing
triplet on every visit, with no additional refresh excess at SYNC.

The three post-walk BANK observations produce a 20–38 Count
projection width across the two orders. Intersections are narrower
than the best single projected bracket in 536 forward and 558
reverse visits. The initial scout exposed a gap of two VI lines
between BANK toggles. Its next observed polarity had changed once,
and the 79-load duration still matched the quiet recurrence. The
final calculation labels each observation by its actual VI line
and retains any skipped toggle as a gap. The refresh brackets
leave the ordering within a dirty replacement unresolved.

The integrated Default control passed all 420 visits. Its 128-load
clean walk returned in 4,801–4,802 clocks and the dirty walk in
9,051–9,052. The spacing and blank-geometry holdouts passed all
192 and 288 visits respectively.

The rebuilt ares `d1e095b7` and Mupen64Plus `d9def020` candidates
passed the scored quiet portions of both new scopes. At matched
opening phases and overlapping BANK brackets, both follow the
original hardware through 80 dirty loads at the original age.
The first native timing difference from hardware is at 81 loads,
where ares adds 6–12 clocks and Mupen64Plus adds 8–14. That excess
persists at the 128-load cut. The ares executable was rebuilt
from the named source tree and has a different binary hash from
the archived a108 executable.

The addressed request SHA-256 is
`418ad7a608a9232a2a555852789f9b759c64177fff9ff41b169d0e04c075c990`.
Exact ROMs, the raw packets, the reconstructed launch brackets and the
source receipts are under
`Accu64Validation/runs/adr1-first-dirty-read-collision-418ad7a608a9-scoped/`.
[Fixture and decoder](../cpu.md#locating-refresh-in-the-long-dirty-walk)

### ADR1 continuous refresh crossover

Independent direct NTSC Expansion Pak boots passed all 468 visits
in both reciprocal orders of #1589/`5` and /`6`, in 566 and
564 ms by guest Count. They grade 9 and 15 returns on the
76–77-clock shelf and 48 and 44 on the 58–59-clock shelf. The
128-load holdout independently supplies four late-shelf matches
per boot. At the early opening, the first delayed return occurs
at load 81. Through the two later shelves it occurs at load 80.
All 79-load visits and the matched clean controls retain the
exact quiet recurrence. The graded excess is already present
at LW return, with two clocks remaining after the closing
triplet to SYNC.

The independent compare fit resolves opening age to 1.35–2.34
CPU clocks from successive Cause brackets. It observes a
526-half-line field and a line rate of 5958.3758–5958.3765 CPU
clocks across both boots. The held-out visits contribute 33
compare brackets and 99 coarse BANK brackets per boot, plus
14 and 13 valid old/new marker inequalities. Eight marker
visits have no observed BANK change across the marker and
stay diagnostic. The resulting public BANK aperture remains
about 32 CPU clocks wide. The fine compare-relative crossover
distinguishes the two repeatable costs while leaving the exact
internal read/write grants unresolved.

The preceding calibration isolated a reverse visit at VI
half-line 516 that targeted compare 4 of the next field. It
showed the expected fresh low-to-high Cause transition after
20,819 Count. Counting the seven intervening lines fixes the
setup timeout for this case. The scored plateau and existing
ADR1 timing bounds are unchanged.

On the exact forward cartridge, the pinned ares `d1e095b7`
and Mupen64Plus `d9def020` complete all 468 visits with
clear fixture guards. Ares differs on 61 scored returns by
−9…+16 CPU clocks. Mupen differs on 59 by −12…+15 CPU clocks.
Both retain the exact quiet recurrence. The original Default
scope passes 420/420 and the established forward prefix scope
passes 612/612 on the same source.

Addressed request SHA-256
`4670681e6056da96b8a2ec64d06f24dc2faec5abeb36e6d581ac5934581518d3`.
Exact ROMs, captures and signed comparisons are under
`Accu64Validation/runs/adr1-continuous-refresh-pair-4670681e6056-scoped/`.
[Fixture and decoder](../cpu.md#continuous-refresh-crossover)

### ADR1 active admission slots

The table below records the original slot conversion. The
[edge-slot replay](#adr1-refresh-edge-slot-convention) uses the same
packets, clock fits and schedules with the corrected convention.

The original forward and reverse ROMs were replayed with the
existing RI register service and returned-bit constraints. Their
independently fitted clock admits +30…+33 RCP slots after the prior
demand for all 24 graded high-shelf visits. This falls inside the
+27…+37 writeback interval. The 54-slot hold gives 51 extra RCP
slots before the next demand at +40 and predicts all 24 exact
76/77 CPU-clock returns. The 56-slot hold predicts three more
CPU clocks. The independent interior gate also grades six original
visits whose wider compare aperture left them ungraded in the ROM.
All six match. All six opening phases and both RI BANK states are
present in each original capture.

Selectors 7 and 8 passed all 708 visits each on independent
SummerCart64 direct boots on the original NTSC N64 with Expansion Pak
and the neutral four-port fixture. Both orders check 168 quiet
returns at the original fixed LW PC and the actual DPC-relative
phase. Each active block fit 48 markers and checked 12 held-out
markers. Its read/write projections admit one to four RCP slots per
visit. The stopped block retains an independent compare and local
BANK fit per visit, with eight to fifteen admissible slots. Every
near-edge isolated LW was compatible with its projected slot
interval. The before/after dirty-mask controls recorded
`0x0000` and `0x0200` respectively on both boots.

The same candidate passed the compact Default at 420/420 visits
and the existing forward and reverse continuous holdouts at 468/468
each. Of those holdouts, 17 forward and 18 reverse visits satisfy
the exact independent high-shelf gate. All 35 pass.

| Selector and mode | Unique terminal prediction | Compatible alternatives | Schedule contradictions |
| --- | ---: | ---: | ---: |
| 7 active | 10 | 187 | 1 |
| 7 stopped | 1 | 197 | 0 |
| 8 active | 10 | 188 | 0 |
| 8 stopped | 2 | 196 | 0 |

In selector 7 active row 107, the phase-4, 81-load visit returns in
5,759 CPU clocks with two drain clocks. Slot 3691 predicts 5,757
or 5,760 under the two holds. Original forward row 170 is the
closest phase-matched prior capture and also returns in 5,759,
with the wider 3691–3692 window. Thirteen original reverse ramp
visits also fall outside the candidate model. These transitions
remain observational.

On the original two ROMs, replay reproduced all 26 a151 high-shelf
misses at +1…+2 CPU clocks and 28 of 31 m150 misses at −3…+2.
On selector 7, both source-pinned engines pass the guest quiet and
fixture checks. The schedule analysis finds 0 active and 49 stopped
contradictions for a151 and 48 active and 59 stopped contradictions
for m150. Their active service marker fit requires the wider
returned-bit and BANK bounds. The a151 source rebuild has a new
executable hash. The m150 runtime and packet-runner hashes match
the historical capture.

The addressed request SHA-256 is
`b5699927cdcd151fc3f77febb06547ab0a407ad82769264b8387546ac6587e05`.
The unselected ROM SHA-256 is
`1b092233ac0e67feab6ba77eb6be25e26a1998e3ccad865c9837595c0339f727`.
Both original ROMs, the new scopes, raw observations, decoded matches
and native comparisons are under
`Accu64Validation/runs/adr1-active-admission-slots-b5699927cdcd-scoped/`.
[Fixture and decoder](../cpu.md#admission-at-the-active-refresh-shelf)

### ADR1 refresh edge slot convention

The independently fitted RI marker clock is unchanged. Map the exact
rational edge to the first RCP slot on or after it, relative to the
phase-aligned LW issue. The earlier subtraction of one half CPU
clock shifted the slot boundary after phase alignment. Both
priorities at a common slot and both possible holds remain enumerated.

| Physical scope | Visits | Contradictions, earlier → corrected | Single predicted return, earlier → corrected |
| --- | ---: | ---: | ---: |
| Qualified 5 active | 302 | 9 → 0 | 76 → 76 |
| Qualified 6 active | 302 | 22 → 0 | 78 → 78 |
| Qualified 7 active | 198 | 1 → 0 | 10 → 10 |
| Qualified 8 active | 198 | 0 → 0 | 10 → 12 |
| Qualified 7 stopped | 198 | 0 → 0 | 1 → 1 |
| Qualified 8 stopped | 198 | 0 → 0 | 2 → 2 |
| Earlier forward active | 302 | 0 → 0 | 77 → 78 |
| Earlier reverse active | 302 | 13 → 0 | 78 → 79 |

All 336 resolved returns and all 66 established high-shelf host checks
pass on six archived direct boots. The 72 near-edge isolated LW visits
at physical `0x1bc000` remain compatible, and 11 have a single
prediction. In reverse selector 8 row 368, the corrected slots 1–3
resolve a 39-clock first LW. The earlier bracket admitted slot zero
and its held alternatives. In forward selector 7 row 107, allowing
slot 3692 reproduces the observed 5,759 clocks in the prior-read stage
with the 54-slot hold. The 45 removed contradictions include
prior-read and prior-write contacts at demand `0x1bc4e0` and
prior-read contacts at `0x1bc4f0`, across all six LW issue phases.
The archived comparison preserves every candidate stage and row.

The independent RRG1 mask crossover associates 56 slots with a
dirty member of the refreshed group. In ADR1 the 48 mask-control
visits read zero before the primer and `0x0200` after SYNC. The 72
isolated visits read zero in the post-SYNC mask. Those endpoints do
not identify the mask at the edge. Of 36 active isolated observations,
25 agree only with the 54-slot alternative and 11 allow either hold.
All 36 stopped isolated observations allow both. The checker keeps
those alternatives independent of the measured duration.
[RRA1 RAM admission calibration](timing-state.md#rra1-ram-admission-at-the-ros1-opcode-slot)

The DSR1 terminal model measures relative to its stream's opening
Count stamp. Its fixed phase-4 stream recurrence already uses a
one-half-clock offset in that coordinate. Removing it without moving
the origin introduces 64 and 108 contradictions in the fresh
forward and reverse DSR1 boots, versus zero with its calibrated
conversion. The shared single-access service decoder uses the
opposite coordinate, age from refresh to the aligned RAM issue.
Its half-open age windows agree with an admissible ADR1 priority
for both holds. The ADR1 clock-fit and tie logic stay local to ADR1.

The exact native archives retain discrepancies. On selector 7,
ares a151 has 0 active and 52 stopped contradictions with the
corrected convention. Mupen m150 has 74 active and 57 stopped,
including 14 active isolated LW contradictions. Both active native
fits use the returned-bit fallback. The archive groups the misses
by candidate stage, issue phase and demand and victim addresses.

This decoder-only qualification uses the exact archived ROMs and
packets. The compact Default and both continuous holdouts retain
their prior guest verdicts. Addressed request SHA-256
`2407b063f2fa18d6478978a1cb3416a8bdfb30196ffb180f4bb22e004a2b3709`.
Replay inputs and comparisons are under
`Accu64Validation/runs/adr1-edge-slot-convention-2407b063f2fa-scoped/`.
[Fixture and decoder](../cpu.md#admission-at-the-active-refresh-shelf)

## JSI2 JR/SC retained BD and rising IP2

The direct NTSC SummerCart64 scope
`126132c600df6fff7bf6ebb6b442532f5c66ed8ecdb25c82e51ad45b396a5b23`
passes all 680 visits on each of two cold boots. Packet SHA-256 values are
`8030b890b84fb82d9822d3a86fc051141c407c2ea4a4534040f4fbfa794beda9` and
`8ce63e51b03f0d87ba698b0c5e33a39136d5dcd6a697a8d18f21bc949b0f44da`.
Each packet has 22 low, 47 rising and 8 high matched sweep cohorts across
the two BD seeds, separate Cause/MI observations and reciprocal orders.
Across the rising cohorts, the common windows from HALT release are
+19–21 Count at the first tap, +38–39 at JR issue, and +44–47 at the
final tap. First release through last acknowledgement takes 37.00 ms
in both packets.

With EXL set, both stores retain EPC `801AA048`. In the rising cohorts
their late pre-fault Cause is `00000024` or `80000024`, according to the
BREAK seed. The fault changes it to `0000040C` or `8000040C` for TLBS,
and `00000414` or `80000414` for AdES. The effective addresses are
`0420A0E0` and `0420A0E2`, respectively. With EXL clear, both seeds
produce BD=1 and the JR EPC `801AA1C4`. Both packets pass the masked and
held-pending controls and both mapped SC cases after ERET, with and
without a fresh LL.

The selected reference lock is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.
Ares passes all 680 visits and the matched transition check. Mupen
completes all 680, with 336 AdES failures at the existing EntryHi
discrepancy (`0051E09C` versus physical `0420A09C`). Its TLBS and
mapped rows pass. The legacy #1533 sampler is byte-identical to the
pre-change build, including the seed, JR/SC and both tap PCs. The
original two-console JSI1 scope remains
`240d67afbcb432909fe44c309937fe165c86369a1752fe48d64ad44a4d355486`.

The addressed handoff SHA-256 is
`2af810590001f771f2134d3d160302dcc6eaadc4617173cb84239feb9ae1f23f`.

The integrated ROM SHA-256 is
`aec5a54da88f6290b16c2a2229ab1c5a50b23873cdf1ccc735d4d05969af20d5`.
Cold Default, warm `ALL` and `SHUFFLE 1` each return 1,368 rows with
252 expected skips. #1590 matches in all three orders. The targeted
run takes 60.66 ms including overlay load and cleanup. Targeted #1533
passes all 892 visits and the original transition check. The host suite
runs 170 checks with nine optional skips.

Same-lease exact main `96a165e8` returns 1,367 rows per batch and
reproduces the 43-Count #1556 excursion and the low warm #1217 grade.
The phase-8 disabled bracket [7,436, 7,698] is the same on both ROMs.
The enabled brackets [7,819, 8,059] and [7,811, 8,049] overlap at
matching release ages, RI snapshots, parity and cursor. The archived
ADR1 run of the same main code also records cold #1556 excursions.

The candidate's shuffled #1573 returns 795 Count against the existing
800–1,050 band, within one Count of exact pre-change `3aba06e2` in
the archived ZSU1 landing control. The installed #1556 and #1573
sampler images and PCs are byte-identical to current main. The PI DFS
layout moves the aligned #1443 payload from `0x69000` to `0x69200`.
#1443 passes on both ROMs in all three orders. The published
comparison retains the full transcripts and timing bounds.

## NLL1 nested likely branch and LLD frame

The exact direct NTSC SummerCart64 scope
`96efc4f791319c6d3987d6342a4380e0a83f96c25a7c71d104ade94a7cfc482f`
passes all 240 visits on each of two independent cold boots. Packet SHA-256
values are `9093294296606cd1fda7cad62236e86e66dbc40055c5ff21543ea9577cd7d13f`
and `5e930f477c1734e70ff30fec00e2f11cbe49edd9132c1e4971591f2bc9da0f81`.
The two packets have byte-identical arm rows. Setup through the test loop
takes 11.988 and 11.979 ms by guest Count.

With EXL clear the general AdEL frame records EPC `FFFFFFFF801AA0A0`
at BEQL and BD=1. Its derived fault PC is `801AA0A4`, the assembled
LLD. With EXL set it retains EPC `FFFFFFFF801AA044` and the chosen
seed BD. All 48 fault visits per boot replace the primed BadVAddr
`0000000000001235` with `FFFFFFFFFFFFFB34`, preserve the LLD
destination and both private doublewords, and leave both target
markers clear. All 192 controls preserve the primed BadVAddr.
Aligned LLD and NOP reach the BEQL target. Annulment and bypass reach
separate markers. The three interrupt conditions report
MI.SP/IP2 of 0/0, 1/0, and 1/1 from the seed through the final frame.
The two BGTZ encodings give the same observations.

Under selected reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
ares passes 240/240. Mupen passes the 192 controls and flags all 48
misaligned cases. It records `00000000FFFFFB34` for BadVAddr with
matching EPC, BD, exception code, destination register and path.
The JSI1/JSI2 code images and installed symbol offsets are identical
to exact main.

The addressed handoff SHA-256 is
`f2b2c22db3b2197fb69a890cdc76a39bdb253ee03971ca37a46358cac1151982`.

The integrated ROM is
`c694d9f55f42ac1ec2689f9248e32f8fa4fcdc3b8ce39649905084f0a10180d8`.
Cold Default, warm `ALL` and `SHUFFLE 1` each report 1,369 rows and
252 expected skips. #1590 and #1591 pass in all three orders.
Targeted #1591 takes 16.17 ms including overlay load and cleanup.
The host suite runs 170 checks with nine optional skips.

Same-lease exact main `96313b9c` returns 1,368 rows per batch.
It reproduces the low #1217 and −2 Count #1443 excursions. The
matched #1217 disabled brackets are [7,446, 7,706] and [7,443, 7,703].
The enabled brackets are [7,818, 8,058] and [7,819, 8,059].
The matching visits share launch-age overlap, RI snapshots, parity
and terminal cursor. The #1443 aligned ROM payload remains at
`0x69200` in both cartridges. The candidate's #1556 excursions
of 42–43 Count are within one Count of the JSI2 landing captures
on the same main code, with byte-identical installed #1556 code.

The first candidate cold run reports #1588's missing-phase-match flag
before #1591 executes. Its installed template and placement match
exact main byte for byte. Same-lease exact main passes #1588 in all
three orders. A second exact-main cold boot and 32 targeted exact-main
runs also pass. All 32 raw packets retain a matching phase aperture
for each required RI port count and Count half.
The independent cold rerun of the same candidate ROM passes #1588
and #1591. Its only deviation is the measured −2 Count in #1443.
The original #1588 missed match remains in the archive, alongside the
cold rerun and exact-main packets. All original score bounds remain
in force.

## RWO1 resident load/store address overlap

RWO1 checks the absolute Count intervals and signed differences inside
Default #1592. The timed instructions, both warm operands, and the
store payload are held constant when changing the GPR base form.
The old LRS1 installed worker at `0x801a6000` remains byte-identical.
CWP1 retains the common-base same-word and same-line measurements.

The addressed handoff SHA-256 is
`49eebabef72c28c064a269dcb7e736e5a643e6a58f8e32cdd5b5cfae4dfeefa7`.
The exact NTSC SummerCart64 scope ROM is
`8afdfc237c44795ecb5af5ae4f9b8632f7815e84b4d7b1305cbd8c86199b722f`.

Two independent cold boots pass all 1,680 visits each. The packet
SHA-256 values are
`e02c52d50566e7e3c667dee284cf5d1c94e76a6f415b77c5b51edd6f9883d590`
and `879f61782d20871410f631a41a786fb10930eaa831f7305a32da92b8484d9f3c`.
Guest Count records 102.703 and 102.681 ms through cleanup.

Both boots measure 18 CPU clocks for the fixed bracket around each
independent store, its ALU control, and the one-slot spaced dependent
store. An immediate dependent LW/SW costs 19 clocks in the single
pair and 22 in the four-pair train, or one extra clock per pair.
The signed base-register and matched page-placement contrasts are
zero. Every warm instruction/data tag, Count half, writeback and
backing guard passes.

With selected reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
both emulators complete 1,680 visits with matching cache tags, data,
and Count phase. Mupen matches every measured interval. Ares adds one
clock per adjacent independent LW/SW and LWC1/SW pair in 20 of 21
placement/base combinations, giving 320 absolute timing misses.
The common-base +32 control agrees. Both emulators reproduce the
immediate integer store-data interlock.

The archived MRC1 visit 1 cut 30 reports zero cursor advance with and
without the held SP DMA on both physical boots. The broad Ares trial
has 64 and 32 bytes, respectively. Its conservative counterpart has
64 bytes in both. The tap brackets overlap in Count and the native RI
snapshot differs from physical. Thus the remaining mapped DPC progress
discrepancy is visible even with SP parked. The available brackets
do not separate DPC admission, fetch service and cursor publication.

The integrated ROM SHA-256 is
`4f6242b065fe9bba65505cb52c6757aa593ac95c5a01ace722f1f9489d1825e4`.
Cold Default, warm `ALL` and `SHUFFLE 1` each report 1,370 rows
with 252 expected skips and pass #1592. Targeted `RUN 1592` takes
106.07 ms including overlay load and cleanup. The host suite runs
170 tests with nine optional skips. The #1556, #1573, DPH1, RRE1
and #1217 timed samplers match the corresponding exact-main bytes.
The #1443 aligned PI payload base is `0x69200` in both cartridges.

Same-lease exact main `e4aa5d1c` reports 1,369 rows per batch.
It reproduces the existing #1556 timing excursion at 44 Count in
cold Default and 43 Count in warm `ALL`. The candidate records
42 Count only in warm `ALL`. The original bounds remain in force.
Exact main also records −2 Count in warm #1443 and a 337 Count
measurement against a 375–470 band in shuffled #1217. Both tests
meet their bounds in all candidate batches.

## RHT1 horizontal video state and return to a resident hit

RHT1 measures the LRS1 return-to-hit recovery at a fresh NTSC
half-line with RGBA16 320-wide timing. The empty vertical and
horizontally closed modes use zero H_START. The closed and visible
modes use the normal vertical window. The original stopped-VI LRS1
and resident RWO1 workers remain byte-identical and use their original
installed PCs. Each condition uses the same row order and
half-line targets for its respective visit. Quartets compare the
observed relative beam apertures on successive trial lines.

Both physical cold boots retain the exact +3, +2, +1, 0, 0
CPU-clock recovery staircase at gaps zero to four. The same result
holds for LW to LW, LWC1 or SW, and for independent LWC1 to LWC1 with
different FPRs. A hot lead takes 3 clocks to the separate first-demand
stamp and 16 clocks to the total close. A cold same-page lead at
physical `0x1bc200` takes 36–37 clocks with the empty or closed window
and 43–44 in the ordinary visible interval. The signed visible change
is +7…+8. The separate-page lead `0x1bca00` takes 43–44 in the
ordinary interval of all three modes. In both placements the primer
is `0x1bc700` and the resident operand is `0x1bc210`.

Some visible visits have longer service at overlapping opening
brackets. The calibration and repeated captures include both Count
phases and both RI bank-bit values. The longer outer ALU-equivalent
measurements reached 88–103 CPU clocks in the reciprocal packets.
An integrated cold visit took 86 clocks. Independent first-demand
visits in the longer interval took 87–89 clocks. The distribution
varies with launch history, and the cause remains open. The ROM
retains the extended observations while scoring the reproducible
nominal intervals. A signed recovery comparison in each visit order
requires a matching nominal quartet. Extended visits still have to
pass their beam, cache, backing and first-versus-total controls.

The addressed handoff SHA-256 is
`9680aa73338600c897eb989c6eda128a1f221865dc84f56b043c16c66f9d701d`.
The reciprocal direct NTSC SummerCart64 ROM SHA-256 is
`04216cb888d7bca74de07367ab7384512c03c617790d814a38c37362e8175764`.
The integrated ROM SHA-256 is
`0b21292d97a7a5a2146616b2c977c24ca8ae1b9269d0a381d1c6f0e01f3c4d4f`.

Under reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
Ares and Mupen both complete all 888 cache, operand, beam and phase
checks. Ares matches the independent read recovery in the empty and
closed modes. Its adjacent SW costs one clock when warm, giving a
warm-subtracted +2 instead of +3. Its visible first-demand contrast
is +10…+13 clocks at the primary address and +2 at the alternate.
Its visible signed recovery also differs from console. Mupen records
+1 on adjacent integer LW or SW after LW and zero at later gaps or
with either COP1 operand. Its first-demand interval is 50 clocks
across all three modes and both placements.

The archived Ares `75a079198a379340becc5a00077bad4e2a0a304f`
stage completes every new witness on the identical cartridge.
Its read controls report zero signed recovery at every gap with
an empty vertical range or H_START zero and a normal vertical
range. The selected stage reports the full console staircase.
Both Ares stages take 37 clocks to the isolated primary first-demand
stamp in those two modes.


Both independent cold boots of the final reciprocal ROM pass all
888 visits. The packet SHA-256 values are
`f9afcb6bfec547fa5acb40883019a2645f87b9416a1bd8207990cb20dcb8a7b3`
and `c1f3554e5b654a57ac9ed606d1816c3b89c397fb37662610e181225d5b063536`.
Both runs take 234.122 ms by guest Count. They retain six and one
extended visible intervals, respectively, including a phase-0
90-clock outer interval. The opening brackets are contained in
+993…+1028 Count. The 444-visit Default case uses the same fixed
body and every treatment once. Explicit #1594 retains both
reciprocal orders.

Cold Default, warm `ALL` and `SHUFFLE 1` each report 1,372 rows
with 253 expected skips and pass #1593. The targeted 444-visit
run takes 138.46 ms including overlay load and cleanup. The host
suite runs 170 tests with nine optional skips. The #1581 and
#1592 workers and the #1556, #1573, RRE1 and refresh-device
samplers retain their installed code bytes. The #1443 PI payload
has the same aligned base at `0x69200` on both cartridges.

Same-lease exact main `8f0608aa` reports 1,370 rows per order.
The candidate #1228 upper-endpoint metric is 344–345 Count against
the existing 370–420 band. The matched phase-12 enabled completion
brackets agree to one Count. Both disabled brackets overlap by
at least 170 Count, with the same RI observations, parity and
terminal cursor. On exact main, 16 focused sweeps reproduce the
out-of-range #1228 grade at 360–364 Count over all phases. The 32
phase-12 focused pairs take 393–395 Count. The candidate's
shuffled −3 Count #1443 deviation matches earlier original-console
captures.
The archive retains both complete integrated runs, the raw
refresh comparison and the focused exact-main transcripts.

### Reciprocal holdout and extended service

During CRS1 integration, the original #1594 holdout returned all 888
RHT1 visits with zero data, tag, phase, and per-visit edge errors.
Three reverse visible cases lacked a nominal quartet. These were
LWC1 at gap four and SW at gaps zero and one. Their beam-age
brackets intersected, and each phase had an extended return in the
treatment or its ALU control. The raw packet SHA-256 is
`6eb26cc8e32b214b7733834401feeb8f3875f31880ec00414a2cd29391cd6831`.
The reciprocal scope can gather bounded supplementary rows on
fresh visible lines in the same order. The ROM requires an actual
nominal quartet with intersecting openings and scores its original
recovery cost. Packet version 2 preserves the first 888 records and
appends each supplementary observation. The installed sampler image
matches the pre-change image byte for byte.

The final same-console gate passed both targeted #1594 repeats.
The second appended eight visits in two reverse quartets at lines
60–88. With intersecting openings, the gap-zero and gap-two LWC1
successors give +3 and +1 CPU clocks of warm-subtracted recovery.
Its version 2 packet SHA-256 is
`125622faac66353a432b1735026afe33992ca12d099d887e6a3c063306f74aa7`.

## RPB1 VI primer and framebuffer placement

The addressed request SHA-256 is
`cf89b75b931b594df87e02b5a9365f027cafb9e9f969ac6354d64df037f55441`.
The scored scope ROM SHA-256 is
`a8af9daa889f253c04acc94dbf745ae04b495ebf13d3723653814120be840ce5`.
It uses #1594 parameter one. The parameter-zero holdout ROM
`e57e3ac2105983c56c1687dccd168320979c3765bed98d91ea69c02328e923c2`
passed all 888 original reciprocal visits. Its packet SHA-256 is
`3efaaf2ad7776016aa31fe3acdd11569f47c3c889e464470f64786e262dc3315`.

Both direct NTSC SummerCart64 cold boots passed 576 scored visits.
The packet SHA-256 values are
`327ee4a2ae2ec44b3f5c1018e3cfedaa2904e17a28a446649cb942d8b709ba14`
and `68c1f709130b1477927a646bbffe6731cbd6cb2521d15fa6b0e56d8d2d9c05d3`.
The primer medians below are in CP0 Count.

| Physical VI origin | Empty V | Closed H | Visible |
| --- | ---: | ---: | ---: |
| `0x1ced80` | 17 | 21 | 21 |
| `0x0ded80` | 17 | 17 | 17 |
| `0x3ced80` | 17 | 17 | 17 |

All 256 closed-H and visible primers at `0x1ced80` take 20–21 Count.
At both moved origins 16–17 Count dominates, with occasional 20–21
Count visits in each window. The primary cold refill takes 36 CPU
clocks at the original origin with empty V or closed H and 43–44
with visible scanout. At the moved origins the nominal primary
interval is 36 clocks in every window. The alternate nominal
interval is 43–44 throughout. Two late visible cold demands at
`0x3ced80` take 81 and 87 clocks and remain in the raw data.

The pre-edge read closes 301–381 Count ahead of the edge. Both the
cached and uncached precursor arms retain the nominal placement
contrasts. The shifted post-edge primer opens at a median +839 Count
from the upper edge stamp, compared with +837. Its return-to-demand
gap moves from a median 141 to 140 Count. These measurements localize
both effects to the tested framebuffer placements. Internal bank
selection remains open.

The phase-resolved scope grades the nominal primer interval and the
isolated primary and alternate cold-refill intervals independently.
Both engine replays complete all 576 functional visits under
reference lock `e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`.
The pinned Ares reports a 17-Count median for the original origin with
H_START closed. The pinned Mupen reports 1 Count for every post-edge
uncached primer. Both miss the scored 20–21 Count original closed-H
interval.

Integration also exercised two older timing tests. Prior layout-matched
console runs traced #911's excess latency to unrelated dirty tags in
its measured cache indices. The test now clears those indices before
timing and uses its original bounds. The first RPB1 integration passed
cold Default. Warm ALL reached the independently reproduced 9,058-clock
#1589 dirty-walk interval. The exact-main control passed both batches.
The integrated revision admits the extra clock only when the matched
Count brackets overlap the calibrated refresh aperture, both endpoint
BANK bits are clear, and the paired clean walk takes 4,802 clocks.

Integrated ROM `a64b47d5b1f612f56ce05a8d1e79288e61e73fb61dd015cf69ab4b9945e2ef91`
passed the full cold Default and warm ALL batches. Both matched the
exact-main outcomes across 1,388 rows, including 256 expected skips.

[RPB1 fixture and commands](../cpu.md#vi-primer-response-across-framebuffer-placements)

## SSR1 posted store and SYNC across exception return

[SSR1 #4064](../cpu.md#posted-store-and-sync-across-exception-return)
passed all 2,112 visits in each of two independent NTSC Expansion Pak
direct boots. Every reciprocal visit agreed in the first-instruction
and post-operation Count brackets and the exact late span. The six
guarded DPC phases and rising BANK reference covered every treatment.
The latest closing ages were 725 and 726 Count ticks within the
752-tick quiet guard.

| Landing and cut | Adjacent SW increment by CPU bus residue | First zero increment by residue |
| --- | --- | --- |
| Cached, first instruction and ALU | 0 / 0 / 0 CPU clocks | 0 / 0 / 0 gap slots |
| Cached, MI_VERSION and its use | 10 / 11 / 11 CPU clocks | 10 / 10 / 11 gap slots |
| Halted SP IMEM, first instruction and ALU | Delay visible at first Count, 9 / 9 / 9 clocks at the exact bridge | 7 / 8 / 9 gap slots |
| Halted SP IMEM, MI_VERSION and its use | 9 / 9 / 9 CPU clocks at the exact bridge | 7 / 8 / 9 gap slots |

The cached MI read still sees pending traffic after the cached
landing. In the SP arm the difference is already present at the
first instruction. The MI read and its use then add 12 clocks both
with and without the store. SYNC substitutions preserve all observed
timing cuts for every gap in both orders. The matched JR and ERET
timing cuts also agree. The route and Status witnesses distinguish
their delay-slot and EXL behavior. The measurements resolve the
CPU-visible placement of the delay. FIFO occupancy at the fence
and the exact external write acceptance remain unresolved.

The first scout showed that the direct-to-stamp runway reached the
opening four residues later modulo six than its selector. The
candidate compensates by two modulo six and checks the resulting
opening with the three raw Count reads. The dense cuts around the
release edges were qualified with that correction. The 384 compact
visits matched their full-sweep counterparts. The scoped archive
`sysad-sync-return-chain-d7acca7f1297-scoped` contains the ROMs,
raw packets, component manifests from the historical #4057 evidence,
and the reciprocal comparison.

## CRS1 clean return spacing under scanout

[Default #2424](../cpu.md#clean-return-spacing-under-scanout) addresses
request SHA-256
`3deaa5396074d8013bb56f5d4fa026ebc1f40bda53b1d9933f53a6ced9067c07`.
Both direct NTSC SummerCart64 boots of
`e52fc95dcbf8d05025a7bc840761fcdb842e2636a611c3f38c7caa800827ecb8`
pass all 224 visits. All 112 target/shadow pairs per boot share the
final opening with the corresponding quiet +120 Count pair. Relative
to the beam-edge high stamp, the final opening is +992…996 Count.
The actual middle-to-final spacing is 75…232 Count. The dense
three-load arm issues the middle LW 44…46 Count after the first.

| Middle physical address | H closed final LW | Visible final LW |
| --- | ---: | ---: |
| `0x4BE200`, same index | +40…41 | +40…41 |
| `0x4BE210`, different index | 0 | 0 |
| `0x5BC200`, 1 MiB away, same index | +33…34 | +40…41 |

The table shows nominal CPU clocks above the three-clock resident
shadow at physical `0x4BC220`. The matched spacing changes and
dense-first comparisons give zero across both boots. The independent
uncached gap read takes 21–22 Count. Its paired nominal contrast
is zero in the nominal visits as well. The first boot of the release
cartridge records five extended visible returns at +66…75 clocks.
The second records nominal service in all paired visits.
The short and long near controls sample a single final beam aperture.

The first scout's 48-Count setting moved the final opening late.
The qualified 80-Count setting maintains the opening with the
longer spacings. The old RHT1, RPB1 and LRS1 installed images are
byte-identical. The packet SHA-256 values are
`c47584a7c83d5885a10ac093b8b587bdfaaf09a0d4f6fd62eb87bf05020bdf7e`
and `5fd3d9136a0efd3ffa329550bee9d151e4ca0f21065caefc4054c98ad312a712`.

The initial integrated code at `125e946d` reports a one-clock edge
in both full batches. A repeated cold Default run of the same ROM
exports the failing packet
`c5911d983ccdeb8c3ed28441f4f98703bb1fe0936bd9d888efb570c98a26a7c2`.
Its near return takes +41 at phase zero and its closed remote return
takes +34 at phase one, with the same clean tags, resident cost,
and intersecting final openings. The nominal bands admit these
hardware timings while the paired comparisons still require the
same Count phase and a common beam aperture.

A repeat on the earlier score records two longer visible
returns in the dense-first treatment, one in each order. It measures
+72 and +93 clocks with overlapping openings and a clean three-clock
shadow. Both reciprocal orders also contain a nominal return.
The grade requires a matched nominal visit for each treatment and
a majority within each visible placement, and scores the nominal
lower bound on every matched visit. The packet retains the individual
longer intervals and phase evidence.

Selected reference lock
`a6c6bf721e37e3015c22c6c42b88d17190628a3d52f5a7c4e51337708263bf1a`
gives 224 completed functional visits in both engines. Ares takes
four CPU clocks on resident controls. It gives +41 near and +33
remote when closed and nominal +39…40 when visible. Mupen takes
three resident clocks, +47 near and +38 remote in both modes.

The release code ROM
`3dbe6a58729ea1e3d666b73400cb96ca3ac596ed7a2c62656ffc42c2baf2c9fb`
passes cold Default and warm ALL, with 1,392 rows and 256 expected skips
in each batch. A reordered #2424 passes 224 visits in 102.68 ms,
including the overlay and cleanup. The full warm packet passes all
phase, data, and tag checks. The transcripts, scoped ROMs, raw packets,
and source bundle are in
`Accu64Validation/runs/e52fc95dcbf8d05025a7bc840761fcdb842e2636a611c3f38c7caa800827ecb8/`.

## CSW1 clean allocating SW return phase

The fixed #2419 worker measures 32 successive word-store allocations
after clean replacements and repeats the same instructions with hits.
The first SW and the three additional within-line SWs have separate
one-store and equal-slot controls. Both orders cover six Count phases.
The CPU and control addresses are listed in the [test description](../cpu.md#clean-allocating-word-store-return-phase).

| Slots after each SW | Hit cycles | Clean-miss cycles | Miss minus hit |
| ---: | ---: | ---: | ---: |
| 0 | 65 | 1,249–1,250 | +1,184…+1,185 |
| 1 | 66 | 1,250–1,251 | +1,184…+1,185 |
| 2 | 98 | 1,297–1,298 | +1,199…+1,200 |
| 3 | 130 | 1,344–1,346 | +1,214…+1,216 |
| 4 | 162 | 1,346–1,347 | +1,184…+1,185 |
| 5 | 194 | 1,393–1,394 | +1,199…+1,200 |
| 6 | 226 | 1,440–1,442 | +1,214…+1,216 |
| Four SWs per line | 257 | 1,441–1,442 | +1,184…+1,185 |
| One SW total | 3 | 40–41 | +37…+38 |

Adding three slots to gaps 1, 2 and 3 adds exactly 96 cycles
in matched visits. With the hit cost subtracted, the recurring
increments are +15…+16, +14…+16 and −31…−30 cycles across the
32 lines. At equal slot count, four stores cost 127 additional
cycles on hits and 96–97 on clean replacements, giving a signed
interaction of −31…−30 cycles. This recovers the throughput step
separately from the isolated return. The measurement leaves the
exact admission and return edges unresolved.

The addressed request SHA-256 is
`b77119d4c7085a8d8eba3bf5c9ea201f5d7e5eaa70e67b4fd3f5f8917e1b422b`.
The cold-scope ROM SHA-256 is
`9691a7d48635ab688920774ea62fc2f0d9c68a353d6a7debc1da01d7aa9dbc8a`.
Two direct NTSC SummerCart64 cold boots passed 216 visits each.
The actual opening brackets span +672…+704 Count from the fresh
line edge and the closing brackets end at +1,426 Count or earlier.
The final ordered stamp is one Count after the close triplet.
Raw packets are
`fe24e51065075ddcc3523d34a95d84e36e5f0b1d76963811cdc212edf6664caf`
and `d1e84edee9d9f69af0008092a7e11162b794565dcff7f4b7e2ff006f3e64fdd0`.

Both selected engines under reference lock
`e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`
preserve all 216 cache, data and aperture witnesses and every warm
timing. Both measure 50 cycles to the isolated close, +9…+10
relative to console. Ares raises the miss-minus-hit value by 31
cycles at gap 1 and leaves it constant through gap 6. Mupen's
miss-minus-hit value is constant at every gap. Their equal-slot
four-SW interactions are −32 and 0 cycles, respectively.

## Demand I-cache refill across a closed VI line

Two independent 90-second-off ROM-direct NTSC SummerCart64 boots
with an Expansion Pak passed all 128 ICL1 visits and the in-ROM
timing grade. The [#2414 fixture](../cpu.md#demand-i-cache-refill-across-a-closed-vi-line)
used source revision `f5b714c0` on main `b610d4ad`, with
libdragon `e356bf3f56f7`.
The graded candidate ROM is
`ba33aadb5674c0c511df58d2a53ef2812853fe0899fa7ff0eba3545c5d331e72`.
The exact cold scope ROM is
`af574d046254e438c85e22e444f343541f47a60f96a8128fd4c5112e298de1ed`.

All 32 quartets per boot overlap in actual beam-opening age.
The intervals below subtract the late collision-minus-relocation
penalty in the same placement, V mode and reciprocal visit.
The V column subtracts the empty-V penalty from the passing-V
penalty within the immediate aperture.

| Cut | Opening from line edge (Count) | Empty V increment | Passing V increment | Passing minus empty |
| --- | ---: | ---: | ---: | ---: |
| One pair before the early window | −120…−87 | −1…+1 | −1…+1 | −2…+1 |
| One pair immediately before the edge | −40…−7 | +27…+36 | +45…+58 | +14…+27 |
| One pair just after the edge | +13…+42 | +5…+13 | +20…+31 | +14…+19 |
| One pair after the early window | +55…+84 | 0 | −1…+1 | −1…0 |
| Sixteen pairs crossing the edge | −432…−416 | +23…+39 | +49…+53 | +12…+27 |

Both helper lines remain resident at the relocated placement. The
relocated sixteen-pair arms finish before the edge at the same
launch phases as the colliding train. The separate late sixteen-pair
control finishes within its starting line for both placements. Its
collision penalty is +800…+802 Count near and +706…+708 far.
The late one-pair penalty is +50…+51 near and +47 far. Moving the
helper entry from byte zero to byte 24 at the late one-pair gate
changes the excess by −1…+1 Count.

The runner is installed at `0x801a8000` with the opening stamp,
first call, and closing stamp at `0x801a8100`, `0x801a810c`, and
`0x801a8128` in both packets. These are the same scratch PCs
used by IDL1.

The pre-edge row can interpolate the line edge from its two
neighboring hardware observations. The packet retains the original
brackets and marks which edge is interpolated. The RI snapshots
record endpoints. ICL1 keeps refresh enabled in all arms.
[The separate #1456 branch comparison](#branch-demand-with-matched-refresh-and-vi-windows)
isolates a bounded refresh pause with an empty AI queue.

Calibration retained a +36 Count near-placement post-edge V
contrast on two boots above the original +32 bound. Cold Default
also reached +36 far against +35, and the original complete case
took 280.08 ms in a warm repeat. All existing rows agreed with
the exact earlier-main baseline in cold, warm and reordered
comparisons. The first continuous-beam revision still missed
whole fields while reinstalling the helper images at phase
boundaries. The final schedule reserves an eight-halfline gap
there and flags any intra-mode wait over 2 ms.

One cold calibration visit at the final scanline placements
had zero far empty-V increment immediately before the line edge
and +56 Count with V passing. Its matched aperture intersects the
other early visits. At the edge and across the train, the final
grade allows for half the widest opening bracket in each quartet.
It scores the per-mode increments, positive V contribution, and
positive empty-V train increment. The earlier calibration ROMs
and packets retain the observed variation and their timing grades.

The two sealed references under lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`
both returned all 128 functional visits. Each overlaps all 64
console quartets across both boots. Their immediate pre-edge and
post-edge V contrasts are zero. The console adds +12…+27 Count
of V effect on the crossing train, while the native crossing
contrasts remain within two Count. Ares's in-ROM worst result is
+687 against +799…+803 Count for the late near train. Mupen's is
+768 against +706…+709 Count for the late far train.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `4cf006007e80f00e64311aafc8e0ec3583ce61cc395a9ff3a62f435f3069a7bb` |
| N64 B | `65f8d3525ba2f44fc1a43b0ebc550ef084543c3d58d46f0d5d69499808df291f` |
| Ares | `7725b396257032bf919dc8487ccbcbcfaeab0e4387e5830fdaaad8a299314425` |
| Mupen | `08fe9771d35c42245cec41f557c6b3084b3d64dabfb6899b76fc43f102998d7a` |

The addressed handoff SHA-256 is
`ba1e4dd648f144d7653e71f173a77375e6fe60cd68cbf2dae7ba8de137ba553f`.
The scope ROM, ELF, decoder, raw packets and signed comparisons are
indexed under
`Accu64Validation/runs/af574d046254e438c85e22e444f343541f47a60f96a8128fd4c5112e298de1ed/`.

[Full-suite landing gate](landing.md#icl1-closed-line-instruction-refill)

### Far single-pair edge sweep

Two reciprocal ROM-direct NTSC SummerCart64 boots passed all
120 visits per boot and the in-ROM warm and late checks. Each
boot produced 30 quartets with overlapping opening brackets.
Across the 56 swept quartets, the passing-minus-empty collision
penalty ranged from −1 to +66 Count. The negative values were
one Count on the early flank, where both mode increments were
equal after subtracting their late references.

At the programmed 2924-Count opening, the four reciprocal
passing-minus-empty results were +59, +3, +58 and +3 Count.
On the forward-first ROM's second visit, ares `04c0defa`
measured −37 Count versus +3 on the console. The four before-RI
BANK bits matched and the opening brackets overlapped from
−45 to −25 Count. The two-refill measurement leaves individual
request attribution open.

The original parameter-zero row passed compact preflight and
all 128 visits on a separate cold boot. The development build
that shared the two setup paths had reduced the far empty-V
flank from 47 to 43 Count. Keeping the original setup and using a
stack-preserving dispatch restored the 47-Count flank with the
existing grades.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Argument 1 | `b55e4ca8cac49292bff4b4167b1c4200702184689e0c10647e60be08764aa479` | `659b21987a152546ae1213f46f5fd77d74236fd6fccc21cbf66117aa1bbb4586` |
| Argument 2 | `2ba922fd836d5f42b2592eb925aabdb8126ca52784b9acbc20e57a26532f5c0d` | `76f94f35230aeddc227191e011dd52cd08070c8a14e3553ee7f14336da27bb15` |
| Argument 0 | `c265a02cb3c870c9a44179e014dd3445a955726761e779b6b903540bbe1b548a` | `0344dfa4fdbf868bb1cbd3a2e3501f65a62c0bf397ee446b7492fe96498064ff` |

The addressed handoff SHA-256 is
`3b087be19bbac452d353cd6d15e25870bcfb9276dcb1ab5ff3e1beb7e4e327cf`.
The raw visits and per-quartet comparisons are indexed under
`Accu64Validation/runs/b55e4ca8cac49292bff4b4167b1c4200702184689e0c10647e60be08764aa479/`.

### Guarded near-placement train sweep

Two reciprocal direct SC64 cold boots passed all 480 visits each,
using #2414 arguments 3 and 4. All 84 full-train opening quartets
per boot overlapped in beam age. Every corresponding quartet also
overlapped across boots with the same six-phase DPC-relative label
and the same before/after RI bank pattern in all four arms.

| Cut | Passing-minus-empty collision penalty, Count | Collision close from line, Count |
| --- | ---: | ---: |
| 7 pairs | 0 | −54…−8 |
| 8 pairs | −39…+68 | +5…+115 |
| 16 pairs crossing | +6…+39 | +452…+581 |
| 16 pairs late | 0 | +1665…+1700 |

At the eight-pair cut, visit 0 and phase 2 measured +20 and
−39 Count (+41 and −77 CPU clocks). The four arms share an
opening bracket of −429…−406 Count across the two boots. The
RI endpoint pattern also matches. This establishes a sign change
at a fixed DPC-relative phase. The beam bracket and RI endpoint
reads still leave the individual refresh and VI requests unresolved.
The full train stayed positive over the tested openings. Its sign
remains observational in the ROM.

On the same forward ROM, Mupen `0c6848a5` measured −3 Count at the
16-pair 2528-Count gate, visit 1 and phase 3. Hardware measured
+38 and +21 Count in the corresponding reciprocal visits.
The opening brackets overlap from −433…−420 and −432…−418
Count, respectively. The observed RI bank patterns differ
between Mupen and hardware. Mupen `5c37f3e0` stayed positive
on the forward full-train sweep. Both Mupen stacks pass the scope's
functional, warm and late controls.

On the same candidate, Default #2414 passed in 162.076 ms from
USB RUN to test end. The warm Default repeat, the original far
sweeps and #1513 argument 2 also passed.

| Cold console scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Argument 3 | `6ba193ae61dc2415f58ca7bcba651a733a457c1f4214f8b72b5e7952b1785780` | `6d346560821c24cfae9f2ff4914aa4a45a3bc9fbc332b63e4b94c675b2611e92` |
| Argument 4 | `3b92fcd5b2c834503ba99e54c4dc86177d0dbad8ef6c2107c4c9614b9e7f488e` | `f91dabe885163820ce680ab1e28fdfb26a0e4c413d66a12c6ed006b252c01fb3` |

The addressed handoff SHA-256 is
`2c76eb074cff75bd1374f2e23679f955ef37236eedbc14a7e9a9fc52c58a62b7`.
The scoped ROMs, raw packets, decoder and comparison are indexed under
`Accu64Validation/runs/6ba193ae61dc2415f58ca7bcba651a733a457c1f4214f8b72b5e7952b1785780/`.

### Far refill isolation

Both #2414 isolation orders passed all 224 visits on direct-boot NTSC
hardware. The undelayed one-miss arms took 32–34 Count across the
sweep. The resident pair took 7 Count and the late two-miss arms
took 54–58 Count. At the edge, the relocated two-miss pair reached
121 Count, and moving the one-miss B offer later produced up to
98 Count at the original far B address. The late bands cover the
new independent-field schedule.

At 2918 Count with V passing, visit 0 and the original shared-index
PCs, the two-miss span was 58 Count in both console captures and
116 Count in both ares captures. Their opening brackets intersect
from −55 to −23 Count. On the forward-first pair, the CP0 opening
phase agrees and the before-RI BANK differs. In the delayed warm-A
controls, the one-miss B spans were 33 and 34 Count on console and
89 and 91 on ares. The estimated B apertures overlap from −25 to
−3 Count. The independently measured A-only excess and the delayed
B spans account for the two-miss totals within two CPU clocks in those
four comparisons. The delay supports B's arrival time as a source of
the discrepancy. At the earlier empty-V opening, ares measured a
delayed B stall in one order while the original aliased pair stayed on
its short path. The RI snapshots and beam bracket leave the actual
refresh grant and exact bus offer times unresolved.

The addressed ares source, `8c405cf7`, was rebuilt locally. The original
parameter-1 ROM reproduced the archived raw ares packet byte for byte.
The rebuilt executable and the historical executable have different
SHA-256 digests, both recorded in the receipt.

The cold Default scope passed all 128 visits. Warm parameters 0–6
and a closing Default repeat also passed. The first unselected-ROM
Default dispatch completed in 159.970 ms from USB RUN to test end.
The full isolation sweeps took 3.85 and 3.88 seconds.

| Cold console scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Argument 5 | `7b974636cb69221032e775ba4d077e63ed557a9eec72869117f2b0f52f30f73c` | `cf3cf787b83ac65d549f0ae0b5f43f8c5d96de969b2c7b1698d4dcdf847b0987` |
| Argument 6 | `e3948184a301f3890fc23b300a5b15b8c8c8b391d982350fb70d236649b205fe` | `b47c1c7b0eb8361f2717fab5d9406681b7276f7c5c3de839d775a0aafcb0b335` |
| Argument 0 | `0ba121a9e45b66587dcb83046d3ab9036d08879f063064bcec9f3a2f073cb267` | `9f5d4a5e0ab27ba38bed1f1dbfb63c089737d7bb1a38b9a091d499caecd0c897` |

The addressed handoff SHA-256 is
`08bc274cfa17ba8e372afed367d3efe33f695a656aeca2915da5d490f5ebabfe`.
The ROMs, raw packets and bracket-matched comparisons are indexed under
`Accu64Validation/runs/icl-far-single-miss-df4bcf60/`.

### Exact controls and checkpoints at pair eight

The original-console captures resolve each settled control by the
CPU/RCP opening residue. Both Count halves produce the same CPU-clock
span within each residue.

| Path | Residue 0 | Residue 1 | Residue 2 |
| --- | ---: | ---: | ---: |
| Near colliding seven-pair prefix | 781 | 780 | 782 |
| Near colliding late sixteen-pair train | 1780 | 1779 | 1781 |
| Far isolated A | 65 | 64 | 65 |
| Far isolated B late | 64 | 65 | 65 |

The near scores agree with a settled cadence of 111 clocks per pair,
three clocks of fixed runway, and a first-refill correction of 1, 0
or 2 clocks by residue. This accounts for all 999 additional clocks
between the seven-pair and sixteen-pair controls.

Parameter 7 keeps the original helper and loop PCs. It replaces the
two JALR delay-slot NOPs with independent Count reads and publishes
the last pair's A and B stamps after the close. The same-phase NOP
controls agree exactly for the settled seven- and sixteen-pair paths.
At pair eight, the A stamp follows the settled prediction and the
B-to-close tail remains three Count. The unresolved cost lies between
the two stamps.

In the final passing-V cohort at opening phase 4, visit 1, the two
boots overlap from −435 to −406 Count relative to the line transition
with the same RI BANK endpoints. The A stamp brackets clocks 830–831
in both. The B stamp moves from 884–885 to 1022–1023 and the exact
close moves from 891 to 1029. The absolute increase is 138 CPU clocks
by B. Across the two final boots the observed pair-eight excess is
0–84 clocks with V empty and 0–138 with V passing. At pair nine most
of the excess is already present at A. The crossing NOP controls
share the broad opening brackets and sometimes land on different
latency paths. The ROM scores the qualified A checkpoint and the
B-to-close tail and retains the crossing separation as an observation.

Parameter 8 brackets the preceding VI compare in six Count ticks
using CP0 Cause. For a passing-V visit at line 124 with the 2918
Count programmed gate, the early B-only path still returns in either
65 or 68 CPU clocks. The paired visits share phase 1, the same
2925–2931 Count aperture after the VI compare and RI BANK endpoints
1 and 0. The narrower VI witness and endpoint BANK values leave the
choice of latency unresolved. The same fixture retains the exact
settled B check.

Both final direct SummerCart64 NTSC boots pass the 384-visit
parameter 7 and the 224-visit parameter 8. Original parameters
0–6 pass across the two boots. Default takes 166.074 and
158.587 ms from USB RUN to test end. The complete new scopes take
about 6.53 and 3.90 seconds and remain parameter-selected. The exact
ROM, boot receipts, and both first-scout packets are indexed under
`Accu64Validation/runs/35e56c81480047c99110e11cfac025dff785c8e87a0292006f77f6d6ec2bacae/`.

### The far B split tracks dirty row replacement

The read-only RI control, enable-preserving RI write and bounded pause
all return both B latencies in parameter 9. In the first scout the
pause opens 244–249 Count before the launch and lasts 279–312 Count
including the observation path. Every gated visit reads ENABLE clear
before and after the measured pair and set after restoration. A
refresh request during the B fetch is unnecessary for the extra
three clocks.

| Last prepared row in B's bank | Residue 0 | Residue 1 | Residue 2 |
| --- | ---: | ---: | ---: |
| B's own page | 57 | 57 | 58 |
| Clean neighboring page | 64 | 65 | 65 |
| Dirty neighboring page | 67 | 68 | 68 |

These are CPU clocks for the complete timed pair with A resident and
B cold. The neighboring page adds seven or eight clocks over the
open B page. With refresh paused, a subsequent read from the other
bank or device interval in parameter 11 preserves the first primer's
timing law. That second read therefore leaves the observed B page
state intact under the tested spacing.

In parameter 12 at line 124, passing V, opening phase 1 and the
2912-Count gate, the clean and dirty visits share the compare
aperture 2918–2924 Count and all four local RI snapshots. Both
visits pause automatic refresh. A read leaves BANK_STATUS at
`0x00ff` and B returns in 65 clocks. A same-value store to the
same word at `0x220e00` changes the snapshot to `0x04ff` and B
returns in 68. Across two independent boots, the dirty-bank bit
predicts all 224 unprimed visits. The 38 clear-bit visits take the
clean-row time for their residue and the 186 set-bit visits add
exactly three clocks. RI_REFRESH.BANK records refresh parity and
can agree while BANK_STATUS records a different dirty state.
The dirty-turn result agrees with the independent #2851
[posted-word row control](../cpu.md#posted-words-after-rdram-bank-refresh).
The experiment identifies the state that predicts the penalty and
leaves which earlier write dirtied the page in any given inherited
visit unresolved.

The exact ROM, initial refresh scout, intervening page-placement
controls and final paired console receipts are indexed in
`Accu64Validation/runs/3f1eb3a35e5204d9af5213c5ad396614c4cc7f1706ee2f697afe29f3d53dd21a/`.

### Trace buffer placement creates the dirty row

The same two-boots comparison starts each scope with both target
banks clear in BANK_STATUS. Parameter 13 uses the original cached
packet at `0x260000`, in the 1 MiB bank containing far B
at `0x220600`. Parameter 14 changes the packet address to
`0x1b0000`, in the bank containing A at `0x1a0400`. Its
I-cache and D-cache indices are the same as the original packet's.
Helper addresses, runner PCs, sample order, VI setup and refresh
configuration agree.

In the original placement, bank 2 changes from clean just after
helper warming to dirty by launch in 128 of 672 visits. This
interval includes recording the initial tag words to the packet.
The undelayed B-only edge cuts give 82 clean turns at 64–65
clocks and 62 dirty turns at 67–68. With the packet relocated,
bank 2 stays clear at every recorded cut across 672 visits.
All 144 corresponding B-only cuts take the same-page time of
57–58 clocks. The effect moves to A's bank. The original packet
gives 72 clean A-only edge returns. With the relocated packet,
48 A-only returns stay at the clean time and the 24 with bank
1's dirty bit set take exactly three additional clocks.

The dirty state follows the fixture's cached trace writes and
writebacks to the packet's physical bank. A single dirty observation
can include an earlier dirty line that a later trace store evicts.
The stage brackets establish in-test dirtying without identifying
the exact packet store whose bytes reach RDRAM.

Both packet placements pass on two independent original-console
boots. The first boot sandwiches the relocated run between
original placements. The second starts relocated and sandwiches
the original placement. The exact ROM, raw bank words and matched
controls are retained in
`Accu64Validation/runs/e3409c086575eb6653123ce8679097dc93c80399c5c33df250763d830b157325/`.

### Deferred trace and same-page refill controls

Arguments 5, 6 and 8 keep the trace in its original location in
B's bank. They save the starting tags in registers and write them
only after the closing Count and beam observations. The last two
setup reads are uncached accesses to A's and B's own pages. The
assembly warms the runner and saves its registers before the reads.
The measured instructions and helper PCs stay fixed.

The initial scout still used the earlier other-page timing grades.
It completed the new isolation visits with zero fixture flags and
exposed the change from an other-page turn to a same-page refill.
These are complete pair spans in CPU clocks.

| Prepared path | Opening residue 0 | Opening residue 1 | Opening residue 2 |
| --- | ---: | ---: | ---: |
| Both resident | 14 | 14 | 14 |
| Only A misses | 58 | 57 | 57 |
| Only B misses | 57 | 57 | 58 |
| Both miss | 102 | 101 | 100 |

The two-miss prediction adds A's 43 or 44 extra CPU clocks to the
B-only span at B's resulting phase. The delayed B controls add
22 Count to the gate to approximate that serialized A stall.
Across two independent direct NTSC boots, all 504 undelayed
single-refill visits and all 192 late visits agree with the model.
Argument 8's two packets cover all six opening phases in every arm.

The ROM scores 396 of the 1,344 isolation visits exactly across
the two receipts. For edge visits it projects the next line
transition from the previous and following brackets with a
2,977–2,982 Count line interval, including ±500 ppm drift and
Count quantization. The exact comparison uses the predicted quiet
finish, with 16 Count of margin before the earliest possible
transition. The margin covers a potential VI request ahead of
the observed transition. The remaining visits score the quiet
span as a minimum. The observed excess is 55–128 clocks in 106
visits, all in the two-miss or delayed-B arms. The fact that delaying
an isolated B refill reproduces the stall supports B's arrival
time as a factor. The exact excess remains observational.

Argument 12 still reproduces the three additional clocks from a
dirty neighboring page at the same opening residue. Each receipt
includes 56 intentionally clean and 56 intentionally dirty visits.
The dirty bit agrees with the treatment in all of them.
In each set of 56 unprimed visits the dirty bit is set 14 times.
Clear-bit visits still return both the same-page and clean-turn
timings. This is why the VI isolation reads the target pages even
after eliminating the early trace stores.

Both boots pass arguments 0, 5, 6 and 8–12. The first also passes
the near checkpoint and deliberate early-trace controls, arguments
7, 13 and 14. The ROM, initial scout and final receipts are indexed
under
`Accu64Validation/runs/9d15158688ecdc5da6ca095db2b8cf5d0abddbbdd2c61fae0ce1322c999dca22/`.

### VFE1 first VI enable and sequential I-cache service

Two NTSC direct SummerCart64 boots of #2414/0x13 and #2414/0x14
and one reordered warm dispatch each pass 1,568 timing visits and
16 line witnesses. All 392 active/off and hit/refill quartets per
dispatch overlap in realized CPU opening and RI-relative brackets.
The warm checks also pass #2414 Default twice, #2414/5, #1513,
and the #1233 restart.

The table reports added CPU clocks for the active cold refill relative
to its disabled and hit controls. The opening axis is measured from
the CPU CONTROL store slot. The stopped cold path takes 45–46 clocks
through the close and the resident path takes two.

| Opening in CPU clocks | Active excess | Visits with visible excess |
| --- | --- | --- |
| +12 to +33, seven cuts | 0 | 0/168 |
| +34 | 0…81 | 7/24 |
| +35 | 0…81 | 22/24 |
| +36 | 79…81 | 24/24 |
| +66 | 0…51 | 22/24 |
| +114 | 1…3 | 24/24 |
| +115 | 0…2 | 18/24 |
| +116 through +204, sixteen cuts | 0 | 0/384 |

The early obstruction ends by +116. Its approximately 81-clock
duration follows from the measured onset and release in the sweep.
The CONTROL acceptance clock and the internal RAM grant are unresolved.
The independent readback passes expose CURRENT 2 at +2,968…+3,036
Count from the last pre-CONTROL stamp.

Between +36 and +112, all 24 missing-penalty samples occur when H_TOTAL
is freshly programmed and launch follows the earlier RI BANK age.
That combination has 24/126 without excess. Each of the other three
combinations has 0/126. The raw RI brackets and CPU half phases still
allow variation within the fresh and early combination. With H_TOTAL
settled and the later RI age, the +36 and +68 cuts both close at
+160…+162 CPU clocks. The guest scores the shared close in that arm
and retains the changing interior visits as observations.

The first scout showed that sequential lookahead already delays the
last stamp in the preceding warm line. Its two upstream stamps and
the fixed spacing recover the scheduled slot. The final sampler uses
those stamps and the post-refill triplet for the grade, and retains
the actual delayed stamp in the packet.

The archive `Accu64Validation/runs/vi-enable-first-admission-06f836bf93f1/`
keeps exact ROMs, raw captures and matching RI intervals. Addressed
request SHA-256
`06f836bf93f1586c4da7b8de9a7074bf21029997ed95154cfce33ec6b4c744cb`.

### ICL1 far refill relative to VI Cause.IP2

The #2414 compare scopes passed all 1,776 visits in each reciprocal
NTSC direct boot. Each window uses one field per visit at compare
line 210. The isolated cold-B arm retains the original A and B PCs
and the original timed pair. Separate hot, Cause.IP2 and CURRENT
visits share the BSC1 line poll. Both windows have H closed and
refresh enabled.

The first scout had 65–68-clock off-edge spans clustered near rows
that reuse the live workspace's D-cache indices. A matched run with
the six live lines loaded before the final I-fills removed those
off-edge extensions. The quiet refill took 57 CPU clocks at
DPC-relative residues 0 and 1 modulo three and 58 clocks at residue
2. The hot pair took 14 clocks. The final ROM checks those quiet
spans on both flanks and requires the fitted held openings to take
at least 100 clocks in empty V and 120 in configured V.

The table gives the envelopes over both cold boots and reciprocal
visits. Values are CPU clocks relative to the independent raw Cause
read cutoff. The decoder includes the period and Count quantization
uncertainty, measures pair openings at the Count stamp, and takes the
first return to the phase-specific quiet span after the last stall as
the release. Occasional short visits within the fitted stalled region
remain visible in the raw and decoded packets.

| V window | Last short opening | First stalled opening | First release opening | CURRENT read cutoff |
| --- | ---: | ---: | ---: | ---: |
| Empty | −22…−5 | −19…−4 | +54…+92 | −18…−1 |
| Configured | −27…−7 | −25…−5 | +86…+128 | −21…−2 |

The onset and CURRENT intervals overlap. The fitted release spans
also overlap between +86 and +92 clocks. The qualified interior
observations nevertheless separate the two windows, with spans of
102–122 clocks in empty V and 126–159 in configured V. The Cause
reference bounds the observed CPU response and BANK records the two
endpoints. The exact RI admission clock remains unresolved.

The rebuilt ares trace and latched Mupen configurations reproduced
both original ICL1 raw packets. The Mupen build also reproduced
the archived BSC1 packet. In the new forward-first compare scope
both engines completed all visits with clean setup flags. They
returned in as few as 80 and 81 clocks respectively inside the
qualified empty-V hold window, against its 100-clock minimum.
In visit 0 with empty V, the ares first-stalled opening fits
−35…−21 clocks versus −19…−4 over the two console captures.
The latched Mupen CURRENT cutoff overlaps the console interval.
Its empty-V first-stalled opening in that visit fits −32…−17
clocks. The refill discrepancy survives that CURRENT alignment.

The cold #2414 Default scope passed all 128 visits. The warm Default
dispatches took 161.471 and 159.841 ms from USB RUN to test end.
The warm ICL1 isolation scopes, compare argument 8 and BSC1 Default
and reverse-first scopes also passed. The compare sweeps take about
29.8 seconds per order and run on demand.

The archived selector 7 maps to current argument 15 and archived
selector 8 maps to current argument 16. The table retains the
selectors recorded in the original ROMs and packets.

| Cold console scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Argument 7 | `c4444c40d7391e4e5545d9beb6e6e0abfec0883d5a1e2dfec29942cdefc9a205` | `22b28520eda28e9989951cb6d68c410e7e2f474583f441f5c6d2ce2f6fb0cd32` |
| Argument 8 | `60f005b8fd43142f966a4e09ef3a02607f95daaffcfdccf3014e395c55ebb822` | `5ae2657c9794b03aabf6cc8cc03efa51b7ef9fdb2384bd39871d0d12ec0013c0` |
| Default | `4e6ff02e3f96e24882492b399fe882fe5a40b099da6fd6e0a1b8f6380d2a9c89` | `92101b369f196efe17e010e26369e204ac56c3fa0363e7427ee7fdbfa802e28d` |

The addressed handoff SHA-256 is
`de77492bc12a0ab0e71cda1cc5e04f60100dda1d0fab64a6a8ed6e3192b3185a`.
The ROMs, raw packets and fitted openings are indexed under
`Accu64Validation/runs/icl-refill-vs-cause-40371bff/`.

### ICL1 graded B return across the VI edge

Arguments 21 and 22 retain the independent B-return Count pair
through the closing observation. The exact return-to-close tail
is three CPU clocks on every visit. The diagnostic
[arrival sweep](</Volumes/TAS-Mini External/Accu64Validation/runs/d51aac5c0fa5a279dac4cd29809f890c4034573613669eae2a7a1b1affc78b94/README.md>)
matched two paused visits at the target and both following IRQs,
CPU/RCP phase and local RI BANK reads. B returned at clock 81 or
82 and the close followed three clocks later.

The grade selects the settled same-page cost from the measured
following IRQ bracket and a conservative guard for either flank.
The directly witnessed passing-V interior has two allowed returns
per qualified IRQ residue. With refresh paused the sets are
91/93 and 92/93 clocks from IRQ to B return. With refresh enabled
the same sets are shifted by 75 clocks. Empty V with refresh enabled
has sets 123/124 and 123/125. Paused empty-V visits at those
arrivals have already passed the short HSYNC interlock and score
the quiet cost exactly. The ROM checks discrete set membership
using the pre-OPEN Cause transition as the per-visit phase witness.

The two nominal NTSC SummerCart64 boots passed arguments 21 and 22
in reciprocal refresh orders, plus holdouts 0, 7, 8 and 12 across
the two boots. Each arrival scope took about 21 seconds. A temporary
qualification ROM repeated both refresh treatments at H_SYNC 3091
and 3095 with matching LEAP values. These shorten or lengthen the
line period by about 646 ppm and exercise additional CPU/RCP/VI
alignments on the same console.

All 9,984 arrival visits across the nominal and altered-period
runs passed the three-clock return-to-close check. The ROM applied
1,294 exact quiet checks and 814 direct-IRQ return-set checks with
no misses. Empty-V crossings outside the qualified aperture
retain their lower bound. Both outcomes occurred at each qualified
IRQ residue in all three sustained-hold configurations.

The code and complete receipts are indexed under
`Accu64Validation/runs/ea25448d309725055ed9ea2e6649df689ef6abecc459ea79fb8c403f02ab718a/`.

#### ICL1 evidence for adjacent RCP slots

The [two deadlines](../cpu.md#why-a-held-refill-has-two-deadlines)
describe the interval from the observed VI interrupt to B's return.
The split survives a refresh pause in passing V. It also occurs with
empty V when refresh is enabled. A change in refresh duration alone
cannot account for both observations.

An independent diagnostic left the measured path intact and issued
uncached reads on A's page after CLOSE. On the NTSC holdout boot,
rows 476 and 436 of `boot-verify/raw-4-2414.bin` used empty V, refresh
enabled, H_SYNC 3093, line 124, gate 2974 and launch pad 2. Both
opened at phase 1 and matched on initial cache tags, the preceding
compare bracket and local RI BANK samples. Both full spans measured
60 Count ticks.
Resolving the Count halves gives the following CPU clocks from OPEN.

| Observation | Row 476 | Row 436 |
| --- | ---: | ---: |
| First high Cause at the target | −7 | −7 |
| B return | 116 | 117 |
| CLOSE | 119 | 120 |
| First high Cause four scanlines later | 23,826 | 23,826 |
| Uncached load issue on that line | 23,843 | 23,843 |
| Timestamp after the dependent OR | 23,938 | 23,939 |

Across 98 visits matching the target setup on three boots, all 31
returns at IRQ + 123 paired with the earlier load completion and all
67 at IRQ + 124 paired with the later one. The later load uses a
different page and instruction path. The same split there supports
a shared VI-relative RAM service phase. Neither observation dates
the arbiter's grant directly.

Four lines on this unit were close to 15,889 RCP clocks. Assuming
that exact separation picked the wrong slot in five of 1,440 nominal
empty-V visits in the broader sweep.

On two boots, a diagnostic changed H_SYNC after the tenth line.
We accounted for the change and projected 63 later RAM responses
back to the target without using B's return. A constant clock ratio
could not explain all 63 responses on one holdout visit. Allowing
the ratio to vary within
the [supported ±500 ppm](../development.md#bound-an-independent-clocks-phase)
left both deadlines possible on all 1,488 directly witnessed visits
across the two boots. This tests what the clock bound guarantees.
It does not establish how fast either oscillator actually changed.

The diagnostic ROMs, raw packets and analysis are indexed under
`Accu64Validation/runs/ce632662b05d0d76edf97627b61dfb55ffd012a1cd2402c0e1bc2370403fc69e/`.
See `four.txt` for the matched pair and counterexamples and
`ratio-budget/` for the projection with variable clock rates.

#### Later IRQ witness and quiet-flank limits

A diagnostic added fourteen comparator observations after CLOSE,
for sixteen later IRQ brackets including the original two. All
1,680 visits passed the existing grades. Two passing-V visits on
the same boot with refresh paused matched on all sixteen brackets,
the target IRQ at OPEN minus 11 clocks, the launch phase, cache
tags and local RI BANK. B returned at OPEN plus 81 and 82 clocks.
The return-to-close interval was three clocks on both visits.
The sampled IRQ phase leaves both sustained-hold outcomes possible.
The scanline witness receipts are indexed under
`Accu64Validation/runs/a7c8e7463a87c2cb492454f9c76ea10170aacb0bb97d8232c474784cdab5b75d/`.

The late flank allows more exact grading. Across the original
nominal and shifted-period sweeps, the earliest projected IRQ
upper bound among nonquiet B returns was 37 CPU clocks before
OPEN with passing V and refresh paused, 67 with empty V and
refresh enabled, and 109 with passing V and refresh enabled.
Late-flank margins of 64, 96 and 128 clocks, respectively, leave
27, 29 and 19 clocks of clearance beyond those observations.
The IRQ projection separately includes line-period and sampling
uncertainty. The margins select 741 additional exact same-page
B-return checks in the original receipts.

Two fresh boots on the same NTSC console passed 9,984 visits,
including 730 newly exact quiet returns. The ordinary ROM passed
arguments 21 and 22 and holdouts 7, 12 and 0. The diagnostic ROM
passed both refresh treatments at H_SYNC 3091, 3093 and 3095.
The most negative projected IRQ upper bound among nonquiet returns
in those runs was 37, 68 and 112 clocks before OPEN in the three
sharpened cases. The receipts are indexed under
`Accu64Validation/runs/733563689d14b5e588b0e1a9234cfc80182f818d732d6adb18c70f30407124da/`.

#### B-entry timing and explicit Fill I

The integrated arguments 23 and 24 passed 2,304 visits on the NTSC
console at nominal H_SYNC. The guest checked 519 exact quiet
refills, 768 exact resident controls, and 357 directly witnessed
two-outcome holds. All six opening phases were observed for each
applicable quiet and held path. The existing arguments 0, 8, 12,
21 and 22 also passed on that boot.

The paused-refresh and enabled-refresh diagnostic builds qualified
the same grades at H_SYNC 3091, 3093 and 3095 with matching LEAP.
Within the passing window, enabling refresh shifted both held
outcomes by 75 CPU clocks. The split was already present at B's
first instruction and also appeared in explicit Fill I. The
fixed first-instruction-to-return and return-to-close checks
passed independently. The timing grade leaves the choice of
held outcome within each set open.

The integrated, paused and enabled receipts are indexed in
`Accu64Validation/runs/` under
`c18fd3a025b2e7900a4cfc8118302d98e7112993b61851ee613c8160c26ecb0b`,
`ec23eebbb93bb213d44fa8e784b190416f427881bfa7cb8c6944ce24b7b3c858`,
and `d265cd3146f42cb54545078088b1c6f78e1265fff98d915cf2138ca7ced630fb`.

#### Hold exit with refresh enabled

Argument 25 passed 4,608 visits across two nominal boots and a
shifted-period boot on the original NTSC console. The shifted-period
ROM ran H_SYNC 3091 and 3095 with matching LEAP and the same exact
grades. All six opening phases were represented in both vertical
modes and both request paths. Existing arguments 0 and 21–24
passed on the fresh nominal boot.

The max rule passed all 719 directly witnessed hold-exit refills.
It gave one exact cycle on 455 visits, including 126 at the later
deadline, and two allowed outcomes on 264. The longest lead
converged on every directly witnessed visit in empty V (115 at
66 clocks) and passing V (117 at 108 clocks). The shorter leads
also exercised the two-outcome side of the transition.

The executable, source and receipts are indexed under
`Accu64Validation/runs/3537e7988fb6560c371078c6b891a8a633983c27b876056a36fab2e0541e3464/`.

### VRW1 closed-H VI row probes

[Argument 26 of #2414](../cpu.md#closed-h-vi-and-the-last-open-ram-row)
uses the empty and passing vertical windows, with H closed and refresh
enabled. On the original NTSC console with an Expansion Pak and direct
SummerCart64 boot, two menu runs and a cold mailbox run each passed
all 5,760 observations. The same-boot Default #2414 and argument 25
controls also passed after argument 26. The cold mailbox reported TIMING_MATCH
with 121 CPU clocks against 121. Each run contained 2,880 exact late
reads covering all three residues for hits and turns, and 2,880 direct
early reads. The early reads exercised both adjacent slots for each
of the six miss predictions after accounting for the five-slot hit
saving. No comparison depends on their frequencies.

The separate research sweeps used the later lines of the #2414
cold B fixture. With a fixed probe at A, moving VI_ORIGIN by 128 bytes
changed the prediction on 3,456 directly witnessed passing-V reads.
Moving it by 2048 restored the pattern. Varying width exposed a case
at width 308 and n = 97 where the fast probe moved to the next row
with 24 bytes left. The final model predicted all 54,432 late and
54,384 directly witnessed early reads on a new boot at origin offsets
96, 104 and 120. Another 48 early observations had one-sided IRQ
bounds. VRW1 requires a direct transition on every read.

**Setup history.** Starting the worker two lines before the target
added two RCP clocks to 23 early reads. At index zero the IRQ
was at sample four, residue one. The closing stamp came 124 CPU
clocks later. With the same address class, gate, IRQ sample and
residue, index five took 121. After the initial read every miss
started at packet D-cache indices `0x1df0–0x1e58`, overlapping the
worker's stack. Moving the packet by 1024 bytes moved the failing
visits. All 23 misses after the first again fell in
that index interval. This implicates dirty evictions during setup.
The two-slot delay is consistent with a dirty row turn. The affected
internal transaction remains unresolved.

Starting setup three lines early leaves two intervening edges after
the stack saves and A prime. Both packet placements passed without
changing any service prediction. A diagnostic that opened the Cause
window too early missed the transition at observation 43 (zero-based)
and returned BAD_PHASE. With the final 2962-Count gate, varying only
the padding from seven NOPs to three and eleven at the shifted packet
placement captured the transition at indices 11–19 and 3–11,
respectively. Both shifted runs passed every check. The final layout
captured indices 7–15. The four-clock shifts exceed the three-clock
one-line displacement at ±500 ppm. They exercise sample placement on
one console, independently of any estimate of its long-term drift.

The original research is under
`Accu64Validation/runs/ffd85c3b862a84a67bb8f245a478f0280f83a40bb49e5835858614a86c5f58f7/`.
The scored scope, phase and placement controls, initial failures and
host checks are under
`Accu64Validation/runs/b0d7d4469527379f802a929a2f92fe2c8c2834361d9950561c653bdd00eed8d3/`.

#### VRW1 adjacent release phase

#2414 argument 27 passed all 96 observations on each of two independent
direct NTSC SummerCart64 boots and two warm dispatches. The warm sequence
also passed Default and arguments 25 and 26. The separate cold Default
control passed. The two pinned experimental engines each passed all 96
checks on the cold scoped ROM.
[Fixture and phase references](../cpu.md#adjacent-release-slots-and-local-line-phase)

On hardware, the reconstructed target-to-following IP2 periods were
5,958, 5,959 or 5,960 CPU clocks. Both release slots survived at matching
recorded line phase and opening in each vertical window. At the
unshifted passing-V hit on line 136, the cold and warm reads at
`0x1d6080` both had normalized target IP2 index 10, DPC/IP2 residue 1,
a preceding-period bracket of 5,954–5,959 CPU clocks, and a following
period of 5,958. The closes were 157 and 155 CPU clocks after the first
high target sample. An unshifted empty-V hit at `0x1a0400` on line 134
also exercised both slots with matching recorded witnesses.

Ares selected the later slot in both vertical windows. Mupen and the
console exercised both slots. The measured apertures leave sub-clock
phase and additional service effects unresolved. The ROM retains both
original slots and the late grade.

The request SHA-256 is
`d4903ccee32aa132e26fb35b01aa31e1ac4eed6747be18d9f977cbf9aaa3176d`.
The scoped evidence is under
`Accu64Validation/runs/vi-closed-filter-release-phase-d4903ccee32a-scoped/`.

#### VRW1 same-field release phase

#2414 argument 28 passed 2,880 checks on a direct NTSC SummerCart64
boot and on each of two warm dispatches. Compact Default passed on a
separate cold boot and at both ends of the warm sequence. Arguments
25–27 also passed in that sequence. Native ares and Mupen builds from
the pinned release-phase research sources each passed 2,880 checks
on the cold scoped ROM.
[Fixture and phase reconstruction](../cpu.md#fractional-release-within-one-field)

The new hardware captures reconstruct 288 feasible interrupt trains.
The video-clock boundary model decides 5,062 early-read slots and agrees
with all of them. The other 1,418 early reads are ambiguous. Under the
constant-period assumption, the necessary interval for a fixed empty-V
cutoff is [0.712, 0.760] RCP clocks. No arm gives opposite definite
predictions at 0.729 and 0.740. The passing-V control gives a necessary
interval of about [0.841, 0.876] RCP clocks.

The same inference on five archived argument-26 packets decides 11,790
reads and agrees with all of them. The earlier, longer edge, stride and
track trains include 15 contradictions among 121,295 decidable reads.
The largest difference from the model is 0.010838 RCP clocks. The phase
fit and its sensitivity analysis remain host diagnostics. Each
in-ROM early read is graded against its two qualified slots.

The request SHA-256 is
`131a598cf0a3bda695ce842fc402cb73acdd945916aa86a2d50358ec5dc9aecd`.
The ROMs, receipts, raw captures and analysis are under
`Accu64Validation/runs/vi-closed-filter-same-field-131a598cf0a3-scoped/`.

#### VRW1 independent same-field intervals

[#2414 argument 32](../cpu.md#independent-irq-and-read-intervals-within-a-field)
passed 1,944 checks on one original NTSC SummerCart64 direct boot and
each of four warm dispatches. Compact Default passed on a separate
boot and at both ends of the warm sequence. Arguments 25–28 passed
between the warm argument-32 dispatches.

Each path recorded 360 fields. Under strict zero-slack fitting, 1,076 of
the 1,080 fields admit a fixed-period quantizer. Four are boundary-only
fits, including one register-only field. All three paths exercised three-line
gaps of 11,916 and 11,917 RCP clocks and seven-line gaps of 27,805 and
27,806. The 3,240 early reads used the 75-slot deadline 863 times and
the 76-slot deadline 2,377 times. The new captures did not reproduce
the archived equal-span or successor-gap reversals. The comparison
leaves the cause of the archived reversals unresolved.

The request SHA-256 is
`dcd1756eed96977b698291bea5d8acc3a55f516a9e5e879ec6f7ed9405e6c45a`.
The full Count and Cause packets, ROMs, reference replay and analysis
are under `Accu64Validation/runs/vi-closed-filter-interval-reversal-dcd1756eed96-scoped/`.

#### VRW1 consecutive four-line intervals

[#2414 argument 33](../cpu.md#consecutive-four-line-intervals) passed
1,548 checks in each of three dispatches across two direct SummerCart64
boots. The second boot interleaved the four-line train with arguments
25–28 and 32, with compact Default at both ends. A separate compact
preflight passed.

All 108 four-line fields admitted a strict fixed-period fit. Across the
early load, register-only and late load arms, the observed four-line
gaps were 15,889 and 15,890 RCP clocks. The effective slope over 168
lines was 3,972.250–3,972.256 RCP clocks per line in each arm. These
captures leave the source of the earlier boundary witnesses unresolved.
Reanalysis also identifies a boundary-only compact version-3 field
in the earlier warm replay, at block 86 of `raw-3-2414.bin`.

The request SHA-256 is
`e13471ef60ee2b8ae422bed4c9a44e5f58e4e98ce22f0f0f989fa8d1ae149caa`.
The ROMs, raw Count and Cause packets, and strict-fit results are under
`Accu64Validation/runs/vi-four-line-phase-control-e13471ef60ee-scoped/`.

## IVP1 I-cache victim and last RDRAM page

The [#2420 worker](../cpu.md#i-cache-victim-identity-and-last-rdram-read)
primes physical `0x1a0500` or `0x1a0d00` before one jump into the
same target I-cache line at `0x1a0400`. This table gives the complete
opening-to-return interval in CPU cycles. All three entry offsets and
all prepared tags share the indicated timing band.

| Prepared index | Target-page prime | Other-page prime |
| --- | ---: | ---: |
| Resident target | 6 | 6 |
| Same 1 MiB region victim | 49 | 56–57 |
| Other 1 MiB region victim | 49 | 56–57 |
| Invalid | 49 | 56–57 |

At matching demand phases and intersecting beam brackets, the
other-page prime adds +7…+8 CPU cycles to misses and zero to hits.
The uncached prime itself takes 21–22 CP0 Count in either placement.
At each matched same-prime opening, changing the discarded tag or
changing the entry from byte 0 to 8 or 24 changes the measured interval
by zero. Both Count halves are present for all treatment cells.
These results cover one physical target and the closed-H late window.

Two independent direct NTSC SummerCart64 boots passed 288 visits
each. The measured openings span +827…+862 Count from the beam
edge. Six programmed prime phases produce four observed demand
residues, 0, 2, 3 and 5 modulo six CPU cycles.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `9cffd2457d6c8dba126464badb6b4fc438b2fc64f19995a2d2780e0b9217ba60` |
| N64 B | `11f3af942574c1dcd515d7879d2e79f66ec0d78379a69493cd3aedf7aa1d322b` |

The addressed request SHA-256 is
`fd2e569e17790da7cf2c73455afb166309e19ced0f2a6b21e9a22af95c659756`.
The cold scope ROM SHA-256 is
`ab3e61b6f295170c29d9307df3c4263feabfd2c9fe5f0cac7cb1ceb66d07e216`.
Selected reference lock
`e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`
produces the same six-cycle warm controls and verifies the tags,
data, and aperture on all 288 visits in each engine. Ares gives
49 cycles at byte 0 and 54 at bytes 8 and 24, for both prime
pages. Mupen gives 54 cycles at all three entries and both
prime pages. The page contrast is zero in both engines. The prime
itself takes 18–22 Count in Ares and 1–2 Count in Mupen.

[Combined original-console qualification](landing.md#combined-icl1-closed-line-and-ivp1-page-prime-qualification)

### IVG1 I-cache refill relative to the DPC witness

Two independent direct NTSC SummerCart64 cold boots each passed all
144 visits of #2420 parameter 1. The beginning and ending idle
DPC_STATUS sweeps each gave 28, 27 and 27 CPU clocks in the same
residue order. Both Count halves are present at each RCP-relative
residue. Each measured pad has the same opening-phase coverage for
resident and invalid-tag visits.

| DPC-relative opening residue | Warm CPU clocks | Cold, target-page prime | Cold, displaced prime |
| ---: | ---: | ---: | ---: |
| 0 | 6 | 49 (+43) | 57 (+51) |
| 1 | 6 | 50 (+44) | 57 (+51) |
| 2 | 6 | 49 (+43) | 56 (+50) |

Parentheses give cold minus warm CPU clocks. The newly covered phase
adds one open-row refill clock. The two captures open 828–865 Count
after the closed-H line edge and retain the original prime and target
addresses and offer and return PCs. Both prime placements take
21–22 Count through the dependent return. The original IVP1 and the
shared DSC1 worker passed their 288- and 540-visit holdouts.

Mupen 05e3be66 completes all 144 visits on the exact scored ROM with
the original tag and data checks intact. It gives 28 clocks at every
DPC_STATUS opening and therefore fails the phase reference. Its
raw Count classes still include 49/50-clock target-page misses.
The archived original IVP1 scope and Default failure have different
timing distributions on that same build. Their raw Count labels
carry no independent DPC alignment.

Validation archive and parameter-1 ROM SHA-256
`95d2441c24cd764ce454da5bd512db40ef612438b93b6a3d879ee612babc45dc`.
[Fixture](../cpu.md#dpc-anchored-ivp1-refill-phase-sweep)

## DHR1 dirty replacement and return to a resident hit

### DPC-relative train phases

DHR1 v4 passes all 292 visits on direct SummerCart64 NTSC with an
Expansion Pak. The six exact train spans agree across cold and warm
starts, both incoming Count halves and both reciprocal orders.
Cold Default, same-boot warm ALL and `SHUFFLE 1` each report 1,785 rows
with 272 expected skips and zero failures. The original isolated and
spill checks keep their existing timing bounds.

| Train span in PClocks | Phase 0 | 1 | 2 | 3 | 4 | 5 |
|---|---:|---:|---:|---:|---:|---:|
| Clean ALU | 179 | 180 | 179 | 179 | 180 | 179 |
| Dirty ALU | 197 | 198 | 197 | 197 | 198 | 197 |
| Clean LW | 185 | 187 | 186 | 185 | 187 | 186 |
| Dirty LW | 203 | 204 | 203 | 203 | 204 | 203 |

The phase-matched dirty-minus-clean ALU result is +18 PClocks throughout.
LW measures +18 at phases 0 and 3 and +17 at the other four phases.
The C scorer replay rejects a 187/203 LW pair in each of the 24
matched cohorts and rejects swaps between distinct phase vectors.
The qualification retains the raw Count and BANK brackets and the
original ares trace with the +16 PClock contrast.
Scoped ROM SHA-256
`86bbecd2e67e40ffeaa80472b4ff6ea176ea45697af39f97e9108058d9bc22de`.
Addressed request SHA-256
`5392e7a89cf2d48ff59350d509b21335686413f9876d5256334db4710ef62e5c`.

### Original Count-half qualification

Two independent cold direct SummerCart64 NTSC Expansion Pak runs of
#2413 pass all 212 visits and the in-ROM timing grade. They take 90.314 and
90.318 ms by guest Count, with opening brackets within +993…+1026 Count. The cold scope ROM SHA-256 is
`8d7bbe68540ec70d5e2df0f1a4e61377c3f67a993ca1d00907e9e49ed0259f1c`.
The packet SHA-256 values are
`072dc892e192b966b40a88cebac944d2656af4d79a0afaaf0fa57b1ec8d2a99b`
and `eb03d2b95304800d236e2ac7467a4c73732fac41be39196ab3ff00ba6c019280`.
Addressed request SHA-256
`84073afca5e29e8027da27d38d56c6e8dc97647d9db8b6931b55def04179d59b`.

| Measurement in PClocks | Warm lead | Clean victim | Dirty victim |
|---|---:|---:|---:|
| First-demand cut | 3 | 36 | 36 |
| Lead plus independent ALU with fixed tail | 16 | 49 | 49 |
| Lead plus independent LW at gap zero | 16 | 52 | 52 |
| Warm-subtracted return-to-hit at gaps 0–4 | — | +3, +2, +1, 0, 0 | +3, +2, +1, 0, 0 |
| Four alternating demands with ALU successors | — | 179–180 | 197–198 |
| Four alternating demands with resident LW successors | — | 185–187 | 203–204 |

On each boot, the dirty-minus-clean comparison is zero for the
first-demand stamp and for the adjacent independent LW. The individual
LW and ALU comparisons include matching RI endpoints and opening
brackets in both Count phases. The four-operand contrasts require the
same Count half and a shared beam aperture. The raw report identifies
the subset also matching both RI snapshots. Both train comparisons
have same-RI matches and reproduce the +18 and +17…+18 PClock costs.

With one intervening slot, both warm spills take 16 PClocks alone
and 17 with the adjacent reload. Both cold spills take 51 and 52.
With three slots, the corresponding cold values are 49 and 50.
The loaded-GPR and unrelated-GPR stores have zero signed difference
in every matching comparison. The independent store and spill both
retain the one-PClock adjacent store-to-cache interlock. The
post-close SYNC stamp trails the last Count stamp by one Count
in every console visit. The backing witness verifies dirty eviction
by that post-window observation, with its exact drain time unresolved.

The RHT1 and DHR1 installed CPU template is byte-identical before
patching the same fixed body. The observed stack pointer is
`0x8019fed0`. The timed instructions and stamps use registers, and the
worker saves state to the original fixed sampler area. Horizontal
scanout remains closed with the ordinary vertical window and
RGBA16 selected.

The RHT1 reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`
was replayed on the exact cartridge. Both engines deliver all 212
functional witnesses. Ares takes 37 PClocks to either first-demand
stamp and reproduces the clean recovery schedule, while its dirty
recovery is zero at every gap. At gap zero its dirty LW is three
PClocks faster than its clean LW. Its dirty train costs +14 with
ALU successors and +7 with LW successors. Mupen takes 50 PClocks
to either first-demand stamp and gives one PClock of recovery for
the immediate clean or dirty LW. Both retain the zero dependent
spill contrast. Both miss the scored timing bands.

The raw console packets, signed comparisons, original scout,
pinned native replays, ROM, ELF and source bundle are filed in
Accu64Validation under the cold scope ROM SHA-256.

A later warm ALL paired two different native Count cycles after
rollover. Rows 68 and 76 had the same raw modulo-three label.
Their equal 52-clock spans hid the one-clock resident reload
cost. The directed wrap control put the native wrap at the same
point in the matrix. The shared Count origin restored the exact
reload contrast.

The same control exposed a separate seven-to-eight-clock dirty
refill difference at the former beam aperture. Some failing
pairs had identical refresh endpoint parity. The new worker
aligns to a rising refresh BANK edge with VI stopped. It loads
the Count origin into a register before that edge, which keeps a
late data lookup from replacing the prepared page immediately
before the timed body. The repaired targeted replay preserves
all 180 pairings. Rows 32 and 34 both measure 52 PClocks. Its
refresh-relative issue brackets span +545…+562 Count.


The initial train score associated individual timings with a Count
half. The same ROM measured 185 instead of 187 in warm ALL, and
187 instead of 185 in the reordered and focused runs. The retained
warm packet reproduces the latter timing result with all witnesses.
Its train timings exchange Count halves relative to the cold visits,
while both signed dirty-minus-clean contrasts stay in their original
bands. The calibrated suite scores the observed absolute train bands
across Count halves and retains the same phase-matched signed checks.

The integrated ROM SHA-256 is
`d289253278915dd29af1f03373571bf08f21bbd924ad724f4815444fd9d74d30`.
Cold Default, warm ALL and SHUFFLE 1 each reported 1,384 rows with
no failures, unexpected skips or verdict changes. The focused
212-visit warm rerun took 95.76 ms including test dispatch and
cleanup. The separately retained warm ALL packet confirms the
+17…+18 PClock dirty LW train contrast. The original #1593 row
passed all three batches.

## Warm doubleword loads and context return

LCR1 (#2437) places its load train at the same cached PC for every
operand and stride choice. Each independent load reads a separate
16-byte line from the same prewarmed frame at `0x801b0800`.
It compares 1, 2, 8 and 16 aligned `LD` instructions against
matched `LW` and NOP trains. Immediate and one-slot-spaced address
dependencies and a two-load, same-destination pair distinguish
load-use latency and destination reuse from independent throughput.
All 16 register witnesses and the backing data are checked after the
last Count stamp. Three Count samples at each edge recover the start
and end half-phase.

The measurements follow the [VR4300 User's Manual §3.2.1](https://hack64.net/docs/VR43XX.pdf#page=61)
and [§4.6.5 Figure 4-16](https://hack64.net/docs/VR43XX.pdf#page=110)
for the one-clock D-cache-hit load-use interlock, and
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) for Count's
one increment per two PClocks.

The synchronous exception uses the same saved-register set and
16-byte strides as PDT1 and VHC1. It crosses an EPC write with
EPC plus Status and crosses the register restores with an
instruction-count matched sham. Each variation uses the same
exception vector, resume address, frame, and patch sites.
The EPC and Status writes meet the ERET hazards in
[Table 19-2](https://hack64.net/docs/VR43XX.pdf#page=625).
Raw endpoints include vector entry, the completed save, return-tail
start, the pre-ERET stamp, and the first resumed instruction.
The return tail and first resumed instruction also have separate
half-phase witnesses. The test verifies CP0 state and all 16 saved
and resumed values.

The test runs in Default. For a standalone packet, send `RUN 2437`
and `RAW 2437`. For cold autostart, use
`python3 tools/scope_mailbox.py select accu64.z64 lcr1.z64 2437 0`.
Decode the raw packet or whole mailbox with
`python3 tools/check_cached_ld_return.py capture.bin`.

Each of two independent NTSC SummerCart64 cold boots passed all
80 visits. The three independent trains give 2, 3, 9 and 17 PClocks,
including the closing-stamp edge. The adjacent address dependency and
same-destination pair each add one PClock. The spaced dependency
matches its independent control. Return-tail to resume takes 28
PClocks after an EPC write and 29 after EPC plus Status. Restoring
the 16 registers matches the NOP sham in each case.

| LCR1 artifact | SHA-256 |
| --- | --- |
| Cold mailbox ROM | `8b630924b509b92300ac4001ae99394e133640632bf303f9deed2d096c6bcace` |
| Cold A packet | `e97c994840f4a827e9e00162ee0a55c5079d59b49f13d275662a6834343781fb` |
| Cold B packet | `59e482436e264e9ff3948215dfbcd625f61106e71b33654401e91e778725118b` |

Under lock `90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`,
the selected ares and Mupen binaries pass all data and exception
witnesses on the exact ROM. They take 33 and 32 PClocks respectively
for the 16-LD bracket. The restore increases their return bracket by
16 and 15 PClocks respectively. Both give the same timing with and
without the additional Status write. The raw packets and exact inputs
are in Accu64Validation under the cold mailbox ROM SHA-256.

The integrated ROM `f16d3d332f6c25983bc1ad952912c526393c4ee4c0e3e5238c1858399dd31e17`
passed both cold Default and warm ALL. Each reported 1,412 rows and
257 expected skips, with zero failures or changed verdicts. The
standalone warm rerun also passed all 80 visits. The host suite
completed 179 tests with 10 optional skips.

## RLJ1 resident word loads before register jumps

Two cold direct-SummerCart64 boots of
`b278212ada280648bdef07c53ceb3e7edc39b39fbb7093602fb899e5e2690432`
pass all 184 visits in [RLJ1](../cpu.md#resident-lw-before-jr-and-jalr).
Each recipe runs four times in each Count half. Both `JR` and `JALR`
use the same jump PC at `0x801a6208` and the same closing Count PC at
`0x801a6290`. Each hop verifies its load, target and, for `JALR`, link.

| Condition | Single bracket | Four-hop bracket |
| --- | ---: | ---: |
| Adjacent LW, independent target | 8 | 23 |
| Adjacent LW, dependent target | 9 | 27 |
| One intervening NOP, either target source | 8 | 23 |

Brackets are in CPU clocks. An independent ALU instruction between LW
and either jump also takes eight clocks. Loading the following `JALR`'s
link destination takes eight clocks at both gaps and leaves PC+8.
The first hardware capture corrected the initial nine-clock prediction
for the adjacent link overwrite. Its data and link guards already
matched. Direct `J` takes eight clocks with the dry, adjacent SW and
spaced SW controls. The one-clock adjacent target-use difference follows
the documented load interlock. [VR4300 User's Manual Table 3-1](https://hack64.net/docs/VR43XX.pdf#page=62) ·
[Load interlock §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

The pinned LCR1 reference emulators complete the same 184 functional
visits. Ares measures nine clocks for either adjacent target source and
27 for both four-hop trains. Mupen measures eight and 23 respectively.
The signed comparison uses the same visit, jump, train length and Count
half for the independent and dependent readings.

## Same-index SW allocation and LW return

XDS1 (#2439) holds A at physical `0x1baaf0`. B is either
`0x1bcaf0` at +8 KiB in the same region, or `0x206af0` across
the 2 MiB boundary. The three lines use the same cache index and
have equal offsets within their 2 KiB rows. Each visit primes A
and then B, with either a clean B line or an extra hit store to B.
The program reuses the same fixed cached store PC in all treatments.
For each gap, the successor LW and adjacent independent resident LW
also use matching PCs across placement and state.

The isolated cut closes immediately after SW A. The pair cut
closes after the independent resident LW. It varies zero, four,
and 24 intervening slots between SW A and LW B. The eight-iteration
train compensates the gap with idle slots and retains its loop
length. The dirty train restores the initial state through a hit
store to B at the fixed redirty slot. Both trains have at least
36 slots between the final LW pair and the redirty slot.

The [VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
and [§11.7](https://hack64.net/docs/VR43XX.pdf#page=281) describe
write-buffer use when a store or load evicts a dirty line.
Three Count reads at each edge recover both half-phases as in
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164). The cuts
measure the CPU path. TagLo, returned values, ordered backing
words, and final flush guards verify the replacement. The sampler
reads backing through KSEG1 before returning to code that could
displace the resident line.

Enabled NTSC VI runs with H_START closed and refresh left enabled.
The sampler records an actual half-line edge and opens at a
programmed Count phase. It takes the next adjacent edge after
warming, including when setup crosses a field. Patching changed
instructions reduced the missed-line intervals in the fixed-line
pilot. The pilot packets retain the long intervals and drained
AI buffers that led to acquiring the actual edge.

A resident hit SW replaces the first idle slot in the four-slot
control. With an Expansion Pak, two independent cold walks from
`0x6265c0` and `0x626dd0` precede the Count opening in separate
visits. The packet brackets those walks and preserves the interval
to the measured SW. The secondary AI visits check a live silent
queue around the cuts. The scored absolute and signed bands use
quiet matched visits. Walker and AI timing remains in the raw
packet with their functional checks.

Run #2439 from Default or use `RUN 2439` for a standalone capture.
Select cold autostart with
`python3 tools/scope_mailbox.py select accu64.z64 xds1.z64 2439 0`.
Decode either packet with
`python3 tools/check_cross_dirty_store.py capture.bin`.

Both independent NTSC SummerCart64 cold boots pass all 336 visits and
the in-ROM timing score. At the four-slot dirty cut, all 16 openings per
placement intersect their corresponding native Count brackets.

| Placement | First SW | Four-slot SW/LW pair | Eight-iteration train |
| --- | ---: | ---: | ---: |
| Same region | 46–47 | 106–107 | 1,611–1,613 |
| Across 2 MiB | 39–40 | 91–92 | 1,513–1,515 |

These are absolute CPU clocks. At four slots, dirty B adds 10–11
clocks to the pair at either placement. It adds 92–95 clocks to the
local train and 73–76 across 2 MiB. At 24 slots, the dirty-minus-clean
train contrast is −70 locally and zero across the boundary.
The resident gap store preserves the quiet four-slot pair and train
contrasts on the matched visits. The ordered B and A backing
observations and the final flush witnesses pass in both placements.

Both selected native stacks deliver all 336 functional visits. At
four slots, the selected ares pair is +3…+4 CPU clocks locally and
−1…0 across 2 MiB. Its signed train results are +44…+46 and
−10…−8 respectively. Selected Mupen gives +15…+16 and +21…+22
for the pair, and +148…+150 and +55…+57 for the train.

| XDS1 artifact | SHA-256 |
| --- | --- |
| Cold mailbox ROM | `2c79ab9a7544aebba29880e0f1af7e127a44830c4446b6181636c0b7f4bcbb09` |
| Cold A packet | `b93045daae0479e5b3d38afe170938ba6bf599d85d12e1f512d8ad37d20e71ba` |
| Cold B packet | `9abe7f32091db0b79e3d567929e695aeadd8e8f73f644d4d64e290f0fd3e5c21` |

The packets, exact selected lock, and signed comparisons are in
Accu64Validation under the cold mailbox ROM SHA-256.

The combined release ROM
`c52f5ed505c1c56e72b2336b430faed899b813d113ad2d972487b035312b1e86`
passed cold Default and warm ALL with 1,414 rows and 257 expected
skips per batch. The reordered `2413 2438 2439` replay and standalone
XDS1 run passed. The standalone took 126.162 ms through the USB
test-end marker. The archive retains the same-ROM reports and
the controls for the [LoadBlock](rdp-texture.md#refresh-phase-at-start)
and [PI return](memory.md#pi-offer-phase-control) timing repairs.

## First refill word and successor use

RFW1 (#2440) uses DHR1's physical demand `0x1bc200`, conflicting
victim `0x1be200`, resident line `0x1bc210`, and same-page uncached
primer `0x1bc700`. The original qualification used an enabled
NTSC VI with H_START zero and acquired a half-line anchor. The
current worker stops VI after an empty field and uses DHR1's
sampled rising refresh BANK edge. It warms the copied instructions
and reads the Count origin before acquiring that edge.
It dirties the selected victim after the caller's last report access.
It takes the same primer read before every demand and checks
the initial and final data and instruction tags, loaded values,
victim backing after SYNC, and beam and refresh witnesses.

The cached LW at `0x801a6300` selects the +0 or +4 word. Each is
a pointer to the corresponding +0 or +4 word in the resident line.
The successor uses one slot after 0, 1, or 3 independent slots.
It executes independent ADDU, dependent ADDU, a resident LW,
a loaded-base LW to that same resident word, or an independent-base
LW from +4 or +8 of the filling line. The closing Count triplet
stays at `0x801a6338`. The dedicated first cut also places an
independent Count read in the slot immediately after LW.

The [VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)
predicts a one-clock immediate load-use interlock.
[§4.6.7](https://hack64.net/docs/VR43XX.pdf#page=111) describes the
separate data cache busy interlock.
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120) covers the write
buffer, and [§11.7](https://hack64.net/docs/VR43XX.pdf#page=280) and
[§12.2.1](https://hack64.net/docs/VR43XX.pdf#page=290) describe
critical-doubleword-first replacement. The first cut times CPU
issue after the requested word. The paired cuts measure the
successor and remaining cache recovery with data and address dependencies.

The two reciprocal passes each sweep both Count halves. Raw packets
retain six Count samples per final bracket, the extra first-cut
triplet, the anchor bracket, and RI and VI settings. The original
scout retained two deferred beam openings at +1,015 Count, with
57-clock refill brackets. A later cold Default missed the line-204
opening after 36 complete visits. The refresh-relative guard
checks each visit's aperture, and each paired check requires
intersecting apertures in both Count phases of both visits.

```sh
python3 tools/scope_mailbox.py select accu64.z64 rfw1.z64 2440 0
python3 tools/check_refill_first_word_use.py capture.bin
```

Two independent direct-SC64 cold boots each pass all 456 visits.
At the scheduled openings the +0 and +4 leads agree, and the clean
and dirty replacements agree. The first cut is 3 CPU clocks when
warm and 36 with a replacement. In the full cut the independent ALU
takes 16 clocks warm and 49 cold. Immediate dependent ADDU adds one
clock in both states. With one instruction between load and use,
the difference is zero.

| Successor after a miss | Gap 0 | Gap 1 | Gap 3 |
| --- | ---: | ---: | ---: |
| Independent ADDU | 49 | 49 | 49 |
| Dependent ADDU | 50 | 49 | 49 |
| Resident LW | 52 | 51 | 49 |
| Loaded-base LW to the resident word | 52 | 51 | 49 |
| LW from +4 or +8 of the filling line | 52 | 51 | 49 |

Values are CPU clocks. Each boot also retains two visits whose
opening bracket starts past the programmed aperture. Both pass the
functional checks and report 56–57 clocks. Their matched scheduled
visits take 49 clocks.

The pinned ares first cut is 4 clocks warm and 37 cold. At +0 and
gap zero, its resident LW adds three clocks after the clean refill
and zero after the dirty refill. Its cold dependent ADDU has no
resolved extra clock in that cut. The pinned Mupen first cut is 3
clocks warm and 50 cold. Its gap-zero resident LW adds one clock
after either replacement. Both native packets retain all functional
visits.

## Cross-region dirty successor train

XFU1 (#2441) reuses XDS1's `0x1baaf0` and `0x206af0` lines, four
independent slots from SW A to LW B, and eight iterations. The
LW B, redirty store, loop branch and final cut keep their PCs.
The immediate successor selects independent or dependent ADDU,
the original resident LW, or a read from +4 or +8 of B. Another
pair computes the same resident address from known or loaded bits
of B. Both use the same ANDI, ADDU and LW slots. The mask keeps
any address in the guarded resident line.

Quiet closed VI, the actual opening phase, the alternating dirty
word, the expected successor result throughout the train, and both
ordered and final backing words are verified. Both reciprocal
passes sample four CPU phases. The signed train comparisons use
intersecting opening brackets from both passes and at least two phases.

```sh
python3 tools/scope_mailbox.py select accu64.z64 xfu1.z64 2441 0
python3 tools/check_cross_dirty_store.py capture.bin
```

The two direct-SC64 cold boots each pass 56 visits. All 16 paired
openings per contrast intersect.

| Successor | Train CPU clocks | Matched delta |
| --- | ---: | ---: |
| Resident LW | 1,513–1,515 | Reference |
| Independent ADDU | 1,489–1,491 | −24 against resident LW |
| Dependent ADDU | 1,501–1,502 | +10…+12 against independent ADDU |
| LW from B+4 or B+8 | 1,513–1,515 | 0 against resident LW |
| Address from known B bits | 1,501–1,502 | −14…−12 against resident LW |
| Address from loaded B bits | 1,501–1,502 | 0 against known B bits |

The pinned native stacks both complete all functional visits. Ares
uses 1,505 clocks throughout the matrix. Mupen uses 1,562 for the
independent ADDU and known-address arms and 1,570 for the other arms.

The combined release ROM
`e38a6ed5897c963681cc88e558230fcec9e830fe3be4534e3865a5fb0e6ff806`
passed cold Default and warm ALL. Both completed 1,416 rows with
257 expected skips and zero failures. The inverse-order
`2441 2413 2440 2439` replay and standalone runs passed.
RFW1 and XFU1 took 161.521 ms and 71.003 ms through their respective
USB test-end markers. The host suite ran 180 tests with 10 optional
skips. The scoped ROMs, ELF, raw packets, settings, signed comparisons
and reference lock are preserved under the RFW1 ROM digest
`05c8b5e55a9024d686b111eed1d55cfc5259b78458c49f2ef39274f2d4a00b0f`.

## IPD1 interleaved pointer reads and dirty refill pairs

Two independent direct-SummerCart64 cold boots of
`a64ad8c2d424d1a739a06c7758ac4d6baffbcf91fc6a7641d6eb2569c24916f7`
passed all 256 visits. [#2445](../cpu.md#interleaved-pointer-reads-and-dirty-refill-pairs)
uses SW A at `0x80206af0` and LW B at `0x801baaf0`. Its resident B
control is `0x801baaa0`. The warm and cold walks use the same two
low-memory address sequences. All 128 quartets share their beam-relative
opening brackets across the four cache treatments.

| Iterations | Spill NOPs | Cold walks minus resident | Dirty pair minus resident | Combined minus resident | Interaction |
| --- | --- | --- | --- | --- | --- |
| 1 | 1 | 84…86 | 82…98 | 167…183 | −7…+8 |
| 1 | 3 | 80…82 | 90…91 | 170…173 | −1…+1 |
| 8 | 1 | 679…681 | 656…676 | 1,337…1,369 | −8…+17 |
| 8 | 3 | 654…656 | 656…676 | 1,304…1,324 | −18…+4 |

All values are CPU clocks. Interaction is `combined − walk − dirty +
resident`, calculated within each matched quartet. The resident controls
take 66 and 521 clocks. The eight-iteration cut with one spill NOP has
a 17–24-clock interaction swing across the four SW A spacings within
each visit order and Count half. Shift one gives −8…−4 clocks. Shifts
zero and two give +11…+17 and +11…+15 respectively. The ROM scores
absolute and signed timings, including the swing over matched openings.

Both pinned native references pass the data and cache witnesses and
record zero interaction across the matrix. On the eight-iteration cut
with one spill NOP, Ares adds 704 clocks for the walks and 648 for the
dirty pair. Mupen adds 752 and 705 respectively. The raw archive retains
the actual Count triplets, beam and RI samples, tags, and backing words.

## PHA1 pointer-dependent halfword allocation

[#2876](../cpu.md#pointer-dependent-halfword-allocation) pairs SH
and SW at one warmed PC after a cold pointer LW. The replacement
line and the pointer node have disjoint D-cache indices. The
clean and dirty victims use the same index as the destination.
The setup primes both 2 KiB pages after a bracketed RI BANK
transition and uses the guarded DPC origin at the actual opening.
VI scanout is stopped and AI is idle.

Independent NTSC direct SummerCart64 forward and reverse boots
each passed all 818 visits at six CPU phases and both BANK
polarities. The full runs opened 264–270 Count after the final
BANK tap. Both 70-visit compact Default dispatches passed,
one before and one after a passing #2445. Command-to-test-end
times were 74.657 and 89.959 ms. Their openings were 262–270
Count after BANK. The full callbacks took about 450 ms, so the
compact cohort exercises both placements, victim states, store
widths and the distinct prefix cuts in Default.

| Victim | First, lone / merges | Two nodes, lone / merges | Eight nodes, lone / merges |
| --- | --- | --- | --- |
| Clean, either placement | 99–100 / 102–103 | 197–198 / 203–204 | 782–783 / 806–807 |
| Dirty, same region | 99–100 / 102–103 | 215–216 / 218–219 | 908–909 / 911–912 |
| Dirty, remote region | 99–100 / 102–103 | 204–205 / 207–208 | 834–835 / 837–838 |

Values are CPU clocks. The independent readback cut matches the
one-node throughput cut. The first dirty replacement has the
same exposed duration as its clean control. Without merges, the
matched dirty increment over two nodes is 18 clocks near and 7
clocks remote. At eight nodes it is 126 and 52 clocks. The
resident sham and merge trains take 82 and 106 clocks. The
cold pointer-only control takes 357–358 clocks. Every paired
SH−SW difference is zero, including the separate SYNC bracket.
The ROM scores each absolute phase-dependent result and the
matched width difference. The two placements exercise distinct physical address regions.

The handoff-pinned ares `f8337959` passes all 70 functional
checks in the compact ROM. At the eight-node cut, SH takes
14–24 CPU clocks longer than its corresponding SW arm and
the ROM rejects the timing. Its SYNC bracket still matches.
The comparison uses the same generated nodes and destination data. Pinned
Mupen `10d7810d` passes all 70 functional checks and matches the
clean trains. Its dirty SH−SW difference is +4 clocks with the
near victim and −7 with the remote victim. These results retain
the same eight-clock SYNC bracket.

The scouts found a four-clock error in converting the common
runway to a 3/3-clock opening triplet. The realized phases and
raw timing remained usable for calibration. A subsequent build
exposed a layout alias in the source image copy. Its old tag
was valid at a node's index even though it was a different
physical line. The final sampler clears the cold indices after
copying the image and snapshots tags before returning to C.
The original packets and exact ROMs are in the scoped archive.

Request SHA-256
`c68d7c969a9c0e84ac76280411bda2b55b070f76833b9cdb24dc363ff47df052`.
Scoped archive
`Accu64Validation/runs/pointer-halfword-allocation-c68d7c969a9c-scoped/`.

## FDH1 first dirty pair history

Two independent direct-SummerCart64 cold boots of
`ab5f0dcd0ced47b3072a2d8c5f8265053e6930c6ab72d6f308394627a6c87f50`
each passed all 256 [#2446](../cpu.md#first-dirty-pair-and-prior-rdram-access)
visits. All 320 cut pairs and one-versus-two-iteration quartets across
the two boots have intersecting line-relative openings within the same
Count half and visit order. The physical beam tags and both RI samples
remain in each record. Preparation ended 144–195 Count before opening
in the fresh profiles and 335–3,285 Count before opening in the aged
profiles. H_START stayed zero and refresh stayed enabled.

| Primer and setup | Through SW A | Through LW B | First iteration | Second increment | First minus second |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original, aged | 37…38 | 80…98 | 90…91 | 82…83 | +8 |
| A, same 2 KiB page | 37…38 | 87…88 | 90…91 | 82…83 | +8 |
| A, different page | 45 | 95 | 98 | 82…83 | +15…+16 |
| B, same 2 KiB page | 37…45 | 80 | 83 | 82…83 | 0…+1 |
| B, different page | 37…38 | 87…95 | 90…101 | 71…83 | +8…+30 |
| Original, fresh | 37…38 | 80 | 83 | 82…94 | −11…+1 |
| Original, aged, empty V | 37…38 | 80 | 83 | 82…83 | 0…+1 |
| Original, fresh, empty V | 37…48 | 80…90 | 83 | 82…83 | 0…+1 |

All values are CPU clocks over the resident control. The second
increment subtracts the independent one-iteration cost from the
two-iteration cost, so variation in either visit contributes to that
column. With the original primer the first iteration costs exactly
eight clocks more than the derived second. The B same-page primer,
fresh preparation and the empty vertical window each reduce the
first-iteration cost by seven or eight clocks. A different-page
primer on A adds seven or eight clocks. The data establish sensitivity
to preparation, the vertical window and the previous address.
The observations leave the physical RDRAM mapping and the exact
refresh or VI request sequence open.

Both pinned native references complete the data, register and cache
witnesses. Ares adds 81 clocks in the first and second iterations
in every profile. Mupen adds 103 and 86. Both miss the in-ROM timing
grade and report zero primer and preparation contrasts. The exact
scope ROM, release ELF, signed comparisons and raw packets are
archived under the scope ROM digest above.

The release ROM
`eb694c3a2c0e383f4dd69b0e37a0865cb0896d0606b8f1a95c924528829ca902`
passed cold Default and warm ALL with 1,421 rows, 257 expected
skips, and zero changes in verdict. The reordered
`2446 2445 2439 2441` replay and standalone run passed.
The standalone test-end marker arrived after 118.556 ms.
The host suite ran 180 tests with 10 optional skips.

### FDH1 guarded six-phase schedule

The pre-change main ROM passed all 256 visits on the original console.
The prior phase values selected the two Count halves relative to a
local Count read. The new phase witness uses the guarded DPC origin.
The separate preparation gate crosses RCP classes between reciprocal
visits to each measured launch phase. Default shifts the incoming
phase by one clock. The expanded scopes shift it by five.
The projected rising BANK brackets lie approximately 206–297 Count
before the measured launches across the three final scopes. Every
resident/dirty pair has common line-relative and BANK opening
apertures. All six launch phases also share an aperture within
each measured primer profile and visit order.

The original NTSC Expansion Pak passed all 168 Default visits and
384 visits in each of selectors `1` and `2`. Each result below
holds in both Count halves of the indicated RCP-relative class and in
both visit orders. Values are dirty-minus-resident CPU clocks for one
iteration.

| Primer and setup | Classes 0 and 3 | Classes 1 and 4 | Classes 2 and 5 |
| --- | ---: | ---: | ---: |
| Original, A same page, or B different page | 90 | 90 | 91 |
| A different page | 97 | 98 | 98 |
| B same page, fresh original, or empty vertical window | 82 | 83 | 83 |

The original primer's Default SW and LW cuts add 37–38 and 87–88
clocks, respectively. The two-iteration cut adds 172–174 clocks.
The compact menu case passed in 133.114 ms.
Replaying the ROM scorer with one clock removed from each otherwise
valid first-iteration pair rejects all 144 substitutions. In the
91-clock class the substituted 90 clocks also fail. An incorrect
launch or preparation label and a mismatched BANK bracket fail their
independent checks. The six legacy 89-clock emulator cells retain
their original phase labels.

The FDO1 selector `1` holdout passed all 384 visits. The reordered
sequence #2446, #2445, #2439, #2441, #2446 passed, and both FDH1
packets verified all 168 visits. Cold Default and warm ALL each
reported 1,785 rows, with zero failures, unexpected skips, or changed
outcomes against the matching main receipt.

[Scoped ROMs, original-console packets and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/fdh1-phase-complete-default-f5439d0a-scoped/README.md>)

## FDO1 first dirty pair and VI origin

Two independent direct-SummerCart64 cold boots of
`1c05763bac51ba8b805d13ccc817a711b5172fafb0a8a3ce197a9c00ab19ace6`
pass all 384 [#2450](../cpu.md#first-dirty-pair-and-vi-framebuffer-origin)
visits. Each boot yields 812 cut and crossover comparisons with
intersecting launch and preparation apertures. The full profile
takes 3,662.624–3,662.626 ms in the guest. Openings fall 248–284
Count after the observed launch edge, and preparation ends
3,118–3,173 Count before opening. Launch half-lines 192 and 216
are fixed for the two Count halves. The reciprocal passes use the
same half-line for each corresponding arm.

The table subtracts resident clocks from dirty clocks at the same
placement, control, Count half and reciprocal visit. The second
increment subtracts the one-iteration excess from the independent
two-iteration excess. Units are CPU clocks.

| Vertical window and primer | VI origin | Through SW A | Through LW B | First iteration | Second increment |
| --- | ---: | ---: | ---: | ---: | ---: |
| Passing, disjoint | `0x1ced80` B region | 37…48 | 87…98 | 90…91 | 82…83 |
| Passing, disjoint | `0x21ed80` A region | 44…45 | 87…88 | 90…91 | 82…83 |
| Passing, disjoint | `0x0d6d80` other half of base interval | 37…38 | 79…80 | 82…93 | 71…94 |
| Passing, disjoint | `0x4ded80` remote | 37…38 | 79…80 | 82…83 | 82…83 |
| Empty, disjoint | B region | 37…47 | 79…80 | 82…83 | 82…83 |
| Empty, disjoint | A region | 37…38 | 79…91 | 82…83 | 82…83 |
| Empty, disjoint | Other half | 37…38 | 79…80 | 82…93 | 71…94 |
| Empty, disjoint | Remote | 37…38 | 79…80 | 82…83 | 82…94 |
| Passing, B same page | B region | 37…48 | 79…80 | 82…83 | 82…83 |
| Passing, B same page | A region | 44…45 | 87…88 | 90…91 | 82…83 |
| Passing, B same page | Other half | 37…38 | 79…80 | 82…83 | 82…83 |
| Passing, B same page | Remote | 37…38 | 79…80 | 82…83 | 82…94 |

With the vertical window passing, moving the origin from B's
region to A's keeps the first and second costs unchanged. Four
passing A-to-B comparisons with identical RI endpoints already
have 7–8 extra clocks at SW completion. For B versus remote,
the four passing comparisons with identical RI endpoints have equal SW costs and
8–18 extra clocks by LW B. The two RI-matched first-iteration
comparisons retain 7–8 extra clocks for B. Across all matched
openings, moving B to remote saves 7–8 clocks in the first
iteration and changes the second increment by −1…+1. In the other
half of the base interval, the LW cut consistently comes sooner
than it does at B, while the first and second iteration cuts vary.

The empty window removes 7–8 first-iteration clocks for both A
and B. The B-same-page primer removes 7–8 at B and leaves A's
first-iteration cost unchanged. The origin affects which CPU cut
first sees the delay. The result constrains SW allocation and
SW-to-LW service separately. The SW-to-LW cut includes both the
LW refill and any waiting on prior traffic, so the B write's
retirement time remains unresolved.

Both locked native references complete the 384 functional visits
and match all 812 launch/preparation apertures against each cold
boot. Both give zero origin and primer contrasts. Ares adds 38,
80, 81 and 81 clocks through the SW, LW, first iteration and
second increment. Mupen adds 47, 102, 103 and 86 respectively.
Both miss the in-ROM timing grade. The archive retains the exact
binaries, raw RI endpoints and signed phase-matched comparisons.

The integrated release ROM
`16ad0b4f7471d37708f065f949c71c602e45b7a551cd9b51dc70533388e0696e`
passes cold Default and warm ALL with 1,425 rows and 257
expected skips. Every previous row retains its verdict against
the prior qualified release. The `2450 2446 2449 2445` reordered
replay passes. Standalone FDO1 takes 158.059 ms from USB dispatch
through test end, with 137.591 ms of guest time. The compact
profile runs 24 resident and dirty visits across both Count halves on
the two scored placements. An initial compact run in cold Default
and warm ALL caught a remote first-iteration excess of 93 clocks
in one Count half while the other took 83. The final profile retains three visits per
half at matched line openings and scores four of the six within the
original bounds. A separate compact cold boot passed all 24 visits
in 137.757 ms of guest time, with six matched remote costs of 83.
The host suite runs 180 tests with
10 optional skips.

## DWR1 dirty refill and cold pointer recurrence

Two direct-SummerCart64 cold boots of
`10404bd19467185e2ad26289b014df9144eccaac2cb88c6240c27b806dfae7dd`
each pass all 320 [#2447](../cpu.md#dirty-refill-and-cold-pointer-recurrence)
visits. All 108 comparisons per boot share a beam-relative opening
at the requested Count half, including comparisons between periods.
The scoped guest completes in 85.965–85.966 ms.

| Loop slots | SW shift | Dirty-only at 8 | Combined at 8 | Dirty-only, 4→8 | Combined, 4→8 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 61 | 0 | 1,185…1,187 | 1,877…1,891 | 579…588 | 924…948 |
| 61 | 1 | 1,185…1,187 | 1,858…1,860 | 588 | 924 |
| 62 | 0 | 1,196…1,197 | 1,881…1,883 | 594 | 936 |
| 62 | 1 | 1,196…1,197 | 1,877…1,879 | 583…602 | 924…942 |

Units are CPU clocks. The last two columns are the total for four
additional iterations, derived from independently measured prefixes.
At 61 slots, the combined 2→3 increment is 234 clocks in all eight
shift-zero cohorts. It is 231 in five of eight shift-one cohorts.
The modal 3→4 increments are also 234 and 231. Over 4→8, the modal
totals are 936 and 924, and all eight shift-one cohorts give 924.
The cold-walk-only increment is 150 clocks per iteration in both
periods and both shifts. Over 4→8 at 61 slots, the dirty-only
increment is the same across shifts in six of eight cohorts.
The 4→8 interaction falls by 9–24 clocks with shift one, and the
combined eight-iteration total falls by 19–31 clocks.

Adding one slot makes 234 the modal combined cost per added
iteration for both shifts over 4→8. Over that cut, shift one changes
the interaction by −4…+10 clocks. The combined eight-iteration contrast
is −4 clocks in every cohort. The within-cohort period crossover
reduces the eight-iteration shift advantage by 15–27 clocks.
These cuts measure recurring service. They leave the contribution
of each individual refill or writeback unresolved.

The ROM scores every resident window. The eight-iteration totals and
signed contrasts use three of four reciprocal Count-half samples.
The late interaction requires an intersecting opening across both
prefixes and SW shifts for each scored sample.

Both archived native reference stacks complete all 320 data and
cache checks. Their eight-iteration combined totals show zero SW
shift contrast at both periods. Ares reports 1,873 and 1,881 clocks.
Mupen reports 1,978 and 1,986. Both miss the timing grade. The archive
records the exact binaries and retains the raw Count and RI samples,
all five prefixes, and signed phase-matched comparisons.

The release ROM
`1592a857a6c2325a00d333a4e0b3029a3a739f7b030177c3d9ccf52556f0261f`
passes cold Default and warm ALL with 1,422 rows, 257 expected
skips, and zero changes in verdict. The reordered
`2447 2445 2446 2439` replay passes, and standalone DWR1 reaches
the test-end marker in 106.806 ms. The host suite runs 180 tests
with 10 optional skips.

## DLC1 dirty walk across a VI line edge

Two independent direct-SummerCart64 cold boots of
`bae64b759420df46626811f101a07842412af507717484b646c86b2ecd0b02a6`
pass all 416 [#2449](../cpu.md#dirty-pointer-walk-across-a-vi-line-edge)
visits. Each boot yields 156 shared opening comparisons across the
two vertical windows and their crossover. The full profile takes
6,982.758–6,982.760 ms in the guest.

The table gives added CPU clocks relative to each mode's no-crossing
control at the same Count half and reciprocal visit. Opening bands
are CP0 Count relative to half-line 194. Both windows have H_START
closed and normal refresh. The resident duration is 196 CPU clocks
at every opening. The no-crossing walk-only duration is 450–452
clocks. The dirty-only and combined controls take 450–458 and 707–709
clocks with the window passing, and 442–452 and 701–703 with it empty.

| Vertical window | Programmed gate | Observed opening | Resident | Walk only | Dirty only | Combined |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Passing | 2,604 | −318…−286 | 0 | 0 | −6…0 | +116…+134 |
| Passing | 2,652 | −272…−240 | 0 | 0 | −6…0 | +120…+128 |
| Passing | 2,688 | −234…−203 | 0 | 0 | −6…+9 | +104…+122 |
| Passing | 2,712 | −211…−180 | 0 | 0 | 0…+149 | +114…+132 |
| Passing | 2,724 | −196…−168 | 0 | 0…+122 | +110…+129 | +114…+129 |
| Passing | 2,736 | −186…−155 | 0 | +105…+119 | +110…+140 | +102…+123 |
| Empty | 2,604 | −317…−285 | 0 | 0 | −9…0 | +62…+84 |
| Empty | 2,652 | −267…−235 | 0 | 0 | −9…0 | +60…+75 |
| Empty | 2,688 | −233…−201 | 0 | 0 | −9…+9 | +51…+69 |
| Empty | 2,712 | −209…−174 | 0 | 0 | 0…+83 | +63…+81 |
| Empty | 2,724 | −198…−166 | 0 | 0…+81 | +56…+84 | +60 |
| Empty | 2,736 | −183…−151 | 0 | +59…+74 | +53…+81 | +51…+72 |

The combined arm is already delayed at the earliest crossing gate
and reaches +146 passing and +84 empty over the sweep. The dirty-only
arm first varies by a few clocks at 2,688, with a step as large as
+149 at 2,712. The walk-only arm first varies at 2,724 and is slower
in every cohort at 2,736. The passing-window interaction
`combined − walk − dirty + resident` changes from +95…+146 across
the first seven crossing gates to −133…−98 at the last one. This
bounds where the costs emerge within the prefix. It leaves
individual request service and writeback attribution open.

The in-ROM timing controls grade the absolute no-crossing spans and
signed differences at gates 2,652 and 2,736. The first gate captures
the early combined-only delay. The second captures all three memory
arms after their transitions. Default uses the passing window for
these three settings, with two Count halves at each, and the full
scope grades each window with three of four matched samples.

Both locked emulator stacks complete all 416 functional visits on
the same ROM and measure zero crossing wait in all four modes.
The shared target- and control-opening intervals join all 156 ares
comparisons to each physical boot, and 37 and 25 Mupen comparisons.
Both timing verdicts are 0 clocks against the +70…+175 combined
band at the scored passing-window gate. The archive records the
emulator binaries and signed comparisons against both console boots.

The integrated release ROM
`b7f378cbb2561a334844f8e6b0a71c0cbaed9266ea7ec92a924fceca27ec3df5`
passes cold Default and warm ALL with 1,424 rows, 257
expected skips, and unchanged verdicts for every existing row
against the previous qualified release. The `2449 2447 2446 2445`
ordered replay passes. Standalone DLC1 takes 114.462 ms from USB
dispatch through test end, with 88.747 ms of guest time.
The initial compact schedule took 307.446 ms because setup
missed the next sample line. The final profile spaces the half-line
anchors far enough apart for consecutive visits within each
cache mode to share a field. The host suite runs 180 tests with
10 optional skips.

### DLC1 compact late opening

Cold Default on the initial BFT1 integration exposed a late walk-only
visit with zero added clocks in the first Count half. The other half
added 98 clocks. The dirty-only and combined arms stayed in range, and
all data, tag and beam guards passed. The first-half opening bracket was
−192…−159 Count from the next line, overlapping the earlier passing
compact capture at −185…−153. The archived full sweep shows the
walk-only transition moving within that neighborhood. The raw Count
brackets leave its exact sub-aperture unresolved.

Compact now programs 2,768 Count for the late opening at the same
half-line in each Count half. The fixed loop, memory and tag setup and
all timing bands stay the same. Three cold controls place that cut at
−153…−120 Count. Relative to the no-crossing control, the resident
walk adds zero CPU clocks, the cold walk adds 75–99, dirty-only adds
66–87, and combined adds 108–126. All 24 visits pass in each control.
The 2,736-Count full-sweep visit remains available in the unchanged
full profile.

### DLC1 guarded RCP reference and line admission

Profiles 2 and 3 keep the three-iteration sampler and obtain the
reference from the guarded idle DPC response. The gate covers
physical residues 0–2 at both Count halves. Profile 3 moves
the arithmetic Count origin by 97 ticks and rotates the gate
label by two CPU clocks. Both profiles retain the actual guarded
reference for classification. H_START stays closed, refresh
stays enabled, and both vertical windows are measured.

Independent NTSC SummerCart64 cold boots passed all 576 visits
in each profile with the original warmed instruction addresses.
Each boot retains 144 window-specific phase and opening matches
and 72 passing-minus-empty matches. The compact 72-visit
Default dispatch took 108.988 ms from USB command to test end.
Warm DWR1 #2447, IPD1 #2445, and the original #2449 profile 1
passed before the second guarded Default dispatch at 109.676 ms.
Both compact USB packets contain all 72 visits.

The guarded no-crossing walk-only clocks by RCP residue are
451, 450 and 452. Dirty-only clocks are 450, 452 and 451
for the passing window and 444, 443 and 442 for the empty
window. Separating the residue exposes the one-clock ordering
within each settled band.

| Window and programmed age | Walk only | Dirty only | Combined |
| --- | ---: | ---: | ---: |
| Passing, 2,652 Count | 0 | 0 | +108…+129 |
| Empty, 2,652 Count | 0 | 0 | +54…+80 |
| Passing, 2,768 Count | +81…+108 | +74…+99 | +114…+129 |
| Empty, 2,768 Count | +36…+60 | +26…+45 | +54…+78 |

The table reports added CPU clocks against the no-crossing
control at the same guarded phase. At 2,652 Count, only the
combined body's closing bracket crosses the target line.
At 2,768 Count, all three memory arms cross it. The resident
arm remains at 196 clocks throughout.

The initial scoring layout exposed an ambiguous dirty-only
visit on hardware. At the programmed 2,700-Count cut in the
passing window, reciprocal visit 1 and physical phase 3,
the nominal-origin boot measured +9 CPU clocks and the
shifted-origin boot measured +146. Their dirty-arm openings
were −229…−197 and −219…−187 Count relative to the line. Both had the
same before/after RI snapshots and passed all data and phase
witnesses. The overlapping apertures leave the dirtied
request's admission unresolved. The 2,700 and 2,712 dirty-only
cuts therefore retain clock observations alongside scored
stable early and late cuts. Their physical failure and its
closest matched control are archived.

On the guarded ROM, Ares `5cede519` matches the physical
451/450/452-clock walk baseline by residue. Ares `62f67bd8`
and the newer build with `N64_TRIAL_DPC_EPOCH=0` give
452/451/450. All three pass the data, phase and beam
acquisition guards for 576 visits. Their passing-window
no-crossing dirty control has the same 442–444-clock band as
their empty-window control. At the programmed 2,652-Count
passing aperture, the selected newer build adds 78–110
CPU clocks to the combined control. The same build with
the older DPC epoch adds 78–110, and the older build adds
78–107. The matched signed residuals are archived separately
from these envelopes. The newer build is 6–51 clocks early
on all 24 phase- and beam-matched passing-window pairs at 2,652.

Replaying the original unguarded ROM on the newer build with the
older epoch reproduces the old 450/452 walk baseline at the two
Count halves. The ordinary newer replay reports 451/450.
The guarded sweep retains both halves and resolves the rotation
against three independently labeled residues.

The nominal scoped ROM SHA-256
`42644ae515ca9509f49c75536b94bd02be37fbe972bfb6c2b65fe015904a1d28`
names the TAS-Mini archive. It includes the shifted-origin ROM,
both final scope captures, the initial transition pair, the
compact USB packets and exact native receipts.

## DWO1 dense word stores and VI origin

Two independent NTSC Expansion Pak boots of the direct-SummerCart64
scope ROM
`ce4dd76531ac20e6bd17f7e532df614ebcc42f102477f24316243439840ed701`
each pass all 96 [#2448](../cpu.md#dense-word-stores-and-vi-origin)
visits and yield 96 matched comparisons. The full guest takes
1,583.314 ms on both boots. All runs use CPU target `0x406000` and
victim `0x402000`, and use the same first store PC `0x801d016c`.
The original and 1 MiB relocation use the same 2 MiB device
interval. The 2 MiB relocation uses the neighboring device interval.
The board's independent device enumeration and RI witness support
that distinction. [SPC2 device and RI evidence](rdp-raster.md#spc2-short-sp-packet-crossover)

All 512-line rows below open at half-line 192. The visible columns
subtract the `0x418000` issue time. The interaction columns subtract
the corresponding closed-horizontal difference from the visible
difference in the same visit and phase. Values are CP0 Count.

| Store spacing | Opening | `0x518000` visible | `0x518000` interaction | `0x618000` visible | `0x618000` interaction |
| --- | --- | ---: | ---: | ---: | ---: |
| Dense | Early | −448…−389 | −438…−381 | −409…−398 | −402…−386 |
| Dense | Late | −451…−440 | −449…−438 | −462…−440 | −454…−438 |
| 24 NOPs | Early | −256…−222 | −246…−195 | −266…−221 | −256…−197 |
| 24 NOPs | Late | −292…−251 | −256…−206 | −295…−229 | −259…−191 |

Closed 512-line deltas span −12…+2 Count for dense stores and
−45…−10 for spaced stores. In the 64-line dense early aperture
the visible deltas span −18…−5. The late opening gives
−137…−127 with all matched comparisons. The 64-line spaced
interactions span −41…+8. Absolute spans, both RI endpoints, and
the subset of pairs with identical RI words are retained in the
archive. The SYNC bracket is one Count in all 192 scoped visits.
The Count to the ordered victim read is retained independently.

The first setup capture stopped before issuing stores when it
waited on VI_CURRENT with the pixel type disabled. The Count-based
reset recovered the setup. The 512-line spaced scout used half-line
316. The full profile then moved to half-line 192 to match the
dense case. In a calibration boot at 192, the late same-origin
issue time shortened by 42 Count at overlapping openings with
identical RI endpoints. The retained calibration packet gives
late interactions of −211 and −210 in that visit. The ROM scores
the observed half-line-192 bands for the spaced sweep. Including
the late spaced control in the compact path crossed an additional
field after each dense payload check. That 12-visit path took
249.313 ms through the USB test-end marker. Default uses the
64-line late and 512-line early dense controls.

Both archived Ares and Mupen references finish all data and tag
checks on the exact scoped ROM. Their signed 512-line origin
interactions stay within ±1 Count at both spacings. The reference
lock identifies the builds used in those replays.

The integrated release ROM
`b6037a6f78ed2dd8267d508b250ce1485b68003d095c82800770ed6a41f78734`
passes cold Default and warm ALL with 1,423 rows, 257 expected
skips and zero changes in verdict. The `2448 2432 2415 2447`
replay and all 96 full-profile visits pass. Standalone Default
DWO1 takes 182.675 ms through its USB test-end marker. The host
suite runs 180 tests with 10 optional skips. This release also
qualifies the [VI-plus-AI offer-phase repair](contention.md#vi-and-ai-offer-phase).

### DWO1 compact late dense opening

Cold Default during the initial PAS1 landing produced −461 Count
in the DWO1 dense 512-line early interaction against the original
−457…−335 band. All eight visits passed the functional guards.
The failing quartet intersects the earlier compact opening at
+28…+55 Count. The same-origin visible store body took 20,918 Count.
The relocated visible body took 20,456, against 20,519 in the
earlier passing packet. The closed pair changed by five Count in
its signed contrast. Warm ALL and both suites on current main
passed the original cut.

The compact profile now uses the already-qualified 512-line late
opening. The same worker, cache layout, geometry and timing bounds
apply. The 64-line cut and the full early/late sweep retain their
original schedule. Two independent controls pass all eight visits
and give −455 and −448 Count for the late 512-line interaction at
a common +2,564…+2,593 Count. The final compact dispatch took 194.676 ms.
The saved failure and matched
controls accompany the
[PAS1 qualification](memory.md#pas1-pi-command-admission-after-a-posted-ram-store).

## DSC1 demand and sequential I-cache refill

[DSC1 (#2452)](../cpu.md#i-cache-demand-followed-by-a-sequential-line-crossing)
retains the IVP1 caller geometry and observes the whole path across two
adjacent 32-byte lines. All four visits in a contrast share an actual
CPU half-Count residue modulo six cycles and an intersecting opening
age from the line edge. The packet retains the actual beam line and RI
samples for each member.

The resident interval is nine CPU cycles. The byte-0 control keeps its
follower tag unchanged, even when the demand line is cold. An isolated
demand adds 43 cycles after the target-page prime or 50–51 after the
adjacent-page prime. Invalid and conflicting demand indices share
these bands.

| Entry | Prime | Isolated follower cost | Follower after demand | Pair minus both isolated costs |
| ---: | --- | ---: | ---: | ---: |
| 24 | Target page | 43–44 | 43 | −1…0 |
| 28 | Target page | 43–44 | 43–44 | −1…+1 |
| 24 | Adjacent page | 50–51 | 43 | −8…−7 |
| 28 | Adjacent page | 51 | 43–44 | −8…−7 |

These CPU-cycle bands hold for both vertical windows with H_START zero.
The sequential cost is consistent with a second refill receiving
same-page service. The CPU endpoint brackets leave SysAD grant
timestamps unresolved. With an empty V window the target-page prime sometimes
returns in 17–18 Count against 21–22 Count on the other arms. The decoder
matches actual demand openings after that read.

Two independent NTSC SummerCart64 direct boots each pass all 864 visits
and supply all 48 signed cohorts. The demand openings span +823…+863 CP0
Count from the recorded line edge. The full mailbox ROM SHA-256 is
`4a145416845b21828a97af1a1b1500155d7c36dc7a7f3d47eb4693a197ab7702`.
The two packet SHA-256 values are
`a54bc3fa5a8f66bc2c82f45e021e42094e343e7a968aac46c39aa5b36e1671c4`
and `29d2133e5f56993286dd3930cacc7843d4e9377f211bd5d508bdc187b118a9f8`.

Reference lock `90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
runs the exact same mailbox ROM. Both engines pass all tag, beam, and
marker guards and give zero for the adjacent-page interaction. Ares
charges the follower 43 cycles alone or after a demand miss. Mupen
charges 44 in both conditions. The in-ROM grade flags the calibrated
timing differences in both builds. The archive contains the joint
comparisons, native component identities, and exact addressed handoff
revision `2090d477f00a08b3ca0ea211658143dba7468fc8bc26bdc2737f0e53bd1c6d16`.

The landing ROM SHA-256 is
`098fb6dacb9e22f6fb3d56ac4596bc66d683ca2c035086338ef9552de4cb0e5d`.
Cold Default and warm ALL each passed 1,427 rows with 257 expected
skips and all existing verdicts preserved. The reordered DSC1, IVP1,
closed-line refill and controller control passed. Standalone DSC1
passed 432 visits in 165.928 ms from USB dispatch to test end.
The original IVP1 run passed all 288 visits. Host checks ran 180 tests
with ten optional skips.

The matched quartets share timing relative to their respective
half-line edges. The visits use separate half-lines within the same
programmed vertical treatment. A full visit measures one demand and
at most one sequential follower. The archive retains the six-phase
matrix and the compact Default run.

Artifacts and the signed per-visit comparisons are under
`Accu64Validation/runs/4a145416845b21828a97af1a1b1500155d7c36dc7a7f3d47eb4693a197ab7702/`.

### DSC1 phase coverage with the same-page prime

The first PBD1 integration run retained a DSC1 packet with all 432
individual visits valid and 12 unmatched comparison groups. The
groups all used the empty V window and the target-page prime. At
entry byte 24, warm follower preparation shortened the prime to
17–18 Count, while conflicting follower preparation took 21–22.
In the failed forward group, the warm follower visits reached actual
demand phases 2 and 5. The conflicting follower visits reached 4 and
1. The passing main control at the same line and programmed phase
had overlapping demand residues. This explains the group failure even
though the execution times remained in their calibrated bands.

The compact case now sweeps all six prime phases for the vulnerable
groups, with the same Count/beam match and timing bounds. It executes
540 visits with the same cached worker, offer and return PCs and data
placement. Direct SC64 boot of
`4d50d93154742e909f654465f92ace04be5741f3a56adf037ed29866c60dd9a8`
passed all 48 comparison groups in 151.831 ms of guest time. It
retained packet SHA-256
`75d86495005c7e64731bb503ca95f43b47593f40f2290a8ca1e616b3b5854993`.
The first failed packet, the qualified compact main control and the
paired phase comparison are retained with the PBD1 capture at
`Accu64Validation/runs/afd6a38c3425934e82489769df760ada81fccc556833e5de874f50459dffbc3c/`.

### SDO1 stopped-VI dirty store and sequential refill

The #2452 parameter 2 scope keeps the follower at physical
`0x1a0420` and the incoming data at `0x3ba980`. It crosses the
victim location, store spacing, resident follower control, and
the page primer and witness. The 512 visits cover two rising
BANK-relative launch leads and both visit orders.
[Fixture and commands](../cpu.md#stopped-vi-dirty-store-before-the-sequential-follower)

| SW distance to follower | Same-bank victim, instruction / displaced prime | Other-bank victim, instruction / displaced prime |
| --- | ---: | ---: |
| 1 slot | 155 / 163 | 155 / 163 |
| 2 slots | 188 / 181 | 170 / 178 |
| 3 slots | 187 / 179 | 169 / 176 |
| 65 slots | 167 / 167 | 157 / 164 |

The table gives CPU clocks from the opening stamp through the
first instruction of the cold follower. The warm idle and D-hit
controls take 75 clocks. With a cold follower they take 118
after the instruction-page prime and 125 after the displaced
prime. The dependent consumption bracket takes 5–6 Count in
every treatment.

At one slot, the instruction-primed follower adds 43 clocks above
either dirty-victim resident control. Moving the victim into the
instruction bank leaves the follower time unchanged and raises
the later instruction-page witness to 28 Count. That witness takes
19 Count with the other-bank victim. This combination is consistent
with the short-gap I refill using the primed page, followed by
same-bank outgoing service before the witness.

At two and three slots, the cold follower adds 18 clocks with
the same-bank victim versus the other-bank victim after the
instruction-page prime. The instruction-page witness now takes
17–18 Count and the same-bank victim-page witness takes 21–22.
The long-gap same-bank warm control reverses that witness
relationship, and the cold follower restores the fast instruction
page. The timings and both witness pages support a change in which
row is serviced last as the SW moves earlier. They leave individual
request and writeback grant timestamps unresolved.

Sealed ares `60ed3f60` and PI-width-corrected Mupen `696bf817`
complete the entire functional matrix and fail its timing grade.
At one slot ares takes 195–197 clocks with the same-bank victim
and the instruction page primed. Its two page witnesses each
take 17–18 Count. Mupen takes 166 clocks with either victim
placement at both one and two slots. Its same-bank two-slot
instruction-page witness takes 23 Count, while the victim-page
witness takes 17–18 Count. Both comparisons use the standalone
Accu64 scope ROM.

Two independent direct SummerCart64 NTSC Expansion Pak boots
passed all 512 visits on scope ROM
`fb2310acfaeeacdaf04090f9e91d7c4b08cd37d252e71259dffe8420917ae493`.
The raw packet SHA-256 values are
`c479ee4c1b4f84f5843a3d481e6c343e49de1da543334a47d90cc3cb627211ba`
and `c509095609d73510c9c7df72a1cda8d4f3c92eae494b0ff128839277f71aab05`.

The established DSC1 parameter 1 holdout passes all 864 visits.
Every scored cycle interval matches both archived calibration
boots. RFH1 #2467 passes all 1,728 holdout visits. The DSC1 compact
Default row passes a 240.279 ms warm USB dispatch. SDO1 stays under
explicit parameter 2 because its stopped-VI fixture would add time
to a compact dispatch already over 200 ms.
The ROMs, raw packets, and reference captures are archived under
`Accu64Validation/runs/a116a5a10ed9f0eb0abefc42a57a40c9dacfbfd2df2425fbdf27db3041190861/`.

## IPR1 posted words before a row primer

The #33 quiet profile `0x07` passed 1,080 visits on each of two
independent NTSC N64 direct boots. The near-refresh profile `0x08`
passed 216 visits on each of two more boots. Each scope ran at all
six launch phases, with independent A and B witnesses and both
visit orders. A warm session passed compact Default in 388.575 ms,
all 1,296 IVW1 visits and both IPR1 profiles.
[Fixture and decoder](../cpu.md#posted-words-before-a-row-primer)

`accu_index_primer_test` acquires the shared DPC Count origin with
scanout stopped. `ipr_image` observes a rising RI BANK bracket, opens
the remote and local reset rows and then gates its opening triplet
against that origin. The register-only lead sets the first store
slot phase. `ipr_inspect` verifies the realized phase, BANK and Count
brackets, reset words and final backing data. Compact #33 uses its
ordinary prefix and refresh-window guard. The warm IVW1 holdout
keeps its VI compare reference and exact indexed-writeback checks.

These quiet observations are extra CPU clocks over the matched
register-only primer control.

| Store placement | One store at gap 0 / 16 / 256 | Four stores at gap 0 / 16 / 256 | A witness | B witness |
| --- | --- | --- | ---: | ---: |
| Same bank, different row | 54–55 / 43–44 / 43–44 | 101–102 / 85–86 / 43–44 | 43–44 | 35–36 |
| Same row | 51–52 / 35–36 / 32–33 | 98–99 / 82–83 / 32–33 | 35–36 | 35–36 |
| Other bank | 59–60 / 43–44 / 40–41 | 105–106 / 89–90 / 40–41 | 35–36 | 35–36 |

The same-bank witness difference was exactly +8 CPU clocks at the
common witness residue. A stayed fast in the matched register-only
control. At zero gap the four-store read added 101–102 CPU clocks to
the bracket and left B fast. At 16 slots its direct
bracket was 88–89 clocks and at 256 slots it was 46–47. This covers
both a read that still waits for prior traffic and the drained row
turn.

The near-refresh profile starts from the same rising BANK anchor and
places a single store adjacent to the primer around the projected next
opportunity. It includes zero-store controls. Both cold boots observed
the following BANK polarity and the same settled A and B witness
costs as in the quiet same-bank case.

| Gate after first BANK bracket (Count) | Zero-store primer excess (CPU clocks) | One-store primer excess (CPU clocks) |
| --- | ---: | ---: |
| 2796 | 40–121 | 118–136 |
| 2810 | 74–103 | 90–117 |
| 2824 | 48–74 | 66–89 |

The near-edge samples expose additional CPU wait and retain B as the
fast row. The projected opportunity and the overlapping zero-store
delays leave the individual store grant time unresolved. A compulsory
ordering rule and transit timing remain possible explanations for the
earlier IVW1 emulator trace.

The scoped ROMs, raw packets and matched groups are archived at
`Accu64Validation/runs/posted-words-before-row-primer-cceed137/`.

## UTP1 uncached read after a posted store train

[UTP1 (#2512)](../cpu.md#uncached-read-after-a-posted-store-train) passed
156 visits on each of two direct SummerCart64 NTSC Expansion Pak boots.
Each cold boot includes 72 phase-matched A/B pairs and 12 independent
refresh references. The 78-visit compact Default profile passed a
warm USB dispatch in 80.901 ms. The two cold raw packets are
`9b9d3bdf4b2f28f01e1e5527d073f9346f1ad02ce67f1eba06e4c9b4ca3f1924`
and `bf2bd8c9195af573902c8bd4b8dc975024148f31a5d9539131793c2b90ae98f3`.

| Primer placement | Short primer, 0 / 1 / 5 stores (Count) | Drained primer, 0 / 1 / 5 stores (Count) | First witnesses A / B (Count) |
| --- | --- | --- | --- |
| Same row | 21–22 / 25 / 55–56 | 21–22 / 18 / 18 | 17–18 / 17–18 |
| Same bank, different row | 21–22 / 30–31 / 60–61 | 21–22 / 23–24 / 23–24 | 21–22 / 17–18 |
| Other bank | 21–22 / 29–30 / 59–60 | 21–22 / 21–22 / 21–22 | 21–22 / 17–18 with zero stores, 17–18 / 17–18 with stores |

In the same-bank treatment, B is the fast row on both launch leads and
at both spacings, including immediately after the five-store train.
The independent A witness takes 3–5 Count longer than B. The same-row
control keeps both witnesses fast. With B in another bank, stores to
A make A fast too. The refresh references all take 17–18 Count after
two observed rising BANK edges. The separation between those samples
clusters near 5,960, 8,947 and 11,919 Count. The reference band leaves
possible refresh closure unresolved. The active contrasts constrain the
row state at the witness and leave individual store grant times unresolved.

Archived Ares `84c21368` returns every expected payload and guard word.
Both same-bank witnesses take 17–18 Count for every train length at both
spacings. Its short five-store primer takes 52–53 Count at all three
placements. The original-console and Ares runs use the same scope ROM
`b6b2831a0ebb97f3f5cf339a8a7c69e05304d07ea306f1abfc7fc18cff8de4c6`.

Two original-console cold boots of SDO1 parameter 3 passed all 512 visits
with the packet at `0x420000`. Every follower bracket matches parameter 2
and its two archived cold runs. For a cold follower with the instruction
page primed, the one-slot local and other-bank cases both take 155 CPU
clocks. The two-slot cases take 188 and 170 clocks respectively. Ares
`84c21368` also gives identical follower brackets across the two packet
banks, with 156–158 clocks at one slot and 177 / 170 at two slots. The
original-console DSC1 parameter 1 holdout matches all 864 follower brackets
from the earlier qualification.

The ROMs, raw packets, timings, and disassembly excerpts are archived under
`Accu64Validation/runs/9faa77757a702d3c2a6b8a8960255d84070b3e35b9c81127476ad4e55825fa90/`.

## SDO1 incoming device and launch phase

[SDO1 #2452 argument 5](../cpu.md#incoming-line-on-a-sibling-bank-or-separate-device)
changes the incoming data bank while holding the instruction line,
local and remote victims, and instruction-row prime fixed. The
two incoming addresses have the same low 20 bits. They use bank 0
on the instruction bank's device or bank 4 on a separate device.

Two calibration boots repeated all 576 visits on the direct
SummerCart64 NTSC Expansion Pak console. Two scored cold boots
and warm USB reproduced every phase-indexed interval. The DPC
phase origin is sampled before setup. The copied worker checks
its realized phase and brackets the rising RI BANK edge before
priming. All 24 arms in each visit, gap, and phase have
overlapping opening brackets at the early lead. The realized
opening bounds span +416…+452 Count and every allocation closes
by +589 Count in the qualified runs.

| Gap | Cold follower, hit | Cold follower, local victim | Cold follower, remote victim |
| ---: | --- | --- | --- |
| 2 | 118, 118, 119 | 188, 187, 188 | 170, 169, 170 |
| 3 | 118, 118, 119 | 187, 187, 186 | 169, 169, 168 |

The triples are whole CPU clocks for opening phases 0–2 and
repeat at 3–5. Sibling minus separate is zero at every
checkpoint. At both gaps, a local victim adds 18 CPU clocks
over a remote victim with a cold follower. The difference first
appears in the near-to-follower interval at +9 Count. With a
warm follower the victim contrast is zero in that interval.
The warm gap-3 instruction witness takes 27 Count after the
local replacement and 18 Count after the remote replacement.
The cold follower brings both instruction witnesses to 17–18
Count. These checks locate the visible cost and row history
within the scope and leave the individual memory grants unresolved.

The 432-visit DSC1 Default row passed in 143.700 ms from warm
USB dispatch. Selectors 1, 2 and 3 passed 864, 512 and 512
visits. Host validation ran 369 tests with 36 optional skips.
The scoped ROM SHA-256 is
`9df359ad03abf5eb4607882a69e6b1721bc02e0a38eeda832576bc4603ad42b6`.
The addressed request SHA-256 is
`26bb5237b69e3d5d2bf643120dc2d60061156d3394b7ac53d7c0d09801a54ae8`.
The ROMs, raw packets, and matched per-phase checkpoints are in
`Accu64Validation/runs/dirty-sequential-refill-device-phase-47108f02/`.

## BFT1 branch fallthrough tag

[BFT1 (#2459)](../cpu.md#i-cache-tag-after-a-branch-or-jump) completed
1,728 visits on each of two direct SC64 cold boots with neutral controllers
and an Expansion Pak. All 1,728 cross-boot pairs had intersecting
edge-relative openings at the same Count phase. All tags, branch cycles
and alias-call intervals agreed across those pairs.

With the alias initially hot, each boot retained it in all 432 visits
that used neither the next-line delay slot nor a next-line destination.
Each displaced it in all 432 visits that needed the follower. The
taken BEQ at +20 and the backward BEQ `$zero,$zero` at +24 with a NOP
slot both take eight CPU cycles from the caller's opening stamp to the
return stamp. The subsequent hot-alias call takes 2–3 Count. A required
follower fill adds 50–51 CPU cycles against the phase-matched warm
follower. The later call to the displaced alias takes 27–28 Count.
The backward BEQ is a single redirect with a warm JR exit and PI idle.

Both native stacks under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
agree with all physical tags and functional guards. Their in-ROM timing
verdicts differ. The signed differences below compare each engine with
both hardware boots. The archive preserves the raw tags and RI samples
alongside the intervals.

| Alias-prepared arm | Ares branch CPU cycles | Mupen branch CPU cycles | Ares witness Count | Mupen witness Count |
| --- | ---: | ---: | ---: | ---: |
| Taken BEQ +20, NOP | 0 | +44 | 0 | +24 |
| Backward BEQ +24, NOP | 0 | +44 | 0 | +24 |
| Required +28 slot, all paths | −8…−7 | −7…−6 | −4…−3 | −2…0 |

The +44/+24 Mupen difference also occurs for taken BNE, J, and JAL at
+20 and +24 in both slot treatments. The indexed tag at those cuts still
reads as the prepared alias. The measured delay and the architectural
tag are separate observations.

The full mailbox ROM SHA-256 is
`5a9d6b16e978e8dd9a81ba7382afbe5569f3c763ddb0f816c7b42a83a95a9ea6`.
The two physical packet hashes are
`5eb34b468abdb558907a6eeb2e33d0f41b19829f9fff4a14b5e60153cde7ef50` and
`c1a844a950a039bc0c056086a2e5dbca88d5fd009c7d030c9b5de7312f1ca6dc`.
The compact profile passed 432 visits at 125.903 ms from USB dispatch
to test end. The archive records the addressed request
`5b2519c5c92712fe3c5c5c12b3b2e01fcd4d7196f6b270374940fc84946e3d42`,
both raw captures, the exact ROM and ELF, and the native component pins
in `Accu64Validation/runs/5a9d6b16e978e8dd9a81ba7382afbe5569f3c763ddb0f816c7b42a83a95a9ea6/`.

The combined release ROM SHA-256 is
`080d2ed82ea6fa37568902716b635559bb26e272e6e5322b37595b045ec83a6f`.
Cold Default and warm ALL each report 1,434 rows, 257 expected skips
and zero failures. Every existing verdict agrees with the last clean
main run. A reordered `2452 1587 2459 2449` replay passes all four
tests. The host suite runs 180 checks with ten optional skips.

## DLR1 independent load trains across dirty replacements

[DLR1 (#2461)](../cpu.md#independent-load-trains-across-dirty-replacements)
passed 792 visits on each of two independent NTSC direct SC64 cold boots.
All 792 cross-boot visits had intersecting RI-edge-relative openings and
the same Count half and phase. Body, trailing LD and ordered intervals
agreed in all 792 pairs. The compact Default profile passed 96 visits in
79.372 ms from USB dispatch to test end.

Both LW and LD measured the same quiet body bands in CP0 Count.

| Replacement count | Resident | Near clean | Near dirty | Alternate clean | Alternate dirty |
| --- | ---: | ---: | ---: | ---: | ---: |
| First use | 2 | 22–23 | 22–23 | 18–19 | 18–19 |
| 2 | 3–4 | 43–44 | 58–59 | 39–40 | 45–46 |
| 6 | 7–8 | 121–122 | 199–200 | 117–118 | 150–151 |
| 12 | 13–14 | 238–239 | 411–412 | 234–235 | 308–309 |

At the near placement a single dirty victim added 0 Count before the
first close and +16…+17 in the phase-matched trailing load. The 2-, 6-
and 12-replacement trains added +15, +78…+79 and +172…+173 Count
respectively before the close, with +15…+17 on the trailing load. The
near dirty body increments from 2 to 6 and 6 to 12 were +141 and
+211…+212 Count. The alternate increments were +105 and +157…+158.
These contrasts distinguish the placement effect on the recurring
cost from the first-use and post-body costs.

With near dirty victims and the bank transition approaching the end of
a 12-replacement train, the earlier programmed opening gives
411–412 Count in the body and 66–72 in the independent trailer.
The middle opening gives 411–452 and 33–63. The later opening gives
440–441 and 33–34. Total time through the trailer is 473–485 Count
across those three openings, versus 444–446 well clear of refresh. The
extra time can fall on either side of the body close. The independent
RI brackets identify an edge near the end of the train without assigning
it to an individual writeback.

On the same ROM under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`,
Ares matches all 792 opening apertures on both boots and fails the
in-ROM timing grade. For the near 12-line LD it is +13 Count resident,
+63…+65 clean and +4…+5 dirty in the body. The corresponding alternate
dirty error is +107…+108. Both native stacks retain all tag and data
checks. Mupen produces all 792 visits under the fallback after its
RI bank bit stays static. Its near 12-line LD body is 26 resident,
308 clean and 416–417 dirty Count. Those Mupen intervals are unpaired
with respect to refresh.

The scoped ROM SHA-256 is
`4e71fb1f0d34bbefb21f08f0e77e5ab714f8f8019b505c2616b43f7bc94ca47f`.
Physical raw packet SHA-256 values are
`054b296e4e12e0199a74c2fa71e20a1dcdfd7ebb1fba59be5b2408c01c80ef75` and
`e0b806bda10f6e3f40cd847cbadc9f9ea23c5e2bb5108ce31a1f0afab4564034`.
The exact ROM, ELF, signed comparisons, raw packets and component
receipts are in
`Accu64Validation/runs/4e71fb1f0d34bbefb21f08f0e77e5ab714f8f8019b505c2616b43f7bc94ca47f/`.

The 8 MiB release ROM
`5de80f95e97ba8702af5a525e126605894d2ea177b46b9ee6ddc20bae550b2b0`
passed 1,436 rows in both cold Default and warm ALL with 257 expected
skips per batch and no changes in existing verdicts. Host validation ran
181 checks with ten optional skips.
The reordered replay `2457 2461 2437 2456` passed all four timing
verdicts.

### DLR1 quiet train checkpoints

On both archived full boots, complementary Count halves identify
one CPU clock at each of the body, trailing-load and ordered
checkpoints in all 144 quiet combinations of load width, placement,
cache state, prefix length and CPU/RCP residue. The independent DPC
opening reproduced the same 144 predictions on a new sweep.

The near 12-line dirty train takes 823, 822 and 822 clocks through
the body, then 66, 66 and 67 through the trailing LD. Its final
ordered checkpoint adds four clocks. The ROM projects each expected
checkpoint onto the visit's independently measured Count half
without adding instructions inside the load train. Default visits
all six phases across the two orders. The deliberately late opening
keeps the refresh-relative timing envelopes above.

ROMs, console packets, and host comparison are under
`Accu64Validation/runs/quiet-load-checkpoints-dc99fc3f0a90/`.
Two independent direct NTSC Expansion Pak boots of ROM
`dc99fc3f0a90e5dadd2e34198bd31c5c49ab6cdd358ad4c553e05d7d7b6cad8a`
passed both #2461 profiles and the 192-visit #797:4 scope in
different orders. The #2461 Default dispatch took 76–94 ms.

## DLR1 context width with horizontal blanking

#2461 parameter 2 compares both widths and both VI modes at the same
RI-relative opening and DPC-relative CPU phase. The matched captures
gave zero Count difference for LW versus LD, SW versus SD, and stopped
versus RGBA16 with H_START zero, at the body, trailing LD, and ordered
checkpoints. The guest grades each measured Count half against the
phase-specific CPU clock prediction. [Fixture and decoder](../cpu.md#context-width-with-horizontal-blanking)

The first load and its dependent use cost 37–38 CPU clocks with
the target row primed and 44–45 with the other row primed. The
first store cut cost 40–41 and 47–48 clocks, respectively. The two
load widths took 155–157 clocks through four clean same-row fills
and 467–469 through twelve. Adding eight lines cost 312 clocks at
every phase and with either primer. The four-line store bodies
took 166–168 clocks in the primed row and 173–175 with the other
row primed. The final ordered checkpoint added four CPU clocks.

Both VI modes began from a witnessed line-192 transition. The
VI status write followed the first rising RI observation and the
sampler retained the next two rising brackets. The stopped arm's
closing VI_CURRENT was zero and the enabled arm's counter had
advanced inside the vertical window. Earlier rising-read intervals
varied. The grade uses the final witnessed rising bracket and the
overlapping opening-age intervals within each width and video cohort.

Two independent original-console cold boots and a warm replay
of parameter 2 passed 720 visits each. The warm Default and
parameter-1 holdouts passed 144 and 792 visits in 77 and 240 ms
from USB command to test end. Parameter 1 includes the existing
near-refresh launches. The direct NTSC
SummerCart64 boots used an Expansion Pak and the same controller
seed. The scored base ROM SHA-256 was
`5168a96b76c58ca133629b907964aab59b023071ac8ed6832dadec6117f58d50`.
The raw packets, fixture scouts and reproduction commands are
under `Accu64Validation/runs/blank-vi-context-width-5168a96b76c5/`.

## DSA1 cached context-save store allocation

The [#4143 fixture](../cpu.md#cached-store-allocation-across-a-context-save-train)
passed all 684 visits in each of two independent NTSC direct
SummerCart64 boots. All reciprocal samples agree in the three
timing checkpoints and intersect in RI opening age. Complementary
Count halves resolve 342 exact three-checkpoint combinations.
The 72-visit compact Default also passed on a cold boot. Warm
compact dispatches took 84.440 and 69.834 ms on either side of
passing #2461 Default, full and blank-video holdouts. Both
compact packets match the cold sample. The scoped ROM displays
`cb7620a` and has SHA-256
`62cf236d6963fec837a89c8432901ff09cc55e95e852e3382ca58ea48c86bd0d`.
ROM, boot packets, scorer replay and signed phase-matched differences
are in `Accu64Validation/runs/cached-sd-context-save-allocate-62cf236d6963-scoped/`.

| Paired store prefix | Resident | Clean, both placements | Near dirty | Alternate dirty |
| --- | ---: | ---: | ---: | ---: |
| 1 line | 4 | 41–42 | 41–42 | 41–42 |
| 2 lines | 8 | 82–84 | 111–112 | 93–94 |
| 4 lines | 16 | 166–168 | 252–253 | 198–199 |
| 6 lines | 24 | 250–252 | 393–394 | 303–304 |

The entries are CPU clocks from opening through the prefix close.
SW and both SD half orders agree at every matched checkpoint.
For one paired line, a dirty victim leaves the prefix close equal
to its clean control in every phase. The separate cold LD adds
28–30 more clocks in the near dirty arm or 10–12 in the alternate
dirty arm, measured against that same clean arm. After six paired
lines, the near dirty body already costs 142–144 clocks more than
clean. A single SD plus NOP also allocates. Its same-address LD
continuation reaches the next checkpoint two clocks after the body
close for all tested starting states and placements.

The extra SW in the gapped high-first six-line train costs 69–71
clocks at the near dirty body close and 51–53 at the alternate dirty
close. The corresponding resident difference is one clock. The
placement contrast uses the same target page and store PCs. The
scope observes when cost appears before subsequent CPU operations.
Private victim transfer timing and the SD cost in the original game
remain open.

Replaying the production scorer rejects omitted allocation at
456 full and 66 compact visits, clean timing substituted for dirty
at 216 full and 48 compact visits, and a prematurely serialized
first dirty victim at 48 full and 12 compact visits. Replacing the
first independent LD with stored-value timing fails 36 full and
six compact visits. Omitting the leading store fails 34 full and
six compact visits. Two resident half-phase projections share a
rounded Count result with their NOP shams. The complementary
halves resolve the one-clock difference.

## CST1 Index Store Tag by issuer

[CST1](../cpu.md#index-store-tag-timing-by-issuer) passed all 72 visits
on both direct NTSC SummerCart64 Expansion Pak boots. The compact Default
run took 66.400 ms from USB dispatch to the test-end marker. The warm
sequence passed #2502, all 48 #1524 visits, then #2502 again.

| Issuer | Cache | 1 trip | 32 trips | 128 trips | 128-trip invalidate minus ALU |
| --- | --- | ---: | ---: | ---: | ---: |
| SP DMEM | I | +3 | +96…+98 | +384…+386 | +192…+195 |
| SP DMEM | D | +1…+2 | +48…+51 | +191…+193 | +190…+192 |
| Cached RDRAM | I | +3 | +95…+96 | +383…+385 | +319…+321 |
| Cached RDRAM | D | +2…+3 | +80…+81 | +319…+321 | +255…+257 |

The trip columns are Store Tag minus the same-PC ALU arm, in CP0 Count.
The scored cached cadence adds six CPU clocks per I Store Tag and five per
D Store Tag. The separate cached invalidation controls add five and four.
The DMEM comparisons resolve costs near three and one-and-a-half Count
per trip for I and D. The raw DMEM spans show variation beyond Count
rounding, so their graded checks cover tag state, cursor and execution
and their timing remains diagnostic.

The pinned ares and Mupen interpreters retain every tag and execution
witness and miss the 12 cached Store Tag timing checks on the exact
scored ROM. Both pass the cached ALU and invalidation intervals.
Their paired Store Tag differences remain within one Count of zero.

The addressed request SHA-256 is
`4de673bac25542c7a49c7d0898bef8447e9e472de0e3d65652dcd3cdea2e52bc`.
The ROM, both cold captures, compact and reordered controls, exact native
receipts and signed comparisons are in
`Accu64Validation/runs/c19ef8a4520517be8db36f557ff9510f5fd53c8ef4085157bd1a384b7dd50d6a/`.

### Four-operation CST1 trains with PI active

Selectors 1 and 2 each passed 96 visits on independent direct NTSC
SummerCart64 Expansion Pak boots. Both tested every cached launch phase
in reciprocal order. All 96 paired visits repeated the launch phase, and
86 repeated the measured cached return phase. The return phase was either
2 or 5 relative to the DPC reference. The DMEM opening tap retains the
two possible adjacent CPU phases in each visit. On both boots, PI was
busy at the first post-return read for every active arm. All payload,
boundary, tag and cursor checks passed. PI domain 1 was `40/12/07/03`,
matching the BCD1 loader settings. [Fixture](../cpu.md#four-operation-trains-during-pi-reads)

| Cache | Tags | Idle store minus sham | PI-active store minus sham | Active minus idle excess |
| --- | ---: | ---: | ---: | ---: |
| D | 32 | +72 | +72 | 0 |
| I | 32 | +96 | +96 | 0 |
| D | 128 | +288 | +286…+290 | −2…+2 |
| I | 128 | +382…+386 | +382…+384 | −3…+1 |

The table gives signed differences of raw DMEM stamps in CP0 Count.
The 32-tag shams measured 870 Count on both boots. The cached return
resolves the complete D-call excess exactly to +144 CPU clocks at 32
tags and +576 clocks at 128 tags with PI idle. The 32-tag active excess
also measured +144 clocks. With PI active, the 128-tag D-call excess was
+573, +576 or +579 clocks. The 128-minus-32 growth in the D interaction
was −3, 0 or +3 CPU clocks. The cached setup window measured seven clocks
in every arm, and the later launch-to-first-DMEM-tap interval increased
by 11–17 CPU clocks with PI active for both lengths. The decoder reports
the individual signed intervals and Count-half uncertainty before
combining them.

The D train's idle growth gives 18 CPU clocks per four-tag group.
Extending three extra CPU clocks per tag from the older single-operation
DMEM result gives 12 clocks per group. That six-clock difference would
accumulate to 384 Count over 512 tags. This is close to the 384–393 Count
D discrepancy in the reported BCD1 v9 replay pins. The CST1 measurements
isolate a train-length effect under this instruction layout, with little
change in the matched contrast during PI service. The extrapolation
leaves the full loader layout and refresh phase unmatched.
[BCD1 cache-clear captures](boot.md#cache-work-during-the-loader-pi-transfers)

Selector 0 passed all 72 original CST1 visits. The compact Default dispatch
passed in 69.768 ms. The addressed request SHA-256 is
`bf7ad1d9d6d430ada1d3613ca08cc43efbee3f41a0ba4f596dc5b61dd88bcd13`.
The scoped ROMs, reciprocal and Default captures, signed measurements
and BCD1 comparison are in
`Accu64Validation/runs/sp-cache-index-train-pi-bf7ad1d9d6d4-scoped/`.

## IRP1 sequential I-cache index restart and page history

[IRP1](../cpu.md#sequential-restart-after-index-invalidate-i) separates
a single Index Invalidate I from the steady #1524 loop. The independent
follower line stayed valid. On both calibration boots the executing line
was valid after a self invalidate at offsets 12 and 20, and invalid
after offsets 24 and 28. The transition lies between two and one words
remaining in the line. The last two offsets finish through the hot
follower at the disjoint CACHE cost.

| CACHE slot | Same-page self, CPU clocks | Other-page self, CPU clocks | Self TagLo on return |
| ---: | ---: | ---: | --- |
| 12 | 63–64 | 71 | Valid |
| 20 | 63 | 70–71 | Valid |
| 24 | 20 | 20 | Invalid |
| 28 | 20 | 20 | Invalid |

The ALU sham takes 15 clocks and the disjoint Index Invalidate takes 20.
After subtracting the disjoint control, the same-page early restart
adds 43–44 clocks and the other-page restart adds 50–51. The same-to-other
page contrast is 7–8 clocks on matched helper openings. Both stopped
controls retain the closed-H results. The data resolves the refill
decision at these instruction positions and leaves internal fetch and
retirement overlap unobserved.

With the ERET mirror, the cached alias preserves the direct early
restart bands. The uncached alias puts both final data primes in the
71-clock early restart band. Its separately timed redirect takes
22–23 Count after the helper-page prime and 19 after the ERET-page
prime, versus 2–3 Count from the cached alias. The ERET address is
independent of the helper and lies in the other prime's 2 KiB page.
These discriminator results track the row selected by the final
uncached opcode fetch on this physical address pair.

The two final direct-SC64 packets each pass all 576 visits.
The helper intervals agree in all 573 cross-boot comparisons with
intersecting RI ages and matching measured CPU opening phase.
The original #1524 holdout passes all 48 arms. The matched disjoint
and self loops retain 2,300 and 2,322 Count. The 192-visit Default
scope also passes, and its USB preflight takes 174.1 ms including
overlay dispatch, setup, cleanup and grading.

The exact handoff builds each complete 576 visits. Ares
`fd12088368f0623d67631193a854f3b8eb9c21eb` gets the tag cutoff
in every arm. At byte offset 24 it leaves the line invalid and
takes 16 CPU clocks versus 20 on the console. Its early direct refill
runs at 59–60 clocks with the helper-page prime and 66–67 with the
other prime. The uncached ERET shifts both to 67 clocks.
Mupen `485e7093ebd6c272480a566aa419bbdc5b2f74d5` refills at byte
offset 24 in all 24 self visits, costing 59–67 clocks and leaving
the line valid where hardware leaves it invalid. Its uncached ERET
keeps the early restart dependent on the previous data prime,
at 59–60 versus 67 clocks. On both engines the stopped early
restart is 64 clocks with either prime. The physical stopped
control retains the distinction.

The scoped ROM SHA-256 is
`56abc9019a06095d5a062f58fbdb36cd68dd9ff0176ec970e50cd7af78bb9154`.
The two hardware packets are
`63aff97c7f4d0592a51fb4cce24d269a81bebede7149c4eb10da42e9690b97b9`
and `f7c3b982722e06899f4a734cff179a83fba7061dcc7f246344ced096a6075ab4`.
The archived request revision is
`eb08ad9bb51d8c1015ae9aeee16ff1f3c4ba9ce87286a17d30ba0b9345317fa0`.
The ROM, both raw console and native packets, exact component
manifests and signed comparisons are in `Accu64Validation/runs/`
under the scoped ROM hash.

Unselected ROM
`8f66f5c48d46515d8dcd147e77660c02f3bd5df9469f6a86f4b03dc63399a24c`
passes 1,450 rows in both cold Default and warm ALL, with 258
expected skips in each. #2473 is the only change in verdicts
from the qualified main ROM. The reordered `2452 2473 2420 2459`
replay passes all four timing checks. Host validation runs 181 tests
with ten optional skips.

## CSL1 posted code stores and instruction visibility

Two original NTSC cold boots passed all 756 visits of
`RUN 2498 00000001`. The executed value, backing word, return
guard, opening phase and CPU-clock interval agree in all
corresponding visits. The 252-visit Default passed cold and its
warm menu dispatch took 107.807 ms. The full warm dispatch passed
its checks in 221.363 ms, above the 200 ms Default budget.
[Fixture and decoder](../instruction-semantics.md#posted-store-instruction-latch)

Both invalidation aliases give the same boundary in the executing
line. The first instruction after CACHE executes the old word.
The second and third execute the new word, including when the
third is the last word in the line. This holds with either SW
spacing and with the two locations of CACHE. In all primary
arms the uncached backing read returns the replacement word.
The disjoint-index operation clears the sentinel's tag and keeps
executing the old word at the modified address.

| CACHE operand | Clocks, adjacent SW | Clocks, one NOP after SW | Executed distances 1 / 2 / 3 |
| --- | ---: | ---: | --- |
| KSEG0, same index | 69–70 | 68–69 | Old / new / new |
| KSEG1, same index | 69–70 | 68–69 | Old / new / new |
| Disjoint index | 21 | 21 | Old / old / old |
| No CACHE | 16 | 16 | Old / old / old |

At matched CPU phases the same-index aliases have equal timing
in every comparison. The code store and the store to the nearby
sham word also have equal timing in every matched visit, including
the cases with different executed instructions. The roughly
fifty-clock penalty is associated with revisiting the invalidated
executing line. A CACHE operation alone, against an index the
code will not use, adds five clocks. These observations measure
the CPU's restart path and leave the exact store-buffer drain
timestamp unresolved.

For the indirect branch group, both store positions before JR
execute the new word with cold targets. Every warm target arm
executes the old word. With the SW in JR's delay slot, the
execution of the cold target depends on the entry point.

| Cold target entry relative to patch | SW before JR | SW in delay slot | Delay-slot clocks |
| --- | --- | --- | ---: |
| At patch | New | Old | 65–66 |
| One word before, preceding line | New | Old | 109–111 |
| One word before, same line | New | Old | 65–66 |
| Four words before, trampoline | New | New | 120–121 |
| One full line before | New | New | 120–121 |

The old word at the immediately following slot after CACHE, and
at the nearby cold JR targets, executes even though the later
uncached witness reads the replacement. The outcomes locate
instruction visibility relative to these fixed placements.
The measurements do not identify the internal stage that held
each instruction.

The archived ares candidate `d4db770d` and rebuilt Mupen64Plus
`5cfdaea6` both agree with all 756 backing witnesses. Ares also
agrees with the indexed execution boundary through both aliases.
Its same-index restart takes two or three more clocks, and it
executes the new word in the three cold delay-slot entries that
are old on hardware. Mupen takes 16 clocks through KSEG1, the
same as its no-CACHE control, and executes the old word at
distances two and three. It also reads the old direct target
after both pre-JR stores, and the new word at the preceding-line
one-word entry with the store in the JR slot. These are 18 ares
and 78 Mupen execution mismatches in the full six-phase scope.

The unchanged #2340, #2341 and #2342 cold holdouts passed all 1,050,
3,130 and 4,170 semantic checks respectively. The historical console report also passed these rows. The
historical emulator IS-Viewer traces record the #2341 and #2342
mismatches.

The archive is indexed by release ROM SHA-256
`6fac4fae73e8d472c161770425cf6c0b8b1d68f01e3b4b69cccf28ecef2f85e4`.
The full scoped ROM SHA-256 is
`a3d8ab840a30bca1097429038ddea406ef27a1341c186ddfc403e5f2c82d188c`.

| Packet | SHA-256 |
| --- | --- |
| Original full A | `ba806b63f633feb5d29cbc92dbfaf3c9961a307738b457a7cf5c81600a20df03` |
| Original full B | `859bb1622d54d184728d79da966ccaf5ee9f860650bf6281b9b52bcf4cbc5d68` |
| Original compact cold | `0c9b4d557e579c49607b7066bfa81481fe7e20468c53e6e2a6d6db3f8e8cd3c0` |
| ares | `6948fe3113ca99c57e543efbaa6cb6791d3ae7d66c510cc38c667247bfb4d358` |
| Mupen64Plus | `b29743da975df201750a67e487c9a943b3b13863493ad601df40bfcb133b6d5d` |

### CSL1 JR entry boundary and store-gap sweep

`RUN 2498 00000002` adds the two- and three-word leads to the
cold and warm JR matrix. With cold targets and SW in the delay slot,
entry one word before the patch still executes the old word. Entries
two, three and four words before the patch execute the new word. The
new two- and three-word cases both take 120–121 CPU clocks. Both
pre-JR store placements execute the new word with cold targets. Warm
targets execute the old word for all three store placements.

The sweep warms the full straight-line path and fixes the CACHE
instruction at `0x801a0110`. SW moves earlier without changing the
patch address or closing stamp. The matching control replaces SW with
a NOP. Both CACHE aliases and both patch positions give these bounds
in CPU clocks. Patch and sham timings agree at each witnessed phase.

| NOPs between SW and CACHE | Clocks | Excess over no store |
| ---: | ---: | ---: |
| 0 | 117–118 | 4–6 |
| 1 | 116–117 | 4–5 |
| 4 | 113–114 | 1–2 |
| 8 | 112–113 | 0 |
| 16 | 112–113 | 0 |
| 32 | 112–113 | 0 |

Same-index CACHE alone takes 112–113 clocks. The disjoint-index and
no-CACHE controls take 69 and 64 clocks respectively at every gap,
including the no-store arm. The patch store still executes the old
word at CACHE+1 and the new word at CACHE+2 through either same-index
alias. The measured excess isolates the part of the restart interval
that depends on the preceding store. The fixture observes execution,
backing and total restart timing. The exact store-buffer drain clock
remains unresolved.

The pinned ares `0b1fa134` and Mupen64Plus `81a80378` agree with
the execution, backing, cache tags and return guards in the 876-visit
scope. Their cold delay-slot visits at the two new JR entries take
126–127 and 138–139 clocks respectively. Ares takes 120–121 clocks
at gap 0 and has a 108–114-clock no-store band across its aliases.
Mupen64Plus gives a 113-clock no-store baseline. Its gap-0 patch
and sham visits take 129–130 and 122–123 clocks, respectively.
At gap 8 its patch visits still take 8–9 extra clocks. Both engines
match the disjoint-index and no-CACHE timings.

Two independently powered original-console boots passed all 876
visits and agreed on every corresponding CPU-clock interval and
functional witness. The original 756-visit parameter-1 matrix also
passed and matched the earlier six-phase receipt. The compact
356-visit Default passed cold and took 127.185 ms in the warm menu
preflight, within its 200 ms budget. The compact and full captures
matched at corresponding bus phases. Their opening phase labels are
relative to each boot's Count origin.

The archive is indexed by release ROM SHA-256
`7d0a073c3be87144ad195d902f90732a3e58923ca4888f80896b1e91874f01e9`.
The `2498 2` scoped ROM SHA-256 is
`cf2cde7a36680654059d5590d541c7e296c622663be9c9e985eefe13cf268ca6`.
The original-console scoped packets are
`b090c0a7ae09b68cb41d84a33fc1b60b484de3336e66f35a0742a2227423d446`
and `3e03ba2faca1d69dd0533a6193ac3f8621a34a6c6749cfe5d6a35295928b4dd3`.

### CSL1 instruction-pair parity and load-use history

`RUN 2498 00000003` and `RUN 2498 00000004` passed 816 visits
each on separate direct SummerCart64 cold boots. The orders are
reciprocal. All 816 cross-boot pairs had overlapping rising RI
edge-to-opening age brackets, the same selected CPU phase, and
identical recovered CPU clocks and executed values. The uncached
page prime was physical `0x1a01c0`, on the same 2 KiB page as CACHE
at `0x801a0108`, `0x801a010c`, `0x801a0110` and `0x801a0114`.
VI was stopped after a field with an empty vertical window.

Both same-index aliases execute the old first successor and the
new second successor at every placement, with either SW spacing.
This includes the same patch word visited at opposite CACHE
alignment. The tag, uncached instruction word, sham destination
and return guard pass in every arm. Disjoint and no-CACHE visits
keep executing the old instruction.

| Fixture | Closing stamp after opening, CPU clocks |
| --- | ---: |
| Same index, eight slots after SW | 112–113 |
| Same index, adjacent SW | 117–118 |
| Disjoint index, either gap | 69 |
| No CACHE, either gap | 64 |
| Eight slots, hot LW and independent OR | 112–113 |
| Eight slots, hot LW and dependent OR | 113–114 |

In the phase-matched pairs the two aliases and the two store
destinations have equal clocks. Adjacent SW adds 4 or 6 clocks
relative to the eight-slot same-index visit and zero in the other
two index modes. Moving CACHE at the same patch word gives −1 to
+1 clock for the same index. The load-use control adds 0, 1 or
2 clocks to the total and leaves the executed word unchanged at
both alignments. The observed cutoff is consistent with one
architecturally visible sequential successor surviving invalidation.
The elapsed counts include the refill and bus phase, so the
load-use contrast is a closing-stamp measurement.

The selected ares and Mupen64Plus builds match all execution and
functional witnesses. Ares takes 123–124 clocks at the adjacent
gap. Mupen64Plus takes 129–130 clocks for the adjacent patch and
122–123 for its sham. Both report a zero load-use timing contrast
at every matched phase. The archive pins the executables, ROM
and raw packets independently.

The existing parameter 2 holdout passed all 876 visits with its
original bounds and functional witnesses. Its CPU-clock values
match the archived capture with the archived phase labels one
clock ahead of the current labels. At equal nominal labels the
differences are −1 to +2 clocks. The 372-visit #2498 Default
passed cold. Its 16 fetched-pair visits agree with the full scope
on execution and overlap the RI brackets, with clocks within one.
The warm #2498 Default dispatch passed in 123.722 ms over USB
against the 200 ms budget.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `6245c06144e90ced969674fb31e2521d377f236528533eeac2e3c21536d4661d` | `39f461262a0af7c0d9d2cb90df248d615785a9e9e58f1446de9f683b803064ce` |
| Reverse | `5003ece753632b9d5a74e5343fc0debe92ce3cdf4c7139618f7a3d4ab091d512` | `86479eeb5ac255f6c2e2c134cd4db29de7f488ba125d259848f196638576dd54` |
| Original parameter 2 | `b38b59f329674241e8e6a06f0d5f16bf57bf3b0d931e927484745202611097e4` | `ab9038ab41ffdcc71a8d217c6c2580aea67f30e2683e114eebb43221c82dee6a` |
| Default | `7080df8f76caabc656888a0d540f5b180e68e2cb34d69af1ec71d693dd40bd44` | `a09aad4b69cccc3058c0f7d877a46e9cd859ee3c700a454595595124653bed50` |

The addressed request SHA-256 is
`50c8b070e6274e52330c8161e50830b1d51674c52252e3f9f4e2a9d3beffe1b6`.
Evidence is indexed at
`Accu64Validation/runs/a3998e639d09dad4a6ca7806bd9314284ac15bbab106695e71a91925dbea0b26/`.

## PPH1 precursor stores and posted refill

[PPH1 (#2530)](../cpu.md#precursor-stores-before-a-posted-cold-refill)
holds the PDF1 instruction and stack addresses fixed and changes
the four-word cached precursor and the independent sink primer.
The measured prefix to the launch stamp takes 11 clocks with
the hot precursor and 55–56 clocks with the dirty replacement.
The settled prefix adds precisely 128 warm ALU slots. The scope
gates the prefix at six phases and pairs the actual jump openings
by alternate Count halves and overlapping refresh BANK brackets.

Two direct NTSC SummerCart64 cold boots pass 384 visits each, with
opposite starting orders. Launch openings are +422…+458 and
+1,062…+1,098 Count from the two BANK brackets. Every final
triplet closes by +1,237 Count. The 192-visit Default row passes
in 71.404 ms from USB dispatch to test end. The parent PDF1
profile 1 passes 576 visits. Host validation ran 198 tests with
ten optional skips.

| Physical contrast | CPU clocks |
| --- | ---: |
| Immediate dirty precursor minus hot, zero posts | +9…+10 |
| Immediate replacement interaction with two posts | +6…+8 |
| Settled dirty precursor minus hot, zero posts | +3 |
| Settled replacement interaction with two posts | 0 |
| Conflicting minus open sink page, zero posts | 0 |
| Conflicting minus open sink page, with two posts | +7…+8 |

At matched dirty openings, the settle delay reduces the
zero-post interval by six clocks and the posted interval by
13–14. The sink contrast persists after settling. The additional
delay at the redirect is already visible in the delay-slot
stamp. The destination stamp follows it by one Count in every
hardware visit. These measurements distinguish precursor
overlap from sink-row service and leave the individual bus
grant timestamps unresolved.

The pinned Ares `b470ab74` and Mupen64Plus `f7dacae6` builds
have correct data and tag witnesses across 384 visits each.
Both miss the physical timing verdict. For the immediate
dirty precursor with two posts, hardware measures 268 clocks
with the open sink page and 275–276 with the conflicting page.
Mupen takes 260–262 and Ares 242–245 at either placement.
Ares also misses some of the required phase-matched BANK
quartets.

The addressed request SHA-256 is
`d09a8cda6e985136423c06f70a79d50ef375e2b7840eddf1ad6add547371d46e`.
The forward and reverse ROM SHA-256 values are
`b673008a4a33da7dde5272b42c37bd8746ec73a837f6f0de31f17b666b86c794`
and `d41274909ff3d952d37ee2643d13b2f15f4deb309813cf4dd8420893d6d19fc7`.
The physical raw packets are
`4ef57238835e1c3fedf832528afda65129d495d6639cee7139916079b6303089`
and `af9fc30f3ebacc62ca930b054f77ac90d6487a0f06c108db48eea3b5490c4420`.
The raw packets, precise signed comparisons, original and
new fixtures, and native identities are retained in
`Accu64Validation/runs/b673008a4a33da7dde5272b42c37bd8746ec73a837f6f0de31f17b666b86c794/`.

### PPH1 precursor spacing

Two cold NTSC SummerCart64 boots with an Expansion Pak passed
all 1,008 visits each in opposite orders. Each boot produced
840 matched quartets across two BANK ages, both precursor
states and all six requested launch phases. Each spacing,
age and order includes both realized Count halves for all
three posting contrasts. VI was stopped after an empty field.
Across both boots the two BANK-relative launch brackets span
+422…+459 and +1,062…+1,099 Count. The redirect slot to the
final CPU stamp took one Count in every arm.

The 696-visit Default path retains the 192 original controls
and all seven spacings at the earlier BANK age with both
orders. Its USB preflight took 181.353 ms from dispatch to test
end. Warm USB retained both the parent #2519 profile 1 and
#2530 profile 1. The #2530 Default dispatches before and after
those controls took 165.837 and 174.630 ms.

The extra posting cost below is the change in each posting
contrast between the hot and dirty precursors, using
matching realized launch phase and overlapping BANK windows.
The hot arms took 225–226, 234–235 and 251–252 CPU clocks
with zero, one and two posts throughout the sweep.

| Extra warm slots | Dirty, zero posts | Dirty, one post | Dirty, two posts | Extra cost for first post | Extra cost for second post | Extra cost for both |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 235 | 251–252 | 268 | +7 | −1…+1 | +6…+8 |
| 3 | 232 | 248–249 | 265 | +7 | −1…+1 | +6…+8 |
| 6 | 229 | 245–246 | 262 | +7 | −1…+1 | +6…+8 |
| 9 | 228–229 | 242–243 | 259 | +4…+5 | −1…+1 | +4…+5 |
| 12 | 228–229 | 239–240 | 256 | +1…+2 | −1…+1 | +1…+2 |
| 18 | 228–229 | 238 | 254–255 | 0 | 0 | 0 |
| 128 | 228–229 | 237–238 | 254 | 0 | 0 | 0 |

The zero-post replacement contrast reaches +3 clocks by nine
extra slots. The first-post interaction remains exposed at
twelve slots and reaches zero by eighteen. The observed
interval includes the following cold refills and leaves the
exact store admission and dirty writeback edges unresolved.

On the same scoped ROM, Ares `62f67bd8` and Mupen64Plus
`df8a78dd` with paraLLEl-RSP `d810b4fc` and Angrylion
`012d1c76` each completed all 1,008 functional visits.
Ares misses the required realized-phase matches and sees
0 clocks of first-post interaction from three slots onward
in its matched samples. Mupen retains the matches and fails
timing. Its first-post interaction at six slots is −6…−2
clocks against +7 on both console boots.
The Ares outgoing-row diagnostic narrows the zero-post
contrast to the physical +9, +6 and +3 clocks at 0, 3 and
6 slots in its matched samples. It still measures −3…0
clocks of first-post interaction and misses required
phase matches.

The forward scoped ROM SHA-256
`371b2cde186e3a915b8a0fd6510e2d8e0a7cfe5584a3ce1b6340af5e11e1fbe2`
names the TAS-Mini archive with both reciprocal ROMs and raw
console packets, matched signed comparisons and exact native
build identities.

### PPH1 after the posted word

Two cold SummerCart64 NTSC boots with an Expansion Pak ran the
792-visit #2530 successor scope in reciprocal orders. Both
passed all absolute and signed grades with zero guard flags.
Each produced 330 phase-matched posting quartets and 510
cold/resident crossover pairs. The first post, cold entry,
follower, final destination and closing stamps use the original
PPH1 PCs. All arms retain the dirty stack replacement and
open sink primer. The programmed NTSC vertical window stays
empty with VI stopped. The redirect delay slot and final
stamp differ by one Count in all visits.

#2543 covers 504 Default visits at post gaps 0, 8 and 32 with
all three precursor spacings. The standard USB preflight
took 134.857 ms from dispatch to test end. A warm replay of
#2519 profile 1, #2530 profile 3 and #2530 Default preceded
the second passing #2543 dispatch at 142.432 ms. Both
#2543 USB packets retain all 504 visits with no guard flags.

The matched extra posting cost of a dirty precursor, measured
against the hot precursor in CPU clocks, follows this profile
for the immediate precursor opening.

| Warm slots after the post window | Cold instructions | Resident instructions | Cold minus resident |
| ---: | ---: | ---: | ---: |
| 0 | +7 | +8…+10 | −3…−1 |
| 4 | +10…+11 | +11…+14 | −4…0 |
| 8 | +13…+14 | +13…+14 | −1…+1 |
| 16 | +7…+8 | +5…+6 | +2 |
| 32 | 0 | 0 | 0 |

With 12 precursor slots, both instruction conditions add
1–2 clocks through eight post slots and zero from sixteen.
The settled precursor adds zero at every gap. The independent
resident admission tap reads two Count from launch on every
visit, including zero posts. Its closing bands match the
resident arm without the tap. The extra delay is visible
after the tap even when all successor instructions are
resident. The cold stack allocation remains in that path, so
individual write-buffer drain and stack refill grants remain
unresolved.

On the forward ROM, the pinned Ares `62f67bd8` outgoing-row
diagnostic and Mupen64Plus `df8a78dd` with paraLLEl-RSP
`d810b4fc` and Angrylion `012d1c76` pass every payload and
tag check. At eight slots with the immediate precursor,
Ares measures +6 clocks cold and +3…+6 resident.
Mupen measures +1…+4 and +2…+4. Ares misses the required
matched-phase coverage. Mupen retains it and misses timing.
Both reproduce the two-Count admission observation.

The exact forward ROM SHA-256
`68f6328320b71947257369fad21d956fd4c648ddb69c31229fd53e838755a1ba`
names the TAS-Mini archive with both scoped ROMs, raw
console and native packets, and matched signed comparisons.

### PPH1 trailing stores and the first cold fetch

The #2852 short and long dwell scopes ran 864 and 720 visits
on separate neutral NTSC direct boots with an Expansion Pak.
Both scopes visit all six phases in both orders. Default ran
960 visits, including the complete original first-fetch matrix.
Profile 1 passed all 672 original visits on its own cold boot.
The precursor, launch, redirect and target measurements use
the original worker and scratch addresses.

With zero, one and three trailing cached SWs, the hot precursor
prefix is 9, 10 and 11 CPU clocks before dwell. A dirty replacement
adds 45 clocks, or 44 for opening phases 1 and 4. Define the
effective dwell as the programmed dwell plus the observed
0, 1 or 2 clocks contributed by the trailing store sequence.
The dirty first-fetch interval is the larger of the hot baseline
for the realized launch phase and the deadline below, in CPU
clocks from launch.

| Posts | Hot baseline at launch phase modulo three | Dirty deadline |
| ---: | --- | --- |
| 0 | 58 / 58 / 57 | 67 minus effective dwell, one clock earlier at opening phases 2 and 5 |
| 1 | 67 / 67 / 68 | 83 minus effective dwell |

The original 0-slot, three-store, dirty control reaches 65
clocks without a post and 81 clocks with one in launch bin 2.
Its one-post interval is 69 clocks at 12 slots. A cold fetch
at the same precursor opening and effective dwell agrees
across all matched store counts. The redirect delay-slot
and target stamps agree in the same comparisons. The residual
is present even with zero trailing stores.

The ROM checks the full prefix and first target in CPU clocks,
the redirect slot at Count resolution, and the phase-matched
hot and dirty contrast. The guarded DPC opening and the
independently observed BANK aperture admit those comparisons
in both Default and the scopes. Payload and tag checks
verify the actual store stream and untouched words. The
measurements support the deadline above without identifying
individual write-buffer or RDRAM grants.

The scored short and long scopes contain 432 and 144 matched
store-count comparisons. All 1,584 scope visits reproduce the
corresponding scout stamps. Warm USB Default passed before and
after #2530 profiles 3 and 5, #2543 Default, #2519 profiles 8
and 9, #4006 profiles 6 and 7, and the original #2852 profile 1.
Both Default dispatches took 201–224 ms from command to test end.
The short-scope ROM SHA-256
`54bf3b8ff6e2ed89347ddbb03746bb486921ffdf0906ae2fa0767cd3df0839eb`
identifies the TAS-Mini archive with the scoped ROMs and raw
packets.

## PDF1 posted pair before two refills

[PDF1 (#2519)](../cpu.md#posted-pair-across-two-instruction-refills-and-a-dirty-stack-allocation)
uses a fixed Count path under stopped NTSC VI with H_SYNC 2047 and
refresh enabled. The reciprocal cold and compact Default runs hold
the physical placements, instruction addresses and cache indices fixed.
Each direct SummerCart64 boot passes all 576 visits and supplies
528 paired comparisons with overlapping openings. The six Count
residues at the two BANK ages open +416…+453 and +1056…+1092
Count from the respective edge brackets. The final stamp triplet
closes at most +1220 Count from the edge.

The compact 96-visit Default row passes in 58.52 ms from USB
dispatch to test end. PWI1 #2466 and DSC1 #2452 both pass their
unchanged compact controls. Host checks ran 194 tests with ten
optional skips.

The signed interaction subtracts the treatment's warm increment
from its cold increment within the same BANK age, Count phase and
visit order. Values are CPU clocks for the enclosing interval.

| Interaction | Direct SC64 | Ares | Mupen |
| --- | ---: | ---: | ---: |
| Posted pair × two cold lines, D hit, warm destination | +22…+24 | +23…+26 | +25…+27 |
| Posted pair × cold entry, warm follower, D hit, warm destination | +22…+24 | +22…+25 | +25…+26 |
| Dirty replacement × cold destination, two cold lines, zero posted stores | +24 | +7…+16 | +20…+21 |
| Dirty replacement × cold destination, two cold lines, two posted stores | +24 | +12 | +20…+21 |

On hardware the first comparison is +11…+12 Count by the redirect-slot
stamp. The additional stall in the dirty replacement comparison is
also present by that stamp. The destination witness follows it by
one Count in every hardware visit. With a D hit and warm destination,
the optional cold follower adds 43 CPU clocks with either number of
posted stores. The timing establishes where the CPU observes each
increment. The individual store and instruction grants remain open.

Both native stacks complete all 576 functional visits on the exact
argument-1 ROM. Their timing grades fail. The archived manifest and
raw captures identify the exact binaries and hold the game diagnostic
outside the calibration.

The argument-1 ROM is
`c46176cc61b51882228ceca3aec3c856748f5ea474988c8931cd261446e8dba0`.
The argument-2 ROM is
`a01fb8c46054f5c1f4864fa4a512ed162b017c9ea32bb80ead0cc4330d4028aa`.
The physical packet SHA-256 values are
`b9dd0c5a5d9c098cbb7e78e17d238f7c3814758fb2d81930d9586aaabaf8d650`
and `582407c61dd118aa75bbd9efe3f3a53e91a0671a0d77ea6a53e91172198c32b7`.
The addressed request revision is
`5ed8e345b17b6a2f7e3b1fc5ccdd2f809eb053f9d8be9439489daa82e56bb968`.
The ROMs, raw packets, native component receipts, and signed comparisons
are in
`Accu64Validation/runs/c46176cc61b51882228ceca3aec3c856748f5ea474988c8931cd261446e8dba0/`.

## PDF1 warm-instruction posting gap

Both independent direct NTSC SummerCart64 cold boots pass 1,080
visits with six Count phases, two BANK ages and reciprocal order.
Each supplies 1,008 matched signed comparisons. The early openings
are +416…+453 Count from the measured BANK bracket and the late
ones are +1,056…+1,093. All final triplets close by +1,150 Count
from the respective bracket. The demand SW is at `0x801a041c`,
the fixed jump is at `0x801a63d8` and the two timed return taps
are at `0x801a0424` and `0x80220804`.

The 636-visit Default row passes in 144.994 ms from USB dispatch to
test end. It retains the original 96 visits and adds every gap at
the early BANK age. The original full profiles each pass all 576
visits. Host checks ran 194 tests with ten optional skips.

| Extra NOPs after the final post | One SW, clean or dirty miss | Two SWs, clean or dirty miss |
| ---: | ---: | ---: |
| 0 | +5…+6 | +21 |
| 4 | +1…+2 | +16…+18 |
| 8 | 0 | +12…+14 |
| 12 | 0 | +9 |
| 16 | 0 | +4…+6 |
| 24 | 0 | 0 |
| 32 | 0 | 0 |

The table subtracts the matched NOP arm in CPU clocks. All hit
arms take 45 clocks, including the 32 added NOP slots. Both
misses take 89–90 without posts. Clean and dirty timing agrees
at every matched opening, so the post-related stall also occurs
when allocating behind a clean victim. The entire excess is
visible at the redirect-slot stamp, with one Count from there
to the destination stamp in every visit. The individual RDRAM
requests inside the allocation interval remain unresolved.

The same-ROM Ares `f54299ae` and Mupen64Plus `f7dacae6`
packets pass all functional guards and fail the physical timing
verdict. Across clean and dirty misses, their gap-zero excess
is 13–17 and 15–17 clocks for one post, and 29–32 and 30–32
clocks for two. At gap 24 a pair still adds 5–8 and 6–8
clocks respectively. Hardware has reached its measured plateau
at that cut.

The argument-3 ROM SHA-256 is
`b5d45770aa988949f4460640b9dc4960c0e20bb3110d39010c8cd8e3e211ac65`.
Argument 4 is
`b14026fd5f8a84218c54157d7854e887048f9dfcd65c88a6f553853b5e0cd252`.
The physical raw packets are
`31c837c6caa47d0c2cfbc3af77c30387e67485b110b44a4d2f2c8ca4b25d62cb`
and `a30397e528d6ad6be4655f5bcadd90e1e3eda61e0375e5b61231799a3af7f251`.
The addressed request is
`67610591fab0175d7bf3b13c5de9f668f1c7962d8f45a96b63727b990dd192ab`.
The scoped ROMs, raw packets, decoder and native identities are in
`Accu64Validation/runs/b5d45770aa988949f4460640b9dc4960c0e20bb3110d39010c8cd8e3e211ac65/`.

## PDF1 victim row and final fetch

The zero-post profiles keep the two cold I-cache lines and the original
cached SW. The hot or cold final line shares the victim's 1 MiB region
at `0x220800`, or uses the same I-cache index in the independently
primed region at `0x3bc800`. The victim stays at `0x222980`. The
three last accesses in that region are a read at `0x222900` and a
read or write at `0x221900`. The dirty payload and outgoing write
guards are independent.

Two independent direct NTSC SummerCart64 cold boots pass 864
visits each with all 288 signed comparisons matched. The realized
opening brackets are +416…+453 and +1,056…+1,093 Count from the
respective BANK edges. Every close is within +1,208 Count.
Two further independent boots pass 864 visits each on the six-slot
crossover. The 780-visit Default row passes in 172.209 ms from USB
dispatch to test end. The original PDF1 full profile and the hot-gap
holdout pass 576 and 1,080 visits. Host validation ran 198 tests
with ten optional skips.

| Last access in the victim region | Cold dirty minus clean, victim region | Cold dirty minus clean, separate region |
| --- | ---: | ---: |
| Read in victim page | +16…+17 | +13…+14 |
| Read in other page | +24 | +21 |
| Write in other page | +24 | +24 |

The entries are signed CPU clocks. A hot final line has zero
dirty-minus-clean cost in every arm. The cold-minus-hot increment
on hits and clean replacements is 50–51 clocks, or 53–54 after
the other-page write when the final target shares the victim
region. The cold dirty path is three clocks slower in the
victim region than in the separate region for every prior access.
Priming the victim page instead of reading the other page cuts the
cold dirty-minus-clean cost by 7–8 clocks in either region.

Six follower ALU slots extend the hit, clean and hot-destination
controls by exactly six clocks. They leave the dirty-and-cold
whole-path and redirect-slot intervals unchanged, reducing the
cold dirty-minus-clean contrast by six. The extra work overlaps
the measured tail before the final fetch. The exact
individual writeback and fetch grants are still unresolved.

Pinned Ares `b470ab74` and Mupen64Plus `f7dacae6` finish all
functional visits on both exact cartridges and fail the timing
grade. The Ares cold dirty-minus-clean differences are 9–15
clocks across the zero-slot matrix. Mupen tracks the hardware
region and prime contrasts more closely and gives −1…+2 clocks
for the effect of six slots on the dirty-and-cold elapsed time.
Hardware gives zero.

The addressed SHA-256 is
`fb82d6b3d7a756d7466b71a3be3b90e647446fd20fbffb6db1230e4fa5fdaca8`.
The scope ROM SHA-256 is
`18860630b1a9798c12852b34a789e14e96e41b34928069336cc67e2fc5c35abb`.
The reverse ROM is
`4c030b595af4ec5db786424245aedbd778433638849334f9a7ae33625e56aaee`
and the six-slot ROM is
`f518ac9fe1e74a1dd2130ad816b36eacf48f9392f46441cce28debb2715d87d1`.
The zero-slot cold packet hashes are
`9aa4d4484f6758a1ae1ae3b6f5c851e18b862990c39f7ce00571fc0ad37e0dfc`
and `c4d79eec0ad9bb4bb86494a405f3fc1f30de0c6ba20c2b41ab7d6b50b022363f`.
The six-slot packet hashes are
`482ef796eaa480fbc6ddb7a79ede84af39b0389d562c98a90f38b66a9ab3d6d2`
and `a5e5787f4439016abe3723c230b7cabdfe0aaa0efc9f957b4984c8ced740e0a0`.
The ROMs, paired and absolute captures, and component receipts are in
`Accu64Validation/runs/18860630b1a9798c12852b34a789e14e96e41b34928069336cc67e2fc5c35abb/`.

## PDF1 sibling-bank and separate-device

[PDF1 #2519 argument `0x0a`](../cpu.md#victim-on-a-sibling-bank-or-separate-device)
keeps the cold entry and follower in bank 1 alongside the stack
allocation. Its victim, final line and different-row primer share
bank 0 or move together to bank 4. IPL3 enumerates the board's
2 MiB devices at bank IDs 0, 2, 4 and 6. The uncached store pair and
its primer stay in bank 3.

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
all 288 visits each, with 240 signed comparisons per boot. Both
visit orders covered all six DPC-relative phases. The worker checks
the timed opening and closing triplet and brackets the rising RI BANK
edge after warming. All 24 arms in each phase and visit had overlapping
opening brackets. The scored cold and warm profile also check cache
tags, primer payloads, backing words and guards.

| Posts | Final line | Sibling minus separate (CPU clocks) | Dirty minus clean (CPU clocks) | Dirty minus clean at redirect (Count) |
| ---: | --- | ---: | ---: | ---: |
| 0 | Hot | 0 | 0 | 0 |
| 0 | Cold | 0 | +24 | +12 |
| 2 | Hot | 0 | 0 | 0 |
| 2 | Cold | 0 | +24 | +12 |

Sibling minus separate is zero at the redirect and the destination
for stack hits and for both replacement states. Clean replacement
adds 45 CPU clocks over a stack hit in every arm. The earliest
observed dirty-versus-clean difference is at the redirect delay-slot
Count read. Every destination stamp follows the slot read by one
Count.

The 780-visit Default row passed in 170.865 ms from warm USB
dispatch to test end. Selectors 1, 5 and `0x0a` passed 576, 864 and
288 warm visits. The host suite ran 368 tests with 36 optional skips.

The scope ROM SHA-256 is
`072417de63e86ed03f2301750efd489a5a4ad8e03ba1bf243a88676cb4981f02`.
The addressed request SHA-256 is
`ae49251e23bea6386a4033278c83e568b63012ef786e0926e13ca0c04bfed407`.
The packets, decoder summaries, scope and warm ROMs, and exact phase
table are in
`Accu64Validation/runs/posted-refill-victim-sibling-device-12390f28/`.

## PDF1 posted-pair distance to the first fetch

[PDF1 (#2519) arguments 8 and 9](../cpu.md#posted-pair-distance-to-the-first-fetch)
move the same two adjacent uncached stores before a fixed jump to
`0x801a0418`. The warmed instruction window uses NOPs at the
corresponding PCs in each control. The first Count read is at
`0x801a0418`, the cached stack store is at `0x801a041c`, and the
follower and closing Count observations retain their original PCs.
The shared DPC sampler provides the six-phase origin. The copied
worker independently brackets the rising RI BANK edge after
warming, checks the phase at the timed opening, and captures the
closing triplet and tags. Each six-arm group must have overlapping
BANK-relative opening brackets.

Two independent direct NTSC Expansion Pak cold boots passed all
1,656 visits each, with reciprocal starting orders and identical
phase-indexed entry and whole-path timing. Both cover realized
opening brackets of +416…+453 and +1,056…+1,093 Count from the
RI BANK edge. All 552 posted-versus-NOP comparisons per boot
have matched openings. In a separate warm USB session the
780-visit Default row passed in 169.078 ms from dispatch to test
end. PDF1 profile 1 and holdouts PWI1 (#2466), DSC1 (#2452) and
PPH1 (#2530) also passed.

For a stack hit and warm destination, two posts add the same
whole-path CPU-clock increment in both cold-entry cases at each
matched phase. The fully warm pair remains at 75 clocks at every
sampled spacing.

| Hot instructions after the second SW | Added CPU clocks with a cold entry |
| ---: | ---: |
| 2 | 25–27 |
| 3 | 24–26 |
| 5 | 22–24 |
| 9 | 18–20 |
| 13 | 15 |
| 17 | 10–12 |
| 21 | 6–8 |
| 25 | 3 |
| 33 | 0 |
| 66 | 0 |

With a warm follower, the first Count stamp already shows the
spacing effect within Count's two-clock resolution. A cold
follower adds 43 clocks to the exact whole-path measurement.
That extra delay is already visible at the first stamp, which
can reflect follower activity. The observations measure elapsed
CPU time and leave individual memory grants unresolved.

With dirty stack allocation and a cold destination, the first
stamp matches the corresponding stack-hit arm at spacings 2, 5
and 66. For the warm entry and follower, posts add 24 and 21
clocks later in the path at spacings 2 and 5. The added cost is
zero at spacing 66. The ROM grades the first stamp with the
phase-specific Count projection, the exact opening-to-destination
span, and the delay-slot-to-destination Count difference.

The addressed request SHA-256 is
`e8e52bc20f81fdc5389bf368d2a6291812fee0115dff17bfccafc1aed6dca0f7`.
The profile 8 and 9 ROMs use the same code with different
mailbox selectors. Their SHA-256 hashes are
`3d5e49c48650b907f644114970aef415e2415629c5ab25c1d635b88f173b0a3e`
and `3ed02a3ff9901570f3b3a4ce7e235c7d26c39021f8ded4366eb360c84f71dbe1`.
The boot receipts, ROMs and raw packets are in
`Accu64Validation/runs/pdf1-first-fetch-distance-0b1d4731/`.

## UCP1 two uncached setup reads

[UCP1 (#2520)](../cpu.md#two-uncached-setup-reads-before-one-cached-load)
keeps the isolated #781 scratch PCs, Count prefix and measured LW
body. The raw packets contain first-only and two-load preparations
followed by that body. Each matched pair starts at the same
programmed Count residue. The warmed direct path preserves the
original three-slot gap. The observed visits verify both source
words and the demand tag. The dirty arm also verifies writeback.

| Cache preparation | First LW | Same-page pair | Other-page pair | Following body after each primer |
| --- | ---: | ---: | ---: | --- |
| Invalid line | 40 | 73 | 81 | 52–53 / 52–53 / 59–60 |
| Hot line | 33 | 66 | 73 | 19 / 19 / 19 |
| Dirty victim | 40 | 73 | 81 | 52–53 / 52–53 / 59–60 |

The table uses CPU clocks. It subtracts the fixed scaffold from the
primer interval. Replacing the NOP with the same-page load adds
32 clocks to the observed opening. Removing the fixed slots yields
a 33-clock setup increment. For invalid and dirty cases, moving the second
load to the other page adds eight clocks before the Count prefix and
seven or eight to the following body. The hot case adds seven
before the prefix with zero change to the body. The cold first-only
and same-page body differ by at most one clock in matched visits.
The unchanged original branch returns 60 cold and 19 hot clocks.
Across the six launch phases in order, the invalid and dirty
first-only and same-page bodies take 53, 52, 52, 53, 52, and 52
clocks. The other-page body takes 60, 59, 60, 60, 59, and 60.
Both boots reproduce every phase entry.

The request's ares executable
`c9764ce9c9e0f649f84d58240f1ac62d07baa8cbc6fae9daee2a024b1a0fe2ed`
completes both exact-ROM runs with all functional guards. With the
default options it gives a 0-clock setup contrast for other-page
minus same-page. Enabling only `N64_TRIAL_CPU_READ_TURN=1`
restores +8 clocks for the invalid and dirty cases and +7 for the
hot case. Its cold same-page and other-page primers remain one
clock early and the unmodified cold control takes 59 clocks.
Both options give 66 clocks in every dirty body. Hardware gives
52–53 or 59–60 depending on the primer. The CPU stamps resolve
the launch shift and measured body. Individual RDRAM grant edges
remain open.

Two independent direct SummerCart64 NTSC cold boots passed 260/260
visits each. Each boot supplies 28 comparisons per primer pair and
cache state across both visit orders, both opening phases and seven
gap lengths. The 116-visit compact Default row passed in
164.443 ms from USB dispatch to test end.
Unchanged #781 and #716 passed with 60 and 5,394 CPU clocks.
The host suite ran 194 checks with ten optional skips.

The argument-1 ROM SHA-256 is
`f78d5d330e040202cfa6811abc290eb2de40338d391df3c92a228672181e260e` and
argument 2 is `1aa8f94d6d9d13053a2e82cc437f78494c7ca808ce49b8500095652a9ff166d3`.
The raw packets are `1dca1f468a362b718fa111f3d9c331773e0f368f10d323544a167f91a377403d`
and `0d3305cea0667b510f1ce977adf472b3e7d667ded4c3a5e6a0d8b6a67d8b1f98`.
The addressed request SHA-256 is
`7ad9a7ebd780f5f42eecb250121c0eb224a64f57bf9c250659b2a3d83adc14ee`.
The ROMs, decoder, raw packets, and native receipts are preserved in
`Accu64Validation/runs/f78d5d330e040202cfa6811abc290eb2de40338d391df3c92a228672181e260e/`.

## SRG1 single refill with guarded RCP phase

[SRG1](../cpu.md#guarded-rcp-phase-for-the-independent-refill) uses
the #2438 guarded origin, SRU1's independent LW and the
`0x1bc140` original and `0x1bc940` displaced primes.

Two direct SummerCart64 cold boots each passed all 48 visits of
#2526. Compact Default passed in 43.577 ms
from USB dispatch to test end. The unchanged #1579 and #2438
holdouts passed 320 and 576 visits.

These are CPU clocks across the same timed LW body. All hot
controls took eight clocks, so the two original-prime refill
increments were 33 and 34. The reference before and after each
sweep agreed modulo three Count ticks.

| Capture | Original prime, guarded openings 0–5 | Displaced prime, guarded openings 0–5 |
| --- | --- | --- |
| Original N64, forward first | 41, 42, 41, 41, 42, 41 | 49, 49, 48, 49, 49, 48 |
| Original N64, reverse first | 41, 42, 41, 41, 42, 41 | 49, 49, 48, 49, 49, 48 |
| Ares f029fd5f | 41, 41, 42, 41, 41, 42 | 48, 49, 49, 48, 49, 49 |

On hardware, the extra clock follows guarded openings 1 and 4 in
both boots. Moving the last uncached prime to the next 2 KiB page
adds eight clocks at residue 0 and seven at residues 1 and 2.
The placement changes both the latency and its phase pattern.
The measurements include RDRAM service and CPU return together.

Both archived #1579 emulator packets reproduced byte for byte on
Ares f029fd5f and Mupen64Plus 4214dcfd. Ares and the original N64
share raw Count openings 1 and 4 for the 42-clock case. Ares selects
a different DPC_STATUS origin and places those clocks at guarded
openings 2 and 5. Its displaced-prime pattern shifts by the same
residue.

Pinned Mupen returns the entry-phase error for both #2526 and #2438
on the scope ROMs. The diagnostic records 28 CPU clocks for each
of the six DPC_STATUS probes, with all sampled setup guards valid.
The reference requires two 28-clock phases separated
by three openings and four 27-clock phases. This build yields no
guarded refill reading. Its raw #1579 Count label stays comparable
only within that archived fixture.

The scope ROM SHA-256 is
`2865d826ad1183defba884e9b26213bb5c2db77566e6da9916f2b0b11c77e85c`.
The request revision is
`8a287c796d1ca283c48bfb54e4a6183847b78d086e4b745428586d5c1182601b`.
The ROMs, raw packets, comparative decoder output and engine pins are
retained under `Accu64Validation/runs/2865d826ad1183defba884e9b26213bb5c2db77566e6da9916f2b0b11c77e85c/`.

## Exact phases for clean stores, branch fills and uncached primers

Two independent direct NTSC SummerCart64 Expansion Pak boots per
test passed the exact CPU-clock scores. All three fixtures use the
guarded idle DPC read as the CPU/RCP phase origin.

| Test | Visits per boot | Exact interval |
| --- | ---: | --- |
| #2419 CSW1 | 216 | Single cold SW takes 40, 40, 41 clocks at opening residues 0, 1, 2. Every 32-line store schedule has one exact total per residue, for either Count half. |
| #2459 BFT1 argument 1 | 1,728 | The cold follower adds 50 clocks at request residue 0 and 51 at residues 1 and 2. Branch offset and path determine the request clock. |
| #2520 UCP1 arguments 1 and 2 | 260 | The cold body takes 53, 52, 52 clocks after a first-only or same-page primer, and 60, 59, 60 after an other-page primer, by body launch residue. The hot body takes 19 clocks. |

The full BFT1 matrix reaches every opening phase twice in each arm.
The compact case uses two openings that exercise both refill costs
where the branch reaches a cold follower, with the same number of
visits as before. The later alias-call bracket remains in Count.
All three UCP1 primer choices reach all six body launch phases for
every cache state on both boots. Setup takes exactly 33, 66 and 73
clocks for the hot preparation and 40, 73 and 81 for the two cold
preparations, in first-only, same-page, other-page order.

The compact BFT1 and UCP1 runs took 110.723 and 158.312 ms,
respectively, from USB dispatch through test end. CSW1's scoped
guest time was 123.57 ms on both boots.

The ROMs, raw packets and phase verification are in
`Accu64Validation/runs/550eb9ffc960c75d156c36a32d6aaa08cf091cfe8f5be0e74c02bce75f954845/`.
Integrated cold Default and same-boot warm ALL each completed
1,504 rows with 258 expected skips. All verdicts and skip reasons
match the passing `8750418b` baseline.

### Initial branch successor and alias timing checkpoints

The later alias call in #2459 and #2684 opens 16 Count after the
branch-close stamp on both Count halves. Its five-clock warm duration
accounts for the earlier 2–3 Count spread. With the alias displaced,
closing phase 1 modulo three gives a 55-clock call and the other
phases give 56. The 55-clock case gives 27 Count on the even half
and 28 on the odd half. The 56-clock case always gives 28 Count.
The fixed schedule places the alias request 35 clocks after the
close, consistent with the 50/51-clock cold follower phase model.

In #2684 the successor MFC0 precedes the closing MFC0 by three
instructions on the warmed return path. Projecting the predicted
CPU-clock stamp onto the opening Count half explains every raw split.
The ROM can therefore score the successor independently of the total
and require the entire fill cost by that point.

The revised checks fit 7,536 archived original-console rows. New
independent cold boots passed all 1,728 #2459 visits and all 1,176
#2684 forward visits, including 396 successor checks. Both full
profiles covered all six CPU/RCP openings. No instruction in either
timed sampler changed.

The combined warm ROM passed Default and the full profile for #2459,
Default and the reverse full profile for #2684, and the #1710 holdout.
The two Default invocations took 111.987 and 97.650 ms from USB
dispatch to test end, respectively. The new captures contain 6,636
branch and alias rows, including 894 #2684 successor checks.

### Initial DIV.S and SQRT.S issue prefixes

Separate cold NTSC boots passed #769 and #772. The combined warm
ROM passed all four absolute rows and a reordered replay of #772
and #769. Each of eight guest invocations retained four exact
samples at all five lengths. DIV.S and SQRT.S had identical timings
for the same dependency schedule.

| Loop iterations | Chain CPU clocks | Independent CPU clocks |
| ---: | ---: | ---: |
| 2 | 976 | 946 |
| 32 | 15,436 | 14,956 |
| 64 | 30,860 | 29,900 |
| 96 | 46,284 | 44,844 |
| 128 | 61,708 | 59,788 |

The checkpoints confirm the 12-clock opening and result-read scaffold
and the 482- or 467-clock iteration cadence. The existing timed
assembly loop and drain are identical for every length. The warm
dispatch-to-test-end times for the four rows ranged from 19.301 to
52.999 ms, including functional checks and all prefix visits.

The combined ROM SHA-256 is
`8436ac94e53ab3db3577590588dc427b9e0aee7c210d1d65d93a378485fceeb6`.
The original-console ROMs, raw packets, receipts and offline checks
are in `Accu64Validation/runs/system-clock-audit-8436ac94e53a`.

### Single-CPU-clock successor, alias and COP1 prefix witnesses

The follow-up recovered both Count halves of the alias interval on
each visit. The first witness occupies the slot after Index Load Tag
readback. The other follows the alias closing stamp. Across the new
cold and warm #2459 and #2684 captures, the setup remained exactly 32
CPU clocks in all 6,636 visits. The alias calls measured 5 clocks when
resident and 55 or 56 when cold, as predicted by the request phase.

The second BLA1 successor read adds one clock after the first read.
Compared with the earlier captures, the enclosing span increases by
one only for the Count arm. The 894 successor checks all resolved
exactly four CPU clocks from the first successor read to the branch
close. The ROM now scores the arrival at that read in CPU clocks.

The COP1 worker adds checked triplets outside the original loop and
result drain. On a cold #770 boot and the warm #770 and #772 runs,
the independent 31- and 95-iteration visits took 14,489 and 44,377
CPU clocks. The same lengths took 14,954 and 45,802 for the chains.
All seven lengths passed for each absolute DIV.S and SQRT.S row.
The warm run also passed every issue timing row #764–780 and #1710.

The scoped runs used candidate ROM SHA-256
`cacea9cd922b7519a64909e3cf99a9da6e485bc35f9f229519036ad47365e2a1`.
ROMs, original-console receipts and decoded timing checks are in
`Accu64Validation/runs/cycle-level-checkpoints-cacea9cd922b7`.

## Packing, dirty refill and instruction fetch phases

Two independent direct NTSC SummerCart64 Expansion Pak boots per
test passed the exact grades. The hot COP1 arms cover six opening
phases relative to a free-running Count origin. The memory arms
take their reference from the slow idle `DPC_STATUS` read.

| Test | Visits per boot | Exact CPU-clock result |
| --- | ---: | --- |
| #796 CPK1 | 48 | The hot tight and spaced loops take 4,357 and 3,653 clocks, respectively, at every opening. |
| #1580 DPH1 | 768 | The first cold load takes 34, 34 and 35 clocks by opening residue. The pair and third-load intervals match the exact page, dirty-state and gap values for each opening. |
| #2452 DSC1 argument 1 | 864 | The resident call takes nine clocks. A same-page fill adds 43 or 44 clocks and a displaced-page fill adds 50 or 51, according to the request phase. A first cold fill advances the sequential follower's request phase. |
| #2473 IRP1 argument 1 | 576 | The ALU sham and disjoint CACHE take 15 and 20 clocks. An early self restart adds the appropriate 43/44- or 50/51-clock fill. The two late self invalidations take 20 clocks. |

The expanded I-cache scouts initially varied the resident gap after
the primer. The measured timings agreed with the phase models. Two
forward DSC1 arms and one IRP1 arm lacked complete phase coverage.
The final workers gate the opening directly after the uncached
primer and any redirect. Every phase is verified before grading.
The original Default profiles use their compact measurements.

The [original archived DPH1 captures](#dph1-dirty-refill-return-and-page-handoff)
also give one timing per raw Count phase for all 384 arm-and-phase
combinations. The new ROM grades against an independent RCP phase
reference. The ROMs, first incomplete I-cache sweeps, corrected
packets and verification are in
`Accu64Validation/runs/46fcd564fc0a229c06e54f907abd0e3dfd1e6fc280c03a0756e17e7dfb67d696/`.
Integrated cold Default and same-boot warm ALL each completed 1,504
rows with 258 expected skips. The four tests returned
`TIMING_MATCH` in both batches and all verdicts matched the
qualified `8750418b` baseline.

### Exact compact refill, restart and posted-pair checkpoints

Two independent NTSC Expansion Pak direct boots of ROM
`a859544d67ea6563d46f785c5e0cd3a1e91f00ca442bdc4f85b7446ae6cd29b0`
passed the Default #2452, #2473 and #2519 grades in different dispatch
orders. The expanded DSC1 and IRP1 matrices passed on both boots. PDF1
arguments 1 and 2 passed in the forward and reciprocal runs,
respectively. #2452 argument 4 and #2519 arguments 3, 7 and 8 also
passed. These were scoped runs.

| Matrix | Visits per boot | Result |
| --- | ---: | --- |
| #2452 Default | 432 | The nine-clock resident interval and one- and two-fill totals agree with the phase-composed model. |
| #2473 Default | 288 | The controlled same-page LW takes 35–36 clocks and a page switch takes 43–44. The cached ERET redirect takes five clocks. The uncached redirect takes 45 clocks on a page switch and 37–38 clocks on a hit. The helper matches its exact restart model. |
| #2519 Default | 828 | The original matrix covers all six phases across the two visits. Every phase-conditioned whole interval, first-instruction and redirect checkpoint, and signed interaction passed. |

USB dispatch to test end took 139–144 ms for #2452, 175–181 ms for
#2473, and 186–189 ms for #2519.

The first IRP1 sweep showed two bands for the other-page LW at the
same CPU/RCP residue, 35–36 and 43–44 clocks. An explicit uncached
access to the same pre-prime row after the last VI read removed
that split. The longer band then occurred on every page switch
and the shorter band on every access to the open page.

For PDF1, a separate ROM restored the original byte-24 instruction
and the original final marker increment while keeping the same
physical CPU/RCP phases. All 576 visits per argument overlapped the
candidate's corresponding BANK age brackets and reproduced the
redirect and close. The complementary Count halves identified one
CPU clock at each of the two interior taps in all 72 phase and
state combinations. The posted stores add 23, 24 and 22 clocks by
the first cold instruction for residues 0, 1 and 2, respectively.
This observation puts the delay before the cached store and leaves
the internal bus grant sequence unresolved.

Source, ROMs, receipts, raw packets and the comparison are in
`Accu64Validation/runs/phase-precise-refill-a859544d67ea/`.

## HWJ1 Hit Writeback D before a cold jump

[HWJ1 (#2533)](../memory.md#hit-writeback-d-before-a-cold-jump)
passed all 2,016 visits on each of two direct NTSC SummerCart64 cold
boots with an Expansion Pak. Each boot has 84 intersecting BANK
apertures for the 24-arm groups. Pairing by the two settled NOP
probe timings yields 2,016 intersecting corresponding apertures
across boots, with identical arrival timings at the realized phase.
Every final stamp is within +1,242 Count of its BANK bracket.

The compact scope passed 336 visits and took 48.592 ms from its
guest setup stamp through collection. Compact Default took 77.084 ms
from USB dispatch to test end. A warm sequence of #2508, #2533,
#2530 and #2533 passed, with the two #2533 dispatches at 75.150 and
76.278 ms. Cold #2530 profile 1 passed its 384-visit holdout.
The host suite ran 198 tests with ten optional skips.

Warm target intervals are 129, 133 and 139 CPU clocks for NOP,
clean hit and dirty hit. The interaction below subtracts the
clean cold-minus-hot increment from the dirty cold-minus-hot
increment at the same realized phase.

| Intervening instructions | Separate bank, either code-page history | Shared bank, code page primed | Shared bank, code page displaced |
| ---: | ---: | ---: | ---: |
| 2 | +10…+12 | +28…+30 | +21…+23 |
| 4 | +9 | +27 | +19…+20 |
| 8 | +6 | +24 | +16…+17 |
| 12 | +1…+3 | +19…+21 | +12…+14 |
| 16 | 0 | +15…+17 | +8…+9 |
| 24 | 0 | +10…+11 | +3 |
| 128 | 0 | +10…+11 | +3 |

Displacing the target page increases the NOP and clean cold
intervals by 7–8 clocks in both bank placements. It adds the
same 7–8 clocks to dirty visits in separate banks. A shared-bank
writeback makes dirty cold arrivals identical across the two page
primers, including at the settled gap. The decreasing interaction
shows that warm instructions can run while the writeback remains
outstanding. The settled residual isolates the bank-dependent
page cost. The earliest arrival stamp follows the final jump delay
slot by 0–1 Count in all original visits, so the extra time is
already present at the delay slot. These measurements leave the
individual writeback and refill grant timestamps unresolved.

The exact named Ares `592439cc` and Mupen `50c5ced4` binaries
pass all 2,016 tag, backing and RI witnesses and complete the
same BANK-matched groups. Mupen matches the ordinary cold costs
but adds 19–21 clocks of dirty interaction in separate banks at
gap 2 and 6–8 clocks at gap 16. It converges by gap 24.
Ares gives 179 clocks for the primed NOP cold target, compared with
172–173 in the original capture, and 179–181 with the page displaced.
It misses the reference phase signature and loses most of the settled
shared-bank difference. Both native rows fail the ROM's grade.

| Evidence | SHA-256 |
| --- | --- |
| Scoped ROM | `b93bc24c7e1646b6e3182ec83f4e6caf52ee32d58caa5e422f8af5bdc21461da` |
| Original cold A raw | `2066c2a190785595e551cf5512055ada217f8e7e8b2776d43d4e404ac143a4a1` |
| Original cold B raw | `816465e830678670b0db9605697b84ce65ed8eb54b7daec147aef71690ecd8db` |
| Compact cold raw | `dde2ed380cfc06781ba3ee580c115b2308b63d6a6fafb54a4275ced37c186d2e` |
| Ares raw | `2bf0b1598c47610d0c4e82e0d6104f029856e2b94b77109d85aad9d6d91c7879` |
| Mupen raw | `17c63b2f812ee47e78a04507d0ebf86986f1fec13e06c85d7252c9bdff321ea9` |

The scoped ROM hash names the TAS-Mini archive with exact console
and emulator captures, the source bundle, and the separate game
observer context. The game timings did not set the Accu64 bounds.

## SCF1 failed SC timing and D-cache allocation

Two ROM-direct SummerCart64 NTSC cold boots passed all 120 visits each
with arguments 1 and 2 and opposite starting orders. All 24 phase and
visit cohorts have overlapping RI-relative Count openings. The separate
40-visit argument-zero capture passed. A Default-profile selection from
the unmodified ROM passed #1643 in 42.758 ms from USB dispatch to test end.
Each run first passed the existing ERET checks for failed SC and SCD.

| Count-bracketed observation | Original console |
| --- | ---: |
| Failed SC use, clean or invalid target, including the address consumer | 5 CPU clocks |
| Register sham use through the same consumer | 5 CPU clocks |
| Following LW with a resident target, after SC or sham | 4 CPU clocks |
| Following LW with an invalid target, after SC or sham | 37–38 CPU clocks |
| Cold ordinary SW through the address consumer | 42–43 CPU clocks |

The failed SC and sham both leave an invalid tag at physical
`0x1a2980` with unchanged backing. The signed hot-minus-cold SC
interval is zero. The cold dependent LW allocation costs the same
after SC and after the sham in every matched cohort. The cold SW
allocates and its dependent LW takes four clocks.

Pinned ares `ffa62d2b` passes all 120 visits and reports 36–37 CPU
clocks for both cold LW arms. Mupen `2dee284a` stops at the retained
ERET check with six LLAddr failures. The pre-SCF1 ROM gives the same
six failures and the same first LLAddr observation, zero against
`0x1a601`. The exact ROMs, raw packets, decoded counts, native lock
and request revision are in
`Accu64Validation/runs/1ec0cb1a350d1033cec677db2269c7e61f5de4dd2bb03f9c09f7184b602a4a1c/`.

## IBW1 Count at the I-cache refill boundary

[IBW1](../cpu.md#count-at-the-i-cache-refill-execution-boundary)
passed 2,208 visits on each of two independent ROM-direct NTSC
SummerCart64 boots with an Expansion Pak. The cold mailbox and
warm reordered runs each supplied 1,104 phase-matched pairs with
intersecting VI openings and a physical DPC phase reference.
The warm run also passed IVP1 #2420 and the original #2452
Default and six-phase scopes.

| Count probe | Delay visible before the sample | Remaining delay after the sample |
| --- | --- | --- |
| Predecessor +16 or +20 | 0 CPU clocks | Full refill |
| Predecessor +24 or +28 | Full refill ±1 CPU clock | −1…+1 CPU clocks |
| Follower +0 or +4 | Full refill ±1 CPU clock | −1…+1 CPU clocks |
| Direct entry at +0/+4, +8/+12 or +16/+20 | Full refill ±1 CPU clock | −1…+1 CPU clocks |

The enclosing interval agreed with the corresponding NOP control.
The sequential path took 16 resident clocks. Direct entries took
seven resident clocks and added the same fill at each matched
phase, 43–44 clocks after the target-page prime and 50–51 after
the adjacent-page prime. At predecessor +24, the first delayed
Count probe, the entire cold-minus-hot interval was already visible
within the probe's resolution. The one-clock alternation in the
split follows the half-rate Count quantization. The data leave
instruction progress during the refill unresolved between the
early and late probes.

The paired warm load at predecessor +24 and its consumer at +28
took 16 clocks in the independent arm and 17 in the dependent arm
with a resident follower. With the follower cold, the dependent
arm kept its one-clock interlock and shifted the request phase
by that clock. After accounting for the shifted phase, both
forms paid the full refill with and without the internal probe.

The #2675 Default case passed all 92 visits in 72.379 ms from
USB dispatch to test end. Its two reordered runs passed in
73.387 and 74.786 ms. The original DSC1 compact scope initially
took 229.384 ms in the instrumented build and 194.316 ms on the
exact main ROM. Both passed all 540 visits. Matching the raw
edge records located the difference at two additional VI fields
between cohorts. The repaired dispatcher reuses a settled window
for consecutive cohorts with the same settings. Actual changes
still cross an empty field. The final DSC1 Default preflight
passed in 181.254 ms. Its 176.691 ms reordered run took
152.675 ms inside the guest and kept the existing bounds.

The sealed ares build named in the DSC1 reference lock passed
all exact IBW1 guards using its free-running CPU phase reference
and failed timing. It charged 43 clocks to the sequential refill
after either prime and to direct entry +0. It charged 48 clocks
to direct entry +4, +8, +12, +16 and +20 with either prime.
The archived Mupen stack stopped before publishing a packet.

The scoped ROM SHA-256 is
`97ea5524a7c9ac7650cb714cef2b19d4d710b51e8ac351bb7ef1023559dce898`.
The archive under that hash in `Accu64Validation/runs/` retains
the matched console measurements, the pre-change DSC1 control,
the sealed native replay, and the addressed request SHA-256
`af78ef8a17d2165c4534067a6e852e9d4874baf9a7f3e9ca189c937ff86c3474`.

## ISW1 RSP signal visibility at the I-cache refill boundary

[ISW1](../cpu.md#rsp-signal-visibility-across-a-sequential-i-cache-refill)
passed 1,728 visits on each of two independent direct NTSC
SummerCart64 boots with an Expansion Pak. Each visit checked the
intended I-cache tags, executed marker, RSP completion and complete
SIG0 history. CPU intervals, opening phases and all SIG0 bitmaps
were identical across the two cold boots. Register, inert and active visits shared the actual
opening phase, 161 CPU clocks from the first release stamp to the
last opening stamp, and
overlapping RI-edge brackets. VI was stopped with the vertical
window empty and refresh enabled.

The no-store cold penalty was 43–44 CPU clocks after the target-page
prime and 50–51 after the adjacent-page prime. At +20 first SIG0
stayed in the same RSP sample in both cache states, while the cold
CPU return moved 47–56 clocks later. The inert SP_STATUS write
reproduced the active command's four- or five-clock addition to the
no-store penalty at that PC. At +24 and +28 first visibility moved
seven samples after the target-page prime and eight after the
adjacent-page prime in the plain arms. The adjacent-page +24
dependent arm moved nine samples in opening phases 0 and 3. Its
independent and dependent hot arms took 16 and 17 CPU clocks.
Follower +0 moved seven or nine samples by page. The visibility
shift from +24 onward agreed with the closing CPU shift within one
sample. Exact issue timing remains unresolved.

In 216 calibration visits, adding 18 and 36 CPU clocks to the hot
store runway moved the first-set sample by three and six. The guest
scored the calibrated six-clock cadence and both fixed CPU delays.
The compact 64-visit Default dispatch passed on a separate cold boot
and in three warm runs taking 54.9–64.9 ms from USB dispatch to test
end. The warm holdouts passed for #2452 parameter 4, #2487 and #2675.

The sealed ares `22f93c391549` and Mupen core `bd458d28da30`
published all 1,728 rows with zero exact guard flags and failed the
timing row. Their plain +24 stores became visible in the same or an
earlier sample after displacement. The late shift first appeared
at follower +0 on that ares build and predecessor +28 on that Mupen
build.

The scoped ROM SHA-256 is
`a375b74b22b871a8e9e5864cc5fd6b6df171cc917c436b342edaddb3f8996a95`.
The archive under that hash in `Accu64Validation/runs/` retains
the scored and scout packets, warm holdouts, ROMs, sealed emulator
lock, and addressed request SHA-256
`26c98e5a62a6c700c63d1060f3b4f9faf2c43f8f36036421fd947ec6c918d430`.

## CDI1 MFC0 same-destination timing

[CDI1 #2842](../cpu.md#cp0-reads-to-the-same-destination) passed all
288 visits on each of two independent NTSC SummerCart64 cold boots
and twice in a warm USB sequence. Its selected ROM SHA-256 is
`40e40c08abb92c995c19ef5205d8e728a1b129442954a1c528970d5e11561535`.
Default runs the full comparison and took 26.680 and 39.854 ms from
warm USB dispatch through test end. The warm #20, #24, #26, #28, #30,
#2364 and #35 controls passed.

The fixed worker opens at `0x801a4144`, issues the second MFC0 at
`0x801a415c` and closes at `0x801a4168`. Its timed path stays
in the warmed instruction image and performs no memory accesses.
The shared Count gate selects all six phases relative to the
free-running Count origin. The opening triplet checks the realized
phase, and both triplets recover CPU clocks and the Count halves.

| Pair, across inline, not-taken and taken-to-fallthrough paths | Same GPR | Distinct GPRs |
| --- | ---: | ---: |
| Adjacent MFC0 Count | 10 clocks | 9 clocks |
| Adjacent MFC0 PRId | 10 clocks | 9 clocks |
| Either pair with one independent instruction between reads | 9 clocks | 9 clocks |

The adjacent same-destination increment is exactly one CPU clock
in every matched phase and visit order. The one-instruction gap
removes it in all six branch/source combinations. The ROM also
checks Count readback against the independent stamps, PRId
against the untimed read, the alternate GPR when unused, and the
gap marker. These measurements isolate the same-destination
effect from the cache sweep in the earlier ICW1 scope.

## IMR1 indexed CP0 setup and instruction refills

[IMR1 #2846](../cpu.md#indexed-tlb-setup-across-instruction-refills)
uses an original NTSC N64, the Expansion Pak, SummerCart64 direct boot
and the identified-read controller receiver. It scores CPU clocks by
the measured Count phase relative to the guarded DPC origin. The
unselected ROM uses the same 216-visit matrix as the selected scope.
The packet keeps the opening age from the RI edge, the cache tags,
both nominal and observed branch timestamps, and the TLB snapshots.

The resident body takes 23 CPU clocks in the integer arm and 29 in
both CP0 arms at every phase. The MTC0 sequence, including the final
EntryHi write, adds six clocks with all three lines resident. Adding
TLBWI in the matched slot leaves the timing equal to the MTC0 arm
throughout the matrix.

| Measured cost above its warm control | Within a row | First follower across the boundary |
|---|---:|---:|
| Cold first line, measured at entry | 43–44 clocks | 43–44 clocks |
| First follower alone after a warm first line | 43–44 clocks | 50–51 clocks |
| Last follower alone after a warm first line | 43–44 clocks | 50–51 clocks |
| Second cold follower added to the first-follower-only arm | 43–44 clocks | 43–44 clocks |
| Cold return target after the resident body | 50–51 clocks | 50–51 clocks |

With the warm counterpart held fixed, a cold entry shifts the
delay-slot read by 21–22 Count and a cold return target shifts its
delay-slot read by 25–26 Count. The branch intervals use the earlier
warm reads to include the respective fills. Some paired cold cases
add five or seven body clocks between the integer and MTC0 sequences
because the later refill opens at a different residue.

The first calibration retained masked power-on VPN bits in the raw
slot snapshot. After the indexed rewrite, the original PageMask,
EntryLo words and effective VPN match and the masked VPN bits read
zero. The second calibration verifies this canonical form and
restores the full CP0 staging tuple exactly. Its timing for all 180
shared visits matches the first capture.

The scored forward and reverse profiles both pass all 216 visits
on independent cold boots. On one USB boot of the unselected
ROM, the two #2846 Default runs take 69.518 and 84.050 ms from
dispatch through test end. The intervening reverse run takes
73.845 ms. The #1710 indexed TLB probe and #2452 sequential
refill Default controls both pass.

The pinned ares and Mupen64Plus
builds complete all 216 visits with the scored forward ROM and
pass the setup, cache and restoration checks. Both measure 23
clocks for each resident body and fail the guest timing verdict.
The resident control isolates the six-clock shortfall from page
placement and cold fetches.

The scored ROMs, capture receipts, raw and decoded packets, and
reference emulator identities are archived under
`Accu64Validation/runs/cp0-indexed-map-refill-timing-750b2949/`.
The addressed request SHA-256 is
`f93598334d4e4440ff815f87f410592a454b9b135d74a5cdd930d8a1f5ca384a`.

## RLT1 resident loads before branches and transfers

[RLT1 #2848](../cpu.md#resident-loads-before-branches-and-register-transfers)
uses the original NTSC N64 with Expansion Pak, SummerCart64 direct
boot and the identified-read controller receiver. Its fixed consumer
is at `0x801a6288` and the common closing triplet starts at
`0x801a62a0`. The shared Count gate uses the guarded DPC origin.
The opening triplet checks the actual phase, and the opening and
closing triplets resolve whole CPU clocks. Each arm runs at the
three CPU/RCP residues with both Count halves.

| Consumer | No load | Independent load, either gap | Dependent load, adjacent | Dependent load, one intervening NOP |
|---|---:|---:|---:|---:|
| BEQZ and BNEZ, each outcome | 7 | 7 | 8 | 7 |
| ADDU | 7 | 7 | 8 | 7 |
| MTHI or MTLO | 7 | 7 | 8 | 7 |
| MTC0 TagLo | 8 | 8 | 9 | 8 |
| MFHI, LD after LW, or LW after LD | 7 | 7 | — | — |

All values are CPU clocks across the full bracket. The branch
opcode and outcome leave the adjacent interlock at one clock.
The independent branch and transfer can occupy the load delay
slot at the no-load rate, including the independent second
load at another warm address. The TagLo write has one extra
clock in its no-load control, and an adjacent dependency adds
one further clock. The packet verifies the path markers, the
64-bit readbacks, the warm instruction and data tags, and
restoration of HI, LO and both tag staging registers.

Both scored cold orders pass all 294 visits on independent
boots. The revised fixture seeds the load destination with a
distinct value for independent branches and retains the same
clock results as the calibration. On the unselected ROM,
the warm Default, reverse and Default repeat pass all visits in
52.107, 99.389 and 49.543 ms from USB dispatch through test end.
The #2444 RLJ1 and #2437 LCR1 controls pass, including the
expected-exception timing result for LCR1.

The pinned ares and Mupen64Plus builds each complete 294
visits on the exact forward ROM, pass all fixture witnesses, and
disagree with 78 timing rows. For BEQZ, BNEZ, MTHI and MTLO,
ares adds a clock in the adjacent independent arms and Mupen64Plus
omits the adjacent dependent clock. These differences hold at
all six phases and for both conditional outcomes. Both engines
match the dependent ADDU control.

Ares also adds one clock in the adjacent LW-to-MFHI arm. Both
engines add one clock in the adjacent independent load pairs.
The no-load MTC0 TagLo case takes seven clocks in both engines
against eight on hardware. With an adjacent dependent load it
takes eight in ares and seven in Mupen64Plus against nine on
hardware.

The scored ROMs, original packets and reference emulator receipts
are retained under
`Accu64Validation/runs/warm-load-branch-transfer-7feea205/`.
The addressed request SHA-256 is
`00cef9e03e641f02db280ead64ae7d0fe3f8f9d851782ded96c4becac441b63d`.

## SIS1 sequential refill across a register-only stall

[SIS1 #2850](../cpu.md#sequential-refill-across-a-register-only-stall)
uses the original NTSC N64 with Expansion Pak, SummerCart64 direct
boot and the identified-read controller receiver. The shared gate
uses the guarded DPC origin and checks the final opening Count
stamp. The RI BANK bracket and uncached predecessor-row prime
control memory state. Both Count halves run at each of the three
CPU/RCP residues. The ROM verifies the instruction tags, PageMask,
the multiply result, FCSR and restored registers.

| Operation on the warm line | Word indices | Warm duration | Within-row refill increment | Cross-row refill increment |
|---|---:|---:|---|---|
| NOP | Control | 33 | 44, 43, 43 | 51, 50, 51 |
| MTC0 PageMask | 0–5 | 34 | 43, 43, 44 | 50, 51, 51 |
| MTC0 PageMask | 6–7 | 34 | 44, 43, 43 | 51, 50, 51 |
| MUL.S | 0–6 | 37 | 43, 43, 44 | 50, 51, 51 |
| MUL.S | 7 | 37 | 40, 39, 39 | 47, 46, 47 |

Values are CPU clocks. Each three-entry sequence gives cold minus
matched warm at opening residues 0, 1 and 2. MTC0 rotates the
refill response phase through word 5. At words 6–7 the response
phase matches NOP while the one-clock cost remains visible.
MUL.S rotates the response phase through word 6. At word 7,
its cold duration matches the cold NOP in both address layouts
and all six phase visits. The four-clock resident multiply cost
overlaps the refill in that placement.

Both scored cold profiles pass all 408 visits on independent
boots. The warm Default, reverse and Default repeat complete in
109.120, 106.800 and 113.501 ms from USB dispatch through test
end. The #2846 IMR1 and #1579 SRU1 Default holdouts pass.

The pinned ares and Mupen64Plus builds each complete the scored
forward matrix with all fixture witnesses and differ from hardware
in 181 and 252 timing rows, respectively. Ares matches the NOP
refill phases. Mupen64Plus rotates that sequence one residue
forward in both layouts. Both engines measure 33 resident clocks
for MTC0 PageMask. For word-7 MUL.S both report cold durations
three to five clocks above hardware. Ares retains the rotated
response through word 7, while Mupen64Plus returns to its own
NOP response at words 6–7 with the four extra clocks still exposed.

The scoped ROMs and raw packets are retained under
`Accu64Validation/runs/sequential-refill-issue-stall-position-f873a86b/`.
The addressed request SHA-256 is
`452ed49e3d2b7e39c66621a484752f5f5f8bf571cf9930b20f108d3ab604a9ce`.

## Instruction fetch and execution overlap

The #2850 FXO1 scope measures 462 cells in each order on the
original NTSC Expansion Pak console with a direct SummerCart64
boot. The same-row RDRAM image starts at `0x801d0e60`, with
the test instruction in the next line and its successor at
`0x801d0ea0`. The SP images start at `0xa4000800` and
`0xa4001800`. The six checked DPC-relative openings give
the following NOP baselines in CPU clocks.

| Source | Phases 0 and 3 | Phases 1 and 4 | Phases 2 and 5 |
| --- | ---: | ---: | ---: |
| Warm KSEG0 RDRAM | 35 | 35 | 35 |
| KSEG0 RDRAM with cold successor | 78 | 79 | 78 |
| KSEG1 RDRAM | 1059 | 1061 | 1060 |
| Halted SP DMEM or IMEM | 962 | 961 | 963 |

| Operation | Resident extra | Cold successor word 6 | Cold successor word 7 | Uncached RDRAM | Halted SP |
| --- | ---: | ---: | ---: | ---: | ---: |
| MULTU, MUL.S, or MULT | 4 | 4 | 0 | 0 | 0 |
| DMULTU | 7 | 7 | 0 | 0 | 0 |
| DIVU | 36 | 36 | 0 | 6 | 6 |
| ADD.S | 2 | 2 | 0 | 0 | 0 |
| MTC0 PageMask | 1 | 1 | 1 | 3 | 0 |

The table gives visible extra CPU clocks. At word 6,
each arithmetic operation moves the cold successor response
by its resident cost modulo three, so the comparison uses
the shifted NOP baseline. PageMask writes at both positions
and arithmetic at word 7 use the unshifted baseline.
The uncached columns apply to both words 6 and 7. Moving
MULTU to the return delay slot adds four clocks to both SP
banks. The six-clock DIVU residual corresponds to 30 clocks
hidden in each uncached path, while the cold KSEG0 successor
at word 7 hides all 36. These are costs measured at the
common resident return boundary.

Both scored orders and both resident-opening scouts agree
cell for cell. Moving the opening triplet before the jump
corrected a launch artifact in the initial scouts, where
the KSEG1 target fetch delayed a Count read in the jump delay
slot. In the scored runs, the opening bracket was 561–601
Count from the rising BANK edge and the post-close RI tap
was within 1,152 Count. Both remain in the same quiet BANK
interval. Default #2850 passed in 100.22 ms against its
200 ms preflight budget.

Pinned ares and Mupen64Plus with `N64_TRIAL_SP_FETCH_RI=1`
preserve the zero cost of in-stream MULTU on halted SP and
the four-clock cost when returning to resident code. Both
retain a cost for word-7 MULTU before the cold RDRAM
successor and charge the full 36-clock DIVU cost in the
uncached arms. Both complete the device, phase, and
arithmetic checks and fail the hardware timing grade.

The addressed request SHA-256 is
`57414a62a6f9715e97ce89f9a7c05974a4e0099641d53a3c7669033d31e9470c`.
The exact ROMs, raw taps, legacy holdouts, and native packets
are in `Accu64Validation/runs/cpu-fetch-execution-overlap-e17a115be9b1-scoped/`.
[Fixture and decoder](../cpu.md#instruction-fetch-and-execution-overlap)

## RSO2 visible refill prefixes

The [#797 prefix scopes](../cpu.md#visible-refill-prefixes) passed
80 visits in each cold order and again in a warm menu run on the
original NTSC Expansion Pak console. The warm session also passed
the original RSO1 and DTR1 scopes and both #797 Default visits.
A separate direct boot passed the #797 Default preflight. A
two-visit Default pilot took 305.817 ms of guest time, including
200.901 ms for the existing Default row, so this sweep uses explicit
parameters.

At +256 Count, the opening phase was 2 for all visits. The first
clean record took 67 Count in both windows. At two records the
scored cold ROM took 163 Count visible and 133 empty, while the
warm run took 133 in both windows and showed the extra wait in
the following cold tail. The scout and scored runs show both
two-record outcomes with overlapping beam and refresh brackets
and the same observed BANK. The two-record cut stays
observational. By eight records the final visible excess was
78–94 Count, and by sixteen it was 187–244. The 32-record
visible train took 2534–2536 Count against the empty 2116.
At +896 the cold 32-record excess was 328–331 Count, and the
resident series still took exactly `14 × records + 2` Count.
The increasing delay across the clean prefixes supports repeated
contention during visible service.

The requested ares and Mupen source revisions reproduced their
archived RSO1 packets byte for byte. On the scored RSO2 ROMs, ares
took 2368 Count and Mupen 2372–2374 Count at the visible +256
32-record cut. Both emitted valid fixture witnesses and failed the
2420–2700 Count grade in both visit orders. The paired eight- and
sixteen-record results show how the timing gap accumulates.

The request SHA-256 is
`26900fdaac5734955f32a0615f2dd5485bd1a166d1ef528b180b0f903afedc1e`.
The ROMs, raw packets, phase and BANK comparisons, and native
build manifests are under
`Accu64Validation/runs/rso1-visible-clean-prefix-26900fdaac57-scoped/`.

## RSO2 visible refill bank placements

The [#797 placement profiles](../cpu.md#visible-refill-bank-placements)
passed all 112 visits in each reciprocal order on two independent direct
SC64 boots of the NTSC Expansion Pak console.

| Order | Selected ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `e89e98e6a369c7e299d0f421eb691eb6d93c8697d043660fd46a0bdc45632863` | `e3655286b655d97d56abcd4f886e68b1fc67215b92b98a0099eb6608c4a96e52` |
| Reverse | `0237a6cc71a5f70f9343c68c85e6458ee388b27e546489284d3c70a763537ae7` | `d016707ec3e4321c3db1c3a20f011c5d489f45da7cd5e91bfb4ba97bfa649fc9` |

The worker used the original `0x801ab820` body, demand `0x1bc1c0`,
victim `0x1be1c0`, and cold tail `0x1bcbb0`. Every visit opened at
DPC-relative phase 2. The opening brackets span +259…310 Count
from the halfline-192 edge. RI epoch ages span +239…3,247 Count.
Both observed BANK polarities were present in 50 of 56 cells forward
and 48 of 56 reverse. The signed comparisons below use intersecting
beam and refresh brackets and equal launch BANK within each
comparison. The archive retains the unmatched observations.

| All-clean records | Original split-page issue excess | Other region split-page issue excess | Other minus original issue excess in matched quartets |
| ---: | ---: | ---: | ---: |
| 2 | 0…+30 | 0…+23 | −30…0 |
| 8 | +76…+96 | +48…+63 | −31…−13 |
| 16 | +192…+239 | +111…+116 | −123…−81 |
| 32 | +415…+441 | +226…+259 | −206…−179 |

Each excess subtracts the same-origin empty-V control in Count.
The last column differences those excesses within four-way matches.
At 32 records, moving the scanout region removes 171…194 Count
from elapsed time through SYNC. The remaining matched delay through
SYNC at the relocated split origin is +239…+259 Count, consistent
with substantial service interference across the two address regions.
The fixture observes address placement and CPU timing. It cannot see
the internal open-row latch.

The one-row two-record cuts have zero visible issue excess. Their
unchanged cold tail adds +9…+11 Count at `0x1cea00` and +4…+7 at
`0x0dea00`. The shift reduces the matched issue-plus-tail excess
by 4…21 and 5…17 Count respectively. The first-record cuts in both
layouts have zero visible excess. These observations separate the
first extra wait from the CPU issue close. Mixed issue and tail
outcomes at the split-page two-record cut remain raw.

The existing #797:0x11 scope passed all 80 visits on the candidate
and the compact #797 Default preflight passed. The host suite ran
431 tests with 42 optional skips. The archived native comparison
was reproduced using the requested original decoder at `4227768a`.

The addressed request SHA-256 is
`1166fa91296a90cbf2a01a36054781ec4e8336cb4413a48fe99be7908bf4d5de`.
The ROMs, console packets, and matched contrasts are under
`Accu64Validation/runs/rso2-visible-refill-bank-1166fa91296a-scoped/`.

## RSO2 mirrored visible refill tap splits

The rebased #797 parameters `0x15` and `0x16` passed 120 visits
each on independent NTSC Expansion Pak SummerCart64 direct boots.
The #797:0x13 placement holdout passed all 112 visits. Compact
Default retained the exact 5,189 Count result from the passing
`8dccea6f` main receipt. The compact USB dispatch took 242.825 ms.

The demand, alias, and cold tail were at physical `0x1bc1c0`,
`0x1be1c0`, and `0x1bcbb0`. The installed first load and consumer
were at cached `0x801ab820` and `0x801ab87c`. The copied reader
and phase observer were reused. The shared guarded DPC origin starts
each sweep. The launch gate and stamps keep physical phase 2 and
bracket the halfline-192 +256 Count opening. The RI poll ends before
the primer and timed train, and the second RI sample follows the
ordered stamp. Default still uses its compact callback.

The table gives signed lower-tap minus higher-tap and one-row minus
higher-tap differences in visible-minus-empty excess. It includes
every quartet with intersecting VI and RI apertures, equal realized
CPU phase and a common prelaunch refresh BANK witness from the two
scored captures. Both orders contribute matched lower-versus-higher
quartets for both placements and both lengths.

| Placement | Records | Lower split issue / through SYNC (Count) | One row issue / through SYNC (Count) |
| --- | ---: | ---: | ---: |
| Same 1 MiB region | 8 | −33…−7 / −48…−8 | −47…−24 / −61…−24 |
| Same 1 MiB region | 16 | −116…−48 / −116…−63 | −124…−62 / −123…−76 |
| Other 1 MiB region | 8 | −14…+18 / −13…+18 | −35…+3 / −34…+3 |
| Other 1 MiB region | 16 | −11…+15 / −10…+15 | −46…−3 / −47…−3 |

The same-bank split direction affects the measured cost at both
prefix lengths. The other-bank lower-versus-higher differences
overlap zero. The CPU intervals support a tap-placement effect
under same-bank contention. The exact order and count of VI bus
requests remain unobserved.

In draft qualification, the faster other-bank one-row eight-record
visits took 548–550 Count at issue. A matched 577-Count control
shared the phase, opening and refresh brackets, RI readback, and
tail and SYNC durations. The difference appeared by the issue
stamp. The final grader uses the quiet baseline as the lower
bound with margin and keeps separate through-SYNC bands at the
16-record cut. Every retained visit receives its own checks.

The addressed request SHA-256 is
`33a6635c0f1357f6fbaa2ab20c5a7039d3ee9bceb362d3d6b39aa3e3a3b380c2`.
The unselected candidate ROM SHA-256 is
`9a8028a87c6a66eed52b26f2c86b189fab9bed4ad64f4c2c4348c32989f480ce`.
The archives retain the scoped ROMs, raw packets, matched
contrasts, the archived native-control replay, and build and
host checks under `Accu64Validation/runs/rso2-mirror-tap-split-33a6635c0f13-scoped/`.
[Fixture and decoder](../cpu.md#mirrored-visible-refill-tap-splits)

## RSO2 one-row launch window

The [compare-edge sweep](../cpu.md#one-row-refill-launch-sweep) passed
all 96 visits in each order on NTSC Expansion Pak hardware booted
directly from SummerCart64. The existing #797:0x15 passed all 120
visits, and compact Default again returned exactly 5,189 Count.
Both refresh BANK values were observed at the graded late cuts.

The fresh halfline-192 Cause brackets span 5 Count. The first load
at the nominal +256 cut follows the compare by +258…+265 Count
across the other-region one-row visits. The first-load interval
at +288 is +290…+297 Count. The old observer's brackets were about
45 Count wide. The fixture retains the RI transition separately.
An aggressive sweep of RI up to the compare once reached Cause
with IP2 already asserted. The final observer stops that MMIO
poll earlier and keeps a Count before the last clear Cause sample.

| Other-region one-row cut | 8 records, excess through SYNC | 16 records, excess through SYNC |
| ---: | ---: | ---: |
| +256 | +26…+42 | +85…+105 |
| +264 | +18…+56 | +78…+122 |
| +272 | +26…+50 | +113…+116 |
| +288 | +32…+53 | +98…+99 |

Each excess subtracts the same-origin empty-V interval in Count.
At +264, forward rows 42 and 43 share phase 2, BANK 1, and
intersecting opening and refresh ages. Issue takes 1,178 and 1,123
Count respectively, with another 26 and 37 Count through SYNC.
Those earlier arms remain observational. At +272 and +288 the
16-record interval from issue close through SYNC is 25–26 Count.
The +288 issue takes 1,154–1,156 Count. The ROM grades those late
witnesses along with the existing empty-window controls.

The combined ares and Mupen trials reproduce their archived forward
packets byte for byte. At +288 on the scored ROMs, the 16-record
through-SYNC excess is 23–26 Count low in ares and 14–25 Count low in
Mupen among quartets with a common opening and RI aperture, phase and
BANK. Each trial fails the ROM score in both visit orders with valid
fixture witnesses. The sweep localizes the persistent deficit to
measured launch regimes. Individual VI request timing and order
remain unobserved.

| Order | Scoped ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `6f10916942ed1f63ba131928b85df60212b80140a0016dbcdd48c28e64356faf` | `7ee970e18c82fdb8d0fd8946161d2510734bc53011819696303618160203be89` |
| Reverse | `1a5c21ac6e6bdab7ee61981a8c5f7a04d0cdcadfe40688e94c2d9a7272e1830f` | `57eefe1cc6031014206428fffa0f8018854d189d2713ddf6519ab317f90fdcc3` |

The addressed request SHA-256 is
`be451f8b4650e43342571d491498409356551ecbbe3a433f418c4be7e5334b5a`.
ROMs, original-console and native packets, and matched contrast
reports are under
`Accu64Validation/runs/rso2-one-row-launch-window-be451f8b4650-scoped/`.

## RSO2 one-row prefixes at late launch

The [one-row prefix sweep](../cpu.md#one-row-refill-prefixes-at-late-launch)
passed 128 visits per order on two independent direct SummerCart64
boots of the NTSC Expansion Pak console. The previous #797:0x17
launch-window holdout passed all 96 visits and the compact #797
Default preflight passed at 5,189 Count. The host suite ran 431
tests with 42 optional skips.

| #797 parameter | Scoped ROM SHA-256 | Console packet SHA-256 |
| --- | --- | --- |
| `0x19` | `6de87f26b289f619b229141d852bdb51e16a428ab2644d3c8b30305dc2d8c0b5` | `e43ee46157539e0b1888b1f902bcd035ca1decebc842b9051e0471a726e40363` |
| `0x1a` | `bd972a2cdff7e36ba9b525b9db528ca0776f2e63952ed3cc065c7751bdb96997` | `178b6c4457274c7788acc9f257f72d6b69433d78f382e9ef0f7b5839c02e3035` |

The origin, demand, alias and fixed tail are physical `0x0dea00`,
`0x1bc1c0`, `0x1be1c0` and `0x1bcbb0`. The body PCs are
`0x801ab820`, `0x801ab83c`, `0x801ab878` and `0x801ab87c`.
The observer brackets the same VI compare in five Count, and
the independent RI BANK brackets span 28…79 Count. Both observed
BANK values occur, and every first access uses DPC-relative phase 2
with age brackets of +274…281 or +290…297 Count. Empty V takes
`66 × records + 1` Count to issue close on both boots. Its cold
tail and SYNC intervals are 23 and 2 Count, respectively.

| Scheduled age and prefix | Visible issue excess | Visible tail excess | Visible excess through SYNC |
| --- | ---: | ---: | ---: |
| +272, 8 records | +48…+49 | 0…+1 | +48…+50 |
| +272, 9 records | +27…+61 | 0…+12 | +39…+62 |
| +272, 16 records | +91…+116 | 0…+1 | +92…+116 |
| +288, 8 records | +31…+33 | 0…+1 | +32…+33 |
| +288, 9 records | +42…+45 | 0 | +42…+45 |
| +288, 16 records | +98…+100 | 0…+1 | +98…+101 |

These contrasts subtract the same-length empty-V arm and share
DPC phase, beam and RI aperture, and launch BANK within each
comparison. At +272, the ninth-prefix delay can move between the
issue and tail intervals. The +288 terminal difference is already
present at issue close. Neither comparison requires reading an
intermediate point in the timed train.

The pinned ares `48ea86ab` and Mupen `364ab456` trials used
`N64_TRIAL_REFILL_HANDOFF=1` and `N64_TRIAL_VI_TAP_ORDER=1`.
Both reproduced their archived forward launch-window packets byte
for byte, then completed all 128 visits in both new orders with
valid witnesses and failed the established late timing checks.
The following residuals subtract the console's visible excess
from each trial's visible excess in matched four-way comparisons.

| Scheduled age and prefix | ares issue | ares tail | Mupen issue | Mupen tail |
| --- | ---: | ---: | ---: | ---: |
| +272, 6 records | −17…−1 | 0…+1 | −17…−2 | −1…+1 |
| +272, 16 records | −61…−34 | +12…+14 | −26…+1 | −1…0 |
| +288, 9 records | −4…0 | 0 | −2…0 | 0…+1 |
| +288, 16 records | −28…−24 | 0…+1 | −27…−14 | 0…+1 |

At +272, both trials are already early at the sixth issue close
in both orders. At the ninth cut in the forward order, ares is
36…37 Count early at issue close and spends 14 extra Count in
the tail. At +288, prefix 9 is close on both trials, while prefix
10 admits shortfalls through SYNC of up to 40 Count for ares and
39 for Mupen. The +288 16-record deficits through SYNC are
24…27 and 13…27 Count respectively. The matched SYNC residual
is zero through the sweep. The changes between consecutive
prefixes include gains and losses. The packets preserve where
those changes move between the issue and tail intervals.

The addressed request SHA-256 is
`a5981850fe2929ee6894b2d9dc4b69e4f530c79b4e0da99cd9880361da632fb6`.
The ROMs, raw packets, and matched prefix analyses are under
`Accu64Validation/runs/rso2-one-row-prefix-a5981850fe29-scoped/`.

## RSO2 one-row horizontal-end sweep

The [horizontal-end sweep](../cpu.md#one-row-refill-prefixes-with-shorter-horizontal-windows)
passed 128 visits per order on two independent SummerCart64 ROM-direct
boots of the NTSC Expansion Pak console. On the same build, #797:0x19
passed all 128 holdout visits and the #797 Default row matched 5,189
Count. The host suite ran 431 tests with 42 optional skips.

| #797 parameter | Scoped ROM SHA-256 | Console packet SHA-256 |
| --- | --- | --- |
| `0x1b` | `50b718ef6edbac1bbe79738c658b6b467fd8590095349111a8da210bccd2ca9d` | `f799a37a5c61786b6f928f29a09f3b148bf44adb4548c6f140ccb2aaff7ff7f9` |
| `0x1c` | `eca7f2a332b5430173762957c3b85e95d2f58cacf93af5484dfe5913719778f5` | `d2edb728dbe108223d79eef18ba1cc38e9067581c98bb7269956c09a3c5567a6` |

Both orders retain the preceding scope's phase-2 opening relative to
the guarded DPC origin. The first access is +274…281 or +290…297
Count from the fresh VI compare edge. All Cause brackets span five
Count. RI brackets span 28…79 Count, and both launch BANK values
occur. Every empty-V visit takes `66 × records + 1` Count to issue
close, 23 Count for the cold tail and 2 Count for SYNC.

These are signed wider-minus-narrower differences at the +272
six-record cut. Each comparison shares phase 2, overlapping
opening and RI brackets, and the observed launch BANK.

| Programmed width change | Boot and BANK | Issue close | Tail | Through SYNC |
| --- | --- | ---: | ---: | ---: |
| 60 → 64 | Both, 0 | +11…+12 | −1…0 | +10…+12 |
| 92 → 96 | Both, 0 | +15…+17 | −1…0 | +15…+16 |
| 92 → 96 | Forward, 1 | +15 | 0 | +15 |
| 92 → 96 | Reverse, 1 | +2 | −1 | +1 |

The 60 and 64 comparisons use the shared full-width empty-V
reference, which cancels. Width 96 has its own empty-V arm. The
80 → 96 comparison adds 17…18 Count at issue close in BANK 0,
with the reverse BANK 1 comparison at −1 Count. At five records,
width 48 already reduces the matched issue excess by 10…15 Count
relative to width 80. At two records, the issue excess is zero at
all sampled widths, with 4…9 Count already present in the cold
tail. The signed 80 → 96 differences at five records range from
−3 to +2 Count at issue close. This bounds where the extra delay
appears in the CPU path. The captures leave the number and precise
order of individual VI grants unresolved.

At seven and eight records, full width adds 20…49 and 27…50 Count
through SYNC, respectively. Up to 14 Count is in the seven-record
tail. The +288 six-record full-width issue excess ranges from +18
to +43 Count on each boot. The complete packet preserves the
four- and five-record shifted controls and the separate tail and
SYNC differences.

The pinned ares `48ea86ab` and Mupen `364ab456` trials retain all
visit guards in both orders. For the six-record +272 cut, their
native-minus-console issue-excess residuals at width 60 are
+9…+12 and +11…+13 Count, respectively. At width 96 they are
−14…0 and −14…+3 Count. Each comparison matches both the visible
and empty-V arms by opening and RI aperture and launch BANK.

The addressed request SHA-256 is
`c68cd08733b41d9e96c07f6413d052328ff1d8d9565cac1b9876f5eb254c23af`.
ROMs, packets and analyses are archived under
`Accu64Validation/runs/rso2-one-row-h-end-c68cd08733b4-scoped/`.

## RSO2 horizontal-end crossing witness

The rebased #797 parameters `0x1d` and `0x1e` passed 104 visits
each on independent NTSC Expansion Pak SummerCart64 direct boots.
The four-visit `0x1f` witness and the 128-visit `0x1b` holdout
passed. Compact Default retained its exact 5,189 Count verdict.

The CPU demand and VI origin stay at physical `0x1bc1c0` and
`0x0dea00`, with the same fixed code and cold tail as the H-end
sweep. The full and compact scopes both open at DPC-relative phase 2
from the fresh VI Cause compare edge at line 192 and the +272 Count
gate. The packet retains the opening triplet, Cause bracket, checked
H register, pre- and post-cut RI values, and the last prelaunch BANK
edge. The BANK observation occurs before the timed CPU train.
All odd widths were checked at their programmed readback.

The matched comparisons below subtract the individual empty-V
references. Each comparison shares realized CPU phase, overlapping VI
and RI apertures, and the same prelaunch BANK. The arithmetic is wider
minus narrower in Count.

| Records | Widths | Issue change | Through-SYNC change |
| ---: | --- | ---: | ---: |
| 6 | 60 → 64 | +7…+15 | +8…+15 |
| 6 | 61 → 62 | +9…+14 | +9…+14 |
| 6 | 93 → 94 | +14…+18 | +13…+18 |
| 8 | 92 → 94 | −3…+18 | −3…+18 |
| 8 | 94 → 96 | −20…+16 | −19…+17 |

Widths 60 and 61 took 403–406 Count at the six-record issue close,
and widths 62 through 64 took 413–418. The empty-V six-record
controls took 397 Count. The earlier qualification passes include
matched six-record comparisons at 93 → 94 with little or no increase.
The eight-record captures also include both near-ties and delayed
returns. The CPU measurements locate the first reproducible timing
step at 62 and show the later service change at 94. The exact
order of bus grants remains unresolved. The verdict scores each
applicable visible visit around 62 and keeps the later crossing
observational.

Both pinned native trials on the final compact ROM completed all
four visits with their data and setup checks passing. With
`N64_TRIAL_REFILL_HANDOFF=1` and `N64_TRIAL_VI_TAP_ORDER=1`,
ares `48ea86ab` and Mupen `364ab456` each measured 415 Count at
width 60, exceeding the guest's 401–408 Count band.

The addressed request SHA-256 is
`0753593a7ea5dcfa44e28eae9869439d1c162beee444819dcd87047820170ec8`.
The unselected rebased ROM SHA-256 is
`9da9a75db8b1cf893259d5e89d1ff46ad0fd0c55b56cd0a2d1cf33a00579699b`.
The scopes, native packets, build records, and checksums are under
`Accu64Validation/runs/rso2-h-end-threshold-0753593a7ea5-scoped/`.
[Fixture and decoder](../cpu.md#one-row-refill-h-end-thresholds)

## RSO2 translated horizontal windows

The rebased #797 parameters `0x20` and `0x21` each passed 120
visits on a cold NTSC Expansion Pak SummerCart64 direct boot.
The four-visit `0x1f` threshold holdout passed. Compact Default
measured exactly 5,189 Count.

The translated sweeps retain the previous CPU demand address
`0x1bc1c0`, VI origin `0x0dea00` and fixed worker and tail addresses.
The worker opens at DPC-relative phase 2 after the +272 Count gate
from the fresh line-192 Cause compare edge. All visits passed the
register readback, phase, data and tag checks. The raw packets
hold the CURRENT and Cause brackets, the prelaunch RI edge and
BANK, and the issue, tail and SYNC stamps.

The table pools the two rebased original-console orders. Each pair
shares realized phase, launch BANK and overlapping VI and RI ages.
The values are width 94 minus width 93 in Count for the visible visits.

| H start | Records | Issue | Tail | Through SYNC |
| ---: | ---: | ---: | ---: | ---: |
| 105 | 6 | +6…+32 | −1…+1 | +6…+31 |
| 106 | 6 | −1…+16 | −1…+1 | −1…+17 |
| 107 | 6 | −2…+17 | −1…0 | −3…+16 |
| 108 | 6 | +14…+19 | −1…+1 | +13…+18 |
| 109 | 6 | +12…+17 | −1…+1 | +12…+17 |
| 110 | 6 | −6…+32 | −1…0 | −6…+32 |
| 111 | 6 | +7…+14 | −1…+1 | +8…+13 |
| 107 | 8 | +15…+17 | −1…+1 | +15…+17 |
| 108 | 8 | −1…+14 | −1…+1 | −2…+13 |
| 109 | 8 | −3…+18 | 0 | −3…+18 |

The SYNC interval was two Count in all visits. The width-61 visible
control took 401 Count at H start 107, 403–404 at 108 and 404–406 at
109. Even the single-group control's issue varies with translation.
The earlier translated scouts include six-record near ties at 108
and 109 and an eight-record tie at 107. The guest scores the fixture
and empty-V controls. The measured apertures and boots leave the
visible timing observations without a deterministic bound.

Native runs with the pinned ares `593928e0` and Mupen `d27c018d`
source revisions used both exact rebased scope ROMs and default
runtime timing. All four scopes passed the guest checks. At H
start 108 with six records, the matched width step was −2…0 Count
in ares and −2…+16 in Mupen. At 111 both native ranges overlapped
the console's. The rebuilt ares executable has a different hash
from the earlier archive. It reproduced the earlier threshold
packets byte for byte. The rebuilt Mupen core and plugins matched
the earlier component hashes and also reproduced those packets.

The addressed request SHA-256 is
`e4b0471b4df9a56a07b701093b2be83643199a2665e95760734c12372e0ec85e`.
The unselected rebased ROM SHA-256 is
`bd4e3c97d71997b8daa0655463020cc665075691b05d133f759f6e5849f008da`.
Scopes, scout packets, native manifests and decoded edge brackets
are under `Accu64Validation/runs/rso2-third-group-phase-e4b0471b4df9-scoped/`.
[Fixture and decoder](../cpu.md#one-row-refill-under-translated-horizontal-windows)

## RSO2 first horizontal request

The [early prefix sweep](../cpu.md#first-horizontal-request-across-early-refill-prefixes)
passed 128 visits per order on two independent SummerCart64 ROM-direct
boots of the NTSC Expansion Pak console. The previous #797:0x20
translation passed all 120 visits on the same build. Compact Default
matched 5,189 Count. The host suite ran 431 tests with 42 optional skips.

| #797 parameter | Scoped ROM SHA-256 | Console packet SHA-256 |
| --- | --- | --- |
| `0x22` | `53df92c37a0a978829b8530dd46329fad5d1aac5a2a7230ed537887b215f2771` | `12da51cf569ba80c1a17b75524ddf35eac1a6cac5f0e2815282029d21612d8a9` |
| `0x23` | `9e306528ecb44bc1316af6082a696f0ff24835d4d2925666b0abb00f92249238` | `fe2246ad70047db9646e201dde7dc1187094351cc8a2ba54b251e8982b8f0188` |

The same generated worker, CPU demand `0x1bc1c0`, alias `0x1be1c0`,
cold probe `0x1bcbb0` and VI origin `0x0dea00` are used across the
H ranges. Every first access opens at DPC-relative phase 2 and
+274…281 Count from the line-192 Cause edge. The edge brackets
span five Count and the launch RI brackets span 42…79 Count. Both
launch BANK values occur. Empty V takes `66 × records + 1` Count
to issue close, followed by 23 Count in the tail and two in SYNC.
The full scopes use roughly 2.3 seconds in the guest and are on demand.

The rows below pool signed visible-minus-empty differences for width
61. Each pair comes from one boot with overlapping opening and RI
apertures, equal launch BANK and equal DPC-relative phase.

| H start | Two-record issue | Two-record tail | Three-record issue | Three-record tail | Six-record issue |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 105 | +15 | 0 | +4…+15 | 0…+1 | +4…+15 |
| 109 | 0 | +7…+9 | +7…+12 | 0…+1 | +9…+12 |
| 110 | 0 | +11…+15 | +2…+13 | 0…+1 | +12…+15 |
| 111 | 0 | 0 | +2 | 0 | +1 |

Width 29 matches empty V in issue, tail and SYNC at starts 105
and 110 at all three cuts. In matched four-way comparisons at the
two-record cut, moving start 109 → 110 adds 2…7 Count to the
cold tail. Moving 110 → 111 then removes 11…15 Count from it.
The three-record path keeps the seventh demand and places the
extra time before issue close at 110. It still contains three
demand loads after the two-record cut, so the data cannot locate
a particular grant among them. The differing six-record delays at
the same start in the width-93 holdout retain the additional
request as a separate source of delay. Visible arms are observational.

The ares rebuild of `99da6cd7` uses no trial flags and reproduced
the archived width-93/94 forward packet byte for byte. Both new
native packets passed all visit guards and matched 28/28 timing
cells per order. At width 61 and H start 110, ares has 0…14 and
12…15 Count of two-record tail excess in forward and reverse
order, respectively. Three-record issue excess reaches 0 in both
orders and extends to +13 in reverse. The six-record issue excess
is zero in both orders, 12…15 Count below the matched console
visits. The gap persists under the width-61 first-request control.

## RSO2 first horizontal request at fine launch

The two #797 launch orders, `0x24` and `0x25`, each passed all
120 visits on independent original NTSC Expansion Pak SummerCart64
direct boots. The 128-visit `0x22` holdout passed, and compact
Default measured exactly 5,189 Count.

The H start and width were 111 and 61. The CPU demand, alias and
cold tail remained at physical `0x1bc1c0`, `0x1be1c0` and
`0x1bcbb0`, with the same one-row VI origin `0x0dea00` and
fixed worker. Each visit retained the DPC origin and opening
triplet, the fresh line-192 Cause and CURRENT brackets, and the
launch BANK and RI edge. The H register readback and the data
and tag witnesses passed the guest checks. The empty-V issue was
`66 × records + 1` Count at phase 2 and one Count longer at
the tested odd phases. The matched contrasts subtract the
individual phase-specific empty-V controls.

| Launch gate, Count | DPC phase | Two-record tail excess, Count | Three-record issue excess, Count |
| ---: | ---: | ---: | ---: |
| +266 | 2 | 0 | +2, +3, +5 |
| +269 | 2 | 0 | +2 |
| +272 | 1 | 0 or +14…+16 | +2 or +15 |
| +272 | 2 | 0 or +14…+15 | +2 or +15 |
| +272 | 3 | 0 or +13…+16 | +2, +14, +15 |
| +275 | 2 | 0 or +12…+15 | +2, +13, +15 |
| +278 | 2 | +9…+15 | +12…+13 |

Each column uses matched visible and empty-V visits from the same
boot, gate, phase and BANK with overlapping VI and RI ages.
Two-record issue excess and both SYNC excesses were zero in all
matched pairs. The six-record center cut produced either +1
Count in issue and +1 in the tail, or +15 in issue and zero in
the tail. The three-record +2 outcome appeared from +266 through
+275 on the phase-2 grid. The +278 pairs had the longer issue
excess. The distinct outcomes within the grid leave the actual
transition inside the measured apertures unresolved.

For a common four-visit aperture in the reverse run at +272,
phase 2 and BANK 0, rows 28, 89, 32 and 93 share VI ages
274–277 and RI ages 256–267 Count. Three records add +2 to
issue and zero to the tail. Two records add zero to issue and
+14 to the tail. The same reverse order at +275 has a matched
BANK 0 set with VI ages 276–281 and RI ages 259–270. It shows
the same +2 in three-record issue and +13 in two-record tail.
The raw packets keep all four source rows and the decoded
contrasts retain their indices. The visible timing alternatives
remain observational.

Native ares `99da6cd7` and Mupen `756bcded` at baseline
settings both measured zero excess at +272 phase 2 for two and
three records. The `ca8f4041` and `ae93320a` experiments used
the archived first-data crossing, earlier VI edge, refill
handoff and tap spacing settings. Both recovered the +2
three-record excess at +269 and found the joint two-record tail
delay and three-record +2 outcome at phase 2 at +272 and +275.
At +278 the experiments produced +9…+15 Count of three-record
issue excess across the two engines, with no matched +2
case. All eight native scopes passed the fixture checks.

The request SHA-256 is
`cd03d9428c5efe43e20e8e5979a1ee5f38df98b69e0645299fca593097ce791e`.
The unselected ROM SHA-256 is
`86b3b8a283c1b203df972c6f2d9fa656cf97df8ccedebd564abe9c31ac0f3490`.
All raw apertures, native settings and signed excesses are under
`Accu64Validation/runs/rso2-first-group-launch-cd03d9428c5e-scoped/`.
[Fixture and decoder](../cpu.md#first-horizontal-request-across-finer-cpu-launches)

The addressed request SHA-256 is
`8b84bb5c72c8d5e458ef7e6ddcec853b17cd616fe4e3dd7e545f8fed9b0b3b34`.
The ROMs, packets, widths, and per-order signed comparisons are under
`Accu64Validation/runs/rso2-first-group-phase-8b84bb5c72c8-scoped/`.

### Resident load before an uncached bridge load

Accu64 #4005 (RBI1) passed three ROM-direct boots on the original NTSC
N64 with an Expansion Pak and the identified four-pad receiver at
`JY:STATE 900 900 900 900`. The scope used the same 512-byte EEPROM seed
as the earlier RHC1 qualification.

| Selector | Visits | Timed turns | ROM verdict | Guest runtime |
| --- | ---: | ---: | --- | ---: |
| 0, compact Default | 96 | 96 | Pass | 99.493 ms |
| 1, full forward | 1,368 | 3,192 | Pass | 772.667 ms |
| 2, full reverse | 1,368 | 3,192 | Pass | 759.267 ms |

The forward scout and both scored full sweeps agreed on every matched
turn's realized phase, CPU-clock span and transfer interval. The compact
scope matched the corresponding full visits. All requested openings
matched the guarded DPC Count origin. Both Count halves, cache tags,
operand readbacks and refresh endpoints were valid. The largest scored
probe window after refresh was paused was 1,662 Count (35.5 µs).

The neutral resident LW had exactly the same span as the independent
ALU at each phase on all four ports. The adjacent true-base and
same-destination controls added one CPU clock before bridge issue.
Applying the next phase's service time gave the observed total.
A one-instruction spacer removed the penalty, the independent
consumer saved one clock, and each ring transfer took 30 CPU clocks.
Independent first-instruction LD matched LW when followed by the same
RDRAM operation. The aligned uncached LD had its own service table.

The archived RHC1 refresh-off replay gave these absolute CPU-clock
spans. This comparison uses the supplied a140 and m139 captures from
RHC1 and the forward and reverse original-hardware RHC1 receipts.

| RHC1 turns | NTSC N64 | ares a140 | Mupen m139 |
| ---: | ---: | ---: | ---: |
| 1 | 75–76 | 76–78 | 75–76 |
| 2 | 122–123 | 124–126 | 122–123 |
| 4 | 215–216 | 220–222 | 215–216 |
| 256 | 11,934–11,939 | 12,316–12,318 | 11,933–11,934 |

Both native forward RBI1 captures completed all 1,368 visits with
valid readbacks and phase witnesses. For the independent resident LW
followed by the RI_REFRESH LW and SRL, the N64 and m139 took
31, 32, 31, 31, 32, 31 clocks by opening phase. The a140 rebuild took
33, 32, 32, 33, 32, 32 clocks, exactly its adjacent dependent
sequence. One spacer restored the independent timing on a140. The
independent ALU control matched the N64 on both engines. Four adjacent
independent LW turns took 215–216 clocks on the N64 and m139 and
220–222 on a140, reproducing the RHC1 gap with the isolated pair.

m139 reproduced the independent LW but missed the true-base and
same-destination interlocks. Both engines missed the original aligned
uncached LD timings. The drained LD span with a dependent SRL was
43–44 clocks on the N64, 42 on a140 and 29 on m139. The m139 runtime
components and packet runner matched the archived hashes. The a140
executable was rebuilt from the same source tree and its executable
hash differs from the archived binary.

The addressed request SHA-256 is
`2d7b31f608cd16ed5eb090407aa2d8be038ba7978db06a2a500cab368264ed90`.
The unselected scoped ROM SHA-256 is
`8ecb434c54816b31ac9fbd881b118cbec73c34725dd33497839f55da1d5598e5`.
The ROMs, packets, phase tables and RHC1 replay output are under
`Accu64Validation/runs/resident-to-bridge-interlock-2d7b31f608cd-scoped/`.
[Fixture and decoder](../cpu.md#resident-load-before-an-uncached-bridge-load)

## RCR1 DPC-phased RCP register read classes

RCR1 uses the fixed #4005 LW site at `0x802861c0` and its
adjacent slot at `0x802861c4`. The calibrated DPC origin,
exterior Count halves, rising BANK edge, and disabled RI
echoes are retained independently of the tested register.
The opening and closing Count triples sit within the
measured refresh-off bracket on every scored visit.
Two independent direct-SC64 NTSC boots passed 300 visits
each and reproduced all reciprocal clocks. Compact selector
`0x09` reproduced all 100 visits at phases 0 and 3. The
enclosing worker windows were 694–913 Count on the full
captures, including the untimed worker entry and return.

The console results below are signed CPU clocks for
phases 0, 1 and 2 of the opening tap. The pattern repeats
at phases 3, 4 and 5. The three-NOP sham is four clocks.

| Register class | First LW minus sham | Second LW minus sham | Dependent SRL minus NOP at either slot |
| --- | --- | --- | --- |
| MI_VERSION | +11 / +10 / +11 | +10 / +11 / +11 | +1 |
| VI_CONTROL, WIDTH, CURRENT | +22 / +21 / +21 | +21 / +21 / +22 | +1 |
| AI_LEN, AI_STATUS, SP_PC, both semaphore states, PI_STATUS | +22 / +21 / +21 | +21 / +21 / +22 | +1 |

Moving LW by one opcode slot rotates its vector by one CPU
clock. The two semaphore values give the same timing and
the after-read latch verifies the side effect in both cases.
All phase-by-phase timing expectations are independent of
the observed values.

The initial fast-period scout passed all functional and
window guards and showed eight timings above these vectors.
The same warmed body passes all 300 timings after the shared
guard settles the NTSC horizontal period before acquiring
BANK. This control changes both the period and its settling
sequence. The first scout remains in the archive.

The unchanged neutral `a564`, `m564`, `a575`, and `m575`
receipts each match all 1,632 timings in the older RBI1 branch
control. In the archived VCP1 compact control, the same builds
give 21 clocks in all 72 matched first-slot VI read contrasts
against 22 on the console. The independently anchored RCR1
VI vectors match across both baseline and trial builds. The
one-clock VCP1 difference is consistent with a different
opening phase. The earlier VCP1 packet does not independently
identify the DPC phase, so the cause within that aperture
remains unresolved.

The baseline builds diverge in the additional AI and SP reads.
Their constant arrival or consumer costs cannot be recovered
by a common phase rotation. The two trial builds reproduce
the console vectors across both slots and all six openings.
The baseline Ares and Mupen match 180 and 204 of 300 clocks
respectively in each traversal. Both pass the value, semaphore
and aperture checks. Ares's AI and SP windows are one to
three clocks early. Mupen's AI windows differ by −1…+1 and its
SP windows are one to three clocks late. Both trial builds
pass the complete 300-visit timing grade in each order.

The same candidate reproduces the original 222-visit RBI1
Default path, all 1,632 timings in its forward return-branch
scope, and all 72 first-slot contrasts in the 312-visit VCP1
Default control.

The exact scoped ROMs, raw packets, decoder, line-period
control, and pinned native evidence are in
`Accu64Validation/runs/rcp-read-class-phase-e26ea8110543-scoped/`.
The addressed request SHA-256 is
`e26ea8110543af32edb6802b3ff8c939728bbbfbed32c87026430e792764393a`.

[Fixture and decoder](../cpu.md#rcp-register-read-classes)

## IWR1 Watch entry and return from SP IMEM

Two independent NTSC direct-SC64 boots passed the complete 38-visit matrix
in #4058, selector `0` in forward order and selector `1` in reciprocal
order with a one-opcode stagger. A byte-matched rebuild of Mupen m529
passed both exact cartridges. Each ROM reported a passing result and all
Watch, data, publication, and restoration guards passed. Timing is in CP0
Count.

| Matched arm and segment | Console | Mupen m529 | Console minus Mupen |
| --- | ---: | ---: | ---: |
| IMEM `LW`, register closing slot, pre to Watch entry | 3 | 1 | +2 |
| IMEM `LW`, register closing slot, leave to marker | 47 | 47 | 0 |
| IMEM `SW`, register closing slot, leave through reissue to marker | 62 | 62 | 0 |
| IMEM, uncached closing slot, leave to marker | 51–52 | 50 | +1 to +2 |
| IMEM, uncached closing slot, leave through reissue to marker | 66–67 | 65 | +1 to +2 |
| IMEM two-hit, 8 spacings, first leave to second entry | 159 | 141 | +18 |
| IMEM two-hit, 34 spacings, first leave to second entry | 549–550 | 531 | +18 to +19 |
| Cached two-hit, 8 and 34 spacings, first leave to second entry | 10 / 23 | 8 / 21 | +2 / +2 |

The two-hit IMEM gap changes by at most one Count when the train grows by
26 instructions. The same-residue DPC comparisons include both
34-spacing IMEM visits and the single-hit register-slot rows shown above.
The absolute RI brackets and DPC Count residues are retained per visit.
The opening samples leave the two CPU-clock halves of Count unresolved.
The isolated return bracket includes the closing store and `SYNC`, and
its backing guard is read after the resumed marker. This leaves the exact
store visibility edge unresolved. No PIF or SI transactions execute inside
this fixture.

The initial scout passed the private row guards on both boots and failed
the outer ROM verdict in refresh cleanup. Ending the shared refresh
guard before restoring the saved VI timing removed the sweep timeout.
The original packets and outer failures are archived. The decoder now
requires the outer ROM verdict for `--check`.

[Fixture and result interpretation](../cpu.md#watch-entry-and-eret-return-from-sp-imem) · [Validation archive](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-watch-return-brackets-f30f0b9b100d-scoped/README.md>)

### IWR1 Watch timing grade and closing-store gap

A successor to the observational packet grades adjacent Watch entry at
3 Count and the original uncached-closing two-hit brackets at 159–160
and 549–550 Count from IMEM, and 10 and 23 Count from cached RDRAM.
The foreground gap sweep grades 3, 18, 33 and 48 Count for IMEM and the
corresponding cached brackets of 3, 3–4, 4 and 4–5 Count, covering the
two Count halves. One original-console scout measured 160 Count in the
short IMEM train, with all guards passing. The provisional grade had
allowed only 159. The final two-value band covers the earlier captures
and that opening.

Selectors 0–7 passed all 340 visits on eight independent cold direct-SC64
boots. The launch stamps cover all six measured CPU/RCP phases across
the matrix. The scoped archive retains each row's Count opening,
launch-half witness, RI edge, data and verdict. The earlier Mupen m529
failed all 28 adjacent entries and four original two-hit checks on
selector 0, and all 44 entry grades on selector 2. The corrected m534
passed both exact ROMs.

| Closing NOPs | Uncached minus register, direct return | Uncached minus register, two-hit short | Uncached minus register, two-hit long |
| ---: | ---: | ---: | ---: |
| 0 | +4 to +5 | +4 | +4 to +5 |
| 2 | +3 | +3 | +3 |
| 4 | +3 | +2 | +2 |
| 8 | 0 | 0 | 0 |

These signed Count contrasts pair arms in the same selector at equal
measured launch phase and opening DPC Count residue. Direct return
ends at the first resumed Count. The two-hit train ends at the second
Watch entry after the reissued store. Cached-hit closing matches the
register slot in every available phase-matched pair. The two-hit
uncached-store effect has decayed to zero by eight extra NOPs even
though Watch entry still costs 3 Count. Both phases of the preceding
launch stamp are measured. The first-leave Count half and the precise
write handoff edge remain unresolved. The padded-return contrasts are
observational.

[Scoped ROMs, packets and signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-watch-timing-grade-89fcec3d834d-scoped/README.md>)

### IWP1 portable BANK crossing

Two reciprocal direct-SC64 boots passed all 840 visits apiece for #4058
selectors `8` and `9`. The unchanged `2` holdout passed 44 visits.
At matching guarded launch and measured closing phases, the register
slot moves the first resumed IMEM Count from 52–53 to 90–93 Count
between the programmed `−232` and `−64` offsets. The paired increase is
+37…+39 forward and +39…+40 reverse. The hot jump and ERET controls
move 0 Count in both directions. The two-hit IMEM visitor independently
moves +38…+40 and +36…+41 Count with a register-held closing stamp.

This reproduces the large near-edge step before the first resumed IMEM
Count without the uncached closing store or a second exception. The
uncached store still changes the absolute IMEM bracket. The raw BANK
intervals straddle the near edge in some phases and do not identify the
internal grant. The six retained warm packets bound the original fetch
between the closing and second-vector stamps. Their absolute warm
acquisition timing remains unresolved.

[ROMs, independent packets, matched contrasts and prior warm fit](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-reissue-to-first-service-384dc51dcb25-scoped/README.md>)

## CRF1 Count forwarding across redirects

#4068 passed 144 exact visits per independent forward and reciprocal
direct-SC64 boot. All timing tuples match phase for phase. The unselected
Default dispatch uses the forward matrix and passed in 76.308 ms.

The immediate Count copy is 14–15 Count earlier than the later register
value with either halted SP target. The cache control displaces only the
successor line and moves the later copy by 25–26 Count while preserving
the immediate copy. The enclosing penalty is 50–51 CPU clocks.
The independent first ALU preserves its sentinel. The one-gap copy
always agrees with the architectural value in its own visit.

The same scorer and exact result function accept both physical packets.
Changing only the immediate copy to the final word rejects 42 of 48
visits. Changing the one-gap copy to the early bypass rejects 36 of 48.
The rounded words agree in the other relevant visits. Giving SP code
the cached Count publication rejects 72 of 72 visits. Replacing a
displaced successor's entire timing with the warm tuple rejects 36
of 36. Keeping service fixed at the phase-zero span rejects 82 of 126
relevant visits. The shared guarded DPC and RI observations qualify
the exact tuples within the sampled window. Internal grant and GPR
writeback clocks remain unobserved.

[Exact ROMs, raw packets and negative replay](</Volumes/TAS-Mini External/Accu64Validation/runs/count-redirect-forwarding-03bd6a64bc1e-scoped/README.md>)

## STD1 SP target dependency and entry phase

#4069 passed all 162 exact visits on each of two reciprocal cold
direct-SC64 boots. The unselected Default row ran the same forward
matrix in 78.510 ms. Parent #4068 selector `0` passed and preserved
all 144 exact timing tuples.

For cached-to-IMEM redirects, OR with either source field and ADDIU
share the immediate/late Count tuples. Changing only the target from
`0xa400181c` to `0xa4001800`, or adding a cached NOP before the same
JR with the launch compensated, preserves every normalized tuple.
The independent first ALU and constant WAW have the same target
stamp and enclosing clocks. The WAW retains `0x6c2d`. The one-gap
copy reads its own later register value.

At phase 2 the immediate copy is 16 Count. At phase 5 the late
register reads 31 Count. Both phase spans are 183 CPU clocks.
The ROM's forwarded and late checks separately reject the historical
one-Count-short results in all four applicable OR visits per boot,
with the correct enclosing and target readings intact. The enclosing
check rejects an unconditional extra clock in all 162 visits.
Counterexamples for the swapped operand, ADDIU, WAW, gap, offset and
spacer also reach the final result. The initial port response and
internal writeback clocks remain unresolved.

[Exact ROMs, phase comparisons and negative verdicts](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-target-dependency-605899aa2a52-scoped/README.md>)

### STS1 posted-store SP response shift

#4069 selectors `0` and `1` passed all 240 visits per cold
NTSC Expansion Pak direct-SC64 boot. The standalone `2` and `3`
passed all 78 visits each. Compact Default passed in 91.690 ms
and uses the same combined forward grade. The #4068 holdout
passed all 144 visits.

The independent scouts tried six store distances in both orders.
With the DMEM store immediately before the warmed cached JR,
the warm target tuple is unchanged at all six phases. The IMEM
span grows by three CPU clocks at phases 0, 1, 3 and 4 and by
six at phases 2 and 5. The third target stamp advances in every
phase. The compensated DPC phase and BANK enclosure therefore
support a supply contrast after the common prefix. A fixed
extra prefix stall would also affect the warm target controls.

At phase 2 the immediate copy moves from +16 to +18 Count,
while the third target stamp moves from +75 to +78. At phase 5
the immediate late word is one Count ahead of the independent
late word without the store and matches it with the store.
With the store that difference instead occurs at phases 0 and 1.
The unposted XOR reproduces the original immediate OR tuple
at all six phases. The ROM grades these words and the complete
timestamp tuple independently.

Both m778 and a780 fail the new guest checks in both orders.
The posted phase-2 immediate OR spans 186 CPU clocks on both
engines and 189 on hardware. Its normalized copy is +17 Count
on both engines and +18 on hardware. Both also fail at least
one XOR check. Isolated scorer replay rejects the early-response,
prefix-stall, phase-locked operand and late-register, one-gap,
XOR, dropped-store and third-stamp counterexamples.

[ROMs, phase sweeps, native receipts and scorer challenges](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-target-response-shift-a8a11addb744-scoped/README.md>)

### STS1 operand release distance

The original console passed both 312-visit six-slot matrices, both
180-visit release matrices, both 324-visit combined matrices and both
78-visit original STS1 scopes. The #4068 holdout reproduced all 144
archived phase-matched tuples. The unselected ROM ran compact #4069
in 93.926 ms. The guarded DPC Count origin and the opening triplet
identify all six launch phases. The BANK brackets overlap at each
compensated phase, including between the six- and twelve-slot
prefixes at the 36 matched distance-six and NOP visits in each order.

At DMEM store distance four, phases 0 and 1 keep their independent
span and increase the immediate copy from 16 to 17 Count. Phases 3
and 4 show the residual in the late words. At distance five the
corresponding pair is phases 1 and 4. Distance six gives the NOP tuple
in both execution banks. The distance-one IMEM store gives more delay
to both code banks. The normalized IMEM tuples still differ from NOP
at distance nine and agree at every tested phase from ten through twelve.

Replaying the guest scorer rejects a NOP operand at 16 of 36 equal-span
DMEM visits in the six-slot matrix and six of 16 in Default. Swapping
DMEM and IMEM store timing rejects 288/288 compared six-slot visits,
80/168 release visits and 24/24 Default visits. An IMEM release by
six slots rejects 40/84 release visits and 6/24 Default visits. At
IMEM distance nine, phase 1, both retained emulators report a copy of
16 Count instead of the original console's 17 with the same span,
late and third stamps. Both fail the guest forwarding check there
and pass the distance-ten counterpart. The guest grades each qualified
tuple exactly. The common BANK age is bounded and the absolute epoch
and internal arbiter interpretation remain observational.

[Exact ROMs, raw captures, and final-verdict replays](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-operand-release-distance-5cfe6413a235-scoped/README.md>)

## SRW1 phase-matched CPU read-to-store handback

[#4062 SRW1](../cpu.md#cpu-read-to-store-handback) passed all 1,800
visits in each reciprocal direct SummerCart64 NTSC Expansion Pak
cold boot. All 1,800 per-arm durations agree between orders.
The two earlier scouts produced the same timing matrix. The fixed
cached caller gates on a guarded DPC Count origin, realizes all six
launch residues, and checks the opening and closing Count halves.
The opening brackets start at least 570 Count after the sampled
rising RI BANK and the last tap is at most 701 Count after it.
Both readbacks, the settled SW with four surrounding guards
and the unchanged neighbor, the two primers, and the 15 instruction
cache tags are checked in the ROM.

The 540-visit compact packet passed with the same per-arm durations
as the corresponding full-sweep visits. Its 144 matched contrasts
are all zero. The separate unselected Default dispatch passed in
151.149 ms from the host command to the completed row. The
opposite-direction #4061/1 SWR1 holdout passed all 1,860 visits.

The isolated MI_VERSION load adds 10 or 11 CPU clocks. The isolated
halted SP_STATUS load adds 21 or 22. The ROM uses each measured
penalty to choose the ALU control at the inferred store issue
residue and checks overlap of the projected BANK age brackets.
At a zero initial gap, the measured first-read launches reach
store residues 0, 1, 3, and 4. Gaps one and two cover the other
residues. The packet retains every launch that maps to a shared
store residue. Comparing at the opening residue alone would
give 108 spurious one-clock differences across the 240 early
quartets in each sweep.

| Store sink | Immediate witness excess by store RCP phase 0 / 1 / 2 | Witness after 48 ALUs |
| --- | --- | ---: |
| RDRAM | +14 / +15 / +15 | 0 |
| DMEM | +8 / +9 / +9 | 0 |

The table gives the SW-induced increase in its independent
MI_VERSION witness span, in CPU clocks. The four-arm interaction
after subtracting that increase is exactly zero for both first
reads, both store sinks, all sampled gaps, and both witness
placements. All 480 contrasts match in each sweep, including
the zero-gap visits. At these openings the CPU-visible intervals
add without a measurable extra delay. The two Count triplets
bound the total CPU span, leaving individual SysAD transitions
and any offsetting internal delays unresolved.
[VR4300 User’s Manual §12.7.3](https://hack64.net/docs/VR43XX.pdf#page=323)

On both exact selector ROMs, ares a646 and Mupen64Plus m646 also
give zero in every matched quartet and clear all fixture guards.
Ares measures the immediate DMEM witness 4–6 clocks early in
180 arms per traversal. Mupen64Plus measures it four clocks
early on DMEM and 1–2 early on RDRAM, for 360 arms per
traversal. These differences are in the store-to-witness cost
and trigger the ROM's absolute timing check. The ares executable
and Mupen64Plus runtime components match the archived digests.
The Mupen replay manifest describes the runtime package because
the archived source payload is separate from the executable bundle.

[ROMs, captures and analysis](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-read-write-handback-45b7163d1305-scoped/README.md>)

## SRC1 clean fill and SP DMA competition

[#4092–#4094](../cpu.md#sp-dma-competition-with-a-clean-d-cache-fill)
use the NTSC original console, Expansion Pak and SummerCart64 ROM-direct
boot. At launch phases 0, 1 and 2, the RSP release aperture precedes
the CPU demand opening by 95, 96 and 96 CPU clocks. That separation
repeats in the second half of the six-phase schedule. The matching
RI BANK brackets and the two Count triplets are part of every
scored visit.

| CPU cut without DMA | Clean fill | Resident hit |
| --- | --- | --- |
| First dependent use | 46 clocks | 13 clocks |
| Independent MI_VERSION | 59, 58 and 59 clocks | 24 clocks |
| Dependent LW of the next word in the line | 49 clocks | 14 clocks |

Moving the RSP's `SP_RD_LEN` launch slot from 40 to 41 introduces
one or two clocks of CPU delay. The delay grows with each later offer
through slot 51, then disappears at slot 52. At slot 48 it is 12 CPU
clocks at all three cuts, for all four demanded words, in both bank
placements. The independent MI_VERSION read rounds the odd-slot
increments at a different CPU/RCP residue. The resident controls
show zero excess.

With the CPU parked, the last busy SP tap is 15. The SP tap remains
15 at launch slots 48 and 51 while the CPU is delayed. Beginning
at slot 52, the CPU interval equals its isolated interval while the
SP tap is delayed. At slot 56 the last busy tap is 23. That tap
moves one slot earlier for each later offer through slot 63, when
tap 16 is still busy. Slot 64 sees the isolated result again. This
establishes two directions of competition in the fixture. The
first-use, dependent-word and MI observations constrain elapsed
software-visible timing. They leave the individual SysAD return
edges and the handback waveform unresolved.

The complete #4092, #4093 and #4094 scopes exercise 696, 1,392
and 1,416 visits per traversal. Replay of the production grader
rejects omitting the write-side competition on 192 first-use and
384 successor visits per order. It rejects omitting the first
word's delay on 84 first-use visits and assuming all disjoint-bank
offers are independent on 96 first-use and 192 successor visits.
The separate SP sample checks both sides of the busy boundary.
Its scorer rejects removing the late SP delay on 276 observations
and moving the last busy tap one slot earlier on 144 observations,
in each order.

The unselected Default rows reproduce 40, 80 and 32 compact
visits. Direct hardware dispatch took 91.960 ms for #4092,
105.302 ms for #4093, and 92.039 ms for #4094. Both existing
#4062 fill selectors reproduce all 1,944 archived clocks and
payloads in their respective orders.

The same-ROM native runs completed every visit and reached the
timing verdict. Archived ares `34992ed8` rejected 252 first-use,
504 successor and 224 endpoint visits. The installed pinned
Mupen64Plus bundle rejected 240, 480 and 486. At the phase-zero
same-row slot-56 endpoint, ares already reported clear at tap 23.
The installed Mupen64Plus still reported busy at tap 24.

## SDR1 SP post publication by DMA direction

[#4106](../cpu.md#sp-post-publication-with-dma-in-either-direction)
uses the SDP1 offer and post PCs on the original NTSC Expansion
Pak console. The guarded DPC Count origin and both timestamp
triplets resolve each opening residue. A rising RI BANK bracket
qualifies the opening at the requested cached runway. The first
slot has the SDP1 offer-age bracket of runway plus 12–18 CPU
clocks. The terminal SP and DRAM cursors, every transfer word,
and the SP and RAM guard windows qualify the programmed direction.
The separate BUSY visits issue only the status load at the
selected cut.

| Transfer | First changed plain-pair runway | All plain and gap pairs publish both | Last BUSY at first slot | Last BUSY at third slot | First RAM-gap pair by residue |
| --- | ---: | ---: | --- | --- | --- |
| RAM→SP, 320 bytes | 76 | 84 | 82, 82, 82 | 80, 80, 80 | 40, 40, 40 |
| SP→RAM, 320 bytes | 56 | 64 | 62, 64, 62 | 60, 60, 62 | 34, 34, 34 |
| RAM→SP, 512 bytes | 116 | 124 | 122, 124, 122 | 120, 120, 122 | 68, 68, 70 |
| SP→RAM, 512 bytes | 96 | 104 | 102, 102, 102 | 100, 100, 100 | 62, 60, 62 |

Early in a live transfer every DD, DI, ID and II pair publishes
the second data at the second address, in both directions.
Every single-post control publishes its word. At a 56-clock
runway the 320-byte outward transfer reaches address/data mixing
while the 512-byte outward transfer still has the original
last-write-only behavior. The long transfer moves the first
publication change 40 clocks later, and changing direction
moves that change 20 clocks earlier. The phase-resolved post
and BUSY maps account for the observed differences between
the configurations around their own release edges.

An intervening RAM store changes publication from last-only
to both words earlier than the plain or NOP-gap release.
The RAM-store threshold also moves with the direction and
length. This behavior occurs even when the DMA is reading
SP memory and writing RDRAM. The comparison constrains
publication during shared SP DMA activity. It leaves the
internal queue or latch location unresolved.

The 234-visit Default scope rejects the publish-both model
on 132 visits, including 16 early outward pairs when the
counterexample is limited to that window. Pairing the short
release aperture with a long transfer fails 57 visits.
Borrowing the inward map for outward DMA fails 53. Erasing
the IMEM neighbor update and the RAM-gap effect each fails
10 visits. The payload and guard checks reject corruption in
each of the 220 active Default transfers.

The 320-byte configurations each passed 1,134 visits per
order. The 512-byte configurations each passed 1,140. The
reciprocal visits match in clocks, status and data, and the
234 compact visits match the full-sweep controls. The unselected
Default path passed in 188.401 and 195.669 ms on two console
boots. The existing #4103 `0/1/4` and #4098–#4100 SIP1
holdouts reproduced their archived timing and word checks.

Both native bundles from the request reproduce the archived
#4103 control packet byte for byte. On the new Default scope,
ares `433518f8` and Mupen64Plus `29e1d250` each fail 132
post results. They also miss nine and five outward BUSY taps,
respectively, with the transferred words and guards correct.

## MRR1 MI local read reply cadence

[#4089–#4091 MRR1](../cpu.md#mi-local-read-reply-cadence)
used the original NTSC console and SummerCart64 direct boot.
Each reciprocal traversal covers 120 train visits, 24
consumer visits, and 192 endpoint visits. All six opening
residues and both Count halves are realized. The cached
caller uses the same guarded DPC Count origin, rising RI BANK
bracket, stopped VI, and row primers as SRW1. The same checks
apply to the unselected Default path.

The separate Default menu preflights took 77.652 ms for #4089,
73.059 ms for #4090, and 100.261 ms for #4091. The scoped
guest runs took about 105 ms in total across the three rows.
Their openings bracket 1,140–1,241 CPU clocks after BANK and
the latest closing bracket ends at 703 Count ticks. The new
rows required moving the test overlay base by one I-cache
span. The #1471 cache-zero origin holdout passed all 144
visits at its original physical placements.

The independent train spans 108 clocks with four shams. Its
first demand adds 11 / 10 / 11 clocks by opening residue
modulo three. Across all tested spacings, each further word
takes 11 / 11 / 10 clocks by its projected issue residue.
At gap zero the two independent reads take 130 / 129 / 130
clocks by opening residue. Immediate consumption of the second
word makes the span 131 / 130 / 131 clocks, matching all six
visits of the #4062/03 sham pair. Using the first word
immediately for the second address adds 1 / 1 / 2 clocks over
its matched independent pair.

Changing the last demand from MI_VERSION to SP_STATUS changes
the span by 11 / 11 / 10 clocks by projected final-demand
residue, including isolated SP_STATUS and prefixes of one
through three MI_VERSION reads. This is the phase-conditioned
difference between the two isolated register costs. The ROM
scores the two consumer contrasts and the endpoint contrast
separately from the independent train's absolute spans and
successive-length differences. The bank reference admits
bounded opening ages. The Count triplets resolve the end-to-end
CPU clocks exactly. The timing of individual SysAD signals
remains observational.

Replaying the C scorer rejects the archived two-clock residual
at the adjacent opening residue in two of two visits per
traversal. It rejects an accumulated two-clock reply error
and a missing later-word cost in 72 of 72 visits each. A
flat eleven-clock word cost fails in 52 of 96 nonempty
visits. Removing the consumer cost fails in all 12 paired
visits. Adding a cross-endpoint clock fails in all 72 prefixed
comparisons. Using only the opening phase for the isolated
endpoint delta fails in 18 of those comparisons.

The archived original-ROM replays reproduce four two-clock
misses in Mupen64Plus m952 and ten one- or two-clock misses
in ares a952 per SRW1/03 or /04 traversal. The raw captures
and the C-scorer replays are archived with the scoped ROM.
The built candidate also reproduces every archived absolute
span and guarded result in the 1,944-visit SRW1/03 holdout.
The archive is `Accu64Validation/runs/mi-local-read-reply-cadence-120df149f38a-scoped/`.

## SWP1 paired-store read admission

[#4061 selectors 07–0a](../cpu.md#paired-stores-and-cpu-read-admission)
keep the two SW slots adjacent and the two aligned 64-bit
destinations distinct. The DPC-relative Count triplets validate
all six opening residues. The saved rising RI BANK bracket
matches the empty, two single-store and paired arms. The nine
timed I-cache lines, read data, row primers, both destination
words and the guards in both sinks pass the guest checks.
The compact Default path continues to use the original SWR1
single-store worker. Its raw compact capture passed all 810 visits
and retained all six guarded Count openings. That guest run took
155.128 ms. The unselected Default dispatch passed with a
USB command-to-row time of 200.787 ms. The #4061/5 holdout passed
all 1,860 visits and reproduced the archived SP_STATUS span matrix.

Each full paired sweep takes 496–499 ms in the guest. A subset
covering all four route classes at gap zero and a drained gap,
with all six phases and the factorial controls, would require
576 visits. Waiting for a fresh rising BANK on each visit
would add at least 73 ms to the existing compact row. The paired
sweeps therefore use explicit selectors.

The initial nine-gap pilots established the occupied floors
and showed that 48 cached ALUs were sufficient for the quiet
control. Four direct SummerCart64 NTSC Expansion Pak cold boots
passed 3,024 visits each. Reciprocal orders agree on every span,
and all 504 read-port contrasts per sweep have intersecting
BANK brackets. The dense grids include the first zero and the
preceding clock for both successors, every route and every
opening residue. All ALU-successor arms take 59 clocks with
either, both, or no stores. The two Count halves agree.
The table shows the first zero of the pair's read-minus-ALU excess after
subtracting the corresponding empty-train excess.

| First → second sink | Zero-gap excess, MI_VERSION / SP_STATUS | MI_VERSION first zero by RCP phase | SP_STATUS first zero by RCP phase |
| --- | ---: | --- | --- |
| DMEM → DMEM | 18 / 15 | 18 / 18 / 17 | 15 / 15 / 14 |
| DMEM → RDRAM | 24 / 21 | 24 / 24 / 23 | 21 / 21 / 20 |
| RDRAM → DMEM | 24 / 21 | 24 / 24 / 23 | 21 / 21 / 20 |
| RDRAM → RDRAM | 30 / 27 | 30 / 30 / 29 | 27 / 27 / 26 |

The zero-gap measurements use CPU clocks.
The first-zero columns count cached ALUs after the second slot.
With the later sink held fixed, switching the earlier SW from
DMEM to RDRAM adds six clocks to the zero-gap read admission
cost on both ports. The reciprocal mixed orders give identical
paired spans at common gaps. The SP_STATUS first zero precedes
MI_VERSION by three slots at every phase. A three-slot
translation leaves one-clock residuals in parts of the occupied
curves, where the isolated read depends on the successor phase.
Of the 324 comparable translated cells per traversal, 192 agree
and 66 each differ by +1 and −1 clock.
The enclosing CPU timing leaves the outgoing command and
data-bus handback edges unresolved.
[VR4300 User’s Manual §§12.6–12.8](https://hack64.net/docs/VR43XX.pdf#page=307)

Ares a649 and Mupen64Plus m648 reproduce every empty and single-store
span, as well as the paired RDRAM-to-RDRAM span at every dense cut.
Their paired spans miss 94 and 28 cells per same-sink traversal
and 288 and 38 per mixed-sink traversal, respectively. All fixture
checks pass. Ares has mixed-order errors of one to two clocks on
both ports, with opposite signs in the two orders. Mupen64Plus
returns two clocks early on 38 RDRAM-to-DMEM MI_VERSION visits
per mixed sweep. Both versions match the archived single-store
SP_STATUS holdout on its original ROM.

[Exact ROMs, native replays, and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-paired-store-release-52978312e397-scoped/README.md>)

## SWC1 store-train read admission

The [#4061 SWC1 selectors](../cpu.md#store-trains-and-cpu-read-admission)
passed 2,688 DMEM and 2,718 RDRAM visits per reciprocal order
on independent direct NTSC Expansion Pak boots. The guarded DPC
opening stays at `0x801a6300`, with a successor at `0x801a647c`.
Every comparison matched the rising BANK bracket. Opening brackets
span 571–621 Count ticks and the latest closing stamp is +728 Count
from the earliest possible BANK rise. The SWP1
same-sink holdouts reproduce all 3,024 archived visits per order,
and the compact SWR1 raw scope reproduces the original Count
phases and all 810 results. Normal #4061 Default dispatch passes.

At depth five, the store-only cut gains one or two CPU clocks
in both sinks. At gap zero, the remaining MI_VERSION cost is 45
clocks for DMEM and 75 for RDRAM, and SP_STATUS costs 42 and 72.
The RDRAM-minus-DMEM cost increases by six clocks for each SW
from depths one through five. Comparing whole endpoints at a
fixed first-store phase gives alternating 10/11-clock additions
for DMEM and 16/17 for RDRAM. This cadence extends across the
fifth store. The independent cuts constrain CPU-visible time
and leave the individual queue admission times unresolved.

The first scout's malformed later-read instruction produced a
captured address error. The corrected worker copies an assembled
load and consumer for the later cut. Both corrected scouts pass,
and the sealed a649/m648 SWP1 regrade reproduces 94/28 timing
mismatches on the historical same-sink ROM.

The addressed request SHA-256 is
`9cadd8f80108afeaf4d4ef55bfddb4009a31ba09a7303a57971ae343503a19d6`.
[Scoped ROMs, raw packets and first-zero timing](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-read-at-buffer-capacity-9cadd8f80108-scoped/README.md>)

## SDP1 SP post publication across DMA release

[#4103](../cpu.md#which-sp-write-survives-a-dma-overlap) uses the
original NTSC Expansion Pak console in ordinary SummerCart64 direct
boot. The fixed SIP1 image offers 320 DMA bytes from physical
`0x246010`. The first post slot is at `0x802165a8`. The two
DMA destinations are `0x0400` and `0x1400`. The guarded DPC Count
origin, launch triplets and rising RI BANK bracket qualify the
opening on all six phases. The last opening tap is 12 CPU clocks
plus the cached runway after the trailing offer tap. The test
checks this age before applying its post map.

While DMA is live early in the sweep, the later data and address
survive in DD, DI, ID and II. Every single-post control publishes
its own word, and quiet and settled pairs publish both. At the
56-clock runway, the RAM store between the SP posts makes both
SP words visible in DI and ID. With the NOP gap the first word
retains its seed. At the 32-clock runway both RAM-store pairs
still retain the first seed.

| Cached runway | DMEM-first plain or gap pair | IMEM-first plain or gap pair |
| --- | --- | --- |
| 74 | Last data at last address | Last data at last address |
| 76 | Last data at first address | ID retains both seeds. II publishes its last word and copies the lower neighboring seed to the upper neighbor. |
| 78 | First word. Both words at opening residue 1 modulo 3. | Same as runway 76 |
| 80 | Both words | Last data at first address. At residue 2 modulo 3, the same result as runway 76. |
| 82 | Both words | First word |
| 84 | Both words | Both words |

These runways bracket the first-slot ages across release at
86–102 CPU clocks from the DMA offer. The two status cuts are
independent visits at the first and third slots. At runway 82
only the first status cut reports BUSY. At 84 both are clear.
The alternate DMA bank gives the same word and status map.
The score checks all ten SP words, the RAM word and its guards,
the DMA payload and cursors, and both status cuts. The full
address and data pin sequence remains unmeasured.

Default retains 378 visits and passed in 165.472 ms from USB
dispatch to result. Each expanded order covers 1932 visits.
Compiled scorer replay rejects the publish-both counterexample
in 144 of 162 active compact pair visits and 450 of 624 per
full order. Removing the release address mix fails all 30
affected visits in each profile. Preserving the IMEM neighbor
at release fails all eight relevant Default visits and all 14
per expanded order. Erasing the RAM effect on SP publication
fails 12 of 48 paired Default controls and 118 of 276 per full
order.

The exact Default scope on pinned ares a962 fails the SP word
map in 144 of 378 visits while matching the BUSY cuts and RAM
data. Raw packets, inverse orders for both DMA placements,
and the #4098/0, #4099/1 and #4100/0 holdouts are in
`Accu64Validation/runs/sp-dma-post-survivor-7a49371f92af-scoped/`.

## SPLN SP post lanes during DMA release

[#4105](../cpu.md#sp-word-lanes-at-the-dma-release-boundary) uses
the standard direct-boot NTSC console and SDP1's fixed
`0x802165a8` first store slot. A 320-byte inbound DMA uses its
existing source and begins at local `0x0400` or `0x1400`.
The guarded DPC Count origin and rising RI BANK gate establish
all six opening phases. Offer and opening stamps check actual
age, the I-cache tags verify the fixed path, and the completed
DMA payload and cursors are checked. VI crosses an empty field
with its comparator parked before scanout stops. Each bank's
readback covers 32 bytes, including both aligned doublewords
and their two flanking doublewords.

The first half and second half are changed independently.
The full pair is also tested with both halves of a single
doubleword in either order, after shifting the targets by
32 bytes, and with repainted seeds at the original address.
Single posts preserve the unselected words at every age.

At the 76-clock runway the DD second data goes to the first
word address, irrespective of either selected half. The II
pair at runways 76 and 78 writes the second word and copies
its companion half from the first aligned doubleword. At
runway 80 the II map depends on the opening residue. Residues
0 and 1 put the second data at the first word address, while
residue 2 has the companion copy. For the copy map, changing
the first SW's half leaves the source lane unchanged.
Changing the second SW's half flips the copied lane in both
doublewords. Repainting changes the copied seed. When both
posts address the same doubleword, the copied word retains
its own seed. The companion copy accounts for a change
outside the two SW destinations. Internal latch placement
and individual SysAD handshake events remain observational.

Default passed 360 original-console visits in 171.533 ms.
Each DD and II traversal qualifies 1,716 visits. Each mirror
traversal qualifies 1,368. In Default, a replay of the guest
scorer rejected all 66 cases replacing a mixed address and
data result with a write to the second address. It rejected
all 40 cases that preserved the copied half or supplied
incoming SW data there. Independent quiet and single-post
controls preserve their complete maps and the BUSY status
cuts are exact. The Count and BANK aperture bounds apply to
every case.

On the exact compact scope ROM, the pinned ares a967 and
Mupen m967 each failed the SP word map on 148 of 360 visits
with correct BUSY cuts and offer ages. The artifacts are in
`Accu64Validation/runs/sp-post-pair-lanes-c7510ecc1bb1-scoped/`.

All reciprocal maps agree at every realized phase. The 720
shared DD and II cases also agree across DMA destination banks.
The earliest measured lower bound on the opening was 832 CPU
clocks from the BANK edge. The latest upper bound on the
closing tap was 585 Count ticks. SIP1 #4099/1 matches its
2,448 archived visits. The SDP1 controls #4103/0, /1 and /3
match all 378, 1,932 and 1,932 archived observations.

## SRW1 cached demand after older DMEM posts

[SRW1 selectors 0x0f and 0x10](../cpu.md#allocating-demand-after-older-dmem-posts)
passed all 1,260 visits each on independent NTSC Expansion Pak
direct boots. Every reciprocal timing span matched exactly. The latest
closing ages were 733 and 734 Count ticks against the existing 752-tick
quiet limit. The store-only cut reported 80 CPU clocks with every
post count in both orders.

On the isolated allocating paths, the adjacent-post excess over the
drained control was 15 clocks for two posts, 24–25 for three, and
33–35 for four. Clean and dirty matched at each phase for both LW and
SW. Allocating SW took three clocks longer than LW. The dirty follower
closed at the same time after either demand for both MI_VERSION and
SP_STATUS. The late, no-demand register spans and the cut leave open
whether a request that can enter earlier still waits for the prior
writes on the external interface.

The archived a688 and m688 #4062/07 replays had differed around the
dirty MI return. On the new programs both preserve all data and setup
witnesses. The new in-ROM timing grade catches 308 differing spans
per order on a688 and 244 on m688. Isolated allocating demand with
adjacent posts takes 3–5 clocks longer than hardware on a688 and
three clocks longer on m688. The scoped archive
`sysad-posts-before-demand-fill-673ca71cada5-scoped` retains the exact
request, ROMs, console and emulator packets, and the by-coordinate
comparison.

## SRW1 dirty-demand follower release

[SRW1 selectors 0x17–0x1a](../cpu.md#dirty-demand-follower-release)
grade the zero-post dirty-victim crossover on NTSC Expansion Pak
hardware. All four independent SummerCart64 direct boots passed
1,248 visits and 384 phase-matched follower contrasts each. Every
reciprocal span and functional witness agreed within its row preparation.
The latest closing age was 717 Count ticks for the sibling row and
714 for the victim row, inside the 752-tick quiet limit.

The table gives the first gap with zero reindexed residual and the
first gap with a later absolute follower completion. Each triple is
ordered by opening phase 0–2 and repeats at phases 3–5. A single
service-clock difference can yield zero residual while the absolute
completion is still on the plateau.

| Primed row | Follower | Demand | First zero residual | First later completion |
| --- | --- | --- | --- | --- |
| Sibling | MI_VERSION | LW | 26, 27, 26 | 28, 28, 28 |
| Sibling | MI_VERSION | SW | 23, 24, 23 | 25, 25, 25 |
| Sibling | SP_STATUS | LW | 23, 24, 23 | 25, 25, 25 |
| Sibling | SP_STATUS | SW | 20, 21, 20 | 22, 22, 22 |
| Victim | MI_VERSION | LW | 19, 19, 19 | 20, 21, 20 |
| Victim | MI_VERSION | SW | 16, 16, 16 | 17, 18, 17 |
| Victim | SP_STATUS | LW | 16, 16, 16 | 17, 18, 17 |
| Victim | SP_STATUS | SW | 13, 13, 13 | 14, 15, 14 |

The sibling-row gap-zero cells reproduce the original `0x0f` zero-post
timings and witnesses. The archived native regrade reproduced the
original discrepancies at the same first-only controls. Both emulators
returned dirty SW to MI two clocks early and to SP one clock early at
phases 1 and 4. Ares returned clean LW one or two clocks late at both
ports. The scoped archive
`sysad-dirty-demand-release-4436139e3a71-scoped` retains the exact request,
ROMs, raw packets, native regrade and compact Default holdouts.

## IVW1 single indexed writeback and follower release

[#4101 and #4102](../cpu.md#single-indexed-writeback-and-the-next-mi-read)
use the original NTSC Expansion Pak console with ordinary
SummerCart64 direct boot. The warmed stub runs at `0x801a5f00`,
opens at `0x801a6280`, and places the CACHE at `0x801a63c0`.
The guarded DPC Count origin identifies six launch phases.
Each visit independently brackets rising RI BANK and checks
both Count halves, the closing BANK state, the row primer,
cache tags, and all four words of the writeback. The quiet
window and those exact checks also apply to Default.

The issue cut from the opening takes 81 CPU clocks with the
sham, 87 with clean indexed writeback, and 85 with clean hit
writeback. Both dirty operations take 91 clocks. The two
primers give the same issue timings. A dirty line writes all
four changed words. A clean indexed or hit operation leaves
the distinct backing marker intact. The indexed operation
invalidates its tag, and hit writeback retains the line.

| Dirty line placement | First MI close without older SW | First MI close with older SW |
| --- | --- | --- |
| Sibling row primed | 128 / 127 / 127 | 131 / 131 / 130 |
| Victim row primed | 120 / 119 / 120 | 123 / 124 / 123 |

The table gives CPU clocks by opening residues 0, 1, and 2.
Residues 3 through 5 repeat. The early MI close stays fixed
across multiple one-clock increments in the gap. With the
victim row open it advances by seven or eight clocks. The
older SW moves the plateau three or four clocks later, and
the CACHE issue cut stays fixed. In the posted-store sham
and clean-indexed arms, the early MI close is 102 / 103 / 102.
The later close follows the isolated phase-dependent service.

The ROM scores exact issue and follower spans and matched
residuals. The opening BANK age was bracketed at 1088–1197
CPU clocks across all visits. The latest closes were 676 and
678 Count ticks from the lower BANK bracket. The final backing
read is outside the scored interval. The external address pins
and internal ownership transfer remain unmeasured.

The reciprocal sweeps matched by case in both row histories,
with 1950 visits per traversal for #4101 and 2340 for #4102.
The matching Default subsets passed at 187.201 ms and 186.365 ms
from USB dispatch to result. C scorer replay rejected all 24
Default cases with the dirty issue span shortened to the clean
span for each test. Deleting the follower hold failed 60 of 120
relevant #4101 cases and 54 of 96 #4102 cases. Extending it through
the settled cut failed all 24 relevant cases for each test.

On the same Default ROMs, pinned ares a962 matched all 660
#4101 visits and the payload, tags, and guards for #4102. For
#4102 it returned the dirty indexed MI follower one to five
CPU clocks early in 30 of 48 older-store visits, matching the
corresponding no-store arm. The ROM scorer replay rejected those
same 30 visits. The scoped receipts are archived under
`sysad-indexed-victim-ingress-f86a25aa276d-scoped`.

## PGV1 moving the store before an indexed victim

[#4108](../cpu.md#moving-a-preceding-store-before-indexed-writeback)
uses the standard NTSC Expansion Pak console and ordinary
SummerCart64 direct boot. The same fixed SRW1/IVW1 image opens
at `0x801a6280` and executes the CACHE at `0x801a63c0`. Exactly
one earlier SW moves by a whole CPU clock per step. The CACHE,
immediate MI or ALU follower and close taps keep their positions.
The guarded DPC Count origin and rising RI BANK qualify both
Count halves. Independent primers select the victim row or its
sibling. Separate issue-only cuts and complete tag and word
readback exercise each destination's functional control.

| Preceding SW | Adjacent dirty MI delay | First gap with all phases clear, no CACHE | Clean indexed | Dirty indexed |
| --- | --- | --- | --- | --- |
| SP DMEM and VI origin | 3–5 CPU clocks | 8 | 2 | 4 |
| RDRAM | 16–18 CPU clocks | 21 | 15 | 17 |

The immediate return follows the adjacent-predecessor close,
rotated to the moved SW's CPU residue and advanced by the number
of intervening clocks, up to the ordinary no-store close. The
phase and row also affect the close. The three destination classes
leave the CACHE issue-only and dirty ALU suffix timings unchanged. DMEM and VI
have the same curve under both primers. The RDRAM curve extends
further. The internal ordering and EOK sequence remain unobserved.

Default qualifies 468 visits. Its USB menu dispatch completed in
156.194 ms. Each reciprocal traversal qualifies 2,502 visits.
The regular profiles cover gaps 0 through 16 and the 32-clock
settled cut. The RDRAM extension covers 17 through 24 with an
issue-only dirty arm and three MI cuts. Clock and payload verdicts
are exact for the retained visits. The observed opening and BANK
bracket bound the qualified interval. The archive with exact ROMs and
raw records is `Accu64Validation/runs/sysad-pre-victim-gap-f9781c7abf6c-scoped/`.

The compact ROM's payload and phase observations agree on
the pinned a967 and m967 builds. Their timing deviations are
confined to dirty MI followers. a967 misses 60 of 468 visits
and m967 misses 120. Replaying the ROM scoreboard with the
preceding-store effect removed rejects 148 of 312 applicable
Default visits. Moving a putative delay into the issue cut
rejects all 36 affected Default visits.

Both reciprocal traversals agree by visit, and the compact
cases match their expanded counterparts. The opening BANK
bracket spans 1088–1197 CPU clocks across the scopes. The
latest close is 671 Count ticks from the lower BANK bracket.
The replay rejects a common DMEM curve substituted for RDRAM
in 290 of 324 matched full-scope cases per history and
52 of 84 compact cases.

## SRW1 dirty-demand release to a first cold instruction fetch

[#4062 selectors 0x1b–0x22](../cpu.md#dirty-demand-release-to-a-first-cold-instruction-fetch)
passed 1,146 visits and 648 phase-matched follower contrasts on
each of eight independent SummerCart64 NTSC Expansion Pak direct
boots. Reciprocal spans and redirect Count taps agree exactly.
The latest closing ages are 726 Count ticks with the sibling row
primed and 723 with the victim row primed, inside the 752-tick
quiet aperture. The two target tags confirm the first line's
assigned residency and the second line's warm state across each
visit. The tagged runner and the settled victim, demand and guard
words also pass the ROM checks.

At gap zero, the successor-PC cuts are 116, 116 and 117 CPU
clocks for LW and 119, 119 and 120 for SW, from opening phase
0 through 2. The delay-slot tap on the warm path appears one
CPU clock after the measured issue opportunity. The cold
delay-slot tap can already include the first-fetch stall. The
destination starts two clocks after the warm jump and the cold
triplet checks the first resumed instruction directly.

| Primed row | Cold completion at gap zero, phases 0–2 | SW first zero cold excess | LW first zero cold excess |
| --- | --- | --- | --- |
| Sibling | 184, 184, 185 | 19, 20, 19 | 22, 23, 22 |
| Victim | 176, 177, 177 | 12, 12, 12 | 15, 15, 15 |

The absolute cold-fetch completion plateau is the same for LW
and SW. Each opening phase repeats three clocks later. The
phase-matched cold-fetch floor precedes SP_STATUS by one clock
and MI_VERSION by four. The warm redirect has no extra wait.
The archived replay reproduces the request's phase-specific
PPH1 and PDF1 emulator discrepancies.

The `0x17` and `0x19` register holdouts reproduce all 1,248
archived spans and functional witnesses per row preparation.
The compact Default scope reproduces all 540 visits, and the
independent Default USB dispatch passes in 163.194 ms.

[Exact ROMs, raw packets and scoped receipts](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-dirty-fetch-register-handoff-26423919c499-scoped/README.md>)

## SWE1 posted-word endpoint crossing

Both #4061 reciprocal orders pass 3,078 visits on independent direct
SummerCart64 NTSC Expansion Pak boots. All three CPU/RCP residues and both
Count halves are represented. Each signed comparison shares a feasible
RI BANK aperture. The fixed SW and its sham reach the before-LW cut at
the same Count for any given gap and opening. The two-MFC0 control adds
one clock to that prefix and rotates the quiet response phase.

At gap zero, PIF, VI_WIDTH, halted SP_PC and DMEM writes add 9/9/8
CPU clocks to MI_VERSION and 6/6/4 to either DPC_CLOCK or VI_WIDTH.
The three values repeat in the opposite Count halves. These contrasts
first reach zero at all phases by gaps nine and six, respectively.
The primed RDRAM write extends the occupied floor by six clocks. MI
still has +2…+3 at gap twelve and agrees with the sham at 64. The other
reads have reached their quiet response by gap twelve. Both mixed-store
orders agree at every sampled gap. Their early read timing is retained
as an independent observation. At the immediate cut, after accounting
for the extra store slot and the new arrival phase, the mixed span adds
18 clocks for MI and 15 for DPC_CLOCK or VI_WIDTH.

The first post-aperture SI_STATUS still sees BUSY in all 642 active PIF
visits per boot. A later independent terminal read of MI sees SI asserted
and the ACK clears it. The same-address VI_WIDTH, DMEM and RDRAM reads
observe the new word even at gap zero. The scope resolves the CPU-visible
intervals, with PIF endpoint retirement later than the external read in
these cases. It does not time internal grant or sampling edges.

The ROM enforces 2,970 timing visits per boot and guards the dependent
value even on the 108 early mixed holdouts. Offline replay with the guest
grading code rejects a missing single-word delay in 1,060 visits and
stale same-address data in 168. The compact #4061 SWR1 control reports
`TIMING_MATCH` at 213.927 ms from USB command to test end.
[Fixture and decoder](../cpu.md#posted-word-across-unrelated-endpoints)

## SDT1 single-store turnaround

[#4062 selectors 0x13–0x16](../cpu.md#single-store-turnaround-to-a-cached-demand)
passed 2,508 visits and 570 phase-matched contrasts per order on
independent direct NTSC Expansion Pak boots. The guarded DPC opening
remains at `0x801a6280` and the demand at `0x801a63c0`. Each visit
retains the rising BANK bracket. Opening ages span 570–620 Count
ticks for DMEM and 566–620 for RDRAM. The latest close is +693
Count from the earliest possible BANK rise. The before-demand cut
shows 80 CPU clocks for both post and sham. Both reciprocal
orders give the same spans, returned words and settled witnesses.

Cached LW, allocating SW and SP_STATUS have identical reindexed
post excess at each cut. On DMEM their first unaffected gaps are
5/6/5 CPU clocks by rotation, while MI_VERSION reaches zero at
8/9/8. With the post to a separate open RDRAM row these become
11/12/11 and 14/15/14. Every phase has a positive witness at the
preceding clock. After the demand recovery, the later MI_VERSION
cut has zero excess in all three paths. The ALU recovery leaves
its later MI_VERSION read exposed to the older post.

The first scout captured the allocating-store fixture changing
its backing after the timed cut. The corrected worker samples the
cached line and backing before returning to C, then explicitly
writes back and invalidates the fixture line before reseeding it.
Both corrected scouts pass. The landed SRW1 multi-post holdouts
and compact Default paths pass on the final build.

The sealed ares `4db56008` and Mupen64Plus `06401462` regrade of
the older SRW1 scope reproduces 3–5 and 3 clocks of excess on
isolated allocating demands after adjacent posts, respectively.
The SDT1 scope establishes a CPU-visible release relationship.
The timing of internal admission and individual external command
edges remains unresolved.

The addressed request SHA-256 is
`a13ff6ff6f0c055f37fb565b8bd5fa29999636d505919ffc0e232d034c1c6255`.
[Scoped ROMs, source, paired contrasts and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-demand-address-release-a13ff6ff6f0c-scoped/README.md>)

## SRW1 local register returns after implicit writeback

The [#4062 local-return scopes](../cpu.md#local-register-return-after-implicit-writeback)
passed both reciprocal orders on the original NTSC Expansion Pak
console using direct SummerCart64 cold boot. Each order passed 1,800
visits and 696 phase-matched follower contrasts. The guarded DPC
Count origin covers both Count halves at all three RCP phases. The
fresh rising RI BANK brackets overlap when projected to the delayed
follower issue. The latest closing BANK ages were 716 and 715 Count
ticks against the 752-tick limit. The pending state stayed at zero
and the interrupt mask stayed at `0x12`.
The standalone receipts used SRW1 packet version 6 and selectors
`0b/0c`. The integrated local-return profiles use version 7 and
selectors `0d/0e`.

All three MI followers fit a 29-clock dirty-victim hold after removal
of the isolated first-load cost and the follower's no-fill increment.
SP_STATUS and RI_REFRESH fit 26 clocks. The same-row control moved
both sampled boundaries eight clocks earlier, with MI_VERSION at 21
and SP_STATUS at 18. The reciprocal orders reproduce these estimates
and agree on every absolute span and checked data witness.

The compact and legacy 07 controls reproduced all 540 and 1,920
archived spans, respectively. Regrading the earlier 07/08 native
mailboxes reproduced 32 early MI_VERSION spans per order on ares
`422a408f` and Mupen64Plus `36560292`, all on dirty replacement.
[ROMs, raw packets and regrade](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-implicit-mi-return-5627ac24997b-scoped/README.md>)

## SRH1 cached fill and operand interlocks

[The #4062 operand-interlock profiles](../cpu.md#cached-fill-and-successor-operand-interlocks)
use the SRW1 copied fill worker at `0x801a6000`. The original SRH1
receipts used selectors `05/06`. The integrated profiles use `09/0a`. The guarded DPC
origin determines all six opening residues. Both Count triplets
retain the realized halves. The RI BANK bracket controls the
quiet aperture, with a primed RAM row and VI stopped after an
empty field. Cache tags distinguish a hit from an invalid-to-clean
fill. Both variants use the same first LW and initial word in each
operand comparison.

Two independent NTSC Expansion Pak cold boots through SummerCart64
passed all 576 visits per order and agreed on every timing and
value. The guest collects 324 phase-reindexed contrasts per run.
The timed openings begin at least 567 Count after the bracketed
BANK rise and the last tap comes by 701 Count.
The 540-visit compact raw scope and the 157.621 ms unselected
Default dispatch passed. The #4062/03 holdout passed all 1,944
visits and matched the earlier qualified fill spans.

The hit controls confirm one adjacent issue slot of interlock.
At launch phases 0 / 1 / 2, the adjacent dependent or WAW read
changes the total span by +2 / +1 / 0 CPU clocks. The dependent
store datum and base each change it by +1 / 0 / +2. The
second Count half repeats those durations. MI_VERSION's service
phase makes a one-slot issue shift visible as zero, one or two
clocks at the consumer. A one-slot gap removes the hit interlock.

For a clean miss, the independent and dependent successors have
equal return spans at all three gaps. The isolated fill costs
33 / 34 / 33 CPU clocks by its own slot phase. The remaining
waits of two clocks for MI_VERSION and three for SW at gap zero
shrink by one per inserted ALU. Reindexing by the isolated cost
and the larger wait predicts all measured spans. The comparison
with adding the interlock after that wait is discriminating where
it moves the consumer's predicted return phase.

| Adjacent clean miss | Total clocks at launch phases 0 / 1 / 2 | Inferred consumer phase | Consumer phase if waits were added |
| --- | --- | --- | --- |
| MI_VERSION base or WAW | 155 / 154 / 155 | 2 / 2 / 4 | 4 / 4 / 5 |
| DMEM SW using loaded datum or base | 157 / 156 / 155 | 5 / 5 / 5 | 5 / 5 / 1 |

The corresponding residues for launch phases 3–5 are three
later modulo six. The read rejects the added-waits prediction
at every adjacent miss launch. For either store operand the
delayed MI witness rejects it at residues 2 and 5, with its
observed return two CPU clocks earlier. The other four store
residues admit both predictions because the shifted witness
service costs coincide at the observed return. These are
CPU-visible consumer phases inferred by subtracting the fixed
cached tail from the closing Count triplet.
[VR4300 User’s Manual §§4.6.5–7](https://hack64.net/docs/VR43XX.pdf#page=110)

The pinned a688 and m688 replays pass the guest grade and match all
576 spans in each traversal. The executable and runtime components
match their archived digests. The m688 runtime package has a separate
replay manifest because the source payload is absent from the archived
runtime directory.

[ROMs, raw packets and comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-fill-operand-hazards-c55d21ec0f10-scoped/README.md>)

## SRD1 uncached successor width after a posted word store

#4067 selectors `1` and `2` passed 1,368 visits each on independent direct
NTSC boots. All 1,368 absolute spans matched in reciprocal order.
Each of the 480 width quartets per boot matched its BANK bracket
and all 216 following-MI pairs matched theirs. The guarded DPC Count
origin labels the six openings in both the full and Default paths.
On the full RAM visits, the opening brackets span +567 through +621
Count after the rising BANK edge. The last closing stamp falls by
+666 Count.

| Successor | Isolated cost by its slot phase (CPU clocks) | First zero after DMEM SW | First zero after RDRAM SW |
| --- | --- | --- | --- |
| LB, LHU, LW, LWU | 32 / 33 / 33 | 5 / 6 / 5 | 11 / 12 / 11 |
| LD | 34 / 34 / 35 | 5 / 6 / 5 | 11 / 12 / 11 |

The first-zero columns use the store opening phase. Both Count halves
agree at each RCP phase. Every LB, LHU and LWU span matches LW. LD takes
one or two more CPU clocks, with the occupied pair's added cost
+2 / +1 / +1 by store phase. Subtracting the width-specific isolated
service leaves at most a one-clock LD-versus-LW interaction difference.
The unit-spaced cuts on either side of release agree on where the
interaction reaches zero. The data supports the common outbound
crossing model. The cycle of the address transfer remains unobserved.
[VR4300 User's Manual §§12.6.2 and 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=306)

Across both RAM boots, all 288 MI_VERSION measurements behind LW or
LD take the isolated 11–12 CPU clocks at the phase inferred from the
paired primary-only delay. MI still sees the older SW in the
ALU-plus-MI control at the early cuts. The residual after adjusting
for the returned load's phase is zero for both widths.

Selectors `3` and `4` passed all 192 visits per boot. The disjoint
halted IMEM LW costs 28–29 clocks in isolation and preserves the
same release gaps. All 192 spans agree in reciprocal order.
The IMEM case uses LW because a canonical aligned IMEM LD can hold
the CPU. [Separate IMEM LD observation](memory-map.md#canonical-sp-imem-doubleword-load)

The retained a734 and m735 reference builds complete the exact SRD1
forward ROM with every functional guard intact. The timing grade
rejects 586 and 256 spans respectively. Both reproduce all LW spans
and the phase-adjusted MI increment. The older reference builds'
width failures separate the CPU read path from that subsequent MI
response.

The 576-visit Default profile passed in 118.099 ms of guest time.
The unselected-ROM preflight passed in 173.024 ms from USB RUN to
TEST END, including dispatch and cleanup. The unchanged #4061 /1
holdout matched all 1,860 archived absolute spans and data guards.

[Fixture and run options](../cpu.md#uncached-successor-width-after-a-posted-word-store) ·
[Exact cartridges, raw packets, and matched analysis](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-read-width-after-post-2e7bc899dd5f-scoped/README.md>)

## SPS1 neutral PIF serial aperture

[#4066 selectors 0x08 and 0x09](../cpu.md#serial-phase-of-the-neutral-pif-write)
each passed 1,836 visits on the NTSC Expansion Pak console with
direct SummerCart64 boot. Six DPC openings per serial window
cover one full period. A fresh BANK bracket, the first dependent
serial read and the two Count triplets record each realized
opening and the timed close. The latest closing BANK ages were
3,022 Count ticks forward and 3,011 reverse against a 3,456-tick
limit. The shifted cases retain the raw one-RCP-cycle reference displacement when both reply cuts show
the same offset. Both existing completion-observer selectors
`0x06` and `0x07` passed their 1,248 visits. The existing compact
Default path retained its 360 spans and functional witnesses. Its
ordinary USB dispatch finished in 108.316 ms.

The cached SW-PC bracket encloses +3 clocks and the halted IMEM
brackets enclose +89, +88, and +90 clocks. The earliest projected
cached close moves from 5,379 to 5,475 clocks. The IMEM floor
moves from 5,561 to 5,657 clocks after applying its measured RCP
phase correction. The cached step is between projected SW-PC
phases 59 and 60 in forward order and 58 and 59 in reverse.
The reverse IMEM sweep reaches the earlier floor at phase 57 and
the later floor at phase 60 on its three-clock issue lattice.
The extra warm instruction moves the cached opening edge one
clock earlier and preserves the SW-PC phase of the step in each
order. Individual observations can arrive a whole period later.

The sealed regrade of the archived parent programs reproduces
the 2,585-clock unposted IMEM floor in reverse order. The posted
floor is 5,657 clocks on hardware and 5,561 on both emulators.
The scoped archive on TAS-Mini is `sp-pif-serial-write-aperture-0ddd9f8f3f43-scoped`.
It retains the exact request, both scopes, the original missed
gates and reference-shift captures, ROMs, host checks and native
regrade.

## SPS1 instruction supply across a neutral PIF write

[SPS1 selectors 0x0a–0x0f](../cpu.md#instruction-supply-across-the-pif-write)
passed reciprocal cold scopes on the original NTSC Expansion Pak
console. Each IMEM or cached delay-slot order covered 2,016
visits. Each SW-first order covered 1,440. The measured opening
uses the guarded DPC origin and the preceding dependent PIF
read, with separate RI BANK and Count brackets. Default and
both parent aperture selectors passed their targeted runs.

The IMEM delay-slot SW-PC cut moves from 61, 60, 62 CPU clocks
with a cached destination to 119, 118, 120 with an IMEM
destination. With the write before the branch, both routes
measure the same 89, 88, 90 CPU clocks at the SW PC. The
following IMEM branch cut in that SW-first case adds four
clocks after a real store for either destination. The first
target cut adds three clocks with the IMEM destination and
zero clocks with the cached destination.

The matched SW-first routes have the same 5,483- and
5,579-clock early reply plateaus. The sampled step falls
between projected offer clocks 153 and 156 in both orders.
The independent
register taps and the untapped data reply use the same
cached gate in each route. The earlier 58-clock change in
the delay-slot experiment changes the SW's phase relative
to the serial slot. The SW-first control leaves the measured
reply step in place despite the IMEM target delay.

The preceding serial-reference age is at least 2,048 Count
ticks before the fresh BANK poll. The earliest measured
opening was 4,301 CPU clocks after that read, and the latest
closing BANK age was 2,979 Count ticks against the 3,456-tick
limit. Before this guard, three
valid visits gave IO_BUSY at the +2,112-clock tap. Their
opening was only 384, 420 or 576 clocks after the reference.
The matched repaired visits preserve the same serial slots
and tap times and report completion. The ROM keeps the
absolute reply floors and projects reference displacements
of at most three clocks only when the direct and independent
follow-up reply agree.

The sealed native regrade of the earlier `0x08/0x09` programs
reproduced the matching offer cuts and early IMEM replies.
The scoped archive on TAS-Mini is
`sp-pif-after-offer-a2538b6e02aa-scoped`. It retains both
instruction-supply implementations, the original-console
packets and tested ROMs, the archived native evidence and
the host checks.

## CIR1 indexed CACHE recovery

Both reciprocal [#4074 CIR1 scopes](../cpu.md#indexed-cache-recovery-and-instruction-supply)
passed 480 visits on independent direct SummerCart64 boots of
the original NTSC Expansion Pak console. Every phase-matched pair
agreed in CPU clocks and tag state.

| Treatment | I store minus sham | D store minus sham |
| --- | ---: | ---: |
| DMEM or IMEM, one operation | 6 | 3 |
| DMEM or IMEM, four adjacent operations | 24 | 18 |
| DMEM, four with one intervening instruction | 24 | 12 |
| Cached RDRAM, one operation, warm or cold relevant line | 6 | 5 |
| Cached RDRAM, four adjacent or spaced operations | 24 | 20 |
| Uncached RDRAM, one operation | 6 | 6 |
| Uncached RDRAM, four adjacent operations | 24 | 24 |
| DMEM or IMEM, one operation after uncached `SW` | 0 | 0 |

The adjacent DMEM quartet adds six clocks over the spaced quartet.
The D→I and I→D pairs each add nine clocks, the sum of their
isolated costs. A cold current or successor line adds 43 or 44
clocks to the cached sham, according to phase. The corresponding
tag store adds the same 5 or 6 clocks as with a hot line. The
KSEG1 index operand gives the same timing and tag updates as KSEG0
at both tested issuers. I invalidation adds five clocks and invalid
D writeback-invalidation adds four with either successor state.
The preceding uncached store adds 18 clocks to the SP sham and
eliminates the measured tag-store excess at both SP locations.

The two requested pinned native builds preserve the tag and data
witnesses. Both time the IMEM and uncached RDRAM stores like their
shams and give the adjacent DMEM D quartet a 12-clock excess.
Ares varies the D store excess from four to six clocks against
the cold cached successor. Mupen keeps five. The raw internal
Count reads remain diagnostic. The exact score covers the entire
call, including the entry and return.

Requalifying CST1 exposed an SDK cached read at D index `0x1270`
between the timed train and tag readback. The prior run produced
tag `0x00008bc0` at that index in every 128-line D-cache visit.
The PI drain helper now receives its timeout in a register,
computed before preparing the tags. The archive retains both
failures and the matched repaired runs, along with the original
cached and train timing grades.

The TAS-Mini archive `index-tag-successor-recovery-f03f6aeaee5f-scoped`
retains the exact amended handoff, tested ROMs, raw packets,
compact runs, pinned native comparisons and scorer replay.

### CIR1 fetch position and store spacing

Selectors `4` and `5` on original NTSC Expansion Pak hardware
passed 648 exact arm timings each in reciprocal order. Every arm
returned the same clock count in both directions. The checked
DPC-relative opening followed the upper RI BANK bracket by 228–251
Count, and all closing stamps fell within 608 Count of the lower
bracket. The unselected ROM ran 264 Default visits in 127.320 ms
and again in 116.988 ms after CST1, within the 200 ms budget.

| Issuer | Single I excess | Single D excess | Adjacent D pair | Spaced D pair |
| --- | ---: | ---: | ---: | ---: |
| Uncached RDRAM | 6 | 6 | 12 | 12 |
| SP DMEM | 6 | 3 | 9 | 6 |
| Warm cached RDRAM | 6 | 5 | 10 | 10 |

Each single-operation excess is identical at all four tested PCs.
The preconditioned RDRAM row crossing adds nine clocks to each arm
and retains the six-clock I and D excesses. In both SP banks the
guarded SW adds 18 clocks to the ALU sham at every tested distance.
With zero intervening instructions the I and D excesses are both
zero. With one, two or four intervening instructions they return
to six and three clocks, as in the store-free controls.

Both pinned native engines complete all 648 arm timings on both
qualified ROMs with passing functional guards and 246 timing
misses per sweep. They reproduce the row-crossing cost and the
uncached I excess. Their single uncached D excess is three clocks
at all four positions, and their adjacent and spaced D pair
excesses are nine and six. With one instruction between SW and
CACHE, both native engines still report an excess of −1 for both
I and D. The physical console has recovered the full isolated
excess at that spacing.

The guest grades exact total CPU clocks and phase-specific sham
costs. The internal Count taps and actual grant and tag recovery
events remain observational. Each reciprocal scorer replay rejects
48 uncached D arms given the native D cost, 24 erased row-crossing
costs, 24 absent adjacent SW overlaps, and 72 overlaps prolonged to
the separated slots. In each compact dispatch the same mutations
are rejected in 14, 8, 8, and 16 visits. Legacy CIR1 and CST1
selectors retain their prior grades.

[Scoped evidence, native receipts and production scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/tag-recovery-grant-spacing-04dcae3d2945-scoped/README.md>)

### CIR1 D-tag train length and splits

Original NTSC Expansion Pak hardware passed all 264 exact timings
in each reciprocal sweep of selectors `6` and `7`. Every matched arm
had the same total at every DPC-relative phase. The opening was
228–231 Count after the upper rising RI BANK bracket, and the
latest close was 565 Count after the lower bracket. The unselected
320-visit row passed in 124.416 ms and again in 112.887 ms after CST1,
within the 200 ms budget. Default adds 56 train visits.

| D updates or schedule | SP DMEM excess | Warm cached excess | Native SP DMEM excess |
| --- | ---: | ---: | ---: |
| 1 | 3 | 5 | 3 |
| 2 | 9 | 10 | 8 |
| 3 | 12 | 15 | 13 |
| 4 | 18 | 20 | 18 |
| 5 | 21 | 25 | 23 |
| 6 | 27 | 30 | 28 |
| 7 | 30 | 35 | 33 |
| `DD.D` | 12 | 15 | 11 |
| `DD.DD` | 18 | 20 | 16 |
| `DDD.DDD` | 24 | 30 | 26 |
| `DDIDD` | 24 | 26 | 22 |

The physical DMEM totals fit three clocks per D update plus three
per complete adjacent pair within each uninterrupted run. The two
triples lose one pair's excess compared with six consecutive stores.
Replacing the separation between two pairs with an I update adds
six clocks to the split-pair case. The graded spans are exact whole
calls. The two body taps retain Count quantization, and the internal
instruction-grant and tag-recovery events remain observational.

The requested a901 and m901 baseline reruns reproduced both earlier
packets byte for byte. On the new exact ROMs, both pinned engines
passed the functional guards and missed 54 train timings per order.
The ROM scorer replay rejects 54 native-like active timings, 30
estimates that round only at the body exit, 30 estimates rounded once
per chain, 6 split trains priced as contiguous, and 12 mixed controls
with the I cost erased. Default rejects 16, 8, 8, 2, and 4 such cases
respectively. Cached controls and the original CIR1 and CST1 grades
remain covered.

[Scoped evidence, native receipts and production scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/tag-train-return-edge-13fe0253db1d-scoped/README.md>)

### CIR1 D-tag placement and index sequence

Selectors `8` and `9` passed all 768 exact arm timings per sweep
on the original NTSC Expansion Pak console. Reciprocal arms matched
in total clocks and tag state. The DPC-relative opening followed the
upper rising RI BANK bracket by 228–251 Count and the latest close
was 612 Count from the lower bracket. Default passed 400 visits,
including 80 new ones. The unselected ROM ran the row in 149.371 ms
and again in 144.702 ms after CST1 against the 200 ms budget.

| Issuer | DD | DDD | DDDD | DDD.D | Same-index quartet | Alternating-index quartet |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| SP DMEM | 9 | 12 | 18 | 15 | 18 | 18 |
| SP IMEM | 9 | 12 | 18 | 15 | 18 | 18 |
| Warm cached RDRAM | 10 | 15 | 20 | 20 | 20 | 20 |
| Uncached RDRAM in the primed page | 12 | 18 | 24 | 24 | 24 | 24 |

Values are CPU-cycle excesses over the matching ALU shams. All four
starts agree within each issuer. Both placements of the split give
the same result. The same-index, alternating-index and distinct-index
quartets have equal excess within each issuer. The elapsed costs
support the complete-pair cadence on both SP issuers across the tested
placements and index sequences. The internal tag-port accepts and
instruction-return grants remain unobserved.

Both pinned native engines reproduced their parent train packets byte
for byte and passed the functional guards on both new ROMs. Each
missed 120 SP timings per sweep. They measure 8 and 13 clocks for the
pair and triple and 16 for the split in both banks. Their contiguous
SP quartets and their cached and uncached RDRAM arms match the console.

The production scorer rejects 72 false line-crossing penalties,
120 native SP substitutions, 192 transfers of SP costs to the RDRAM
issuers, 24 splits priced as contiguous, 24 false same-index penalties,
and 48 coalesced repeated-write timings per full sweep. Each compact
dispatch rejects 12, 18, 12, 6, 2, and 4 respectively. The absolute
clock checks also reject a common shift in both arms. The body taps
remain observational at Count resolution. Legacy CIR1 and CST1
profiles passed their existing grades.

[Scoped evidence, native receipts and production scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/tag-port-sequence-phase-b1f73f1365f7-scoped/README.md>)

### CIR1 fixed store predecessor and independent scores

Both reciprocal #4075 fixed-position sweeps passed all 1,152 visits
on independent direct NTSC SummerCart64 boots. The 96 SP gap-zero
and store-free visits agree in exact clocks and guards with the
original moving-store geometry. The absolute sham cost with a real
uncached RDRAM store is +18 CPU clocks in either SP bank at every
gap. The MI_MASK, D-cache hit, and cached-issuer controls have zero
sham delta at every tested gap.

| Issuer and store treatment | I tag minus ALU | D tag minus ALU |
| --- | ---: | ---: |
| SP, uncached RDRAM store, gap 0 | 0 | 0 |
| SP, uncached RDRAM store, gaps 1, 2, 4 | 6 | 3 |
| SP, no store, MI_MASK, or D-cache hit | 6 | 3 |
| Cached RDRAM, all four store treatments | 6 | 5 |

The resource interaction is already visible in the ALU sham. The
gap-specific contrast also identifies recovery that is covered at
the adjacent RDRAM store. These observations measure whole-call
clocks and leave the outbound grant sequence unobserved.

The pinned a907 and m910 builds each match 936 of the 1,152 fixed
visits, with every functional guard intact. They are one clock early
on every SP RDRAM-store ALU sham and two and three clocks early,
respectively, on the adjacent active tag operations. Both also add
two clocks on the SP MI_MASK/D-tag arms at gaps zero and one.

The Default rows for SP, cached RDRAM, uncached RDRAM, and posted
stores (IDs 4074, 4076, 4077, and 4075) passed twice in opposite
USB dispatch orders, with 168, 96, 80, and 216 visits per dispatch.
Their legacy union preserves all 400 original Default cases.
Perturbing one exclusive group in the production scorer changes
only that row's verdict. The exact #4075 scorer rejects the
missing SP store charge in 192 visits per expanded sweep and 24
per Default dispatch. Charging active gap-zero tag recovery
separately is rejected in 24 and 8 visits, respectively. Treating
MI_MASK or a warm D-cache hit as an uncached RAM store is rejected
by 96 expanded or 12 Default sham visits per sink.

The scope archive is indexed by
`tag-posted-predecessor-36b70ba44f20-scoped`.

## SBB1 SP post publication across a DMA source boundary

SBB1 #4110 qualified on the original NTSC console with an Expansion Pak,
a direct SummerCart64 boot and the standard neutral fixture. The menu
Default row passed all 384 visits and took 183.237 ms through test end.
Its guarded DPC origin, RI BANK bracket, fixed first PC, Count halves,
and same-page prime are the same in the compact and expanded paths.

The fixed-source reciprocals sweep three tail lengths and a within-page
alignment control. The boundary reciprocals sweep placements 64 and 96
bytes before a 2 KiB source boundary at fixed and shortened lengths.
Each opening phase's exact A/B publication edge and both independent
BUSY edges matched in opposite orders.

| DMA source | Length | First runway with A and B | First-slot BUSY clear | Third-slot BUSY clear |
| --- | ---: | --- | --- | --- |
| `0x246010` | 320 | 40/39/40 | 83/84/84 | 40/39/40 |
| `0x246010` | 288 | 40/39/40 | 77/78/78 | 40/39/40 |
| `0x246010` | 352 | 40/39/40 | 89/90/90 | 40/39/40 |
| `0x246040` | 320 | 40/39/40 | 83/84/84 | 40/39/40 |
| `0x2467c0` | 320 | 37/36/37 | 92/93/93 | 37/36/37 |
| `0x2467c0` | 256 | 37/36/37 | 80/81/81 | 37/36/37 |
| `0x2467a0` | 320 | 41/41/42 | 91/92/91 | 41/41/42 |
| `0x2467a0` | 288 | 41/41/42 | 85/86/85 | 41/41/42 |

Values are CPU-clock runways in opening residues 0, 1, and 2. At
fixed source, final length changes move the first-slot BUSY edge six
clocks per 32 bytes. The A/B and third-slot BUSY edges follow source
placement. This distinguishes early source geometry from total transfer
duration. Individual grants remain observational, as do SP_STATUS
read duration and IO_FULL. The third-slot reader can wait behind A
and the interposed RDRAM write.

Parameters 1 and 2 each passed 1,614 visits. Parameters 3 and 4
each passed 1,590 visits. Legacy SIG1 /0, /1 and /3 passed all
3,792 visits and matched the archived scored fields. Fourteen absolute
status returns differed in the unprimed legacy SIG1 arm. The BUSY
states and matched placement costs stayed identical.

On the compact path the replay of the compiled score rejects the legacy
publication curve in 32 of 150 DMA pair visits and the final-tail model
in 36 of 72 visits that change the total at a fixed source. In the
expanded boundary sweeps the legacy curve fails in 56 of 420 DMA pair
visits per order. The one-clock issue delay fails all 168 compact
store visits and all 696 or 684 store visits per expanded order.
Independent BUSY checks reject either one-clock edge shift in the
corresponding status-only visits. The archive records exact counts,
valid replay controls, guard checks, ROMs, and raw packets.

[Scoped qualification](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-post-packet-boundary-675b26ffe09b-scoped/README.md>)

## GSW1 incoming SP DMA source witness

The original NTSC Expansion Pak console passed GSW1 #4111 Default in
167.883 ms through the menu dispatch. The compact mailbox scope passed
306 visits, and each of the 12 expanded selectors passed 480 visits.
The six target pairs matched in reciprocal order at all six guarded
opening phases. Parked and observing SP runs agreed in every matched
payload and publication visit. AOW1 #4109 /0, /1 and /2 retained their
scored outcomes across 2,508 holdout visits.

The fixed CPU train writes a sentinel at the original independent
gap address, the adjacent same-page nonalias at DMA source +320,
the packet-two offset +152, or the packet-three offsets +256, +280
and +312 individually. The 320-byte transfer, DMEM destination,
source setup sequence, warm cache, DPC phase origin and pre-offer
`0x1b0a10` primer stay fixed. The signal is the exact full landed
payload after DMA, with the CPU's changed source word verified
independently. The active RSP records simultaneous BUSY samples.
Its first normalized sample ranged from −1 to +2 Count and the
last from 43 to 55 across the two qualified timing bands.

| Gap target | First tested runway that copies old data with CPU posts | First tested runway that copies old data with gap alone |
| --- | --- | --- |
| Packet two +152 | 32 | 32 |
| Packet three +256 | 40/39/40 | 49/50/49 |
| Packet three +280 | 40/39/40 | 49/50/49 |
| Packet three +312 | 40/39/40 | 49/50/49 |

Runways are CPU clocks in realized opening residues 0, 1 and 2.
The packet-two witness brackets its earlier transition at 0 and 32.
Both nonaliases have the same BUSY thresholds as the aliases. At
32 and 38 with the gap alone, the packet-three word can sample new
CPU data while the packet-two control already copies old data and
the local BUSY history is still prolonged. A begins surviving at
the packet-three data crossover in the post-pair visits. The measured
data separates source sampling from the local BUSY tail. The selected
offsets give no finer timing for individual packet grants or beats.

For each packet-three offset, the production scorer replay rejects
an offer-time whole-transfer snapshot in 168 of 456 loaded alias
visits per traversal. Treating source sampling as independent of
posts fails 112 of 456 visits. Treating prolonged BUSY as a new-word
prediction fails in 24 of 90 long-BUSY alias visits in Default.
The compact replay rejects an offer-time snapshot in 78 of 210
loaded alias visits and an ordinary BUSY history in all 126
prolonged visits. The score also catches a lost CPU write, a wrong
untouched destination word, post-map changes and an extra CPU clock
in the issue window.

[Scoped ROMs, receipts and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-source-witness-9dc826f988ee-scoped/README.md>)

## P2W1 packet-two source and GRT1 ordered return

The original NTSC console with Expansion Pak and direct SummerCart64
boot passed P2W1 #4112 Default in 154.730 ms for 276 visits and GRT1
#4113 Default in 173.865 ms for 360 visits. P2W1 passed 456 visits per
order at both packet-two offsets and 468 per control order. GRT1
passed 882 visits per placement and order. GSW1 /0, /5 and /7 and
SBB1 /0 passed their scoped holdouts.

Both new rows use the guarded DPC origin, a rising RI BANK bracket,
a fixed pre-offer primer and six realized opening phases. P2W1 uses
the parked GSW1 setup and the original 320-byte incoming transfer.
The +152 and +248 packet-two words first copy their original value at
11/11/12 CPU clocks with both posts issued and 20/21/21 with the gap
alone, in residues 0/1/2. They copy the CPU word at lead zero.
Packet one at +24 already returns its old value at zero. Packet three
at +280 preserves the 40/39/40 and 49/50/49 controls. The +320
nonalias preserves the full payload.

GRT1 replaces B with a dependent read while keeping A and the RDRAM
gap in the original slots. SP_STATUS, MI_INTR and a stopped VI_V_INTR
read all enter the later return regime at 11/11/12 and 40/39/40.
SP_STATUS remains BUSY at the first edge. When matched by launch
residue, adding runway length to the measured cut identifies a first
jump of 28–29 CPU clocks across every receiver and placement. At the
second edge the same-page SP and VI jump is 13–14 clocks and the MI
jump is 16–17. The conflicting-page jump is 18 clocks for all.
The exact active score uses a no-DMA baseline with the same realized
phase, receiver and RAM placement. The observations leave individual
packet grants, read preparation and write-service clocks unresolved.

The compiled source score rejects an old +152 word at isolated lead
zero in all six Default phases. In the 228 compact loaded alias visits,
a whole-transfer offer snapshot fails 108 and a copy rule independent
of the posts fails 72. GRT1's quiet-relative scorer rejects all 48
tested Default same-page SP return cuts moved 12 clocks earlier. A
model giving the other receivers the SP return shift fails in 76 of
192 Default active MI/VI visits. The individual return words and SP
BUSY check remain independently scored, and SP IO_FULL remains recorded.

[Scoped ROMs, receipts and compiled replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-second-return-049d8e14d81d-scoped/README.md>)

## SRT1 staged MI and VI returns

The original NTSC Expansion Pak console passed SRT1 #4114 Default in
161.370 ms for 336 visits. The six 0–64 spacing sweeps passed 1,560
visits each per order. The extended lead-6 sweep through spacing 70
passed 1,704 visits per order. The GRT1 #4113/0, SBB1 #4110/0 and
AOW1 #4109/0 holdouts preserved their scored outcomes. GRT1 and SBB1
matched their archived values and timings. AOW1 differed in 31 raw
RSP last-BUSY slots within the checked timing bands.

A and the RAM SW remain at the GRT1 PCs. The load and dependent use
move through warm slots while the closing Count triplet stays fixed.
The verified same primer, guarded DPC origin, RI BANK bracket and six
realized phases apply to both Default and expanded visitors. The exact
fixed-cut score uses the no-DMA plateau, the measured loaded plateau
and the three-phase ordinary receiver rate. The decoder subtracts
the scheduled post-use padding to expose the return plateau directly.
At spacing zero, 96 matched active and quiet visits reproduce the
corresponding GRT1 cut. Source and destination words, guards, SP
post publication, the RDRAM write and receiver values are all checked.

At DMA lead 6, MI and VI initially leave their plateaus at spacings
45–46. VI first rejoins its quiet curve and incurs a second delay at
spacing 53–54. MI does not show that interval. The VI excess is three
to five CPU clocks, and it ends at spacings 62–63. The added 32 bytes
in the 352-byte control leave both lead-6 curves unchanged. At lead
48, the longer tail delays both initial plateaus and their release
by six clocks. At lead 24, replacing A with a neutral slot shortens
the quiet plateaus by 9–11 clocks and preserves the active curves.
The conflicting-page write with the same primer moves the active MI
and VI plateaus in opposite directions by one or two clocks.

The scorer replay rejects erasing the extra VI delay in 20 of 42
active lead-6 VI visits in Default. It rejects a fixed six-clock
shift of that interval with the longer tail in 12 Default visits.
Ignoring the actual tail length changes the verdict in all 48
Default active lead-48 visits. A constant 11-clock live VI-minus-MI
gap, as seen in the archived a1000 and m1002 GRT1 packets, is
excluded in 20 of 24 active lead-48 VI Default visits. The
observations distinguish the shared initial plateau from the later
VI-only interval. Individual grants and read preparation times
remain unresolved.

[Scoped ROMs, console evidence and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-staged-return-1bc191109629-scoped/README.md>)

## GLB1 queued SP DMA successor

GLB1 #4116 passed Default in 144.651 ms on the original NTSC console
with Expansion Pak and direct SummerCart64 boot. Default and both
reciprocal selectors passed 264 visits each, with identical clocks
at every matched geometry, RAM placement, receiver and opening phase.
The unselected scoped ROM SHA-256 was
`82c21a9bb4424bf29961526fdce9b4315d0b4203dd3f2ec348819de150679642`.

| CPU lead | DMA lengths | Stopped VI conflict minus hit, terminal → continued | MI conflict minus hit |
| ---: | --- | --- | --- |
| 6 | 128 → 136, 256, 320 | +2/+2/+1 → −1/−1/−2 | +1/+1/+2 |
| 24 | 256 → 264, 320 | +1/+1/+2 → −2/−2/−1 | +2/+2/+1 |
| 48 | 384 → 392 | +2/+2/+1 → −1/−1/−2 | +1/+1/+2 |

The entries use CPU clocks by realized opening residue 0/1/2.
Adding eight bytes to each terminating length increases only the
same-page VI cut, by three clocks in every phase. A full third packet
shows the same effect as the earlier full packets. GRT1's 64-byte
third packet shows a +3-clock conflict-minus-hit difference for both
receivers after its late edge.

The guarded DPC origin and RI BANK bracket identify the six opening
phases. GLB1 uses GRT1's fixed sampler and scores the dependent read
against a quiet cut at the matching phase, receiver and RAM placement.
It also checks the quiet and settled clocks, the exact local post map,
returned word, SP cursors, RAM guards and DMA copy. The cut gives the
complete dependent-return time and leaves internal grant timing unresolved.

Compiled scorer replay rejects an always-terminating prediction on
18, 12 and 6 visits in the three packet cohorts per order. An
always-continuing prediction fails six visits in each cohort. Substituting
the archived negative MI conflict-minus-hit timing from either emulator
fails all 54 active conflicting-page MI visits per order and in Default.

[Scoped ROMs, receipts and compiled replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-last-beat-82c21a9bb442-scoped/README.md>)

## CRW1 queued continuation read window

CRW1 #4119 Default passed 360 visits in 176.102 ms on the original
NTSC console with Expansion Pak and direct SummerCart64 boot.
The four reciprocal pairs pass the 6,144 extended visits in
each order with matching clock and BUSY results.
The unselected scoped ROM SHA-256 was
`c765562a9993055d16eefa315c3e3d8f1744bc83dd04ef67b65c92b5db648f41`.
The guarded DPC origin, both Count halves and the fresh RI BANK
bracket qualify all six realized phases. The test uses GRT1's A
and RAM SW slots and SRT1's fixed close. Only the load and its
dependent use move.

| Placement and receiver | Quiet timing resumes for 128 bytes | Quiet timing resumes for 136 and 256 bytes |
| --- | --- | --- |
| Same page, MI_INTR | 45/44/44 | 45/44/44 |
| Same page, stopped VI_V_INTR | 42/41/41 | 45/44/44 |
| Conflict, MI_INTR | 46/45/46 | 46/45/46 |
| Conflict, stopped VI_V_INTR | 43/42/43 | 43/42/43 |

Entries give CPU spacings for opening residues 0/1/2. The 136-
and 256-byte returns agree in every matched geometry. The SP_STATUS
timings agree with stopped VI at the sampled spacings. The returned
BUSY bit remains set for 256 bytes even at spacing 70, after the
dependent-return timing reaches the quiet curve. At spacing 54
the 136-byte SP sample reads BUSY for same-page residues 0 and 2.
Same-page residue 1 and all conflicting-page phases return idle
for that descriptor at the same spacing.

The archived SRT1 320-byte control adds one to five clocks in
54 late VI visits at spacings 53–62. Both shorter continuations
match quiet in those visits. The complete cut follows an exact
phase-specific closing floor followed by the ordinary load/use
curve. It constrains the interval visible to the dependent
instruction and leaves individual bus admission and read preparation
times unresolved.

Default scorer replay rejects the archived three-clock early VI
signature in all 12 matching zero-spacing visits and rejects the
320-byte late-delay signature in all 12 Default visits within that
interval. Independent checks grade the returned register and BUSY,
the A word and RAM guards, actual DMA data, and terminal cursors.

[Scoped ROMs, paired deltas and replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-continuation-return-c765562a9993-scoped/README.md>)

## STT1 settled control after confirmed DMA completion

The original compact holdout on the first SIF1 candidate repeatedly
returned 58 CPU clocks for the phase-2 conflict VI control. Its exact
quiet reference is 55. In the closest passing control the measured
opening, primer and offer matched through the final opening tap.
Delaying both the offer and opening by 24 Count ticks retained the
miss. Annulment of the offer restored the quiet VI clocks, and the
direct SP status probe reported idle at the affected opening.
A 32-clock longer runway restored the quiet clocks across all six
phases of both store placements and both receivers.

The settled control now verifies both terminal DMA cursors and the
idle, halted SP before the sampler takes a new BANK bracket and primes
RAM. The payload and its guards remain covered. Default passed in
150.923 ms. Each of the three scopes matched its archived quiet
timings in all 24 settled visits and retained the active results.
The scorer replay rejected the captured three-clock excess, a signaled
incomplete cursor and a corrupted unused DMA word in all 24 visits
per scope. The exact path responsible for the retained post-DMA
effect remains unresolved.

[Original failure and matched controls](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-issue-floor-e54a5dc7104e-stt-holdout/README.md>)

## SIF1 short terminal issue floor

SIF1 #4118 passed on the original NTSC Expansion Pak console with
direct SummerCart64 boot. Its compact Default row passed 360 visits
in 175.585 ms. The two 264-byte treatments each passed 1,320 visits
per order. The sparse 320- and 384-byte controls each passed 1,344
visits per order. GRT1 #4113 /0 and the repaired STT1 #4117 /0, /1 and /2
held their qualified outcomes.

The guarded DPC origin and the rising RI BANK bracket identify the
six realized opening phases. The shared pre-offer primer, warm
I-cache tags, Count halves and checked offer timing are the same
for Default and the expanded scopes. The original STT1 DMA source,
destination, RAM targets and dependent MI and VI loads are shared
by both A treatments. The CPU's A slot is the sole instruction
change. Return data, SP words, RAM words, the full DMA payload and
end cursors remain covered.

For 264 bytes, the first later plateau occurs at lead 40/39/40 with
A present and 49/50/49 with neutral A, in opening residues 0/1/2.
At matched launch phase, both treatments share the earlier plateau
and the later plateau. The return reaches the corresponding quiet
floor at 67/66/67 with A or 76/77/76 with neutral A. Those edges
match across the two RAM placements and both receivers.

The 320-byte control moves the same-page plateau and preserves the
conflicting-page plateau. The 384-byte control raises both. Its
neutral-A quiet-floor match arrives at 86–87 for the conflict and
92–93 for the same-page store. The phase-matched quiet return is
unchanged by transfer length. The shift in which plateau applies
and the clip against the A-specific quiet return are distinct
from the transfer-length dependence of the later plateau. The
fixture leaves packet grants, CPU write admission and read
preparation times unresolved.

The production C replay rejects the archived models' 12-clock
early conflict return in all 12 compact A-present 264-byte
lead-48 conflict visits. The other A treatment's timing fails
160 of 312 active Default visits, and continuing the terminal
intercept through the quiet floor fails eight. All 360 Default
visits reject a corrupted unused DMA destination word in the
production guard check. The archive retains the exact clocks,
signed residuals, full phase brackets and per-mutation counts.

[Scoped ROMs, console evidence and compiled replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-issue-floor-24ecf391a861-scoped/README.md>)

## SRE1 SP successor restart

SRE1 #4120 Default passed 360 visits in 166.882 ms on the original
NTSC console with Expansion Pak and direct SummerCart64 boot.
The nine reciprocal pairs agreed across 11,916 visits in each
order, including 3,852 status-only visits.
The unselected scoped ROM SHA-256 was
`dd755670ff8e7b09a9993657a1ae8c99820f862791215a11f107b3eece4696c6`.
The guarded DPC origin, checked RI BANK bracket and both Count
halves qualify the six actual opening phases in every scope.
The two aligned sources share a checked first-page primer and
the existing clean RAM primer. Their offers both follow the
rising RI BANK witness by 460–467 Count ticks.

| DMA source | Status-only first idle at 128 bytes | Status-only first idle at 136 and 144 bytes |
| --- | --- | --- |
| Original `0x246010` | 38/39/39 | 46/47/46 |
| Aligned interior `0x246700` | 31/32/31 | 38/39/39 |
| Aligned crossing `0x246780` | 31/32/31 | 46/47/46 |

Leads are in CPU clocks by realized opening residue 0/1/2. The
crossing delays status-only first idle by 8/8/7 clocks for the
continued descriptors. Its earlier status-only delay has identical
clocks to the aligned interior source. The terminal control has
identical first idle and timing across both aligned sources.

In the ordered cut, the crossing adds 7/7/8 clocks to the same-page
continued returns and 8/8/7 to the clean-conflict returns at
spacing zero. SP_STATUS and stopped VI agree in each geometry,
and both aligned SP returns read idle at every sampled spacing.
For the original source, phase-matched first idle occurs at
55/54/55 for the same-page RAM store and at 54/53/53 for conflict.
The 136- and 144-byte visits agree for all corresponding
timing and BUSY observations. The cuts identify separate read and
completion intervals and leave column readiness and individual
grant times unresolved.

Compiled scorer replay rejects the recorded emulator BUSY at
spacing 54 in 8 of 12 original-source Default visits and the
three-clock early return in all 12 matching adjacent returns.
Replacing crossing observations with the aligned interior
result fails 36 of 120 Default clock mutations and 12 of 72
BUSY mutations. Mutations damaging both the clock and BUSY
fail both checks in all 204 Default status visits.

[Scoped ROMs, paired clocks and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-restart-dd755670ff8e-scoped/README.md>)

## IFL1 SP input-latch release

The NTSC Expansion Pak console used a direct SummerCart64 boot and
the standard neutral four-port receiver. IFL1 #4122 passed all 312
Default visits in 163.527 ms. The single-read, paired-read and
two-write reciprocal scopes and four parent-fixture holdouts passed.

The 136-byte descriptor gives independent BUSY and IO_FULL release
edges. The table gives the first spacing where each bit is clear,
in realized opening residue order 0/1/2.

| RAM placement | BUSY clears | DMEM A IO_FULL clears | IMEM A IO_FULL clears |
| --- | --- | --- | --- |
| Same page | 55/54/55 | 58/57/58 | 63/62/62 |
| Clean conflict | 54/53/53 | 57/56/56 | 61/60/61 |

The 256-byte paired-read control shifts the BUSY and DMEM IO_FULL
edges by 21 slots. Its second load uses a Count doublet to recover
the actual issue age from the guarded DPC and RI BANK opening.
Twelve Default and 48 expanded pairs per order retain IO_FULL after
a first status read sees it set. Their second words match the
omitted-read controls at the same actual age and opening phase.

B goes to a distinct word in the opposite bank. A begins to survive
one spacing slot after its IO_FULL fall in both placements and both
banks. Near the handoff, B can publish at A's address, and earlier
IMEM cases can retain both seed words. The ROM grades both words
separately from the register-bit model and checks all neighboring
words and DMA data. Replay rejects always-clear IO_FULL in 62 first
and 48 second Default observations, and clearing on the first read
in 12 Default visits. Replays also reject the incorrect post maps
and a damaged DMA suffix. The total dependent return is an
observation. The internal latch timing remains unresolved.

[Scoped ROMs, original-console packets and production scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-gap-io-full-cb0d40123504-scoped/README.md>)

## IFX1 reciprocal SP DMA destination

Both [#4127 reciprocal scopes](../cpu.md#reciprocal-dma-destination-for-sp-input-latch-release)
passed 1,644 visits on independent original NTSC Expansion Pak direct
SummerCart64 boots. The compact row passed 276 visits and took
189.3 ms in an ordinary stock dispatch. All 312 retained #4122
Default holdout visits matched their earlier checked witnesses.

| DMA destination | DMEM post IO_FULL minus BUSY | IMEM post IO_FULL minus BUSY |
| --- | --- | --- |
| `0x0400` | 3/3/3 | 8/8/7 |
| `0x1400` | 3/3/3 | 8/8/7 |

The signed spacing differences use measured residues 0/1/2. At
each corresponding residue A first survives one slot after the
sampled IO_FULL fall. Both DMA destinations preserve the same
seed-only and B-at-A apertures. The 136-byte clean conflict and
256-byte holdout retain the destination invariance at their separate
cuts. The longer status and post samples agree with the 21-slot
shift at those cuts.

The scorer replay rejects an IMEM-DMA bank-reversal prediction in
6 compact visits and 56 per expanded traversal. It independently
rejects 44 and 236 BUSY-copied-into-IO_FULL mutations, and 54 and 172
unconditional B-at-its-address mutations. Opposite-bank DMA
writes fail the unchanged-span guard. The scout's initial cursor
readback assertion was replaced with independent staged-bank and
terminal data checks because the public cursor retains the last
completed descriptor before the new offer.

The request SHA-256 is
`f89b4909309e92bcec0a1290304a4dea422f7d8b03c054e725dcd5331b8e3c3c`.
Exact ROMs, raw packets and scorer replay are in
`Accu64Validation/runs/sp-io-full-reciprocal-destination-1c72861b562e-scoped/`.
