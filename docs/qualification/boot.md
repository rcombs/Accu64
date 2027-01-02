# Boot and startup qualification

[Qualification overview](../qualification.md) · [Test documentation](../boot.md)

## CPU/VI offset and suite start

[Reading the four rows](../boot.md#boot-time-and-cpuvi-drift) ·
[Calculation and interval assumptions](../vi-fetch-timing.md#reading-the-clock-rows)

We tested the changes in `b65ac272` on main `07b1c51f`, with RDK
`db6698d2`, the default configuration and no batch exclusions. The
original NTSC console had an Expansion Pak, direct SummerCart64 boot,
four neutral controllers and an isolated 4 Kbit EEPROM seed. The tested
ROM was built before committing the rows and displayed `b9c22f2`.
Subsequent builds changed only documentation and the displayed revision.

| ROM | SHA-256 |
| --- | --- |
| Tested | `03fcf8981aa26fd5e28c6a3afd14048eadcadf2754bab9f83598b48a870dca4e` |
| Main reference | `0ea781da960302d746e63fe36cd0d355f895ca39ff643470c02aa8af76f6991a` |

The two batches ran on the same boot after 5.026 seconds without power.
#175 is in milliseconds since IPL3 reset Count. The other columns show
signed ppm with lower and upper endpoints.

| Batch | #175 | #174 boot | #19 early | #3999 late | Late minus early |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold Default | 5,996 | +2.832 [−11.278, +16.943] | +7.411 [+3.673, +11.149] | +6.499 [+3.126, +9.873] | −0.912 [−8.023, +6.200] |
| Warm ALL | 162,874 | +2.832 [−11.278, +16.943] | +6.773 [+3.308, +10.237] | +6.499 [+2.396, +10.602] | −0.274 [−7.841, +7.294] |

The warm timestamp advanced by 156.878 seconds across a Count
wrap. The boot reading stayed identical. Both drift intervals include zero.
The intervals cannot resolve a thermal trend on this run. We did not
measure board or room temperature.

Both reports contained 1,685 results. All 1,681 inherited outcomes
matched main by ID in both batches. The four added rows reported
observations. The existing #1353–1355 boot checks and #1572
progressive-field check passed.

Two separate boots after about 5.03 seconds off exercised individual
commands. One ran #175, #174, #19, #3999, #1353, #1354 and #174.
The other ran #3999, #19, #174, #175, #1354 and #1353. On both,
the host reproduced #174 from the two startup packets and both live
rows from all 1,969 transitions in each VCR1 packet. The two #174
results within the first boot were identical. The two live rows took
143.609–154.222 ms each from issuing USB `RUN` through test completion,
including dispatch, setup, measurement, restoration and grading.
#174 and #175 took 18.407–23.147 ms each and needed no new boot wait.

That build measured offsets only on NTSC. #175 is independent of VI mode.
#174 reads saved state. Each live row limits
acquisition to 46 ms and polling to 2²³ Count ticks, restores the saved
VI configuration on exit and checks the register readback. CPU interrupt
state is restored by the test guard.

### PAL clock and retrace coverage

The PAL extension in `864ac348` uses the same startup capture as NTSC.
The following PAL results are from **emulation**. Original PAL console
qualification remains open. We used the PAL PIF and CIC 7101 in the
ares research frontend at `8549a4e7`, with a cold scope selection for
each row. The frontend saved the two startup packets from the same boot
as each reading. The ROM's video clock reference stayed at 49,656,530 Hz.
Changing only the emulated video frequency gives a known CPU/VI offset
of `(49656530 / video_Hz − 1) × 10⁶` ppm.

| Emulated VI Hz | Expected ppm | #174 boot ppm | #19 early and #3999 late ppm |
| ---: | ---: | ---: | ---: |
| 49,681,371 | −500.006 | −504.882 [−521.373, −488.392] | −501.173 [−503.870, −498.476] |
| 49,656,530 | 0 | −1.792 [−18.282, +14.699] | −1.265 [−3.962, +1.432] |
| 49,631,714 | +500.003 | +509.399 [+492.908, +525.889] | +498.643 [+495.946, +501.340] |

Each bracket contained the imposed ratio. The two live rows gave identical
intervals in their separate cold runs. These comparisons check sign,
scale and capture integrity. They do not measure thermal drift.

The ROM and the [packet decoder](../../tools/check_vi_clock.py) agreed
on all three signed words for every reading. The decoder rejected mixed
TV types. #1353 and #1354 both returned a match. Their raw payloads
agreed byte for byte with the saved startup captures from their respective
boots. #175 read 5,971 ms versus 5,736 ms on `81ba81e8` with the same
cold selection. This comparison includes the startup probes and the
splash countdown. Computing #174 requires no separate VI run.

The on-demand #1360 check ran on `864ac348` before the indexed writeback
repair. Its 19,840-byte packet held all 4,352 callbacks and twelve Joybus
anchors. The 256-field spans gave a median of 768,140.098 Count ticks
per field. The original short capture remained readable.

The combined ROM used `864ac348` and the [indexed writeback repair](cache-writeback.md#indexed-writeback-bank-poll)
in `e163a654`, on main `81ba81e8` with RDK `db6698d2`. It displayed
`c771a27` before the host model was added. Rebuilding with the host
model at that displayed revision gave identical bytes. The tested
ROM SHA-256 was
`c8fbee5a37a41d755d19bf9ca8995d01e2a0632b7d34c4dcba7fbcdc37617471`.

On the original NTSC console, cold Default after 5.030 seconds off
and same-boot warm ALL each matched all 1,685 outcomes against the
`81ba81e8` receipt, including 260 expected skips. Both used direct
SummerCart64 boot, an Expansion Pak, four neutral controllers and
the same isolated 4 Kbit EEPROM image. The boot estimate stayed at
+5.810 ppm [−8.300, +19.921]. #175 advanced from 5,996 to 165,059 ms.
Boot and live packets were also checked in both orders on separate
direct boots. All 314 host tests passed.

## Short startup VI cadence and optional full trace

With the final 910-row ROM, the default batch recorded eight VI callbacks
and six Joybus anchors on the original NTSC console. From VI enable through
the final wrap, the capture took 0.1672 seconds. Its first two SI transfers
matched the first-retrace mailbox packet. The default batch skipped #1360
and matched all 909 previous outcomes by ID against a fresh cold baseline.

`RUN 1360` reported a match and recorded 4,352 callbacks and twelve anchors
over 72.7780 seconds from VI enable through the final wrap. The startup
packet for #1353 was byte-for-byte identical when retrieved again.
A subsequent `RUN 1353` published the saved result and retained all
909 baseline outcomes. Both phase packets passed the host decoder.

The 910-row build also reached the ParaLLEl N64 results screen with its
documented batch exclusions. The short cadence and mailbox rows matched,
and #1360 was skipped. An independent build reproduced the final ROM,
SHA-256 `0b2be503070fc9befcb631c268c03c16b7b2e45aa5ed2fce12053d2ef4cedbd6`.

## Cold boot phase and drift

Six original NTSC N64 runs used direct SummerCart64, Expansion Pak,
four neutral Teensy responders and a private port-1 packet. The
guest was built with libdragon `e356bf3f56f7`. All runs used ROM
`40875fcbead0d4912435d09bb8db98360e92cfa6eec62b6e749d9163a8e07ecb`.
Each lease used an approximately three-second powered predecessor
before the measured off/on sequence. The Teensy clock observer
was armed on four boots and disarmed on two using the same firmware.
The prior receiver image and its feature readback were restored
after every lease.

| Boot | Board off interval (s) | First ELF Count | VI enable to first wrap (Count) | Steady GPIO from relay command (ms) | Earlier GPIO callbacks |
| --- | ---: | ---: | ---: | ---: | ---: |
| `cold-5a` | 5.029888 | 4,659,002 | 783,527…783,611 | 1,429.180 | 0 |
| `cold-30a` | 30.029828 | 4,700,767 | 783,519…783,604 | 2,109.549 | 4 |
| `cold-5b` | 5.029963 | 4,704,338 | 783,536…783,620 | 1,418.657 | 0 |
| `cold-30b` | 30.029845 | 4,704,305 | 783,524…783,608 | 2,094.271 | 1 |
| `sham-5` | 5.030129 | 4,695,355 | 783,526…783,612 | — | — |
| `sham-30` | 30.024879 | 4,718,423 | 783,527…783,611 | — | — |

The earliest guest checkpoint already differs at the first Count
read. ELF CONTROL/CURRENT/V_SYNC/H_SYNC/BURST agree at
`0/0/0/7FF/1` on all six boots. Count at ELF follows the loader's
Count restart. Once the guest enabled VI, the first CURRENT step
was +2,979…+3,070 Count, raw MI.VI
+11,909…+11,997, and the first software
callback +12,984…+13,109.
The callback follows the deliberate opening of CPU interrupt
delivery. The first P1 `0xFF` issue was
+784,590…+784,689 Count from VI
enable and the first READ
+1,579,871…+1,579,925. The packet includes
both SI DMA brackets and ACKs for each transaction. All six boots
complete 4,352 callbacks and 12 successful SI exchanges.

The median of the late 256-field spans is
783,525.7441…783,526.2832 guest Count
per field and 16,714.820335…16,714.820602 µs per
field on the nominal 600 MHz Teensy clock. The independent
CPU-to-board ratio is
0.0781268522…0.0781269015 CPU Count per
Teensy cycle. Matched Joybus dispatches place the first sustained
GPIO cadence within a broad
+767,346…+789,617
Count interval from the guest enable, overlapping the wrap
brackets. That alignment uses the dispatch contained inside the
guest's SI issue/completion window. Its uncertainty is much wider
than the guest beam polls.

The nonperiodic GPIO prefix on `cold-30a` (4), `cold-30b` (1) occurs before the
sustained cadence. Every armed boot has 4,352 steady detections.
The first valid Joybus transaction rebases the board's legacy field
counter. The DWT timestamp stream stays continuous across that reset.
The legacy board reply counter and the guest both span 4,333
fields from the first to the last READ on armed and sham boots.
Each measured in-run detection count fits an arbitrary starting
phase and the measured late period. The early prefix does not fit
that same periodic train. The two off-time groups retain their
individual samples.

Late consecutive GPIO-service spacings span
16,714.793…16,714.848 µs. The recorded part of the edge
callback took 22…28 Teensy ticks. Joybus dispatch
windows span 135.25…168.34 µs and share the GPIO IRQ.
The timestamp is ISR service, with electrical input and relay
latency outside the measured bounds. The separate stock f7
receipt has 4,224–4,231 detections where phase and its own later
period predict 4,224–4,225. This probe reproduces neither that
in-run excess nor the original workload. The original source of
the surplus remains open.

Both full default startup batches match all 853 test
outcomes by ID. The separate #1157 baseline check records the
known −808-byte opening. The candidate passes the strict check.
The raw USB packets and wire, individual board timestamp logs,
firmware images and verified comparisons are in
`Accu64Validation/runs/40875fcbead0d4912435d09bb8db98360e92cfa6eec62b6e749d9163a8e07ecb/`.
[Fixture and decoder](../boot.md#cold-boot-phase-and-drift)

## Cold VI mailbox and first Joybus reads

Standalone ROM
`2f3afb5cf913653a70ee54fd14e6ddd6cb10041e5684d900ec2624ad8142cdf0`
completed on two independent cold NTSC direct SummerCart64 boots
with an Expansion Pak, four neutral controllers, and libdragon
`e356bf3f56f7`. All three arms verify both READ packets and consume
two VI tokens. The long-running boot-phase ROM retains the same
loaded ELF segments as its qualified cartridge.

| Schedule | Beam and token at first READ | Received tokens | Successful posts after first request | First to second READ request |
| --- | --- | --- | ---: | ---: |
| Cold entry | 174, token 1 | 1, 2 | 1 | 526,619–526,690 Count |
| Earlier request | 0, empty | 1, 2 | 2 | 784,625–784,666 Count |
| Later registration | 174, empty | 2, 3 | 2 | 1,310,176–1,310,240 Count |

The cold arm registers its mailbox at +1,037–1,089 Count relative
to VI enable. The first raw VI bracket is +2,955–3,046 at half-line
2. The first software post follows raw MI.VI by +305–422 Count in
this polling dispatcher. The next post occurs +526,543–526,601
Count after the first request. After the first READ completes, the
first receive takes 159–253 Count and the second takes
438,416–438,544. The first wrap is +783,496–783,627 from enable.

The earlier request starts before the first raw VI. That first edge
arrives during SI and still supplies token 1. In the later-registration
arm the dispatcher observes and ACKs that edge about 21k Count before
registration. With no first post, the request interval grows by
783,497–783,611 Count relative to the cold arm within each boot.

Pinned ares `841f2315` and Mupen `7752523d` both match the three
token orders, raw/ACK checks and half-lines at the first READ with
the same programmed startup and four neutral ports. Their cold
second-receive waits are 2,144–2,320 and 2,321–2,456 Count longer
than the console brackets, respectively. The raw SI intervals and
the post and consume brackets remain separate in the archive.
At ELF entry SC64 and Mupen both read H_SYNC/BURST as `7FF/1`.
Ares reads `0/0`. The guest then programs both registers.

The stock q0 to q1 opening motivated this control. The standalone
guest uses its own VI programming, software dispatcher and PIF data.
Mupen retains the first token with this programmed startup. The
upstream cause of the stock split remains open.

All 853 default outcomes matched by ID between current main
`316ff37` and candidate `9333ffa` on cold direct SC64. The
separate #1157 decoder reports the known −808-byte opening with
the same CURRENT and offer-relative Count brackets in both runs.
The default ELFs differ only in the displayed revision.

The exact ROM, raw independent console and native packets, signed
Count comparisons and full startup transcripts are in
`Accu64Validation/runs/2f3afb5cf913653a70ee54fd14e6ddd6cb10041e5684d900ec2624ad8142cdf0/`.
[Fixture and decoder](../boot.md#cold-vi-mailbox-and-first-joybus-reads)


## Cold boot relay to IPL3

Four reciprocal cold NTSC boots on the same N64 used the development
IPL3 timing ROM
`92336da6fcaa74d8e5f0c67d88045c716dfbbcad018353a3058d427061afe893`.
SummerCart64 was in ROM-direct mode with an Expansion Pak and the same
four neutral controller responders. The immediate powered predecessor
lasted approximately three seconds. The board measured off intervals
of 5.020549 and 5.027848 s, and 30.021540 and 30.021271 s.

| Boot | Relay command to first IPL3 USB arrival (ms) | First marker to post-RDRAM USB arrival (ms) | First marker to ELF (ms) | ELF to VI enable (Count) |
| --- | ---: | ---: | ---: | ---: |
| `marker-5a` | 1305.984…1306.217 | 101.221…101.690 | 141.430…142.408 | 43,697…43,726 |
| `marker-30a` | 1981.776…1982.001 | 101.549…101.987 | 141.655…142.626 | 43,642…43,671 |
| `marker-30b` | 1977.240…1977.505 | 104.570…105.116 | 141.239…142.251 | 43,663…43,692 |
| `marker-5b` | 1299.732…1300.055 | 101.930…102.604 | 139.268…140.337 | 43,717…43,746 |

The 30-second-minus-5-second differences in relay-to-marker were
+675.559…+676.017 and +677.184…+677.773 ms. The difference through to
steady video GPIO service was +676.008 and +679.420 ms. The first
resolved off-time difference is therefore present before the
pre-RDRAM USB marker.

At the first C entry, the raw Count reads were 7,771,794, 7,771,786,
7,771,807 and 7,771,786 in test order. The first print Count was a
further 8,546…8,548 later. The loader explicitly wrote zero to Count;
its following sampled value was 15 on all four boots. Combining the
two Count intervals, with the small gap across the reset omitted,
puts Stage 1 entry to ELF at 6,724,472…6,782,635 Count across all
boots. The two paired changes were +11,048…+11,564 and
+51,695…+52,211 Count. The phase guest's first field wrap and
subsequent Joybus exchanges retained their normal cadence.

The relay and video stamps are Teensy DWT reads. The USB arrival
uses a host bridge to the same clock. The four first-marker clock
translation widths are 0.224…0.324 ms. The Teensy clock-probe round trips
and first Joybus issue-to-IRQ bounds remain in the capture. This
measurement includes cartridge transport to the host. The
pre-marker interval also includes relay actuation, power and
reset behavior, earlier boot code, and the signed trampoline.
The result applies to that combined interval.

The standalone timing experiment uses the same ELF in all arms.
Both configurations of the development header differ by the
selector at ROM offset `2C08`, with identical signed trampoline bytes.
The normal-message control ROM
`e3e344cfcebfc61e45c9b543f2af7f7fab53be880d313038ef814fcce8922a4f`
adds +676.097…+676.724 ms to the relay-to-marker interval and
−1.096…+1.023 ms from the first marker to ELF. The original
production-header phase ROM reproduces a +674.021 ms shift in
relay-to-steady-video service with an ELF-to-VI-enable difference
of −44…+12 Count. Across the nine captures, including the stock
development pilot, VI enable to first wrap spans 783,508…783,621
Count. Every capture completes 4,352 steady fields and 12 valid
Joybus exchanges. The extra early GPIO callback in `marker-30b`
is retained with its original DWT stamp.

The independent default cold startup batches agree on all 853
outcomes by ID. The strict #1157 checker records the same
−808-byte opening in both. The exact ROMs, firmware, per-boot USB
and Teensy logs, Count measurements, full batches and rerunnable
verifier are in
`Accu64Validation/runs/92336da6fcaa74d8e5f0c67d88045c716dfbbcad018353a3058d427061afe893/`.
[Fixture and decoder](../boot.md#timing-from-the-relay-command-through-ipl3)

## NTSC boot Count and the half-second guard

Six independent cold NTSC direct SummerCart64 boots on the same
Expansion Pak console measure the production, development-reset
and development-retain headers twice each. The measured off time
was 5.0234–5.0301 s. The three ROMs use the same libdragon
`e356bf3f56f7` guest ELF and verify all 32 PI copies, raw PI IRQs,
acknowledgements, CPU checksum and destination guards. The two
development cartridges differ by one instruction at ROM offset
`10F8`. The signed trampoline is identical.

| Direct SC64 header | First unsigned payload Count | ELF entry bracket | Count at guard | Margin from 23,437,500 | Guard |
| --- | ---: | ---: | ---: | ---: | --- |
| Development retain | 7,771,639–7,771,745 | 14,395,078–14,413,385 | 30,362,538–30,380,491 | +6,925,038…+6,942,991 | Continue |
| Development reset | 7,771,654–7,771,658 | 6,559,232–6,579,370 | 22,526,496–22,546,531 | −911,004…−890,969 | Wait |
| Production | — | 4,660,772–4,734,177 | 20,579,055–20,652,366 | −2,858,445…−2,785,134 | Wait |

The first payload sample follows the signed trampoline and precedes
RDRAM setup. Compare at that point varied across the cold boots
and the raw values are retained. At ELF entry and through the
guard, Compare, VI_CONTROL and VI_CURRENT were all zero. The reset
samples preserve the epoch boundary. The two after-reset reads
are both 29 Count. The retained profile measures
+22,590,793…+22,608,852 Count from the first payload sample to the
guard. Across all profiles, the fixed scalar work takes
8,388,921–8,389,226 Count and the length-write-to-raw-MI.PI
brackets are 145,805–145,987 Count per block.

On the retained cartridge, pinned ares `841f2315` reaches the
first payload instruction at 5,160,352 Count and pinned Mupen
`7752523d` at 129,873. Their signed differences from the two
direct SC64 boots are −2,611,393…−2,611,287 and
−7,641,872…−7,641,766 Count respectively, before the guest
work. Ares continues at the guard and Mupen waits
6,249,731–6,249,739 Count. The scalar workload brackets overlap
silicon on both. Mupen's complete PI loop is about 2.347M Count
shorter even though its raw IRQ bracket is slightly later.
The archive retains each IRQ-to-verified-data interval so that
CPU readback remains distinct from PI service.

These measurements qualify the clean libdragon direct-SC64 path.
The archived US diagnostic receipts use the retail IPL3 and are a
separate comparison. The retained guest preserves Count at the
development loader's reset slot. Earlier Count origins and the
first cause of the retail startup split remain open.

All 853 default outcomes matched by ID between both cold main
`5a47a04` boots and the exact cold candidate `64b8471` rerun.
The first candidate run had a #1160 four-row list-placement
CURRENT interval of −89…−8 Count against the −700…−50 bound.
The archived pre-change cart `95af5d49…` records the same check
and result bit at −125…−44 Count. The first candidate also saw
the documented #1157 −808-byte opening. The exact candidate
rerun and both main runs pass the strict #1157 decoder.
The default ELFs differ only in the displayed revision.
The original bounds and all transcripts are retained.

The exact three cartridges, cold and pinned native packets, header
manifest, signed intervals and startup transcripts are in
`Accu64Validation/runs/8ed90d7c1897dbfef073eff165a6cc2a1b5cd98d365a813b73ff27f7c2a67804/`.
[Count test in the suite](../boot.md#cp0-count-writes-and-deadlines)


## Pre-field jump into cold RAM

Both original-console BCF1 boots passed 540 rows each, including
384 timed jumps and 156 independent ROS1 register markers. The cold
reciprocal scopes are #2497 selectors `0x1c` and `0x1d`. The forward
scout exposed a valid dirty line at the demand index from cold startup.
Explicit index writeback-invalidate before the BANK observations
cleared it on every scored visit. The original rejected packet is
retained.

| Departure and target | Far opening to first Count, CPU clocks | Far last Count to SW return, CPU clocks | Largest near-edge excess, same-phase entry / store |
| --- | ---: | ---: | ---: |
| Cached RAM, warm target | 5 | 39–40 | 0 / +78 |
| Cached RAM, cold target | 48–49 | 39–40 | +84 / +84 |
| SP DMEM, warm target | 61–63 | 39 | +6 / +72 |
| SP DMEM, cold target | 105–107 | 40 | +82 / +60 |

The two excess columns use separate pairs and their extrema need
not occur on the same visit. Each near-edge visit is compared with
the same departure, cache treatment, BANK direction and realized
CPU/RCP phase far from the edge. The register-marker fit and held-out
checks resolve the opportunity independently of target execution. The
guest scores exact far stage costs and the warm cached-RAM landing;
the fitted near-edge curves remain diagnostic.

The native reference builds pass the same quiet grade. For the
overlapping projected jump-age pairs, native minus console entry
and store spans respectively range from −3…0 and −15…+5 CPU
clocks in ares, and −3…+2 and −8…+3 in Mupen. Moving the
fetch in a cold arm can also move the store's issue phase.
The comparison matches the launch aperture and keeps both stage
spans. No oscillator correction was applied.

The test uses the stock RDK loader and the inherited pre-field
divider configuration. It measures a controlled jump after a known
last RDRAM read, and carries the actual ELF entry Count and PI
status as context. The stock loader interval and the game's
observed seven-Count difference retain their separate uncertainty.
The exact ROMs, original and corrected packets, fits and holdouts
are in
`Accu64Validation/runs/boot-cold-fetch-phase-f9abcb135a2a-scoped/`.
[Fixture and decoder](../boot.md#pre-field-jump-into-cold-ram)

### Store recovery after a cold instruction fill

BCF1 version 2 passed 924 visits in each order on direct cold boots
of the original NTSC Expansion Pak console. Each scope includes
156 independent ROS1 witnesses and 168 graded near-edge cold RAM
visits. The forward and reverse fits give 136 and 153 exact duration
pairs and leave 32 and 15 visits with multiple feasible pairs. Every
measured pair agrees with a feasible slot. The independent marker
holdouts have no contradictions.

In forward BANK 0, phase 0, both store positions at slot −17 give
48 clocks to the first Count and 93/90 clocks in the store bracket.
At slot −7 the two store brackets are 88/85 with the same 48-clock
first Count. At slot −2, BANK 1 and phase 0, refresh delays the
first Count to 129 clocks and both stores take 42 clocks. One
boundary visit spans slots −3 and −2. Its two permitted outcomes
are 49/85 and 130/43 clocks. The measured pair was 49/85.

The pre-prime scrub leaves the dirty mask clear in both BANK directions.
The store plateau begins at slot −14 and the I-fill admission hinge
is at −2. Widths of 10, 11, 13 and 14 RCP slots, with the other
terms fixed, each contradict measured pairs in both orders. These
timings support a 12-slot exclusion that includes the four data
beats. The brackets bound the first Count and store completion.

The pinned ares and Mupen baselines complete all visits and fit
the independent clock. They fail the new recovery grade on 101
and 69 visits respectively. A 4 MiB Mupen control passes the
540-visit version 1 sweep. The existing RRA1 `0x10`, cold Count
#1355 and the #2497 compact Default row all passed on the
original console. The packets, fitted slots, experimental captures
and native receipts are in
`Accu64Validation/runs/boot-cold-fetch-recovery-f3e777ab05e4-scoped/`.

### Cold instruction return during an SP write

BSR1 uses 30 one-clock-spaced launch offsets in three groups, with
five treatments at each offset. The original NTSC Expansion Pak
console matched the scored landing and SP polling outcomes for 150
visits in each order. The table gives the first landing Count in CPU
clocks from the SP launch store's issue slot. Offsets count NOPs in the
sled. `BUSY` is the first SP status read after the landing triplet.

| Offset | Cold, 320 bytes | Cold, 176 bytes | Cold, idle SP | First BUSY with 320 / 176 bytes |
| ---: | ---: | ---: | ---: | ---: |
| 17 | 87 | 87 | 74 | 1 / 0 |
| 18 | 114 | 99 | 75 | 0 / 0 |
| 42 | 114 | 99 | 99 | 0 / 0 |
| 44 | 114 | 101 | 101 | 0 / 0 |
| 45 | 129 | 102 | 102 | 0 / 0 |
| 71 | 129 | 128 | 128 | 0 / 0 |
| 72 | 129 | 129 | 129 | 0 / 0 |

At offset 17 the two transfer sizes give identical landing clocks and
different busy states. With warm landings, the first busy result turns
idle between offsets 20 and 21 for 176 bytes and between 50 and 51
for 320 bytes. The short cold arm returns to its idle-control clock
by offset 42. The long arm still has a later step from 114 to 129
clocks at offset 45. This distinguishes the long transfer's later
interference from the trailing edge in the short transfer. The samples
bracket CPU progress and SP completion. An internal RI grant time
cannot be recovered from those brackets alone.

Both existing BCF1 `0x1c` and `0x1d` sweeps and the compact #2497
Default row served as holdouts. The archived ROMs, raw packets and
scoped receipt are in
`Accu64Validation/runs/boot-cold-fetch-sp-return-50111dcb48e4-scoped/`.
[Fixture and decoder](../boot.md#cold-instruction-return-during-an-sp-write)

## Cold IPL3 automatic refresh origin

The #1355 diagnostic IPL3 passed four SummerCart64 direct cold boots
on the NTSC Expansion Pak console in 1, 2, 2, 1 selector order.
Each packet kept the normal runtime Count arms, the original IPL3
Count reset, and 192 RI reads. VI_CONTROL and V_SYNC were zero,
H_SYNC was 2047 and the enable word was `0x007e3634`. The two ROMs
differed only in the last selector byte. With the option off, the
stock loader rebuilt byte for byte and the compact #1355 row passed.

The pre-reset register loop ran from SP DMEM. From the start of the
wait through the pre-reset stamp the hardware captured 45–46 Count
in selector 1 and 1,005–1,006 in selector 2. The attested PIF-boot
Mupen reference passed both exact ROMs and measured 62 and 962 Count.
The earlier cartridge-fetch loop quantized the delay to 1,296 added
Count on both platforms.

The independent #174 CPU/VI measurement translates to a 2048-clock
horizontal period of 1971.96879–1972.02418 Count on the console.
With that interval, all four boots share a feasible BANK phase after
restoring the actual pre-reset Count. There is no joint fit in the
post-reset clock, after restoring only the measured wait, or relative
to refresh enable even after allowing the full enable/readback
uncertainty. Three boots each show one intervening whole-period hole.
The earliest aperture of the fourth permits either zero or one hole.
The archived brackets retain both possibilities. Mupen also admits
a shared phase with the pre-reset Count restored.

The unmodified #1355 scope first read 7,771,675 Count on the console
and 7,372,339 in PIF-boot Mupen. The 399,336 Count difference is
already present at IPL3 entry. Both saved zero after the Count write.
The initial absolute difference locates the discrepancy in the
observed boot timeline without identifying its cause.

The ROMs, raw packets, launcher receipts, joint fits and independent
clock control are archived under
`Accu64Validation/runs/boot-count-refresh-origin-93627fdc4747-scoped/`.

### Early refresh-divider ledger

#1355 selectors 5 and 6 passed 60 markers in each of four independent
SummerCart64 direct cold boots in A/B/B/A order. The same two images
passed in the pinned ares and Mupen PIF-boot references. Both images
share Stage 1 and differ only in the final selector byte. The previous
#1355 selector 1 passed all 192 reads. Compact Default passed in the
stock image, and the stock IPL3 rebuilt byte for byte against the base.

The first two marker groups constrain the local strobe to 0.57–4.07
Count on hardware and 0.82–4.12 Count in the emulators. Each boot has
one ROS1-shaped rate and ordinal region consistent with the withheld
group and observed BANK parity. The hardware periods span 1971.9980
to 1972.0098 Count. The local rate interval alone contributes about
10–12 Count when projected back to reset and 41–49 when projected back
to original Count zero on the console. Wrapped intervals and alternate
integer ordinals remain in the host output.

The two Compare cuts have an outer span of 45 Count on all eight
boots. Hardware places 30 Count between the inner taps. The emulators
place 44 or 45 there and advance only 0 or 1 at the preceding tap. The
pre-reset projection preserves both offsets and the endpoint halves.
Reset-relative and clear-entry phases are reported independently. On
hardware the clear-entry projection places the next opportunity about
1,665–1,732 Count after the stamp. The ares runs give about 881–1,593
Count across their two waits, and the Mupen runs about 390–445. These
are constant-rate projections from the earlier marker window.

Per-boot rates, phase bounds, observed calibration variability, last
group residuals, raw packets and transport receipts are in
`Accu64Validation/runs/boot-count-divider-ledger-2f970db45ba2-scoped/`.
[Fixture and analyzer](../boot.md#early-refresh-divider-ledger)

#### Same-boot current calibration

BCD1 version 3 passed all 60 marker visits on each of four independent
direct SummerCart64 NTSC Expansion Pak boots in A/B/B/A order. The
same two images passed on ares `6fbba6dc` and Mupen `13fe4025`.
Both fit models retained a solution that predicted the withheld
marker block on every boot.

The two selector 6 boots took 35 and 36 automatic trials at physical
address `0x000000`. Both took 14 manual trials, selected target 26
and restored seed 33. The 36-trial boot returned an additional 26
at automatic command 34 before crossing to 27 at command 35. Its
automatic interval was 14,280 Count longer and its manual interval
was 50 Count longer. The hardware targets at `0x000000`, `0x200000`,
`0x400000`, and `0x600000` were 26, 26, 25, and 25 on all four boots.
Both emulators produced targets 25, 25, 24, and 25. At `0x600000`
the target and automatic trial count aligned, but the returned MODE
sequence, selected seed and manual trial count differed.

Every console-to-emulator pair at the same physical slot differed in
at least one of the two trial counts. The same-slot matching probe
counts and recorded paths did align between the emulators. Across
those four matched slots Mupen's manual intervals were 3,178–4,436
Count shorter and its automatic intervals were 372–384 Count shorter
than ares. The packet identifies where these intervals differ and
leaves the source of the per-probe timing differences open.

ROMs, raw captures, source identities, readback sequences, and
per-chip matched comparisons are archived under
`Accu64Validation/runs/boot-divider-current-path-9aa4caa6fb97-scoped/`.

#### Manual calibration bytes and block timing

BCD1 version 4 passed the deterministic byte and Count checks on
four independent SummerCart64 NTSC Expansion Pak cold boots in
A/B/B/A order. Both selector images passed on the same pinned ares
and Mupen references. All eight runs retained 60 divider markers and
both fits admitted predictions consistent with the withheld group.
Legacy selector `01` and the stock compact #1355 control passed.
The stock IPL3 matched the parent byte for byte.

All 16 physical chip visits recorded zero through code 10. At code
11, all ten bytes had their high bit set in each visit, so the loop
shifted 80 times while the number of floating-point increments
ranged from 30 to 71. The terminal blocks contained ten `0xff`
bytes at code 12 or 13. The console spent 2,530–2,534 Count in
the zero block and 19,206–19,210 in the terminal block.

In exact ROM, selector, physical slot, command code and byte
matches, the zero block was 51–55 Count early on ares and 110–114
early on Mupen. The full block was 946–951 early on ares and
2,207–2,211 early on Mupen. MODE path intervals differed by at most
2 Count in those pairs. Subtracting the matched zero-block error
leaves 893–899 Count early on ares and 2,095–2,100 early on Mupen.
The measured block includes uncached SP instruction and stack traffic
as well as the CPU loop and its RDRAM accesses. Those individual
costs remain unresolved.

The captures, per-slot signed contrasts, and linked Stage 1
disassembly are in
`Accu64Validation/runs/boot-manual-byte-timing-b57daebc1a8b-scoped/`.
[Fixture and analyzer](../boot.md#early-refresh-divider-ledger)

#### Automatic MODE search cuts

BCD1 v5 uses the actual IPL3 training inputs on each cold boot. The
image records every MODE response consumed by the automatic loop and
the first command above the actual manual target. An equal response
sets or retains the winning seed and the loop continues searching.
The four chip identities, terminal and restored settings, and the
per-boot off and capture times are in the scoped evidence.

All four direct NTSC Expansion Pak boots passed in A/B/B/A order,
including the 35-second B power-off dwell. Early MODE responses varied
within each physical slot. The 34-trial searches took 471,998–472,031
Count, and the 35-trial searches took 485,926–485,936 Count.

The submitted scoped ROM used selectors `09` and `0a` for the same
Count cuts. The integrated ROM uses `0b` and `0c`. The compiled path records the store before the 256-iteration
settling loop and reads MODE twice when the loop completes. The stop
cut and the separate restore cut distinguish the loop's exit and
restoration from an additional search trial. The guest grades the
sequence and ordering using the actual responses and target.

On the console, the return-to-next-iteration interval was 477 Count
when the current response kept the previous best. A response that
improved the best took 507 Count through the two extra register moves.
At command 24, chip ID 2 followed both paths across the two B boots.
The MODE store bracket and the read-and-decode interval stayed steady
across that change. Both pinned native builds kept the previous best
at the same cut. At command 8, both native builds matched the sampled
MODE response and kept the best seed, as the console did. The complete
local round trip was 11–13 Count shorter in ares and 23–25 Count shorter
in Mupen. Their shorter MODE store and read intervals outweighed a
slightly longer settling interval. The models stopped at commands
32–33, while the console stopped at commands 33–34.

The scoped ROMs, linked IPL3, raw packets and per-chip comparisons are
in `Accu64Validation/runs/boot-auto-mode-cuts-a274d52670e0-scoped/`.
[Fixture and decoder](../boot.md#ipl3-automatic-mode-search-cuts)

#### Automatic MODE publication boundaries

The v6 #1355 cut kept the original command, 256-iteration DMEM
wait, two calls to the Stage 1 gated MODE reader and the automatic
stop and restore checks. All 28 console boots passed, with four
chips reaching code 8 on each. The ascending and descending selector sweeps used
separate direct cold NTSC Expansion Pak boots. Each active profile
enabled a single tap at a fixed IMEM instruction address. The enclosing
Count stamps shared the early IPL3 reset epoch. Count is the
measurement resolution for these cuts.

The pre-store taps were 15 and 30 Count from the fixed opening
on the console and both native engines. The console's post-store
taps were 65 and 80 Count from the opening. The second post-store
tap preceded the fixed wait-opening stamp by 15 Count on the
console, 0–1 on ares and 0 on Mupen. The guest flagged native
visits where those two stamps coincided. The missing interval
appears between the second post-store tap and the wait-opening
stamp. The shortfall is already present in the untapped and
register-sham controls' store brackets. The longer native wait
bracket nearly cancels it by the return from the wait.

Across the moving-tap arms in both orders, the console's fixed
enclosing bracket covered 13,084–13,089 Count and the whole trip
covered 14,000–14,005 Count. The untapped bracket covered
13,084–13,088 Count and the register sham covered 13,085–13,088.
Matching by sweep order, chip, training target and the sampled
six-bit response gave enclosing differences of −4 to +4 Count
from the untapped control across 87 comparable visits.

A separate discrepancy begins with the first gated read. The
first and second return taps give these intervals from the fixed
wait-return stamp, in Count.

| Tap | Original console | ares | Mupen |
| --- | ---: | ---: | ---: |
| First gated return | 510 | 506 | 500 |
| After saving the first word | 540 | 536 | 530 |
| Second gated return | 1035 | 1026–1027 | 1015 |
| One slot after the second return | 1050 | 1041–1042 | 1030 |
| Two slots after the second return | 1065–1066 | 1056–1057 | 1045 |
| After saving the second word | 1095 | 1086–1087 | 1075 |

The first return is 4 Count early in ares and 10 early in Mupen.
At the second return the deficit is 8–9 Count and 20 Count,
respectively. Both gated reads contribute to the difference.
Their individual load, gate-clear and return timings remain
unresolved within each call. The raw words and decoded response
from each cut are retained for comparison.

The scoped record includes the exact linked Stage 1 disassembly,
the movable tap addresses, all console and native packets and
separate whole-boot stage and per-chip trial tables. The native
runs used ares `d79efa2d` and Mupen `a707d6a9` with
`N64_TRIAL_SP_FETCH_RI=1`. The archived original v5 ROM and current
v5 selectors `0b` and `0c` passed. The stock compact Default
#1355 row returned exact zero in 22.009 ms from the run command.
The archive is
`Accu64Validation/runs/boot-mode-publish-boundaries-8c791a69492a-scoped/`.

[Fixture and decoder](../boot.md#ipl3-mode-publication-boundaries)

#### Application-side refresh budget

BCD1 v7 passed four direct cold NTSC Expansion Pak boots in A/B/B/A
order. The two selectors differ only in the selection byte. Both
delayed boots added exactly 900 Count in the final register-only path.
The reset bridge and elapsed segments account for the complete
first-tap-to-ELF interval on each boot.

| Boot | First IPL3 Count | First tap to diagnostic landing (Count) | Next divider opportunity after landing, ROS1 fit (Count, approximate) |
| --- | ---: | ---: | ---: |
| A1 | 7,771,633 | 8,948,984–8,948,986 | 1,950.47–1,951.73 |
| B1 | 7,771,682 | 8,949,040–8,949,042 | 1,845.96–1,847.98 |
| B2 | 7,771,567 | 9,000,055–9,000,057 | 243.93–246.97 |
| A2 | 7,771,583 | 9,016,316–9,016,318 | 1,712.68–1,716.24 |

The post-landing observer provides the independent phase witnesses.
The BANK-only fit on A1 retains two ordinal sequences. The ROS1
read-return model resolves them and fits a period near 1,972 Count
on all four boots. The earlier phase bounds are projections under
the continuous divider assumption. The actual ELF entry follows
the observer and has its own timestamp.

The exact ROMs, independent packets, legacy controls, phase regions
and full time budgets are in
`Accu64Validation/runs/boot-application-divider-budget-a3137a649c7d-scoped/`.
[Fixture and decoder](../boot.md#application-side-refresh-budget)

#### Forward prediction across the loader clear

BCD1 v8 passed direct cold NTSC Expansion Pak boots in A/B/B/A
order. The forecast used only the two pre-clear groups, the
independent #174 period interval, and the final wait opening and
its programmed length. Both the raw BANK forecast and the ROS1
read-return model remained compatible with all three held-out
landing groups in every boot. The early groups placed their first
opportunities at relative ordinals 1 and 513. The three late
groups kept the same spacing and agreed with the toggle parity
across each quiet runway.

| Boot | Forecast at fixed landing (Count) | Held-out fit (Count) | Observed minus forecast (Count) | Late rising anchor ordinal |
| --- | ---: | ---: | ---: | ---: |
| A1 | 84.213–106.615 | 91.702–94.740 | −14.912…10.527 | 2864 |
| B1 | 732.355–752.677 | 740.424–742.473 | −12.253…10.118 | 2865 |
| B2 | 878.772–915.941 | 905.449–906.215 | −10.491…27.443 | 2865 |
| A2 | 1224.642–1232.245 | 1229.957–1230.729 | −2.288…6.086 | 2864 |

These intervals refer to the same next divider edge in each
boot's ROS1 fit. The scored A boots had even rising-to-rising
spacing across the active loader interval. Both scored B boots
and both scouts, including the zero-wait scout, had odd spacing.
The clock prediction therefore held in the presence of either
BANK parity relationship. The taps bracket the intervening
loader activity and leave the timing of any parity change open.
The stage-landing cut followed the fixed landing by 273–274
Count on original hardware.

The bulk clear issued eleven SP writes and took
934,239–934,346 Count from the first offer through the final
drain on console. The pinned ares a400 and Mupen m400 builds
also retained raw and ROS1 forward compatibility. Their clear
durations were 815,209 and 1,045,010 Count respectively.
These measurements cover the Accu64 loader clear. The linked
layout and raw packet record the address sequence, requested
lengths, effective row counts, and queue-full polling order.

Both uninterrupted v7 selectors passed on the candidate
diagnostic loader. The stock #1355 compact row also passed with
the byte-identical stock IPL3.

The exact ROMs, phase regions, raw taps, receipts, and linked
loader map are in
`Accu64Validation/runs/boot-preclear-forward-phase-a6d370faecde-scoped/`.
[Fixture and decoder](../boot.md#forward-prediction-across-the-loader-clear)

#### Cache work during the loader PI transfers

BCD1 v9 passed four direct cold NTSC Expansion Pak boots in
`24/25/25/24` order. Both v8 controls passed with the original loader
bytes and the exact v9 application payload at the same cartridge
address. The stock #1355 compact row passed. The early and held-out
BANK groups and blank VI controls passed on each diagnostic boot.

Both loader revisions transferred 2,408 bytes from `0x10001e38` to
`0x807ff698`. The final compressed DMA transferred 294,574 bytes from
`0x10007570` to `0x8003bad0`. It produced 536,784 bytes at
`0x80000400`, covering 33,549 data-cache lines. This application
image is 126 compressed DMA bytes larger than the historical v8 image.

| Interval in CP0 Count | Console | Pinned ares | Pinned Mupen |
| --- | ---: | ---: | ---: |
| Stage 2 post-offer to D-cache clear | 14,708–14,710 | 10,256 | 14,322 |
| Stage 2 D-cache clear to I-cache clear | 15,022–15,026 | 10,976 | 15,021 |
| Stage 2 wait entry to drain stamp | 130 | 737 | 125 |
| Final post-offer to decode return | 2,795,581–2,795,946 | 2,851,856 | 2,735,187 |
| Final decode return to cache completion | 170,227–170,262 | 109,571 | 100,654 |
| Final cache completion to wait entry | 5,116 | 4,906 | 4,876 |
| Final wait entry to drain stamp | 371–373 | 376 | 375 |

The first PI_STATUS read was `0x8` at both waits on all console and
Mupen runs. Ares saw `0x1` at Stage 2 and `0x8` on the final segment.
The two console DMAs had finished by their first polls. Those reads
give upper bounds for DMA completion, and the cache work is measured
as elapsed CPU time with PI service concurrent.

Within selector, the v9 Stage 2 post-offer-to-drain interval was 57–60
Count longer than the matched v8 control. The final post-offer-to-drain
interval moved by +46 to +545 Count across the four independent boots.
The receipt retains signed changes at the other cuts and the raw BANK
phase brackets for each boot.

The exact ROMs, raw packets, toolchain, layout and native component
receipts are in
`Accu64Validation/runs/boot-loader-cache-drain-f50742cf8946-scoped/`.
[Fixture and decoder](../boot.md#cache-work-during-the-loader-pi-transfers)

#### Same-boot BANK and serial return phase

Four direct cold NTSC Expansion Pak boots passed BCD1 v10 on one
selector `24` ROM. Each packet held both BANK samples and the 13-read
settled SBP1 train. The stock #1355 compact Default row reported MATCH.
Both loader images matched separate base builds byte for byte.

The first IPL3 Count ranged from 7,771,639 to 7,771,663. Each boot
resolved one post-reset serial residue and retained a 29–31 Count
reset bridge. At a common BANK-compatible rate, the four first stamps
fit 32–33 CPU clocks after their respective projected serial edges.
The absolute projected grids differ. The largest stamp admits zero
or one extra period once the signed grid shift and bridge aliases are
carried through. This comparison assumes continuity of the serial grid
through the boot interval.

The ROM, neutral seed, raw packets, independent rate and residue fits,
signed aliases, and exact request revision are in
`Accu64Validation/runs/boot-joint-serial-divider-7f8a674fefeb-scoped/`.
[Fixture and decoder](../boot.md#bank-rate-and-pif-return-phase-on-one-boot)

#### Same-boot serial phase with continuous Count

Four independent direct SummerCart64 NTSC Expansion Pak cold boots
passed #1355 selector `31` on the same ROM with a four-port neutral
seed. Each boot measured a 30-Count interval across the checked NOP
in the original Count-write slot. Each complete SBP1 train fixes one
reply residue in the original Count epoch. The first IPL3 Count does
not enter either the serial phase estimate or the BANK fit.

| Boot | First IPL3 Count | Serial residue (CPU clocks mod 96) | First tap after grid edge (CPU clocks) | BANK-only rate (Hz) |
| --- | ---: | ---: | ---: | ---: |
| A | 7,771,665 | 38 | 28–29 | 48,681,365.559–48,681,632.318 |
| B | 7,771,660 | 30 | 26–27 | 48,681,375.923–48,681,613.527 |
| C | 7,771,651 | 12 | 26–27 | 48,681,376.007–48,681,622.870 |
| D | 7,771,651 | 12 | 26–27 | 48,681,372.840–48,681,610.364 |

The selector `24` reset control passed with late residue 84 and
original-epoch candidates 78–82 across a 29–31 Count bridge. Stock
compact #1355 reported MATCH. The diagnostic loader matches the
preceding BCD1 build through the first Count tap. The stock loader
matches byte for byte. The phase estimates apply to the settled
read train and leave any earlier serial-grid shift unobserved.

The exact ROMs, raw captures, per-boot rate and phase constraints,
request revision, and decoder are in
`Accu64Validation/runs/boot-serial-single-epoch-99164e1b0b55-scoped/`.
[Fixture and decoder](../boot.md#bank-rate-and-pif-return-phase-on-one-boot)

#### Continuous Count PI LAT displacement

Four independent direct-SC64 NTSC Expansion Pak boots ran the original
selector `31` image and the header-only LAT `0x40` to `0x50`
treatment in baseline, treatment, treatment, baseline order. Complete
cart readbacks matched the selected images. Two separate ELF-entry
boots confirmed LAT `0x40` and `0x50` with PWD `0x12`, PGS 7 and
RLS 3 in both. The program-header DMA took 13 and 14 Count longer
in the matched comparisons. All four timed boots passed the original
BCD1 and SBP1 guards.

| Order | First Count, base → LAT | Serial residue, base → LAT | Serial slot, base → LAT | Slot change after both modeled copies |
| --- | --- | --- | --- | ---: |
| Base first | 7,771,556 → 7,795,868 | 8 → 30 | 161907 → 162413 | +2 |
| LAT first | 7,771,631 → 7,795,756 | 72 → 6 | 161908 → 162411 | −1 |

Both first Count halves select the same slot in every boot. The response
fit selects phase rotation 0 relative to CPU Count in all four visits.
The first-tap differences were +24,312 and +24,125 Count. Removing the
second copy's modeled 12,096 Count leaves +12,216 and +12,029 Count,
with slot changes of +254 and +251. Removing the preceding copy's
equal contribution leaves +120 and −67 Count. These signed changes
precede the checked NOP in the Count-write slot. They show variation
in the first-tap relation to the settled serial grid across the two
matched pairs. A reproducible LAT-only correction or the first
diverging PIF transaction remains unresolved.

The four raw BANK intervals share 48,681,377.502–48,681,597.336 Hz.
The response-shaped intervals share 48,681,485.857–48,681,489.448 Hz.
These rates are effective video-to-Count ratios expressed using
the nominal master oscillator. Both fits use the BANK brackets and
neither uses the first IPL3 Count. The exact rate/epoch regions and
half-clock combinations remain in the archived decoder output.

A separate companion kept the original ROM bytes from `0x40` through
the first IPL3 Count instruction and extended only the late BANK group
spacing from 512 to 32,768 periods. The pre-clear groups retain their
original 512-period spacing. The archived companion patch centers the
existing read aperture after the longer wait and makes the in-ROM
forecast check the longer group ordinals. Both reciprocal pairs
passed. Their independently derived residues were 59 and 44 in the
forward pair, and 56 and 54 in the reverse pair when listed base to LAT.
The first Count shifts were +24,284 and +24,306 Count. Removing both
copy terms leaves +92 and +114 Count, with +2 normalized slots in
each pair for both first Count halves.

The long companion's common raw rate interval is
48,681,475.945–48,681,515.294 Hz. Its common response-shaped interval
is 48,681,497.273–48,681,503.533 Hz. The raw overlap supports a common
rate across the two cohorts. Their response-shaped intervals are
disjoint, so one constant rate with that response model cannot
explain both cohorts. The long control independently tightens the
rate and repeats the +2 slot outcome under that aperture. Neither
observable identifies the first differing serial request. The stock
#1355 compact row passed in 40.765 ms.

The addressed request SHA-256 is
`fcb7f45b550803871ce3f9e3fffe67986952f9b51d0fadac7c865b70cb068985`.
The images, raw packets and replay tool are in
`Accu64Validation/runs/boot-serial-lat-displacement-fcb7f45b5508-scoped/`.
[Fixture and decoder](../boot.md#pi-lat-displacement-with-continuous-count)

#### Cold horizontal epoch from SP IMEM stalls

The two direct-SC64 NTSC Expansion Pak BHE1 boots ran #1355 selectors
`41` and `42` with opposite visit orders. Both retained the original
`H_SYNC=2047` with scanout disabled and automatic refresh enabled. The
SP stayed halted and DMA idle. DPC CURRENT remained zero with a stale
END and no pending range. The guarded Count cuts realized all 144
active and 18 quiet SP openings per boot. All 18 independent DPC
reference reads per boot resolved the same RCP rotation within that boot.

| Order | Three-clock stalls by group | Effective period in Count |
| --- | --- | --- |
| Forward | 10 / 7 / 8 | 1972.003460208–1972.003464737 |
| Reverse | 7 / 7 / 7 | 1972.003556253–1972.003568370 |

Every resolved stall was between the interior taps. Every quiet visit
had zero excess. The first two sweeps determine six phase aliases at
15-Count spacing for each boot, and the third sweep preserves all six.
For the alias nearest Count zero, the projected edge is
−10.860…−10.767 Count forward and −10.582…−10.311 Count reverse. The
other aliases are retained along with their exact period/phase polygons.
The fit uses the SPA1 stall shape and the DPC rotation. It uses neither
the BANK response cuts nor the first IPL3 stamp. The two measured
period intervals apply to these separate cold boots.

The addressed request SHA-256 is
`b0e1dd4f622cf8af0f30ec2c6ee267261d5cd6bb13ef63e58a497324874d5032`.
The ROMs, packets and decoder output are retained in
`Accu64Validation/runs/boot-sp-horizontal-epoch-b0e1dd4f622c-scoped/`.
[Fixture and decoder](../boot.md#cold-horizontal-epoch-from-sp-imem-stalls)

#### Local cold SP and BANK phase

The two reciprocal direct-SC64 NTSC Expansion Pak BLH1 boots passed
#1355 selectors `43` and `44`. Each boot captured two sweeps of 48
active SP openings and six quiet controls, with six independent DPC
reference taps per sweep. Both sweeps were bracketed by 20 timed BANK
reads on each side. All quiet controls saw zero excess. The separation
between the SP sweeps was 11,609,182 Count forward and 11,611,154 reverse.

| Order and cut | Active opening Count | Three-clock stalls | Midpoint SP minus BANK, Count |
| --- | --- | ---: | --- |
| Forward early | 14,056,190–14,797,685 | 5 | −0.461…+1.711 |
| Forward late | 25,665,373–26,406,868 | 6 | −0.771…+1.351 |
| Reverse early | 14,137,065–14,878,514 | 6 | −0.594…+3.651 |
| Reverse late | 25,748,228–26,489,677 | 8 | −0.961…+1.541 |

The signed ranges show the one local SP alias that admits a shared fit
with both adjacent ROS1-shaped BANK clusters. Raw visibility admits two
aliases per cut. The decoder preserves the other aliases and the exact
signed intervals. Each boot admits a cross-stage shared affine fit
with the ROS1 shape, unlike the earlier widely separated comparison.
The local intervals still admit a small phase difference.

The retained selectors `31` and `41` passed their guest and BCD1
checks. The separate selector `41` boot recorded all three BHE1 sweeps
with the expected local stall signatures. Its three SP-only groups
admitted no common affine fit in the host diagnostic.

The addressed request SHA-256 is
`c83490591d379b51d5ba1d6a8bbacf183dc978d217126026ef7538075b524b26`.
The ROMs, packets and decoder output are retained in
`Accu64Validation/runs/boot-sp-bank-local-epoch-c83490591d37-scoped/`.
[Fixture and decoder](../boot.md#local-cold-sp-and-bank-phase)

#### Cold Compare and NOP near a horizontal edge

CCH1 selects #1355 `45` or `46` in the Mode 2 diagnostic.
Each direct-SC64 cold boot captures 30 active and two off-edge
openings per opcode, and 16 active and two off-edge SP witnesses.
The observers keep Count continuous and record RI automatic refresh
clear, SP halted, and the inherited `H_SYNC=2047` with scanout off.
The 416-byte ledger occupies the unused IMEM gap before the MODE
image, clear of the live Stage 1 DMEM stack.

The forward scout measured 15/32/14 Count across the three adjacent
Compare intervals, with the 32-Count inner aperture opening at
8,854,294. Later reciprocal captures independently measured
15/32/15, including at openings 8,522,990 and 8,877,941.
The shaped later BANK projections contain the edge within some
32-Count apertures and overlap the opening in others. The unchanged
30-Count Compare and NOP cuts include apertures with a contained
projection. The independent forward SP witness recorded one- and
two-Count extensions between its interior taps while RI automatic
refresh was still disabled. The projections do not establish the
exact instant or mechanism of the early edge.

The continuous-Count guard accepts either observed 32-Count shape
in one Compare position if the other Compare and the NOP have
15/30/15 spacing. This includes the archived ares ar4 adjacency
15/32/15 with ordinary companion cuts. The earlier ar4 verdict
is preserved in its original packet. With the archived BLH1 IPL3
image and the revised Accu64 application, the pinned ar4 Ares replay
reproduced all twelve original Count stamps and passed the guest
verdict. The full candidate cartridge also passed under the same
settings, with 30 Count for all three inner intervals on that boot.

The addressed request SHA-256 is
`60ec5922b500c3f8c96b8e681b9786bae6da8c2da5baa254b09c1f50d2e441bb`.
Exact ROMs, raw captures and projected brackets are retained in
`Accu64Validation/runs/boot-compare-horizontal-cut-60ec5922b500-scoped/`.
[Fixture and decoder](../boot.md#cold-compare-and-nop-near-a-horizontal-edge)

#### First-seconds CPU/VI clock windows

BTF1 selects #1355 `47` or `48` in Mode 2. The forward and reverse
NTSC direct boots passed after approximately five seconds off following
120 seconds of powered conditioning. The pre-calibration IMEM shots
opened at 8.074–8.714 million Count. The first two post-enable groups
cover 14.253–15.122 million and 27.400–28.271 million Count across the
two boots. The final windows extend past 477 million Count. A forward
repeat after 60.002–60.004 seconds off also passed. All eight post-enable
groups on each boot recorded both inside-stall outcomes and passed
their independent DPC rotation and quiet checks.

Using the calibrated BANK response shape and the compatible SP solution,
the change between the first two post-enable secants was
−19.093…+60.087 ppb forward, −13.172…+58.405 ppb reverse and
−27.367…+37.397 ppb on the longer-off repeat, relative to the nominal
Count/VI ratio. All three shaped intervals include zero. The raw fits
are wider. Later gaps retain multiple
whole-line aliases within the declared period search. The pre-enable
taps have wider phase uncertainty from the IMEM launch and lack a
contemporaneous BANK transition. They remain useful as direct stall
witnesses while automatic refresh is disabled.

The addressed request SHA-256 is
`21d93d8bbabdc713d553800308f87dfad2c623484c4114251804bc7f875452ac`.
Exact ROMs, raw captures, power-control receipts and signed interval
solutions are retained in
`Accu64Validation/runs/boot-thermal-first-seconds-21d93d8bbabd-scoped/`.
[Fixture and decoder](../boot.md#first-seconds-cpuvi-clock-windows)

#### Pre-enable horizontal train

BHT1 #1355 `49` and `4a` passed on two independent NTSC direct
cold boots. The two blind traversals covered all 1,972 nominal Count
per line under the stated local-period limits in each boot. The
128-visit traces retained ten forward and seven reverse net-positive
response groups, including adjacent +2/−1 redistributions. Each scope
then completed both post-enable SP/BANK windows. The original BTF1
selectors remain separate.

The pre-enable response fits have widths of 13.224 Count forward
and 12.652 reverse. The fits use the pre-enable sampler's observed
quiet pattern and retain either launch half. The shaped post-enable
secant, when extended backward, gives observed-minus-projected
intervals of −2.848…+10.597 Count and −1.086…+11.931 Count.
The raw BANK response gives wider intervals. Zero remains admissible
on both boots. Uncertainty in the independent pre-enable response
exceeds the requested half-Count resolution and the three-video-clock
comparison.

The addressed request SHA-256 is
`c627c3d889f4ed4c30a28710f7371a8c274b66b7250dfc001f2498edf8851bcc`.
Exact ROMs, raw packets, native engine receipts and every alias are in
`Accu64Validation/runs/boot-preenable-horizontal-train-c627c3d889f4-scoped/`.
[Fixture and decoder](../boot.md#pre-enable-horizontal-train)

#### Held-out BCD1 serial grid transition

Seven independent direct SummerCart64 cold boots passed #1355 on the
archived selector `31` ROM and neutral four-port seed. Collection
stopped on the second resolved residue above 56. The prediction pinned
48,681,494 Hz and put residues 0–56 at grid index 161909 and 57–95 at
161908. The five lower-side visits agreed for both first Count halves.
The upper-side visits measured residue 57 at index 161909 (first Count
7,771,675) and residue 84 at index 161908 (first Count 7,771,639).

The frozen split missed at 57. The raw BANK bounds admit the pinned
rate in each visit and overlap at 48,681,335.290–48,681,557.222 Hz. The
response-shaped bounds exclude the pinned rate in every new visit,
leaving the fixed-rate scheduler hypothesis unresolved under that fit.
The existing in-ROM checks grade the capture and the model comparison
is observational.

The frozen prediction, both Count halves, per-boot BANK bounds and raw
packets are in `Accu64Validation/runs/boot-serial-grid-holdout-5a52d74489c3-scoped/`.
[Fixture and decoder](../boot.md#bank-rate-and-pif-return-phase-on-one-boot)

#### BCD1 prepare interval and observer control

Two independent direct cold boots of #1355 selector `32` and two of
`33` passed in reciprocal order. The stock #1355 compact check and both
selector `31` controls passed. The first IPL3 tap matches the archived
continuous-Count loader through its instruction word.

| Trace interval | Console Count | ares a564 | Mupen m564 |
| --- | ---: | ---: | ---: |
| First IPL3 tap to leaf entry | 14,919 | 14,914 | 14,918 |
| Header initialization | 26,010 | 26,010 | 26,010 |
| VI reads and IMEM stores | 1,349 | 1,341 | 1,333 |
| Timer image through `SYNC` | 33,803–33,805 | 33,804 | 33,804 |
| Last tap to wait | 2,134–2,135 | 2,127 | 2,128 |

Tap minus sham whole-leaf duration spans −2…+1 Count
across all physical pairings. The observed VI block accounts
for the largest console-minus-emulator interval in the instrumented
leaf. Both engines replayed the archived uninterrupted packet byte for
byte with the pinned settings. The new leaf's fetch path differs from
the uninterrupted control, so the split localizes the new fixture's
discrepancy. Each difference of two raw Count stamps admits ±1 CPU
clock from the unknown halves. The interval costs are observational.

The request, exact ROMs, cold and native packets and replay output are
in `Accu64Validation/runs/boot-first-wait-split-99073a1c28da-scoped/`.
[Fixture and decoder](../boot.md#prepare-interval-before-the-count-wait)

#### BCW1 cartridge word service before and after RDRAM training

Two independent direct SummerCart64 NTSC Expansion Pak cold boots
passed #1355 selectors `26` and `27`, with 20 visits before training
and 20 after training on each boot. BCD1 selector `24` on the same
diagnostic image passed its original transfer and BANK checks.
With the displayed build ID fixed, the stock loader and full stock
ROM matched the baseline byte for byte. Its warm #1355 Default
dispatch reported MATCH in 38.739 ms after USB RUN.

The first IPL3 taps were 7,771,633 and 7,771,666 Count. The
pre-training visits began at 7,998,334 and 7,998,363 Count with RI
SELECT zero, before the loader initialized USB, reset Count or
programmed RI. The post-training visits began at 4,090,533 and
4,075,456 Count in the new epoch, with RI SELECT `0x14` and
RI REFRESH `0x007f3634`. Both epochs used the fixed IMEM body at
`0xa4001800`, data destination `0xa4001c10`, and cartridge
source `0xb0006800` or `0xb0006980`. The measured PI tuple was
`40/12/07/03` in register order. The original tuple was restored.
All samples retained halted SP, idle PI, payload, guard and code
checks. The ordinary Count reset check passed on the same boots.

These times are CPU clocks per word over 16 to 64 in-page
iterations. Each interval conservatively carries the unknown
Count halves through the subtraction and slope fit.

| Boot and epoch | Cartridge LW minus ALU | Dependent copy minus local SW |
| --- | ---: | ---: |
| Forward before training | 212.916–213.084 | 212.958–213.125 |
| Forward after training | 212.791–212.959 | 212.958–213.125 |
| Reverse before training | 212.875–213.042 | 212.958–213.125 |
| Reverse after training | 212.916–213.084 | 212.916–213.084 |

The short 4-to-16 dependent-copy slope added approximately
213 CPU clocks per word over the matched local store in both
epochs. The local store itself added approximately nine clocks
per iteration to the IMEM ALU path. The 64-word page crossing
changed the cartridge LW minus ALU time by 0…+8 and −2…+6
CPU clocks before training, then by −2…+6 and −10…−2 after
training. Those signed contrasts are retained by boot. The
192-word walk from the same unaligned start adds a second
crossing and still gives approximately 213 clocks per word
after subtracting the matched register-only or local-store
control.

Both orders replayed on ares a498 and Mupen64Plus m502, with
the requested manifests and all functional checks passing.
The console-minus-native in-page slope is within one CPU
clock per word for the short fits and 0.30 for the long fits.
The diagnostic therefore bounds the proposed almost 12-clock
per-word gap for this deliberately repeated cartridge load.
The original trampoline's service pattern and the first Count
offset remain outside this measured aperture. Variations at the
page crossing and long-loop endpoints are observational.

The addressed request SHA-256 is
`5504d533d8d462ff99f204a580c26c3abc48da3f6c9535985370045807ef16a9`.
The unselected diagnostic ROM SHA-256 is
`ffb55246bda3a80328c66e6d30258875d2e027277ffcb99074708e4980b43d9f`.
The raw packets, native comparisons and build receipts are in
`Accu64Validation/runs/boot-cart-word-intercept-93953a6e-scoped/`.
[Fixture and decoder](../boot.md#cartridge-word-service-on-both-sides-of-rdram-training)

#### PI header slope before the first tap

Twelve independent NTSC SC64 direct boots ran the archived BCD1 v9
#1355 `0x24` loader. The forward and reverse cohorts each began and
ended with `80371240`. Complete pre-power cartridge readbacks matched
every selected image. The four alternative images differ from the
selected baseline only in the LAT and PWD bytes.

| Header change | Forward vs first baseline | Forward vs last baseline | Reverse vs either baseline | Ares a498 | Mupen m502 |
| --- | ---: | ---: | ---: | ---: | ---: |
| LAT +16 | 24,213 | 24,192 | 24,376 | 24,194 | 24,148 |
| PWD +8 | 24,220 | 24,199 | 24,289 | 24,194 | 24,148 |
| Both | 48,477 | 48,456 | 48,459 | 48,389 | 48,393 |
| LAT +1 | 1,512 | 1,491 | 1,603 | 3,000 | 3,048 |

The table gives first-tap shifts in Count. The one-step LAT change
shifted the console by about half the native replay shift. Both large
single changes were near the two-copy prediction of 24,192 Count.
The combined shift was 72–93 Count above the linear prediction.
The LAT-minus-PWD contrast was −7 in the forward cohort and +87
in the reverse cohort. The combined interaction was +44 or +65
against the two forward baselines and −206 against either reverse
baseline. The comparisons retain those differences individually.

The forward baselines differed by 21 Count. Both reverse baselines
measured 7,771,567, which was 90 and 111 Count below the forward
baselines. The difference was already present at the first tap.
First tap to reset changed by 8,614–8,618 Count for the large singles,
17,229–17,235 for the combined setting and 249–251 for LAT +1.
These later intervals supply a separate check of header acceptance.

All accepted same-boot BANK projections to original Count zero gave
treatment-minus-baseline phase differences whose intervals included
zero. The projection is modulo a line. A fixed cost per cartridge
word cancels in the timing contrasts.

All ten pinned native replays matched the archived packets byte for
byte. The console and emulator packets, cart verification, separate
ELF-entry PI register readbacks and oscillator fits are in
`Accu64Validation/runs/boot-pi-header-slope-f6e1f634b9da-scoped/`.
[Fixture and decoder](../boot.md#pi-header-slope-before-the-first-ipl3-count)

#### IPL3 Count power history

Among 39 distinct receipt-verified #1355 startup packets from before
the handoff, 37 put the first IPL3 Count between 7,771,541 and
7,771,747. The two outliers are 403,598,032 and 336,071,325. The
early ledger and ACCT copies agree in both. The historical A1 and A2
packets have the same exact ROM, authenticated neutral receiver and
approximately five-second off intervals. First tap to reset took
76,872 and 76,871 Count, respectively.

For A2, even the enclosing host interval of about 7.44 seconds
is shorter than 403,598,032 ticks at the nominal Count rate. The
legacy outlier fits inside that coarse bound and has no historical
first-heartbeat timestamp. The archival receipts establish separate
boot leases, so they provide no directly measured predecessor Count.
The pinned native same-image A/B receipts have identical first taps
within each engine.

The independent #174 blank VI measurement limits the 2,048-clock
horizontal period to 1,971.96879–1,972.02418 Count. For historical A2,
the accepted marker fit contributes about 1,905 Count of period
uncertainty back to original Count zero and about 13 Count back to
the first tap. A1 and A2 admit overlapping first-tap phases and
line-period intervals under the same ROM. The phase projection
leaves the physical origin of the larger raw value open.

The same BCD1 `05` ROM passed six times in three uninterrupted
pairs. The departing Count increased from about 392 million to 697
million with the longer idle. Off intervals covered 5.028–5.033
seconds and 30.024 seconds. All six first taps were 7,771,564–7,771,675.
The arriving taps fit the wall-time bounds for a fresh startup. Both
carry-over models, with the clock held or advancing while off, were
inconsistent with the measured departing and arriving Counts.

The first guest USB line followed the on request by about 1.60–1.63
seconds on five boots and 2.25 seconds on the long-off arrival. The
longer heartbeat delay still accompanied an ordinary first Count.
All six BANK fits choose middle and withheld-group lines 513 and
1025 within the independent blank VI period limits. A shared phase
is feasible at 1,956.20–1,970.95 Count on the original-zero projection.
The first-tap intervals have empty joint overlap in these six boots.
The wall-only brackets admit a full line of phase. The original
outliers were absent from the controlled pairs.

The paired receipts, raw replies, historical inventory and exact ROMs
are in `Accu64Validation/runs/boot-count-power-history-0319a3ce34ee-scoped/`.
[Fixture and analyzer](../boot.md#ipl3-count-across-power-cycles)

## Cold IPL3 debug transport

All four direct SummerCart64 boots pass #1355 with its original reset
checks. The boot order was print, sham, sham, print. The two ROMs differ
only in the final selector byte. All boots select SummerCart64, report
the same PI domain settings, and emit the later Stage 2 messages and
Accu64 reports. The no-print arm omits the first banner.

| Arm | First to reset (Count) | USB init (Count) | Banner or sham (Count) | Outside both calls (Count) |
| --- | ---: | ---: | ---: | ---: |
| Print A | 78599 | 8825 | 47074 | 22700 |
| Sham A | 32285 | 8825 | 975 | 22485 |
| Sham B | 32284 | 8825 | 975 | 22484 |
| Print B | 77189 | 8825 | 45664 | 22700 |

The extra first-banner service is 44689–46099 Count. The remaining
same-console difference is 215–216 Count. The measured interval from
the PI snapshot to the USB init opening accounts for 216–217 Count of
that difference. The residual includes the wrapper's observation work.
Adjacent Count reads measure 107–108 Count on the cartridge path.

Pinned ares and Mupen PIF boots pass the same two ROMs and select
ISViewer. Their banner intervals are 13177 and 13143 Count. The
matched sham intervals are 976 and 975. The console's measured time
outside both call brackets is only 95–160 Count greater across
the corresponding arms. PI domain 1 is `40/12/07/03` everywhere.
Domain 2 is `ff/ff/00/03` on the console and zero in both references.
The post-first difference in these captures is localized to the debug
calls, principally the first banner through the different pipes.

Both original refresh selectors pass with 192 samples and zero in the
Count-reset ledger. The ordinary loader rebuilds byte for byte and the
compact Default row passes. The diagnostic result leaves the interval
before the original first timestamp unmeasured.

[Fixture and packet](../boot.md#ipl3-debug-transport-before-the-count-reset)

## Uncached IMEM Compare return

The original NTSC Expansion Pak console passed both BCT1 orders.
All 24 Compare cuts gave `[15, 30, 15]` across six JALR residues.
All 12 independent Count cuts gave `[15, 0, 14]`, with the middle
value denoting the first post-write Count. The original BCD1 ledger
has eight matching Compare cuts and shows both 14 and 16 Count in
the early Count reset's post-write interval. The focused fixture uses
the same IMEM instruction offsets in a controlled runtime window.

| Engine | Compare tuples | Count control |
| --- | --- | --- |
| Original NTSC console | `[15, 30, 15]` | `[15, 0, 14]` |
| Original ares | `[0, 45, 15]` or `[1, 44, 15]` | `[15, 0, 14]` |
| Original Mupen | `[0, 45, 15]` | `[15, 0, 15]` |
| First ares correction | `[15, 30, 15]` or `[15, 31, 15]` | `[15, 0, 14]` |
| ares `3ae9d517` | `[15, 30, 15]` | `[15, 0, 14]` |
| Mupen `c00d38e1` | `[15, 30, 15]` | `[15, 0, 15]` |

The exact Compare grade rejects the 31-Count intermediate on six of
12 first-correction ares rows. Both candidates in that archive match the
three adjacent Compare deltas. Corrected Mupen retains a one-Count
difference in the independent Count cut. The two existing BCD1
scopes and stock compact #1355 passed. Their loaders match the earlier
BCD1 qualification byte for byte.

Raw captures, ROMs and transport identities are archived in
`Accu64Validation/runs/boot-compare-return-timing-8d578319c6dc-scoped/`.
[Fixture and decoder](../boot.md#uncached-imem-compare-return)

### Complete Compare return and store slots

Independent direct SC64 boots passed the tightened selectors 7 and 8
with all 24 Compare calls at 480, 479, or 478 CPU clocks for realized
launch residues 0, 1, or 2 modulo three. All 12 Count reset cuts
retained the original tap tuple, closing on half 1 at 179 CPU clocks
from the new zero seed.

Selectors `0x09` and `0x0a` passed all 144 visits across both launch
orders. At every matched phase, DMEM and IMEM have the same
register-only call time. The table shows the extra CPU clocks from
adding stores to that call. SW1 through SW4 follow the fourth Count
tap in program order.

| Store slots | DMEM | IMEM |
| --- | ---: | ---: |
| All four | 10 | 27 |
| Omit SW1 | 7 | 18 |
| Omit SW2 | 7 | 18 |
| Omit SW3 | 6 | 18 |
| Omit SW4 | 10 | 27 |

Omitting SW4 leaves the measured return unchanged in either bank.
Removing any one of the first three IMEM stores from the four-store
sequence saves nine CPU clocks at return. Destination words and
adjacent guards are read after the closing triplet.

The exact forward images reject ares `3ae9d517` and Mupen `c00d38e1`
on call time. Opening-to-entry Count and Compare taps match.
Both engines return nine clocks late with all four IMEM stores. Their
register-only calls match the console. With SW4 omitted, Mupen matches
the console in all six IMEM phases and ares is 0–1 clocks late. This
isolates the extra return time to the post-tap store sequence. The
separate Count-reset tuples and new-epoch closing clocks remain in
the receipts. BCD1 selectors 5/6 and stock compact #1355 passed.

Exact ROMs, packets, launch receipts and signed native comparisons
are archived in
`Accu64Validation/runs/boot-compare-return-tail-fef519ca2060-scoped/`.

## SBP1 first direct PIF return phase

[#559 parameter 0x28](../boot.md#first-direct-pif-read-after-the-ipl3-count-reset)
captures the first direct PIF final-word read after cartridge startup
and before Accu64's normal SI boot probes. RDK IPL3 Stage 1 writes
zero to Count. The raw packet retains that reset ledger, the earlier
ELF Count, and the Count and half phase at the timed issue and close.
This measurement uses the post-reset timebase on the Accu64 boot path.

Five calibration boots and two independent scored cold boots on the
NTSC Expansion Pak console completed 13 reads each. All reads within
one boot close on a single 48-Count cadence. Across cold boots, the
absolute closing phase varies. The first dependent close supplies
the per-boot phase reference, and each read grades against the
earliest edge at or above the 1,958-CPU-clock floor. Of 91 reads, 86 close at the earliest edge and five close one period later.
The packet retains the exact Count half for each tap and records the
raw SI_STATUS, MI and inherited video and refresh state.

| Boot | Count before reset | ELF Count | First issue Count + half | First close Count + half | Close Count mod 48 + half | First interval (CPU clocks) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| scout-a | 7824573 | 17521246 | 30694794 + 1/2 | 30695810 + 1/2 | 2 + 1/2 | 2032 |
| scout-b | 7826060 | 17543558 | 30717140 + 0/2 | 30718157 + 1/2 | 29 + 1/2 | 2035 |
| scout-c | 7827491 | 17520430 | 30694023 + 1/2 | 30695046 + 0/2 | 6 + 0/2 | 2045 |
| scout-d | 7824651 | 17507501 | 30681083 + 0/2 | 30682081 + 1/2 | 1 + 1/2 | 1997 |
| scout-e | 7827485 | 17499850 | 30672947 + 0/2 | 30673927 + 0/2 | 7 + 0/2 | 1960 |
| cold-a | 7827482 | 17519159 | 30692712 + 1/2 | 30693706 + 0/2 | 10 + 0/2 | 1987 |
| cold-b | 7827509 | 17511914 | 30685449 + 1/2 | 30686457 + 0/2 | 9 + 0/2 | 2015 |

The four neutral ports stayed connected. Both #559 SIR1 holdouts
passed all 384 visits each on cold and warm runs. The unselected
ROM passed #559 Default in 57.059 ms over warm USB. Warm parameter
`0x28` returned the expected boot-fixture skip, and #1355 passed
with its saved IPL3 Count ledger. Host validation ran 375
tests with 38 optional skips.

The SBP1 ROM SHA-256 is
`b02a74a8bd8a3e4f154573476e7563b3556112767131d6d9c0cc2d6d16a19282`.
The addressed request SHA-256 is
`9927c3bc2cb77cc843bd1da2c260ebaeff83021503c8a224f6921b9b9bd06c5e`.
The ROMs, raw packets, and per-boot absolute and relative timing are in
`Accu64Validation/runs/direct-pif-boot-count-phase-6de8bfa3/`.

## SBP1 uninterrupted Count at the ELF-entry SI reply

On the direct SummerCart64 NTSC Expansion Pak console, two cold
boots each of [#559 `0x2d` and `0x2e`](../boot.md#matched-cold-count-reset-and-uninterrupted-control)
passed the safe ELF-entry read and the settled runtime read. The
paired ROMs differed only at the scope selector. Both uninterrupted
boots advanced Count by 47 ticks across the reset slot. The
paired reset controls read zero at the first post-write tap.

| Witness | First Count | ELF reply close Count + half | Absolute signed residue | First-relative signed residues |
| --- | ---: | ---: | ---: | ---: |
| N64 2e-a | 7771678 | 24069196 + 0/2 | −40 | −37, −36 |
| N64 2e-b | 7771571 | 24040053 + 0/2 | +42 | −29, −28 |
| ares 88c80235 | 7759016 | 24047137 + 1/2 | +3 | −14, −13 |
| Mupen 07791f65 | 7758959 | 23911873 + 1/2 | +3 | +4, +5 |

Residues are in CPU clocks modulo 96. The two first-relative values
come from the unresolved half of the first tap. The late reply
shares its ELF reply's residue in each of the eight console and
native reset-pair captures. The first Count is already 12,555–12,719
ticks earlier in the two emulators than in the two uninterrupted
console boots. The continuous residues place the console and
emulator closes at different phases even with the reset gap removed.
These observations leave the origin of the earlier difference open.

The archive includes both arms' absolute Count stamps, half clocks,
reset-arm raw projections, late anchors, original console receipts,
and a byte-matched replay of the twelve archived native packets
from the prior investigation. The ordinary loader rebuilt byte
for byte against the pre-change loader. The addressed request
SHA-256 is `acbbb4c6ea9d6da305c18f8ec36874695cfb4678ebd4f84979ebc0a2f6917542`.
The evidence is in `Accu64Validation/runs/si-boot-unbroken-count-scoped/`.

## Cold DPC START without END

Four cold direct SummerCart64 NTSC boots with libdragon
`e356bf3f56f7` measured the first DPC offer before any END:
two canonical runs, one alias and one matched NOP. The
canonical ROM SHA-256 is
`53198d9e0093f2d6c72190d6806b041383a1db2fe4ae79193bcdac3c3fb1f7ad`.
The archive preserves each exact image and capture.

| Boot and instruction | Entry STATUS | At BREAK | After the wait |
| --- | ---: | ---: | ---: |
| Direct SC64 canonical START (two boots) | `0A8` | `4A8` | `4A8` |
| Direct SC64 alias START | `0A8` | `4A8` | `4A8` |
| Direct SC64 NOP | `0A8` | `0A8` | `0A8` |
| Mupen64Plus canonical and alias | `008` | `408` | `408` |
| ares canonical and alias | `080` | `480` | `480` |

On hardware, the two instructions latched START `C80000`
and left END `F3FFF8`, CURRENT `000000`, and raw MI clear.
START at entry varied between `DF8DA8` and `DF8DB8`.
The NOP preserved its entry tuple. All arms reached
HALT/BROKE at SP PC `00C` with MI.SP clear. The raw
Count apertures and CLOCK samples remain in the packet.

Both pinned emulators passed the relative latch, cursor,
and IRQ checks, including their own unchanged NOP controls.
Their inherited status accounts for the observed difference
after START. The exact physical status check is scoped to
the measured direct SC64 libdragon ELF launch. The earlier
warm FullSync and NOP controls remain separate.

[Fixture and decoder](../boot.md#cold-dpc-start-without-end)

## Untouched Expansion Pak windows

Version 4 of the pre-clear probe used ROM
`766b11b0aa49d68a7fc53f373c14187b6c4e252bbf4108cf887bda801136db5e`
and libdragon `e356bf3f56f7`. Four independent boots used an NTSC N64
with an Expansion Pak, four neutral controller ports, and SummerCart64
over USB. All four reported PIF reset type zero and RI_SELECT `00` at
Stage 1 entry and `14` at capture. The uncached reads follow the SDK
calibration and precede its first bulk memory clear. They sample the
same two windows on each boot without writing to either window.

| Launch | Relay off (s) | Nonzero bytes at `5345A0` / `5355A0` | Same-offset differing bits out of 32,768 |
| --- | ---: | ---: | ---: |
| Direct A | 5.030 | 2,148 / 2,123 | 32,369 |
| Direct B | 5.030 | 0 / 0 | 0 |
| Direct, long off | 30.030 | 238 / 219 | 572 |
| Bootloader → ROM | 5.030 | 0 / 0 | 0 |

Direct A and B differed by 16,376 and 16,351 bits between the
corresponding windows, respectively. Direct A and the long-off boot
differed by 16,088 and 16,067 bits. The exact ROM on selected Mupen64Plus
`8c7e8fc7` and ares `214dd02e` returned zero throughout both windows.
All six packets passed the loaded-image, initialized-data and
post-clear controls. The pre-clear data remain observations.

The separate US retail-IPL3 first-entry diagnostic
`bfe8b76f9e85a793748f2ab81781dc74fb4ccbc5fa60fbebcba10fafe854cb30`
read these windows before game BSS or gameplay on two direct SC64
boots. Each window differed by one bit between those two boots.
The adjacent windows differed by 32,569 and 32,567 bits at matching
offsets. The selected engines returned zeros on that same diagnostic.
Earlier EverDrive X7 captures through its menu and a clean chainloader
also had zeros in both windows, on a different first-entry ROM. The
three boot profiles are retained separately. These observations leave
the raw power-on contents and the effects of a retail mask-ROM cart open.

[Fixture and decoder](../boot.md#rdram-before-the-stage-1-clear)

## Cold RDRAM before the Stage 1 clear

Five cold boots on an NTSC N64 with an Expansion Pak used
SummerCart64 and libdragon `e356bf3f56f7`. The standalone ROM
SHA-256 was
`7758d52282ba9bc3041d34f57e4ae6b115545e92e344ee4cdbab9c56e5b2c27f`.
All five entered Stage 1 with RI_SELECT `00` and sampled at `14`,
after the SDK's mapping and calibration and before its bulk clear.
The loaded DMEM and ELF witnesses, disjoint initialized-word
readback and subsequent zero checks passed in every run.
[Fixture and decoder](../boot.md#rdram-before-the-stage-1-clear)

The table lists two observed words and the nonzero halfword count
out of 2,048 in each page. Off intervals are measured from the
controller fixture's console-off command to its power-on command.

| SummerCart64 launch | Off (s) | Word at `36AD74` | Word at `36CD34` | `181000` | `367000` | `36A000` | `36C000` |
| --- | ---: | --- | --- | ---: | ---: | ---: | ---: |
| Direct A | 5.023 | `00000000` | `00000000` | 0 | 0 | 0 | 0 |
| Direct B | 5.025 | `00000000` | `00000000` | 0 | 0 | 0 | 0 |
| Direct, long A | 30.010 | `00200000` | `00040080` | 1,040 | 514 | 957 | 1,266 |
| Direct, long B | 30.010 | `00210000` | `00040080` | 672 | 654 | 1,184 | 1,182 |
| Bootloader → ROM | 5.025 | `00000000` | `00000000` | 0 | 0 | 0 | 0 |

Both long-off runs had nonzero data on all four pages. The page
hashes differed between the two runs. Each cold packet includes
the actual bytes, Count brackets and halfword counts. On the
console each sequential ROM-resident page copy took
1,016,215–1,027,231 Count. Stage 1 restarts Count between
its entry snapshot and the page copies.

Selected ares v21 `214dd02e` and Mupen64Plus v29 `171dd570`
ran the exact standalone cartridge and passed the transport
controls. All four pages were zero on both. The uninitialized
words remain observational because they vary across physical
boots and launch conditions.

The separate early SM64 witness ROM `e570c720…` executes
after retail IPL3 and before game setup. Two earlier direct
SC64 boots observed `00FD0089` and `00FD009F` at `36AD74`.
Two later direct boots of the same ROM sampled `36CD34`.

| Retail-IPL3 entry receipt | Off (s) | Word at `36CD34` | Packet SHA-256 |
| --- | ---: | --- | --- |
| Row 27 A | 5.030 | `007F00CD` | `d9364fa703f56bfd412f12100bfb5b646edb753249553e67554fa13d512f19a2` |
| Row 27 B | 5.023 | `007F00CD` | `85a787600b1b39619ff93d89b00c4eb651a56e4626c2478d9bcb4785aabab0a6` |

The two pinned native runs of the retail-IPL3 ROM reported
an entirely zero page at `36C000`. The Stage 1 and retail-IPL3
observations describe different handoffs. The pre-IPL3 origin
of the bytes and physical retail-cartridge behavior remain open.

Two live PC `468` failures contained `007F00CD` at the DMA
donor. A detached replay produced BREAK with that donor word
and retained paired zero controls. The live instruction fetch
still needs its own observation. All boot words remain
observational.

| Raw packet | SHA-256 |
| --- | --- |
| Direct A | `8fa19f0fd220df1e35687d04c173a88764b4868cfff6600cbdf2b3580ddcaaff` |
| Direct B | `84c98b18b5688becedda9cb1f03e50d33e818e9e50c09cc81778c965fae1ef2d` |
| Direct, long A | `0e94df89bb7ad41922d11167a9056a16aab060d0a1ff69320e90e86cfbb9b8db` |
| Direct, long B | `fcdc2a3d65f6c678620ad465b260cacffedc2ff679398b40fe91abe8be8ef2da` |
| Bootloader → ROM | `24060b929f9d96ea4b34971cb0a250d523d9a169235376e44e73d9bcf3a02be5` |
| ares v21 | `52fc64bb30ca3b5eb1d039e9cfe940ffc5020b02c57bf92563772e1cdb623623` |
| Mupen64Plus v29 | `f445f024620b5e99e3da297128fbe95e2be049f0bb8049b7bfe56aa8ec7f77e9` |

The archive indexed by the standalone ROM hash retains the raw
wire captures, measured off intervals, exact native component
receipts and separate retail-IPL3 witness receipts.


### Compact pre-clear donor words

The version 2 Stage 1 ROM
`06fe4acda9cdff660e08c22fa83f7c76f0dee1d7442b8a7c8ac8714d897ee13f`
adds three uncached word reads before its existing page copies.
The same NTSC N64, Expansion Pak, SummerCart64 and pinned
libdragon SDK qualified the three independent cold boots below.
All entered Stage 1 with RI_SELECT `00` and sampled at `14`,
after SDK mapping and calibration and before the bulk clear.
The Count bracket covers all three compact reads. The four
page checks, image and initialized controls passed, and every
donor read returned zero after the clear.

| SummerCart64 launch | Off (s) | `3675F4` | `3695EC` | `36B5E4` | Page word `36CD34` | Donor Count span |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct | 5.030 | `7FBFE791` | `00000000` | `FF73FFAB` | `00070081` | 1,291 |
| Direct, long | 30.020 | `40004281` | `00000000` | `00000000` | `00040080` | 1,291 |
| Bootloader → ROM | 5.030 | `00000000` | `00000000` | `00000000` | `00000000` | 1,290 |

The later page copy agreed with the compact `3675F4` read in
all three boots. In the original version 1 packets, `3675F4`
was zero in the short-off direct and bootloader launches and
`00000081` and `40000081` in the two long-off direct launches.
The other donor addresses were outside those page windows.
Selected Mupen64Plus core `5156cb4d` and ares executable
`c2f77240` both passed the new ROM's controls and returned
zero at all three addresses. Pre-clear values stay observational.

Two additional SC64 receipts for the separate retail-IPL3 entry
ROM `e570c720…`, with measured 5.030 s off each, sampled the
three donors directly after IPL3 and before game setup. All
three were zero on both boots. In the same packets `36CD34`
was `00000000` and `00000080`. The corresponding native
retail-IPL3 entry receipts also read zero at all three donors.
The four earlier compact entry receipts above omitted these
word samples.

The separate terminal f7 game receipt uses ROM `b3f5c4b2…`
and a 5.029 s direct launch. It preserves the stock CPU vectors
and SP PC `D10`. The successive DRAM and RD_LEN reads place
the active row 27 cursor at byte offsets `840` and `940`
under the independently trapped descriptor. The `D0C` word
lies at `91C`, with its parcel ending at `920`. The later IMEM
read occurred after transfer retirement. The exact terminal packet
confirmed `014D014D` at the earlier row 24, 25 and 26 donor
addresses. The actual fetched opcode and the earlier contents
of those words on that same boot remain open.

| Stage 1 capture | Packet SHA-256 |
| --- | --- |
| Direct | `f913254b925761e817e1ee54628dbf33faa8a61dc34e9ecb8a2a9045aa623913` |
| Direct, long | `99df8c658ceac785f9e1fce9c11204fa6cecad191aba9ab1171b95ef8ac6a167` |
| Bootloader → ROM | `efe2815a8282d9a64f8d0833c1ff0cc2ffcf326829ce13d6a0cb59896bc9ba54` |
| Selected Mupen64Plus | `44fab5c0330374c153837faa294f072c68603657c6dfdd970f9f09fec406bae7` |
| Selected ares | `a2cd71c3bed656538412def2b7ae0b486120e54420c0b7be53abde797b931c88` |

The new ROM-indexed archive retains the Stage 1 wire packets,
the compact retail-IPL3 receipts, and the three terminal words
with source packet and receipt hashes. The terminal memory
dump remains in its original research archive.

### Pre-clear pages at `362E40` and `376D74`

Version 3 of the standalone probe used ROM SHA-256
`9b13a9f5573ca21beafa369caef4efc0154df9d9e845a35220f0aaa1768bbd5c`.
Five independent cold boots used the NTSC N64 with Expansion Pak,
four neutral controller ports, SummerCart64 and libdragon
`e356bf3f56f7`. The relay-off intervals in the table are measured
between the fixture's off and on commands. RI_SELECT was `00` at
Stage 1 entry and `14` at all physical captures. The measurements
follow SDK mapping and calibration and precede its bulk clear.

The new pages are sampled after the original four page copies.
Each new sample retains the requested word and the number of
nonzero halfwords across its 4 KiB page, out of 2,048. Each raw
packet records the actual Count brackets. The loaded DMEM/ELF,
initialized words and post-clear checks all passed.

| SummerCart64 launch | Off (s) | `362E40` | Nonzero in `362000` | `376D74` | Nonzero in `376000` |
| --- | ---: | --- | ---: | --- | ---: |
| Direct A | 5.030 | `0000090D` | 450 | `00FD008D` | 1,569 |
| Direct B | 5.030 | `00000000` | 0 | `00000000` | 0 |
| Direct, long A | 30.020 | `00600008` | 1,473 | `00A90089` | 1,536 |
| Direct, long B | 30.020 | `00400000` | 1,323 | `00210000` | 1,282 |
| Bootloader → ROM | 5.030 | `00000000` | 0 | `00000000` | 0 |

The measured physical ranges across these five boots are
0–1,473 nonzero halfwords for `362000` and 0–1,569 for
`376000`. Both selected native runs of the standalone ROM show
zero at both words and entirely zero pages.
The short direct pair shows boot-to-boot variation at the same
reported off interval. The pre-clear values and counts are
observations for this setup. The score covers the capture and
clear controls.

The separate post-retail-IPL3, pre-BSS entry ROM `e570c720…`
on a direct SC64 boot measured 5.029 s off. It read
`007F00EF` at `362E40` and `00FD008D` at `376D74`, with
1,539 and 1,579 nonzero halfwords in their respective pages.
Pinned Mupen `4c5b7f3f` and ares `214dd02e` read zero throughout
both pages of that same entry probe.

Two separate terminal SC64 game captures at SP PC `4D0`
contain `00000B0D` at `362E40` and `00FD008D` at `376D74`.
The compact evidence records the terminal page counts, boot
durations and source hashes. The opcode actually fetched by the RSP,
the words before IPL3, and a cart-independent power-on pattern
remain open.

| Stage 1 capture | Packet SHA-256 |
| --- | --- |
| Direct A | `3e8d1440b735dac91d885fdb49c6b27db37fecab6b6195de5d45a69e9ae84dc7` |
| Direct B | `a5f4e6d96ac8f4e2edb3ef532e0f528358cba44c74fe511039ab3c2fd826e3c6` |
| Direct, long A | `8e87c13964f32373a42a88119c13dd62803fede482b42aec62c4899163ffa2e6` |
| Direct, long B | `c96fba896d4e82df7e32ac288cd7d55874a7a03f82c65da1e571c6676976ef8f` |
| Bootloader → ROM | `7e0a9e90f2bea41e94597dc70232de0b9aba4cf2533c4157417936389643568a` |
| Selected Mupen64Plus | `5f8fd4fd95f2e1b92a0190f25583ba6ae8de6d510a83d911a3ce3ecb32fdf02e` |
| Selected ares | `b231df154cf56069a845385eb996d101dd1e74720f8a24a5a939bb5b48c3aff9` |

The ROM-indexed archive retains the raw Stage 1 packets, exact
boot and emulator receipts, and the compact retail-IPL3 and
terminal game witnesses. The full terminal memory packets
remain in their original SM64 archives.

## VI startup before Stage 1 and at ELF entry

The optional Stage 1 diagnostic build uses libdragon
`e356bf3f56f7` and the original signed development trampoline.
Two independent cold NTSC N64 boots used SummerCart64 direct boot.
A third cold boot used the SummerCart64 bootloader with the same ROM.
The qualified ROM SHA-256 is
`2e103193d813735c35b459014ca2dc16dc8e3bf929c112975bb6a61bca661e80`.
The diagnostic used the FAST startup batch with 859 rows.
[Fixture and decoder](../boot.md#observe-the-beginning-of-ipl3)

Each cell gives pre-Stage-1 / ELF-entry values from one boot.
The pre-Stage-1 values are from the development payload after
the trampoline loaded it. The ELF values are from the ordinary
Accu64 reader before runtime startup.

| Launch | H_SYNC | BURST | CONTROL | CURRENT | BadVAddr |
| --- | --- | --- | --- | --- | --- |
| SummerCart64 direct A | `000007FF` / `000007FF` | `00000001` / `00000001` | `00000000` / `00000000` | `00000000` / `00000000` | `FFFFFFFF` / `FFFFFFFF` |
| SummerCart64 direct B | `000007FF` / `000007FF` | `00000001` / `00000001` | `00000000` / `00000000` | `00000000` / `00000000` | `FFFFFFFF` / `FFFFFFFF` |
| SummerCart64 bootloader | `000007FF` / `000007FF` | `00000001` / `00000001` | `00000000` / `00000000` | `00000000` / `00000000` | `FFFFFFFF` / `FFFFFFFF` |
| Selected Mupen64Plus v29 | `00000000` / `00000000` | `00000000` / `00000000` | `00000000` / `00000000` | `00000000` / `00000000` | `FFFFFFFF` / `FFFFFFFF` |
| Selected ares v21 | `00000000` / `00000000` | `00000000` / `00000000` | `00000000` / `00000000` | `00000000` / `00000000` | `00000000` / `00000000` |

Both direct boots and the separate bootloader control already
had H_SYNC `7FF` and BURST `1` before Stage 1 setup. All three
retained them through ELF entry. ELF V_SYNC and LEAP were zero,
and ID 184 passed. The earliest sample follows the preceding
boot code and development trampoline.

| Launch | Pre-Stage-1 Count bracket (span) | ELF-entry Count bracket (span) |
| --- | --- | --- |
| SummerCart64 direct A | `0076962A–00769932` (776) | `009A0712–009A0C06` (1,268) |
| SummerCart64 direct B | `00769609–00769911` (776) | `0099A622–0099AAED` (1,227) |
| SummerCart64 bootloader | `00091E55–0009215D` (776) | `0099EA58–0099EF23` (1,227) |
| Selected Mupen64Plus v29 | `00038ED7–00038EED` (22) | `00534C02–00534E1D` (539) |
| Selected ares v21 | `004EBDAA–004EBFD5` (555) | `0082311F–00823506` (999) |

The Count brackets have independent origins. Stage 1 restarts
Count before the ELF reader. The archive retains the raw
startup flags, CPU and device words, separate launch receipts,
and exact component identities. The native comparisons use
the same optional ROM under cold NTSC PIF boot.

| Capture | Transcript or native Stage 1 packet SHA-256 |
| --- | --- |
| SummerCart64 direct A | `94de972b169a5222fcf9b3da6dd91264968a093ba20b67db7415719809e32404` |
| SummerCart64 direct B | `ece7d50e4fcc2e3032a1b44e9b8b65ea9f319ddb83d40c10298a72489a28bad3` |
| SummerCart64 bootloader | `efa8bec33e7c8628f03aa224ffe36fa3bd3dd56b5b2d6eb5df41ba8031ad7969` |
| Selected Mupen64Plus v29 | `df6a8df33792d8ed8c616512011ccf91fd992d9126000103340953f671a6b585` |
| Selected ares v21 | `e3e1e3656bbb7eb7f39af54a1a876801911c278781c97707042f2ce4fc508fb5` |

Native ELF-entry packets are archived separately from the retained
Stage 1 packet. The archive is indexed by the diagnostic ROM hash.

## SummerCart64 direct-boot reference

An NTSC N64 with an Expansion Pak and four neutral controllers ran
commit `122bbef` with libdragon `e356bf3f56f7`. SummerCart64 loaded
the ROM over USB in direct mode after 5.030 seconds powered off.
The qualified ROM SHA-256 is
`2b8d6ba1e38faa0ceba85b96807410dd071ee5c7f0edefea9b7f6116315174c5`.

| Result | Cold | Warm ALL |
| --- | ---: | ---: |
| Exact match | 348 | 330 |
| Exact difference | 0 | 3 |
| Timing in range | 145 | 144 |
| Timing outside range | 0 | 0 |
| Observations | 282 | 282 |
| Expected faults | 1 | 1 |
| Documented skips | 64 | 64 |
| Unexpected skips | 0 | 16 |

The 19 warm failures occur during memory-fixture setup. IDs 390,
391 and 1035 returned their setup failure codes. IDs 387, 389,
393–399, 858, 1036, 1044, 1045, 1106, 1108 and 1112 skipped.

The cold ELF snapshot recorded VI_V_SYNC and VI_LEAP as zero and
VI_H_SYNC as `0x7ff`. All entry assertions matched, including
on the warm run. The cache reuse, serial SP DMA, and refresh-row
fixtures establish the VI clock settings they require.
[Boot checks](../boot.md#read-the-boot-rows)

An initial #1040 cold capture placed the second Count read in the
next instruction-cache line. The early DMA-idle control's read
bracket spanned 68 Count. With the full probe in one cache line,
the corresponding aperture was 15 Count. #1040 and the #1155
ring restart matched in the cold and warm qualification batches.
[DMEM read fixture](../rsp.md#cpu-dmem-read-during-queued-rsp-dma) ·
[Ring restart fixture](../rdp.md#drained-whole-command-ring-restart)

The USB `RUN 24`, `RUN 524` and `ALL` round trips completed.
The cold summary and results, timing detail and warm summary
decoded to their USB reports. All 78 host tests passed.
The USB transcript SHA-256 is
`65dafbb3e4bcdb0f2bfa66751b9df56ac1635f3440a7fffdfa2eddd9a3100ecb`.

## CPU identity, RDRAM MODE skips, and USB report backpressure

The tested source `99f1f7a85ece36985c4ccb199d995e90c3d91dff` was rebased
onto `e159214bfb6eefb3c96b534ed08b0e6e7c54ac5f`. The ROM SHA-256 is
`83fb017a4240887baa9e8d6db238b1870b1f091d84b9c7b6dbd5a009472b5fbf`.
The original NTSC console used an Expansion Pak, four neutral controllers,
SummerCart64 firmware 2.20.2 in direct mode, and an isolated 4 Kbit EEPROM
seed. The build used libdragon `e356bf3f56f7` with no batch exclusions.
All 165 host tests passed.

Cold Default and same-boot warm ALL each reported 1,316 rows with 1,075
passes, 241 expected skips, zero failures, and zero unexpected skips.
The main control ROM was built and the clean-candidate rule allowed the
control boot to be omitted. #171 and the USB identity reported PRId
`0x00000B22` in both batches. The decoded warm optical summary carried the
same PRId. Its result pages and the targeted #24 timing screen matched
their USB reports. #1357–1359 passed in both direct-boot batches.

The earlier targeted qualification on the same console exercised the SD
menu handoff and controlled USB reader pauses. The SD menu left
`VI_CONTROL=0x00003342`, and #1357–1359 recorded unexpected skips with
reason `0x20000000`. A warm #1357 rerun preserved the raw packet and the
controller's optical raw-capture identity matched its USB checksum.
With the bounded wait, reports survived receiver pauses of 250 ms and
1 second. A 2.5-second pause left the report incomplete, and a subsequent
`REPORT` recovered it without rebooting. The pre-wait control lost both
shorter paused reports.

The validation drive's `runs/83fb017a4240887baa9e8d6db238b1870b1f091d84b9c7b6dbd5a009472b5fbf`
archive retains the exact candidate and main control ROMs, EEPROM seed,
transcripts, native screenshots, and verification output. The targeted
menu and pause controls are in `runs/2026-12-15-sc64-report-fix-8dd51ed`.

## BTL1 cold TLB state and TPC1 controlled probe

Both direct SummerCart64 cold boots with NTSC and the Expansion Pak
report Index `0x80000000` for VPN2 zero with both the inherited
ASID `0xff` and ASID `0x00`. Both surveys find zero matches for
either ASID. On this console, the initial EntryHi was
`0xc00000ffffffe0ff`, the initial Index was `0x3f`, and the
initial PageMask was `0x01ffe000`. Both boots read back the
same values after restoring the CP0 staging registers. These raw
initial values are observations.

Each boot has 32 distinct tag tuples and 31 valid halves. Eight
slots differ in at least one field between boots, including four
tag tuples. Both emulator references under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
show 32 VPN2-zero, ASID-zero slots with both halves invalid.
Both return Index `0x00000000` for both probes despite that
multiple-match state. BTL1 reports a mismatch on both references.
The open Stage 1 survey precedes TLB setup by libdragon or the
application. IPL2 and the development trampoline have already
run at this boundary.
[Fixture and boot ordering](../boot.md#cold-tlb-tags-and-the-first-probe-of-va-zero)

The BTL1 ROM SHA-256 is
`1e724702d7ee4f1eb083089375593bfdee38063baae767ef361f865431afd291`.
Its physical packet hashes are
`a1faa72c1f70cfaa6d6ee9616cf799420c8fe40cc8853ec416408a1d287149cf`
and `66b44d81bfa21a7bd8b1c220eb18a414eac40df775958389f252ecd178c7d18a`.
The compact Default path takes 19.054 ms over SummerCart USB.
In the matched retention replay, #1573 replaces the original
temporary packet with its `0xfffcfffc` depth clear. The repaired
ROM re-exports the same bytes from the trace archive before and
after #1573 and #1587.

Both TPC1 cold boots pass all 32 visits. With both paths warmed,
the full probe-to-return interval is 8 Count for a miss and 15
for a matching invalid entry. The stamp before the branch takes
6–7 Count from the opening in every arm. The post-prefill Count
gate places the opening 517–540 Count from the high side of the
RI edge bracket. Bank status agrees at both ends of every visit.
The paired differences below use the same pass with the other
line's residency held fixed.

| Timing contrast (CP0 Count) | Hardware miss | Hardware match | Ares miss | Ares match | Mupen miss | Mupen match |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cold return minus resident return | +21…+22 | +21…+22 | +21…+22 | +21…+22 | +24 | +24 |
| Cold fall-through minus resident fall-through | −1…0 | +21…+22 | −1…0 | +21…+22 | +22 | +22 |

The original console and both references leave the cold
fall-through line absent at the final tag observation on every
taken miss. The selected Ares passes the TPC1 timing checks.
Selected Mupen's RI bank is static, so all 32 visits retain raw
timings without a console phase match. On its bounded fallback,
the cold fall-through adds 22 Count on a taken miss. When both
lines start cold, Mupen takes 54 Count against 29–30 on hardware.
The cache tag and Count identify the charged path and the
retained cache state. An internal discarded fetch remains
unresolved.

The TPC1 ROM SHA-256 is
`15cbbc1e1f74df395418f005c4133c1de237ab6839a4d825159bce1149837544`.
Its physical packet hashes are
`34cc7e2bebf22b37c14c3a619bced29c5218d9dc0370071ff3510eae15ab6135`
and `979cb612398d33b01d84cfc2ec3f9f4b1ba7153a367b3a10f8aa87a12a42907a`.
The compact Default path takes 57.845 ms over SummerCart USB.

The exact request SHA-256 is
`e0de9a9cf8f4fc9e4c1242fd68c2114f7a8d0a74a6a2b943179522fa4b4e2429`.
The raw packets, signed comparisons, ROMs, linked ELF, and
reference-build receipts are in
`Accu64Validation/runs/1e724702d7ee4f1eb083089375593bfdee38063baae767ef361f865431afd291/`.

The unprofiled candidate
`648eea2dcd226522f2c3a4613ee1a0a5bf0cbfe92b6ca7a81e009ee08b78dd8a`
passes cold Default and warm ALL with 1,441 rows and 257 expected
skips per batch. The two new rows are the only verdict changes
relative to the qualified main ROM. The reordered
`1710 1709 173 1701` replay also passes, retaining both original
TLB controls. Host checks ran 181 tests with ten optional skips.

### TPC1 exact opening phases

Two independent direct NTSC SummerCart64 Expansion Pak boots
covered all six opening phases for all eight TLB and residency
arms, in forward and reverse order. Each boot retained 96
samples. A separate idle `DPC_STATUS` phase sweep established
the origin on each boot. All opening stamps landed 544–549
Count after the upper bound of the rising RI bank transition
bracket. The probe-to-branch interval stayed at 13 CPU clocks.

The table gives the full opening-to-return interval in CPU clocks.
Each cold fill adds 44 clocks at request phase 2 modulo three
and 43 at the other two phases. With both lines cold on a hit,
the fall-through stall shifts the return request phase. A miss
skips the fall-through, regardless of its starting residency.

| Probe path | Phase 0 | Phase 1 | Phase 2 | Phase 3 | Phase 4 | Phase 5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Miss, return resident | 16 | 16 | 16 | 16 | 16 | 16 |
| Miss, return cold | 59 | 60 | 59 | 59 | 60 | 59 |
| Hit, both resident | 30 | 30 | 30 | 30 | 30 | 30 |
| Hit, fall-through cold | 73 | 74 | 73 | 73 | 74 | 73 |
| Hit, return cold | 73 | 73 | 74 | 73 | 73 | 74 |
| Hit, both cold | 116 | 117 | 116 | 116 | 117 | 116 |

All 192 samples fit the same phase model. The second cold boot
scored it in the ROM and returned `TIMING_MATCH`. Its measured
guest time through TLB restoration was 32.27 ms. The scout and
exact-scoring mailbox packet hashes are
`0af1b9cf23058e3b45c8100e7be7663fb56ca49656c3104f3e62ae142e5feca4`
and `5289169eca40f7cd1c6e15a6d325351e4ef70850d992f3aceeab72ec65e05c98`.
The raw captures, phase comparisons and ROMs are in
`Accu64Validation/runs/8eed235250ac4430e7e42170df0f0f9b66429dc25b7ce98d9078b9652d87d383/`.
Cold Default and same-boot warm ALL each completed 1,501 rows
with 258 expected skips. #1710 returned `TIMING_MATCH` in both
and the per-ID verdicts and skip reasons matched the passing
parent ROM `52a62b8e4d51b17c1d76ddd481ad4ec5dce53ea05b68f3a5246f5517f2b141b7`.

### CRT1 cold RDRAM current trials

Both direct NTSC SummerCart64 Expansion Pak boots passed #2501 with four
mapped devices and one calibration pass per device. Each slot took 14
manual and 34 automatic trials. The preceding manual score was 76–79
of 80 and the score two settings earlier ranged from 6 to 28. The eight
AUTO exits crossed from 26 to 27 against target 26. The winning seed
changed between boots in slots 0 and 2. Slot 2 in the first boot restored
to a readback of 25.

The pinned ares and Mupen interpreters produced identical CRT1 packets.
They took 14/13/13/13 manual and 34/34/33/34 AUTO trials in device order.
Both passed the in-ROM invariants. A soft reset on the pinned Mupen
retained RI_SELECT at 0x14 and skipped #2501 with no installed trial
records. Exact codes and boot-to-boot differences remain diagnostic.
The physical reset-button command completed without a fresh USB startup
report. The archive retains that attempt alongside the verified native
soft-reset capture.

The compact Default row took 34.395 ms over SummerCart USB. A second
invocation returned the same boot packet. The same boot passed #1355–1359,
including the Count reset/deadline, mapping, memory clear and restoration
controls. The three MODE packets agree with the CRT1 restore commands
on all four devices.

The addressed request SHA-256 is
`0ca473483f2584034b398ad273e587caeb8c9033578c0328e39937d783160abc`.
The exact scope ROM, two hardware packets, boot controls and both native
replays are in
`Accu64Validation/runs/540484f9bd3d0fe279fb5500b314828b5e7c177476ffa4f1de80df70d48856d1/`.

## EIT1 pre-training IMEM throughput

Both [#1355 EIT1 selectors](../boot.md#imem-instruction-service-before-rdram-training)
passed on independent NTSC Expansion Pak SummerCart64 direct cold
boots. Each captured nine visits before RDRAM training, nine late
visits with automatic refresh enabled, and nine late visits with it
paused. The pinned a498 and m502 builds passed both exact ROMs.
Stock compact #1355 and the BCD1 `0x24` holdout passed. The stock
and BCD1 loaders match their pre-change images byte for byte.

The early loader first Counts were 7,771,637 and 7,771,657. All
early traces were acquired with RI_SELECT zero and the SP halted.
RI_REFRESH was `0x6d0d` and `0x6d09`, respectively. H_SYNC was
`0x7ff`, with LEAP zero. The late arms used the same H_SYNC with
matching LEAP `0x07ff07ff`. They retained the DPC origin and actual
opening Count halves. They used fresh rising BANK guard brackets
independently of the measured duration. The projected 192-trip
bodies covered 23 opportunities in the ALU form and 27 in the
local-data and multiply forms. The longest pause including
restoration took 53,788 Count ticks.

The table gives the across-boot envelope of the early 8-to-192-trip
slope minus the late slope, in CPU clocks per 3,072 fetched
instructions. Entry and terminal Count uncertainty is included.
Endpoints are rounded outward to one decimal place.

| IMEM body | Early minus late enabled | Early minus late paused |
| --- | ---: | ---: |
| ALU | `[-10.5, 8.4]` | `[-10.5, 16.7]` |
| Two loads and two stores | `[-10.5, 18.8]` | `[-23.0, 23.0]` |
| Same local operations with MULTU | `[-20.9, 12.6]` | `[-8.4, 8.4]` |

The largest upper bound across the shorter slope comparisons was
84 clocks per 3,072 instructions. The 182-clock sustained-cost
forecast falls outside the measured envelopes for these loops.
This leaves elapsed time elsewhere in the pre-IPL3 path and joint
clock-epoch effects as open possibilities.

The first cached-cartridge caller timed out before the hardware boot
report. The uncached IMEM caller boots and gives valid entry and
terminal Count cuts, with its early halves unresolved. The first
uncached scout found the 128-trip packed cartridge entry read as 192
before entering the body on hardware and a498. The qualified ROM
constructs each requested length in registers and verifies the
early schedule after publishing it. It also retains the raw SP
IO_FULL bit in the state snapshots. Idle DMA, a stationary SP PC
and HALT are separate invariants. The late witness takes SP status
before writing the trace, since CPU IMEM writes can transiently set
IO_FULL.

The addressed request SHA-256 is
`91dc69d30e70a560c3cf0d79de90546d45ad042ce0314dc13f3a2c7dc8212c8b`.
The ROMs, independent receipts, native manifests, exploratory packets
and exact slope intervals are under
`Accu64Validation/runs/boot-early-imem-throughput-scoped/`.

## BST1 pre-AUTO DMEM data turns

Both [#1355 BST1 schedules](../boot.md#dmem-data-turns-before-automatic-refresh)
passed 24/24 visits on independent NTSC Expansion Pak SummerCart64
direct cold boots. The state-only boot passed with zero visits. All
samplers ran at `0xa4000428`, with the first timed slot at
`0xa400043c`. The RDRAM and DMEM +0 operands were `0xa01ff804`
and `0xa40004bc`. Count, RI, MODE and peripheral witnesses accompany
every packet. The hardware AUTO-off RI snapshots were `0x6d1d` and
`0x6d8d`, with `0x6d1d` in the state-only control. The tested code
kept those values through all visits and then issued the ordinary AUTO
enable at `0x7e3634`.

The pinned m583 engine passes the same three cartridges. Its pre-AUTO
RI_REFRESH reads zero. Hardware and m583 both retained the calibrated
MODE commands across the probe. The ranges below show paired signed
Count differences, retaining the per-boot and per-value comparisons
in the archive.

| Groups | Gap | Hardware RDRAM minus DMEM body | m583 RDRAM minus DMEM body |
| ---: | ---: | ---: | ---: |
| 1 | 0 | +10…+11 | +11…+12 |
| 1 | 1 | +12 | +14…+15 |
| 10 | 0 | +105…+108 | +146…+147 |
| 10 | 1 | +120…+122 | +149…+150 |

The ten-group DMEM gap-minus-tight body contrast was −15 on both
console boots at both data values, versus −3…−2 on m583. The
register-only contrast was 0…+1 on the consoles and zero on m583.
The hardware RDRAM drain took 76–78 Count, DMEM took 73–74, and
the register path took 60. The m583 drain intervals overlap those
bands. The accumulated native residual is mainly inside the body.
The pre-AUTO physical phase remains unresolved below Count granularity,
so the ROM grades data, guards and timestamp order.

The first two pilots retained a cold DPC setup rejection. PIPE_BUSY
remained set with an advancing pipe counter and a stale END. In the
qualified packets the DPC queue and DMA bits indicated no valid work,
and START, END, CURRENT, BUFBUSY and TMEM stayed fixed throughout.
On m583 the slower pilot crossed its provisional setup budget before
the last visit. The final loader stages its common code once and
patches only six variant slots before each visit. The complete sweep
took 423,231–425,820 Count on hardware, versus 15,279 for the
state-only control.

The byte-identical stock IPL, compact #1355, SRT1 #2503, SAM1
#1494 parameter 1 and diagnostic EIT1 #1355 parameter `2f` passed
their respective checks. This experiment covered installed scratch,
SP DMEM and register controls. It leaves the absent-slot timing
residual for the existing passive evidence.

The addressed request SHA-256 is
`097d953c3e773cb6332c44e95dd6ccc45f8cb1f93c3d6a45416e67df11c65340`.
The exact ROMs, linked sampler bytes and disassembly, native manifests,
failures and qualified raw packets are under
`Accu64Validation/runs/cold-sp-data-turns-097d953c3e77-scoped/`.

### BST1 slot-factor controls

The four [factorial selectors](../boot.md#factored-store-and-load-slots)
passed 104/104 visits on independent direct NTSC SummerCart64 cold
boots. The hardware used the first installed RDRAM chip or local
DMEM with the same CPU instruction addresses. The original BST1
forward scope passed 24/24 on the new loader, and the state-only
scope passed with zero visits. The unchanged stock #1355 row
passed its compact run in 40.345 ms. Pinned m583 and m584 passed
all four exact factorial cartridges.

The table gives the buffered zero-gap body increase over the
register-only body, in Count per ten groups. The decoder retains
each signed contrast within its own order and reports separate
release-to-opening, body and drain intervals.

| Installed RDRAM operation | Console forward / reverse | m583 forward / reverse | m584 forward / reverse |
| --- | ---: | ---: | ---: |
| First SW | +45 / +45 | +59 / +60 | +59 / +60 |
| LW | +150 / +150 | +157 / +158 | +157 / +158 |
| Trailing SW pair | +90 / +90 | +119 / +120 | +119 / +120 |
| All four operations | +300 / +303 | +343 / +345 | +344 / +344 |

The ten isolated RDRAM stores account for 14–15 Count of native
excess and the twenty trailing stores account for 29–30. The
isolated load excess is 7–8 Count. These are CPU-visible costs
with the following SP instruction fetches in place. The external
store-release edge remains unresolved. Removing the register
opening cost leaves the ten-group adjacent-MFC0 lone-store result
at zero relative to the buffered opening on both console boots.
The full RDRAM group changes by −3…0 Count.

In DMEM, moving one independent slot before LW saves 15 Count in
the ten-group SW/LW pair and 17–18 in the full group on console.
The native DMEM pair changes by 0…+1 Count and the full group
changes by −2…0. The RDRAM pair changes by zero on console.
The ten-group register controls are within one Count across
both pinned builds and hardware. The quiet-device guards held
and MODE commands remained stable within each boot. The hardware RI
samples show AUTO disabled throughout the measurement.

The addressed request SHA-256 is
`afda8f64a3c066494205a5ddab0489f973835b188128375e3ea9b3dcdfbb5f9d`.
The exact ROMs, linked slot bytes, full factorial contrasts and
native manifests are under
`Accu64Validation/runs/cold-sp-data-factor-afda8f64a3c0-scoped/`.

### BST1 store-to-load word alias

[Word-alias setup and selectors](../boot.md#store-to-load-word-alias)

Four independent direct SC64 cold boots on the NTSC 8 MiB console
passed 24 visits each. The two lanes each used forward and reverse
visit order. All visits held the DMEM entry at `0xa4000428`, VI
disabled and RI AUTO clear. The pre-call to opening bracket was
939–940 Count. The fixed dependent read drained in 76–78 Count.
Both timings remain observations because this setup leaves the
pre-AUTO CPU/RCP subphase unresolved.

These are signed ten-group body interactions
`both − SW − LW + sham`. Each cell gives the adjacent and one-slot
gap observations within the same boot.

| Lane and order | Same word | Other word in beat | Other beat in page |
| --- | ---: | ---: | ---: |
| Low forward | +17 / +16 | +13 / +13 | +15 / +15 |
| Low reverse | +15 / +15 | +15 / +13 | +16 / +15 |
| High forward | +13 / +15 | +15 / +15 | +16 / +15 |
| High reverse | +15 / +15 | +17 / +17 | +14 / +15 |

The interaction persists across both beats, so it does not require
either an identical word or a shared beat in this setup. The
same-word minus other-beat interaction is −3…+2 Count within the
matched cohorts. Across the same ROMs, ares a589 and Mupen m588
passed every data check and report −2…+2 Count of interaction.
The captures leave the contribution of CPU issue and RDRAM
read-return phase unresolved.

The original BST1 no-probe and RAM factorial controls and the
CAR1 forward control passed on the combined loader. Stock #1355
matched in 40.516 ms from USB RUN to test END with byte-identical
stock IPL3. The addressed request SHA-256 is
`ab9f4753e316fcd20d5c70bc2eac24bf8e24a3578a6169fc41a5b898035145f6`.
Raw packets, ROMs, manifests and the per-arm opening, body and
drain cuts are under
`Accu64Validation/runs/cold-sp-word-alias-ab9f4753e316-scoped/`.

### CAR1 read-only absent-memory control

[CAR1 setup and packet](../boot.md#read-only-absent-memory-control)

Independent forward and reverse direct SC64 cold boots each passed all
16 guarded visits on the NTSC 8 MiB console. The loader confirmed the
installed and absent selectors before the sweep, restored the installed
alias guards, and read back automatic refresh enabled after the sweep.
The no-probe and 26-visit BST1 factorial controls passed on separate
cold boots. Stock #1355 matched on a direct boot and the stock IPL3
binary was byte-identical to its baseline.

The ten-group body costs on console were 1695 Count for either RDRAM
target and 1680 for DMEM with the register predecessor. With the local
`SW` predecessor, the corresponding costs were 1725 and 1710.
Each pair below gives the forward and reverse observations independently.

| Target run | Absent minus DMEM, register predecessor | Absent minus DMEM, local SW predecessor | Change in contrast after SW |
| --- | ---: | ---: | ---: |
| NTSC console | +15 / +15 | +15 / +15 | 0 / 0 |
| a584 | +25 / +25 | +16 / +14 | −9 / −11 |
| m584 | +25 / +25 | +8 / +7 | −17 / −18 |

The independent post-refresh SAM1 holdout put absent minus DMEM at
+125 Count on the archived console visit, +93 on a584 and +44 on m584
over 64 groups. Its interactions were −56, +1 and +5 respectively.
That scope includes the earlier combined MODE activity. CAR1 isolates
the pre-refresh data read and its local predecessor. The residual
in the original full empty-slot pass remains unresolved. CAR1 scores
the guards, values and bracket order in the ROM and exports the timing
contrasts without an absolute timing grade.

The addressed request SHA-256 is
`a98fbebd525693dd233ae7be7d8814682bb30043b6fc377b6fa8da16126b6a36`.
The exact ROMs, packet decoders, raw captures and native manifests are under
`Accu64Validation/runs/cold-sp-absent-read-a98fbebd5256-scoped/`.

## Attended physical Reset witness

[RIT1 setup and packet](../boot.md#attended-physical-reset-witness)

Two independent direct-SC64 boots on the NTSC console used the same EEPROM
seed and neutral controller tape after 5.030 seconds off. The lease runner
issued one Reset press per boot after the guest's readiness token. Each
boot produced a second startup with the warm flag set and a passing #4057
packet with the matching token. Both retained Cause.IP4 and two valid
Count checkpoints 129 ticks apart. WatchLo was zero. Count values below
are in CP0 ticks.

| Parameter | PRE-NMI witness | Warm ErrorEPC | Last checkpoint to first IPL3 tap | First IPL3 tap to Count reset |
| --- | --- | --- | ---: | ---: |
| `0x01` | Cause.IP4 rose within 8 Count | `0x801a0088` | 7,771,470 | 55,832 |
| `0x02` | SDK callback, interrupted EPC `0x801a00b8` | `0x801a007c` | 7,771,514 | 54,420 |

Both ErrorEPC values point into the installed checkpoint loop. The raw
checkpoint-to-IPL3 gaps agree within 44 Count, and the existing Stage 1
ledger reads zero after its explicit Count reset on both boots. The gap
includes the time between the last checkpoint and NMI, and the first IPL3
tap is already past the development trampoline. Neither the NMI-to-IPL1
interval nor the PIF IMEM-copy time can be isolated from these captures.
The loader binary compared byte for byte with the archived baseline.

An earlier scout returned the timeout observation with its guarded token
still armed and no Cause.IP4 edge. The helper acknowledged the press
request, so the scout alone could not establish a physical Reset.

The separate `0x03` application Watch visit trapped at EPC `0x801a0404`
with Cause `0x5c`, reissued the SP_STATUS load and restored the regular
exception vector and Watch registers. The first handler instruction
read Count 80 ticks after the opening on the final console ROM and
78 ticks on both pinned ares a498 and Mupen m502. Native replay only
exercised the ordinary Watch visit. The VR4300 sets BEV and ERL on
NMI and selects its bootstrap vectors, so the scope arms Watch only
after normal application entry where its handler is installed.
[VR4300 User's Manual §§6.4.6 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=185)

The exact addressed request was
`beb55ff42e6eb21f63d7f4a9c510527df7e22c52340ddc7828c1b10ef3d09735`.
The console and native receipts, selector ROMs and complete packet
hashes are in the scoped `reset-ipl1-timing` archive.

### Warm Count continuity

The RIT1 warm verdict uses unsigned subtraction from the latest
valid retained checkpoint to the first guarded IPL3 tap. It accepts
a positive interval shorter than the existing 18-second fixture
budget. A first stamp that could also follow a jump to zero marks
continuity as indeterminate. The later explicit IPL3 Count write
keeps its own before and after stamps.

| Capture | Checkpoint to first IPL3 tap (Count) | Guard |
| --- | ---: | --- |
| Predecessor #4057/1, original console | 7,771,507 | Within window |
| Qualified #4057/1, original console poll | 7,771,448 | Guest passes |
| Qualified #4057/2, original console SDK | 7,771,475 | Guest passes |
| Predecessor #4057/1, m513 | 7,759,549 | Within window, possible zero alias |
| Predecessor #4057/1, m514 | 3,970,431,006 | New checker rejects the old passing packet |
| Qualified #4057/1, m513 | 7,759,489 | Guest passes, possible zero alias |
| Qualified #4057/1, m514 | 3,970,431,000 | Guest reports Count error `0x40` |

Each physical visit used one Reset after the guest's readiness token on
the direct-SC64 NTSC Expansion Pak configuration. The tested ROM's stock
IPL3 payload matches the predecessor byte for byte. The ROMs, raw
packets and native identities are in
`Accu64Validation/runs/reset-count-continuity-scoped/`.
Both Mupen runs use the same diagnostic Reset pulse and output sink.
Their rebuilt components match the archived execution digests. Both
report zero after the loader's later explicit Count write.

### IPL1 Watch and IPL2 direct call

[Scope definition](../boot.md#attended-physical-reset-witness)

A fresh direct-SC64 cold boot and one physical Reset were used for every
attended visit. The caller parked SP, checked DMA idle, stopped VI and
used the same isolated EEPROM seed and neutral four-port tape. Each
reset packet retains the Count checkpoint and the later initial IPL3
tap, including the explicit zero at the loader's Count reset.

Two independent `0x04` captures, including the first timing-only scout,
recorded a disarmed Watch at `0xbfc00018` with Cause `0x5c`, Status
`0x34000002` and Config `0x7006e463`. The first handler instruction
sampled Count 1,514 and 1,544 ticks after the latest valid checkpoint.
Both resumed normal warm startup with the readiness token preserved.
The interval starts before NMI at the last retained checkpoint, so its
absolute duration depends on the age of that sample.

The `0x05` and `0x06` visits use the same DPC_STATUS instruction at
`0xa40010c0` as their timing origin. Both use the uncached IMEM copy and
the same uncached caller. The return-only control enters at
`0xa4001564`. The multiply enters at `0xa4001550` and publishes
`0x0b00ea4e242d2080` from `0x12345678` and `0x9abcdef0`.
The controls leave the result sentinels intact.

| Boot pair and order | Return-only Count | Multiply Count | Multiply minus return-only |
| --- | ---: | ---: | ---: |
| A, return then multiply | 80 | 165 | +85 |
| B, multiply then return | 79 | 165 | +86 |

The opening ages from Watch were 1,151 Count for both controls and
1,167 and 1,168 for multiply. Both results include the callee's
uncached instruction fetches and any output stores. The signed
differences describe these observed openings. The scope leaves precise
service timing observational because RI phase within the bracket was
unmeasured. This is a direct call measurement outside IPL2's actual
boot invocation, and the IPL1 prefix and IMEM copy remain unresolved.

The first call scouts both saw the same DPC EPC and resumed boot.
Their stricter draft guard expected the later read, so it rejected
both visits before making a call. The scoped archive preserves both
scout verdicts. The final scopes retain the original `0x01` through
`0x03` checks and the unmodified stock loader. All three passed on the
final ROM. The application Watch opened 128 Count before its first
handler stamp on this build, versus 80 in the predecessor receipt.
That unscored interval includes the application Watch arm and call.

The addressed request SHA-256 is
`352211799b9af6abf5c1c1596808b1604616b3bb61926c63bd86203ac92cf2fc`.
See the scoped `reset-ipl1-watch-count` archive for exact selector ROMs,
token-matched packets and full Count and boot records.

### First IPL1 Watch vector residency

Four direct SC64 boots crossed a primed or invalidated first vector
line with the order of two ordinary Watch controls. Each boot used
the same cartridge, a neutral four-port receiver and one attended
Reset. Each new selector recovered through the stock warm loader
with the matching nonce. The original `0x90` and `0x91` controls
also passed.

| First vector line | Inferred restart to first vector Count | Ordinary Watch interval |
| --- | ---: | ---: |
| Invalidated | 2,884 CPU clocks on both boots | 53–54 CPU clocks across all four local controls |
| Primed | 2,841 CPU clocks on both boots | 4–6 CPU clocks across all four local controls |

The four Reset apertures landed in the branch-free wait and had
intact checkpoints and complete triplets at issue and vector entry.
The reverse pair also matched the inferred restart Count half.
The independent guard tag survived to the handler in every Reset.
Priming shortened the Reset interval by 43 clocks in both orders
and shortened the ordinary Watch interval by 48–50 clocks. The
Reset interval includes early IPL1, its redirect and vector entry.
The exact external Reset and PIF grant edges stay outside the
measurement.

The ROM grades the prepared and retained tags, ordinary Watch
contrast and readback, warm recovery, and the clean restart witness.
The individual Reset durations remain observational. Scorer replay
rejects a lost primer or a flattened local contrast, and rejects
a clean interval with a broken Count triplet or stale checkpoint.

[Fixture](../boot.md#first-ipl1-watch-vector-residency) ·
[Qualification, signed intervals and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-vector-residency-fe6aea12c848-scoped/README.md>)

### First IPL1 Watch PIF divider witness

The four direct SC64 divider selectors each resolved both seven-read
trains to a single six-CPU-clock phase. The pre-wait and early Watch
grids agreed in each boot, and the four clean ErrorEPC restart
apertures landed at residue 0 relative to their early grids.

| Selector | Vector | Restart residue | First vector residue | Restart to vector, CPU clocks |
| --- | --- | ---: | ---: | ---: |
| `0xdc` | Invalidated | 0 | 4 | 2,884 |
| `0xdd` | Primed | 0 | 3 | 2,841 |
| `0xde` | Invalidated | 0 | 5 | 2,885 |
| `0xdf` | Primed | 0 | 3 | 2,841 |

Between the invalidated arms the first vector and the measured
interval moved by one clock while the restart stayed on the same
residue. The first PIF RAM read after Watch remains visible in the
service ledger separately from the six paced reads. The observed
grid is the CPU-facing dependent close. Timing relative to the
external Reset pin or the electrical SI edge remains unresolved.

The ROM checks both trains independently, including their realized
opening phases, shared close-phase candidates and SI/MI guards. It
also retains the original vector grade. Moving one close off the
grid or substituting fixed read latency failed scorer replay in
all four visits. Moving an entire train to a different grid across
Reset remains a legal observation.

[Fixture](../boot.md#read-only-pif-divider-witness) ·
[Console qualification, matched original controls and exact ROMs](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-vector-divider-661748a4c438-scoped/README.md>)

### First warm PIF read delay

Reanalysis of the four qualified divider packets places all 56
dependent closes on the inferred straight-line restart phase
modulo 96 CPU clocks. The first early close in all four packets
lands at +24,864 clocks from restart. Matching the restart phase
in the archived ares a84 and Mupen m86 packets still leaves their
first early read service at 1,967–2,021 clocks, compared with
3,006–3,065 on the console. The m86 sweep preserves consecutive
restart phases where m84 repeats phases. Both retain the same
Watch staircase.

The new direct SC64 visits cross invalidated and primed Watch
vectors with three cached delays. All six scopes pass and five
admit the clean restart fit.

| Extra CPU clocks | Issue to close, invalidated / primed | Inferred restart to close, invalidated / primed |
| ---: | ---: | ---: |
| 0 | 2,992 / 2,977 | 24,864 / 24,864 |
| 576 | 2,344 / 2,403 | 24,864 / unresolved |
| 1,152 | 1,975 / 2,020 | 25,056 / 25,056 |

Both late service intervals fall within their settled control
ranges. The crossover supports a recovery deadline followed by
ordinary read service. The internal release stage remains
unresolved.

The final primed six-period visit interrupted the wait loop
control and cannot place its exact restart. Its 22,022–22,023
Watch-to-close bracket agrees with the primed baseline and the
clean primed six-period scout. The guest checks the delayed
opening in every visit and checks the absolute recovery edge
only when the restart is anchored. Scorer replay preserves the
original six-clock test while shifting an early train by six
clocks. The new 96-clock check rejects that shift when the
restart is known. A whole-period substitution with an early
reply exercises the independent recovery check.

[Fixture](../boot.md#first-warm-pif-read-delay) ·
[Scoped receipts, raw clocks and exact ROMs](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-warm-first-read-grid-1150f23bfcb5-scoped/README.md>)

### First warm PIF return by address

On the final early direct SC64 visits, RAM issues at +5,555 CPU
clocks from inferred restart and closes at +24,864. The
ROM-address read takes 358 clocks and MI_VERSION takes 14.
Each is followed by the first RAM read in its visit. Those two
RAM offers occur 366 clocks apart and both close at +24,864.
The early RAM-first case extends the measured recovery floor
more than 16,000 clocks earlier than the zero-delay arm of the
earlier scope.

At the late openings the RAM and ROM-address services take
2,000 and 355 clocks, close to their settled references. The
comparison rules out a recovery hold
shared by the CPU or both PIF address paths before the RAM edge.
It leaves RAM-selective SI admission and PIF-side RAM availability
or firmware work indistinguishable. The ROM-address observation
measures a transaction to that address.

The first provisional late-RAM scope found a settled close one
clock off the other samples. The subsequent quiet opening moved
by 27 Count, while every warm close matched the inferred restart
grid. The scope retains those phase fits as observations and uses
the clean restart to check ordering against the recovery edge.
The preserved packet passes replay under that check. Earlier
whole-period RAM returns and a RAM-style hold on the ROM-address
or MI response still fail the resource check when independently
anchored.

[Fixture](../boot.md#first-warm-pif-return-by-address) ·
[Scoped receipts and exact ROMs](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-warm-first-read-resource-a846303706d9-scoped/README.md>)

### First RAM return relative to Watch

Replaying the console packets from the divider, delay and
resource scopes gave 33 Watch-relative apertures. Twenty-two
have an early first RAM offer. The earliest admissible close
is +21,978 CPU clocks from Watch. The earliest direct RAM
and RAM-after-control visits include cases with an ambiguous
restart position. An issue through +19,674 clocks activates
the lower bound, which excludes closes through +21,882.
All archived console apertures satisfy the new predicate.

| Native receipt | First RAM issue from Watch | First RAM close from Watch | Previous verdict |
| --- | ---: | ---: | --- |
| a97 `e7` after ROM address | 11,394 | 13,437 | Pass |
| m97 `e7` after ROM address | 11,393 | 13,437 | Pass |
| a97 `e8` after MI_VERSION | 11,050 | 13,053 | Pass |
| m97 `e8` after MI_VERSION | 11,049 | 13,053 | Fail |

All four receipts fail the Watch-relative check. The first
three lack a clean restart anchor. The fourth also fails
the existing absolute check. The a98 and m98 receipts close
at +21,981 in these arms and satisfy the new check. The bound
comes from the original-console observations. Replay covers
the joint half alternatives, integer endpoints and Count wrap.
Late first RAM offers and upper Watch-relative durations remain
observational under this check.

The new ROM passed an independent direct SC64 `e7` visit.
The first RAM issue was +11,392 clocks from Watch and its
dependent close was +21,980. The clean restart also placed
that close at +24,864. The archived captures supply the other
selectors and the unanchored cases.

[Fixture](../boot.md#first-ram-return-relative-to-watch) ·
[Scoped qualification and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-ram-watch-639332e29838-scoped/README.md>)

### Reset entry and rearmed early MMIO

The reciprocal direct-SC64 runs of #4057 `0x90`–`0x93` recovered
both live Count registers consistently with the retained
value/complement pairs. All eight scoped visits and both independent
`0x04` controls passed. Each visit used neutral four-port input, the
stock loader and one physical Reset. The measured aperture starts in the installed
register loop after Cause.IP4 and ends at the first Count instruction
of the ordinary Watch vector. It includes reset entry, uncached IPL1
execution and Watch entry.

Seven console visits bound the interval within 1,436–1,447 Count,
with seven to eight Count of uncertainty per visit. The rebuilt m538
exact-ROM replay bounds the same interval at 1,261–1,268 Count,
giving signed physical-minus-native intervals within +168…+186 Count.
The console guards use
the original loop and retain an explicit wider interval at ambiguous
restart sites. The host comparison refines additional observed
register-only sites using the linked instruction slots, allowing for
either retained Count value when the next MFC0 is within its hazard
window. The near-checkpoint forward DPC visit retains the conservative
0–1,447 Count interval.

| Second Watch | Console Count since leave, both orders | m538 Count since leave | Console minus m538 |
| --- | ---: | ---: | ---: |
| SP_STATUS store | 1,287 | 1,113 | +174 |
| SP_DMA_BUSY read | 1,644 | 1,470 | +174 |
| DPC_STATUS read | 439,950 | 440,013 | −63 |

The independent store and DMA_BUSY cuts differ by 357 Count on both
systems. Their +174 difference already exists by the store and is
independent of checkpoint age because the interval starts after the
first Watch. The DPC result includes the intervening IPL1 and IPL2
work. The first return tail and resumed MMIO are part of each
measured interval, so the residual cannot be assigned to individual
fetches. The ROM grades the warm, generation and Watch checks.
[Fixture](../boot.md#reset-entry-and-early-ipl1-mmio) ·
[Exact ROMs, physical packets and signed native comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/reset-entry-count-bracket-7019498935d0-scoped/README.md>)

### Warm SI RD64B after the first Watch

Three independent direct SC64 cold boots ran #4057
`0xeb`–`0xed` with a settled RD64B before each attended Reset.
All visits restored SI_DRAM_ADDR, acknowledged SI, preserved
the destination guards and recovered through stock warm IPL3.
Each had a clean inferred restart.

| Selector | CPU issue from restart | BUSY clear from restart | MI.SI from restart | Next PIF RAM close from restart |
| --- | ---: | ---: | ---: | ---: |
| `0xeb` | 6,480 | 36,166…36,397 | 36,138…36,205 | 47,136 |
| `0xec` | 18,724 | 36,167…36,398 | 36,139…36,206 | 47,136 |
| `0xed` | 30,948 | 44,212…44,287 | 44,236…44,299 | 55,200 |

SI DMA_BUSY was visible in the first sample for both early
offers. The 12,244-clock issue difference moved the IRQ bracket
by one clock, and the following RAM closes matched. The late
warm offer reached MI.SI in 13,288…13,351 clocks. Subtracting
that interval from each early completion gives a shared
effective start of +22,788…22,917 clocks. This includes the
proposed +22,848 clocks. The observations locate a delay in
service after the command is visibly busy. They leave the
first RDRAM beat and the internal release and overlap stages
unresolved. The BUSY-clear and IRQ brackets overlap.

The ROM grades the idle preflight, offer aperture, BUSY and IRQ
witnesses, and SI recovery. C replay rejects a missing BUSY,
an inherited IRQ, a wrong offer aperture, an overwritten
guard and incomplete cleanup.

The service check admits a recovery gate at 22,656–23,040 CPU
clocks from a known restart. The outer bands for the settled
RD64B and following PIF RAM load are 12,864–14,016 and
1,728–2,400 clocks, respectively. Each warm response is also
checked against its same-boot settled reference, with 384
clocks of allowance. The guest accounts for both edges of each
poll bracket and both Count halves when using a Watch-relative
gate.

Replay of the C grade accepts all three original console packets
and all three corrected native packets. It rejects all three
overlong native packets at the effective service-start check,
including `0xed`, where the late offer defines that start. The
same classifications hold when replayed with an ambiguous
restart. Altered packets check missing and excessive hold,
individually plausible but incompatible BUSY and IRQ brackets,
and too-short and too-long following RAM service. The exact
RAM-close phase remains diagnostic.

A fresh direct boot of `0xeb` passed the new ROM verdict. From
restart, BUSY cleared at 36,158–36,233 clocks, MI.SI asserted at
36,180–36,245 clocks, and the following RAM load closed at 47,136.
The original `0xec` and `0xed` captures cover the later offers
because the change uses the same sampler and packet layout.

[Fixture](../boot.md#warm-si-rd64b-after-the-first-watch) ·
[Original scoped qualification and raw packets](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-ram-warm-ec1185ec7308-scoped/README.md>) ·
[Warm service score qualification and replays](</Volumes/TAS-Mini External/Accu64Validation/runs/warm-dma-late-bound-153c81c2deda-scoped/README.md>)

### IPL1 SP_STATUS same-read phase sweep

The eight reciprocal #4057 selectors `0xd0`–`0xd7` use independent
direct SC64 cold boots, neutral four-port input and one physical Reset
per visit. Every sweep recovered through the warm loader with ten
valid Watch hits and its own generation nonce. The original first
Watch, first SP_STATUS store and SP_DMA_BUSY selectors
`0x90`–`0x92` ran from the same cartridge.

Across the eight visits, all 56 hot returns landed on a three-Count
grid relative to the first same-read return on that boot. The cached
closing store kept each stamp in the warmed line while the uncached
backing read showed the sentinel. Its hot returns took 358–361 Count.
At the boundary phase the console returned at both 358 and 361.
The other two phases each admit one Count value in that interval.
The ROM checks both the grid and the cached interval.

The uncached closing store published the stamp to the same backing
word and returned in 363–366 Count on the same grid. The cadence
survives when external publication of the closing stamp is removed.
The interval includes the local store, SYNC, ERET, resumed instruction
supply and Watch entry. A separate aperture retains the downstream
Watch after the stock SP_STATUS load resumes.

| Closing observer | Leave to SP_STATUS store | Leave to SP_DMA_BUSY |
| --- | ---: | ---: |
| Original `0x91` and `0x92` | 1,287 | 1,644 |
| Retrapping handler with uncached closing store | 1,260–1,262 | 1,617–1,619 |
| Retrapping handler with cached closing store | 1,257 | 1,613–1,614 |

Replay of the in-ROM scorer rejects constant-duration and off-grid
alternatives, plus one full period of extra latency throughout a
cached sweep. The archived per-hit records keep the realized leave
phase, the cold and hot Count taps, the original controls and the
signed differences for both downstream endpoints.

[Fixture](../boot.md#same-read-retraps-through-ipl1) ·
[Qualification, ROMs and packets](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-retrap-phase-2985ce0d815b-scoped/README.md>)

### IPL2 no-call progress cuts

[Progress selectors and packet](../boot.md#ipl2-progress-cuts)

The direct-SC64 runs used the same NTSC console, Expansion Pak,
neutral four-port tape and isolated EEPROM seed as the predecessor.
Each arm used a separate cold boot, a single physical Reset after
readiness and a matching warm token. The reset fixture parked SP,
stopped VI and checked DMA idle. The stock IPL3 loader compared
byte for byte with the predecessor. All selector images differed
from the common test ROM only in the late footer.

The progress roles share the same Watch vector and no-call handler
tail. The first stamp precedes disarm. The second stamp records the
handler body before the final store, synchronization, ERET and
reissue. Drop the retained checkpoint from interval comparisons by
differencing Watch-to-first-IPL3 measurements from the two cuts.
This still includes any difference in handler cost and physical phase
between their independent boots.

| Visit in capture order | Checkpoint to Watch | Watch to first IPL3 | Checkpoint to IPL3 |
| --- | ---: | ---: | ---: |
| DMEM head read | 642,709 | 7,129,113 | 7,771,822 |
| DMEM tail read | 7,528,021 | 243,714 | 7,771,735 |
| DMEM interior read | 4,035,648 | 3,736,260 | 7,771,908 |
| DPC_STATUS read, no call | 441,099 | 7,330,784 | 7,771,883 |
| DMEM tail store | 642,148 | 7,129,749 | 7,771,897 |
| No-Watch poll | | | 7,771,472 |
| DMEM tail read, reverse | 7,528,094 | 243,779 | 7,771,873 |
| DMEM head read, reverse | 642,724 | 7,129,166 | 7,771,890 |

The head read trapped at `0xa40011ac`. The tail and interior reads
both trapped at `0xa40011f8`. The store reported Cause `0x8000045c`
and EPC `0xa4001110`. The actual copy store is in the branch delay
slot at `0xa4001114`. All arms passed, with the masked PRE-NMI
bracket at 8 Count and verified adjacent checkpoints 129 Count apart.
The age of the last checkpoint at NMI remains unresolved within that
sampling cadence and the delivery interval.

The measured handler body was 260–262 Count. Whole checkpoint-to-IPL3
durations exceeded the no-Watch control by 263–436 Count, including
observer costs, checkpoint age and phase. The cold first tap ranged
from 7,771,573 to 7,771,676 Count on the unchanged loader.

The two hardware head-to-tail contrasts are 6,885,399 and 6,885,387
Count. The earlier phase502 cold #1355 diagnostic traces give
6,885,465 and 6,885,459 Count using the corresponding DMEM access
ordinals. From the tail read to the first IPL3 tap, the hardware
takes 243,714 and 243,779 Count versus 231,348 and 231,345 Count in
those traces. The difference after the tail is about +12.4k Count.
That comparison uses different ROM and boot cohorts, so it localizes
the discrepancy for follow-up rather than setting a timing grade.

The addressed request SHA-256 is
`e5882643b8304df756158ef74ffd7d21b123b156e7743fb710c9d3e912b469e6`.
The scoped `reset-ipl2-progress` archive retains the ROMs, raw packets,
cold and warm Count ledgers, and phase502 ordinal reconstruction.

### Trampoline copy and post-tail SI

[Stage selectors](../boot.md#ipl2-progress-cuts)

Eight direct-SC64 visits measured the primary series on NTSC with the
same Expansion Pak, seed and neutral four-port receiver. Every visit
used a new cold boot and one physical Reset. The old IPL2 tail and
no-Watch poll passed, and the cartridge endpoints were repeated in
reverse order. The second-copy reads all trapped at `0xa4000000` with
BD clear. The first relocation store trapped at `0xa4000048`. Each
visit resumed the stock warm loader with a matching token.

The comparison uses the same selector ROMs on the native-PIF m513
fixture. All five rebuilt runtime components and the packet driver
matched the published hashes. Below, the adjusted interval removes
only the measured handler body from the Watch-to-first-IPL3 interval.

| Cut | Console raw Count | m513 raw Count | Console adjusted Count | m513 adjusted Count |
| --- | ---: | ---: | ---: | ---: |
| Final IPL2 DMEM read | 243,756 | 231,692 | 243,496 | 231,423 |
| First trampoline relocation store | 185,687 | 185,705 | 185,427 | 185,435 |
| First cartridge read | 184,912–184,915 | 184,923 | 184,651–184,654 | 184,654 |
| Midpoint cartridge read | 92,670 | 92,687 | 92,410 | 92,417 |
| Tail-granule cartridge read | 800 on both boots | 813 | 539 on both boots | 544 |

Across 1,006 copy-word intervals, the reciprocal endpoint differences
are 184,112 and 184,115 Count on console versus 184,110 on m513. That is
about 183.01 Count per five-instruction loop iteration. The larger
difference is before the trampoline. The adjusted last-DMEM-read to
relocation contrast is 58,069 Count on console versus 45,988 on m513.

The follow-up image added the staged SI Watch and matched tail-only
sham. The active visitor trapped at the IPL2 tail, rearmed for a read
of SI_STATUS, then trapped at `0xa400158c` with BD clear. The sham
ran the same tail handler with the Watch disabled on return and kept
one hit. These and the independent relocation and cart-head controls
all passed in separate warm visits.

| Interval or measurement | Console Count | m513 Count | Console minus m513 |
| --- | ---: | ---: | ---: |
| First tail Watch to SI Watch | 39,857 | 39,843 | +14 |
| Tail handler close to SI Watch | 38,751 | 38,718 | +33 |
| SI Watch to first IPL3, raw | 205,248 | 193,071 | +12,177 |
| SI handler close to first IPL3 | 204,874 | 192,694 | +12,180 |
| Relocation handler close to first IPL3 | 185,429 | 185,429 | 0 |
| Cart-head handler close to first IPL3 | 184,650 | 184,648 | +2 |
| Tail-only sham handler close to first IPL3 | 243,624 | 231,555 | +12,069 |

Differencing the two remaining intervals gives 19,445 versus 7,265
Count between the first SI_STATUS Watch and trampoline entry after
removing the measured handler bodies. The extra 12,180 Count lands
within this interval. It includes multiple ordinary SI/PIF operations
and the two independently sampled boundaries, so it cannot identify a
particular busy loop. Removing the measured body does not undo a
change in the polling schedule. The second Watch shifted the raw
tail-to-IPL3 total by +348 Count on console and +234 on m513
relative to the sham. The sham preserves the larger discrepancy
without that second exception.

Both image families retain an identical stock loader. Within each
family only the late footer differs between selectors. The addressed
request SHA-256 is
`3e7bee3b297c3e299059cb8956b3bd34201ccef34aea25498492e99ae0084e2d`.
The `reset-trampoline-progress` scoped archive retains both ROM families,
all twelve physical visits, the matched raw native packets and the
component provenance.

### Final PIF reply window

[Reply selectors and timing convention](../boot.md#pif-reply-timing)

The TAS-Mini NTSC visits used independent direct-SC64 cold boots,
one physical Reset per visit, a neutral four-port receiver and the
predecessor EEPROM seed. All selectors share one ROM up to the late
footer and the stock IPL3 binary is byte-identical to its predecessor.
The native-PIF m513 replays use the exact same selectors and all five
runtime component digests match the published fixture.

The write Watch reported EPC `0xa40015ec` and the following read
Watch reported EPC `0xa4001600`, both with BD clear. Each handler
left the EPC and original boot transaction intact. The warm packet
records each hit and handler exit, Watch disarm, the matched readiness
token and the Count-continuity check. The store-only arm leaves
200,586 Count after handler close in the zero-target case versus
188,631 on m513. The tail-only sham leaves 243,658 versus 231,604.
The tail-to-store contrast after handler bodies is 43,072 versus
42,973 Count, placing the measured excess after the observed store.

| Wait location and target | Console actual wait (Count) | Console Watch to IPL3 (Count) | Console after handler (Count) | m513 after handler (Count) | Console minus m513 (Count) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Before store, 0 | 318 | 202,541 | 200,586 | 188,631 | +11,955 |
| Before store, 16k | 16,135 | 218,324 | 200,553 | 188,611 | +11,942 |
| After store, 0 | 318 on both visits | 198,467–198,479 | 196,795–196,846 | 186,947 | +9,848–+9,899 |
| After store, 4k | 4,154 | 198,463 | 192,995 | 186,909 | +6,086 |
| After store, 9k | 9,138 | 198,475 | 188,023 | 186,961 | +1,062 |
| After store, 16k | 16,142–16,174 | 204,380–204,421 | 186,891–186,932 | 186,889 | +2–+43 |

The post-store waits up through 9k complete within the existing
physical interval. Their raw Watch-to-IPL3 times differ by at most
16 Count. At 16k, the residual agrees with m513 within 43 Count
in both visit orders. Moving the wait before the store keeps about
11,950 Count of excess after handler exit. The reverse visits bound
run-to-run variation at the sampled endpoints. These data leave
individual polling periods unresolved.

The independent relocation control reaches IPL3 185,434 Count after
handler close on the console and 185,429 on m513. The store-to-relocation
contrast after handler bodies is 15,152 versus 3,202 Count, placing the
excess between the store and relocation. The experiment preserves the
stock boot transactions and grades the Watch and warm-boot guards.

All ten physical and nine matched native visits passed. The
`reset-pif-reply-window-077fe92fddc5-scoped` archive retains the exact
ROMs, physical and native packets, selector order and comparison. The
addressed request SHA-256 is
`ed60d0774e893f5c28796109525bccfbe9c03083b7b21840c8460acc645dc50a`.

### Early-read handler and post-read relay

[Fixture and selector definitions](../boot.md#short-read-handler-and-next-write-cut)

The RIT1 visits use independent NTSC direct-SC64 cold starts, one
physical Reset per visit, and the same neutral four-port receiver
and EEPROM seed as the earlier reply series. The ROMs share one
linked image and change the cold selector footer. The loader bytes
from the predecessor agree outside the cartridge header.

The physical timing reference is the closing Count of the first
store Watch at `0xa40015ec`. The tail Watch is at `0xa40011f8`.
Each following entry is the first Count instruction at the exception
vector. Each close precedes the final record stores and ERET. The
short handler is installed at a fixed cached address and its lines
are filled by the first store handler in every matched arm. The
interval includes physical service while the CPU is in the handler.
The tables keep the measured handler bodies separate. The
in-ROM checks score the expected Watch sequence, clean disarm,
chronology and the preserved warm Count witness.

The first scout programmed the write Watch immediately after
trapping the first store. Console and Mupen both caught the
reissue at the same EPC. A second scout used the existing
`0xa400161c` SI_STATUS load to arm the later write but put
the relay record above the preserved low page. Both platforms
observed the next store and the guest rejected the lost relay
record. The qualified image preserves the relay below the
IPL3 clear at `0x2c0`. The relay-only control uses the same
handler and reissues the same stock SI_STATUS load. The packet carries
only timing, processor state and the existing warm-boot guards.

The wide sweep covered both original anchors, the matched dispatch
controls, and ten hot-handler targets. The zero-target body measured
110 Count. At the 960-Count target, both visits closed the read handler
1,829 Count after the first store handler. They reached IPL3 at
+200,537 and +200,586. The two 1,024-Count visits both closed at
+1,925 but reached IPL3 at +199,276 and +200,614. The m519 raw
store-close-to-IPL3 interval was +199,291 at each setting. The higher
1,280- and 1,536-Count targets gave +199,321 and +199,281 on console.
The two 1,024-Count outcomes establish that the measured read-handler
exit age alone does not specify the physical path. The step is
consistent with phase-dependent service and leaves the number of PIF
reads unresolved.

The separate next-store visits retain the precise Watch sequence
`0xa40011f8`, `0xa40015ec`, `0xa400161c`, `0xa400162c`. All
BD bits were clear. Across the forward and reverse relay visits, the
first store's handler close to the stock SI_STATUS load's entry
was 15,003–15,082 Count on the console and 13,723 on m519. With the
next store watched, relay close to next store entry was 165 Count
on the console and 153 on m519. After the next store handler, the
remaining time was 185,767–185,772 versus 185,765 Count. This localizes
the roughly 1,300-Count difference before the post-read SI_STATUS load.
The SI-only visitor retains the relay with no Watch on the later store.

The release image removes the zero-target wait from the matched
store-only arm. Its first store handler and the shortest read
visitor both measure 2,492 Count. Their store-close-to-IPL3 times
are 200,622 and 200,617 Count respectively. The shortest final
handler body is 111 Count. The 960- and 1,024-Count targets close
the read handler at +1,827 and +1,892. They reach IPL3 at +200,533
and +199,239. At the 1,088- and 1,280-Count targets, IPL3 follows at
+199,278 and +199,281 versus m519's +199,291 at all four timings.
The final 1,024-Count visit thus takes the shorter path even at
an earlier measured exit age than the mixed outcomes in the
reciprocal sweep.

The final next-store and relay-only visits reach SI_STATUS at
+15,034 and +15,037 Count respectively. The m519 comparison is
+13,723 for both. The next-store release image leaves 185,767
Count after handler close on the console and 185,765 on m519.
All ten release console and ten matched native visits passed.
The separately archived wide sweep passed all twenty console and
sixteen exact-ROM native visits.

The `reset-pif-early-read-349c1279e64e-scoped` archive contains both
exact ROM families, raw witnesses, and both rejected console
scouts. The addressed request SHA-256 is
`3da0487c46c51dbea9cceb498975a883362622520764afbcde2c0e3d82a138f5`.

### Early reply phase probe

[Phase visitor selectors](../boot.md#early-reply-phase-reference)

Each NTSC direct-SC64 visit used a fresh cold boot, the same neutral
four-port receiver and EEPROM seed, and one physical Reset. The
candidate reply reference is the first-vector Count at the existing
`0xa40015d0` write. It follows an independent Watch on the preceding
read at `0xa40015c8`. The five-hit chain finishes at `0xa40015ec`
and `0xa4001600` after the earlier DMEM-tail Watch. All hits preserve
the original access, EPC and BD-clear state. The unanchored controls
use the same handler with the two earlier Watches omitted. The closing
Count has four instructions between its stamp and ERET. A store and
SYNC occur in that tail, so the instruction count does not supply a
sub-Count issue timestamp.

The 1,024-target console pair with and without the anchor had the
same 2,483-Count store handler and +1,602 read exit from store close.
They reached IPL3 at +198,987 and +200,338 respectively. The
anchoring exceptions can change the reply timing even with those
later CPU intervals matched.

In the first anchored visit and its reverse, the 2,483-Count store
handler closed at +3,800 from the anchor. Read close moved from
+5,402 to +5,405 relative to that anchor, and store-close-to-IPL3
rose from +198,987 to +200,273. The 12-Count pre-store setting
measured 2,495 Count in both directions. It stayed on the longer
path at +200,261 and +200,259. Thus the store-handler duration
alone cannot explain the change in the zero-offset pair.

The independent confirmation used the original zero-offset selector.
It again measured a 2,483-Count store handler, a 1,046-Count read
handler, and anchor-to-store and anchor-to-read closing ages of
+3,800 and +5,402. This time IPL3 followed at +200,272 from store
close, 1,285 Count later than the first visit. The two anchors were
905,451,947 and 902,695,085 in raw Count, with residues 11 and 29
modulo 48. The relative read-close residue was 26 on both boots.
The first-vector marker supplies a repeatable CPU-side reference
for this comparison. The relative phase does not establish a
transferable 48-Count clock reference or a deterministic plateau.

At the 960 and 1,056 read targets with zero programmed store
offset, the read closes were exactly 96 Count apart from the
anchor. Both visits took the longer path. Their measured store
handlers differed by 39 Count even though the store-close age
was +3,839 in both. The unanchored 960 and 1,088 visits held the
store body at 2,483 and gave +200,293 and +200,340, respectively.

The exact rebuilt m529 timing trial measures 1,401 Count from
the early read's closing stamp to the candidate anchor, versus
1,276–1,277 on the console before the later store-delay sweep.
In the two m529 anchor replays at the zero-offset selector, the
store body is 2,484 Count and the read closes at +1,585 after
store close, versus +1,602 in the two matching physical samples.
The native phase settings of 0 and 12 give +200,306 and +200,288.
Both remain in the longer range. These differences in realized
timing leave the emulator's request-recognition phase unresolved.

All 17 console visits and 14 exact-ROM native visits passed the
Watch and warm-reset guards. The retained short and long controls
reached IPL3 at +200,575 and +199,281 from store close. The scoped
archive `reset-pif-poll-phase-140ce12b006a-scoped` retains the
selected ROMs, packet and Count data, and the component identities.
The addressed request SHA-256 is
`8062bf71f455d883d2876bad7f646830aee77a5cf45bf5152a555ab9bc47e4aa`.

## RIT1 independent early direct-word holdoffs

The #4057 sweep uses the original five-hit RIT1 chain with the `0x4c`
command-store and final-read deadlines. One early handler deadline changes
per treatment. Each visit cold-boots direct SC64 with four neutral ports
and consumes one physical Reset. All 17 visits passed the nonce, Watch,
warm Count, and disarm guards. The ten-visit initial matrix is archived
alongside the final ROM's seven closer and reciprocal visits.

With no added early-read holdoff, the early Watch body is 324 Count and
the proxy Watch arrives 1,601 Count after entry in the initial baseline.
The 419-, 467- and 515-Count bodies still give an entry-to-entry interval of
1,601. The 566-Count body moves the next entry to 1,648 on both ROMs.
From bodies of 566, 758 and 1,283 Count, the corresponding
leave-to-entry gaps are 1,082, 1,082 and 1,086. This separates the
fixed early response from the later turnaround floor within the
captured phases.

Moving only the proxy handler changes its body from about 324 to
707–710 Count. Its gap to the command-store Watch stays at 992–993
Count, including the reverse visits around the native transition.
The command-store leave to final-read entry is 556 Count throughout.
The physical packets provide adjacent Watch intervals. The native trace
provides the individual status poll counts.

The m535 build passes the Watch guards at both requested SI phases.
Its short proxy controls use 14 traced status reads and give
1,063–1,064 Count. With proxy bodies of 419–422 Count the trace drops
to 13 reads and the gap to 992–993 Count. That one-iteration shift
persists at the later proxy deadlines. For the early-read sweep,
m535's 755–758 and 1,283–1,286 Count bodies leave gaps of 1,085–1,089,
close to the physical floor. The first IPL3 interval remains an
observation.

The first-vector and closing Count stamps define the reference for
every adjacent transition. The tail-relative and raw Count residues
are retained for phase comparison, with the individual Count halves
and physical SI phase unresolved.

[Exact ROMs, raw packets, native receipts and adjacent intervals](</Volumes/TAS-Mini External/Accu64Validation/runs/reset-word-turnaround-43cb0889c80c-scoped/README.md>)

## RIT1 uninterrupted write pair through relocation

Both orders of #4057 `0x94`–`0x97` passed on independent direct-SC64
boots with one physical Reset each. The two same-build holdouts,
`0x4c` and the relocation-only `0x0f`, also passed. Each receipt
retains the same-boot cold first IPL3 Count and the warm Watch
ledger. All intervals below are CP0 Count.

| Scope | Command body | Proxy leave to relocation, forward / reverse | Relocation leave to IPL3, forward / reverse |
| --- | ---: | ---: | ---: |
| `0x94` uninterrupted | — | 16,440 / 16,440 | 185,396 / 185,394 |
| `0x95` shortest command Watch | 324 / 324 | 16,488 / 16,438 | 185,388 / 185,385 |
| `0x96` longer command Watch | 1,523 / 1,523 | 17,448 / 17,448 | 185,388 / 185,388 |

The longer watch adds 1,199 Count of measured body time. The total
interval grows by 960 forward and 1,010 reverse. After subtracting
the body, the changes are −239 and −189 Count respectively. The
proxy-to-command-entry gaps move by 0 and +2 Count, while
command-leave-to-relocation moves by −239 and −191. Both command
visits use the same Watch redirect and restart instructions. Their
contrast localizes the change after command release, with the
individual poll slots and the exact recovery knee unresolved.

The shortest watched interval less its body is 276 and 326 Count
shorter than the uninterrupted interval. This contrast includes
the cost of introducing the Watch and the resulting change in
the stock program's progress. With the two early PIF Watches
omitted, the tail-only `0x97` control gives 58,085 and 58,154 Count
from tail leave to relocation. The corresponding `0x94` intervals
are 58,150 and 58,146 Count. The retained tail-relative Count
residues identify the observed CPU phases.

[Fixture](../boot.md#uninterrupted-write-pair-through-relocation) ·
[Exact ROMs, raw packets, and within-order signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/reset-uninterrupted-pair-0a7a1301371a-scoped/README.md>)

## RIT1 consecutive PIF reads before the first stock exchange

The archived `0x4c` and `0x94` controls put the first stock PIF LW
Watch 39,774 and 39,786 Count after tail-handler leave. Those
packets bracket one stock LW and later Watch entries. The
separate [cold #1355 result](</Volumes/TAS-Mini External/Accu64Validation/runs/boot-serial-single-epoch-99164e1b0b55-scoped/README.md>)
resolves a late serial phase. The new scope measures eight
consecutive reads before the stock LW in the warm Reset path.

On direct SC64 the tight train reached 2,688 CPU clocks
(28 serial words) between dependent closes before the exchange.
The same body after boot reached 2,976 clocks (31 words), with
occasional one-word delays. The annulled train gave
10, 10, 10, 19, 10, 10, 10 CPU clocks in both stages.

| Fifth opening from fourth close, CPU clocks | Warm fourth-to-fifth close, CPU clocks | Warm fifth-to-eighth gaps, CPU clocks | Settled fourth-to-fifth close, CPU clocks |
| ---: | ---: | --- | ---: |
| 720 | 2,688 | 2,688 / 2,688 / 2,688 | 2,976 |
| 816 | 2,784 | 2,688 / 2,688 / 2,688 | 2,976 |

The warm fifth read took 1,968 CPU clocks from opening tap to
dependent close at both openings, including in the reciprocal
order. The later offer moved that close one word. The next three
relative gaps returned to 28 words, and the absolute train kept
the one-word shift. In the settled comparison, the same offer shift
was absorbed before the fifth close. These measurements establish a
three-word difference in the minimum CPU-facing return cadence.
The number of background words executed and the identity of the
cold firmware state remain open.

The sampler release was 16,384–16,386 Count from its start stamp.
The second Watch caught the stock LW at its original EPC, verified
disarm and returned through the stock loader on both passes through
the matrix. One initial capture missed PRE-NMI and produced a timeout
packet before any sampler ran. The exact attempt and passing stock
control are retained with the timing evidence.

[Fixture](../boot.md#consecutive-pif-reads-before-the-first-stock-exchange) ·
[Exact ROMs, Reset receipts and Count ledgers](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-standby-read-cadence-e81ec235b713-scoped/README.md>)

## RIT1 long queued PIF read train

Two independent direct-SC64 warm Reset visits of #4057 `0x9c`
measured **255,360 CPU clocks** from the first dependent close to
the last. Each of the 95 gaps was 2,688 clocks, or 28 serial
words. The retained subintervals from reads 1→32, 32→64 and
64→96 were 83,328, 86,016 and 86,016 clocks. All four Count
halves were zero in both warm captures.

| Visit | Warm total, CPU clocks | Settled total, CPU clocks | Settled words above the 282,720-clock floor |
| --- | ---: | ---: | ---: |
| Scout | 255,360 | 283,392 | 7 |
| Qualification | 255,360 | 283,104 | 4 |

The settled visits had 2,976- and 3,072-clock gaps. Every offer
tap followed its preceding close by 12–45 Count across the
active captures. The loop reached the same warmed LW four CPU
clocks after that tap. The whole train checked each Count
triplet and each inter-close gap on the serial grid. Both
annulled `0x9d` visits took 4,927 clocks for the 95 gaps in both
stages and reached the programmed tail release. The stock LW
Watch, disarm, and warm loader checks passed.

The reproduced ordinary-schedule enumeration allows no zero-delay
rotation over 96 reads. All 11,206 eligible starts add at least
two words with the +1 progress rule and at least one with the
−2 predecessor rule. The warm hardware train excludes that
ordinary eligibility table for both progress rules across the
enumerated rotations. The observed pre-exchange cadence alone
leaves the standby instruction path and cold PIF state unresolved.
The ROM grades the per-gap floor, local word grid and measured
CPU reoffer bound independently of the model comparison.

[Fixture](../boot.md#ninety-six-queued-pif-reads) ·
[Exact ROMs, Reset packets, and rotation audit](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-standby-long-train-50c904680df2-scoped/README.md>)

## RIT1 same-boot DPC and DMEM Watches

The warm direct-SC64 sequence first watches the DPC_STATUS LW and
rearms for a DMEM read on the same boot. The head, middle and tail
selectors execute the same DPC handler, including the I-cache fill
before its leave stamp. A fourth selector takes an SP_STATUS Watch
first and then uses the same DPC and tail handlers. There are no
authored calls or changes to a trapped EPC. Both forward and reverse
orders use independent cold boots followed by one physical Reset.

All times are in CP0 Count. Every DMEM handler took 342 Count.

| Selector | First DMEM cut | DPC handler forward / reverse | DPC leave to DMEM vector forward / reverse | DMEM leave to IPL3 forward / reverse |
| --- | --- | ---: | ---: | ---: |
| `0x9e` | Head | 912 / 912 | 201,654 / 201,654 | 7,128,913 / 7,128,914 |
| `0x9f` | Middle | 942 / 912 | 3,594,543 / 3,594,559 | 3,736,046 / 3,736,010 |
| `0xa0` | Tail | 912 / 912 | 7,087,073 / 7,087,087 | 243,496 / 243,483 |
| `0xa1` | Tail after SP prefix | 738 / 738 | 7,087,065 / 7,087,098 | 243,460 / 243,422 |

The SP prefix changed DPC leave to tail vector entry by −8 Count
forward and +11 reverse. The separately measured DPC handler time
also changed with the prefix. The existing `0x93` and `0x94`
holdouts passed on independent physical Resets.

The prefixed SP_STATUS leave to DPC vector intervals were 439,950
and 439,948 Count. In the reverse visit the live Count and its
corroborating checkpoint bound recognition-to-SP-vector to
1,439–1,446 Count. The forward visit retained the wider 0–1,442
Count bracket because its restart was in the sampling transition.
These brackets precede the independently observed SP-to-DPC and
DPC-to-tail spans.

[Fixture](../boot.md#same-boot-dpc-and-dmem-watches) ·
[Exact ROMs, timing ledger and Reset qualification](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-same-boot-watch-split-eeace318fa94-scoped/README.md>)

### RIT1 passive BANK anchors

The four instrumented selectors and the uninstrumented `0xa0`
control passed five independent direct-SC64 warm Resets. Each
instrumented endpoint saw 129 BANK transitions. The observer
labeled one- and two-line gaps and retained the first and last
brackets. Both endpoints retained VI_CONTROL zero, H_SYNC 3093,
LEAP `0x0c150c15`, V_SYNC 525, and RI_REFRESH `0x007e3634`
apart from BANK. VI_CURRENT read zero.

| Selector | Cut | Launch age, Count | Terminal edge after vector, Count | DPC leave to vector, Count | Edge separation, lines | Relative video/Count rate, ppm |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `a2` | Head | 1172–1202 | 2720–2750 | 201,643 | 69 | −158.074…+133.801 |
| `a3` | Head | 1916–1947 | 1963–1994 | 201,646 | 69 | −119.167…+182.463 |
| `a4` | Tail | 1171–1201 | 2143–2175 | 7,087,117 | 2,380 | −10.762…−2.018 |
| `a5` | Tail | 1916–1947 | 1423–1454 | 7,087,093 | 2,380 | −10.903…−2.159 |
| `a0` | Uninstrumented tail | | | 7,087,077 | | |

The decoder finds one feasible line separation per anchor pair
using the local cadence and the closed Count brackets. The tail
samples constrain the rate over roughly seven million Count.
The head samples have a much wider frequency interval and keep
their own line phase. The raw BANK markers locate the external
witness and leave the modeled stall edge observational.

The scope addresses
`23fdf9d9d28092e76e73630267f04b4301f1016ee771667ad4bab01478a53fb6`.
[Fixture](../boot.md#passive-bank-anchors-for-the-same-boot-watches) ·
[Exact Reset ROMs, raw packets and rate replay](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-watch-bank-anchors-23fdf9d9d280-scoped/README.md>)

### RIT1 full tail BANK trains

Selectors `a6` and `a7` each passed one direct-SC64 cold boot followed
by a physical Reset. All four trains retained 129 transitions with both
read brackets. The first terminal edge was at rank 2,380 from the last
launch edge on each boot. VI_CONTROL and VI_CURRENT read zero with
H_SYNC 3093, LEAP `0x0c150c15`, and V_SYNC 525. RI_REFRESH matched at
the two cuts within each boot after masking BANK.

| Selector | DPC leave to vector, Count | Last launch edge, raw age in Count | Full-train launch age, Count | Full-train period, Count | Two-line gaps, launch / terminal |
| --- | ---: | ---: | ---: | ---: | ---: |
| `a6` | 7,087,003 | 1196–1229 | 1196.062–1224.216 | 2979.181963–2979.201217 | 3 / 2 |
| `a7` | 7,087,115 | 1942–1975 | 1942.833–1966.201 | 2979.181308–2979.198555 | 2 / 2 |

Both fits satisfy every closed bracket without expansion. The full trains
reduce the integer video-frequency candidates from 343 to 315 and from
311 to 281, using 46,875,000 Count/s as the reporting convention. The
individual outer brackets span 31–34 Count. The joint fit leaves about
28 and 23 Count of phase uncertainty. The realized launch openings were
25–26 Count later at the lower edge of the bracket than in the archived
`a4/a5` controls. There is no oscillator grade.

The scope addresses
`863ddec83cf4b7c14a6646ca6ee19ab058666797ead7ca71b0b289918170e3b1`.
[Fixture](../boot.md#full-bank-trains-for-the-tail-watches) ·
[Exact cartridges, packets and fit](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-watch-bank-trains-863ddec83cf4-scoped/README.md>)

## RIT1 final warm direct-read phase

#4057 selectors `a8`–`ab` passed two reciprocal sets of independent
direct-SC64 starts and physical Resets. The PIF return grid used the
same Count epoch as the stock Watch stamps. The serial observer came
51,581–54,405 Count after first IPL3 and completed before Count reset.
The MODE-clear cut follows the stock exchange and relocation and precedes
the RDK Stage 3 termination write. Across those eight visits, 45 warm
dependent-read gaps took 2,688 CPU clocks (28 serial words) and 11 took
2,784 (29 words). The same sampler after the warm loader completed
recorded 54 gaps of 2,976 CPU clocks (31 words) and two of 3,072
(32 words), in a separate Count epoch.
The unchanged selectors `94`, `4c` and `98` also passed independent
physical Resets on the same base ROM.

| Selector | Realized pre-LW handler, Count | LW stamp to next store, forward / reverse Count |
| --- | ---: | ---: |
| `a8` | 920 | 13,888 / 13,888 |
| `a9` | 944 | 13,863 / 13,862 |
| `aa` | 968 | 13,837 / 13,790 |

Both base visits closed 69–70 CPU clocks after the measured warm
return grid and gave the same interval to the next store. The two
`aa` phases were 75–76 and 72–73 clocks. The reverse `aa` visit
reached the LW vector 45 Count earlier than the forward visit from
tail leave, and its interval from the LW stamp to the following
store was 47 Count shorter. The following store leave to IPL3
moved 9 Count in the opposite direction. The packet brackets the
short-lived handler exit and the longer stock read/poll interval
independently of the handoff that follows.

The scope addresses
`cfb3c0f219fbf3536c7b67897076faf9abbf7cc65d8fbbed1c0a7d19e1ff4e5d`.
[Fixture](../boot.md#final-warm-direct-read-phase) ·
[Exact cartridges, packets and signed intervals](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-tail-serial-grid-cfb3c0f219fb-scoped/README.md>)

## RIT1 long read train at the warm MODE clear

Two reciprocal pairs of direct SC64 starts and physical Resets passed
#4057 selectors `c6` and `c7`. The warm trains ran at the MODE-clear
Watch EPC `0xa40000f8` in the original Count epoch. The settled repeats
ran after the ordinary loader with a separate Count epoch. The existing
`ab` warm placement control and `9c` pre-exchange long train passed on
the same ROM. Test #4057 is on demand because it requires physical Reset.

| Active visit | Warm duration, CPU clocks | Warm extra words over 95 × 28 | Settled duration, CPU clocks | Settled extra words over 95 × 31 |
| --- | ---: | ---: | ---: | ---: |
| Forward | 257,280 | 20 | 283,104 | 4 |
| Reverse | 257,376 | 21 | 283,488 | 8 |

Every warm gap was 28 or 29 serial words. Every settled gap was 31 or
32. Both complete warm 95-gap sequences match the post-acknowledgement
timer forecast. The eight checkpoints alone admit seven forecast vectors
on the forward visit and four on the reverse. The annulled controls
recorded 6,243 CPU clocks over 95 intervals in both epochs, with identical
checkpoint intervals in both orders. The active reoffer taps were 17–59
Count from the preceding close, followed by four CPU clocks to the LW.

The scorer replay rejected an incorrect MODE-clear EPC, minimum gaps
below the qualified floors, an off-grid suffix, a corrupted interior gap
residue, and an active-size delay in the annulled arm. The observed
vectors exclude fixed 28- and 31-word warm schedules on both boots.
The ROM permits those fixed schedules under its floor and grid checks.
The estimated frequency of timer deferrals stays outside the verdict.

[Fixture](../boot.md#long-read-train-at-the-warm-mode-clear) · [Exact ROMs, packets, scorer replay and model comparison](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-post-ack-timer-train-2c233ea1799e-scoped/README.md>)

## RIT1 last-store reference and launch shifts

Selectors `c8`–`cb` and the unchanged `c6` control passed nine
independent direct SC64 boots and physical Resets in two reciprocal
orders. The active visitors retained the five `a8` Watches, the same
342-Count final SW handler and the `0x801a1518` load PC. Their late
LW handler took 920 Count. The warm start-to-offer ages were 6, 55
and 823 Count for the 0, +48 and +816 Count placements on both orders.
The annulled trains took 6,243 CPU clocks across 95 intervals in both
epochs and retained the same checkpoint intervals.

All six complete warm vectors matched the timer forecast and
contained 21 extra words. Their last-SW-leave origin intervals shared
17 aliases. The alias nearest the earlier hypothesis was 387,918 CPU
clocks. The exact 387,919–387,920 window was absent from the joint
intersection. The reverse +48 visitor and its baseline closed at
the same SW-leave-relative bracket, 486,605–486,606 CPU clocks.
The forward pair had different intervening stock elapsed times.
The actual SW issue remains between the Watch return and the first
IPL3 stamp, so the common intervals refer to the SW leave stamp.

The initial +48 scout passed the warm checks and exposed a settled
off-grid excursion inside the read-31 to read-47 checkpoint interval.
The new settled observers retain the first displacement and enforce
the bounded CPU-close phase already observed in SITR. Replaying
SITR's physical two-clock excursion passed the new settled grade.
The warm exact-grid grade, the earlier `c6` grade and all original
timing floors stay in force. [SITR evidence](si.md#sitr-consecutive-direct-pif-reads)

[Fixture](../boot.md#last-store-reference-and-mode-clear-launch-shifts) · [ROMs, reciprocal packets, scout failure, and origin intersection](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-post-ack-timer-origin-7696cbb330be-scoped/README.md>)

### Delayed carry crossover

Eleven direct SC64 boots and physical Resets pass the ROM verdict.
The two reciprocal orders cover `c8` and `cc`–`cf`; the extra visit
keeps the original `c6` grade. The matched shams both take 6,243 CPU
clocks across 95 warm gaps. The eight active visits retain all 95
gaps at the original `0x801a1518` load PC. The order-matched `cc`
offer moves by exactly 159,840 Count. Its first close moves by
319,679–319,681 CPU clocks in the forward order and 319,583–319,585
in the reverse order, from the respective last-store leave stamps.

The intersection of the nine earlier observations and the new active
visits is empty. Both 146,592-Count `cd` visits retain the same exact
95-gap vector and give a first close at 776,911–776,912 CPU clocks
from the last store leave. This bracket has residues 79–80 modulo
96, while every earlier origin has residue 78. The other six active
visits leave 16,110, 42,606, 440,910 and 467,406 clocks compatible
on their original grid. That subset leaves the displacement unresolved.
The ROM scores the programmed launch, release, Watch, data and gap
guards. The model and absolute origin comparison stay observational.

[Raw visits, signed contrasts and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-timer-carry-crossing-e4beb7d4803b-scoped/README.md>)

## RIT1 head and middle BANK trains

Four independent direct-SC64 cold boots and physical Resets passed the
head, two middle and repeated tail visits. Every cut retained 129
launch and 129 terminal BANK transitions. All four runs recorded
VI_CONTROL and VI_CURRENT zero, H_SYNC 3093, LEAP `0x0c150c15` and
V_SYNC 525. The timing interval runs from the last DPC handler stamp
to the first instruction of the DMEM Watch vector.

| Selector | Cut | Launch age, Count | First terminal rank | Console Count | ares minus console | Mupen minus console |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `ae` | Head | 1194–1227 | 69 | 201,634 | +19 | +23 |
| `ac` | Near middle | 1196–1229 | 1208 | 3,594,517 | −7 | −6 |
| `ad` | Far middle | 1941–1974 | 1208 | 3,594,522 | +1 | −38 |
| `a7` | Far tail | 1941–1973 | 2380 | 7,087,081 | −52 | −133 |

The native rows use the retained phase670 observer builds at
48,681,444 Hz. That setting lies within all four console BANK fits,
which use the edge records with no constraint on the measured duration.
Every native launch-age bracket overlaps its console counterpart.
The far-tail shortfall exceeds the far-middle shortfall by 53 Count
in ares and 95 Count in Mupen at that setting. These are comparisons
across independent cuts. At each capture's own recurrence estimate,
the far-middle and tail residuals are −35 and −100 Count in ares, and
−38 and −36 Count in Mupen. Ares shows an additional shortfall after
the middle at both settings. The Mupen tail increment depends on
which clock probe is used.

The scope addresses
`403db12e53f6365fcd05bfa5970da3564c63b1ab460e83d5b8e2f5221949a8d1`.
[Fixture](../boot.md#full-bank-trains-for-the-head-and-middle-watches) ·
[Exact cartridges, packets and native replays](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-bank-interior-split-403db12e53f6-scoped/README.md>)

## RIT1 early warm store dwell and first status poll

Independent direct-SC64 Reset visits in both orders reproduced the
three main cuts below. The late `0xa4001600` visitor keeps the same
worker, addresses and 896-Count deadline as `0xa8`. Its measured
body is 918–920 Count. The early store's closing stamp precedes the
same four instructions and ERET in each arm.

| Nominal early-store hold | Realized store body | Closing stamp to first SI_STATUS Watch | Closing stamp to late LW Watch | Store entry to late LW Watch |
| --- | ---: | ---: | ---: | ---: |
| Base | 342 | 91 | 1,575 | 1,917 |
| +24 | 365 | 91 | 1,504 | 1,869 |
| +48 | 389 | 91 | 1,574 | 1,963 |

The status column comes from separate otherwise matched visitors
that take only the first natural SI_STATUS Watch at `0xa40015dc`
after the early store. All timings are CP0 Count. The 71-Count
advance in the interval follows the first poll opening. The status
loop has no architectural iteration counter. These cuts leave a
change in physical poll count and a later service edge unresolved.

The six-Count programmed grid brackets the return to the long
interval between a 371-Count store body and a 377-Count body. The
first gives a 1,504-Count gap at warm-grid residue 33–34 CPU clocks.
The second gives 1,574 at residue 46–47. The low-deadline visitors
all realize a 362-Count body and give 1,504, so they bracket the
initial step against the 342-Count base without separating the
nominal +6, +12 and +18 releases. The warm-grid phases are measured
relative to the retained return train in the original Count epoch.
Reverse `b2` reproduces the short interval. One warm close lands three
CPU clocks apart from the other seven residues, leaving that visit's
warm phase unresolved. Its valid Count intervals are preserved.

The two reference `a8` emulators have 13 traced natural status
reads and take 1,503 and 1,502 Count from the store stamp to the
late LW Watch. The new baseline's overlapping warm-phase brackets
still give 1,575. The separate controls retain the original warm
and settled Count trains, nonce, disarm and first IPL3 evidence,
and the cold-boot ledger is kept apart from the warm packet.
The test remains an attended physical Reset case. An optional scout
that omitted the early LW Watch tripped the EPC guard at `0xa400159c`,
an earlier store on the same Watch granule as `0xa40015d0`. Its packet
is archived and the selector was dropped. The `0xab` control keeps
the intermediate accesses untrapped.

[Fixture and run options](../boot.md#early-warm-store-dwell-and-first-natural-status-poll) ·
[Exact inputs, packets, and signed timing comparison](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-natural-store-release-593e50b9d799-scoped/README.md>)

## RIT1 warm BANK phase transfer and DPC reissue

Six independent direct-SC64 boots with one physical Reset each passed
#4057 selectors `c0`–`c5`. The precise read Watch fired at the same
DPC load, `0xa40010c0`, on both entries. The ROM verifies the Watch
state, BANK trains and recovery to normal warm IPL3. Each capture uses
a different deadline in the original warm handler. The two 129-edge
trains are the physical phase reference for the closing stamp and the
second vector. The independent #1457 short halted-IMEM and #4058
post-boot Watch-return controls also pass their original checks.

| Selector | Close stamp to second vector, Count | Closing instruction minus cutoff, Count | Second vector minus cutoff, Count |
| --- | ---: | ---: | ---: |
| `c0` | 47 | −65.917…−65.398 | −18.917…−18.398 |
| `c1` | 47 | −58.991…−58.472 | −11.991…−11.472 |
| `c2` | 48 | −52.694…−52.176 | −4.694…−4.176 |
| `c3` | 48 | −48.074…−47.564 | −0.075…+0.436 |
| `c4` | 85 | −3.704…−3.203 | +81.296…+81.797 |
| `c5` | 88 | +4.027…+4.538 | +92.027…+92.538 |

The signed intervals use the independently measured ROS1 read-response
shape and include the unobserved Count half at each stamp. The fitted
cutoff is the BANK transition nearest the closing stamp in these short
visits. The original four head and middle captures and two older tail
captures reuse their archived read pairs. The shaped cutoff uncertainty
in those six captures is 0.011–0.188 Count relative to the whole Count
stamp. One slope trained on the two inner edges predicts every
held-out rank and adjacent interval. Comparing the launch and terminal
slopes separately still admits zero change in all six captures.

The precise Watch places the restarted instruction fetch before the
second vector. With the fitted cutoff, `c0`–`c2` put that fetch on the
early side, and `c5` puts it on the late side because even the closing
instruction is late. The raw BANK-width-only fit leaves the closing
instruction's side unresolved in `c4` and `c5`. The reissue interval
includes Watch recognition and vector entry. Neither the exact
acquisition tick nor the long path's first SP data acquisition is
observed, and there is no grade on the fitted phase.

The scope addresses
`45ce56eef0b905fca608464ca8aaa387c60dbb556b910154be3ae2f9dbd2c417`.
[Fixture](../boot.md#transfer-of-the-bank-cutoff-to-a-short-dpc-reissue) ·
[Exact cartridges, packets and fits](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-bank-phase-transfer-45ce56eef0b9-scoped/README.md>)

## SCL1 same-boot PI LAT copy contrasts

On original hardware, both reciprocal #4153 profiles passed all
96 visits with the normal ROM and both LAT orders in each boot.
Compact passed all 16 visits. Cold Default took 125.687 ms and
the warm Default visits took 109.072–125.682 ms. The ordinary
PWL1 and #1355 holdouts passed in the same warm sequence.

| Contrast | CPU clocks across both reciprocal profiles |
| --- | ---: |
| LAT `0x50` minus `0x40`, 504 words | 12,078–12,108 |
| LAT `0x50` minus `0x40`, 1,008 words | 24,177–24,210 |
| Length difference at LAT `0x40` | 184,455–184,494 |
| Length difference at LAT `0x50` | 196,560–196,581 |
| LAT effect on the additional 504 words | 12,075–12,117 |

The signed contrast is consistent with an additional 24 CPU clocks
per word. The result uses both tap/sham settings, resolved Count
halves, six DPC-relative opening phases and overlapping rising-BANK
brackets. The realized brackets shared at least 26 Count within
each eight-visit cohort. The raw samples retain the absolute copy
and drain variation. This comparison measures the post-boot copy
slope. The original boot epoch needs its own observation.

The ROM grades five bounded timing contrasts per matched cohort.
Exact launch, PI readback and data guards apply on every visit.
Scorer replay rejects a length-independent LAT displacement in all
24 cohorts per reciprocal profile and all four in Compact. A
24-clock perturbation remains inside the timing aperture. The
request SHA-256 is
`d487cc00108991ce3b245110762742e41b1605e42d577e8d317a90ef0701d965`.
[Fixture and decoder](../boot.md#same-boot-pi-lat-copy-contrasts)

### SCL1 portable one-word LAT contrast

Both reciprocal short-copy selectors passed 48 visits on separate
direct SummerCart64 cold boots. They also passed the same timing
checks in the warm set. The 504/1,008-word selectors and Default
still pass their original bounds on the qualified SC64 setup.
The legacy #4054 and #1355 holdouts passed in the same warm session.

| Phase-matched comparison | CPU clocks |
| --- | ---: |
| LAT 0x50 minus 0x40, four words | 96 |
| LAT 0x50 minus 0x40, five words | 120 |
| Fifth word at LAT 0x40 | 366 |
| Fifth word at LAT 0x50 | 390 |
| Additional LAT effect on the fifth word | 24 |

Both lengths use the same copy loop, cart start at 0x1040 and
DMEM destination at 0x40. The four-word case checks the fifth
word remains untouched, and both check the common trailing guard.
The short copy keeps the opening and closing triplets, the
terminal address witnesses, and the full PI tuple readback.
The guarded DPC origin identifies all six launch phases. The
recorded cold openings are 225–228 Count after the upper BANK
bracket. The closing RI witness stays within 1,461 Count of the
lower bracket, inside the 2,048-Count admission limit.

The portable selectors pass these five exact contrasts on the pinned
ares a1234 and Mupen m1234 builds with the verified PI tuple and their
ordinary absent SC64 identity. The legacy timing remains ungraded in
that configuration. Absolute start, terminal and drain timings
remain available for diagnosis.

The production scorer rejects either sign of a 24-clock error in
the fifth-word LAT effect in all 12 matched cohorts per selector.
It also rejects a 24-clock error shared by both length increments
even though their difference remains 24. A common elapsed offset
across all four cells preserves the portable result. The existing
legacy bounds still admit a one-word difference in isolation.
The exact ROMs, raw comparisons and scorer replay are in
`Accu64Validation/runs/sp-copy-lat-portable-phase-242a624e5dea-scoped/`.
