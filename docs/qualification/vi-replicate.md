# VI line-buffer qualification

[Prediction, register map and reproduction](../vi-replicate.md) ·
[Earlier source and video checks](vi-output.md)

The tested ROM has the test changes from `8afbae1c` on main
`d9ff9a28`, RDK `db6698d2`, the default build configuration and
an empty skip list. It was built before committing the changes.
Subsequent builds change the displayed revision and documentation only.
The tested SHA-256 is
`a94fdb208fa6e20ccf173d12a45f6140622855c1141984cdd35c378b9c268682`.

We used an original NTSC N64 with an Expansion Pak, direct SummerCart64
boot, four neutral controllers and an isolated 4 Kbit EEPROM seed.
These tests skip on non-NTSC systems.

## Scored measurements

The first probe collected the address map with tagged RAM. The final
ROM checked every slot against fixed predictions in forward, reverse
and mixed order, interleaved with 2702, 2703, 2707 and 2700. All 13
generations passed. A separate host calculation verified all nine
VLR1 packets. Times are descriptive only.

| ID | Checks per run | Guest ms | USB RUN to test end ms, in order |
|---|---:|---:|---|
| 2708 | 559 | 74.220–74.222 | 99.821, 103.581, 121.169 |
| 2709 | 559 | 74.221 | 98.137, 102.516, 110.036 |
| 2710 | 703 | 111.087–111.088 | 136.820, 144.793, 142.618 |

Each pass writes 5,120 words through the uncached alias of a reserved
scratch range after invalidating the cached copy. The shared VI launcher
crosses a field with empty windows. The CPU observes a wrap from line
510 or later to below 16 with a 40 ms timeout, records the registers
and stops scanout before reading the diagnostic port. No code, stack
or sample access has to meet a cycle deadline between individual fetches.
The verdict checks the resulting data, including the auxiliary bytes,
independent of the initial contents and CPU timing. Launch or wrap
failure ends the sequence and fails the row. Normal exit checks
restoration of all 128 slots and the programmed VI registers. Emergency
cleanup also restores the saved state. CURRENT is a live counter and
writing it acknowledges the interrupt.

## Diagnostic port controls

