# Indexed cache writeback qualification

[Qualification overview](../qualification.md) · [Test documentation](../memory.md)

## Short indexed writeback admission spacing

The archived #1361 prototype and an exact-ROM replay both showed the
16-dirty zero-gap penalty at +90 to +91 Count with H_START zero.
The first fixed-runner port measured +93 to +95 Count. Restoring the
original fill order and timed instruction-cache indices did not restore
the old value. Absolute issue timings remain available in the raw
packet.

The ROM scores the phase-matched response to inserted NOPs for the
16-index clean and dirty cases. Clean issue grows from the zero-gap
visit by the inserted clocks, rounded to Count with one Count of
quantization. For 16 dirty lines, gaps through eight clocks stayed
within six Count of the zero-gap duration. At the 16-clock gap, dirty
issue grew by 57 to 62 Count with H_START zero and 26 to 40 Count with
visible scanout. The ROM checks those changes with separate ranges per
case. It also checks the two-dirty issue cost, the blank 16-clock
recovery control and the ordered-access and final-SYNC contrasts.
The first phase-matched ROM used a lower bound of 27 Count for the
visible 16-clock response. Its second invocation reported 26 Count
from issue durations of 184 and 210 Count at matching phases, which
sets the lower bound. The updated scorer accepted all twelve prior
original-console packets and rejected the timing in both archived
emulator packets.

ROM `5a37b47f368c1385c8f69ad8286d90b070ddd4b4a340fc0cfc86de8811e62ed0`
used libdragon `e356bf3f56f7` on the original NTSC N64 with Expansion
Pak, direct SummerCart64 USB and four neutral controller responders.
It reported `MATCH` on four consecutive `RUN 1361` invocations.
Each capture contains 160 completed arms and 80 phase-matched
clean/dirty pairs.

The gate compared main `c3c8e2a` and the port through startup, two warm
`ALL` batches and `SHUFFLE 1`, `SHUFFLE 3735928559` and `SHUFFLE 1`.
A final `ALL` followed the targeted runs on the port. #381 matched
and produced all nine trace rows in every full batch. #1431 was the
only changed existing verdict. It reported `DIFFERENT 2` on all seven
full batches on the port. All six baseline batches matched #1431.

Separate cold, warm and targeted replays of both exact ROMs reproduced
the mismatch. Both #1431 packets from each ROM completed all 20 arms
with clean setup, data and guards. The candidate's held-linear and
live-linear successor openings were about 2,500 Count later than
main. The following retirement intervals still matched.

A three-instruction diagnostic restored the baseline stack cache
indices in the candidate and recovered #1431 on startup, warm and
both targeted runs. Moving the main ROM's #1431 stack by 24 bytes
did not reproduce the timing shift. A separate candidate diagnostic
that changed only the displayed revision and header checksum also
passed #1431. These controls leave the trigger unresolved. The exact
candidate's #1431 regression blocks the full-suite gate.

The archive for `5a37b47f` retains the exact ROMs, full USB reports,
per-ID comparison, #1361 packets and #1431 diagnostic packets.

