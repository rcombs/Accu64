# VI, refresh, and timing-state qualification

[Qualification overview](../qualification.md) · [Test documentation](../timing-state.md)

## VRD1 AA tap page crossings

The #2475 origin scopes use RGBA16, a 320-pixel pitch and an integral
Y scale on an NTSC N64 with an Expansion Pak. All 6,144 visits passed
across two independent cold boots for each of the three scopes. Each
boot checks 1,024 visits in reciprocal order at DPC-relative CPU/RCP
phases 0 and 3.
`vrd_test` captures the DPC Count origin before framebuffer setup.
The installed `vrd_start` sampler gates the preceding-line prime and
the VI_CURRENT 200 demand against CP0 Cause transitions. `vrd_trial`
checks the realized phases, prime and demand brackets, readbacks and
tags. The compact VAA1 path uses reciprocal beam-relative runs with
VI_CURRENT polling and retains each Count bracket in its own packet.
[Fixture and decoder](../vi-fetch-timing.md#vi-origin-and-aa-tap-pages)

The fine sweep resolves the onset of the longer first-window service
between origins +704 and +736 bytes. The high regime persists through
+1984 bytes. At +2016 bytes the read generally falls earlier but can
overlap the long regime at the earlier valid phase-3 opening. The
ROM checks the drop at origin +0, after wrapping the page. The coarser
seventh-window sweep places its rise between +512 and +640 bytes and
its fall between +1792 and +1920 bytes.

These are H-open excess CPU clocks over the 36-clock H-closed
control, across two independent cold boots per scope.

| Mode and cut | Origin pair in bytes | Excess at first origin | Excess at second origin |
| --- | --- | ---: | ---: |
| Fine AA0, +408 Count | +704 to +736 | 8–14 | 21–29 |
| Fine AA0, +408 Count | +1344 to +1376 | 23–30 | 23–30 |
| Fine AA0, +408 Count | +1984 to +2016 | 23–30 | 15–23 |
| Fine AA0, +408 Count | +1984 to +0 | 23–30 | 8–14 |
| Coarse AA0, +1146 Count | +512 to +640 | 12–21 | 26–36 |
| Coarse AA0, +1146 Count | +1792 to +1920 | 27–36 | 15–21 |
| Coarse AA2, +408 Count | +640 to +768 | 0 | 0 |

Matching the prime and demand RI readings across origins gives a
first-window rise of 10–20 clocks and a seventh-window fall of
12–15 clocks. The seventh-window rise has overlapping opening apertures
and a stable H-closed control, with differing realized RI readings
at the adjacent offsets. The +401 fine cut can begin before VI
admission and records an idle read at +704 among the timed visits.

In the [line-buffer model](../vi-line-buffer.md#what-each-block-writes),
the center `C` and the two outer taps are 640 bytes apart. The first
rise fits `(C − VI_ORIGIN) mod 2048 = 0x2a0` at origin +0. For
horizontal candidate 1 this gives source row 81 modulo 16, with row 81
the nearby candidate for the sampled scanline. The corresponding
physical center is `0x64caa0` for origin `0x640000`. At +736 bytes
the `C + 640` tap reaches `0x64d000`. At +1376 bytes `C` reaches
`0x64d000` and `C − 640` becomes the outlying tap. At +2016 bytes
`C − 640` also reaches `0x64d000`. Candidate 7 moves the predicted
rise and fall 192 bytes earlier, within both measured coarse brackets.

The excess in both crossing regions is consistent with two extra
five-RCP-clock page changes per compound service, which would cost
15 CPU clocks. The CPU observer measures aggregate blocking time.
Actual RDRAM command order, the cost of individual page changes and
the absolute fetch address remain unresolved by this timing probe.

The raw packets, match tables, scoped ROMs and source are archived at
`Accu64Validation/runs/vi-coverage-tap-page-crossings-8003f91d/`.

## VI register read timing

Two independent cold NTSC N64 boots used the same standalone ROM
with libdragon `e356bf3f56f7`, the Expansion Pak, and the EverDrive-64
X7 volatile upload. The ROM SHA-256 is `fb8d20f761ba2faa080231d0b275009cdc056c87ee4d213da96073427c84b004`.
All 1,536 arms on each boot passed the geometry, readback, sum,
and device-idle checks. The enabled beam advanced with H_START zero,
and the format-off arm kept scanout disabled.
[Fixture and decoder](../cpu.md#vi-register-read-timing)

Each table entry below is a signed CP0 Count contrast from the two
N64 boots. Read-minus-ALU subtracts the otherwise matched arm in the
same visit. The marginal column measures the two-read arm minus
each corresponding one-read arm. The last column moves the
two-read ADDU to the immediate consumer position.

| VI state | Register | First read minus ALU | Second read minus ALU | Two reads minus ALU | Marginal read | Adjacent minus spaced |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| format-off | VI_CURRENT | +11 to +13 | +10 to +12 | +21 to +22 | +9 to +12 | +0 to +1 |
| format-off | VI_WIDTH | +10 to +11 | +10 to +12 | +21 to +22 | +10 to +12 | +0 to +1 |
| format-off | MI_VERSION | +5 to +6 | +5 to +6 | +11 to +12 | +5 to +7 | +0 to +1 |
| aperture-closed | VI_CURRENT | +10 to +11 | +10 to +13 | +21 to +22 | +9 to +12 | +0 to +1 |
| aperture-closed | VI_WIDTH | +10 to +11 | +10 to +12 | +21 to +24 | +10 to +13 | +0 to +2 |
| aperture-closed | MI_VERSION | +5 to +6 | +5 to +6 | +11 to +12 | +5 to +7 | +0 to +1 |

These VI_CURRENT spans are absolute Count from the first stamp.
Each cell reports the middle / final interval. The spaced schedule
takes the middle stamp before its dependent ADDU. The adjacent
schedule takes it after the ADDU. Both schedules take the final
stamp after the dependent consumer.

| Engine | VI state | ALU, spaced | One read in second slot, spaced | Two reads, spaced | Two reads, adjacent |
| --- | --- | ---: | ---: | ---: | ---: |
| N64 | format-off | 3/5 | 13 to 14/15 to 16 | 24 to 25/26 to 27 | 25/27 |
| N64 | aperture-closed | 3/5 | 13 to 14/15 to 16 | 24 to 25/26 to 27 | 25/27 |
| ares | format-off | 3/5 | 13/15 | 23/25 | 23/25 |
| ares | aperture-closed | 3/5 | 13/15 | 23/25 | 23/25 |
| Mupen | format-off | 3/5 | 3/5 | 3/5 | 3/5 |
| Mupen | aperture-closed | 3/5 | 3/5 | 3/5 | 3/5 |

Selected ares `61d2149d` adds +10 Count for one read and +20 for
two, on all three registers and both VI states. Selected Mupen
`6a72aebb` adds zero for these contrasts. Both use the identical
standalone ROM and pass the functional controls.

The optional host timing check scores median read-minus-ALU
at both Count stamps. The two N64 boots establish +10 to +12
for one VI read and +21 to +22 for two, and +5 to +6 for one
MI_VERSION read and +11 to +12 for two. Both pinned engines
miss this timing check. The signed sample ranges above retain
every visit, including the individual longer reads.

The earlier scanout phase ROM `510511eb` retains its own observer
bracket. At its VI_CURRENT LW site `8000F034`, the usual bracket
covers two reads and 11 issue slots. Its physical interval was
26 to 29 Count, compared with 25 to 26 on ares and 5 to 6 on Mupen.
The matched register probe measures warm CPU MMIO service with
scanout quiet. The existing phase fixture continues to measure
the beam aperture and active scanout contention separately.

| Packet | SHA-256 |
| --- | --- |
| N64 A | `d14faf21596cc93cab221c19c764143381f072c55e2d2bd71e3062ae16082b08` |
| N64 B | `3747e62d2ecc0973c12c70912ff9da995971883b93b322e43701f8e5682d4388` |
| ares | `dbedb0ff9125d77ae21950b9a560391beda54bae0c21ddd70ee0d88388082d6b` |
| Mupen | `0f5f60a0b52ea39b78d938998e4b00fc1869411ad106d14d6fe2c49eead6a7cf` |

The validation archive is indexed by the read-clock ROM SHA-256.

## AI promotion and VI with CPU delivery enabled

The extended #1235 passed on two cold NTSC N64 boots using an
EverDrive-64 X7, Expansion Pak and four neutral controllers.
The cold report kept all 716 outcomes from the prior ROM.
The two targeted runs retained the original natural-wrap
witnesses and completed all eight promotion trials. Each boot
also took the expected BREAK after the fixture restored the
original vector word. OBS was unavailable. Raw USB and signed
brackets are retained.
[Fixture and controls](../cpu.md#ai-promotion-and-the-first-cpu-interrupt)

The scored ROM SHA-256 is
`1e233dc37685e560adfb0c83032c929f146e777cb2b69b920a06072c575dcf19`,
built from `364339b` with libdragon `e356bf3f56f7`.

Each phase used the same two 4,096-byte PCM descriptors, running
RSP loop and even-field launch. Only AI was enabled in the MI
mask. The two policies wrote CPU Status at the same Count
checkpoint. The enabled arm took its first handler while the
AI promotion bit was pending. The masked arm kept CPU Status.IE
clear across promotion. The handler captured Cause, EPC,
CURRENT, Count and raw MI, then cleared Status.IE on return.
The foreground observed both pending bits and ACKed AI first.
MI.VI stayed pending until its own ACK. The next VI line
asserted with the opposite raw parity in every arm. AI LEN
and the RSP work counter progressed after the paired assertions.

| CPU delivery | Status write to raw AI (Count) | VI minus AI (Count) | Next VI period (Count) | Handler entries |
| --- | ---: | ---: | ---: | ---: |
| Masked | 3,460 to 4,776 | +4,830 to +6,385 | 781,921 to 782,189 | 0 in 4 trials |
| Enabled | 3,293 to 4,474 | +5,236 to +6,440 | 781,931 to 782,138 | 4 in 4 trials |

The handler timestamp was bracketed at −210 to +206 Count
relative to the independently sampled AI edge. A negative lower
bound reflects overlap in the foreground polling aperture.
Across matched enabled-minus-masked arms the raw AI offset differed
by −800 to +937 Count and the raw VI offset differed by
−101 to +164 Count. The next VI period differed by
−250 to +217 Count.

In a counted calibration with the MI mask cleared on handler
exit, both enabled trials took a second CPU entry while the
raw AI and VI checks passed. The scored handler instead
clears CPU Status.IE before ERET. The calibration and the
scored raw results remain available separately. The original
SDK vector word was restored on both scored boots, and the
subsequent BREAK used the SDK handler.

The native CHECK-order trial receipts are indexed with the
archive as motivation. The guest scores the observable
device edges and first CPU exception on N64. Exact ROM, wire
reports, signed brackets and verifiers are retained under
`Accu64Validation/runs/1e233dc37685e560adfb0c83032c929f146e777cb2b69b920a06072c575dcf19/`.
The prior full-suite reference is
`Accu64Validation/runs/eb9c82877e9a77a0c721dbeb7efb8888cef211e3e83e876b508e6bd50d4c8ad6/d/console.txt`.

## VI cadence across natural Count rollover

ID 1235 passed the targeted run on two independent cold NTSC
N64 boots with an Expansion Pak, EverDrive-64 X7 and four
neutral controllers. Both 716-row batches retained all 715
earlier outcomes and reported the planned targeted-only skip. Both boots also passed a targeted
#1137 replay with its existing sampling window. The first-extension
read bracket ended at 50 Count after the opening END timestamp.
The expected CPU BREAK EPC follows the link layout and matches
the instruction in the scored ELF. The console supplied the raw
USB text and wire reports. OBS was unavailable.
[Fixture and controls](../cpu.md#vi-field-and-line-irq-cadence-across-count-rollover)

The scored ROM SHA-256 is
`eb9c82877e9a77a0c721dbeb7efb8888cef211e3e83e876b508e6bd50d4c8ad6`,
built from `99ca966` with libdragon `e356bf3f56f7`.

Every arm had three field transitions with alternating raw
CURRENT parity, and four line interrupts. The active arm
observed line IRQs both before and after the free-running
32-bit Count crossed zero. The two idle controls used the same
beam-relative launch, audio FIFO, sampling and ACK schedule.
The two PCM descriptors advanced and promoted in every arm.
The active RSP's DMEM counter continued decreasing throughout.

Only VI was enabled in MI and CPU Status.IE was clear. The beam
advanced while raw MI.VI remained pending for at least 12,000 Count.
The guest then cleared MI.VI by writing CURRENT and observed its
subsequent assertions separately from the field transitions.

| RSP arm | Field period (Count) | Line IRQ period (Count) | Field to line IRQ (Count) |
| --- | ---: | ---: | ---: |
| Idle before | 780,452 to 783,618 | 781,905 to 782,175 | 189,108 to 190,785 |
| Running across wrap | 780,466 to 783,630 | 781,898 to 782,173 | 189,029 to 190,761 |
| Idle after | 780,498 to 783,595 | 781,907 to 782,143 | 189,067 to 190,747 |

| Parity-matched signed comparison | Field period (Count) | Line IRQ period (Count) |
| --- | ---: | ---: |
| Running minus idle before | −201 to +216 | −234 to +246 |
| Running minus idle after | −223 to +242 | −216 to +221 |

The Count-wrap samples spanned −89 to +24 Count relative to zero.
Each signed interval includes the polling apertures. The archive
retains both raw CURRENT reads and MI for every edge.

The preliminary V_TOTAL 525 capture kept CURRENT parity fixed
while the workload, Count wrap and line interrupts remained
observable. It is archived separately. The scored V_TOTAL 524
mode used serration and empty fetch windows. The broad guest
continuity windows require the field and line IRQ periods to
remain between 760,000 and 805,000 Count and preserve the signed
measurements at the polling resolution.

Two intermediate boots of the earlier report layout passed
#1235 but recorded a #1137 scheduling result of `0x0202`.
The sampled CURRENT/STATUS pair in #1137 was unchanged and the
polling bracket exceeded its 96-Count window. The final report
dispatch uses the common skip path. The earlier test's source
and thresholds stayed intact. The calibration USB records
retain the original observations.

The exact ROM, traces, signed brackets and earlier-outcome
verification are indexed under
`Accu64Validation/runs/eb9c82877e9a77a0c721dbeb7efb8888cef211e3e83e876b508e6bd50d4c8ad6/`.
The earlier-outcome baseline is
`Accu64Validation/runs/29214bb66b5a249dac1fe2754d46397f0e7f484f6f0e15ea3c3c5682206458fa/boot-d/console.txt`.

## VI CURRENT publication holdout

ROM SHA-256 `55fc8ab0f0fe959cf7eee01a496f1be594f2665a5c674df3662ab80ab88546f1`, source `b8eb683`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 665-row reports had 242
exact matches, 143 timings in range, 262 observations,
one expected fault, the known EverDrive #139 difference and
16 planned skips. IDs 309 and 1232–1234 matched in both
cold batches and targeted runs. Boot A supplied the screenshots.
Their optical packets agreed with USB generations 1, 1 and 2.
USB #24 measured 129 Count and #524 reported four ports.

ID 1234 uses a different starting line and horizontal timing from
#1233. Both window modes start at raw CURRENT 56 under V_TOTAL 525,
H_TOTAL 2047 and LEAP `07FF07FF`. All 288 of 288 immediate
post-disable reads retained 56 on hardware. Both modes reached a
fresh first field wrap in every trial. Raw hardware parity was even.
[Fixture](../cpu.md#vi-current-publication-holdout)

The brackets below use signed CP0 Count relative to the relevant
CONTROL write. Parentheses count observed old-to-zero edges among
16 trials. A dash denotes an edge the CPU did not sample. Signed
bounds spanning enable can include publication before that write.

| Windows | Requested hold | Measured hold | Zero while disabled | Zero around enable | First wrap after enable |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empty | 0 | 29–218 | — | +0 to +297 (4) | 518,624–518,712 |
| Empty | 64 | 67–156 | — | +0 to +55 (2) | 518,624–518,697 |
| Empty | 112 | 115–156 | — | +0 to +104 (16) | 518,616–518,697 |
| Empty | 144 | 143–155 | — | +0 to +104 (16) | 518,616–518,695 |
| Empty | 256 | 257–269 | — | +0 to +129 (16) | 518,616–518,696 |
| Empty | 1024 | 1,025–1,039 | — | +0 to +114 (16) | 518,616–518,696 |
| Empty | 1824 | 1,825–1,837 | — | +0 to +104 (16) | 518,616–518,696 |
| Empty | 2304 | 2,310–2,322 | +1,854 to +1,901 (16) | — | 518,624–518,697 |
| Empty | 4096 | 4,095–4,107 | +1,854 to +1,901 (16) | — | 518,624–518,697 |
| Visible | 0 | 29–45 | — | — | 518,616–518,691 |
| Visible | 64 | 86–101 | — | +0 to +106 (16) | 518,617–518,696 |
| Visible | 112 | 115–130 | — | +0 to +106 (16) | 518,616–518,690 |
| Visible | 144 | 143–158 | — | +0 to +106 (16) | 518,616–518,696 |
| Visible | 256 | 257–272 | — | +0 to +106 (16) | 518,616–518,690 |
| Visible | 1024 | 1,027–1,042 | — | +0 to +106 (16) | 518,616–518,690 |
| Visible | 1824 | 1,825–1,840 | — | -34 to +104 (16) | 518,616–518,690 |
| Visible | 2304 | 2,308–2,323 | +1,826 to +1,876 (16) | — | 518,617–518,696 |
| Visible | 4096 | 4,095–4,124 | +1,819 to +1,876 (16) | — | 518,616–518,696 |

Selected Mupen64Plus v25 returned zero on all 72 immediate
post-disable reads and scored `0x40`. Selected ares v19 retained
the old value with odd parity, resumed at the next old-field line
after the short holds, and scored `0x04`. Their wrap results separate
the readable register from beam restart. Both provisional latch
overlays scored MATCH while retaining a timing discrepancy.

| Native run | Windows | Short first wrap minus N64 | Disabled zero at 2304–4096 minus N64 |
| --- | --- | ---: | ---: |
| Selected Mupen64Plus | Empty | -99 to +58 | -1,974 to -1,847 |
| Selected Mupen64Plus | Visible | -83 to +34 | -1,970 to -1,812 |
| Mupen latch trial | Empty | -105 to +36 | +62 to +134 |
| Mupen latch trial | Visible | -82 to +39 | +82 to +169 |
| Selected ares | Empty | -55,324 to -55,163 | -50 to +70 |
| Selected ares | Visible | -55,295 to -55,158 | -59 to +66 |
| ares latch trial | Empty | -124 to +64 | +34 to +126 |
| ares latch trial | Visible | -93 to +44 | +54 to +193 |

At the visible-window 64-Count request, N64 observed zero around
enable in 16/16 trials with bracket
+0 to +106. The Mupen overlay observed it in
0/4. At the visible-window 112-Count request, N64
observed zero in 16/16 at
+0 to +106. The ares overlay observed it in
4/4 at +1,925 to +1,976. The exact raw parity,
initial changes, per-arm signed differences and observed hold lengths
are retained with the ROM. Both provisional overlays used their
recorded patch and selected engine inputs. The Mupen core hash
matched its earlier trial. The ares overlay was relinked from source
and reproduced its original #1233 trace byte for byte.

### VI CURRENT publication with a certified disable phase

The copied worker brackets 54→56 and gates the posted CONTROL store
at `0x801ea20c` from the DPC Count origin. On the original NTSC N64,
all 72 compact first reads retained 56 and all 72 wraps passed. The
first-read closing bounds were 145–152 Count from the old side of
the beam bracket, within the certified 256-Count aperture.

Separate CONTROL-first visits read zero from CONTROL and then 56
from CURRENT. The reverse order, CURRENT alone, serialized CURRENT,
and delayed CURRENT also retain the old line in the same early
interval. The disabled and already-running sweeps compare the
first two horizontal opportunities with the same timed load.
The measured cutoff is compatible with the next horizontal edge.
Moving the disable placement rules out a single fixed elapsed delay
from the CONTROL store. The stopped-only observations reach zero
before any reenable.

Each scoped order passed 808 visits. These cutoffs are in Count
relative to the bracketed 54→56 transition. Running controls bracket
both corresponding line advances. The four fits also cover all
192 held-out observations at the latest disable placement.

| H_TOTAL | Order | Stopped publication cutoff | Running first edge | Running second edge |
| ---: | --- | ---: | ---: | ---: |
| 2047 | Forward | 1948–1988 | 1946–1989 | 3919–3960 |
| 2047 | Reverse | 1948–1988 | 1948–1990 | 3919–3960 |
| 3093 | Forward | 2963–3004 | 2955–2999 | 5934–5977 |
| 3093 | Reverse | 2961–2996 | 2963–2996 | 5934–5975 |

The immediate reenable arms at the first opportunity retained 56
on 42 forward and 38 reverse visits at each horizontal period.
The independent 192-Count delayed arms all returned zero. At the
second opportunity both immediate and delayed reads returned zero.

The exact candidate replay on pinned ares retained 56 in all 72
compact immediate reads. In 54 visits its next two line changes
were 58 and 60, which failed the fresh-field check. The independent
2047 observer replay reached all 808 visits. It passed the
stopped-only cutoff and flagged 93 reenable visits in which CURRENT
remained readable as 56 after the original console had cleared it.
The supplied Mupen trace at `b0f4e2a2` returned zero in all 72
immediate reads.

Compact scope ROM SHA-256
`e31cf6e2169e73599bff3a1fa6601b1fa499fbc6954a5919234c035d99c1323f`.
Addressed request SHA-256
`c8b22857ff10c2ea88f9e728ed3fc3f2478f9b48d11760aef61b370182441c1a`.
[Fixture and result format](../cpu.md#vi-current-publication-holdout)

### VI CURRENT restart before the stopped-line cutoff

#1234 passed all 824 visits on each of four direct NTSC cold boots,
crossing H_TOTAL 2047 and 3093 with both orders. The compact
Default path also passed its 72 original visits and two added
guarded restarts. The final copied worker keeps the disable and
first disabled read at `0x801ea20c` and `0x801ea25c`. It uses the
guarded DPC Count origin alongside the observed 54→56 beam
bracket. The new enable store is at `0x801ea474`.

The stopped-only controls resolve eight early and sixteen late
enable-first samples at boundary one in each scope. Every early
sample read 56 and every late sample read zero. The held-out
stopped controls passed. The 66 guarded restarts had the following
Count brackets from the closing stamp of the enable write.

| Read | Count from enable close | CURRENT first | CONTROL first |
| --- | ---: | ---: | ---: |
| Immediate | 5–19 | CURRENT 56 | CONTROL 2 |
| Middle | 70–84 | CONTROL 2 | CURRENT 0 |
| Second CURRENT | 167–181 | 0 | 0 |
| Last CURRENT | 1038–1491 | 0 | 0 |

The second CURRENT read closed at least 82 Count before the
earliest stopped-only cutoff for its window. The last read opened
at least 605 Count after the latest cutoff. It still preceded the
first full line since enable. The reciprocal order therefore
records CONTROL enabled in the same opening at which the other
visitor reads the old line. The restart can clear CURRENT before
the no-restart cutoff. The middle CURRENT result refines the
observed interval while remaining diagnostic. The compact test
took 904.2 ms in guest time, including the original first wraps.

The first hardware scout rejected its provisional second-old
expectation in all eight guarded visits. Those reads were already
zero with CONTROL enabled while the independent stopped-only
cutoff was still ahead. The final grade reflects that result.
The archived unmodified-ROM m142 replay disagrees on all eight
resolved early enable-first reads. The corrected a148 packet and
the four original physical packets agree in every resolved read.
On the exact final /1 ROM, pinned ares retains the old line too
long, and pinned Mupen fails to establish an independently
observed old-line cutoff. Both report a guest failure.

Forward 2047 ROM SHA-256
`fd29115a8ccf9e23b3ff1b5438ac2b1d8846e17c4445b41b81d13da946111410`.
Addressed request SHA-256
`7ba8cc92c0cfbda6d12f0f3573c47ea52a1b4d9b6af7ebddea6d6ab437210736`.
[Fixture](../cpu.md#vi-current-publication-holdout)

### VI CURRENT reenable aperture

`VRE1` holds CURRENT at 56 with pixel type disabled, then writes
CONTROL 2 at a gated offset from the measured 54→56 edge. The reenable
store and the first CURRENT load use `0x802129cc` and `0x80212d38`.
The dense neutral sweep covers +19 through +199 CPU clocks after the
store, once per clock in each of six measured enable phases. The store
bracket takes two CPU clocks. CURRENT's dependent bracket takes 25–30
CPU clocks in the neutral path. CPU clocks convert to master clocks
by multiplying by two.

All 9,984 visits passed across four direct-SC64 cold boots with
H_TOTAL 2047 and 3093 in both orders. Even the latest early-aperture
read closed at least 111 Count before its stopped-only lower bound.
The settled zero read opened at least 208 Count after the corresponding
upper bound. With both orders retained, the neutral beam-relative
brackets were 1588–1629 Count and 2595–2636 Count at the two H_TOTAL
settings. Moving enable earlier gives 1362–1405 and 2371–2414 Count.

Neutral visits return zero with hundreds of Count remaining before the
stopped-only line expiry. Moving only enable earlier moves the
beam-relative aperture by roughly 224 Count. Moving the disable from
+64 to +960 Count leaves the sparse issue-cut results unchanged at
matched openings. The dense crossover clusters around +25–28 CPU
clocks (+50–56 master clocks) in issue age. Some visits return zero
one CPU clock before another visit at the same enable phase still
returns 56. These samples can share a dependent close time. The raw
replies constrain the transaction aperture and leave both the precise
internal sampling point and any additional oscillator phase unresolved.
At each H_TOTAL, four of the 1,086 dense neutral phase-and-age matches
across the reciprocal boots return different values. All eight differing
matches open at +25–27 CPU clocks.

CONTROL-first reads report 2. Their first CURRENT openings are +61
or +62 CPU clocks, after the dense neutral crossover. Both orders return
zero at all 3,328 matched openings and have the same dependent read
durations there. Neutral CURRENT reaches zero without a prior CONTROL read.
This comparison leaves any CONTROL effect before the shared read
aperture and the sampling point of the CURRENT read itself unresolved.
The older RVB1 reenable-to-BANK bracket of −39…+111 Count overlaps the
transition and was taken under a different blanking schedule.

The same /5 ROM on pinned ares executable
`bc17585def87b7f211508304ae66943bb447023efb5e757a37967670e1f984a2`
passes all 24 stopped and running reference visits. All 2,472 reenable
visits still return 56 at the later read, where the hardware returns
zero. The guest reports `0xa00`. The offer phase and the observed
CONTROL delivery pass.

Forward 2047 ROM SHA-256
`8886ae88eb61b16854991106c0496d572c75e01cf6d70229cef359d2f4dc7d2f`.
Addressed request SHA-256
`4f95c1ea21e61200b9797c2211833d9fc770f4442f45a2d0048a845cecbe29a4`.
[Fixture](../cpu.md#vi-current-publication-holdout)
[RVB1 BANK observations](#rvb1-bank-phase-across-vi-blanking)

### Wrapped DP cross-reference

The #309 cold and targeted runs captured raw old DP, its ACK,
the wrapped fetch cursor and a fresh DP with SP halted at PC
`770` and STATUS `043`. The FullSync arms asserted raw MI.DP at
119–190 Count from unfreeze with START+END and 147–170
with START only. The START-only arm held `000380/000340/000140/540`
through the raw IRQ, ACK and terminal sample. The matched NOP
reported no raw DP in the observation window.
[Existing case](../rdp.md#queued-start-and-end-behind-a-wrapped-range)

The Y79 receipt `us-r8-y79-r22-lwu-0100-six-vi-01/result.json`
has SHA-256 `3c39199b102526627f9b7b74de067552e015f1abec7841d6da39fabfb76ac06d`. Its second kernel DP at +477,568
Count had audio active, the graphics pointer zero and post-ACK
SP_STATUS `4C41`. The freeze tuple was `7D0000/000030/0006E0/540`.
This is an observational link to the synthetic halted-SP arm.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `d7847c22a7a3725d7321574eb98daf3e63ba4be644767404b6063b733ce95700` |
| N64 boot B USB | `8c821d2969c2b72bf32ad36e4185c7b668dc1b849f60bf89b886ab596f99a52e` |
| Selected Mupen64Plus RAM | `5903bda36051b13d74736c79d7e9cafe50aaaa1022e198af574cdab3dddb09ba` |
| Mupen latch trial RAM | `9772a629e221c1842ae9d7f78504fd53e30f867a990e2e803aa9a17c37287a8d` |
| Selected ares RAM | `6f2d0d3d2abaab4ae347909137df6b82e3c0825d7b17bea5c23283ff41ce6939` |
| ares latch trial RAM | `a80b7e83298f7bbbe01fbafca9fc76cef4c55051c501612d88f5be761cf2d8ff` |

The exact ROM, packets, overlay receipts and signed comparison are archived by ROM SHA-256.

### VFC1 offer-word refill spacing

The #4006 compact scopes retain the original prefix controls and
grade 72 visits in each order. VFS1 grades 528 visits in each ordinary
spacing order and 264 in each clean displaced-line order. The six
cold boots use an original NTSC N64 with Expansion Pak and direct
SummerCart64 boot. The forward and reverse packets agree at every
matching opening and spacing.

The original header store, offer-word LW, and post-reload branch are
at `0x801ea204`, `0x801ea234`, and `0x801ea254`. All spacing scopes
use successor PC `0x801ea4a8` and SYNC PC `0x801ea4c0`. The independent
index at `0x8027b168` lies on the same RDRAM page as the original relog
address `0x8027b138`. The pre-tags in the clean displacement arm match
the compact after-log tags in both conflicting arms. Both prepare
the same cached words before the offer-word reload.

| Condition at zero spacing | Normalized cold SW | Normalized cold LW | Normalized resident SW |
| --- | ---: | ---: | ---: |
| Clean displaced line, residues 0 / 1 | 45 / 46 | 42 / 43 | 8 |
| Dirty displaced line, residues 0 / 1 | 54 / 55 | 51 / 52 | 8 |

The same-address and independent cold stores agree at every phase
and gap. The independent cold load takes three fewer clocks while
sharing the nine-clock excess after dirty displacement at zero
spacing. That excess declines as the successor moves later, until
the cold access reaches its phase-dependent settled cost. The
clean displaced-line control starts at that cost. This separates
the dirty-displacement penalty from the three-clock load/store
difference and leaves the internal service sequence unresolved.

The addressed request SHA-256 is
`908851d6d39df24bfce6231e468716845d1b653ddf9612a26171c74b39e333c3`.
The unselected qualification ROM SHA-256 is
`7cb601326c3ba223ac3bcf75f3a0cec3563a9b0d41db98587fff71fd126172e5`.
Raw scopes, the phase-resolved comparison, and the calibration
captures are under
`Accu64Validation/runs/vfc1-refill-reuse-spacing-908851d6d39d-scoped/`.
[Fixture and decoder](../cpu.md#spacing-the-final-access-after-the-offer-word-reload)

### VFH1 header-store and demand spacing

Both #4006 VFH1 selectors passed 576 visits on reciprocal cold
original NTSC N64 direct boots. The ROM checks the header cost,
demand issue residue and dependent return on each visit. The reset,
tag checks and backing samples distinguish four initial dirty masks.
The original compact and VFS1 selectors 0–5 also passed.

| Initially dirty victim line | Header at gap 0 | Alias LW at gap 0 |
| --- | --- | --- |
| Neither | 86 / 85 / 84 | 43 / 43 / 43 |
| Lower-address line, evicted second | 86 / 85 / 84 | 46 / 46 / 46 |
| Higher-address line, evicted first | 96 / 95 / 96 | 44 / 44 / 43 |
| Both | 96 / 95 / 96 | 47 / 47 / 46 |

Columns give CPU clocks in opening residue order 0, 1 and 2. A
dirty first displacement holds the header flat at its zero-gap
cost across the measured spacings through +12. At +14 and +16 it
meets the clean cost for the same phase and gap. The three-clock
excess on the cold demand follows the dirty second displacement
and occurs on both the alias and independent reads. Its settled
normalized cost is `43 + (demand residue == 1)`. The independent
resident control costs ten clocks at gaps 0 and 8 after subtracting
the added spacing. The cuts measure service at the CPU and leave
the proposed internal 15-clock store tail unresolved.

The first unpinned reverse visit showed 100 header clocks at BANK
low with both victims dirty, opening phase 5 and a resident demand
at gap 8. Its matched forward visit at BANK high took 96 clocks.
Pinning to the rising BANK edge restored the cold reverse visit to
96 clocks. Both reads still took 18 clocks including the gap, and
the realized demand phase moved from 0 to 2 with the header close.
The calibration packets retain both states.

The addressed request SHA-256 is
`dae35834f1f7d9bb4a51914dc96e348eb622ea68e7036bc0212bb921278c08cd`.
The unselected qualification ROM SHA-256 is
`427f8394eb2b126adb3ea5aa52ba94165b48c165dfa251eb161aa8799a73ce1e`.
All ROMs, raw packets, phase reports and the matched BANK comparison
are under `Accu64Validation/runs/vfs1-header-store-recovery-dae35834f1f7-scoped/`.
[Fixture and decoder](../cpu.md#header-store-recovery-and-demand-spacing)

## VI short restart

ROM SHA-256 `3e07c5e7f92e83621811f39212b9418b368f2ba3b72a9304bbd603adb115ae0d`, source `2cf8335`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 663-row batches recorded
240 exact matches, 143 timings in range, 262 observations,
one expected fault, the known EverDrive #139 difference and
16 planned skips. Both #1232 and #1233 matched in targeted
USB reruns. Boot A supplied the screenshots, whose optical packets
matched USB generations 1, 1 and 2. USB #24 measured 130 Count
and #524 reported all four controllers.

Each of the 112 N64 trials entered CURRENT 128 from 126 in the
same programmed NTSC mode with empty scanout windows. The first
post-disable reads returned 128. In 94 of 96 short-hold
trials, the first post-enable read still returned 128. The following
changes began a new field. The 4096-Count hold returned 0 on the
first post-enable read. All arms wrapped 524 → 0 on the
new field's schedule. The score normalizes field parity and
retains the raw reads and Count brackets.

The hold bounds include the two CONTROL write brackets. Edge and wrap
bounds are measured from the enable write. All values are CP0 Count
except raw CURRENT, which is decimal. [Fixture](../cpu.md#vi-short-restart)

| Requested hold | Measured hold | CURRENT after disable | CURRENT after enable | First two changes | First edge | Second edge | First wrap |
| ---: | ---: | ---: | ---: | ---: | --- | ---: | ---: | ---: |
| 0 | 19–120 | 128 | 0/128 | 0 → 2 → 4 / 128 → 2 → 4 | 2,913–3,086 | 5,898–6,063 | 783,485–783,632 |
| 64 | 64–74 | 128 | 128 | 128 → 2 → 4 | 2,970–3,086 | 5,947–6,063 | 783,500–783,630 |
| 256 | 256–266 | 128 | 128 | 128 → 0 → 2 | 0–53 | 2,963–3,101 | 783,507–783,630 |
| 768 | 767–778 | 128 | 128 | 128 → 0 → 2 | 0–53 | 2,963–3,101 | 783,507–783,630 |
| 1,536 | 1,535–1,546 | 128 | 128 | 128 → 0 → 2 | 0–108 | 2,962–3,101 | 783,499–783,630 |
| 2,752 | 2,752–2,762 | 128 | 128 | 128 → 0 → 2 | 0–53 | 2,934–3,100 | 783,507–783,630 |
| 4,096 | 4,096–4,106 | 128 | 0 | 0 → 2 → 4 | 2,934–3,085 | 5,933–6,062 | 783,499–783,630 |

The selected ares build, the exact v17 control and the active-beam
RI trial retained normalized CURRENT 128 across every short hold.
All three then proceeded from 128 to 130 and 132, and
their field wraps came about 190,600 Count earlier than N64. All
three started at normalized zero after the 4096-Count hold. The
active-beam trial returned even raw values while both unpatched
runs returned odd values. Every native replay reported `0x04` for
the initial line changes in #1233. The trial
still matched #1231, while #1230 remained `0x202`.

The signed first-wrap deltas below subtract the N64 bounds from each
matched native bracket. The brackets combine all three native replays.
Negative counts are earlier than N64.

| Requested hold | ares first wrap | ares minus N64 |
| ---: | ---: | ---: |
| 0 | 592,802–592,888 | -190,830 to -190,597 |
| 64 | 592,844–592,888 | -190,786 to -190,612 |
| 256 | 592,844–592,888 | -190,786 to -190,619 |
| 768 | 592,844–592,888 | -190,786 to -190,619 |
| 1,536 | 592,839–592,888 | -190,791 to -190,611 |
| 2,752 | 592,844–592,888 | -190,786 to -190,619 |
| 4,096 | 783,514–783,559 | -116 to +60 |

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `14f0aacf47c01e60eba5ec77e77f06affd5f86a148ef08260f106e66f5ec90ff` |
| N64 boot B USB | `b0acbeeaba30a820ea0f3e5e48a438738681622c82298ba41adfca13d9f30b0a` |
| Locked ares RAM | `532a59e90ed051616c91a37283e0247b0d1c0ee9fd4f916caba2725089406e81` |
| v17 control RAM | `3940b0a3e348f095d024f8735d0b22234b252d66962987e85c1fc6714e46caa4` |
| Active-beam RI trial RAM | `3dc7e23e8048a975cefb8a3615e07b389b6bed4a60c2cce257429c6ac0b53390` |

The two calibration boots on ROM `decc9dd69361bc74692545aa4e79e6a331a701605c30390ac450363fe970a402`
supplied the initial latch and edge measurements. The calibration used
an immediate-zero assertion, which those boots disproved. Two targeted
runs on ROM `7bfeda68886cbab81c787bda96ed93fbabdf2381f5c7a825e7933a091a8c27c5` each caught immediate zero in the minimum-delay
arm and still observed a new field. The scored fixture accepts both
immediate values for short holds and checks the changes that follow.

The exact ROMs, console and native traces, and verifiers are archived by ROM SHA-256.

## VI setup and beam witness

ROM SHA-256 `6eb820df74d0ff2ae1125074022de77ee1f2201c568e87ad762f942703c27684`, source `f24e78c`,
ran on two NTSC N64 cold boots with an Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 657-row startup batches had
234 exact matches, 143 timings in range, 262 observations, one
expected fault, the known EverDrive #139 difference and 16 planned
skips. Both targeted #1232 USB runs matched. Boot A supplied the
tracked screenshots, with optical packets verified against USB
generations 1, 1 and 2. USB #24 measured 129 Count and #524 reported
all four controllers.

The hardware inherited V_TOTAL 525, H_TOTAL 3093 and LEAP
`0C150C15` both before the harness parked VI and at case entry.
That cold tuple matches the EverDrive X7 menu launch profile.
That tuple also appeared during the targeted SDK-display reruns.
All three native runs returned zero for the three inherited
registers, both before park and at entry.

Every run read back the programmed V_TOTAL 525. The visible
and empty-window arms on N64 and the active-beam RI trial both
advanced from CURRENT 0 through 20 by two and recorded a 524 → 0
wrap. The two unpatched ares runs advanced from 1 through 21 by
two and recorded a 525 → 1 wrap. With VI_CONTROL zero and both
windows empty, N64 and the trial held at 0 and unpatched ares held
at 1. The witness scores progression and
restoration. The raw parity and Count data remain observations.
[Fixture](../cpu.md#vi-setup-and-beam-witness)

| Source | First visible wrap, Count | First empty-window wrap, Count | Disabled CURRENT |
| --- | ---: | ---: | ---: |
| N64 | 783,526–783,565 | 783,529–783,564 | 0 |
| Locked ares | 783,515–783,546 | 780,538–780,569 | 1 |
| v17 control | 783,515–783,546 | 780,538–780,569 | 1 |
| Active-beam RI trial | 783,515–783,546 | 780,538–780,569 | 0 |

The v17 trial used the same active-beam overlay and host executables
as the earlier #1231 comparison. Its #1231 result on this ROM was
`MATCH 0x0`.
All three native #1230 results returned `0x202`.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `29fcf163b345b15924c2df15f69285993e2c58a20d810784c84b6305880426ff` |
| N64 boot B USB | `dabb54e1d1fc6eb700a41f2b8b7fc26490ac51ee61b1ba890f9eef1355ec0008` |
| Locked ares RAM | `48cce8bab927657ad4aa95e13605d3cbbc9a937f71906801b17f44c21b8dbed0` |
| v17 control RAM | `48cce8bab927657ad4aa95e13605d3cbbc9a937f71906801b17f44c21b8dbed0` |
| Active-beam RI trial RAM | `ffd94102261fb4bf424c237bce7a16063a46b22abeb2449050da44470b89fd78` |

The exact ROM, raw USB and native packets, and verifiers are archived by ROM SHA-256.

## RI BANK and REF_ROW phase

All three boots completed #1231. Each boot recorded 336 samples
at H_SYNC 1023 with empty VI scanout windows and a running beam.
Each OPT setting ran at both minimum sampling intervals, 193 and
769 Count. BANK and addressed REF_ROW were stationary throughout
each disabled sample window, with the enable writes separated by
22,003–22,027 Count. Both resumed changing after re-enable. The
769-Count arms saw 21 adjacent BANK changes in each enabled phase.
The 193-Count arms saw 4–6. An individual RI/REF_ROW/VI bracket
took 64–113 Count.

Across the 1,008 samples, 17 had different RI BANK values at the
two ends of the bracket. In the other 991, RI BANK agreed with
REF_ROW BankField[3] before disable, while held, and after
re-enable, with either OPT value. The NEC register definition
places that field in bit 19 of the big-endian REF_ROW read.
These samples constrain the paired visibility in this setup.
The test leaves the phase relation and the interval between
individual refresh events as observations.
[NEC RDRAM register definition](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)
[Fixture](../cpu.md#ri-bank-beam-and-addressed-ref_row)

On the same ROM, sealed ares v17 returned `0xF`, a timeout at the
initial BANK edge in all four arms. The retained packet also
contains the selected machine-object hashes. RAM packet SHA-256
`2f6ddc478c92b1dc91436db05ad10618d1b4f4e9427b59c1e19f704049e119b5`.

## RI refresh BANK period

Source `4f7c421` was built with the pinned SDK. Two NTSC N64
cold boots with Expansion Pak, EverDrive-64 X7 and four neutral
controllers ran the 644-row suite and targeted `RUN 1230` and
`RUN 1104`. ROM SHA-256 `56dd5954dfa55b79fd09acbbf3deb9d48d2d225544f2f4ea9b9ad940fa8d3441`. Both boot reports passed with
the usual ID 139 EverDrive exception and manual RDP skips. The
late link keeps the #1025 sample address at `0x8036B738` and
preserves its passing batch outcome. [Fixture](../cpu.md#ri-refresh-bank-period-with-scanout-off)

A separate synchronized run of this ROM produced the tracked summary,
first results page and ID 24 timing detail. Their optical packets
matched USB generations 1, 1 and 2. The timing detail measured
129 Count. Optical-run USB wire SHA-256
`e5f24cb605c1568981adcda17e7ce9bcc0d7865ab47793e2eecfb520cad75312`.

Each setting captured nine BANK edges per enabled phase.
The table includes startup and targeted results on both boots.
Some observed intervals span several scanline periods.

| H_SYNC | Phase | Individual signed interval brackets, Count | Eight-interval span, Count |
| ---: | --- | ---: | ---: |
| 1023 | Enabled | +949 to +2,010 | 9,830 to 11,863 |
| 1023 | Re-enabled | +949 to +2,011 | 8,835 to 10,870 |
| 2047 | Enabled | +1,924 to +7,920 | 15,738 to 23,687 |
| 2047 | Re-enabled | +1,924 to +5,949 | 17,707 to 19,761 |

The signed 2047-minus-1023 span was +4,870 to +13,857 Count
before the disable and +8,809 to +10,926 after re-enable. Individual
brackets overlapped across settings. Every disabled hold had
zero transitions across 16,397 to 16,412 Count. The raw report retains
each edge, the enable-write brackets and the disabled readbacks.
The guest keeps SP and RDP idle throughout.

Both selected emulators held RI_REFRESH at `007E3634` with zero
observed edges at both horizontal settings. Both reported
`DIFFERENT 00000202` and reached the enabled-phase timeout without
an aligned edge for the disable control.

- Final N64 boot 1 USB wire SHA-256 `f120707620c1c4b59de8aa8fc13feb07bf52f4fb3cea72bf96fbcb225b9e809c`.
- Final N64 boot 2 USB wire SHA-256 `29e363e1a121dccf34dde369fb2d2fa0626d698431f38fb141d1b6e047b76e95`.
- Selected Mupen v24 exact-ROM RAM packet SHA-256 `f1e8336aa6d4e0d5bdef94b40247b80ecae1078c755d632290d11a10bf462e7c`.
- Selected ares v17 exact-ROM RAM packet SHA-256 `53d4b49ac6620db123ac3be5f0e8b3cc669796a0c87a44ad0c9d82b5c980caa1`.

### Launch-matched 512-edge RI progress

Two direct SummerCart64 cold boots of
`2d84f7ada4078f14b9c14afbea4ed9c0f67e5d116a6bc536ec60c8081de581e0`
completed every 32-edge and 512-edge visit. The NTSC N64 used an
Expansion Pak, four neutral controllers, and a dedicated 4 Kbit
EEPROM. The relay-command off intervals were 30.733 and 30.679 seconds.
The scopes used H_SYNC 1023, blank H_START, an empty vertical window,
and a stopped VI after crossing the field boundary. Refresh remained
enabled. All long pairs intersected in both park-relative and
line-two-relative launch age.

| Long observer | Count to edge 512 | Observed edges by 656,250 Count | Two-line gaps in first 32 edges | Two-line gaps in last 32 edges |
| --- | ---: | ---: | ---: | ---: |
| #1230-style bracketed | 715,972–720,940 | 464–467 | 15 | 12 |
| #799-style post-only | 617,364–620,361 | 512 | 7 | 7 |

The bracketed observer took 95,614–103,576 more Count in the four
long pairs. The short reciprocal visits with common park and
line-two apertures took 4,897–4,975 more Count with the bracketed
observer. The first short visits intersected relative to park
and had distinct line-two-relative apertures. Earlier cold
captures of `956b661b…` observed 464–470 edges by the deadline,
with multi-line gaps in the early and late long windows. These
traces show that the gaps persist and that the long observed
rate depends on the polling body. The electrical source of the
gap and the relationship to the addressed REF_ROW remain open.

The staged ares clean-refill bundle `629d3d4` under lock
`6515ba671133` ran the exact scope with one re-linked executable
in all three modes.

| Diagnostic option | Bracketed edges at the #799 deadline | Post-only edges at the #799 deadline | Scoped score |
| --- | ---: | ---: | --- |
| Off | 0 | 0 | `0x04`, no-edge timeout |
| Every line | 512 | 512 | `0x60`, early/late gap and horizon checks |
| Skip every third short-line opportunity | 444 | 444 | `0x20`, post-only horizon check |

With the option off, the no-edge stop was 9,382–9,388 Count.
The every-line option reached edge 512 in about 504,100 Count,
with only one-line gaps. The skip-third option reached edge 512
in about 755,500 Count in both bodies. The raw packets preserve
all observed edges, periodic checkpoints, and both deadline and
stop information.

[Fixture and decoder](../refresh.md#long-refresh-bank-progress-scope) · [Landing and archive](landing.md#long-ri-bank-progress-and-1023-raster-tail-guard)

During IFR1 integration, #1525 returned `0x40` in both Default
batches. Two independent cold runs of the same code reproduced
the flag. The long post-only visits reached all 512 edges by the
deadline and observed 111–116 resolved multi-line gaps, followed
by 45–49 one-line gaps at the end. Their last 32 edges therefore
contained no resolved multi-line gap. Current main's two matched
cold replays observed 113–115 multi-line gaps over each long
post-only visit, with four in each final 32-edge excerpt.
The original-console candidate still observed 20–23 gaps in
its last quarter and 28 in its first quarter. The maintained
cadence check now uses those disjoint quarters. The packet still
retains all 512 edges and the original 32-edge excerpts.
The repaired cold scope matched while its post-only visits again
ended with 45 and 46 one-line gaps. Its raw packet SHA-256 is
`e748027aaba614c4ceaab55aaf3dafd06a239d56839747b9bd5afa07c46b2cfc`.

### Per-poll observer slots

Two independent direct SummerCart64 cold boots of
`3d649c5873339873573be2f43cb5921cfc825a00dcb90aa66696e8ea285dabf0`
completed all ten visits each. The NTSC console used an Expansion
Pak, four neutral controllers and the dedicated 4 Kbit EEPROM,
with 30.737 and 30.741 seconds powered off. The original two
observer bodies are byte-identical to main. In the patched bodies,
the ordinary stores and the leading Count/subtract occupy their
original instruction slots. The fixed work and code addresses
and the +768 Count launch target are shared.

| Long observer | Count to edge 512 | Observed edges by 656,250 Count | Maximum edge bracket |
| --- | ---: | ---: | ---: |
| Bracketed | 711,996–715,026 | 468–470 | 38 |
| Post-only | 614,404–619,376 | 512 | 43 |
| Stores neutralized | 712,028–716,009 | 467–470 | 38 |
| Leading Count/subtract neutralized | 596,651–597,694 | 512 | 46 |
| Both neutralized | 594,676–597,693 | 512 | 46 |

Removing the leading Count/subtract with the stores already
neutralized advances edge 512 by **115,323–120,334 Count** in
four pairs with intersecting park and line-two apertures and
identical initial RI words. Neutralizing only the stores in
the original bracketed body moves edge 512 by −2,995…+68
Count in three launch-matched comparisons. Two launch-matched
visits with stores present and the leading Count/subtract
neutralized advance edge 512 by 117,299–118,364 Count, with
different initial bank bits in those two pairs.

The four bracketed arms in this sequence observe the first three
nominal opportunities. The original short/long scope exhibited a
third-opportunity miss in its bracketed arms. Relative to the first
observed edge, the third-edge difference
for both-neutral minus stores-neutralized spans −1,048…+1,066
Count in the four launch- and initial-RI-matched pairs. Post-only
and both-neutral each reach 512 by the deadline. Both-neutral
reaches edge 512 19,667–24,700 Count sooner in four launch-matched
pairs whose initial RI words differ. The early observations and
the two deadline counts remain separate.

The pinned native runs under lock `6515ba671133` capture zero
bank edges in all ten arms. Mupen core `bd2c39f6` stops at
9,377–9,386 Count, and the ares replay stops at 9,382–9,395 Count.
The archive indexed by the ROM SHA-256 retains both cold packets,
signed comparisons, the exact code layout and native receipts.

| Capture | RAW SHA-256 |
| --- | --- |
| Cold A | `8a8af61541431a84b254fe0b11ac5925d1cfec58919f92aa405c65a09c96059d` |
| Cold B | `a239f8b42a0d6adf102377e061ea30a98726fc0f828eae99d3882d7dc5864e26` |
| ares | `48092340535cc5cf08403832702f283a8e3d5fabc059ac0cf12a40f07060e2d6` |
| Mupen64Plus | `77d55208d97887b78b4f8836564db442c1d9aed7a2b013af2e0a19839d93d6a5` |

[Fixture and decoder](../refresh.md#per-poll-observer-slots)

## Integrated refresh calibration and base-RAM operation

Source `13dcb0d`, based on main `799e882`, was checked on the NTSC N64,
EverDrive-64 X7 and four neutral controllers with the pinned SDK.

| Build | ROM SHA-256 |
| --- | --- |
| Normal | `361991f97dc83867cc4e3fba311af649986e1f4af296eec2253d97095ea6419b` |
| SDK heap/stack capped at 4 MiB | `e815e12699afc69145266acad930520c1d0af8b241ddf8bf6d3c9a5fbba8529f` |

Both completed 643 rows cold and warm, all 83 cache/index/refill timings
in range, plus the standard 24/524 USB checks and 14 additional reruns.
Refresh receipts independently
reconstructed 15 cohorts per build. IDs 1200–1229 avoid upstream's RDP IDs;
older archived refresh receipts retain their original 1100-series IDs.
The normal cold summary reports 228 matches, 143 timings in range,
262 observations, one expected breakpoint and eight planned manual-test
skips. Only the established X7 format difference at 139 remains in either
normal full run. All four normal optical packets matched USB, including
the cold summary, first results page and timing detail.

The capped run preserved heap/stack bounds and all 32 upper-memory canaries
at every publication. ID 1130 reported `00`, versus `F0` in the normal run.
Thirteen large-DMA fixtures report resource skips when their private source
buffers cannot fit. Test 389 now distinguishes that allocation failure
(`SKIPPED 2`) from invalid fixture state, preserving its exact-failure path.
Two cold capped packets and its warm summary matched USB; the first capture
had no decodable grid. All decoded final captures were visually inspected.
Static storage ends at `80379340`, leaving about 539 KiB of base RAM.
An Expansion Pak was physically installed throughout: physical Jumper Pak
and fresh PAL qualification remain outstanding.

Matched unchanged-main and placement controls caught integration bugs before
landing. New refresh scratch initially moved a paced framebuffer across a
1 MiB boundary and broke 379/380/1023; late scratch placement restores those
signals. Valid cursor progress in 396 also exceeded its prior calibration,
including a paired-bound failure on unchanged main. Its new bounds retain
the measured heap/table placements with separate data, beam and DMA-state
witnesses. The unchanged-main warm control also reproduced the older visible-VI
history and bandwidth-calibration bugs; neither final normal run reproduced
them. Earlier failed captures and integrations remain archived as failures.
[Retained integration receipts](../../tests/fixtures/integration-timing.json)

All 61 host tests pass, and every commit boundary built and passed its
applicable host tests. The scored assembly words remain unchanged. Sources,
ELFs, raw USB and images are retained by ROM SHA-256 in the local validation
archive, including the unchanged-main helper's documented generation mismatch.

## Quiet timing windows before current-main integration

Cache/refill preparation now blanks vertical fetch state, aligns after a
long-HSYNC line edge and stops VI before scoring. Checked six-read Count
stamps resolve CPU cycles in both groups. Relative to the preceding
conditioned calibration, 52 cache bands and seven refill bands narrow;
two refill bands gain one cycle to retain observed phases and margin.
The scored instruction words remain unchanged. Dirty conflicts retain
small envelopes, including the valid full-suite LD result of 9003 cycles.
[Method and controls](../access-state.md) ·
[Calibration and holdout receipts](../../tests/fixtures/quiet-timing.json)

The NTSC N64 / X7 / four-neutral-controller checks used:

| Build | ROM SHA-256 |
| --- | --- |
| Normal ROM | `bede5c0de3422710491922986b9e486da5630e8733af9471e2d83ca0263f9fac` |
| SDK heap/stack capped at 4 MiB | `c35a1d40b0d34ed74b1befbe5c09cf90b043e19e7248db454caa720c64f56685` |

Both completed 594 rows cold and warm, with all 83 cache/index/refill timings
in range, plus targeted USB reruns. Eight hot cache costs stayed exactly
517 CPU cycles and their four paired contrasts zero. Refresh-contention
receipts independently reconstructed all ten cohorts in each run.
The normal cold summary had 197 matches, 132 timings in range,
262 observations and one expected breakpoint. The known X7 boot-format
bug (139), controller-fixture timing (539) and warm PI skip (600) remain.

Normal static storage ends at `8032B8D8`, leaving about 850 KiB of base RAM;
the default linker budget reserves at least 512 KiB for runtime storage.
The capped diagnostic sets RAM size and stack before constructors, checks
heap/stack bounds and verifies 32 upper-memory canaries at every publication.
ID 1130 returned `00` at 4 MiB and `F0` with normal 8 MiB detection throughout.
A separate full opcode matrix placed buffers in Expansion Pak RAM. An
Expansion Pak was physically installed in every run; physical Jumper Pak
and fresh PAL qualification remain outstanding.

All four normal optical packets and three capped-run packets matched USB
and were visually inspected. The capped warm-summary capture was black and
could not be decoded. The older visible-VI history fixture failure remains
unresolved, though neither final run reproduced its 854/856 outliers.
All 58 host tests pass, including raw timestamp reconstruction, bad-control
rejection, guard recovery modeling, and replay against production bands.
The clean build reproduces the normal ROM hash and its header CRCs verify.
Sources, ELF files, raw receipts and failed controls are retained by ROM hash
in the local validation archive. Earlier two-read integration receipts retain
[their original preparation and bands](../../tests/fixtures/precise-timing.json).

## Explicit refresh contention and timing audit

The NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral controllers
ran production ROM
`15281329ad02a245b46f31aba503693e57620b27d476fbbf80a1f4b6ef39242d`.
New observations 1100–1129 cover cached/uncached loads, SP reads/writes,
and RDP fills with matched refresh-disabled/enabled windows. All five groups
passed their data and device witnesses in cold, targeted and full warm runs:
15 cohorts, 960 samples. All 83 cache/refill baseline timings also passed.
USB checks included 24, 524, 35, 785, 791 and each new workload.
[Method and subsystem audit](../refresh.md) ·
[Raw receipts and calibration holdouts](../../tests/fixtures/refresh-contention.json)

Additional valid console measurements corrected calibration at 35 (one Count
above its prior ceiling), 785 (half a Count, plus its derived contrasts),
854 (353–359 NTSC visible loads, retaining four-load padding), and 378
(cold contrast up to −41,382 in four-times-Count units). PAL's separately
measured 854 reference is unchanged. These measurements came from several
link layouts and launch phases; they do not isolate refresh from physical
bank placement and other arbitration effects.

The cold batch completed all 593 rows with 197 exact matches, 132 timings in
range, 261 observations and one expected breakpoint. The established X7
format difference (139) and early controller-fixture timing (539) remained;
warm USB batches additionally retained the known pending-PI fixture skip
at 600. The final warm run also reproduced the older VI-history failure:
854 returned 780 and 856 returned 100,032, close to their blanking results.
The unchanged pre-refresh control ROM
`7b19782320c87448459056a99cf270d537914cd57996bf5cd3eeba2efabbb49b`
had reproduced 780 / 99,904. These remain unqualified fixture results,
excluded explicitly from valid visible-mode calibration. Full warm VI
qualification still needs that fixture fix. These are bugs, not passing
exceptions. Two decoded optical packets
from results/timing captures matched their USB generations. The 43 host
tests passed, including refresh-guard modeling and independent reconstruction
of the new cohorts' ordering, witnesses and extrema. Fresh PAL qualification
of the refresh-disabled implementation is still needed.

A separate 1025 native/accelerated-refresh control passed 384 trials without
changing its RSP program or CPU polling. An added-RI-read device control
reproduced payload/completion failures; the final probes keep RI reads
outside active DMA. Both controls and failed calibration runs are retained
under their ROM hashes in the local validation archive.

## Refresh-free baseline timing

The NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral controllers
qualified refresh suppression for timing IDs 32–35, 700–763 and 781–795,
and for baseline observations 900–947. Matched normal-refresh,
accelerated-refresh and refresh-disabled controls covered 1,092 visits;
a 48-visit index follow-up corrected an overly short wrapper budget.
The scored assembly words were unchanged. Both diagnostic builds passed
exception/restoration controls. The calibration narrows 63 of 83 timing
bands and retains the other 20.
[Method and controls](../cpu.md#refresh-free-memory-baselines) ·
[Retained measurements and input hashes](../../tests/fixtures/refresh-free-timing.json)

| Verification | ROM SHA-256 |
| --- | --- |
| Final production, cold and full USB rerun | `a99235479878542fb3cc090c45f96f7434c03aa36e40583c7d81f618dc60509a` |
| Baseline buffers moved 3 MiB into Expansion Pak RAM | `e9e82b502d3a2990fb33748ebf90f95bbde2b1383eada7c4916dc1fbc7e58f7b` |

All 83 baseline timings passed cold, warm and targeted USB checks, including
the relocated buffers. Baseline reruns covered 35, 700, 703, 730, 781, 795
and observation 942; USB 24 and 524 also completed. Each boot followed at
least five seconds powered off. Full warm runs took about 53 seconds.

The final cold run completed 563 rows with 197 exact matches, 132 timings
in range, 231 observations and one expected breakpoint. The established
X7 format difference (139) and early controller-fixture timing (539)
remained. Warm USB batches additionally leave PI test 600 unqualified:
PI_STATUS's interrupt bit and MI.PI are already pending. The pre-change
PI fixture reproduced that skip with values `00000008` and `00000010`.
These remain fixture/launcher issues, not passing results.

A full pre-change control also reproduced warm visible-VI outliers at
854 and 856. The memory-contention fixture changed `VI_H_VIDEO` during
active scanout, which can wedge VI fetching. Moving those changes to
vertical blank removed the outliers and striped display in the final
cold/warm verification, without relaxing the VI timing bands.

All four final optical packets matched their USB generations and the
corrected captures were inspected. The 38 host tests cover the retained
calibration/holdout values and a refresh-guard model including retention,
Count wrap, stalled refresh, pause overruns and exception cleanup. PAL
needs a fresh capture of the refresh-disabled implementation; the earlier
PAL cache measurements used a different refresh contract.

## VLP1 progressive VI field and LEAP timing

Two independent cold direct NTSC SummerCart64 captures with an
Expansion Pak complete all 14 visits each. The VLP1 scope ROM
SHA-256 is
`fc2c7fd3ccf6bfb9f115997512eebd035e0de189b6aa8b2bc50883c73d01ed9b`.
H_START is closed and the guest performs no drawing. The test
retains both VI_CURRENT samples bounding each transition, plus
the written and read-back geometry, bounded-wait progress, and
restored VI state.

| VLP1 control | Hardware signed Count per field against baseline |
|---|---:|
| Both LEAP halves −16 | −15.86…−14.91 |
| Both LEAP halves +16 | +14.86…+15.98 |
| H_SYNC +1, fixed LEAP | +251.81…+252.84 |
| Both LEAP halves +128 | +122.72…+123.79 |

The two baseline period fits are 783526.916…783527.172 and
783526.784…783527.070 Count. Both use the 128-interval measurements
and their repeated baseline. The intermediate field brackets and
exact 64- and 128-interval totals are retained separately.

The ordinary 194→520 span and the H_SYNC 1023 differential bound
the number of H_SYNC-dependent lines to 261.988…262.013. The LEAP
contrast accounts for one line. With 262 ordinary lines, their
H_SYNC-only period difference is 262 × 2070 VI clocks. Dividing
the measured Count difference by that value calibrates the clock
ratio within each boot. The ordinary line then fits 3093.858…
3094.137 VI clocks. The baseline and short-H_SYNC totals infer 3093.740…3094.252 and 3093.719…3094.269 VI clocks for that
line. Both include the LEAP+1 duration, 3094, and exclude the
literal 3093. The fitted Count per VI clock is about 0.9628921…
0.9628933 across the two boots.

The +128 LEAP control changes the observed 0→2 interval on both
forward visits with VI_CURRENT bit 0 clear. The reverse visits
show the change across raw 525→1 with bit 0 set. Other sampled
adjacent intervals span zero contrast. Both LEAP halves remain
equal. The test retains the association with the readback bit and
the visit order for independent analysis.

The reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares with the same device code and extended host capture horizon
completes 14/14. Its line fit gives 3092.771…3093.211 clocks with
the +128 effect at 2→4. Its independently fitted Count-to-VI
ratio also differs from hardware. Selected Mupen completes 14/14
and has 263 H_SYNC-dependent lines. Its LEAP-only field deltas
all span zero. The sealed Ares frontend timed out on the shorter
scout. The final Ares receipt identifies the previously verified
frontend horizon variant.

Cold Default and warm ALL each pass 1,318 rows with unchanged verdicts
against qualified main. The original #1400 MMIO test retains its
TIMING_MATCH on both console batches.

## VDR1 on-demand CPU/VI clock recorder

[Recorder and decoder documentation](../vi-fetch-timing.md#on-demand-clock-recorder)

The #4000 sampler uses consecutive VI_CURRENT transitions along the
seven-field span, bracketed by CP0 Count. VI_CURRENT supplies the physical
reference because the measurement is relative to the VI field. The same
copied sampler measures every window in the cold scope and the manual row.
The scored checks cover the programmed and restored geometry, edge and
Count aperture sequence, schedule, retention and completion reason.

Six NTSC SummerCart64 direct cold captures on TAS-Mini used the same ROM,
EEPROM seed and four neutral controllers. Each stayed powered on for
120 seconds of recording before cooling. The counterbalanced power-off
sequence was 10, 120, 900, 900, 120 and 10 seconds. The Teensy's ordered
response confirmed that the relay command was processed. The table uses
the lower end of each off-time bracket, from confirmation of power-off
to the power-on command, and the retained metadata records both ends.
Previous thermal state and ambient temperature were unmeasured. All six
five-minute records started 6.005–6.023 Count seconds after boot,
retained all 600 scheduled windows, crossed three Count rollovers
and replayed byte-for-byte over USB. The first two also
reassembled all analog Mono pages byte-for-byte against the USB mailbox.

The initial and final signed offsets use the first and last ten seconds
of matched opening-witness observations. The RMS is the selected fit's
residual over the available longer spans. Positive ppm means more Count
ticks per VI clock than the nominal reference. These five-minute records
leave some estimates of the settled ratio and long time constant
underdetermined.

| Run | Off (s) | Powered-on conditioning (s) | Initial (ppm) | Final (ppm) | Change (ppm) | Fit RMS (ppm) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 10.009 | 120.002 | +6.543 | +6.342 | -0.200 | 0.077 |
| 2 | 120.010 | 120.009 | +6.843 | +6.258 | -0.585 | 0.010 |
| 3 | 900.010 | 120.003 | +7.693 | +6.524 | -1.169 | 0.016 |
| 4 | 900.001 | 120.010 | +7.851 | +6.611 | -1.240 | 0.015 |
| 5 | 120.009 | 120.009 | +7.087 | +6.346 | -0.741 | 0.008 |
| 6 | 10.010 | 120.010 | +6.293 | +6.172 | -0.121 | 0.043 |

- After 10 s off, the repeats differed by 0.249 ppm in initial ratio and 0.079 ppm in change.
- After 120 s off, the repeats differed by 0.244 ppm in initial ratio and 0.156 ppm in change.
- After 900 s off, the repeats differed by 0.158 ppm in initial ratio and 0.071 ppm in change.

The two 10-second-off traces selected a constant within their
measurement resolution. The four longer-off traces selected two terms
with slow time constants of 96 or 128 seconds. Three fast terms
approach the fit's time resolution. The observed change comes directly
from the matched windows in the table.

The six power-off trials use the frozen scope ROM
`53d0e300b64f5418f7ec4f97e69f5a5c6321c585bdcb3da129e548a577507a44`.
The final build bounds the optional live USB progress write outside
each measurement window and checks for a valid pending SC64 packet
before invoking the SDK reader. During the no-debugger diagnostic,
an invalid header of `00000068` diverted startup while the ROM
selection still read #4000. The corrected countdown discards
non-command packets and the receive path clears failed polls.
The final ROM passed the three-second cap, USB STOP and
controller B. Each result replayed exactly, as did the last capture after
passing holdouts #19, #3999, #1470, #1471 and #1473. A 30-second preselected
cold capture on the final build recovered all 60 windows over Mono with
the debugger absent throughout acquisition and paging. Controller A
launched the row's two-hour-cap variant from the normal UI and B stopped
and retained that partial capture. The three-second final scope also
exported a complete ISViewer packet on ares that matched its RDRAM mailbox.

The common-axis plot, fit parameters, relay receipts, raw USB and optical
packets and scope ROMs are in the TAS-Mini validation archive at
`Accu64Validation/runs/vi-clock-drift-recorder-8a2ec177d1e0-scoped/`.

## VRC1 VI and MI register cadence

Accu64 #1584 parameters one and two select the independent transition
and counted-polling sweeps. The addressed handoff SHA-256 is
`74d6d73e322cba60e746952998f27b7cda985905eb17a9204ec5061bb2def7b7`.
[Fixture and commands](../cpu.md#vi_current-and-mi_intr-read-cadence)

The two cold direct-SummerCart64 transition runs of ROM
`259445cc1592066f9976fd4258edcaf50846fc64adfc7c9d735090f81b4605da`
pass 288 visits each. Their raw SHA-256 values are
`f4279f5a68be80c8182b70548df6182f8bad931bf8361e07c29a92fb50dbe120`
and `95453033559a0b45b863c6ae6ea8d337bd188cfa6703d5d5b925e78bedb04008`.
Return brackets are in CP0 Count.

| Register and close | Last old | First new |
| --- | ---: | ---: |
| VI, dependent AND | 13 | 13–15 |
| VI, independent AND | 12–13 | 12–14 |
| VI, adjacent Count | 11–12 | 11–14 |
| MI, dependent or independent AND | 7 | 7 |
| MI, adjacent Count | 6–7 | 6–7 |

Earlier dependent VI reads take 12–13 Count. The first-new dependent
VI read also takes 13–15 Count with compare moved to line 194.
Moving compare changes the first-new duration by −2…+2 Count in
24 aperture-matched pairs per boot. The 190→192 read can stretch
before the programmed interrupt assertion. The measurements preserve
a distinction between the operand dependency and the line transition.

Both cold counted-polling runs pass 160 visits on ROM
`d0feee729e1e644a99eb70395793cba54ba9fea2816da29e360020bc78200717`.
Their raw packets are
`4092c94f60fec2dbd2e0532c70bca61f6d6b58f8dcc66504df65feae790b2430`
and `f7e41f44637a0c7bf27f5b6fde47737b8eed9e4cfb30f6f1f724db76231aa737`.
Every final VI poll interval remains 18 Count. The table compares
elapsed Count minus 18 times the observed number of poll intervals
at each width against the empty window. Each range combines eight
phase-matched pairs per boot after retaining the raw endpoints.

| Visible pixels | Early VI residual delta | Late VI residual delta |
| ---: | ---: | ---: |
| 32 | −1…+3 | −1…+1 |
| 160 | +3…+7 | +1…+5 |
| 320 | +9…+12 | +6…+10 |
| 640 | +20…+26 | +17…+22 |

The MI control runs at 12¾ Count per regular iteration. Its matched
640-pixel residual difference stays between −1 and +1¼ Count.
The counted loop therefore resolves a width-dependent VI polling cost
even where the last two poll openings remain 18 Count apart.

Both selected engines complete the functional checks in both profiles
under lock `e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`.
The reference Ares and Mupen both keep the VI residual change within
one Count of zero at 640 pixels. Their short MI return times are
11–12 and 1–2 Count, respectively, against the console's 6–7 with
the adjacent close. The ROM reports quantitative timing misses.

The first integrated cold Default passed. In warm `ALL`, both VRC1
rows passed and the existing #870 minimum measured −300 Count against
its −280 floor. Exact main measured −168 cold and −174 warm during the
same lease. Earlier original-console captures retained −283 with the
same floor and −303 before grading. The revised #870 floor is −310.
The measured workload and the remaining contention grades retain their
prior definitions. [Earlier short-SI console evidence](cpu.md#dph1-dirty-refill-return-and-page-handoff)

Final integrated ROM
`74e81c65e419c4828305a5e35babb313f81b79880b174fa4c50f3ea79592840b`
passed cold Default and warm `ALL`, each with 1,390 rows, 256 expected
skips and zero failures. Reordering #2422 before #2421 took 128.76 and
126.69 ms, respectively, including overlay load and cleanup. The
original 258-visit #1584 and eight-visit #1585 both passed on the same
boot. Eight further #870 runs measured −213…−94 Count. The host suite
ran 170 checks with nine optional dependency skips.

## MIM1 MI mask reads and context-store timing

[Fixture and decoder](../cpu.md#mi-mask-reads-and-the-context-store-dependency)

Two independent NTSC SummerCart64 ROM-direct boots pass all 384
visits on scope ROM
`d8df2b17326876f3a5af6d8880d41bf41c22ac95ace5b4450c10c0b66572361c`.
The raw packets are
`fccec673f0c918c059155c77c6fb634a57fa2530ec7d3104008c18b64ce1fc09`
and
`5f05d2178220e30ddab1ea4c774beb569047d4486591b92e38d108fd39699e0d`.
The aligned opening is `0x801ea440`, the LW is `0x801ea448`, and
the context branch and delay-slot SW are at `0x801ea44c` and
`0x801ea450`. The sink is at physical `0x1eb410`. The VI interrupt
first latches at half-line 8. MI_MASK reads `0x0a` throughout both
groups and restores the saved `0x02` after cleanup.

| Warm body | CPU clocks | CP0 Count |
| --- | ---: | ---: |
| NOP scaffold | 6 | 3 |
| VERSION, INTR or MASK with an independent next instruction | 16–17 | 8–9 |
| VERSION, INTR or MASK with immediate use | 17–18 | 8–9 |
| NOP/context control | 5 | 2–3 |
| MASK and branch-delay-slot SW, independent or dependent | 15–16 | 7–8 |
| Zero command plus MASK | 17–18 | 8–9 |
| Two adjacent MASK loads | 27–28 | 13–14 |

The three standalone reads each add 10–11 CPU clocks. MASK minus
VERSION and MASK minus INTR are exactly zero at all matched issue
phases. Immediate use costs one more clock for each register. The
dependent delay-slot store adds zero against its independent-store
control, with the cached and settled words checked separately.
The zero command by itself adds zero, and placing it before MASK
adds 0…2 clocks in the matched brackets without changing any
MI enable bits. The adjacent pair differs from the sum of its
matched singles by 0…1 extra CPU clocks. The return time has no
resolved difference between clear and pending VI across 192 matched
state comparisons per boot.

Both sealed references under
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
pass every functional guard and match all 384 opening apertures
against each console boot. The measured VERSION cost is +11 CPU
clocks on both. Ares adds +20 clocks for both INTR and MASK.
Mupen adds zero for both. The signed native-minus-console MASK
errors are +9…+10 and −11…−10 CPU clocks respectively. The timing
bands therefore distinguish the shared INTR/MASK discrepancy from
the VERSION control in the selected builds.

The integrated ROM
`8a59d6087520a875d7c04101ee62776e69f962eee90d4722d4963796fa2356e0`
passes cold Default and warm `ALL` with 1,433 rows each, 257
expected skips and zero failures. The only change against the
archived main outcomes is the new passing #2458 row. Reordering
#2458, #2454 and #2421 preserves each outcome. The 128-visit
compact case takes 108.583 ms in the cold USB preflight and
92.059 ms in the warm targeted run. The host suite ran 180
checks with ten optional skips.

### DPC-referenced MIM1

The guarded scope ROM
`d84bce955d2d63d804937e3c9e79577d0bb70fe95f1f1c4482819ff95a6c5456`
passed all 384 visits on each of two independent NTSC SummerCart64
ROM-direct boots. The raw MIM1 packets are
`fa6c7a3893dcdbd139536fe3c72115737189abaed77071f2aa6f060c43f4b9ee`
and
`2df7ec8bcc9dc20877b5e5370dcfc8da55c548bcaa3409b8367dec145afa575c`.
The reference Count values were `0x10e47d5d` and `0x10e4d775`.
Each boot has 360 matched instruction contrasts and 192 matched
pending-minus-clear contrasts. In both reciprocal orders and both
VI states, each row had the following CPU-clock timings.

| Warm body | DPC-relative phase 0 | 1 | 2 | 3 | 4 | 5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| NOP | 6 | 6 | 6 | 6 | 6 | 6 |
| MASK in first slot | 16 | 17 | 17 | 16 | 17 | 17 |
| MASK in second slot | 17 | 17 | 16 | 17 | 17 | 16 |
| Two adjacent MASK loads | 27 | 28 | 28 | 27 | 28 | 28 |

The 128-visit original-console compact control passed with 28 clocks
for the pair at both sampled raw phases, 2 and 5. The pinned ares
`a93847b4` replay reproduced the guarded table. In the historical
ares `5a8e4190` Default trace, the adjacent pair took 29 clocks at
each of those compact phases in one VI-pending visit. The reciprocal
pending visit at each phase took 28 clocks. Their matched single
slots each took 17 clocks and NOP took 6. A fixed phase rotation
preserves the 27–28-clock range. The extra clock is visible within
the adjacent-pair window, whose two endpoint samples leave the
internal source of the stall unresolved.

## VCP1 VI CONTROL and CURRENT return timing

[Fixture and decoder](../cpu.md#vi-control-current-and-width-return-timing)

Two independent SummerCart64 ROM-direct NTSC boots with an Expansion
Pak each pass all 936 visits on the scoped #2454 ROM
`a637431e831d895285b5442eaadc7887ff6063a016e821a160c75fba2ed8f3a5`.
The packet SHA-256 values are
`292bb8250f7a7ab31b253b3ba8ac42145265985419234503862e4dab0a8faf72`
and
`3eafe58ce9a9136a5d49841474cbdaeca174046ba1ef37c39910b3b91da1ea1c`.
The Default profile runs 312 visits using two launch phases. The full
profile runs each of the six phases in both orders.

With either VI window, the NOP body is four CPU clocks. All isolated
VI registers in either load slot take 25–26 CPU clocks (12–13 Count).
Every adjacent pair takes 46–47 clocks (23–24 Count). The signed
pair-minus-singles interaction, with the NOP body added back, is
exactly zero in all 96 phase- and aperture-matched adjacent quartets
on each boot. The 1- and 4-NOP spacings each give 0…+1 CPU clocks
across 96 quartets per boot. This hot sequence gives no evidence
that overlapping returns reduce the pair's CPU-visible elapsed time.

| Adjacent body | Closed VI, Count | Active VI, Count |
| --- | ---: | ---: |
| N64, CONTROL alone | 12–13 | 12–13 |
| N64, CURRENT then CONTROL | 23–24 | 23–24 |
| Ares, CONTROL alone | 12 | 12 |
| Ares, CURRENT then CONTROL | 23 | 22 |
| Mupen, CONTROL alone | 2 | 2 |
| Mupen, CURRENT then CONTROL | 13 | 13 |

On both boots, cold minus warm for the shifted CURRENT/CONTROL pair
is +43…+44 CPU clocks with the VI window closed and +51 with active
scanout. The matched shifted NOP changes by +43…+44 and +50…+51
clocks respectively. The four-store prefix adds +54…+56 CPU clocks to
the aligned pair with either VI window. The measured prefix is still
seven Count, and the matched NOP body changes by zero. This places
the added CPU-visible cost after the opening stamp. The load issue
and response edges inside the pair remain unresolved.

The sealed reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Both reference emulators complete all functional visits and match
all 936 actual phases and half-line-relative aperture intervals
against each console boot. The native-minus-console range for the
adjacent pair is −1…0 CPU clocks closed and −3…−2 active on Ares,
and −21…−20 in either VI mode on Mupen. Mupen's CONTROL alone is
−22…−21 CPU clocks. Ares adds +49…+50 CPU clocks after the stores
and Mupen adds zero.

The integrated ROM
`ac27c112e55053d75bac82445cb09d91efafc7b647133f1209d03512543326f7`
passes cold Default and warm `ALL` on direct SC64. Each report has
1,429 rows, 257 expected skips and zero failures. Both retain the
prior main outcomes by ID and add the passing #2454 timing row.
The host suite ran 180 checks with ten optional skips.

## VCS1 VI_CURRENT read sample versus Cause.IP2

[VCS1](../cpu.md#vi_current-read-sample-versus-causeip2) uses the
observer at `801ea140` with 525/3093 progressive NTSC, equal LEAP,
and an empty scanout window. Each full pass polls Cause.IP2,
VI_CURRENT, and MI_INTR in consecutive fields, then sweeps a single
VI_CURRENT load. The second pass reverses the observer and gate
order. The line-190 reference read, raw IRQ witnesses, and
acknowledgement are outside the compare aperture. The old HRE1,
HRP1 and VRV1 installed workers are byte-identical to the baseline.

Two independent direct SummerCart64 cold boots of ROM
`d1ff68c1574ceea918021ebbe6ad224f35cecb80d2c18001839a36e6539b5bea`
pass all 258 visits each, with consecutive fields throughout.
The raw SHA-256 values are
`c86f13f8d6a9c8e8543efbc25bcff8d1ac719caf53eca2d043a8a92b8ff73cea`
and `aecc58ac58b846a9dd9dec5645082348e26c9f8b86e58fb9e0b26236a7923cdf`.
Each joint fit requires one Count of bracket margin. The fitted
field periods are 783526.841–783526.863 and 783526.911–783526.928
Count per field, respectively. The Cause bracket is 2 Count and
the MI_INTR bracket is 7. The VI_CURRENT first-new poll takes
13–15 Count, and the one-shot brackets take 12–15.

The fitted opening and closing cutoffs describe the Count where
each instruction bracket changes from an old result to a new
result. The fit shares the field period across observers and
retains separate cutoffs for the one-shot path. The bracket widths
include the dependent mask. The processor's Cause.IP2 edge is a
reference for IRQ visibility at the CPU. The propagation delays
from the VI compare through MI and to Cause remain unresolved.

These are the hulls of the two cold fits relative to the Cause
opening cutoff, in Count.

| Observer | Opening cutoff | Closing cutoff |
| --- | ---: | ---: |
| MI_INTR | −8…−3 | −1…+4 |
| VI_CURRENT poll | −10…−3 | +3…+10 |
| VI_CURRENT single load | −9…−2 | +3…+10 |

The VI and MI polling opening cutoffs differ by −3…+3 Count
in both fits. Of the one-shot brackets that span the full fitted
Cause aperture, boot A returns line 190 in seven visits and line
192 in six. Boot B returns 190 in two visits and 192 in three.

The selected ares and Mupen reference stacks through lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
both complete all 258 visits and pass the functional witnesses.
With their own fitted field clocks, ares gives a VI_CURRENT opening
cutoff of −4…+3 Count relative to Cause. Mupen gives −13…−11.
The MI_INTR read brackets are 11–12 Count in ares and 1–2 in Mupen.
Ares returns line 190 in all seven one-shot brackets that span its
fitted Cause aperture. Mupen returns 192 in all twelve. The ares
frontend has the extended packet deadline and the sealed device objects.

The cold autostart profile for Default #1585 passes all eight visits
in 140 ms of guest time on ROM
`e339106c72d09009b0988f3cc8bb962617ab2922046cc63c893243ad0ee2bffc`.
Its raw packet SHA-256 is
`c37cbdf5c5be17d3e32728f092b03985e2db4f6cf2d6603e0917e5cd28b70b1c`.
The same Default test scores a timing match in cold Default, warm
`ALL`, and `SHUFFLE 1`, each with 1,363 rows and 251 expected skips.
Targeted `RUN 1585` takes 165.42 ms including overlay load and
cleanup, with 139.86 ms in the timed guest setup and measurement.
The host suite runs 170 checks with nine optional skips.

The candidate's #1443 PI timing deviations are −3 Count in warm
`ALL` and −2 Count in `SHUFFLE 1`. Exact main `1894c1cd`
reproduces −3 Count in cold Default in the same lease. Both ROMs
use the same 512-byte-aligned PI payload base. The candidate's
warm #1556 cold-refill outlier is 42 Count, compared with the
43- and 45-Count captures from the preceding VRV1 qualification.
Its installed CTR1 worker matches the exact-main ROM byte for byte.

The addressed handoff SHA-256 is
`68cac53d3307528796694b3f268ae9c04b092c92b36a8bce144ef523dc060114`.

## VIW1 idle and active VI compare wakeup

[#2544](../cpu.md#vi-compare-wakeup-from-an-idle-branch) passed all
seven arms on an original NTSC SummerCart64 direct scope and on both
dispatches in a separate unselected boot. The unselected ROM ran #2544
before and after #1585, #1441, #3 and #1517. The holdouts produced their
expected verdicts. The complete #2544 dispatch took 143.368 and
144.455 ms, including overlay load and cleanup.

The launch was 263 Count after the line-208 bracket closed in every
arm. The 30–31 Count brackets enclose the CURRENT transition. VI
arrival was 2,995–3,001 Count after the last-old opening for idle
and 2,990–3,000 for active. There were valid interrupts with either
BD state. Every deliberate IP7 control arrived three Count after its
programmed deadline. The guest verdict uses the absolute arrivals and
the observed brackets. Field-to-field spacing is diagnostic.

On the same scoped ROM, Mupen pure interpreter `2b6a6c06` missed one
idle wakeup. The watchdog recovered it with both IP2 and IP7 set and
MI.VI pending. The active controls passed. `61b9467f` passed every
arm with the same paraLLEl-RSP and Angrylion builds. In the affected
field the original core reached the handler at 4,130 Count from the
last-old opening and the fixed core at 2,999.

The request SHA-256 is
`cfe8446523c7d3eede04607b6346c9843937e4f953cc2a404647041e749298cd`.
The ROMs, packets and native identities are under
`Accu64Validation/runs/vi-compare-idle-wakeup-cfe8446523c7-scoped/`.

## SWR1 phase-controlled late local data

[#2844](../rsp.md#swr1-length-retirement-before-local-sp-dma-publication)
uses RI_REFRESH.BANK as its physical timing reference and keeps the
original compact length check. The preliminary slot-44 captures
for source `0x3e0000` differed between actual release openings of
two and three Count after the nominal gate. Matching the nominal gate
and BANK label alone left both openings in play. A poll-alignment
scout still missed the requested opening. The qualified worker
approaches the deadline and uses a three-clock Count pair to choose
one warmed lead-in to the original release stamp and SP_STATUS store.

The lead-in fixes the release half and selects both openings
independently for each BANK polarity. The narrow slot-44 tap for
`0x3e0000` differed between forward and reverse runs at gate +3.
The slot-52 tap for `0x1e0000` differed at gate +2, and slot 48
differed at gate +3. The closest passing and failing visits shared
the requested opening, BANK,
release and marker apertures. The outer loads exercise slots 40 and
48 for `0x3e0000` and slots 40 and 56 for `0x1e0000`. These
brackets come from separate transfers for each load. Each pair uses
an independent untapped marker and the dry and slot-24 length
controls at the same nominal gate, source and BANK. The ROM verifies
the actual launch openings, overlapping release and marker-referred
offer apertures, and final payload. BUSY contributes its own witness.

On the original NTSC Expansion Pak with direct boot and a neutral
seed, both cold profiles passed all 960 visits. Default passed all
180 visits twice on one warm boot, in 157 and 159 ms, with the
#2494 parameter 1 and #2856 Default holdouts passing between them.
All 64 isolated late word reads and all 32 untapped marker visits
passed across the four SWR1 runs.

The two pinned Mupen pure interpreters (`10d7810d` and `e8b37d0a`)
matched one another on the same three scoped ROMs. Both still read
the old word from `0x3e0000` at slot 48 in two forward cohorts, one
reverse cohort, and one Default cohort. The release and offer guards
passed. The native Default runs also flagged two original slot-24
length rows, while each native full run flagged only the new late
word check.

The request SHA-256 is
`9e999ca184623625f2d53659a99b2ead6910079b6c28c5f82e14523d34414cf4`.
The forward ROM SHA-256 is
`450cc08454c9c7c450c2d8fa7869d7e6f819c5ae2b114a85a60749e8e63c62aa`.
The scoped receipts, controlled misses, ROMs and native identities
are under `Accu64Validation/runs/sp-late-local-word-taps-9e999ca18462-scoped/`.

## IP71 cached CPU timer entry

[#2875](../cpu.md#cached-countcompare-interrupt-entry) passed 44 arms
on the original NTSC Expansion Pak console across one direct cold
scope and three dispatches in a separate unselected boot. The warm
boot included a reverse-order sweep. The two Default dispatches took
46.577 and 44.824 ms, and the reverse sweep took 44.501 ms, including
overlay load and cleanup. Both #2544 runs and the #1585, #1441, #3
and #1517 holdouts produced their expected outcomes.

The physical phase reference is free-running CPU Count. The copied
worker takes two three-clock Count pairs and arms Compare 256 or 257
Count ticks after its first pair. It verifies the selected launch
half and a 26-clock lead-in between the second readings of the pairs,
plus the selected pad. The initial scout measured a fixed 24-clock
lead-in plus pad against the draft 22-clock check. It also exposed a
two-clock change in the match distance when the initial Count half
varied and the unshifted launch stamp was on the first half.
The qualified worker adds a Count tick to the Compare deadline in
that case. Each requested half and shift now selects a fixed match
distance in the range 480–483 CPU clocks from loop entry.

Each measured CPU timer entry reached the vector stamp exactly three
Count ticks after Compare, with only IP7 pending. Each requested
starting half covered every slot of its loop. The match slot is the
CPU-clock distance from loop entry to Compare modulo the loop period.

| Loop | Match slot | Saved EPC | BD | Register work |
| --- | ---: | --- | ---: | --- |
| Idle | 0 | Branch | 1 | 0 |
| Idle | 1 | Branch | 0 | 0 |
| Active | 0 | Branch | 0 | 161 or 162, from the programmed match distance |
| Active | 1 | Branch | 1 | 161 |
| Active | 2 | Increment | 0 | 161 |

The active work grade is the integer quotient of the CPU-clock match
distance divided by three, plus one. The four deliberate recovery
arms entered at public CURRENT 300 with both IP2 and IP7 pending
and cleared both before returning. No recovery was used for any of the
40 IP7 timing arms.

On the same scored ROM the pinned ares `f8337959` and Mupen pure
interpreter `10d7810d` completed the sweep and the recovery. They
matched the requested Compare coordinates and both reported saved
frame mismatches. Ares stamped every timer entry four Count after
Compare and inverted the original hardware's two idle BD outcomes.
Mupen stamped entries four or five Count after Compare, reported BD
clear throughout, and saved the increment PC in every active arm.

The selected ROM SHA-256 is
`ff965d0e2122fab05defa67ad4b4e82e62e3c174931882140cac308b95568bb8`.
The addressed request SHA-256 is
`ba31a873335169110cb56dd2f3dbe70309922cbba9104dfda47b70cc23b34eb2`.
The packets and reproducible ROMs are under
`Accu64Validation/runs/cpu-ip7-cached-entry-ba31a8733351-scoped/`.

## VSI1 stopped VI interrupt latch

[VSI1](../cpu.md#stopped-vi-interrupt-latch) and
[SWR1](../rsp.md#swr1-length-retirement-before-local-sp-dma-publication)
were scoped on an original NTSC N64 with Expansion Pak, SummerCart64
direct boot, and the identified-read controller receiver. The ROMs,
raw packets, USB receipts and native replay identities are retained
under `Accu64Validation/runs/stopped-vi-no-phantom-interrupt-12502d1f/`.

Both VSI1 cold orders complete all four visits. The quiet arms leave
raw MI at zero and Cause.IP2 clear at the opening, middle, end and
post-ACK observations. The quiet holds last 2,742,348–2,742,371
Count. The live arm observes MI `[0, 8, 8, 0]` with the same
asserted and cleared states on Cause.IP2. Each packet retains the
62-to-64 opening beam bracket and the live arm's 192-to-194 bracket.
Refresh remains enabled with the same programmed settings.

Both SWR1 cold orders complete all 936 visits with idle raw MI zero
and raw MI/ACK `(1, 0)` in every visit. The archived version-2 cold
profiles and cold Default likewise use CONTROL zero, V_SYNC 525 and
V_INTR 1023 and return `(1, 0)` in every visit.

On the unselected ROM, targeted USB Default #2845 and parameter 1
pass in 304.144 and 282.588 ms from dispatch to the test-end marker.
Both #2844 Default runs in that boot give timing matches across all
156 visits. The SWB1 #2494 parameter-1 and VCS1 #1585 Default
controls also give timing matches.

The archived Mupen64Plus `mmix` build on the new forward VSI1 ROM
raises MI.VI and Cause.IP2 during the V_SYNC-zero hold. Both stay
asserted through the end of the hold and clear after acknowledgement.
The V_SYNC-525 quiet arms and the live comparator control pass.
On the new forward SWR1 ROM, this build returns `(1, 0)` in all
936 visits and fails four split observations with `SWR_BAD_ORDER`.
The older `mmix-RF` capture from the handoff returned `(9, 8)`
in all 936 visits while the version-2 ROM passed.

The addressed handoff SHA-256 is
`854d6faf96910a94f65f585c589f022bdf7fe606b51ce91e6176b0cdf529af29`.

## RRE1 RI read service and BANK edge cadence

[RRE1](../cpu.md#ri-register-read-cost-versus-bank-edge-intervals) passes
on two independent direct SummerCart64 cold boots. Each completes
120 read-timing visits, 96 consecutive BANK edges at each H_SYNC and
84 independent collision visits. The exact ROM SHA-256 is
`2a80a217554037c06d366aa96e39523ad12950f7522c47de62139dfda5a0c494`.
The packet SHA-256 values are
`dbf47db98ca7e5363adaa7c558492c3a0e04e4d00cea4a8e552c41d5c3abbd55`
and `b2868cd43f6a62a5ccf09e011c32ba30b2c8267be36ea2c95e55eadbfbccb97f`.

The fixed load PCs are `0x801ea1a0` and `0x801ea1ac`. The
resident line sits at `0x801eb400`. The Count triplets retain both
opening halves and the warmed I- and D-cache tags. The rows give
these CPU-clock intervals.

| Uncached reads in the six-slot body | Separated ANDs | Adjacent ANDs |
| --- | ---: | ---: |
| Zero, two resident loads | 8 | 10 |
| One RI_REFRESH or RI_SELECT | 29–30 | 31–32 |
| Two RI_REFRESH or RI_SELECT | 50–51 | 52–53 |

One replacement adds 21–22 CPU clocks against a matched resident
control. In 104 one-port and 102 two-port comparisons of
RI_REFRESH against RI_SELECT, the durations are identical at the
same Count half, CPU-clock phase and overlapping BANK age.
The one-port adjacent-use contrast is two clocks for the two
consumers. The two-read adjacent contrast is two to three clocks.
The original SRU1 loop's last-zero-opening to first-one-close
width is 30 Count in 215 visits, 31 in 11 and 32 in 14. The
dense raw observer records both constant-state pairs and both
transition directions. At normal H_SYNC its constant-state pairs
take 31–32 Count and its transition pairs take 31–33. At the
short H_SYNC the transition pairs extend to 34 Count.

At H_SYNC 3093, 170 of 190 opposite-direction intervals span
one nominal line and 20 span two. The two-line brackets span
5,917–5,987 Count. Twenty of 94 rising-to-rising intervals span
three lines at 8,893–8,976 Count, with the same three-line count
for falling edges. At H_SYNC 2047 with LEAP fixed, 180 opposite
intervals span one line at 1,924–2,016 Count, nine span two lines
and one spans three. The change in the dominant interval follows
the horizontal total. Potential update times can pass without an
observed change of BANK.

Across 84 phase-matched load/sham comparisons, 82 later
confirmations see a change in both visitors. At the programmed
−16 Count slot, two shot loads on boot B retain the old BANK
through their later confirmation, once in each direction. Each
matched sham sees a change. The unmatched refresh history and
the naturally occurring two-line gaps limit attribution of
those outcomes to the read itself. The collision cut remains
diagnostic and retains both actual load apertures.

This historical ROM also required a longer-than-one-line witness
in the normal setting. The current grade checks each absolute
read cost, every available phase-matched load-use contrast, the
SRU1 poll width, and each opposite-direction line interval.
The frequency of longer intervals remains diagnostic.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Both references complete the 120 timed bodies with valid Count,
data and cache-tag witnesses and both flag the stationary BANK.
The unanchored absolute body timings are 28/29 and 48/48 CPU
clocks for one and two RI loads in ares, and 8/9 and 8/8 in
Mupen. The resident pair is 8/10 in both.

The integrated ROM is `7b869e3fe078d65a24cb14a343fc4cd70d1c54e68c311b3fab78a18f2adbd776`.
Cold Default, same-boot warm `ALL` and `SHUFFLE 1` each report
1,366 rows with 252 expected skips and timing matches for #1579
and #1588. Targeted `RUN 1588` takes 61.52 ms including overlay
load and cleanup, with 57.91 ms measured by guest Count. The host
suite runs 170 checks with nine optional skips.

Exact main `7a282220` ran in the same lease with 1,365 rows and
252 expected skips per batch. The candidate's warm #1556 sample
of 43 Count compares with 44 and 45 Count in the exact-main cold
and warm runs. Warm #1573 is 799 Count against the lower limit of
800. The [previous MWF1 baseline](rdp-raster.md#mwf1-mixed-cpu-walk-with-frozen-and-live-graphics-service)
recorded 795 Count
in shuffled #1573. The #1556 and #1573 sampler templates are
byte-identical on both ROMs. Outside those templates their overlays
differ in relocated boot-state reads. The candidate shuffle's #817
result of 70 Count and #1443 deviation of −2 Count are within the
previously reproduced excursions of 75 and −3 respectively.
The [MDU1 original-console checks](cpu.md#mdu1-vr4300-multiply-and-divide-timing)
retain the matching main evidence. Both ROMs use PI payload base
`0x69000`. The archived comparison retains all suite observations
and preserves the existing timing ranges.

The addressed handoff SHA-256 is
`0a64486c847f635183fcd06257b863f9fae1932e6d495b341eeb539b9768830f`.

## RBS1 read-only RI bank status

Two independent direct SummerCart64 cold boots of scope
`29275a0d8fc63d7a994f93694606dd1e31b76bea703c10367bf740b1fa107100`
pass all 96 primary #1595 visits and resolve all 48 BANK-edge
visits per boot. The first-device identification is TYPE
`B4190010`, manufacturer `00000500`, device ID zero and
AddressSelect zero, with 8 MiB installed. Scanout is stopped at
H_SYNC 3093 and refresh remains enabled. The guest body and setup
take about 31 ms. [Fixture design and raw decoder](../refresh.md#read-only-ri-bank-status)

For each boot, all 32 same-value stores set `0x100` for targets
in the `0x0d7000` region or `0x200` for targets in the
`0x1d7000` region. The low status byte stays at `0xff` in every
sample with either seeded word. All 64 load and sham visits leave the raw
word unchanged. All eight stores displaced by `0x800` lose
their set bit on rereading the anchor, and the other 24 retain it.

| Separate BANK cut | Store-set bit, per boot | Matched store-minus-load reread |
| --- | --- | --- |
| Unchanged-BANK sham | Retained 8/8 | −1…+1 Count |
| One observed flip | Cleared 4/8, on rising BANK at `0x0d7000` or falling BANK at `0x1d7000` | +9…+10 Count |
| Two observed flips | Cleared 8/8 | +9…+10 Count |

The signed column uses pairs whose actual apertures intersect
both relative to the preparation edge and relative to the last
observed edge. The one-flip and two-flip columns have 2/3 and
3/1 such pairs on boots A/B. Store visits reach their first
subsequent observed flip about 2980 Count after preparation.
Some load visits observe their first flip about 11900 Count after
preparation. The packet keeps those longer gaps. It establishes
the state exposed at the observed cuts and leaves the number of
intervening refreshes and sensed-row retention unresolved.

Selected references under lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`
complete the 96 primary functional visits and report zero for
all 288 status samples. Both fail the store-set grade. Ares
observes all 48 BANK apertures with −1…0 Count of post-edge
store-minus-load difference. Mupen times out on all 48 BANK
visits. The physical and reference packets, decoder, exact ROMs
and ELF are retained in the qualification archive keyed by the
scope hash above.

The integrated ROM
`006481aa67748de36d548e72a83940039b866cb63e735e4319c9557e76da45ec`
passes #1595 in both cold Default and warm `ALL` on two boots.
Both cold batches have 1,373 rows, 253 expected skips and zero
unexpected results. The second warm batch has only the existing
#1443 PI timing flag (−2 Count, versus −3 in the prior qualification
of exact main's code). The same-lease exact-main comparison
reproduces #822 and #1228 timing flags, and archived main runs
include the #817 timing range.

The first warm batch also flagged #1508's data sample mask
`0x100`. #1508 passes in the other three candidate batches,
both exact-main full batches, and 24 targeted exact-main runs.
Its overlay differs by one byte of the descriptor's relocated
metadata pointer. The sampler and RSP image have identical
bytes and addresses. The original warm flag remains in the
qualification transcript.

The addressed handoff SHA-256 is
`7c02eb264173653d73d8663b277f35e940dc17c22c9957fa83aa4f7f511fa823`.

### Progressive BANK restore in RBS1

Two independent NTSC SummerCart64 direct boots of the extended ROM
`bb1711968be9dd8e8bfe5fe48c02bb040ca8dd0b49d2a33c2c36255e5e601424`
passed all 80 progressive visits and retained all 96 stopped primary
visits and 48 stopped BANK-edge visits per boot. Both reported
8 MiB and the NEC TYPE `0xb4190010`, maker `0x500`, device ID zero
and AddressSelect zero. The compact cold and warm rows each passed all
16 progressive visits alongside the stopped controls. The warm
#2427, #2455, #1470, #1471 and #1473 holdouts also passed.

The actual timing reference was the last old and first new RI BANK read.
Direct VI_CURRENT reads placed both ends of the timed window inside the
programmed field. H_START stayed closed and VI_ORIGIN stayed at
`0x601dc0`. The restored bank's bit cleared by the first sample after
BANK changed. Its status-read aperture began 4–7 Count and closed
16–19 Count after the upper edge stamp. The parity effect was the same
with V empty and passing. Two confirmed flips cleared either bit.
The extended packets recorded one- to three-line intervals between
BANK transitions, with at most 34 Count between consecutive polling
observations. The initial scout retained seven longer intervals that
its one-line trial check rejected. The final scorer checks continuous
polling and parity through those intervals.

| Successor comparison across both extended boots | Matched pairs | Observed Count |
| --- | ---: | ---: |
| Primed-page read duration | 32 | 18–19 |
| Different-page read duration after the matched store | 32 | 22–25 |
| Different page minus primed page | 32 | +3…+6 |
| Different-page store minus sham, dirty bit still set | 24 | +1…+3 |
| Different-page store minus sham, dirty bit clear | 24 | −1…+1 |

The primed-page read remained faster after a matching first transition
and after two transitions in both vertical modes. That timing is
consistent with the primed row remaining available after restoration.
The small different-page contrasts are reported separately from
the scored primed-page contrast. They include the CPU read and the
aperture's Count rounding.

Pinned ares at `f83379592069eb54fecc2df6b775b9c52273051f`
also passed all 80 visits on the exact scored extended ROM.

[Fixture and decoder](../refresh.md#progressive-bank-restore)

The addressed request SHA-256 is
`c44090a961392242cd6d8d256f67b9b5c18e1b566454d92d6baf9dabde47abd1`.
The exact ROMs, raw packets, relay timing, phase and address evidence,
and emulator comparison are retained in the TAS-Mini validation archive
at `Accu64Validation/runs/ri-progressive-bank-restore-c44090a96139-scoped/`.

## RBS2 RI bank status across CPU and SP

[RBS2](../refresh.md#cpusp-handoff) passes all 104 visits on both
independent direct SummerCart64 NTSC Expansion Pak cold boots.
The addressed request SHA-256 is
`b88b81895965b98ee6168666c2fdb120d904dbda35a8c7c4272f76f277115df5`.
The scoped ROM SHA-256 is
`dd03916f2ca820e13a9911eadccaeda87359752a38718adae2bea897e06cb11b`.
The raw packets are
`52fbae4d00f818db01f32debbd727e6dff1685e192759b0a2ea8c64ebb98b807`
and `6a1c145af89dd7ab430f49ee65e669f5a2e3ffb72b09e15d60feaadecc80302c`.

Both recorded selectors expose the qualified NEC type and maker
with AddressSelect zero. On each boot the 72 handoff and control
visits stay within their initial BANK phases. The first and second
requests open +514…516 and +1090…1092 Count from the upper edge
stamp. Both writer types set the target bit, and the two directions
give the same placement-dependent outcome.

| Second address | Dirty bit after the read across both boots |
| --- | --- |
| Same row | Retained 16/16 |
| +0x800, another row in the same bank | Cleared 16/16 |
| +0x100000, another bank | Retained 16/16 |

The read-only controls keep the target bit clear. The parked
controls retain the CPU store-set bit and keep the target clear
when the SP writer is parked. The guarded same-value DMA payloads,
CPU values and completion witnesses pass throughout.

Each boot has 31 adjacent observed edge brackets at 2940–3014
Count and one longer interval. Each bank half and final BANK
phase is covered by the adjacent brackets on both boots. The
`0x400` and `0x1000` bits clear on a rising BANK observation,
and `0x800` and `0x2000` clear on a falling observation.
Long gaps remain recorded as observed cuts with an unresolved
number of intervening refreshes.

At +0x800 the paired second-request duration is +1…+2 Count
for a CPU read after an SP write versus after an SP read. It is
−1…0 Count for an SP read after a CPU store versus after a CPU
read. Both comparisons include SYNC and the SP_BUSY witness.
The guest grades the status transitions. The raw Count brackets
leave the individual device retry interval open.

The sealed ares under lock
`a6c6bf721e37e3015c22c6c42b88d17190628a3d52f5a7c4e51337708263bf1a`
passes all 104 visits on the same scoped ROM. Selected Mupen
times out at initial BANK alignment in all 104 visits.

The initial cumulative ROM reports all 104 RBS2 visits in cold
Default and warm ALL. Both batches uncover a #1576 drain
bracket outside the existing timing band. Its first autonomous
visit reaches the first busy and final drain observations near
154,000 and 308,000 Count, respectively, in both batches.
The short live trace moved from `0x801388c0` in the previously
qualified LCP5 build to `0x801388d0`. The warm batch also misses
row 128 in one #1045 visit with matching settled data and guards.
Exact main `396f0164` passes both tests in the same console lease
in cold Default and warm ALL. The repair pins the #1576 live
trace at its qualified D-cache indices and stores #1045's
observation after its closing Count stamp.

The repaired integrated ROM SHA-256 is
`8a081a5d620f8ec843dbb74c3bed5f899084179d746d7423a5276402e0692b5b`.
Cold Default and same-boot warm ALL each report 1,395 rows,
256 expected skips, and zero failures. The #1576 drain and
all #1045 ownership samples pass with their original checks.
Four focused runs of each pass, along with the original #1044
control. After RBS1 passes its 96 handoff and 48 edge visits,
reordered RBS2 passes all 104 visits. It takes 39.17 ms including
overlay load and cleanup, with 36.71 ms inside the guest sampler
and its setup. The original-console runs use direct SummerCart64
boot on the NTSC console with an Expansion Pak, the pinned SDK,
four neutral controllers, and an isolated 4 Kbit EEPROM image.

## Automatic RI refresh with zero vertical total

Accu64 #2418 ran on two independent direct SummerCart64 cold
boots of the NTSC console under scope ROM
`4739d8a311500a46ab3158033bea503cad930354d5c0e95b295d46a423b9fb42`.
Both boots recorded V_TOTAL zero at ELF entry and at test entry.
Every visit collected 17 BANK transitions with VI_CONTROL zero
and automatic RI refresh enabled. The register echoes confirmed
each requested V_TOTAL and matched H_TOTAL and LEAP. Cleanup
restored the inherited VI registers. The preceding cartridge
`8a716d9671eca6e55db0d7c43c0542969790947dd2e3d0aecea8c1ae1dcf5a95`
also reports a zero ELF-entry vertical total in #124 and #183
alongside completed timing rows for #32–35.

| H_TOTAL | V_TOTAL 0 shortest gap | V_TOTAL 525 shortest gap |
| ---: | ---: | ---: |
| 1023 | 936…1,017 | 936…1,017 |
| 3093 | 2,936…3,018 | 2,936…3,018 |

Values are the pooled endpoints of the shortest consecutive BANK
gap in each reciprocal visit, in CP0 Count. The zero-minus-525
shortest-gap brackets include zero in all eight comparisons. At
3093, both vertical settings also saw gaps around 11,875…11,957
Count. Those gaps motivate the 400 µs per-edge cutoff at 3093.
The 1023 runs use the cache-timing guard's 200 µs cutoff. A scout
using 200 µs at 3093 retained 9–12 changes before timing out.
The observations establish continued BANK progress with V_TOTAL
zero and distinguish the two horizontal rates. They leave fine
differences inside the polling brackets unresolved.

Under reference lock
`e0b6a88e50c1758d246683c20e09bfc89a42af8ca7ffe9c86ac8e5168d4af9d0`,
ares completed all 17 observations on each V_TOTAL 525 arm and
returned zero transitions on each V_TOTAL 0 arm. Mupen returned
zero transitions on all eight arms. Both used the exact cold
cartridge and the normal reference components.

| Cold boot | RAW 2418 SHA-256 |
| --- | --- |
| A | `49dd56bbb21cdf6c4784f479818f6f3a71d41bda0b9c325a80132c070e6456e1` |
| B | `9e5fb39be1852cbfbe50442ec2a1ef580f472507255da5ffd2fff6257860ecd7` |

The integrated candidate
`519635bc268307dc401dfd9a14fd349f4e0d297b0475d3d4781728943e54b25c`
passed cold Default, warm ALL and SHUFFLE 1. Each batch had
1,385 rows and matched all 1,384 existing outcomes from the
qualified main baseline. The guarded #2418 run took 13.7 ms.
The integrated cold, warm and targeted packets all record zero
at ELF entry and 525 at test entry.

The archive indexed by the RVZ1 ROM hash retains the exact boots,
native component receipts and signed gap comparisons.
[Fixture and decoder](../refresh.md#automatic-refresh-with-zero-vertical-total)

## RFH1 cache refills before the first VI field

Two direct NTSC SummerCart64 cold boots passed all 1,728 visits
of #2467. The first profile inherits V_TOTAL 0 and LEAP 0 with
H_SYNC 2047. Its before and after VI_CURRENT reads are zero. The
fixture leaves automatic RI refresh enabled and retains the original
refresh word apart from live BANK changes. It runs for about 745 ms
by guest Count and requires an inherited zero vertical total, so
the scope is selected for cold boot. [Fixture and decoder](../refresh.md#cpu-demand-across-a-pre-field-bank-edge)

The two boots have 1,691 and 1,687 visits with a witnessed transition
in the immediately following nominal period. The remaining 37 and 41
retain projected phase intervals and raw later BANK observations.
There are 1,675 corresponding cross-boot visits with intersecting opening
brackets. Adjacent pre-launch poll brackets for H_SYNC 2047 have
a shared interval of 1,949…1,990 Count with V_TOTAL 0 and
1,949…1,989 with V_TOTAL 525. At 3093, both intervals are
2,957…2,996. Less frequent samples span
multiple nominal periods and are retained in the packets.

The table gives +144 late baselines and the largest observed
intervals at the edge, pooled across polarity and reciprocal visits.
Instruction timings run from the launch stamp to the first stamp on
the branch target. Data timings run from the stamp immediately before
the cached load to the stamp after dependent use.

| H_SYNC | V_TOTAL | Instruction late | Instruction peak | Data late | Data peak | VI_CURRENT late / peak |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2047 | 0 | 27 | 68 | 22–23 | 62 | 13 / 15 |
| 2047 | 525 | 27 | 67 | 22–23 | 63 | 13 / 15 |
| 3093 | 0 | 27 | 68 | 22–23 | 63 | 12–13 / 15 |
| 3093 | 525 | 27 | 68 | 22 | 63 | 12–13 / 15 |

The fully cached control is five Count from launch to close.
At H_SYNC 2047 and V_TOTAL 0, the first delayed instruction samples
appear at programmed −28…−26. The reconstructed opening intervals
span −23…+9 Count across those samples. For the data demand the first
delayed samples are at programmed −30…−26, with opening endpoints
−15…+12. Both kinds can also be delayed when the opening is wholly
after the estimated BANK edge. One repeated falling-edge instruction
arm opens at +3…+34 and +3…+33 and takes 42 and 43 Count. Its data
sibling at a different offset opens at +4…+30 and +8…+30 and takes
43 and 39 Count. These post-edge openings establish that newly
issuing requests also encounter delay. The first delayed samples
straddle the marker. Whether refresh also delays an already admitted
read remains open because the grant itself is unobserved.

Under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`,
Ares synchronizes all 864 V_TOTAL 525 visits. Its instruction
refill takes 23 Count throughout and its data refill 22–25. The
864 V_TOTAL zero visits time out before the first BANK transition.
Mupen reaches that same bounded timeout in all 1,728 visits.

The scoped ROM SHA-256 is
`256d9d5163157fc7d630d9f9db9c2c46135dd43b0cd0bbbbf0ac1d8697e4642d`.
The two physical raw packet hashes are
`8e7bda08e544b2f8dd1fc585229d8bb15e44f90e08ad750e2e696ace28a9f3c0`
and `16d7452bc3648d27d5ac890fc34af1a3d1d6986e4fbd2bf7db63841d9964f9f8`.
The independent RVZ1 cold holdout completes all eight arms and 17
observed transitions per arm. Its packet SHA-256 is
`fc6b90048f14e969eebc581c55cefb74ef3846fa6fe525c67333633b8c2d47a7`.
The exact request
`753c04255c2f62b383841f6d6abb1231ac9c108b6b1b7e4a1f84ce65f8e07881`,
ROMs, ELF, raw packets and phase comparisons are preserved in
`Accu64Validation/runs/256d9d5163157fc7d630d9f9db9c2c46135dd43b0cd0bbbbf0ac1d8697e4642d/`.

The unprofiled ROM
`d0bbbce1ba2daf8d9038f99bda7e0ce2090b83c75c6828ffb4cb4ea523239af8`
passes cold Default and warm `ALL` with 1,444 rows and 258 expected
skips in each batch. All 1,443 inherited verdicts match the
qualified main run. The reordered `2418 2414 2466 1556` replay
passes all four timing rows. Host checks ran 181 tests with ten
optional skips.

## CFR1 clean data refills before the first VI field

Two direct NTSC SummerCart64 cold boots with an Expansion Pak passed
all 1,196 visits per #2467 selector (`0x21` forward and `0x22`
reverse). At H_SYNC 2047 with V_TOTAL zero, both boots verified the
same exact warm and separated quiet results for 406 reciprocal
visits. Each warm total was 88 CPU clocks per line plus one closing
clock. At DPC phase 5 the quiet one-line cold cut took 122 clocks.
The quiet same-row and crossing cuts both took 487 clocks after
four lines. On the fifth cut they took 608 and 616 clocks,
respectively, as the second train entered the next 2 KiB row.
[Fixture and decoder](../refresh.md#clean-cached-load-cadence-before-the-first-vi-field)

The companion 256-line train observed individual first-word returns
at the same demand PCs and instruction cadence as the main train.
At a falling BANK anchor, both schedule coordinates below used DPC
phase 5 and the same Count half. Each cell reports CPU clocks in
forward / reverse order.

| Programmed Count offset from anchor | First LW return from launch | Return gap 32 to 33 | Return gap 33 to 34 | Enclosing 256 lines |
| ---: | ---: | ---: | ---: | ---: |
| 1954 | 35 / 35 | 122 / 122 | 144 / 142 | 31471 / 31469 |
| 1972 | 92 / 94 | 170 / 169 | 121 / 122 | 31553 / 31555 |

The first return shifted by 57 and 59 CPU clocks. The later excess
moved from line 34 to line 33, with the preceding gap growing by 48
and 47 clocks. The enclosing train grew by 82 and 86 clocks.
Across each boot all 1,196 BANK brackets withheld from the clock fit
intersected the fitted projection. Near the transition, actual launch
apertures can overlap multiple outcomes. Their clocks and phase
coordinates are retained as observations. Warm and verified quiet
timings and structural checks contribute to the ROM verdict.

The inherited #2467 parameter-zero RFH1 holdout passed 1,728 visits.
All visit identities, values and statuses matched the archived cold
control, and the final quiet timing values were within its recorded
ranges. The #2418 RVZ1 compact Default holdout passed all eight arms.
The scoped ROMs, receipts, raw packets, reciprocal comparison, and
the phase468 reproducer verification are preserved in
`Accu64Validation/runs/prefield-clean-refill-cadence-df99c5f51cc9-scoped/`.

## VSC1 word-store cadence with VI off

Two independent direct NTSC SummerCart64 cold boots with an Expansion
Pak and four neutral ports passed all 480 #2467 parameter-1 arms.
The compact parameter-2 cold boot passed all 32 priority arms, and
the original parameter-0 RFH1 cold holdout passed all 1,728 arms.
VSC1 inherited H_SYNC 2047, V_TOTAL zero and LEAP zero. Both cache
states used the same store PC and all tag, payload, guard, idle DMA,
and restoration checks passed. [Fixture and capture commands](../refresh.md#word-store-cadence-before-the-first-vi-field)

| Lines | Invalid, early | Dirty, early | Invalid, late | Dirty, late |
| ---: | ---: | ---: | ---: | ---: |
| 32 | 796–797 | 1,122 | 796 | 1,151 |
| 512 | 12,870–12,872 | 18,349–18,350 | 12,884–12,907 | 18,333–18,336 |
| 1,024 | 31,204–31,205 | 36,698 | 31,223–31,257 | 36,711–36,718 |
| 2,048 | 67,931–67,932 | 73,425–73,426 | 67,918–67,919 | 73,409–73,411 |

The values are CP0 Count from the stamp before the first SW to
the one after the loop. The early opening brackets span +132…+161
Count after rising BANK, and the late brackets span +1,027…+1,058.
Both early 32-line arms and the late invalid arm closed before the
next BANK change. The late dirty arm crossed it and took 29 Count
more than the early dirty arm. The SYNC bracket took one Count in
all visits. The closing RI read took 11–53 Count and the subsequent
uncached victim witness took 19–59 Count.

| Initial state and opening | First visible dirty step | Second visible dirty step |
| --- | ---: | ---: |
| Pre-dirtied, early | 53rd line, 73–76 Count | 108th line, 72 Count |
| Pre-dirtied, late | 28th line, 65 Count | 83rd line, 64–69 Count |

These steps are differences between separately launched adjacent
prefixes. Ordinary dirty steps take about 35 Count. The scored
windows include the full transition and allow a delay to move
between neighboring allocations. The two hardware openings
separate the initial refresh wait from the steady spacing of
55 dirty allocations. After line 512 both streams evict their
own earlier stores. The 1,024-to-2,048 increments across both
states and launches span 36,661–36,728 Count. From 512 to 2,048,
the paired dirty-minus-invalid offset grew by 14–62 Count and
remained about 5,500 Count.

Pinned ares `91578fbf530d7733cf3fe964cf5e1e23cabe1a92` and
Mupen `4f78aa8703cace0738144b2ffffb28f66c855b77` each completed
all 480 arms and failed only timing. Their 512-line initially
invalid streams took 2,164–2,184 and 2,399–2,423 Count more than
the matched hardware visits. With pre-dirtied aliases the
corresponding excesses were 14–21 and 9–18 Count. Both engines
reported 55 allocations between visible dirty steps and comparable
1,024-to-2,048 growth. Their visible prefix steps were one line
earlier at both programmed launches. The BANK bracket is about one
dirty allocation wide, so the one-line shift retains phase
uncertainty.

The scope ROM SHA-256 is
`7b3211265df9797e7e854c956f2eeddc0a4ff34a19ba63c6751400175c5a4dd6`.
Its original-console packet hashes are
`ee8f11a867b858d7441d44398094c2e283d7e9dfcc865c2b8cfb2b4b5e210285`
and `bdbc7e827221f715136d56a8fed4e09fc82c703250c0903286f40959840c3efd`.
The archive under release ROM hash
`f5c7ca247a6332794774badb04fa8cce22a8d0c0c244e0b6f8161d27ac5f8cf5`
retains the scoped ROMs, raw packets, console transcripts and
native capture manifests.

## CPW1 posting from cartridge opcode fetches

Two direct NTSC calibration boots and two scored direct NTSC
SummerCart64 boots each retain 288 full visits. Their corresponding
caller opening brackets all intersect, and the absolute and signed
Count intervals reproduce exactly. Each scored boot has 144
store-minus-NOP comparisons, 72 issuer interactions and 96 NOP
length contrasts. The compact two-phase Default case takes
80.335 ms from USB dispatch through test completion.
[Fixture and decoder](../memory-map.md#posted-sp-words-from-cached-and-cartridge-opcode-issuers)

The SummerCart64 is firmware v2.20.2, with signature `53437632`,
reported version `00020014` and revision `00000002`. The unchanged
PI Domain 1 registers LAT/PWD/PGS/RLS are `40 12 07 03` in hex,
and Domain 2 is `ff ff 00 03`. The six aligned body entries in
the qualified ROM start at offset `0x3c7e00` and are separated
by `0x400` bytes. The first cartridge entry executes at
`0xb03c7e00`. The cached copy executes at `0x801a6400`.
The two calibration boots use an offset one 1 KiB slot earlier,
with the same Count observations. The ROM header, actual entries
and both PI snapshots are available in each packet.

The absolute NOP issue spans for lengths 1, 5 and 8 are 216, 648
and 972 Count on cartridge, and 1, 3 and 4–5 Count in cached
RDRAM. The observed cartridge NOP slope is 108 Count per added
instruction. This table pairs each store arm with its own
same-length sham and retains half-rate Count units.

| Destination and issuer | Stores | Issue excess | Ordered LW excess | Total excess through read return |
| --- | ---: | ---: | ---: | ---: |
| DMEM, cached RDRAM | 1 | 0 | +2…+3 | +2…+3 |
| DMEM, cached RDRAM | 5 | 0…+1 | +20…+21 | +21…+22 |
| DMEM, cached RDRAM | 8 | +15…+16 | +20…+21 | +35…+36 |
| IMEM, cached RDRAM | 1 | 0 | +4…+5 | +4…+5 |
| IMEM, cached RDRAM | 5 | 0…+1 | +22…+24 | +23…+24 |
| IMEM, cached RDRAM | 8 | +15…+16 | +22…+23 | +37…+38 |
| DMEM or IMEM, cartridge | 1 | +2 | +1 | +3 |
| DMEM or IMEM, cartridge | 5 | +8 | +1 | +9 |
| DMEM or IMEM, cartridge | 8 | +12…+13 | 0…+2 | +13…+14 |

At eight DMEM stores the signed cartridge-minus-cached interaction
through read return is −23…−21 Count, and for IMEM it is −25…−24.
The slow opcode stream leaves little excess in the final ordered
read window. The phase-matched differences characterize CPU-visible
posting under this cadence. Individual uncached fetch ordering and
the time each store becomes externally visible remain unresolved.

Under reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`,
Ares retains all 288 phase-matched openings and exact scratch data.
Its cartridge NOP issue slope adds 542 Count over four instructions
and 948–949 over seven, and all store-minus-NOP intervals are zero
on both issuers. Mupen completes all payload checks with a static
RI bank. Its raw cartridge NOP differences are +2 Count over four
instructions and +3…+4 over seven, with zero store excess. Both
emulator packets record the inherited domain settings and leave
the hardware-specific cartridge bands inactive.

An initial scout reported an address error on the cached control's
unaligned prefill. An aligned last-word address repaired that setup.
The next scout stalled in the scorer's crossed-issuer index. A
temporary trace recorded every returned arm and revealed the
out-of-range index in the subsequent pairing. Selecting the other
issuer by its actual group offset repaired the scorer. The traced
packet shows the expected extra PI interrupt from the USB markers
after the trial. Its timing intervals match the uninstrumented
calibration and qualification packets.

The unchanged SWB1 and PSW1 holdouts pass 1,536 and 792 visits
on the same build. Cold Default and warm ALL each report 1,448
rows with 258 expected skips. All 1,447 inherited verdicts match
current main. The reordered `2471 2470 2468 2469` replay passes all
four timing rows. Host validation ran 181 tests with ten optional
skips.

The scoped ROM SHA-256 is
`2db44be51e5548a85b963d784bdd1fc1b79328655bfeab85e00906cf89b86f7f`.
The scored cold packet hashes are
`d51aff9fdfe048cb91e56c8669fe4cfbfe93aeafe553dc9e4f26343214b925fd`
and `a59f33bdc63fbcfe410331c8d4a5972d65df8dce460d080edbc8673e794c8ec7`.
The exact ROMs, ELF, decoder, packets and signed comparisons address
request SHA-256
`6806cda5e4b3cdd4445b83678d884030e77a5c4e900880ab3871b5c235c8457e`
and are archived at
`Accu64Validation/runs/2db44be51e5548a85b963d784bdd1fc1b79328655bfeab85e00906cf89b86f7f/`.

## CDS1 cartridge opcode fetch, data read and IMEM store

CDS1 #2471/0x02 and /0x03 each passed 432 visits on original
NTSC Expansion Pak direct SummerCart64 2.20.2 boots. Both orders
reproduce the exact enclosing clocks and all interior Count
intervals with intersecting BANK opening brackets. The caller
opens 544–547 Count after the upper rising BANK bracket. It
closes and samples RI inside the first quiet interval.

| Body | ALU | LW only | SW only | LW and SW |
| --- | ---: | ---: | ---: | ---: |
| Single shared group | 1,730 | 1,943 | 1,733 | 1,946 |
| Three unrolled groups | 3,674 | 4,313 | 3,683 | 4,322 |
| Two trips with a taken BNEZ | 3,890 | 4,316 | 3,896 | 4,322 |

The table gives CPU clocks for direct and prewarmed mapped
entry at phases 0 and 3. Phases 1 and 4 subtract one clock.
Phases 2 and 5 add one. The elapsed LW cost is 213 CPU clocks
per group, and the SW cost is three. The signed interaction
is zero for both SW placements and both lengths, and for the
adjacent taken loop. The load-dependent store matches the
independent store at both spacings. The three-group run adds
1,944 clocks from nine extra fetch slots, plus twice the
individual operation costs. This length difference leaves the
final group's Count interval unchanged at a matched opening.

In the initial reciprocal pair, the first mapped call after
each TLB write took three additional clocks. Reversing the
phase order moved that excess from phase 0 to phase 5. Its
earliest difference was already present at the first in-body
Count tap. A prewarmed mapping now reproduces the direct
intervals. A TLB write before every cold mapped call reproduces
the additional three clocks at all six openings. The guest
grades the flipped Count half and its resulting interior tap
quantization in the cold route.

Both passive emulator ledgers attribute 243 cartridge data
reads and 583 IMEM stores to the 3,100-instruction cartridge
interval. Their archived Ares and Mupen #1355/0x24 captures
reach calibration 178–187 and 175–184 Count later respectively
than the two original-console controls. The measured CDS1
interaction is zero and the calibration discrepancy remains
open. The first pre-reset Count is a separate comparison.

The scoped ROMs, raw packets, reciprocal comparisons and CPW1
holdouts are in
`Accu64Validation/runs/cart-code-data-local-store-b2173f9fd711-scoped/`.
[Fixture and decoder](../memory-map.md#cartridge-opcode-fetch-with-a-cartridge-data-read-and-imem-store)

## CVS1 VI read and immediate IMEM store

Selectors `0x04` and `0x05` passed 624 visits each on independent direct
NTSC SummerCart64 2.20.2 boots. All 624 reciprocal openings share a BANK
aperture. Both orders reproduce the enclosing clock counts and all
entry, body and return Count intervals. Opening ages were 545–548
Count from the upper BANK stamp. VI_CURRENT was zero at both reads
throughout, with an empty vertical window and the pixel type stopped.
Both original PI domain tuples and the IMEM words were restored.

All six targets have identical phase-specific timings within each
length and issuer, including the mixed CONTROL, V_SYNC, H_SYNC, LEAP
sequence for four pairs. The following are signed CPU clocks. Entries
with three values give phases 0/3, 1/4 and 2/5 respectively.

| Issuer | Pairs | Sham | LW minus sham | Independent SW minus LW | Dependent minus independent SW |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cartridge | 1 | 2594/2593/2595 | +21 | +3 | 0 |
| Cartridge | 4 | 2594/2593/2595 | +84 | +22 | 0 |
| Warm I-cache | 1 | 15 | +22/+21/+21 | 0 | +1 |
| Warm I-cache | 4 | 15 | +88/+87/+86 | +13/+13/+15 | +6/+6/+5 |

The first body entry is physical `0x10546800`, with variants stepping
by `0x600`. Each of the twelve opcodes stays within its 512-byte PI
page. The warmed copy is at `0x801a6400`. Domain 1 uses `40/12/07/03`.
The grade uses exact phase-specific values for the full call, entry,
return and the three signed increments. The firmware gate only applies
to cartridge timing. The initial scout reproduced these values at
physical `0x10546400`. Its preceding failed run reached startup, then
stalled on a truncated scratch jump in the new phase gate. The corrected
runner loads both halves of the scratch address.

Both requested native builds retain all functional and aperture checks
in both orders and fail the in-ROM cached timing grade. Their four-pair
mixed dependent arms are early by the following CPU clock amounts at
matched openings, reported as native minus console.

| Engine | Cartridge | Warm I-cache |
| --- | ---: | ---: |
| Ares `19eafc595f96231a295c315aaa8a1d03d5e59baf` | −16 | −10…−9 |
| Mupen `5428b35472342318b54b5de877f54009b27acb28` | −32…−31 | −37…−36 |

Both engines price the V_SYNC, H_SYNC and LEAP LW below VI_CONTROL
in the warmed control, where there is no cartridge fetch to restart.
The console shows equal cost there. The cartridge measurements also
expose a separate store-train cost. Replacing the independent store
operand with the preceding LW result adds zero time in the post-training
cartridge fixture. The individual service and publication times in
the earlier BCD1 boot aperture remain unresolved.

The #2471 compact and full CPW1 controls repeat all 96 and 288 replay
intervals and readback witnesses at the packed offset `0x52c7c0`.
The 432 forward CDS1 visits retain the exact clocks, all interior
Count intervals, and guards from the archived forward packet.

The exact ROMs, portable decoder, two direct packets, all four native
packets and phase-matched comparisons are in
`Accu64Validation/runs/cart-vi-immediate-store-a4bf5bc3c87f-scoped/`.
The addressed request SHA-256 is
`a4bf5bc3c87fbe2d37407c0d6b078d912c58aa7d1714e1eb2c543f0dfa79275c`.
[Fixture and decoder](../memory-map.md#cartridge-issued-vi-read-followed-by-a-local-store)

## CWM1 cartridge-issued store position

Two direct NTSC SummerCart64 cold boots completed all 312 visits in
forward and reverse order at #2471 selectors `0x06` and `0x07`.
Every reciprocal pair intersects in RI BANK age and agrees in exact
enclosing CPU clocks and all three Count intervals. All measurements
opened 545–548 Count after the upper BANK stamp with beam reads at zero.

The signed store-minus-no-store intervals below use cartridge code and
halted IMEM. Each value is in CPU clocks and holds at all six phases
in both orders.

| Enabled store slots | Four VI loads | Four register moves |
| --- | ---: | ---: |
| First | +6 | +3 |
| Second | +6 | +3 |
| Last | +4 | +4 |
| First two | +12 | +6 |
| First three | +18 | +9 |
| All four | +22 | +13 |
| Last two | +10 | +7 |
| First and third | +12 | +6 |

Removing only the LW after the first store reduces its incremental
cost from 6 to 3 clocks. The first and four-store contrasts repeat
with a DMEM destination and, separately, idle PI_STATUS loads. A
final-slot store has no following data load and adds 4 clocks against
either baseline. That interval still includes the following cartridge
fetch and the closing Count stamp.

The pinned ares and Mupen replays reproduce all functional witnesses
on both ROMs. Both give zero for the first-store interaction with the
following VI load, compared with +3 clocks on the console. The
four-load, four-store contrast is +12 in ares and +13–14 in Mupen.
The ROM grades the inherited CVS1 timing controls and the realized
aperture. The additional mask contrasts are retained without fitted
thresholds.

The exact ROMs, packets, decoders and phase-by-phase comparisons are in
`Accu64Validation/runs/cart-word-store-following-demand-61834e1da8d5-scoped/`.
The addressed request SHA-256 is
`61834e1da8d522dff5e856efef9cb2d724d3f8cefcfa2979513c890ef9d3dac8`.
[Fixture and decoder](../memory-map.md#cartridge-issued-local-store-position-and-following-demand)

## CGT1 PI LAT and the load after an SP store

Both direct NTSC SummerCart64 cold boots completed 504/504 visits
at #2471 selectors `0x08` and `0x09`. Every reciprocal BANK aperture
intersects, with all entry, body and return Count intervals and
exact enclosing CPU clocks equal. The DPC-referenced openings were
545–548 Count after the upper BANK stamp. Both beam reads were zero.

The table gives the joint SW/LW cost minus the isolated SW and LW
costs, in CPU clocks. Each pair shows the immediate load and the
load after one NOP. The signed values hold at all six opening phases.

| Following LW | LAT `0x40` | LAT `0x41` | LAT `0x42` |
| --- | ---: | ---: | ---: |
| VI_CONTROL | +3 / 0 | −3 / −3 | +3 / 0 |
| Disjoint DMEM | +6 / 0 | +3 / −3 | +6 / 0 |
| MI_VERSION | +6 / +3 | +3 / 0 | +6 / +3 |

The isolated early SW adds 3, 6 and 3 clocks at the three LAT
settings. The isolated LW adds three extra clocks at `0x41` for
all three sources. Increasing LAT from `0x40` to `0x42` adds 36
clocks to the phase-matched sham while preserving every interaction
in the table. Moving the LW by one slot removes 6 clocks of the
DMEM interaction and 3 of the MI_VERSION interaction at every
LAT. For VI_CONTROL it removes 3 clocks at `0x40` and `0x42`
and zero at `0x41`.

The tail SW adds 4 clocks immediately before the closing MFC0
and 3 with one NOP at `0x40` and `0x42`. At `0x41` it adds 5
and 6 respectively. The store drain and the individual PI
acquisition edges remain unresolved inside the measured enclosure.

Both pinned native builds pass the functional and phase checks.
Ares gives zero interaction throughout. Mupen ranges from −1
to +1 across the tested sources, gaps and LAT settings. The
new timing contrasts remain observations. The existing CWM1
and CVS1 grades retain their own bounds.

The exact ROMs, packets and phase-matched comparisons are in
`Accu64Validation/runs/cart-sp-turn-gap-lat-3e09ea52ec62-scoped/`.
The addressed request SHA-256 is
`3e09ea52ec628f7159574b8e32cff78248b98ed5fbfb8690af3a76f06b4827b9`.
[Fixture and decoder](../memory-map.md#cartridge-issued-sp-store-with-a-following-load)

## CTP1 persistence across cartridge opcode slots

Both direct NTSC SummerCart64 cold boots completed 768/768 visits
at #2471 selectors `0x0a` and `0x0b`. All reciprocal RI BANK
apertures intersect, and all exact enclosing CPU clocks and
entry, body and return Count intervals agree. The six
DPC-referenced openings were 545–548 Count after the upper BANK
stamp. Both beam taps were zero.

The joint SW/LW timing minus its isolated SW and LW increments
is shown in CPU clocks. Values hold across all six phases.

| LAT | Load | 0 NOPs | 1 NOP | 2 NOPs | 3 NOPs | 4 NOPs |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `0x40` | VI_CONTROL | +3 | 0 | 0 | 0 | 0 |
| `0x40` | MI_VERSION | +6 | +3 | 0 | 0 | 0 |
| `0x40` | DMEM | +6 | 0 | 0 | 0 | 0 |
| `0x41` | VI_CONTROL | −3 | −3 | 0 | 0 | 0 |
| `0x41` | MI_VERSION | +3 | 0 | 0 | 0 | 0 |
| `0x41` | DMEM | +3 | −3 | 0 | 0 | 0 |

Moving the SW and MI_VERSION LW together one opcode later
preserves the gap-one interaction at each LAT. The gap-two
aligned sham shares that translated read offset. The measured
interaction is therefore confined to the first two following
opcode slots for this body. The internal store publication and
PI acquisition edges remain unresolved.

Both pinned native builds pass the functional guards and phase
checks in both orders. Ares gives zero throughout and Mupen
ranges from −1 to +1 clock. The new contrasts are diagnostic.
Reciprocal CGT1 and the CWM1 holdout match their archived
timings and guards. Compact #2471 passes.

The scoped ROMs, raw packets and signed comparisons are in
`Accu64Validation/runs/cart-sp-turn-persistence-b389767b4977-scoped/`.
The addressed request SHA-256 is
`b389767b4977f4e02d4028a6d8eb00d26b60abe8e153c0a1f413ff7ea2144e76`.
[Fixture and decoder](../memory-map.md#persistence-of-the-cartridge-issued-sp-store-interaction)

## CLO1 cartridge load at the cached return

Two original-console scouts and two scored direct-SC64 boots passed
all 1,152 visits apiece at #2471 selectors `0x10` and `0x11`.
Both orders agree on the enclosing CPU clocks, Count intervals and
normalized CLOCK projections. The guarded DPC origin defines the
six openings. On the scored boots they land 593–597 Count after
the rising BANK bracket. Each exterior CLOCK reference opens at
phase four with a 14-Count read bracket. Every reciprocal BANK
aperture intersects.
[Fixture and decoder](../memory-map.md#cartridge-load-at-the-cached-return)

| Placement | VI or CLOCK load cost, even / odd LAT | MI load cost, even / odd LAT |
| --- | --- | --- |
| Original stream | 21 / 24 | 9 / 12 |
| JR delay slot into RAM | 22 / 21 | 11 / 10 |
| Immediately before JR | 21 / 23 | 10 / 12 |
| One instruction between LW and JR | 21 / 24 | 9 / 12 |
| JR delay slot with a cartridge continuation | 21 / 23 | 10 / 12 |

These are exact CPU clocks above the register sham at the same
placement. DMEM adds six clocks to the VI and CLOCK column.
The costs repeat at LAT `0x42/0x43`. The cached arms agree with
the cached original stream in all six phases.

Relative to the original stream, only the direct delay-slot
return moves the normalized CLOCK sample. It moves earlier by
429, 432, 435 and 438 half CPU clocks at LAT `0x40` through
`0x43`, respectively. The cartridge continuation restores the
original sample even though LW stays in the JR delay slot.
This associates the sample shift with the cartridge continuation.
With the same sampled tick at odd LAT, the original stream and
the continuation still differ by one CPU clock in completion.
The register shams and the first cached Count stamp account for
the different redirect paths.

The pinned a589 and m588 builds agree with both timing witnesses
for the direct delay-slot return. With subsequent cartridge
execution, their even-LAT CLOCK projections arrive one DPC tick
later with the same total cost. At odd LAT their projections match,
while the load costs are two clocks short before JR and through
the cartridge continuation, and three short in the stream and the
gapped arm. The a589 forward packet marks one LAT `0x42` stream
sham reference at phase 1 as a guard failure after one tick of
reference drift. The packet retains this failure and the decoder
omits its matched contrast. Cached reference failures remain
setup failures.

The original read and store holdouts match 960 and 576 archived
rows, respectively. Compact #2471 Default reports `TIMING_MATCH`
in 106.996 ms from USB dispatch to completion. The exact ROMs,
native identities, raw packets and signed comparisons are in
`Accu64Validation/runs/cart-return-load-edge-scoped/`.

## PSW1 posted-store widths

Two direct NTSC SummerCart64 calibration boots and two scored boots each
complete 792 visits with all RDRAM byte lanes, DMEM word effects, scratch
guards and restoration checks intact. All 792 corresponding opening
brackets intersect and each timing interval is identical across the
four boots. Each scored packet contains 744 store-minus-empty comparisons
and independently matched width, head substitution and SYNC controls.
The two-phase Default matrix takes 137.664 ms from the USB RUN command
through test completion.
[Fixture and decoder](../cpu.md#posted-store-widths-to-scratch-memory)

The first issue delay occurs at five stores for all four widths in both
memories. The table gives the signed issue excess over the matching
all-NOP train in CPU clocks. RDRAM SB, SH and SW match exactly within
each launch phase. DMEM shares their initial knee and has a smaller
sustained issue cost.

| Stores | RDRAM SB/SH/SW | RDRAM SD | DMEM SB/SH/SW | DMEM SD |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0 | 0 | 0 | 0 |
| 3 | 0 | 0 | | |
| 4 | 0 | 0 | 0 | 0 |
| 5 | +1…+2 | +3…+4 | +1…+2 | +3…+4 |
| 6 | +24…+25 | +27…+28 | | |
| 7 | +40…+41 | +44…+45 | +20…+21 | +22…+23 |
| 16 | +179…+180 | +197…+198 | +106…+107 | +107…+108 |

The separate 7-to-16 issue increment is 139–140 clocks for RDRAM
SB/SH/SW and 153 for SD. The RDRAM SD-minus-SW contrast at 16 stores
is +18 for issue, +6 for the ordered read window and +24 through read
return. Substituting one SD at the head of a 5-, 7- or 16-store SW
train gives +1…+2 through return. The reciprocal substitution gives
−2…−1. DMEM SD and SW match through return from 1 to 16 stores. In
the 5-, 7- and 16-store DMEM arms, SD shifts 1–2 clocks from the
ordered read window into issue.

Each measured SYNC window takes two CPU clocks between the adjacent
Count reads. All ten same-slot SYNC and NOP comparisons per
phase and reciprocal order are equal at issue, SYNC and ordered
return. This confirms the manual's NOP behavior in this setup.
The common issue knee and width-dependent sustained rates constrain
buffer admission and service. The exact number of simultaneously
occupied entries and the external transfer boundary remain unobserved.

The sealed emulator lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Ares matches all 792 physical launch brackets. With 16 RDRAM stores,
SW takes 189–190 CPU clocks to the issue stamp while SB, SH and SD
still take 17. The matching hardware issue spans are 196–197 for
SB/SH/SW and 214–215 for SD. Mupen completes all 792 payload and
guard checks and has a static RI bank. Its raw measurements give
the same 17-clock issue window and zero within-run timing excess
for every width and count.

The initial scout faulted in the post-measurement tag
observer. Its assembler expansion lost the fixed scratch address's
high bits. Loading the base and applying the local offset separately
repaired the observer. The original fault packet and exact ROM are
retained alongside the two passing calibration captures.

On the same build, VWT1 passes all 96 visits, SWB1 passes all 1,536
visits and the compact DSV1 posted-tail control passes all three.
The original SWB1 receipt records its lower timing limit as signed
−1. The host check decodes the signed result fields before comparing
the recorded range.

Cold Default and warm ALL each report 1,447 rows, including 258
expected skips. Every inherited verdict matches the qualified main
reference. The reordered `2470 2456 2462 2468` replay passes all four
timing rows. Host validation ran 181 tests with ten optional skips.

The scoped ROM SHA-256 is
`79cae90bf5ed996ce297cbfb04cfe6cbac023f285b41ad2c86698eca14498d1e`.
The two scored cold packet hashes are
`f5edccd15f8ae455754432b9b26a3752ee6e89cb7932734a71f17848b9f6e75f`
and `f2907c79525bc0c73e2ce0ed666b4d1e9ab6db7186e62a6b9d5c5c952ba172e3`.
The ROMs, ELF, decoder, raw packets and signed comparisons address
request SHA-256
`9d8a7a90feaa999e59c636d39291386c6d1c9b13991676e44320cdfa40368e60`
and are archived at
`Accu64Validation/runs/79cae90bf5ed996ce297cbfb04cfe6cbac023f285b41ad2c86698eca14498d1e/`.

## VIH1 posted VI stores with hot data loads

Two original NTSC SummerCart64 cold boots and a replay on the warm
unselected ROM pass all 480 visits each in #2469/5. Each run visits
all six DPC-relative CPU phases in reciprocal order. Every run has
384 decoder quartets with intersecting RI apertures. All 480
corresponding visits across the three runs have a common RI age
interval and identical predecessor, successor and read spans. The
RI-relative opening brackets range from 563 to 582 Count after the
observed rise.

The table gives CPU clocks from opening to the first successor
stamp, and from the successor triplet to ordered VI_CONTROL return.
The boundary stays at `0x801a62a0`. The first successor stamp is
at `0x801a62a8`, after the optional slot-zero store and fixed ALU.

| Store and predecessor schedule | Warm successor | Cold successor | Warm read | Cold read |
| --- | ---: | ---: | ---: | ---: |
| No writes, either ALU or independent loads | 18 | 61–62 | 25–26 | 25–26 |
| Lone −2 write and −1 hit | 18 | 61–62 | 25–26 | 25–26 |
| Two prior writes, independent loads | 18 | 64–65 | 29–30 | 25–26 |
| Two prior writes plus slot zero, independent loads | 18 | 64–65 | 39–40 | 31–32 |
| Two prior writes plus slot zero, dependent loads | 21 | 66–67 | 37–38 | 30–31 |

Independent LW and ALU arms agree phase by phase. With all three
stores consuming their preceding loads, the warm successor takes
three additional clocks. The corresponding extra cold refill cost
changes by −2 to 0 clocks. A lone prior write and hit match the
isolated hit control through ordered read. The grade retains these
effects separately and scores the absolute intervals at each phase.

The scout's VI readbacks agreed and its D-cache tags recorded `0x1b0c0`
before and after every visit. The first checker applied the
instruction-cache state bits to that D tag. The qualified fixture
checks the clean D-cache encoding and all data, VI, and interrupt
witnesses. Warm holdouts include #2469 Default and parameters 1–3, and
#2528 before and after VIH1. Host checks ran 391 tests with four
optional skips.

The pinned `aovrlp` and `movrlp` interpreters complete every visit
with matching openings and intact functional guards. In the final
three-store independent arm the cold successor runs 12 clocks late
in ares and 8–9 late in Mupen64Plus. In the dependent arm ares
accounts for the three clocks in the warm schedule. Mupen64Plus
reports the same warm successor span for both input treatments.
Their cold ordered reads return earlier than the console, partly
canceling the successor residual in end-to-end timing.

`Accu64Validation/runs/vi-stores-hot-load-interleave-45cafcf13694/`
retains the ROMs, raw packets, matched contrasts, warm holdouts,
interpreter pins and addressed request SHA-256
`45cafcf13694c34d11475ab1169cb7f16fab0cec339f93068f690593348b5472`.
[Fixture and decoder](../cpu.md#vih1-posted-vi-stores-with-hot-data-loads)

## VIF1 VI posting and a demand I-cache refill

Two direct NTSC SummerCart64 calibration boots and two subsequent
scored boots each complete 216 visits. All 216 corresponding opening
brackets intersect across the four boots, with identical individual
Count intervals and exact CPU-clock spans. Each scored boot supplies
96 nontrivial same-phase quartets with the no-store hot and cold arms.
The two-phase compact Default path takes 73.065 ms from the USB RUN
command through test completion. [Fixture and decoder](../cpu.md#posted-vi-words-before-a-demand-i-cache-refill)

An empty train takes 16 CPU clocks from the opening stamp to the
first successor stamp with the line warm, and 59–60 with it cold.
The ordered read window is 25–26 clocks warm and 25 cold.
One VI write matches the empty train at either spacing.
Five and six adjacent stores delay the first successor stamp
even with a warm line, by 1–2 and 11–12 clocks respectively.
Cold visits take 25 clocks in the ordered read window for all store
counts and both spacings.

The table gives the signed cold-minus-hot difference after
subtracting the same difference from the NOP pair. All values are
CPU clocks. The successor span starts at the last opening timestamp.
The read window starts at the last stamp in the successor triplet.

| VI writes | Gap in instructions | Through first successor stamp | Ordered read window | Through read return |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0 or 6 | 0 | 0 | 0 |
| 4 | 0 | +22…+24 | −27…−25 | −4…−1 |
| 5 | 0 | +31…+32 | −34…−33 | −3…−1 |
| 6 | 0 | +31 | −34…−33 | −3…−2 |
| 4 | 6 | +27…+29 | −21…−19 | +7…+9 |
| 5 or 6 | 6 | +35…+36 | −28…−27 | +7…+9 |

The extra time is already present at the pre-boundary MFC0 on cold
visits. With four adjacent stores, its interval from opening is
11–12 Count longer than the cold NOP visit, and the span between
the pre-boundary and first successor stamps changes by zero Count.
This is consistent with the fetch interlock preceding execution of
the final predecessor instruction. The ordered read cost moves
earlier in the cold path. The six-slot gap changes the signed total,
which distinguishes the two layouts independently of the MMIO
readback cost. The samples bound CPU-visible delay and leave the
individual bus grants and overlap duration unresolved.

The sealed reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Ares matches all 216 physical opening brackets and reports zero
signed interaction for every train. Its warm read window is
23 clocks and the first cold successor stamp takes 59 clocks at
every store count. Mupen completes all 216 arms with a static RI
bank bit. Its raw within-run contrasts remain zero and its ordered
read window is 3 clocks.

The independent VWT1 and PWI1 controls pass 96 and 72 visits,
respectively. Cold Default and warm ALL each report 1,446 rows
with 258 expected skips. All 1,445 inherited verdicts match
current main. Reordered replay `2469 2466 2462 2468` passes all
four timing rows. Host validation ran 181 tests with ten optional
skips.

The scoped ROM SHA-256 is
`0d195d815a940197ef805efde3329b22d58f489b6249d9a6dce5914b9a1bcf3d`.
The two scored cold packet hashes are
`a529c8b0ec6a0f74f71c25c3c8b9999f3d80d17aa013b9d4218f81322a6eaaa8`
and `48c965e7c7085a037bee3641928c16e3096f3fc972776d7705104c8f8ba15f79`.
The ROMs, ELF, raw timings, decoder and request revision
`930a079c30e2d4a53c0d596efbbb59a9be95449c8f4b23df2ca1a198a05591de`
are in
`Accu64Validation/runs/0d195d815a940197ef805efde3329b22d58f489b6249d9a6dce5914b9a1bcf3d/`.

### Six-phase Default

The expanded Default schedule at `f585b076` passed on an original
NTSC N64 with Expansion Pak, direct SummerCart64 boot, four neutral
controllers and the landing EEPROM seed. The tested ROM displays
the base revision `8f0a4489` and has SHA-256
`6e18e22fee1e4d9fdc9cc43ab2cbfd30a11545dbbf7fc65c5face7e9eda02f5c`.

The two cold-menu Default captures had intersecting RI opening
brackets on all 216 corresponding rows and identical values for all
936 scored checks. In the completed sequence, explicit profile 1 and
warm Default again returned the same 936 values. Each capture retained
96 nontrivial same-phase quartets with overlapping refresh-age brackets.
The existing VWT1, PWI1 and mixed-register holdouts (#2462, #2466 and
#2468) passed.

| Profile | Rows | Scored checks | USB RUN to test end (ms) |
| --- | ---: | ---: | ---: |
| Cold-menu Default | 216 | 936 | 104.463 |
| Explicit profile 1 | 216 | 936 | 83.408 |
| Warm-menu Default after the holdouts | 216 | 936 | 84.849 |

Each row brackets the RI BANK transition before the 512-Count wait
and the copied worker's opening triplet at `0x801a6240`. The ROM
checks the realized residue from the opening Count and its half,
checks the cache tags and refresh guards, and grades the successor,
ordered read and total spans and their matched interactions at the
existing limits. The six-phase schedule covers all three residues
and both Count halves.

On sealed Mupen64Plus, the unselected ROM emitted a generation 1
profile 0 IS-Viewer failure with all 216 rows and CRC-32 `e5475b80`.
The 30,564-byte payload decodes into 672 in-band checks out of 936.
The worst excess is +2 CPU clocks, matching the ROM result page.
All 936 values match the archived six-phase Mupen run at relative
phase offset 1 modulo 3. That offset describes the recorded phase
labels across boots. The IS-Viewer retained flag is 0, as in the legacy
Default captures. The `vif-default-phase-coverage-6e18e22f` archive
holds the complete failure stream, captures and decoder output.

### VIF1 last-store spacing, parameter 2

Two direct NTSC SummerCart64 cold boots passed all 504 visits each.
Both used the same timed image and six opening phases as full VIF1.
They each matched all 252 NOP-relative hot/cold quartets by opening
phase and RI bracket. The original compact and six-phase schedules
passed all 72 and 216 visits, respectively, in separate cold boots.

The first successor stamp at `0x801a62a0` is 16 CPU clocks from
opening with a warm line in every arm. With a cold line the NOP
baseline is 59–60 clocks. These are the cold spans on both boots.

| NOP slots after final store | One store | Whole four-store train | First three stores fixed |
| ---: | ---: | ---: | ---: |
| 0 | 59–60 | 82–83 | 76–77 |
| 1 | 63–64 | 92–93 | 87–88 |
| 2 | 62–63 | 91–92 | 87–88 |
| 3 | 61–62 | 90–91 | 87–88 |
| 4 | 60–61 | 89–90 | 87–88 |
| 5 | 59–60 | 88–89 | 87–88 |
| 6 | 59–60 | 87–88 | 87–88 (same schedule) |

The four-store train's 10-clock increase from gap 0 to 1 is already
visible at the predecessor stamp. Its opening-to-predecessor span
rises from 40–41 to 45–46 Count. The next Count bracket stays at
0–1 Count, and the cold ordered read takes 25 CPU clocks in every
arm. At the same final store PC, holding the first three stores
fixed advances the cold successor stamp by 6 clocks at gap 0,
4–6 at gap 1 and 0–2 at gap 5. After subtracting the warm span in
each layout, all 72 matched comparisons through ordered read
return are equal per boot. The predecessor stamps expose the
timing effect of the earlier stores; the order of individual
store and fetch bus grants remains unresolved.

The same scoped ROM completes every visit with intact functional
witnesses on pinned Ares `f029fd5f` and Mupen `05e3be66`.
Ares takes 94–96, 93–95 and 88–90 clocks with the cold moving
train at gaps 0, 1 and 6. Mupen takes 87–88, 97–98 and 92–93.
Both fail the physical timing verdict.

The scoped ROM SHA-256 is
`cf341dccad0da146f5a57505352053dd047b51a2aad1309a1e065abea8554f33`.
The two scored cold packet hashes are
`81a7f1c1c654fe2a98a7ee200f21c36bc5d9e8b5a3fcf3958b630041d5d0dfd7`
and `6b8580d53b93cc2c6427373c8d225fef5b27a6e87966a8b5835d4bf86339075a`.
The raw packets, decoder, and addressed request revision
`a1070e2033ae1a03cf2eadc0cf1a4311ba16cdbb6f3d2904e4848dc1e1302122`
are retained in
`Accu64Validation/runs/cf341dccad0da146f5a57505352053dd047b51a2aad1309a1e065abea8554f33/`.

### VIF1 taken branch, parameter 3

Two direct NTSC SummerCart64 cold boots of #2469 parameter 3 passed
all 336 visits each. The two flow paths shared all 84 RI-relative
opening apertures per boot, including the NOP controls, and all
168 NOP-relative quartets matched. All 336 corresponding openings
overlapped across boots and every measured interval agreed. The delay slot and the slots one
and two instructions before the branch were each exercised with one
and four stores. Register witnesses confirmed all four individual
writes. The original #2469 profiles 0, 1 and 2 passed all 72, 216
and 504 visits, respectively. The compact #2528 scope passed all
112 visits. The standalone check from the unselected ROM took
87.817 ms from USB dispatch to test end. The warm `2470 2528 2469 2528`
order also passed, with #2528 taking 60.524 and 60.671 ms.
[Fixture and decoder](../cpu.md#vif1-taken-branch-to-a-demand-refill)

These CPU-clock spans apply to both control flows. The signed
interaction subtracts the NOP cold-minus-hot span from the store
arm's cold-minus-hot span within each flow.

| Stores | Slots after final store | Cold successor span | Successor interaction | Ordered read interaction | Total interaction |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | — | 59–60 | 0 | 0 | 0 |
| 1 | 0 | 59–60 | 0 | 0 | 0 |
| 1 | 2 | 63–64 | +4 to +5 | 0 | +4 to +5 |
| 1 | 3 | 62–63 | +3 to +4 | 0 | +3 to +4 |
| 4 | 0 | 78–79 | +19 to +20 | −23 to −21 | −4 to −2 |
| 4 | 2 or 3 | 89–90 | +30 | −23 to −21 | +7 to +9 |

The predecessor stamp is five Count after opening in every arm.
The successor follows at 16 CPU clocks warm, while the cold timing
depends on the last store placement. Every cold ordered read takes
25 clocks. The difference between the taken-branch and sequential
interactions is zero at every measured phase and placement, both
through the first successor stamp and through ordered readback.
The stamps constrain the CPU-visible effect of posting on each
path. Individual bus grant order remains unresolved.

All native runs passed the setup, write and cache guards. For four
stores with the final store in the delay slot, the taken-branch
successor interaction minus its sequential counterpart is zero on
sealed Ares `f029fd5f`, +8 to +10 clocks on sealed Mupen `05e3be66`,
+12 to +15 on sequential-only Ares `97f7350d`, +14 to +15 on
sequential-only Mupen `93de7963`, and +8 to +9 on general-overlap
Mupen `bed9a9d9`. Both rebuilt Mupen candidates matched their
archived executable component hashes and reproduced the old VIF1
spacing packets byte for byte. Sequential-only Ares reproduced its
old spacing packet too. Every native run missed at least one
absolute or relative timing bound.

The scoped ROM SHA-256 is
`050625ca4dcca555d0b8daeeb8356fbe64f46e558b9f9d1f109eff8639fabaf9`.
The scored cold raw packets are
`cbd7538d44bd257f0ebe4bb999bb531f54ac6af726b49bcd820fc2fb7e47e559`
and `b2287e08613c1b7173de62d05cb14a4c86f437da0e9aa01fdee4ca8f4801c5f1`.
The addressed request SHA-256 is
`01f7b6c82bebdd9630dd31d8e72be0c882d3bc05c95a0cda43929e94598352f7`.
The scoped ROM, raw packets, decode, and native models are in
`Accu64Validation/runs/050625ca4dcca555d0b8daeeb8356fbe64f46e558b9f9d1f109eff8639fabaf9/`.

## MPT1 mixed RCP register posting

Two independent direct NTSC SummerCart64 boots passed all 816
visits. Each supplies 744 same-phase comparisons with matched
read-only controls. All 816 corresponding openings intersect across
boots, with identical issue and readback intervals. The two-phase
Default profile runs all 68 arms in reciprocal order and takes
127.098 ms including setup and restoration. [Fixture and decoder](../cpu.md#posting-across-idle-rcp-targets)

VI_WIDTH, SP_STATUS, DPC_STATUS and idle DMEM share a CPU issue
curve. The table gives signed clocks relative to the same read-only
arm. The homogeneous read-only scaffold takes 17 CPU clocks to the
first issue close. At four stores, issue still takes 17 clocks,
while the ordered read to any of those four targets takes another
27 clocks over its read-only control.

| Stores | VI/SP/DP/DMEM issue excess | RAM issue excess | MI_INTR_MASK issue excess |
| ---: | ---: | ---: | ---: |
| 4 | 0 | 0 | 0 |
| 5 | +1…+2 | +1…+2 | +1…+2 |
| 6 | +11…+12 | +24…+25 | +3…+4 |
| 8 | +30…+31 | +55…+56 | +7…+8 |
| 16 | +106…+107 | +179…+180 | +23…+24 |

An eight-store burst split four-and-four between VI and SP incurs
the same +30…+31 clocks as the homogeneous arms. Both directions,
both split points and both read targets retain the homogeneous
issue curve. The eight added slots from length 8 to 16 increase
issue excess by 75–77 CPU clocks, consistent with seven RCP clocks
per additional store after accounting for its one-clock slot.
The fifth-store knee and the mixed curve support shared admission
capacity for VI and SP. Exact internal queue occupancy remains
unobserved. The faster MI_INTR_MASK arm has the same initial knee
and adds 15–17 issue clocks over the same eight extra slots. It
adds 0–1 clock to the ordered read relative to its own read-only
control across all lengths. The uncached RAM arm adds 123–125
issue clocks for the eight extra slots.

With four RAM and four VI stores, RAM-first adds +25…+26 CPU
clocks to issue and subtracts 25–26 from the ordered-read window
relative to VI-first. The phase-paired interval through read return
is identical in both directions at either matched read address.
The 16-store mixed rows retain different target counts when the
order is reversed, so those rows characterize the chosen prefix
and suffix lengths. The equal-composition eight-store pair isolates
the order effect. The separate SYNC step adds one Count throughout.

The raw MI.VI latch is pending on entry and stays pending through
the measured visits and restoration. The SP remains halted, the
RDP list stays drained, and the RAM and DMEM guards pass. The
worker keeps the VI display closed and masks CPU interrupt delivery
during the measurements.

The initial full-suite run and an exact-ROM replay exposed an
AI_STATUS guard error on all 272 visits, including all 24 NOP
controls. Only the idle divider fields changed. Within matching
phase brackets, the timing intervals and all other device fields
agreed with the cold scope. The revised guard retains raw AI_STATUS,
requires FIFO idle and length zero, and checks unchanged AI_CONTROL,
DACRATE, BITRATE and interrupt state. AIS1 and AIS2 independently
exercise the changing divider fields.

The original VWT1 and active PAS1 holdouts pass all 96 and 720
visits respectively on the same build. The MPT1 reference replay
uses lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Ares matches all 816 opening brackets. It shows zero issue and
readback excess on the VI/SP crossover. Its RAM-first minus VI-first
eight-store issue contrast is +60…+61 clocks. The combined signed
contrast is +38…+40 through the RAM read and +6…+8 through the VI
read. Seventeen DPC_STATUS arms return an inconsistent issue Count
triplet and keep their raw stamps. The remaining 799 visits provide
exact-clock comparisons. Mupen has a static BANK bit and completes
all 816 visits with the other guards intact. Its raw within-run
comparison gives zero excess on the VI/SP and RAM/VI routes.

Cold Default and warm ALL each report 1,445 rows with 258
expected skips. All 1,444 inherited verdicts match the qualified
main reference. The reordered `2468 2462 2460 2458` replay
passes all four timing rows. Host validation ran 181 tests with ten
optional skips. The post-batch RAW command reported that the
working capture was unavailable. The full USB reports and the two
independent cold mailbox packets provide the verdict and raw
timing evidence respectively.

The scoped ROM SHA-256 is
`450ed5fb613a8f73d0ce09c373c22c5021a8226cdc499074d4228ac8d98433bb`.
The two physical raw packet hashes are
`b69225ab479b63f86738a171a34677021d0ee8ca90e2e5df977bb7245b7cad97`
and `c68b8ee1bae10da15fed5ae8aec49b8cfd16c11e2a374cb4fdad7b9344f73c95`.
The addressed request
`66ed80d904ad1fb4f58bb2ab17bd97ac1524977a1ad2a5cc59fc54f1b655286f`,
ROMs, ELF, decoder, and raw comparisons are preserved in
`Accu64Validation/runs/450ed5fb613a8f73d0ce09c373c22c5021a8226cdc499074d4228ac8d98433bb/`.

### MI and VI posted writes

The forward and reverse #2468 scopes completed 984 visits each
on independent NTSC SummerCart64 boots. Each has 768 matched
read-only or Cause controls and 192 equal-composition order
contrasts. All 984 reciprocal visits have intersecting refresh-age
brackets and agree on the issue and return clocks and sampled IP2.
The warm store run begins at `0x801a6264`, with issue stamps at
`0x801a62a4` and the ordered LW at `0x801a62c0`.

The table reports MI-first minus VI-first in CPU clocks. Both
alternating orders use the same counts at each length. A negative
issue delta means MI-first reaches the issue stamps earlier.

| Stores and order | Read target | Issue | Ordered read | Through read |
| --- | --- | ---: | ---: | ---: |
| 8, blocked | MASK | −23…−22 | +22…+23 | 0 |
| 8, blocked | WIDTH | −23…−22 | +19…+20 | −3 |
| 8, alternating | MASK | −8…−7 | +7…+8 | 0 |
| 8, alternating | WIDTH | −8…−7 | +4…+5 | −3 |
| 16, blocked | MASK | −38…−37 | +37…+38 | 0 |
| 16, blocked | WIDTH | −38…−37 | +34…+35 | −3 |

All four-store groups have zero issue excess, and all five-store
groups add one or two clocks over a matched read-only control.
The MASK endpoint preserves the total across the blocked and
alternating permutations, while WIDTH returns three CPU clocks
earlier for the 8- and 16-store permutations that end in VI.
The fixed fifth-store knee and the shift between the two windows
support shared admission with a target-sensitive ordered return.
Neither interval measures the internal point at which a store
leaves the queue.

The independent Cause sample uses an already pending SP source.
All shams leave IP2 clear. With a real final mask enable, the
following observations are stable across the reciprocal visits.

| Stores leading to the final MI mask enable | Original slot | +4 clocks | +10 clocks | +20 clocks |
| --- | --- | --- | --- | --- |
| Lone enable | Clear | Set at phases 0, 2, 3, 5 | Set | Set |
| VVVVMMMM | Clear | Clear | Clear | Set |
| MMMVVVVM | Clear | Clear | Clear | Clear |
| VMVMVMVM | Clear | Clear | Clear | Clear |

Each row uses one sampled Cause read. The mask and settled IP2
guards pass, and the original pending state and mask are restored.
The late difference is visible before any ordered MMIO read.
The samples bracket delivery delay and leave the service order of
individual preceding VI words unresolved.

The original six-phase MPT1 holdout passes all 816 visits. Its
issue and read clocks agree with the original archive on every
corresponding row. The 352-visit Default passes cold, in the
`2468 2462 2460 2458` reordered control, and in a warm USB
dispatch measured at 142.646 ms. It includes the 8-store
permutations and the independent lone and blocked Cause witnesses.

The handoff-pinned ares and Mupen builds both complete 984 visits
with intact per-visit state and guard checks. Both report eight
earlier lone-enable IP2 samples across the original and +4 cuts
and miss the guest result. At eight stores the block-order
through-MASK intervals are 33–35 clocks above the NOP control
across the ares orders and 33–36 across the Mupen orders. The
console measures 37–39 in both orders. The native packets pin
the executables independently of the physical scope.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| MI/VI forward | `efce1479441d80f48987b20db1efdacaf43eb105aecacba09b32efb32b6c7013` | `d8acca32e728035c9728cb3e2adf2dc161e61a8b67783a91a44a1ed4723cbab2` |
| MI/VI reverse | `6ef8b86df902e6c9ce11a1f844711c1b14ead6f8a70fe2347e35d4980ac1b6cd` | `c9aa78ddb542cfc023694e9a6dd9c1dc99e6a72a41a1765b7ec497edf8f97685` |
| Original MPT1 | `335b0afb58cd9adf517306800c1cc0b64f3f55982793ebce7944235fc13a4250` | `459a895dede98c3ead8af26cee0ec2ede57dbe3216e3de38abbe11e5460acdcf` |
| Default | `d7076eae3b69804dd95d732d34c9c14a1d1782b2d5bd5928da55f9d93b1122d8` | `4533b373e157bf072f3fddc81bf1e25baffab01b0a1108b5cebde34c106bbe7e` |

The addressed request SHA-256 is
`f4af674c9cb73f939087e95d242b12861c996c4acb0bb82efd9522b3cfec8d37`.
Evidence is indexed at
`Accu64Validation/runs/ceda0ee57d4a50ec5fd36417ee9ed54362297c42c06cbb190ef9959b812a6419/`.
[Fixture and decoder](../cpu.md#mi-and-vi-posted-writes-in-the-same-window)

## VWT1 VI posted write train across one cached load

[VWT1 (#2462)](../cpu.md#vi-posted-write-train-across-one-cached-load)
completed all 96 visits on each of two independent NTSC direct
SummerCart64 boots. All 96 cross-boot openings intersect at the same
CPU phase and refresh-bank value. The three group intervals, cached
tail, ordered read and SYNC intervals agree across every pair. The
32-visit Default profile passed in 62.941 ms from USB dispatch to test
end, including device setup and restoration.

| Feeder | First five SW | Middle three SW | Last five SW | Cached SWs | Drain read |
| --- | ---: | ---: | ---: | ---: | ---: |
| Register | 7 | 12–13 | 26–27 | 2 | 31 |
| Hot LW | 7 | 12–13 | 26–27 | 2 | 31 |
| Clean miss | 7 | 51–52 | 13 | 2 | 26 |
| Dirty miss | 7 | 51–52 | 21–22 | 2 | 31 |

Measurements are in CP0 Count. The NOP scaffold takes 7, 6 and 13 Count
with the hot LW, or 7, 26–27 and 13 when the LW replaces either victim.
In all NOP arms the cached pair takes 2 Count and the VI read takes
12–13. SYNC adds one Count in every arm.

The cold-minus-hot LW comparison after subtracting the matched NOP
contrast is +17…+19 Count in the middle three stores for either victim.
For a clean victim the same interaction is −14…−13 in the last group
and −6…−4 at the read. For a dirty victim it is −6…−4 and −1…+1.
Through the read return, the paired cumulative interaction is
−1…+1 with a clean victim and +12…+14 with a dirty victim. The first
group and the two cached stores have zero interaction. The later CPU
brackets constrain outstanding service while leaving the internal VI
request and completion timestamps unresolved.

The same ROM was replayed on the sealed Ares and Mupen stacks under
reference lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Both completed all visits and passed the register, cache-tag and data
checks. All 96 Ares apertures match both console packets. The table
shows signed Ares-minus-console Count for the real VI write arms.
Mupen's RI bank bit stays static, so its raw intervals are retained
without a refresh-phase comparison. Its real and NOP write-train
intervals agree, with 1–2 Count for the read in both treatments.

| Feeder | Middle three | Last five | Drain read |
| --- | ---: | ---: | ---: |
| Hot LW | −7…−6 | −14…−13 | −20…−19 |
| Clean miss | −25…−24 | 0 | −15…−14 |
| Dirty miss | −13…−12 | −9…−8 | −20…−19 |

The scoped ROM SHA-256 is
`63442681708b69710c0ef036e73c41975618a4a1a668252f84bc64fc437c8e3f`.
The two physical raw packet hashes are
`f42ba17b37be30ab9b4a5da84d8981613e5757366596a67d925451039a70352f`
and `5b1e121c1525a2fb47375bc5e04e0a312757698d40c955d1c9a2dce99bdbbfb9`.
The exact ROM, ELF, component receipts and signed comparisons are in
`Accu64Validation/runs/63442681708b69710c0ef036e73c41975618a4a1a668252f84bc64fc437c8e3f/`.

Final release ROM
`f760cf3ed95f95fa678f1bd2421404721c9b6fd0ec972d5f1e4874344ccf2a4c`
passed cold Default and warm ALL with 1,437 rows and 257 expected
skips in each batch. The only new row is #2462. The warm #422 miss in
the initial candidate is preserved alongside its independently
qualified [launch-phase control](ai.md#aie1-fixed-refresh-opening).
Host validation ran 181 checks with ten optional skips.
The reordered `2454 2462 422 2458` replay passed all four timing rows.

## SBE1 SP DMA retirement across BANK

Two original NTSC cold boots passed all 288 visits with the same
`RUN 2489 00000001` ROM. A separate cold boot passed all 120 compact
visits. The menu-dispatched Default row passed in 128.445 ms from
USB command to test end, inside the 200 ms preflight budget. Both BANK
directions show the same change in the visible DMA response.
[Fixture and decoder](../rsp.md#sbe1-sp-dma-across-an-ri-bank-edge)

The brackets pool both polarities on the two full-sweep boots.
The trailing marker age is relative to the reconstructed BANK edge.
The retirement excess is the active IRQ interval minus the sham IRQ
interval, with each relative to its own CPU launch. This table uses
both ends of each poll interval. The ROM scores the difference of the
first positive polls with the same launch sequence.

| Release setting | Trailing marker age | Retirement excess | DMEM slot 24 | DMEM slot 60 |
| ---: | ---: | ---: | --- | --- |
| −160 | −164…−126 | +14…+26 | New | New |
| −40 | −44…−10 | +14…+26 | New | New |
| −16 | −18…+19 | +14…+26 | New | New |
| −8 | −11…+22 | +50…+61 | Old | Old |
| +8 | +4…+39 | +34…+50 | Old | New |
| +24 | +21…+56 | +18…+30 | Old | New |
| +32 | +29…+66 | +14…+24 | New | New |
| +48 | +44…+82 | +14…+24 | New | New |
| +144 | +142…+172 | +15…+26 | New | New |

At the programmed 0 Count boundary the slot-60 launch reads either
word. The −8 and +8 settings independently exercise the old and new
slot-60 outcomes, including in the compact row. At +24 the serial
retirement interval is close to the far control while slot 24 still
has the old word. By +32 both checks return to their far behavior.
The original console returns BUSY=1 at slot 18 throughout the sweep.
All of the active transfers complete with the expected payload and
guards.

A rebuild of ares source `b57cc887192219d69b6a208cb2607f54545f1016`
shows a different response. In the −16 setting it adds +47…+57 Count
over the sham and slot 60 is still old. The trace dates the memory
request to 3…9 master ticks after its modeled BANK edge, with
155…161 ticks of wait. In the +24 setting it adds +6…+17 Count over
the sham and slot 24 is already new. Its requests are at 163…170
master ticks, with at most one tick of wait. In the far settings
ares also clears BUSY and exposes the new word by slot 18. The
traced and untraced captures agree byte for byte.

The emulator's CPU-derived 164-master-tick exclusion produces a
different observable response window for this worker. The physical
marker brackets describe when the CPU could see each interrupt.
They leave the exact SP request age and internal admission bound
unresolved. The historical #1508 capture also lacks that age, so the
difference at its slot-18 tap does not isolate the arbiter.

The validation archive is indexed by the unselected ROM SHA-256
`bd9f960085dd40329b93a33caa00d46edf005636cb61b8223b3f5235c5ae4831`.
The full-sweep ROM SHA-256 is
`adc71d665a29f37c7b0296ff48101ff073d706bd45751fb5292546d8439d052c`.

| Raw packet | SHA-256 |
| --- | --- |
| Cold A | `2811d8e64cb3656791c73ea5a410e8fc2ee90d155f85494128cab28e41910261` |
| Cold B | `241cd97da4c75e761742ad433c3cf6f17e481cc85c598d6966f1d1fe716eb359` |
| Cold compact | `d2952109df3253b5d13e4a61afb0637d0aa14d99282dcab81cf2d3ad36680f11` |
| ares rebuilt | `0527a84fad856b9972f333bc3276f828414feddc0b171301e59521ded4a7c45a` |

The unchanged #1508 address-sweep holdout passed all 280 visits.
Sequence 59 read the new word `0x76a92d10`, as in the two original
captures that prompted this test. Its packet SHA-256 is
`dbb499549b4ff09cf8e8d314b91975223fa4ce387c1ec520bc6af4a2072c8e55`.

## SCG1 short-DMA Cause sampling grid

Both original NTSC SummerCart64 cold boots pass all 228 scoped visits.
The 66-visit Default profile passes its cold mailbox run and takes
103.989 ms from USB dispatch to test end. A warm sequence passes
SCG1, the full 288-visit SBE1 scope, the 280-visit #1508 address
holdout and SCG1 again in that order. The #2489 limits stay in their
original profiles. [SCG1 fixture and decoder](../rsp.md#scg1-short-dma-cause-sampling-grid)

The CPU releases SP at `0x802160d0` and reads Cause at `0x802160e8`.
Release SYNC closes two Count after the release opening in every
full-sweep marker visit. The poll grid changes the first positive
close at fixed release and worker addresses. The table retains the
phase range and the intersection of the last-negative-to-first-positive
brackets within a BANK and boot. Times are Count from the release
opening.

| Observer | First positive close, both boots | Within-BANK intersection across phases |
| --- | ---: | ---: |
| Leading marker | 219–222 | 217–219 |
| Trailing marker | 220–224 | 218–220 or 219–220 |
| Dry trailing marker | 220–224 | 218–220 or 219–220 |
| Dry BUSY loop | 223–227 | 222–223 or 222–224 |
| Active BUSY loop | 242–245 | 240–242 |

The matched active-minus-dry first positive close moves from +15 to
+20 Count across phases. The within-BANK intersections bound the
observable difference to +16…+20 Count on cold A and +17…+20
on cold B. The dry slot slide moves the common interval from
217–218 at slot −1 to 220–222 or 221–222 at slot +4. The two
inert-branch phases overlap the dry BUSY loop near the same slot.
These comparisons resolve the observability contributed by the
CPU poll grid and leave the internal DMA grant cycle unresolved.

At slots 19–22 the single BUSY visitor sees one and the separate
DMEM visitor sees `0xa2df90c4`. At slots 23–26 they see zero
and `0x76a92d10`. Adding the BUSY predecessor three slots before
the tap retains that boundary in both BANK directions on both
boots. The ROM checks each tap, ACK, final payload and guard.
It scores overlap with reference Cause windows, including the
matched active-minus-dry interval. The raw captures preserve
both Count endpoints, rather than substituting the verdict bounds.

Archive
`runs/d695502fec2ade8f921b3e18436bba907b833dceb44067f9b5d1d0263f9ccb2f`
retains the exact ROM, decoder, standalone raw packets, original SBE1
hardware and a44/m44 background packets, and handoff revision
`7c9f40f927ff9024f1d138554fbb35315a8879730b41917abf26dccb561da8fb`.

## RVS1 steady progressive RI strobe and BANK timing

The NTSC Expansion Pak console completed 6,288 expanded visits across
both V_START settings, BANK directions and visit orders. Both windows
use the same programmed central VI compare lines. Selecting BANK
direction can move the target to the adjacent whole line. Each compare
bracket is seven Count wide. A fixed runway places the first read two
CPU clocks after its requested cut relative to the projected compare
center. In the paired arm the second read follows by 67–72 CPU clocks.

| Original console | Empty V_START | Passing V_START |
| --- | ---: | ---: |
| Visible target omissions | 53 | 67 |
| RI issue on omitted targets, CPU clocks from projected compare | −9…+2 | +24…+45 |
| Old BANK at +18…+24 CPU clocks | 0 of 112 | 114 of 114 |
| Interior RAM dependent return, CPU clocks from projected compare | +110…+120 | +140…+165 |
| RAM duration following an omitted target, CPU clocks | 35–36 | 35–36 |

The passing window also has slow old-bit RI replies that retain the
ordinary toggle. They occur at measured openings from −13 to +29
CPU clocks. The passing window moves the observed suppression aperture,
the ordinary BANK read cutoff and the independent RAM service window
relative to the VI compare reference. RAM following an omission remains
at its quiet cost. The source of the early long RI replies and the exact
internal strobe relative to the raw horizontal signal remain unresolved.
[Fixture and scope decoder](../refresh.md#bank-observation-under-steady-progressive-scanout)

The compact test covers the BANK state at the separated cut, quiet
flanks and the interior RAM return bands. All 72 visits passed in the
cold mailbox run, reverse compact menu run and both Default menu runs
around the legacy holdouts. Menu dispatch to completion took 150.415–
162.354 ms, including the reverse compact run. Legacy RBP1 #1595
parameters 0 and 1 and RBO1 #4007 parameter 2 passed. The executable ROM
SHA-256 is `8127077d0222f89e5d63609917984c35671de996297cdb9f9a1b4a80ac0ec494`.

Both pinned ares builds pass compact. Ares `db47aaec` also passes both
passing-window directions on the scored ROM. Ares `bb3b5d82` reports
13 and 12 failing visits. Its omissions at early cuts precede the
original-console passing-window aperture. In seven of those visits the
successor RAM demand still stalls. The supplied earlier RBP1 packet from
that revision also shows two BANK changes separated by 32 Count in rows
10 and 11 and a 434-Count first change in row 12.

## RVB1 BANK phase across VI blanking

Two original NTSC cold boots passed all 14 visits in
`RUN 2493 00000001`. The four-visit compact cold run also passed,
and the warm Default preflight took 86.881 ms from USB command
to test end. The original console was booted directly through
SummerCart64 with the Expansion Pak. All visits used stock
automatic refresh and closed VI fetch windows.
[Fixture and decoder](../refresh.md#bank-phase-across-vi-blanking)

At line 192, changing the blank gate from +360 to +2560 Count
left BANK on the train projected from the surrounding pre-blank
brackets. Each retained ordinary bracket between adjacent BANK
edges admitted the nominal 2,979 Count period. Both control
writes in the unchanged arm also preserved that cadence. The
active VI_CURRENT counter went to zero while blanked and
resumed from zero at re-enable. BANK continued to alternate
through the interval in which VI_CURRENT stayed at zero.

At re-enable, a shortened BANK interval moved the train forward.
Keeping blank at +1460 Count and moving only re-enable moved that
first edge with the store. The table pools the two full boots.
Counts are relative to each visit's measured store or pre-blank
BANK train, and the endpoints include the polling uncertainty.

| Line-192 arm | First BANK edge relative to re-enable store | Interval across re-enable | First edge residual against pre-blank train |
| --- | ---: | ---: | ---: |
| Unchanged control, +13376 gate | +1384…+1434 | 2874…3018 | −47…+59 |
| Blank, +12456 re-enable gate | −38…+104 | 575…769 | −2397…−2197 |
| Blank, +13376 re-enable gate | −39…+111 | 1424…1694 | −1554…−1272 |
| Blank, +14256 re-enable gate | −39…+110 | 2380…2576 | −594…−390 |

The negative endpoint near a store reflects the opening stamp
of the last poll with the old BANK bit. The first new observation
was made after the store in each of these visits. The complete
brackets support rephasing at re-enable and leave the exact
ordering of the store and the internal BANK transition unresolved.

The line-520 stock controls show the same distinction across the
field boundary. With both LEAP halves increased by 128, the
unchanged arm has a +76…+180 Count residual at the first BANK
edge after the long line. The normal LEAP arm tracks its train
through that position. The blanked long-LEAP arm's shortened
interval still follows re-enable, and the next full interval
includes the extension. This placement is consistent with the
counter restarting around line zero on re-enable. The longer
LEAP pair retains the signed brackets as observations.

The source-pinned rebuilds reproduce the historical CWW2 packets
byte for byte. The earlier ares `861c131d` build continues its
BANK train across both stores in RVB1. Ares `896dc9b1` preserves
the blanking cadence but waits about a full line from re-enable
to the first BANK edge. Mupen `d08e65ec` moves the BANK phase at
blanking by an amount that tracks the blank gate. Each misses the
RVB1 cadence check despite completing the capture. In historical
CWW2, the two original packets each contained 807 rising pairs
and one falling pair, while the rebuilt engines had 259, 806 and
zero unchanged pairs respectively. Those endpoint pairs combine
the phase change with the time spent between reads.

The unchanged `RUN 1507 000000A4` holdout passed all 808 visits
in the candidate ROM. It retained the same 807 rising and one
falling pair.

The archive is indexed by the release ROM SHA-256
`b991c3a40a25306c8a0d2b9f58fdb940efcc91745b8c9b07e209ae3bf1dbaf5c`.
The full scoped ROM SHA-256 is
`b54a6d0ede36d648236c3027f9aaae078bc099a35043f18f5c1a87de0a5c1ea5`.

| Packet | SHA-256 |
| --- | --- |
| Original cold A | `9876209769fc127b70a447dff881dc038db3201496d961393e48bfbc3b192195` |
| Original cold B | `d8854a1184fc4853ddf91909ef694c9f86047dfab256ab526653c48ba1ac71cd` |
| Original compact cold | `062177dc30582e54c817f5401f07b673f3c554034fa0101420d188a61c01c4bc` |
| Original CWW2 holdout | `342ca5d671a5a89ea6bec996ef88bf1b40b5c155e3535ef3d418cb3b7645b989` |
| Ares 861c131d rebuilt | `a52ca0b59e26211aa131743efd7c2806f22fbe07d6fad8ccde8830e0cb7ea691` |
| Ares 896dc9b1 rebuilt | `56d4b03383b70793e3657b6785c29a523d61c945b341e57343c4d36ed8a17408` |
| Mupen d08e65ec rebuilt | `e91b0a84e7268be6308533464b4bfaf6e154bdab50589d8f8057c4743a2144f4` |

## RFP1 first BANK observer after VI blanking

The console can omit the first visible BANK toggle after
VI_CONTROL becomes zero. Omission is associated with an
RI read that returns the old BANK bit in the slow duration
class for its measured RCP phase. Slow reads returning the
new bit still show the ordinary toggle. The same conditional
relation holds at both blank gates, for the unchanged store,
and at the later stopped opportunity. The ROM does not require
any particular number of overlaps.

Adjacent Count stamps recover each read duration in CPU
clocks. For the three phase residues the quiet sets are
{26, 27}, {25, 26}, and {25, 27}. The slow sets add three
CPU clocks. An empty slot costs exactly three CPU clocks.
An old-bit return without the slow duration still requires
the ordinary toggle. A slow RI old-bit return requires the
omission to persist through the midpoint. The two later
toggles keep their projected ordinals. A rational period must
fit the surrounding brackets within two Count ticks of the
nominal 2,979 Count period. In the omission case, the fitted
opportunity must intersect the qualifying poll aperture.

The comparison measures visible BANK state and enclosing
timing windows. Its readback and ordinal witnesses leave
refresh service and the exact intra-transaction strobe
unresolved. Both prefixes and all BANK directions use the
same verdict. [Fixture and decoder](../refresh.md#first-bank-observer-after-disabling-vi-output)

All 13,400 reciprocal visits pass on the original console.
The observed omissions are 114 for the early first edge
and 112 for the late first edge, across both prefixes and
directions. Running and later stopped controls also omit
the toggle under the same measured relation. The projected
target follows the early store acceptance bracket by
2,230–2,248 Count ticks and the late one by 500–518 ticks.

Cold Default takes 105.474 ms. The warm Default reruns
take 107.833 and 102.638 ms around both #2493 profiles and
#4007 Default. Cold #4004/2 passes at 35 CPU clocks.
The two pinned ares revisions pass the early and late
RFP1 scopes. Their archived #2493/1 packets retain the
two-period first-edge cadence failures at visits 3, 5
and 8.

## SWB1 adjacent SP DMA service across BANK

Both independent NTSC SummerCart64 cold boots passed all 960
visits, using forward and reverse orders. The 180-visit Default
passed on a separate cold boot and took 152.090 ms from USB
dispatch to test end. Warm Default passed on both sides of SBE1
(288 visits), SCG1 (228) and the #1508 address sweep (280).
All 64 active/dry retirement pairs per full boot had intersecting
release brackets. The reconstructed BANK intervals were 22–33
Count wide. [Fixture and decoder](../rsp.md#swb1-adjacent-eight-byte-sp-dma-across-a-bank-edge)

The table uses matched first-positive Cause poll endpoints.
Retirement minus dry is measured from each visit's own release.
The excess over the −160 setting subtracts only the same boot,
source and BANK direction. Conservative intervals from both
poll endpoints remain in the packet comparison.

| Release setting (Count) | Retirement minus dry, `0x1e0000` (Count) | Retirement minus dry, `0x3e0000` (Count) | Excess over −160 (Count) |
| ---: | ---: | ---: | ---: |
| −160 | 19–20 | 16 | 0 |
| −12 | 19–20 or 59–60 | 16 or 56 | −1…0 or +40…41 |
| −8 | 51–52 | 47–48 | +31…33 |
| +8 | 35–39 | 32 | +16…19 |
| +24 | 21–24 | 20 | +2…5 |

At −160 the original source is still old and busy at slot 16.
The alternate is already new and clear. Both are new and clear
at slot 24, and RD_LEN is terminal by the slot-4 observer. At
−8 both sources return terminal RD_LEN at slot 60 with the old
word and BUSY set in separate visits. At +8 the same combination
occurs at slot 24 and both sources have new data and clear
BUSY by slot 60. At +24, slot 4 already returns terminal RD_LEN.
At slot 24 the original source is still old and busy while the
alternate is new and clear. The −12 transition includes both
immediate and delayed retirement cohorts. The edge-to-event
brackets leave the exact grant clock and equality to the
CPU-derived 164-master-tick hold unresolved.

The ROM scores each qualified tap and the per-pair Count
contrasts at separated, −8 and +8 settings. It retains the
remaining transition cuts with their raw values. It checks
the settled cursor, payload, guards and ACK on every visit.
The archived #1508 native comparison verifies the cited
manifest and packet hashes and the indexed refresh waits from
the saved trace. The old packets lack a measured BANK anchor.

The archive
`runs/234ff32ac2e4cc26e0436926948a96fcce2b84e135223b28c984b4447f6ace80`
contains both selected ROMs, captures, decoder and comparisons.
The addressed handoff SHA-256 is
`0f5a06af563e4047792b7969163c94bb65038ae1fe3b25c74709af0b7d1703cd`.

### Release-aligned Cause polls

The first SBP1 landing gate exposed a warm SWB1 timing miss at
−8 Count, source `0x1e0000`, BANK zero. Active retirement closed at
+276 Count and dry at +229 for a difference of 47. A passing compact
control closed at +280 and +228. The BANK-relative release brackets
overlapped, the release bracket was two Count wide, and all transfer checks
passed. The active and dry close stamps in the failing pair were on
different phases of the four-Count Cause poll grid.

SWB1 now anchors each poll grid to its release opening stamp in the
copied CPU worker. Every marker verifies that its positive close is
one Count modulo four relative to that stamp. The launch, RSP worker
and per-pair timing bounds are unchanged. The forward original-console
scope passed all 960 visits and all 192 marker phase checks. At −8
Count the original source measured +52…+56 Count, and the alternate
source measured +48 Count.

## SBP1 #1508 address staging and BANK publication

Both original NTSC SummerCart64 cold boots passed all 988
visits, in forward and reverse order. All 912
marker-to-tap matches and 288 prime-to-sham matches per boot
had intersecting release brackets. The 152-visit Default
passed cold and warm and took 185.168 ms from USB dispatch to
test end. The 188-visit initial Default passed its guest checks
and took 214.951 ms. Slot 18 stays in the full profile.
[Fixture and decoder](../rsp.md#sbp1-1508-address-staging-and-bank-publication)

| Release (Count) | Prior CPU load | RD_LEN at slot 16 | Destination and BUSY at slot 16 | Destination and BUSY at slot 24 | Destination and BUSY at slot 60 |
| ---: | --- | --- | --- | --- | --- |
| −160 | None or displaced | `0xff8` | Old, 1 | New, 0 | New, 0 |
| −160 | Source | `0xff8` | New, 0 | New, 0 | New, 0 |
| −8 | All three | `0x000` | Old, 1 | Old, 1 | Old, 1 |
| +8 | All three | `0x000` | Old, 1 | Old, 1 | New, 0 |

At −8 RD_LEN already returns `0xff8` at slot 60. At +8 the
slot-24 LEN visitor reaches `0xff8` while the corresponding
word and BUSY visitors still show old and busy. At +24 even
slot 16 sees terminal length with the old word, and slot 24
still sees the old word. The isolated source load moves the
far publication frontier past slots 16 and 18 with both
address stages. Its displaced counterpart leaves the frontier
between slots 18 and 24. Both loads return the same tagged
word. These visits control the last deliberate CPU read and
leave the retained row state itself unobserved.

The archived ares trace and packet comparison retains the
104-, 92- and 75-master-tick waits for guest sequences 35,
120 and 216. At the +8 release setting without a deliberate
prime load, the trailing markers are bracketed +8…38 Count
after BANK with adjacent addresses and +5…44 with spaced
addresses. The brackets on both boots intersect the
corresponding native ages of 15, 18 and 22.25 Count. All three
consumer cuts read old on the console at this setting. Some brackets from earlier offsets
also intersect the native ages. The marker bounds the
CPU-visible event after the offer and leaves the physical
grant cycle unresolved.

The warm holdouts pass SWB1 and all three historical #1508
profiles between two SBP1 visits. The earlier #1595 warm
`ALL` #1508 mask `0x100` remains in the transcript archived
under `runs/29275a0d8fc63d7a994f93694606dd1e31b76bea703c10367bf740b1fa107100`.
That record contains the aggregate mask, leaving the failing
visit's BANK age and row state unknown.

The archive
`runs/d060db56ab3bcc582c37400137c5df5f76b6a86592426a1201eb0c29172df70d`
contains the exact ROMs, original-console captures, decoder, native
trace comparison, and addressed handoff SHA-256
`7a710ce2b5549dfb368372c31e5cebd2d1c6b46196a963377e7f063fa36eacdd`.

## SMC1 SP address spacing and CPU Cause phase

Both original NTSC SummerCart64 boots passed all 256 visits,
one forward and one reverse. The 160-visit Default passed
cold and warm and took 157.002 ms from USB dispatch to test end.
Release and Cause remained at `0x802160d0` and `0x802160e8`.
The warm sequence also passed SBE1, SCG1, SWB1 and the
repaired SBP1. [Fixture and decoder](../rsp.md#smc1-sp-address-spacing-and-cpu-cause-phase)

The table shows the envelope of individual eight-phase visibility
intersections across the two BANK directions and both boots.
Each intersection uses the last-negative opening and the
first-positive close relative to the release opening.

| Marker and RD_LEN treatment | Adjacent (Count) | One NOP (Count) | Four NOPs (Count) | 269 NOPs (Count) |
| --- | ---: | ---: | ---: | ---: |
| `0x450`, active | 220–222 | 219–221 | 218–221 | 218–220 |
| `0x450`, NOP | 219–221 | 218–221 | 218–220 | 219–221 |
| `0x454`, active | 220–222 | 221–223 | 220–222 | 220–222 |
| `0x454`, NOP | 219–221 | 219–221 | 219–221 | 219–221 |

For pairs with the same programmed phase, realized Count
residue and overlapping BANK apertures, spacing minus adjacent
at `0x450` is −4 in 26/70 active pairs and 10/71 NOP pairs.
Every other pair in these cohorts has zero difference. At
`0x454`, all 72 NOP pairs have zero difference. Of 65 active
pairs there, 59 are zero, one is −4 and five are +4 Count.
Thus a one-poll shift occurs with the DMA offer replaced by
a NOP, and moving the marker changes the spacing contrast.
The overlapping intersections leave the exact address-to-marker
delay unresolved.

The earlier SBP1 evidence retains its original result. Replaying
the pinned captures gives adjacent 224–225 and spaced 220–221
on the console. Ares returns 224–225 for both and Mupen 224
throughout. The new scopes resolve the sampling-phase dependence
of that endpoint difference on original hardware.

### SBP1 warm row-state repair

The first warm SMC1 qualification exposed 36 SBP1 data and BUSY
mismatches, all at far early cuts with no additional prime.
The BANK and release brackets intersected the corresponding
passing cold controls. The unexpected new word and clear BUSY
reproduced the earlier source-prime result. SBP1 now conditions
the displaced page after its final pre-release RI observations
and before the optional prime. The original sample checks,
instruction PCs and launch settings are retained.

The matched warm replay and both cold sweep orders pass all
988 visits each. All 36 formerly failing cuts return the
expected values with intersecting BANK apertures. The source
prime still advances publication to slot 16, with clear BUSY.
The repaired compact SBP1 passes in 168.049 ms.

The archive
`runs/da96884c798ff24553ecde37010baf5b370a880b2ae7e53d71d69016cd15a1c5`
contains the exact ROMs and raw packets, including the calibration
and pre-repair warm failure. The addressed handoff SHA-256 is
`59b9cd13cedceebec82632351d48c4966e0e70f147d62150389646e0b43178c2`.

## RSA1 all-pair BANK anchors

On direct NTSC SummerCart64, both compact #2497 `0x0c` boots
passed all 410 visits. Forward `0x0a` and reverse `0x0b` each
passed all 1,546 visits. The same copied sampler uses the DPC
response origin for CPU/RCP residue and local BANK samples on
either side of the offer. Independent training and withheld BANK
reads retain their original grades. Both runs of the compact scope
fit 198 models.

The unselected Default row passes the guest checks and all 48 RCS1
visits in both candidate runs. The USB command-to-test-end samples
are 202.695 and 202.286 ms against a 200 ms preflight target.
The exact base ROM also passes the guest checks and takes
204.450 ms with the same dispatch, seed and receiver.

The first pre-sweep warm-up and first fitted widths on the two
compact console boots were 100 → 96 and 96 → 96 CPU clocks.
The fitted 96-clock bracket comprises a 24-clock old read,
48-clock gap and 24-clock new read. The selected ares and Mupen
replays each pass 410 visits with 124 models. Their first fitted
brackets are 26 + 46 + 26 clocks. The poll widths remain diagnostic.

| Retained failing packet | Raw first bracket | Old read | Gap | New read | Surviving models |
| --- | ---: | ---: | ---: | ---: | ---: |
| Compact Mupen m109 | 450 | 68 | 356 | 26 | 99 |
| Compact ares a108 | 470 | 68 | 376 | 26 | 134 |
| Default Mupen m109 | 532 | 70 | 436 | 26 | 134 |
| Default ares a108 | 502 | 68 | 408 | 26 | 134 |

Widths are CPU clocks measured from the raw Count stamps. The
anchor padding adds four clocks to the interval used by the fit.
All-pair intersection exactly matches unrestricted enumeration
on the four retained `BAD_FIT` packets and preserves the model set
on three ordinary pre-change console packets. The independent RAM
and withheld BANK coverage remains present in all four retained
packets. The long gaps locate the largest contribution to the old
first-bracket widths.

Compact ROM SHA-256
`b9afe05c00162c76c3138c073a7522102f9ea7dce29a197656edfb64db6c1d44`.
Addressed request SHA-256
`deac17adf1d86829edbf7718fb6558230e859077ef8cbaf024a1146511a00748`.
[Fixture and decoder](../refresh.md#bank-visibility-and-single-load-ram-admission)

## ROS1 register return at a BANK opportunity

Two reciprocal direct SummerCart64 NTSC boots at H_SYNC 2047
pass all 1,156 visits each. The 3093 cross-check passes all 470.
All three use LW PC `0x80216240`. The stopped VI, warmed neighbor
polls and DPC-relative Count gate are retained in each packet.
The neighboring reference predicts all 3,892 held-out BANK
brackets. Independent markers constrain the read cutoff for
both BANK directions and all three CPU/RCP residues on each boot.
`0x0d` and `0x0e` each have fully contained −12…+12-clock
cutoff-relative apertures in all six phases and both directions
for all six timed arms.

| Slot | Quiet CPU clocks | Extra clocks observed near cutoff |
| --- | --- | --- |
| RI_REFRESH | 25, 26, 25 by residue | +1 through +5 |
| RI_SELECT | 25, 26, 25 by residue | +1 through +5 |
| VI_CONTROL | 25, 26, 25 by residue | +1 through +5 |
| MI_VERSION | 15, 15, 14 by residue | 0 |
| Cached alias | 4 | 0 |
| No load | 3 | 0 |

Across the three boots, 41 delayed RI_REFRESH reads return the
old BANK bit and 46 return the new bit. RI_SELECT and VI_CONTROL
both exhibit the delay with stable values, while MI_VERSION and
the two resident controls retain their exact quiet costs.
The observations associate the extra wait with selected register
addresses near the refresh opportunity. The scope leaves the
internal sample point and the bias between visible cutoff and
physical refresh time unresolved. The per-phase return classes,
raw Count halves and missed-toggle witnesses are in the archive.

Both pinned native engines complete all 1,156 functional
visits. The selected ares passes the exact timing checks.
Mupen has 16 one-clock quiet mismatches on the two RI ports.
Both engines return the measured near-cutoff arms at their own
quiet phase costs. The ROM scores the stable exact controls and
retains the near RI/VI classes as observations.

The full reciprocal paths take about 660–664 ms of guest Count.
The 3093 cross-check takes about 404 ms. The existing #2497 Default
and RBH1 holdout pass on the candidate. Forward ROM SHA-256
`c2db90a062355b99ae4ae6983cb159f48a1d157a3c9115a57c53bd8c0200c68e`.
Addressed request SHA-256
`caf1fec0a4414310f3ab7090e98c1b238622d16b2fb773ff7418811fec03430e`.
[Fixture and decoder](../refresh.md#return-timing-of-one-register-load-at-a-bank-opportunity)

### ROS1 exact six-slot return and independently permuted holdout

The scored follow-up passes 1,156/1,156 visits on both new
direct SummerCart64 boots at H_SYNC 2047 and 868/868 at 3093.
Each 2047 boot adds 246 held-out register observations after
the 382 training-side timing or marker constraints. The 3093
boot adds 174 after 310. The common fit accommodates both
BANK directions, every DPC issue phase, and exact quiet
controls. The read cutoff and neighboring BANK polling epoch
have independent origins with a shared period.

| Capture | One compatible period from the host fit, CPU clocks per line | Scoped time |
| --- | ---: | ---: |
| 2047 forward | 3944.002782638 | 919 ms |
| 2047 reverse | 3944.002938314 | 918 ms |
| 3093 | 5958.371773629 | 908 ms |

These are feasible witnesses after the holdout, with the
period left free in the cartridge verdict. The independent
rational checker also reproduces feasibility on all three
prior console captures. Both pinned emulators return all
1,156 functional visits and fail the cartridge's training
fit. Ares matches the exact quiet controls, which isolates
its discrepancy to the fitted near-edge response. The original
#2497 Default and RBH1 scopes pass on the same source.

The measurements use enabled refresh. The separate enable
crossover remains open because [RHE1](../refresh.md#refresh-disable-at-the-bank-edge)
shows that a disable near BANK can stall the bus.

Forward ROM SHA-256
`fc5f97f84aaf1b6f3758557f42006b603e7a00c36ef742e3c30a45bd7ca2c1dc`.
Addressed request SHA-256
`1a3aedd20394d951b866b8e38141256947009defce8653adc49759a1a6bbcac5`.
[Scoring and phase reference](../refresh.md#return-timing-of-one-register-load-at-a-bank-opportunity)

### RRG1 release under controlled dirty state

#2497 `0x1a` and `0x1b` each passed 792 visits in opposite orders
on independent direct NTSC SummerCart64 cold boots. Both used an
Expansion Pak, a neutral four-port receiver, stopped VI with
H_SYNC 2047 and V_SYNC 0, and the RRA1 DPC phase reference.
The timed load at `0x80216240` always targeted physical
`0x1b2a00`. The ROM verified the realized phase, mask controls,
data guards and restoration on both boots.

| Order | Training markers | Held out contained / overlapping / incompatible | Verified-mask load visits | Visits resolving a unique hold |
| --- | ---: | ---: | ---: | ---: |
| Forward | 220 | 55 / 1 / 0 | 438 | 142 |
| Reverse | 215 | 51 / 2 / 0 | 438 | 163 |

The independently fitted load intervals admitted a hold of 54 RCP
clocks with a clean refreshed group and 56 with any dirty member in
that group on all 876 verified-mask load visits. A fixed BANK
premium conflicts with 228 visits. Charging two clocks for each
dirty member of the refreshed group conflicts with 29, and using
only the target's bit conflicts with at least 101. The post-status
observations show that new BANK 0 clears the tested bits `0x0200`
and `0x2000`, and new BANK 1 clears `0x1000`.

With legacy trace stores at physical `0x29f000`, mask `0x0400`
gives 54 / 56 clocks for new BANK 0 / 1. Moving the trace to
`0x1a6800` clears the observed mask after the final primer and
gives 54 / 54. Both orders also passed on the pre-repair build.
At its phase-overlapping reverse late cut, the original trace
address adds three CPU clocks to the load. The other ten
phase-overlapping placement comparisons and all 23
phase-overlapping status-read versus blind comparisons across
the four captures have zero timing difference. The packets
retain the unmatched visits.
This supports a dirty-group release cost at the tested geometry.
The original RRA1 and RMB1 host grades replay with the fixture's
legacy trace mask, and RRG1 reports the active timing fits
observationally.

The initial #2497 Default control stopped in RSA1 with
`BAD_COVERAGE`. The displaced and remote loads at +46 and +66 had
their usual stalls, but the fitted age intervals crossed the 12-
and 52-clock limits of the interior window. The compact schedule
now adds +34, +40, +52 and +58 at the existing six-clock residue
spacing. Two cold RSA1 controls passed all 442 visits. One shared
the failing capture's load phase and reproduced the original
+46 and +66 excess times. Its added +52 and +58 visits lie
entirely inside the graded window for both placements and BANK
directions. The final #2497 Default control passed all 48 RCS1
visits. The original RRA1 `0x10` passed its host check, and
RMB1 `0x02` passed all 1,080 in-ROM visits.

The pre-repair RMB1 control also passed the host slot check. The
final replay's row 122 observed 55 skipped slots, with CPU issue
age projected to start 0.001313 half CPU clocks after the last
compatible boundary. An independent VI-only projection includes
the observed slot. The original and revised host scorers produce
identical results on the exact final packet. The archive retains
the contradiction and the host grade.

Forward ROM SHA-256
`8faaf79960905bb64eb54bd22f73e56e5dc72220b3b54c5a37459d4a0ff6b148`.
Reverse ROM SHA-256
`c7c0e02f7854de76cddb57e64d3484792496ddec6cda3df570cdb76d226b81d4`.
Addressed request SHA-256
`7814e7e7d3809d7dc62294d9b2e889071c00516150d79d6ef171f991eebb183d`.
[Scope and phase reference](../refresh.md#dirty-group-release-crossover)

### RRA1 RAM admission at the ROS1 opcode slot

The two #2497 RRA1 profiles passed 1,106/1,106 visits each on direct
SummerCart64 cold boots with the Expansion Pak and neutral controller
fixture. The stopped startup VI retained H_SYNC 2047, V_SYNC 0 and
its inherited LEAP. Refresh stayed enabled. The test verified the
shared DPC origin, opening phase and cache tags. Both ROMs executed
the timed operation from `0x80216240`. The resident control took
four CPU clocks in every visit, and the post-close SYNC interval
was two clocks throughout both captures. The #2497 Default, ROS1
`0x0d` and RBH1 `0x08` scopes also passed.

| Order | Scope time | Marker constraints used for training | Held-out markers contained / overlapping / incompatible | Cutoff projection width at memory visits, CPU clocks |
| --- | ---: | ---: | ---: | ---: |
| Forward | 617.5 ms | 216 | 53 / 2 / 0 | 0.074–0.370 |
| Reverse | 616.8 ms | 216 | 49 / 3 / 0 | 0.092–0.349 |

The withheld projections use all fits from the training set.
The cutoff widths use the full fit after verifying the holdout.
The 23 forward and 26 reverse excluded markers all returned the
old BANK value with three extra clocks and independently showed
an unchanged BANK at the target opportunity. Of these, 23 forward
and 24 reverse had projections entirely within the old +3 window.
The remaining two projections overlap that window. All 49 markers
remain excluded from both fits.

The clean same-page SW, cold LW and uncached LW onset brackets fall
within −3.28 to +3.73 CPU clocks of the read cutoff across both
orders and BANK directions. The paired arm brackets leave a shared
onset possible and exclude a six-clock onset separation for the
same BANK and phase residue in these captures. Release falls within
77.39–83.42 for BANK 0 and 81.00–89.21 for BANK 1. In 17 of the
18 comparisons at matching arm, sweep order and phase residue,
the BANK 1 release bracket lies entirely after BANK 0. The range
of widths comes from the two adjacent observed timing classes and
the remaining cutoff uncertainty.

| Order | Onset width, CPU clocks | Onset brackets ≤2 clocks | Release width, CPU clocks | Release brackets ≤2 clocks |
| --- | ---: | ---: | ---: | ---: |
| Forward | 0.57–4.68 | 8/18 | 0.36–7.04 | 10/18 |
| Reverse | 0.45–3.97 | 10/18 | 0.39–3.91 | 10/18 |

The sparse cross-page arms also show delayed accesses and give
wider onset and release brackets. The near RAM timings and
boundary comparisons remain observational.

Forward ROM SHA-256
`30a1ee94c2b4e62e28885a20a2853ee430bf073e06a86f71c324d9ff75920299`.
Addressed request SHA-256
`177dc78db7575526b771471110e6f0e66947de51c21c2348cdcd10d229797914`.
[Fixture and decoder](../refresh.md#rdram-admission-relative-to-the-register-cutoff)

## RCD1 cached and uncached BANK admission

The two #2497 RCD1 profiles each passed 492 visits on two independent
NTSC N64 cold boots with the Expansion Pak and SummerCart64 direct
boot. A warm USB session passed the compact Default in 69.8 ms,
the existing 384-visit RCS1 sweep and both 492-visit RCD1 profiles.
[Fixture and decoder](../refresh.md#same-address-cpu-reads-at-a-bank-opportunity)

All arms use the same `LW` at physical word `0x1b2a00` and the same
dependent branch. `ri_collision_demand` acquires the DPC Count origin
before preparing the RAM fixture. The installed `rcd_sampler` gates
the final opening stamp at phases 0 and 3, with `LW` one cycle later.
`grade_demand` checks the realized phase, BANK brackets, returned
words and cache tags for each visit. Compact RCS1 retains its
existing Count gate and four surrounding pre-edge BANK brackets.

Cold measurements are in CPU clocks. The last column is the signed
refill-minus-word release contrast at the separated +20 through
+28 Count cuts. It subtracts each arm's quiet cost and accounts for
the differences in actual issue time within the projected aperture.

| Prime placement | Quiet uncached word | Quiet clean refill | Hot hit | Adjusted release contrast |
| --- | ---: | ---: | ---: | ---: |
| Same page, `0x1b2b00` | 37 | 39 | 5 | −3 to +3 |
| Displaced page, `0x1b3300` | 45 | 46 | 5 | −2 to +3 |

Each profile contributes 40 matched cold pairs at those cuts. Both
placements reached up to 84 extra clocks across their two demanding
arms. All four cold sweeps returned to quiet cost by the +40 Count
sample. The earliest blocked samples lie in the nominal −6 to 0 Count
cuts across the two arms and prime placements. Those issue intervals
overlap the projected edge, and the scouts and scored runs can show
different arms blocked at the same programmed cut. The separated
release data show similar delays after subtracting the activation
cost. The relative admission order and a distinct onset shift from
the displaced prime remain unresolved.

The raw packets, scoped ROMs and signed comparisons are archived at
`Accu64Validation/runs/cpu-word-line-same-refresh-admission-4855f70a/`.

## RCD1 quiet load return and branch dependencies

The #2497 `0x06` and `0x07` profiles each passed 576 visits on two
independent original NTSC N64 cold boots with an Expansion Pak and
SummerCart64 direct boot. Warm USB runs passed compact Default in
70.024 ms and passed all four RCD1 profiles. Each branch visit uses
the word at `0x1b2a00`, with
a prime at `0x1b2b00` for `0x06` or `0x1b3300` for `0x07`. The prime,
load and closing Count triplet are between the same two projected
BANK opportunities. Scanout is stopped and refresh remains enabled.
[Fixture and decoder](../refresh.md#returning-word-branch-and-delay-slot)

`ri_collision_demand` acquires the DPC Count origin before preparing
the operand. The copied `rdb_sampler` gates and verifies the final
opening stamp at all six CPU clock positions. The `LW` issues one
clock later. Each source combination runs in both BANK directions
and both visit orders. The compact RCS1 holdout uses its Count
residue gate and preceding BANK brackets.

The table gives exact independent-branch times in CPU clocks.
The paired `LW` phases share an RCP residue and differ in Count half.

| Prime placement and load | LW phase 1 or 4 | LW phase 2 or 5 | LW phase 0 or 3 |
| --- | ---: | ---: | ---: |
| Same page, uncached word | 36 | 35 | 36 |
| Same page, clean refill | 38 | 37 | 37 |
| Displaced page, uncached word | 44 | 43 | 43 |
| Displaced page, clean refill | 45 | 44 | 45 |
| Either page, hot hit | 4 | 4 | 4 |

Using the loaded register in the adjacent branch adds exactly one
clock at every phase. Selecting the loaded register in the delay
slot adds zero clocks with either branch source. Taken BNE and
BEQ give the same results. The quiet response can vary by one clock
with launch phase even when the branch and slot are independent.
The ROM grades each phase and source combination exactly. The
interval covers a quiet load return and its consumers. It leaves the
internal admission offset during an RI collision unresolved.

The scoped ROMs, raw packets and exact source comparisons are under
`Accu64Validation/runs/returning-word-source-and-slot-8f5623f6/`.

## RCS1 RI collision and independent refill

Two original NTSC direct cold boots passed the 384-visit
`RUN 2497 00000001` sweep. The 384-visit +16 Count refill scope
and the 672-visit six-phase scope passed separately. All 48 visits
of the cold compact scope passed. The menu-dispatched compact
test took 82.973 ms, within its 200 ms preflight budget.
[Fixture and decoder](../refresh.md#ri-read-at-a-bank-opportunity-with-a-cold-refill)

| Original-console profile | RI_REFRESH shot | RI_SELECT shot | Cached shot | No shot |
| --- | ---: | ---: | ---: | ---: |
| Far cold refill, full boots | 18–19 | 18–19 | 18–19 | 18–19 |
| Near +8 Count, full boots | 36–47 | 36–47 | 43–47 | 44–47 |
| Near +16 Count | 35–39 | 35–39 | 35–39 | 35–39 |
| Near +8 Count, all six CPU phases | 41–47 | 43–47 | 43–47 | 43–47 |

The cells give Count from the opening stamp to dependent data
use. The lower values in the full +8 RI arms occur when the
MMIO load pushes the refill past its gate. The six-phase capture
pairs each RI_REFRESH visit with available controls at matching
CPU-clock residues and overlapping shot and refill openings.
In 143 such RI_SELECT comparisons the RI_REFRESH-minus-RI_SELECT
contrast is −5…+3 Count. Cached and register-only shot controls
also give both signs. The narrower spread at +16 shows that
the refill delay falls as the demand moves later.

The #1588 holdout includes an unchanged BANK bit at a −16 Count
shot. Its issue bracket projects to −29…+17 Count, and the
observation 192 Count after its gate still reads the preceding
polarity. The closest RCS1 shots overlap that opening bracket.
Their quiet confirmation begins roughly 16 Count later, and
their cold refills take 45–46 Count in those visits. All recorded
BANK values change in the scored RCS1 scopes, including the visits
with a register-only refill slot. The archived matched diagnostic
moves both confirmations to the historical shot-relative gates
while keeping the CPU phase sweep. It also sees a changed bit in
all 672 visits. A second diagnostic adds the #1588 polling loop's
dependent use and three independent slots to the surrounding
BANK sampler. It retains the old bit in one rising RI_REFRESH
shot-only visit at −13 Count. The cold sibling reads the new bit
and takes 42 Count. A focused sweep at CPU phase zero also
retains the old bit in separate shot-only visits using RI_REFRESH
at −14 and RI_SELECT at −11. This establishes that a read of
RI_REFRESH is unnecessary for the observed loss of an update.
Moving the independent refill gate eight Count later leaves
the shot-relative confirmation schedule unchanged. On that boot,
phase-zero RI_REFRESH and RI_SELECT both retain the old bit at
−11 in shot-only visits. The RI_SELECT case repeats the same
visit position as in the preceding capture. The cold refills
still see the new bit and take 31–35 Count across the four shot
types. All five retained-BANK events in the three polling-cadence
diagnostics occur without a cold refill. The data leave the
service latency during a retained-BANK event unresolved.

The #1588 holdout passed its 120 body visits, two sets of 96
BANK edges and 84 shots. It observed 13 two-line intervals at
normal H_SYNC. The #2467 holdout passed all 1,728 visits with
48 missing first BANK transitions. The individual read, refill,
cache-tag and cadence checks remain scored. A sample maximum
or the presence of a missed BANK opportunity does not determine
either verdict.

The ares and Mupen64Plus source rebuilds reproduced the archived
#1588 emulator packets byte for byte. Both completed RCS1 and
saw the ordinary BANK changes. At the same +8 Count settings
the no-shot cold control took 50–55 Count in the ares rebuild and
47–51 in Mupen, compared with 44–47 on the original console.
Both exceed the ROM's 50-Count upper bound in individual controls.

The archive is indexed by the release ROM SHA-256
`4744994ff89062e7a39929c8ca5e60233c464bedb3b427960c6326a6895f381d`.

| Packet | SHA-256 |
| --- | --- |
| Original full A | `ba3fe8c482fea54ac5287c2e3a2c93c21d50497e0f35f84a706e28b6d1daf263` |
| Original full B | `896e5cabd2ac74264e608cd415edfaa6df82f7b02ba12fe6c87c871c79d441be` |
| Original +16 refill | `62cfd829e944f0d4dcd4e73f09ca706da09602f36b9748949807a9690ca16125` |
| Original six-phase | `707829c9d26c280d1cc2c4334cfa6a134fd9a4750629a19638a0ffe46993aea9` |
| Original compact cold | `a9ddd5f1a50f7216de03380bd8490b264b0e7b43c3226714b4fe4a784eb35cfb` |
| Original #1588 | `03b0b73f1d5aaad303570120037f7cd06571c7701a3f20fa3bbdac728fca43b4` |
| Original #2467 | `df5c77e0c673df405295c3abc06604815dad8a6c61eac33e9156574b755739b9` |
| Original shot-relative confirmation | `c6ff28510d65ec8a9dd1e3db2b0ce0333ed9c2c8421e0b4bf38fc1c60f248240` |
| Original adjusted polling cadence | `dd941b3fa6a2c6b6578e5756a27bf0ce373ca2797a48bf4018dfd043ec35b00a` |
| Original phase-zero focus | `d6135d2b164949d9c79adc55f43329ae7faf96cd1b79115911482d8843ff4188` |
| Original phase-zero focus, +16 refill | `ef997501a08edc933e43bb4459c590b75bfbd4dd866f9ea1cb844c88000b456b` |
| ares | `1aa608b823001e2c7305e931c838425a639c76880aa8f55230709d5f4401a16d` |
| Mupen64Plus | `1fc609d5f8487975ab600644dfe5bf297b6e0c0ccc0df3540ed6752b127a6607` |

## FST1 store width and cartridge fetch handoff

Two independent direct NTSC SummerCart64 Expansion Pak boots passed all
192 visits and 192 RI- and phase-matched signed comparisons per boot.
Parameters 0 and 1 start in opposite orders. Both PI tuples were inherited
as `40/12/07/03` and `ff/ff/00/03`. The selected cartridge entry
begins at `0x3fa800` in the forward ROM and
`0x3fa800` in the reverse ROM, with the same page offset
for every body. The cached JALR is at `0x801a6244`.
[Fixture and decoder](../memory-map.md#fst1-store-width-and-cartridge-fetch-handoff)

Eight SWs to halted DMEM add 12–13 Count in the issue window and
13–14 through caller return over their NOP sham. The eight aligned SDs
match both intervals phase by phase and preserve each low word. With
uncached RDRAM and both SD words visible, eight SDs add 10 Count in
issue and 10–11 through caller return over eight SWs. The single SD
and SW caller spans agree at both destinations. The DMEM SW train
matches the approximate occupancy predicted by the two-SClock word
request. The width-dependent RDRAM service and the indistinguishable
DMEM widths constrain CPU-visible timing without isolating an
individual external write-retirement edge.

The single cached SW in the JALR delay slot shifts the caller-to-ROM
stamp by +2 Count and the full caller span by +1…+2. At PCs two and
four instructions before JALR the caller excess is +1…+2 and 0…+2
Count, respectively. At eight instructions it is zero. The all-NOP
entry stamp is 327–328 Count from the caller opening. Its full short
DMEM caller span is 990–991 Count. Both measurements include the
fixed eight-slot pad before JALR.

Signed excess in Count at matched entry, issue and full caller cuts.

| Target and contrast | SC64 entry / issue / caller | Ares entry / issue / caller | Mupen entry / issue / caller |
|---|---|---|---|
| dmem sw1 − nop1 | +0 / +2 / +3 | +0 / +3…+4 / +3…+4 | +0 / +2…+3 / +2…+3 |
| dmem sd1 − nop1 | +0 / +2 / +3 | +0 / +3…+4 / +3…+4 | +0 / +2…+3 / +2…+3 |
| dmem sd1 − sw1 | +0 / +0 / +0 | +0 / +0 / +0 | +0 / +0 / +0 |
| dmem sw8 − nop8 | +0 / +12…+13 / +13…+14 | +0 / +31…+32 / +31…+32 | +0 / +22…+23 / +22…+23 |
| dmem sd8 − nop8 | +0 / +12…+13 / +13…+14 | +0 / +31…+32 / +31…+32 | +0 / +22…+23 / +22…+23 |
| dmem sd8 − sw8 | +0 / +0 / +0 | +0 / +0 / +0 | +0 / +0 / +0 |
| dmem delay − nop1 | +2 / -1…+0 / +1…+2 | +3…+4 / +0 / +3…+4 | +2…+3 / +0 / +2…+3 |
| dmem early2 − nop1 | +1…+2 / +0 / +1…+2 | +2…+3 / +0 / +2…+3 | +1…+2 / +0 / +1…+2 |
| dmem early4 − nop1 | +0…+2 / +0 / +0…+2 | +1…+2 / +0 / +1…+2 | +0…+1 / +0 / +0…+1 |
| dmem early8 − nop1 | +0 / +0 / +0 | +0 / +0 / +0 | +0 / +0 / +0 |
| ram sw1 − nop1 | +0 / +9 / +6 | +0 / +6…+7 / +6…+7 | +0 / +6…+10 / +2…+10 |
| ram sd1 − nop1 | +0 / +9…+10 / +6 | +0 / +7…+8 / +7…+8 | +0 / +6…+11 / +2…+7 |
| ram sd1 − sw1 | +0 / +0…+1 / +0 | +0 / +0…+1 / +0…+1 | +0 / -3…+1 / -3…+1 |
| ram sw8 − nop8 | +0 / +41 / +37…+38 | +0 / +55…+56 / +55…+57 | +0 / +51…+56 / +47…+52 |
| ram sd8 − nop8 | +0 / +51 / +48 | +0 / +61…+62 / +61…+63 | +0 / +52…+56 / +48…+53 |
| ram sd8 − sw8 | +0 / +10 / +10…+11 | +0 / +6 / +6 | +0 / +0…+2 / +0…+2 |

The exact forward-first ROM also ran in the staged ares and Mupen
reference components under archived lock `8f17f4f4f078ed19674e6da25f701eaba20d724f7bb17b50d9dffcd577214e58`. Each preserves
all payload and guard checks. These runs use the available promote-21
reference binaries. The short DMEM NOP entry and full caller span are
275–276 and 1238–1239 Count in
ares, and 10 and 60
in Mupen. The later emulator implementations named in the
handoff were available as archived receipts for the original CPW1 ROM.

The Default row took 99.427 ms through the USB dispatch and
completion marker. Warm FST1 passes all 192 visits before and after
CPW1, which passes all 288 visits at parameter 1. The packed CPW1 offset `0x3f8430` leaves its cartridge timing gate inactive. All 72 matched cartridge store contrasts were compared with the original CPW1 packet. The signed issue intervals match exactly. The retained NOP slope is 108 Count per additional opcode.
The provisional warm run returned zero visits with PI_STATUS `0x008`
and MI_INTR `0x018` before the measurement. The final fixture accepts
that idle USB latch and verifies that it stays unchanged. The
provisional warm failure is retained. The host suite ran 194 checks
with ten optional skips.

| Capture | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| cold-a | `bf3c74cce1c94529a74d328137cf36115348fa9ff47b9a4dad43bb70774058e3` | `71128e16ee64f279b75ebbb0da23b6867c6eec0f0c3bc435f5062437ea81d091` |
| cold-b | `acb1d58c2fe272adf9db3860a3ce70af5f8e8dd5dd9e42d90672443d4f32968b` | `16940e410682715b1b25b636b8ded0301771404cd1e7478d304a78e148b7e090` |
| Warm controls | `4dc83e7ce793bdf629be465e636afbcd5eef07f27d461f0586e36bae655b9d9d` | See the three-run receipt |

The scoped code revision is `9606950d739d8c957b4529cc01825264756094fe`. The addressed request SHA-256 is
`09917163c1354d0f9c8336629546401c2304d5e01ccb4447a1cdc5cb3fbe589d`. The qualified ROMs, raw packets, holdout comparison and
native receipts are retained under `Accu64Validation/runs/bf3c74cce1c94529a74d328137cf36115348fa9ff47b9a4dad43bb70774058e3`.

## VSB1 dirty victim placement with VI off

Two original NTSC SummerCart64 Expansion Pak boots passed all 108
visits and 126 matched contrasts each. The original #2467 parameter-1
VSC1 profile passed all 480 visits on the same candidate. The VSB1
selectors use the inherited pre-field VI state with H_SYNC 2047,
V_TOTAL zero, LEAP zero, pixels off and ordinary RI refresh.
[Fixture and decoder](../refresh.md#dirty-victim-placement-before-the-first-vi-field)

With five one-word allocations, the first SW takes
23…24 Count near and 20
Count at either remote placement, in both clean and dirty controls.
The full dirty issue span falls from 167…168 to
128 Count at either remote placement. Removing
the matched clean placement contrast leaves a 34–35 Count saving.
The saving falls to 21 Count with 128 NOPs between allocations.
The final allocator and dependent read of the fixed guard retain their
own brackets.

The separate I-cache refill adds 25–26 Count to the dirty one-word
train at each placement. The matched bank interaction is still
-37…-36 Count. The split eight-word groups use the same five D-cache
indices and show the comparable bank effect. All tag identities, full data
and guard checks passed. The tag scout is preserved. The clean and dirty
victim lines both reported the valid TagLo encoding, and the final fixture
checks the actual published backing words for the writeback witness.

Signed issue spans in Count. Interaction is the dirty placement contrast
with the matching clean placement contrast subtracted.

| Schedule | Same-device bank issue vs near | Other-device issue vs near | Same-device bank interaction | Other-device interaction |
|---|---|---|---|---|
| one-line one-word | -4…-3 | -4…-3 | -1…+0 | -1…+0 |
| one-line four-word | -4…-3 | -4…-3 | +0 | +0 |
| five-line one-word | -40…-39 | -40…-39 | -35…-34 | -35…-34 |
| five-line four-word | -39 | -39 | -36…-35 | -36 |
| five-line one-word drain | -25 | -25 | -21 | -21 |
| five-line four-word drain | -24 | -24 | -21 | -21 |
| five-line one-word I refill | -40…-39 | -40…-39 | -37…-36 | -37…-36 |
| five-line four-word I refill | -40…-39 | -40…-39 | -35 | -36…-34 |
| split eight-word groups | -40…-39 | -40…-39 | -36 | -36 |

The two exact forward-first native replays under promote-21 lock
`8f17f4f4f078ed19674e6da25f701eaba20d724f7bb17b50d9dffcd577214e58` pass all tag, data and guard checks. Their scored timing
retains the remote five-line excess. For the next-bank dirty one-word
train, ares measures 170
Count and Mupen 169…170
Count, versus 128 on the console. The later
research binaries named in the handoff are retained as archived manifests
and evidence for the original game observer.

This scope requires ROM-direct cold selection ahead of the first VI field.
The inherited setup does not occur during Default dispatch. Host
validation ran 194 checks with ten optional skips.

| Capture | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| cold-a | `56abd643383591a66b48262f589dc980a1daec54429e58f0f2efeddc55152f35` | `a141b8678c084bb4224072bcf070fa88adaa9e09e7857e6b7bdc3931ffa721e6` |
| cold-b | `bed6dafffab5f1a3b86e38ecfab7caa4125488b5478164a3f06573e6fc927824` | `aa2a866afad900f2bfbc742010a1031c56691b0cd9efc8e786ee5c84758fb691` |
| holdout | `f81e0ca41427492bef7eeec798e4467e0081a255ee174d728aa2566ad0455df0` | `0b3bd00982dd5f750ba1d1968e9b120545f958d60101b291f8c43ab101d1b3e0` |

The scoped code revision is `f84be00e979f2329c52908ecec3a59a7b228177c`. The addressed request SHA-256 is
`50926a8057bc0aa80e6f85be080daefb64b0da3980843ef53ef0e3c06daff216`. Cartridges, raw packets and phase joins are under
`Accu64Validation/runs/56abd643383591a66b48262f589dc980a1daec54429e58f0f2efeddc55152f35`.

## FSP1 store position during cartridge fetch

Two independent NTSC SummerCart64 ROM-direct boots of #2514 pass all
144 visits and 288 phase- and RI-matched comparisons per boot. Both ROMs
have the first body at cartridge offset `0x3fbe00` and a body stride
of `0xa00`. The warmed caller JALR is at `0x801a6244`. The RDRAM
sink starts at `0x1b0a00`, and the positional stores use addresses
`0x1b0a30` and `0x1b0a38` in the same guarded line.
[Fixture and decoder](../memory-map.md#fsp1-store-position-during-cartridge-fetch)

All timings are Count differences from the same-phase NOP8 control.
The opening-to-entry, internal issue and ordered-load spans are separate.
The complete call includes the return to the warmed caller.

| Store arrangement | Entry | Issue | Ordered load | Complete call |
| --- | ---: | ---: | ---: | ---: |
| SW first only | 0 | +9 | −3 | +6 |
| SW last only | 0 | +9 | −3 | +6 |
| SW endpoints | 0 | +14 | −4…−3 | +10…+11 |
| SW last two | 0 | +14 | −4…−3 | +10…+11 |
| SW all eight | 0 | +41 | −4…−3 | +37…+38 |
| SD first only | 0 | +9 | −3 | +6 |
| SD last only | 0 | +9…+10 | −4…−3 | +6 |
| SD endpoints | 0 | +15 | −3 | +12 |
| SD last two | 0 | +15 | −3 | +12 |
| SD all eight | 0 | +51 | −3 | +48 |
| NOP with entry stamp one opcode later | +108 | −108 | 0 | 0 |

The second SW adds 5 Count in the issue span. The second SD adds
5–6 Count. The endpoints and last-two arrangements produce equal
results phase by phase for each width. Moving the entry stamp past
one NOP moves the same 108 Count out of the issue span on every visit.
These apertures measure CPU-visible timing including uncached
instruction fetch. The per-visit result scores the absolute and signed
bands, with allowance for the half-rate Count and ordered-load rounding.

The compact Default dispatch takes 96.646 ms through USB test end.
It passes before and after a warm sequence of #2511 parameter 1
and #2471 parameter 1. The 192 #2511 outcomes and all six decoded
timing spans agree per phase and direction with the original reverse
packet. #2471 passes all 288 visits and preserves the signed issue span
in each of its 72 matched cartridge store comparisons.

Shared reference replays of the exact #2514 parameter 0 ROM
complete all 144 visits and preserve the guards. The absolute timing
gate is keyed to the original-console firmware. Ares `84c21368`
moves +135…+136 Count into entry with the moved stamp. Mupen
`04b9a397` moves +112…+113 Count. Both make the opposite move
in issue and preserve the complete NOP caller span. These binaries
are the available selected references. The `abridge` and `mbridge`
receipts in the handoff measure #2511. The replay archive retains
the exact FSP1 component identities and phase-matched comparisons.

| Capture | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward-first | `8ee4cbefb45ba73ea04880d5b25bcc9c29b029379dca82d09800d2f83d724ed2` | `1ddc0d9c11a6474e861472cdf858ad67e85ff87ab8034a08aae099a9cedd2030` |
| Reverse-first | `1b415e148b16b045e211e42bffc42adfeda08b680922e4d4f71a7cc5f9f3bbce` | `b073e9900d84abacbb00a1d44cac74ebfcea695c0e96d66be807106b76b48955` |

The archive is indexed by the forward-first ROM hash. It preserves the
request revision
`79ca6b7741d8576919ed7b4b244a34bc0a075da6bee6e3a99f11876fe5e1a04f`,
the scout, both cold boots, the warm sequence, and the native packets.

## FPR1 row priming during cartridge fetch

Parameters 2 and 3 of #2514 pass 144 visits each on separate direct
SummerCart64 NTSC Expansion Pak boots. All 204 signed comparisons per
boot have matching Count phases and overlapping BANK-relative openings.
The caller JALR remains at `0x801a6244`. In the qualified ROM the first
cartridge replica starts at offset `0x3fca00`. Real primes take 21–22
Count. The caller opens 93–99 Count after the prime's opening stamp.
RI BANK remains the same through the return. The final stamp follows
the opening BANK bracket's lower endpoint by at most 2,488 Count.

| Body | Sham or either displaced prime, issue / ordered / caller (Count) | Sink-row prime, issue / ordered / caller (Count) |
| --- | --- | --- |
| NOP8 | 972 / 343–344 / 1752–1753 | 972 / 340–341 / 1749–1750 |
| First SW | 981 / 340–341 / 1758–1759 | 976–977 / 340–341 / 1753–1755 |
| First SD | 981 / 340–341 / 1758–1759 | 978 / 340–341 / 1755–1756 |

Entry stays at 327–328 Count in every treatment. The sink-row prime
removes 3 Count from NOP8's ordered load, 4–5 from SW issue, and 3
from SD issue in matched phases. The later load in both store bodies
already takes 340–341 Count. With the sink open, SW still adds 4–5
Count and SD adds 6 Count to issue against NOP8. The initial penalty
therefore depends on which access first reaches the sink row. The
remaining posted-store costs are distinct from that initial row cost.

Ares `7c0c3c2d` gives 339–340 Count for the NOP8 ordered load in all
four treatments and leaves both stores' issue spans unchanged.
Mupen `cdc6e7c6` responds to the sink-row prime with a 4-Count reduction
in the NOP8 ordered load. Its SW and SD issue spans stay the same
across treatments. Both runners complete the functional checks. The
timing grade applies to the qualified SummerCart64 identity. Both
emulators were rebuilt from their pinned source commits and reproduce
all four archived FST1 and FSP1 guest packets byte for byte. The rebuild
manifests differ from the earlier manifests.

Original-console FSP1 and FST1 holdouts match every archived result
word and all six timing brackets by phase and visit.

| Parameter | Raw packet SHA-256 |
| ---: | --- |
| 2 | `e5700c90157694a63392945a75e52ebeac6cea6da4a343710bb2c2a05d51cac1` |
| 3 | `fb66cb13def8d236f8548726cf70078900b2bff557f8bb8284cdb85aec6d4354` |

The raw captures, ROMs, and archived and rebuilt native references are
indexed by unselected ROM SHA-256
`c95f2d2788253926fe016a36fa54b1c32b20485ee4f0dcf783e55091c613a30a`
under `Accu64Validation/runs/`.
[Fixture and decoder](../memory-map.md#fpr1-row-priming-during-cartridge-fetch)

## PFC1 PI cursor during cartridge opcode fetch

Two independent direct NTSC SummerCart64 boots pass all 96 visits
each. Both cover six opening phases in both orders. The ROM bodies
start at cartridge offset `0x406400` with a stride of `0xa00`.
The cached JALR is at `0x801a6224`, its first returned cursor load
is at `0x801a622c`, and the cached controls execute at `0x801a6400`.
The compact Default dispatch takes 87.721 ms from USB RUN to test
end. It passes before and after warm FSP1 and FST1. The 144 FSP1
and 192 FST1 holdout visits preserve all six decoded timing spans
against their original reverse-order packets.
[Fixture and decoder](../memory-map.md#pfc1-pi-cursor-during-cartridge-opcode-fetch)

All deltas are in bytes from the physical probe instruction.
The two ROM shams use the JR delay-slot address. The cached LW
control uses its cartridge data address. The cached sham reports
change from its incoming cursor.

| Probe | SC64 at probe | apin / mpin at probe | apipe / mpipe at probe | Final cursor, all builds |
| --- | ---: | ---: | ---: | ---: |
| ROM NOP sham | | | | +4 |
| Early LW at body +24 | +8 | +4 | +12 | +40 |
| LW immediately before JR | +8 | +4 | +12 | +12 |
| LW in JR delay slot | +4 | +4 | +4 | +4 |
| Taken branch sham | | | | +4 |
| LW in taken-branch delay slot | +16 | +4 | +4 | +20 |
| Cached sham | 0 | 0 | 0 | 0 |
| Cached cartridge data LW | +4 | +4 | +4 | +4 |

The two pre-JR readbacks point beyond the following opcode.
The JR delay-slot readback already equals the final cursor. In
the taken-branch delay slot, the readback is the branch target
plus four bytes. Both branch arms reach the target according
to their control-flow marker. Individual bus reads between the
observations remain unresolved. Each ROM arm finishes at body
+64 and both cached return reads agree. PI busy and error bits
remain clear. The raw values repeat at every measured phase.

The exact parameter 0 ROM also completed all 96 functional visits
with the pinned `apin` and `mpin` and the two SHA-verified
`apipe` and `mpipe` trial builds. All four reproduce every
terminal cursor. The revised models advance the pre-JR probes by an
extra word relative to SC64 and trail the taken-branch probe by
three words. Every native visit joins both physical packets on arm,
order direction, CPU phase and overlapping RI opening. The original
firmware identity enables the guest's exact readback score. The
archive retains both cold packets, the warm holdouts, each native
identity and the signed comparisons.

| Capture | ROM SHA-256 | Packet SHA-256 |
| --- | --- | --- |
| Forward-first | `3fddcfe10eed797c31ad8aae545f86dd156653e64c721fe0fdff818b4dc63def` | `0dea13efd06be381878dd0da93bdb24dd9fd8ace3f84736fbae525a77c911dba` |
| Reverse-first | `2d1c526334bc7d52030c4d8b289ae884a431d53a92c2cbbe70d3d057417d623d` | `973465964c70cc5b2ece2ef6caa9ac85154a3c4ee0ba413f32b506e3996dc40b` |

The archive is indexed by the forward-first ROM hash. The addressed
request SHA-256 is
`fd5ad52c1606326115eeb4afd7abfedfee715099bcaff2e6bdb5c1a142f960b1`.

### Cartridge cursor timing checkpoints

Parameter 2 crosses six measured CPU/RCP opening phases with the
original and tapped bodies in both orders. The Count halves agree on
the individual-cycle tap predictions. Each tap replaces a NOP and
the whole span agrees with the untapped body at each phase.

| Cursor placement | First tap | Second tap | Cached close |
| --- | --- | --- | --- |
| Early LW | 1,736 / 1,735 / 1,734 | 2,189 / 2,188 / 2,187 | 3,488 / 3,487 / 3,486 |
| Taken branch delay slot | 2,600 / 2,599 / 2,598 | 3,055 / 3,054 / 3,053 | 3,056 / 3,055 / 3,054 |

Times are CPU clocks from the last opening Count stamp, in CPU/RCP
phase-residue order. The early cuts enclose 453 clocks around the
LW. The taken-branch cuts enclose 455 clocks across the branch,
cursor LW and transfer to the taken target. The ROM scores both
cuts independently of the full-span observation. The cursor still
reports LW+8 and LW+16 for the early and branch paths respectively.
The spans constrain when the CPU reaches those observations.

The exact ROM and both console packets are retained in
`runs/7916145d3ec87bdb0cda078013d844a8ece29f8777cc03ec64f80d9580a8ff9c`.

### DPC-referenced launch across cartridge and native boots

PFC1 parameter `0x02` now gates the actual launch from the observed
DPC origin regardless of cartridge identity. Two independent direct
NTSC SummerCart64 cold boots each pass 72 visits. Every tap,
enclosing interval and cursor matches the prior hardware packet
at the same measured phase and intersecting BANK opening. The
cached JALR and cursor read retain their original addresses.

Pinned Mupen m580 matches all 72 enclosing intervals and both
cursor values when compared at the observed phase. The branch
tap at body offset `+36` still returns 107–108 Count early.
The other taps are within one Count. Mupen m575 matches 8/72
enclosing intervals and all cursor values. Its remaining
enclosing errors are −1 or +1 CPU clock and its `+36` tap
also reports 107–108 Count early.

The DPC-referenced FST1 selectors `0x02` and `0x03` reproduce
all six timing spans in 192/192 reciprocal visits. FSP1 selectors
`0x04` and `0x05` reproduce 144/144. Their matching NOP shams
retain the same warmed caller and NTSC H_SYNC period 3093.
All physical and native comparisons join the measured phase
and an intersecting BANK bracket. For m580, the FSP1 NOP8
issue interval is exact at all 12 samples. Its ordered-load
and caller intervals each remain 1–2 Count early. Subtracting
the matched NOP8 makes the first-word-store contrast exact in
all 12 pairs, including the caller interval. The eight-store
caller contrast still differs by −1 or +1 Count. These are
direct comparisons at the measured opening.

The run archive is
`Accu64Validation/runs/cart-cursor-native-origin-37e1add570f5-scoped/`.
The addressed request SHA-256 is
`37e1add570f55414b2dfc71aeb4e43586d386cf90f98f9379bb0a6216f8358d1`.

## PBA1 cartridge reads against occupied PI

The two direct SC64 orders passed 528 visits each for the posted
write and 396 each for read-only DMA. The cached shams retained
their exact return lengths. The gated opening resolved all six
CPU phases, with a fresh RI BANK bracket before each offer.
[Fixture](../memory-map.md#pba1-cartridge-word-service-during-pi-busy)

At the first eight posted-write cuts, the occupied PI delivers the
posted word to either the cartridge opcode or the uncached data LW.
The CPU executes the alternate immediate in the cartridge delay slot.
Both visits set PI error and leave the cursor at the posted write's
terminal address. The independent shams observe IO_BUSY and leave
error clear. The occupied path closes in 1,215 or 1,216 CPU clocks
for the opcode and 1,213 or 1,214 for the data LW across this sweep.

At the 392-trip cut, JALR follows the offer stamp by 589–590 Count.
The data LW reads the normal word and advances the cursor to the ROM
probe plus four at all six phases. The opcode still executes the
latch marker and sets error at phases 1 and 4. At the other four
phases it executes the ROM marker and advances the cursor. Both
cached controls see IO_BUSY clear at their later status aperture.
At 408 and 512 trips both cartridge reads take the ordinary path.
These observations distinguish a busy reply and a successful ROM
reply, with the internal acceptance instant unresolved.

During read-only DMA an early LW returns the seeded header word
`80371240` and sets PI error. The DMA payload is a separate word
`74ced85a` in the private sink. The request leaves the DMA
cursor on its descriptor. At the 408-trip cut the returned word
still comes from the seed, while the post-return status sees
PI interrupt and error with DMA_BUSY clear. Both shams report
DMA_BUSY with the terminal source cursor already visible. At
512 trips the data LW returns the probe word and advances its
own cursor. The DMA transfers all 64 bytes and leaves both guards
intact at each cut.

The unused successor produces no cartridge cursor evidence with
idle PI. The redirect remains a useful no-use control in both
rows. It leaves speculative busy admission unresolved. The DMA
row executes only the cached pieces and uses a data LW for
the occupied reply.

On the exact forward ROM, ares a1180 and Mupen m1202 complete all
528 posted-write visits and fail the joint grade. At the first
cut ares executes the latch marker in 432 CPU clocks with error
clear. Mupen executes the normal ROM marker in 1,223–1,224 clocks
with error clear. Both execute the ROM marker in all six phases at
392 trips. The original #2515 holdout completes on all four named
builds.

The compact rows retain 192 posted-write visits and 144 DMA visits.
The USB RUN-to-end measurements are 69.442–76.904 ms and
63.878–71.747 ms, respectively, in a sequence that also passes all
96 PFC1 holdout visits. The scorer rejects an incorrectly deferred
cartridge opcode in all 50 occupied opcode cases per expanded boot
and all 14 in Default. It rejects a missing DMA contention error
at 54 early LW visits per expanded boot and 12 in Default. All six
DMA release LW visits per boot reject a substituted successful ROM
read.

The qualification archive is
`Accu64Validation/runs/pi-busy-opcode-acceptance-19c81819a6cd-scoped/`.

## RFG1 blank H_SYNC during refresh gating

On the direct NTSC SummerCart64 with an Expansion Pak, both cold
boots of #2532 profile 1 passed all 36 visits. All 248 corresponding
BANK brackets intersect across the two boots, and the observed parity
sequences agree. The compact scope passed 18 visits in 72.753 ms of
guest time. The unselected Default ROM dispatched #2532 in 96.172 ms.
A single warm boot ran #2493, #2532, #1230 and #2532 in that order,
with both #2532 dispatches passing at 89.598 and 99.597 ms. The separate
cold #2493 profile 1 holdout also passed. All times are from USB
dispatch to test end except the stated guest time.

The short and long within-line controls preserve every projected BANK
opportunity. A similarly long pause placed across the first projected
opportunity suppresses just that edge. The next observed edge lands
on the second projected opportunity, as in the idle and sham controls.
Both pre-gate BANK values remain stable while gated and are echoed
after restoration. The final sampler's individual RI reads all take
14–15 Count. The tabulated pause lengths include both store brackets.
Edge locations are relative to the predicted last pre-gate edge.

| Gated arm | Enclosing pause length, Count | First BANK bracket after close, Count | Pre-to-post phase residual, Count |
| --- | ---: | ---: | ---: |
| Short within-line | 235–243 | +920…+1074 | −140…+127 |
| Long within-line | 481–489 | +919…+1074 | −140…+127 |
| Cross one opportunity | 484–489 | +1903…+2058 | −142…+127 |

The residual envelope includes the uncertainty of both edge trains.
Ares `b470ab74` passes every idle and sham visit and shifts the
short-gate edge to +1165…+1319 Count. Its longer pauses both produce
a first edge near +1411…+1566. The matched rebuild at `857ac818`
produces the same packet with FREE_HSYNC off. With FREE_HSYNC on,
all 36 visits pass. Mupen `f7dacae6` follows the nominal train but
adds extra BANK reversals in nine sham or gated visits. For example,
all four crossing shams see a flip across the closing same-value
store, in addition to the ordinary edge during the interval.

The first scored draft captured an outlier 33-Count RI bracket
immediately after a redundant sham readback. The read itself began on
schedule and the surrounding BANK brackets matched. The final sampler
uses the next scheduled read as its echo. Both original-console boots
and the compact scope retain the resulting 14–15 Count aperture
without a change to the bounds.

| Evidence | SHA-256 |
| --- | --- |
| Scoped ROM | `60f8aab1ad6db78f947a88405c0ec95be35ecc8672e2f336c646ee33c91e8034` |
| Original cold A raw | `74dc0274263b36ba0fa816f5e2fa008478afaa79c24b4f265c0eb784f1c65ec1` |
| Original cold B raw | `20381c821a25c8355729caef1f55ab5e72cd4346cc8b58cfbe51bd9f51fa9cf6` |
| Compact cold raw | `773dc3d6206b80288fab994f61c7e61f4325cc2eb48f321d2d30d0ea00c33017` |
| Ares FREE_HSYNC raw | `ee0a1a5205d218df449703d1d914c1bfd7b435b912ec62a57c6020f968ab013f` |

The TAS-Mini archive indexed by the scoped ROM hash retains the ROMs,
scouts, checked packets, native identities and source bundle.
[Fixture and decoder](../refresh.md#bank-phase-across-the-automatic-refresh-gate)

## MID1 MI mask delivery to Cause.IP2 during DMA

[#2676 MID1](../cpu.md#mi-mask-delivery-to-causeip2-during-dma)
passed two independent ROM-direct NTSC SummerCart64 cold scopes,
one each for SP and PI, and both reciprocal-order scopes during
a separate warm sequence. Each full scope retained 2,400 visits
and 1,200 phase-matched parked/busy pairs. The warm sequence
also passed #2458 Default and its guarded phase sweep. The MID1
compact preflight passed in 160.744 ms, and warm compact runs
took 160.995 and 139.506 ms.

Both mask directions first reached the new IP2 level at CPU
clock +12 in RCP phases 0, 2, 3 and 5, and at +13 in phases
1 and 4. The immediately preceding probe still saw the old
level in every group. Set and clear each gave a signed
first-new shift of zero between parked and active transfers.
The one-clock probe brackets give a shift interval of −1 to
+1 CPU clocks. The enclosing SW and zero-command runs each
took 69 CPU clocks, including their resident sled. These
observations measure visibility to Cause, which includes
the propagation from MI through the CPU interrupt input.

| Transfer | Nominal issue age in Count | Extra clocks for the matched RDRAM read |
| --- | ---: | ---: |
| SP | 192 | +21…+26 |
| SP | 208 | +13…+19 |
| PI | 1170 | +25…+30 |
| PI | 1190 | +3 |

A PI scout from +192 through +4,272 Count first found a
pressured RDRAM read at the initial destination burst. The
early busy visits showed an unchanged destination cursor
and zero RDRAM delay. A six-phase sweep around the burst
separated the longer contention window from the following
row-reuse window. The final PI arms use those two observed
conditions. Both verify the active PI cursor and final DMA
data, with PI interrupts masked at MI.

The handoff's archived ares build `e2a01e8b` passed the exact
guards in both scopes. Its paired first-new shift reached
+39 CPU clocks during SP and +14 during PI. Archived Mupen
`274ffb17` passed the SP exact guards and reached +24 clocks
of shift. In the PI scope it retained the starting RDRAM
cursor at the live checkpoint for 624 active visits, while
the original console had advanced. The PI guest verdict
reports that activity-witness difference. The polarity and
terminal data remain available in the raw packet.

The cold SP and PI scope SHA-256 hashes are
`4f89002724838c76ecf1a6fe78d14f12e90d42b596dac3d2f17ef41a0e43565a`
and `65a1ef235875fcbe98829fbd2ad6d4cb17b975faa2d2305e92726971683c264d`.
The archive under the SP hash in `Accu64Validation/runs/` retains
both ROMs, the raw comparisons, the sealed reference lock and the
addressed request SHA-256
`649107a1afd13e5cd1cb9191bfebb5d742134a08b2cb052ab90a40e6f7c76900`.

## MMD1 MODE and MASK ordering

#2681 uses the MPT1 cached worker on NTSC TAS-Mini with an Expansion
Pak and direct SummerCart64 boot. Both reciprocal six-phase scopes
cover 2,928 visits. Each opening matched its read-only or Cause sham
control at the same phase and overlapping RI age. Two orders retained
the same CPU-clock intervals and IP2 samples. The compact profile
checks 288 visits and took 95–107 ms on three warm USB dispatches.
The cold scopes retained MODE length 127 and the warm scopes
retained length 43. The original #1438 and #2468 parameters 0, 1
and 2 passed in the same warm session.

During integration, cold Default shifted the CPU/RCP phase by one
class relative to the Count labels. The no-store MI_VERSION rows
identify a unique phase origin in each run. The scorer uses it for
the exact issue, readback and Cause checks on the independent rows.

| Adjacent stores | Issue clocks | Through VERSION, MASK or MODE |
| ---: | ---: | ---: |
| 0 or 4 | 17 | 37–38 |
| 5 | 18–19 | 39–40 |
| 8 | 24–25 | 45–46 |
| 16 | 40–41 | 61–62 |

At the same opening, grouped and alternating orders give the same
issue, readback and total intervals as the reciprocal order and
homogeneous trains of equal length. The issue-only control gives
the same issue interval. Seven idle slots between the groups leave
a one-clock issue cost in phases 0 and 2 modulo three. Eight idle
slots remove the issue cost in every measured phase. Reversing the
transition across that sweep leaves both intervals unchanged.

For a lone MASK write, IP2 is low at the original read slot and
high by the +8 tap. At +4 it is high in classes 0 and 2 and low
in class 1. After any of the eight-write prefixes, IP2 stays low
at +9, is high only in class 1 at +10, and is high in all classes
at +11. The preceding MODE and MASK order gives the same edge
at the available resolution.

The five-store knee and eight- and sixteen-store MASK excess agree
with MPT1. The [archived SAM1 controls](../memory-map.md#absent-rdram-load-and-mode-timing-from-sp-dmem)
measure separated MODE writes interleaved with DMEM stores. Their
marginal cost concerns that loop. The present equal-composition
controls show no resolved direction-dependent cost in the quiet
window. A shared CPU-visible cadence fits the measurements, which
leave MI's internal service and bus wiring unobserved.

The pinned ares and Mupen runs retained all opening matches and the
final interrupt and MODE state. Their inherited MODE length was
zero, compared with 127 in the cold console captures. At phase 0
their dry MODE reads took 23 and 13 CPU clocks respectively. The
console took 15 clocks. Their idle VERSION and MASK reads both took 15 clocks at
that phase. Both reported IP2 at the original read slot for the
lone MASK write in class 1, where the console still read it low.

The exact ROM, request `28137d55e493eebab31d9c8cbbb3c81d435a1d06415b12e305e01d674e897312`,
original-console packets, warm holdouts and native replays are in
`Accu64Validation/runs/f5038b85718098a548d1d4c5162fd499d803562681c7868936ec53c6968aea82/`.

## RHE1 refresh disable near a BANK transition

[Cold-only procedure and packet](../refresh.md#refresh-disable-at-the-bank-edge).
The direct SummerCart64 NTSC Expansion Pak ROM was
`b870c2263226e5c48d5bf394516917b7e1ef72f7d74a906780252a5bfbbad985`.
All four boots used the same isolated EEPROM seed, four neutral receivers
and no build skips. The ROM displayed the pre-commit revision 3baf33d.
The two challenge boots selected #2873 first. They issued no SI exchange
in the sampler.

| Selection | Completed evidence |
| --- | --- |
| Cold edge A | First request +970. Read +972, disable +987, disabled echo +1002, re-enable +17114, enabled echo +17129 Count. The recovery marker returned. No second attempt or final report arrived within six seconds. |
| Cold edge B | First request +970. No return or report within six seconds. A subsequent CONFIG received no answer in three seconds. |
| Cold interior first | 65/65 returns. Disable +454…520 and re-enable +17114…17117 Count. |
| Interior after other RI and CPU rows | 65/65 returns. Disable +455…519 and re-enable +17114…17117 Count. |

The offsets use the projected origin. In A, the anchor bracket was
28 Count wide. The last RI words were `007e3634`, `007c3634` and
`007e3634`. A successful readback and recovery sweep can precede
loss of progress. B has no actual store timestamp. Both controls held
refresh off longer. This isolates a phase-sensitive nonreturn in the
dry workload but leaves the internal failure and exact instruction
where progress stopped unresolved.

On the two control boots #1295 passed three selections. #1557 passed
all 264 visits in three selections, including before and after the
warm interior sweep. Its pre-store stamp was 115–161 Count after the
upper BANK stamp. The synchronized disable completed 148–217 Count
after the lower stamp. The guarded window through resume was
1,223–1,430 Count. #1556 passed its enabled jump comparisons. #2532
passed both the 18- and 36-visit probes. The shared single-option
selectors also preserved #2409 and #2493 parameter 1.

The first draft set CTR1's live jump anchor flag for the earlier
disable edge. Both guarded selections rejected that comparison even
though all rows completed. In the corrected capture the guarded
profile records the pause edge with the jump flag clear. The enabled
profile retains its original jump-to-sham overlap requirement.

## Uncached ring refresh collisions

[Fixture and predictions](../refresh.md#controlled-refresh-collisions-in-the-uncached-ring)

A cold Default run of `32606c338` measured 1,236 Count for #1210
against a 1,240 minimum. The phase-15 enabled-first visit took
39,276 Count with refresh and 38,040 without. Its reciprocal
enabled visit started at the same age from the upper BANK timestamp
and took 39,360 Count. The shorter visit saw 38 BANK changes and
the longer one saw 40. The fixed CPU/RCP phase controls also saw
38 in passing pairs. The 257 RI reads in the timed path could affect
the very service they sampled. [Separate RI-to-RAM
controls](../refresh.md#ram-service-when-ri-traffic-suppresses-a-bank-change)
show that a retained BANK can coincide with a quiet successor.
The aggregate timestamps cannot identify the missed opportunities
or establish the cause of all 84 Count.

On direct NTSC Expansion Pak boots, a control with RI reads outside
the timed blocks and H_SYNC 1023 still found 213 excess intervals
among 8,192 paused eight-load turns. Of these, 92 cost three extra
clocks and 98 cost six. Folding the openings at the nominal line
period from the upper BANK bracket put all 213 between −289 and +13
CPU clocks of a projected edge. This includes the uncertainty in
that bracket. At H_SYNC 1535 with absolute quiet gates all 8,192
paused turns matched. A sweep at six-clock spacing found a 66-clock
hold at both 460 and 462 delay-loop trips and a 57-clock hold at
both 474 and 476 trips, expressed in the final loop's three-clock
units. The fixture centers those placements at 461 and 475. Later launches move by whole words or turns.

The reciprocal launch control shifted the selected delays three
clocks early in one order and three late in the other. A separate
control kept those delays centered and substituted horizontal totals
1534, 1536 and 1535 in that order. Changing the programmed period by
one tick moves it by about 651 ppm. It exercises the timing margin
on one console without reproducing the noise of another oscillator.
Every sweep checked both visit orders at all 16 placements.

| Control | Quiet turns in paused arms | Enabled turns at quiet cost | +57 clocks | +66 clocks |
| --- | ---: | ---: | ---: | ---: |
| Opposite three-clock shifts | 8,192 | 6,912 | 64 | 1,216 |
| H_SYNC 1534 | 8,192 | 6,912 | 64 | 1,216 |
| H_SYNC 1536 | 8,192 | 6,912 | 64 | 1,216 |
| H_SYNC 1535 | 8,192 | 6,912 | 64 | 1,216 |

The first and last enabled openings are 78 lines apart. Subtract
the 42-clock launch change at the short-to-long boundary for mode
zero. The resulting period estimates relative to nominal were
−658 to −631 ppm at 1534 and +642 to +669 ppm at 1536. These are
cross-checks on the induced shift. The ROM uses no fitted ratio.

Every charge landed in its predicted turn. A negative control moved
the predicted charge one turn earlier while preserving the sum.
#1210 rejected the first enabled block at turn five, observing 273
clocks against 339. The unmodified placement prediction passed the
standalone #1210 and #1211 sweeps at 1,284 and 1,320 Count.

Cold Default and same-boot warm ALL each passed 1,843 rows on the
candidate based on `32606c338`. Both batches and the separate full
16-placement runs gave the same exact extrema. For the standalone
#1206 sweep the first-to-last preparation edge span grew from 334 ms
to 832 ms. This includes intervening recovery sweeps. The raw traces,
controls and tested ROM are archived under
`Accu64Validation/runs/refresh-ring-1210-exact-a6f0c5501d37/`.

## RUT1 quiet turn from uncached RAM to RI

Independent direct NTSC SummerCart64 boots passed #4002 selectors 0,
1, and 2 on the Expansion Pak console. The compact scope completed
144 visits and each reciprocal scope completed 1,728. All six
DPC-relative opening phases were realized at both BANK ages. The
latest post-close read finished within 922 Count of the earliest
anchor endpoint under the 940 Count quiet limit. The original
#1588 selector passed its 120 read timings, 192 edge brackets and
84 collision cuts using the same candidate. The historical
#1206–1211 console and native traces are retained alongside the
new measurements.

At DPC phase 0 the stock RI_REFRESH and RI_SELECT cuts took
268, 291 and 293 clocks before the register LW, through the LW,
and through the SRL. The resident control took 268, 269 and 271.
Both register ports added 22 clocks relative to the resident LW.
The phase-1 and phase-2 absolute cuts were one and two clocks
shorter. The separated SRL used the same two clocks from the LW to
the consumed value as the adjacent SRL with its interlock.

| Schedule | RI_REFRESH and RI_SELECT | Resident |
| --- | ---: | ---: |
| Stock | 297 | 273 |
| Three slots after the RI processing | 300 | 276 |
| One or two slots before the RI LW, balance afterward | 297 | 276 |
| Three slots before the RI LW | 300 | 276 |
| One slot between LW and SRL, with zero to two before LW | 297 | 276 |

The table gives CPU clocks per steady iteration, confirmed by
the two-minus-one and four-minus-two prefix differences.
Moving one or two pre-load slots absorbed one clock in the
short register interval and shifted the full loop by three
clocks. Inserting the separated SRL at zero pre-slots preserved
both register-prefix times while shifting the full loop by
three clocks. This localizes a timing sensitivity between
completion of the register use and recurrence of the RAM train.

Sealed ares matched the scored timings. Sealed Mupen64Plus held
the phase and data witnesses and missed the quiet timings. At
phase 0 the stock Mupen cuts before the LW, through the LW and
through SRL took 267, 289 and 291 clocks. Its final two stock
iterations added 588 clocks against 594 on the console and in
ares. The difference of three clocks per recurring iteration
matches the 384-Count gap in the historical 256-iteration native
trace. The startup prefix differences and the stable two-clock
load-use interval leave the recurring turn as the source of the
sustained gap.

The exact scoped ROMs, archived #1588 and #1206–1211 witnesses,
qualified captures and native comparisons are under
`Accu64Validation/runs/ri-uncached-register-turn-a92c5e0f07d9-scoped/`.

## RMB1 successor address and BANK direction

[Scope and packet](../refresh.md#rmb1-successor-address-and-bank-direction).

Each of the eight placement scopes passed 960 visits on its own
direct SummerCart64 cold boot on NTSC with an Expansion Pak and
four neutral receivers. The four established gap controls `2`–`5`
passed 1,080 visits each with the same EEPROM seed and grades.
The guarded DPC Count origin and the opening and return triplets
identify six CPU issue phases and both Count halves. The register
and RAM load PCs were `0x80216250` and `0x802163fc`.

The dirty-bit probes find opposite BANK directions at different
addresses. Unicast reads identified NEC type `0xb4190010` at both
sampled devices with IDs `0x00000000` and `0x10000000`. The successor
release is later on rising BANK at all four physical words, including
both that clear on falling BANK. Values are CPU clocks. Each table
cell spans the two reciprocal boots for one placement and return
residue.

| #4004 selectors | Physical word | RI dirty bit | Clears on | Rising − falling, residue 0 | Rising − falling, residue 2 |
| --- | --- | --- | --- | ---: | ---: |
| `8`, `9` | `0x1a6200` | `0x0200` | fall | +2.68…+3.12 | +2.89…+3.08 |
| `a`, `b` | `0x4a6200` | `0x1000` | rise | +2.52…+3.13 | +2.68…+3.17 |
| `c`, `d` | `0x5a6200` | `0x2000` | fall | +2.82…+3.19 | +2.92…+3.27 |
| `e`, `f` | `0x6a6200` | `0x4000` | rise | +2.83…+3.17 | +2.64…+3.15 |

In every placement boot, the independent VI_CONTROL marker train
checks 38 withheld visits against a fit drawn from 154 training visits.
The MI_VERSION and sham return fit uses independently bounded interior
RAM openings.
It admits held-out RAM returns with a common opportunity clock and
separate release intervals for the two BANK directions at each return
residue.

At preceding slots −6, −5 and −4, RI_REFRESH and VI_CONTROL were
both followed by a later release across the resolved visits. The
signed intervals below use that visit's fitted release reference
for its BANK direction and return residue. They remain diagnostic.

| Preceding slot | RI_REFRESH | VI_CONTROL |
| ---: | ---: | ---: |
| -7 | -0.89…+0.84 | -0.77…+0.84 |
| -6 | +0.69…+2.26 | +0.65…+2.30 |
| -5 | +2.02…+3.83 | +2.19…+3.67 |
| -4 | +3.58…+5.34 | +3.88…+5.34 |
| -3 | Unresolved | -0.78…+0.83 |

The exact selector `8` replay on the sealed ares and Mupen builds
completed all 960 visits with zero visit flags. Both ROM verdicts
failed the release relation because all 192 independent VI markers
returned their quiet timing. These packets leave the release ordering
unresolved on either emulator.

The addressed request is
`eefa419ed40f07c66a61d10d961bb9d39bab1e7b1c079ad3640eb2dd2a058031`.
Exact ROMs, packets and pinned replay identities are in
`Accu64Validation/runs/rmb1-successor-bank-direction-eefa419ed40f-scoped/`.

## RHC1 resident ring and RI observer

[Fixture and decoder](../refresh.md#rhc1-resident-ring-and-ri-observer).

Three direct-SummerCart64 cold boots on NTSC with an Expansion Pak
qualified the scope and the original −1…+6 Count #1205 bound.
A separate direct boot of the unselected release ROM ran the six
Default rows in order and again with #2858 interposed. The #1205
scores were +2 and +2 Count. The corresponding
`b0f4e2a2` runs gave +3 and +3 Count.
#1204 passed in all four compact replays. A requested #1205
dispatch on the candidate published the raw packet over the shared
trace transport.

| #1205 selector | Visits | RI enabled − disabled | Cached enabled − disabled |
| --- | ---: | ---: | ---: |
| `0` | 64 | -3…+2 | — |
| `1` | 552 | -1…+2 | +0…+0 |
| `2` | 552 | -1…+2 | +0…+0 |

Each phase-pinned sweep checked 276 cached-observer visits, including
six enabled and six disabled full loops. Every cached prefix measured
`25 × turns + 8` CPU clocks. The full ring takes 6,408 CPU clocks.
The ring starts at `0x80276000`. The first pointer LW is at
`0x802861b8` and both observers use `0x802861d8`. The reciprocal
scopes used all six measured DPC phases. The RI arm
retains the first and last in-loop BANK values, transition count,
and an independent read after the closing Count. The decoder found
8 and 11 cases respectively with unchanged BANK across a
single bracketed expected opportunity.

The sealed ares and Mupen builds and the exact a129 executable from
the reported +8 pass all cached timing checks. In the original
ungated RI profile, a129 gives -1…+9 Count and fails the +6 ceiling.
Its largest signed difference is +17 CPU clocks. Its phase-pinned
full-ring comparison reaches +8 Count.
In DPC phase 3, the a129 enabled and disabled opening-age brackets
respectively intersect the matching openings on both cold consoles.
The initial BANK agrees in 1 of the two enabled comparisons.
The console gives -1 and +0 Count, and a129 gives +8 Count.
The reported +8 was absent from the observed console apertures.
The captures bound the tested openings and leave the untested
BANK phases unresolved.

The addressed request is
`cd81c662a1580308be1c7cc775fe8d8a2e43daf6776a84e2ada228bc23dc58fc`.
Exact ROMs, raw packets, and signed native comparisons are in
`Accu64Validation/runs/cached-refresh-control-1205-cd81c662a158-scoped/`.

## VI restart strobe phases

The four VRS1 selectors passed 1,368 visits each on separate
original NTSC N64 cold boots with an Expansion Pak and direct
SummerCart64 boot. The six DPC-relative phases, seven absolute
store placements at seven-Count spacing, and both horizontal
settings ran in reciprocal order. The enable and first-read
instructions retain VRE1's PCs, `0x802129cc` and `0x80212d38`.
The reenable CPU bracket is two clocks on every measured visit.
Each of the 672 CONTROL siblings reads zero before reenable and
two at the first post-enable probe slot.

| CURRENT issue age in CPU clocks | Enable residue 0 | Residue 1 | Residue 2 |
| --- | --- | --- | --- |
| +22…+24 | 56 | 56 | 56 |
| +25 | 0 or 56 | 56 | 56 |
| +26 | 0 or 56 | 0 or 56 | 0 or 56 |
| +27 | 0 | 0 | 0 or 56 |
| +28…+55 | 0 | 0 | 0 |

The table lists the observed raw CURRENT values. All neutral
visits through +26 matched the exact phase-dependent quiet
register service. The +31 and +32 cuts each took three
additional CPU clocks in every measured phase. At +28, 19
residue-zero replies take 29 CPU clocks, three above their
normal 26. The phase-aware publication gates retain space
around the mixed outcomes. The existing VRE1 late gate starts
at +30 instead of +56.

The decoder found 30 issue-order inversions within a matching
absolute shift, disable age and enable phase. For example,
selector `09` rows 64 and 76 return zero at a +26 issue and
56 at a +27 issue. Both reach the same +51 closing witness
relative to the enable instruction. The raw Count brackets
separate CPU instruction issue and dependency completion.
They leave the internal delivery and read-sampling instants
within the transaction.

A selector `05` scout exposed a delayed late witness in the
legacy C follow-up. Row 1106 matched the archived opening,
CURRENT and CONTROL brackets. Its late CURRENT read closed at
+1993 Count, beyond the existing first-line guard. The archived
control closed at +1861 Count. With the late witness scheduled
in the resident image, the matched visit closes at +1107 and
the complete selector closes at +1103…+1109 Count. The early
transaction and the guard are preserved.

The requalified ROM also passes compact Default (72 visits),
VPS1 selectors 01–04 (824 visits each), and all four VRE1
holdouts (2,496 visits each).

Every matched +28 RI sibling still reads its early BANK bit
while the neutral CURRENT reply is zero. The first changed
BANK reply in the sibling sweep is at +33. Both are separate
transactions at the same fixed probe PC, with overlapping
old-beam apertures. Thirteen matched +32/+33 RI pairs bound
the BANK change from the old-bit read issue at +32 to the
changed-bit dependent close at +62, assuming one transition
between the matched visits.

Every held-out VI compare is compatible with the independent
pre-stop fit. Projected old-clock intervals are 1.8–16.6 CPU
clocks wide before rate uncertainty is propagated through the
divider calculation. The feasible subcycle phase covers a
whole divider tick in every visit. The captures therefore
retain the phase and duration inversions without assigning
them to a hidden divider phase or assuming it survives a stop.

The addressed request SHA-256 is
`ba934322a16391ef6cd758f78cf30accd8087a3d4d25fab38a038505efe7cb10`.
The unselected qualification ROM SHA-256 is
`6d8211b44fde42c41b4a0e1ffc65d74679c764c96c21e3f5c380dba121f03302`.
Hardware scopes, v4/VRE1 holdouts, decoded witnesses and
the prior VRE1 reference ROMs are under
`Accu64Validation/runs/vi-restart-strobe-phases-ba934322a163-scoped/`.
[Fixture and decoder](../cpu.md#vi-restart-strobe-phases)

### VRS1 register slot law and reciprocal holdouts

The per-visit grade matches the sampled value and dependent-read
latency to one strobe slot in `{22, 23}`. All 4,704 timed neutral and
RI_REFRESH visits in the earlier packets fit the same law. Four fresh
original NTSC Expansion Pak direct boots use the same grade with both
scan orders and both H_SYNC settings. All 1,368 visits on each boot
passed, including the independent CONTROL and stopped/running sides.

| Selector | H_SYNC | Slot 22 only | Slot 23 only | Both slots |
| --- | ---: | ---: | ---: | ---: |
| 09 | 2047 | 115 | 197 | 864 |
| 0a | 2047 | 96 | 216 | 864 |
| 0b | 3093 | 103 | 209 | 864 |
| 0c | 3093 | 91 | 221 | 864 |

All held-out line-52 compares agree with the pre-stop clock fit.
Those marks leave the relationship between the strobe slot and the
independent launch phase unresolved across the restart.
The same ROM passed 72 compact Default visits and 2,496 visits on
each VRE1 selector 05–08.

The first fresh selector 09 scout missed the intended old line-56
edge by one field on row 12. The line-52 to line-56 gap was 522,591
Count versus 3,960 in the archived visit. Relative to line 56, the
disable and offer stamps then matched, as did the register response
and late confirmation. Moving workspace initialization ahead of the
compares put the matched visit at 3,959 Count and preserved the
original gate. The failed packet and matched comparisons are retained.

The addressed request SHA-256 is
`1ca9fd003e5e646098bfc960f71af1373594fcdb3f8741e7285a75448799dce3`.
The unselected qualification ROM SHA-256 is
`09d059d63e7720f5fc02ee807cde3bedeac05fcb76210d89c106c4b8682e29b9`.
The scope ROMs, USB packets, and decoded receipts are under
`Accu64Validation/runs/vrs1-register-slot-law-1ca9fd003e5e-scoped/`.
[Fixture and decoder](../cpu.md#vi-restart-strobe-phases)

## RPN1 stock refresh near a queued SP read

#4031 projects a falling BANK boundary with automatic refresh enabled.
The fixture observes a rising, falling and rising bracket with SP halted
and VI stopped after an empty field. It checks that each adjacent bracket
has the stock cadence before it arms either requester. The fit adds the
first rising-to-falling interval to the final rising bracket. Independent
idle cuts sample BANK at chosen ages. The status bit supplies a phase
reference, and the corresponding physical refresh service remains hidden.

The trace retains the guarded DPC Count origin, the three stamps at each
CPU opening, the primer result and the beam and RI configuration. The
cold and warm compact selectors keep both flank witnesses and the early
queued-state check. All active paths use the fixed warmed CPU image at
`0x801ea000` and cached trace at `0x801eb000`. The owner store, release
store and CPU load are at `0x801ea3c4`, `0x801ea504` and `0x801ea64c`.
The RSP command and sample use IMEM `0x5c0` and `0xb4c`. A matched
offer donor marks the command slot. A matched tap donor keeps the
DMA schedule and replaces the selected observation with a register
operation. The CPU uses a Cause.IP2 interval to bound publication.
The reported aperture allows for RSP stalls and the signal path
after the tap. Its lower bound uses the release and scheduled IMEM
instruction count.

Addresses `0x422f00` and `0x422fc0` hold the CPU demand and primer.
The long SP source moves from `0x422800` to `0x422000` and the short
source from `0x422f40` to `0x422740` for the crossed placement. The
owner and follower use the same SP DMA registers. The score checks the
physical phase, initial queued state, payload and guards, terminal
cursors, IRQ and ACK, and original RI configuration. Intermediate word
timings and the CPU stall near the boundary remain observations.

Both reciprocal cold boots completed all 555 visits on the original
NTSC Expansion Pak console with zero flags. The midpoint differences
between adjacent anchors were 2,965–2,993 Count ticks. The independent
parked cuts saw BANK high at age −32 and low at age 0 in both sweeps.
Age −16 saw either value. Both far witnesses agreed with the projected
side. The parked CPU load took 35 CPU clocks on the flanks and up to
112 near the forecast. The corresponding register shams took 2 clocks.
The launch and release instruction stamps lay 316–308 and 232–224 CPU
clocks before the forecast, respectively.

The signed intervals below are in CPU clocks from each visit's forecast.
The lower endpoint uses the earliest possible time of the last OLD
cut and the upper endpoint uses the marker after the first NEW cut.
Each pair bounds the transition across independent visits at a matched
schedule. The envelope covers both reciprocal captures.

| Observation | Same row | Crossed row |
| --- | ---: | ---: |
| Isolated short word publication | (−119, −49] | (−117, −49] |
| Owner tail publication with a queued follower | (+41, +223] | (+43, +209] |
| Queued short word publication | (+47, +221] | (+43, +213] |
| Queued short word relative to the BANK interval | (−44, +311] | (−48, +303] |

The queued short word appears 92–340 clocks later than the isolated
word in the forecast-relative comparison. That range includes the
service of the incumbent DMA. It puts no positive lower bound on the
delay due to refresh itself. The old tail and new midpoint words at
intermediate cuts show a partly published owner. DMA_FULL can clear
while the tail and follower are still old at the nominal cut. Those
reads occur in separate visits and their apertures overlap. The
crossed, near-zero arrival arm sees the old follower word with the CPU
load and the new word in the matched sham on both boots. The joint
and sham marker apertures leave the exact order of CPU use and SP
publication open. These effects admit both refresh between owner
bursts and refresh after the final external owner burst, while its
data is still being published. The BANK and data observations leave
the internal refresh start, its delay, and the exact restart slot
unresolved.

The sealed ares `a487` executable SHA-256 is
`1e374f868219c0596d64b518b4ca020989e73090deb598e37bd80ec97e8d8ebf`.
The Mupen64Plus `m487` manifest SHA-256 is
`eaf4e6a16e7e6ab271d967f33157ca888515f9358fef5f35937ed0c48d6bb3b3`.
Both engines exported all 555 visits in each direction. Ares passed.
Mupen64Plus reported the owner terminal cursor on queued transfers
even when the follower tag arrived in DMEM. Its early DMA_FULL and
follower taps differ from the original console. The raw emulator
packets are retained alongside the original console captures.

Compact Default passed all 44 visits on cold boot and again after
RFD1. Warm USB dispatch to test end took 68.366 ms. RFD1 `2409/01`
passed all 60 stock-reference visits. PDR1 `1443/C5` checked PI
delivery across the stock BANK edge and passed its 248 visits within
the established timing bounds. That holdout checks the PI path at the
same kind of boundary while leaving joint SP–PI arbitration open.

The addressed request SHA-256 is
`0ef2b0221d2c89c2c5598221bc764bd1c9b29b73d4c0ae7b2891e8bb37deb399`.
The unselected qualification ROM SHA-256 is
`111ede937716fcee470b95c2d0d2342ddfbfa57c641644627809ada2148fa235`.
ROMs, reciprocal captures and signed apertures are under
`Accu64Validation/runs/rdram-refresh-pending-boundary-scoped/`.
[Fixture](../refresh.md#stock-refresh-near-a-queued-sp-read)

## RPR1 guarded refresh pause at the RPN1 handoff

#4031 selectors `04` and `05` pass 738 visits each on independent
ROM-direct NTSC Expansion Pak cold boots. Stock, elapsed-sham and
pause visits use the same owner launch, RSP release, RD_LEN and
local-sample instructions at `0x801ea3c4`, `0x801ea504`,
IMEM `0x5c0` and IMEM `0xb4c`. The guest checks the guarded
DPC Count origin, row-primer tag, opening triplets, early queued
state, late payloads, terminal DMA cursors, data guards, IRQ
and ACK. The compact path retains the parent RPN1 phase reference
and its two independent BANK flank witnesses. The stock scope
passes 555 visits, the compact raw scope passes 44, and the compact
menu result finishes in 92.980 ms against its 200 ms budget.

The horizontal registers remain at H_SYNC `0c15` and LEAP
`0c150c15` with VI stopped after the empty field. Six preflight
visits fit the rising-to-falling interval to 2,955–3,012
Count ticks in both boots. For each sham or pause, a fresh rising
BANK bracket projects the next fall and the fixture checks that
the timing path is ready before the fixed primer and offers.
The guarded brackets span 32–34 Count ticks. The post-store
stamps are 149–251 ticks after the last old BANK sample.
The longest admitted pause takes 3,662 Count ticks, about 78 µs
including restoration. Rejected windows stop before launching
SP, and recoverable exits restore RI configuration.

The owner slot precedes the SP release by 84 CPU clocks.
The guest finds DMA_FULL set at slot 4 in all queued arms. The
matched offer donor marks the RD_LEN slot with SET_INTR. The
instruction count bounds the earliest offer, and the early
DMA_FULL tap bounds follower acceptance from above by its
Cause delivery. An independent tap donor replaces the local
read with a register operation. In both runs the measured
sample-minus-donor Cause interval ranges from −15 to +25 CPU
clocks across matched visits. The actual read path supplies the
publication upper bound. The CPU polls only Count and Cause in
the timing path, then waits to +512 Count from the forecast and
records terminal SP state as a separate retirement upper bound.

At tap 128, both placements and both traversals capture an old
queued follower word with refresh enabled in the stock and
elapsed-sham visits, and a new word in the paused visit. At the
same measured request spacing, the following intervals bound
publication in CPU clocks from SP release. Each lower endpoint
uses the latest instruction-count floor of a last OLD sample.
Each upper endpoint uses the earliest Cause upper bound of a
NEW sample. The listed bounds hold for both reciprocal sets of
phase-matched visits.

| Follower | Row | Stock | Elapsed sham | Pause | Enabled minus paused |
| --- | --- | ---: | ---: | ---: | ---: |
| Solo short | Same | (123, 169] | (123, 169] | (123, 169] | [−46, +46] |
| Solo short | Crossed | (131, 179] | (131, 179] | (131, 179] | [−48, +48] |
| Queued | Same | (321, 399] | (321, 399] | (249, 319] | [+2, +150] |
| Queued | Crossed | (345, 419] | (345, 419] | (252, 329] | [+16, +167] |

The positive queued contrasts bound the observed release-relative
increment in this fixture. Carrying the independently projected
BANK uncertainty into those contrasts makes them include zero.
The owner midpoint and tail samples reveal partial publication.
Some stock tail cuts differ across visits, and the exact tail
crossing remains open where those apertures disagree. Refresh
between owner bursts and refresh after the last external owner
burst both fit the observations. The in-ROM grade uses the
checked phase, refresh state and restoration, queue admission,
data and retirement witnesses. The near-cut timing contrasts
remain observational.

Ares `a487` completes and passes both 738-visit grids. Mupen64Plus
`m487` completes both grids and fails 438 queued cases in each
order with the parent's SP terminal cursor mismatch. The exact
scoped ROMs, original-console and native packets, neutral input and
component manifest are retained in
`Accu64Validation/runs/rpn1-guarded-quiet-versus-refresh-yield-scoped/`.