All 15 RGBA16 port cases preserved the lower 64 slots. The
[retained-band captures](vi-output.md#ntsc-horizontal-windows)
show how to compare the visible result with those words. The ROM
cannot grade analog levels or verify which pixels reached the screen.

A probe that wrote just the two packed words failed 64 comparisons.
All 32 old words remained both immediately and after scanout. A matched
probe that wrote complete groups passed. Two further probes reversed
the order of the four partial-write controls across the band. In both,
only the groups with a fourth-slot write changed. The final ROM uses
complete writes and checks every seed before relying on it.

## Full-suite comparison

Cold Default and same-boot warm ALL each returned 1,628 rows with
259 expected skips, no unexpected skips and no failures. All 1,625
inherited verdicts and skip reasons matched their corresponding
generation on main. On cold boot, 2482 and 2486 selected 27 clocks
from the observed STATUS phase where main selected 28. Each matched
its exact prediction. Warm ALL had no inherited outcome differences.
The reference ROM on `d9ff9a28` has SHA-256
`ec7d303c37e14e2fbb0da1488be6be90b1e839dae03428ca4581f7d1a7a86a6a`.
Both runs used the same boot mode, controller mask and EEPROM seed.

The host suite ran 257 tests with 15 optional skips and no failures.
All 18 VI tests passed with the optional image dependencies installed.
The `vi-replicate-b43f90ad` validation archive contains the tested ROM,
scope packets, full reports, comparison, experimental sources and
negative controls.

## Integrated landing

Cold Default and same-boot warm `ALL` each completed 1,646 rows.
All three VI replicate tests passed with 259 expected suite skips
and zero inherited verdict changes. The retained raw VLR1 packets
passed all 5,463 checks. The [landing record](rdp-alpha-depth.md)
identifies the tested integration revision and USB screenshot evidence.

## Short scanouts

[Tests 2711–2719](../vi-fetch-timing.md#self-scoring-scanouts) use the
same VLR1 format and NTSC qualification setup as the original controls.
The tested ROM was built on `612bdd61` with the code subsequently
committed as `d1433ead`, RDK `db6698d2` and an empty skip list. Its
displayed revision was `b88ff45` and its SHA-256 was
`eb4895281927089aa389b060db207ceb8b71dfd6cb018b11ff3bc6dad1893b5e`.
The scoped runs used an original NTSC N64 with Expansion Pak, direct
SummerCart64 boot, four neutral controllers and the same isolated
4 Kbit EEPROM input as the reference suite.

Two independent boots covered forward order, reverse order and a mixed
sequence interleaved with 2703, 2702 and 2700. The three original
2708–2710 controls passed on both boots. All 27 new row executions
passed all 703 checks each. Each sequence of 3,456 stopped slots matched
the prediction saved before the first run. The SHA-256 in ID, pass and
port order (big-endian words) is
`e7a893dc4915f3304ad8a5e0a28b9da3a2b9722a86cb088697947ab32368e0f4`.

| ID | Guest ms | USB RUN to test end ms, forward / reverse / mixed |
|---|---:|---|
| 2711 | 114.218 | 158.154 / 139.097 / 138.744 |
| 2712 | 114.230 | 138.272 / 139.016 / 139.609 |
| 2713 | 114.230–114.231 | 132.670 / 139.269 / 144.392 |
| 2714 | 114.231 | 152.800 / 139.100 / 139.614 |
| 2715 | 114.206 | 168.519 / 139.277 / 139.594 |
| 2716 | 114.231 | 147.943 / 139.947 / 139.175 |
| 2717 | 114.218 | 136.239 / 138.847 / 146.651 |
| 2718 | 116.810 | 142.634 / 141.930 / 147.146 |
| 2719 | 116.838 | 142.293 / 152.653 / 141.275 |

All nine rows run in Default. Timing is descriptive only. The
[±500 ppm calculation](../vi-fetch-timing.md#allowance-for-clock-phase)
covers both rate endpoints analytically. These boots did not force
the oscillator to either endpoint. A missing quiet interval or field
wrap fails the pass. Both normal and emergency cleanup stop VI and
restore the incoming line buffer and programmed state.

Cold Default and same-boot warm ALL each returned 1,656 rows with
259 expected skips, zero failures and no unexpected skips. All 1,647
inherited outcomes matched the corresponding generation of the
`612bdd61` receipt. The reference ROM SHA-256 is
`7153365522bee255803636235f07a5d52c5b75195478fcd0a9677a71c7a61228`.
The `vi-fetch-rows-d1433ead` validation archive includes the ROM,
USB transcripts, raw packets, precomputed digest and comparison scripts.
The host suite ran 294 tests with four optional optical skips when
NumPy and Pillow were available. All 33 VI tests passed.

## VFT1 ordered VI fetch train

The [#2717 fetch-train profiles](../vi-fetch-timing.md#full-fetch-train-profile)
measure the original NTSC Expansion Pak N64 with direct
SummerCart64 boot. The fixed worker uses the Count stamp
before the first matching VI_CURRENT 160 read as its origin
and retains both sides of that match. Additional VI_CURRENT
brackets bound Count ticks per line. Loaded and empty arms
must admit a common opening relative to the beam. The raw
packets also retain the RI refresh witnesses.

The archived VFT1 captures used arguments 3 and 4. The combined ROM
uses arguments 5 and 6 for VFT1 and assigns 3 and 4 to VBC1. The VFT1
decoder accepts both pairs when reading archived and current packets.

The detector measures intervals of at least 25 Count ending
strictly within +3150…+5900 Count. For each candidate, the
ROM uses the measured line-rate interval and its modeled dot
position to set an ordered window for the ending stamp. It
adds 10–49 Count of allowance, or 24–62 for always AA mode 0.
The closest neighboring windows were separated by nine Count.
Line-edge delays outside the aperture are available in the
raw samples.

| Pixel format and AA mode | X increment | H=96 | H=128 | H=160 |
| --- | ---: | ---: | ---: | ---: |
| RGBA32 replicate | 512 | 8 | 8 | 8 |
| RGBA32 replicate | 1024 | 17 | 17 | 17 |
| RGBA32 replicate | 2064 | 33 | 33 | 33 |
| RGBA32 replicate | 2560 | 34 | 34 | 34 |
| RGBA16 replicate | 512 | 0 | 4 | 4 |
| RGBA16 replicate | 513 | 4 | 4 | 4 |
| RGBA32 mode 2, Y offset 512 | 512 | 17 | 17 | 17 |
| RGBA32 mode 0, Y offset 512 | 256 | 18 | 18 | 18 |
| RGBA32 mode 1, Y offset 512 | 256 | 18 | 18 | 18 |

The table counts post-head service interruptions in active
windows. Every empty-window control had zero interruptions
in the scored aperture. The RGBA32 dx-2064 case skipped the
crossing at H start +128 dots. At dx 2560 the skipped
crossings run from H start +52 through +500, every 64 dots.
The measured positions establish agreement with the ordered
trigger model in the sampled CPU read apertures. Memory
grants between those apertures remain unresolved.

The initial scout put the fractional Y offset in the Y
increment field. Its first map failure showed a retained seed
where the fractional source row was expected. The mailbox
held the semantic summary because it displaced the VFT1
packet at completion. The final ROM programs the offset
field, restores the parked test address and both banks, and
retains VFT1 after publishing the ROM verdict.

Both independent direct-boot scopes passed all 108 visits
and 48,606 checks, with 455 ordered timing matches per boot.
The 54 loaded visits in each scope had 28–31 Count beam
brackets and a line period between 2,979 and 2,979.375 Count
after outward rounding. Quiet sample intervals in the
scored aperture lasted 20–21 Count. The detected intervals
lasted 30–56 Count. Register-only and loaded visits gave the
same exact stopped maps in every geometry.

| Run | First RGBA32 dx-512 endpoint at H=96 | At H=128 | At H=160 | Successive shifts (Count) |
| --- | ---: | ---: | ---: | ---: |
| Cold, forward | 3368 | 3497 | 3620 | +129, +123 |
| Cold, reverse | 3374 | 3497 | 3621 | +123, +124 |
| Warm, forward | 3373 | 3498 | 3614 | +125, +116 |
| Warm, reverse | 3375 | 3497 | 3609 | +122, +112 |

A provisional warm scope measured a +110 Count step with
both events still inside their individual windows. The
final grade subtracts the interval endpoints to propagate
the observed beam and service allowance into the signed
shift. Exact placements within the accepted windows remain
in the raw samples.

Both warm scopes again matched 455 events across all 108
visits. The seven-command warm session also passed #2717
Default in 145.808 ms from USB dispatch through test end,
#2717 profile 1, #2708, #2709, and #2841 Default. Final host
validation ran 345 tests with 32 optional skips.

The addressed request SHA-256 is
`4a05216a8368a5064e942b0cb70af347f9d288edcdb40f0508666b0b60192b26`.
The archive at `Accu64Validation/runs/vi-fetch-train-093d4cd2/`
contains the frozen ROMs, packet and mailbox bytes, calibration
captures, source bundle, and exact replay summaries.

## VKW1 write-enable and CPU service

The [VKW1 fixture](../vi-fetch-timing.md#vi-write-enable-control)
passed all 32 visits on each of two NTSC direct SummerCart64 cold
boots and a reordered warm run. The scoped ROM SHA-256 is
`081651b4e3ed72f9471b777853e23acd3f1f35e162caad0b4d1928c4f9f9b251`.
The compact Default case passed in 132.747 ms from USB dispatch
through test end, and in 129.709–133.074 ms in the warm sequence.
The warm #2708, #2709, #2711 and #2719 controls passed.

| Window and control | Lower bank | Upper bank |
| --- | --- | --- |
| Active H start 108, ordinary | Source words 288–319 | Source words 320–351 |
| Active H start 140, ordinary | Source words 878–909 | Source words 846–877 |
| Either empty window or KILL_WE set | All 16 seed groups | All 16 seed groups |

These are measured word offsets from the programmed origin.
The translated ordinary map uses words beyond the pitched row
in the fixture's padded allocation. It matched with and without
the CPU probe. All slots matched on both stopped reads. Every
visit read back control `0x3303` or `0x3b03` as programmed,
bracketed VI_CURRENT 158→160, and reached 164 after the aperture.
The original registers, test address and both banks were restored.

In the sampled H start 140 first-burst aperture, the longest read
was 34–37 Count for both KILL_WE settings. The first long read's
closing bracket lay within 3491–3525 Count after the VI edge.
Empty-window reads took 17–22 Count across both horizontal
positions. At H start 108 the fourth read took 21–22 Count in
active visits and 17–18 Count in empty visits, with both bit
settings. This smaller timing contrast remains observational.
The H start 140 positive witness establishes memory contention
during the sampled active interval with KILL_WE set.

The distribution of individual memory requests and the relation
between the later H start 140 map and the smaller H start 108
timing change remain unresolved. The archived scout keeps the
provisional translated-map mismatch, before the per-geometry
source offsets were calibrated and the KILL_WE retention grade
was enabled.

## VKW1 TEST_MODE and CPU service

[VKW1 (#2841) arguments 2–6](../vi-fetch-timing.md#test_mode-and-rdram-service)
use the existing fixed scratch worker. Its VI_CURRENT 158→160
bracket provides the physical phase reference at the timed
opening. The worker times the same uncached load at each gate
with the sampling code and record warm. Active and empty
controls have overlapping first-read opening brackets. The
recorded RI endpoints verify enabled refresh and matching
configuration within each visit. BANK state can vary across visits.

The RGBA32 no-probe visits reproduce the exact ordinary active
maps in the two geometries. TEST_MODE and KILL_WE each retain
both seeded banks, including with both bits set. In the RGBA16
geometry the ordinary active visit replaces the upper bank
with source words 0–31 relative to the VI origin. TEST_MODE
retains both banks. The graded maps agree with and without the
CPU loads. The original register values, parked diagnostic
address and both line-buffer banks restore exactly.

The first scored RGBA32 head run encountered a 60-Count active
read against a 48-Count empty read with both bits set at H start
108. That was below the provisional 62-Count floor. The matching
reverse arm admitted nearly the same opening and returned 69
Count. Moving the train start from +2890 to +2780 shifted the
head-read opening from roughly +2977 to +2980 Count. At the
shifted placement the dedicated H=108 sweep gave 66 Count for
that arm in both orders, while the reciprocal matrix again gave
60 Count against a matched 45-Count empty read. The first
divergence was the head read's completion, even when the
opening brackets and sampled RI BANK state matched.

The qualified grade uses the common RGBA32 head-read opening
and requires the active head peak to exceed its own empty
peak by at least 10 Count. The empty peak must be 34–56 Count
and the active peak must be at most 78 Count.

In RGBA16, the +2850 train encountered a 57-Count empty read
one slot earlier than a matched 39-Count observation. The
active read took 68 Count in both captures. The staggered
+2957 train placed the openings shortly before the head and
gave 71–75 Count in active visits and 41–42 in empty controls.
The grade uses this placement and compares the peaks in the
same beam aperture, allowing the active and empty peaks to
occur at different load indices. It requires at least 10 Count
of added cost, an empty peak of 34–56 Count, and an active
peak of at most 84 Count.

The H=140 post-head grade keeps the 26–45 Count band and
requires at least 5 Count of active-only cost. Default and
profile 1 keep their original timing bounds.

Both independent direct NTSC Expansion Pak cold boots passed
all 144 visits and 800,083 checks. Each had 52 timing pairs
and 20 no-probe pairs. The beam brackets
were 29–31 Count wide.

| Geometry and aperture | CTRL | Active peak (Count) | Empty peak (Count) | Matched increase (Count) |
| --- | --- | ---: | ---: | ---: |
| RGBA32 H=140, post-head | `3303` | 37–40 | 18 | 19–22 |
| RGBA32 H=140, post-head | `3383` | 37–39 | 18 | 19–21 |
| RGBA32 H=140, post-head | `3b03` | 34–40 | 18 | 16–22 |
| RGBA32 H=140, post-head | `3b83` | 37–39 | 18 | 19–21 |
| RGBA16 H=127, head | `3302` | 68–72 | 42–55 | 16–30 |
| RGBA16 H=127, head | `3382` | 68–71 | 41–42 | 26–29 |

The RGBA32 head also showed a positive active-minus-empty
contrast for every mode at both H placements. At H=108 the
small translated shoulder ranged from zero to five Count
above its matched empty read. Staggered openings recovered a
larger active-only delay for all four modes at that placement.
Both formats therefore show CPU-visible contention with
TEST_MODE set even though their stopped banks retain the seed.

The cold H=108 staggered profile also passed all 144 visits.
Outside the line-edge apertures, 13, 14, 12, and 11 of 196
active reads reached 25 Count for `3303`, `3383`, `3b03`,
and `3b83` respectively. Their empty controls stayed within
17–22 Count. The slow-read brackets extended from about +3376
to +5656 Count, with a gap between successive sampled
apertures. These counts describe CPU-read sensitivity to
the delay. The sampled opening can move after a stall.

All three staggered profiles passed in the warm session.
Across the two RGBA32 sweeps, active windows produced later
reads as long as 40 Count with either diagnostic bit set.
The corresponding empty reads away from the line edges
stayed within 17–22 Count. Every mode had later readings at
the expected recurring burst positions. The number of slow
samples varied with opening placement and order.

The RGBA16 sweep sampled 385 active and 381 empty reads per
mode after the head and outside the line-edge apertures.
Those reads took 17–22 Count for both control words. The
full staggered aperture extents reached +2783…+5842 Count
in RGBA32 and +2783…+6164 in RGBA16. Transfer sizes and the
traffic between sampled reads remain unresolved.

The same warm session passed all 12 commands, including
#2841 Default in 134.925 ms from USB dispatch through test
end, #2841 profile 1, both #2717 modes and the #2708, #2709,
#2711, #2719 and #2720 holdouts. Final host validation ran
344 tests with 32 optional skips.

The addressed request SHA-256 is
`1fa4aba83422d661e158a54529eccf21d710ff68728e4e457ca7f703575be237`.
The frozen ROM, scope selectors, raw packets, aperture
analysis, calibration attempts and exact receipts are in
`Accu64Validation/runs/vkw1-test-mode-7b212765/`.

### RGBA16 H=127/128 crossover

[#2841 parameter 7](../vi-fetch-timing.md#rgba16-replicate-threshold)
passed 144 visits and 800,751 checks on each of two direct NTSC
Expansion Pak cold boots and a warm dispatch. Both ordinary
and TEST_MODE use the #2841 probe word at physical `0x1b0000`
and the same scanout origin at `0x1b0800`. The warmed observer
brackets CURRENT 158→160 within 29–31 Count. The warm crossover
took 4.08 seconds. Default #2841 passed before and after it,
and profiles 1 and 6 and #2708 Default passed.

Both H starts showed active-only delay at the head. In the
first later window at H=128, the slow reads opened within
+3443…+3475 Count of the beam edge. In the second they opened
within +4430…+4469 Count. At H=127 all sampled reads in both
windows took 17–18 Count in both control words. The quiet
flanks sampled on either side took 17–22 Count.

| H=128 control | Later window | Slow active reads, Count | Matched empty reads, Count | Added Count |
| --- | --- | ---: | ---: | ---: |
| Ordinary | First | 32–34 | 17–18 | 14–17 |
| Ordinary | Second | 32 | 17–18 | 14–15 |
| TEST_MODE | First | 32–34 | 17–18 | 14–17 |
| TEST_MODE | Second | 25–34 | 17–18 | 7–17 |

The H=128 ordinary maps agree with #2708 in both banks.
TEST_MODE retains the complete seed at both H starts, including
in the unprobed controls. The H=128 delay is present in both
control words. The second TEST_MODE window includes a shorter
sample on one cold boot. Its exact duration and the gaps
between the discrete read apertures remain observational.

The selected ROM SHA-256 is
`a8efca0728da52dd0db32eefb2fb833309a3a5cf96632db6ac81e4c80cda50ef`.
The ROMs, raw packets, and historical comparison are retained
under that hash in `Accu64Validation/runs/`. The addressed
handoff SHA-256 is
`5e91d250bc1799dad4cb24e437b65bc1169796754662c6e83fb1b0c1989f4ef4`.

## Staged VI writes

[Test 2720](../vi-replicate.md#staged-writes-with-vi-stopped-and-running)
was qualified on an original NTSC N64 with Expansion Pak, direct
SummerCart64 boot, four neutral controllers and an isolated 4 Kbit
EEPROM seed. The ROM was built before committing the test as `8679338e`.
Its SHA-256 is
`c3e2d5602b392675e3444ebd57cb309c9a2eff2509c38de939f585c54a2ae919`.

The cold-menu run and the same-boot run after 2708 each passed 16,869
checks. The intervening 2708 run passed 559 checks. Both 2720 packets
returned identical snapshots for every arm.

| Condition | Target data words | Auxiliary byte |
| --- | --- | --- |
| Stopped sham, address only, lanes 0 and 1, or lanes 0–2 | `a5185a18 a5195a19` | `46` |
| Stopped lanes 0, 1 and 3 | `f80107c1 003fffff` | `75` observed |
| Stopped full write | `f80107c1 003fffff` | `96` |
| Running sham, address only, or full write in vertical blank or on the last active line | `a5185a18 a5195a19` | `46` observed for full writes |
| H-start 128 overwrite control | `60010259 6001025b` | `ff` |

Lane 3 read zero in every arm. In the full running transactions, the
stamp just before the last store was 382–383 Count ticks after the
lower endpoint of the measured CURRENT edge bracket. The stamp after
the ordered VI_CTRL read was at ticks 418–419. CURRENT still read 162
for the active arm or 174 for the blank arm. The ROM stopped scanout at
CURRENT 184. The target seed survived both full running transactions
with TEST_MODE clear. The overwrite control replaced the CPU tags with
framebuffer words.
The snapshots describe storage after entering diagnostic mode.

The initial trial had 32 reproducible mismatches in the overwrite
control. At H start 128, the lower bank started at framebuffer word 32
and the upper bank started at word 64, as in 2708. The initial test
had applied the H-start 127 upper-bank prediction to both geometries.
The corrected ROM scored the exact maps and checked that its blank
stop completed in the same field. The `vi-live-staged-writes-c3e2d560`
archive contains both ROMs, the failing and passing packets, and the
matched holdout.

### Running write-mode matrix

The #2720 profile 1 matrix at `07e11b94` completed 39 visits and
passed 46,899 checks in each of two menu runs and an independent cold
boot. The Default case passed 16,869 checks on cold menu entry and
again after the matrix. Holdouts #2708 and #2841 passed 559 and
22,377 checks respectively. The unselected tested ROM has SHA-256
`f1090c17a4ded79ebe496cd7b434b205e0d50002df2f9b18ab0f3ac493c825b0`.
The cold scope, selected from that ROM, has SHA-256
`4ae0b7acdbf5123d19031cdd05c3e164246e27e97b1788e79b3acf38a8b54535`.
Both use direct NTSC SummerCart64 boot with Expansion Pak, four
neutral controllers and the same isolated EEPROM seed as the earlier
qualification.

All 39 slot maps agreed across the three matrix runs. All four
VI_CTRL values read back at launch and at the ordered store fence.
The observed CURRENT advance reached both specified lines for
every mode. Full transactions on CURRENT 162 and 174 each finished
on their selected line. Their lane 3 offer stamps were 385–387 Count
ticks after the lower edge witness and the ordered fence stamps were
at ticks 420–422. The sampler stopped scanout at CURRENT 184 and
recorded diagnostic entry separately.

| VI_CTRL | Target after full write at either line | Upper-bank data versus sham |
| --- | --- | --- |
| `0x3302` | Seed | Both have all 32 words from the tagged source |
| `0x3382` | CPU payload | Both retain all 32 seed words |
| `0x3b02` | Seed | Both retain all 32 seed words |
| `0x3b82` | CPU payload | Both retain all 32 seed words |

The CPU payload is `f80107c1 003fffff 96 00`. The retained seed
is `a5185a18 a5195a19 46 00`. Sham, address-only and lane-3
omission visits retained the seed at the target in every mode.
Outside that group each write arm matched its mode and line's sham.
The prepainted H-start 128 control replaced the CPU tag with
framebuffer words as before. Both banks, the selected test address
and the programmed registers were restored.

With RGBA16 programmed and VI_CURRENT advancing through the sampled
lines, TEST_MODE was sufficient to retain the CPU payload through the
stop and diagnostic transition. KILL_WE alone left the seed intact.
These are post-stop storage observations. The time of an internal
commit and active pixel output remain unresolved. The new
mode-dependent buffer maps remain observational in the ROM. The
`vi-live-write-modes-f1090c17` archive holds the raw packets, full
maps and timestamp comparisons.