[Fixture and decoder](../memory.md#short-indexed-writeback-admission-spacing)

### Current-main replay

The follow-up preserved #1361's fixed runner and reproduced a short-gap
bound miss on the original NTSC console. With visible scanout and 16
dirty lines, the eight-clock sweep issued in 179 Count and the zero-gap
sweep in 184 Count. Their VI phase brackets overlapped. ROM `dbafa0f9` measured this in
the full qualification and in three of twelve targeted runs. The earlier exact `5a37b47f` ROM
with the original score also measured it. The two issue durations had
already appeared separately in its calibration records.

That calibration accepted −5…+6 for this one comparison. All five captures of
the −5 miss pass the updated score. A replay that changes the same raw
sample to −6 still fails. The earlier ROM also captured a separate
+3-Count ordered-read suffix outlier in a two-dirty visit, outside that
check's +2 maximum. The archive retains that capture and the scorer
still reports its failure.

The rebased candidate used the original NTSC hardware and the archived
six full [current-main validation batches](landing.md#rom-verdicts-and-timing-placement-on-current-main)
for `ad67912`. The recorded main ROM and the `ad67912` build have the
same loadable code, with separate displayed revisions and cartridge
checksums.

All 1,066 shared outcomes matched by ID in the cold startup, warm
`ALL`, and shuffles `1`, `3735928559`, and `1`. The candidate also
matched in a final warm `ALL` after targeted runs. #1431 and #1025
matched throughout. Both targeted #1431 and both targeted #1511 runs
passed. Four targeted #1361 runs completed 160 arms each and passed.
The three targeted #544 runs were in bounds. No unexpected skips or
failures occurred in any candidate result table.

The archive for ROM
`0df1130543d11f0cabf38a912eccee421c43e095134cd55f445fc176bf3173db`
retains the exact candidate and main images, complete USB transcripts,
per-ID comparisons, raw packets, and the old-bound replays.

### Fixed VI interrupt phase

A diagnostic ROM alternated the original VI_CURRENT observer with a
cached CP0 Cause.IP2 observer at halfline 192. On original NTSC N64
hardware with Expansion Pak and direct SummerCart64 launch, the IRQ
bracket was 8 Count across the sweep and holdout. The VI_CURRENT
controls recorded brackets of 28–31 Count.

At the selected nominal offset of +324 Count, the upper-edge-to-issue
timestamps were 327 or 328 Count in all 3,520 trials. The dominant
phase-sensitive case was the visible 16-dirty eight-clock gap.
Across the sweep and a separate cold holdout, all 88 comparisons were
within −1…+2 Count and all 22 complete test runs passed. In the
neighboring +326 Count control the comparison again reached −5 Count.
At +356 Count it reached −27 Count. These offsets use the same scanout
geometry with normal automatic refresh. The apertures are relative
to CPU visibility of the VI interrupt.

An intermediate build moved the timed loop by 128 bytes and exposed
a separate ordered-read timing miss. The integrated runner pins the
70 words from IRQ arming through the final Count timestamp to the
same scratch offsets as the sweep. It uses +324 Count, checks the
measured launch window, and scores the visible 16-dirty eight-clock
contrast at −3…+3 Count.
The exact ROM `6a1126262ee4918d778419e39712de44ead3ffe5785aa0e70edc741e855d9e4e`
passed twelve targeted runs, with 160 completed arms in each. The
48 visible 16-dirty eight-clock comparisons fell within −1…+1 Count.
The cold batch and both warm batches matched all 1,068 shared verdicts
against the earlier qualified branch ROM
`0df1130543d11f0cabf38a912eccee421c43e095134cd55f445fc176bf3173db`.
The archive under the integrated ROM hash retains the diagnostic
sweep, independent holdout, raw packets, and per-ID comparison.

### Adjacent short dirty populations

Version 4 measures 1, 2, 3, 4 and 16 trailing dirty lines in the
same 16-index CACHE body. The clean controls hold the same resident
words. The assembly from the fixed Cause.IP2 observer through
publication and invalidation checks is byte-identical to version 3.
The host reports each dirty-minus-clean issue duration and the change
when a matched pair adds one line.

The cold scout used direct SummerCart64 on the original NTSC N64
with Expansion Pak, four neutral controllers and an isolated 4 Kbit
EEPROM image. It completed all 400 arms, with every timing aperture,
device and data check valid. The inherited ordered-read limit
flagged one +3 Count observation in the new three-line group.
Version 4 grades admission and final SYNC for the new populations
and retains their raw ordered-read samples. The original ordered-read
checks still apply to two and 16 dirty lines.

Both independent cold boots of calibrated ROM
`22dee7f67a70cf3027274a5c0f3b2ecdbabb307fe0783a38f948ee4ad81c3a39`
passed all 400 arms. Their issue launches were 327–328 Count after
the upper IP2 timestamp. The table gives dirty minus clean issue
time in Count, with the two VI modes shown separately.

| Dirty lines | 0 NOP blank | 0 NOP visible | 4 NOP blank | 4 NOP visible | 8 NOP blank | 8 NOP visible | 16 NOP blank | 16 NOP visible |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | +1…+3 | +1…+3 | +1…+3 | +1…+3 | +1…+3 | +1…+3 | +1…+3 | +1…+3 |
| 2 | +3…+5 | +3…+5 | +3…+5 | +3…+5 | +3…+5 | +3…+5 | +3…+5 | +3…+5 |
| 3 | +5…+7 | +5…+7 | +5…+7 | +5…+7 | +5…+6 | +5…+7 | +5…+7 | +5…+7 |
| 4 | +9…+11 | +9…+11 | +7…+9 | +20…+22 | +7…+9 | +7…+9 | +7…+9 | +7…+9 |
| 16 | +93…+95 | +114…+117 | +63…+65 | +84…+85 | +34…+35 | +54…+56 | +31…+33 | +31…+33 |

In phase-matched cohorts, the fourth dirty line added +2…+6 Count
at zero NOPs with visible scanout and +14…+16 at four NOPs.
The corresponding four-NOP blank increment was 0…+4 Count.
Each pair's final SYNC difference was zero. These measurements
localize the admission cost to specific burst and spacing conditions.

The detached Mupen core `0df8ed7355a402f97…` rebuilt to the archived
hash under reference lock `2f3fe7c4…`. All 400 functional visits
completed in each option. Its two-entry option gave +6 Count for
three lines at zero spacing and +11 blank or +14 visible for four
lines. At four NOPs with visible scanout, it gave +8 Count and its
slower counterpart gave +9. The short-run measurements have their
own Count brackets. Some native launches fall outside the ROM's
physical aperture, including the four-line examples above.

The first rebase onto `14c36fd` exposed a #1160 cold timing failure
in the forward four-row list-placement control. Its CURRENT contrast
was −120…−40 Count and raw DP was −92…−27. Growing the legacy
population array moved it out of small data. The resulting section
shift moved #1160's resident placement pointers from `8005F4D8` to
`8005F4C8`, even though the timed instructions stayed at the same
addresses. The final population selector retains the original
small-data object. The linked #1160 pointers and every other overlay
then matched main, with the existing #1160 scoring intact. The
corrected cold run measured −416…−336 Count for CURRENT and
−401…−335 for raw DP in that arm and passed #1160.

The layout-preserving ROM
`8a716d9671eca6e55db0d7c43c0542969790947dd2e3d0aecea8c1ae1dcf5a95`
matched all 1,070 current-main outcomes in cold startup, two warm
`ALL` batches and shuffles `1`, `3735928559` and `1`. A scoped
`RUN 1361` after the shuffles passed all 400 arms. With visible
scanout and four NOPs, the four-line surcharge across the three
calibrated captures was +19…+22 Count. In those phase-matched
cohorts the fourth line alone added +13…+16 Count after subtracting
the three-line surcharge.

| Capture | RAW 1361 SHA-256 |
| --- | --- |
| Calibrated cold A | `7a8475fc29c228e26ad76b26e438c90fcd7f34785fd1f3773d84ced2ea4d3775` |
| Calibrated cold B | `a309382e1c71bde0eda7b850f9342c621f5aa22f97583f929350110f3f35a8f4` |
| Layout-preserving cold | `46443da430a43a13a5a0e30f05104957a0c38e64e1d8fff0127173728db5b56f` |

The ROM-hash archive retains the hardware and native packets,
phase brackets, per-ID checks, and first rebase failure at
`Accu64Validation/runs/8a716d9671eca6e55db0d7c43c0542969790947dd2e3d0aecea8c1ae1dcf5a95/`.

## Four-line launch-phase sweep

Two reciprocal direct SummerCart64 NTSC cold boots of ROM
`9f5a06dd16448c189396ed708785773f589b743b2fbc66821ee428c8a9377358`
completed 320 arms per boot with Expansion Pak, neutral controllers
and the original automatic refresh setting. The legacy 400-arm
profile matched on both boots. The calibrated runner changes only
the copied first instruction's launch immediate. It keeps the
original Count and Cause.IP2 reads and the generated CACHE body.

| Requested shift, Count | Issue opening | Ordered opening | Visible 0 NOP | Visible 2 NOP | Visible 4 NOP | Visible 8 NOP |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| −24 | 304 | 815…818 | +10…+11 | +7…+9 | +7…+9 | +14…+16 |
| −12 | 316 | 827…829 | +10…+11 | +7…+9 | +7…+9 | +7…+9 |
| 0 | 327…328 | 839…842 | +9…+11 | +7…+9 | +21…+23 | +7…+9 |
| +12 | 340 | 851…853 | +10…+11 | +22…+25 | +7…+11 | +7…+9 |
| +24 | 350 or 353 | 863…866 | +26…+30 | +11…+13 | +8 | +8 |

Both openings are measured in Count from the upper IP2 timestamp.
Issue costs are signed dirty-minus-clean Count. With blank H_START
they are +9…+11 at zero NOPs and +7…+9 at the other spacings.
At the four visible peaks, the launch shift plus the NOP time before
the first dirty index totals +24 Count. The intersecting
visible-minus-blank issue contrasts at these peaks are +5…+8,
+12…+14, +14…+17 and +15…+19 Count in increasing launch order.
The corresponding ordered-access contrasts include zero. Every
dirty-minus-clean final SYNC differential is zero.

The +24 control reaches two openings because the wait for the shifted
epoch changes the exit phase of the issue gate. Both are stored with
their eight-Count IP2 brackets and overlap the matched comparison
windows. The initial scout applied the ordinary relative opening check
to this later epoch. All 64 +24 rows per boot showed the same aperture
miss, with their data, phase ordering and device checks intact. The
shifted profile grades the measured aperture separately. The original
327–328 Count aperture and its issue bands remain in use at zero shift.

The first per-cell score missed eight shifted pairs on a third cold
boot despite matching phase and functional checks. The four peak
contrasts in that boot were +5…+6, +11…+15, +13…+19 and +15…+18
Count against blank. A later pilot measured +13 Count at the +24
peak, below its provisional +14 minimum. The maintained score checks
that the three shifted peak contrasts each exceed the combined
two-Count quantization allowance of the four contributing durations.
The original phase and blank controls retain the original paired
issue checks. The packet keeps the complete signed variation.
The −12 Count visible control applies the phase, data and final SYNC
checks, with its issue cost exported as an observation. In the
contrast pilot the nominal four-NOP score was still applied at −12
and rejected four clean +8…+9 Count observations. The corrected
scope applies that score only at the original phase.

The exact main replay independently measured +24 Count for one
visible four-NOP pair at the original phase, against the existing
+19…+23 band. The issue brackets intersect at +328…+335 Count. The
ordered and final SYNC differences are zero and all data guards pass.
The original score reported that original-phase miss.

Eight reciprocal phase sweeps on rebuilt main `f7bc53e` later
reproduced both limits of the original-phase variance with the
original runner and grade. The seventh sweep's reverse SYNC pair
took 89 Count clean and 107 dirty. Its Count brackets intersect at
+328…+335 from the VI edge. The eighth sweep's reciprocal pair
took 88 and 112 Count, with both brackets +328…+336. In both
pairs the through-order duration is identical across cache
preparations and the final SYNC is two Count. The intermediate
candidate's distinct-read pair independently returned +18. The
sweep preserves the original 327–328 upper-edge aperture and grades
the signed issue cost at +18…+24 for this visible four-line,
four-NOP comparison. The raw apertures retain variation within
their brackets. The other population, spacing and phase checks
keep their previous bounds.

On the scored ROM with lock `46208f0456a3`, both three-entry CPU
trials complete all 320 arms with clean data and device checks.
At the four physical peaks, ares and Mupen still measure +7…+9 Count
of dirty-minus-clean issue cost. Mupen also misses the actual launch
range in some visits. Native comparisons retain those raw samples and
calculate phase-matched errors where both apertures intersect.

The ROM, raw captures, build pins, layout comparison and signed
results are in
`Accu64Validation/runs/1af402c71a092e6beea8baa80ebef7b70e259637f68c7ce1e01ad7aef87db6c4/`.

[Fixture and decoder](../memory.md#four-line-launch-phase-sweep)

## Fourth-line timing with the first dirty index fixed

The version 6 profile runs 320 arms per boot. The
original NTSC Expansion Pak console used direct SummerCart64,
four neutral controller ports and an isolated 4 Kbit EEPROM.
The test retained halfline 192, the same IRQ and issue gates,
the original ordered-read and SYNC suffixes, and unchanged
CACHE instruction addresses within each comparison.

Indices 12–14 write back the same three tags in both arms.
At index 15 the cached word is `0000290F` and the backing
canary is `0000180F` at issue in both arms. After the timed
visit the clean arm must retain the canary and the dirty arm
must publish the cached word. The following invalidation and
untouched-word checks run on every arm. Both fourth-line
TagLo reads returned `0001BAC0`, which identifies the valid
tag in each arm. The first scout's distinct clean-tag
expectation failed on hardware and both emulators, and the
backing check replaces that interpretation of TagLo.

Both origins retain their own blank and visible pairs.
The scanout contrast subtracts the blank four-minus-three
issue interval from the visible four-minus-three interval.
The additional origin contrast compares those two scanout
contrasts at intersecting apertures. It does not change the
legacy #1361 grade. The observed extra issue delay separates
the fourth arrival at a fixed first dirty index from the
original shifted-population comparison. First writeback
completion remains unobserved inside the timed body.

Two independent cold boots of ROM
`1eb3ae8d81432a017de2c48fee635246df83e394cc78ddc4a0579d298947e59c`
passed all 320 arms, with relay-command off intervals of 35.106 and
31.294 seconds. The phase intersections held for all 160 fourth-line
pairs, 80 scanout contrasts and 40 origin contrasts in each packet.
At the four prior peaks, visible minus blank of the fourth-line
issue cost was as follows.

| NOPs | Phase offset, Count | Original origin, Count | Origin +384 bytes, Count |
| ---: | ---: | ---: | ---: |
| 0 | +24 | +14…+19 | +16…+21 |
| 2 | +12 | +14…+18 | +14…+18 |
| 4 | 0 | +12…+17 | +11…+16 |
| 8 | −24 | +5…+8 | +5…+9 |

The adjoining offsets span −1…+8 Count. Advancing the
origin changes the scanout contrasts by −3…+6 Count across
the measured cells. The four peaks persist at both origins.
The separate ordered-access scanout contrasts span −2…+2 Count.
All final-SYNC scanout contrasts are zero.

Both selected emulator receipts use lock `6515ba671133` and pass
the cache and device guards. Ares measures 19–21 Count for the
fourth issue across all matched visibility and phase controls.
Mupen's qualified fourth-line differences are −1…+1 Count.
Against the phase-matched physical pairs, the signed fourth-line
issue residual is −5…+20 Count for ares (160 pairs) and
−25…0 for Mupen (83 pairs). The native phase
misses remain in the archived packets.

The archive keyed by the scored ROM SHA-256 under
`Accu64Validation/runs` retains both raw cold packets, the full
default transcripts, the legacy profile checks and both emulator pins.

[Scope and decoder](../memory.md#fixed-first-dirty-index)

## First dirty line visibility to RSP DMA

Two independent direct SummerCart64 boots of ROM
`6dab40bc4872f524b9076c54df072e6e987167111a9465c3beb8e30d93a3375b`
pass all 1,056 visits on the NTSC Expansion Pak console with four
neutral controllers, the 900-cycle receiver and isolated 4 Kbit
EEPROM. One capture runs the scope from startup. The other runs it
after the six default-suite batches and the four older #1361
scopes, with the same device and cache preparation. Each has 480
DMA/dry pairs and 480 three/four-line pairs with intersecting
issue apertures. Each DMA visit also has matching release brackets
in both clock-only visits. The first dirty line's backing address
is `001BA140`. The four CACHE instructions in the burst remain
at `801BA7C0`, `801BA7D4`, `801BA7E8` and `801BA7FC`. The
v6 runner image matches the original qualification's bytes.

| Scanout | Dry four-minus-three at offset 0, Count | DMA minus dry in issue duration, all offsets, Count | Last old / first new at offset 0, offer markers after issue opening, Count |
| --- | ---: | ---: | --- |
| Blank | +1…+3 | −1…+5 | +61…+84 / +75…+103 |
| Original visible | +17…+24 | −6…+37 | +61…+79 / +73…+89 |
| H_START +32 dots | +1…+3 | −1…+5 | +63…+84 / +73…+96 |

Every early control returns the old tag and every late control
returns the new tag. Across all delays, the standalone capture
records 241 old / 239 new and the gate capture records
236 old / 244 new. The table combines the last observed old and first
observed new visits across both populations using the separately
measured CPU-visible offer markers. Those brackets include signal
propagation. The copied word is the direct old/new observation.
The fourth-issue peak is absent with the horizontal window shifted by
32 dots across these five offsets. The DMA-minus-dry ordered suffix
difference stays within −1…+1 Count. The issue differences include
variation within the intersecting launch brackets.

Native replays use lock `0ffc177eaf67` and the same ROM.
The selected Mupen core and the opt-in 404–425 Count scanout
pause with 22-clock blanking both return all 480 old words.
Both also time out waiting for the initial clear Cause in all
96 clock-only visits, with raw MI.SP high at termination. Their
DMA sample times therefore lack qualified offer-marker brackets.
At offset zero, on the dry arms, the pause model gives +11…+13
Count for four minus three under both visible windows.
The selected ares passes the scope's endpoint and integrity checks
and returns 394 new words. These include
155 and 150 old observations from the two physical captures
at matching release and issue apertures, or 120 and 119 when also
requiring overlapping offer-marker brackets.

| Packet | SHA-256 |
| --- | --- |
| Standalone console | `5137a4e834a18ab4ac23e8085524c521336f5edeb4e05781e1c630f73d5ca531` |
| Console after full-suite gate | `84cdbeb70d0f05773fc2460179ffc84b8acdc5c51a56a5c2d7e7b84acc183ece` |
| Selected Mupen | `e6fb330372351b697916dd8a5327128785e2c87829ae29a25de5165696311a37` |
| Mupen queue-pause trial | `785911df8759beafbf082c8830b5879434b22bd6615a01dbd93cc2808aee3b09` |
| Selected ares | `1b8bb351bbafb793270e399c4b4f52fb73e0e9e08a9376d20025438a8a76c350` |

[Scope and decoder](../memory.md#first-dirty-line-visibility-to-rsp-dma)

## Reciprocal Count halves and CP0 register dependencies

The version 7 profile measures the blank 16-line, eight-NOP,
ordered-read workload and the visible four-line, four-NOP, SYNC
workload. Each visit includes clean and dirty cases at both Count
halves. The legacy and fixed-first-index copied runners are
byte-identical to main through all 2,048 bytes. The CACHE generator
and body addresses are unchanged. The new runner adds Count witnesses
outside that body and retains the raw IP2, Count and beam brackets.
CACHE timing differences are reported alongside the unchanged legacy
timing grades.

The first isolated direct SummerCart64 capture used calibration ROM
`c5048750fc5cc547a006803ef2446fcb853901b60b0cc067349ae381fe176e23`.
Its four-arm cohorts overlap at both the issue and ordered-access
apertures. The blank reciprocal issue differences in both visits are
+2 Count and +2 CPU clocks. Endpoint rounding contributes two of the
four CPU clocks suggested by the raw Count difference. In visible
visits the reciprocal issue difference is +2 to +6 Count and
+2 to +10 CPU clocks. Each visible ordered-access bracket spans three
CPU clocks, while the ordered gate and through-order intervals move.
The signed quantities concern the complete measured paths.

The standalone register-only measurements give 83 CPU clocks for
16 immediate Cause→ANDI or Count→SUBU operations and 67 for the
matched spaced sequences. Both Count halves give those same clock
durations. In the immediate Count arm opening in half 1, the last
SUBU computes 39 and the later copy of its MFC0 destination is
40 above the opening Count. Both values are retained. The calibration
scout initially flagged that combination; the maintained check grades
the directly observed value and runs independently of an MI transition.

The scored ROM
`7e28c35c3b99bd8f0b84707d0d8e037fb7911770c6ca72086079df522b64f467`
passed 16 CACHE and 16 CP0 arms on each of two independent cold
NTSC SC64 boots with Expansion Pak. It also passed after the full
default-suite comparison. Both cold boots report eight Count between
the IP2 brackets. The issue begins at +327 or +328 Count from the
upper IP2 sample. The ordered start is +839 to +842 Count. All
comparisons below use intersecting measured apertures. The reciprocal
quantity is dirty half 1 minus clean half 0, less dirty half 0 minus
clean half 1.

| Workload | Dirty minus clean, Count | Dirty minus clean, CPU clocks | Reciprocal issue, Count | Reciprocal issue, CPU clocks |
| --- | ---: | ---: | ---: | ---: |
| Blank, 16 dirty, distinct read | +34 to +35 | +68 to +70 | +1 | 0 |
| Visible, four dirty, SYNC | +18 to +24 | +36 to +48 | −4 to +6 | −10 to +10 |

The two cold blank boot captures give the same rounded shift in all
four reciprocal comparisons with no shift in the reconstructed issue
duration. The visible SYNC bracket remains three CPU clocks. Its
reciprocal through-order contrast spans −2 to +2 CPU clocks.

On sealed lock `6515ba671133`, selected ares reproduces all CP0
checks. Selected Mupen's immediate bodies take 67 clocks, the same
as its spaced bodies, and its Count arm does not reproduce the one-Count
operand difference in half 1. Its cache-profile IP2 widths are six or
seven Count. The signed issue residuals below compare dirty-minus-clean
pairs with matching visible state, Count halves and issue apertures.
The packet also retains the signed ordered and through-order residuals.

| Workload | ares minus N64, Count | Mupen minus N64, Count |
| --- | ---: | ---: |
| Blank, 16 dirty, distinct read | +285 to +286 | −35 to −34 |
| Visible, four dirty, SYNC | +56 to +62 | −24 to −18 |

The archive at
`Accu64Validation/runs/7e28c35c3b99bd8f0b84707d0d8e037fb7911770c6ca72086079df522b64f467/`
contains both cold raw packets, the post-suite observation,
the legacy scope packets and pinned native comparisons.

[Fixture and decoder](../memory.md#reciprocal-count-halves-and-cp0-consumers)

## Indexed D-cache writeback placement and ordered reads

ROM `70e9981b58b3ee8a27bdcd1f7d2cf103bec372d41e13a86d25e5e62155f2962d`
uses libdragon `e356bf3f56f7`. Two independent cold NTSC boots with
direct SummerCart64, an Expansion Pak and four neutral ports each
completed 1,296 arms. Every arm passed the resident and backing
checks, writeback, invalidation, read result, idle devices and guards.
The preceding large-population sweep has its own ROM and
qualification.

| 16 dirty, sweep issue with SYNC suffix | VI off | H_START zero | Visible RGBA16 |
| --- | ---: | ---: | ---: |
| Leading | +72…+111 | +71…+72 | +84…+108 |
| Trailing | +67…+109 | +67…+69 | +74…+112 |
| Spaced | +31…+33 | +31…+33 | +31…+33 |
| Leading indices across two physical regions | +71…+74 | +71…+73 | +84…+107 |

All entries are same-visit dirty minus clean in CPU Count. One and
two dirty lines give +1…+3 and +3…+5 Count across the SYNC layouts.
In phases 192/+256, 192/+768 and 416/+1216, visible leading 16
costs +92…+94, +84…+85 and +105…+108 Count respectively. The
split leading arm follows those ranges closely. The sparse arm
keeps a smaller penalty across all phases. The raw packets preserve
the slower VI-off visits and the separate trailing phase results.

The measured SYNC suffix gives −1…+1 Count dirty minus clean.
Every first KSEG1 observation returned the expected word before
the common final SYNC. For visible 16-line arms, the first-read
dirty-minus-clean spread is −5…+40 Count for the backing target and
−1…+40 Count for the distinct target. Subtracting the distinct
read's paired change from the backing read's paired change gives
−21…+22 Count. This keeps the occasional longer reads visible and
leaves both signs possible for a same-target penalty under this
schedule. It gives a CPU observation after the sweep.

The ares comparison retains all 20 machine objects of pinned
cursor executable `86513b667841…`. The capture-only host relink
raises the frame limit from 1,100 to 6,600. All functional checks
pass. Its 16-line issue contrast with the SYNC suffix stays at
+319…+321 Count across placements and modes. All 648 paired issue
contrasts fall outside their corresponding physical envelopes.
The visible ordered-read contrasts for 16 lines stay within one
Count of zero on ares. The separately archived 6/11 trial used
the previous large-population ROM.

Both independent full default startup batches match all 853
outcomes by ID. The strict #1157 checker records the same
−808-byte opening on both. The exact ROM, raw packets, signed
per-visit results and full startup comparisons are in
`Accu64Validation/runs/70e9981b58b3ee8a27bdcd1f7d2cf103bec372d41e13a86d25e5e62155f2962d/`.
[Fixture and decoder](../memory.md#indexed-d-cache-writeback-placement-and-ordered-reads)

## One-clock openings at fixed writeback placement

Two cold direct SummerCart64 NTSC boots of ROM
`154378ce453a1381b24bb2841eb278cbed4c189e24d199f3e6447d3b9efdb519`
completed 768 arms each with an Expansion Pak, libdragon
`e356bf3f56f7`, and four neutral ports with the 900-cycle
receiver. #1468 uses its existing `1E0000` and `3E0000`
arenas. The fixed CPU-age pair is measured from the upper
stamp of the 32–34 Count beam-transition bracket.

All 384 four-arm groups resolve an exact one-clock issue shift.
In all 192 two-line groups, both the clean and dirty arms also
shift ordered entry by one clock. In the 16-line groups both
ordered entries satisfy that comparison in 27 SYNC, 32 backing
and 29 distinct groups out of 64 each. The packet retains the
other observed ordered-entry ages, including visible cases
whose CACHE durations changed across the shift.

The SYNC sham takes three elapsed clocks at the ordered step
and four at final SYNC. Among the 91 groups with an exact
one-clock shift at ordered entry, 73 change the dirty-minus-clean
ordered result in raw Count, by up to two ticks, while the
elapsed result remains zero. In the 128 corresponding two-line
load groups, 26 change only in Count and 77 change in elapsed
clocks. Their elapsed late-minus-early dirty surcharge ranges
from 0 to +2 clocks for the backing word and −2 to +1 for the
distinct word. The measured bounds describe the tested read
addresses and launch conditions.

| CACHE issue contrast | Two dirty | Sixteen dirty |
| --- | ---: | ---: |
| Blank leading or trailing | +8 | +143…+144 |
| Visible leading | +8 | +194…+204 |
| Visible trailing | +8 | +182…+194 |

The table gives dirty-minus-clean elapsed CPU clocks over
both openings. All three suffixes take three clocks to
dispatch. The absolute backing read takes 43–74 clocks,
and the distinct read 35–74.

Both native replays under parent lock `6515ba671133` retain
the device and data witnesses. Selected `bd2c39f6…` measures
three clocks in both read suffixes and fails their minimum
service check. The detached `5c66206d…` parent measures
35–36 clocks and passes the structural phase profile.
Both take 2,051 clocks for every clean and dirty sweep,
versus 5,123 for clean on console. Their exact issue-age
comparisons therefore have disjoint ordered-age brackets
with console. The native read durations are absolute
observations rather than same-phase ordered residuals.

| Packet | SHA-256 |
| --- | --- |
| Cold SC64 A | `aae44746f0589f11cea4820fabaa43a7d50a2dda9c56448e4e534cf9b7d67f3d` |
| Cold SC64 B | `77015646af92421decafaee6afba6852a3fe7478fb68419545539f8d1fedb7d9` |
| Selected Mupen | `a1fd7c76fe1384cdad80b92da0df1dfa30e48c665a8da07544625d07fe6a8d01` |
| Detached quiet-read Mupen | `85aeebb5a6087f0926e436daa9e515c8855c226b1a81c4b5948485ff6694617f` |

The ROM-hash archive retains the raw packets, phase
comparisons and the exact native capture builds.
[Fixture and decoder](../memory.md#one-clock-openings-at-fixed-writeback-placement)

## Indexed D-cache ordered read locality and dwell

Version 2 ROM
`a0d9995eed6d93606e1ef714ee9acfcc5ab3e0f0e6416d299ca28d4a804935c2`
passed all 180 functional arms on each of two cold direct SC64 NTSC
boots with Expansion Pak and four neutral ports. The original
placement fixture's loadable image matches its qualification.
The backing, cached reload, and neighboring guard checks passed
on both native engines as well.

Actual issue-end to ordered-access dwell was 5, 68, or 1,028 Count.
Every clean/dirty ordered-access phase bracket overlaps with
H_START zero or visible. Clean blank same-row reads take 18 Count.
The two different-row targets both take 22. Blank dirty-minus-clean
ordered reads of the same-bank different row add one Count at the
first two dwells and zero or one at the longest. The different-bank
target gives −1…0 at all three. Visible scanout produces separate
positive tails. With the same-bank different-row target, the
ordered-read contribution beyond issue is +1…+24 Count even at
1,028 Count dwell. The matching SYNC arm is 0…+1. These are signed
paired observations at the measured phase and do not assign a
writeback deadline.

Pinned Mupen still reads in 1–2 Count and misses 81 of 90 signed
through-order bands. Pinned ares reads in 18–21 Count and misses
70 of 90. Both keep all final SYNC contrast bands. The ROM-hash
archive retains all absolute brackets, raw data, exact components,
and signed address/dwell comparisons.
The full default cold comparison of main `d223821` and candidate
`02631d5` matched all 872 outcomes by ID with zero unexpected
results. Their default ROMs differ only in the displayed revision
and ROM header checksum. The transcript pair is in the locality
archive and covers both standalone follow-ups.
[Fixture](../memory.md#indexed-d-cache-writeback-placement-and-ordered-reads)


## Paired 16-line indexed D-cache writeback

ROM `ff1f73a9d1fe2935f9ccf6b1d972400f2187236da7641ebc21b2403e41fcdb77`
passed all 96 paired arms on each of two cold NTSC direct
SummerCart64 boots with Expansion Pak and four neutral controllers.
The relay off intervals were 5.030 s and 5.021 s. Each opening
straddled VI_CURRENT 190 to 192 and each post-SYNC sample still
read 192. The table pools the two visits per boot, both backing
bases and both store counts. Each dirty surcharge uses its
own overlapping all-clean opening.

| Launch | Measured edge-to-issue bracket hull (Count) | Leading 16 minus clean (Count) | Spaced 16 minus clean (Count) |
| --- | ---: | ---: | ---: |
| Early | +2…+97 | +102…+103 | +31…+33 |
| Late | +261…+317 | +71…+73 | +31…+33 |

The early brackets usually end at +35…+37. The first visit on
each boot reaches +97. Most late brackets begin at +261 and end
at +294…+296, with one later aperture per boot. The raw packets retain
each bound and every comparison's actual overlap. Absolute issue
durations are 2,561–2,562 Count clean, 2,633–2,664 leading and
2,593–2,594 spaced. The post-issue SYNC bracket takes one Count
in every arm.

Late minus early lowers the leading dirty surcharge by 30–32 Count.
Spaced changes by −2…+2. Changing either the backing base or the
cached store count changes matched surcharges by −2…+2. In the
marked visits, the untouched cached neighbor replaces the
uncached backing marker on every dirty witness line. The marker
survives on every clean witness line. The marked-minus-sham
surcharge is −2…+1. This establishes whole-line writeback by
the post-SYNC readback. The exact publication interval for a
separate bus client is still unmeasured. The leading late arm
repeats the earlier +71…+72 result within variance. The paired
matrix recovers about 31 Count of the historical 65–67 Count gap.

The scoped ares replay uses the same diagnostic body with only
the paired test selected at startup. Under lock `a49d2fc7`, all
96 functional arms pass. Ares adds +319…+321 Count for either
dirty layout. Compared with the intersecting console openings,
the surcharge is +216…+250 Count high for leading and +286…+290
for spaced. The ares clean issue baseline is 1,025–1,026 Count.
The two historical placement and trailing ordered-read controls
remain available and passed on the candidate. Both default cold
runs match all 1,015 result outcomes by ID. Their common optional
#1362 skip is visible in the transcripts. Exact ROMs, raw packets,
scope patch, emulator identity and signed comparisons are in
`Accu64Validation/runs/ff1f73a9d1fe2935f9ccf6b1d972400f2187236da7641ebc21b2403e41fcdb77/`.
[Fixture and decoder](../memory.md#paired-16-line-writeback-under-blank-video)

## D-cache index writeback and invalidate

Tests 32–35 were integrated on top of `13d5e94` using the
[pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `3d2868063cc7c7c97508580bd710e65f79c88aff7d89ee62527a2d32a1a4703d`.

### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
the final ROM from volatile USB after a 5.030-second power-off interval.
The Teensy supplied neutral input on all four ports. The full batch
completed 557 rows and recorded 197 exact matches, 126 timings in range,
231 observations, and the expected breakpoint. The documented
X7 difference (139) and fast port 2 INFO fixture timing (539)
were the only exceptions.

For each population, the table records eight sweeps from the
integrated ROM's cold boot and targeted rerun. Two earlier boots
contributed 16 calibration sweeps per population. The timed
instruction words match across those ROMs. One calibration rerun at
16 dirty lines took 2,672 Count. The upper bound was set to 2,688
to include that sample with margin. Every cached
value, old backing word, writeback and invalidation check passed.
The signed differences use the integrated ROM's N64 medians as
references.
[Test schedule](../cpu.md#d-cache-index-writeback-and-invalidate-timing)

| Dirty lines | Integrated N64 Count | Calibration Count | Accepted interval | N64 median minus clean | v23 Count | v23 median minus N64 |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 2,561–2,562 | 2,561–2,562 | 2,561–2,562 | 0 | 1,025–1,026 | -1,536 |
| 16 | 2,635–2,636 | 2,635–2,672 | 2,630–2,688 | +74 | 1,025–1,026 | -1,610 |
| 128 | 3,251–3,294 | 3,251–3,291 | 3,240–3,310 | +707.5 | 1,025–1,026 | -2,243.5 |
| 512 | 5,419–5,458 | 5,415–5,459 | 5,400–5,480 | +2,891.5 | 1,025–1,026 | -4,428.5 |

### Activity witnesses and emulator comparison

Each N64 sweep kept SP halted, PI and SI idle, AI disabled with
zero length, and VI control zero. The sampled DPC status values were
`0x80`, `0xa8`. No command, DMA or scheduled-range bits were set.
DPC START, END and CURRENT were stationary. PIPEBUSY deltas were 0–7,650 in the 24-bit counter. The independent standalone
activity holdout showed the same distinction between the latched
status and actual range activity.

Sealed Mupen v23 ran the same Accu64 ROM and passed the data
and invalidation checks. The timings remained near 1,026 Count
at all four dirty populations.

### Standalone activity holdout

The standalone holdout ROM SHA-256 was
`6602c9122d5967352113942b6e3c7c3970673588c4171922165c366923c9167d`.
It retained the original timed instructions and added peripheral
snapshots before and after the sweep. All 16 sweeps passed their
data and invalidation checks on the N64 and both selected emulators.

On N64, DPC_STATUS stayed at `0xa8`. START, END and CURRENT stayed
at `0xdfcda8`, `0xf3fff8` and `0x000000`. AI_LEN stayed zero.
Both DPC_CLOCK and DPC_PIPEBUSY advanced, with deltas of 3,567–7,457
in each counter across the sweeps. In Accu64, DPC command busy,
DMA busy, and queued range flags are checked separately from cursor
movement. The counter deltas and PIPE_BUSY alone are diagnostic.

| Dirty lines | N64 Count | Mupen v23 Count | v23 median minus N64 | ares v15 Count | v15 median minus N64 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 2,561–2,562 | 1,026 | -1,535.5 | 1,025–1,026 | -1,536.5 |
| 16 | 2,634–2,635 | 1,026 | -1,608.5 | 1,346 | -1,288.5 |
| 128 | 3,250–3,287 | 1,026 | -2,242.5 | 3,585–3,586 | +317 |
| 512 | 5,450–5,459 | 1,026 | -4,426.5 | 11,265–11,266 | +5,813 |

Selected ares v15 kept the DPC cursors and AI_LEN at zero with AI
DMA disabled. The standalone raw packet SHA-256 values were
`6289add3490432b1433a0dc05f5db181bca5200d7ec5a11feecdf4c0e8149238`
(N64), `b83bc7267924dfdee52b776f065953b415396b578809a347ebbaa8cc1a7888e5`
(Mupen), and `cf6ea5d5f53b15542b5bd9ac1b13595e217f2eef30822e25c86372955f715cef`
(ares).

### USB and optical verification

The final cold report sent 56,652 bytes in 0.280 seconds.
USB round trips for IDs 24, 524 and 32–35 completed on all three boots.
Raw timing and device snapshots were checked against the result
rows. The three corrected 640×480 optical packets from the final
boot matched its USB reports.

### Fixed snapshot placement landing

Tests 32–35 now write each live measurement record to the reserved
scratch address `A01BC778`. The record fits in one 2 KiB RDRAM page.
The test copies it to the retained USB trace after refresh resumes.
In the failing layout, `index_traces` moved 64 bytes and the last
pre-Count store of #34's fourth sweep crossed into the next page.
The paired diagnostic reproduced 3,257–3,260 Count with that crossing
and 3,252 Count with the stores on one page. All data checks passed.

The landing comparison used the original NTSC N64, Expansion Pak,
four neutral controllers, direct SummerCart64 USB launch, and
libdragon `e356bf3f56f7`. Both ROMs ran the default suite on independent
cold boots and each ran a warm `ALL` without a reset.

| ROM | Tested revision | SHA-256 |
| --- | --- | --- |
| Main code | `8e69c28` | `9c6a908490df34599d3cdce3a2824ebada7632f7844bcbf1c1aa44ceba78d352` |
| Snapshot placement | `9ceaaa8` | `1147bf092ed09c00cfce2024f6b5abf0670e4d6e5b13423156b42b32308fd0df` |

Rebuilding current main at `be8aa30` and the rebased fix at `ce26478`
changed the displayed revisions, header checksums, and debug source-line
entries for two comment edits. All executable instructions and test data
matched the tested ROMs for their respective builds.

All 1,050 verdicts matched by ID in both the cold and warm comparisons.
Each candidate batch recorded 413 exact matches, 145 timings in bounds,
280 observations, one expected fault and 211 expected skips. The eight
#34 sweeps took 3,251–3,255 Count within the existing 3,249–3,255 band.
USB reruns of #24 and #524 completed after the full batches. The OBS
capture helper timed out before producing a screenshot.

The validation archive under the tested candidate hash retains both
transcripts, the ROMs, the per-ID comparison, and the build equivalence
checks.

### Count halves and starting-row controls

A scout ran the ordinary 512-index loop on an NTSC N64 with an
Expansion Pak and direct-boot SummerCart64. Scanout crossed an
empty field before stopping. Refresh was paused after a rising RI
bank edge. The fully cached launch path made a dependent KSEG1
read of the chosen page and then used a register-only gate.
Count triplets checked each of six CPU/RCP opening phases and
resolved the exact duration. The first-page scout ran in both test
orders on two independent boots. An adjacent-page control changed
only the final read and its expected value.

| ID | First writeback page, CPU clocks | Adjacent page, CPU clocks | Largest spread at one fixed phase, CPU clocks |
| ---: | ---: | ---: | ---: |
| 32 | 5,123 | — | 0 |
| 33 | 5,259–5,266 | 5,266–5,273 | 6 |
| 34 | 6,491–6,495 | 6,498–6,505 | 6 |
| 35 | 10,749–10,759 | 10,756–10,765 | 9 |

In #33, opening the adjacent page produced both 5,267 and 5,273
clocks at phase 2. The enclosing DPC CLOCK snapshots advanced
4,413 and 4,417 RCP clocks, respectively, consistent with the
six-CPU-clock difference. Both visits had stationary DPC cursors.
The earlier short-train scope sees the first sustained-service
stall near the sixth dirty writeback. The whole-sweep bracket
leaves the specific writeback behind the extra delay unresolved.
The dirty grades retain the established preparation and Count
limits because both page treatments still spread at a fixed phase.

#### Locating the #33 spread

The follow-up used the adjacent page and fixed the writeback opening
at phase 2. It also gated and timed the read that opened that page.
At read phase 0, a 47-clock read followed by a 69-clock gap produced
5,267, 5,269, 5,270 and 5,272 clocks, three times each in the first
12 repeats. All 60 visits for read phases 1–5 took 5,267 clocks.
The full-sweep split also recurred at 5,267 and 5,273 with that same
read and gap in the cutoff fixture.

The timed cutoff through the 16th dirty index took 307 clocks on
every visit. The fixture then finished the whole sweep and verified
backing and invalidation independently. Nearby late cutoffs gave
5,247 or 5,253 clocks at index count 510, exactly 5,257 at 511,
5,267 or 5,273 at 512, and exactly 5,275 at 513. The variation
appears near the closing bracket, thousands of clocks after the
dirty prefix was issued.

Extending the preload three I-cache lines beyond the closing
bracket gave 5,267 clocks on all 72 full-sweep visits. A comparison
with identical preload traffic and continuation tags invalidated
in one arm gave 5,267 on all 288 visits across both arms. Rotating
the read phases through all repeat positions also gave 5,267 on
all 216 full sweeps. That ROM's sampler entry moved from
`0x800887e0` to `0x80088840`.

A matched ROM added 96 bytes of padding before the sampler and
used the original repeat order. The sampler moved across the
`0x80088800` page boundary. The original address again gave both
5,267 and 5,273 clocks at the 512-index endpoint. At the moved
address all 108 full sweeps, including 18 with read phase 0,
took 5,267 clocks on two boots. The 513-index endpoint now gave
5,281 clocks once among 108 visits, with 5,275 on the others.
That iteration revisits the first, already invalidated index.
The padding changes where the extra six clocks appear. The
evidence points to a placement-sensitive interlock near the
measurement endpoint, with the responsible transaction unresolved.
[VR4300 instruction-fetch interlocks](https://hack64.net/docs/VR43XX.pdf#page=108)

The extra preload with a free-running final read still left
phase-matched spreads of 5, 6 and 11 clocks in #33, #34 and #35,
respectively, across two boots. In the production #33 holdouts
the eight recorded visits took 5,270 clocks with both Count
halves represented.

#### Exact clean grade

For #32, adjacent reads use the original padding slots and recover
both endpoint halves. The ROM checks every sweep against 5,123
CPU clocks. The timing row uses CPU clocks and the legacy trace
retains the raw Count readings.

The production ROM passed all four clean dispatches on two
independent boots, with both Count halves represented. The #33–35
holdouts also passed. Cold Default and same-boot warm ALL each
completed 1,656 rows with 259 expected skips and matched the
archived `1e0730e9` main baseline by verdict and skip reason.
The baseline rebuild reproduced the archived ROM byte for byte.
The host suite ran 283 tests with 15 optional skips.

The ROMs, source patches, transcripts and phase comparisons are in
`Accu64Validation/runs/7abbb762f0c9bb29b39c1b3b6d1157fd06c0b60f402d2283bdbda8ca33534fec/`.

## HSYNC-guarded indexed writeback prefixes

Two independent original NTSC boots used the final ROM
`bb9ed91dfab508d0e4a1e7ef3a750fad09d452b34ec04a9b18914ab248425c0c`.
The #32 holdouts each measured 5123 CPU clocks. #33 measured
5267 clocks and passed its 17 explicit prefix checks. #34 measured
6499 clocks and passed the full 129-prefix score. The exact
dirty-loop intervals on both rows are 14 clocks for iterations
1–4, 17 for iteration 5, and 21 until the clean tail. The first
clean iteration takes 10 clocks.

The #35 exact profile clocks 5515 cycles through iteration 263.
At the first two page boundaries, the fourth operation into the
new row pays the extra cost. Iteration 132 takes 32 clocks, and
iteration 260 takes 31. Their preceding and following iterations
take 21. The longer guarded calibration found the horizontal
edge interacting with operations around iterations 347–351.
The 512-dirty span then ranged from 10755 to 10761 CPU clocks.
The exact profile ends before that interaction. In this earlier
qualification the ordinary full-sweep #35 row still used Count bounds.

The horizontal guard budgets 1/512 relative clock error plus its
full BANK bracket and uses a new witness each sweep. Two additional
cold ROMs moved the assumed period by one Count tick at fast H_SYNC,
three at native H_SYNC, and four at the longest H_SYNC, in both
directions. These changes inject approximately ±1000 ppm into the
projection while the original hardware's clocks and H_SYNC registers
are held at the ordinary settings. Each ROM passed the exact #33,
#34, and #35 prefix scores, including all 129 prefixes of #34.

The measured USB command-to-test-end time was 376–387 ms for #33,
241–247 ms for #34, and about 2.09 s for the full #34 profile.
These durations include the independently prepared prefixes.
The ROMs, raw traces, generated prefix tables, and source diffs
are in `Accu64Validation/runs/index-hsync-bb9ed91dfab5`.

### Indexed writeback BANK poll

A cold Default run on the original NTSC console with direct SummerCart64
boot, Expansion Pak, four neutral controllers and isolated EEPROM exposed
#34 mask `0x100` on the first PAL prototype (`2f12a0bf`, ROM SHA-256
`b3285c91a42349f631f3ddbad17c52959d04ed678d172e33153a5af067e1937c`).
The warm ALL run passed. Each full sweep took the required 6,499 CPU
clocks and the prefix clocks matched. The first divergence in the trace
was the very first RI.BANK bracket, 311,495,307–311,495,442 Count. Its
135 ticks exceeded the limit of 128. The opening phase was 313 ticks
after the projected horizontal edge. The other widths were 29, 29 and 28.
Individual #34 runs before and after #33 on the same ROM and on main
`81ba81e8` gave widths of 28–31 ticks.

The original C loop could pay instruction fetch costs between the two
reads. The [new poll](../../src/refresh.c) warms the aligned code before
the first sample. A register-only prototype with closely spaced reads
passed #34 but sometimes reached the 400 µs deadline in #35 at H_SYNC
4095. A diagnostic build recorded 18,750–18,766 elapsed Count ticks at
timeout, with BANK low and refresh still enabled. Leaving 32 CPU clocks
free of RI accesses between polls restored rising-edge acquisition.
The indexed rows use this poll at all three horizontal periods. The
other refresh users retain their original acquisition loops.

To isolate refills, a matched control replaced four padding instructions
with address setup and invalidation of the first two poll lines before
looping. Both versions had the same code size and layout. The forced
refill reproduced mask `0x100` with bracket widths of 129, 135, 135
and 132 ticks. The warmed control gave 46, 47, 45 and 46 ticks.
Every sweep in both ROMs took 6,499 CPU clocks. This reproduces the
failure mechanism. The original packet cannot identify individual misses.

The [combined ROM](boot.md#pal-clock-and-retrace-coverage) passed
#32–35, the 129-prefix #34 profile and three #35 parameter 256 runs.
All recorded #33–35 brackets in that sequence were 45–46 Count ticks.
The 128-tick limit, guard margins and CPU-clock expectations are
unchanged. The same cold Default and warm ALL conditions passed.

## HSYNC-window scoring for the full indexed writeback sweep

Two cold original NTSC boots passed 27 invocations of the full #35
score with ROM `ca3e54d930460fe3750d99ded1db5313931cc70f3d6a88558c8aad610f311e7a`.
The 2,322 continuous sweeps included 666 with delayed closes. The
nominal projected windows covered iterations 335–355 across those
sweeps. The full witness span measured 10756–10762 CPU clocks.
The #32–34 and #35 263-iteration prefix holdouts also passed.
The full score took about 1.43 seconds from USB command to test end.

Two further cold boots each passed 17 invocations (1,462 sweeps)
with the assumed line period shifted by eight Count ticks, in
opposite directions, while hardware H_SYNC stayed fixed. That
injects approximately ±2028 ppm of error into the projection. The
short-period ROM covered iterations 334–355 and the long-period
ROM covered 335–356. These are the unions of eligible iterations
across each capture. Each sweep uses its own projected bracket.

### Matched launch-phase and row-turn controls

The localization ROM kept H_SYNC and both LEAP halves at 4095,
parked scanout, and paused automatic refresh after the rising
RI.BANK bracket and settle time. Changing the assumed period moved
the CPU launch relative to the same running VI line clock. At the
production gate offset of 256 Count, the clearly delayed iteration
moved six positions in either direction around the nominal case.

| Launch period estimate | Delayed iteration | Clear stalls in complete witness windows |
| --- | ---: | ---: |
| 3936 Count | 352 | 9 of 60 |
| 3944 Count | 346 | 9 of 60 |
| 3952 Count | 340 | 9 of 47 |

Across 608 visits in the localization captures, 137 had an unambiguously
long interval. Each of those visits had one such interval. All 137 were
at the iteration nearest the projected edge's upper timestamp or its
predecessor. Matching the coarse launch settings still admitted both
quick and delayed visits. The BANK read bracket and relative clock phase
leave enough uncertainty that the calibrated indices are examples for
this console. The scorer projects an eligible window for each sweep.

Once the interval lengthens, later witnesses carry a cumulative delay.
In 108 matched sweeps bracketing the third row turn, the observed
before-to-after delays in CPU clocks were 0→0 (70), 2→1 (10), 3→3 (8),
5→4 (8), and 6→6 (12). Reciprocal Count-half measurements located the
one-clock recovery at iteration 388. The two recovering delays are both
two clocks late modulo three, consistent with a phase-dependent service
cost at the row turn. These timings locate the CPU stall and its recovery.
They leave the internal line-synchronous event and RCP scheduling
mechanism unresolved. Related long-walk tests also saw horizontal-period
dependence with automatic refresh disabled. [Access-time controls](../access-state.md#what-affected-the-measurements)

A deliberate two-Count error in the iteration 100 witness tripped the
ROM timing verdict even though the closing span remained in range.

The localization ROM and traces are in
`Accu64Validation/runs/index-hsync-wave-9d29afe704a1`. The scored ROMs,
packet receipts, row-turn traces, and verification scripts are in
`Accu64Validation/runs/index-hsync-score-ca3e54d93046`.

## Indexed writeback closing Count destinations

[ICW1 #35/1](../cpu.md#indexed-writeback-closing-count-destinations)
passed all 16 visits on each of two direct-SC64 cold boots and two
warm dispatches on the original NTSC Expansion Pak console. The
warm control passed #32 at 5,123 CPU clocks, #33 at 5,267, #34 at
6,499 and the #35 263-iteration prefix at 5,515. Both warm #35
Default dispatches passed their 86-sweep score with the original
closing sequence.

| Timed train | Original destination | Distinct destination |
| --- | ---: | ---: |
| 64 clean indices | 644 CPU clocks | 643 CPU clocks |
| 512 dirty indices, nominal floor | 10,756 CPU clocks | 10,755 CPU clocks |

Both quiet timings reproduced in every reciprocal phase and order.
The original full control also measured 10,757, 10,760 and 10,762
clocks with projected HSYNC delay. The distinct arm measured 10,755
on the scored cold and warm runs. A distinct-destination scout
captured 10,756 clocks with the one-clock HSYNC carry. Its final
in-loop stamps and retained terminal-to-close interval fit the same
phase-conditioned model.

The final branch-delay MFC0 shares `$t9` with the first closing
read in the original arm. Writing that delay-slot result to `$t1`
instead accounts for the one-clock difference in the quiet train
and the full-wave floor. In this arm the terminal read is one CPU
clock before the first closing read. The reciprocal Count halves
resolve it as zero Count for an odd closing half and one Count for
an even closing half. The data locate the cost at the closing
sequence under the same cache and launch conditions.

The scoped ROM SHA-256 is
`ff24003b98be6f99a78d9da97066f64e938d92de3dd2dacd8fb1186a3aab64e1`.
The archive retains the pre-score scout, reciprocal raw packets,
warm holdout traces, and exact request revision.

## IWP1 indexed writeback startup and row turn

[The #33 parameter 1 scope](../cpu.md#indexed-writeback-startup-and-the-2-kib-row-turn)
passed 144 visits on each of two independent direct NTSC SummerCart64
boots with an Expansion Pak, and twice in the warm holdout boot.
All phases and reciprocal visits reproduced both measured CPU spans.
The original #32–35 Default rows passed in between the two warm
scope visits. Their scoring bands are unchanged.

Each clean train took 162 CPU clocks to issue. Its separately
measured ordered-read suffix took 50–51 CPU clocks. Within one
2 KiB page, the first four dirty prefixes added exactly four
issue clocks per line. The 16-line same-page train added 136–137.
With eight dirty lines on each side of the physical page boundary
it added 146–147. Subtracting the same-phase clean controls leaves
a 10-clock row turn in opening phases 0, 1, 3 and 4, and an 11-clock
turn in phases 2 and 5. The ordered suffix took the same time for
the two saturated geometries in every matched phase.

The requested ares `aecb046aeae4` executable completed 144
visits with all exact guards passing and failed the guest timing
score. Its first three dirty prefixes matched the console's issue
increments. Its fourth added 11 issue clocks to the three-line arm.
Its 16-line same-page and split trains added 155 and 158 CPU clocks
to issue, giving three for the row turn. This identifies distinct
startup and later-row discrepancies in the named emulator build.

The exact scoped ROM SHA-256 is
`aa8ef7bb7b8cc213d26938fcda11f0658b9361d2606d6e652226f8a80b7212b7`.
The archive under that hash in `Accu64Validation/runs/` retains
the original-console and ares packets, normal #32–35 holdouts,
reference build lock, and addressed request SHA-256
`6e5e3756a4ba9b9f4afff4d34ce31e1209586981bdb2960ded2494877589c2c9`.

## IWK1 indexed writeback startup and saturation

[The #33 parameter 2 scope](../cpu.md#indexed-writeback-startup-and-saturation)
passed all 216 visits on two independent direct NTSC SummerCart64
cold boots and twice on a separate warm boot. Every reciprocal
order and phase reproduced the issue and ordered-read clocks.
The existing IWP1 parameter and the ordinary #32–35 rows also
passed in the warm session. The warm command-to-test-end times
were 348 and 356 ms, including USB and dispatch.

Each clean train took 162 CPU clocks to issue and 50–51 for
the ordered suffix. Added clocks are relative to that train in
the same phase and traversal.

| Dirty lines | SC64 issue | SC64 suffix | Pinned ares issue | Pinned ares suffix |
| --- | ---: | ---: | ---: | ---: |
| 4 leading | 16 | 2–4 | 23 | −1…+1 |
| 5 leading | 20 | 2–4 | 34 | −1…+1 |
| 6 leading | 26–27 | 2–3 | 45 | 0 |
| 7 leading | 37–38 | 2–4 | 56 | −1…+1 |
| 8 leading | 48–49 | 3 | 67 | −1…+1 |
| 12 leading | 92–93 | 2–3 | 111 | 0 |
| 16 leading | 136–137 | 36–37 | 155 | 29–31 |
| 5 trailing | 20 | 31–33 | 34 | 29–31 |
| 8 trailing | 48–49 | 36–37 | 67 | 29–31 |

On hardware the fifth writeback adds four issue clocks over
the four-line train. The sixth adds six or seven. The seventh
and eighth each add eleven, and both measured four-line steps
from eight to sixteen add 44 clocks. Moving five dirty lines
to the tail adds 28–30 suffix clocks with no issue change.
Moving eight to the tail adds 33–34 suffix clocks with an
issue change within ±1. The loop and suffix brackets locate
the change in issue cost by population. They leave the precise
cycle of the first external writeback stall unresolved.

The requested ares interpreter `aecb046aeae4` completes all 216
visits with the exact guards and fails the timing score. Its
8→12 and 12→16 increments match hardware. By six dirty lines
its issue cost is already 18–19 clocks above hardware. Its
clean ordered suffix is 42–43 clocks, and its 16-line added
suffix is 29–31 clocks against 36–37 on hardware.

Scoped ROM SHA-256
`75326a9dfd4d939032d4b046f9a5aa6fba909bbf838ef5e0035a294b9191c001`.
Cold packet SHA-256 values
`7c70a8f63583c9bdf43e6ef1afa2eca27226a2195e5f95e042e7cb8368cfe9df`
and `841be3325951213d755e03e950b78c551b1f1f2ba83c439daf5ca52b30738f29`.
The archive retains the warm holdouts, the ares raw packet and
the addressed request SHA-256
`8a2305f5533fab5e5351faea85f53d54e44b6f8f1c5dc42412a7691bd18d1ae4`.


## IWL1 full indexed-writeback train

Two independent direct NTSC SummerCart64 cold boots of
`67391994725400b5e06d3d1d3fd4d21c8fd47e58b41f2ca01ac7cb43df8b4bb1`
passed all 144 visits in each boot. Both reciprocal passes cover all
six launch phases. The CACHE at `0x801a6230` and ordered load at
`0x801a6260` are the IWK1 instructions. The train starts at physical
`0x1ba000`, the first-page primer is at `0x1ba040`, and the ordered
read is at `0x1bc040`. The last timed stamp was within 34,014 Count
of the bracketed rising RI edge. Every visit resumed refresh within
the existing pause budget. The scope took about 2.23 seconds in
guest Count.

The clean train issued in 5122 CPU clocks. Its ordered suffix
took 50, 51 and 50 clocks in the three opening RCP phases.
Both Count halves in each phase gave the same result. Each
dirty-minus-clean comparison uses its matching phase and placement.

| Dirty population | Added issue clocks | Added ordered suffix clocks |
| --- | ---: | ---: |
| 128 leading | 1368–1375 | 2–4 |
| 256 leading | 2787–2795 | 2–3 |
| 384 leading | 4205–4217 | 2–4 |
| 508 leading | 5582–5592 | 2–3 |
| 508 trailing | 5580–5591 | 36–37 |
| 512 leading | 5624–5636 | 36–37 |

Adding the second, third and fourth groups of 128 dirty lines
added 1413–1427, 1410–1428 and 1413–1429 issue clocks,
respectively. Moving the four clean indices to the front at a
fixed 508 dirty lines changed issue by −9…+7 clocks and added
exactly 34 suffix clocks in every matched phase. The phase-matched
issue intervals of the long dirty trains continued to vary when
the diagnostic build also fixed the primer's issue phase.
That control preserved the 34-clock equal-population contrast.
The ROM scores the clean path and that contrast and reports the
long issue spans independently.

The ordinary #35 cold Default prefix in the cited earlier ROM
recorded 5382–5384 Count. The newer IWK1 warm holdout recorded
5379–5383, including the cited ares value of 5379 on the console.
The IWK1 landing receipt reports 5382 for both cold Default
and warm ALL. The phase-controlled IWL1 fixture establishes a
first-page prime and separates an ordered suffix. The ordinary
#32–35 timing bands remain in force. All four passed in both warm
visit orders. The ordinary #35 samples spanned 5380–5385 Count.
The same warm session passed 144 IWP1 visits, 216 IWK1 visits
and two runs of 144 IWL1 visits.

### IWL1 issue scoring follow-up

The issue scorer uses the two original cold packets, two warm
packets and two retained pre-score cold packets. It subtracts
the matched clean result for each visit and phase. Each RCP
phase gets a population band with five CPU clocks of allowance
at either edge. The 128→256 and 256→384 increments have separate
bands with six clocks of allowance. These margins leave room for
additional variation beyond the measured reciprocal pairs.
The original 34-clock suffix verdict and clean checks still apply.

Applying these hardware-derived bands to the archived IWL1
packets in the `spacing23` handoff, stock ares passes 44 of 72
population checks and the latency-only Mupen trial passes zero.
The two staged trials pass all 72. All four pass the 24 marginal
increment checks. These comparisons use raw packets from the
older ROM with the same CACHE worker and Count apertures.

On the scored ROM, all 144 IWL1 visits passed a direct cold boot
and two warm runs. The last timed stamp was at most 34,251 Count
after the lower rising RI bracket across these runs.

### IWR1 equal-population page turn

Two independent NTSC direct SummerCart64 boots of
`6a1cb017c57c33a04294d682b5dc8b247a054c212ef56a74fc63e7c3b9c93a9f`
passed all 96 visits each. Both warm reciprocal runs passed
all 96 visits. The ordinary #32–35 rows and #33 parameters 1
and 2 also passed in the warm session.

The table gives the signed split-minus-within difference
after subtracting each placement's phase-matched clean control.
The same fixed 512-index loop, first-page primer, and ordered
suffix are used at both placements.

| Dirty lines | Cold A issue | Cold B issue | Ordered suffix, both boots |
| --- | ---: | ---: | ---: |
| 96 | +4…+16 clocks | +4…+16 clocks | −1…+1 clocks |
| 128 | +10…+16 clocks | +4…+17 clocks | −1…+1 clocks |

The clean loop stayed at 5122 CPU clocks. Its ordered
suffix took 50, 51, and 50 clocks by RCP phase. The last
timed stamp was within 30,287 Count of the lower RI edge
bracket and the existing bounded refresh pause completed on
every visit. The shifted placement writes a different address
sequence and rotates the D-cache indices. The contrast measures
the cost of that placement with an extra page turn. The remaining
within-phase variation leaves the periodic-stall hypothesis open.
