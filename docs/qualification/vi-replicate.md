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

## Visual controls and exclusions

The earlier experimental builds used the 2700–2707 fixture from
`b43f90ad`. All 15 RGBA16 port cases preserved the lower 64 slots.
For the 13 palette cases, each of two native video snapshots per case
matched all 64 predicted color symbols. The other two used arbitrary
word values and were checked numerically at the port. These are
observations on a single console. The ROM cannot grade analog levels
or verify which pixels the output stage selected.

A probe that wrote just the two packed words failed 64 comparisons.
All 32 old words remained both immediately and after scanout. A matched
probe that wrote complete groups passed. Two further probes reversed
the order of the four partial-write controls across the band. In both,
only the groups with a fourth-slot write changed. The final ROM uses
complete writes and checks every seed before relying on it.

Two exploratory sequences stopped on late screenshot requests. We
excluded the unfinished cases and two more individual guard-study
snapshots that missed the host deadline. Both shots for the patterned
guard prediction, independent prime and direct-write verification
completed within their holds. No guest verdict depends on capture timing.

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
scope packets, full reports, comparison, experimental sources, original
captures and negative controls.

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
